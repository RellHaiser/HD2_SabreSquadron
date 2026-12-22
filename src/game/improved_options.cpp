// 1.12-improved: the options of the fixes that change how the game plays, and of the graphics improvements
// (see improved_options.h).
#include "game/improved_options.h"

#include <atomic>

#include "common/win_shim.h"
#include "../../ls3df/src/platform/module.h"
#if LS3D_POSIX && !defined(_WIN32)
#include <dlfcn.h>
#endif

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>

namespace improved {

namespace {

// The port's settings file: settings.ini, or HD2_Improved.ini in the executable's folder until the game's first run has
// taken it in (ls3d::platform::SettingsPath). The dedicated server keeps to its HD2_Improved.ini: its folder may be a
// client's, and its [Fixes] are the server's rule, not a player's choice.
bool IniPath(char (&path)[MAX_PATH])
{
#ifndef HD2_DEDICATED
    return ls3d::platform::SettingsPath(reinterpret_cast<const void *>(&IniPath), "HD2_Improved.ini", path, MAX_PATH);
#else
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
#endif
}

int ReadOption(const char *section, const char *key, int fallback)
{
    char path[MAX_PATH];
    if (!IniPath(path))
        return fallback;
    return static_cast<int>(GetPrivateProfileIntA(section, key, fallback, path));
}

// (Port) Each option is read on its first use and again after Reload (the in-game Options menu's writes). Asked from the
// game's thread only (the console's and the network's threads never ask), so a value and its generation need no lock.
std::atomic<unsigned> g_generation{1};

template <typename T, typename F>
T Cached(T &value, unsigned &seen, F read)
{
    const unsigned now = g_generation.load(std::memory_order_acquire);
    if (seen != now) {
        value = read();
        seen = now;
    }
    return value;
}

}  // namespace

void Reload()
{
    g_generation.fetch_add(1, std::memory_order_acq_rel);
}

bool SimulationFixes()
{
    // (Read once, not again after Reload: every machine of a multiplayer game must agree on it.)
    static const bool on = ReadOption("Fixes", "Simulation", 0) != 0;
    return on;
}

bool VehicleLighting()
{
    static bool on;
    static unsigned seen;
    return Cached(on, seen, [] { return ReadOption("Graphics", "VehicleLighting", 0) != 0; });
}

bool SoldierLighting()
{
    static bool on;
    static unsigned seen;
    return Cached(on, seen, [] { return ReadOption("Graphics", "SoldierLighting", 0) != 0; });
}

bool MouseFullTurns()
{
    static bool on;
    static unsigned seen;
    return Cached(on, seen, [] { return ReadOption("Mouse", "FullTurns", 0) != 0; });
}

float MouseSensitivity()
{
    static float scale;
    static unsigned seen;
    return Cached(scale, seen, [] {
        int percent = ReadOption("Mouse", "SensitivityPercent", 100);
        percent = percent < 1 ? 1 : percent > 1000 ? 1000 : percent;
        return static_cast<float>(percent) / 100.0f;
    });
}

bool MouseZoomMatched()
{
    static bool on;
    static unsigned seen;
    return Cached(on, seen, [] { return ReadOption("Mouse", "ZoomMatched", 0) != 0; });
}

bool HorPlus()
{
#ifdef HD2_DEDICATED
    return false;   // (no view on the server)
#else
    static bool on;
    static unsigned seen;
    return Cached(on, seen, [] { return ReadOption("Graphics", "HorPlus", 0) != 0; });
#endif
}

namespace {
constexpr float ASPECT_4_3 = 4.0f / 3.0f;
// The engine's cameras take their angle across the screen; beyond 2.5:1 they take it whole as the half angle, at
// most 1.5 (LS3DF's camera.cpp, Cotangent).
constexpr float ASPECT_WHOLE_ANGLE = 2.5f;
constexpr float HALF_ANGLE_MAX = 1.5f;
}  // namespace

namespace {

constexpr float DEG_TO_RAD = 0.017453292f;
constexpr int FOV_DEFAULT = 80;     // (degrees: the normal view's)
constexpr int FOV_MIN = 60;
constexpr int FOV_MAX = 120;

// The factor on the half angle's tangent that makes the normal view `key`'s angle (1 without it).
float FovFactor(const char *key)
{
#ifdef HD2_DEDICATED
    (void)key;
    return 1.0f;    // (no view on the server)
#else
    const int degrees = std::clamp(ReadOption("Graphics", key, FOV_DEFAULT), FOV_MIN, FOV_MAX);
    return std::tan(static_cast<float>(degrees) * 0.5f * DEG_TO_RAD) /
           std::tan(static_cast<float>(FOV_DEFAULT) * 0.5f * DEG_TO_RAD);
#endif
}

float ViewFactor()
{
    static float factor;
    static unsigned seen;
    return Cached(factor, seen, [] { return FovFactor("FieldOfView"); });
}

float WeaponFactor()
{
    static float factor;
    static unsigned seen;
    return Cached(factor, seen, [] { return FovFactor("WeaponFieldOfView"); });
}

float Scaled(float fov, float factor)
{
    return factor == 1.0f ? fov : 2.0f * std::atan(std::tan(fov * 0.5f) * factor);
}

float Widened(float fov, float aspect)
{
    if (!HorPlus() || !(aspect > ASPECT_4_3))
        return fov;
    const float half = std::atan(std::tan(fov * 0.5f) * (aspect / ASPECT_4_3));
    return aspect > ASPECT_WHOLE_ANGLE ? std::min(half, HALF_ANGLE_MAX) : half + half;
}

} // namespace

float ViewFov(float fov, float aspect)
{
    return Widened(Scaled(fov, ViewFactor()), aspect);
}

float WeaponViewFov(float fov, float aspect)
{
    return Widened(Scaled(fov, WeaponFactor()), aspect);
}

float SightsFov(float fov)
{
#ifdef HD2_DEDICATED
    return fov;
#else
    static bool originalOn;
    static unsigned seen;
    const bool original = Cached(originalOn, seen, [] { return ReadOption("Graphics", "OriginalSightsFov", 0) != 0; });
    return original && fov > 0.0f ? Scaled(fov, 1.0f / ViewFactor()) : fov;
#endif
}

bool MenuBars()
{
#ifdef HD2_DEDICATED
    return false;   // (no menus on the server)
#else
    // (Read once, not again after Reload: the open menus are placed in their band, and every menu, text and the cursor
    // must agree on it until the game starts again.)
    static const bool on = ReadOption("Graphics", "MenuBars", 0) != 0;
    return on;
#endif
}

bool CutsceneFill()
{
#ifdef HD2_DEDICATED
    return false;   // (no picture on the server)
#else
    static bool on;
    static unsigned seen;
    return Cached(on, seen, [] { return ReadOption("Graphics", "CutsceneFill", 0) != 0; });
#endif
}

int MenuBandWidth(int screenWidth, int screenHeight)
{
    if (!MenuBars() || screenHeight <= 0 ||
        static_cast<int64_t>(screenWidth) * 3 <= static_cast<int64_t>(screenHeight) * 4)
        return screenWidth;
    return static_cast<int>(static_cast<int64_t>(screenHeight) * 4 / 3);
}

void SetMenuScreen(bool on, int screenWidth, int screenHeight)
{
    menu_screen::g_left = 0;
    menu_screen::g_width = 0;
    if (!on)
        return;
    const int width = MenuBandWidth(screenWidth, screenHeight);
    if (width < screenWidth) {
        menu_screen::g_width = width;
        menu_screen::g_left = BandLeft(width, screenWidth);
    }
}

bool SeatedShadows()
{
#ifdef HD2_DEDICATED
    return false;   // (no shadows on the server)
#else
    static bool asked;
    static unsigned seen;
    const bool on = Cached(asked, seen, [] { return ReadOption("Graphics", "SeatedShadows", 0) != 0; });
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
