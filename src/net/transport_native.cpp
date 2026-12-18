// The session transport over the native DirectPlay 8 protocol: the session ([MC-DPL8CS]) on the connections of
// net/transport_native_protocol.h, the server, the client, the LAN discovery, the worker thread and the game's
// events. See net/transport_native.h. (Empty in the 32-bit Windows build: net/transport_backends.h.)
#define _WINSOCK_DEPRECATED_NO_WARNINGS             // (gethostbyname, as the game's own lookups)
#include "common/win_shim.h"
#include "net/sockets.h"

#include "net/transport_backends.h"

#if NET_TRANSPORT_NATIVE

#include "net/transport_native.h"

#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <functional>
#include <map>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include "game/pending.h"
#include "net/dplay8.h"
#include "net/net_game.h"
#include "net/transport_native_protocol.h"

namespace net {

namespace {

using dp8::Address;
using dp8::Endpoint;
using dp8::Link;
using dp8::Get32;
using dp8::Put16;
using dp8::Put32;

// The port the game uses without GameSpy's listing (the LAN's broadcast goes there).
constexpr uint16_t kDefaultPort = 0x7B4F;

// DirectPlay's results the game sees (HRESULTs: negative also where long has 64 bits).
constexpr long DPNSUCCESS_PENDING = 0x0015800E;
constexpr long DPNERR_GENERIC = static_cast<HRESULT>(0x80004005U);
constexpr long DPNERR_HOSTREJECTEDCONNECTION = static_cast<HRESULT>(0x80158260U);
constexpr long DPNERR_INVALIDAPPLICATION = static_cast<HRESULT>(0x80158300U);
constexpr long DPNERR_INVALIDINSTANCE = static_cast<HRESULT>(0x80158380U);
constexpr long DPNERR_INVALIDINTERFACE = static_cast<HRESULT>(0x80158390U);
constexpr long DPNERR_INVALIDPLAYER = static_cast<HRESULT>(0x80158420U);
constexpr long DPNERR_NOCONNECTION = static_cast<HRESULT>(0x801585A0U);
constexpr long DPNERR_NORESPONSE = static_cast<HRESULT>(0x80158590U);

// [MC-DPL8CS] 2.2: the core messages' dwPacketType (USER_1 DFRAMEs).
constexpr uint32_t DN_MSG_INTERNAL_PLAYER_CONNECT_INFO = 0xC1;
constexpr uint32_t DN_MSG_INTERNAL_SEND_CONNECT_INFO = 0xC2;
constexpr uint32_t DN_MSG_INTERNAL_ACK_CONNECT_INFO = 0xC3;
constexpr uint32_t DN_MSG_INTERNAL_CONNECT_FAILED = 0xC5;
constexpr uint32_t DN_MSG_INTERNAL_TERMINATE_SESSION = 0xDF;
// The connect info's and the name table's flags and versions.
constexpr uint32_t DN_OBJECT_TYPE_CLIENT = 0x02;
constexpr uint32_t DNET_VERSION = 8;                // DirectX 9.0 (the EX connect info)
constexpr uint32_t NAMETABLE_ENTRY_FLAG_HOST = 0x0002;
constexpr uint32_t NAMETABLE_ENTRY_FLAG_CLIENT = 0x0200;
constexpr uint32_t NAMETABLE_ENTRY_FLAG_SERVER = 0x0400;   // (dpnet.dll's server: 0x402, its client 0x200)
constexpr uint32_t DPNSESSION_CLIENT_SERVER = 0x01;
constexpr uint32_t DPNSESSION_NODPNSVR = 0x40;
constexpr uint32_t kApplicationDescSize = 0x50;

// [MC-DPLVP] 2.2: a voice connection refused (DVERR_NOTHOSTING), the protocol version 1.0 build 3.
constexpr uint8_t DVMSGID_CONNECTREQUEST = 0x51;
constexpr uint8_t DVMSGID_CONNECTREFUSE = 0x53;
constexpr uint32_t DVERR_NOTHOSTING = 0x8015017B;

// The LAN discovery: a broadcast query again every 1.5 s; a server's answer awaited 1 s.
constexpr uint32_t kEnumRetryMs = 1500;
constexpr uint32_t kEnumServerTimeoutMs = 1000;
// dpnet.dll queries from every network adapter at once, each its own address: a server bound to every address (as
// this one) gets them all, where DirectPlay's (bound to one adapter) gets one. Those of one burst are answered once.
constexpr uint32_t kEnumBurstMs = 250;
// Closing: the connections' disconnects given this long to finish.
constexpr uint32_t kCloseWaitMs = 500;

// ---- the encodings ---------------------------------------------------------------------------------------------------

void PutGuid(std::vector<uint8_t> &b, const GUID &guid)
{
    Put32(b, guid.Data1);
    Put16(b, guid.Data2);
    Put16(b, guid.Data3);
    b.insert(b.end(), guid.Data4, guid.Data4 + 8);
}

bool SameGuid(const uint8_t *p, const GUID &guid)
{
    std::vector<uint8_t> b;
    PutGuid(b, guid);
    return std::memcmp(p, b.data(), 16) == 0;
}

GUID RandomGuid()
{
    GUID guid;
    guid.Data1 = dp8::Random32();
    const uint32_t a = dp8::Random32();
    guid.Data2 = static_cast<uint16_t>(a);
    guid.Data3 = static_cast<uint16_t>(((a >> 16) & 0x0FFF) | 0x4000);
    const uint32_t b = dp8::Random32(), c = dp8::Random32();
    for (int i = 0; i < 4; ++i) {
        guid.Data4[i] = static_cast<uint8_t>(b >> (8 * i));
        guid.Data4[4 + i] = static_cast<uint8_t>(c >> (8 * i));
    }
    guid.Data4[0] = static_cast<uint8_t>((guid.Data4[0] & 0x3F) | 0x80);
    return guid;
}

// A string as UTF-16LE with its terminator (wchar_t: UTF-16 on Windows, UTF-32 elsewhere).
std::vector<uint8_t> ToUtf16(const wchar_t *text)
{
    std::vector<uint8_t> out;
    for (const wchar_t *p = text; p && *p; ++p) {
        uint32_t c = static_cast<uint32_t>(*p);
        if (sizeof(wchar_t) == 4 && c >= 0x10000 && c <= 0x10FFFF) {
            c -= 0x10000;
            Put16(out, 0xD800 | (c >> 10));
            Put16(out, 0xDC00 | (c & 0x3FF));
        } else {
            Put16(out, c & 0xFFFF);
        }
    }
    Put16(out, 0);
    return out;
}

// UTF-16LE (`size` bytes, its terminator or not) as wchar_t.
std::wstring FromUtf16(const uint8_t *data, size_t size)
{
    std::wstring out;
    for (size_t i = 0; i + 1 < size; i += 2) {
        uint32_t c = dp8::Get16(data + i);
        if (c == 0)
            break;
        if (sizeof(wchar_t) == 4 && c >= 0xD800 && c < 0xDC00 && i + 3 < size) {
            const uint32_t low = dp8::Get16(data + i + 2);
            if (low >= 0xDC00 && low < 0xE000) {
                c = 0x10000 + ((c - 0xD800) << 10) + (low - 0xDC00);
                i += 2;
            }
        }
        out.push_back(static_cast<wchar_t>(c));
    }
    return out;
}

// A field (an offset and size from the end of dwPacketType) of a core message: false if outside it.
bool Field(const uint8_t *body, size_t size, uint32_t offset, uint32_t length, const uint8_t **out)
{
    *out = nullptr;
    if (offset == 0 || length == 0)
        return true;
    if (offset > size || length > size - offset)
        return false;
    *out = body + offset;
    return true;
}

uint32_t ReadAddress(const void *handle)
{
    return *static_cast<const uint32_t *>(handle);
}

std::string AddressText(const Address &a)
{
    char text[32];
    std::snprintf(text, sizeof text, "%u.%u.%u.%u:%u", a.ip & 0xFF, (a.ip >> 8) & 0xFF, (a.ip >> 16) & 0xFF,
                  a.ip >> 24, a.port);
    return text;
}

// The LAN's broadcast addresses: 255.255.255.255, and each of the machine's IPv4 addresses' x.y.z.255. A socket bound
// to every address sends 255.255.255.255 out of one adapter only, where dpnet.dll queries from every adapter; a
// broadcast to each address's subnet goes out of that adapter. (The subnets' masks are not known through the
// sockets the game links, wsock32's: /24 is assumed. Under a wider mask x.y.z.255 is an ordinary address of the
// subnet, and the query to it goes unanswered.)
std::vector<Address> BroadcastTargets()
{
    std::vector<Address> targets;
    Address all;
    all.ip = 0xFFFFFFFFu;
    all.port = kDefaultPort;
    targets.push_back(all);
    char name[256];
    if (gethostname(name, sizeof name) != 0)
        return targets;
    name[sizeof name - 1] = 0;
    const hostent *host = gethostbyname(name);
    if (!host || host->h_addrtype != AF_INET || host->h_length != 4)
        return targets;
    for (char **entry = host->h_addr_list; *entry; ++entry) {
        uint32_t ip;
        std::memcpy(&ip, *entry, 4);
        if ((ip & 0xFF) == 127)
            continue;
        Address subnet;
        subnet.ip = (ip & 0x00FFFFFFu) | 0xFF000000u;   // (in_addr order: a.b.c in the low bytes)
        subnet.port = kDefaultPort;
        bool known = false;
        for (const Address &t : targets)
            known = known || t == subnet;
        if (!known)
            targets.push_back(subnet);
    }
    return targets;
}

// ---- the engine ------------------------------------------------------------------------------------------------------

enum class Side { Client, Server };

// An event for the game, delivered by Poll on its thread: dropped if its side's session has ended since, or if the
// game's role does not take that side's events (as DirectPlay's handlers, net/transport_dplay8_setup.cpp).
struct Event {
    Side side;
    uint32_t generation;
    std::function<void(C_NetGame &)> run;
};

// A client of the server ([MC-DPL8CS] 3.2: indicated to the game, accepted, then a player).
struct Client {
    enum class State { Indicating, Accepted, Player };
    uint32_t link = 0;
    State state = State::Indicating;
    uint32_t dpnid = 0;
    void *context = nullptr;
    std::wstring name;
    uint32_t address = 0;
};

// A discovery query in progress.
struct Enumeration {
    uint32_t handle = 0;
    void *context = nullptr;
    std::vector<Address> targets;                   // the server, or the LAN's broadcasts
    bool broadcast = false;
    uint16_t key = 0;
    uint64_t sentAt = 0;
    uint64_t nextSend = 0;                          // broadcast: again then
    uint64_t until = 0;                             // a server's: answers taken until then
    std::vector<uint8_t> query;
};

class Engine : public dp8::EndpointHandler {
public:
    static Engine &Get()
    {
        // (Never destroyed: the worker thread runs until the process ends.)
        static Engine *engine = new Engine;
        return *engine;
    }

