// The game profile (game/profile.cpp) against the original executable's (0x006b49d0 .. 0x006b4b8f the play mode,
// 0x006b4d80 .. 0x006b8170, GetTextDirectory 0x0048fbc0). profile.cpp is compiled into this file; the chunks are real on
// both sides over data files in memory (profile_kit.inc). The objects the profile owns are made by its constructor; their
// functions (the campaign's, the roster's, the squad's, the stocks', the player's, the keys', game.cfg's), the registry,
// FileExists, the game and the script module are the test's, logged: each has its own answer, saves a tag, reads an int.
//
// Each round: a profile, the registry's language, the answers, a saved game (chunks unknown, empty, cut off in a header,
// in another chunk or not), then steps over every function, the fields poked between; the profile's objects freed at the
// end. After each step: the answer, the calls, the fields, the chunk's place, the files written byte by byte.
//
// Not given: a name with '%' (the original's format), a language value without a terminator or empty (GetLanguage and
// IsLanguage then call each other until the stack is full, in the port too), a chunk past its parent's end.
// build_gprofile_diff.bat; HD2_PROFILE_ROUNDS (1,500; HD2_PROFILE_QUICK: 300), HD2_PROFILE_SEED, HD2_INTERFACE_SHOW (a
// round's logs), HD2_INTERFACE_ECHO, HD2_INTERFACE_FIRST_CHANCE.
#include <windows.h>

#include <algorithm>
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

// What the port's source calls in their place.
LONG __stdcall TestRegOpenKeyExA(HKEY root, const char *name, DWORD options, REGSAM access, HKEY *key);
LONG __stdcall TestRegQueryValueExA(HKEY key, const char *name, DWORD *reserved, DWORD *type, BYTE *data, DWORD *size);
LONG __stdcall TestRegCloseKey(HKEY key);

#define INTERFACE_FRAMES 1
#define protected public
#define private public
#include "game/campaign.h"
#include "common/chunk.h"
// The campaign: the test's class (the real one's nodes would all have to be linked).
#define C_Campaign TestCampaign
class TestCampaign {
public:
    ~TestCampaign();
    virtual bool LoadGame(C_chunk &chunk);
    virtual bool SaveGame(C_chunk &chunk);
    bool LoadFiles();
    void Clear();
    int GetObjectiveStatus(int campaign, int operation, int mission, int objective);
    void SetCurrentIndex(int index) { m_current = index; }
    int m_current = 0;
};
#undef RegOpenKeyExA
#undef RegQueryValueExA
#define RegOpenKeyExA TestRegOpenKeyExA
#define RegQueryValueExA TestRegQueryValueExA
#define RegCloseKey TestRegCloseKey
#include "game/profile.cpp"
#undef private
#undef protected

#include "original_exe.h"

#include "../interface/interface_kit.inc"
#include "profile_kit.inc"

// (Only its address is used.)
asm(".comm _g_scriptModule, 0x8000, 4");
decltype(g_gameRole) g_gameRole;

