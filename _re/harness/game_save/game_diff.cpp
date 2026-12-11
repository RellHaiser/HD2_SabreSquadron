// The running game (game/game.cpp, game_rounds.cpp: the mission's start and end, the input, the ticks and frames, the
// objectives, the multiplayer rounds, the spawning, the spectator camera, the lights, the music) against the original's
// (0x006987d0 .. 0x0069c550, 0x0069d970 .. 0x0069f3c0). MinGW; build_game_diff.bat; runs game_diff.exe ("game_diff: N
// checks, 0 failures"). Each side has a game of its own, made by its constructor and ended by its destructor. What the
// game reaches outside itself is the test's on both sides, logged with its arguments (Call), the answers drawn from the
// call's name and number; plain getters answer from the world and are not logged. The mission's, the squad's, the
// players', the actors' and the application's blocks are each side's, in its layout; the frames, lights, sector and
// scene are shared (the engine's layout) and compared after.
// A round: a world, then up to 10 operations (every function, alone and through Tick, Update, HandleInput), the world
// drawn anew now and then. Compared after each: the answer, the calls, the game's fields and lists, the timers, the
// players, objectives, zones, the squad's and the operation's soldier states, the menus made.
// Not given (the original crashes or reads what nothing has set):
// - a network game without a mission, an objectives game without objectives, a failed mission without a mission;
// - a network game's map started again (Start without a mission, the map loaded): the mission it needs is cleared;
// - an empty squad where its first soldier is read; a slot past the players' block; a spawn zone that is no zone;
// - a mission with no name; objective numbers out of range that a network game awards points for;
// - animated models without tracks: the original's extra reference (a "Fix:" of the port) taken back.
// Not compared: the w of directions the original takes from its stack, the place and direction of a deadly area's hit
// (its stack too), the memory freed (a "Fix:": the state and stats of a respawn refused for lack of lives).
// HD2_GAME_ROUNDS: rounds (default 1,500); HD2_GAME_SEED; HD2_INTERFACE_SHOW, _ECHO, _FIRST_CHANCE: the kit's.
#include <windows.h>

#include <algorithm>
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
#include <string>
#include <vector>

#define protected public
#define private public
#include "game/actor.h"
#include "game/actors_module.h"
#include "game/air_attack.h"
#include "game/camera_module.h"
#include "game/campaign.h"
#include "game/car_effects.h"
#include "game/collision.h"
#include "game/console.h"
#include "game/first_person_view.h"
#include "game/game.h"
#include "game/game_app.h"
#include "game/game_internal.h"
#include "game/game_menu.h"
#include "game/geffects.h"
#include "game/human.h"
#include "game/human_controller.h"
#include "game/human_movement.h"
#include "game/human_stains.h"
#include "game/interface.h"
#include "game/loader_screen.h"
#include "game/mp_game_setup.h"
#include "game/mp_zone.h"
#include "game/particles.h"
#include "game/profile.h"
#include "game/shots.h"
#include "game/sound_module.h"
#include "game/spawn_point.h"
#include "game/team.h"
#include "game/world.h"
#include "ls3d/i3d.h"
#include "ls3d/igraph.h"
#include "net/bitstream.h"
#include "net/net_game.h"
#include "script/script_module.h"
#undef private
#undef protected

#include "original_exe.h"

#include "../interface/interface_kit.inc"

#define TC __attribute__((thiscall))
#define FC __attribute__((fastcall))

void *NoControls(int pressed);   // (part_game.cpp)
int *RoundTimer(int i);          // (part_game_rounds.cpp)
int OtherTeamForTest(int team);
bool EnableSpawnZone(const char *zoneName, int side);
void SetObjectiveStatus(int objective, int status);
int FindZoneByNumber(int number);
int FindOnlyTeamZone(int team);

