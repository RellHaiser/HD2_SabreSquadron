// The registry calls the game makes (the CD key, the language, the video set-up, GameSpy's unique id), off Windows.
//
// There is no registry there: the values live in registry.ini beside the executable (the game's folder), one section
// per key, named as the key's full path ("[HKEY_LOCAL_MACHINE\Software\Illusion Softworks\Hidden & Dangerous 2]"),
// and one line per value:
//
//   key=ABCD-EFGH-...            a string (REG_SZ)
//   LS3D_setup=hex:0c,00,00,...  any other type, as bytes, the way .reg files write them
//
// Keys and values are found without regard to case, as Windows does. A value the game sets rewrites the file. Only
// the calls the game makes, with the parameters it passes, are here; included by common/win_shim.h, never on Windows.
#pragma once

#include <cctype>
#include <cstdio>
#include <cstring>
#include <mutex>
#include <string>
#include <utility>
#include <vector>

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

namespace win_shim::registry {

struct S_Value {
    std::string name;
    DWORD type;
    std::string data;   // the bytes (a string's without its terminator)
};
struct S_Key {
    std::string path;
    std::vector<S_Value> values;
};

inline bool SameName(const std::string &a, const char *b)
{
    const size_t n = std::strlen(b);
    if (a.size() != n)
        return false;
    for (size_t i = 0; i < n; ++i)
        if (std::tolower(static_cast<unsigned char>(a[i])) != std::tolower(static_cast<unsigned char>(b[i])))
            return false;
    return true;
}

// The file: registry.ini in the executable's folder.
inline std::string FilePath()
{
    char path[1024];
    if (!GetModuleFileNameA(nullptr, path, sizeof path))
        return "registry.ini";
    if (char *slash = std::strrchr(path, '\\'))
        slash[1] = '\0';
    return ci_path::Resolve((std::string(path) + "registry.ini").c_str());
}

// The whole registry, read once; and its lock.
struct S_Store {
    std::mutex mutex;
    std::vector<S_Key> keys;
    bool loaded = false;

    void Load()
    {
        if (loaded)
            return;
        loaded = true;
        FILE *file = std::fopen(FilePath().c_str(), "rb");
        if (!file)
            return;
        char line[4096];
        S_Key *key = nullptr;
        while (std::fgets(line, sizeof line, file)) {
            line[std::strcspn(line, "\r\n")] = '\0';
            if (line[0] == '[') {
                char *end = std::strrchr(line, ']');
                if (!end)
                    continue;
                *end = '\0';
                keys.push_back({line + 1, {}});
                key = &keys.back();
                continue;
            }
            char *equals = std::strchr(line, '=');
            if (!key || !equals || line[0] == ';' || line[0] == '#')
                continue;
            *equals = '\0';
            S_Value value{line, REG_SZ, equals + 1};
            if (value.data.compare(0, 4, "hex:") == 0) {
                // hex:<type>: names another type than REG_BINARY ("hex(4):" is a REG_DWORD's bytes).
                value.type = REG_BINARY;
                std::string bytes;
                for (const char *p = value.data.c_str() + 4; *p;) {
                    unsigned byte;
                    int used;
                    if (std::sscanf(p, "%2x%n", &byte, &used) != 1)
                        break;
                    bytes += static_cast<char>(byte);
                    p += used;
                    if (*p == ',')
                        ++p;
                }
                value.data = bytes;
            } else if (value.data.compare(0, 4, "hex(") == 0) {
                value.type = static_cast<DWORD>(std::strtoul(value.data.c_str() + 4, nullptr, 16));
                const size_t colon = value.data.find(':');
                std::string bytes;
                for (const char *p = colon == std::string::npos ? "" : value.data.c_str() + colon + 1; *p;) {
                    unsigned byte;
                    int used;
                    if (std::sscanf(p, "%2x%n", &byte, &used) != 1)
                        break;
                    bytes += static_cast<char>(byte);
                    p += used;
                    if (*p == ',')
                        ++p;
                }
                value.data = bytes;
            }
            key->values.push_back(value);
        }
        std::fclose(file);
    }

    bool Save() const
    {
        FILE *file = std::fopen(FilePath().c_str(), "wb");
        if (!file)
            return false;
        for (const S_Key &key : keys) {
            std::fprintf(file, "[%s]\n", key.path.c_str());
            for (const S_Value &value : key.values) {
                if (value.type == REG_SZ || value.type == REG_EXPAND_SZ) {
                    std::fprintf(file, "%s=%s\n", value.name.c_str(), value.data.c_str());
                    continue;
                }
                if (value.type == REG_BINARY)
                    std::fprintf(file, "%s=hex:", value.name.c_str());
                else
                    std::fprintf(file, "%s=hex(%x):", value.name.c_str(), static_cast<unsigned>(value.type));
                for (size_t i = 0; i < value.data.size(); ++i)
                    std::fprintf(file, i ? ",%02x" : "%02x", static_cast<unsigned char>(value.data[i]));
                std::fputc('\n', file);
            }
            std::fputc('\n', file);
        }
        return std::fclose(file) == 0;
    }

