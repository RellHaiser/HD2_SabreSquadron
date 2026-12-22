// The port's player settings, one row each: the key settings.ini keeps it under (common/settings_store.h), its kind and
// values, when a change takes effect, the renderers it matters on, the Options page that shows it and the key it
// depends on. The in-game Options menu builds its rows from this table and writes through it; the readers stay where
// they are (the game's improvements: game/improved_options.cpp; the engine's: LS3DF's core/enhance.cpp; the set-up and
// the language: game/setup_settings.h, which reads the [Display] and [Sound] rows' fields of S_LS3DSetup from here).
//
// The defaults are the readers' own (a missing key); the ranges are the readers' clamps, or the menu's where a reader
// takes any value. The developers' keys ([Diagnostics], frame captures, renderer statistics) are not here: they stay
// for hand editing.
//
// Portable builds only (LS3D_PORTABLE), as settings.ini.
#pragma once

#include <cmath>
#include <cstddef>
#include <cstdlib>
#include <cstring>

#include "game/app.h"

namespace settings_keys {

enum E_Kind {
    KIND_BOOL,          // 0 or 1: a check box
    KIND_NUMBER,        // min..max in steps of `step`: a scroll bar with a number box
    KIND_CHOICE,        // one of `choices`' numbers ("0|2|4|8"): a choice row
    KIND_TEXT_CHOICE,   // one of `choices`' words ("|vsync|mailbox": the first is the default; none: listed when shown)
};

enum E_Apply {
    APPLY_LIVE,      // at once: the reader asks again after improved::Reload
    APPLY_MENU,      // when the menus are built again
    APPLY_MISSION,   // at the next mission's start
    APPLY_RESTART,   // when the game starts again (the engine's options, the set-up, the language)
};

// (PAGE_PROFILE: the profile's options, shown by the original pages' controls and the port's profile rows, never as a
// row of their own.)
enum E_Page { PAGE_VIEW, PAGE_DISPLAY, PAGE_GRAPHICS, PAGE_ADVANCED, PAGE_SOUND, PAGE_MOUSE, PAGE_GAME, PAGE_HIDDEN,
              PAGE_PROFILE };

// The renderers a key matters on.
constexpr unsigned BACKEND_D3D8 = 1;     // the original's Direct3D 8 path
constexpr unsigned BACKEND_SDLGPU = 2;   // [Render] SDLGPU
constexpr unsigned BACKEND_OPENGL = 4;   // [Render] OpenGL
constexpr unsigned BACKEND_NEW = BACKEND_SDLGPU | BACKEND_OPENGL;
constexpr unsigned BACKEND_ANY = BACKEND_D3D8 | BACKEND_NEW;

constexpr size_t kNoField = static_cast<size_t>(-1);

struct S_SettingKey {
    const char *section;
    const char *name;
    E_Kind kind;
    long min;
    long max;
    long step;
    long defaultValue;      // (KIND_TEXT_CHOICE: unused, the first of `choices`)
    const char *choices;    // KIND_CHOICE, KIND_TEXT_CHOICE: '|' between them; otherwise nullptr
    E_Apply apply;
    unsigned backends;
    E_Page page;
    const char *parent;     // "Section/Key" that must be on (not 0) for this one to matter; nullptr
    size_t setupOffset;     // the field of S_LS3DSetup the key holds (game/setup_settings.h); kNoField
    size_t setupSize;       // its bytes: 1 or 4
    bool setupSigned;
};

#define SETUP_FIELD(field, isSigned) offsetof(S_LS3DSetup, field), sizeof(S_LS3DSetup::field), isSigned
#define NO_FIELD kNoField, 0, false

constexpr S_SettingKey kKeys[] = {
    // ---- the game's improvements (game/improved_options.cpp; HD2_Improved.ini before)
    // (Read once, when the game starts: every machine of a multiplayer game must agree on it.)
    {"Fixes", "Simulation", KIND_BOOL, 0, 1, 1, 0, nullptr, APPLY_RESTART, BACKEND_ANY, PAGE_GAME, nullptr, NO_FIELD},
    {"Graphics", "VehicleLighting", KIND_BOOL, 0, 1, 1, 0, nullptr, APPLY_LIVE, BACKEND_ANY, PAGE_GRAPHICS, nullptr, NO_FIELD},
    {"Graphics", "SoldierLighting", KIND_BOOL, 0, 1, 1, 0, nullptr, APPLY_LIVE, BACKEND_ANY, PAGE_GRAPHICS, nullptr, NO_FIELD},
    {"Graphics", "SeatedShadows", KIND_BOOL, 0, 1, 1, 0, nullptr, APPLY_LIVE, BACKEND_NEW, PAGE_GRAPHICS, "Render/SunShadows",
     NO_FIELD},
    // (Shown as one choice on the display page, Widescreen, with MenuBars.)
    {"Graphics", "HorPlus", KIND_BOOL, 0, 1, 1, 0, nullptr, APPLY_LIVE, BACKEND_ANY, PAGE_DISPLAY, nullptr, NO_FIELD},
    {"Graphics", "MenuBars", KIND_BOOL, 0, 1, 1, 0, nullptr, APPLY_RESTART, BACKEND_ANY, PAGE_DISPLAY, nullptr, NO_FIELD},
    {"Graphics", "CutsceneFill", KIND_BOOL, 0, 1, 1, 0, nullptr, APPLY_LIVE, BACKEND_ANY, PAGE_VIEW, nullptr, NO_FIELD},
    {"Graphics", "FieldOfView", KIND_NUMBER, 60, 120, 1, 80, nullptr, APPLY_LIVE, BACKEND_ANY, PAGE_VIEW, nullptr, NO_FIELD},
    {"Graphics", "WeaponFieldOfView", KIND_NUMBER, 60, 120, 1, 80, nullptr, APPLY_LIVE, BACKEND_ANY, PAGE_VIEW, nullptr, NO_FIELD},
    {"Graphics", "OriginalSightsFov", KIND_BOOL, 0, 1, 1, 0, nullptr, APPLY_LIVE, BACKEND_ANY, PAGE_VIEW, nullptr, NO_FIELD},
    {"Mouse", "FullTurns", KIND_BOOL, 0, 1, 1, 0, nullptr, APPLY_LIVE, BACKEND_ANY, PAGE_MOUSE, nullptr, NO_FIELD},
    {"Mouse", "SensitivityPercent", KIND_NUMBER, 1, 1000, 1, 100, nullptr, APPLY_LIVE, BACKEND_ANY, PAGE_MOUSE, nullptr, NO_FIELD},
    {"Mouse", "ZoomMatched", KIND_BOOL, 0, 1, 1, 0, nullptr, APPLY_LIVE, BACKEND_ANY, PAGE_MOUSE, nullptr, NO_FIELD},

    // ---- the engine's options (LS3DF's core/enhance.cpp; LS3DF.ini before): read once, when the DLL starts
    {"Graphics", "AnisotropicFiltering", KIND_CHOICE, 0, 16, 1, 0, "0|2|4|8|16", APPLY_RESTART, BACKEND_ANY, PAGE_GRAPHICS, nullptr,
     NO_FIELD},
    {"Graphics", "TrilinearFiltering", KIND_BOOL, 0, 1, 1, 0, nullptr, APPLY_RESTART, BACKEND_ANY, PAGE_ADVANCED, nullptr, NO_FIELD},
    {"Graphics", "ImprovedMipmaps", KIND_BOOL, 0, 1, 1, 0, nullptr, APPLY_RESTART, BACKEND_ANY, PAGE_GRAPHICS, nullptr, NO_FIELD},
    {"Graphics", "ColorKeyMipmaps", KIND_BOOL, 0, 1, 1, 0, nullptr, APPLY_RESTART, BACKEND_ANY, PAGE_GRAPHICS,
     "Graphics/ImprovedMipmaps", NO_FIELD},
    {"Graphics", "TrueColorTextures", KIND_BOOL, 0, 1, 1, 0, nullptr, APPLY_RESTART, BACKEND_ANY, PAGE_ADVANCED, nullptr, NO_FIELD},
    {"Graphics", "TrueColorLightmaps", KIND_BOOL, 0, 1, 1, 0, nullptr, APPLY_RESTART, BACKEND_ANY, PAGE_ADVANCED, nullptr, NO_FIELD},
    {"Graphics", "NearPortalDistance", KIND_NUMBER, 0, 1000, 10, 0, nullptr, APPLY_RESTART, BACKEND_ANY, PAGE_ADVANCED, nullptr,
     NO_FIELD},
    {"Sound", "OpenAL", KIND_BOOL, 0, 1, 1, 0, nullptr, APPLY_RESTART, BACKEND_ANY, PAGE_SOUND, nullptr, NO_FIELD},
    // (Not offered: the portable builds, the menu's, always play videos through FFmpeg.)
    {"Video", "FFmpeg", KIND_BOOL, 0, 1, 1, 0, nullptr, APPLY_RESTART, BACKEND_ANY, PAGE_HIDDEN, nullptr, NO_FIELD},
    {"Platform", "SDL3", KIND_BOOL, 0, 1, 1, 0, nullptr, APPLY_RESTART, BACKEND_ANY, PAGE_DISPLAY, nullptr, NO_FIELD},
    {"Render", "SDLGPU", KIND_BOOL, 0, 1, 1, 0, nullptr, APPLY_RESTART, BACKEND_ANY, PAGE_DISPLAY, "Platform/SDL3", NO_FIELD},
    {"Render", "OpenGL", KIND_BOOL, 0, 1, 1, 0, nullptr, APPLY_RESTART, BACKEND_ANY, PAGE_DISPLAY, "Platform/SDL3", NO_FIELD},
    {"Render", "SDLGPUDriver", KIND_TEXT_CHOICE, 0, 0, 0, 0, "|direct3d12|vulkan", APPLY_RESTART, BACKEND_SDLGPU, PAGE_DISPLAY,
     "Render/SDLGPU", NO_FIELD},
    // (OpenGL's: its back end says it, not [Render] OpenGL, which the portable builds' default does without.)
    {"Render", "OpenGLStreaming", KIND_BOOL, 0, 1, 1, 0, nullptr, APPLY_RESTART, BACKEND_OPENGL, PAGE_ADVANCED, nullptr,
     NO_FIELD},
    {"Render", "PresentMode", KIND_TEXT_CHOICE, 0, 0, 0, 0, "|vsync|mailbox|immediate", APPLY_RESTART, BACKEND_NEW, PAGE_DISPLAY,
     nullptr, NO_FIELD},
    {"Render", "LowLatency", KIND_BOOL, 0, 1, 1, 0, nullptr, APPLY_RESTART, BACKEND_NEW, PAGE_DISPLAY, nullptr, NO_FIELD},
    {"Render", "MinimizeOnFocusLoss", KIND_BOOL, 0, 1, 1, 1, nullptr, APPLY_RESTART, BACKEND_NEW, PAGE_DISPLAY,
     "Display/Fullscreen", NO_FIELD},
    {"Render", "Stretch", KIND_BOOL, 0, 1, 1, 0, nullptr, APPLY_RESTART, BACKEND_NEW, PAGE_DISPLAY, "Display/Fullscreen", NO_FIELD},
    // (Shown on the display page as the Widescreen choice 4:3 WITH BARS.)
    {"Render", "Pillarbox", KIND_BOOL, 0, 1, 1, 0, nullptr, APPLY_RESTART, BACKEND_NEW, PAGE_DISPLAY, nullptr, NO_FIELD},
    {"Render", "MSAA", KIND_CHOICE, 0, 8, 1, 0, "0|2|4|8", APPLY_RESTART, BACKEND_NEW, PAGE_GRAPHICS, nullptr, NO_FIELD},
    {"Render", "AlphaToCoverage", KIND_BOOL, 0, 1, 1, 0, nullptr, APPLY_RESTART, BACKEND_NEW, PAGE_GRAPHICS, "Render/MSAA",
     NO_FIELD},
    {"Render", "AmbientOcclusion", KIND_BOOL, 0, 1, 1, 0, nullptr, APPLY_RESTART, BACKEND_NEW, PAGE_GRAPHICS, nullptr, NO_FIELD},
    {"Render", "AmbientOcclusionStrength", KIND_NUMBER, 0, 100, 5, 75, nullptr, APPLY_RESTART, BACKEND_NEW, PAGE_GRAPHICS,
     "Render/AmbientOcclusion", NO_FIELD},
    {"Render", "AmbientOcclusionRadius", KIND_NUMBER, 10, 200, 5, 60, nullptr, APPLY_RESTART, BACKEND_NEW, PAGE_ADVANCED,
     "Render/AmbientOcclusion", NO_FIELD},
    {"Render", "BicubicLightmaps", KIND_BOOL, 0, 1, 1, 0, nullptr, APPLY_RESTART, BACKEND_NEW, PAGE_GRAPHICS, nullptr, NO_FIELD},
    {"Render", "SoftParticles", KIND_BOOL, 0, 1, 1, 0, nullptr, APPLY_RESTART, BACKEND_NEW, PAGE_GRAPHICS, nullptr, NO_FIELD},
    {"Render", "SoftParticlesDistance", KIND_NUMBER, 10, 300, 5, 100, nullptr, APPLY_RESTART, BACKEND_NEW, PAGE_ADVANCED,
     "Render/SoftParticles", NO_FIELD},
    {"Render", "PerPixelLighting", KIND_BOOL, 0, 1, 1, 0, nullptr, APPLY_RESTART, BACKEND_NEW, PAGE_GRAPHICS, nullptr, NO_FIELD},
    {"Render", "SunShadows", KIND_BOOL, 0, 1, 1, 0, nullptr, APPLY_RESTART, BACKEND_NEW, PAGE_GRAPHICS, nullptr, NO_FIELD},
    {"Render", "DetailedShadows", KIND_BOOL, 0, 1, 1, 0, nullptr, APPLY_RESTART, BACKEND_NEW, PAGE_GRAPHICS, "Render/SunShadows",
     NO_FIELD},
    {"Render", "WaterReflections", KIND_BOOL, 0, 1, 1, 0, nullptr, APPLY_RESTART, BACKEND_NEW, PAGE_GRAPHICS, nullptr, NO_FIELD},
    {"Render", "WaterReflectionStrength", KIND_NUMBER, 0, 100, 5, 80, nullptr, APPLY_RESTART, BACKEND_NEW, PAGE_GRAPHICS,
     "Render/WaterReflections", NO_FIELD},
    {"Render", "WaterShoreline", KIND_BOOL, 0, 1, 1, 0, nullptr, APPLY_RESTART, BACKEND_NEW, PAGE_GRAPHICS, nullptr, NO_FIELD},
    {"Render", "WaterShorelineDistance", KIND_NUMBER, 10, 200, 5, 60, nullptr, APPLY_RESTART, BACKEND_NEW, PAGE_ADVANCED,
     "Render/WaterShoreline", NO_FIELD},
    {"Render", "WaterMotion", KIND_BOOL, 0, 1, 1, 0, nullptr, APPLY_RESTART, BACKEND_NEW, PAGE_GRAPHICS, nullptr, NO_FIELD},
    {"Render", "WaterGlint", KIND_BOOL, 0, 1, 1, 0, nullptr, APPLY_RESTART, BACKEND_NEW, PAGE_GRAPHICS, nullptr, NO_FIELD},
    {"Render", "WaterFrameBlend", KIND_BOOL, 0, 1, 1, 0, nullptr, APPLY_RESTART, BACKEND_NEW, PAGE_GRAPHICS, nullptr, NO_FIELD},
    {"Render", "LodFades", KIND_BOOL, 0, 1, 1, 0, nullptr, APPLY_RESTART, BACKEND_NEW, PAGE_GRAPHICS, nullptr, NO_FIELD},
    {"Render", "LodFadeTime", KIND_NUMBER, 0, 2000, 50, 500, nullptr, APPLY_RESTART, BACKEND_NEW, PAGE_ADVANCED, "Render/LodFades",
     NO_FIELD},
    {"Render", "RenderScale", KIND_NUMBER, 50, 200, 5, 100, nullptr, APPLY_RESTART, BACKEND_NEW, PAGE_GRAPHICS, nullptr, NO_FIELD},
    {"Render", "Sharpening", KIND_NUMBER, 0, 100, 5, 0, nullptr, APPLY_RESTART, BACKEND_NEW, PAGE_GRAPHICS, nullptr, NO_FIELD},
    {"Render", "Bloom", KIND_BOOL, 0, 1, 1, 0, nullptr, APPLY_RESTART, BACKEND_NEW, PAGE_GRAPHICS, nullptr, NO_FIELD},
    {"Render", "BloomStrength", KIND_NUMBER, 0, 100, 5, 25, nullptr, APPLY_RESTART, BACKEND_NEW, PAGE_GRAPHICS, "Render/Bloom",
     NO_FIELD},
    {"Render", "BloomThreshold", KIND_NUMBER, 0, 95, 5, 60, nullptr, APPLY_RESTART, BACKEND_NEW, PAGE_ADVANCED, "Render/Bloom",
     NO_FIELD},
    {"Render", "ToneCurve", KIND_BOOL, 0, 1, 1, 0, nullptr, APPLY_RESTART, BACKEND_NEW, PAGE_GRAPHICS, nullptr, NO_FIELD},
    {"Render", "ToneCurveStrength", KIND_NUMBER, 0, 100, 5, 50, nullptr, APPLY_RESTART, BACKEND_NEW, PAGE_GRAPHICS, "Render/ToneCurve",
     NO_FIELD},

    // ---- the set-up (game/setup_settings.h; LS3D_setup before): defaults = g_setup's (game/app.cpp)
    {"Display", "Adapter", KIND_NUMBER, 0, 15, 1, 0, nullptr, APPLY_RESTART, BACKEND_ANY, PAGE_DISPLAY, nullptr,
     SETUP_FIELD(adapter, true)},
    {"Display", "Width", KIND_NUMBER, 320, 16384, 1, 1024, nullptr, APPLY_RESTART, BACKEND_ANY, PAGE_DISPLAY, nullptr,
     SETUP_FIELD(width, false)},
    {"Display", "Height", KIND_NUMBER, 200, 16384, 1, 768, nullptr, APPLY_RESTART, BACKEND_ANY, PAGE_DISPLAY, nullptr,
     SETUP_FIELD(height, false)},
    {"Display", "BitsPerPixel", KIND_CHOICE, 16, 32, 1, 32, "16|32", APPLY_RESTART, BACKEND_D3D8, PAGE_HIDDEN, nullptr,
     SETUP_FIELD(bitsPerPixel, false)},
    // (the engine takes a byte)
    {"Display", "RefreshRate", KIND_NUMBER, 0, 255, 1, 0, nullptr, APPLY_RESTART, BACKEND_D3D8, PAGE_DISPLAY, "Display/Fullscreen",
     SETUP_FIELD(refreshRate, false)},
    {"Display", "Fullscreen", KIND_BOOL, 0, 1, 1, 0, nullptr, APPLY_RESTART, BACKEND_ANY, PAGE_DISPLAY, nullptr,
     SETUP_FIELD(fullscreen, false)},
    {"Display", "Antialiasing", KIND_CHOICE, 0, 4, 1, 0, "0|2|4", APPLY_RESTART, BACKEND_D3D8, PAGE_GRAPHICS, nullptr,
     SETUP_FIELD(antialiasing, false)},
    {"Display", "HardwareTnL", KIND_BOOL, 0, 1, 1, 1, nullptr, APPLY_RESTART, BACKEND_D3D8, PAGE_HIDDEN, nullptr,
     SETUP_FIELD(hardwareTnl, false)},
    {"Display", "VSync", KIND_BOOL, 0, 1, 1, 0, nullptr, APPLY_RESTART, BACKEND_D3D8, PAGE_DISPLAY, "Display/Fullscreen",
     SETUP_FIELD(vsync, false)},
    {"Display", "TripleBuffer", KIND_BOOL, 0, 1, 1, 1, nullptr, APPLY_RESTART, BACKEND_D3D8, PAGE_ADVANCED, "Display/Fullscreen",
     SETUP_FIELD(tripleBuffer, false)},
    {"Display", "WaitInactive", KIND_BOOL, 0, 1, 1, 1, nullptr, APPLY_RESTART, BACKEND_ANY, PAGE_DISPLAY, nullptr,
     SETUP_FIELD(waitInactive, false)},
    // (I3D driver states 0x11, 0x15, 0x19)
    {"Display", "TrueColorTextures", KIND_BOOL, 0, 1, 1, 0, nullptr, APPLY_RESTART, BACKEND_ANY, PAGE_ADVANCED, nullptr,
     SETUP_FIELD(renderState11, false)},
    {"Display", "HalfSizeTextures", KIND_BOOL, 0, 1, 1, 0, nullptr, APPLY_RESTART, BACKEND_ANY, PAGE_ADVANCED, nullptr,
     SETUP_FIELD(renderState15, false)},
    {"Display", "CompressedTextures", KIND_BOOL, 0, 1, 1, 1, nullptr, APPLY_RESTART, BACKEND_ANY, PAGE_ADVANCED, nullptr,
     SETUP_FIELD(renderState19, false)},
    // (ISND_INIT_NO_EAX, ISND_INIT_SOFTWARE; Speakers 0 headphones, 1 stereo, 2 quad, 3 5.1, 4 the Windows setting)
    {"Sound", "Disabled", KIND_BOOL, 0, 1, 1, 0, nullptr, APPLY_RESTART, BACKEND_ANY, PAGE_SOUND, nullptr,
     SETUP_FIELD(soundDisabled, false)},
    {"Sound", "NoEAX", KIND_BOOL, 0, 1, 1, 0, nullptr, APPLY_RESTART, BACKEND_ANY, PAGE_HIDDEN, nullptr,
     SETUP_FIELD(soundFlag10, false)},
    {"Sound", "Software", KIND_BOOL, 0, 1, 1, 1, nullptr, APPLY_RESTART, BACKEND_ANY, PAGE_HIDDEN, nullptr,
     SETUP_FIELD(soundFlag20, false)},
    {"Sound", "Speakers", KIND_CHOICE, 0, 4, 1, 4, "0|1|2|3|4", APPLY_RESTART, BACKEND_ANY, PAGE_SOUND, nullptr,
     SETUP_FIELD(soundQuality, false)},

    // ---- the language (game/setup_settings.h; the registry's before): a folder of Text, listed when shown
    {"Game", "Language", KIND_TEXT_CHOICE, 0, 0, 0, 0, nullptr, APPLY_RESTART, BACKEND_ANY, PAGE_GAME, nullptr, NO_FIELD},

    // ---- the profile's options (game/player_profile.cpp; each profile's Options.bin before, which still gets them):
    // every profile's, a missing key taken from the profile loaded. Defaults = C_PlayerOptions::SetDefaults'.
    {"Display", "Gamma", KIND_NUMBER, 0, 100, 1, 50, nullptr, APPLY_LIVE, BACKEND_ANY, PAGE_PROFILE, nullptr, NO_FIELD},
    {"Graphics", "DetailLevel", KIND_CHOICE, 0, 3, 1, 2, "0|1|2|3", APPLY_LIVE, BACKEND_ANY, PAGE_PROFILE, nullptr,
     NO_FIELD},
    // (The custom level's switches, level 3; the others' are fixed.)
    {"Graphics", "CustomShadows", KIND_BOOL, 0, 1, 1, 0, nullptr, APPLY_LIVE, BACKEND_ANY, PAGE_PROFILE, nullptr, NO_FIELD},
    {"Graphics", "CustomMorphing", KIND_BOOL, 0, 1, 1, 1, nullptr, APPLY_LIVE, BACKEND_ANY, PAGE_PROFILE, nullptr, NO_FIELD},
    {"Graphics", "CustomDecals", KIND_BOOL, 0, 1, 1, 0, nullptr, APPLY_LIVE, BACKEND_ANY, PAGE_PROFILE, nullptr, NO_FIELD},
    {"Graphics", "CustomBloodStains", KIND_BOOL, 0, 1, 1, 1, nullptr, APPLY_LIVE, BACKEND_ANY, PAGE_PROFILE, nullptr,
     NO_FIELD},
    {"Graphics", "CustomGrass", KIND_BOOL, 0, 1, 1, 0, nullptr, APPLY_LIVE, BACKEND_ANY, PAGE_PROFILE, nullptr, NO_FIELD},
    {"Graphics", "CustomDynamics", KIND_BOOL, 0, 1, 1, 1, nullptr, APPLY_LIVE, BACKEND_ANY, PAGE_PROFILE, nullptr, NO_FIELD},
    {"Graphics", "CustomHighModels", KIND_BOOL, 0, 1, 1, 1, nullptr, APPLY_LIVE, BACKEND_ANY, PAGE_PROFILE, nullptr,
     NO_FIELD},
    {"Sound", "Volume", KIND_NUMBER, 0, 100, 1, 50, nullptr, APPLY_LIVE, BACKEND_ANY, PAGE_PROFILE, nullptr, NO_FIELD},
    {"Sound", "MusicVolume", KIND_NUMBER, 0, 100, 1, 50, nullptr, APPLY_LIVE, BACKEND_ANY, PAGE_PROFILE, nullptr, NO_FIELD},
    // (The original's slider; SensitivityPercent scales what it gives.)
    {"Mouse", "Sensitivity", KIND_NUMBER, 0, 100, 1, 67, nullptr, APPLY_LIVE, BACKEND_ANY, PAGE_PROFILE, nullptr, NO_FIELD},
    {"Mouse", "Invert", KIND_BOOL, 0, 1, 1, 0, nullptr, APPLY_LIVE, BACKEND_ANY, PAGE_PROFILE, nullptr, NO_FIELD},
    {"Game", "Subtitles", KIND_BOOL, 0, 1, 1, 1, nullptr, APPLY_LIVE, BACKEND_ANY, PAGE_PROFILE, nullptr, NO_FIELD},
    {"Game", "Crosshair", KIND_BOOL, 0, 1, 1, 1, nullptr, APPLY_LIVE, BACKEND_ANY, PAGE_PROFILE, nullptr, NO_FIELD},
    // (VoiceValue: the voice chat's slider, its meaning not identified.)
    {"Multiplayer", "VoiceChat", KIND_BOOL, 0, 1, 1, 0, nullptr, APPLY_LIVE, BACKEND_ANY, PAGE_PROFILE, nullptr, NO_FIELD},
    {"Multiplayer", "VoiceValue", KIND_NUMBER, 0, 100, 1, 50, nullptr, APPLY_LIVE, BACKEND_ANY, PAGE_PROFILE,
     "Multiplayer/VoiceChat", NO_FIELD},
};

#undef SETUP_FIELD
#undef NO_FIELD

// The row of section/name (names without regard to case, as settings.ini's); nullptr when there is none.
inline const S_SettingKey *Find(const char *section, const char *name)
{
    for (const S_SettingKey &key : kKeys)
        if (settings::SameName(key.section, section) && settings::SameName(key.name, name))
            return &key;
    return nullptr;
}

// `value` within the key's range (a typed or stored number stays as it is in it: the step is the slider's), or the
// default when it is not one of its choices (a choice key).
inline long Clamped(const S_SettingKey &key, long value)
{
    if (value < key.min)
        value = key.min;
    if (value > key.max)
        value = key.max;
    if (key.kind == KIND_CHOICE && key.choices) {
        for (const char *p = key.choices; *p;) {
            if (std::strtol(p, nullptr, 10) == value)
                return value;
            p = std::strchr(p, '|');
            if (!p)
                break;
            ++p;
        }
        return key.defaultValue;
    }
    return value;
}

// ---- a number key's slider (a scroll bar of Positions() positions, 0 .. Positions() - 1)

// At most this many positions on a linear slider; a wider range is logarithmic (min above 0) or coarser. A
// logarithmic one has kLogPositions (its last, 180, divides by 2 and 3: 1 .. 1000's 100 on a position).
constexpr long kMaxPositions = 201, kLogPositions = 181;

inline bool Logarithmic(const S_SettingKey &key)
{
    return (key.max - key.min) / key.step + 1 > kMaxPositions && key.min > 0;
}

// The step between positions of a linear slider.
inline long SliderStep(const S_SettingKey &key)
{
    long step = key.step;
    while ((key.max - key.min) / step + 1 > kMaxPositions)
        step += key.step;
    return step;
}

inline long Positions(const S_SettingKey &key)
{
    if (Logarithmic(key))
        return kLogPositions;
    const long step = SliderStep(key);
    return (key.max - key.min + step - 1) / step + 1;
}

// The value at a position (the last is max; beyond the ends: the ends).
inline long ValueAt(const S_SettingKey &key, long position)
{
    const long last = Positions(key) - 1;
    if (position <= 0)
        return key.min;
    if (position >= last)
        return key.max;
    if (Logarithmic(key)) {
        const double ratio = static_cast<double>(position) / static_cast<double>(last);
        const long value = std::lround(std::exp(std::log(static_cast<double>(key.min)) +
                                                ratio * (std::log(static_cast<double>(key.max)) - std::log(static_cast<double>(key.min)))));
        return value < key.min ? key.min : value > key.max ? key.max : value;
    }
    const long value = key.min + position * SliderStep(key);
    return value > key.max ? key.max : value;
}

// The position nearest a value.
inline long PositionOf(const S_SettingKey &key, long value)
{
    value = value < key.min ? key.min : value > key.max ? key.max : value;
    const long last = Positions(key) - 1;
    if (Logarithmic(key)) {
        const double ratio = (std::log(static_cast<double>(value)) - std::log(static_cast<double>(key.min))) /
                             (std::log(static_cast<double>(key.max)) - std::log(static_cast<double>(key.min)));
        const long position = std::lround(ratio * static_cast<double>(last));
        return position < 0 ? 0 : position > last ? last : position;
    }
    if (value == key.max)
        return last;
    const long step = SliderStep(key);
    const long position = (value - key.min + step / 2) / step;
    return position > last ? last : position;
}

}  // namespace settings_keys