    std::recursive_mutex lock;

    // ---- the server ----
    long OpenHost(int port, const char **error);
    long StartHost(C_NetGame &net, const wchar_t *sessionName, const char **error);
    bool HostOpen() const { return m_hostOpen; }
    void CloseHost();
    long Disconnect(ConnectionId connection);
    bool HostConnectionInfo(ConnectionId connection, ConnectionInfo *info);
    long SendTo(ConnectionId connection, const void *data, uint32_t size, SendMode mode);

    // ---- the client ----
    long OpenClient();
    bool ClientOpen() const { return m_clientOpen; }
    void CancelClient();
    void SetPlayerName(const wchar_t *name) { m_playerName = ToUtf16(name); }
    long Connect(const HostAddress &server, const void *request, uint32_t size);
    bool ServerConnectionInfo(ConnectionInfo *info);
    long SendToServer(const void *data, uint32_t size, SendMode mode);
    void CloseClient();
    long Query(const HostAddress *server, int request, void *context, uint32_t *operation);

    void Poll(C_NetGame &net);

private:
    Engine();

    void Run();
    void Queue(Side side, std::function<void(C_NetGame &)> run)
    {
        m_events.push_back({side, side == Side::Client ? m_clientGeneration : m_serverGeneration, std::move(run)});
    }
    bool IsHost(const Endpoint &ep) const { return &ep == &m_host; }
    void Wait(Endpoint &ep, uint32_t ms);

    // EndpointHandler
    bool OnAccept(Endpoint &ep, const Address &from) override;
    void OnEstablished(Endpoint &ep, Link &link) override;
    void OnMessage(Endpoint &ep, Link &link, const uint8_t *data, size_t size, uint8_t command) override;
    void OnClosed(Endpoint &ep, Link &link, bool graceful) override;
    void OnEnumQuery(Endpoint &ep, const Address &from, uint16_t key, const uint8_t *guid, const uint8_t *data,
                     size_t size) override;
    void OnEnumResponse(Endpoint &ep, const Address &from, uint16_t key, const uint8_t *data, size_t size) override;

