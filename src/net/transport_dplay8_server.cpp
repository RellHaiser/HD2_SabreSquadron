// The session transport over DirectPlay 8: the server's messages (C_NetGame::HandleServerMessage 0x00726470,
// DS 0x0077e120), each turned into the game's event (net/transport.h; the events are in net_messages.cpp). Moved here
// from net_messages.cpp (part 10d-v). A file of its own: the harness builds that do not run the server's messages
// supply their own.
#include "common/win_shim.h"
#include "net/sockets.h"

#include "net/dplay8.h"
#include "net/net_game.h"
#include "net/transport_dplay8.h"

#include <cstring>

namespace {

// DirectPlay's server messages (their DPNMSG_* fields read).
constexpr DWORD DPN_MSGID_CREATE_PLAYER = 0xFFFF0007;
constexpr DWORD DPN_MSGID_DESTROY_PLAYER = 0xFFFF0009;
constexpr DWORD DPN_MSGID_ENUM_HOSTS_QUERY = 0xFFFF000A;
constexpr DWORD DPN_MSGID_INDICATE_CONNECT = 0xFFFF000E;
constexpr DWORD DPN_MSGID_INDICATED_CONNECT_ABORTED = 0xFFFF000F;
constexpr DWORD DPN_MSGID_SERVER_INFO = 0xFFFF0015;
constexpr HRESULT DPNERR_BUFFERTOOSMALL_ = static_cast<HRESULT>(0x80158100);
constexpr HRESULT DPNERR_INVALIDPLAYER_ = static_cast<HRESULT>(0x80158420);

struct S_CreatePlayer {
    DWORD size;
    DPNID player;                                   // +0x04
    void *context;                                  // +0x08 the slot INDICATE_CONNECT gave
};
struct S_DestroyPlayer {
    DWORD size;
    DPNID player;                                   // +0x04
};
struct S_EnumQuery {
    DWORD size;
    IDirectPlay8Address *sender;
    IDirectPlay8Address *device;
    const int *request;                             // +0x0C the 4 bytes EnumHosts sent
    DWORD requestSize;
    DWORD maxResponse;
    void *response;                                 // +0x18
    DWORD responseSize;                             // +0x1C
    void *responseContext;
};
struct S_IndicateConnect {
    DWORD size;
    const void *request;                            // +0x04 S_JoinRequest
    DWORD requestSize;                              // +0x08
    uint8_t *reply;                                 // +0x0C
    DWORD replySize;                                // +0x10
    void *replyContext;
    void *playerContext;                            // +0x18 the slot (CREATE_PLAYER's)
    IDirectPlay8Address *player;                    // +0x1C
};
struct S_ConnectAborted {
    DWORD size;
    void *playerContext;                            // +0x04
};
struct S_ServerReceive {
    DWORD size;
    DPNID sender;
    void *playerContext;                            // +0x08 the slot
    void *data;                                     // +0x0C
    DWORD dataSize;                                 // +0x10
};
struct S_ServerInfo {
    DWORD size;
    DPNID server;                                   // +0x04
};

uint32_t ReadPeerAddress(const void *handle)
{
    return GetHostAddress(static_cast<IDirectPlay8Address *>(const_cast<void *>(handle)));
}

}  // namespace

long __stdcall net::DirectPlay8ServerMessage(C_NetGame *net, void *, uint32_t type, void *message)
{
    switch (type) {
    case DPN_MSGID_CREATE_PLAYER: {
        // A player connected (its name asked for), or the server's own player (DirectPlay knows no name of it).
        const auto *create = static_cast<const S_CreatePlayer *>(message);
        DWORD size = 0;
        long hr = net->m_server->GetClientInfo(create->player, nullptr, &size, 0);
        if (hr >= 0 || hr == DPNERR_BUFFERTOOSMALL_) {
            auto *info = static_cast<DPN_PLAYER_INFO *>(operator new(size));
            std::memset(info, 0, size);
            info->size = sizeof(DPN_PLAYER_INFO);
            hr = net->m_server->GetClientInfo(create->player, info, &size, 0);
            if (hr < 0)
                return net->OnTransportError(hr, "DPserver->GetClientInfo failed (2)");
            net->OnPlayerJoined(create->player, create->context, info->name);
            operator delete(info);
            return 0;
        }
        if (hr != DPNERR_INVALIDPLAYER_)
            return net->OnTransportError(hr, "DPserver->GetClientInfo failed (1)");
        net->OnOwnPlayerJoined(create->player);
        return 0;
    }
    case DPN_MSGID_DESTROY_PLAYER:
        net->OnPlayerLeft(static_cast<const S_DestroyPlayer *>(message)->player);
        return 0;
    case DPN_MSGID_ENUM_HOSTS_QUERY: {
        auto *query = static_cast<S_EnumQuery *>(message);
        void *response = nullptr;
        uint32_t responseSize = 0;
        const long hr = net->OnHostsQuery(query->request, query->requestSize, &response, &responseSize);
        if (hr >= 0) {
            query->response = response;
            query->responseSize = responseSize;
        }
        return hr;
    }
    case DPN_MSGID_INDICATE_CONNECT: {
        // The reply's byte (DirectPlay hands the buffer back with RETURN_BUFFER): the refusal, or the slot.
        auto *connect = static_cast<S_IndicateConnect *>(message);
        auto *reply = static_cast<uint8_t *>(operator new(1));
        connect->reply = reply;
        connect->replySize = 1;
        void *context = nullptr;
        const long hr = net->OnConnectRequest(connect->request, connect->requestSize, {connect->player, ReadPeerAddress},
                                              reply, &context);
        if (hr >= 0)
            connect->playerContext = context;
        return hr;
    }
    case DPN_MSGID_INDICATED_CONNECT_ABORTED:
        net->OnConnectAborted(static_cast<const S_ConnectAborted *>(message)->playerContext);
        return 0;
    case DPN_MSGID_RECEIVE: {
        const auto *receive = static_cast<const S_ServerReceive *>(message);
        net->OnPlayerData(receive->sender, receive->playerContext, receive->data, receive->dataSize);
        break;
    }
    case DPN_MSGID_RETURN_BUFFER:
        operator delete(static_cast<const DPNMSG_RETURN_BUFFER *>(message)->buffer);
        return 0;
    case DPN_MSGID_SERVER_INFO:
        net->OnHostIdentified(static_cast<const S_ServerInfo *>(message)->server);
        return 0;
    default:
        break;
    }
    return 0;
}
