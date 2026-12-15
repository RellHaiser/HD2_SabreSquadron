// The session transport's seam (work stream C; see net/transport.md): what the network game asks of the transport
// that runs its session (hosting, joining, the players' connections, kicks, pings) and of the LAN discovery, with no
// DirectPlay type in it. The 32-bit build's implementation is DirectPlay 8 through dpnet.dll
// (net/transport_dplay8*.cpp); a native DirectPlay 8 protocol and later GameNetworkingSockets go behind the same
// declarations.
//
// The game's data does not go through here: it travels over the game's own UDP transport (net/net_transport.h,
// C_NetTransport) on the session's port + 1. DirectPlay only carries the session. Voice (net/net_voice.cpp) stays
// outside the seam: it is handed DirectPlay's own objects (C_NetGame::m_server / m_client), as in the original.
//
// The transport's events go to C_NetGame's methods in the "session transport's events" block of net/net_game.h. A
// transport delivers them one at a time. DirectPlay 8 delivers them on its own worker threads, as the original did,
// and the handlers lock what they touch. A transport that is polled delivers them from Poll(), which the game calls
// on its own thread.
#pragma once

#include <cstdint>

class C_NetGame;

namespace net {

// A transport's id for a connection (DirectPlay: the player's DPNID; 0: none).
using ConnectionId = uint32_t;

// A machine on the network: its IPv4 address (a.b.c.d, `a` in the low byte, as in_addr) and its port.
struct HostAddress {
    uint32_t address;
    int port;
};

// A peer's address, read only when the game asks for it, at the point where the original read it (DirectPlay: the
// address object's "hostname" component).
struct PeerAddress {
    const void *handle;
    uint32_t (*read)(const void *handle);

    uint32_t Read() const { return read(handle); }
};

// The figures of a connection the game reads: the round trip and the bytes sent and received, reliable and not
// (DPN_CONNECTION_INFO's). Left as they were when the transport has no figures for the connection.
struct ConnectionInfo {
    uint32_t roundTripMs = 0;
    uint32_t bytesSentReliable = 0;
    uint32_t bytesSentUnreliable = 0;
    uint32_t bytesReceivedReliable = 0;
    uint32_t bytesReceivedUnreliable = 0;
};

enum class SendMode {
    Unreliable,
    Reliable,
};

// A host being set up: the transport's state between OpenHost and FinishHost, kept by the caller.
struct PendingHost {
    void *state = nullptr;
};

// A server's answer to a discovery query (LanDiscovery::Query), handed to C_NetGame::OnHostAnswer.
struct HostAnswer {
    void *context;                                  // the query's (the server pinged, or null: the LAN's)
    const wchar_t *sessionName;                     // UTF-16
    PeerAddress sender;
    const void *data;                               // the server's answer (C_NetGame::OnHostsQuery's)
    uint32_t size;
    uint32_t roundTripMs;
};

// The session transport of a network game (g_netGame's). Results are HRESULT-like: < 0 failed. Methods that fail
// name the failure in `*error` (the game's m_lastErrorText).
class Transport {
public:
    explicit Transport(C_NetGame &net) : m_net(net) {}

    // The transport cannot be used on this machine.
    bool Missing() const;
    // The system's start-up a host needs (DirectPlay: COM).
    void Startup();

    // ---- the host ----
    // Opened on the service provider's first device and `port` (0: the provider's own; DirectPlay: the provider's
    // GUID, a TCP/IP one takes the port).
    long OpenHost(const void *serviceProvider, int port, PendingHost *host, const char **error);
    // The session's timeouts set: 2 s to connect, retried for ever, kept alive after 4 s.
    void ApplyHostSettings();
    // The session made, named `sessionName` (on failure the host is closed).
    long StartHost(const wchar_t *sessionName, PendingHost *host, const char **error);
    // The host's set-up is over (its resources released).
    void FinishHost(PendingHost *host);
    // The host is open (OpenHost succeeded and it was not closed since).
    bool HostOpen() const;
    // The host's session ended (nothing if none).
    void CloseHost();
    // The connection dropped (a kick).
    long Disconnect(ConnectionId connection);
    // The figures of a player's connection, into `info` (left as they were if the transport has none).
    void GetConnectionInfo(ConnectionId connection, ConnectionInfo *info);
    // `data` to a player (not used by the game: its data goes over C_NetTransport).
    long SendTo(ConnectionId connection, const void *data, uint32_t size, SendMode mode);

    // ---- the client ----
    // The client's side made (once; again: nothing).
    long OpenClient(const char **error);
    // The client's side is open.
    bool ClientOpen() const;
    // The client's operations in progress cancelled (a discovery's).
    void CancelClient();
    // The local player's name the server sees.
    long SetPlayerName(const wchar_t *name);
    // Connecting to `server` with `request` (the server's OnConnectRequest gets it); the answer comes as
    // OnConnectComplete. The session's timeouts as ApplyHostSettings'.
    long Connect(const HostAddress &server, const void *request, uint32_t size);
    // The figures of the connection to the server.
    void GetServerConnectionInfo(ConnectionInfo *info);
    // `data` to the server (not used by the game).
    long SendToServer(const void *data, uint32_t size, SendMode mode);
    // The client's side closed (nothing if none).
    void CloseClient();

    // The events due delivered (a polled transport; DirectPlay delivers them on its threads: nothing).
    void Poll();

private:
    C_NetGame &m_net;
};

// Finding servers on the LAN or asking one server (a ping, a status query). Separate from the session transport:
// GameNetworkingSockets has no LAN discovery, and GameSpy's listing (net/gamespy*.cpp) is another way to find them.
// With DirectPlay 8 it shares the client's side of the transport (Transport::OpenClient), as in the original.
class LanDiscovery {
public:
    explicit LanDiscovery(C_NetGame &net) : m_net(net) {}

    // The system's start-up a query needs (DirectPlay: COM).
    void Startup();
    // `request` (4 bytes the servers read) sent to `server` once, answered within 1 s, or (`server` null) broadcast
    // on the LAN until cancelled. The answers come as C_NetGame::OnHostAnswer with `context`. `*operation`: the
    // query's handle. False: failed (`*result`).
    bool Query(const HostAddress *server, int request, void *context, uint32_t *operation, long *result);

private:
    C_NetGame &m_net;
};

}  // namespace net
