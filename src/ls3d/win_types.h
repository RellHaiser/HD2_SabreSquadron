// The Win32 terms the engine's interfaces are written in (HRESULT, DWORD, GUID, __stdcall, ...), on
// every platform.
//
// On Windows they come from <windows.h>. Elsewhere this header declares the few the engine uses,
// with their Win32 sizes (DWORD and LONG stay 32 bits on LP64 systems), and the calling-convention
// keywords expand to the compiler's default: off Windows there is no binary to stay compatible with,
// and the engine and its client are built with the same header.
//
// LS3D_POSIX is 1 when the build is not a Windows one: off Windows, or on Windows with
// LS3D_FORCE_POSIX defined (a MinGW build that checks the POSIX side on a Windows machine).
//
// LS3D_PORTABLE is 1 when the build has only the portable backends (SDL3's window and input, OpenGL
// or SDL_GPU, OpenAL Soft, FFmpeg): every build but 32-bit Windows, the reference, which also has
// Direct3D 8, DirectSound, DirectInput, Bink and DirectShow.
#pragma once
// (Also a named guard: the engine's copy and the game's mirror can meet in one file, and #pragma once
// knows them as two headers.)
#ifndef LS3D_WIN_TYPES_H
#define LS3D_WIN_TYPES_H

#include <cstdint>

#if defined(_WIN32) && !defined(LS3D_FORCE_POSIX)
#define LS3D_POSIX 0
#include <windows.h>
#else
#define LS3D_POSIX 1
#endif

#if LS3D_POSIX || defined(_WIN64)
#define LS3D_PORTABLE 1
#else
#define LS3D_PORTABLE 0
#endif

// A function the shared library exports (the Windows build also lists its exports in its .def file).
#if defined(_WIN32)
#define LS3D_EXPORT __declspec(dllexport)
#else
#define LS3D_EXPORT __attribute__((visibility("default")))
#endif

#if LS3D_POSIX

// ---------------------------------------------------------------- calling conventions

// (MinGW's own headers define these already; LS3D_FORCE_POSIX keeps them.)
#ifndef __stdcall
#define __stdcall
#endif
#ifndef __cdecl
#define __cdecl
#endif
#ifndef __fastcall
#define __fastcall
#endif
#ifndef __thiscall
#define __thiscall
#endif
#ifndef WINAPI
#define WINAPI
#endif
#ifndef CALLBACK
#define CALLBACK
#endif

// ---------------------------------------------------------------- types

typedef int32_t HRESULT;
typedef int32_t LONG;
typedef uint32_t ULONG;
typedef uint32_t DWORD;
typedef uint16_t WORD;
typedef uint16_t USHORT;
typedef uint8_t BYTE;
typedef char CHAR;
typedef int BOOL;
typedef int INT;
typedef unsigned int UINT;
typedef void *LPVOID;
typedef const void *LPCVOID;
typedef char *LPSTR;
typedef const char *LPCSTR;
typedef void *HANDLE;

#ifndef MAX_PATH
#define MAX_PATH 260
#endif
#ifndef LOWORD
#define LOWORD(l) static_cast<WORD>(static_cast<uint32_t>(l) & 0xffff)
#define HIWORD(l) static_cast<WORD>((static_cast<uint32_t>(l) >> 16) & 0xffff)
#endif
#define THREAD_PRIORITY_NORMAL 0

#ifndef TRUE
#define TRUE 1
#endif
#ifndef FALSE
#define FALSE 0
#endif

// Window and module handles: opaque here (the engine only stores and passes them).
typedef struct HWND__ *HWND;
typedef struct HINSTANCE__ *HINSTANCE;
typedef struct HMENU__ *HMENU;
typedef HINSTANCE HMODULE;

typedef struct tagRECT {
    LONG left;
    LONG top;
    LONG right;
    LONG bottom;
} RECT;

typedef struct tagPOINT {
    LONG x;
    LONG y;
} POINT;

// The header of a .bmp file and of its pixels, as the files store them.
#pragma pack(push, 2)
typedef struct tagBITMAPFILEHEADER {
    WORD bfType;
    DWORD bfSize;
    WORD bfReserved1;
    WORD bfReserved2;
    DWORD bfOffBits;
} BITMAPFILEHEADER;
#pragma pack(pop)

typedef struct tagBITMAPINFOHEADER {
    DWORD biSize;
    LONG biWidth;
    LONG biHeight;
    WORD biPlanes;
    WORD biBitCount;
    DWORD biCompression;
    DWORD biSizeImage;
    LONG biXPelsPerMeter;
    LONG biYPelsPerMeter;
    DWORD biClrUsed;
    DWORD biClrImportant;
} BITMAPINFOHEADER;

typedef struct tagRGBQUAD {
    BYTE rgbBlue;
    BYTE rgbGreen;
    BYTE rgbRed;
    BYTE rgbReserved;
} RGBQUAD;