namespace H {

int g_side;
template <class T> void Put(void *b, uint32_t o, T v) { std::memcpy(static_cast<uint8_t *>(b) + o, &v, sizeof v); }
template <class T> T At(const void *b, uint32_t o)
{
    T v;
    std::memcpy(&v, static_cast<const uint8_t *>(b) + o, sizeof v);
    return v;
}
template <class T> const void *Fn(T f) { return reinterpret_cast<const void *>(f); }
template <class M> int Slot(M m)   // a port virtual's slot (g++: the member pointer holds 1 + its byte offset)
{
    struct {
        uintptr_t p;
        ptrdiff_t adjust;
    } r;
    static_assert(sizeof r == sizeof m, "member pointer");
    std::memcpy(&r, &m, sizeof r);
    return int(r.p - 1) / 4;
}
#define OFS(type, member) uint32_t(offsetof(type, member))

// ---- the world ----
constexpr int HUMANS = 10, PLAYERS = 8, ZONES = 6, OTHERS = 4, ACTORS = 40, OBJECTIVES = 4, SOLDIERS = 5, LIGHTS = 8,
              FIRST_LIGHT = 16, VOLUMES = 6, SPAWNS = 2, MENUS = 12;
constexpr int BARE = HUMANS - 1;   // the human without a controller (the local one now and then, never a player's)
struct S_HumanWorld {
    int health, team, controllerType, deadTime, role, profileIndex, netId;
    uint32_t moveFlags, env;
    bool spectating, inPlay, detached, playerSpectating;
};
struct S_ZoneWorld {
    int number, team, objective, spawnIndex, netId;
    int frame;   // -1 none
    float pos[4];
};
struct S_World {
    uint32_t role;
    // The game's fields.
    int state, pendingState, savesUsed, mode, fadeTime, endDelay, roundTime, inputDelay, campaignMissionNumber, round, vipSlot,
        respawnWaveTime, teamLivesUsed, roundState, respawnRequest, spectatedSlot, cameraMode, music, alarmMusic, musicTimer, alarmCount;
    uint32_t missionTime, time, roundStateTime;
    bool hasQuickSave, missionLoaded, uniformDisguise, noTeamDamage, tacticalMode, signalPistolFired, paused, playerInputEnabled,
        missionFailed, vipChosen, hasVipObjective, inRestrictedArea, unknown94, playAvi;
    int timers[4];
    // Outside.
    bool hasMission, hasQuick;
    int objectives;
    struct {
        int status, team, points, type, uniform;
        bool bonus, rewarded;
    } objective[OBJECTIVES];
    int campaign, missionNumber, difficulty, singleMission;
    bool coop, voice, hud, cutscene;
    int balance[2];
    // The settings.
    bool dedicated;
    int gameType, pointLimit, roundLimit, roundCount, warmup, respawnTime, allowRespawn, autoTeamBalance, coopLives, spawnOnStart, teamLives;
    // The network game.
    int players, localSlot, localHuman, bestScore, axisPlayers, alliedPlayers, connectionState;
    bool teamAlive[3];
    float teamScore[3];
    int teamWins[3];
    struct {
        int connection, human, pendingTeam, livesUsed, stat;
        bool named, left;
    } player[PLAYERS];
    S_HumanWorld human[HUMANS];
    S_ZoneWorld zone[ZONES];
    int actors, actor[ACTORS];   // -1 none, 0.. humans, 100.. zones, 200.. others
    int otherType[OTHERS];
    float spawn[SPAWNS][8];
    // The team, the interface, the view.
    int members, member[4], selected, activePlayer, watched, shownMember;
    bool capturing, respawnScreen, uiActive, fpvOn, binoculars;
    // The squad's soldiers.
    int soldiers;
    struct {
        bool deployed;
        int spawnZone, uniform, uniformPresent;
    } soldier[SOLDIERS];
    // The application's state: 0 the game, 1 another, 2 the in-game menu; the sound's music; the graph.
    int appState, soundMusic, width, height, viewport[4];
    uint32_t graphFlags;
    int commands;   // the console's
};
S_World g_w;

// ---- the blocks ----
template <class T> constexpr size_t Bytes() { return (sizeof(T) + 0x7FF) & ~size_t(0xF); }
alignas(16) uint8_t g_origGame[0x100], g_portGame[sizeof(C_game) + 16], g_origMission[0x100], g_portMission[sizeof(C_MpMissionDef) + 16],
    g_origCampaign[0x100], g_portCampaign[0x1000], g_origSquad[0x20], g_origMp[0x300], g_portMp[sizeof(S_MultiplayerSettings) + 16],
    g_origPlayers[0x10], g_player[2][PLAYERS][0xC4], g_origHuman[HUMANS][0x400], g_portHuman[HUMANS][Bytes<C_Human>()],
    g_origZone[ZONES][0x400], g_portZone[ZONES][Bytes<C_Human>()], g_other[2][OTHERS][Bytes<C_Human>()], g_spawn[2][SPAWNS][Bytes<C_SpawnPoint>()],
    g_controller[2][HUMANS][0x800 + sizeof(C_PlayerController)], g_origMovement[HUMANS][0xE00], g_portMovement[HUMANS][Bytes<C_HumanMovement>()],
    g_origApp[0x100], g_portApp[sizeof(C_GameApp) + 16], g_otherState[2][sizeof(C_GameMenu) + 0x600], g_objective[2][OBJECTIVES][sizeof(S_MpObjective) + 0x40],
    g_portSquad[sizeof(S_MissionSquad) + 16], g_module[2][4][Bytes<C_CameraModule>() + sizeof(C_SoundModule) + sizeof(C_GEffectsModule)],
    g_playMode[2][0x40], g_hud[2][0x10], g_options[2][0x100], g_map[2][sizeof(C_MpMap) + 0x100], g_sceneBlock[0x400], g_sector[0x300], g_frameDatas[FRAMES][0x20],
    g_volume[VOLUMES + 1][0x100], g_graphInfo[0x100], g_origTeam[2][0x100], g_console[0x10];
enum { MOD_CAMERA, MOD_SOUND, MOD_EFFECTS };
static_assert(sizeof(S_NetPlayerState) == 0xC4, "the players' states as the original's");
void *g_objectivePtr[2][OBJECTIVES], *g_origActorList[ACTORS], *g_origSoldiers[SOLDIERS], *g_lightList[LIGHTS], *g_menus[2][MENUS];
int g_menuCount;
void *g_vtScene[0x60], *g_vtHuman[2][0x80], *g_vtController[2][0x80], *g_vtModule[2][4][0x80], *g_vtTeam[2][2][0x40], *g_vtState[2][0x20];
float g_held[64], g_pressed[64];
void *g_soldier[2][SOLDIERS];
std::map<const void *, std::string> g_made[2];   // the soldier states and stats made, by their (reused) addresses
int g_madeCount;
void *Made(int side, const char *kind, void *p)
{
    g_made[side][p] = kind + std::to_string(g_madeCount++);
    return p;
}
int g_commandsLeft;
char g_commandText[16];
void *OrigHuman(int i) { return g_origHuman[i]; }
void *HumanPtr(int i) { return i < 0 ? nullptr : g_side ? static_cast<void *>(g_portHuman[i]) : OrigHuman(i); }
void *ZonePtr(int i) { return g_side ? static_cast<void *>(g_portZone[i]) : static_cast<void *>(g_origZone[i]); }
void *ActorPtr(int code)
{
    return code < 0 ? nullptr : code < 100 ? HumanPtr(code) : code < 200 ? ZonePtr(code - 100) : static_cast<void *>(g_other[g_side][code - 200]);
}
void *GamePtr() { return g_side ? static_cast<void *>(g_portGame) : static_cast<void *>(g_origGame); }
void *MissionPtr() { return g_side ? static_cast<void *>(g_portMission) : static_cast<void *>(g_origMission); }
C_game *PG() { return reinterpret_cast<C_game *>(g_portGame); }
int HumanOf(const void *p)
{
    for (int i = 0; i < HUMANS; ++i)
        if (p == HumanPtr(i))
            return i;
    return -1;
}
int ControllerOf(const void *p)
{
    for (int i = 0; i < HUMANS; ++i)
        if (p == g_controller[g_side][i])
            return i;
    return -1;
}

std::string PartName(const void *p)
{
    const int s = g_side;
    const auto at = [](const char *n, int i) { return n + std::to_string(i); };
    if (p == GamePtr())
        return "game";
    if (p == MissionPtr())
        return "mission";
    if (p == g_sceneBlock)
        return "gameScene";
    if (p == g_sector)
        return "sector";
    if (HumanOf(p) >= 0)
        return at("h", HumanOf(p));
    for (int i = 0; i < ZONES; ++i)
        if (p == ZonePtr(i))
            return at("zone", i);
    for (int i = 0; i < OTHERS; ++i)
        if (p == g_other[s][i])
            return at("other", i);
    for (int i = 0; i < SPAWNS; ++i)
        if (p == g_spawn[s][i])
            return at("spawn", i);
    for (int i = 0; i < g_menuCount; ++i)
        if (p == g_menus[s][i])
            return at("menu", i);
    if (p == g_otherState[s])
        return "otherState";
    if (p == g_held)
        return "held";
    if (p == g_pressed)
        return "pressed";
    if (p == (s ? NoControls(0) : OriginalAt<void *>(0x008ae7f0)))
        return "noHeld";
    if (p == (s ? NoControls(1) : OriginalAt<void *>(0x008ae6f0)))
        return "noPressed";
    const auto made = g_made[s].find(p);
    return made == g_made[s].end() ? "" : made->second;
}

// ---- a logged call: its name and arguments; the answer from them ----
uint32_t g_retSeed;
std::map<std::string, int> g_retCounts;
uint32_t RetWord(const char *name)
{
    uint32_t h = g_retSeed;
    for (const char *s = name; *s; ++s)
        h = (h ^ uint8_t(*s)) * 16777619u;
    h ^= uint32_t(++g_retCounts[name]) * 2654435761u;
    h ^= h >> 15;
    h *= 2246822519u;
    h ^= h >> 13;
    return h;
}
std::string Arg(int v) { return std::to_string(v); }
std::string Arg(uint32_t v)
{
    char t[16];
    std::snprintf(t, sizeof t, "0x%x", unsigned(v));
    return t;
}
std::string Arg(bool v) { return v ? "true" : "false"; }
std::string Arg(float v) { return FloatText(v); }
std::string Arg(const char *v) { return v ? std::string("\"") + v + "\"" : "null"; }
std::string Arg(const void *v) { return Name(v); }
std::string Arg(const S_vector *v) { return v ? VecText(*v) : "null"; }
template <class R> struct S_Ret {
    static R Get(const char *name) { return R(RetWord(name) >> 8 & 7); }
};
template <> struct S_Ret<void> {
    static void Get(const char *) {}
};
template <> struct S_Ret<bool> {
    static bool Get(const char *name) { return (RetWord(name) & 3) != 0; }
};
template <class R, class... A> R Call(const char *name, A... a)
{
    std::string s = name;
    const int unused[] = {0, (s += " " + Arg(a), 0)...};
    (void)unused;
    Log("%s", s.c_str());
    return S_Ret<R>::Get(name);
}
// The original's entry points of such calls (each with a type T naming it).
template <class T, class R, class... A> R TC OThis(void *, A... a) { return Call<R, A...>(T::Text(), a...); }
template <class T, class R> R __cdecl OPlain() { return Call<R>(T::Text()); }
template <class T, class R, class... A> R __stdcall OStd(void *, A... a) { return Call<R, A...>(T::Text(), a...); }
template <class T> void FC OFastInt(int ecx) { Call<void>(T::Text(), ecx); }
template <class T> void FC OFastBool(uint32_t ecx) { Call<void>(T::Text(), (ecx & 0xFF) != 0); }
template <class T> void FC OFastPtr(const void *ecx) { Call<void, const void *>(T::Text(), ecx); }

// ---- the calls with more to them (both sides') ----
S_vector V3(const float *v) { return S_vector(v[0], v[1], v[2]); }
void *ById(int i) { return i >= 0 && i < g_w.actors ? ActorPtr(g_w.actor[i]) : nullptr; }
void *SpawnPoint(const char *name, int a)
{
    Call<void>(name, a);
    const uint32_t w = RetWord(name);
    return (w & 7) == 0 ? nullptr : static_cast<void *>(g_spawn[g_side][w >> 8 & 1]);
}
void *RandomSpawnPoint(int kind, int team)
{
    Call<void>("actors FindRandomSpawnPoint", kind, team);
    return g_spawn[g_side][RetWord("actors FindRandomSpawnPoint") >> 8 & 1];
}
bool PickSpawn(const void *zone, float *pos, float *dir, bool respawn)
{
    Call<void, const void *, bool>("zone PickSpawnPosition", zone, respawn);
    for (int i = 0; i < 8; ++i)
        (i < 4 ? pos[i] : dir[i - 4]) = float(int(RetWord("pick value") % 9) - 4);
    return RetWord("pick") % 4 != 0;
}
void SendMessage(int type, int to, intptr_t a, int b, bool reliable)
{
    if (type == GAME_MSG_SPAWN && a) {
        auto *s = reinterpret_cast<S_PendingSpawn *>(a);
        Call<void, int, int, int, const void *, const void *, int, bool>("app SendSpawn", type, to, s->slot, s->state, s->stats, b, reliable);
        _aligned_free(s);
        return;
    }
    Call<void>("app SendGameMessage", type, to, int(a), b, reliable);
}
void CountTeams(const char *name, int *a, int *b)
{
    Call<void>(name);
    *a = g_w.axisPlayers;
    *b = g_w.alliedPlayers;
}
bool g_allBlocked;   // each place asked for has someone on it
const void *SphereTest(const float *from, const float *dir, float radius, float *dist, const void *a, const void *b, uint32_t f, uint32_t t)
{
    Log("collision SphereTest %s %s %s %s %s %x %x", VecText(V3(from)).c_str(), VecText(V3(dir)).c_str(), FloatText(radius).c_str(),
        Name(a).c_str(), Name(b).c_str(), f, t);
    const uint32_t w = RetWord("sphere");
    if (g_allBlocked) {
        Put<uint32_t>(g_volume[VOLUMES], 0, 0x40);
        Put<void *>(g_volume[VOLUMES], 4, FrameAt(0));
        *dist = 0.0f;
        return g_volume[VOLUMES];
    }
    *dist = w % 5 == 0 ? 0.0f : float(w % 97) * 0.02f;
    return (w >> 8) % 4 == 0 ? nullptr : g_volume[(w >> 12) % VOLUMES];
}
const void *RayTest(const float *from, const float *dir, const void *a, const void *b, uint32_t f, uint32_t t)
{
    Log("collision RayTest %s %s %s %s %x %x", VecText(V3(from)).c_str(), VecText(V3(dir)).c_str(), Name(a).c_str(), Name(b).c_str(), f, t);
    const uint32_t w = RetWord("ray");
    return w % 3 == 0 ? nullptr : g_volume[(w >> 8) % VOLUMES];
}
void SetMember(int i, bool on) { g_w.human[i].spectating = on; }
void TC V_SetSpectating(void *c, bool on)
{
    const int i = ControllerOf(c);
    Call<void>("controller SetSpectating", i, on);
    if (i >= 0)
        SetMember(i, on);
}
bool TC V_IsSpectating(void *c)
{
    const int i = ControllerOf(c);
    return i >= 0 && g_w.human[i].spectating;
}
void TC V_ActorUpdate(void *a, int dt) { Call<void, const void *, int>("actor Update", a, dt); }
void TC V_Hit(void *a, int type, float amount, const float *, const float *, const void *attacker, int last)
{
    Call<void, const void *, int, float, const void *, int>("human Hit", a, type, amount, attacker, last);
}
void TC V_Other(void *self) { Log("%s other slot", Name(self).c_str()); }
void TC V_TeamTick(void *, int dt) { Call<void>("team Tick", dt); }
void TC V_TeamUpdate(void *, int dt) { Call<void>("team Update", dt); }
bool TC V_TeamRemove(void *, const void *human) { return Call<bool, const void *>("coopTeam RemoveMember", human); }
void Special(int mode, bool on, uint32_t value) { Call<void>("camera SetSpecialMode", mode, on, value); }
void TC V_Special(void *, int mode, bool on, uint32_t value) { Special(mode, on, value); }
bool CameraDir(int index, float *dir)
{
    Call<void>("camera GetCameraDir", index);
    for (int i = 0; i < 4; ++i)
        dir[i] = float(int(RetWord("camera dir") % 200) - 100) * 0.01f;
    return true;
}
bool TC V_CameraDir(void *, int index, float *dir) { return CameraDir(index, dir); }
void TC V_CameraUpdate(void *, int dt) { Call<void>("camera Update", dt); }
int TC V_GetMusic(void *) { return g_w.soundMusic; }
void Crossfade(int track, int fade, int position) { Call<void>("sound CrossfadeMusic", track, fade, position); }
void TC V_Crossfade(void *, int track, int fade, int position) { Crossfade(track, fade, position); }
void TC V_FadeLevel(void *, float level, const void *color) { Call<void, float, const void *>("effects SetFadeLevel", level, color); }
// The other states and the menus made.
int TC V_StateType(void *s) { return s == g_otherState[g_side] && g_w.appState == 1 ? 2 : 11; }
void TC V_StateSet(void *s, int state) { Call<void, const void *, int>("state SetState", s, state); }
void TC V_StatePending(void *s, int state) { Call<void, const void *, int>("state SetPendingState", s, state); }
bool TC V_StateStart(void *s, int arg) { return Call<bool, const void *, int>("state Start", s, arg); }
void *TC MakeMenu(void *m)
{
    Log("menu made");
    std::memset(m, 0, g_side ? sizeof(C_GameMenu) : 0x5C0);
    *static_cast<void **>(m) = g_vtState[g_side];
    if (g_menuCount < MENUS)
        g_menus[g_side][g_menuCount++] = m;
    return m;
}
void *TC MakeUi(void *p) { return Log("ui made"), p; }
void *TC MakeView(void *p) { return Log("view made"), p; }
void *TC MakeCheckpoints(void *p) { return Log("checkpoints made"), p; }
void TC EndUi(void *) { Log("ui ended"); }
void TC EndView(void *) { Log("view ended"); }
void TC EndCheckpoints(void *) { Log("checkpoints ended"); }
void ShowView(void *view, bool on)
{
    Call<void>("view Show", on);
    if (g_side)
        static_cast<C_FirstPersonView *>(view)->m_on = on;
    else
        Put<bool>(view, 0x58, on);
}
void TC O_ShowView(void *view, bool on) { ShowView(view, on); }
using T_Assign = void *(TC *)(void *, const char *);
void OAssign(void *str, const char *text) { OriginalAt<T_Assign>(0x00405180)(str, text); }
int LoadMission(const char *name, const void *mission)
{
    Call<void, const char *, const void *>("game LoadMission", name, mission);
    const bool ok = RetWord("load") % 8 != 0;
    if (ok) {
        if (g_side) {
            PG()->m_missionName = name;
            PG()->m_missionLoaded = true;
            if (!mission)
                PG()->m_mission = static_cast<C_MissionDef *>(MissionPtr());
        } else {
            OAssign(g_origGame + 0x6A, name);
            Put<bool>(g_origGame, 0x14, true);
            if (!mission)
                Put<void *>(g_origGame, 0xA8, MissionPtr());
        }
    }
    return ok ? 0 : 3;
}
int TC O_LoadMission(void *, const char *name, const void *mission) { return LoadMission(name, mission); }
const char *const COMMANDS[] = {"kick 1", "map next", "say hello", "quit"};
char *PopCommand()
{
    if (g_commandsLeft <= 0)
        return nullptr;
    --g_commandsLeft;
    std::strcpy(g_commandText, COMMANDS[g_commandsLeft & 3]);
    return g_commandText;
}
void TC O_Respawn(void *h, const float *pos, const float *dir, const void *state, const void *stats)
{
    Log("%s Respawn %s %s %s %s", Name(h).c_str(), VecText(V3(pos)).c_str(), VecText(V3(dir)).c_str(), Name(state).c_str(), Name(stats).c_str());
}
void TC O_OnFrozen(void *m, bool on)
{
    int i = 0;
    while (i < HUMANS && m != (g_side ? static_cast<void *>(g_portMovement[i]) : static_cast<void *>(g_origMovement[i])))
        ++i;
    Call<void>("movement OnFrozen", i, on);
}
int ReadBits(int bits)
{
    Call<void>("stream ReadBits", bits);
    return int(RetWord("bits") % 6);
}
void *FindState(int index)
{
    Call<void>("profile FindSoldierState", index);
    const uint32_t w = RetWord("soldier state");
    return w % 4 == 0 || g_w.soldiers == 0 ? nullptr : g_soldier[g_side][(w >> 8) % uint32_t(g_w.soldiers)];
}
int MissionNumber(int campaign)
{
    Call<void>("campaign GetMissionNumber", campaign);
    return g_w.missionNumber;
}

// The original's entry points of the plain getters (from the world, not logged).
void *TC O_ById(void *, int i) { return ById(i); }
void *TC O_RandomSpawn(void *, int kind, int team) { return RandomSpawnPoint(kind, team); }
void *TC O_FindSpawn(void *, int a) { return SpawnPoint("actors FindSpawnPoint", a); }
bool TC O_PickSpawn(void *z, float *pos, float *dir, bool respawn) { return PickSpawn(z, pos, dir, respawn); }
void TC O_SendMessage(void *, int type, int to, int a, int b, bool reliable) { SendMessage(type, to, a, b, reliable); }
void TC O_CountPlayers(void *, int *a, int *b) { CountTeams("net CountTeamPlayers", a, b); }
void CountBoth(int *a, int *b, bool c, bool d)
{
    Call<void>("net CountTeams", c, d);
    *a = g_w.axisPlayers;
    *b = g_w.alliedPlayers;
}
void TC O_CountTeams(void *, int *a, int *b, bool c, bool d) { CountBoth(a, b, c, d); }
const void *TC O_Sphere(void *, const float *f, const float *d, float r, float *dist, const void *a, const void *b, uint32_t x, uint32_t t)
{
    return SphereTest(f, d, r, dist, a, b, x, t);
}
const void *TC O_Ray(void *, const float *f, const float *d, const void *a, const void *b, uint32_t x, uint32_t t) { return RayTest(f, d, a, b, x, t); }
void *__cdecl O_App() { return g_origApp; }
void *__cdecl O_Camera() { return g_module[0][MOD_CAMERA]; }
void *__cdecl O_Sound() { return g_module[0][MOD_SOUND]; }
void *__cdecl O_Effects() { return g_module[0][MOD_EFFECTS]; }
void *__cdecl O_Console() { return g_console; }
void *TC O_PlayerTeam(void *) { return g_origTeam[0]; }
void *TC O_CoopTeam(void *) { return g_origTeam[1]; }
void *TC O_Selected(void *) { return HumanPtr(g_w.selected); }
void *TC O_ActivePlayer(void *) { return HumanPtr(g_w.activePlayer); }
int TC O_MemberCount(void *) { return g_w.members; }
void *TC O_Member(void *, int i) { return HumanPtr(g_w.member[i & 3]); }
void *TC O_LocalHuman(void *) { return HumanPtr(g_w.localHuman); }
void *TC O_PlayerHuman(void *, int slot)
{
    return slot >= 0 && slot < g_w.players ? At<void *>(g_player[g_side][slot], 0x3C) : nullptr;
}
void *TC O_Lock(void *) { return Log("net LockPlayers"), g_origPlayers; }
int TC O_HumanTeam(void *h, bool pending) { return HumanOf(h) < 0 ? -9 : pending ? (g_w.human[HumanOf(h)].team + 1) % 3 : g_w.human[HumanOf(h)].team; }
uint32_t TC O_Env(void *h) { return HumanOf(h) < 0 ? 0 : g_w.human[HumanOf(h)].env; }
bool TC O_InPlay(void *h) { return HumanOf(h) >= 0 && g_w.human[HumanOf(h)].inPlay; }
bool TC O_HumanSpectating(void *h) { return HumanOf(h) >= 0 && g_w.human[HumanOf(h)].spectating; }
int TC O_ControllerType(void *h) { return HumanOf(h) < 0 ? -1 : g_w.human[HumanOf(h)].controllerType; }
bool PlayerSpectating(int id)
{
    for (const S_HumanWorld &h : g_w.human)
        if (h.netId == id)
            return h.playerSpectating;
    return false;
}
bool TC O_PlayerSpectating(void *, int id) { return PlayerSpectating(id); }
bool TC O_TeamAlive(void *, int team) { return g_w.teamAlive[team == 0 || team == 1 ? team : 2]; }
int TC O_BestScore(void *) { return g_w.bestScore; }
int TC O_Connection(void *) { return g_w.connectionState; }
bool TC O_Coop(void *) { return g_w.coop; }
int TC O_Difficulty(void *) { return g_w.difficulty; }
void *TC O_Options(void *) { return g_options[0]; }
void *TC O_Map(void *) { return g_map[0]; }
int TC O_MissionNumber(void *, int c) { return MissionNumber(c); }
void *TC O_FindState(void *, int i) { return FindState(i); }
int TC O_ReadBits(void *, int bits) { return ReadBits(bits); }
bool TC O_Capturing(void *) { return g_w.capturing; }
bool TC O_RespawnShown(void *) { return g_w.respawnScreen; }
bool TC O_UiActive(void *) { return g_w.uiActive; }
void *TC O_ShownMember(void *) { return HumanPtr(g_w.shownMember); }
char *TC O_Pop(void *) { return PopCommand(); }
void TC O_AddMessage(void *, const S_vector *color, const char *text) { Call<void, const S_vector *, const char *>("ui AddMessage", color, text); }
void FC O_TimedEvents(int dt, uint32_t all) { Call<void>("TimedEvents_Update", dt, (all & 0xFF) != 0); }
void TC O_Nothing(void *) {}
void *__cdecl O_AlignedMalloc(size_t size, size_t align) { return _aligned_malloc(size, align); }
void __cdecl O_AlignedFree(void *p) { _aligned_free(p); }
int __cdecl O_Vsnprintf(char *b, size_t n, const char *f, va_list a) { return std::vsnprintf(b, n, f, a); }
int __cdecl O_Vsprintf(char *b, const char *f, va_list a) { return std::vsprintf(b, f, a); }
std::string TextOf(int id)
{
    return id == TEXT_SAVES_LEFT ? "saves left %d" : id == TEXT_SAVE_DISABLED ? "100%% off" : "text " + std::to_string(id) + " ";
}
void *TC O_TextsGet(void *, void *out, int id)
{
    Call<void>("texts Get", id);
    Put<void *>(out, 0, nullptr);
    OAssign(out, TextOf(id).c_str());
    return out;
}

// ---- the engine's (shared) ----
void __stdcall F_Tick(void *f, int dt) { Call<void, const void *, int>("frame Tick", f, dt); }
int Tracks(const void *f) { return At<int>(f, 0x3F0); }
int __stdcall F_NumTracks(void *f)
{
    Log("%s NumTracks", Name(f).c_str());
    if (g_side == 0 && Tracks(f) == 0)   // (the original takes a reference nothing gives back)
        Put<uint16_t>(f, 0xE4, uint16_t(At<uint16_t>(f, 0xE4) - 1));
    return Tracks(f);
}
void __stdcall S_Tick(void *, int dt) { Call<void>("gameScene Tick", dt); }
uint32_t __stdcall S_Release(void *) { return Log("gameScene Release"), 0; }
void __stdcall S_Render(void *, uint32_t flags) { Call<void>("gameScene Render", flags); }
void __stdcall S_Close(void *) { Log("gameScene Close"); }
int __stdcall SceneCallback(int, int, int) { return 0; }
void *__stdcall S_SetRenderCallback(void *, const void *callback, uint32_t flags);
void __stdcall S_SetViewport(void *, int l, int t, int r, int b) { Call<void>("gameScene SetViewport", l, t, r, b); }
void *__stdcall S_GetSector(void *, const float *pos)
{
    Log("gameScene GetSector %s", VecText(V3(pos)).c_str());
    return RetWord("sector") % 4 == 0 ? nullptr : g_sector;
}
using T_Enum = uint32_t(__stdcall *)(void *, void *);
void __stdcall S_EnumFrames(void *, T_Enum callback, void *context, uint32_t types, const char *mask)
{
    Log("gameScene EnumFrames %x %s", types, mask ? mask : "null");
    for (int i = 0; i < LIGHTS; ++i)
        Log("answer %u", unsigned(callback(FrameAt(FIRST_LIGHT + i), context)));
}
void *__stdcall D_CreateFrame(void *, uint32_t type) { return Call<void>("driver CreateFrame", type), g_sceneBlock; }
const void *__stdcall G_Info(void *) { return g_graphInfo; }
void __stdcall G_SetFlags(void *, uint32_t flags) { Call<void>("graph SetFlags", flags); }
int __stdcall G_Width(void *) { return g_w.width; }
int __stdcall G_Height(void *) { return g_w.height; }
uint32_t __stdcall G_Time(void *) { return 0; }

}  // namespace H

// ---- the port's side ----
int __stdcall GameRenderCallback(int, int, int) { return 0; }
namespace H {
void *__stdcall S_SetRenderCallback(void *, const void *callback, uint32_t flags)
{
    if (!g_side)
        callback = reinterpret_cast<const void *>(uintptr_t(OriginalFunction(uint32_t(reinterpret_cast<uintptr_t>(callback)))));
    const bool right = callback == (g_side ? Fn(GameRenderCallback) : OriginalAt<const void *>(0x006c95b0));
    Call<void>("gameScene SetRenderCallback", right, flags);
    return nullptr;
}
C_Campaign *g_campaignStore = reinterpret_cast<C_Campaign *>(g_portCampaign);
S_MissionSquad *g_squadStore = reinterpret_cast<S_MissionSquad *>(g_portSquad);
S_MultiplayerSettings *g_mpStore = reinterpret_cast<S_MultiplayerSettings *>(g_portMp);
S_PlayMode *g_playStore = reinterpret_cast<S_PlayMode *>(g_playMode[1]);
S_HudOption *g_hudStore = reinterpret_cast<S_HudOption *>(g_hud[1]);
}  // namespace H
C_Campaign *&g_campaign = H::g_campaignStore;
S_MissionSquad *&g_missionSquad = H::g_squadStore;
S_MultiplayerSettings *&g_mpSettings = H::g_mpStore;
S_PlayMode *&g_playMode = H::g_playStore;
S_HudOption *&g_hudOption = H::g_hudStore;

