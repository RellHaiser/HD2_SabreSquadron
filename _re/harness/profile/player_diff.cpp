// The player's profile (game/player_profile.cpp) against the original executable's (0x006ae7c0 .. 0x006b495b, its
// destructor 0x006b6640). player_profile.cpp is compiled into this file, the diary and the movies (profile_misc.cpp) are
// linked; the chunks are real on both sides over data files in memory (profile_kit.inc). The directories, the old
// profile's text file, the texts, the campaign, the game's app, the key bindings, the sound module, the controls, the
// graph and the driver are the test's, logged.
//
// Each round: the profile directories, profile.sav and Options.bin files (every chunk, the old ones, chunks too short,
// unknown or missing ones, other versions, files cut off), the unicode font on or off, then steps over every function,
// the player's fields, the play mode and the campaign played poked between. After each: the answer, the calls, the
// player's fields, the name map, the files written byte by byte.
//
// Not given (the original crashes, reads what it never set or overruns a buffer): a name with '%' (the original's
// format), GetName for a name the map lacks, profile.pr without its first progress key, a string without its terminator
// or over 999 chars, a last save's text over 1,023, a chunk past its parent's end, a cut file behind a string. The
// options' +0x14 is stack garbage after the original's SetDefaultOptions: zeroed on both sides.
// build_player_diff.bat; HD2_PROFILE_ROUNDS (1,500; HD2_PROFILE_QUICK: 300), HD2_PROFILE_SEED, HD2_INTERFACE_SHOW (a
// round's logs), HD2_INTERFACE_ECHO, HD2_INTERFACE_FIRST_CHANCE.
#include <windows.h>

#include <algorithm>
#include <cerrno>
#include <climits>
#include <cmath>
#include <cstdarg>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <random>
#include <set>
#include <string>
#include <vector>

#define INTERFACE_FRAMES 1
#define protected public
#define private public
#include "ls3d/i3d.h"
I3D_driver *TestGetDriver();
#define I3DGetDriver TestGetDriver
#include "game/player_profile.cpp"
#undef I3DGetDriver
#undef private
#undef protected

#include "original_exe.h"

#include "../interface/interface_kit.inc"
#include "profile_kit.inc"

C_Campaign *&g_campaign = g_gameProfile.m_campaign;
S_PlayMode *&g_playMode = g_gameProfile.m_playMode;

