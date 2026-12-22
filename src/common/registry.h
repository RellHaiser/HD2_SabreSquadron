// The registry calls the game makes (the CD key and GameSpy's unique id; the set-up and the language are read from
// their own keys, game/setup_settings.h), over the settings store (common/settings_store.h: settings.ini in the user
// data directory). Windows' registry is not read or written.
//
// Portable builds only (LS3D_PORTABLE: off Windows, and 64-bit Windows); the 32-bit reference build calls Windows'
// registry itself. The game's calls keep their Win32 names: these macros send them here. Off Windows this header
// declares the registry's types and values too. Only the calls the game makes, with the parameters it passes, are
// here. Included by common/win_shim.h, never on its own.
#pragma once

#include <cstring>
#include <mutex>
#include <string>

#include "common/settings_store.h"

#if LS3D_POSIX
typedef struct HKEY__ *HKEY;
typedef DWORD REGSAM;
typedef LONG LSTATUS;

#define HKEY_CURRENT_USER (reinterpret_cast<HKEY>(static_cast<uintptr_t>(0x80000001u)))
#define HKEY_LOCAL_MACHINE (reinterpret_cast<HKEY>(static_cast<uintptr_t>(0x80000002u)))
#define KEY_QUERY_VALUE 0x0001u
#define KEY_SET_VALUE 0x0002u
#define KEY_READ 0x20019u
#define KEY_ALL_ACCESS 0xF003Fu
#define REG_NONE 0u
#define REG_SZ 1u
#define REG_EXPAND_SZ 2u
#define REG_BINARY 3u
#define REG_DWORD 4u
#define REG_CREATED_NEW_KEY 1u
#define REG_OPENED_EXISTING_KEY 2u
#define ERROR_MORE_DATA 234L
#endif

namespace win_shim::registry {

// An open key: its path, the store's section. (The roots are their own values, not open keys.)
struct S_Handle {
    std::string path;
};

inline std::string PathOf(HKEY root, const char *subKey)
{
    std::string path = root == HKEY_LOCAL_MACHINE  ? "HKEY_LOCAL_MACHINE"
                       : root == HKEY_CURRENT_USER ? "HKEY_CURRENT_USER"
                                                   : reinterpret_cast<S_Handle *>(root)->path;
    if (subKey && *subKey)
        path += std::string("\\") + subKey;
    return path;
}

inline LSTATUS OpenKeyEx(HKEY root, const char *subKey, DWORD, REGSAM, HKEY *result)
{
    const std::string path = PathOf(root, subKey);
    if (!settings::Store().HasSection(path))
        return ERROR_FILE_NOT_FOUND;
    *result = reinterpret_cast<HKEY>(new S_Handle{path});
    return ERROR_SUCCESS;
}
inline LSTATUS OpenKey(HKEY root, const char *subKey, HKEY *result)
{
    return OpenKeyEx(root, subKey, 0, KEY_ALL_ACCESS, result);
}

inline LSTATUS CreateKeyEx(HKEY root, const char *subKey, DWORD, char *, DWORD, REGSAM, const void *, HKEY *result,
                           DWORD *disposition)
{
    const std::string path = PathOf(root, subKey);
    const bool made = settings::Store().AddSection(path);
    if (disposition)
        *disposition = made ? REG_CREATED_NEW_KEY : REG_OPENED_EXISTING_KEY;
    *result = reinterpret_cast<HKEY>(new S_Handle{path});
    return ERROR_SUCCESS;
}

inline LSTATUS CloseKey(HKEY key)
{
    if (key == HKEY_LOCAL_MACHINE || key == HKEY_CURRENT_USER)
        return ERROR_SUCCESS;
    delete reinterpret_cast<S_Handle *>(key);
    return ERROR_SUCCESS;
}

// As Windows': `data` null asks for the size only; a size too small is ERROR_MORE_DATA with the size needed. A
// string's size counts its terminator.
inline LSTATUS QueryValueEx(HKEY key, const char *name, DWORD *, DWORD *type, BYTE *data, DWORD *size)
{
    settings::S_Value value;
    if (!key)
        return ERROR_FILE_NOT_FOUND;
    if (!settings::Store().Get(reinterpret_cast<S_Handle *>(key)->path, name ? name : "", value))
        return ERROR_FILE_NOT_FOUND;
    const DWORD needed = static_cast<DWORD>(value.data.size() + (settings::IsText(value.type) ? 1 : 0));
    if (type)
        *type = value.type;
    if (data && size && *size < needed) {
        *size = needed;
        return ERROR_MORE_DATA;
    }
    if (data)
        std::memcpy(data, value.data.c_str(), needed);
    if (size)
        *size = needed;
    return ERROR_SUCCESS;
}

inline LSTATUS SetValueEx(HKEY key, const char *name, DWORD, DWORD type, const BYTE *data, DWORD size)
{
    if (!key)
        return ERROR_FILE_NOT_FOUND;
    const std::string bytes(reinterpret_cast<const char *>(data), size);
    return settings::Store().Set(reinterpret_cast<S_Handle *>(key)->path, name ? name : "", type, bytes)
               ? ERROR_SUCCESS
               : ERROR_ACCESS_DENIED;
}

}  // namespace win_shim::registry

// Function-like, so `(::RegOpenKeyExA)(...)` still names Windows' own (the tests).
#define RegOpenKeyExA(...) win_shim::registry::OpenKeyEx(__VA_ARGS__)
#define RegOpenKeyA(...) win_shim::registry::OpenKey(__VA_ARGS__)
#define RegCreateKeyExA(...) win_shim::registry::CreateKeyEx(__VA_ARGS__)
#define RegCloseKey(...) win_shim::registry::CloseKey(__VA_ARGS__)
#define RegQueryValueExA(...) win_shim::registry::QueryValueEx(__VA_ARGS__)
#define RegSetValueExA(...) win_shim::registry::SetValueEx(__VA_ARGS__)