using H::Call;
// (The constructors and destructors by their symbols: the classes' members are not built.)
#define SYMBOL(ID, MANGLED, BODY)                              \
    extern "C" void TC ID(void *self) __asm__("__ZN" MANGLED); \
    extern "C" void TC ID(void *self) { BODY; }
SYMBOL(Symbol1, "10C_GameMenuC1Ev", H::MakeMenu(self))
SYMBOL(Symbol2, "11C_InterfaceC1Ev", if (OriginalHas(0x0049a420)) H::MakeUi(self))
SYMBOL(Symbol3, "11C_InterfaceD1Ev", if (OriginalHas(0x0049a750)) H::EndUi(self))
SYMBOL(Symbol4, "17C_FirstPersonViewC1Ev", H::MakeView(self))
SYMBOL(Symbol5, "17C_FirstPersonViewD1Ev", H::EndView(self))
SYMBOL(Symbol6, "13C_CheckpointsD1Ev", H::EndCheckpoints(self))
SYMBOL(Symbol7, "15C_QuickMessagesC1Ev", (void)self)
SYMBOL(Symbol8, "15C_QuickMessagesD1Ev", Call<void>("quick Done"); (void)self)

C_Actor *C_ActorsModule::GetActor(int i) const { return static_cast<C_Actor *>(H::ById(i)); }
C_Actor *C_ActorsModule::GetActorById(int i) const { return static_cast<C_Actor *>(H::ById(i)); }
C_Actor *C_ActorsModule::FindRandomSpawnPoint(int kind, int team) const { return static_cast<C_Actor *>(H::RandomSpawnPoint(kind, team)); }
C_Actor *C_ActorsModule::FindSpawnPoint(int a) const { return static_cast<C_Actor *>(H::SpawnPoint("actors FindSpawnPoint", a)); }
void C_ActorsModule::DestroyActor(C_Actor *a, bool now) { Call<void, const void *, bool>("actors DestroyActor", a, now); }
uint32_t C_BitStream::ReadBits(int bits) { return H::ReadBits(bits); }
void C_BitStream::WriteBits(uint32_t value, int bits) { Call<void>("stream WriteBits", int(value), bits); }
bool C_CameraModule::GetCameraDir(int index, S_vector4 *dir) { return H::CameraDir(index, &dir->x); }
void C_CameraModule::SetSpecialMode(int mode, bool on, I3D_frame *target) { H::Special(mode, on, uint32_t(reinterpret_cast<uintptr_t>(target))); }
void C_CameraModule::SetSpecialMode(int mode, bool on, int value) { H::Special(mode, on, uint32_t(value)); }
C_CameraModule *GetCameraModule() { return reinterpret_cast<C_CameraModule *>(H::g_module[1][H::MOD_CAMERA]); }
int C_Campaign::CountMissions(int a) { return Call<int>("campaign CountMissions", a); }
int C_Campaign::GetMissionNumber(int a) { return H::MissionNumber(a); }
void C_Checkpoints::Clear() { Call<void>("checkpoints Clear"); }
void C_Checkpoints::ResetState() { Call<void>("checkpoints ResetState"); }
S_CollisionVolume *C_CollisionWorld::RayTest(const S_vector &f, const S_vector &d, S_vector *a, S_vector *b, uint32_t x, uint32_t t) const
{
    return static_cast<S_CollisionVolume *>(const_cast<void *>(H::RayTest(&f.x, &d.x, a, b, x, t)));
}
S_CollisionVolume *CollisionSphereTestDistance(const S_vector &f, const S_vector &d, float r, float &dist, S_vector *a, S_vector *b, uint32_t x, uint32_t t)
{
    return static_cast<S_CollisionVolume *>(const_cast<void *>(H::SphereTest(&f.x, &d.x, r, &dist, a, b, x, t)));
}
void C_CollisionWorld::ReleaseEmptyCells() { Call<void>("collision ReleaseEmptyCells"); }
void C_CollisionWorld::Unload(bool a) { Call<void>("collision Unload", a); }
bool C_CommandProcessor::Execute(const char *c) { return Call<bool>("commands Execute", c); }
void C_Console::AddLine(const char *t) { Call<void>("console AddLine", t); }
char *C_Console::PopCommand() { return H::PopCommand(); }
C_Console *GetConsole() { return reinterpret_cast<C_Console *>(H::g_console); }
C_CommandProcessor *GetCommandProcessor() { return reinterpret_cast<C_CommandProcessor *>(H::g_console); }
void C_FirstPersonView::Init() { Call<void>("view Init"); }
void C_FirstPersonView::Done() { Call<void>("view Done"); }
void C_FirstPersonView::Update(int dt) { Call<void>("view Update", dt); }
void C_FirstPersonView::Show(bool on) { H::ShowView(this, on); }
void C_FirstPersonView::ShowBinoculars(bool on) { Call<void>("view ShowBinoculars", on); }
bool C_GameApp::HasQuickSave() { return Call<bool>("app HasQuickSave"); }
void C_GameApp::PostCommand(int c, intptr_t a, intptr_t b, bool f) { Call<void>("app PostCommand", c, int(a), int(b), f); }
void C_GameApp::SendGameMessage(int t, int to, intptr_t a, int b, bool r) { H::SendMessage(t, to, a, b, r); }
C_GameApp *GetGameApp() { return reinterpret_cast<C_GameApp *>(H::g_portApp); }
C_GEffectsModule *GetGEffects() { return reinterpret_cast<C_GEffectsModule *>(H::g_module[1][H::MOD_EFFECTS]); }
C_SoundModule *GetSoundModule() { return reinterpret_cast<C_SoundModule *>(H::g_module[1][H::MOD_SOUND]); }
void C_SoundModule::CrossfadeMusic(int a, int b, int c) { H::Crossfade(a, b, c); }
S_SquadSoldier *C_GameProfile::FindSoldierState(int i) { return static_cast<S_SquadSoldier *>(H::FindState(i)); }
C_PlayerOptions *C_GameProfile::GetDetailSettings() { return reinterpret_cast<C_PlayerOptions *>(H::g_options[1]); }
int C_GameProfile::GetDifficulty() const { return H::g_w.difficulty; }
bool C_GameProfile::IsCooperativeGame() const { return H::g_w.coop; }
bool C_PlayerOptions::IsEnabled(int option) const { return Call<bool>("options IsEnabled", option); }
C_str C_GameTexts::Get(int id) const { return Call<void>("texts Get", id), C_str(H::TextOf(id).c_str()); }
void C_Human::AddExperience(int a) { Call<void, const void *, int>("human AddExperience", this, a); }
int C_Human::GetControllerType() const { return H::O_ControllerType(const_cast<C_Human *>(this)); }
uint32_t C_Human::GetEnvironmentFlags() const { return H::O_Env(const_cast<C_Human *>(this)); }
void C_Human::GetSoldierState(S_SoldierState &s) const { Call<void, const void *, const void *>("human GetSoldierState", this, &s); }
int C_Human::GetTeam(bool p) const { return H::O_HumanTeam(const_cast<C_Human *>(this), p); }
void C_Human::HandlePlayerInput(float *a, float *b) { Call<void, const void *, const void *, const void *>("human HandlePlayerInput", this, a, b); }
bool C_Human::IsInPlay() const { return H::O_InPlay(const_cast<C_Human *>(this)); }
bool C_Human::IsSpectating() const { return H::O_HumanSpectating(const_cast<C_Human *>(this)); }
void C_Human::Respawn(const S_vector4 &p, const S_vector4 &d, S_SoldierState *s, const int *t) { H::O_Respawn(this, &p.x, &d.x, s, t); }
void C_HumanMovement::OnFrozen(bool on) { H::O_OnFrozen(this, on); }
// (The server has no interface: what its own code does not call is not logged on the port's side either.)
bool UiHas(uint32_t at) { return OriginalHas(at); }
void C_Interface::AddMessage(const S_vector &c, const char *t) { if (UiHas(0x0049d2e0)) Call<void, const S_vector *, const char *>("ui AddMessage", &c, t); }
bool C_Interface::Init() { return !UiHas(0x0049a940) ? false : Call<bool>("ui Init"); }
bool C_Interface::Done() { return !UiHas(0x0049b1b0) ? false : Call<bool>("ui Done"); }
void C_Interface::FilterInput(float *a, float *b) { if (UiHas(0x0049fc10)) Call<void, const void *, const void *>("ui FilterInput", a, b); }
void C_Interface::HandleInput(float *a, float *b) { if (UiHas(0x0049c3c0)) Call<void, const void *, const void *>("ui HandleInput", a, b); }
C_Human *C_Interface::GetShownSquadMember() const { return static_cast<C_Human *>(H::HumanPtr(H::g_w.shownMember)); }
bool C_Interface::IsCapturingInput() const { return H::g_w.capturing; }
bool C_Interface::IsRespawnScreenShown() const { return H::g_w.respawnScreen; }
void C_Interface::SetObjectiveIcon(int a, int b) { if (UiHas(0x0049f0c0)) Call<void>("ui SetObjectiveIcon", a, b); }
void C_Interface::SetScreen(int a) { if (UiHas(0x0049f250)) Call<void>("ui SetScreen", a); }
void C_Interface::ShowCountdown(int a, int b) { if (UiHas(0x0049de10)) Call<void>("ui ShowCountdown", a, b); }
void C_Interface::ShowMessage(int a) { if (UiHas(0x0049de30)) Call<void>("ui ShowMessage", a); }
void C_Interface::ShowRespawnScreen(bool a) { if (UiHas(0x0049f040)) Call<void>("ui ShowRespawnScreen", a); }
void C_Interface::ShowRoundResult(int a, int b, int c) { if (UiHas(0x0049ddf0)) Call<void>("ui ShowRoundResult", a, b, c); }
void C_Interface::ShowScores(bool a) { if (UiHas(0x0049f020)) Call<void>("ui ShowScores", a); }
void C_Interface::ShowSquadMember(C_Human *h) { if (UiHas(0x0049f100)) Call<void, const void *>("ui ShowSquadMember", h); }
void C_Interface::ShowTimer(int a, int b) { if (UiHas(0x0049de50)) Call<void>("ui ShowTimer", a, b); }
void C_Interface::Update(int dt) { if (UiHas(0x0049bd50)) Call<void>("ui Update", dt); }
void C_LoaderScreen::Finish() { Call<void>("loader Finish"); }
void C_LoaderScreen::SetProgress(int a, float b) { Call<void>("loader SetProgress", a, b); }
void C_MPZone::EnableForSide(int a) { Call<void, const void *, int>("zone EnableForSide", this, a); }
bool C_MPZone::PickSpawnPosition(S_vector4 *p, S_vector4 *d, bool r) { return H::PickSpawn(this, &p->x, &d->x, r); }
// (campaign.cpp's and game_menu.cpp's; the original's run as they are.)
S_MissionObjective *C_MissionDef::GetObjective(int i) const { return i >= 0 && i < int(m_objectives.size()) ? m_objectives[size_t(i)] : nullptr; }
bool C_MissionDef::AreObjectivesDecided() const
{
    if (AreObjectivesInactive())
        return false;
    for (const S_MissionObjective *objective : m_objectives)
        if (objective->status == OBJECTIVE_OPEN)
            return false;
    return true;
}
void C_NetGame::AddScore(int a, int b) { Call<void>("net AddScore", a, b); }
void C_NetGame::AddTeamScore(int a, float b) { Call<void>("net AddTeamScore", a, b); }
void C_NetGame::ApplyPendingTeams() { Call<void>("net ApplyPendingTeams"); }
void C_NetGame::BalanceTeams(int a, int b) { Call<void>("net BalanceTeams", a, b); }
void C_NetGame::Close(bool a) { Call<void>("net Close", a); }
bool C_NetGame::Command(int a, const char *b, int c) { return Call<bool>("net Command", a, b, c); }
void C_NetGame::CountTeamPlayers(int *a, int *b) { H::CountTeams("net CountTeamPlayers", a, b); }
void C_NetGame::CountTeams(int *a, int *b, bool c, bool d) { H::CountBoth(a, b, c, d); }
void C_NetGame::FlipSessionParity() { Call<void>("net FlipSessionParity"); }
int C_NetGame::GetBestScore() { return H::g_w.bestScore; }
int C_NetGame::GetConnectionState() { return H::g_w.connectionState; }
C_Human *C_NetGame::GetLocalHuman() { return static_cast<C_Human *>(H::HumanPtr(H::g_w.localHuman)); }
C_Human *C_NetGame::GetPlayerHuman(int s) { return static_cast<C_Human *>(H::O_PlayerHuman(nullptr, s)); }
bool C_NetGame::IsPlayerSpectating(int id) { return H::PlayerSpectating(id); }
bool C_NetGame::IsTeamAlive(int t) { return H::O_TeamAlive(nullptr, t); }
S_NetPlayerState *C_NetGame::LockPlayers() { return H::Log("net LockPlayers"), reinterpret_cast<S_NetPlayerState *>(H::g_player[1]); }
void C_NetGame::UnlockPlayers() { Call<void>("net UnlockPlayers"); }
void C_NetGame::Process(int a, bool b) { Call<void>("net Process", a, b); }
void C_NetGame::ResetReplication(bool a) { Call<void>("net ResetReplication", a); }
void C_NetGame::ResetScores() { Call<void>("net ResetScores"); }
void C_NetGame::SendScores() { Call<void>("net SendScores"); }
void C_NetGame::SetPlayerTeam(int a, int b, bool c) { Call<void>("net SetPlayerTeam", a, b, c); }
void C_NetGame::UpdateVoiceTeam() { Call<void>("net UpdateVoiceTeam"); }
void C_NetGame::UpdateVote(int dt) { Call<void>("net UpdateVote", dt); }
void C_ParticlesModule::Update(int dt) { Call<void>("particles Update", dt); }
void C_QuickMessages::Init(const char *m) { Call<void>("quick Init", m); }
void C_QuickMessages::Done() { Call<void>("quick Done"); }
void C_QuickMessages::Update(int dt) { Call<void>("quick Update", dt); }
void C_ScriptModule::EndCutscene() { Call<void>("script EndCutscene"); }
void C_ScriptModule::SetPauseSoundsPaused(bool p) { Call<void>("script SetPauseSoundsPaused", p); }
void C_SpawnPoint::Spawn(int slot, S_SoldierState *s, int *t) { Call<void, int, const void *, const void *>("spawnPoint Spawn", slot, s, t); }
void C_StainManager::Init(int a) { Call<void>("stains Init", a); }
void C_StainManager::Done() { Call<void>("stains Done"); }
C_Human *C_Team::GetActivePlayer() const { return static_cast<C_Human *>(H::HumanPtr(H::g_w.activePlayer)); }
C_Human *C_Team::GetSelectedMember() const { return static_cast<C_Human *>(H::HumanPtr(H::g_w.selected)); }
void C_Team::SelectMember(C_Human *h) { Call<void, const void *>("team SelectMember", h); }
void C_Team::SetWatchedHuman(C_Human *h) { Call<void, const void *>("team SetWatchedHuman", h); }
C_Human *C_TeamBase::GetMember(int i) const { return static_cast<C_Human *>(H::HumanPtr(H::g_w.member[i & 3])); }
int C_TeamBase::GetMemberCount() const { return H::g_w.members; }
void C_TemporaryActorsList::DestroyMinesOf(C_Human *h) { Call<void, const void *>("temporary DestroyMinesOf", h); }
int C_game::LoadMission(const char *name, C_MissionDef *mission) { return H::LoadMission(name, mission); }
void C_game::RestartMission(bool a) { Call<void>("game RestartMission", a); }
void ClearCarSurfaces() { Call<void>("ClearCarSurfaces"); }
void FreeTyres() { Call<void>("FreeTyres"); }
bool LoadTyres() { return Call<bool>("LoadTyres"); }
bool InitCarSurfaces() { return Call<bool>("InitCarSurfaces"); }
bool InitCarEffects() { return Call<bool>("InitCarEffects"); }
bool LoadMaterialTables() { return Call<bool>("LoadMaterialTables"); }
void FreeCarEffectEmitters() { if (OriginalHas(0x004ed0c0)) Call<void>("FreeCarEffectEmitters"); }
void UpdateCarEffectEmitters(int dt) { Call<void>("UpdateCarEffectEmitters", dt); }
void ClearSpeechSlots() { Call<void>("ClearSpeechSlots"); }
void FreeSpeechSlots() { Call<void>("FreeSpeechSlots"); }
void PauseSpeechSlots(bool p) { Call<void>("PauseSpeechSlots", p); }
void RefreshSpeechSlotFrames() { Call<void>("RefreshSpeechSlotFrames"); }
void UpdateSpeechSlots(int dt) { Call<void>("UpdateSpeechSlots", dt); }
void PauseAirAttackSounds(bool p) { Call<void>("PauseAirAttackSounds", p); }
void ClearSoldierItems(S_SquadSoldier *s) { Call<void, const void *>("ClearSoldierItems", s); }
void MergeSoldierItems(S_SquadSoldier *s) { Call<void, const void *>("MergeSoldierItems", s); }
void UpdateSoldierLoad(S_SquadSoldier *s) { Call<void, const void *>("UpdateSoldierLoad", s); }
void FreeAllFrameData(I3D_scene *s) { Call<void, const void *>("FreeAllFrameData", s); }
void ModuleManager::BroadcastFreeMissionData(bool s) { Call<void>("modules FreeMissionData", s); }
void ModuleManager::BroadcastStartMission(bool s) { Call<void>("modules StartMission", s); }
void ModuleManager::BroadcastStopMission(bool s) { Call<void>("modules StopMission", s); }
void ModuleManager::BroadcastTick(int dt) { Call<void>("modules Tick", dt); }
void ModuleManager::BroadcastUpdate(int dt) { Call<void>("modules Update", dt); }
C_MpMap *S_MultiplayerSettings::GetCurrentMap() { return reinterpret_cast<C_MpMap *>(H::g_map[1]); }
bool S_MultiplayerSettings::SelectMap(const char *n) { return Call<bool>("settings SelectMap", n); }
void TimedEvents_Update(int dt, bool all) { Call<void>("TimedEvents_Update", dt, all); }

