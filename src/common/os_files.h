// Thin wrappers of the C runtime's file and directory functions, and the date text (original
// source file 0x006edc30..0x006edf00; all __fastcall).
#pragma once

#include <cstdint>

// LS3D_POSIX, as platform/win_types.h has it: 1 off Windows, or on Windows with LS3D_FORCE_POSIX.
#ifndef LS3D_POSIX
#if defined(_WIN32) && !defined(LS3D_FORCE_POSIX)
#define LS3D_POSIX 0
#else
#define LS3D_POSIX 1
#endif
#endif

#if !LS3D_POSIX
#include <io.h>
#elif defined(_WIN32)
#include <io.h>   // (MinGW, for LS3D_FORCE_POSIX checks: its own _finddata_t, which its headers rename)
#else
// Off Windows: the C runtime's _findfirst record and attributes, with MSVC's values.
struct _finddata_t {
    unsigned attrib;        // _A_SUBDIR, _A_RDONLY, else _A_NORMAL
    int64_t time_create;    // seconds since 1970 (the last change of the file's status)
    int64_t time_access;
    int64_t time_write;
    uint32_t size;          // (32 bits, as MSVC's _fsize_t)
    char name[260];
};
constexpr unsigned _A_NORMAL = 0x00;
constexpr unsigned _A_RDONLY = 0x01;
constexpr unsigned _A_HIDDEN = 0x02;
constexpr unsigned _A_SUBDIR = 0x10;
#endif
#if LS3D_POSIX
// The Win32 attributes the callers pass to SetAttributes, with Windows' values. Only
// FILE_ATTRIBUTE_READONLY (the write permissions) has an effect here.
#ifndef FILE_ATTRIBUTE_READONLY
#define FILE_ATTRIBUTE_READONLY 0x00000001
#endif
#ifndef FILE_ATTRIBUTE_DIRECTORY
#define FILE_ATTRIBUTE_DIRECTORY 0x00000010
#endif
#ifndef FILE_ATTRIBUTE_NORMAL
#define FILE_ATTRIBUTE_NORMAL 0x00000080
#endif
#endif

// Off Windows every path below goes through ci_path::Resolve: '\\' or '/' between the parts, the parts
// in any case.

// The file can be opened for reading.
bool FileExists(const char *path);                  // 0x006edc30
int MakeDirectory(const char *path);                // 0x006edc60 (_mkdir: 0 or -1)
int ChangeDirectory(const char *path);              // 0x006edc70 (_chdir: 0 or -1)
// The current directory into `buffer` (_getcwd; null when it does not fit; part 9i-v).
char *GetCurrentDir(char *buffer, int size);        // 0x006edc80 (DS 0x00739140)
bool RenameFile(const char *from, const char *to);  // 0x006edc90 (MoveFileA)
// RemoveDirectoryA, DeleteFileA, SetFileAttributesA: done (part 9i-v).
bool RemoveDir(const char *path);                   // 0x006edca0 (DS 0x00739180)
bool DeleteFileAt(const char *path);                // 0x006edcb0 (DS 0x007391a0)
bool SetAttributes(const char *path, uint32_t attributes);   // 0x006edcc0 (DS 0x007391c0)
// _findfirst / _findnext / _findclose. Off Windows: the pattern's last part may hold '*' and '?', matched
// without regard to case as Windows does ("*.*" matches every name); the rest names a directory.
intptr_t FileFindFirst(const char *pattern, _finddata_t *data);   // 0x006edcd0
int FileFindNext(intptr_t handle, _finddata_t *data);             // 0x006edce0
void FileFindClose(intptr_t handle);                              // 0x006edcf0

// Everything in directory `path` deleted (read-only too; its directories first emptied, then removed); the
// current directory kept. False when a directory could not be removed (the rest left), when nothing was
// found, or (fix) when `path` could not be entered (part 9i-v).
bool DeleteDirectoryTree(const char *path);         // 0x006e9170 (DS 0x00733350)

// The local date and time as "d. mm. yyyy  hh:mm", or for a file name "d_mm_yyyy--h_m_s".
// The text is kept and only made again when the hour or the minute changed (whichever format
// was asked for then); returns whether it was made anew.
bool GetDateString(const char **text, bool forFileName);          // 0x006edd30
