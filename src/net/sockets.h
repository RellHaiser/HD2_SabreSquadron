// The sockets the game's network code uses (GameSpy's queries, the server list, the remote console),
// in Winsock's terms on every platform.
//
// On Windows this is <winsock2.h>: the reference build is unchanged. A POSIX-mode build on Windows
// (LS3D_FORCE_POSIX, MinGW) has no other sockets than Winsock's, but cannot include <winsock2.h>
// (its <windows.h> types clash with ls3d/win_types.h's): it declares what the game uses of Winsock
// here, with Winsock's layouts, and links ws2_32. Elsewhere the BSD sockets are
// the same calls, and this header adds Winsock's names for what differs: SOCKET, INVALID_SOCKET,
// SOCKET_ERROR, closesocket, WSAStartup / WSACleanup (nothing to start), the u_ types. Winsock's address lengths are
// int, POSIX's socklen_t: socklen_t names both (int on Windows).
#pragma once

#include "common/win_shim.h"

#if !LS3D_POSIX
#include <winsock2.h>
typedef int socklen_t;
#elif defined(_WIN32)
#include <cstddef>

// ---- Winsock, declared by hand for the POSIX-mode check build on Windows (ws2_32.dll).
typedef uintptr_t SOCKET;
constexpr SOCKET INVALID_SOCKET = ~static_cast<SOCKET>(0);
constexpr int SOCKET_ERROR = -1;

typedef unsigned short u_short;
typedef unsigned long u_long;                           // (32 bits: Windows is LLP64)
typedef unsigned int u_int;
typedef int socklen_t;

constexpr int AF_INET = 2;
constexpr int SOCK_STREAM = 1;
constexpr int SOCK_DGRAM = 2;
constexpr int IPPROTO_TCP = 6;
constexpr int IPPROTO_UDP = 17;
constexpr int SOL_SOCKET = 0xFFFF;
constexpr int SO_REUSEADDR = 0x0004;
constexpr int SO_BROADCAST = 0x0020;
constexpr long FIONBIO = static_cast<long>(0x8004667EUL);
constexpr u_long INADDR_ANY = 0x00000000UL;
constexpr u_long INADDR_LOOPBACK = 0x7F000001UL;
constexpr u_long INADDR_BROADCAST = 0xFFFFFFFFUL;
constexpr u_long INADDR_NONE = 0xFFFFFFFFUL;
constexpr int WSAEWOULDBLOCK = 10035;
constexpr int WSAECONNRESET = 10054;

struct in_addr {                                        // (Winsock's S_un union: only S_addr is used)
    u_long s_addr;
};
struct sockaddr {
    u_short sa_family;
    char sa_data[14];
};
struct sockaddr_in {
    short sin_family;
    u_short sin_port;
    in_addr sin_addr;
    char sin_zero[8];
};
struct hostent {
    char *h_name;
    char **h_aliases;
    short h_addrtype;
    short h_length;
    char **h_addr_list;
};
#define h_addr h_addr_list[0]
#ifndef _TIMEVAL_DEFINED                                // (MinGW's C library has it, the same)
#define _TIMEVAL_DEFINED
struct timeval {
    long tv_sec;
    long tv_usec;
};
#endif
constexpr int FD_SETSIZE = 64;
struct fd_set {                                         // (Winsock's: a count and the sockets)
    u_int fd_count;
    SOCKET fd_array[FD_SETSIZE];
};
struct WSADATA {
    WORD wVersion;
    WORD wHighVersion;
#ifdef _WIN64
    unsigned short iMaxSockets;
    unsigned short iMaxUdpDg;
    char *lpVendorInfo;
    char szDescription[257];
    char szSystemStatus[129];
#else
    char szDescription[257];
    char szSystemStatus[129];
    unsigned short iMaxSockets;
    unsigned short iMaxUdpDg;
    char *lpVendorInfo;
#endif
};

extern "C" {
SOCKET __stdcall socket(int af, int type, int protocol);
int __stdcall bind(SOCKET s, const sockaddr *name, int length);
int __stdcall connect(SOCKET s, const sockaddr *name, int length);
int __stdcall listen(SOCKET s, int backlog);
SOCKET __stdcall accept(SOCKET s, sockaddr *address, int *length);
int __stdcall send(SOCKET s, const char *buffer, int length, int flags);
int __stdcall recv(SOCKET s, char *buffer, int length, int flags);
int __stdcall sendto(SOCKET s, const char *buffer, int length, int flags, const sockaddr *to, int toLength);
int __stdcall recvfrom(SOCKET s, char *buffer, int length, int flags, sockaddr *from, int *fromLength);
int __stdcall select(int count, fd_set *read, fd_set *write, fd_set *except, const timeval *timeout);
int __stdcall closesocket(SOCKET s);
int __stdcall shutdown(SOCKET s, int how);
int __stdcall ioctlsocket(SOCKET s, long command, u_long *argument);
int __stdcall setsockopt(SOCKET s, int level, int name, const char *value, int length);
int __stdcall getsockopt(SOCKET s, int level, int name, char *value, int *length);
int __stdcall getsockname(SOCKET s, sockaddr *name, int *length);
hostent *__stdcall gethostbyname(const char *name);
int __stdcall gethostname(char *name, int length);
u_long __stdcall inet_addr(const char *text);
char *__stdcall inet_ntoa(in_addr address);
u_short __stdcall htons(u_short value);
u_short __stdcall ntohs(u_short value);
u_long __stdcall htonl(u_long value);
u_long __stdcall ntohl(u_long value);
int __stdcall WSAStartup(WORD version, WSADATA *data);
int __stdcall WSACleanup();
int __stdcall WSAGetLastError();
int __stdcall __WSAFDIsSet(SOCKET s, fd_set *set);
}

// Winsock's fd_set macros.
#define FD_ZERO(set) ((set)->fd_count = 0)
#define FD_ISSET(s, set) __WSAFDIsSet(static_cast<SOCKET>(s), (set))
#define FD_SET(s, set)                                                                                      \
    do {                                                                                                    \
        u_int i_;                                                                                           \
        for (i_ = 0; i_ < (set)->fd_count; ++i_)                                                            \
            if ((set)->fd_array[i_] == static_cast<SOCKET>(s))                                              \
                break;                                                                                      \
        if (i_ == (set)->fd_count && (set)->fd_count < static_cast<u_int>(FD_SETSIZE))                      \
            (set)->fd_array[(set)->fd_count++] = static_cast<SOCKET>(s);                                    \
    } while (0)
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