#ifndef BI_RGB
#define BI_RGB 0
#endif

// User32's rectangle helpers, as Windows has them (an empty rectangle: right <= left or bottom <= top).
inline BOOL IsRectEmpty(const RECT *r) { return r->right <= r->left || r->bottom <= r->top; }
inline BOOL SetRect(RECT *r, int left, int top, int right, int bottom)
{
    *r = {left, top, right, bottom};
    return TRUE;
}
inline BOOL SetRectEmpty(RECT *r) { return SetRect(r, 0, 0, 0, 0); }
inline BOOL CopyRect(RECT *to, const RECT *from)
{
    *to = *from;
    return TRUE;
}
inline BOOL EqualRect(const RECT *a, const RECT *b)
{
    return a->left == b->left && a->top == b->top && a->right == b->right && a->bottom == b->bottom;
}
inline BOOL IntersectRect(RECT *out, const RECT *a, const RECT *b)
{
    RECT r = {a->left > b->left ? a->left : b->left, a->top > b->top ? a->top : b->top,
              a->right < b->right ? a->right : b->right, a->bottom < b->bottom ? a->bottom : b->bottom};
    if (IsRectEmpty(&r)) {
        SetRectEmpty(out);
        return FALSE;
    }
    *out = r;
    return TRUE;
}

// A file time (100 ns units since 1601), as the model and animation files store it.
typedef struct _FILETIME {
    DWORD dwLowDateTime;
    DWORD dwHighDateTime;
} FILETIME, *PFILETIME, *LPFILETIME;

typedef struct _GUID {
    uint32_t Data1;
    uint16_t Data2;
    uint16_t Data3;
    uint8_t Data4[8];
} GUID;
typedef GUID *LPGUID;
typedef GUID CLSID;
typedef GUID IID;
typedef const GUID &REFGUID;
typedef const GUID &REFCLSID;
typedef const GUID &REFIID;

inline bool operator==(const GUID &a, const GUID &b)
{
    return a.Data1 == b.Data1 && a.Data2 == b.Data2 && a.Data3 == b.Data3 && a.Data4[0] == b.Data4[0] &&
           a.Data4[1] == b.Data4[1] && a.Data4[2] == b.Data4[2] && a.Data4[3] == b.Data4[3] &&
           a.Data4[4] == b.Data4[4] && a.Data4[5] == b.Data4[5] && a.Data4[6] == b.Data4[6] && a.Data4[7] == b.Data4[7];
}
inline bool operator!=(const GUID &a, const GUID &b) { return !(a == b); }

// 8-byte aligned as on Windows (the i386 System V ABI aligns 64-bit members to 4 only).
typedef union alignas(8) _LARGE_INTEGER {
    struct {
        DWORD LowPart;
        LONG HighPart;
    };
    struct {
        DWORD LowPart;
        LONG HighPart;
    } u;
    int64_t QuadPart;
} LARGE_INTEGER;

// ---------------------------------------------------------------- result codes

#ifndef MAKE_HRESULT
#define MAKE_HRESULT(sev, fac, code) \
    static_cast<HRESULT>((static_cast<uint32_t>(sev) << 31) | (static_cast<uint32_t>(fac) << 16) | static_cast<uint32_t>(code))
#endif
#define S_OK static_cast<HRESULT>(0)
#define S_FALSE static_cast<HRESULT>(1)
#define E_NOTIMPL static_cast<HRESULT>(0x80004001u)
#define E_NOINTERFACE static_cast<HRESULT>(0x80004002u)
#define E_POINTER static_cast<HRESULT>(0x80004003u)
#define E_FAIL static_cast<HRESULT>(0x80004005u)
#define E_ACCESSDENIED static_cast<HRESULT>(0x80070005u)
#define E_OUTOFMEMORY static_cast<HRESULT>(0x8007000Eu)
#define E_INVALIDARG static_cast<HRESULT>(0x80070057u)
#define CLASS_E_NOAGGREGATION static_cast<HRESULT>(0x80040110u)
#define REGDB_E_CLASSNOTREG static_cast<HRESULT>(0x80040154u)

#ifndef SUCCEEDED
#define SUCCEEDED(hr) (static_cast<HRESULT>(hr) >= 0)
#endif
#ifndef FAILED
#define FAILED(hr) (static_cast<HRESULT>(hr) < 0)
#endif

static_assert(sizeof(GUID) == 16, "GUID layout");
static_assert(sizeof(RECT) == 16 && sizeof(POINT) == 8, "RECT, POINT layout");
static_assert(sizeof(BITMAPFILEHEADER) == 14 && sizeof(BITMAPINFOHEADER) == 40, "bitmap header layout");
static_assert(sizeof(LARGE_INTEGER) == 8 && alignof(LARGE_INTEGER) == 8, "LARGE_INTEGER layout");

#endif  // LS3D_POSIX

#endif  // LS3D_WIN_TYPES_H