namespace H {

#define FC __attribute__((fastcall))
#define TC __attribute__((thiscall))
constexpr uint32_t O_GAME_PROFILE = 0x008aea0c, O_SAVE_VALUES = 0x00868b3c, O_INVERT_MOUSE = 0x008aec0c;

// ---- the original's player ----
struct S_ODiary {
    uint8_t locked, pad[3];
    S_OVec<int> texts, current;
};
struct S_OPlayer {
    C_str name, lastSave, lastSaveText;
    struct S_Slot {
        int mission;
        C_str file;
    } slots[5];                                         // +0x0C
    int difficulty;                                     // +0x34
    C_PlayerOptions options;                            // +0x38
    int progress[2][4];                                 // +0x74
    S_ODiary diaries[2];                                // +0x94
    S_OVec<int> debriefing;                             // +0xDC
    uint8_t keyBindings[0x14];                          // +0xEC
    S_OVec<C_MovieList::S_Movie> movies;                // +0x100
};
static_assert(sizeof(S_OPlayer) == 0x110 && offsetof(S_OPlayer, keyBindings) == 0xEC, "the original's player");
S_OPlayer *g_orig;
C_PlayerProfile *g_port;

// ---- the world ----
struct S_Found {
    uint32_t attributes;
    const char *name;
};
struct S_World {
    std::set<std::string> dirs;
    std::vector<S_Found> found;
    bool unicode, allExist, makeFails, renameFails, renameTaken, deletes, removes, findFails, app, mission, driver, date;
    int current, counts[2], numbers[2], missionId, single, mode, emptyText, quick, quickMission;
    uint32_t exists;
    bool configLoads;
    std::map<std::string, int> ints;
    std::map<std::string, std::string> strings;
} g_w;
std::string g_cwd;
size_t g_findAt;
int g_errno;
uint32_t HashOf(const char *s)
{
    uint32_t h = 17;
    while (*s)
        h = h * 31 + uint8_t(*s++);
    return h ^ h >> 7;
}
const char *Safe(const char *s) { return s ? s : "(null)"; }

bool FC F_SetWorkingDirectory(const char *a, const char *b, const char *c)
{
    std::string dir = a ? a : "";
    if (a && b)
        dir += std::string("\\") + b;
    if (a && b && c)
        dir += std::string("\\") + c;
    const bool ok = dir.empty() || g_w.dirs.count(dir);
    if (ok)
        g_cwd = dir;
    Log("SetWorkingDirectory %s %s %s -> %d", Safe(a), Safe(b), Safe(c), ok);
    return ok;
}
std::string At(const char *path) { return g_cwd.empty() ? std::string(path) : g_cwd + "\\" + path; }
int FC F_MakeDirectory(const char *path)
{
    const std::string full = At(path);
    const int error = g_w.allExist || g_w.dirs.count(full) ? EEXIST : g_w.makeFails ? ENOENT : 0;
    if (!error)
        g_w.dirs.insert(full);
    Log("MakeDirectory %s -> %d", full.c_str(), error);
    g_errno = errno = error;
    return error ? -1 : 0;
}
int *__cdecl O_Errno() { return &g_errno; }
bool FC F_RenameFile(const char *from, const char *to)
{
    Log("RenameFile %s %s (in %s)", from, to, g_cwd.c_str());
    if (!g_w.renameFails && !g_w.renameTaken) {
        g_w.dirs.erase(At(from));
        g_w.dirs.insert(At(to));
        return true;
    }
    SetLastError(g_w.renameTaken ? ERROR_ALREADY_EXISTS : ERROR_ACCESS_DENIED);
    return false;
}
bool FC F_DeleteTree(const char *path)
{
    Log("DeleteDirectoryTree %s (in %s)", path, g_cwd.c_str());
    return g_w.deletes;
}
bool FC F_RemoveDir(const char *path)
{
    Log("RemoveDir %s", path);
    return g_w.removes;
}
bool FC F_SetAttributes(const char *path, uint32_t attributes)
{
    Log("SetAttributes %s %x", path, attributes);
    return true;
}
// (The original's _finddata_t: the name at +0x14.)
int FindInto(void *data, uint32_t nameAt)
{
    if (g_findAt >= g_w.found.size())
        return -1;
    const S_Found &f = g_w.found[g_findAt++];
    Ref<uint32_t>(data, 0) = f.attributes;
    std::strcpy(&Ref<char>(data, nameAt), f.name);
    return 0;
}
int FindFirst(const char *pattern, void *data, uint32_t nameAt)
{
    Log("FindFirst %s", pattern);
    g_findAt = 0;
    return g_w.findFails || FindInto(data, nameAt) ? -1 : 5;
}
int FindNext(int handle, void *data, uint32_t nameAt)
{
    Log("FindNext %d", handle);
    return FindInto(data, nameAt);
}
void FC F_FindClose(int handle) { Log("FindClose %d", handle); }
int FC O_FindFirst(const char *pattern, void *data) { return FindFirst(pattern, data, 0x14); }
int FC O_FindNext(int handle, void *data) { return FindNext(handle, data, 0x14); }
bool FC F_FileExists(const char *path)
{
    const bool ok = g_w.exists >> HashOf(path) % 32 & 1;
    Log("FileExists %s -> %d", path, ok);
    return ok;
}
bool FC F_GetDateString(const char **text, bool forFileName)
{
    *text = g_w.date ? "6. 12. 2026  10:30" : nullptr;
    Log("GetDateString %d", forFileName);
    return true;
}
const char *__cdecl F_GetGameDirectory() { return "X:\\Game"; }

// The old profile's text file.
bool ConfigLoad(const C_str &file)
{
    Log("config Load %s (in %s)", file.c_str(), g_cwd.c_str());
    return g_w.configLoads;
}
bool TC O_ConfigLoad(void *, uint32_t rep)
{
    const bool ok = ConfigLoad(reinterpret_cast<C_str &>(rep));
    reinterpret_cast<C_str &>(rep).~C_str();
    return ok;
}
bool FC F_ConfigGetInt(void *, const char *key, int *value)
{
    Log("config GetInt %s", key);
    if (!g_w.ints.count(key))
        return false;
    *value = g_w.ints[key];
    return true;
}
bool FC F_ConfigGetString(void *, const char *key, char *value)
{
    Log("config GetString %s", key);
    if (!g_w.strings.count(key))
        return false;
    std::strcpy(value, g_w.strings[key].c_str());
    return true;
}

// The texts, the campaign, the app, the player's directory.
C_str TextOf(int id)
{
    Log("text %x", id);
    if (id == g_w.emptyText)
        return C_str();
    return id == 0x802 ? C_str("%s$%s$quick %s") : id == 0x803 ? C_str("%s$%s$%s") : C_str(("T" + std::to_string(id)).c_str());
}
C_str *TC O_TextsGet(void *, C_str *out, int id) { return new (out) C_str(TextOf(id)); }
bool TC O_TextsLoad(void *, const char *file)
{
    Log("texts Load %s", file);
    return true;
}
C_str Directory()
{
    Log("profile directory");
    return C_str("PlayersProfiles\\Tester\\");
}
C_str *TC O_GetProfileDirectory(void *, C_str *out) { return new (out) C_str(Directory()); }
alignas(16) uint8_t g_campaigns[2][0x400], g_missions[2][0x100], g_playModes[2][0x40];
int CountOf(int campaign)
{
    Log("CountMissions %d", campaign);
    return g_w.counts[campaign & 1];
}
int NumberOf(int campaign)
{
    Log("GetMissionNumber %d", campaign);
    return g_w.numbers[campaign & 1];
}
int IdOf(int campaign, int number)
{
    Log("GetMissionId %d %d", campaign, number);
    return g_w.missionId <= 0 ? g_w.missionId : g_w.missionId + number;
}
void *MissionNow()
{
    Log("GetCurrentMission");
    return g_w.mission ? g_missions[g_side] : nullptr;
}
int TC O_CountMissions(void *, int campaign) { return CountOf(campaign); }
int TC O_GetMissionNumber(void *, int campaign) { return NumberOf(campaign); }
int TC O_GetMissionId(void *, int campaign, int number) { return IdOf(campaign, number); }
void *TC O_GetCurrentMission(void *) { return MissionNow(); }
void *__cdecl F_GetGameApp() { return g_w.app ? g_missions : nullptr; }
bool QuickSaveMission(const C_str &file, int *mission)
{
    const bool ok = g_w.quick >> HashOf(file.c_str()) % 16 & 1;
    Log("GetQuickSaveMission %s %d -> %d", file.c_str(), mission != nullptr, ok);
    if (mission && g_w.quickMission != -9)
        *mission = g_w.quickMission;
    return ok;
}
bool TC O_GetQuickSaveMission(void *, const C_str *file, int *mission) { return QuickSaveMission(*file, mission); }

// The key bindings (key_bindings.cpp's test is its own): a chunk of 4 bytes.
bool BindingsSave(C_chunk &chunk)
{
    Log("bindings Save depth %d", chunk.m_depth);
    chunk.Write(g_w.current);
    return true;
}
bool BindingsLoad(C_chunk &chunk)
{
    int value = -1;
    chunk.Read(value);
    Log("bindings Load depth %d: %d", chunk.m_depth, value);
    return true;
}
void BindingsDefaults(int layout, int *unknown14)
{
    Log("bindings SetDefaults %d", layout);
    if (layout == 0)
        *unknown14 = 0;                                 // (see above: the original's garbage)
}
bool TC O_BindingsSave(void *, C_chunk *chunk) { return BindingsSave(*chunk); }
bool TC O_BindingsLoad(void *, C_chunk *chunk) { return BindingsLoad(*chunk); }
void TC O_BindingsDefaults(uint8_t *self, int layout) { BindingsDefaults(layout, &Ref<int>(self - 0xEC, 0x4C)); }

// What the options reach.
void *g_soundVt[64];
void **g_sound = g_soundVt;
float TC O_SetMusicVolume(void *, float v)
{
    Log("SetMusicVolume %s", FloatText(v).c_str());
    return v;
}
float TC O_SetMasterVolume(void *, float v)
{
    Log("SetMasterVolume %s", FloatText(v).c_str());
    return v;
}
void TC O_SoundOther(void *) { Log("sound other slot"); }
void *__cdecl O_GetSoundModule() { return &g_sound; }
void MouseScale(int x, int y, int z) { Log("SetMouseScale %d %d %d", x, y, z); }
bool TC O_SetMouseScale(void *, int x, int y, int z)
{
    MouseScale(x, y, z);
    return true;
}
void TC O_SetVoiceValue(void *, int value) { Log("SetVoiceValue %d", value); }
void *__cdecl F_GetDriver()
{
    Log("driver asked");
    return g_w.driver ? &g_driver : nullptr;
}
void __stdcall G_SetGammaRamp(void *, const uint16_t *ramp, uint32_t flags)
{
    uint32_t h = 1;
    for (int k = 0; k < 768; ++k)
        h = h * 31 + ramp[k];
    Log("SetGammaRamp %u %u .. %u, %u, %u: %08x flags %u", ramp[0], ramp[1], ramp[255], ramp[256 + 100], ramp[512 + 200], h, flags);
}

}  // namespace H

