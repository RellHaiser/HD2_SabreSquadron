// The user data directory: where the game writes what belongs to its player (decision 5 of
// docs/Cross_Platform_64bit_Plan.md). Today the settings file (common/settings_store.h) is the only writer that asks for it;
// the plan lists the others (profiles, saves, logs, screenshots, crash reports) and what moving them would take.
//
// It is the game's folder (the executable's) when the game can write there, as the original always does. Otherwise:
//   Linux, FreeBSD   $XDG_DATA_HOME/HD2SabreSquadron, or ~/.local/share/HD2SabreSquadron when XDG_DATA_HOME is unset or
//                    not absolute (the XDG Base Directory rules)
//   macOS            ~/Library/Application Support/HD2SabreSquadron
//   Windows          %APPDATA%\HD2SabreSquadron (a 64-bit build in Program Files: no virtualisation for it)
// The fallback is created when it is first asked for. Paths are the platform's own ('/' off Windows), ending in the
// separator.
//
// Portable builds only (LS3D_PORTABLE: off Windows, and 64-bit Windows): included by common/win_shim.h, which declares
// what it uses (GetModuleFileNameA off Windows); include that instead. The 32-bit reference build never sees it.
#pragma once

#include <cstdio>
#include <cstdlib>
#include <mutex>
#include <string>

#if LS3D_POSIX && !defined(_WIN32)
#include <sys/stat.h>
#else
#include <direct.h>   // _mkdir (MSVC, and MinGW's LS3D_FORCE_POSIX checks)
#endif

namespace user_data {

// The folder's name under the platform's user data directory.
constexpr const char kName[] = "HD2SabreSquadron";

enum class E_Platform { WINDOWS, MACOS, UNIX };

#if !LS3D_POSIX || defined(_WIN32)   // (a LS3D_FORCE_POSIX check build on Windows: its environment is Windows')
constexpr E_Platform kPlatform = E_Platform::WINDOWS;
constexpr char kSeparator = '\\';
#elif defined(__APPLE__)
constexpr E_Platform kPlatform = E_Platform::MACOS;
constexpr char kSeparator = '/';
#else
constexpr E_Platform kPlatform = E_Platform::UNIX;
constexpr char kSeparator = '/';
#endif

// `dir` with the separator at its end.
inline std::string WithSeparator(std::string dir, char separator = kSeparator)
{
    if (!dir.empty() && dir.back() != '/' && dir.back() != '\\')
        dir += separator;
    return dir;
}

// The fallback for `platform`, from its environment's values (null when unset); empty when they name no home.
inline std::string FallbackDirectory(E_Platform platform, const char *xdgDataHome, const char *home, const char *appData)
{
    switch (platform) {
    case E_Platform::WINDOWS:
        return appData && *appData ? WithSeparator(appData, '\\') + kName + '\\' : std::string();
    case E_Platform::MACOS:
        return home && *home ? WithSeparator(home, '/') + "Library/Application Support/" + kName + '/' : std::string();
    case E_Platform::UNIX:
        // A relative XDG_DATA_HOME is invalid and ignored, as the specification asks.
        if (xdgDataHome && xdgDataHome[0] == '/')
            return WithSeparator(xdgDataHome, '/') + kName + '/';
        return home && *home ? WithSeparator(home, '/') + ".local/share/" + kName + '/' : std::string();
    }
    return std::string();
}

// The executable's folder in the platform's form, with its separator; empty when unknown.
inline std::string GameDirectory()
{
    char path[4096];
    const DWORD length = GetModuleFileNameA(nullptr, path, sizeof path);
    if (!length || length >= sizeof path)
        return std::string();
    std::string dir(path, length);
    const size_t slash = dir.find_last_of("\\/");
    if (slash == std::string::npos)
        return std::string();
    dir.resize(slash + 1);
    if (kSeparator == '/')
        for (char &c : dir)
            if (c == '\\')
                c = '/';
    return dir;
}

// A file can be made in `dir` (and removed again): tried, as permissions alone do not tell (ACLs, read-only mounts).
inline bool IsWritable(const std::string &dir)
{
    const std::string probe = dir + ".hd2_write_test";
    FILE *file = std::fopen(probe.c_str(), "wb");
    if (!file)
        return false;
    std::fclose(file);
    std::remove(probe.c_str());
    return true;
}

// Makes `dir` and its missing parents; true when it exists afterwards.
inline bool MakeDirectories(const std::string &dir)
{
    for (size_t i = 1; i <= dir.size(); ++i) {
        if (i < dir.size() && dir[i] != '/' && dir[i] != '\\')
            continue;
        const std::string part = dir.substr(0, i);
        if (part.size() == 2 && part[1] == ':')   // a drive
            continue;
#if LS3D_POSIX && !defined(_WIN32)
        mkdir(part.c_str(), 0755);
#else
        _mkdir(part.c_str());
#endif
    }
    return IsWritable(WithSeparator(dir));
}

// The user data directory (see the top), chosen once. Empty only when neither the game's folder nor a fallback can be
// written: then the files go to the working directory, as relative names.
inline const std::string &Directory()
{
    static std::string dir;
    static std::once_flag once;
    std::call_once(once, [] {
        const std::string game = GameDirectory();
        if (IsWritable(game)) {
            dir = game;
            return;
        }
        const std::string fallback = FallbackDirectory(kPlatform, std::getenv("XDG_DATA_HOME"), std::getenv("HOME"),
                                                       std::getenv("APPDATA"));
        dir = !fallback.empty() && MakeDirectories(fallback) ? fallback : game;
    });
    return dir;
}

// A file of the user data directory.
inline std::string Path(const char *name)
{
    return Directory() + name;
}

}  // namespace user_data
