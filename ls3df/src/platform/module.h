// What a module (the DLL, or an executable that includes this) needs of the system to find and
// read its settings, and to stamp time: its own file, an INI file next to it, the high-resolution
// counter. Header only, so that the game's code that includes LS3DF's diagnostics
// (diag/events.h) gets the same functions without linking the engine's platform.
//
// On Windows these are the Win32 calls the engine always made (GetModuleHandleExA, GetModuleFileNameA,
// GetPrivateProfileIntA / StringA, QueryPerformanceCounter). Elsewhere: dladdr for the module's
// file, std::chrono::steady_clock (the monotonic clock, in nanoseconds) and a reader of the INI
// format with GetPrivateProfile's rules (sections and keys without regard to case; the first match;
// the value trimmed, and unquoted for strings; an integer read as far as its digits go). A
// LS3D_FORCE_POSIX build on Windows only checks the POSIX side: there no module file is found.
#pragma once

#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>

#include "win_types.h"

#if LS3D_POSIX
#include <chrono>

#include <sys/stat.h>
#if !defined(_WIN32)
#include <dlfcn.h>
#endif
#endif

namespace ls3d::platform {

#if LS3D_POSIX
constexpr char kPathSeparator = '/';
#else
constexpr char kPathSeparator = '\\';
#endif

// The full path of the module that contains `address` (a function or variable of it), in `path`;
// false when it cannot be found or does not fit.
inline bool ModulePath(const void *address, char *path, size_t size)
{
    if (!size)
        return false;
#if LS3D_POSIX && defined(_WIN32)
    (void)address;
    (void)path;
    return false;
#elif LS3D_POSIX
    Dl_info info = {};
    if (!dladdr(const_cast<void *>(address), &info) || !info.dli_fname)
        return false;
    const size_t n = std::strlen(info.dli_fname);
    if (n + 1 > size)
        return false;
    std::memcpy(path, info.dli_fname, n + 1);
    return true;
#else
    HMODULE module = nullptr;
    if (!GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                            static_cast<LPCSTR>(address), &module))
        return false;
    const DWORD n = GetModuleFileNameA(module, path, static_cast<DWORD>(size));
    return n && n < size;
#endif
}

// `name` in the directory of the module that contains `address`, in `path`; false if it does not fit.
inline bool ModuleFilePath(const void *address, const char *name, char *path, size_t size)
{
    if (!ModulePath(address, path, size))
        return false;
    char *slash = std::strrchr(path, kPathSeparator);
    if (!slash || static_cast<size_t>(slash + 1 - path) + std::strlen(name) + 1 > size)
        return false;
    std::strcpy(slash + 1, name);
    return true;
}

// The link time of the module that contains `address` (its PE header's time stamp: which build); 0
// where modules have none.
inline uint32_t ModuleLinkTime(const void *address)
{
#if LS3D_POSIX
    (void)address;
    return 0;
#else
    HMODULE module = nullptr;
    if (!GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                            static_cast<LPCSTR>(address), &module))
        return 0;
    const auto *dos = reinterpret_cast<const IMAGE_DOS_HEADER *>(module);
    return reinterpret_cast<const IMAGE_NT_HEADERS *>(reinterpret_cast<const uint8_t *>(module) + dos->e_lfanew)
        ->FileHeader.TimeDateStamp;
#endif
}

inline bool FileExists(const char *path)
{
#if LS3D_POSIX
    struct stat st;
    return stat(path, &st) == 0;
#else
    return GetFileAttributesA(path) != INVALID_FILE_ATTRIBUTES;
#endif
}

// ---------------------------------------------------------------- the high-resolution counter

// QueryPerformanceCounter's ticks on Windows; nanoseconds of the monotonic clock elsewhere.
inline int64_t Counter()
{
#if LS3D_POSIX
    return std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now().time_since_epoch())
        .count();
#else
    LARGE_INTEGER now;
    QueryPerformanceCounter(&now);
    return now.QuadPart;
#endif
}

// Counter's ticks per second.
inline int64_t CounterFrequency()
{
#if LS3D_POSIX
    return 1000000000;
#else
    LARGE_INTEGER frequency;
    QueryPerformanceFrequency(&frequency);
    return frequency.QuadPart;
#endif
}

