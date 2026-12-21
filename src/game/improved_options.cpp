// 1.12-improved: the options of the fixes that change how the game plays, and of the graphics improvements
// (see improved_options.h).
#include "game/improved_options.h"

#include "common/win_shim.h"
#if LS3D_POSIX && !defined(_WIN32)
#include <dlfcn.h>
#endif

#include <algorithm>
#include <cmath>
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

bool MouseFullTurns()
{
    static const bool on = ReadOption("Mouse", "FullTurns", 0) != 0;
    return on;
}

float MouseSensitivity()
{
    static const float scale = [] {
        int percent = ReadOption("Mouse", "SensitivityPercent", 100);
        percent = percent < 1 ? 1 : percent > 1000 ? 1000 : percent;
        return static_cast<float>(percent) / 100.0f;
    }();
    return scale;
}

bool MouseZoomMatched()
{
    static const bool on = ReadOption("Mouse", "ZoomMatched", 0) != 0;
    return on;
}

bool HorPlus()
{
#ifdef HD2_DEDICATED
    return false;   // (no view on the server)
#else
    static const bool on = ReadOption("Graphics", "HorPlus", 0) != 0;
    return on;
#endif
}

namespace {
constexpr float ASPECT_4_3 = 4.0f / 3.0f;
// The engine's cameras take their angle across the screen; beyond 2.5:1 they take it whole as the half angle, at
// most 1.5 (LS3DF's camera.cpp, Cotangent).
constexpr float ASPECT_WHOLE_ANGLE = 2.5f;
constexpr float HALF_ANGLE_MAX = 1.5f;
}  // namespace

float ViewFov(float fov, float aspect)
{
    if (!HorPlus() || !(aspect > ASPECT_4_3))
        return fov;
    const float half = std::atan(std::tan(fov * 0.5f) * (aspect / ASPECT_4_3));
    return aspect > ASPECT_WHOLE_ANGLE ? std::min(half, HALF_ANGLE_MAX) : half + half;
}

bool MenuBars()
{
#ifdef HD2_DEDICATED
    return false;   // (no menus on the server)
#else
    static const bool on = ReadOption("Graphics", "MenuBars", 0) != 0;
    return on;
#endif
}

void SetMenuScreen(bool on, int screenWidth, int screenHeight)
{
    menu_screen::g_left = 0;
    menu_screen::g_width = 0;
    if (!on || !MenuBars() || screenHeight <= 0 ||
        static_cast<long long>(screenWidth) * 3 <= static_cast<long long>(screenHeight) * 4)
        return;
    menu_screen::g_width = static_cast<int>(static_cast<long long>(screenHeight) * 4 / 3);
    menu_screen::g_left = (screenWidth - menu_screen::g_width) / 2;
}

bool SeatedShadows()
{
#ifdef HD2_DEDICATED
    return false;   // (no shadows on the server)
#else
    static const bool on = ReadOption("Graphics", "SeatedShadows", 0) != 0;
    if (!on)
        return false;
    // Asked each time: the engine's device can change (LS3DF_SunShadows; none in the original's DLL).
    using T_sunShadows = int (*)();
#if !LS3D_POSIX
    static const T_sunShadows sunShadows = [] {
        const HMODULE engine = GetModuleHandleA("LS3DF.dll");
        return engine ? reinterpret_cast<T_sunShadows>(reinterpret_cast<void *>(GetProcAddress(engine, "LS3DF_SunShadows")))
                      : nullptr;
    }();
#elif !defined(_WIN32)
    static const T_sunShadows sunShadows = reinterpret_cast<T_sunShadows>(dlsym(RTLD_DEFAULT, "LS3DF_SunShadows"));
#else
    const T_sunShadows sunShadows = nullptr;    // (a LS3D_FORCE_POSIX check build on Windows)
#endif
    return sunShadows && sunShadows() != 0;
#endif
}

}  // namespace improved
