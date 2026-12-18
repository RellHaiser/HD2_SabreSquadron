// The Microsoft C runtime's own functions the game calls, and MSVC's calling-convention keywords, on every platform.
//
// On Windows they are the C runtime's (<malloc.h>, <string.h>): the reference build's calls stay what
// they were. Elsewhere this header defines the few the game uses under the same names, with the same
// behaviour. (A LS3D_FORCE_POSIX check build with MinGW keeps MinGW's, which its headers declare. This header
// tests _WIN32 only: it must not bring <windows.h>, whose macros rename the game's SendMessage and others.)
#pragma once

#include <cstddef>
#include <cstdlib>
#include <cstring>

#if defined(_WIN32)
#include <malloc.h>
#else
#include <cctype>
#include <strings.h>

// The calling conventions the game's declarations name (as ls3d/win_types.h: the compiler's default here).
#ifndef __stdcall
#define __stdcall
#endif
#ifndef __cdecl
#define __cdecl
#endif
#ifndef __fastcall
#define __fastcall
#endif

// _aligned_malloc / _aligned_free: a block aligned to `alignment` (a power of two); like the C runtime's,
// a 0-byte block is a block, not a failure.
inline void *_aligned_malloc(size_t size, size_t alignment)
{
    void *p = nullptr;
    if (alignment < sizeof(void *))
        alignment = sizeof(void *);
    return posix_memalign(&p, alignment, size ? size : 1) == 0 ? p : nullptr;
}
inline void _aligned_free(void *p) { std::free(p); }

// _stricmp / _strnicmp: compared as lower case ASCII (the C locale's).
inline int _stricmp(const char *a, const char *b) { return strcasecmp(a, b); }
inline int _strnicmp(const char *a, const char *b, size_t count) { return strncasecmp(a, b, count); }

// _strlwr / _strupr: the text changed in place (ASCII letters, the C locale's), and returned.
inline char *_strlwr(char *text)
{
    for (char *p = text; *p; ++p)
        *p = static_cast<char>(std::tolower(static_cast<unsigned char>(*p)));
    return text;
}
inline char *_strupr(char *text)
{
    for (char *p = text; *p; ++p)
        *p = static_cast<char>(std::toupper(static_cast<unsigned char>(*p)));
    return text;
}
#endif