namespace H {

#define FC __attribute__((fastcall))
#define TC __attribute__((thiscall))

struct S_OProfile {
    void *vtable;
    uint8_t *campaign;                                  // +0x04 (the campaign played at +0xE8)
    C_str *config;                                      // +0x08
    uint8_t *hud, *humanStore, *squad, *stock18, *stock1C, *player, *mpSettings, *playMode;   // +0x0C .. +0x28
    C_str language;                                     // +0x2C
    uint8_t unicodeFont, pad[3];
};
static_assert(sizeof(S_OProfile) == 0x34, "the original's profile");
S_OProfile *g_orig;
C_GameProfile *g_port;
bool g_on;                                              // (off while g_gameProfile itself is made and freed)

struct S_World {
    uint32_t answers, exists;
    std::string language, name, lastSave;
    bool key, value, game;
    int role;
} g_w;
uint32_t HashOf(const char *s)
{
    uint32_t h = 17;
    while (*s)
        h = h * 31 + uint8_t(*s++);
    return h ^ h >> 7;
}
// A call logged; its answer.
bool Answer(const char *what)
{
    if (!g_on)
        return true;
    const bool ok = g_w.answers >> HashOf(what) % 32 & 1;
    Log("%s -> %d", what, ok);
    return ok;
}
void Call(const char *what)
{
    if (g_on)
        Log("%s", what);
}
bool SaveTag(const char *what, C_chunk &chunk)
{
    chunk.Write(int(HashOf(what)));
    return Answer(what);
}
bool LoadTag(const char *what, C_chunk &chunk)
{
    int value = -1;
    chunk.Read(value);
    Log("depth %d: %d", chunk.m_depth, value);
    return Answer(what);
}
const char *Stock(const void *stock, const char *a, const char *b)
{
    return stock == (g_side ? static_cast<void *>(g_port->m_itemStock18) : g_orig->stock18) ? a : b;
}

// ---- the registry ----
LONG RegOpen(HKEY root, const char *name, DWORD options, REGSAM access, HKEY *key)
{
    Log("RegOpenKeyEx %x %s %u %x", unsigned(uintptr_t(root)), name, unsigned(options), unsigned(access));
    *key = reinterpret_cast<HKEY>(0x77);
    return g_w.key ? 0 : 2;
}
LONG RegQuery(HKEY key, const char *name, BYTE *data, DWORD *size)
{
    Log("RegQueryValueEx %x %s", unsigned(uintptr_t(key)), name);
    if (!g_w.value)
        return 2;
    if (*size <= g_w.language.size())
        return ERROR_MORE_DATA;
    std::memcpy(data, g_w.language.c_str(), g_w.language.size() + 1);
    *size = DWORD(g_w.language.size() + 1);
    return 0;
}
LONG RegClose(HKEY key)
{
    Log("RegCloseKey %x", unsigned(uintptr_t(key)));
    return 0;
}
bool FC F_FileExists(const char *path)
{
    const bool ok = g_w.exists >> HashOf(path) % 32 & 1;
    Log("FileExists %s -> %d", path, ok);
    return ok;
}
void *__cdecl F_GetGame()
{
    Log("GetGame");
    return g_w.game ? &g_w : nullptr;
}

}  // namespace H
using H::Answer;
using H::Call;
using H::LoadTag;
using H::SaveTag;

LONG __stdcall TestRegOpenKeyExA(HKEY root, const char *name, DWORD options, REGSAM access, HKEY *key)
{
    return H::RegOpen(root, name, options, access, key);
}
LONG __stdcall TestRegQueryValueExA(HKEY key, const char *name, DWORD *, DWORD *, BYTE *data, DWORD *size)
{
    return H::RegQuery(key, name, data, size);
}
LONG __stdcall TestRegCloseKey(HKEY key) { return H::RegClose(key); }
bool FileExists(const char *path) { return H::F_FileExists(path); }
C_game *GetGame() { return static_cast<C_game *>(H::F_GetGame()); }
TestCampaign::~TestCampaign() { Call("~Campaign"); }
bool TestCampaign::LoadGame(C_chunk &chunk) { return LoadTag("campaign LoadGame", chunk); }
bool TestCampaign::SaveGame(C_chunk &chunk) { return SaveTag("campaign SaveGame", chunk); }
bool TestCampaign::LoadFiles() { return Answer("campaign LoadFiles"); }
void TestCampaign::Clear() { Call("campaign Clear"); }
int TestCampaign::GetObjectiveStatus(int a, int b, int c, int d)
{
    H::Log("GetObjectiveStatus %d %d %d %d", a, b, c, d);
    return a + b;
}
C_GameConfig::C_GameConfig() { Call("GameConfig()"); }
void C_GameConfig::SetLastProfile(C_str name) { H::Log("SetLastProfile %s", name.c_str()); }
C_PlayerProfile::C_PlayerProfile() {}
void C_MovieList::Reset() { Call("movies Reset"); }
C_HumanStore::~C_HumanStore() { Call("~HumanStore"); }
void C_HumanStore::Clear() { Call("roster Clear"); }
bool C_HumanStore::Load(C_str file)
{
    H::Log("roster file %s", file.c_str());
    return Answer("roster Load");
}
bool C_HumanStore::SaveGame(C_chunk &chunk, bool withDeath)
{
    H::Log("with death %d", withDeath);
    return SaveTag("roster SaveGame", chunk);
}
bool C_HumanStore::LoadGame(C_chunk &chunk) { return LoadTag("roster LoadGame", chunk); }
void C_ItemStock::Reset() { Call(H::Stock(this, "stock18 Reset", "stock1C Reset")); }
bool C_ItemStock::SaveGame(C_chunk &chunk) { return SaveTag(H::Stock(this, "stock18 SaveGame", "stock1C SaveGame"), chunk); }
bool C_ItemStock::LoadGame(C_chunk &chunk) { return LoadTag(H::Stock(this, "stock18 LoadGame", "stock1C LoadGame"), chunk); }
S_MissionSquad::~S_MissionSquad() { Call("~MissionSquad"); }
void S_MissionSquad::Clear()
{
    for (; !states.empty(); states.pop_back()) {
        Call("soldier deleted");
        std::free(states.back());
    }
}
bool S_MissionSquad::SaveGame(C_chunk &chunk) { return SaveTag("squad SaveGame", chunk); }
bool S_MissionSquad::LoadGame(C_chunk &chunk) { return LoadTag("squad LoadGame", chunk); }
S_MultiplayerSettings::S_MultiplayerSettings() { Call("MpSettings()"); }
S_MultiplayerSettings::~S_MultiplayerSettings() { Call("~MpSettings"); }
bool S_HudOption::SaveGame(C_chunk &chunk) { return SaveTag("hud SaveGame", chunk); }
bool S_HudOption::LoadGame(C_chunk &chunk) { return LoadTag("hud LoadGame", chunk); }
void C_KeyBindings::SetMode(int mode) { H::Log("keys SetMode %d", mode); }
void C_Diary::Clear() { Call(this == &H::g_port->m_player->m_diaries[1] ? "diary Clear" : "another diary Clear"); }
C_Diary *C_PlayerProfile::GetDiary()
{
    Call("GetDiary");
    return &m_diaries[1];
}
void C_PlayerProfile::ClearCurrentDiary() { Call("ClearCurrentDiary"); }
bool C_PlayerProfile::SelectProfile(const char *name)
{
    H::Log("SelectProfile %s", name);
    return Answer("player SelectProfile");
}
void C_PlayerProfile::SetDifficulty(int difficulty) { H::Log("SetDifficulty %d", difficulty); }
C_str C_PlayerProfile::GetName() const
{
    Call("GetName");
    return C_str(H::g_w.name.c_str());
}
const C_str *C_PlayerProfile::GetLastSave()
{
    Call("GetLastSave");
    return &m_lastSave;
}
void C_PlayerProfile::SetLastSave(const C_str &name) { H::Log("SetLastSave %s", name.c_str()); }
bool C_PlayerProfile::SaveGame(C_chunk &chunk) { return SaveTag("player SaveGame", chunk); }
bool C_PlayerProfile::LoadGame(C_chunk &chunk) { return LoadTag("player LoadGame", chunk); }
void ScanProfiles(void (*callback)(const char *, int), int context) { H::Log("ScanProfiles %d %d", callback != nullptr, context); }
bool C_ScriptModule::WriteSaveGameValues(C_chunk &chunk) { return SaveTag("script Write", chunk); }
bool C_ScriptModule::ReadSaveGameValues(C_chunk &chunk) { return LoadTag("script Read", chunk); }

