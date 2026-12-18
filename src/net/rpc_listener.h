// The management protocol's TCP side (net/rpc_protocol.h, §1): a listening socket and its connections, each a stream
// of lines, a request a line and an answer a line. Built only with HD2_DEDICATED.
//
// Nothing here waits and nothing runs on a thread of its own: Poll, called from the server's loop each frame, takes
// the new connections, reads what has come, answers it (rpc::Server::Handle, on the caller's thread: the game's) and
// sends what it can. The sockets are non-blocking; what a slow reader has not taken stays queued, up to kMaxQueued.
#pragma once

#ifdef HD2_DEDICATED

#include <cstddef>
#include <cstdint>
#include <list>
#include <string>

#include "net/rpc_protocol.h"

namespace rpc {

class Listener {
public:
    // Connections at once; one more is closed as it comes.
    static constexpr size_t kMaxConnections = 16;
    // Bytes queued for a connection that does not read them; more ends it.
    static constexpr size_t kMaxQueued = 4u << 20;
    // After an answer that closes the connection, how long its end is waited for (ms).
    static constexpr uint32_t kLinger = 1000;

    Listener(Server &server, Host &host) : m_server(server), m_host(host) {}
    ~Listener() { Close(0); }
    Listener(const Listener &) = delete;
    Listener &operator=(const Listener &) = delete;

    // Listens on `ip`:`port` (an IPv4 address; port 0: any free one). False: not listening, `error` says why.
    bool Open(const std::string &ip, int port, std::string *error);
    bool IsOpen() const { return m_listener != kNoSocket; }
    // The port listened on.
    int Port() const { return m_port; }
    size_t Connections() const { return m_connections.size(); }

    // One round of everything; `now` is a millisecond clock (it may wrap).
    void Poll(uint32_t now);
    // Some connection subscribed to event `name`.
    bool Wanted(const std::string &name) const;
    // Event `name` to every connection that subscribed to it (queued; sent by this call if the socket takes it).
    void Broadcast(const std::string &name, const json::Value &params);
    // What is queued is sent (for `wait` ms at most), then everything is closed.
    void Close(uint32_t wait);

private:
    static constexpr uintptr_t kNoSocket = ~static_cast<uintptr_t>(0);

    struct Connection {
        uintptr_t socket = kNoSocket;
        Session session;
        std::string in;                 // received, not yet handled
        std::string out;                // to send
        uint32_t opened = 0;            // when it came (hello's deadline)
        bool eof = false;               // the peer sends no more
        bool closing = false;           // closed once `out` is sent
        bool draining = false;          // ... sent and shut down: the peer's end awaited, until `until`
        bool held = false;              // an answer held back (after wrong tokens) until `until`
        uint32_t until = 0;
        std::string heldLine;
        bool dead = false;
    };

    void Accept(uint32_t now);
    void Read(Connection &connection);
    void Handle(Connection &connection, uint32_t now);
    void Send(Connection &connection);

    Server &m_server;
    Host &m_host;
    uintptr_t m_listener = kNoSocket;
    int m_port = 0;
    std::list<Connection> m_connections;
};

}  // namespace rpc

#endif  // HD2_DEDICATED