I3D_driver *TestGetDriver()
{
    // (The original asks twice where there is one.)
    I3D_driver *driver = static_cast<I3D_driver *>(H::F_GetDriver());
    if (driver)
        H::F_GetDriver();
    return driver;
}
bool SetWorkingDirectory(const char *a, const char *b, const char *c) { return H::F_SetWorkingDirectory(a, b, c); }
const char *GetGameDirectory() { return H::F_GetGameDirectory(); }
int MakeDirectory(const char *path) { return H::F_MakeDirectory(path); }
bool RenameFile(const char *from, const char *to) { return H::F_RenameFile(from, to); }
bool DeleteDirectoryTree(const char *path) { return H::F_DeleteTree(path); }
bool RemoveDir(const char *path) { return H::F_RemoveDir(path); }
bool SetAttributes(const char *path, uint32_t attributes) { return H::F_SetAttributes(path, attributes); }
intptr_t FileFindFirst(const char *pattern, _finddata_t *data) { return H::FindFirst(pattern, data, offsetof(_finddata_t, name)); }
int FileFindNext(intptr_t handle, _finddata_t *data) { return H::FindNext(int(handle), data, offsetof(_finddata_t, name)); }
void FileFindClose(intptr_t handle) { H::F_FindClose(int(handle)); }
bool FileExists(const char *path) { return H::F_FileExists(path); }
bool GetDateString(const char **text, bool forFileName) { return H::F_GetDateString(text, forFileName); }
bool C_ConfigFile::Load(C_str file) { return H::ConfigLoad(file); }
bool C_ConfigFile::Save(C_str) { return false; }
bool C_ConfigFile::SetString(const char *, const char *) { return false; }
bool C_ConfigFile::GetInt(const char *key, int *value) { return H::F_ConfigGetInt(this, key, value); }
bool C_ConfigFile::GetString(const char *key, char *value, int) { return H::F_ConfigGetString(this, key, value); }
C_str C_GameTexts::Get(int id) const { return H::TextOf(id); }
bool C_GameTexts::Load(const char *file) { return H::O_TextsLoad(nullptr, file); }
C_str C_GameProfile::GetProfileDirectory() { return H::Directory(); }
int C_Campaign::CountMissions(int campaign) { return H::CountOf(campaign); }
int C_Campaign::GetMissionNumber(int campaign) { return H::NumberOf(campaign); }
int C_Campaign::GetMissionId(int campaign, int number) { return H::IdOf(campaign, number); }
C_MissionDef *C_Campaign::GetCurrentMission() { return static_cast<C_MissionDef *>(H::MissionNow()); }
C_GameApp *GetGameApp() { return static_cast<C_GameApp *>(H::F_GetGameApp()); }
bool C_GameApp::GetQuickSaveMission(const C_str &file, int *mission) { return H::QuickSaveMission(file, mission); }
bool C_KeyBindings::Save(C_chunk &chunk) const { return H::BindingsSave(chunk); }
bool C_KeyBindings::Load(C_chunk &chunk) { return H::BindingsLoad(chunk); }
void C_KeyBindings::SetDefaults(int layout) { H::BindingsDefaults(layout, &H::g_port->m_options.unknown14); }
C_SoundModule *GetSoundModule() { return reinterpret_cast<C_SoundModule *>(&H::g_sound); }
float C_SoundModule::SetMusicVolume(float v) { return H::O_SetMusicVolume(nullptr, v); }
float C_SoundModule::SetMasterVolume(float v) { return H::O_SetMasterVolume(nullptr, v); }
bool C_Controls::SetMouseScale(int x, int y, int z)
{
    H::MouseScale(x, y, z);
    return true;
}
void C_Controls::SetInvertMouse(bool on) { m_invertMouse = on; }
void C_NetGame::SetVoiceValue(int value) { H::O_SetVoiceValue(nullptr, value); }