namespace H {

// ---- the original's calls ----
#define O_SAVE_LOAD(name, text)                                                                   \
    bool TC O_##name##Save(void *, C_chunk *chunk) { return SaveTag(text " SaveGame", *chunk); }  \
    bool TC O_##name##Load(void *, C_chunk *chunk) { return LoadTag(text " LoadGame", *chunk); }
O_SAVE_LOAD(Campaign, "campaign")
O_SAVE_LOAD(Squad, "squad")
O_SAVE_LOAD(Hud, "hud")
O_SAVE_LOAD(Player, "player")
bool TC O_ScriptWrite(void *, C_chunk *chunk) { return SaveTag("script Write", *chunk); }
bool TC O_ScriptRead(void *, C_chunk *chunk) { return LoadTag("script Read", *chunk); }
bool TC O_RosterSave(void *, C_chunk *chunk, int withDeath)
{
    Log("with death %d", withDeath & 0xFF);
    return SaveTag("roster SaveGame", *chunk);
}
bool TC O_RosterLoadGame(void *, C_chunk *chunk) { return LoadTag("roster LoadGame", *chunk); }
bool TC O_StockSave(void *s, C_chunk *chunk) { return SaveTag(Stock(s, "stock18 SaveGame", "stock1C SaveGame"), *chunk); }
bool TC O_StockLoad(void *s, C_chunk *chunk) { return LoadTag(Stock(s, "stock18 LoadGame", "stock1C LoadGame"), *chunk); }
void TC O_StockReset(void *s) { Call(Stock(s, "stock18 Reset", "stock1C Reset")); }
void TC O_CampaignDelete(void *) { Call("~Campaign"); }
bool TC O_LoadFiles(void *) { return Answer("campaign LoadFiles"); }
void TC O_CampaignClear(void *) { Call("campaign Clear"); }
int TC O_ObjectiveStatus(void *, int a, int b, int c, int d)
{
    Log("GetObjectiveStatus %d %d %d %d", a, b, c, d);
    return a + b;
}
void *TC O_ConfigNew(void *self)
{
    Call("GameConfig()");
    return self;
}
void TC O_SetLastProfile(void *, uint32_t rep)
{
    Log("SetLastProfile %s", reinterpret_cast<C_str &>(rep).c_str());
    reinterpret_cast<C_str &>(rep).~C_str();
}
void TC O_MoviesReset(void *) { Call("movies Reset"); }
void TC O_RosterDelete(void *) { Call("~HumanStore"); }
void TC O_RosterClear(void *) { Call("roster Clear"); }
bool TC O_RosterLoad(void *, uint32_t rep)
{
    Log("roster file %s", reinterpret_cast<C_str &>(rep).c_str());
    reinterpret_cast<C_str &>(rep).~C_str();
    return Answer("roster Load");
}
void TC O_SoldierDelete(void *) { Call("soldier deleted"); }
void TC O_SquadDelete(void *, int) { Call("~MissionSquad"); }
void TC O_MpReset(void *) { Call("MpSettings()"); }
void TC O_MpDelete(void *, int) { Call("~MpSettings"); }
void *TC O_Nothing(void *self) { return self; }
void TC O_SetMode(void *, int mode) { Log("keys SetMode %d", mode); }
void TC O_DiaryClear(void *self) { Call(self == g_orig->player + 0xB8 ? "diary Clear" : "another diary Clear"); }
void *TC O_GetDiary(uint8_t *self)
{
    Call("GetDiary");
    return self + 0xB8;
}
void TC O_ClearCurrentDiary(void *) { Call("ClearCurrentDiary"); }
bool TC O_SelectProfile(void *, const char *name)
{
    Log("SelectProfile %s", name);
    return Answer("player SelectProfile");
}
void TC O_SetDifficulty(void *, int difficulty) { Log("SetDifficulty %d", difficulty); }
C_str *TC O_GetName(void *, C_str *out)
{
    Call("GetName");
    return new (out) C_str(g_w.name.c_str());
}
void *TC O_GetLastSave(uint8_t *self)
{
    Call("GetLastSave");
    return self + 4;
}
void TC O_SetLastSave(void *, const C_str *name) { Log("SetLastSave %s", name->c_str()); }
void TC O_ScanProfiles(void *, void *callback, int context) { Log("ScanProfiles %d %d", callback != nullptr, context); }

const char *const LANGUAGES[] = {"english", "English", "JAPAN", "Russian", "german", "Czech", ""};
const char *const NAMES[] = {"Tester", "Bob", "a b", ""};

S_World RandomWorld()
{
    S_World w;
    w.answers = P(0.6) ? 0xFFFFFFFFu : U32();
    w.exists = U32();
    w.language = P(0.03) ? std::string(126, 'l') : std::string(LANGUAGES[I(0, 5)]);     // (never empty)
    w.name = Pick(NAMES);
    w.lastSave = Pick({"", "CAM_quick.sav", "x.sav"});
    w.key = P(0.85);
    w.value = P(0.85);
    w.game = P(0.4);
    w.role = P(0.5) ? 7 : I(0, 15);
    return w;
}
std::string Flags(int n)
{
    std::string s;
    for (int k = 0; k < n; ++k)
        s += char(I(0, 9));
    return s;
}
// (Cut off at its end only when nothing follows in the file.)
std::string Parts(bool last)
{
    std::string s;
    for (int n = I(0, 9); n > 0; --n) {
        const int id = P(0.9) ? I(0x3E9, 0x3F3) : Pick({0xFFFF, 0, 1000});
        s += Chunk(id, id == 0x3F1 ? Chunk(P(0.85) ? 0x225C : 0x225D, P(0.8) ? Pod(I(0, 2)) + Pod(I(0, 4)) + Pod(I(0, 9)) + Pod(I(0, 9)) : Flags(I(0, 15)))
                                   : P(0.8) ? Pod(I(0, 99)) : Flags(I(0, 9)));
    }
    if (!last)
        return s;
    if (P(0.1))
        s += Chunk(0x3F1, Flags(I(0, 5)));              // (no whole chunk in it)
    else if (P(0.2))
        s += Flags(I(1, 5));
    return s;
}
std::string SavedGame(bool last) { return Chunk(P(0.85) ? 1000 : 1001, Parts(last)); }

// ---- the snapshot ----
int &PlayMode(int side, int at) { return side ? (&g_port->m_playMode->singleMission)[at] : Ref<int>(g_orig->playMode, 4 + 4 * uint32_t(at)); }
size_t SoldierCount(int side) { return side ? g_port->m_missionSquad->states.size() : Ref<S_OVec<uint8_t *>>(g_orig->squad, 4).Size(); }
void Snap(int side)
{
    const S_OProfile *o = g_orig;
    C_GameProfile *p = g_port;
    std::string s = "profile language " + Quote(side ? p->m_language : o->language) + " unicode " +
                    std::to_string(side ? Ref<uint8_t>(&p->m_unicodeFont, 0) : o->unicodeFont) + " current " +
                    std::to_string(side ? reinterpret_cast<TestCampaign *>(p->m_campaign)->m_current : Ref<int>(o->campaign, 0xE8)) + " session " +
                    std::to_string(side ? p->m_mpSettings->sessionType : Ref<int>(o->mpSettings, 4)) + " hud " +
                    std::to_string(side ? Ref<uint8_t>(p->m_hudOption, 0) : *o->hud) + " soldiers " + std::to_string(SoldierCount(side)) + " mode";
    for (int k = 0; k < 4; ++k)
        s += " " + std::to_string(PlayMode(side, k));
    g_log.push_back(s);
    SnapFiles();
}

// ---- the steps ----
enum {
    OP_LANGUAGE, OP_IS_LANGUAGE, OP_TEXTS, OP_INIT, OP_RESET_GAME, OP_RESET_SESSION, OP_LAST_PLAYER, OP_SELECT, OP_COOP, OP_DIFFICULTY,
    OP_CROSSHAIR, OP_SETTINGS, OP_OBJECTIVE, OP_FIND, OP_DIRECTORY, OP_SAVE_NAME, OP_QUICK_NAME, OP_LAST_SAVE, OP_SAVE, OP_LOAD, OP_VERSION,
    OP_POKE, OP_POKE_MODE, OP_WORLD, OP_COUNT
};
const int WEIGHTS[OP_COUNT] = {4, 4, 2, 3, 3, 3, 3, 3, 3, 6, 4, 3, 1, 5, 2, 6, 8, 3, 8, 16, 1, 8, 8, 6};
int g_opCounts[OP_COUNT];
struct S_Op {
    int kind, a, b, c, d;
    std::string name;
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
    S_Op op{kind, I(0, 99), I(0, 99), I(0, 9), I(0, 9), Pick(NAMES), S_World()};
    if (kind == OP_WORLD)
        op.world = RandomWorld();
    return op;
}
#define B(x) int((x) & 0xFF)
void SetRole(int side)
{
    g_gameRole = decltype(g_gameRole)(g_w.role);
    if (!side)
        *OriginalAt<int *>(0x00982100) = g_w.role;
}
// The string a function of the original returns.
template <class... A> C_str OText(uint32_t at, A... args)
{
    C_str out;
    OThis<C_str *>(at, g_orig, &out, args...);
    return out;
}

void Run(int side, const S_Op &op)
{
    const bool o = side == 0;
    g_opCounts[op.kind] += side;
    S_OProfile *os = g_orig;
    C_GameProfile *ps = g_port;
    const char *name = op.name.c_str();
    switch (op.kind) {
    case OP_LANGUAGE:
        if (op.a < 40)
            (o ? os->language : ps->m_language) = "";
        g_log.push_back("GetLanguage " + Quote(o ? OText(0x006b6ad0) : ps->GetLanguage()));
        break;
    case OP_IS_LANGUAGE: {
        const char *language = LANGUAGES[op.b % 7];
        Log("IsLanguage %s -> %d", language, o ? B(OThis<uint32_t>(0x006b6a70, os, language)) : int(ps->IsLanguage(language)));
        break;
    }
    case OP_TEXTS:
        g_log.push_back("GetTextDirectory " + Quote(o ? OText(0x0048fbc0) : ps->GetTextDirectory()));
        break;
    case OP_INIT:
        Log("Init -> %d", o ? B(OThis<uint32_t>(0x006b68f0, os)) : int(ps->Init()));
        break;
    case OP_RESET_GAME:
        o ? OThis<void>(0x006b6850, os) : ps->ResetGame();
        break;
    case OP_RESET_SESSION:
        o ? OThis<void>(0x006b7310, os) : ps->ResetSession();
        break;
    case OP_LAST_PLAYER:
        (o ? os->config[2] : ps->m_config->m_lastProfile) = name;
        o ? OThis<void>(0x006b6940, os) : ps->SelectLastPlayer();
        break;
    case OP_SELECT:
        Log("SelectPlayer -> %d", o ? B(OThis<uint32_t>(0x006b6990, os, name)) : int(ps->SelectPlayer(name)));
        break;
    case OP_COOP:
        Log("IsCooperativeGame -> %d", o ? B(OThis<uint32_t>(0x006b69d0, os)) : int(ps->IsCooperativeGame()));
        break;
    case OP_DIFFICULTY:
        Log("GetDifficulty -> %d", o ? OThis<int>(0x006b6a20, os) : ps->GetDifficulty());
        break;
    case OP_CROSSHAIR:
        Log("IsCrosshairAllowed -> %d", o ? B(OThis<uint32_t>(0x006b69f0, os)) : int(ps->IsCrosshairAllowed()));
        break;
    case OP_SETTINGS:
        Log("GetDetailSettings own %d", o ? OThis<uint8_t *>(0x006b6a60, os) == os->player + 0x38 : ps->GetDetailSettings() == &ps->m_player->m_options);
        o ? OThis<void>(0x006b6a50, os, op.b) : ps->SetDifficulty(op.b);
        o ? OThis<void>(0x006b7720, os, op.c) : ps->SetControlMode(op.c);
        break;
    case OP_OBJECTIVE:
        Log("status %d", o ? OThis<int>(0x006b6820, os, op.a, op.b, op.c, op.d) : ps->GetObjectiveStatus(op.a, op.b, op.c, op.d));
        break;
    case OP_FIND: {
        int at = -1;
        if (o) {
            const uint8_t *found = OThis<uint8_t *>(0x006b76b0, os, op.c);
            const S_OVec<uint8_t *> &v = Ref<S_OVec<uint8_t *>>(os->squad, 4);
            for (size_t k = 0; k < v.Size(); ++k)
                if (v.first[k] == found)
                    at = int(k);
        } else {
            const S_SquadSoldier *found = ps->FindSoldierState(op.c);
            for (size_t k = 0; k < ps->m_missionSquad->states.size(); ++k)
                if (ps->m_missionSquad->states[k] == found)
                    at = int(k);
        }
        Log("FindSoldierState %d -> %d", op.c, at);
        break;
    }
    case OP_DIRECTORY:
        g_log.push_back("GetProfileDirectory " + Quote(o ? OText(0x006b7420) : ps->GetProfileDirectory()));
        break;
    case OP_SAVE_NAME:
        g_log.push_back("GetSaveFileName " + Quote(o ? OText(0x006b7a00, op.a * 2, op.c) : ps->GetSaveFileName(op.a * 2, op.c)));
        break;
    case OP_QUICK_NAME:
        g_log.push_back("GetQuickSaveFileName " + Quote(o ? OText(0x006b7d20) : ps->GetQuickSaveFileName()));
        break;
    case OP_LAST_SAVE: {
        (o ? Ref<C_str>(os->player, 4) : ps->m_player->m_lastSave) = g_w.lastSave.c_str();
        g_log.push_back("GetLastSavePath " + Quote(o ? OText(0x006b8050) : ps->GetLastSavePath()));
        const C_str save(name);
        o ? OThis<void>(0x006b79f0, os, &save) : ps->SetLastSave(save);
        break;
    }
    case OP_SAVE: {
        C_chunk chunk;
        if (op.a >= 8)
            chunk.Open("saved.sav", true);
        int ok;
        if (op.c < 4)
            ok = o ? B(OThis<uint32_t>(0x006b6d70, os, &chunk)) : int(ps->SaveGame(chunk));
        else if (op.c < 8)
            ok = o ? B(OThis<uint32_t>(0x006b74e0, os, &chunk)) : int(ps->SaveGameChunk(chunk));
        else
            ok = o ? B(OThis<uint32_t>(0x006b49d0, os->playMode, &chunk)) : int(ps->m_playMode->SaveGame(chunk));
        Log("SaveGame -> %d", ok);
        chunk.Close();
        break;
    }
    case OP_LOAD: {
        C_chunk chunk;
        uint16_t id = 0;
        const bool nested = op.b & 1;
        if (op.a >= 5)
            chunk.Open(nested ? "nested.bin" : "game.bin", false);
        if (nested)
            chunk.Descend(id);
        int ok;
        if (op.c < 3) {
            chunk.Descend(id);
            ok = o ? B(OThis<uint32_t>(0x006b7100, os, &chunk)) : int(ps->LoadGame(chunk));
        } else if (op.c < 5)
            ok = o ? B(OThis<uint32_t>(0x006b75d0, os, &chunk)) : int(ps->LoadGameChunk(chunk));
        else if (op.c < 9)
            ok = o ? B(OThis<uint32_t>(0x006b7730, os, &chunk)) : int(ps->LoadSavedGame(chunk));
        else
            ok = o ? B(OThis<uint32_t>(0x006b4ad0, os->playMode, &chunk)) : int(ps->m_playMode->LoadGame(chunk));
        Log("LoadGame %d -> %d depth %d at %d", op.c, ok, chunk.m_depth, chunk.GetPosition());
        chunk.Close();
        break;
    }
    case OP_VERSION: {
        int major = 0, minor = 0;
        o ? OriginalAt<void(__stdcall *)(int *, int *)>(0x006b6d50)(&major, &minor) : GetGameVersion(&major, &minor);
        Log("GetGameVersion %d %d", major, minor);
        break;
    }
    case OP_POKE: {
        // The session, the player's difficulty and crosshair, the HUD option, the squad.
        const int session = op.a % 3, type = op.b < 50 ? 3 : op.b % 5;
        if (o) {
            Ref<int>(os->mpSettings, 4) = session;
            Ref<int>(os->mpSettings, 0x224) = type;
            Ref<int>(os->mpSettings, 0x26C) = op.c + 10;
            Ref<int>(os->mpSettings, 0x274) = op.d % 3;
            Ref<int>(os->player, 0x34) = op.d;
            os->player[0x73] = op.c & 1;
            *os->hud = op.a & 1;
            S_OVec<uint8_t *> &v = Ref<S_OVec<uint8_t *>>(os->squad, 4);
            v.first = static_cast<uint8_t **>(std::calloc(8, 4));
            v.last = v.first + op.b % 6;
            v.end = v.first + 8;
            for (int k = 0; k < op.b % 6; ++k) {
                v.first[k] = static_cast<uint8_t *>(std::calloc(1, 0xAC));
                Ref<int>(v.first[k], 0x3C) = (op.a + k * op.c) % 7;
            }
        } else {
            ps->m_mpSettings->sessionType = session;
            ps->m_mpSettings->gameType = type;
            ps->m_mpSettings->coopDifficulty = op.c + 10;
            ps->m_mpSettings->allowCrosshair = op.d % 3;
            ps->m_player->m_difficulty = op.d;
            ps->m_player->m_options.crosshair = op.c & 1;
            ps->m_hudOption->shown = op.a & 1;
            ps->m_missionSquad->states.clear();
            for (int k = 0; k < op.b % 6; ++k) {
                S_SquadSoldier *soldier = static_cast<S_SquadSoldier *>(std::calloc(1, sizeof(S_SquadSoldier)));
                soldier->profileIndex = (op.a + k * op.c) % 7;
                ps->m_missionSquad->states.push_back(soldier);
            }
        }
        break;
    }
    case OP_POKE_MODE:
        PlayMode(side, 0) = op.a < 50 ? 0 : op.a < 90 ? 1 : 2;
        PlayMode(side, 1) = op.b % 5;
        PlayMode(side, 2) = op.c;
        PlayMode(side, 3) = op.d;
        break;
    case OP_WORLD:
        g_w = op.world;
        SetRole(side);
        break;
    default:
        break;
    }
}

void TestRound()
{
    const bool more = P(0.4), destructor = P(0.5);
    const std::string game = SavedGame(!more);
    const std::map<std::string, std::string> files = {{"game.bin", P(0.05) ? Flags(I(0, 5)) : game + (more ? SavedGame(true) : "")},
                                                      {"nested.bin", Chunk(7, game + (more ? Parts(true) : ""))}};
    const S_World world = RandomWorld();
    std::vector<S_Op> ops;
    for (int n = I(3, 25); n > 0; --n)
        ops.push_back(RandomOp());
    std::vector<std::string> logs[2];
    for (int side = 0; side < 2; ++side) {
        StartSide(side, files);
        g_w = world;
        SetRole(side);
        if (side) {
            g_port = new C_GameProfile();
            // (The test's constructors set neither.)
            g_port->m_mpSettings->sessionType = g_port->m_mpSettings->gameType = 0;
            g_port->m_mpSettings->coopDifficulty = g_port->m_mpSettings->allowCrosshair = 0;
            g_port->m_player->m_difficulty = 0;
            g_port->m_player->m_options.crosshair = true;
        } else {
            g_orig = static_cast<S_OProfile *>(std::calloc(1, sizeof(S_OProfile)));
            OThis<void *>(0x006b4d80, g_orig);
            g_orig->player[0x73] = 1;
        }
        std::set<const void *> made;
        if (side)
            made = {g_port->m_campaign, g_port->m_config, g_port->m_hudOption, g_port->m_humanStore, g_port->m_missionSquad, g_port->m_itemStock18,
                    g_port->m_itemStock1C, g_port->m_player, g_port->m_mpSettings, g_port->m_playMode};
        else
            for (uint32_t at = 4; at <= 0x28; at += 4)
                made.insert(Ref<void *>(g_orig, at));
        made.erase(nullptr);
        Log("made %d", int(made.size()));
        Snap(side);
        for (const S_Op &op : ops) {
            Log("-- %d", op.kind);
            Run(side, op);
            Snap(side);
        }
        // (By the destructor, or before it.)
        Log("-- freed");
        if (destructor) {
            if (side) {
                delete g_port;
            } else {
                OThis<void>(0x006b62d0, g_orig);
                std::free(g_orig);
            }
        } else if (side) {
            g_port->FreeObjects();
            Log("left %d", g_port->m_campaign || g_port->m_config || g_port->m_hudOption || g_port->m_humanStore || g_port->m_missionSquad ||
                               g_port->m_itemStock18 || g_port->m_itemStock1C || g_port->m_player || g_port->m_mpSettings || g_port->m_playMode);
            delete g_port;
        } else {
            OThis<void>(0x006b6330, g_orig);
            int left = 0;
            for (uint32_t at = 4; at <= 0x28; at += 4)
                left |= Ref<int>(g_orig, at);
            Log("left %d", left != 0);
            OThis<void>(0x006b62d0, g_orig);
            std::free(g_orig);
        }
        logs[side].swap(g_log);
    }
    CompareLogs(logs[0], logs[1]);
    ShowLogs(logs[0], logs[1]);
}

void SetUp()
{
    SetUpProfileKit();
#define R(at, f) {at, reinterpret_cast<const void *>(f)}
    const S_Redirect redirects[] = {
        R(0x006bff30, O_CampaignLoad), R(0x006c02f0, O_CampaignSave), R(0x006bb860, O_LoadFiles), R(0x006b8c60, O_CampaignClear),
        R(0x006b8ed0, O_ObjectiveStatus), R(0x006b6420, O_CampaignDelete), R(0x006b5940, O_Nothing), R(0x006b5160, O_Nothing),
        R(0x006b65f0, O_RosterDelete), R(0x0069fc00, O_RosterClear), R(0x006a1bb0, O_RosterLoad), R(0x006a1a50, O_RosterSave),
        R(0x006a1e10, O_RosterLoadGame), R(0x006a5fa0, O_StockReset), R(0x006a5a80, O_StockSave), R(0x006a5b60, O_StockLoad),
        R(0x006a5f50, O_Nothing), R(0x006a22f0, O_SquadSave), R(0x006a2420, O_SquadLoad), R(0x006b6180, O_SquadDelete),
        R(0x005aa0f0, O_SoldierDelete), R(0x006b6640, O_Nothing), R(0x006ae7c0, O_GetDiary), R(0x006a7a90, O_DiaryClear),
        R(0x006b4950, O_ClearCurrentDiary), R(0x006af480, O_SelectProfile), R(0x006b1730, O_SetDifficulty), R(0x006ae7e0, O_GetName),
        R(0x006b3ec0, O_GetLastSave), R(0x006b3fb0, O_SetLastSave), R(0x006b4570, O_PlayerSave), R(0x006b4720, O_PlayerLoad),
        R(0x006af200, O_ScanProfiles), R(0x006a6370, O_ConfigNew), R(0x006a6840, O_SetLastProfile), R(0x006a8940, O_SetMode),
        R(0x006a6de0, O_MoviesReset), R(0x007252b0, O_Nothing), R(0x006ad600, O_MpReset), R(0x006b50a0, O_MpDelete),
        R(0x00427010, O_ScriptWrite), R(0x00427050, O_ScriptRead), R(0x006a68c0, O_HudSave), R(0x006a69c0, O_HudLoad),
        R(0x006987d0, F_GetGame), R(0x006edc30, F_FileExists),
    };
#undef R
    for (const S_Redirect &r : redirects)
        RedirectOriginal(r.at, r.to);
    // (The registry's imports.)
    *OriginalAt<void **>(0x0080f018) = reinterpret_cast<void *>(TestRegOpenKeyExA);
    *OriginalAt<void **>(0x0080f004) = reinterpret_cast<void *>(TestRegQueryValueExA);
    *OriginalAt<void **>(0x0080f000) = reinterpret_cast<void *>(TestRegCloseKey);
    g_log.clear();
    g_on = true;
}

}  // namespace H

int main()
{
    using namespace H;
    int exitCode = 0;
    if (!StartKit("gprofile_diff", exitCode))
        return exitCode;
    SetUp();
    const int rounds = Rounds();
    g_case = "Profile";
    for (g_round = 0; g_round < rounds; ++g_round)
        TestRound();
    std::printf("gprofile_diff: steps");
    for (int n : g_opCounts)
        std::printf(" %d", n);
    std::printf("\ngprofile_diff: %d checks, %d failures\n", checks, failures);
    g_on = false;
    return failures != 0;
}
