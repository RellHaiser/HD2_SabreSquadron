// The session transport over DirectPlay 8: hosting, the client, connecting, the LAN discovery, the addresses, the
// message handlers DirectPlay calls and the client's messages. Moved here from net_session.cpp (part 10d-iv); each
// piece names the original function it was part of. See net/transport.h, net/transport_dplay8.h.
#define _WINSOCK_DEPRECATED_NO_WARNINGS             // (inet_ntoa, as the original)
#include "common/win_shim.h"
#include "net/sockets.h"

#include "net/dplay8.h"
#include "net/net_game.h"
#include "net/transport_dplay8.h"

#include <cstdio>
#include <cstring>
#include <cwchar>

#include "game/pending.h"

namespace {

// The port the game uses without GameSpy's listing.
constexpr int kDefaultPort = 0x7B4F;
// DirectPlay's codes and flags the session uses.
constexpr HRESULT DPNSUCCESS_PENDING = 0x0015800E;
constexpr HRESULT DPNERR_ENUMQUERYTOOLARGE_ = static_cast<HRESULT>(0x80158040);
constexpr HRESULT DPNERR_USERCANCEL_ = static_cast<HRESULT>(0x80158320);
constexpr DWORD DPNA_DATATYPE_STRING = 1;
constexpr DWORD DPNA_DATATYPE_DWORD = 2;
constexpr DWORD DPNSESSION_CLIENT_SERVER = 1;
constexpr DWORD DPNSESSION_NODPNSVR = 0x40;
constexpr DWORD DPNINFO_NAME = 1;
constexpr DWORD DPNSETCLIENTINFO_SYNC = 0x80000000;

// The caps both sides set: 2 s to connect, retried for ever, kept alive after 4 s.
DPN_CAPS SessionCaps()
{
    DPN_CAPS caps;
    caps.size = sizeof caps;
    caps.flags = 0;
    caps.connectTimeout = 2000;
    caps.connectRetries = static_cast<DWORD>(-1);
    caps.timeoutUntilKeepAlive = 4000;
    return caps;
}

uint32_t ReadPeerAddress(const void *handle)
{
    return GetHostAddress(static_cast<IDirectPlay8Address *>(const_cast<void *>(handle)));
}

}  // namespace

bool DirectPlayMissing()
{
    return false;
}

uint32_t GetHostAddress(IDirectPlay8Address *address)
{
    wchar_t name[0x32] = {};
    DWORD size = 0x32;
    DWORD type = 0;
    address->GetComponentByName(L"hostname", name, &size, &type);
    char text[72];
    NetWideToAnsi(text, name, -1);
    unsigned a = 0, b = 0, c = 0, d = 0;
    std::sscanf(text, "%u.%u.%u.%u", &a, &b, &c, &d);
    return ((d << 8 | c) << 8 | b) << 8 | a;
}

