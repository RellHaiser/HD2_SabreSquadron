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

struct IDirectPlay8Address;

// DirectPlay's message handlers (Initialize's): the client's (not in a local game) and the server's (a server only),
// on g_netGame.
long __stdcall ClientMessageHandler(void *context, unsigned long type, void *message);   // 0x00722520
long __stdcall ServerMessageHandler(void *context, unsigned long type, void *message);   // 0x00726440
// DirectPlay is missing (always false).
bool DirectPlayMissing();                           // 0x00724b20
// The address a DirectPlay address names ("hostname" a.b.c.d; a in the low byte).
uint32_t GetHostAddress(IDirectPlay8Address *address);   // 0x00725190

namespace net {

// DirectPlay's messages turned into the game's events (net/transport.h): the client's (the connection, a host's
// answer, data, the end) and the server's (players joining and leaving, the hosts' queries, the connections asked
// for, data). The result is the handler's for DirectPlay.
long __stdcall DirectPlay8ClientMessage(C_NetGame *net, void *context, uint32_t type, void *message);   // 0x00722550
long __stdcall DirectPlay8ServerMessage(C_NetGame *net, void *context, uint32_t type, void *message);   // 0x00726470 (DS 0x0077e120)
// DirectPlay addresses on TCP/IP: `device` only that, `host` the server's address and port (none: the broadcast's,
// port 31567).
void CreateAddresses(const HostAddress *server, IDirectPlay8Address **device, IDirectPlay8Address **host);   // 0x00723700

}  // namespace net
