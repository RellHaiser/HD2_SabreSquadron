// The session transport over the native DirectPlay 8 protocol (net/transport.md, "The native DirectPlay 8 protocol"):
// what dpnet.dll does for the game, on the game's own sockets (net/sockets.h), so a build without dpnet.dll (the POSIX
// builds, the POSIX-mode Windows build) can host and join the original's sessions. Chosen at start-up beside
// DirectPlay (net/transport_backends.h, net/transport_select.cpp).
//   net/transport_native_protocol.*   the connections ([MC-DPL8R]) and the enumeration datagrams ([MC-DPLHP])
//   net/transport_native.cpp          the session ([MC-DPL8CS]: connect info, players, termination), the client, the
//                                     server, the LAN discovery, the worker thread and the events
//
// A worker thread keeps the connections alive (acknowledgements, retries, keep-alives: also while the game loads a
// map); the game's events are queued and delivered on the game's thread by Poll (net/transport.h), which the main loop
// calls (game/app.cpp). DirectPlay Voice is not carried: a client's voice connection is refused, as by a server that
// hosts no voice session ([MC-DPLVP]).
//
// HD2_NET_TRACE=<file>: every datagram sent and received is written to <file>, a JSON object a line
// (_re/tools/dp8_packets.py reads it).
#pragma once

#include "net/transport.h"
#include "net/transport_backends.h"

#if NET_TRANSPORT_NATIVE

namespace net {

// The same methods as net::Transport.
class NativeTransport {
public:
    explicit NativeTransport(C_NetGame &net) : m_net(net) {}

    bool Missing() const;
    void Startup();
    long OpenHost(const void *serviceProvider, int port, PendingHost *host, const char **error);
    void ApplyHostSettings();
    long StartHost(const wchar_t *sessionName, PendingHost *host, const char **error);
    void FinishHost(PendingHost *host);
    bool HostOpen() const;
    void CloseHost();
    long Disconnect(ConnectionId connection);
    void GetConnectionInfo(ConnectionId connection, ConnectionInfo *info);
    long SendTo(ConnectionId connection, const void *data, uint32_t size, SendMode mode);
    long OpenClient(const char **error);
    bool ClientOpen() const;
    void CancelClient();
    long SetPlayerName(const wchar_t *name);
    long Connect(const HostAddress &server, const void *request, uint32_t size);
    void GetServerConnectionInfo(ConnectionInfo *info);
    long SendToServer(const void *data, uint32_t size, SendMode mode);
    void CloseClient();
    void Poll();

private:
    C_NetGame &m_net;
};

// The same methods as net::LanDiscovery.
class NativeDiscovery {
public:
    explicit NativeDiscovery(C_NetGame &net) : m_net(net) {}

    void Startup();
    bool Query(const HostAddress *server, int request, void *context, uint32_t *operation, long *result);

private:
    C_NetGame &m_net;
};

}  // namespace net

#endif  // NET_TRANSPORT_NATIVE