namespace net {

void CreateAddresses(const HostAddress *server, IDirectPlay8Address **device, IDirectPlay8Address **host)
{
    NetCreateInstance(CLSID_NetDirectPlay8Address, CLSCTX_ALL, IID_NetDirectPlay8Address, reinterpret_cast<void **>(device));
    (*device)->SetSP(&CLSID_NetDP8SP_TCPIP);
    NetCreateInstance(CLSID_NetDirectPlay8Address, CLSCTX_ALL, IID_NetDirectPlay8Address, reinterpret_cast<void **>(host));
    (*host)->SetSP(&CLSID_NetDP8SP_TCPIP);
    if (server) {
        in_addr address;
        address.s_addr = server->address;
        wchar_t name[20];
        NetAnsiToWide(name, inet_ntoa(address), static_cast<unsigned>(-1));
        (*host)->AddComponent(L"hostname", name, static_cast<DWORD>(wcslen(name) * 2 + 2), DPNA_DATATYPE_STRING);
    }
    const DWORD port = static_cast<DWORD>(server ? server->port : kDefaultPort);
    (*host)->AddComponent(L"port", &port, sizeof port, DPNA_DATATYPE_DWORD);
}

// ---- hosting (C_NetGame::Host 0x00722b60 (DS 0x00779880)) -------------------------------------------------------------

bool DirectPlay8Transport::Missing() const
{
    return DirectPlayMissing();
}

void DirectPlay8Transport::Startup()
{
    CoInitialize(nullptr);
}

long DirectPlay8Transport::OpenHost(const void *serviceProvider, int port, PendingHost *host, const char **error)
{
    IDirectPlay8Server *&server = m_net.m_server;
    IDirectPlay8Address *address = nullptr;
    host->state = nullptr;
    HRESULT hr = NetCreateInstance(CLSID_NetDirectPlay8Server, CLSCTX_INPROC_SERVER, IID_NetDirectPlay8Server,
                                   reinterpret_cast<void **>(&server));
    if (hr < 0) {
        if (server) {
            server->Release();
            server = nullptr;
        }
        *error = "DirectX 8 not installed. Can't create server";
        return hr;
    }
    hr = server->Initialize(nullptr, ServerMessageHandler, 0);
    if (hr < 0) {
        server->Release();
        server = nullptr;
        *error = "Can't initialize server";
        return hr;
    }
    // The service provider's first device.
    const auto *provider = static_cast<const GUID *>(serviceProvider);
    DWORD size = 0;
    DWORD count = 0;
    server->EnumServiceProviders(provider, nullptr, nullptr, &size, &count, 0);
    auto *devices = static_cast<uint8_t *>(operator new(size));
    hr = server->EnumServiceProviders(provider, nullptr, devices, &size, &count, 0);
    if (!devices || hr < 0) {
        // (Fix: the buffer freed; the original leaked it.)
        operator delete(devices);
        server->CancelAsyncOperation(0, DPNCANCEL_ALL_OPERATIONS);
        server->Close(0);
        server->Release();
        server = nullptr;
        *error = "Enumeration of devices failed.";
        return hr;
    }
    GUID device;
    std::memcpy(&device, devices + 4, sizeof device);
    operator delete(devices);
    hr = NetCreateInstance(CLSID_NetDirectPlay8Address, CLSCTX_ALL, IID_NetDirectPlay8Address,
                           reinterpret_cast<void **>(&address));
    if (hr < 0) {
        if (address)
            address->Release();
        server->Release();
        server = nullptr;
        *error = "Can't create address object";
        return hr;
    }
    hr = address->SetSP(provider);
    if (hr < 0) {
        address->Release();
        server->Release();
        server = nullptr;
        *error = "Can't set self address";
        return hr;
    }
    address->SetDevice(&device);
    if (std::memcmp(provider, &CLSID_NetDP8SP_TCPIP, sizeof(GUID)) == 0 && port != 0) {
        const DWORD value = static_cast<DWORD>(port);
        address->AddComponent(L"port", &value, sizeof value, DPNA_DATATYPE_DWORD);
    }
    host->state = address;
    return hr;
}

void DirectPlay8Transport::ApplyHostSettings()
{
    DPN_CAPS caps = SessionCaps();
    m_net.m_server->SetCaps(&caps, 0);
}

long DirectPlay8Transport::StartHost(const wchar_t *sessionName, PendingHost *host, const char **error)
{
    IDirectPlay8Server *&server = m_net.m_server;
    DPN_APPLICATION_DESC application;
    // (Fix: without DPNSVR. On current Windows, with DirectPlay's address family forced to IPv4, Host fails with
    // 0x80158185 and nothing is bound; clients always name the port, so they don't need it. The original: only the first.)
    application.flags = DPNSESSION_CLIENT_SERVER | DPNSESSION_NODPNSVR;
    application.application = g_netApplicationGuid;
    application.sessionName = sessionName;
    HRESULT hr = server->Host(&application, &host->state, 1, nullptr, nullptr, nullptr, 0);
    if (hr < 0) {
        if (auto *address = static_cast<IDirectPlay8Address *>(host->state))
            address->Release();
        host->state = nullptr;
        server->Release();
        server = nullptr;
        *error = "Server::Host failed";
    }
    return hr;
}

void DirectPlay8Transport::FinishHost(PendingHost *host)
{
    if (auto *address = static_cast<IDirectPlay8Address *>(host->state))
        address->Release();
    host->state = nullptr;
}

// ---- the client (C_NetGame::CreateClient 0x00723e00, C_NetGame::Connect 0x007240f0) ---------------------------------

long DirectPlay8Transport::OpenClient(const char **error)
{
    IDirectPlay8Client *&client = m_net.m_client;
    if (client)
        return 0;
    HRESULT hr = NetCreateInstance(CLSID_NetDirectPlay8Client, CLSCTX_INPROC_SERVER, IID_NetDirectPlay8Client,
                                   reinterpret_cast<void **>(&client));
    if (hr < 0) {
        *error = "DirectX 8 not installed. Can't create client";
        return hr;
    }
    hr = client->Initialize(nullptr, ClientMessageHandler, 0);
    if (hr < 0) {
        if (client) {
            client->Release();
            client = nullptr;
        }
        *error = "Client::Initialize failed";
        return hr;
    }
    return 0;
}

void DirectPlay8Transport::CancelClient()
{
    m_net.m_client->CancelAsyncOperation(0, DPNCANCEL_ALL_OPERATIONS);
}

long DirectPlay8Transport::SetPlayerName(const wchar_t *name)
{
    DPN_PLAYER_INFO info = {};
    info.size = sizeof info;
    info.infoFlags = DPNINFO_NAME;
    info.name = name;
    return m_net.m_client->SetClientInfo(&info, nullptr, nullptr, DPNSETCLIENTINFO_SYNC);
}

long DirectPlay8Transport::Connect(const HostAddress &server, const void *request, uint32_t size)
{
    IDirectPlay8Client *client = m_net.m_client;
    DPN_APPLICATION_DESC application;
    application.application = g_netApplicationGuid;
    IDirectPlay8Address *device = nullptr;
    IDirectPlay8Address *host = nullptr;
    CreateAddresses(&server, &device, &host);
    DPN_CAPS caps = SessionCaps();
    client->SetCaps(&caps, 0);
    DPNHANDLE handle = 0;
    const HRESULT hr = client->Connect(&application, host, device, nullptr, nullptr, request, size, nullptr, &handle, 0);
    if (device) {
        device->Release();
        device = nullptr;
    }
    if (host)
        host->Release();
    return hr;
}

// ---- the LAN discovery (C_NetGame::EnumHosts 0x00723e80) ----------------------------------------------------------------

void DirectPlay8Discovery::Startup()
{
    CoInitializeEx(nullptr, 0);
}

bool DirectPlay8Discovery::Query(const HostAddress *server, int request, void *context, uint32_t *operation, long *result)
{
    IDirectPlay8Address *device = nullptr;
    IDirectPlay8Address *host = nullptr;
    CreateAddresses(server, &device, &host);
    DPN_APPLICATION_DESC application;
    application.application = g_netApplicationGuid;
    // A server: asked once (1 s); the LAN: until cancelled.
    const HRESULT hr = m_net.m_client->EnumHosts(&application, host, device, &request, sizeof request,
                                                 server ? 1 : static_cast<DWORD>(-1), 0,
                                                 server ? 1000 : static_cast<DWORD>(-1), context, operation, 0);
    if (device) {
        device->Release();
        device = nullptr;
    }
    if (host) {
        host->Release();
        host = nullptr;
    }
    *result = hr;
    return hr == 0 || hr == DPNSUCCESS_PENDING || hr == DPNERR_ENUMQUERYTOOLARGE_ || hr == DPNERR_USERCANCEL_;
}

}  // namespace net

