// The video and sound set-up (S_LS3DSetup, game/app.h) and the language, as plain keys of the port's settings file
// (settings.ini, common/settings_store.h). The original keeps them in the registry: LS3D_setup, the 0x23 bytes setup.exe
// writes, and language, the installer's (GOG's language tool's) value. The port's builds read neither the registry nor
// setup.exe:
//
//   [Display]                        [Sound]
//   Adapter=0                        Disabled=0     ; no sound at all
//   Width=1280                       NoEAX=0        ; plain DirectSound
//   Height=720                       Software=0     ; software buffers only
//   BitsPerPixel=32                  Speakers=4     ; 0 headphones, 1 stereo, 2 quad, 3 5.1, 4 the Windows setting
//   RefreshRate=0                    [Game]
//   Fullscreen=1                     Language=english   ; a folder of Text (english, Czech, ...)
//   Antialiasing=0         ; 0, 2 or 4 samples
//   HardwareTnL=1
//   VSync=0                ; full screen only
//   TripleBuffer=0         ; full screen only
//   WaitInactive=1         ; pause while the window is not in front
//   TrueColorTextures=1    ; 32-bit textures
//   HalfSizeTextures=0     ; textures at half size
//   CompressedTextures=0   ; DXT compressed textures
//
// A key missing, or not a number in its range, keeps the value of the LS3D_setup value a former build copied into the
// file from the registry (a valid one), else the game's default. A file with that value and without the keys gets them
// once, written from it (the value stays, unread from then on: an older build still reads it). No key is written
// without it: a missing key is how a later default (the screen's own size) knows the player has chosen nothing.
//
// Portable builds only (LS3D_PORTABLE); the 32-bit reference build reads the registry and runs setup.exe, as the original.
#pragma once

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <string>
#include <vector>

#include "common/win_shim.h"
#include "game/app.h"