// ---------------------------------------------------------------- INI files

#if LS3D_POSIX
namespace ini_detail {

inline bool EqualNoCase(const char *a, size_t n, const char *b)
{
    for (size_t i = 0; i < n; ++i, ++b) {
        const char x = a[i] >= 'a' && a[i] <= 'z' ? static_cast<char>(a[i] - 32) : a[i];
        const char y = *b >= 'a' && *b <= 'z' ? static_cast<char>(*b - 32) : *b;
        if (!*b || x != y)
            return false;
    }
    return !*b;
}

inline void Trim(const char *&begin, const char *&end)
{
    while (begin < end && (*begin == ' ' || *begin == '\t'))
        ++begin;
    while (end > begin && (end[-1] == ' ' || end[-1] == '\t' || end[-1] == '\r' || end[-1] == '\n'))
        --end;
}

// The value of `key` in `section` of the file at `path` into `value` (trimmed); false when there is none.
inline bool Find(const char *section, const char *key, const char *path, char *value, size_t size)
{
    FILE *f = std::fopen(path, "rb");
    if (!f)
        return false;
    char line[1024];
    bool inSection = false, found = false;
    while (!found && std::fgets(line, sizeof line, f)) {
        const char *begin = line, *end = line + std::strlen(line);
        Trim(begin, end);
        if (begin == end || *begin == ';')
            continue;
        if (*begin == '[') {
            const char *close = static_cast<const char *>(std::memchr(begin, ']', static_cast<size_t>(end - begin)));
            if (!close)
                continue;
            const char *nameBegin = begin + 1, *nameEnd = close;
            Trim(nameBegin, nameEnd);
            inSection = EqualNoCase(nameBegin, static_cast<size_t>(nameEnd - nameBegin), section);
            continue;
        }
        const char *equals = static_cast<const char *>(std::memchr(begin, '=', static_cast<size_t>(end - begin)));
        if (!inSection || !equals)
            continue;
        const char *nameBegin = begin, *nameEnd = equals;
        Trim(nameBegin, nameEnd);
        if (!EqualNoCase(nameBegin, static_cast<size_t>(nameEnd - nameBegin), key))
            continue;
        const char *valueBegin = equals + 1, *valueEnd = end;
        Trim(valueBegin, valueEnd);
        const size_t n = static_cast<size_t>(valueEnd - valueBegin) < size ? static_cast<size_t>(valueEnd - valueBegin)
                                                                            : size - 1;
        std::memcpy(value, valueBegin, n);
        value[n] = 0;
        found = true;
    }
    std::fclose(f);
    return found;
}

}  // namespace ini_detail
#endif

// GetPrivateProfileIntA: the integer of `key` in `section` of the INI file at `path`, `fallback`
// without the key.
inline int IniInt(const char *section, const char *key, int fallback, const char *path)
{
#if LS3D_POSIX
    char value[64];
    if (!ini_detail::Find(section, key, path, value, sizeof value))
        return fallback;
    return static_cast<int>(std::strtol(value, nullptr, 10));
#else
    return static_cast<int>(GetPrivateProfileIntA(section, key, fallback, path));
#endif
}

// GetPrivateProfileStringA: the string of `key` in `section` of the INI file at `path` into `value`,
// `fallback` without the key (cut to fit).
inline void IniString(const char *section, const char *key, const char *fallback, char *value, size_t size,
                      const char *path)
{
    if (!size)
        return;
#if LS3D_POSIX
    char found[1024];
    const char *text = fallback;
    if (ini_detail::Find(section, key, path, found, sizeof found)) {
        size_t n = std::strlen(found);
        if (n >= 2 && (found[0] == '"' || found[0] == '\'') && found[n - 1] == found[0]) {
            found[n - 1] = 0;
            text = found + 1;
        } else {
            text = found;
        }
    }
    std::snprintf(value, size, "%s", text ? text : "");
#else
    GetPrivateProfileStringA(section, key, fallback, value, static_cast<DWORD>(size), path);
#endif
}

}  // namespace ls3d::platform