// ---- the handlers DirectPlay calls --------------------------------------------------------------------------------------

HRESULT WINAPI ClientMessageHandler(void *context, DWORD type, void *message)
{
    if (g_gameRole == GAME_ROLE_LOCAL)
        return 0;
    return net::DirectPlay8ClientMessage(&g_netGame, context, type, message);
}

HRESULT WINAPI ServerMessageHandler(void *context, DWORD type, void *message)
{
    if (!(g_gameRole & GAME_ROLE_SERVER))
        return 0;
    return net::DirectPlay8ServerMessage(&g_netGame, context, type, message);
}

// ---- the client's messages (C_NetGame::HandleClientMessage 0x00722550) ------------------------------------------------

long __stdcall net::DirectPlay8ClientMessage(C_NetGame *net, void *, uint32_t type, void *message)
{
    switch (type) {
    case DPN_MSGID_CONNECT_COMPLETE: {
        const auto *complete = static_cast<const DPNMSG_CONNECT_COMPLETE *>(message);
        net->OnConnectComplete(complete->result, complete->replyData, complete->replySize);
        break;
    }
    case DPN_MSGID_ENUM_HOSTS_RESPONSE: {
        if (!net->WantsHostAnswers())
            break;
        const auto *response = static_cast<const DPNMSG_ENUM_HOSTS_RESPONSE *>(message);
        HostAnswer answer;
        answer.context = response->context;
        answer.sessionName = response->application->sessionName;
        answer.sender = {response->sender, ReadPeerAddress};
        answer.data = response->responseData;
        answer.size = response->responseSize;
        answer.roundTripMs = response->roundTripLatency;
        return net->OnHostAnswer(answer);
    }
    case DPN_MSGID_RECEIVE: {
        const auto *receive = static_cast<const DPNMSG_RECEIVE *>(message);
        net->OnServerData(receive->data, receive->dataSize);
        break;
    }
    case DPN_MSGID_RETURN_BUFFER:
        operator delete(static_cast<const DPNMSG_RETURN_BUFFER *>(message)->buffer);
        break;
    case DPN_MSGID_TERMINATE_SESSION:
        net->OnSessionTerminated();
        break;
    default:
        break;
    }
    return 0;
}