    // the server's
    void ServerCore(Link &link, const uint8_t *data, size_t size);
    void ConnectInfo(Link &link, const uint8_t *body, size_t size);
    void Refuse(Link &link, long result, const uint8_t *reply, uint32_t replySize);
    void Answered(uint32_t generation, uint32_t linkId, long hr, uint8_t reply, void *context);
    void Terminate(Link &link);
    uint32_t NewDpnid();
    Client *FindClient(uint32_t linkId);
    Client *FindPlayer(ConnectionId dpnid);
    // the client's
    void ClientCore(Link &link, const uint8_t *data, size_t size);
    void SendConnectInfo(Link &link);
    void EndClientLink(long result);
    void SendEnumeration(Enumeration &e, uint64_t now);

    static void Trace(void *context, bool outgoing, const Address &peer, const uint8_t *data, size_t size);

    struct TraceSide {
        Engine *engine;
        const char *name;
    };

    std::deque<Event> m_events;
    FILE *m_trace = nullptr;
    uint64_t m_traceStart = 0;
    TraceSide m_hostTrace = {this, "host"};
    TraceSide m_clientTrace = {this, "client"};

    // the server
    Endpoint m_host;
    bool m_hostOpen = false;
    bool m_hostStarted = false;
    uint32_t m_serverGeneration = 1;
    std::vector<uint8_t> m_sessionName;             // UTF-16LE, terminated
    GUID m_instance = {};
    uint32_t m_nameTableVersion = 0;
    uint32_t m_nextIndex = 0;
    uint32_t m_serverDpnid = 0;
    std::map<uint32_t, Client> m_clients;           // by link id
    struct RecentQuery {
        uint16_t port;
        std::vector<uint8_t> payload;
        uint64_t at;
    };
    std::vector<RecentQuery> m_recentQueries;       // the enumeration's bursts (kEnumBurstMs)

