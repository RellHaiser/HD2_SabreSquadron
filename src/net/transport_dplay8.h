// The session transport over DirectPlay 8 (dpnet.dll, COM): what is DirectPlay's own of net/transport.h's
// implementation. Only the DirectPlay implementation's files (and the harness) include this.
//   net/transport_dplay8.cpp         the running session's calls (closing, kicks, connection figures, sending)
//   net/transport_dplay8_setup.cpp   hosting, the client, connecting, LAN discovery, the addresses, the message
//                                    handlers DirectPlay calls, the client's messages
//   net/transport_dplay8_server.cpp  the server's messages
// The DirectPlay objects stay in C_NetGame (m_server +0x000, m_client +0x004), where the original kept them:
// DirectPlay Voice is started on them (net_session.cpp's voice block).
#pragma once

#include <cstdint>

#include "net/transport.h"
#include "net/transport_backends.h"

struct IDirectPlay8Address;

// DirectPlay's message handlers (Initialize's): the client's (not in a local game) and the server's (a server only),
// on g_netGame.
HRESULT WINAPI ClientMessageHandler(void *context, DWORD type, void *message);   // 0x00722520
HRESULT WINAPI ServerMessageHandler(void *context, DWORD type, void *message);   // 0x00726440
// DirectPlay is missing (always false).
bool DirectPlayMissing();                           // 0x00724b20
// The address a DirectPlay address names ("hostname" a.b.c.d; a in the low byte).
uint32_t GetHostAddress(IDirectPlay8Address *address);   // 0x00725190

namespace net {

#if NET_TRANSPORT_NATIVE
// A build with several transports (net/transport_backends.h): DirectPlay's methods are this backend's, and
// net::Transport's choose it or the native protocol (net/transport_select.cpp). The same methods as net::Transport.
class DirectPlay8Transport {
public:
    explicit DirectPlay8Transport(C_NetGame &net) : m_net(net) {}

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

class DirectPlay8Discovery {
public:
    explicit DirectPlay8Discovery(C_NetGame &net) : m_net(net) {}

    void Startup();
    bool Query(const HostAddress *server, int request, void *context, uint32_t *operation, long *result);

private:
    C_NetGame &m_net;
};
#else
// The reference build: DirectPlay is the transport, and its methods are net::Transport's own.
using DirectPlay8Transport = Transport;
using DirectPlay8Discovery = LanDiscovery;
#endif

// DirectPlay's messages turned into the game's events (net/transport.h): the client's (the connection, a host's
// answer, data, the end) and the server's (players joining and leaving, the hosts' queries, the connections asked
// for, data). The result is the handler's for DirectPlay.
long __stdcall DirectPlay8ClientMessage(C_NetGame *net, void *context, uint32_t type, void *message);   // 0x00722550
long __stdcall DirectPlay8ServerMessage(C_NetGame *net, void *context, uint32_t type, void *message);   // 0x00726470 (DS 0x0077e120)
// DirectPlay addresses on TCP/IP: `device` only that, `host` the server's address and port (none: the broadcast's,
// port 31567).
void CreateAddresses(const HostAddress *server, IDirectPlay8Address **device, IDirectPlay8Address **host);   // 0x00723700

}  // namespace net