namespace H {

const char *const NAMES[] = {"Tester", "Bob", "Zoe", "Profile_0", "Profile_1", "J\xC3\xAD" "m", ""};
const char *const SAVES[] = {"", "CAM_quick.sav", "LOW_quick.sav", "CAR_quick.sav", "SMCAM_quick.sav", "SMCAR_quick.sav", "CAM_0102.sav",
                             "PlayersProfiles\\Tester\\CAM_quick.sav", "a\\LOW_0001.sav", "xCAM_quick", "quick", "\\", "dir\\",
                             "CAR_quickCAM_"};
const char *const SAVE_TEXTS[] = {"", "Campaign$Arctic 1$1. 2. 2003", "a$b", "none", "$$", "$", "a$$b$c", "x$y$"};
const char *const MOVIES_ASKED[] = {"Intro.bik", "introarctic.BIK", "D_Outro.bik", "none.bik", "Outro2.bik", "D_InFrance1.bik"};

// ---- the files ----
std::string Z(const std::string &s) { return s + std::string(1, '\0'); }
std::string Ints(int n)
{
    std::string s;
    for (int k = 0; k < n; ++k)
        s += Pod(I(-2, 30));
    return s;
}
std::string Short(const std::string &s) { return P(0.1) ? s.substr(0, size_t(I(0, int(s.size())))) : s; }
std::string Flags(int n)
{
    std::string s;
    for (int k = 0; k < n; ++k)
        s += char(P(0.5));
    return s;
}
std::string MovieChunks()
{
    std::string s;
    for (int n = I(0, 3); n > 0; --n) {
        const int id = P(0.85) ? Pick({0x1EC8, 0x1EC9}) : 0x1ECA;
        s += Chunk(id, Flags(id == 0x1EC8 ? (P(0.8) ? 10 : I(0, 12)) : P(0.6) ? 7 : I(0, 20)));
    }
    return s;
}
std::string ProfileChunk(int kind)
{
    switch (kind) {
    case 0: return Chunk(0x1EDD, Z(Pick(NAMES)));
    case 1: return Chunk(0x1EE8, Z(Pick(SAVES)));
    case 2: return Chunk(0x1EEA, Z(Pick(SAVES)));
    case 3: return Chunk(0x1EEB, Z(Pick(SAVE_TEXTS)));
    case 4: return Chunk(0x1EFA + I(0, 4), Z(Pick(SAVES)));
    case 5: return Chunk(0x1EF0, MovieChunks());
    case 6: return Chunk(0x1EE6, Short(Ints(5)));
    case 7: return Chunk(0x1EF5, Short(Ints(5)));
    case 8: return Chunk(0x1EFF, Short(Ints(1)));
    case 9: return Chunk(0x1F05 + I(0, 1), Short(Ints(4)));
    default: return Chunk(Pick({0x1EDE, 0x1EFB + 4, 0x1F07, 0x1EE7, 0x1EE9}), Flags(I(0, 9)));
    }
}
std::string ProfileFile()
{
    if (P(0.05))
        return Pick({"", "abc"});
    std::string s;
    if (P(0.4))
        for (int kind : {0, 8, 9, 9, 2, 3, 7, 4, 4, 5})
            s += ProfileChunk(kind);
    else
        for (int n = I(0, 10); n > 0; --n)
            s += ProfileChunk(I(0, 10));
    // (Cut off in a chunk's header: the last id stays.)
    if (P(0.12))
        s += ProfileChunk(I(6, 9)) + std::string(size_t(I(1, 5)), 'x');
    return Chunk(P(0.95) ? 0x1EDC : 0x1EDB, s);
}
float OptionValue() { return P(0.3) ? Pick({0.0f, 50.0f, 100.0f, 66.6f, 99.99999f, 49.999996f}) : P(0.15) ? F(-300, 40000) : F(0, 100); }
std::string OptionValues()
{
    std::string s;
    for (int k = 0; k < 5; ++k)
        s += Pod(OptionValue());
    s += Pod(I(0, 9)) + Pod(P(0.8) ? I(0, 3) : Pick({-1, 4, 100})) + Flags(28) + Flags(4);
    return s;
}
std::string OptionsFile()
{
    if (P(0.04))
        return Pick({"", "abc"});
    std::string s = Chunk(P(0.95) ? 0x25A0 : 0x25A1, P(0.9) ? Pod(0x141) : P(0.5) ? Pod(0x140) : std::string("ab"));
    if (P(0.06))
        return s;
    s += Chunk(P(0.93) ? 0x25A6 : 0x25A5, P(0.9) ? Pod(I(0, 99)) : "");
    if (P(0.06))
        return s + (P(0.5) ? "xy" : "");
    const std::string inner = P(0.9) ? Chunk(P(0.93) ? 0x1201 : 0x1202, Short(OptionValues())) : std::string();
    return s + Chunk(P(0.93) ? 0x25A5 : 0x25A6, inner);
}
std::string DiaryBytes()
{
    std::string s;
    for (int n = I(0, 4); n > 0; --n) {
        const int id = P(0.85) ? Pick({0x6F, 0x70, 0, 2}) : 1;
        std::string texts;
        for (int k = I(0, 4); k > 0; --k)
            texts += Chunk(P(0.85) ? 0x71 : 0x72, Pod(I(1, 9999)));
        s += Chunk(id, texts);
    }
    return s;
}
std::string SavedGame()
{
    std::string s;
    for (int n = I(0, 3); n > 0; --n)
        s += Chunk(P(0.85) ? 0x15B3 : 0x15B2, DiaryBytes());
    if (P(0.1))
        s += "xyz";
    return P(0.05) ? std::string("ab") : Chunk(P(0.92) ? 1000 : 1001, s);
}

// ---- the world ----
S_World RandomWorld()
{
    S_World w;
    if (P(0.9))
        w.dirs.insert("PlayersProfiles");
    for (const char *n : NAMES)
        if (*n && P(0.6))
            w.dirs.insert(std::string("PlayersProfiles\\") + n);
    static const char *const FOUND[] = {".", "..", "Tester", "Bob", "Profile_0", "Profile_1", "a.txt", "dialogs.txt", "DIALOGS.TXT", "B.TXT"};
    for (int n = P(0.08) ? 0 : I(1, 7); n > 0; --n)
        w.found.push_back({P(0.75) ? Pick({0x10u, 0x11u, 0x30u}) : 0x20u, Pick(FOUND)});
    w.unicode = P(0.5);
    w.allExist = P(0.06);
    w.makeFails = P(0.1);
    w.renameFails = P(0.2);
    w.renameTaken = P(0.2);
    w.deletes = P(0.75);
    w.removes = P(0.6);
    w.findFails = P(0.1);
    w.app = P(0.9);
    w.mission = P(0.9);
    w.driver = P(0.85);
    w.date = P(0.93);
    w.current = P(0.8) ? I(0, 1) : Pick({2, -1});
    w.counts[0] = I(1, 25);
    w.counts[1] = I(1, 9);
    w.numbers[0] = I(0, 20);
    w.numbers[1] = P(0.1) ? -1 - w.counts[0] : I(0, 8);
    w.missionId = P(0.2) ? I(-1, 0) : I(1, 500);
    w.single = P(0.7) ? 0 : P(0.8) ? 1 : 2;
    w.mode = w.single ? Pick({0, 0, 3, 3, 1}) : P(0.9) ? I(1, 3) : Pick({0, 4, -1});
    w.emptyText = P(0.8) ? -1 : Pick({0x802, 0x803, 0x89A, 0x89B, 0x89C, 0x89D, 0x89E});
    w.quick = int(U32() | (P(0.3) ? 0xFFFFu : 0u)) & (P(0.2) ? 0 : -1);
    w.quickMission = P(0.1) ? Pick({-9, -1, 0}) : w.counts[0] + I(-3, 6);
    w.exists = P(0.5) ? 0xFFFFFFFFu : U32();
    w.configLoads = P(0.85);
    w.ints["LASTGAME"] = I(-1, 9);
    for (const char *key : {"GAME_DIFFICULTY", "LASTCAMPAIGN", "LASTLONEWOLF", "LASTCARNAGE"})
        if (P(0.85))
            w.ints[key] = I(-1, 9);
    if (P(0.85))
        w.strings["LASTSAVE"] = Pick(SAVES);
    if (P(0.85))
        w.strings["LASTSAVETEXT"] = Pick(SAVE_TEXTS);
    return w;
}
void ApplyWorld(int side)
{
    uint8_t *profile = OriginalAt<uint8_t *>(O_GAME_PROFILE);
    Ref<int>(g_campaigns[side], side ? offsetof(C_Campaign, m_current) : 0xE8) = g_w.current;
    Ref<int>(g_missions[side], side ? offsetof(C_MissionDef, m_id) : 8) = 4000 + g_w.missionId;
    Ref<int>(g_playModes[side], side ? offsetof(S_PlayMode, singleMission) : 4) = g_w.single;
    Ref<int>(g_playModes[side], side ? offsetof(S_PlayMode, mode) : 8) = g_w.mode;
    if (side) {
        g_gameProfile.m_unicodeFont = g_w.unicode;
        g_gameProfile.m_campaign = reinterpret_cast<C_Campaign *>(g_campaigns[1]);
        g_gameProfile.m_playMode = reinterpret_cast<S_PlayMode *>(g_playModes[1]);
    } else {
        profile[0x30] = g_w.unicode;
        Ref<void *>(profile, 4) = g_campaigns[0];
        Ref<void *>(profile, 0x28) = g_playModes[0];
    }
}

// ---- the snapshot ----
int *SaveValues(int side) { return side ? g_scriptModule.GetSaveGameValues() : OriginalAt<int *>(O_SAVE_VALUES); }
const char *FindDirectory(int side, const char *name)
{
    return side ? FindProfileDirectory(name) : OFast<const char *>(0x006aefe0, name);
}
void Snap(int side)
{
    const S_OPlayer *o = g_orig;
    const C_PlayerProfile *p = g_port;
    std::string s = "player " + Quote(side ? p->m_name : o->name) + " last " + Quote(side ? p->m_lastSave : o->lastSave) + " " +
                    Quote(side ? p->m_lastSaveText : o->lastSaveText) + " slots";
    for (int k = 0; k < 5; ++k)
        s += " " + std::to_string(side ? p->m_saveSlots[k].mission : o->slots[k].mission) + Quote(side ? p->m_saveSlots[k].file : o->slots[k].file);
    s += " difficulty " + std::to_string(side ? p->m_difficulty : o->difficulty) + " progress";
    for (int k = 0; k < 8; ++k)
        s += " " + std::to_string((side ? p->m_progress : o->progress)[k / 4][k % 4]);
    g_log.push_back(s);
    g_log.push_back("options " + Hex(Raw(side ? &p->m_options : &o->options, 0x3C)));
    s = "diaries";
    for (int d = 0; d < 2; ++d)
        for (int list = 0; list < 2; ++list) {
            s += " [";
            const std::vector<int> &pv = list ? p->m_diaries[d].m_current : p->m_diaries[d].m_texts;
            const S_OVec<int> &ov = list ? o->diaries[d].current : o->diaries[d].texts;
            for (size_t k = 0; k < (side ? pv.size() : ov.Size()); ++k)
                s += " " + std::to_string(side ? pv[k] : ov.first[k]);
            s += "]";
        }
    s += " movies";
    for (size_t k = 0; k < (side ? p->m_movies.m_movies.size() : o->movies.Size()); ++k) {
        const C_MovieList::S_Movie &m = side ? p->m_movies.m_movies[k] : o->movies.first[k];
        s += " " + std::to_string(m.seen) + "/" + std::to_string(m.textId) + "/" + m.file;
    }
    g_log.push_back(s);
    s = "names";
    for (const char *n : NAMES)
        s += std::string(" ") + n + "=" + Safe(FindDirectory(side, n));
    s += " in '" + g_cwd + "' values " + std::to_string(std::count(SaveValues(side), SaveValues(side) + 256, 0)) + " invert " +
         std::to_string(side ? int(Ref<uint8_t>(&g_controls.m_invertMouse, 0)) : int(*OriginalAt<uint8_t *>(O_INVERT_MOUSE)));
    for (const std::string &d : g_w.dirs)
        s += " " + d;
    g_log.push_back(s);
    SnapFiles();
}

// ---- the steps ----
enum {
    OP_CREATE, OP_DELETE, OP_FORGET, OP_SCAN, OP_TEXTS, OP_GET_NAME, OP_SELECT, OP_RENAME, OP_SAVE, OP_LOAD, OP_SAVE_OPTIONS, OP_LOAD_OPTIONS,
    OP_DEFAULTS, OP_LAYOUT, OP_APPLY, OP_SWITCH, OP_OPTIONS_CHUNK, OP_DIFFICULTY, OP_SET_PROGRESS, OP_PROGRESS, OP_DIARY, OP_MOVIE,
    OP_GET_LAST, OP_SET_LAST, OP_LAST_TEXT, OP_SAVE_GAME, OP_LOAD_GAME, OP_CHECK, OP_POKE_SAVES, OP_POKE_OPTIONS, OP_WORLD, OP_COUNT
};
const int WEIGHTS[OP_COUNT] = {5, 4, 3, 5, 2, 4, 7, 5, 4, 6, 4, 6, 1, 1, 5, 5, 3, 2, 5, 5, 8, 4, 3, 10, 5, 4, 5, 8, 8, 6, 8};
int g_opCounts[OP_COUNT];
struct S_Op {
    int kind, a, b, c;
    std::string name, name2, save, text;
    std::string options;
    S_World world;
};
S_Op RandomOp()
{
    int all = 0;
    for (int w : WEIGHTS)
        all += w;
    int at = I(0, all - 1), kind = 0;
    while (at >= WEIGHTS[kind])
        at -= WEIGHTS[kind++];
    S_Op op{kind, I(0, 9), I(0, 99), I(-1, 30), Pick(NAMES), Pick(NAMES), Pick(SAVES), Pick(SAVE_TEXTS), OptionValues(), S_World()};
    if (kind == OP_WORLD)
        op.world = RandomWorld();
    return op;
}
void __cdecl PortCallback(const char *name, int context) { Log("found %s %d", name, context); }
void FC OrigCallback(const char *name, int context) { Log("found %s %d", name, context); }
#define B(x) int((x) & 0xFF)

void Run(int side, const S_Op &op)
{
    const bool o = side == 0;
    g_opCounts[op.kind] += side;
    S_OPlayer *os = g_orig;
    C_PlayerProfile *ps = g_port;
    const char *name = op.name.c_str();
    const int campaign = op.b < 6 ? -1 : op.b < 12 ? 2 : op.b & 1;
    switch (op.kind) {
    case OP_CREATE:
        Log("CreateProfile %s -> %d", name, o ? OriginalAt<int(__stdcall *)(const char *)>(0x006ae8e0)(name) : CreateProfile(name));
        break;
    case OP_DELETE:
        Log("DeleteProfile %s -> %d", name, o ? B(OriginalAt<uint32_t(__stdcall *)(const char *)>(0x006aef40)(name)) : int(DeleteProfile(name)));
        break;
    case OP_FORGET:
        Log("ForgetProfileName %s -> %d", name, o ? B(OFast<uint32_t>(0x006af0f0, name)) : int(ForgetProfileName(name)));
        break;
    case OP_SCAN: {
        const bool with = op.a < 7;
        if (o)
            OThis<void>(0x006af200, os, with ? reinterpret_cast<void *>(OrigCallback) : nullptr, op.b);
        else
            ScanProfiles(with ? PortCallback : nullptr, op.b);
        break;
    }
    case OP_TEXTS:
        o ? OThis<void>(0x006b13b0, os, name) : LoadGameTexts(name);
        break;
    case OP_GET_NAME: {
        const C_str &own = o ? os->name : ps->m_name;
        if (g_w.unicode && !FindDirectory(side, own.c_str()))
            break;
        C_str out;
        o ? void(OThis<void *>(0x006ae7e0, os, &out)) : void(out = ps->GetName());
        g_log.push_back("GetName " + Quote(out));
        break;
    }
    case OP_SELECT:
        Log("SelectProfile %s -> %d", name, o ? B(OThis<uint32_t>(0x006af480, os, name)) : int(ps->SelectProfile(name)));
        break;
    case OP_RENAME:
        Log("Rename %s %s -> %d", name, op.name2.c_str(),
            o ? OThis<int>(0x006aec40, os, name, op.name2.c_str()) : ps->Rename(name, op.name2.c_str()));
        break;
    case OP_SAVE: case OP_SAVE_OPTIONS:
        g_writeFails = op.a == 0;
        if (op.kind == OP_SAVE)
            Log("Save -> %d", o ? B(OThis<uint32_t>(0x006b0cc0, os)) : int(ps->Save()));
        else
            Log("SaveOptions -> %d", o ? B(OThis<uint32_t>(0x006b2c70, os)) : int(ps->SaveOptions()));
        g_writeFails = false;
        break;
    case OP_LOAD:
        Log("Load -> %d", o ? B(OThis<uint32_t>(0x006afdb0, os)) : int(ps->Load()));
        break;
    case OP_LOAD_OPTIONS:
        Log("LoadOptions -> %d", o ? B(OThis<uint32_t>(0x006b3060, os)) : int(ps->LoadOptions()));
        break;
    case OP_DEFAULTS:
        o ? OThis<void>(0x006b34e0, os) : ps->SetDefaultOptions();
        break;
    case OP_LAYOUT:
        o ? OThis<void>(0x006b3520, os, op.b) : ps->SetKeyLayout(op.b);
        break;
    case OP_APPLY:
        switch (op.b % 6) {
        case 0: o ? OThis<void>(0x006b35c0, os) : ps->ApplyVolume(); break;
        case 1: o ? OThis<void>(0x006b35f0, os) : ps->ApplyMusicVolume(); break;
        case 2: o ? OThis<void>(0x006b3530, os) : ps->ApplyGamma(); break;
        case 3: o ? OThis<void>(0x006b3660, os) : ps->ApplyHardwareOption(); break;
        case 4: o ? OThis<void>(0x006b3640, os) : ps->ApplyVoiceValue(); break;
        default: o ? OThis<void>(0x006b3610, os) : ps->ApplyMouse(); break;
        }
        break;
    case OP_SWITCH:
        Log("IsEnabled %d -> %d", op.b % 7, o ? B(OThis<uint32_t>(0x006b3700, &os->options, op.b % 7)) : int(ps->m_options.IsEnabled(op.b % 7)));
        if (op.a == 9)
            o ? OThis<void>(0x006b3740, &os->options) : ps->m_options.SetDefaults();
        if (op.a < 5)
            o ? OThis<void>(0x006b36a0, &os->options, op.a, int(op.b & 1)) : ps->m_options.SetSwitch(op.a, op.b & 1);
        break;
    case OP_OPTIONS_CHUNK: {
        C_chunk chunk;
        if (op.a) {
            chunk.Open("options.sav", true);
            o ? OThis<void>(0x006b3850, &os->options, &chunk) : ps->m_options.Save(chunk);
        } else
            o ? OThis<void>(0x006b3850, &os->options, &chunk) : ps->m_options.Save(chunk);
        chunk.Close();
        break;
    }
    case OP_DIFFICULTY:
        o ? OThis<void>(0x006b1730, os, op.a - 2) : ps->SetDifficulty(op.a - 2);
        break;
    case OP_SET_PROGRESS:
        Log("SetProgress %d %d -> %d", campaign, op.c, o ? B(OThis<uint32_t>(0x006b15f0, os, campaign, op.c)) : int(ps->SetProgress(campaign, op.c)));
        break;
    case OP_PROGRESS:
        Log("HasProgress %d -> %d", campaign, o ? B(OThis<uint32_t>(0x006b1660, os, campaign)) : int(ps->HasProgress(campaign)));
        Log("GetBestProgress -> %d", o ? OThis<int>(0x006b16c0, os, campaign) : ps->GetBestProgress(campaign));
        Log("GetProgress -> %d", o ? OThis<int>(0x006b16e0, os, campaign) : ps->GetProgress(campaign));
        break;
    case OP_DIARY: {
        void *d = o ? OThis<void *>(0x006ae7c0, os) : ps->GetDiary();
        Log("GetDiary -> %d", d == (o ? static_cast<void *>(&os->diaries[1]) : &ps->m_diaries[1]));
        if (op.a < 7)
            o ? OThis<void>(0x006a7ad0, d, op.b) : static_cast<C_Diary *>(d)->AddText(op.b);
        else if (op.a == 7)
            o ? OThis<void>(0x006a7c80, d) : static_cast<C_Diary *>(d)->CommitCurrent();
        else
            o ? OThis<void>(0x006b4950, os) : ps->ClearCurrentDiary();
        break;
    }
    case OP_MOVIE: {
        const char *file = MOVIES_ASKED[op.b % 6];
        o ? OThis<void>(0x006b15b0, os, file, int(op.a & 1)) : ps->SetMovieSeen(file, op.a & 1);
        break;
    }
    case OP_GET_LAST: {
        const C_str *last = o ? OThis<const C_str *>(0x006b3ec0, os) : ps->GetLastSave();
        Log("GetLastSave own %d", last == (o ? &os->lastSave : &ps->m_lastSave));
        break;
    }
    case OP_SET_LAST: {
        const C_str save(op.save.c_str());
        o ? OThis<void>(0x006b3fb0, os, &save) : ps->SetLastSave(save);
        break;
    }
    case OP_LAST_TEXT: {
        C_str parts[3] = {C_str("old1"), C_str("old2"), C_str("old3")};
        const int ok = o ? B(OThis<uint32_t>(0x006b3de0, os, &parts[0], &parts[1], &parts[2])) : int(ps->GetLastSaveText(&parts[0], &parts[1], &parts[2]));
        Log("GetLastSaveText -> %d %s %s %s", ok, parts[0].c_str(), parts[1].c_str(), parts[2].c_str());
        break;
    }
    case OP_SAVE_GAME: {
        C_chunk chunk;
        if (op.a)
            chunk.Open("game.sav", true);
        Log("SaveGame -> %d", o ? B(OThis<uint32_t>(0x006b4570, os, &chunk)) : int(ps->SaveGame(chunk)));
        chunk.Close();
        break;
    }
    case OP_LOAD_GAME: {
        C_chunk chunk;
        if (op.a)
            chunk.Open("game.bin", false);
        const int ok = o ? B(OThis<uint32_t>(0x006b4720, os, &chunk)) : int(ps->LoadGame(chunk));
        Log("LoadGame -> %d depth %d at %d", ok, chunk.m_depth, chunk.GetPosition());
        chunk.Close();
        break;
    }
    case OP_CHECK:
        Log("CheckSaves -> %d", o ? B(OThis<uint32_t>(0x006b0660, os)) : int(ps->CheckSaves()));
        break;
    case OP_POKE_SAVES: {
        (o ? os->lastSave : ps->m_lastSave) = op.save.c_str();
        (o ? os->lastSaveText : ps->m_lastSaveText) = op.text.c_str();
        if (op.a < 5) {
            (o ? os->slots[op.a].mission : ps->m_saveSlots[op.a].mission) = op.c;
            (o ? os->slots[op.a].file : ps->m_saveSlots[op.a].file) = op.save.c_str();
        }
        SaveValues(side)[op.b] = 5;
        SaveValues(side)[255] = 7;
        if (op.a < 3)
            (o ? os->name : ps->m_name) = name;
        break;
    }
    case OP_POKE_OPTIONS:
        std::memcpy(static_cast<void *>(o ? &os->options : &ps->m_options), op.options.data(), 0x3C);
        break;
    case OP_WORLD: {
        std::set<std::string> dirs = g_w.dirs;
        g_w = op.world;
        g_w.dirs = dirs;
        ApplyWorld(side);
        break;
    }
    default:
        break;
    }
}

void TestRound()
{
    std::map<std::string, std::string> files;
    for (const char *n : NAMES) {
        if (P(0.8))
            files[std::string("PlayersProfiles\\") + n + "\\profile.sav"] = ProfileFile();
        if (P(0.8))
            files[std::string("PlayersProfiles\\") + n + "\\Options.bin"] = OptionsFile();
    }
    files["game.bin"] = SavedGame();
    const S_World world = RandomWorld();
    std::vector<S_Op> ops;
    for (int n = I(3, 25); n > 0; --n) {
        ops.push_back(RandomOp());
        if (ops.size() == 1)
            ops[0].kind = Pick({OP_SCAN, OP_CREATE, OP_SELECT});
        else if (ops.size() == 2 && P(0.5))
            ops[1].kind = OP_SELECT;
    }
    std::vector<std::string> logs[2];
    for (int side = 0; side < 2; ++side) {
        StartSide(side, files);
        g_w = world;
        g_cwd.clear();
        ApplyWorld(side);
        for (const char *n : NAMES)
            side ? ForgetProfileName(n) : bool(OFast<uint32_t>(0x006af0f0, n) & 0xFF);
        std::fill_n(SaveValues(side), 256, 3);
        if (side) {
            g_controls.m_invertMouse = false;
            g_port = new C_PlayerProfile();
        } else {
            *OriginalAt<uint8_t *>(O_INVERT_MOUSE) = 0;
            // (As C_GameProfile's constructor leaves it.)
            g_orig = static_cast<S_OPlayer *>(std::calloc(1, sizeof(S_OPlayer)));
            OThis<void>(0x006b3740, &g_orig->options);
            std::memset(g_orig->progress, 0xFF, sizeof g_orig->progress);
            OThis<void>(0x006a6de0, &g_orig->movies);
        }
        g_log.clear();
        Snap(side);
        for (const S_Op &op : ops) {
            Log("-- %d", op.kind);
            Run(side, op);
            Snap(side);
        }
        if (side)
            delete g_port;
        else {
            OThis<void>(0x006b6640, g_orig);
            std::free(g_orig);
        }
        logs[side].swap(g_log);
    }
    CompareLogs(logs[0], logs[1]);
    ShowLogs(logs[0], logs[1]);
}

void *TC O_Lockit(void *self) { return self; }
void SetUp()
{
    SetUpProfileKit();
#define R(at, f) {at, reinterpret_cast<const void *>(f)}
    const S_Redirect redirects[] = {
        R(0x007e42d9, O_Lockit), R(0x007e4375, O_Lockit), R(0x007e7388, O_Errno), R(0x006e92e0, F_SetWorkingDirectory),
        R(0x006e92a0, F_GetGameDirectory), R(0x006edc60, F_MakeDirectory), R(0x006edc90, F_RenameFile), R(0x006e9170, F_DeleteTree),
        R(0x006edca0, F_RemoveDir), R(0x006edcc0, F_SetAttributes), R(0x006edcd0, O_FindFirst), R(0x006edce0, O_FindNext),
        R(0x006edcf0, F_FindClose), R(0x006edc30, F_FileExists), R(0x006edd30, F_GetDateString), R(0x006e9600, O_ConfigLoad),
        R(0x006e9cf0, F_ConfigGetInt), R(0x006e9e40, F_ConfigGetString), R(0x006e5380, O_TextsGet), R(0x006e50c0, O_TextsLoad),
        R(0x006b7420, O_GetProfileDirectory), R(0x006b9350, O_CountMissions), R(0x006b91e0, O_GetMissionNumber),
        R(0x006b9040, O_GetMissionId), R(0x006b94b0, O_GetCurrentMission), R(0x006dcd10, F_GetGameApp),
        R(0x006c4b00, O_GetQuickSaveMission), R(0x006a8a20, O_BindingsSave), R(0x006a8bb0, O_BindingsLoad),
        R(0x006a8e90, O_BindingsDefaults), R(0x004336c0, O_GetSoundModule), R(0x006c6fe0, O_SetMouseScale),
        R(0x0072edf0, O_SetVoiceValue), R(0x007e529c, F_GetDriver),
    };
#undef R
    for (const S_Redirect &r : redirects)
        RedirectOriginal(r.at, r.to);
    for (void *&slot : g_soundVt)
        slot = reinterpret_cast<void *>(O_SoundOther);
    g_soundVt[0x7C / 4] = reinterpret_cast<void *>(O_SetMusicVolume);
    g_soundVt[0x84 / 4] = reinterpret_cast<void *>(O_SetMasterVolume);
    g_graphVt[0x12C / 4] = reinterpret_cast<void *>(G_SetGammaRamp);
    OriginalAt<void (*)()>(0x006ae670)();               // (the name map's static initialiser)
    g_log.clear();
}

}  // namespace H

int main()
{
    using namespace H;
    int exitCode = 0;
    if (!StartKit("player_diff", exitCode))
        return exitCode;
    SetUp();
    const int rounds = Rounds();
    g_case = "Player";
    for (g_round = 0; g_round < rounds; ++g_round)
        TestRound();
    std::printf("player_diff: steps");
    for (int n : g_opCounts)
        std::printf(" %d", n);
    std::printf("\nplayer_diff: %d checks, %d failures\n", checks, failures);
    return failures != 0;
}
