// The management protocol's TCP side: see rpc_listener.h.
#ifdef HD2_DEDICATED

#define _WINSOCK_DEPRECATED_NO_WARNINGS   // (inet_addr / inet_ntoa, as the game's other sockets)
#include "common/win_shim.h"
#include "net/sockets.h"

#include "net/rpc_listener.h"

#include <cstring>

#if !defined(_WIN32)
#include <cerrno>
#include <fcntl.h>
#include <netinet/tcp.h>
#endif

namespace rpc {

namespace {

// Requests of one connection handled in one Poll, and reads of it: a flood does not hold the game's frame up.
constexpr int kRequestsPerPoll = 32;
constexpr int kReadsPerPoll = 8;
constexpr int kShutdownSend = 1;        // (SD_SEND, SHUT_WR)

#if defined(_WIN32)
constexpr int kTcpNoDelay = 1;          // (TCP_NODELAY: not among what net/sockets.h declares by hand)

void SetNonBlocking(SOCKET s)
{
    u_long on = 1;
    ioctlsocket(s, FIONBIO, &on);
}

bool WouldBlock()
{
    return WSAGetLastError() == WSAEWOULDBLOCK;
}

constexpr int kSendFlags = 0;
#else
constexpr int kTcpNoDelay = TCP_NODELAY;

void SetNonBlocking(SOCKET s)
{
    fcntl(s, F_SETFL, fcntl(s, F_GETFL, 0) | O_NONBLOCK);
#ifdef SO_NOSIGPIPE   // (where send has no MSG_NOSIGNAL: a connection gone is an error, not a signal)
    int on = 1;
    setsockopt(s, SOL_SOCKET, SO_NOSIGPIPE, reinterpret_cast<const char *>(&on), sizeof on);
#endif
}

bool WouldBlock()
{
    return errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR;
}

#ifdef MSG_NOSIGNAL
constexpr int kSendFlags = MSG_NOSIGNAL;
#else
constexpr int kSendFlags = 0;
#endif
#endif

SOCKET Raw(uintptr_t socket)
{
    return static_cast<SOCKET>(socket);
}

std::string PeerName(const sockaddr_in &address)
{
    return std::string(inet_ntoa(address.sin_addr)) + ":" + std::to_string(ntohs(address.sin_port));
}

}  // namespace

bool Listener::Open(const std::string &ip, int port, std::string *error)
{
    Close(0);
    WSADATA data;
    WSAStartup(0x202, &data);
    const auto fail = [&](const char *why, SOCKET s) {
        if (error)
            *error = why;
        if (s != INVALID_SOCKET)
            closesocket(s);
        WSACleanup();
        return false;
    };
    sockaddr_in address = {};
    address.sin_family = AF_INET;
    address.sin_port = htons(static_cast<u_short>(port));
    address.sin_addr.s_addr = inet_addr(ip.c_str());
    if (address.sin_addr.s_addr == INADDR_NONE)
        return fail("not an IPv4 address", INVALID_SOCKET);
    const SOCKET s = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    if (s == INVALID_SOCKET)
        return fail("no socket", s);
#if !defined(_WIN32)
    // (A server started again binds while its old connections linger. Not on Windows, where the option lets a
    // second process take a port that is in use.)
    int on = 1;
    setsockopt(s, SOL_SOCKET, SO_REUSEADDR, reinterpret_cast<const char *>(&on), sizeof on);
#endif
    if (bind(s, reinterpret_cast<const sockaddr *>(&address), sizeof address) != 0)
        return fail("the address cannot be bound (in use, or not this computer's)", s);
    if (listen(s, 8) != 0)
        return fail("the socket does not listen", s);
    socklen_t size = sizeof address;
    if (getsockname(s, reinterpret_cast<sockaddr *>(&address), &size) != 0)
        return fail("the socket has no address", s);
    SetNonBlocking(s);
    m_listener = static_cast<uintptr_t>(s);
    m_port = ntohs(address.sin_port);
    return true;
}

void Listener::Close(uint32_t wait)
{
    if (m_listener == kNoSocket)
        return;
    // What is queued goes out first: an answer, the shutdown's event.
    for (uint32_t waited = 0;; waited += 5) {
        bool pending = false;
        for (Connection &connection : m_connections) {
            if (connection.held) {
                connection.out += connection.heldLine;
                connection.held = false;
            }
            Send(connection);
            pending = pending || (!connection.dead && !connection.out.empty());
        }
        if (!pending || waited >= wait)
            break;
        Sleep(5);
    }
    for (Connection &connection : m_connections) {
        shutdown(Raw(connection.socket), kShutdownSend);
        closesocket(Raw(connection.socket));
    }
    m_connections.clear();
    closesocket(Raw(m_listener));
    m_listener = kNoSocket;
    m_port = 0;
    WSACleanup();
}

void Listener::Poll(uint32_t now)
{
    if (m_listener == kNoSocket)
        return;
    Accept(now);
    for (Connection &connection : m_connections) {
        if (connection.draining) {
            // Sent and shut down: its end awaited (closing at once, with something of the peer's unread, would
            // reset the connection and could cost it the answer).
            char discard[512];
            const int got = static_cast<int>(recv(Raw(connection.socket), discard, static_cast<int>(sizeof discard), 0));
            if (got == 0 || (got < 0 && !WouldBlock()) || now - connection.until < 0x80000000u)
                connection.dead = true;
            continue;
        }
        if (connection.held && now - connection.until < 0x80000000u) {
            connection.out += connection.heldLine;
            connection.heldLine.clear();
            connection.held = false;
        }
        if (!connection.held && !connection.closing) {
            Read(connection);
            Handle(connection, now);
        }
        if (!connection.session.greeted && !connection.closing && !connection.held && !connection.dead &&
            now - connection.opened >= kHelloDeadline) {
            m_host.Log("RPC: no hello from " + connection.session.peer + ", closed");
            connection.dead = true;
        }
        Send(connection);
        if (connection.closing && !connection.held && connection.out.empty() && !connection.dead) {
            shutdown(Raw(connection.socket), kShutdownSend);
            connection.draining = true;
            connection.until = now + kLinger;
        }
    }
    for (auto it = m_connections.begin(); it != m_connections.end();) {
        if (it->dead) {
            closesocket(Raw(it->socket));
            it = m_connections.erase(it);
        } else {
            ++it;
        }
    }
}

void Listener::Accept(uint32_t now)
{
    for (;;) {
        sockaddr_in from = {};
        socklen_t size = sizeof from;
        const SOCKET s = accept(Raw(m_listener), reinterpret_cast<sockaddr *>(&from), &size);
        if (s == INVALID_SOCKET)
            return;
        if (m_connections.size() >= kMaxConnections) {
            closesocket(s);
            continue;
        }
        SetNonBlocking(s);
        int on = 1;
        setsockopt(s, IPPROTO_TCP, kTcpNoDelay, reinterpret_cast<const char *>(&on), sizeof on);
        m_connections.emplace_back();
        Connection &connection = m_connections.back();
        connection.socket = static_cast<uintptr_t>(s);
        connection.opened = now;
        connection.session.peer = PeerName(from);
    }
}

void Listener::Read(Connection &connection)
{
    char buffer[16384];
    for (int reads = 0; reads < kReadsPerPoll && !connection.eof && connection.in.size() < 2 * kMaxLine; ++reads) {
        const int got = static_cast<int>(recv(Raw(connection.socket), buffer, static_cast<int>(sizeof buffer), 0));
        if (got > 0) {
            connection.in.append(buffer, static_cast<size_t>(got));
        } else if (got == 0) {
            connection.eof = true;
        } else {
            if (!WouldBlock())
                connection.dead = true;
            return;
        }
    }
}

void Listener::Handle(Connection &connection, uint32_t now)
{
    size_t start = 0;
    bool more = false;
    for (int handled = 0; !connection.dead && !connection.closing && !connection.held; ++handled) {
        const size_t end = connection.in.find('\n', start);
        if (end == std::string::npos) {
            // (A line is at most kMaxLine bytes with its end: this much without one is a longer line.)
            if (connection.in.size() - start >= kMaxLine)
                connection.dead = true;
            break;
        }
        if (end - start + 1 > kMaxLine) {
            connection.dead = true;
            break;
        }
        if (handled == kRequestsPerPoll) {
            more = true;
            break;
        }
        const Reply reply = m_server.Handle(connection.session, connection.in.data() + start, end - start);
        start = end + 1;
        connection.closing = reply.close;
        if (reply.line.empty())
            continue;
        if (reply.delay) {
            connection.held = true;
            connection.until = now + reply.delay;
            connection.heldLine = reply.line + "\n";
            continue;
        }
        connection.out += reply.line;
        connection.out += '\n';
        if (reply.quit) {
            // "Answers, then ends the server" (§4): the answer goes out before the server is told to end.
            Send(connection);
            m_host.Quit();
        }
    }
    if (connection.dead && connection.session.greeted)
        m_host.Log("RPC: a line from " + connection.session.peer + " is too long, closed");
    connection.in.erase(0, start);
    // The peer sent its last: closed once what it asked is answered.
    if (connection.eof && !more && !connection.dead)
        connection.closing = true;
}

void Listener::Send(Connection &connection)
{
    if (connection.dead)
        return;
    size_t sent = 0;
    while (sent < connection.out.size()) {
        const size_t left = connection.out.size() - sent;
        const int count = static_cast<int>(
            send(Raw(connection.socket), connection.out.data() + sent, static_cast<int>(left < 65536 ? left : 65536), kSendFlags));
        if (count > 0) {
            sent += static_cast<size_t>(count);
        } else {
            if (count < 0 && !WouldBlock())
                connection.dead = true;
            break;
        }
    }
    connection.out.erase(0, sent);
    if (connection.out.size() > kMaxQueued) {
        m_host.Log("RPC: " + connection.session.peer + " does not read, closed");
        connection.dead = true;
    }
}

bool Listener::Wanted(const std::string &name) const
{
    for (const Connection &connection : m_connections) {
        if (connection.session.greeted && !connection.closing && !connection.dead && connection.session.events.count(name))
            return true;
    }
    return false;
}

void Listener::Broadcast(const std::string &name, const json::Value &params)
{
    if (!Wanted(name))
        return;
    const std::string line = Server::EventLine(name, params) + "\n";
    for (Connection &connection : m_connections) {
        if (!connection.session.greeted || connection.closing || connection.dead || !connection.session.events.count(name))
            continue;
        connection.out += line;
        Send(connection);
    }
}

}  // namespace rpc

#endif  // HD2_DEDICATED
