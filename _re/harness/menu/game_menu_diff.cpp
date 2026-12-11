// The in-game menu (game/game_menu.cpp, 0x0067eb40 .. 0x00687f50) against the original executable's. The menu base, the
// screens, the frames, the item types and the menu's soldier are loggers (menu_fake.inc, equip_kit.inc), so are the options
// handler, the info screen, the game, the app, the network game and the sound; the mission, the squad, the presets and the
// stocks are each side's own blocks. The equipment panel, the store's list (all but its description) and the squad's
// functions are real on both sides (equipment_panel.cpp, store_list.cpp, profile_squad.cpp linked).
//
// A round: a role, a mission, a squad, presets, item types; the menu made and started, its screens built, then every
// function in any order (the player screen shown first, mostly); after each the menu's fields, the panel, the squad, the
// stocks, the user presets and the messages posted.
//
// Not given (the original goes on with null or without end): the info screen not made, frames or a mission missing where
// they are not looked for, a soldier picked that is not there, presets of unknown types, a "%" left in a preset's name, an
// item taken from where it is not with the menu's soldier there, the item functions without a soldier or a team's stock.
// A type the map has not (-1 in the stocks) is not taken: the test's stock answers 0 (the original's -1, then no end).
// Not run: the destructor. The squad soldier deleted while the panel shows it is taken from the panel first (the game closes
// the menu). The copy protection is answered as a good copy's.
// build_game_menu_diff.bat; HD2_PROFILE_ROUNDS (1,500; HD2_PROFILE_QUICK: 300), HD2_PROFILE_SEED.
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
#include <string>
#include <vector>

#include "test_description.h"

#include "game/campaign.h"
#include "game/controls.h"
#include "game/game.h"
#include "game/game_app.h"
#include "game/game_menu.h"
#include "game/human.h"
#include "game/interface.h"
#include "game/items.h"
#include "game/pending.h"
#include "game/profile.h"
#include "game/sound_module.h"
#include "game/team.h"
#include "net/net_game.h"

#include "original_exe.h"

#define INTERFACE_FRAMES 300
#define MENU_FIRST_NAMED 150
#include "../interface/interface_kit.inc"
#include "../profile/profile_kit.inc"
#include "text_box_fake.inc"
#include "menu_kit.inc"
#include "menu_fake.inc"
#include "equip_kit.inc"
#include "loadout_fake.inc"

S_MissionSquad *&g_missionSquad = g_gameProfile.m_missionSquad;
S_MultiplayerSettings *&g_mpSettings = g_gameProfile.m_mpSettings;

