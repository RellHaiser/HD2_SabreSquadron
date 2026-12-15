// The sockets the game's network code uses (GameSpy's queries, the server list, the remote console),
// in Winsock's terms on every platform.
//
// On Windows this is <winsock2.h>: the reference build is unchanged. Elsewhere the BSD sockets are
// the same calls, and this header adds Winsock's names for what differs: SOCKET, INVALID_SOCKET,
// SOCKET_ERROR, closesocket, WSAStartup / WSACleanup (nothing to start), the u_ types. Winsock's address lengths are
// int, POSIX's socklen_t: socklen_t names both (int on Windows).
#pragma once

#include "common/win_shim.h"

#if !LS3D_POSIX
#include <winsock2.h>
typedef int socklen_t;
#else
#include <arpa/inet.h>
#include <netdb.h>
#include <netinet/in.h>
#include <sys/select.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <unistd.h>

#include <cstring>

typedef int SOCKET;
constexpr SOCKET INVALID_SOCKET = -1;
constexpr int SOCKET_ERROR = -1;

typedef unsigned short u_short;
typedef unsigned long u_long;

inline int closesocket(SOCKET s) { return close(s); }

// Winsock's start-up: nothing to start; the version asked for is the version given.
struct WSADATA {
    WORD wVersion;
    WORD wHighVersion;
    char szDescription[257];
    char szSystemStatus[129];
};
inline int WSAStartup(WORD version, WSADATA *data)
{
    std::memset(data, 0, sizeof(*data));
    data->wVersion = data->wHighVersion = version;
    return 0;
}
inline int WSACleanup() { return 0; }
#endif