namespace setup_settings {

// The registry key the original reads them from: a section of settings.ini when a former build copied its values in.
constexpr const char kRegistrySection[] = "HKEY_LOCAL_MACHINE\\Software\\Illusion Softworks\\Hidden & Dangerous 2";
constexpr const char kSetupValue[] = "LS3D_setup";
constexpr const char kLanguageValue[] = "language";
constexpr const char kGameSection[] = "Game";
constexpr const char kLanguageKey[] = "Language";

// A key of the set-up: its field of S_LS3DSetup and the values taken.
struct S_Key {
    const char *section;
    const char *name;
    size_t offset;
    size_t size;   // 1 or 4 bytes
    bool isSigned;
    long min;
    long max;
};

constexpr S_Key kKeys[] = {
    {"Display", "Adapter", offsetof(S_LS3DSetup, adapter), 1, true, 0, 15},
    {"Display", "Width", offsetof(S_LS3DSetup, width), 4, false, 320, 16384},
    {"Display", "Height", offsetof(S_LS3DSetup, height), 4, false, 200, 16384},
    {"Display", "BitsPerPixel", offsetof(S_LS3DSetup, bitsPerPixel), 4, false, 16, 32},
    {"Display", "RefreshRate", offsetof(S_LS3DSetup, refreshRate), 4, false, 0, 255},   // (the engine takes a byte)
    {"Display", "Fullscreen", offsetof(S_LS3DSetup, fullscreen), 1, false, 0, 1},
    {"Display", "Antialiasing", offsetof(S_LS3DSetup, antialiasing), 1, false, 0, 4},
    {"Display", "HardwareTnL", offsetof(S_LS3DSetup, hardwareTnl), 1, false, 0, 1},
    {"Display", "VSync", offsetof(S_LS3DSetup, vsync), 1, false, 0, 1},
    {"Display", "TripleBuffer", offsetof(S_LS3DSetup, tripleBuffer), 1, false, 0, 1},
    {"Display", "WaitInactive", offsetof(S_LS3DSetup, waitInactive), 1, false, 0, 1},
    {"Display", "TrueColorTextures", offsetof(S_LS3DSetup, renderState11), 1, false, 0, 1},   // I3D state 0x11
    {"Display", "HalfSizeTextures", offsetof(S_LS3DSetup, renderState15), 1, false, 0, 1},    // I3D state 0x15
    {"Display", "CompressedTextures", offsetof(S_LS3DSetup, renderState19), 1, false, 0, 1},  // I3D state 0x19
    {"Sound", "Disabled", offsetof(S_LS3DSetup, soundDisabled), 1, false, 0, 1},
    {"Sound", "NoEAX", offsetof(S_LS3DSetup, soundFlag10), 1, false, 0, 1},      // ISND_INIT_NO_EAX
    {"Sound", "Software", offsetof(S_LS3DSetup, soundFlag20), 1, false, 0, 1},   // ISND_INIT_SOFTWARE
    {"Sound", "Speakers", offsetof(S_LS3DSetup, soundQuality), 1, false, 0, 4},
};

// A number as Windows' GetPrivateProfileInt reads one: blanks, a sign, the digits up to the first other character;
// false without a digit.
inline bool ParseNumber(const std::string &text, long &out)
{
    size_t i = 0;
    while (i < text.size() && (text[i] == ' ' || text[i] == '\t'))
        ++i;
    const bool negative = i < text.size() && text[i] == '-';
    if (i < text.size() && (text[i] == '-' || text[i] == '+'))
        ++i;
    long value = 0;
    size_t digits = 0;
    for (; i < text.size() && text[i] >= '0' && text[i] <= '9' && digits < 9; ++i, ++digits)
        value = value * 10 + (text[i] - '0');
    out = negative ? -value : value;
    return digits > 0;
}

inline long FieldOf(const S_LS3DSetup &setup, const S_Key &key)
{
    const unsigned char *p = reinterpret_cast<const unsigned char *>(&setup) + key.offset;
    if (key.size == 1)
        return key.isSigned ? static_cast<long>(static_cast<int8_t>(*p)) : static_cast<long>(*p);
    uint32_t value;
    std::memcpy(&value, p, sizeof value);
    return static_cast<long>(value);
}

inline void SetField(S_LS3DSetup &setup, const S_Key &key, long value)
{
    unsigned char *p = reinterpret_cast<unsigned char *>(&setup) + key.offset;
    if (key.size == 1) {
        *p = static_cast<unsigned char>(value);
        return;
    }
    const uint32_t v = static_cast<uint32_t>(value);
    std::memcpy(p, &v, sizeof v);
}

// The LS3D_setup value a former build copied into the file from the registry; false when there is none, or it is not
// the original's (0x23 bytes, version 0x0C).
inline bool LegacySetup(settings::C_Store &store, S_LS3DSetup &out)
{
    settings::S_Value value;
    if (!store.Get(kRegistrySection, kSetupValue, value) || value.type != settings::TYPE_BINARY ||
        value.data.size() != sizeof out)
        return false;
    std::memcpy(&out, value.data.data(), sizeof out);
    return out.version == 0x0C;
}

// The set-up into `out`: each key of the file, else the LS3D_setup value's field, else `defaults`'. With `write` (not
// under HD2_SETTINGS=none) the keys the file lacks are written from the LS3D_setup value. Returns what was written, for
// the log: empty when nothing was.
inline std::string ReadSetup(settings::C_Store &store, S_LS3DSetup defaults, bool write, S_LS3DSetup &out)
{
    S_LS3DSetup legacy;
    const bool hasLegacy = LegacySetup(store, legacy);
    out = defaults;
    out.version = 0x0C;
    std::vector<settings::S_Section> missing;
    for (const S_Key &key : kKeys) {
        settings::S_Value value;
        long number = 0;
        const bool has = store.Get(key.section, key.name, value);
        if (has && settings::IsText(value.type) && ParseNumber(value.data, number) && number >= key.min && number <= key.max) {
            SetField(out, key, number);
            continue;
        }
        if (!hasLegacy)
            continue;
        number = FieldOf(legacy, key);
        if (number < key.min || number > key.max)
            continue;
        SetField(out, key, number);
        if (has)
            continue;
        if (missing.empty() || missing.back().name != key.section)
            missing.push_back({key.section, {}});
        missing.back().values.push_back({key.name, settings::TYPE_TEXT, std::to_string(number)});
    }
    if (!write || missing.empty())
        return std::string();
    if (!store.AddMissing(missing))
        return store.FilePath() + ": the set-up's keys could not be written (the LS3D_setup value is read)";
    return store.FilePath() + ": the set-up's LS3D_setup value written as [Display] and [Sound] keys (" +
           std::to_string(out.width) + "x" + std::to_string(out.height) + (out.fullscreen ? ", full screen)" : ", window)");
}

// A text key's value up to a comment (';': no language's name has one), trimmed. (Windows' profile functions keep a
// comment on the value's line: the numbers above stop at their last digit instead.)
inline std::string Uncommented(const std::string &text)
{
    return settings::Trimmed(text.substr(0, text.find(';')));
}

// The language: [Game] Language, else the language value a former build copied into the file from the registry (written
// as [Game] Language, with `write`); empty when neither is there.
inline std::string ReadLanguage(settings::C_Store &store, bool write)
{
    settings::S_Value value;
    if (store.Get(kGameSection, kLanguageKey, value) && settings::IsText(value.type) && !Uncommented(value.data).empty())
        return Uncommented(value.data);
    if (!store.Get(kRegistrySection, kLanguageValue, value) || !settings::IsText(value.type) ||
        Uncommented(value.data).empty())
        return std::string();
    const std::string language = Uncommented(value.data);
    if (write)
        store.AddMissing({{kGameSection, {{kLanguageKey, settings::TYPE_TEXT, language}}}});
    return language;
}

}  // namespace setup_settings
