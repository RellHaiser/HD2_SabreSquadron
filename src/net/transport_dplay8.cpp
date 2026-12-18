// The session transport over DirectPlay 8: the running session's calls (closing the host and the client, kicks, the
// connections' figures, sending). See net/transport.h, net/transport_dplay8.h.
#include "common/win_shim.h"
#include "net/sockets.h"

#include "net/dplay8.h"
#include "net/net_game.h"
#include "net/transport_dplay8.h"

namespace {

constexpr DWORD DPNSEND_NOCOMPLETE = 0x0002;
constexpr DWORD DPNSEND_GUARANTEED = 0x0008;

struct S_BufferDesc {                               // DPN_BUFFER_DESC
    DWORD size;
    const void *data;
};

// The game's figures into DirectPlay's structure and back (what the call does not write stays as it was).
void ToDirectPlay(const net::ConnectionInfo &info, DPN_CONNECTION_INFO *dp)
{
    dp->size = sizeof(DPN_CONNECTION_INFO);
    dp->roundTripLatency = info.roundTripMs;
    dp->bytesSentGuaranteed = info.bytesSentReliable;
    dp->bytesSentNonGuaranteed = info.bytesSentUnreliable;
    dp->bytesReceivedGuaranteed = info.bytesReceivedReliable;
    dp->bytesReceivedNonGuaranteed = info.bytesReceivedUnreliable;
}

void FromDirectPlay(const DPN_CONNECTION_INFO &dp, net::ConnectionInfo *info)
{
    info->roundTripMs = dp.roundTripLatency;
    info->bytesSentReliable = dp.bytesSentGuaranteed;
    info->bytesSentUnreliable = dp.bytesSentNonGuaranteed;
    info->bytesReceivedReliable = dp.bytesReceivedGuaranteed;
    info->bytesReceivedUnreliable = dp.bytesReceivedNonGuaranteed;
}

DWORD SendFlags(net::SendMode mode)
{
    return DPNSEND_NOCOMPLETE | (mode == net::SendMode::Reliable ? DPNSEND_GUARANTEED : 0);
}

}  // namespace

namespace net {

// (C_NetGame::Process 0x0072c9a0, C_NetGame::UpdateLags 0x0072cde0.)
bool DirectPlay8Transport::HostOpen() const
{
    return m_net.m_server != nullptr;
}

bool DirectPlay8Transport::ClientOpen() const
{
    return m_net.m_client != nullptr;
}

// (C_NetGame::Shutdown 0x0072e830's.)
void DirectPlay8Transport::CloseHost()
{
    IDirectPlay8Server *&server = m_net.m_server;
    if (server) {
        server->CancelAsyncOperation(0, DPNCANCEL_ALL_OPERATIONS);
        server->Close(0);
        if (server) {
            server->Release();
            server = nullptr;
        }
    }
}

// (C_NetGame::Shutdown 0x0072e830's; DirectPlay8Discovery::Query's failure, C_NetGame::EnumHosts 0x00723e80.)
void DirectPlay8Transport::CloseClient()
{
    IDirectPlay8Client *&client = m_net.m_client;
    if (client) {
        client->CancelAsyncOperation(0, DPNCANCEL_ALL_OPERATIONS);
        client->Close(0);
        if (client) {
            client->Release();
            client = nullptr;
        }
    }
}

// (C_NetGame::UpdateLags 0x0072cde0, C_NetGame::Command 0x0072d680.)
long DirectPlay8Transport::Disconnect(ConnectionId connection)
{
    return m_net.m_server->DestroyClient(static_cast<DPNID>(connection), nullptr, 0, 0);
}

// (C_NetGame::WriteScores 0x0072fc50, C_NetGame::TakeBandwidth 0x00724d30.)
void DirectPlay8Transport::GetConnectionInfo(ConnectionId connection, ConnectionInfo *info)
{
    DPN_CONNECTION_INFO dp;
    ToDirectPlay(*info, &dp);
    m_net.m_server->GetConnectionInfo(static_cast<DPNID>(connection), &dp, 0);
    FromDirectPlay(dp, info);
}

// (C_NetGame::TakeBandwidth 0x00724d30.)
void DirectPlay8Transport::GetServerConnectionInfo(ConnectionInfo *info)
{
    DPN_CONNECTION_INFO dp;
    ToDirectPlay(*info, &dp);
    m_net.m_client->GetConnectionInfo(&dp, 0);
    FromDirectPlay(dp, info);
}

// (Not in the original: the game sends nothing through DirectPlay.)
long DirectPlay8Transport::SendTo(ConnectionId connection, const void *data, uint32_t size, SendMode mode)
{
    S_BufferDesc buffer = {size, data};
    DPNHANDLE handle = 0;
    return m_net.m_server->SendTo(static_cast<DPNID>(connection), &buffer, 1, 0, nullptr, &handle, SendFlags(mode));
}

long DirectPlay8Transport::SendToServer(const void *data, uint32_t size, SendMode mode)
{
    S_BufferDesc buffer = {size, data};
    DPNHANDLE handle = 0;
    return m_net.m_client->Send(&buffer, 1, 0, nullptr, &handle, SendFlags(mode));
}

// (DirectPlay calls the handlers on its own threads.)
void DirectPlay8Transport::Poll()
{
}

}  // namespace net
