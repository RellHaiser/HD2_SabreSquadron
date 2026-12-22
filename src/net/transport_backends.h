// The session transport's implementations (net/transport.md): which ones a build has, and which one runs.
//
// The 32-bit Windows build is the reference: DirectPlay 8 through dpnet.dll is its only transport, and net::Transport's
// methods are DirectPlay's own (net/transport_dplay8*.cpp), its code unchanged. Every other build (64-bit Windows, the
// POSIX builds) also has the native DirectPlay 8 protocol (net/transport_native*.cpp), and net::Transport's methods
// choose between them at start-up (net/transport_select.cpp):
//   -nettransport=native    the native protocol (the default off Windows, where there is no dpnet.dll)
//   -nettransport=dplay8    DirectPlay 8 through dpnet.dll (the default on Windows)
#pragma once

#include "ls3d/win_types.h"

#ifndef NET_TRANSPORT_NATIVE
#if LS3D_PORTABLE
#define NET_TRANSPORT_NATIVE 1
#else
#define NET_TRANSPORT_NATIVE 0
#endif
#endif

#if NET_TRANSPORT_NATIVE
namespace net {

// The native protocol is the session's transport (the command line's choice, or the platform's default).
bool NativeTransportChosen();
// The session's transport carries DirectPlay Voice (dpnet.dll's does; the native one refuses voice).
bool TransportCarriesVoice();

}  // namespace net
#endif