namespace H {

constexpr uint32_t THE_PANEL = 0x4DC, THE_STORE = 0x580;

// ---- a round's world, drawn once ----
struct S_Player {
    bool there, human;
    int rank, health, uniform;                          // (the uniform's type index; -1: none)
};
struct S_World {
    uint32_t role;
    bool coop, slots, failed, canSave, hasSave, tutorial;
    int gameType, session, store, difficulty, respawnLeft, roundLeft, axis, allies, rank, pickedA, pickedX;
    std::vector<int> objectives;
    std::vector<S_CampaignItem> items;
    std::string presetNames, playerName;
    std::vector<S_LoadoutPreset> presets, userPresets;
    std::vector<S_Player> players;
    int stats[12];
} g_w;
void RollWorld()
{
    S_World &w = g_w;
    w = S_World();
    w.role = P(0.25) ? 7u : uint32_t(I(0, 6));
    w.coop = P(0.3);
    w.slots = P(0.5);
    w.failed = P(0.3);
    w.canSave = P(0.5);
    w.hasSave = P(0.6);
    w.tutorial = P(0.3);
    w.gameType = I(0, 3);
    w.session = I(0, 3);
    w.store = P(0.1) ? 0 : P(0.2) ? Pick({1, 29, 30, 31, 59, 60, 61, 64}) : I(1, 40);
    w.difficulty = I(1, 4);
    w.respawnLeft = P(0.2) ? -I(0, 90000) : I(0, 900000);
    w.roundLeft = P(0.2) ? I(0, 10000000) : I(0, 900000);
    w.axis = I(0, 30);
    w.allies = I(0, 30);
    w.rank = I(0, 7);
    w.pickedA = I(0, 29);
    w.pickedX = I(30, 59);
    for (int k = I(0, 4); k-- > 0;)
        w.objectives.push_back(Pick({0, 1, 1, 2, 4, 4}));
    for (int k = I(0, 25); k-- > 0;) {
        S_CampaignItem item = {};
        item.itemId = P(0.9) ? TypeId(I(0, TYPES - 1)) : Pick({-1, 100, 500, 499});
        item.count = P(0.4) ? -1 : I(0, 20);
        item.ammo = P(0.4) ? -1 : I(0, 20);
        w.items.push_back(item);
    }
    w.presetNames = Pick({"Allied gunner, Medic, Scout", "Allied gunner, Axis sniper, Medic, Scout, 100%%", "Axis sniper", ""});
    w.playerName = Pick({"Player", "", "a name longer than the thirty characters kept"});
    for (int k = I(0, 14); k-- > 0;)
        w.presets.push_back(RollPreset(false));
    for (int k = I(0, 16); k-- > 0;)
        w.userPresets.push_back(RollPreset(true));
    for (int k = I(0, 6); k-- > 0;)
        w.players.push_back(S_Player{P(0.8), P(0.8), I(-2, 9), I(-1, 3), P(0.8) ? I(0, TYPES - 1) : -1});
    for (int &s : w.stats)
        s = P(0.3) ? I(-5, 900) : I(0, 100);
}

// ---- each side's blocks ----
alignas(16) uint8_t g_scenes[2][0x400];                 // the menu's, the game's
alignas(16) uint8_t g_app[0x100], g_module[0x40], g_campaignBlock[0x200], g_team[0x40], g_cursorBlock[0x100], g_settings[2][0x400], g_playerBlock[2][0x1000];
void *g_moduleVt[64], *g_gameVt[2][64], *g_descVt[64], *g_theGame[2], *g_theMission[2];
uint8_t *g_playerStates[2];
S_OVec<uint8_t> g_oPlayers;
bool g_missionGone;
void StartWorld()
{
    const S_World &w = g_w;
    const int s = g_side;
    (s ? g_gameRole : *OriginalAt<uint32_t *>(0x00982100)) = w.role;
    std::vector<void *> objectives;
    for (int status : w.objectives) {
        void *o = std::calloc(1, 0x40);
        Ref<int>(o, 0x10) = status;
        objectives.push_back(o);
    }
    auto *m = static_cast<uint8_t *>(g_theMission[s] = std::calloc(1, sizeof(C_MpMissionDef) + 0x100));
    Ref<bool>(m, s ? offsetof(C_MpMissionDef, m_unknown2C) : 0x2C) = w.tutorial;
    SetList(m + (s ? offsetof(C_MpMissionDef, m_objectives) : 0x30), objectives);
    SetList(m + (s ? offsetof(C_MpMissionDef, m_items) : 0x70), w.items);
    new (m + (s ? offsetof(C_MpMissionDef, m_presets) : 0x68)) C_str(w.presetNames.c_str());
    auto *g = static_cast<uint8_t *>(g_theGame[s] = std::calloc(1, sizeof(C_game) + 0x100));
    Ref<void *>(g, 0) = g_gameVt[s];
    Ref<void *>(g, s ? offsetof(C_game, m_mission) : 0xA8) = m;
    Ref<bool>(g, s ? offsetof(C_game, m_missionFailed) : 0x6F) = w.failed;
    Ref<bool>(g, s ? offsetof(C_game, m_hasQuickSave) : 0x0C) = w.hasSave;
    Ref<void *>(g, s ? offsetof(C_game, m_scene) : 0x18) = g_scenes[1];
    Ref<int>(g_settings[s], s ? offsetof(S_MultiplayerSettings, sessionType) : 4) = w.session;
    Ref<int>(g_settings[s], s ? offsetof(S_MultiplayerSettings, gameType) : 0x224) = w.gameType;
    new (&Ref<C_str>(g_playerBlock[s], s ? offsetof(C_PlayerProfile, m_name) : 0)) C_str(w.playerName.c_str());
    // The network game's players, their humans and uniforms.
    const size_t stride = s ? sizeof(S_NetPlayerState) : 0xC4;
    uint8_t *states = g_playerStates[s] = static_cast<uint8_t *>(std::calloc(w.players.size() + 1, stride));
    for (size_t k = 0; k < w.players.size(); ++k) {
        const S_Player &q = w.players[k];
        uint8_t *const state = states + k * stride;
        std::strcpy(reinterpret_cast<char *>(state) + (s ? offsetof(S_NetPlayerState, name) : 8), q.there ? "Net player" : "");
        Ref<int>(state, (s ? offsetof(S_NetPlayerState, stats) : 0x40) + 5 * 4) = q.rank;
        if (!q.human)
            continue;
        auto *human = static_cast<uint8_t *>(std::calloc(1, sizeof(C_Human) + 0x100));
        Ref<void *>(state, s ? offsetof(S_NetPlayerState, human) : 0x3C) = human;
        Ref<int>(human, s ? offsetof(C_Human, m_stats) + 4 * STAT_HEALTH : 0xEC) = q.health;
        void *item = q.uniform < 0 ? nullptr : std::calloc(1, sizeof(C_Item) + 0x40);
        if (item)
            Ref<void *>(item, s ? offsetof(C_Item, m_def) : 4) = s ? static_cast<void *>(&g_portDefs[q.uniform]) : static_cast<void *>(&g_oDefs[q.uniform]);
        if (s) {
            Ref<void *>(human, sizeof(C_Human)) = item;
        } else {
            static void *vt[32];
            vt[0x40 / 4] = const_cast<void *>(Fn(+[](void *) -> void * { return nullptr; }));
            auto **holder = static_cast<void **>(std::calloc(1, 0x20)), **container = static_cast<void **>(std::calloc(1, 0x20));
            container[0] = vt;
            container[1] = item;
            holder[4] = container;
            Ref<void *>(human, 0x74) = holder;
            struct S {
                static void *TC Item(void **c) { return c[1]; }
            };
            vt[0x40 / 4] = const_cast<void *>(Fn(S::Item));
        }
    }
    uint8_t *const last = states + w.players.size() * stride;
    if (s) {
        uint8_t *const ends[] = {states, last, last};
        std::memcpy(static_cast<void *>(&g_netGame.m_players), ends, sizeof ends);
    } else {
        g_oPlayers = S_OVec<uint8_t>{0, states, last, last};
    }
    // The profiles' count (the store's vector).
    SetList(g_stocks[0], std::vector<void *>(size_t(w.store), g_men[s][0]));
    for (int user = 0; user < 2; ++user) {
        g_presets[s][user].clear();
        for (const S_LoadoutPreset &p : user ? w.userPresets : w.presets)
            g_presets[s][user].push_back(new S_LoadoutPreset(p));
    }
    g_pickedSoldierA = *OriginalAt<int *>(0x008ae634) = w.pickedA;
    g_pickedSoldierX = *OriginalAt<int *>(0x008410ac) = w.pickedX;
    g_gameMenuTime = *OriginalAt<int *>(0x008ae62c) = 0;
    g_gameMenuMessages = *OriginalAt<int *>(0x008ae628) = 0;
    g_soldierStatsShown = *OriginalAt<bool *>(0x008ae638) = false;
    Ref<int>(g_app, s ? offsetof(C_GameApp, m_pendingCommand) : 4) = 0;
    std::memset(g_driverState, 0, sizeof g_driverState);
    g_driverState[5] = 0x55;
    g_driverState[6] = 0x66;
    g_missionGone = false;
}

// ---- what the menu calls ----
int TC O_Number(void *, int) { return 1; }
bool TC O_Coop(void *) { return g_w.coop; }
int TC O_Difficulty(void *) { return g_w.difficulty; }
void TC O_ApplyVolume(void *) { Log("ApplyVolume"); }
void *__cdecl O_App() { return g_app; }
void TC O_PostCommand(void *, int command, int a, int b, int flush) { Log("PostCommand %d %d %d %d", command, a, b, flush & 0xFF); }
void *__cdecl O_Module() { return g_module; }
float TC O_MasterVolume(void *, float volume)
{
    Log("SetMasterVolume %s", FloatText(volume).c_str());
    return volume;
}
void __stdcall V_UpdateBound(void *f)
{
    Log("%s UpdateWBoundProc", Name(f).c_str());
    Ref<uint32_t>(f, 0x1D0) |= 0x40000;
}
void *__cdecl O_Game() { return g_theGame[g_side]; }
bool TC O_CanSave(void *) { return g_w.canSave; }
int TC O_RoundLeft(void *) { return g_w.roundLeft; }
int TC O_RespawnLeft(void *) { return g_w.respawnLeft; }
void *TC O_PlayerTeam(void *) { return g_team; }
bool TC O_Slots(void *) { return g_w.slots; }
void *TC O_Lock(void *)
{
    Log("LockPlayers");
    return &g_oPlayers;
}
void TC O_Unlock(void *) { Log("UnlockPlayers"); }
void TC O_CountTeams(void *, int *axis, int *allies, int pending, int inGame)
{
    Log("CountTeams %d %d", pending & 0xFF, inGame & 0xFF);
    *axis = g_w.axis;
    *allies = g_w.allies;
}
int *TC O_LocalStats(void *)
{
    static int stats[9];
    stats[5] = g_w.rank;
    return stats;
}
bool TC O_SendChat(void *, const char *text, int team)
{
    Log("SendChat '%s' %d", text, team & 0xFF);
    return true;
}
bool TC OH_Message(void *, S_ControlMessage *m)
{
    const bool handled = (m->id & CONTROL_MSG_MASK) == 0x2000071;
    Log("options HandleMessage %x %d", m->id, handled);
    return handled;
}
bool TC OH_Build(void *, void *, void *model)
{
    Log("options BuildScreen %s", Name(model).c_str());
    return true;
}
void __fastcall OH_Dtor(void *) { Log("options deleted"); }
void InfoInit(void *info, const void *scene)
{
    Log("info Init %s", Name(scene).c_str());
    Ref<void *>(info, g_side ? offsetof(C_InfoScreen, m_frame) : 0x14) = FrameAt(INFO_FRAME);
    FrameAt(INFO_FRAME)->m_frameFlags &= ~1u;
}
bool TC OI_Init(void *info, void *scene)
{
    InfoInit(info, scene);
    return true;
}
void TC OI_Done(void *) { Log("info Done"); }
void TC OI_Render(void *) { Log("info Render"); }
void TC OI_Show(void *, int on)
{
    Log("info Show %d", on & 0xFF);
    FrameAt(INFO_FRAME)->m_frameFlags = (FrameAt(INFO_FRAME)->m_frameFlags & ~1u) | uint32_t(on & 1);
}
void DescriptionBuilt(const void *s, const void *desc)
{
    g_fakes[g_side].push_back(s);
    Log("c%d description Build %d", FakeIndex(s), desc != nullptr);
}
void *TC ODS_Ctor(void *s, void *scene, void *frame)
{
    std::memset(s, 0, 0x8C);
    Ref<void *>(s, 0) = g_descVt;
    Ref<void *>(s, 0x74) = frame;
    Ref<void *>(s, 0x68) = scene;
    return s;
}
bool TC ODS_Build(void *s, const void *desc)
{
    DescriptionBuilt(s, desc);
    return true;
}
bool TC ODS_HasPopup(void *s) { return Ref<bool>(s, 0x88); }
void __stdcall SC_Render(void *s, int flags) { Log("%s Render %d", Name(s).c_str(), flags); }
void *__stdcall SC_Callback(void *s, void *callback, uint32_t flags)
{
    Log("%s SetRenderCallback %s %x", Name(s).c_str(), callback ? "kept" : "none", flags);
    return g_app;
}
void __stdcall G_Clear(void *, uint32_t colour, float depth, uint32_t what) { Log("Clear %x %s %u", colour, FloatText(depth).c_str(), what); }
bool TC GM_Input(void *, float *held, float *pressed)
{
    Log("game HandleInput %d %d", held != nullptr, pressed != nullptr);
    return true;
}
void TC GM_Tick(void *, int time) { Log("game Tick %d", time); }
void TC GM_Update(void *, int time) { Log("game Update %d", time); }
int g_gameTypeId;
int TC GM_Type(void *) { return g_gameTypeId; }

// ---- the messages answered ----
int g_index;
uint32_t g_line;
std::string g_editText;
void Answered(S_ControlMessage *m, int)
{
    const uint32_t code = m->id & CONTROL_MSG_MASK;
    if (code == CONTROL_MSG_GET_INDEX)
        m->value = uint32_t(g_index);
    if (code == CONTROL_MSG_GET_TEXT) {
        m->value = g_line;
        m->text = C_str(g_editText.c_str());
    }
}

// ---- what is compared ----
C_GameMenu *G() { return static_cast<C_GameMenu *>(g_menu); }
#define GF(OFF, MEMBER) (g_side ? G()->MEMBER : Ref<decltype(G()->MEMBER)>(g_menu, OFF))
uint8_t *Panel() { return g_side ? reinterpret_cast<uint8_t *>(&G()->m_panel) : static_cast<uint8_t *>(g_menu) + THE_PANEL; }
void *Man() { return Ref<void *>(Panel(), 0x68); }
void *Soldier() { return Ref<void *>(Panel(), 4); }
void *Stock() { return GF(THE_STORE + 0x24, m_storeList.m_stock); }
std::string PartName(const void *p)
{
    if (p && p == g_menu)
        return "menu";
    if (p && p == Panel())
        return "panel";
    if (p == g_scenes[0] || p == g_scenes[1])
        return p == g_scenes[0] ? "menuscene" : "gamescene";
    if (p && g_side ? p == &G()->m_storeList : p == static_cast<uint8_t *>(g_menu) + THE_STORE)
        return "store";
    for (int k = 0; k < TYPES; ++k)
        if (p == &g_images[k])
            return "image" + std::to_string(k);
    return "";
}
void Snap()
{
    SnapMenu();
    Log("drag %d visual %s item %d %d weapons %x", GF(0x1C0, m_dragType), Name(GF(0x1B4, m_dragVisual)).c_str(), GF(0x1B8, m_dragItem).typeId,
        GF(0x1B8, m_dragItem).present, GF(0x1B0, m_weaponsInfo));
    Log("posted %d respawn %d team %d 1d8 %d types %x button %d map %d user %d 4d8 %d %d slots %d game %d options %d info %d popup %d",
        GF(0x1D0, m_teamChangePosted), GF(0x1D1, m_respawnOnApply), GF(0x1D4, m_team), GF(0x1D8, m_unknown1D8), GF(0x1DC, m_soldierTypes),
        GF(0x1E0, m_loadButtonOn), GF(0x4C0, m_mapPresets), GF(0x4C4, m_userPreset), GF(0x4D8, m_unknown4D8), GF(0x4D9, m_unknown4D9),
        GF(0x4DA, m_hasPlayerSlotMember), GF(0x5B8, m_game) != nullptr, GF(0x1EC, m_options) != nullptr, GF(0x4BC, m_infoScreen) != nullptr,
        GF(0xFC, m_popup) != nullptr);
    Log("globals %d %d %d %d %d app %d mode %d", g_side ? g_gameMenuTime : *OriginalAt<int *>(0x008ae62c),
        g_side ? g_gameMenuMessages : *OriginalAt<int *>(0x008ae628), g_side ? g_pickedSoldierA : *OriginalAt<int *>(0x008ae634),
        g_side ? g_pickedSoldierX : *OriginalAt<int *>(0x008410ac), g_side ? g_soldierStatsShown : *OriginalAt<bool *>(0x008ae638),
        Ref<int>(g_app, g_side ? offsetof(C_GameApp, m_pendingCommand) : 4), Ref<int>(g_theGame[g_side], g_side ? offsetof(C_game, m_mode) : 0x1C));
    std::string line = "panel soldier " + std::to_string(Soldier() != nullptr);
    for (uint32_t at = 8; at < 0xA4; at += 4) {
        const uint32_t w = Ref<uint32_t>(Panel(), at);
        line += " " + (at == 0x68 ? std::to_string(SquadIndex(reinterpret_cast<const void *>(w)))
                                : at != 8 && w == reinterpret_cast<uintptr_t>(g_menu) ? HexWord(w)   // (a control id that is also the menu's address)
                                                                                      : Word(w));
    }
    g_log.push_back(line);
    SnapSquad();
    for (int k = 0; k < SquadSize(); ++k)
        Log("squad team %d", g_side ? g_pSquad->states[size_t(k)]->team : g_oSquad.states.first[k]->team);
    SnapStock("allies", GF(0x1E4, m_stock1E4));
    SnapStock("axis", GF(0x1E8, m_stock1E8));
    SnapStock("store", Stock());
    for (const S_LoadoutPreset *p : g_presets[g_side][1])
        g_log.push_back("preset " + Hex(Raw(p, PRESET_BYTES)));
}
// The panel's squad soldier gone with the squad's.
void ForgetMan(int before)
{
    if (SquadSize() != before) {
        Ref<void *>(Panel(), 0x68) = nullptr;
        Ref<int>(Panel(), 0x64) = -1;
    }
}

// The types saved by the step of many items that there are not: others, before a preset is picked.
void KnowPresets()
{
    const auto know = [](S_PresetItem *items, int count) {
        for (int k = 0; k < count; ++k)
            if (TypeIndex(items[k].typeId) < 0)
                items[k].typeId = TypeId(items[k].typeId % TYPES);
    };
    for (auto &user : g_presets[g_side])
        for (S_LoadoutPreset *p : user) {
            know(p->belt, p->beltCount);
            know(p->backpackItems, p->backpackCount);
        }
}

struct S_Step {
    int op, a, b, type, line;
    uint32_t control, target, message, notify, answers;
    bool flag, gone;
    S_vector move;
    std::string text;
};
uint32_t RollItemControl()
{
    if (P(0.4))
        return 0xC300000u | uint32_t(I(0, 3)) << 12 | uint32_t(I(0, 5)) << 4;
    if (P(0.1))
        return 0xC100000;
    return 0xC200000u | uint32_t(I(1, 11)) << 12 | uint32_t(P(0.4) ? 0 : I(0, 5)) << 4;
}
void Test(std::vector<std::string> *logs)
{
    const bool whole = P(0.75);
    RollMenu(whole ? 0 : 20, whole ? 0 : Pick({5, 15, 40}), P(0.2) ? 40 : 0);
    for (int k = 0; k < FRAMES; ++k)
        Ref<void *>(FrameAt(k), 0x1E0) = g_mesh;
    g_arenaStart = g_arena;
    RollEquipment();
    if (P(0.5))                                         // (a uniform among the types)
        g_e.types[I(0, TYPES - 1)].behaviour = 15;
    RollWorld();
    const bool items = whole && P(0.8);
    if (items && g_w.role == 7)
        g_w.role = 3;
    if (items && g_w.store == 0)
        g_w.store = 5;
    std::vector<int> teams;
    for (size_t k = 0; k < g_e.squad.size(); ++k)
        teams.push_back(P(0.3) ? -1 : I(0, 2));
    const void *const startArg = P(0.2) ? reinterpret_cast<void *>(intptr_t(-2)) : nullptr;
    const bool hasGame = P(0.9), stockUp = P(0.8);
    const int gameTypeId = P(0.9) ? int(GAME_STATE_TYPE_GAME) : 2;
    std::vector<S_Step> steps;
    for (int k = I(3, 16); k-- > 0;) {
        S_Step s;
        s.op = P(0.5) ? I(0, 12) : I(0, 30);
        s.a = I(0, 9);
        s.b = I(0, 60);
        s.type = P(0.95) ? TypeId(I(0, TYPES - 1)) : Pick({-1, 100, 499, 500});
        s.line = P(0.1) ? Pick({0, 60}) : I(1, 14);
        s.control = RollItemControl();
        s.target = P(0.15) ? ~0u : P(0.1) ? 0 : RollItemControl();
        const uint32_t ids[] = {MENU_MSG_ESCAPE, MENU_MSG_ESCAPE, MENU_MSG_ESCAPE, 0x200006A, 0x200006A, 0x2000077, 0x2000078, 0x20000B4, 0x20000B5,
                                0x20000B6,       0x20000B7,       0x20000B8,       0x20000C5, 0x20000C6, 0x2000071, 0x2000079};
        s.message = Pick(ids) | (P(0.3) ? 0x4001000u : 0u);
        s.notify = P(0.75) ? uint32_t(CONTROL_NOTIFY_ENTER) : P(0.7) ? uint32_t(CONTROL_NOTIFY_LEAVE) : 0x4001000u;
        s.answers = U32();
        s.flag = P(0.5);
        s.gone = P(0.1);
        s.move = S_vector(F(-1, 1), F(-1, 1), F(-1, 1));
        s.text = Pick({"", "a preset", "a name longer than twenty-nine characters", "/t hello", "/a  hello", "/thello", "hello /t", " \t x", "/t", "\x8a x", "/a/t x"});
        steps.push_back(s);
    }
    for (int side = 0; side < 2; ++side) {
        g_loads = g_setups = 0;
        g_side = side;
        (side ? g_gameRole : *OriginalAt<uint32_t *>(0x00982100)) = g_w.role;
        C_GameMenu *p = StartMenu<C_GameMenu>(side, 0x5C0, 0);
        void *const o = g_menu;
        g_counts.clear();
        g_stockOrder.clear();
        if (!side)
            OThis<void *>(0x0067eb40, o);
        g_log.clear();
        Log("made: presets loaded %d, missions' items set up %d", g_loads, g_setups);
        StartEquipment();
        StartWorld();
        for (size_t k = 0; k < teams.size(); ++k)
            (side ? g_pSquad->states[k]->team : g_oSquad.states.first[k]->team) = teams[k];
        Ref<void *>(g_menu, side ? offsetof(C_MenuState, m_scene) : 0x30) = g_scenes[0];
        Ref<const void *>(g_menu, side ? offsetof(C_MenuState, m_startArg) : 0xF0) = startArg;
        Ref<void *>(g_menu, side ? offsetof(C_MenuState, m_cursor) : 0xF4) = g_cursorBlock;
        g_gameTypeId = gameTypeId;
        if (hasGame)
            side ? p->SetGame(static_cast<C_GameState *>(g_theGame[1])) : void(Ref<void *>(o, 0x5B8) = g_theGame[0]);
        Snap();
        Log("OnStart %d", side ? p->OnStart(nullptr) : OThis<bool>(0x0067f650, o, nullptr));
        Log("BuildScreens %d", side ? p->BuildScreens() : OThis<bool>(0x0067fe00, o));
        if (stockUp)                                    // (more of everything than the maps give)
            for (void *stock : {static_cast<void *>(GF(0x1E4, m_stock1E4)), static_cast<void *>(GF(0x1E8, m_stock1E8))})
                for (int k = 0; stock && k < TYPES; ++k)
                    if ((g_missingSeed >> k & 1) != (stock == GF(0x1E8, m_stock1E8)))
                        ST_Set(stock, TypeId(k), 1 + k % 6 * 3);
        const auto shown = [&] {
            Log("OnPlayerScreenShown %d", side ? C_GameMenu::OnPlayerScreenShown(p, nullptr, nullptr, 0, 0) : OThis<bool>(0x00684fd0, o, nullptr, nullptr, 0, 0));
        };
        // (What the items' functions need: the highlights, a team's stock.)
        bool allowed = Ref<void *>(Panel(), 0x24) != nullptr;
        for (uint32_t k = 0; k < 8; ++k)
            allowed = allowed && Ref<void *>(Panel(), 0x24 + k * 4);
        const bool stocks = GF(0x1E4, m_stock1E4) != nullptr && GF(THE_STORE + 0x20, m_storeList.m_menu) != nullptr;
        if (items && stocks)
            shown();
        Snap();
        if (items && stocks && allowed && Man() && GF(0x1D4, m_team) < 0)
            side ? p->SetTeam(steps[0].b & 1) : OThis<void>(0x00685550, o, steps[0].b & 1);
        Snap();
        for (const S_Step &s : steps) {
            Log("step %d", s.op);
            if (!GF(0x1EC, m_options))
                break;                                  // (stopped)
            KnowPresets();
            g_index = s.type;
            g_target = s.target;
            g_line = uint32_t(s.line);
            g_editText = s.text;
            g_move = s.move;
            g_noVisual = s.answers % 8 == 0;
            Ref<uint32_t>(FrameAt(PICK_FRAME), 0xEC) = s.target;
            const int before = SquadSize();
            const bool ready = stocks && allowed && Man() && Stock();
            void *const c = NewControl(s.control);
            auto *const pc = static_cast<C_Control *>(c);
            Ref<int>(c, side ? offsetof(C_Control, m_index) : 0x5C) = s.type;
            Ref<void *>(c, side ? offsetof(C_Control, m_frame) : 0x50) = FrameAt(4);
            const uint32_t slot = C_EquipmentPanel::SlotOfControl(s.control);
            const bool onPanel = (s.control & 0x3F00000) == 0x200000;
            // An item the place has, mostly; none taken that is not known.
            int type = s.type;
            if (ready && onPanel && slot && s.a) {
                static const int places[] = {0, 1, 4, 2, 3};
                for (int bit = 0; bit < 5; ++bit)
                    if (slot == 1u << bit)
                        type = SquadItems(Man(), places[bit])->typeId;
                const int list = slot == 0x40;
                if (slot >= 0x20 && ListSize(Man(), list) > 0)
                    type = Listed(Man(), list, s.b % ListSize(Man(), list)).typeId;
            }
            const bool known = ready && TypeIndex(type) >= 0 && (slot != 8 || !onPanel || SquadItems(Man(), 2)->typeId >= 0);
            const auto menuCall = [&](auto port, uint32_t orig, void *control, uint32_t notify = 0, uint32_t value = 0) {
                return side ? (p->*port)(nullptr, static_cast<C_Control *>(control), notify, value) : OThis<bool>(orig, o, nullptr, control, notify, value);
            };
            const auto staticCall = [&](ControlCallback port, uint32_t orig, void *control, uint32_t value = 0) {
                return side ? port(p, nullptr, static_cast<C_Control *>(control), 0, value) : OThis<bool>(orig, o, nullptr, control, 0, value);
            };
            switch (s.op) {
            case 0:
            case 1:
            case 2:                                     // a double click
                if (!ready || (!known && (type >= 0 || Soldier())))
                    break;
                Ref<int>(c, side ? offsetof(C_Control, m_index) : 0x5C) = type;
                Log("OnItemNotify13 %d", menuCall(&C_GameMenu::OnItemNotify13, 0x00681ee0, c));
                break;
            case 3:
            case 4:
            case 5:
            case 6: {                                   // a drag: its start, its moves, its drop
#ifdef HD2_DEDICATED   // (the server has no cursor: its menus are never dragged; the original reads an unset place)
                break;
#endif
                if (!ready || (!known && type >= 0))
                    break;
                g_index = type;
                if (s.b % 10)
                    Log("OnItemNotify0A %d", menuCall(&C_GameMenu::OnItemNotify0A, 0x00682020, c));
                Snap();
                for (int k = s.a % 3; k-- > 0;)
                    if (GF(0x1B4, m_dragVisual) || GF(0x1C0, m_dragType) == -1)
                        Log("OnItemNotify08 %d", menuCall(&C_GameMenu::OnItemNotify08, 0x00682210, c));
                if (s.a != 9)
                    Log("OnItemNotify09 %d", menuCall(&C_GameMenu::OnItemNotify09, 0x006822b0, c));
                else
                    GF(0x1C0, m_dragType);
                if (s.a == 9) {
                    (side ? G()->m_dragType : Ref<int>(o, 0x1C0)) = -1;
                    Log("OnItemNotify09 %d", menuCall(&C_GameMenu::OnItemNotify09, 0x006822b0, c));
                }
                break;
            }
            case 7:
            case 8:
            case 9:                                     // a soldier type picked
                if (ready)
                    Log("OnItemNotify60 %d", menuCall(&C_GameMenu::OnItemNotify60, 0x00686e10, s.a || s.b > 10 ? c : nullptr));
                break;
            case 10:
                if (ready) {                            // (at times many items: a type twice, more types than fit)
                    uint32_t lists[2][4];
                    void *at[2];
                    for (int list = 0; list < 2; ++list) {
                        auto *const man = static_cast<S_SquadSoldier *>(Man());
                        at[list] = side ? static_cast<void *>(list ? &man->backpackContents : &man->belt) : static_cast<uint8_t *>(Man()) + (list ? 0x7C : 0x6C);
                        std::memcpy(lists[list], at[list], side ? 12 : 16);
                        std::vector<S_SoldierItem> many(size_t(s.a * (list ? 4 : 2)));
                        for (size_t k = 0; k < many.size(); ++k) {
                            many[k].typeId = list ? int(k * 7 % (s.b % 2 ? 40 : 9)) : TypeId(int(k * 5 % (s.b % 2 ? TYPES : 6)));
                            many[k].present = int(k % 4);
                        }
                        if (s.flag)
                            SetList(at[list], many);
                    }
                    Log("OnSavePreset %d", staticCall(&C_GameMenu::OnSavePreset, 0x00687f50, c));
                    for (int list = 0; list < 2; ++list)
                        std::memcpy(at[list], lists[list], side ? 12 : 16);
                }
                break;
            case 11:
                if (ready)
                    Log("OnSoldierType %d", staticCall(&C_GameMenu::OnSoldierType, 0x00687dd0, c));
                break;
            case 12:
            case 13:
#ifdef HD2_DEDICATED   // (as the escape below: the server's uninitialised info screen, read on both sides)
                if (GF(0x4BC, m_infoScreen))
                    break;
#endif
                Log("OnItemHover %d", menuCall(&C_GameMenu::OnItemHover, 0x00680ea0, s.b ? c : nullptr, s.notify));
                break;
            case 14:
                if (ready || (stocks && allowed && Man() && GF(0x1D4, m_team) < 0))
                    if (SquadSize()) {
                        if (s.b % 3 == 0)               // (a change posted before)
                            (side ? p->m_teamChangePosted : Ref<bool>(o, 0x1D0)) = true;
                        side ? p->SetTeam(s.a % 4) : OThis<void>(0x00685550, o, s.a % 4);
                    }
                break;
            case 15:
                if (stocks)
                    shown();
                Log("OnPlayerScreenHidden %d", staticCall(&C_GameMenu::OnPlayerScreenHidden, 0x00684fc0, c));
                break;
            case 16:
            case 17:
            case 18: {
                S_ControlMessage m;
                m.id = s.message;
                if (s.gone && (m.id & CONTROL_MSG_MASK) == MENU_MSG_ESCAPE)
                    Ref<void *>(g_theGame[side], side ? offsetof(C_game, m_mission) : 0xA8) = nullptr;
                (side ? p->m_respawnOnApply : Ref<bool>(o, 0x1D1)) = s.flag;
                std::vector<void *> screens;
                for (int k = s.a % 3; k-- > 0;)
                    screens.push_back(NewScreenWith(uint32_t(s.b % 4) << 26, {}));
                ShowScreens(screens);
                if (s.b % 5 == 0 && GF(0x4BC, m_infoScreen))
                    OI_Show(nullptr, 1);
#ifdef HD2_DEDICATED
                // (The server's info screen is made but never initialised: its frame null, an escape reads it on both
                // sides, the original's DS 0x006bce43 and the port's IsShown. A flaw both have; not compared.)
                const bool skip = (m.id & CONTROL_MSG_MASK) == MENU_MSG_ESCAPE && GF(0x4BC, m_infoScreen);
#else
                const bool skip = false;
#endif
                if (!skip && ((m.id & CONTROL_MSG_MASK) != 0x20000B8 || hasGame))
                    side ? p->OnMessage(&m) : OThis<void>(0x0067f850, o, &m);
                Ref<void *>(g_theGame[side], side ? offsetof(C_game, m_mission) : 0xA8) = g_theMission[side];
                ForgetMan(before);
                break;
            }
            case 19:
            case 20: {                                  // the drawing
                std::vector<void *> screens;
                for (int k = s.a % 4; k-- > 0;) {
                    screens.push_back(NewScreenWith(uint32_t(s.b % 4) << 26, {}));
                    Ref<void *>(screens.back(), side ? offsetof(C_Screen, m_screenFrame) : 0x74) = FrameAt(k);
                }
                ShowScreens(screens);
                void *under = s.flag ? NewScreenWith(uint32_t(s.answers >> 8 & 3) << 26, {}) : nullptr;
                if (under)
                    Ref<void *>(under, side ? offsetof(C_Screen, m_screenFrame) : 0x74) = FrameAt(3);
                Ref<void *>(g_menu, side ? offsetof(C_MenuState, m_underPopup) : 0xF8) = under;
                void *const popup = GF(0xFC, m_popup);
                if (popup)
                    Ref<bool>(popup, side ? offsetof(C_DescriptionScreen, m_boxShown) : 0x88) = s.answers >> 12 & 1;
                if (GF(0x4BC, m_infoScreen))
                    OI_Show(nullptr, s.b % 5 == 0);
                Log("OnRender %d", side ? p->OnRender() : OThis<bool>(0x006824f0, o));
                Log("OnDrawScreens %d", side ? p->OnDrawScreens() : OThis<bool>(0x00682770, o));
                break;
            }
            case 21:
                side ? p->OnUpdate(s.b) : OThis<void>(0x006808d0, o, s.b);
                side ? p->OnTick(s.b) : OThis<void>(0x00680920, o, s.b);
                Log("OnInput %d", side ? p->OnInput(nullptr, nullptr) : OThis<bool>(0x00680960, o, nullptr, nullptr));
                break;
            case 22:
                if (ready)
                    (side ? static_cast<S_SquadSoldier *>(Man())->load.weight : static_cast<S_OSoldier *>(Man())->load.weight) = float(s.b);
                side ? p->UpdateLoadButton() : OFast<void>(0x006869a0, o);
                break;
            case 23: {
                std::vector<void *> screens;
                for (int k = s.a % 3; k-- > 0;)
                    screens.push_back(NewScreenWith(uint32_t(s.b % 2) << 26, {}));
                ShowScreens(screens);
                side ? p->ShowMessage(s.b - 20, -1) : OThis<void>(0x00682aa0, o, s.b - 20, -1);
                break;
            }
            case 24:
                side ? p->AddChatLine(0, "name", s.text.c_str()) : OriginalAt<void(__stdcall *)(int, const char *, const char *)>(0x006828b0)(0, "name", s.text.c_str());
                Log("OnChat %d", staticCall(&C_GameMenu::OnChat, 0x00682a20, c, uint32_t(reinterpret_cast<uintptr_t>(s.text.c_str()))));
                break;
            case 25:
                Log("OnStatsToggle %d", staticCall(&C_GameMenu::OnStatsToggle, 0x006861d0, c));
                break;
            case 26:
                g_index = s.b - 1;
                if (Man() && (g_index < 0 || stocks))
                    Log("OnSoldierPicked %d", staticCall(&C_GameMenu::OnSoldierPicked, 0x00685420, c));
                break;
            case 27: {
                static const uint32_t ids[] = {0, 0xC104000, 0xC104000, 0xC105000, 0xC105000, 0xC106000};
                void *const mark = ids[s.a % 6] ? NewControl(ids[s.a % 6]) : nullptr;
                Log("OnSide %d", staticCall(&C_GameMenu::OnSide, 0x006854e0, mark));
                break;
            }
            case 28:
                if (GF(0x4BC, m_infoScreen))
                    Log("OnGameInfo %d", staticCall(&C_GameMenu::OnGameInfo, 0x006861b0, c));
                break;
            case 29:
                g_w.coop = g_w.coop;
                side ? C_GameMenu::UpdateNetStatus() : OThis<void>(0x006802a0, o);
                break;
            default:
                if (s.a < 3) {
                    side ? p->OnStop() : OThis<void>(0x0067f760, o);
                    Ref<void *>(g_menu, side ? offsetof(C_GameMenu, m_stock1E4) : 0x1E4) = nullptr;   // (the port's "Fix:")
                    Ref<void *>(g_menu, side ? offsetof(C_GameMenu, m_stock1E8) : 0x1E8) = nullptr;
                    (side ? p->m_storeList.m_stock : Ref<C_ItemStock *>(o, THE_STORE + 0x24)) = nullptr;
                }
            }
            (void)pc;
            Snap();
        }
        SnapFrames();
        logs[side].swap(g_log);
    }
}

void SetUp()
{
    SetUpProfileKit();
    SetUpBoxes();
    SetUpMenus();
    SetUpEquipment();
    g_profiles = 64;
    g_partName = PartName;
    g_messageAnswered = Answered;
    g_neverMissing = [](const char *name) { return !std::strcmp(name, "bscroll"); };
    for (uint32_t code : {uint32_t(CONTROL_MSG_SET_RUN_TEXT), uint32_t(CONTROL_MSG_SET_HEADER_TEXT_ID)})
        g_value2Codes.push_back(code);
    SetUpLoadout();
    NameFn(&C_GameMenu::OnPlayerScreenShown, 0x00684fd0, "Shown");
    NameFn(&C_GameMenu::OnPlayerScreenHidden, 0x00684fc0, "Hidden");
    NameFn(&C_GameMenu::OnSoldierType, 0x00687dd0, "OnSoldierType");
    NameFn(&C_GameMenu::OnSavePreset, 0x00687f50, "OnSavePreset");
    NameFn(&C_GameMenu::OnGameInfo, 0x006861b0, "OnGameInfo");
    NameFn(&C_GameMenu::OnChat, 0x00682a20, "OnChat");
    NameFn(&C_GameMenu::OnSoldierPicked, 0x00685420, "OnSoldierPicked");
    NameFn(&C_GameMenu::OnSide, 0x006854e0, "OnSide");
    const auto vf = [](const void *f) { return const_cast<void *>(f); };
    for (auto &scene : g_scenes)
        Ref<void *>(scene, 0) = g_sceneVt;
    Ref<void *>(g_scenes[0], 0x1F8) = FrameAt(0);
    g_sceneVt[0x74 / 4] = vf(Fn(SC_Callback));
    g_sceneVt[0x78 / 4] = vf(Fn(SC_Render));
    g_graphVt[0x64 / 4] = vf(Fn(G_Clear));
    Ref<void *>(g_module, 0) = g_moduleVt;
    g_moduleVt[0x84 / 4] = vf(Fn(O_MasterVolume));
    g_gameVt[0][0x0C / 4] = g_gameVt[1][VirtualSlot(&C_GameState::HandleInput) / 4] = vf(Fn(GM_Input));
    g_gameVt[0][0x10 / 4] = g_gameVt[1][VirtualSlot(&C_GameState::Tick) / 4] = vf(Fn(GM_Tick));
    g_gameVt[0][0x14 / 4] = g_gameVt[1][VirtualSlot(&C_GameState::Update) / 4] = vf(Fn(GM_Update));
    g_gameVt[0][0x1C / 4] = g_gameVt[1][VirtualSlot(&C_GameState::GetTypeId) / 4] = vf(Fn(GM_Type));
    std::memcpy(g_descVt, g_screenVt, sizeof g_descVt);
    g_descVt[0x88 / 4] = vf(Fn(ODS_HasPopup));
    g_descVt[0x8C / 4] = vf(Fn(ODS_Build));
    g_gameProfile.m_mpSettings = reinterpret_cast<S_MultiplayerSettings *>(g_settings[1]);
    g_gameProfile.m_player = reinterpret_cast<C_PlayerProfile *>(g_playerBlock[1]);
    g_gameProfile.m_itemStock18 = reinterpret_cast<C_ItemStock *>(g_stocks[3]);
    uint8_t *profile = OriginalAt<uint8_t *>(0x008aea0c);
    Ref<void *>(profile, 0x04) = g_campaignBlock;
    Ref<void *>(profile, 0x18) = g_stocks[3];
    Ref<void *>(profile, 0x20) = g_playerBlock[0];
    Ref<void *>(profile, 0x24) = g_settings[0];
    const S_Redirect redirects[] = {
        {0x0067edd0, Fn(MI_Ctor)}, {0x006b91e0, Fn(O_Number)}, {0x006b69d0, Fn(O_Coop)}, {0x006b6a20, Fn(O_Difficulty)},
        {0x006b35c0, Fn(O_ApplyVolume)}, {0x006dcd10, Fn(O_App)}, {0x0072b590, Fn(O_PostCommand)}, {0x004336c0, Fn(O_Module)},
        {0x006987d0, Fn(O_Game)}, {0x0069c550, Fn(O_CanSave)}, {0x0069b150, Fn(O_RoundLeft)}, {0x0069b180, Fn(O_RespawnLeft)},
        {0x00461410, Fn(O_PlayerTeam)}, {0x0045d120, Fn(O_Slots)}, {0x0072f040, Fn(O_Lock)}, {0x0072f100, Fn(O_Unlock)},
        {0x00730320, Fn(O_CountTeams)}, {0x0072f8b0, Fn(O_LocalStats)}, {0x0072ee60, Fn(O_SendChat)}, {0x0061bf00, Fn(OH_Message)},
        {0x0061cfc0, Fn(OH_Build)}, {0x0061cfa0, Fn(OH_Dtor)}, {0x00496450, Fn(OI_Init)}, {0x00496dc0, Fn(OI_Done)},
        {0x00496e00, Fn(OI_Render)}, {0x00496e40, Fn(OI_Show)}, {0x006838a0, Fn(ODS_Ctor)},
    };
    for (const S_Redirect &r : redirects)
        RedirectOriginal(r.at, r.to);
    RedirectOriginal(0x007e5356, Fn(V_UpdateBound));
}

}  // namespace H

