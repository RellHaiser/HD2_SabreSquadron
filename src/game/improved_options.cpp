// 1.12-improved: the options of the fixes that change how the game plays, and of the graphics improvements
// (see improved_options.h).
#include "game/improved_options.h"

#include "common/win_shim.h"

#include <cstring>

namespace improved {

namespace {

// HD2_Improved.ini in the executable's folder.
bool IniPath(char (&path)[MAX_PATH])
{
    const DWORD length = GetModuleFileNameA(nullptr, path, MAX_PATH);
    if (length == 0 || length >= MAX_PATH)
        return false;
    char *slash = std::strrchr(path, '\\');
    if (!slash)
        return false;
    const char name[] = "HD2_Improved.ini";
    if (static_cast<size_t>(slash + 1 - path) + sizeof name > MAX_PATH)
        return false;
    std::memcpy(slash + 1, name, sizeof name);
    return true;
}

int ReadOption(const char *section, const char *key, int fallback)
{
    char path[MAX_PATH];
    if (!IniPath(path))
        return fallback;
    return static_cast<int>(GetPrivateProfileIntA(section, key, fallback, path));
}

}  // namespace

bool SimulationFixes()
{
    static const bool on = ReadOption("Fixes", "Simulation", 0) != 0;
    return on;
}

bool VehicleLighting()
{
    static const bool on = ReadOption("Graphics", "VehicleLighting", 0) != 0;
    return on;
}

bool SoldierLighting()
{
    static const bool on = ReadOption("Graphics", "SoldierLighting", 0) != 0;
    return on;
}

}  // namespace improved