    S_Key *Find(const std::string &path)
    {
        for (S_Key &key : keys)
            if (SameName(key.path, path.c_str()))
                return &key;
        return nullptr;
    }
};
inline S_Store &Store()
{
    static S_Store store;
    return store;
}

// An open key: its path. (The roots are their own values, not open keys.)
struct S_Handle {
    std::string path;
};

inline std::string PathOf(HKEY root, const char *subKey)
{
    std::string path = root == HKEY_LOCAL_MACHINE ? "HKEY_LOCAL_MACHINE" : root == HKEY_CURRENT_USER ? "HKEY_CURRENT_USER"
                                                                                                      : reinterpret_cast<S_Handle *>(root)->path;
    if (subKey && *subKey)
        path += std::string("\\") + subKey;
    return path;
}

}  // namespace win_shim::registry

inline LSTATUS RegOpenKeyExA(HKEY root, const char *subKey, DWORD, REGSAM, HKEY *result)
{
    using namespace win_shim::registry;
    std::lock_guard<std::mutex> lock(Store().mutex);
    Store().Load();
    const std::string path = PathOf(root, subKey);
    if (!Store().Find(path))
        return ERROR_FILE_NOT_FOUND;
    *result = reinterpret_cast<HKEY>(new S_Handle{path});
    return ERROR_SUCCESS;
}
inline LSTATUS RegOpenKeyA(HKEY root, const char *subKey, HKEY *result)
{
    return RegOpenKeyExA(root, subKey, 0, KEY_ALL_ACCESS, result);
}

inline LSTATUS RegCreateKeyExA(HKEY root, const char *subKey, DWORD, char *, DWORD, REGSAM, void *, HKEY *result,
                               DWORD *disposition)
{
    using namespace win_shim::registry;
    std::lock_guard<std::mutex> lock(Store().mutex);
    Store().Load();
    const std::string path = PathOf(root, subKey);
    const bool exists = Store().Find(path) != nullptr;
    if (!exists)
        Store().keys.push_back({path, {}});
    if (disposition)
        *disposition = exists ? REG_OPENED_EXISTING_KEY : REG_CREATED_NEW_KEY;
    *result = reinterpret_cast<HKEY>(new S_Handle{path});
    return ERROR_SUCCESS;
}

inline LSTATUS RegCloseKey(HKEY key)
{
    if (key == HKEY_LOCAL_MACHINE || key == HKEY_CURRENT_USER)
        return ERROR_SUCCESS;
    delete reinterpret_cast<win_shim::registry::S_Handle *>(key);
    return ERROR_SUCCESS;
}

// As Windows': `data` null asks for the size only; a size too small is ERROR_MORE_DATA with the size needed. A
// string's size counts its terminator.
inline LSTATUS RegQueryValueExA(HKEY key, const char *name, DWORD *, DWORD *type, BYTE *data, DWORD *size)
{
    using namespace win_shim::registry;
    std::lock_guard<std::mutex> lock(Store().mutex);
    Store().Load();
    S_Key *found = Store().Find(reinterpret_cast<S_Handle *>(key)->path);
    if (!found)
        return ERROR_FILE_NOT_FOUND;
    for (const S_Value &value : found->values) {
        if (!SameName(value.name, name ? name : ""))
            continue;
        const bool text = value.type == REG_SZ || value.type == REG_EXPAND_SZ;
        const DWORD needed = static_cast<DWORD>(value.data.size() + (text ? 1 : 0));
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
    return ERROR_FILE_NOT_FOUND;
}

inline LSTATUS RegSetValueExA(HKEY key, const char *name, DWORD, DWORD type, const BYTE *data, DWORD size)
{
    using namespace win_shim::registry;
    std::lock_guard<std::mutex> lock(Store().mutex);
    Store().Load();
    S_Key *found = Store().Find(reinterpret_cast<S_Handle *>(key)->path);
    if (!found)
        return ERROR_FILE_NOT_FOUND;
    std::string bytes(reinterpret_cast<const char *>(data), size);
    if ((type == REG_SZ || type == REG_EXPAND_SZ) && bytes.find('\0') != std::string::npos)
        bytes.resize(bytes.find('\0'));
    S_Value *value = nullptr;
    for (S_Value &v : found->values)
        if (SameName(v.name, name ? name : ""))
            value = &v;
    if (!value) {
        found->values.push_back({name ? name : "", type, {}});
        value = &found->values.back();
    }
    value->type = type;
    value->data = bytes;
    return Store().Save() ? ERROR_SUCCESS : ERROR_ACCESS_DENIED;
}