namespace H {

// ---- each side's world ----
void PutVector(void *b, uint32_t at, int side, void *first, int count, uint32_t elem = 4)
{
    uint8_t *f = static_cast<uint8_t *>(first), *l = f + elem * uint32_t(count);
    const uint32_t from = side ? at : at + 4;   // (MSVC 6's: the allocator first)
    Put<uint8_t *>(b, from, f);
    Put<uint8_t *>(b, from + 4, l);
    Put<uint8_t *>(b, from + 8, l);
}

// The game's fields: the world's name, the original's offset, the type, the port's member.
#define GAME_FIELDS(X)                                      \
    X(state, 0x04, int, m_state)                            \
    X(pendingState, 0x08, int, m_pendingState)              \
    X(hasQuickSave, 0x0C, bool, m_hasQuickSave)             \
    X(savesUsed, 0x10, int, m_savesUsed)                    \
    X(missionLoaded, 0x14, bool, m_missionLoaded)           \
    X(mode, 0x1C, int, m_mode)                              \
    X(fadeTime, 0x20, int, m_fadeTime)                      \
    X(endDelay, 0x24, int, m_endDelay)                      \
    X(missionTime, 0x28, uint32_t, m_missionTime)           \
    X(time, 0x2C, uint32_t, m_time)                         \
    X(roundTime, 0x30, int, m_roundTime)                    \
    X(uniformDisguise, 0x34, bool, m_uniformDisguise)       \
    X(noTeamDamage, 0x35, bool, m_noTeamDamage)             \
    X(tacticalMode, 0x36, bool, m_tacticalMode)             \
    X(inputDelay, 0x38, int, m_inputDelay)                  \
    X(campaignMissionNumber, 0x3C, int, m_campaignMissionNumber) \
    X(signalPistolFired, 0x40, bool, m_signalPistolFired)   \
    X(paused, 0x64, bool, m_paused)                         \
    X(playerInputEnabled, 0x6E, bool, m_playerInputEnabled) \
    X(missionFailed, 0x6F, bool, m_missionFailed)           \
    X(vipChosen, 0x70, bool, m_vipChosen)                   \
    X(hasVipObjective, 0x71, bool, m_hasVipObjective)       \
    X(round, 0x74, int, m_round)                            \
    X(vipSlot, 0x78, int, m_vipSlot)                        \
    X(respawnWaveTime, 0x7C, int, m_respawnWaveTime)        \
    X(inRestrictedArea, 0x80, bool, m_inRestrictedArea)     \
    X(teamLivesUsed, 0x84, int, m_teamLivesUsed)            \
    X(roundState, 0x88, int, m_roundState)                  \
    X(roundStateTime, 0x8C, uint32_t, m_roundStateTime)     \
    X(respawnRequest, 0x90, int, m_respawnRequest)          \
    X(unknown94, 0x94, bool, m_unknown94)                   \
    X(playAvi, 0xB0, bool, m_playAvi)                       \
    X(spectatedSlot, 0xB4, int, m_spectatedSlot)            \
    X(cameraMode, 0xB8, int, m_cameraMode)                  \
    X(music, 0xC8, int, m_music)                            \
    X(alarmMusic, 0xCC, int, m_alarmMusic)                  \
    X(musicTimer, 0xD0, int, m_musicTimer)                  \
    X(alarmCount, 0xD4, int, m_alarmCount)

const uint32_t ORIG_TIMERS[4] = {0x008ae6e4, 0x008ae6e8, 0x008ae698, 0x008ae6e0};
void SetGameFields(int side)
{
    if (side) {
        C_game *p = PG();
#define SET_PORT(name, at, type, member) p->member = g_w.name;
        GAME_FIELDS(SET_PORT)
#undef SET_PORT
        p->m_mission = g_w.hasMission ? reinterpret_cast<C_MissionDef *>(g_portMission) : nullptr;
        p->m_missionName = "Mission";
        p->m_interface->m_flags = g_w.uiActive ? INTERFACE_ACTIVE : 0;
        p->m_firstPersonView->m_on = g_w.fpvOn;
        p->m_firstPersonView->m_binoculars = g_w.binoculars;
    } else {
#define SET_ORIG(name, at, type, member) Put<type>(g_origGame, at, g_w.name);
        GAME_FIELDS(SET_ORIG)
#undef SET_ORIG
        Put<void *>(g_origGame, 0xA8, g_w.hasMission ? static_cast<void *>(g_origMission) : nullptr);
        OAssign(g_origGame + 0x6A, "Mission");
        Put<bool>(At<void *>(g_origGame, 0x5C), 0x58, g_w.fpvOn);
        Put<bool>(At<void *>(g_origGame, 0x5C), 0x59, g_w.binoculars);
    }
    for (int i = 0; i < 4; ++i)
        (side ? *RoundTimer(i) : *OriginalAt<int *>(ORIG_TIMERS[i])) = g_w.timers[i];
}
void *MakeSoldier(int side, int team, int spawnZone, int uniform, int present, bool deployed)
{
    if (side) {
        auto *s = new S_SquadSoldier();
        s->team = team;
        s->spawnZone = spawnZone;
        s->uniform.typeId = int16_t(uniform);
        s->uniform.present = decltype(s->uniform.present)(present);
        s->deployed = deployed;
        return s;
    }
    void *s = std::calloc(1, 0xAC);
    Put<int>(s, 0x40, team);
    Put<int>(s, 0x04, spawnZone);
    Put<int16_t>(s, 0x54, int16_t(uniform));
    Put<int16_t>(s, 0x56, int16_t(present));
    Put<bool>(s, 0x44, deployed);
    return s;
}
std::string SoldierText(int side, const void *p)
{
    char t[120];
    if (side) {
        const auto *s = static_cast<const S_SquadSoldier *>(p);
        std::snprintf(t, sizeof t, " [zone %d spectating %d vip %d team %d uniform %d %d]", s->spawnZone, s->spectating, s->vip, s->team,
                      s->uniform.typeId, int(s->uniform.present));
    } else
        std::snprintf(t, sizeof t, " [zone %d spectating %d vip %d team %d uniform %d %d]", At<int>(p, 4), At<bool>(p, 8), At<bool>(p, 9),
                      At<int>(p, 0x40), At<int16_t>(p, 0x54), At<int16_t>(p, 0x56));
    return t;
}
void SetActorBase(int side, void *a, int type, int netId, const float *pos, const float *dir, void *frame)
{
    *static_cast<void ***>(a) = g_vtHuman[side];
    if (side) {
        auto *p = static_cast<C_Actor *>(a);
        p->m_type = E_ActorType(type);
        p->m_netId = netId;
        p->m_frame = static_cast<I3D_frame *>(frame);
        if (pos)
            std::memcpy(&p->m_position, pos, 16);
        if (dir)
            std::memcpy(&p->m_direction, dir, 16);
    } else {
        Put<int>(a, 0x18, type);
        Put<int>(a, 0x10, netId);
        Put<void *>(a, 0x20, frame);
        if (pos)
            std::memcpy(static_cast<uint8_t *>(a) + 0x30, pos, 16);
        if (dir)
            std::memcpy(static_cast<uint8_t *>(a) + 0x40, dir, 16);
    }
}
std::vector<S_SquadSoldier *> &PortSquad() { return reinterpret_cast<S_MissionSquad *>(g_portSquad)->states; }
int SquadSize(int side) { return side ? int(PortSquad().size()) : (At<int>(g_origSquad, 12) - At<int>(g_origSquad, 8)) / 4; }

void SetWorld(int side)
{
    const S_World &w = g_w;
    g_gameRole = w.role;
    *OriginalAt<uint32_t *>(0x00982100) = w.role;
    g_localPlayerSlot = w.localSlot;
    *OriginalAt<int *>(0x00982104) = w.localSlot;
    SetGameFields(side);
    // The mission.
    for (int i = 0; i < OBJECTIVES; ++i) {
        uint8_t *o = g_objective[side][i];
        const auto &from = w.objective[i];
        std::memset(o, 0, sizeof g_objective[side][i]);
        if (side) {
            auto *p = reinterpret_cast<S_MpObjective *>(o);
            p->status = from.status;
            p->team = from.team;
            p->points = from.points;
            p->type = from.type;
            p->vipUniform = from.uniform;
            p->bonus = from.bonus;
            p->rewarded = from.rewarded;
        } else {
            Put<int>(o, 0x10, from.status);
            Put<int>(o, 0x18, from.team);
            Put<int>(o, 0x24, from.points);
            Put<int>(o, 0x28, from.type);
            Put<int>(o, 0x2C, from.uniform);
            Put<bool>(o, 0x14, from.bonus);
            Put<bool>(o, 0x15, from.rewarded);
        }
        g_objectivePtr[side][i] = o;
    }
    if (side) {
        auto *m = reinterpret_cast<C_MpMissionDef *>(g_portMission);
        PutVector(g_portMission, OFS(C_MissionDef, m_objectives), 1, g_objectivePtr[1], w.objectives);
        m->m_name = "Africa1";
        m->m_balanceAllied = w.balance[0];
        m->m_balanceAxis = w.balance[1];
        reinterpret_cast<C_Campaign *>(g_portCampaign)->m_current = w.campaign;
        reinterpret_cast<C_MpMap *>(g_map[1])->directory = "MpMap";
        g_playStore->singleMission = w.singleMission;
        g_hudStore->shown = w.hud;
        reinterpret_cast<C_PlayerOptions *>(g_options[1])->voiceChat = w.voice;
        reinterpret_cast<C_ScriptModule *>(&g_scriptModule)->m_cutsceneRunning = w.cutscene;
    } else {
        PutVector(g_origMission, 0x30, 0, g_objectivePtr[0], w.objectives);
        OAssign(g_origMission + 0x24, "Africa1");
        Put<int>(g_origMission, 0x58, w.balance[0]);
        Put<int>(g_origMission, 0x5C, w.balance[1]);
        Put<int>(g_origCampaign, 0xE8, w.campaign);
        OAssign(g_map[0] + 5, "MpMap");
        Put<int>(g_playMode[0], 4, w.singleMission);
        g_hud[0][0] = w.hud;
        g_options[0][0x38] = w.voice;
        *OriginalAt<bool *>(0x0086933c) = w.cutscene;
        *OriginalAt<void **>(0x008aea10) = g_origCampaign;
        *OriginalAt<void **>(0x008aea18) = g_hud[0];
        *OriginalAt<void **>(0x008aea20) = g_origSquad;
        *OriginalAt<void **>(0x008aea30) = g_origMp;
        *OriginalAt<void **>(0x008aea34) = g_playMode[0];
    }
    // The settings.
    auto *mp = reinterpret_cast<S_MultiplayerSettings *>(g_portMp);
#define MP_FIELDS(X)                                                                                                             \
    X(0x224, gameType) X(0x22C, pointLimit) X(0x230, roundLimit) X(0x234, roundCount) X(0x238, warmup) X(0x23C, respawnTime)     \
    X(0x240, allowRespawn) X(0x248, autoTeamBalance) X(0x270, coopLives) X(0x278, spawnOnStart) X(0x27C, teamLives)
#define X(at, name)                 \
    if (side)                       \
        mp->name = w.name;          \
    else                            \
        Put<int>(g_origMp, at, w.name);
    MP_FIELDS(X)
#undef X
    side ? void(mp->dedicated = w.dedicated) : Put<bool>(g_origMp, 0x170, w.dedicated);
    // The humans (their controllers and movements), the zones, the other actors, the spawn points.
    for (int i = 0; i < HUMANS; ++i) {
        const S_HumanWorld &h = w.human[i];
        uint8_t *c = g_controller[side][i];
        *reinterpret_cast<void ***>(c) = g_vtController[side];
        const float zero[4] = {0, 0, 0, 0};
        if (side) {
            auto *p = reinterpret_cast<C_Human *>(g_portHuman[i]);
            SetActorBase(1, p, ACTOR_HUMAN, h.netId, zero, zero, FrameAt(i));
            p->m_stats[STAT_HEALTH] = h.health;
            p->m_controller = i == BARE ? nullptr : reinterpret_cast<C_HumanController *>(c);
            p->m_deadTime = h.deadTime;
            p->m_role = E_HumanRole(h.role);
            p->m_profileIndex = h.profileIndex;
            p->m_body.movement = reinterpret_cast<C_HumanMovement *>(g_portMovement[i]);
            p->m_body.movement->m_detached = h.detached;
            reinterpret_cast<C_HumanController *>(c)->m_moveFlags = h.moveFlags;
            // (Player's and remote's: the flag of the kind given.)
            reinterpret_cast<C_PlayerController *>(c)->m_vip = false;
            reinterpret_cast<C_RemoteController *>(c)->m_vip = false;
        } else {
            uint8_t *p = g_origHuman[i];
            SetActorBase(0, p, ACTOR_HUMAN, h.netId, zero, zero, FrameAt(i));
            Put<int>(p, 0xEC, h.health);
            Put<void *>(p, 0xB0, i == BARE ? nullptr : c);
            Put<int>(p, 0x204, h.deadTime);
            Put<int>(p, 0x19C, h.role);
            Put<int>(p, 0x170, h.profileIndex);
            Put<void *>(p, 0xA0, g_origMovement[i]);
            Put<bool>(g_origMovement[i], 0xDC4, h.detached);
            Put<void *>(g_origMovement[i], 0x258, p);
            Put<uint32_t>(c, 0x50, h.moveFlags);
            Put<bool>(c, 0x550, false);
            Put<bool>(c, 0x2C0, false);
        }
    }
    for (int i = 0; i < ZONES; ++i) {
        const S_ZoneWorld &z = w.zone[i];
        void *p = side ? static_cast<void *>(g_portZone[i]) : static_cast<void *>(g_origZone[i]);
        SetActorBase(side, p, ACTOR_MP_ZONE, z.netId, z.pos, z.pos, z.frame < 0 ? nullptr : FrameAt(z.frame));
        if (side) {
            auto *q = static_cast<C_MPZone *>(p);
            q->m_number = z.number;
            q->m_team = z.team;
            q->m_objective = z.objective;
            q->m_spawnIndex = z.spawnIndex;
        } else {
            Put<int>(p, 0x90, z.number);
            Put<int>(p, 0x98, z.team);
            Put<int>(p, 0xA4, z.objective);
            Put<int>(p, 0x100, z.spawnIndex);
        }
    }
    for (int i = 0; i < OTHERS; ++i)
        SetActorBase(side, g_other[side][i], w.otherType[i], 900 + i, nullptr, nullptr, nullptr);
    for (int i = 0; i < SPAWNS; ++i)
        SetActorBase(side, g_spawn[side][i], ACTOR_SPAWN_POINT, 950 + i, w.spawn[i], w.spawn[i] + 4, nullptr);
    if (side)
        PutVector(&g_actorsModule, OFS(C_ActorsModule, m_actors), 1, g_origActorList, w.actors);
    else {
        for (int i = 0; i < w.actors; ++i)
            g_origActorList[i] = ActorPtr(w.actor[i]);
        *OriginalAt<void **>(0x0089b4c0) = w.actors ? g_origActorList : nullptr;
        *OriginalAt<void **>(0x0089b4c4) = w.actors ? g_origActorList + w.actors : nullptr;
    }
    for (int i = 0; i < FRAMES; ++i) {   // (the actor of a frame hit)
        Put<void *>(g_frameDatas[i], 0, i == 5 ? nullptr : ActorPtr(i < 2 ? i : i == 2 ? 200 : i == 3 ? 201 : 100));
        Put<void *>(g_arena.frames[i], 0xEC, i == 4 ? nullptr : g_frameDatas[i]);
    }
    // The network game.
    for (int i = 0; i < PLAYERS; ++i) {
        uint8_t *p = g_player[side][i];
        std::memset(p, 0, 0xC4);
        Put<int>(p, 0x00, w.player[i].connection);
        p[8] = w.player[i].named ? 'P' : 0;
        Put<void *>(p, 0x3C, HumanPtr(w.player[i].human));
        for (int k = 0; k < 9; ++k)
            Put<int>(p, uint32_t(0x40 + 4 * k), w.player[i].stat + k);
        Put<int>(p, 0x64, 77);
        Put<int>(p, 0x68, w.player[i].pendingTeam);
        Put<bool>(p, 0xA2, w.player[i].left);
        Put<int>(p, 0xB0, w.player[i].livesUsed);
    }
    if (side) {
        PutVector(&g_netGame, OFS(C_NetGame, m_players), 1, g_player[1], w.players, 0xC4);
        std::memcpy(g_netGame.m_teamScores, w.teamScore, 12);
        std::memcpy(g_netGame.m_teamWins, w.teamWins, 12);
    } else {
        PutVector(g_origPlayers, 0, 0, g_player[0], w.players, 0xC4);
        std::memcpy(OriginalAt<void *>(0x0097d4bc), w.teamScore, 12);
        std::memcpy(OriginalAt<void *>(0x0097d4c8), w.teamWins, 12);
    }
    // The teams.
    if (side) {
        C_Team *t = g_teamManager.GetPlayerTeam();
        *reinterpret_cast<void ***>(t) = g_vtTeam[1][0];
        t->m_watchedHuman = static_cast<C_Human *>(HumanPtr(w.watched));
        *reinterpret_cast<void ***>(g_teamManager.GetCoopTeam()) = g_vtTeam[1][1];
    } else {
        Put<void *>(g_origTeam[0], 0, g_vtTeam[0][0]);
        Put<void *>(g_origTeam[0], 0x58, HumanPtr(w.watched));
        Put<void *>(g_origTeam[1], 0, g_vtTeam[0][1]);
    }
    // The squad (its soldiers made anew: a network game's Stop deletes them).
    for (int i = 0; i < SOLDIERS; ++i)
        g_soldier[side][i] = i >= w.soldiers ? nullptr
                                             : Made(side, "soldier", MakeSoldier(side, 0, w.soldier[i].spawnZone, w.soldier[i].uniform,
                                                                                 w.soldier[i].uniformPresent, w.soldier[i].deployed));
    if (side) {
        PortSquad().clear();
        for (int i = 0; i < w.soldiers; ++i)
            PortSquad().push_back(static_cast<S_SquadSoldier *>(g_soldier[1][i]));
    } else {
        for (int i = 0; i < w.soldiers; ++i)
            g_origSoldiers[i] = g_soldier[0][i];
        PutVector(g_origSquad, 4, 0, g_origSoldiers, w.soldiers);
    }
    // The application, the modules, the graph.
    *reinterpret_cast<void ***>(g_otherState[side]) = g_vtState[side];
    void *state = w.appState == 0 ? GamePtr() : g_otherState[side];
    if (side) {
        auto *app = reinterpret_cast<C_GameApp *>(g_portApp);
        app->m_state = static_cast<C_GameState *>(state);
        app->m_pendingCommand = decltype(app->m_pendingCommand)(0);
        GetSoundModule()->m_musicTrack = w.soundMusic;
    } else {
        Put<void *>(g_origApp, 0x14, state);
        Put<int>(g_origApp, 0x04, 0);
    }
    for (int i = 0; i < 3; ++i)
        *reinterpret_cast<void ***>(g_module[side][i]) = g_vtModule[side][i];
    reinterpret_cast<S_IGraphInfo *>(g_graphInfo)->flags = w.graphFlags;
    Put<uint32_t>(g_graphInfo, 0x2C, w.graphFlags);
    std::memcpy(g_sceneBlock + 0x244, w.viewport, 16);
    g_commandsLeft = w.commands;
    // The tables Stop frees.
    if (side) {
        std::free(g_materials);
        std::free(g_carEffects);
        g_materials = static_cast<S_MaterialDef *>(std::malloc(8));
        g_carEffects = static_cast<S_CarEffectDef *>(std::malloc(8));
        g_materialCount = g_carEffectCount = 5;
    } else {
        for (uint32_t at : {0x0097b9b4u, 0x0097b9acu}) {
            std::free(*OriginalAt<void **>(at));
            *OriginalAt<void **>(at) = std::malloc(8);
        }
        *OriginalAt<int *>(0x0097b9b8) = *OriginalAt<int *>(0x0097b9b0) = 5;
    }
}

// ---- the random world ----
int Near(int limit) { return P(0.3) ? limit : P(0.5) ? limit + I(-2, 2) : I(0, 2 * std::max(limit, 1)); }
float Coordinate()
{
    return P(0.5) ? Pick({0.0f, 1.0f, -1.0f, 1e-5f, -1e-5f, 2.0f, 0.6f, 0.8f}) : F(-30, 30);
}
void RandomWorld()
{
    S_World &w = g_w;
    w.role = Pick({7u, 7u, 7u, 1u, 1u, 2u, 2u, 3u, 3u});
    const bool local = w.role == 7;
    w.gameType = P(0.02) ? 4 : I(0, 3);
    w.state = P(0.6) ? 1 : P(0.7) ? Pick({5, 6}) : I(0, 17);
    w.pendingState = I(0, 12);
    w.savesUsed = I(0, 5);
    w.mode = I(0, 2);
    w.fadeTime = P(0.6) ? 0 : P(0.5) ? I(1, 600) : Pick({200, 500, 199, 201, -5});
    w.endDelay = P(0.6) ? 0 : I(1, 1000);
    w.inputDelay = P(0.7) ? 0 : I(-2, 2500);
    w.campaignMissionNumber = I(-1, 30);
    w.round = I(0, 4);
    w.vipSlot = I(-1, PLAYERS - 1);
    w.teamLivesUsed = I(-3, 6);
    w.roundState = P(0.45) ? 0 : I(0, 4);
    w.respawnRequest = P(0.5) ? 0 : I(1, 3);
    w.spectatedSlot = P(0.4) ? -1 : I(0, 31);
    w.cameraMode = I(0, 2);
    w.music = I(-1, 3);
    w.alarmMusic = I(-1, 3);
    w.musicTimer = P(0.4) ? 0 : I(1, 5000);
    w.alarmCount = I(0, 3);
    w.warmup = I(0, 20);
    w.missionTime = P(0.1) ? 100u : P(0.3) ? uint32_t(std::max(0, w.warmup * 1000 + I(-1, 1) * Pick({0, 1, 100}))) : P(0.3) ? uint32_t(2500 + I(-1, 1)) : uint32_t(I(0, 60000));
    w.time = uint32_t(I(0, 90000));
    w.roundStateTime = P(0.6) ? w.missionTime - uint32_t(Pick({4000, 5000}) + I(-1, 1)) : uint32_t(I(0, 60000));
    for (bool *b : {&w.hasQuickSave, &w.missionLoaded, &w.uniformDisguise, &w.noTeamDamage, &w.tacticalMode, &w.signalPistolFired, &w.vipChosen,
                    &w.hasVipObjective, &w.inRestrictedArea, &w.unknown94, &w.voice, &w.hud, &w.cutscene, &w.fpvOn, &w.binoculars, &w.uiActive})
        *b = P(0.5);
    w.playerInputEnabled = P(0.8);
    for (bool *b : {&w.paused, &w.missionFailed, &w.playAvi, &w.capturing, &w.respawnScreen, &w.dedicated})
        *b = P(0.25);
    w.timers[0] = P(0.4) ? 999 : P(0.6) ? 900 + I(-2, 2) : I(0, 1200);   // (the ticks are 100 ms mostly)
    w.timers[1] = P(0.4) ? 4990 : P(0.6) ? 4900 + I(-2, 2) : I(0, 5200);
    w.timers[2] = P(0.4) ? 499 : P(0.6) ? 400 + I(-2, 2) : I(0, 600);
    w.timers[3] = I(0, 99);
    w.hasMission = !local || P(0.85);
    w.hasQuick = P(0.9);
    w.objectives = w.gameType == 2 ? I(1, OBJECTIVES) : I(0, OBJECTIVES);
    const int decided = I(0, 3);   // (mostly: any, none open, all complete, all inactive)
    const int team = I(0, 1);
    for (auto &o : w.objective) {
        o.status = decided == 0 ? I(0, 4) : decided == 1 ? I(1, 4) : decided == 2 ? 1 : P(0.9) ? 4 : I(0, 4);
        o.team = P(0.8) ? team : I(0, 1);
        o.points = I(0, 20);
        o.type = P(0.4) ? 1 : I(0, 3);
        o.uniform = I(-1, 300);
        o.bonus = P(0.5);
        o.rewarded = P(0.4);
    }
    w.campaign = P(0.5) ? 0 : I(0, 2);
    w.missionNumber = P(0.4) ? 0 : I(0, 9);
    w.difficulty = I(1, 4);
    w.singleMission = P(0.6) ? 0 : 1;
    w.coop = P(0.9) ? w.gameType == 3 : P(0.5);
    w.balance[0] = I(-1, 9);
    w.balance[1] = I(-1, 9);
    w.pointLimit = P(0.4) ? 0 : I(1, 9);
    w.roundLimit = P(0.4) ? 0 : I(1, 3);
    w.roundTime = P(0.3) ? w.roundLimit * 60000 + I(-1, 1) : P(0.3) ? 30000 + I(-1, 1) : I(0, 200000);
    w.roundCount = I(0, 5);
    w.respawnTime = I(0, 20);
    w.respawnWaveTime = P(0.5) ? (w.respawnTime + 1) * 1000 + I(-2, 2) : I(0, 30000);
    w.allowRespawn = P(0.5) ? 0 : I(1, 2);
    w.autoTeamBalance = I(0, 1);
    w.coopLives = P(0.2) ? -1 : I(0, 5);
    w.spawnOnStart = I(0, 1);
    w.teamLives = P(0.5) ? 0 : 1;
    w.players = I(0, PLAYERS);
    w.localSlot = I(0, PLAYERS - 1);
    w.localHuman = P(0.2) ? -1 : P(0.08) ? BARE : I(0, HUMANS - 2);
    w.bestScore = Near(w.pointLimit);
    w.axisPlayers = P(0.3) ? 0 : I(0, 6);
    w.alliedPlayers = P(0.3) ? 0 : I(0, 6);
    w.connectionState = P(0.4) ? 9 : I(0, 12);
    for (bool &a : w.teamAlive)
        a = P(0.6);
    for (float &s : w.teamScore)
        s = float(Near(w.pointLimit)) + Pick({0.0f, 0.5f, 0.99f});
    if (P(0.3))
        w.teamScore[1] = w.teamScore[0];
    for (int &n : w.teamWins)
        n = I(0, 5);
    for (auto &p : w.player) {
        p.connection = P(0.2) ? 0 : I(1, 12);
        p.human = P(0.25) ? -1 : I(0, HUMANS - 2);
        p.pendingTeam = I(0, 2);
        p.livesUsed = I(-1, 6);
        p.stat = I(1, 50);
        p.named = P(0.8);
        p.left = P(0.2);
    }
    for (int i = 0; i < HUMANS; ++i) {
        S_HumanWorld &h = w.human[i];
        h.health = P(0.3) ? I(-1, 0) : P(0.2) ? 1 : 1000;
        h.team = P(0.8) ? I(0, 1) : 2;
        h.controllerType = P(0.4) ? 1 : P(0.5) ? 7 : I(0, 8);
        h.deadTime = P(0.4) ? 3000 + I(0, 1) : I(0, 9000);
        h.role = P(0.8) ? 1 : I(0, 3);
        h.profileIndex = I(-1, 40);
        h.netId = i;
        h.moveFlags = (U32() & ~0x800u) | (P(0.6) ? 0x800u : 0u);
        h.env = (U32() & ~0x6000u) | (P(0.4) ? 0x2000u : 0u) | (P(0.4) ? 0x4000u : 0u);
        h.spectating = P(0.35);
        h.inPlay = P(0.8);
        h.detached = P(0.5);
        h.playerSpectating = P(0.2);
    }
    const int zoneTeam = P(0.4) ? I(0, 1) : -1;
    for (int i = 0; i < ZONES; ++i) {
        S_ZoneWorld &z = w.zone[i];
        z.number = P(0.5) ? i : I(0, 6);
        z.team = zoneTeam >= 0 ? zoneTeam : I(0, 2);
        z.objective = P(0.7) ? -1 : I(0, 3);
        z.spawnIndex = I(0, 9);
        z.netId = 60 + i;
        z.frame = P(0.2) ? -1 : I(10, 14);
        for (float &f : z.pos)
            f = Coordinate();
    }
    w.actors = P(0.1) ? 0 : P(0.5) ? I(1, 12) : I(30, ACTORS);
    for (int i = 0; i < ACTORS; ++i) {
        w.actor[i] = P(0.35) ? I(0, HUMANS - 2) : P(0.6) ? 100 + I(0, ZONES - 1) : P(0.5) ? 200 + I(0, OTHERS - 1) : -1;
        if (i >= 32 && w.actor[i] < 0)   // (past the players' slots there is always an actor)
            w.actor[i] = 100;
    }
    if (P(0.4))   // (one zone or none, for the team's only zone)
        for (int i = I(0, 3) + 1; i < w.actors; ++i)
            if (w.actor[i] >= 100 && w.actor[i] < 200)
                w.actor[i] = 200;
    w.otherType[0] = ACTOR_CAR;
    for (int i = 1; i < OTHERS; ++i)
        w.otherType[i] = Pick({1, 2, 5, 9, 12, int(ACTOR_SPAWN_POINT)});
    for (auto &s : w.spawn)
        for (float &f : s)
            f = Coordinate();
    w.members = I(0, 4);
    for (int &m : w.member)
        m = I(0, HUMANS - 2);
    w.selected = P(0.2) ? -1 : I(0, HUMANS - 2);
    w.activePlayer = P(0.4) ? -1 : I(0, HUMANS - 2);
    w.watched = P(0.3) ? -1 : I(0, HUMANS - 2);
    w.shownMember = P(0.3) ? -1 : I(0, HUMANS - 2);
    w.soldiers = I(local ? 0 : 1, SOLDIERS);
    for (auto &s : w.soldier) {
        s.deployed = P(0.7);
        s.spawnZone = P(0.4) ? -1 : I(0, 9);
        s.uniform = P(0.3) ? -1 : I(0, 300);
        s.uniformPresent = P(0.7) ? 1 : I(0, 2);
    }
    w.appState = P(0.65) ? 0 : I(1, 2);
    w.soundMusic = I(-1, 3);
    w.width = Pick({640, 800, 1024});
    w.height = Pick({480, 600, 768});
    const int view[4] = {P(0.85) ? 0 : 5, P(0.85) ? 0 : 7, P(0.85) ? w.width : 320, P(0.7) ? w.height : 200};
    std::memcpy(w.viewport, view, 16);
    w.graphFlags = U32();
    w.commands = I(0, 3);
}
// The frames: the humans' (0 .. 9), the zones' (10 .. 14), the lights (16 ..), the animated models (24 ..).
void RandomFrames(const S_vector &pos)
{
    static const char *const NAMES[] = {"zone a", "ZONE A", "zone b", "spawn", ""};
    static char names[8][16];
    for (int i = 0; i < FRAMES; ++i) {
        RandomFrame(i);
        uint8_t *f = g_arena.frames[i];
        Put<uint16_t>(f, 0xE4, uint16_t(I(1, 9)));
        Put<uint16_t>(f, 0xF8, uint16_t(P(0.8) ? 9 : I(1, 8)));
        Put<int>(f, 0x3F0, P(0.75) ? I(1, 4) : 0);
        Put<uint16_t>(f, 0xE6, 0);
        Put<void *>(f, 0xE8, nullptr);
        if (i >= 10 && i < 15 && P(0.9)) {
            std::strcpy(names[i - 10], Pick(NAMES));
            Put<const char *>(f, 0xE8, names[i - 10]);
        }
    }
    for (int i = 0; i < LIGHTS; ++i) {
        uint8_t *l = g_arena.frames[FIRST_LIGHT + i];
        Put<uint32_t>(l, 0xE0, (At<uint32_t>(l, 0xE0) & ~1u) | (P(0.85) ? 1u : 0u));
        Put<int>(l, 0x164, P(0.2) ? 1 : P(0.3) ? 2 : P(0.3) ? 3 : P(0.3) ? 4 : I(-1, 9));
        Put<uint32_t>(l, 0x160, (U32() & ~0x49u) | (P(0.6) ? 0x41u : uint32_t(Pick({0, 1, 8, 9, 0x40, 0x48}))));
        for (uint32_t k = 0; k < 3; ++k) {
            Put<float>(l, 0x1A0 + 4 * k, P(0.1) ? F(-1, 0) : F(0, 0.4f));
            const float p = (&pos.x)[k];
            Put<float>(l, 0x224 + 4 * k, P(0.25) ? p : P(0.2) ? p + Pick({1.0f, -1.0f, 1e-5f, -1e-5f}) : p + F(-6, 6));
            Put<float>(l, 0x230 + 4 * k, F(-1, 1));
            Put<float>(l, 0x244 + 4 * k, F(0.05f, 1.0f));
        }
        Put<float>(l, 0x174, P(0.3) ? 1.0f : F(0.5f, 15));
        const float outer = F(-1, 0.4f);
        Put<float>(l, 0x1D0, outer);
        Put<float>(l, 0x1D4, outer + F(0, 1));
        Put<float>(l, 0x1D8, F(0.5f, 3));
        g_lightList[i] = l;
    }
    Put<void *>(g_sector, 0x1A4, g_lightList);
    Put<int>(g_sector, 0x1AC, I(0, LIGHTS));
    for (int i = 0; i < VOLUMES; ++i) {
        Put<uint32_t>(g_volume[i], 0, (U32() & 0x00FFFF3F) | (P(0.75) ? 0x40u : P(0.5) ? 0x80u : 0u) | uint32_t(Pick({'M', 'L', 'K', 'A'})) << 24);
        Put<void *>(g_volume[i], 4, P(0.1) ? nullptr : FrameAt(I(0, 6)));
    }
}

// ---- the operations ----
#define OPS(X)                                                                                                                         \
    X(Start) X(Start2) X(Stop) X(FreeMission) X(ReleaseScene) X(EndMission) X(ApplyFade) X(OpenMenu) X(Render) X(Input) X(Input2)      \
    X(Input3) X(Input4) X(SetPaused) X(AddModel) X(AddModel2) X(RemoveModel) X(GetCamera) X(ShowView) X(IsView) X(ShowBinoculars)      \
    X(IsBinoculars) X(Print) X(PlayAvi) X(Lights) X(LightsBack) X(Music) X(Alarm) X(Intensity) X(Intensity2) X(Intensity3)             \
    X(Objective) X(Objective2) X(FreeObjective) X(EnableZone) X(SendTo) X(Tick) X(Tick2) X(Tick3) X(Update) X(Update2) X(Update3)      \
    X(Update4) X(Apply) X(Fail) X(Decide) X(Write) X(Read) X(RoundEnd) X(RoundEnd2) X(RoundEnd3) X(RoundEnd4) X(Announce) X(Vip)       \
    X(Warmup) X(NextRound) X(Areas) X(RoundOver) X(RespawnScreen) X(WarmupStarted) X(WarmupFinished) X(Closing) X(SetTime) X(TimeLeft) \
    X(WaveLeft) X(GetVip) X(Respawn) X(RespawnRequest) X(RespawnRequest2) X(RespawnRequest3) X(Joined) X(Joined2) X(Spawned) X(Left)   \
    X(CameraMode) X(Spectator) X(Spectator2) X(Spectator3) X(Blocked) X(FindZone) X(OnlyZone) X(Face) X(ChangeMap) X(NextMap)          \
    X(ObjectiveStatus) X(World)
enum E_Op {
#define X(n) OP_##n,
    OPS(X)
#undef X
        OP_COUNT
};
const char *const OP_NAMES[] = {
#define X(n) #n,
    OPS(X)
#undef X
};
struct S_Op {
    int kind;
    int a, b, slot, dt;
    bool on, on2, beside;   // (beside: FaceTargetZone from next to a zone)
    float v[8];
    float held[64], pressed[64];
    int team, zone, uniform;
    uint32_t rand;
    S_World world;
};
S_Op RandomOp()
{
    S_Op op{};
    op.kind = I(0, OP_COUNT - 1);
    if (P(0.15))
        op.kind = OP_World;
    op.a = I(0, 9);
    op.b = I(0, 4);
    op.slot = I(0, PLAYERS - 1);
    op.dt = P(0.5) ? 100 : I(0, 1100);
    op.on = P(0.5);
    op.on2 = P(0.5);
    for (float &f : op.v)
        f = Coordinate();
    op.beside = P(0.5);
    for (int i = 0; i < 64; ++i) {
        op.held[i] = P(0.2) ? F(0, 1) : 0.0f;
        op.pressed[i] = P(0.25) ? F(-1, 1) : 0.0f;
    }
    for (int key : {INPUT_QUICK_SAVE, INPUT_QUICK_LOAD, INPUT_MENU, INPUT_NEXT_PLAYER, INPUT_CAMERA_MODE, INPUT_TOGGLE_HUD})
        if (P(0.3))
            op.pressed[key] = 1.0f;
    op.team = I(0, 1);
    op.zone = I(0, 99);
    op.uniform = I(-1, 99);
    op.rand = U32();
    if (op.kind == OP_World) {
        RandomWorld();
        op.world = g_w;
    }
    return op;
}

template <class R, class... A> R O(uint32_t at, A... a) { return OriginalAt<R(TC *)(void *, A...)>(at)(g_origGame, a...); }
std::string Vec4Text(const float *v, bool w) { return VecText(V3(v)) + (w ? " " + FloatText(v[3]) : ""); }
void Run(int side, const S_Op &op)
{
    C_game *p = PG();
    const bool local = g_w.role == 7;
    const bool mission = side ? p->m_mission != nullptr : At<void *>(g_origGame, 0xA8) != nullptr;
    const bool squad = SquadSize(side) > 0;
    std::memcpy(g_held, op.held, sizeof g_held);
    std::memcpy(g_pressed, op.pressed, sizeof g_pressed);
    std::srand(op.rand);
    // (A network game has its mission; one of objectives some of them.)
    if (!local && !mission && op.kind != OP_Start && op.kind != OP_Start2)
        return Log("no mission");
#define BOTH(port, orig) (side ? (port) : (orig))
    switch (op.kind) {
    case OP_Start:
    case OP_Start2: {
        const bool given = op.kind == OP_Start && (local || op.on);
        const bool loaded = side ? p->m_missionLoaded : At<bool>(g_origGame, 0x14);
        if (!given && loaded && !local)
            return Log("the map's mission would be cleared");
        if (!given && loaded && (side ? !p->m_missionName.c_str()[0] : !At<void *>(g_origGame, 0x6A)))
            return Log("no name");
        if (op.on2)   // (not started already)
            side ? void(p->m_state = 0) : Put<int>(g_origGame, 4, 0);
        void *m = given ? MissionPtr() : nullptr;
        Log("result %d", BOTH(p->Start(m), (O<bool, void *>(0x00698c80, m))));
        break;
    }
    case OP_Stop:
        Log("result %d", BOTH(p->Stop(), O<bool>(0x00699250)));
        Log("tables %d %d %d %d", BOTH(int(g_materialCount), *OriginalAt<int *>(0x0097b9b8)), BOTH(int(g_carEffectCount), *OriginalAt<int *>(0x0097b9b0)),
            BOTH(g_materials != nullptr, *OriginalAt<void **>(0x0097b9b4) != nullptr), BOTH(g_carEffects != nullptr, *OriginalAt<void **>(0x0097b9ac) != nullptr));
        break;
    case OP_FreeMission: BOTH(p->FreeMission(), O<void>(0x0069a6a0)); break;
    case OP_ReleaseScene:
        BOTH(p->ReleaseScene(), O<void>(0x00699540));
        Log("scene %d", BOTH(p->m_scene != nullptr, At<void *>(g_origGame, 0x18) != nullptr));
        BOTH(p->ReleaseScene(), O<void>(0x00699540));   // (none now)
        side ? void(p->m_scene = reinterpret_cast<I3D_scene *>(g_sceneBlock)) : Put<void *>(g_origGame, 0x18, g_sceneBlock);
        break;
    case OP_EndMission: BOTH(p->EndMission(op.a), (O<void, int>(0x0069a7d0, op.a))); break;
    case OP_ApplyFade: BOTH(p->ApplyFade(), O<void>(0x0069b0e0)); break;
    case OP_OpenMenu: Log("result %s", Name(BOTH(static_cast<void *>(p->OpenGameMenu(op.a)), (O<void *, int>(0x0069e8f0, op.a)))).c_str()); break;
    case OP_Render: BOTH(p->Render(), O<void>(0x0069bb40)); break;
    case OP_Input:
    case OP_Input2:
    case OP_Input3:
    case OP_Input4: {
        float *held = op.a == 0 ? nullptr : g_held, *pressed = op.b == 0 ? nullptr : g_pressed;
        if (op.on) {   // (taken)
            side ? void(p->m_fadeTime = p->m_inputDelay = 0) : Put<int>(g_origGame, 0x20, 0);
            side ? void() : Put<int>(g_origGame, 0x38, 0);
        }
        Log("result %d", BOTH(p->HandleInput(held, pressed), (O<bool, float *, float *>(0x0069a830, held, pressed))));
        break;
    }
    case OP_SetPaused: BOTH(p->SetPaused(op.on), (O<void, bool>(0x0069bb80, op.on))); break;
    case OP_AddModel:
    case OP_AddModel2: {
        for (int k = 0; k < op.b; ++k) {
            I3D_frame *f = op.a == 9 ? nullptr : FrameAt(24 + (op.a + 3 * k) % 8);
            BOTH(p->AddAnimatedModel(f), (O<void, void *>(0x0069a5b0, f)));
        }
        if (op.on) {
            I3D_frame *f = FrameAt(24 + op.a % 8);
            BOTH(p->RemoveAnimatedModel(f), (O<void, void *>(0x0069a630, f)));
        }
        break;
    }
    case OP_RemoveModel: {
        I3D_frame *f = op.a == 9 ? nullptr : FrameAt(24 + op.a % 8);
        BOTH(p->RemoveAnimatedModel(f), (O<void, void *>(0x0069a630, f)));
        break;
    }
    case OP_GetCamera: Log("result %d", BOTH(static_cast<void *>(p->GetCameraModule()), O<void *>(0x0069a620)) == g_module[side][MOD_CAMERA]); break;
    case OP_ShowView: BOTH(p->ShowFirstPersonView(op.on), (O<void, bool>(0x0069a770, op.on))); break;
    case OP_IsView: Log("result %d", BOTH(p->IsFirstPersonView(), O<bool>(0x0069a780))); break;
    case OP_ShowBinoculars: BOTH(p->ShowBinocularsView(op.on), (O<void, bool>(0x0069a7a0, op.on))); break;
    case OP_IsBinoculars: Log("result %d", BOTH(p->IsBinocularsView(), O<bool>(0x0069a7b0))); break;
    case OP_Print: {
        const S_vector color = V3(op.v);
        using T = void(__cdecl *)(void *, const S_vector *, const char *, ...);
        side ? p->PrintMessage(color, "%d: %s %5x", op.a, "text", op.rand) : OriginalAt<T>(0x0069c240)(g_origGame, &color, "%d: %s %5x", op.a, "text", op.rand);
        break;
    }
    case OP_PlayAvi:
        BOTH(p->PlayAvi("movie.avi"), (O<void, const char *>(0x0069e8b0, "movie.avi")));
        Log("avi %s", BOTH(p->GetAviName(), O<const char *>(0x0069e8d0)));
        break;
    case OP_Lights:
    case OP_LightsBack: {
        const bool back = op.kind == OP_LightsBack;
        BOTH(p->SwitchStaticLights(back), (O<void, bool>(0x0069c2c0, back)));
        break;
    }
    case OP_Music: BOTH(p->RestoreMusic(op.on), (O<void, bool>(0x0069ec40, op.on))); break;
    case OP_Alarm: BOTH(p->SetAlarm(op.on), (O<void, bool>(0x0069ebf0, op.on))); break;
    case OP_Intensity:
    case OP_Intensity2:
    case OP_Intensity3: {
        static S_vector pos;
        pos = V3(op.v);
        auto *sector = reinterpret_cast<I3D_sector *>(op.a < 3 ? nullptr : g_sector);
        const float r = BOTH(p->GetLightIntensity(pos, sector, op.on), (O<float, const S_vector *, void *, bool>(0x0069eca0, &pos, sector, op.on)));
        Log("result %s", FloatText(r).c_str());
        break;
    }
    case OP_Objective:
    case OP_Objective2:
    case OP_FreeObjective:
    case OP_Apply: {
        int number = op.a - 1, status = op.b;
        if (!local)
            number = g_w.objectives ? 1 + op.a % g_w.objectives : 0;
        if (!local && (g_w.objectives == 0 && g_w.gameType == 2))
            return Log("no objectives");
        if (!mission && status == 3)
            status = 1;
        if (op.kind == OP_Apply)
            BOTH(p->ApplyObjectiveStatus(number, status), (O<void, int, int>(0x0069bf10, number, status)));
        else if (op.kind == OP_FreeObjective)
            BOTH(::SetObjectiveStatus(number, status), OriginalAt<void(__stdcall *)(int, int)>(0x006b6830)(number, status));
        else
            BOTH(p->SetObjectiveStatus(number, status), (O<void, int, int>(0x0069bd30, number, status)));
        break;
    }
    case OP_EnableZone: {
        const char *name = op.a < 4 ? "zone a" : op.a < 8 ? "zone B" : "";
        Log("result %d", BOTH(::EnableSpawnZone(name, op.b), OriginalAt<bool(__stdcall *)(const char *, int)>(0x0069f320)(name, op.b)));
        break;
    }
    case OP_SendTo: BOTH(C_game::SendToPlayers(op.a), (O<void, int>(0x00699560, op.a))); break;
    case OP_Tick:
    case OP_Tick2:
    case OP_Tick3: BOTH(p->Tick(op.dt), (O<void, int>(0x0069b1e0, op.dt))); break;
    case OP_Update:
    case OP_Update2:
    case OP_Update3:
    case OP_Update4:
        if (!local && !squad)
            return Log("no squad");
        BOTH(p->Update(op.dt), (O<void, int>(0x0069b500, op.dt)));
        break;
    case OP_Fail:
        if (mission)
            BOTH(p->FailMission(op.on), (O<void, bool>(0x0069c1a0, op.on)));
        break;
    case OP_Decide:
        if (mission)
            BOTH(p->DecideObjectives(op.team), (O<void, int>(0x006991c0, op.team)));
        break;
    case OP_Write:
        if (mission)
            BOTH(p->WriteObjectiveStates(reinterpret_cast<C_BitStream *>(g_held)), (O<void, void *>(0x00699480, g_held)));
        break;
    case OP_Read:
        if (mission)
            BOTH(p->ReadObjectiveStates(reinterpret_cast<C_BitStream *>(g_held)), (O<void, void *>(0x006994f0, g_held)));
        break;
    case OP_RoundEnd:
    case OP_RoundEnd2:
    case OP_RoundEnd3:
    case OP_RoundEnd4:
        if (op.on) {   // (checked; the cooperative game with nobody alive, no objective decided)
            (side ? *RoundTimer(0) : *OriginalAt<int *>(ORIG_TIMERS[0])) = 1000;
            side ? void(p->m_roundState = 0) : Put<int>(g_origGame, 0x88, 0);
            if (g_w.gameType == 3 && op.on2 && mission) {
                g_w.teamAlive[0] = g_w.teamAlive[1] = false;
                for (int i = 0; i < g_w.objectives; ++i)
                    side ? void(p->m_mission->m_objectives[size_t(i)]->status = 0) : Put<int>(g_objective[0][i], 0x10, 0);
            }
        }
        if (!local)
            BOTH(p->CheckRoundEnd(op.dt), (O<void, int>(0x00699e20, op.dt)));
        break;
    case OP_Announce: BOTH(p->AnnounceRoundEnd(op.team), (O<void, int>(0x00699630, op.team))); break;
    case OP_Vip:
        if (mission && (g_w.objectives || g_w.gameType != 2))
            BOTH(p->ChooseVip(), O<void>(0x00699950));
        break;
    case OP_Warmup:
        if (mission)
            BOTH(p->StartWarmup(), O<void>(0x00699b60));
        break;
    case OP_NextRound: BOTH(p->StartNextRound(), O<void>(0x00699a80)); break;
    case OP_Areas: BOTH(p->CheckPlayerAreas(op.dt), (O<void, int>(0x0069f1a0, op.dt))); break;
    case OP_RoundOver: BOTH(p->OnRoundOver(op.team), (O<void, int>(0x00699860, op.team))); break;
    case OP_RespawnScreen:
        if (squad)
            BOTH(p->OnRespawnScreen(op.on), (O<void, bool>(0x006998f0, op.on)));
        break;
    case OP_WarmupStarted:
        if (g_w.localHuman != BARE)
            BOTH(p->OnWarmupStarted(), O<void>(0x00699ae0));
        break;
    case OP_WarmupFinished:
        if (squad)
            BOTH(p->OnWarmupFinished(), O<void>(0x00699bd0));
        break;
    case OP_Closing: BOTH(p->OnSessionClosing(op.a - 2), (O<void, int>(0x00699cf0, op.a - 2))); break;
    case OP_SetTime: {
        const int ms = int(op.rand % 400000u) - 1000;
        Log("result %d", BOTH(p->SetRoundTime(ms), (O<int, int>(0x0069b1a0, ms))));
        break;
    }
    case OP_TimeLeft: Log("result %d", BOTH(p->GetRoundTimeLeft(), O<int>(0x0069b150))); break;
    case OP_WaveLeft: Log("result %d", BOTH(p->GetRespawnTimeLeft(), O<int>(0x0069b180))); break;
    case OP_GetVip: Log("result %d", BOTH(p->GetVipSlot(), O<int>(0x0069e340))); break;
    case OP_Respawn:
    case OP_RespawnRequest:
    case OP_RespawnRequest2:
    case OP_RespawnRequest3:
    case OP_Joined:
    case OP_Joined2: {
        if (!mission || (g_w.gameType == 2 && !g_w.objectives))
            return Log("no objectives");
        // A zone (or none): the spawn zone's actor is always one.
        int zone = op.zone < 15 ? -1 : op.zone < 25 ? 99 : op.zone % std::max(1, g_w.actors);
        for (int k = 0; zone >= 0 && zone < g_w.actors && !(g_w.actor[zone] >= 100 && g_w.actor[zone] < 200); ++k)
            zone = k < g_w.actors ? (zone + 1) % g_w.actors : -1;
        int team = op.team;
        if (zone >= 0 && zone < g_w.actors && op.a < 7)
            team = g_w.zone[g_w.actor[zone] - 100].team;
        auto *state = static_cast<S_SoldierState *>(Made(side, "state", MakeSoldier(side, team, zone, op.uniform, 1, false)));
        int *stats = static_cast<int *>(Made(side, "stats", side ? static_cast<void *>(new int[12]()) : std::calloc(12, 4)));
        // (A listed actor in the slot stops a joining player: mostly past them.)
        const int slot = op.kind >= OP_Joined && op.on ? std::max(op.slot, g_w.actors) : op.slot;
        side ? void(state->vip = op.on) : Put<bool>(state, 9, op.on);
        if (op.on2) {   // (the VIP not chosen yet)
            const int vip = op.b < 2 ? slot : -1;
            if (side) {
                p->m_roundState = 0;
                p->m_hasVipObjective = true;
                p->m_vipChosen = false;
                p->m_vipSlot = vip;
            } else {
                Put<int>(g_origGame, 0x88, 0);
                Put<bool>(g_origGame, 0x71, true);
                Put<bool>(g_origGame, 0x70, false);
                Put<int>(g_origGame, 0x78, vip);
            }
        }
        g_allBlocked = op.a == 0;
        if (op.kind == OP_Respawn) {
            const S_vector4 pos = {op.v[0], op.v[1], op.v[2], op.v[3]}, dir = {op.v[4], op.v[5], op.v[6], op.v[7]};
            BOTH(p->RespawnPlayer(slot, pos, dir, state, stats),
                 (O<void, int, const void *, const void *, void *, void *>(0x0069da50, slot, &pos, &dir, state, stats)));
        } else if (op.kind >= OP_Joined)
            BOTH(p->OnPlayerJoined(slot, state, stats), (O<void, int, void *, void *>(0x0069e610, slot, state, stats)));
        else {
            const size_t before = side ? p->m_pendingSpawns.size() : size_t(At<int>(g_origGame, 0xA0) - At<int>(g_origGame, 0x9C)) / 4;
            BOTH(p->OnRespawnRequest(slot, state, stats), (O<void, int, void *, void *>(0x0069dc90, slot, state, stats)));
            const size_t after = side ? p->m_pendingSpawns.size() : size_t(At<int>(g_origGame, 0xA0) - At<int>(g_origGame, 0x9C)) / 4;
            Log("pending %d", int(after - before));
            g_allBlocked = false;
            if (after == before)   // (deleted, or the original's left: not read)
                break;
            const S_PendingSpawn *s = side ? p->m_pendingSpawns.back() : At<S_PendingSpawn **>(g_origGame, 0xA0)[-1];
            const int type = g_w.gameType;
            Log("spawn %d %s %s %s %s", s->slot, Vec4Text(&s->pos.x, type <= 3).c_str(), Vec4Text(&s->dir.x, type == 0 || type == 2 || type == 3).c_str(),
                Name(s->state).c_str(), Name(s->stats).c_str());
        }
        g_allBlocked = false;
        g_log.push_back("state" + SoldierText(side, state));
        break;
    }
    case OP_Spawned: {
        const int h = op.a % (HUMANS - 1), slot = op.on ? g_w.localSlot : op.slot;
        BOTH(p->OnPlayerSpawned(slot, static_cast<C_Human *>(HumanPtr(h))), (O<void, int, void *>(0x0069e560, slot, HumanPtr(h))));
        break;
    }
    case OP_Left: {
        const int connection = op.on && g_w.players ? g_w.player[op.slot % g_w.players].connection : 1 + op.a;
        if (op.on2)   // (watched)
            side ? void(p->m_spectatedSlot = op.slot) : Put<int>(g_origGame, 0xB4, op.slot);
        BOTH(p->OnPlayerLeft(connection), (O<void, int>(0x0069e9f0, connection)));
        break;
    }
    case OP_CameraMode: BOTH(p->SetCameraMode(op.a - 3), (O<void, int>(0x0069ad20, op.a - 3))); break;
    case OP_Spectator:
    case OP_Spectator2:
    case OP_Spectator3: {
        float *pressed = op.b == 0 ? nullptr : g_pressed;
        BOTH(p->UpdateSpectatorCamera(g_held, pressed), (O<void, float *, float *>(0x0069ad80, g_held, pressed)));
        break;
    }
    case OP_Blocked: {
        const S_vector4 pos = {op.v[0], op.v[1], op.v[2], 0};
        Log("result %d", BOTH(IsSpawnBlocked(pos), OriginalAt<bool(FC *)(const void *)>(0x0069d970)(&pos)));
        break;
    }
    case OP_FindZone: Log("result %d", BOTH(::FindZoneByNumber(op.b), (O<int, int>(0x0069dbb0, op.b)))); break;
    case OP_OnlyZone: Log("result %d", BOTH(::FindOnlyTeamZone(op.team), (O<int, int>(0x0069dc10, op.team)))); break;
    case OP_Face: {
        S_vector4 pos = {op.v[0], op.v[1], op.v[2], 0};
        if (op.beside) {
            const float *at = g_w.zone[op.zone % ZONES].pos;
            pos = {at[0] + (op.a % 3 - 1) * 1e-5f * float(op.on), op.v[1], at[2] + (op.b % 3 - 1) * 1e-5f, 0};
        }
        S_vector4 dir = {op.v[4], op.v[5], op.v[6], 0};
        BOTH(FaceTargetZone(&dir, pos, op.b % 3), (O<void, void *, const void *, int>(0x0069e370, &dir, &pos, op.b % 3)));
        Log("result %s", Vec4Text(&dir.x, false).c_str());
        break;
    }
    case OP_ChangeMap: {
        const char *name = op.on ? "next map" : nullptr;
        BOTH(::ChangeMap(name), (O<void, const char *>(0x0069bcc0, name)));
        break;
    }
    case OP_NextMap: BOTH(::LoadNextMap(), OriginalAt<void(__cdecl *)()>(0x0069bca0)()); break;
    case OP_ObjectiveStatus: {
        alignas(16) uint8_t o[sizeof(S_MissionObjective) + 0x20] = {};
        auto *q = reinterpret_cast<S_MissionObjective *>(o);
        BOTH(q->SetStatus(op.b), OriginalAt<void(TC *)(void *, int)>(0x0069c180)(o, op.b));
        Log("result %d %d", BOTH(q->status, At<int>(o, 0x10)), BOTH(q->rewarded, At<bool>(o, 0x15)));
        break;
    }
    default: break;
    }
#undef BOTH
}

std::string FrameList(void *const *first, int count)
{
    std::string s;
    for (int i = 0; i < count; ++i)
        s += " " + Name(first[i]);
    return s;
}
void Snap(int side)
{
    const C_game *p = PG();
    const uint8_t *g = g_origGame;
    std::string s = "game";
#define SNAP(name, at, type, member) s += " " #name " " + std::to_string(side ? int(p->member) : int(At<type>(g, at)));
    GAME_FIELDS(SNAP)
#undef SNAP
    g_log.push_back(s);
    const void *mission = side ? static_cast<const void *>(p->m_mission) : At<void *>(g, 0xA8);
    const char *name = side ? p->m_missionName.c_str() : At<char *>(g, 0x6A) ? At<char *>(g, 0x6A) + 8 : "";
    s = "lists " + Name(mission) + " \"" + name + "\" models";
    const auto list = [&](const void *portFirst, size_t portCount, uint32_t at) {
        return side ? FrameList(static_cast<void *const *>(portFirst), int(portCount))
                    : FrameList(At<void **>(g, at + 4), int((At<int>(g, at + 8) - At<int>(g, at + 4)) / 4));
    };
    s += list(p->m_animatedModels.data(), p->m_animatedModels.size(), 0x44) + " lights" + list(p->m_staticLights.data(), p->m_staticLights.size(), 0xDC);
    s += " timers";
    for (int i = 0; i < 4; ++i)
        s += " " + std::to_string(side ? *RoundTimer(i) : *OriginalAt<int *>(ORIG_TIMERS[i]));
    s += " wins";
    for (int i = 0; i < 3; ++i)
        s += " " + std::to_string(side ? g_netGame.m_teamWins[i] : OriginalAt<int *>(0x0097d4c8)[i]);
    const auto *app = reinterpret_cast<const C_GameApp *>(g_portApp);
    s += " app " + Name(side ? static_cast<const void *>(app->m_state) : At<void *>(g_origApp, 0x14)) + " " +
         std::to_string(side ? int(app->m_pendingCommand) : At<int>(g_origApp, 4)) + " hud " + std::to_string(g_hud[side][0]);
    for (int i = -1; i < g_menuCount; ++i) {
        const void *m = i < 0 ? static_cast<void *>(g_otherState[side]) : g_menus[side][i];
        const auto *q = static_cast<const C_GameMenu *>(m);
        s += " menu " + Name(side ? static_cast<const void *>(q->m_game) : At<void *>(m, 0x5B8)) + " " + std::to_string(side ? q->m_respawnOnApply : At<bool>(m, 0x1D1));
    }
    g_log.push_back(s);
    s = "players";
    for (int i = 0; i < PLAYERS; ++i) {
        const uint8_t *q = g_player[side][i];
        s += " [" + std::to_string(At<int>(q, 0)) + " " + std::to_string(q[8]) + " " + Name(At<void *>(q, 0x3C));
        for (uint32_t k = 0; k < 11; ++k)
            s += " " + std::to_string(At<int>(q, 0x40 + 4 * k));
        s += " " + std::to_string(q[0xA2]) + " " + std::to_string(At<int>(q, 0xB0)) + "]";
    }
    g_log.push_back(s);
    s = "objectives";
    for (int i = 0; i < OBJECTIVES; ++i) {
        const auto *q = reinterpret_cast<const S_MissionObjective *>(g_objective[side][i]);
        s += " " + std::to_string(side ? q->status : At<int>(q, 0x10)) + (((side ? q->rewarded : At<bool>(q, 0x15))) ? "r" : "");
    }
    s += " humans";
    for (int i = 0; i < HUMANS; ++i) {
        const auto *c = g_controller[side][i];
        const int type = g_w.human[i].controllerType;
        const bool vip = type == 1 ? (side ? reinterpret_cast<const C_PlayerController *>(c)->m_vip : At<bool>(c, 0x550))
                                   : (side ? reinterpret_cast<const C_RemoteController *>(c)->m_vip : At<bool>(c, 0x2C0));
        const float *dir = side ? &reinterpret_cast<const C_Human *>(g_portHuman[i])->m_direction.x : reinterpret_cast<const float *>(g_origHuman[i] + 0x40);
        s += std::string(" ") + (vip ? "v" : "-") + ((side ? reinterpret_cast<const C_HumanMovement *>(g_portMovement[i])->m_detached : At<bool>(g_origMovement[i], 0xDC4)) ? "d" : "-");
        if (dir[0] != 0 || dir[1] != 0 || dir[2] != 0)
            s += VecText(V3(dir));
    }
    s += " zones";
    for (int i = 0; i < ZONES; ++i)
        s += " " + std::to_string(side ? reinterpret_cast<const C_MPZone *>(g_portZone[i])->m_spawnIndex : At<int>(g_origZone[i], 0x100));
    s += " squad " + std::to_string(SquadSize(side));
    if (SquadSize(side) > 0)
        s += SoldierText(side, side ? PortSquad()[0] : At<void **>(g_origSquad, 8)[0]);
    g_log.push_back(s);
}

std::vector<std::string> g_logs[2];
S_Arena g_arenas[2];
int g_opCount[OP_COUNT];
void Round()
{
    g_retSeed = U32();
    std::vector<S_Op> ops;
    for (int n = I(1, 10); n > 0; --n)
        ops.push_back(RandomOp());
    // (The lights stand around an operation's place.)
    RandomFrames(V3(ops[0].v));
    for (const S_Op &op : ops)
        if (op.kind >= OP_Intensity && op.kind <= OP_Intensity3)
            RandomFrames(V3(op.v));
    g_arenaStart = g_arena;
    RandomWorld();
    const S_World start = g_w;
    for (const S_Op &op : ops)
        ++g_opCount[op.kind];
    for (int side = 0; side < 2; ++side) {
        g_side = side;
        g_w = start;
        g_arena = g_arenaStart;
        g_log.clear();
        g_retCounts.clear();
        g_menuCount = 0;
        g_made[side].clear();
        g_madeCount = 0;
        std::memcpy(g_sceneBlock + 0x244, g_w.viewport, 16);
        std::memset(g_otherState[side], 0, sizeof g_otherState[side]);
        // (The constructor's own fields first.)
        std::memset(side ? g_portGame : g_origGame, 0x55, side ? sizeof g_portGame : sizeof g_origGame);
        float *none[2] = {static_cast<float *>(side ? NoControls(0) : OriginalAt<void *>(0x008ae7f0)),
                          static_cast<float *>(side ? NoControls(1) : OriginalAt<void *>(0x008ae6f0))};
        for (int i = 0; i < 64; ++i)
            none[0][i] = none[1][i] = 1.0f;
        side ? void(new (g_portGame) C_game()) : void(O<void *>(0x006987e0));
        Log("game %d", side ? GetGame() == PG() : OriginalAt<void *(__cdecl *)()>(0x006987d0)() == g_origGame);
        Log("made %d %d %d %d %d", side ? PG()->m_music : At<int>(g_origGame, 0xC8), side ? PG()->m_alarmMusic : At<int>(g_origGame, 0xCC),
            side ? PG()->m_campaignMissionNumber : At<int>(g_origGame, 0x3C), side ? PG()->m_pendingState : At<int>(g_origGame, 8),
            side ? PG()->GetTypeId() : O<int>(0x00698ab0));
        Log("made %d %d %d %d %d %d", side ? PG()->m_fadeTime : At<int>(g_origGame, 0x20), side ? PG()->m_savesUsed : At<int>(g_origGame, 0x10),
            side ? PG()->m_playAvi : At<bool>(g_origGame, 0xB0), side ? PG()->m_mode : At<int>(g_origGame, 0x1C),
            side ? PG()->m_hasQuickSave : At<bool>(g_origGame, 0x0C), int(std::count(none[0], none[0] + 64, 0.0f) + std::count(none[1], none[1] + 64, 0.0f)));
        SetWorld(side);
        if (!g_w.hasQuick) {   // (the original's guard)
            side ? void(PG()->m_quickMessages = nullptr) : Put<void *>(g_origGame, 0x60, nullptr);
        }
        for (const S_Op &op : ops) {
            Log("-- %s", OP_NAMES[op.kind]);
            if (op.kind == OP_World) {
                g_w = op.world;
                SetWorld(side);
            } else
                Run(side, op);
            Snap(side);
        }
        Log("-- the end");
        side ? PG()->~C_game() : O<void>(0x00698b00);
        Log("game %d", side ? GetGame() == nullptr : OriginalAt<void *(__cdecl *)()>(0x006987d0)() == nullptr);
        g_logs[side].swap(g_log);
        g_arenas[side] = g_arena;
    }
    CompareLogs(g_logs[0], g_logs[1]);
    ShowLogs(g_logs[0], g_logs[1]);
    for (S_Arena &a : g_arenas)   // (each side's own pointers)
        for (auto &f : a.frames)
            Put<void *>(f, 0xEC, nullptr);
    CompareArenas(g_arenas[0], g_arenas[1]);
}

void PatchCode(uint32_t at, std::initializer_list<uint8_t> bytes)
{
    DWORD old;
    VirtualProtect(OriginalAt<void *>(at), bytes.size(), PAGE_EXECUTE_READWRITE, &old);
    std::memcpy(OriginalAt<void *>(at), bytes.begin(), bytes.size());
    VirtualProtect(OriginalAt<void *>(at), bytes.size(), old, &old);
    FlushInstructionCache(GetCurrentProcess(), OriginalAt<void *>(at), bytes.size());
}

#define OT(AT, TEXT, R, ...)                                                      \
    {                                                                             \
        struct T {                                                                \
            static const char *Text() { return TEXT; }                            \
        };                                                                        \
        RedirectOriginal(AT, Fn(&OThis<T, R, ##__VA_ARGS__>));                    \
    }
#define OK(AT, TEXT, KIND)                                                        \
    {                                                                             \
        struct T {                                                                \
            static const char *Text() { return TEXT; }                            \
        };                                                                        \
        RedirectOriginal(AT, Fn(&KIND));                                          \
    }
void SetUp()
{
    g_partName = PartName;
    const auto fill = [](void **vt, size_t n) { std::fill(vt, vt + n, const_cast<void *>(Fn(V_Other))); };
    fill(g_vtScene, 0x60);
    for (int side = 0; side < 2; ++side) {
        fill(g_vtHuman[side], 0x80);
        fill(g_vtController[side], 0x80);
        fill(g_vtState[side], 0x20);
        for (int i = 0; i < 4; ++i)
            fill(g_vtModule[side][i], 0x80);
        for (int i = 0; i < 2; ++i)
            fill(g_vtTeam[side][i], 0x40);
    }
    const auto set = [](void **vt, int slot, const void *f) { vt[slot] = const_cast<void *>(f); };
    set(g_vtHuman[0], 0x14 / 4, Fn(V_ActorUpdate));
    set(g_vtHuman[0], 0xD4 / 4, Fn(V_Hit));
    set(g_vtHuman[1], Slot(&C_Actor::Update), Fn(V_ActorUpdate));
    set(g_vtHuman[1], Slot(&C_Actor::Hit), Fn(V_Hit));
    set(g_vtController[0], 0x60 / 4, Fn(V_SetSpectating));
    set(g_vtController[0], 0x64 / 4, Fn(V_IsSpectating));
    set(g_vtController[1], Slot(&C_HumanController::SetSpectating), Fn(V_SetSpectating));
    set(g_vtController[1], Slot(&C_HumanController::IsSpectating), Fn(V_IsSpectating));
    set(g_vtTeam[0][0], 0x14 / 4, Fn(V_TeamTick));
    set(g_vtTeam[0][0], 0x10 / 4, Fn(V_TeamUpdate));
    set(g_vtTeam[0][1], 0x24 / 4, Fn(V_TeamRemove));
    set(g_vtTeam[1][0], Slot(&C_Team::Tick), Fn(V_TeamTick));
    set(g_vtTeam[1][0], Slot(&C_Team::Update), Fn(V_TeamUpdate));
    set(g_vtTeam[1][1], Slot(static_cast<bool (C_CoopTeam::*)(C_Human *)>(&C_CoopTeam::RemoveMember)), Fn(V_TeamRemove));
    set(g_vtModule[0][MOD_CAMERA], 0x44 / 4, Fn(V_Special));
    set(g_vtModule[0][MOD_CAMERA], 0x68 / 4, Fn(V_CameraDir));
    set(g_vtModule[0][MOD_CAMERA], 0x10 / 4, Fn(V_CameraUpdate));
    set(g_vtModule[1][MOD_CAMERA], Slot(&C_Module::Update), Fn(V_CameraUpdate));
    set(g_vtModule[0][MOD_SOUND], 0x70 / 4, Fn(V_GetMusic));
    set(g_vtModule[0][MOD_SOUND], 0x6C / 4, Fn(V_Crossfade));
    set(g_vtModule[0][MOD_EFFECTS], 0x88 / 4, Fn(V_FadeLevel));
    set(g_vtModule[1][MOD_EFFECTS], Slot(&C_GEffectsModule::SetFadeLevel), Fn(V_FadeLevel));
    set(g_vtState[0], 0x04 / 4, Fn(V_StateStart));
    set(g_vtState[0], 0x1C / 4, Fn(V_StateType));
    set(g_vtState[0], 0x24 / 4, Fn(V_StateSet));
    set(g_vtState[0], 0x2C / 4, Fn(V_StatePending));
    set(g_vtState[1], Slot(&C_GameState::Start), Fn(V_StateStart));
    set(g_vtState[1], Slot(&C_GameState::GetTypeId), Fn(V_StateType));
    set(g_vtState[1], Slot(&C_GameState::SetState), Fn(V_StateSet));
    set(g_vtState[1], Slot(&C_GameState::SetPendingState), Fn(V_StatePending));
    set(g_vtScene, 0x00 / 4, Fn(S_Release));
    set(g_vtScene, 0x20 / 4, Fn(S_Tick));
    set(g_vtScene, 0x44 / 4, Fn(S_EnumFrames));
    set(g_vtScene, 0x74 / 4, Fn(S_SetRenderCallback));
    set(g_vtScene, 0x78 / 4, Fn(S_Render));
    set(g_vtScene, 0xE0 / 4, Fn(S_GetSector));
    set(g_vtScene, 0xF8 / 4, Fn(S_Close));
    set(g_vtScene, 0x148 / 4, Fn(S_SetViewport));
    Put<void *>(g_sceneBlock, 0, g_vtScene);
    set(g_frameVt, 0x20 / 4, Fn(F_Tick));
    set(g_frameVt, 0xD0 / 4, Fn(F_NumTracks));
    set(g_driverVt, 0x54 / 4, Fn(D_CreateFrame));
    set(g_graphVt, 0x04 / 4, Fn(G_Info));
    set(g_graphVt, 0x08 / 4, Fn(G_SetFlags));
    set(g_graphVt, 0x18 / 4, Fn(G_Width));
    set(g_graphVt, 0x1C / 4, Fn(G_Height));
    set(g_graphVt, 0x48 / 4, Fn(G_Time));
#ifndef HD2_DEDICATED   // (the server has no copy protection)
    // The copy protection's calls (CALL [0x00a59000]) out, the second's argument popped; its tables alike (a failed
    // check fails objectives).
    PatchCode(0x00698d78, {0x31, 0xC0, 0x90, 0x90, 0x90, 0x90});
    PatchCode(0x00698ed3, {0x58, 0x90, 0x90, 0x90, 0x90, 0x90});
    PatchCode(0x00698f27, {0x31, 0xC0, 0x90, 0x90, 0x90, 0x90});
    PatchCode(0x006993dc, {0x31, 0xC0, 0x90, 0x90, 0x90, 0x90});
    std::memset(OriginalAt<void *>(0x008ca840), 0, 0xC40);
#endif

    const struct {
        uint32_t at;
        const void *to;
    } redirects[] = {
        {0x00475dd0, Fn(O_ById)}, {0x00475d50, Fn(O_ById)}, {0x00475840, Fn(O_RandomSpawn)}, {0x00475940, Fn(O_FindSpawn)},
        {0x005ed700, Fn(O_PickSpawn)}, {0x0072a480, Fn(O_SendMessage)}, {0x00730230, Fn(O_CountPlayers)}, {0x00730320, Fn(O_CountTeams)},
        {0x00718890, Fn(O_Sphere)}, {0x00718830, Fn(O_Ray)}, {0x006dcd10, Fn(O_App)}, {0x00464e90, Fn(O_Camera)}, {0x004336c0, Fn(O_Sound)},
        {0x00486510, Fn(O_Effects)}, {0x0069f4b0, Fn(O_Console)}, {0x0069f520, Fn(O_Console)}, {0x00461410, Fn(O_PlayerTeam)},
        {0x00461420, Fn(O_CoopTeam)}, {0x0045d160, Fn(O_Selected)}, {0x0045d1d0, Fn(O_ActivePlayer)}, {0x00462300, Fn(O_MemberCount)},
        {0x004619f0, Fn(O_Member)}, {0x00730830, Fn(O_LocalHuman)}, {0x0072eff0, Fn(O_PlayerHuman)}, {0x0072f040, Fn(O_Lock)},
        {0x005a8820, Fn(O_HumanTeam)}, {0x005a9720, Fn(O_Env)}, {0x005a63b0, Fn(O_InPlay)}, {0x005a63f0, Fn(O_HumanSpectating)},
        {0x005a5fe0, Fn(O_ControllerType)}, {0x007308a0, Fn(O_PlayerSpectating)}, {0x007305e0, Fn(O_TeamAlive)}, {0x0072f110, Fn(O_BestScore)},
        {0x00731ac0, Fn(O_Connection)}, {0x006b69d0, Fn(O_Coop)}, {0x006b6a20, Fn(O_Difficulty)}, {0x006b6a60, Fn(O_Options)},
        {0x006ad830, Fn(O_Map)}, {0x006b91e0, Fn(O_MissionNumber)}, {0x006b76b0, Fn(O_FindState)}, {0x0073d3d0, Fn(O_ReadBits)},
        {0x0049d300, Fn(O_Capturing)}, {0x0049f090, Fn(O_RespawnShown)}, {0x0049b7d0, Fn(O_UiActive)}, {0x0049f0e0, Fn(O_ShownMember)},
        {0x00744c10, Fn(O_Pop)}, {0x0049d2e0, Fn(O_AddMessage)}, {0x006df760, Fn(O_TimedEvents)}, {0x005aa0f0, Fn(O_Nothing)},
        {0x007e53c2, Fn(O_AlignedMalloc)}, {0x007e559c, Fn(O_AlignedFree)}, {0x007e5ad2, Fn(O_Vsnprintf)}, {0x007e70a5, Fn(O_Vsprintf)},
        {0x006e5380, Fn(O_TextsGet)}, {0x006caad0, Fn(O_LoadMission)}, {0x00491fd0, Fn(O_ShowView)}, {0x0059f050, Fn(O_Respawn)},
        {0x0075c730, Fn(O_OnFrozen)}, {0x0067eb40, Fn(MakeMenu)}, {0x0049a420, Fn(MakeUi)}, {0x0049a750, Fn(EndUi)},
        {0x00490740, Fn(MakeView)}, {0x004908b0, Fn(EndView)}, {0x00523b20, Fn(EndCheckpoints)},
    };
    for (const auto &r : redirects)
        RedirectOriginal(r.at, r.to);
    OT(0x00475c50, "actors DestroyActor", void, const void *, bool)
    OT(0x0073d320, "stream WriteBits", void, int, int)
    OT(0x006b9350, "campaign CountMissions", int, int)
    OT(0x00523e10, "checkpoints Clear", void)
    OT(0x00523e30, "checkpoints ResetState", void)
    OT(0x006ef700, "collision ReleaseEmptyCells", void)
    OT(0x00718750, "collision Unload", void, bool)
    OT(0x00742850, "commands Execute", bool, const char *)
    OT(0x00744cd0, "console AddLine", void, const char *)
    OT(0x004909d0, "view Init", void)
    OT(0x00490b50, "view Done", void)
    OT(0x00491e90, "view Update", void, int)
    OT(0x004921f0, "view ShowBinoculars", void, bool)
    OT(0x006c4f10, "app HasQuickSave", bool)
    OT(0x0072b590, "app PostCommand", void, int, int, int, bool)
    OT(0x006b3700, "options IsEnabled", bool, int)
    OT(0x0049a940, "ui Init", bool)
    OT(0x0049b1b0, "ui Done", bool)
    OT(0x0049fc10, "ui FilterInput", void, const void *, const void *)
    OT(0x0049c3c0, "ui HandleInput", void, const void *, const void *)
    OT(0x0049f0c0, "ui SetObjectiveIcon", void, int, int)
    OT(0x0049f250, "ui SetScreen", void, int)
    OT(0x0049de10, "ui ShowCountdown", void, int, int)
    OT(0x0049de30, "ui ShowMessage", void, int)
    OT(0x0049f040, "ui ShowRespawnScreen", void, bool)
    OT(0x0049ddf0, "ui ShowRoundResult", void, int, int, int)
    OT(0x0049f020, "ui ShowScores", void, bool)
    OT(0x0049f100, "ui ShowSquadMember", void, const void *)
    OT(0x0049de50, "ui ShowTimer", void, int, int)
    OT(0x0049bd50, "ui Update", void, int)
    OT(0x006c9910, "loader Finish", void)
    OT(0x006c9920, "loader SetProgress", void, int, float)
    OT(0x0072f1a0, "net AddScore", void, int, int)
    OT(0x00730a20, "net AddTeamScore", void, int, float)
    OT(0x007304a0, "net ApplyPendingTeams", void)
    OT(0x007306a0, "net BalanceTeams", void, int, int)
    OT(0x0072e8b0, "net Close", void, bool)
    OT(0x0072d680, "net Command", bool, int, const char *, int)
    OT(0x00730e10, "net FlipSessionParity", void)
    OT(0x0072f100, "net UnlockPlayers", void)
    OT(0x0072c9a0, "net Process", void, int, bool)
    OT(0x007319e0, "net ResetReplication", void, bool)
    OT(0x0072ebb0, "net ResetScores", void)
    OT(0x007301d0, "net SendScores", void)
    OT(0x00730510, "net SetPlayerTeam", void, int, int, bool)
    OT(0x00724940, "net UpdateVoiceTeam", void)
    OT(0x0072e0a0, "net UpdateVote", void, int)
    OT(0x004455b0, "particles Update", void, int)
    OT(0x0048eb70, "quick Init", void, const char *)
    OT(0x0048ef40, "quick Done", void)
    OT(0x0048f2d0, "quick Update", void, int)
    OT(0x00423eb0, "script EndCutscene", void)
    OT(0x00428f00, "script SetPauseSoundsPaused", void, bool)
    OT(0x00611c90, "spawnPoint Spawn", void, int, const void *, const void *)
    OT(0x00796890, "stains Init", void, int)
    OT(0x00796c00, "stains Done", void)
    OT(0x0045da60, "team SelectMember", void, const void *)
    OT(0x0045e8f0, "team SetWatchedHuman", void, const void *)
    OT(0x00479700, "temporary DestroyMinesOf", void, const void *)
    OT(0x0069c660, "game RestartMission", void, bool)
    OT(0x006ad780, "settings SelectMap", bool, const char *)
    OK(0x004ecde0, "ClearCarSurfaces", (OPlain<T, void>))
    OK(0x004eccd0, "FreeTyres", (OPlain<T, void>))
    OK(0x004d6900, "LoadTyres", (OPlain<T, bool>))
    OK(0x004d57a0, "InitCarSurfaces", (OPlain<T, bool>))
    OK(0x004d5a50, "InitCarEffects", (OPlain<T, bool>))
    OK(0x0071fd80, "LoadMaterialTables", (OPlain<T, bool>))
    OK(0x004ed0c0, "FreeCarEffectEmitters", (OPlain<T, void>))
    OK(0x004ed130, "UpdateCarEffectEmitters", OFastInt<T>)
    OK(0x0071e1e0, "ClearSpeechSlots", (OPlain<T, void>))
    OK(0x0071e230, "FreeSpeechSlots", (OPlain<T, void>))
    OK(0x0071fa10, "PauseSpeechSlots", OFastBool<T>)
    OK(0x0071f100, "RefreshSpeechSlotFrames", (OPlain<T, void>))
    OK(0x0071f1d0, "UpdateSpeechSlots", OFastInt<T>)
    OK(0x005e8d50, "PauseAirAttackSounds", OFastBool<T>)
    OK(0x006a2a90, "ClearSoldierItems", OFastPtr<T>)
    OK(0x006a2d60, "MergeSoldierItems", OFastPtr<T>)
    OK(0x006a3120, "UpdateSoldierLoad", OFastPtr<T>)
    OK(0x006e9f20, "FreeAllFrameData", OFastPtr<T>)
    OK(0x0048dc20, "modules FreeMissionData", OFastBool<T>)
    OK(0x0048db00, "modules StartMission", OFastBool<T>)
    OK(0x0048db90, "modules StopMission", OFastBool<T>)
    OK(0x0048daa0, "modules Tick", OFastInt<T>)
    OK(0x0048dad0, "modules Update", OFastInt<T>)
    // (Those that log the object too.)
    struct L {
        static void TC Experience(void *h, int a) { Call<void, const void *, int>("human AddExperience", h, a); }
        static void TC GetState(void *h, const void *s) { Call<void, const void *, const void *>("human GetSoldierState", h, s); }
        static void TC Input(void *h, const void *a, const void *b) { Call<void, const void *, const void *, const void *>("human HandlePlayerInput", h, a, b); }
        static void TC Enable(void *z, int a) { Call<void, const void *, int>("zone EnableForSide", z, a); }
        // (The port's checkpoints are made inline.)
        static void *TC Checkpoints(void *c) { return c; }
    };
    RedirectOriginal(0x005a9640, Fn(L::Experience));
    RedirectOriginal(0x005a9040, Fn(L::GetState));
    RedirectOriginal(0x005a3de0, Fn(L::Input));
    RedirectOriginal(0x005ed900, Fn(L::Enable));
    RedirectOriginal(0x00523ab0, Fn(L::Checkpoints));
    g_log.clear();
}

}  // namespace H

int main()
{
    using namespace H;
    int exitCode = 0;
    if (!StartKit("game_diff", exitCode))
        return exitCode;
    SetUp();
    int rounds = 1500;
    if (const char *r = std::getenv("HD2_GAME_ROUNDS"))
        rounds = std::atoi(r);
    if (const char *s = std::getenv("HD2_GAME_SEED"))
        g_rng.seed(uint32_t(std::atoi(s)));
    g_case = "Game";
    for (g_round = 0; g_round < rounds; ++g_round)
        for (int k = 0; k < 20; ++k)
            Round();
    if (std::getenv("HD2_GAME_COUNTS"))
        for (int i = 0; i < OP_COUNT; ++i)
            std::printf("%s %d\n", OP_NAMES[i], g_opCount[i]);
    std::printf("game_diff: %d checks, %d failures\n", checks, failures);
    return failures != 0;
}
