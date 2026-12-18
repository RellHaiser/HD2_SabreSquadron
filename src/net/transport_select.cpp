// The session transport chosen at start-up (net/transport_backends.h): net::Transport's and net::LanDiscovery's methods
// in the builds that have several transports, each handing the call to DirectPlay 8 through dpnet.dll
// (net/transport_dplay8*.cpp) or to the native DirectPlay 8 protocol (net/transport_native*.cpp). The 32-bit Windows
// build has only DirectPlay's, which are net::Transport's own: this file is empty there.
#include "common/win_shim.h"

#include "net/transport_backends.h"

#if NET_TRANSPORT_NATIVE

#include <cstring>

#include "net/net_game.h"
#ifdef HD2_DEDICATED
#include "net/rpc_game.h"
#endif
#include "net/transport_dplay8.h"
#include "net/transport_native.h"

namespace net {

namespace {

// The command line's choice (-nettransport=native or =dplay8), else the platform's: dpnet.dll on Windows, the
// native protocol elsewhere.
bool ChooseNative()
{
#ifdef HD2_DEDICATED   // (outside the management switches' values: rpc_game.h)
    const char *commandLine = rpc::CommandLine();
#else
    const char *commandLine = GetCommandLineA();
#endif
    if (commandLine && std::strstr(commandLine, "-nettransport=native"))
        return true;
    if (commandLine && std::strstr(commandLine, "-nettransport=dplay8"))
        return false;
#if LS3D_POSIX
    return true;
#else
    return false;
#endif
}

}  // namespace

bool NativeTransportChosen()
{
    static const bool native = ChooseNative();
    return native;
}

bool TransportCarriesVoice()
{
    return !NativeTransportChosen();
}

#define NET_TRANSPORT_CALL(call)                         \
    do {                                                 \
        if (NativeTransportChosen())                     \
            return NativeTransport(m_net).call;          \
        return DirectPlay8Transport(m_net).call;         \
    } while (0)

bool Transport::Missing() const { NET_TRANSPORT_CALL(Missing()); }
void Transport::Startup() { NET_TRANSPORT_CALL(Startup()); }
long Transport::OpenHost(const void *serviceProvider, int port, PendingHost *host, const char **error)
{
    NET_TRANSPORT_CALL(OpenHost(serviceProvider, port, host, error));
}
void Transport::ApplyHostSettings() { NET_TRANSPORT_CALL(ApplyHostSettings()); }
long Transport::StartHost(const wchar_t *sessionName, PendingHost *host, const char **error)
{
    NET_TRANSPORT_CALL(StartHost(sessionName, host, error));
}
void Transport::FinishHost(PendingHost *host) { NET_TRANSPORT_CALL(FinishHost(host)); }
bool Transport::HostOpen() const { NET_TRANSPORT_CALL(HostOpen()); }
void Transport::CloseHost() { NET_TRANSPORT_CALL(CloseHost()); }
long Transport::Disconnect(ConnectionId connection) { NET_TRANSPORT_CALL(Disconnect(connection)); }
void Transport::GetConnectionInfo(ConnectionId connection, ConnectionInfo *info)
{
    NET_TRANSPORT_CALL(GetConnectionInfo(connection, info));
}
long Transport::SendTo(ConnectionId connection, const void *data, uint32_t size, SendMode mode)
{
    NET_TRANSPORT_CALL(SendTo(connection, data, size, mode));
}
long Transport::OpenClient(const char **error) { NET_TRANSPORT_CALL(OpenClient(error)); }
bool Transport::ClientOpen() const { NET_TRANSPORT_CALL(ClientOpen()); }
void Transport::CancelClient() { NET_TRANSPORT_CALL(CancelClient()); }
long Transport::SetPlayerName(const wchar_t *name) { NET_TRANSPORT_CALL(SetPlayerName(name)); }
long Transport::Connect(const HostAddress &server, const void *request, uint32_t size)
{
    NET_TRANSPORT_CALL(Connect(server, request, size));
}
void Transport::GetServerConnectionInfo(ConnectionInfo *info) { NET_TRANSPORT_CALL(GetServerConnectionInfo(info)); }
long Transport::SendToServer(const void *data, uint32_t size, SendMode mode)
{
    NET_TRANSPORT_CALL(SendToServer(data, size, mode));
}
void Transport::CloseClient() { NET_TRANSPORT_CALL(CloseClient()); }
void Transport::Poll() { NET_TRANSPORT_CALL(Poll()); }

#undef NET_TRANSPORT_CALL

void LanDiscovery::Startup()
{
    if (NativeTransportChosen())
        return NativeDiscovery(m_net).Startup();
    return DirectPlay8Discovery(m_net).Startup();
}

bool LanDiscovery::Query(const HostAddress *server, int request, void *context, uint32_t *operation, long *result)
{
    if (NativeTransportChosen())
        return NativeDiscovery(m_net).Query(server, request, context, operation, result);
    return DirectPlay8Discovery(m_net).Query(server, request, context, operation, result);
}

}  // namespace net

#endif  // NET_TRANSPORT_NATIVE