    // the client
    Endpoint m_client;
    bool m_clientOpen = false;
    uint32_t m_clientGeneration = 1;
    std::vector<uint8_t> m_playerName;              // UTF-16LE, terminated
    std::vector<uint8_t> m_request;
    uint32_t m_serverLink = 0;                      // the link to the server (0: none)
    bool m_connected = false;                       // SEND_CONNECT_INFO received: in the session
    bool m_ended = false;                           // the session's end told to the game
    std::vector<Enumeration> m_enumerations;
    uint32_t m_nextEnumeration = 1;
};

Engine::Engine() : m_host(*this), m_client(*this)
{
    WSADATA data;                                   // (Winsock 2.2; nothing to start elsewhere)
    WSAStartup(0x0202, &data);
    if (const char *path = std::getenv("HD2_NET_TRACE")) {
        m_trace = std::fopen(path, "a");
        m_traceStart = dp8::Now();
        if (m_trace) {
            m_host.SetTrace(&Engine::Trace, &m_hostTrace);
            m_client.SetTrace(&Engine::Trace, &m_clientTrace);
        }
    }
    std::thread([this] { Run(); }).detach();
}

void Engine::Trace(void *context, bool outgoing, const Address &peer, const uint8_t *data, size_t size)
{
    const auto *side = static_cast<const TraceSide *>(context);
    Engine *engine = side->engine;
    std::string hex;
    hex.reserve(size * 2);
    static const char digits[] = "0123456789abcdef";
    for (size_t i = 0; i < size; ++i) {
        hex.push_back(digits[data[i] >> 4]);
        hex.push_back(digits[data[i] & 15]);
    }
    std::fprintf(engine->m_trace, "{\"t\": %.3f, \"ep\": \"%s\", \"d\": \"%s\", \"peer\": \"%s\", \"hex\": \"%s\"}\n",
                 (dp8::Now() - engine->m_traceStart) / 1000.0, side->name,
                 outgoing ? "out" : "in", AddressText(peer).c_str(), hex.c_str());
    std::fflush(engine->m_trace);
}

void Engine::Run()
{
    for (;;) {
        {
            std::lock_guard<std::recursive_mutex> hold(lock);
            const uint64_t now = dp8::Now();
            m_host.ReceiveAll();
            m_host.Tick();
            m_client.ReceiveAll();
            m_client.Tick();
            for (auto it = m_enumerations.begin(); it != m_enumerations.end();) {
                if (!it->broadcast && now >= it->until) {
                    it = m_enumerations.erase(it);
                    continue;
                }
                if (it->broadcast && now >= it->nextSend)
                    SendEnumeration(*it, now);
                ++it;
            }
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(4));
    }
}

// The endpoint's links given up to `ms` to close (the worker thread runs them meanwhile; the lock is not held).
void Engine::Wait(Endpoint &ep, uint32_t ms)
{
    const uint64_t until = dp8::Now() + ms;
    for (;;) {
        {
            std::lock_guard<std::recursive_mutex> hold(lock);
            if (ep.Links().empty() || dp8::Now() >= until)
                return;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }
}

void Engine::Poll(C_NetGame &net)
{
    std::deque<Event> events;
    uint32_t clientGeneration, serverGeneration;
    {
        std::lock_guard<std::recursive_mutex> hold(lock);
        events.swap(m_events);
        clientGeneration = m_clientGeneration;
        serverGeneration = m_serverGeneration;
    }
    for (Event &e : events) {
        if (e.side == Side::Client) {
            if (e.generation != clientGeneration || g_gameRole == GAME_ROLE_LOCAL)
                continue;
        } else {
            if (e.generation != serverGeneration || !(g_gameRole & GAME_ROLE_SERVER))
                continue;
        }
        e.run(net);
    }
}

// ---- the server ------------------------------------------------------------------------------------------------------

long Engine::OpenHost(int port, const char **error)
{
    std::lock_guard<std::recursive_mutex> hold(lock);
    m_host.Close();
    ++m_serverGeneration;
    m_clients.clear();
    m_hostStarted = false;
    m_host.SetListening(false);
    if (!m_host.Open(static_cast<uint16_t>(port ? port : kDefaultPort), false)) {
        *error = "Can't initialize server";
        return DPNERR_GENERIC;
    }
    m_hostOpen = true;
    return 0;
}

long Engine::StartHost(C_NetGame &net, const wchar_t *sessionName, const char **)
{
    uint32_t own;
    {
        std::lock_guard<std::recursive_mutex> hold(lock);
        m_sessionName = ToUtf16(sessionName);
        m_instance = RandomGuid();
        // The name table ([MC-DPL8CS] 2.2.7): the all-players group, then the server's player, then the clients.
        m_nameTableVersion = 1;
        m_nextIndex = 1;
        NewDpnid();
        m_serverDpnid = own = NewDpnid();
        m_hostStarted = true;
        m_host.SetListening(true);
    }
    // The server's own player, at once (DirectPlay's Host indicates it before returning; C_NetGame::Host reads its
    // slot next).
    if (g_gameRole & GAME_ROLE_SERVER)
        net.OnOwnPlayerJoined(own);
    return 0;
}

uint32_t Engine::NewDpnid()
{
    const uint32_t index = m_nextIndex++;
    const uint32_t version = m_nameTableVersion++;
    return ((version << 20) | (index & 0xFFFFF)) ^ m_instance.Data1;
}

void Engine::Terminate(Link &link)
{
    std::vector<uint8_t> b;
    Put32(b, DN_MSG_INTERNAL_TERMINATE_SESSION);
    Put32(b, 0);
    Put32(b, 0);
    m_host.Send(link, b.data(), b.size(), dp8::PACKET_COMMAND_RELIABLE | dp8::PACKET_COMMAND_USER_1);
    m_host.Disconnect(link);
}

void Engine::CloseHost()
{
    {
        std::lock_guard<std::recursive_mutex> hold(lock);
        if (!m_hostOpen)
            return;
        m_host.SetListening(false);
        m_hostStarted = false;
        ++m_serverGeneration;                       // what is queued for the game is dropped
        for (const auto &link : m_host.Links()) {
            if (link->GetState() == Link::State::Established)
                Terminate(*link);
            else
                m_host.HardDisconnect(*link);
        }
    }
    Wait(m_host, kCloseWaitMs);
    std::lock_guard<std::recursive_mutex> hold(lock);
    m_host.Close();
    m_clients.clear();
    m_hostOpen = false;
}

Client *Engine::FindClient(uint32_t linkId)
{
    auto it = m_clients.find(linkId);
    return it == m_clients.end() ? nullptr : &it->second;
}

Client *Engine::FindPlayer(ConnectionId dpnid)
{
    for (auto &entry : m_clients) {
        if (entry.second.dpnid == dpnid && entry.second.state == Client::State::Player)
            return &entry.second;
    }
    return nullptr;
}

long Engine::Disconnect(ConnectionId connection)
{
    std::lock_guard<std::recursive_mutex> hold(lock);
    Client *client = FindPlayer(connection);
    Link *link = client ? m_host.Find(client->link) : nullptr;
    if (!link)
        return DPNERR_INVALIDPLAYER;
    // DestroyClient: the client told the session is over, the connection closed; the player leaves when it is.
    Terminate(*link);
    return 0;
}

bool Engine::HostConnectionInfo(ConnectionId connection, ConnectionInfo *info)
{
    std::lock_guard<std::recursive_mutex> hold(lock);
    Client *client = FindPlayer(connection);
    Link *link = client ? m_host.Find(client->link) : nullptr;
    if (!link)
        return false;
    info->roundTripMs = link->RoundTrip();
    info->bytesSentReliable = link->bytesSentReliable;
    info->bytesSentUnreliable = link->bytesSentUnreliable;
    info->bytesReceivedReliable = link->bytesReceivedReliable;
    info->bytesReceivedUnreliable = link->bytesReceivedUnreliable;
    return true;
}

long Engine::SendTo(ConnectionId connection, const void *data, uint32_t size, SendMode mode)
{
    std::lock_guard<std::recursive_mutex> hold(lock);
    Client *client = FindPlayer(connection);
    Link *link = client ? m_host.Find(client->link) : nullptr;
    if (!link)
        return DPNERR_INVALIDPLAYER;
    // DN_SEND_DATA ([MC-DPL8CS] 2.2.3.1): the application's bytes, no USER bit.
    const uint8_t command = mode == SendMode::Reliable ? dp8::PACKET_COMMAND_RELIABLE : 0;
    return m_host.Send(*link, data, size, command) ? DPNSUCCESS_PENDING : DPNERR_NOCONNECTION;
}

bool Engine::OnAccept(Endpoint &ep, const Address &)
{
    return IsHost(ep) && m_hostStarted;
}

void Engine::ServerCore(Link &link, const uint8_t *data, size_t size)
{
    if (size < 4)
        return;
    const uint32_t type = Get32(data);
    switch (type) {
    case DN_MSG_INTERNAL_PLAYER_CONNECT_INFO:
        ConnectInfo(link, data + 4, size - 4);
        break;
    case DN_MSG_INTERNAL_ACK_CONNECT_INFO: {
        Client *client = FindClient(link.Id());
        if (!client || client->state != Client::State::Accepted)
            break;
        // The client has the session: a player ([MC-DPL8CS] 3.2.5.3: CREATE_PLAYER indicated).
        client->state = Client::State::Player;
        const uint32_t dpnid = client->dpnid;
        void *context = client->context;
        std::wstring name = client->name;
        Queue(Side::Server, [dpnid, context, name](C_NetGame &net) { net.OnPlayerJoined(dpnid, context, name.c_str()); });
        break;
    }
    default:
        // Nothing else a client sends in a client/server session concerns the game (name changes, completions).
        break;
    }
}

void Engine::Refuse(Link &link, long result, const uint8_t *reply, uint32_t replySize)
{
    // DN_CONNECT_FAILED ([MC-DPL8CS] 2.2.1.3), then the connection closed.
    std::vector<uint8_t> b;
    Put32(b, DN_MSG_INTERNAL_CONNECT_FAILED);
    Put32(b, static_cast<uint32_t>(result));
    Put32(b, replySize ? 12 : 0);
    Put32(b, replySize);
    b.insert(b.end(), reply, reply + replySize);
    m_host.Send(link, b.data(), b.size(), dp8::PACKET_COMMAND_RELIABLE | dp8::PACKET_COMMAND_USER_1);
    m_host.Disconnect(link);
}

void Engine::ConnectInfo(Link &link, const uint8_t *body, size_t size)
{
    if (FindClient(link.Id()))
        return;                                     // (a second one)
    // DN_INTERNAL_MESSAGE_PLAYER_CONNECT_INFO(_EX) ([MC-DPL8CS] 2.2.1.1, 2.2.1.2): after dwPacketType, 12 dwords
    // and the two GUIDs.
    if (size < 48 + 32) {
        Refuse(link, DPNERR_GENERIC, nullptr, 0);
        return;
    }
    const uint32_t flags = Get32(body);
    const uint8_t *instance = body + 48;
    const uint8_t *application = body + 64;
    static const uint8_t zeros[16] = {};
    if (!(flags & DN_OBJECT_TYPE_CLIENT)) {
        Refuse(link, DPNERR_INVALIDINTERFACE, nullptr, 0);
        return;
    }
    if (std::memcmp(instance, zeros, 16) != 0 && !SameGuid(instance, m_instance)) {
        Refuse(link, DPNERR_INVALIDINSTANCE, nullptr, 0);
        return;
    }
    if (!SameGuid(application, g_netApplicationGuid)) {
        Refuse(link, DPNERR_INVALIDAPPLICATION, nullptr, 0);
        return;
    }
    const uint8_t *name = nullptr, *connectData = nullptr;
    if (!Field(body, size, Get32(body + 8), Get32(body + 12), &name) ||
        !Field(body, size, Get32(body + 32), Get32(body + 36), &connectData)) {
        Refuse(link, DPNERR_GENERIC, nullptr, 0);
        return;
    }
    Client client;
    client.link = link.Id();
    client.state = Client::State::Indicating;
    client.name = name ? FromUtf16(name, Get32(body + 12)) : std::wstring();
    client.address = link.Peer().ip;
    m_clients[link.Id()] = client;
    // INDICATE_CONNECT: the game asked on its thread; the answer sent from there (Answered).
    std::vector<uint8_t> request;
    if (connectData)
        request.assign(connectData, connectData + Get32(body + 36));
    const uint32_t linkId = link.Id();
    const uint32_t address = client.address;
    const uint32_t generation = m_serverGeneration;
    Queue(Side::Server, [this, request, linkId, address, generation](C_NetGame &net) {
        uint8_t reply = 0;
        void *context = nullptr;
        const long hr = net.OnConnectRequest(request.empty() ? nullptr : request.data(),
                                             static_cast<uint32_t>(request.size()), {&address, ReadAddress}, &reply,
                                             &context);
        Answered(generation, linkId, hr, reply, context);
        // (Still a slot of the game's if the client went meanwhile: freed.)
        if (hr >= 0) {
            std::lock_guard<std::recursive_mutex> hold(lock);
            if (generation == m_serverGeneration && FindClient(linkId))
                return;
        } else {
            return;
        }
        net.OnConnectAborted(context);
    });
}

void Engine::Answered(uint32_t generation, uint32_t linkId, long hr, uint8_t reply, void *context)
{
    std::lock_guard<std::recursive_mutex> hold(lock);
    if (generation != m_serverGeneration)
        return;
    Client *client = FindClient(linkId);
    Link *link = m_host.Find(linkId);
    if (!client || !link || link->GetState() != Link::State::Established) {
        m_clients.erase(linkId);
        return;
    }
    if (hr < 0) {
        m_clients.erase(linkId);
        Refuse(*link, DPNERR_HOSTREJECTEDCONNECTION, &reply, 1);
        return;
    }
    client->state = Client::State::Accepted;
    client->context = context;
    client->dpnid = NewDpnid();

    // DN_SEND_CONNECT_INFO ([MC-DPL8CS] 2.2.1.4): the application description, the client's DPNID, the name table's
    // two entries (the server's player, the client's), then the variable fields (the client's name, the session's
    // name, the reply).
    constexpr uint32_t kFixed = 4 + 4 + kApplicationDescSize + 5 * 4;   // after dwPacketType
    constexpr uint32_t kEntry = 12 * 4;
    std::vector<uint8_t> name = ToUtf16(client->name.c_str());
    const uint32_t nameOffset = kFixed + 2 * kEntry;
    const uint32_t sessionNameOffset = nameOffset + static_cast<uint32_t>(name.size());
    const uint32_t replyOffset = sessionNameOffset + static_cast<uint32_t>(m_sessionName.size());
    uint32_t players = 1;
    for (const auto &entry : m_clients)
        players += entry.second.state != Client::State::Indicating ? 1 : 0;

    std::vector<uint8_t> b;
    Put32(b, DN_MSG_INTERNAL_SEND_CONNECT_INFO);
    Put32(b, replyOffset);
    Put32(b, 1);
    Put32(b, kApplicationDescSize);
    Put32(b, DPNSESSION_CLIENT_SERVER | DPNSESSION_NODPNSVR);
    Put32(b, 0);                                    // dwMaxPlayers: not limited here (the game refuses a full server)
    Put32(b, players);
    Put32(b, sessionNameOffset);
    Put32(b, static_cast<uint32_t>(m_sessionName.size()));
    Put32(b, 0);
    Put32(b, 0);                                    // no password
    Put32(b, 0);
    Put32(b, 0);                                    // no reserved data
    Put32(b, 0);
    Put32(b, 0);                                    // no application reserved data
    PutGuid(b, m_instance);
    PutGuid(b, g_netApplicationGuid);
    Put32(b, client->dpnid);
    Put32(b, m_nameTableVersion - 1);
    Put32(b, 0);
    Put32(b, 2);                                    // the entries
    Put32(b, 0);                                    // no memberships
    // the server's player
    Put32(b, m_serverDpnid);
    Put32(b, 0);
    Put32(b, NAMETABLE_ENTRY_FLAG_HOST | NAMETABLE_ENTRY_FLAG_SERVER);
    Put32(b, 2);                                    // its version
    Put32(b, 0);
    Put32(b, DNET_VERSION);
    for (int i = 0; i < 6; ++i)
        Put32(b, 0);                                // no name, data or URL
    // the client's
    Put32(b, client->dpnid);
    Put32(b, 0);
    Put32(b, NAMETABLE_ENTRY_FLAG_CLIENT);
    Put32(b, m_nameTableVersion - 1);
    Put32(b, 0);
    Put32(b, DNET_VERSION);
    Put32(b, nameOffset);
    Put32(b, static_cast<uint32_t>(name.size()));
    for (int i = 0; i < 4; ++i)
        Put32(b, 0);
    b.insert(b.end(), name.begin(), name.end());
    b.insert(b.end(), m_sessionName.begin(), m_sessionName.end());
    b.push_back(reply);
    m_host.Send(*link, b.data(), b.size(), dp8::PACKET_COMMAND_RELIABLE | dp8::PACKET_COMMAND_USER_1);
}

// ---- the client ------------------------------------------------------------------------------------------------------

long Engine::OpenClient()
{
    std::lock_guard<std::recursive_mutex> hold(lock);
    if (m_clientOpen)
        return 0;
    if (!m_client.Open(0, true))
        return DPNERR_GENERIC;
    ++m_clientGeneration;
    m_clientOpen = true;
    m_serverLink = 0;
    m_connected = false;
    m_ended = false;
    return 0;
}

void Engine::CancelClient()
{
    std::lock_guard<std::recursive_mutex> hold(lock);
    m_enumerations.clear();
    // A connection being made given up (DirectPlay's CancelAsyncOperation of everything).
    if (Link *link = m_serverLink && !m_connected ? m_client.Find(m_serverLink) : nullptr) {
        m_serverLink = 0;
        m_client.HardDisconnect(*link);
    }
}

long Engine::Connect(const HostAddress &server, const void *request, uint32_t size)
{
    std::lock_guard<std::recursive_mutex> hold(lock);
    if (!m_clientOpen)
        return DPNERR_GENERIC;
    // A socket of its own (a new port: nothing of an earlier connection to that server mixed in).
    m_enumerations.clear();
    m_client.Close();
    if (!m_client.Open(0, true)) {
        m_clientOpen = false;
        return DPNERR_GENERIC;
    }
    ++m_clientGeneration;
    m_request.assign(static_cast<const uint8_t *>(request), static_cast<const uint8_t *>(request) + size);
    m_connected = false;
    m_ended = false;
    Address to;
    to.ip = server.address;
    to.port = static_cast<uint16_t>(server.port);
    m_serverLink = m_client.Connect(to)->Id();
    return DPNSUCCESS_PENDING;
}

void Engine::SendConnectInfo(Link &link)
{
    // DN_INTERNAL_MESSAGE_PLAYER_CONNECT_INFO_EX ([MC-DPL8CS] 2.2.1.2): a client of DirectX 9; any instance of the
    // game's application; the join request as the connect data; the player's name.
    constexpr uint32_t kFixed = 12 * 4 + 32 + 2 * 4;   // after dwPacketType
    const uint32_t dataOffset = kFixed;
    const uint32_t nameOffset = dataOffset + static_cast<uint32_t>(m_request.size());
    std::vector<uint8_t> b;
    Put32(b, DN_MSG_INTERNAL_PLAYER_CONNECT_INFO);
    Put32(b, DN_OBJECT_TYPE_CLIENT);
    Put32(b, DNET_VERSION);
    Put32(b, m_playerName.size() > 2 ? nameOffset : 0);
    Put32(b, m_playerName.size() > 2 ? static_cast<uint32_t>(m_playerName.size()) : 0);
    Put32(b, 0);
    Put32(b, 0);                                    // no player data
    Put32(b, 0);
    Put32(b, 0);                                    // no password
    Put32(b, m_request.empty() ? 0 : dataOffset);
    Put32(b, static_cast<uint32_t>(m_request.size()));
    Put32(b, 0);
    Put32(b, 0);                                    // no URL
    b.resize(b.size() + 16, 0);                     // guidInstance: any
    PutGuid(b, g_netApplicationGuid);
    Put32(b, 0);
    Put32(b, 0);                                    // no alternate addresses
    b.insert(b.end(), m_request.begin(), m_request.end());
    if (m_playerName.size() > 2)
        b.insert(b.end(), m_playerName.begin(), m_playerName.end());
    m_client.Send(link, b.data(), b.size(), dp8::PACKET_COMMAND_RELIABLE | dp8::PACKET_COMMAND_USER_1);
}

void Engine::ClientCore(Link &link, const uint8_t *data, size_t size)
{
    if (size < 4 || link.Id() != m_serverLink)
        return;
    const uint32_t type = Get32(data);
    const uint8_t *body = data + 4;
    const size_t bodySize = size - 4;
    switch (type) {
    case DN_MSG_INTERNAL_SEND_CONNECT_INFO: {
        if (m_connected || bodySize < 8)
            return;
        const uint8_t *reply = nullptr;
        const uint32_t replySize = Get32(body + 4);
        if (!Field(body, bodySize, Get32(body), replySize, &reply))
            return;
        m_connected = true;
        std::vector<uint8_t> b;
        Put32(b, DN_MSG_INTERNAL_ACK_CONNECT_INFO);
        m_client.Send(link, b.data(), b.size(), dp8::PACKET_COMMAND_RELIABLE | dp8::PACKET_COMMAND_USER_1);
        std::vector<uint8_t> copy(reply, reply + (reply ? replySize : 0));
        Queue(Side::Client, [copy](C_NetGame &net) {
            static const uint8_t none = 0;
            net.OnConnectComplete(0, copy.empty() ? &none : copy.data(), static_cast<uint32_t>(copy.size()));
        });
        break;
    }
    case DN_MSG_INTERNAL_CONNECT_FAILED: {
        if (m_connected || bodySize < 12)
            return;
        const long result = static_cast<long>(Get32(body));
        const uint8_t *reply = nullptr;
        const uint32_t replySize = Get32(body + 8);
        if (!Field(body, bodySize, Get32(body + 4), replySize, &reply))
            return;
        std::vector<uint8_t> copy(reply, reply + (reply ? replySize : 0));
        m_ended = true;
        Queue(Side::Client, [result, copy](C_NetGame &net) {
            net.OnConnectComplete(result, copy.empty() ? nullptr : copy.data(), static_cast<uint32_t>(copy.size()));
        });
        m_client.Disconnect(link);
        break;
    }
    case DN_MSG_INTERNAL_TERMINATE_SESSION:
        if (!m_connected || m_ended)
            return;
        m_ended = true;
        Queue(Side::Client, [](C_NetGame &net) { net.OnSessionTerminated(); });
        m_client.Disconnect(link);
        break;
    default:
        break;
    }
}

void Engine::EndClientLink(long result)
{
    // The connection to the server gone without the session's word: lost.
    m_serverLink = 0;
    if (m_ended)
        return;
    m_ended = true;
    if (m_connected)
        Queue(Side::Client, [](C_NetGame &net) { net.OnSessionTerminated(); });
    else
        Queue(Side::Client, [result](C_NetGame &net) { net.OnConnectComplete(result, nullptr, 0); });
}

bool Engine::ServerConnectionInfo(ConnectionInfo *info)
{
    std::lock_guard<std::recursive_mutex> hold(lock);
    Link *link = m_serverLink ? m_client.Find(m_serverLink) : nullptr;
    if (!link)
        return false;
    info->roundTripMs = link->RoundTrip();
    info->bytesSentReliable = link->bytesSentReliable;
    info->bytesSentUnreliable = link->bytesSentUnreliable;
    info->bytesReceivedReliable = link->bytesReceivedReliable;
    info->bytesReceivedUnreliable = link->bytesReceivedUnreliable;
    return true;
}

long Engine::SendToServer(const void *data, uint32_t size, SendMode mode)
{
    std::lock_guard<std::recursive_mutex> hold(lock);
    Link *link = m_serverLink && m_connected ? m_client.Find(m_serverLink) : nullptr;
    if (!link)
        return DPNERR_NOCONNECTION;
    const uint8_t command = mode == SendMode::Reliable ? dp8::PACKET_COMMAND_RELIABLE : 0;
    return m_client.Send(*link, data, size, command) ? DPNSUCCESS_PENDING : DPNERR_NOCONNECTION;
}

void Engine::CloseClient()
{
    {
        std::lock_guard<std::recursive_mutex> hold(lock);
        if (!m_clientOpen)
            return;
        m_enumerations.clear();
        ++m_clientGeneration;
        // Leaving: the connection closed (a client/server session's client says nothing more, [MC-DPL8CS] 3.1.4.3).
        for (const auto &link : m_client.Links()) {
            if (link->GetState() == Link::State::Established)
                m_client.Disconnect(*link);
            else
                m_client.HardDisconnect(*link);
        }
        m_serverLink = 0;
        m_ended = true;
    }
    Wait(m_client, kCloseWaitMs);
    std::lock_guard<std::recursive_mutex> hold(lock);
    m_client.Close();
    m_clientOpen = false;
    m_connected = false;
}

// ---- the discovery ([MC-DPLHP]) ------------------------------------------------------------------------------------

void Engine::SendEnumeration(Enumeration &e, uint64_t now)
{
    e.sentAt = now;
    e.nextSend = now + kEnumRetryMs;
    for (const Address &target : e.targets)
        m_client.SendRaw(target, e.query.data(), e.query.size());
}

long Engine::Query(const HostAddress *server, int request, void *context, uint32_t *operation)
{
    std::lock_guard<std::recursive_mutex> hold(lock);
    if (!m_clientOpen && OpenClient() < 0)
        return DPNERR_GENERIC;
    Enumeration e;
    e.handle = m_nextEnumeration++;
    e.context = context;
    e.broadcast = server == nullptr;
    if (server) {
        Address target;
        target.ip = server->address;
        target.port = static_cast<uint16_t>(server->port);
        e.targets.push_back(target);
    } else {
        e.targets = BroadcastTargets();
    }
    e.key = static_cast<uint16_t>(dp8::Random32());
    // EnumQuery ([MC-DPLHP] 2.2.1): the game's application asked for, its 4 bytes.
    e.query.push_back(0);
    e.query.push_back(dp8::kEnumQuery);
    Put16(e.query, e.key);
    e.query.push_back(0x01);
    PutGuid(e.query, g_netApplicationGuid);
    Put32(e.query, static_cast<uint32_t>(request));
    const uint64_t now = dp8::Now();
    e.until = now + kEnumServerTimeoutMs;
    SendEnumeration(e, now);
    m_enumerations.push_back(std::move(e));
    *operation = m_enumerations.back().handle;
    return DPNSUCCESS_PENDING;
}

void Engine::OnEnumQuery(Endpoint &ep, const Address &from, uint16_t key, const uint8_t *guid, const uint8_t *data,
                         size_t size)
{
    if (!IsHost(ep) || !m_hostStarted || (guid && !SameGuid(guid, g_netApplicationGuid)))
        return;
    const uint64_t now = dp8::Now();
    std::vector<uint8_t> payload(data, data + size);
    for (auto it = m_recentQueries.begin(); it != m_recentQueries.end();) {
        if (now - it->at >= kEnumBurstMs) {
            it = m_recentQueries.erase(it);
            continue;
        }
        if (it->port == from.port && it->payload == payload)
            return;                                 // (the same query from another of the client's adapters)
        ++it;
    }
    m_recentQueries.push_back({from.port, payload, now});
    // ENUM_HOSTS_QUERY: the game's answer made on its thread; the EnumResponse sent from there.
    std::vector<uint8_t> request(data, data + size);
    const uint32_t generation = m_serverGeneration;
    Queue(Side::Server, [this, request, from, key, generation](C_NetGame &net) {
        void *response = nullptr;
        uint32_t responseSize = 0;
        const long hr = net.OnHostsQuery(request.empty() ? nullptr : request.data(),
                                         static_cast<uint32_t>(request.size()), &response, &responseSize);
        if (hr < 0)
            return;
        {
            std::lock_guard<std::recursive_mutex> hold(lock);
            if (generation == m_serverGeneration && m_hostStarted) {
                // EnumResponse ([MC-DPLHP] 2.2.2): offsets from the ReplyOffset field (the message's 5th byte).
                constexpr uint32_t kFixed = 8 + kApplicationDescSize;
                uint32_t players = 1;
                for (const auto &entry : m_clients)
                    players += entry.second.state == Client::State::Player ? 1 : 0;
                const uint32_t nameOffset = kFixed;
                const uint32_t replyOffset = nameOffset + static_cast<uint32_t>(m_sessionName.size());
                std::vector<uint8_t> b;
                b.push_back(0);
                b.push_back(dp8::kEnumResponse);
                Put16(b, key);
                Put32(b, responseSize ? replyOffset : 0);
                Put32(b, responseSize);
                Put32(b, kApplicationDescSize);
                Put32(b, DPNSESSION_CLIENT_SERVER | DPNSESSION_NODPNSVR);
                Put32(b, 0);
                Put32(b, players);
                Put32(b, nameOffset);
                Put32(b, static_cast<uint32_t>(m_sessionName.size()));
                for (int i = 0; i < 6; ++i)
                    Put32(b, 0);                    // no password, reserved data, application reserved data
                PutGuid(b, m_instance);
                PutGuid(b, g_netApplicationGuid);
                b.insert(b.end(), m_sessionName.begin(), m_sessionName.end());
                const auto *bytes = static_cast<const uint8_t *>(response);
                b.insert(b.end(), bytes, bytes + responseSize);
                m_host.SendRaw(from, b.data(), b.size());
            }
        }
        operator delete(response);
    });
}

void Engine::OnEnumResponse(Endpoint &ep, const Address &from, uint16_t key, const uint8_t *data, size_t size)
{
    if (IsHost(ep))
        return;
    const Enumeration *e = nullptr;
    for (const Enumeration &candidate : m_enumerations) {
        if (candidate.key == key)
            e = &candidate;
    }
    if (!e || size < 8 + kApplicationDescSize || Get32(data + 8) != kApplicationDescSize)
        return;
    const uint8_t *reply = nullptr, *name = nullptr;
    if (!Field(data, size, Get32(data), Get32(data + 4), &reply) ||
        !Field(data, size, Get32(data + 24), Get32(data + 28), &name))
        return;
    // (From ReplyOffset: ResponseSize, ApplicationDescSize, Flags, MaxPlayers, CurrentPlayers, SessionNameOffset +24.)
    std::wstring sessionName = name ? FromUtf16(name, Get32(data + 28)) : std::wstring();
    std::vector<uint8_t> answer(reply, reply + (reply ? Get32(data + 4) : 0));
    const uint32_t roundTrip = static_cast<uint32_t>(dp8::Now() - e->sentAt);
    void *context = e->context;
    const uint32_t address = from.ip;
    Queue(Side::Client, [sessionName, answer, roundTrip, context, address](C_NetGame &net) {
        if (!net.WantsHostAnswers())
            return;
        HostAnswer a;
        a.context = context;
        a.sessionName = sessionName.c_str();
        a.sender = {&address, ReadAddress};
        a.data = answer.empty() ? nullptr : answer.data();
        a.size = static_cast<uint32_t>(answer.size());
        a.roundTripMs = roundTrip;
        net.OnHostAnswer(a);
    });
}

// ---- the connections' events ----------------------------------------------------------------------------------------

void Engine::OnEstablished(Endpoint &ep, Link &link)
{
    if (!IsHost(ep) && link.Id() == m_serverLink)
        SendConnectInfo(link);
}

void Engine::OnMessage(Endpoint &ep, Link &link, const uint8_t *data, size_t size, uint8_t command)
{
    if (command & dp8::PACKET_COMMAND_USER_2) {
        // DirectPlay Voice: not carried. A client's voice connection refused as by a server hosting none.
        if (IsHost(ep) && size >= 1 && data[0] == DVMSGID_CONNECTREQUEST) {
            std::vector<uint8_t> b;
            b.push_back(DVMSGID_CONNECTREFUSE);
            Put32(b, DVERR_NOTHOSTING);
            b.push_back(1);
            b.push_back(0);
            Put32(b, 3);
            ep.Send(link, b.data(), b.size(), dp8::PACKET_COMMAND_RELIABLE | dp8::PACKET_COMMAND_USER_2);
        }
        return;
    }
    if (command & dp8::PACKET_COMMAND_USER_1) {
        if (IsHost(ep))
            ServerCore(link, data, size);
        else
            ClientCore(link, data, size);
        return;
    }
    // DN_SEND_DATA: the application's.
    std::vector<uint8_t> copy(data, data + size);
    if (IsHost(ep)) {
        Client *client = FindClient(link.Id());
        if (!client || client->state != Client::State::Player)
            return;
        const uint32_t dpnid = client->dpnid;
        void *context = client->context;
        Queue(Side::Server, [dpnid, context, copy](C_NetGame &net) {
            net.OnPlayerData(dpnid, context, copy.data(), static_cast<uint32_t>(copy.size()));
        });
    } else if (link.Id() == m_serverLink && m_connected) {
        Queue(Side::Client,
              [copy](C_NetGame &net) { net.OnServerData(copy.data(), static_cast<uint32_t>(copy.size())); });
    }
}

void Engine::OnClosed(Endpoint &ep, Link &link, bool)
{
    if (IsHost(ep)) {
        auto it = m_clients.find(link.Id());
        if (it == m_clients.end())
            return;
        const Client client = it->second;
        m_clients.erase(it);
        if (client.state == Client::State::Player) {
            const uint32_t dpnid = client.dpnid;
            Queue(Side::Server, [dpnid](C_NetGame &net) { net.OnPlayerLeft(dpnid); });
        } else if (client.state == Client::State::Accepted) {
            void *context = client.context;
            Queue(Side::Server, [context](C_NetGame &net) { net.OnConnectAborted(context); });
        }
        // (Indicating: the game's answer finds the client gone and frees the slot itself.)
        return;
    }
    if (link.Id() == m_serverLink)
        EndClientLink(DPNERR_NORESPONSE);
}

}  // namespace

// ---- net::NativeTransport -------------------------------------------------------------------------------------------

bool NativeTransport::Missing() const
{
    return false;
}

void NativeTransport::Startup()
{
    Engine::Get();
}

long NativeTransport::OpenHost(const void *, int port, PendingHost *host, const char **error)
{
    host->state = nullptr;
    const long hr = Engine::Get().OpenHost(port, error);
    if (hr >= 0)
        host->state = &Engine::Get();
    return hr;
}

void NativeTransport::ApplyHostSettings()
{
    // (The endpoints' timings are the game's: dp8::Timings.)
}

long NativeTransport::StartHost(const wchar_t *sessionName, PendingHost *host, const char **error)
{
    const long hr = Engine::Get().StartHost(m_net, sessionName, error);
    if (hr < 0) {
        Engine::Get().CloseHost();
        host->state = nullptr;
    }
    return hr;
}

void NativeTransport::FinishHost(PendingHost *host)
{
    host->state = nullptr;
}

bool NativeTransport::HostOpen() const
{
    return Engine::Get().HostOpen();
}

void NativeTransport::CloseHost()
{
    Engine::Get().CloseHost();
}

long NativeTransport::Disconnect(ConnectionId connection)
{
    return Engine::Get().Disconnect(connection);
}

void NativeTransport::GetConnectionInfo(ConnectionId connection, ConnectionInfo *info)
{
    Engine::Get().HostConnectionInfo(connection, info);
}

long NativeTransport::SendTo(ConnectionId connection, const void *data, uint32_t size, SendMode mode)
{
    return Engine::Get().SendTo(connection, data, size, mode);
}

long NativeTransport::OpenClient(const char **error)
{
    const long hr = Engine::Get().OpenClient();
    if (hr < 0)
        *error = "Client::Initialize failed";
    return hr;
}

bool NativeTransport::ClientOpen() const
{
    return Engine::Get().ClientOpen();
}

void NativeTransport::CancelClient()
{
    Engine::Get().CancelClient();
}

long NativeTransport::SetPlayerName(const wchar_t *name)
{
    std::lock_guard<std::recursive_mutex> hold(Engine::Get().lock);
    Engine::Get().SetPlayerName(name);
    return 0;
}

long NativeTransport::Connect(const HostAddress &server, const void *request, uint32_t size)
{
    return Engine::Get().Connect(server, request, size);
}

void NativeTransport::GetServerConnectionInfo(ConnectionInfo *info)
{
    Engine::Get().ServerConnectionInfo(info);
}

long NativeTransport::SendToServer(const void *data, uint32_t size, SendMode mode)
{
    return Engine::Get().SendToServer(data, size, mode);
}

void NativeTransport::CloseClient()
{
    Engine::Get().CloseClient();
}

void NativeTransport::Poll()
{
    Engine::Get().Poll(m_net);
}

// ---- net::NativeDiscovery -------------------------------------------------------------------------------------------

void NativeDiscovery::Startup()
{
    Engine::Get();
}

bool NativeDiscovery::Query(const HostAddress *server, int request, void *context, uint32_t *operation, long *result)
{
    *result = Engine::Get().Query(server, request, context, operation);
    return *result >= 0;
}

}  // namespace net

#endif  // NET_TRANSPORT_NATIVE
