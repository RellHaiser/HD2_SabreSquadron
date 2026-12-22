// The part of the Win32 file API rw_data uses, for builds that are not Windows ones (LS3D_POSIX),
// implemented in dta_posix.cpp over POSIX file descriptors.
//
// The DLL's code calls the Win32 functions directly, and the Windows build keeps doing so unchanged
// (it is compared with the original DLL); elsewhere the same calls land here. Every name goes through
// ci_path::Resolve first, so the game's "Maps\\Mission01\\..." names work on case-sensitive file
// systems. The emulation keeps the Win32 behaviours rw_data relies on: opening a directory fails,
// MoveFileA does not replace an existing file, a read-only file cannot be opened for writing.
// What it leaves out: share modes (nothing locks), the hidden attribute, and file times finer than
// the file system's.
#pragma once

#include "platform/win_types.h"

#if LS3D_POSIX

#include <cstdint>

namespace dta_posix {

constexpr DWORD GENERIC_READ = 0x80000000u;
constexpr DWORD GENERIC_WRITE = 0x40000000u;
constexpr DWORD FILE_SHARE_READ = 0x1;
constexpr DWORD CREATE_ALWAYS = 2;
constexpr DWORD OPEN_EXISTING = 3;
constexpr DWORD OPEN_ALWAYS = 4;
constexpr DWORD FILE_ATTRIBUTE_READONLY = 0x1;
constexpr DWORD FILE_ATTRIBUTE_HIDDEN = 0x2;
constexpr DWORD FILE_ATTRIBUTE_DIRECTORY = 0x10;
constexpr DWORD FILE_ATTRIBUTE_NORMAL = 0x80;
constexpr DWORD FILE_FLAG_RANDOM_ACCESS = 0x10000000u;
constexpr DWORD FILE_BEGIN = 0;
constexpr DWORD FILE_CURRENT = 1;
constexpr DWORD FILE_END = 2;
constexpr DWORD INVALID_SET_FILE_POINTER = 0xFFFFFFFFu;
constexpr DWORD INVALID_FILE_ATTRIBUTES = 0xFFFFFFFFu;
constexpr DWORD NO_ERROR = 0;
constexpr UINT MB_OK = 0;

// An open file is a heap object (so nullptr, which rw_data uses for "no FQL file", is never a file).
#define INVALID_HANDLE_VALUE (reinterpret_cast<HANDLE>(static_cast<intptr_t>(-1)))

HANDLE CreateFileA(const char *name, DWORD access, DWORD share, void *security, DWORD disposition,
                   DWORD flagsAndAttributes, HANDLE templateFile);
BOOL ReadFile(HANDLE file, void *buffer, DWORD size, DWORD *read, void *overlapped);
BOOL WriteFile(HANDLE file, const void *buffer, DWORD size, DWORD *written, void *overlapped);
// `high` must be null: positions are 32-bit, as in the archives.
DWORD SetFilePointer(HANDLE file, LONG distance, LONG *high, DWORD method);
BOOL CloseHandle(HANDLE file);
BOOL FlushFileBuffers(HANDLE file);
// The last-write time (the others are given the same value).
BOOL GetFileTime(HANDLE file, FILETIME *creation, FILETIME *access, FILETIME *write);
// The error of the last failed call of this thread (errno values, 0 = NO_ERROR).
DWORD GetLastError();

BOOL DeleteFileA(const char *name);
BOOL MoveFileA(const char *from, const char *to);
BOOL CopyFileA(const char *from, const char *to, BOOL failIfExists);
// FILE_ATTRIBUTE_DIRECTORY, _READONLY (no write permission for the owner) or _NORMAL.
DWORD GetFileAttributesA(const char *name);
// Only FILE_ATTRIBUTE_READONLY has an effect: it takes away or gives back the write permissions.
BOOL SetFileAttributesA(const char *name, DWORD attributes);
// Writes the message to stderr.
int MessageBoxA(HWND window, const char *text, const char *caption, UINT type);

} // namespace dta_posix

using namespace dta_posix;

#endif  // LS3D_POSIX