// ---- the port's side ----
int C_Campaign::GetMissionNumber(int) { return 1; }
bool C_GameProfile::IsCooperativeGame() const { return H::g_w.coop; }
int C_GameProfile::GetDifficulty() const { return H::g_w.difficulty; }
void C_PlayerProfile::ApplyVolume() { H::O_ApplyVolume(this); }
C_GameApp *GetGameApp() { return reinterpret_cast<C_GameApp *>(H::g_app); }
void C_GameApp::PostCommand(int command, intptr_t a, intptr_t b, bool flush) { H::O_PostCommand(this, command, int(a), int(b), flush); }
C_SoundModule *GetSoundModule() { return reinterpret_cast<C_SoundModule *>(H::g_module); }
void __stdcall I3D_visual::UpdateWBoundProc() { H::V_UpdateBound(this); }
float C_SoundModule::SetMasterVolume(float volume) { return H::O_MasterVolume(this, volume); }
C_game *GetGame() { return static_cast<C_game *>(H::g_theGame[1]); }
bool C_game::CanQuickSave() const { return H::g_w.canSave; }
int C_game::GetRoundTimeLeft() const { return H::g_w.roundLeft; }
int C_game::GetRespawnTimeLeft() const { return H::g_w.respawnLeft; }
bool C_Team::HasMemberInPlayerSlots() const { return H::g_w.slots; }
S_NetPlayerState *C_NetGame::LockPlayers()
{
    H::O_Lock(this);
    return reinterpret_cast<S_NetPlayerState *>(H::g_playerStates[1]);
}
void C_NetGame::UnlockPlayers() { H::O_Unlock(this); }
void C_NetGame::CountTeams(int *axis, int *allies, bool pending, bool inGame) { H::O_CountTeams(this, axis, allies, pending, inGame); }
int *C_NetGame::GetLocalPlayerStats() { return H::O_LocalStats(this); }
bool C_NetGame::SendChat(const char *text, bool team) { return H::O_SendChat(this, text, team); }
C_Item *C_Human::GetUniformItem() const { return H::Ref<C_Item *>(this, sizeof(C_Human)); }
C_OptionsHandler::~C_OptionsHandler() { H::OH_Dtor(this); }
bool C_OptionsHandler::HandleMessage(S_ControlMessage *message) { return H::OH_Message(this, message); }
bool C_OptionsHandler::BuildScreen(S_ScreenDesc *desc, I3D_frame *model) { return H::OH_Build(this, desc, model); }
bool C_InfoScreen::Init(I3D_scene *scene) { return H::OI_Init(this, scene); }
void C_InfoScreen::Done() { H::OI_Done(this); }
void C_InfoScreen::Render() { H::OI_Render(this); }
void C_InfoScreen::Show(bool show) { H::OI_Show(this, show); }
bool C_InfoScreen::IsShown() const { return m_frame->IsOn(); }
C_TestDescription::~C_TestDescription() { H::FakeDelete(this); }
bool C_TestDescription::HandleMessage(S_ControlMessage *message) { return H::FakeMessage(this, "HandleMessage", message); }
bool C_TestDescription::Build(const S_ScreenDesc *desc) { return H::ODS_Build(this, desc); }
int main()
{
    using namespace H;
    int exitCode = 0;
    if (!StartKit("game_menu_diff", exitCode))
        return exitCode;
    SetUp();
    const int rounds = Rounds();
    g_case = "GameMenu";
    for (g_round = 0; g_round < rounds; ++g_round) {
        std::vector<std::string> logs[2];
        Test(logs);
        CompareLogs(logs[0], logs[1]);
        ShowLogs(logs[0], logs[1]);
    }
    std::printf("game_menu_diff: %d checks, %d failures\n", checks, failures);
    return failures != 0;
}
