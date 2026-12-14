// The main menu (game/main_menu.cpp, 0x00614140 .. 0x0063c740 in part) against the original executable's: its screens'
// descriptions, every callback, the messages, the browser, the server's set-up and the connection. The menu base, the
// screens and the frames are loggers (menu_fake.inc), so are the profile's, the campaign's, the network's and the options
// screen's functions; screen.cpp and control.cpp are linked. The multiplayer settings are each side's own: the original's
// list and set-up functions run, the port's are copies of mp_game_setup.cpp's.
//
// A round: a world (the player, the campaigns, the movies, the maps, the servers), the menu started, its screens built,
// then steps: a callback with one of its controls (or another, or none), a message with some screen on top, a map line
// dragged, a server found, a status answered, the date; some of the menu's fields changed between them; the menu stopped.
// The menu's fields, the lists, the set-up and the session are logged after every step. The servers are never freed: what
// is deleted is logged.
//
// Not given (the original goes on with null, past its lists or with what its stack holds): no date at the start, names
// with a '%' (it formats them) or longer than their fields, the missions' and movies' templates missing, the password's
// box missing, a map moved to or from a place there is not, the secret key with no screen shown; callbacks without a control where they do not ask. What the
// session's names leave after their ends is cleared on both sides. The copy protection is answered as a good copy's.
// build_main_menu_diff.bat; HD2_PROFILE_ROUNDS (1,500; HD2_PROFILE_QUICK: 300), HD2_PROFILE_SEED.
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

#include "menu_screen.h"

#include "common/os_files.h"
#include "game/campaign.h"
#include "game/controls.h"
#include "game/cursor.h"
#include "game/game_app.h"
#include "game/game_texts.h"
#include "game/main_menu.h"
#include "game/mp_game_setup.h"
#include "game/options_handler.h"
#include "game/pending.h"
#include "game/profile.h"
#include "game/text_style.h"

#include "original_exe.h"

#define INTERFACE_FRAMES 340
#define MENU_FIRST_NAMED 250
#define MENU_HINT_RESET
#include "../interface/interface_kit.inc"
#include "../profile/profile_kit.inc"
#include "text_box_fake.inc"
#include "menu_kit.inc"
#include "menu_fake.inc"

// The cursor's hovered id, each side's (the server review's mode: its cursor is cursor.h's inline no-op; neither side
// reads it there).
#ifdef HD2_DEDICATED
#define HOVERED_ID_AT(side) ((void)(side), size_t(0x34))
#else
#define HOVERED_ID_AT(side) ((side) ? offsetof(C_Cursor, m_hoveredId) : size_t(0x34))
#endif

bool g_sessionPasswordSet;
int g_versionMajor, g_versionMinor;
C_MenuState *g_menuState;
S_MultiplayerSettings *&g_mpSettings = g_gameProfile.m_mpSettings;

const char *RandomLetters(int minLength, int maxLength);

namespace H {

constexpr int DRAG_FRAME = 7;
constexpr uint32_t PICKED = 0x24307000;

// ---- a round's world, drawn once ----
struct S_MapWorld {
    std::string name, directory, presets;
    int ints[6];
    uint8_t first;
    std::vector<S_MpMapObjective> objectives;
    std::vector<S_MpMapItem> items;
};
struct S_World {
    std::string date, player, serverName, loadedName, password;
    bool dateKnown, japan, utf8, unicode, locked, progress, storeLoads, host, firewall, options, internet, dedicated;
    std::vector<std::string> profiles, movieFiles;
    std::vector<int> movieTexts, movieSeen;
    int difficulty, created, renamed, campaigns, lastSave, best[2], reached[2], squad, roster, hostAnswer, port, voice, gameType, rotation,
        loadedRotation;
    std::vector<int> operations[2];                     // (each one's missions)
    int current, single, mode;
    int slotMission[5];
    std::string slotFile[5];
    std::vector<S_MapWorld> maps[4];
    std::vector<int> picked[5][4];
    S_MpGameRules rules[4];
    S_ServerFilter filter;
    std::vector<S_ServerEntry> servers[2];
    std::vector<uint8_t> session;
    uint32_t textSeed;
} g_w;
int g_nextTag;
S_ServerEntry RollServer()
{
    S_ServerEntry s;
    std::memset(&s, 0, sizeof s);
    std::strcpy(s.name, Pick({"Server", "A longer server's name", "", "x"}));
    std::strcpy(s.map, Pick({"Africa1", "Norway", " ??? "}));
    s.address = P(0.6) ? 0x0A000001u + uint32_t(I(0, 4)) : U32();
    s.port = I(1, 70000);
    s.gameType = I(0, 4);
    s.ping = P(0.5) ? Pick({0u, 9998u, 9999u, 10000u, 50u, 100u}) : uint32_t(I(0, 300));
    s.maxPlayers = uint32_t(I(0, 3));
    s.players = uint32_t(I(0, 3));
    s.dedicated = P(0.5);
    s.internet = P(0.5);
    s.password = P(0.4);
    s.voice = P(0.5);
    s.listed = P(0.3);
    s.unknown84 = ++g_nextTag;
    s.versionMajor = P(0.8) ? 2 : 1;
    s.versionMinor = P(0.8) ? 12 : 11;
    return s;
}
void RollWorld()
{
    S_World &w = g_w;
    w = S_World();
    w.date = Pick({"8. 12. 2026", "x"});
    w.dateKnown = P(0.8);
    w.player = P(0.3) ? "" : Pick({"Player", "Second one", "x"});
    for (int k = I(0, 4); k-- > 0;)
        w.profiles.push_back(Pick({"Player", "Second one", "x", "Third"}));
    w.japan = P(0.2);
    w.utf8 = P(0.5);
    w.unicode = P(0.4);
    w.locked = P(0.5);
    w.progress = P(0.6);
    w.storeLoads = P(0.7);
    w.host = P(0.6);
    w.firewall = P(0.5);
    w.options = P(0.15);
    w.lastSave = P(0.6);
    w.difficulty = P(0.8) ? I(1, 4) : Pick({-1, 0, 5});
    w.created = P(0.6) ? 1 : I(-2, 0);
    w.renamed = P(0.6) ? 1 : I(-2, 0);
    w.campaigns = P(0.8) ? 2 : I(0, 1);
    for (std::vector<int> &o : w.operations)
        for (int k = P(0.1) ? 0 : I(1, 3); k-- > 0;)
            o.push_back(P(0.1) ? 0 : I(1, 4));
    w.current = w.campaigns == 2 ? I(0, 1) : 0;
    w.single = P(0.9) ? I(0, 1) : Pick({-1, 2});
    w.mode = P(0.9) ? I(0, 3) : Pick({-1, 4});
    for (int c = 0; c < 2; ++c) {
        w.best[c] = P(0.1) ? 100 : I(-1, 9);
        w.reached[c] = I(-1, 9);
    }
    for (int k = 0; k < 5; ++k) {
        w.slotMission[k] = P(0.3) ? -1 : I(0, 4);
        w.slotFile[k] = P(0.3) ? "" : "slot" + std::to_string(k) + ".sav";
    }
    for (int k = I(0, 6); k-- > 0;) {
        w.movieTexts.push_back(I(1, 9000));
        w.movieFiles.push_back(Pick({"Intro.bik", "End.bik", ""}));
        w.movieSeen.push_back(P(0.5));
    }
    w.squad = I(0, 3);
    w.roster = P(0.5) ? 0 : I(1, 3);
    w.hostAnswer = Pick({-1, 0, 1, -100});
    w.serverName = P(0.2) ? "" : Pick({"My server", "Host"});
    w.loadedName = P(0.2) ? "" : Pick({"Loaded", "Host"});
    w.password = P(0.5) ? "" : "secret";
    w.port = I(1024, 65530);
    w.voice = I(0, 7);
    w.gameType = P(0.95) ? I(0, 3) : 4;
    w.rotation = I(0, 4);
    w.loadedRotation = I(0, 4);
    w.internet = P(0.5);
    w.dedicated = P(0.5);
    for (int t = 0; t < 4; ++t) {
        for (int k = I(0, 4); k-- > 0;) {
            S_MapWorld m;
            m.name = "Map" + std::to_string(t) + std::to_string(k);
            m.directory = P(0.2) ? "" : "dir" + std::to_string(k);
            m.presets = P(0.5) ? "" : "Medic, Sniper";
            for (int &v : m.ints)
                v = I(-1, 9);
            m.first = uint8_t(I(0, 1));
            for (int j = I(0, 2); j-- > 0;)
                m.objectives.push_back(S_MpMapObjective{I(0, 99), I(0, 99), I(0, 9), I(-1, 1), I(-1, 1), I(-1, 99)});
            for (int j = I(0, 2); j-- > 0;)
                m.items.push_back(S_MpMapItem{I(0, 99), I(-1, 9), I(-1, 9)});
            w.maps[t].push_back(m);
        }
        for (auto &rotation : w.picked)
            for (int k = I(0, 4); k-- > 0 && !w.maps[t].empty();)
                rotation[t].push_back(I(0, int(w.maps[t].size()) - 1));
        int *const rules = &w.rules[t].maxClients;
        for (int k = 0; k < 22; ++k)
            rules[k] = P(0.4) ? I(0, 1) : I(-1, 99);
    }
    w.filter.maxPing = P(0.5) ? I(-1, 0) : Pick({1, 50, 100, 9999, 99});
    w.filter.gameType = P(0.7) ? -1 : I(0, 3);
    for (bool S_ServerFilter::*flag : {&S_ServerFilter::hideUnreachable, &S_ServerFilter::dedicatedOnly, &S_ServerFilter::hideEmpty, &S_ServerFilter::hideFull,
                                       &S_ServerFilter::noPassword, &S_ServerFilter::sameVersion, &S_ServerFilter::changed})
        w.filter.*flag = P(0.25);
    for (auto &list : w.servers)
        for (int k = I(0, 4); k-- > 0;)
            list.push_back(RollServer());
    for (int k = 0; k < 0x280; ++k)
        w.session.push_back(uint8_t(U32()));
    w.textSeed = U32();
}

// ---- each side's blocks ----
alignas(16) uint8_t g_campaign[2][0x200], g_player[2][0x400], g_play[2][0x40], g_squad[2][0x40], g_store[2][0x40], g_session[2][0x400], g_configs[2][0x400],
    g_app[2][0x100], g_cursorBlock[2][0x100], g_scenes[0x400];
S_vector g_cursorPos, g_move;
bool g_locked[2];
int g_squadCount, g_nextStyle;
template <class T> S_OVec<T> OList(const std::vector<T> &v)
{
    T *p = static_cast<T *>(std::malloc((v.size() + 1) * sizeof(T)));
    std::copy(v.begin(), v.end(), p);
    return S_OVec<T>{0, p, p + v.size(), p + v.size()};
}
// Either side's list at its place.
template <class T> void SetVector(void *at, const std::vector<T> &v)
{
    if (g_side)
        new (at) std::vector<T>(v);
    else
        Ref<S_OVec<T>>(at, 0) = OList(v);
}
template <class T> std::vector<T> GetVector(const void *at)
{
    if (g_side)
        return *static_cast<const std::vector<T> *>(at);
    const S_OVec<T> &o = Ref<S_OVec<T>>(at, 0);
    return std::vector<T>(o.first, o.last);
}

// ---- the servers: told by their tag, never freed ----
const void *g_live[400];
int g_lives;
bool IsLive(const void *p)
{
    for (int k = 0; k < g_lives; ++k)
        if (g_live[k] == p)
            return true;
    return false;
}
void Live(const void *p)
{
    if (p && !IsLive(p) && g_lives < 400)
        g_live[g_lives++] = p;
}
std::string ServerText(const void *p)
{
    if (!p)
        return "none";
    const auto *s = static_cast<const S_ServerEntry *>(p);
    char text[160];
    std::snprintf(text, sizeof text, "s%d[%s %s %x:%d t%d p%u %u/%u %d%d%d%d%d v%d.%d]", s->unknown84, s->name, s->map, unsigned(s->address), s->port,
                  s->gameType, unsigned(s->ping), unsigned(s->players), unsigned(s->maxPlayers), s->dedicated, s->internet, s->password, s->voice, s->listed,
                  s->versionMajor, s->versionMinor);
    return text;
}
bool Deleted(void *p)                                   // (a server: logged and kept)
{
    if (!IsLive(p))
        return false;
    g_log.push_back("deleted " + ServerText(p));
    return true;
}
void __cdecl O_DeleteLogged(void *p)
{
    if (!Deleted(p))
        std::free(p);
}
S_ServerEntry *NewServer(const S_ServerEntry &s)
{
    auto *p = static_cast<S_ServerEntry *>(std::malloc(sizeof(S_ServerEntry)));
    std::memcpy(p, &s, sizeof s);
    Live(p);
    return p;
}

// ---- the maps ----
void *NewMap(const S_MapWorld &m)
{
    if (g_side) {
        auto *p = new C_MpMap(C_str(m.name.c_str()), C_str(m.directory.c_str()));
        p->unknown00 = m.first;
        std::copy(m.ints, m.ints + 6, &p->aircraftAxis);
        p->objectives = m.objectives;
        p->items = m.items;
        p->presets = C_str(m.presets.c_str());
        return p;
    }
    auto *p = static_cast<uint8_t *>(std::calloc(1, 0x48));
    p[0] = m.first;
    new (&Ref<C_str>(p, 1)) C_str(m.name.c_str());
    new (&Ref<C_str>(p, 5)) C_str(m.directory.c_str());
    std::copy(m.ints, m.ints + 6, &Ref<int>(p, 0x0C));
    Ref<S_OVec<S_MpMapObjective>>(p, 0x24) = OList(m.objectives);
    Ref<S_OVec<S_MpMapItem>>(p, 0x34) = OList(m.items);
    new (&Ref<C_str>(p, 0x44)) C_str(m.presets.c_str());
    return p;
}
std::string MapName(const void *m)
{
    return m ? "map " + Quote(g_side ? static_cast<const C_MpMap *>(m)->name : Ref<C_str>(m, 1)) : "none";
}
std::string MapText(const void *m)
{
    const auto *p = static_cast<const C_MpMap *>(m);
    const auto objectives = g_side ? p->objectives : GetVector<S_MpMapObjective>(static_cast<const uint8_t *>(m) + 0x24);
    const auto items = g_side ? p->items : GetVector<S_MpMapItem>(static_cast<const uint8_t *>(m) + 0x34);
    return MapName(m) + " " + std::to_string(*static_cast<const uint8_t *>(m)) + Quote(g_side ? p->directory : Ref<C_str>(m, 5)) + " " +
           Hex(Raw(g_side ? &p->aircraftAxis : &Ref<int>(m, 0x0C), 24)) + " " + Hex(Raw(objectives.data(), objectives.size() * sizeof(S_MpMapObjective))) + " " +
           Hex(Raw(items.data(), items.size() * sizeof(S_MpMapItem))) + Quote(g_side ? p->presets : Ref<C_str>(m, 0x44));
}

// ---- the menu's fields ----
C_MainMenu *M() { return static_cast<C_MainMenu *>(g_menu); }
#define MF(OFF, MEMBER) (*(g_side ? &M()->MEMBER : &Ref<std::remove_reference_t<decltype(M()->MEMBER)>>(g_menu, OFF)))
void *Settings() { return g_side ? static_cast<void *>(M()->m_mpSettings) : Ref<void *>(g_menu, 0x1E4); }
#define ST(OFF, MEMBER) \
    (*(g_side ? &M()->m_mpSettings->MEMBER : &Ref<std::remove_reference_t<decltype(M()->m_mpSettings->MEMBER)>>(Settings(), OFF)))
// The set-up's lists of maps (0: the list's, 1 ..: the rotations').
void *MapsAt(void *settings, int list, int type)
{
    if (!g_side)
        return static_cast<uint8_t *>(settings) + 0x30 + (list ? 0x70 + (list - 1) * 0x50 : 0x1C) + type * 0x14;
    C_MpGameSetup &setup = static_cast<C_MpMenuSettings *>(settings)->m_setup;
    return list ? &setup.rotations[list - 1].types[type].maps : &setup.maps[type].maps;
}
void *ServersAt(void *settings, int kind)
{
    return g_side ? static_cast<void *>(kind == 2 ? &static_cast<C_MpMenuSettings *>(settings)->m_servers2 : &static_cast<C_MpMenuSettings *>(settings)->m_servers)
                  : static_cast<uint8_t *>(settings) + (kind == 2 ? 0x18 : 8);
}
void FillServers(void *settings)
{
    for (int kind = 1; kind <= 2; ++kind) {
        std::vector<S_ServerEntry *> list;
        for (const S_ServerEntry &s : g_w.servers[kind - 1])
            list.push_back(NewServer(s));
        SetVector(ServersAt(settings, kind), list);
    }
}
// What the settings' Reset reads (both sides': from their constructor).
void SettingsReset(void *settings)
{
    const S_World &w = g_w;
    Log("settings Reset");
    auto *const p = static_cast<C_MpMenuSettings *>(settings);
    uint8_t *const setup = static_cast<uint8_t *>(settings) + 0x30;
    (g_side ? p->m_setup.loaded : Ref<bool>(setup, 0)) = true;
    (g_side ? p->m_setup.serverName : Ref<C_str>(setup, 1)) = C_str(w.serverName.c_str());
    (g_side ? p->m_setup.password : Ref<C_str>(setup, 5)) = C_str(w.password.c_str());
    (g_side ? p->m_setup.port : Ref<int>(setup, 0x0C)) = w.port;
    (g_side ? p->m_setup.voiceCodec : Ref<int>(setup, 0x10)) = w.voice;
    (g_side ? p->m_setup.internet : Ref<bool>(setup, 0x14)) = w.internet;
    (g_side ? p->m_setup.dedicated : Ref<bool>(setup, 0x15)) = w.dedicated;
    (g_side ? p->m_setup.gameType : Ref<int>(setup, 0x18)) = w.gameType;
    (g_side ? p->m_setup.rotation : Ref<int>(setup, 0x6C)) = w.rotation;
    std::memcpy(g_side ? p->m_setup.rules : &Ref<S_MpGameRules>(setup, 0x200), w.rules, sizeof w.rules);
    (g_side ? p->m_filter : Ref<S_ServerFilter>(settings, 0x394)) = w.filter;
    for (int t = 0; t < 4; ++t) {
        std::vector<void *> maps;
        for (const S_MapWorld &m : w.maps[t])
            maps.push_back(NewMap(m));
        SetVector(MapsAt(settings, 0, t), maps);
        for (int r = 0; r < 5; ++r) {
            std::vector<void *> picked;
            for (int k : w.picked[r][t])
                picked.push_back(maps[size_t(k)]);
            SetVector(MapsAt(settings, r + 1, t), picked);
        }
    }
}
void SettingsLoad(void *settings)
{
    Log("settings Load");
    auto *const p = static_cast<C_MpMenuSettings *>(settings);
    (g_side ? p->m_setup.serverName : Ref<C_str>(settings, 0x31)) = C_str(g_w.loadedName.c_str());
    (g_side ? p->m_setup.rotation : Ref<int>(settings, 0x9C)) = g_w.loadedRotation;
}
void TC O_SettingsReset(void *s) { SettingsReset(s); }
void TC O_SettingsLoad(void *s) { SettingsLoad(s); }
void TC O_SettingsSave(void *) { Log("settings Save"); }
void ListLoad(void *settings)
{
    Log("LoadServerList");
    FillServers(settings);
}
void TC O_ListLoad(void *s) { ListLoad(s); }
void TC O_ListSave(void *) { Log("SaveServerList"); }
void *TC O_SettingsDelete(void *s, unsigned)
{
    Log("settings deleted");
    return s;
}

// ---- the player, the campaigns, the profile ----
std::string FileText(const char *what, const char *a, const char *b = "") { return std::string(what) + " '" + a + "' '" + b + "'"; }
bool __fastcall O_Date(const char **text, bool file)
{
    Log("GetDateString %d", file);
    *text = g_w.date.c_str();
    return g_w.dateKnown;
}
int __stdcall O_Create(const char *name)
{
    g_log.push_back(FileText("CreateProfile", name));
    return g_w.created;
}
bool __stdcall O_DeleteProfile(const char *name)
{
    g_log.push_back(FileText("DeleteProfile", name));
    return g_w.created == 1;
}
void TC O_Scan(void *, void(__fastcall *callback)(const char *, int), int context)
{
    Log("ScanProfiles");
    for (const std::string &n : g_w.profiles)
        callback(n.c_str(), context);
}
int TC O_Rename(void *, const char *from, const char *to)
{
    g_log.push_back(FileText("Rename", from, to));
    return g_w.renamed;
}
bool TC O_PlayerSave(void *)
{
    Log("player Save");
    return true;
}
bool TC O_LastSave(void *, C_str *mode, C_str *mission, C_str *date)
{
    if (g_w.lastSave) {
        *mode = C_str("Campaign");
        *mission = C_str("Norway 1");
        *date = C_str("today");
    }
    return g_w.lastSave;
}
bool TC O_HasProgress(void *, int campaign)
{
    Log("HasProgress %d", campaign);
    return g_w.progress;
}
int TC O_Best(void *, int campaign) { return g_w.best[campaign & 1]; }
int TC O_Reached(void *, int campaign) { return g_w.reached[campaign & 1]; }
bool TC O_SelectPlayer(void *, const char *name)
{
    g_log.push_back(FileText("SelectPlayer", name ? name : "(none)"));
    return true;
}
void TC O_ResetGame(void *) { Log("ResetGame"); }
int TC O_Difficulty(void *) { return g_w.difficulty; }
void TC O_SetDifficulty(void *, int difficulty) { Log("SetDifficulty %d", difficulty); }
bool TC O_IsLanguage(void *, const char *language)
{
    Log("IsLanguage %s", language);
    return g_w.japan;
}
C_str *TC O_Directory(void *, C_str *out) { return new (out) C_str("PlayersProfiles/x/"); }
C_str SaveName(int a, int b)
{
    char text[40];
    std::snprintf(text, sizeof text, "save %d %d", a, b);
    return C_str(text);
}
C_str *TC O_SaveName(void *, C_str *out, int a, int b) { return new (out) C_str(SaveName(a, b)); }
int Missions(int c)
{
    int n = 0;
    for (int m : g_w.operations[c & 1])
        n += m;
    return n;
}
int TC O_Operations(void *, int c) { return int(g_w.operations[c & 1].size()); }
int TC O_Missions(void *, int c) { return Missions(c); }
int TC O_OperationMissions(void *, int c, int op) { return op >= 0 && op < O_Operations(nullptr, c) ? g_w.operations[c & 1][size_t(op)] : 0; }
int TC O_OperationId(void *, int c, int op) { return 5000 + c * 100 + op; }
int TC O_MissionId(void *, int c, int m) { return 6000 + c * 100 + m; }
C_str g_campaignText;
const C_str &CampaignText(const char *what, int c, int m)
{
    char text[40];
    std::snprintf(text, sizeof text, "%s %d %d", what, c, m);
    g_campaignText = C_str(text);
    return g_campaignText;
}
const C_str *TC O_OperationName(void *, int c, int op) { return &CampaignText("operation", c, op); }
const C_str *TC O_Image(void *, int c, int m) { return &CampaignText("image", c, m); }
int TC O_MissionText(void *, int c, int m, int index)
{
    return index != 1 ? -5 : (c * 7 + m + int(g_w.textSeed % 5)) % 5 ? 0x1195 + (c * 40 + m) * 10 : 0x1194;
}
bool TC O_Advance(void *)
{
    Log("AdvanceToMission");
    return true;
}
bool TC O_Single(void *, int c, int m)
{
    Log("SetupSingleMission %d %d", c, m);
    return true;
}
bool TC O_MovieGet(void *, int index, int *text, C_str *file)
{
    if (index < 0 || size_t(index) >= g_w.movieTexts.size())
        return false;
    *text = g_w.movieTexts[size_t(index)];
    *file = C_str(g_w.movieFiles[size_t(index)].c_str());
    return true;
}
bool TC O_MovieSeen(void *, int index) { return g_w.movieSeen[size_t(index)] != 0; }
bool TC O_IsLocked(void *) { return g_locked[g_side]; }
bool LockWith(const C_str &code)
{
    g_log.push_back("SetParentLock " + Quote(code));
    return g_locked[g_side] = !code.IsEmpty();
}
bool UnlockWith(const C_str &code)
{
    g_log.push_back("ClearParentLock " + Quote(code));
    if (std::strcmp(code.c_str(), "x") == 0)
        g_locked[g_side] = false;
    return !g_locked[g_side];
}
void LastProfile(const C_str &name) { g_log.push_back("SetLastProfile " + Quote(name)); }
bool TC O_Lock(void *, uintptr_t code) { return LockWith(*reinterpret_cast<const C_str *>(&code)); }
bool TC O_Unlock(void *, uintptr_t code) { return UnlockWith(*reinterpret_cast<const C_str *>(&code)); }
void TC O_LastProfile(void *, uintptr_t name) { LastProfile(*reinterpret_cast<const C_str *>(&name)); }
void *__cdecl O_App() { return g_app[0]; }
void RequestLoad(const C_str &name) { g_log.push_back("RequestLoad " + Quote(name)); }
void TC O_RequestLoad(void *, const C_str &name) { RequestLoad(name); }
bool LoadGame(const C_str &name, bool inGame)
{
    g_log.push_back("LoadGame " + Quote(name) + std::to_string(inGame));
    return true;
}
bool TC O_LoadGame(void *, const C_str &name, bool inGame) { return LoadGame(name, inGame); }
void SquadDeleted() { Log("squad soldier deleted"); }
void *TC O_SoldierDelete(void *s, unsigned)
{
    SquadDeleted();
    return s;
}
bool TC O_Reload(void *)
{
    Log("store Reload");
    return true;
}
bool StoreLoad(const C_str &name)
{
    g_log.push_back("store Load " + Quote(name));
    return g_w.storeLoads;
}
bool TC O_StoreLoad(void *, uintptr_t name) { return StoreLoad(*reinterpret_cast<const C_str *>(&name)); }

// ---- the texts, the styles, the options, the cursor ----
C_str TextOf(int id)
{
    char text[24];
    std::snprintf(text, sizeof text, "T%d", id);
    return (uint32_t(id) * 2654435761u + g_w.textSeed) >> 28 < 3 ? C_str("") : C_str(text);
}
C_str *TC O_GetText(void *, C_str *out, int id) { return new (out) C_str(TextOf(id)); }
int __fastcall O_NewStyle(const void *desc)
{
    g_log.push_back("CreateTextStyle " + Hex(Raw(desc, 0x2E)) + " " + Hex(Raw(static_cast<const uint8_t *>(desc) + 0x30, 4)));
    return g_nextStyle++;
}
void __fastcall O_FreeStyle(int style) { Log("ReleaseTextStyle %d", style); }
int __stdcall O_TypeText(int type) { return 700 + type; }
int __stdcall O_CodecText(int codec) { return 800 + codec; }
bool __fastcall O_Utf8(const char *text)
{
    g_log.push_back(FileText("HasUtf8Sequences", text));
    return g_w.utf8;
}
bool OptionsMessage(const S_ControlMessage *m)
{
    Log("options HandleMessage %x", unsigned(m->id));
    return g_w.options;
}
bool TC OH_Message(void *, S_ControlMessage *m) { return OptionsMessage(m); }
bool OptionsBuild(const void *model)
{
    Log("options BuildScreen %s", Name(model).c_str());
    return true;
}
bool TC OH_Build(void *, void *, void *model) { return OptionsBuild(model); }
void TC OH_Dtor(void *) { Log("options deleted"); }
void HintReset(void *hint)
{
    Log("hint Reset");
    auto *const h = static_cast<S_MenuHint *>(hint);
    Ref<int>(hint, 0) = Ref<int>(hint, 4) = Ref<int>(hint, 8) = -1;
    Ref<uint16_t>(hint, 0x0C) = 0;
    (g_side ? h->m_frame : Ref<I3D_frame *>(hint, 0xAC)) = nullptr;
}
void TC O_HintReset(void *hint) { HintReset(hint); }
void HintText(void *hint, const C_str &text, int style)
{
    g_log.push_back("hint SetText " + Quote(text) + " " + std::to_string(style & 0xFF));
    Ref<bool>(hint, 0x0D) = true;
}
void TC O_HintText(void *hint, const C_str &text, int style) { HintText(hint, text, style); }
S_vector *TC O_Position(void *, S_vector *out)
{
    *out = g_cursorPos;
    return out;
}
S_vector *TC O_Move(void *, S_vector *out)
{
    *out = g_move;
    return out;
}
int __cdecl O_Protection() { return 0; }
bool g_noVisual;
I3D_frame *NewVisual(uint32_t) { return g_noVisual ? nullptr : FrameAt(DRAG_FRAME); }
uint32_t __stdcall F_VisualType(void *f)
{
    Log("%s GetVisualType", Name(f).c_str());
    return 7;
}
void __stdcall F_OwnMesh(void *f) { Log("%s DuplicateMesh", Name(f).c_str()); }
void __stdcall M_Materials(void *) { Log("mesh DuplicateMaterials"); }
void *g_meshVt[16], *g_mesh[4] = {g_meshVt};

// ---- the network ----
template <class T> std::string FnText(T f) { return Word(reinterpret_cast<uintptr_t>(f)); }
void NetClose(int now) { Log("net Close %d", now & 0xFF); }
void NetLog(const char *what, const void *callback, const void *server) { g_log.push_back(std::string(what) + " " + FnText(callback) + " " + ServerText(server)); }
void TC N_Close(void *, int now) { NetClose(now); }
void TC N_Search(void *, const void *callback) { NetLog("SearchServers", callback, nullptr); }
void TC N_Ping(void *, const void *callback, const void *server) { NetLog("PingServer", callback, server); }
void NetPings(const void *callback, const void *list)
{
    NetLog("PingServers", callback, nullptr);
    for (const S_ServerEntry *s : GetVector<S_ServerEntry *>(list))
        g_log.push_back(" " + ServerText(s));
}
void TC N_Pings(void *, const void *callback, const void *list) { NetPings(callback, list); }
int TC N_Query(void *, const void *callback, const void *server)
{
    NetLog("QueryServerStatus", callback, server);
    return 0;
}
int TC N_Connect(void *, const uint8_t *server)
{
    Log("Connect session + %x", unsigned(server - g_session[g_side]));
    return 0;
}
int TC N_Host(void *, const void *desc, int firewall)
{
    g_log.push_back("Host " + std::to_string(firewall & 0xFF) + " " + Hex(Raw(desc, 0x168)));
    return g_w.hostAnswer;
}
bool TC N_HostDedicated(void *, int firewall)
{
    Log("HostDedicated %d", firewall & 0xFF);
    return g_w.host;
}
bool TC N_Firewall(void *, int port)
{
    Log("FirewallBlocks %d", port & 0xFFFF);
    return g_w.firewall;
}
void TC N_Poll(void *) { Log("PollSearch"); }
// The session's Reset: some of its defaults.
void SessionReset(void *session)
{
    Log("session Reset");
    std::memset(static_cast<uint8_t *>(session) + 4, 0, 0x214);
    std::memset(static_cast<uint8_t *>(session) + 0x220, 0, 0x60);
    SetVector(static_cast<uint8_t *>(session) + 0x280, std::vector<void *>());
}
void TC O_SessionReset(void *session) { SessionReset(session); }

// ---- what the controls and the menu answer ----
int g_value, g_server;
uint32_t g_index;
std::string g_text;
std::vector<S_ServerEntry *> Servers(int kind) { return GetVector<S_ServerEntry *>(ServersAt(Settings(), kind)); }
S_ServerEntry *ServerPicked()
{
    const std::vector<S_ServerEntry *> list = Servers(ST(0x04, m_listKind));
    return g_server >= 0 && size_t(g_server) < list.size() ? list[size_t(g_server)] : nullptr;
}
void Asked(S_ControlMessage *m, int answer)
{
    const int values[] = {0, 1, 2, 3, 0, 1, g_value, g_value, -1, 99};
    const uint32_t value = uint32_t(values[size_t(answer) % 10]);
    switch (m->id & CONTROL_MSG_MASK) {
    case CONTROL_MSG_GET_TEXT:
        m->text = C_str(g_text.c_str());
        m->value = value;
        break;
    case CONTROL_MSG_GET_SELECTED:
        m->value = uint32_t(g_value);
        m->value2 = reinterpret_cast<uintptr_t>(ServerPicked());
        break;
    case CONTROL_MSG_GET_NUMBER:
        m->value = value + 1;
        m->value2 = value;
        break;
    case CONTROL_MSG_GET_CHECKED:
    case CONTROL_MSG_GET_SORT:
    case CONTROL_MSG_GET_ENTRY_COUNT:
        m->value = value;
        break;
    default:
        break;
    }
}
void MenuAsked(S_ControlMessage *m) { Asked(m, Answer()); }
std::string PartName(const void *p) { return p && p == g_menu ? "menu" : p == g_scenes ? "scene" : ""; }
bool NeverMissing(const char *name)
{
    const std::string n = name;
    return n == "blong" || n == "bshort";
}
std::string MenuValue2(const S_ControlMessage &m)
{
    const uint32_t code = m.id & CONTROL_MSG_MASK;
    if (m.target && (code == CONTROL_MSG_ADD_ENTRY || code == CONTROL_MSG_ADD_CURRENT_ENTRY))
        return (m.target == PICKED ? MapName : ServerText)(reinterpret_cast<const void *>(m.value2));
    if (code == CONTROL_MSG_SET_FORBIDDEN || code == CONTROL_MSG_ADD_FRAME)
        return std::string("'") + reinterpret_cast<const char *>(m.value2) + "'";
    if (code == CONTROL_MSG_SET_NUMBER && m.target == 0x24711000)   // (its text)
        return "-";
    return Value2Text(m);
}

// ---- the controls ----
int g_highlight;                                        // (the dragged line's frame; below 0: none)
class C_LineFake : public C_Fake<C_Control> {
public:
    using C_Fake<C_Control>::C_Fake;
    I3D_frame *GetHighlightFrame() const override { return g_highlight < 0 ? nullptr : FrameAt(g_highlight); }
};
void *g_lineVt[64];
void *TC OL_Highlight(void *) { return g_highlight < 0 ? nullptr : FrameAt(g_highlight); }
void *MakeControl(uint32_t id, int type, int index, uint32_t parentId = 0, bool shown = true)
{
    void *const parent = parentId ? MakeControl(parentId, 0, -1) : nullptr;
    if (g_side) {
        C_Control *c = new C_LineFake(nullptr, id, static_cast<C_Control *>(parent));
        c->m_type = type;
        c->m_index = index;
        c->m_shown = shown;
        g_fakes[1].push_back(c);
        return c;
    }
    void *c = NewControl(id, shown);
    Ref<void *>(c, 0) = g_lineVt;
    Ref<void *>(c, 0x4C) = parent;
    Ref<int>(c, 0x54) = type;
    Ref<int>(c, 0x5C) = index;
    return c;
}
// The controls the menu looks up (their kinds), what is missing or of another kind drawn once.
struct S_Known {
    uint32_t id;
    int type;
};
std::vector<S_Known> g_known;
void RollKnown()
{
    g_known.clear();
    const auto add = [](uint32_t id, int type) {
        if (id == 0x28200000 || !P(0.04))
            g_known.push_back(S_Known{id, P(0.04) ? Pick({0, 9, 0xE, 0x28, 0x10, 0x24}) : type});
    };
    add(0x28200000, 3);
    add(0x2C100000, 0x10);
    add(0x2C200000, 0xE);
    for (uint32_t k = 3; k <= 8; ++k)
        add(0x2C000000 | k << 20, 0x24);
    add(0x24200000, 0x10);
    add(0x24400000, 0x24);
    add(0x24500000, 0x24);
    add(0x24800000, 0x10);
    for (uint32_t k = 1; k <= 18; ++k)
        add(0x24700000 | k << 12, k == 1 ? 0x28 : k == 3 || k == 9 || (k >= 13 && k <= 16) ? 0x27 : 0xE);
}

// ---- the callbacks ----
struct S_Callback {
    const char *name;
    ControlCallback port;
    uint32_t orig;
    bool none;                                          // (a control is asked for, or not used)
    std::vector<uint32_t> ids, notifies;
};
std::vector<uint32_t> Range(uint32_t first, uint32_t step, int count)
{
    std::vector<uint32_t> out;
    for (int k = 0; k < count; ++k)
        out.push_back(first + step * uint32_t(k));
    return out;
}
std::vector<uint32_t> Join(std::vector<uint32_t> a, const std::vector<uint32_t> &b)
{
    a.insert(a.end(), b.begin(), b.end());
    return a;
}
std::vector<S_Callback> g_callbacks;
void MakeCallbacks()
{
#define CB(NAME, AT, NONE, IDS, ...)                                                             \
    g_callbacks.push_back(S_Callback{#NAME, &C_MainMenu::NAME, AT, NONE, IDS, {__VA_ARGS__}}); \
    NameFn(&C_MainMenu::NAME, AT, #NAME)
    const std::vector<uint32_t> any = {0x4100000};
    CB(OnMainShown, 0x006276a0, true, any, 0);
    CB(OnProfileShown, 0x006237e0, true, any, 0);
    CB(OnProfileButton, 0x006214d0, false, Join({0x8100000, 0x8100000, 0x8100000, 0x8100005}, Range(0x8700000, 0x100000, 4)), CONTROL_NOTIFY_RETURN,
       CONTROL_NOTIFY_RETURN, CONTROL_NOTIFY_ESCAPE, CONTROL_NOTIFY_CLICK);
    CB(OnProfileList, 0x00623b40, true, (std::vector<uint32_t>{0x8200000, 0x8200008}), CONTROL_NOTIFY_CLICK, CONTROL_NOTIFY_13, CONTROL_NOTIFY_02);
    CB(OnDifficulty, 0x00622b50, true, Join({0x8200000, 0x8300008}, Range(0x8300000, 0x100000, 5)), CONTROL_NOTIFY_CLICK);
    CB(OnSingleplayerShown, 0x0063b7f0, true, any, 0);
    CB(OnSingleplayerButton, 0x0063b9a0, true, Join({0xC300000, 0xC500003}, Range(0xC400000, 0x100000, 9)), CONTROL_NOTIFY_CLICK, CONTROL_NOTIFY_ENTER,
       CONTROL_NOTIFY_LEAVE);
    CB(OnMissionPick, 0x0063b310, true, (std::vector<uint32_t>{0x14701000, 0x14802000}), CONTROL_NOTIFY_CLICK);
    CB(OnOperationPick, 0x0063af20, true, (std::vector<uint32_t>{0x14701000, 0x14802000}), CONTROL_NOTIFY_CLICK);
    CB(OnCinematicsHidden, 0x00615660, true, any, 0);
    CB(OnCinematicsShown, 0x00615820, true, any, 0);
    CB(OnMoviePlay, 0x00615450, true, any, 0);
    CB(OnMoviePick, 0x00615470, true, any, 0);
    CB(OnBrowserShown, 0x006356d0, true, any, 0);
    CB(OnBrowserTick, 0x00635ba0, true, any, 0);
    CB(OnServerSort, 0x00636640, true, Join({0x20200000, 0x20200000}, Range(0x20300000, 0x100000, 6)), 0);
    CB(OnServerPicked, 0x006360c0, false, (std::vector<uint32_t>{0x20900000}), CONTROL_NOTIFY_0E);
    CB(OnServerJoin, 0x00636280, true, any, 0);
    CB(OnServerCountChanged, 0x006364b0, true, any, 0);
    CB(OnRestoreList, 0x00634f90, true, any, 0);
    CB(OnRefreshList, 0x00635360, true, any, 0);
    CB(OnFavoriteToggle, 0x00634950, true, any, 0);
    CB(OnFavorites, 0x00634b30, true, any, 0);
    CB(OnCreateServerShown, 0x0062c2a0, true, any, 0);
    CB(OnCreateServerHidden, 0x0062c290, true, any, 0);
    CB(OnHostNameChanged, 0x0062ca80, false, (std::vector<uint32_t>{0x24100000}), CONTROL_NOTIFY_0B, CONTROL_NOTIFY_0B, CONTROL_NOTIFY_CLICK);
    CB(OnServerStyleChanged, 0x0062cd50, false, (std::vector<uint32_t>{0x24200000}), CONTROL_NOTIFY_CHANGED);
    CB(OnServerOptionChanged, 0x0062d490, true, Join(Join({0x24400000, 0x24400000, 0x24400000, 0x24500000, 0x24800000, 0x24900000, 0x2470D004, 0x24713000}, Range(0x24701000, 0x1000, 18)), {}),
       CONTROL_NOTIFY_CHANGED);
    CB(OnMapPresetPicked, 0x0062c970, true, (std::vector<uint32_t>{0x25200000}), CONTROL_NOTIFY_0E);
    CB(OnMapLineDoubleClick, 0x0062ca10, false, (std::vector<uint32_t>{PICKED | 0x10, PICKED | 0x20, 0x24302010, 0x24305010}), CONTROL_NOTIFY_13, CONTROL_NOTIFY_13,
       CONTROL_NOTIFY_CLICK);
    CB(OnPasswordInput, 0x00637a40, true, (std::vector<uint32_t>{0x28200000, 0x28300000, 0x28400000, 0x28500000}), CONTROL_NOTIFY_RETURN, CONTROL_NOTIFY_ESCAPE,
       CONTROL_NOTIFY_CLICK);
    CB(OnFiltersShown, 0x00638aa0, true, any, 0);
    CB(OnFiltersAccept, 0x00638910, true, any, 0);
    CB(OnGameInfoRefresh, 0x006319a0, true, any, 0);
    CB(OnGameInfoTick, 0x00631c20, true, any, 0);
    CB(OnConnectHidden, 0x00632270, true, any, 0);
    CB(OnConnectTick, 0x00632560, false, (std::vector<uint32_t>{0x34000000, 0x34000000, 0x34000000, 0x30000000}), 0);
    CB(OnAddServerButton, 0x00637510, true, (std::vector<uint32_t>{0x38400000, 0x38400000, 0x38500000, 0x38300000}), CONTROL_NOTIFY_CLICK);
    NameFn(&C_MainMenu::OnMapLineDragStart, 0x0062e870, "OnMapLineDragStart");
    NameFn(&C_MainMenu::OnMapLineDragMove, 0x0062e9f0, "OnMapLineDragMove");
    NameFn(&C_MainMenu::OnMapLineDrop, 0x0062eb60, "OnMapLineDrop");
    NameFn(&C_MainMenu::OnServerFound, 0x00635b70, "OnServerFound");
    NameFn(&C_MainMenu::IgnoreServer, 0x00635980, "IgnoreServer");
    NameFn(&C_MainMenu::OnGameInfoStatus, 0x00631c60, "OnGameInfoStatus");
}

// ---- a side's start, what is logged ----
void StartWorld()
{
    const S_World &w = g_w;
    const int s = g_side;
    g_lives = 0;
    g_locked[s] = w.locked;
    g_nextStyle = 40;
    std::memset(g_player[s], 0, sizeof g_player[s]);
    new (g_player[s]) C_str(w.player.c_str());
    for (int k = 0; k < 5; ++k) {
        Ref<int>(g_player[s], 0x0C + uint32_t(k) * 8) = w.slotMission[k];
        new (&Ref<C_str>(g_player[s], 0x10 + uint32_t(k) * 8)) C_str(w.slotFile[k].c_str());
    }
    std::vector<C_MovieList::S_Movie> movies(w.movieTexts.size());
    SetVector(g_player[s] + (s ? offsetof(C_PlayerProfile, m_movies) : 0x100), movies);
    SetVector(g_campaign[s] + 4, std::vector<void *>(size_t(w.campaigns), nullptr));
    (s ? g_gameProfile.m_campaign->m_current : Ref<int>(g_campaign[0], 0xE8)) = w.current;
    Ref<int>(g_play[s], 4) = w.single;
    Ref<int>(g_play[s], 8) = w.mode;
    SetVector(g_store[s], std::vector<void *>(size_t(w.roster), nullptr));
    g_squadCount = w.squad;
    if (!s)
        Ref<S_OVec<void *>>(g_squad[0], 4) = OList(std::vector<void *>(size_t(w.squad), g_app));
    uint8_t *const session = g_session[s];
    std::memset(session, 0, sizeof g_session[s]);
    std::copy(w.session.begin() + 4, w.session.begin() + 0x218, session + 4);
    Ref<bool>(session, 0x170) = w.session[0x170] & 1;
    Ref<int>(session, 0x174) = w.session[0x174] % 3;
    std::copy(w.session.begin() + 0x220, w.session.end(), session + 0x220);
    new (&Ref<C_str>(session, 0x218)) C_str("old");
    SetVector(session + 0x280, std::vector<void *>());
    Ref<int>(g_app[s], s ? offsetof(C_GameApp, m_pendingCommand) : 4) = 0;
    (s ? g_gameProfile.m_unicodeFont : *OriginalAt<bool *>(0x008aea3c)) = w.unicode;
    (s ? g_sessionPasswordSet : *OriginalAt<bool *>(0x008ae5c2)) = false;
    (s ? g_netPollTime : *OriginalAt<int *>(0x0083fe08)) = 15;
    (s ? g_connectStyle : *OriginalAt<int *>(0x0083fdd0)) = -1;
    int *const styles = s ? g_gameInfoStyles : OriginalAt<int *>(0x008aca88);
    std::fill(styles, styles + 12, -1);
    (s ? reinterpret_cast<void *&>(g_gameInfoStatus) : *OriginalAt<void **>(0x008acab8)) = nullptr;
}
int &JoinStatus() { return *(g_side ? &g_netGame.m_joinStatus : OriginalAt<int *>(0x0097d070 + 0x5044)); }
bool &PasswordSet() { return *(g_side ? &g_sessionPasswordSet : OriginalAt<bool *>(0x008ae5c2)); }
void Snap()
{
    SnapMenu();
    const C_OptionsHandler *options = g_side ? M()->m_options : Ref<C_OptionsHandler *>(g_menu, 0x1D0);
    Log("step %d connect %d wait %d search %d sort %d mission %d progress %d single %d operation %d startable %d firewall %d fill %d password %d poll %d",
        MF(0x1C8, m_step), MF(0x1F4, m_connectState), MF(0x1FC, m_connectWait), MF(0x200, m_searchTime), MF(0x204, m_sortTime), MF(0x208, m_mission),
        MF(0x20C, m_progress), MF(0x1F8, m_singleMissions), MF(0x210, m_operationPicked), MF(0x212, m_startable), MF(0x1F0, m_openFirewall),
        options ? Ref<bool>(options, 8) : -1, PasswordSet(), g_side ? g_netPollTime : *OriginalAt<int *>(0x0083fe08));
    const uint8_t *const hint = g_side ? reinterpret_cast<const uint8_t *>(&M()->m_hint) : static_cast<const uint8_t *>(g_menu) + 0x40;
    Log("hint %d %d %d %d %d %s", Ref<int>(hint, 0), Ref<int>(hint, 4), Ref<int>(hint, 8), hint[0x0C], hint[0x0D],
        Name(g_side ? M()->m_hint.m_frame : Ref<I3D_frame *>(hint, 0xAC)).c_str());
    g_log.push_back("names " + Quote(MF(0x1E8, m_movie)) + Quote(MF(0x1EC, m_saveName)) + Quote(MF(0x213, m_profileName)) + " server " +
                    ServerText(MF(0x21C, m_server)));
    std::string line = "found";
    for (const S_ServerEntry *e : GetVector<S_ServerEntry *>(g_side ? static_cast<void *>(&M()->m_foundServers) : static_cast<uint8_t *>(g_menu) + 0x1D4))
        line += " " + ServerText(e);
    g_log.push_back(line);
    const uint8_t *const session = g_session[g_side];
    Log("play %d %d campaign %d app %d style %d status %d", Ref<int>(g_play[g_side], 4), Ref<int>(g_play[g_side], 8),
        g_side ? g_gameProfile.m_campaign->m_current : Ref<int>(g_campaign[0], 0xE8), Ref<int>(g_app[g_side], g_side ? offsetof(C_GameApp, m_pendingCommand) : 4),
        g_side ? g_connectStyle : *OriginalAt<int *>(0x0083fdd0), (g_side ? static_cast<void *>(g_gameInfoStatus) : *OriginalAt<void **>(0x008acab8)) != nullptr);
    g_log.push_back("session " + Hex(Raw(session + 4, 0x214)) + Quote(Ref<C_str>(session, 0x218)) + Hex(Raw(session + 0x220, 0x60)));
    for (const void *m : GetVector<void *>(session + 0x280))
        g_log.push_back(" " + MapText(m));
    void *const settings = Settings();
    if (!settings)
        return;
    Log("kind %d counts %d %d", ST(0x04, m_listKind), ST(0x28, m_serverCount), ST(0x2C, m_playerCount));
    for (int kind = 1; kind <= 2; ++kind) {
        line = "servers";
        for (const S_ServerEntry *e : Servers(kind)) {
            Live(e);
            line += " " + ServerText(e);
        }
        g_log.push_back(line);
    }
    g_log.push_back("setup " + Quote(ST(0x31, m_setup.serverName)) + Quote(ST(0x35, m_setup.password)) + " " + std::to_string(ST(0x3C, m_setup.port)) + " " +
                    std::to_string(ST(0x40, m_setup.voiceCodec)) + " " + std::to_string(ST(0x44, m_setup.internet)) + std::to_string(ST(0x45, m_setup.dedicated)) +
                    " " + std::to_string(ST(0x48, m_setup.gameType)) + " " + std::to_string(ST(0x9C, m_setup.rotation)) + " " +
                    Hex(Raw(&ST(0x230, m_setup.rules[0]), 4 * sizeof(S_MpGameRules))) + " filter " + Hex(Raw(&ST(0x394, m_filter), 15)));
    line = "maps";
    for (int list = 0; list < 6; ++list)
        for (int t = 0; t < 4; ++t) {
            line += " |";
            for (const void *m : GetVector<void *>(MapsAt(settings, list, t)))
                line += MapName(m).substr(4);
        }
    g_log.push_back(line);
}

// ---- a server's status ----
struct S_StatusWorld {
    std::vector<S_StatusPlayer> players;
    int ints[22];
};
S_StatusWorld RollStatus()
{
    S_StatusWorld s;
    for (int k = I(0, 4); k-- > 0;) {
        S_StatusPlayer p;
        std::memset(&p, 0, sizeof p);
        p.kills = I(-2, 99);
        p.points = I(-2, 99);
        p.team = I(-1, 3);
        std::strcpy(p.name, P(0.2) ? "" : Pick({"Joe", "A player", "J"}));
        s.players.push_back(p);
    }
    for (int &v : s.ints)
        v = P(0.4) ? 0 : I(-1, 99);
    return s;
}
void *NewStatus(const S_StatusWorld &s)
{
    static_assert(offsetof(S_ServerStatus, maxClients) == 0x10 && sizeof(S_StatusPlayer) == 0x5C, "the original's status");
    auto *p = static_cast<uint8_t *>(std::calloc(1, 0x100));
    SetVector(p + (g_side ? offsetof(S_ServerStatus, players) : 0), s.players);
    std::memcpy(p + 0x10, s.ints, sizeof s.ints);
    return p;
}

// The callbacks that do something only at a step of the menu's, or with some server: most times they are called at one.
bool IsSteered(uint32_t orig)
{
    for (uint32_t at : {0x006214d0u, 0x00623b40u, 0x00622b50u, 0x00637a40u, 0x00634950u, 0x00634b30u, 0x00635ba0u, 0x00637510u})
        if (at == orig)
            return true;
    return false;
}
struct S_Step {
    int op, value, server, index, poke, pokeValue, top, highlight, moves;
    size_t callback;
    uint32_t id, notify, message, over[3];
    int overIndex[3];
    bool none, shown, parent, visual, steered;
    unsigned time, seed;
    S_vector pos[3], move;
    std::string text;
    S_ServerEntry found;
    S_StatusWorld status;
};
const uint32_t MESSAGES[] = {
    MENU_MSG_ESCAPE, MENU_MSG_ESCAPE, MENU_MSG_ESCAPE, 0x200003A, 0x2000075, 0x2000017, 0x20000C3, MENU_MSG_OPEN_POPUP, 0x200001E, 0x200001E, 0x2000031, 0x2000033,
    0x2000033, 0x2000070, 0x2000074, MENU_MSG_SECRET_KEY, MENU_MSG_SECRET_KEY, 0x2000099, 0x200009A, 0x2000069, 0x200009B, 0x2000029, 0x2000029, 0x20000CA, 0x20000CB,
    0x20000C9, 0x200002A, 0x200002A, 0x2000027, 0x2000098, 0x2000028, MENU_MSG_BACK, 0x2000071};
S_vector RollCursor()
{
    // (The two areas, their edges, elsewhere.)
    const float xs[] = {0.08f, 0.26f, 0.28f, 0.46f, 0.1f, 0.2f, 0.3f, 0.4f, 0.3f, 0.4f, 0.15f, 0.27f}, ys[] = {-0.3f, -0.68f, -0.5f, -0.4f, -0.5f, -0.6f, -0.1f, -0.8f};
    return S_vector(Pick(xs), Pick(ys), F(-1, 1));
}
S_Step RollStep()
{
    S_Step s;
    s.op = P(0.02) ? 50 : P(0.15) ? 0 : I(0, 29);
    s.callback = size_t(I(0, int(g_callbacks.size()) - 1));
    if (P(0.4))                                         // (those with the most ways)
        while (!IsSteered(g_callbacks[s.callback].orig))
            s.callback = size_t(I(0, int(g_callbacks.size()) - 1));
    s.steered = P(0.8);
    s.seed = U32();
    const S_Callback &c = g_callbacks[s.callback];
    s.id = P(0.97) ? c.ids[size_t(I(0, int(c.ids.size()) - 1))] : g_callbacks[size_t(I(0, int(g_callbacks.size()) - 1))].ids[0];
    s.notify = c.notifies[size_t(I(0, int(c.notifies.size()) - 1))];
    s.none = c.none && P(0.05);
    s.shown = P(0.9);
    s.parent = P(0.9);
    s.visual = P(0.9);
    s.time = unsigned(P(0.2) ? Pick({10, 11, 1000, 1001, 15000, 15001}) : I(0, 400));
    s.value = P(0.9) ? I(0, 4) : Pick({-1, 5, 7});
    s.server = I(-1, 3);
    s.index = P(0.9) ? I(0, 8) : Pick({-1, 20});
    s.message = Pick(MESSAGES) | (P(0.2) ? 0x4001000u : 0u);
    s.top = P(0.05) ? 0 : I(1, 14);
    if ((s.message & CONTROL_MSG_MASK) == MENU_MSG_SECRET_KEY && (P(0.5) || !s.top))
        s.top = 5;
    s.highlight = P(0.1) ? -1 : 4 + I(0, 2);
    s.moves = I(0, 2);
    for (int k = 0; k < 3; ++k) {
        s.over[k] = P(0.1) ? 0 : P(0.8) ? PICKED | uint32_t(I(1, 5)) << 4 : 0x24302010;
        s.overIndex[k] = I(0, 7);
        s.pos[k] = RollCursor();
    }
    s.move = S_vector(F(-1, 1), F(-1, 1), F(-1, 1));
    s.text = Pick({"", "x", "Player", "New name", "Name  ", "  ", " a b ", "name\t ", "e\xE9 ", "\xA0", "1.2.3.4", "255.255.255.255", "10.0.0.1", "300.5.6.70000", "7.8", "11001",
                   "x1", "99999"});
    s.found = RollServer();
    s.status = RollStatus();
    s.poke = P(0.5) ? I(0, 14) : -1;
    s.pokeValue = U32() >> 4;
    return s;
}
// Some of the menu's state changed.
void Poke(const S_Step &s)
{
    const int v = s.pokeValue;
    const int steps[] = {0, 0, 1, 2, 3, 4, 5, 6, 7, 9};
    switch (s.poke) {
    case 0:
    case 1:
    case 2:
        MF(0x1C8, m_step) = steps[v % 10];
        break;
    case 3:
    case 4:
        MF(0x1F4, m_connectState) = v % 10;
        MF(0x1FC, m_connectWait) = v / 10 % 4 ? 0 : v % 500;
        break;
    case 5:
        MF(0x200, m_searchTime) = v % 15100;
        MF(0x204, m_sortTime) = v % 1100;
        break;
    case 6:
        Ref<int>(g_session[g_side], 0x174) = v % 3;
        break;
    case 7:
        MF(0x21C, m_server) = ServerPicked();
        break;
    case 8:
        MF(0x212, m_startable) = v % 4 != 0;
        break;
    case 9:
        PasswordSet() = v & 1;
        break;
    case 10:
        JoinStatus() = v % 10;
        MF(0x1F4, m_connectState) = 2;
        MF(0x1FC, m_connectWait) = 0;
        break;
    case 11:
        Ref<int>(g_session[g_side], 4) = v % 4;
        Ref<bool>(g_session[g_side], 0x170) = v >> 4 & 1;
        MF(0x1F4, m_connectState) = v >> 5 & 1 ? 0 : 3;
        MF(0x1FC, m_connectWait) = 0;
        break;
    case 12:
        MF(0x208, m_mission) = v % 9 - 1;
        Ref<int>(g_play[g_side], 4) = v >> 8 & 1;
        Ref<int>(g_play[g_side], 8) = v >> 9 & 3;
        break;
    case 13:
        MF(0x1F8, m_singleMissions) = v % 4 != 0;
        MF(0x20C, m_progress) = v & 16 ? 100 : v % 5;
        break;
    case 14:
        MF(0x1EC, m_saveName) = C_str(v % 3 ? "last.sav" : "");
        break;
    default:
        break;
    }
}
void Steer(uint32_t orig, const S_Step &s)
{
    const int v = s.pokeValue;
    switch (orig) {
    case 0x006214d0:                                    // a profile's name typed
        MF(0x1C8, m_step) = 1 + v % 2;
        break;
    case 0x00623b40:                                    // the profile's own line
        MF(0x213, m_profileName) = C_str(v % 4 ? s.text.c_str() : "Player");
        break;
    case 0x00622b50:                                    // a difficulty picked
        MF(0x1C8, m_step) = 3;
        break;
    case 0x00637a40:                                    // a server's password, the parental lock's code
        MF(0x1C8, m_step) = v % 3 ? 7 : 0;
        break;
    case 0x00634950:                                    // a favourite added, removed
    case 0x00634b30:
        ST(0x04, m_listKind) = v % 8 == 7 ? 0 : 1 + v % 2;
        MF(0x21C, m_server) = ServerPicked();
        break;
    case 0x00635ba0: {                                  // the servers found listed: one listed already among them
        const int browser[] = {0, 5, 5, 6, 4, 9};
        MF(0x1C8, m_step) = browser[v % 6];
        Ref<int>(g_session[g_side], 0x174) = v / 6 % 3;
        if (v >> 8 & 1)
            MF(0x200, m_searchTime) = 14900;
        if (S_ServerEntry *const e = ServerPicked()) {
            PasswordSet() = false;
            g_side ? C_MainMenu::OnServerFound(e) : OFast<void>(0x00635b70, e);
        }
        break;
    }
    default:
        break;
    }
}
size_t PickedMaps()
{
    const int rotation = ST(0x9C, m_setup.rotation), type = ST(0x48, m_setup.gameType);
    return GetVector<void *>(MapsAt(Settings(), rotation + 1, type >= 0 && type < 3 ? type : 3)).size();
}
void Test(std::vector<std::string> *logs)
{
    static char names[FRAMES][12];
    RollWorld();
    g_side = 0;
    RollMenu(P(0.1) ? 40 : 0, P(0.3) ? 10 : 0, P(0.1) ? 40 : 0);
    for (int k = 0; k < FRAMES; ++k) {
        std::snprintf(names[k], sizeof names[k], "m.name%d", k);
        Ref<void *>(FrameAt(k), 0x1E0) = g_mesh;
        Ref<const char *>(FrameAt(k), 0xE8) = names[k];
        Ref<int16_t>(FrameAt(k), 0xE6) = int16_t(k % 3);
    }
    g_arenaStart = g_arena;
    RollKnown();
    g_versionMajor = *OriginalAt<int *>(0x00845070) = 2;
    g_versionMinor = *OriginalAt<int *>(0x00845074) = 12;
    const bool build = P(0.5), stop = P(0.3), noMenu = P(0.03);
    std::vector<S_Step> steps;
    for (int k = I(3, 24); k-- > 0;)
        steps.push_back(RollStep());
    for (int side = 0; side < 2; ++side) {
        C_MainMenu *p = StartMenu<C_MainMenu>(side, 0x240, 1);
        void *const o = g_menu;
        if (!side) {
            Ref<uint32_t>(o, 0) = 0x00815e30;
            Ref<int>(o, 0x40) = Ref<int>(o, 0x44) = Ref<int>(o, 0x48) = -1;
            Ref<int>(o, 0x1F4) = 5;
            Ref<int>(o, 0x208) = Ref<int>(o, 0x20C) = -1;
        }
        (side ? reinterpret_cast<void *&>(g_menuState) : *OriginalAt<void **>(0x008ae5f8)) = noMenu ? nullptr : side ? static_cast<void *>(PortMenu()) : o;
        Ref<void *>(g_menu, side ? offsetof(C_MenuState, m_scene) : 0x30) = g_scenes;
        Ref<void *>(g_menu, side ? offsetof(C_MenuState, m_cursor) : 0xF4) = g_cursorBlock[side];
        StartWorld();
        Log("OnStart %d", side ? p->OnStart(nullptr) : OThis<bool>(0x006264c0, o, nullptr));
        Ref<bool>(side ? p->m_options : Ref<void *>(o, 0x1D0), 8) = false;
        if (g_w.textSeed & 3)
            FillServers(Settings());
        for (const S_Known &k : g_known)
            g_found[side][k.id] = MakeControl(k.id, k.type, -1);
        Snap();
        if (build) {
            Log("BuildScreens %d", side ? p->BuildScreens() : OThis<bool>(0x006271e0, o));
            Snap();
        }
        const auto call = [&](ControlCallback port, uint32_t orig, void *control, uint32_t notify = 0, uint32_t value = 0) {
            return side ? port(p, p, static_cast<C_Control *>(control), notify, value) : OThis<bool>(orig, o, o, control, notify, value);
        };
        for (const S_Step &s : steps) {
            Log("step %d poke %d", s.op, s.poke);
            g_value = s.value;
            g_server = s.server;
            g_text = s.text;
            g_highlight = s.highlight;
            g_noVisual = !s.visual;
            g_move = s.move;
            g_cursorPos = s.pos[2];
            Poke(s);
            void *const top = s.top ? NewScreenWith(uint32_t(s.top) << 26 | 0x3000, {}) : nullptr;
            ShowScreens(top ? std::vector<void *>{NewScreenWith(0x4000000, {}), top} : std::vector<void *>());
            switch (s.op) {
            case 0:
            case 1:
            case 2:
            case 3:
            case 4:
            case 5: {
                S_ControlMessage m;
                m.id = s.message;
                m.value = uint32_t(s.value);
                Log("message %x top %d", unsigned(m.id), s.top);
                side ? p->OnMessage(&m) : OThis<void>(0x00626ca0, o, &m);
                for (char *name : {reinterpret_cast<char *>(g_session[side]) + 8, reinterpret_cast<char *>(g_session[side]) + 108})
                    if ((m.id & CONTROL_MSG_MASK) == 0x2000029) {
                        const size_t size = name == reinterpret_cast<char *>(g_session[side]) + 8 ? 100 : 260, length = strnlen(name, size);
                        std::memset(name + length, 0, size - length);
                    }
                break;
            }
            case 6: {                                   // a map line dragged
#ifdef HD2_DEDICATED   // (the server has no cursor: its menus are never dragged; the original reads an unset place)
                break;
#endif
                const uint32_t line = s.over[2] ? s.over[2] : 0x24303020;
                void *const c = MakeControl(line, 0x14, s.index);
                Log("OnMapLineDragStart %d", call(&C_MainMenu::OnMapLineDragStart, 0x0062e870, c));
                const uint8_t *const hint = side ? reinterpret_cast<const uint8_t *>(&p->m_hint) : static_cast<const uint8_t *>(o) + 0x40;
                for (int k = 0; k <= s.moves; ++k) {
                    Snap();
                    const bool drop = k == s.moves;
                    g_cursorPos = s.pos[k];
                    // (Over a line there is: after a drop on the picked ones there is one more.)
                    const size_t maps = PickedMaps() + (drop && Ref<int>(hint, 4) ? 1 : 0);
                    const bool over = s.over[k] && Ref<int>(hint, 0) >= 0 && maps;
                    g_found[side][0x24307FF0] = over ? MakeControl(s.over[k], 0x14, s.overIndex[k] % int(maps)) : nullptr;
                    Ref<uint32_t>(g_cursorBlock[side], HOVERED_ID_AT(side)) = 0x24307FF0;
                    drop ? Log("OnMapLineDrop %d", call(&C_MainMenu::OnMapLineDrop, 0x0062eb60, c))
                         : Log("OnMapLineDragMove %d", call(&C_MainMenu::OnMapLineDragMove, 0x0062e9f0, c));
                }
                break;
            }
            case 7:
            case 8: {                                   // a server found, one again
                S_ServerEntry *const again = ServerPicked();
                S_ServerEntry *const e = s.op == 8 && again ? again : NewServer(s.found);
                side ? C_MainMenu::OnServerFound(e) : OFast<void>(0x00635b70, e);
                break;
            }
            case 9: {
                void *const status = NewStatus(s.status);
                side ? C_MainMenu::OnGameInfoStatus(static_cast<S_ServerStatus *>(status)) : OFast<void>(0x00631c60, status);
                MF(0x21C, m_server) = ServerPicked();
                if (s.top < 11 && top)
                    Ref<uint32_t>(top, side ? offsetof(C_Control, m_id) : 0x60) = 0x30000000;
                Log("OnGameInfoTick %d", call(&C_MainMenu::OnGameInfoTick, 0x00631c20, nullptr));
                break;
            }
            case 10:
                side ? p->OnUpdate(int(s.time)) : OThis<void>(0x00626b30, o, int(s.time));
                break;
            case 11:
                Log("SelectProfile %d", side ? C_MainMenu::SelectProfile(p, nullptr, nullptr, 0, 0) : OThis<bool>(0x00622af0, o, nullptr, nullptr, 0, 0));
                break;
            case 12:                                    // the browser and the connection once more
            case 13:
                Log("OnBrowserTick %d", call(&C_MainMenu::OnBrowserTick, 0x00635ba0, nullptr, 0, s.time));
                if (s.op == 13)
                    Log("OnConnectTick %d", call(&C_MainMenu::OnConnectTick, 0x00632560, MakeControl(0x34000000, 0, -1), 0, s.time));
                break;
            case 50:                                    // (no one calls it)
                std::srand(s.seed);
                Log("RandomLetters '%s'", side ? RandomLetters(s.index & 31, (s.index & 31) + s.moves * 45) : OFast<const char *>(0x00636b80, s.index & 31, (s.index & 31) + s.moves * 45));
                break;
            default: {
                const S_Callback &c = g_callbacks[s.callback];
                if (s.steered)
                    Steer(c.orig, s);
                void *const control = s.none ? nullptr : MakeControl(s.id, 0, s.index, s.parent ? s.id & ~0xFF0u : 0, s.shown);
                const bool answer = call(c.port, c.orig, control, s.notify, s.time);
                // (The set-up's hidden: what the original's AL holds.)
                Log("%s %x %x -> %d", c.name, unsigned(s.id), unsigned(s.notify), c.orig == 0x0062c290 ? 1 : answer);
            }
            }
            Snap();
        }
        if (stop) {
            side ? p->OnStop() : OThis<void>(0x00626ad0, o);
            Snap();
        }
        SnapFrames();
        g_lives = 0;
        logs[side].swap(g_log);
    }
}

void SetUp()
{
    SetUpProfileKit();
    SetUpBoxes();
    SetUpMenus();
    OriginalAt<void(__cdecl *)()>(0x007e599c)();        // (the original's floats as text)
    g_partName = PartName;
    g_cursorGiven = &g_cursorPos;
    g_neverMissing = NeverMissing;
    g_messageAnswered = Asked;
    g_menuAnswered = MenuAsked;
    g_framesAddedByName = true;
    g_createVisual = NewVisual;
    g_value2Text = MenuValue2;
    for (uint32_t code : {uint32_t(CONTROL_MSG_SET_HEADER_TEXT_ID), uint32_t(CONTROL_MSG_SET_RANGE), uint32_t(CONTROL_MSG_SET_NUMBER)})
        g_value2Codes.push_back(code);
    for (uint32_t code : {uint32_t(CONTROL_MSG_GET_TEXT), uint32_t(CONTROL_MSG_GET_SELECTED), uint32_t(CONTROL_MSG_GET_NUMBER), uint32_t(CONTROL_MSG_GET_CHECKED),
                          uint32_t(CONTROL_MSG_GET_SORT), uint32_t(CONTROL_MSG_GET_ENTRY_COUNT)})
        g_noValueCodes.push_back(code);
    MakeCallbacks();
    const auto vf = [](const void *f) { return const_cast<void *>(f); };
    std::memcpy(g_lineVt, g_controlVt, sizeof g_lineVt);
    g_lineVt[0x0C / 4] = vf(Fn(OL_Highlight));
    Ref<void *>(g_scenes, 0) = g_sceneVt;
    Ref<void *>(g_scenes, 0x1F8) = FrameAt(3);
    g_frameVt[0x04 / 4] = vf(Fn(F_VisualType));
    g_frameVt[0xA0 / 4] = vf(Fn(F_OwnMesh));
    g_meshVt[0x18 / 4] = vf(Fn(M_Materials));
    g_gameProfile.m_campaign = reinterpret_cast<C_Campaign *>(g_campaign[1]);
    g_gameProfile.m_config = reinterpret_cast<C_GameConfig *>(g_configs[1]);
    g_gameProfile.m_humanStore = reinterpret_cast<C_HumanStore *>(g_store[1]);
    g_gameProfile.m_missionSquad = reinterpret_cast<S_MissionSquad *>(g_squad[1]);
    g_gameProfile.m_player = reinterpret_cast<C_PlayerProfile *>(g_player[1]);
    g_gameProfile.m_mpSettings = reinterpret_cast<S_MultiplayerSettings *>(g_session[1]);
    g_gameProfile.m_playMode = reinterpret_cast<S_PlayMode *>(g_play[1]);
    uint8_t *profile = OriginalAt<uint8_t *>(0x008aea0c);
    Ref<void *>(profile, 0x04) = g_campaign[0];
    Ref<void *>(profile, 0x08) = g_configs[0];
    Ref<void *>(profile, 0x10) = g_store[0];
    Ref<void *>(profile, 0x14) = g_squad[0];
    Ref<void *>(profile, 0x20) = g_player[0];
    Ref<void *>(profile, 0x24) = g_session[0];
    Ref<void *>(profile, 0x28) = g_play[0];
#ifndef HD2_DEDICATED   // (the server has no copy protection: nothing calls the slot)
    *OriginalAt<const void **>(0x00a59000) = Fn(O_Protection);
#endif
    const S_Redirect redirects[] = {
        {0x007e2120, Fn(O_DeleteLogged)}, {0x0061a730, Fn(O_SettingsReset)}, {0x0061a750, Fn(O_SettingsLoad)}, {0x0061a7c0, Fn(O_SettingsSave)},
        {0x0061a0f0, Fn(O_ListLoad)},     {0x00619d00, Fn(O_ListSave)},      {0x00626990, Fn(O_SettingsDelete)}, {0x006edd30, Fn(O_Date)},
        {0x006ae8e0, Fn(O_Create)},       {0x006aef40, Fn(O_DeleteProfile)}, {0x006af200, Fn(O_Scan)},         {0x006aec40, Fn(O_Rename)},
        {0x006b0cc0, Fn(O_PlayerSave)},   {0x006b3de0, Fn(O_LastSave)},      {0x006b1660, Fn(O_HasProgress)},  {0x006b16c0, Fn(O_Best)},
        {0x006b16e0, Fn(O_Reached)},      {0x006b6990, Fn(O_SelectPlayer)},  {0x006b6850, Fn(O_ResetGame)},    {0x006b6a20, Fn(O_Difficulty)},
        {0x006b6a50, Fn(O_SetDifficulty)}, {0x006b6a70, Fn(O_IsLanguage)},   {0x006b7420, Fn(O_Directory)},    {0x006b7a00, Fn(O_SaveName)},
        {0x006b9320, Fn(O_Operations)},   {0x006b9350, Fn(O_Missions)},      {0x006b93c0, Fn(O_OperationMissions)}, {0x006b8f60, Fn(O_OperationId)},
        {0x006b9040, Fn(O_MissionId)},    {0x006b8fa0, Fn(O_OperationName)}, {0x006b90e0, Fn(O_Image)},        {0x006b9420, Fn(O_MissionText)},
        {0x006b8d40, Fn(O_Advance)},      {0x006b99a0, Fn(O_Single)},        {0x006a7600, Fn(O_MovieGet)},     {0x006a7660, Fn(O_MovieSeen)},
        {0x006a6780, Fn(O_IsLocked)},     {0x006a65f0, Fn(O_Lock)},          {0x006a6670, Fn(O_Unlock)},       {0x006a6840, Fn(O_LastProfile)},
        {0x006dcd10, Fn(O_App)},          {0x006c42b0, Fn(O_RequestLoad)},   {0x006c3660, Fn(O_LoadGame)},     {0x00633300, Fn(O_SoldierDelete)},
        {0x006a1ba0, Fn(O_Reload)},       {0x006a1bb0, Fn(O_StoreLoad)},     {0x006e5380, Fn(O_GetText)},      {0x00643c00, Fn(O_NewStyle)},
        {0x00643bf0, Fn(O_FreeStyle)},    {0x006acb80, Fn(O_TypeText)},      {0x006acb60, Fn(O_CodecText)},    {0x0064d9e0, Fn(O_Utf8)},
        {0x0061bf00, Fn(OH_Message)},     {0x0061cfc0, Fn(OH_Build)},        {0x0061cfa0, Fn(OH_Dtor)},        {0x0066e480, Fn(O_HintReset)},
        {0x0066e430, Fn(O_HintText)},     {0x0066a420, Fn(O_Position)},      {0x0066a450, Fn(O_Move)},         {0x0072e8b0, Fn(N_Close)},
        {0x00724040, Fn(N_Search)},       {0x00724070, Fn(N_Ping)},          {0x00724090, Fn(N_Pings)},        {0x007240d0, Fn(N_Query)},
        {0x007240f0, Fn(N_Connect)},      {0x00722b60, Fn(N_Host)},          {0x00722a80, Fn(N_HostDedicated)}, {0x007328d0, Fn(N_Firewall)},
        {0x00723610, Fn(N_Poll)},         {0x006ad600, Fn(O_SessionReset)},
    };
    for (const S_Redirect &r : redirects)
        RedirectOriginal(r.at, r.to);
}

}  // namespace H

void operator delete(void *p) noexcept
{
    if (!H::Deleted(p))
        std::free(p);
}
void operator delete(void *p, size_t) noexcept { operator delete(p); }

// ---- the port's side ----
void S_MenuHint::Reset() { H::HintReset(this); }
void S_MenuHint::SetText(const C_str &text, uint8_t style) { H::HintText(this, text, style); }
bool GetDateString(const char **text, bool forFileName) { return H::O_Date(text, forFileName); }
int CreateProfile(const char *name) { return H::O_Create(name); }
bool DeleteProfile(const char *name) { return H::O_DeleteProfile(name); }
void ScanProfiles(void (*callback)(const char *name, int context), int context)
{
    H::Log("ScanProfiles");
    for (const std::string &n : H::g_w.profiles)
        callback(n.c_str(), context);
}
int C_PlayerProfile::Rename(const char *from, const char *to) { return H::O_Rename(this, from, to); }
bool C_PlayerProfile::Save() { return H::O_PlayerSave(this); }
bool C_PlayerProfile::GetLastSaveText(C_str *mode, C_str *mission, C_str *date) const { return H::O_LastSave(nullptr, mode, mission, date); }
bool C_PlayerProfile::HasProgress(int campaign) const { return H::O_HasProgress(nullptr, campaign); }
int C_PlayerProfile::GetBestProgress(int campaign) const { return H::O_Best(nullptr, campaign); }
int C_PlayerProfile::GetProgress(int campaign) const { return H::O_Reached(nullptr, campaign); }
bool C_GameProfile::SelectPlayer(const char *name) { return H::O_SelectPlayer(this, name); }
void C_GameProfile::ResetGame() { H::O_ResetGame(this); }
int C_GameProfile::GetDifficulty() const { return H::g_w.difficulty; }
void C_GameProfile::SetDifficulty(int difficulty) { H::O_SetDifficulty(this, difficulty); }
bool C_GameProfile::IsLanguage(const char *language) { return H::O_IsLanguage(this, language); }
C_str C_GameProfile::GetProfileDirectory() { return C_str("PlayersProfiles/x/"); }
C_str C_GameProfile::GetSaveFileName(int a, int b) { return H::SaveName(a, b); }
int C_Campaign::CountOperations(int c) { return H::O_Operations(this, c); }
int C_Campaign::CountMissions(int c) { return H::Missions(c); }
int C_Campaign::CountOperationMissions(int c, int op) { return H::O_OperationMissions(this, c, op); }
int C_Campaign::GetOperationId(int c, int op) { return H::O_OperationId(this, c, op); }
int C_Campaign::GetMissionId(int c, int m) { return H::O_MissionId(this, c, m); }
const C_str &C_Campaign::GetOperationName(int c, int op) { return *H::O_OperationName(this, c, op); }
const C_str &C_Campaign::GetMissionImage(int c, int m) { return *H::O_Image(this, c, m); }
int C_Campaign::GetMissionText(int c, int m, int index) { return H::O_MissionText(this, c, m, index); }
bool C_Campaign::AdvanceToMission() { return H::O_Advance(this); }
bool C_Campaign::SetupSingleMission(int c, int m) { return H::O_Single(this, c, m); }
bool C_MovieList::Get(int index, int *text, C_str *file) const { return H::O_MovieGet(nullptr, index, text, file); }
bool C_MovieList::IsSeen(int index) const { return H::O_MovieSeen(nullptr, index); }
bool C_GameConfig::IsParentLockSet() const { return H::g_locked[1]; }
bool C_GameConfig::SetParentLock(C_str code) { return H::LockWith(code); }
bool C_GameConfig::ClearParentLock(C_str code) { return H::UnlockWith(code); }
void C_GameConfig::SetLastProfile(C_str name) { H::LastProfile(name); }
C_GameApp *GetGameApp() { return reinterpret_cast<C_GameApp *>(H::g_app[1]); }
void C_GameApp::RequestLoad(const C_str &name) { H::RequestLoad(name); }
bool C_GameApp::LoadGame(const C_str &name, bool inGame) { return H::LoadGame(name, inGame); }
void S_MissionSquad::Clear()
{
    for (; H::g_squadCount > 0; --H::g_squadCount)
        H::SquadDeleted();
}
bool C_HumanStore::Reload() { return H::O_Reload(this); }
bool C_HumanStore::Load(C_str name) { return H::StoreLoad(name); }
C_str C_GameTexts::Get(int id) const { return H::TextOf(id); }
int CreateTextStyle(const S_TextStyleDesc &desc) { return H::O_NewStyle(&desc); }
void ReleaseTextStyle(int style) { H::O_FreeStyle(style); }
int GetGameTypeTextId(int type) { return H::O_TypeText(type); }
int GetVoiceCodecTextId(int codec) { return H::O_CodecText(codec); }
bool HasUtf8Sequences(const char *text) { return H::O_Utf8(text); }
bool C_OptionsHandler::HandleMessage(S_ControlMessage *message) { return H::OptionsMessage(message); }
bool C_OptionsHandler::BuildScreen(S_ScreenDesc *, I3D_frame *model) { return H::OptionsBuild(model); }
C_OptionsHandler::~C_OptionsHandler() { H::OH_Dtor(this); }
#ifndef HD2_DEDICATED   // (the server review's mode: the server has no cursor; cursor.h's inline constants)
void C_Cursor::GetMove(S_vector *move) const { *move = H::g_move; }
#endif
void C_NetGame::Close(bool now) { H::NetClose(now); }
void C_NetGame::SearchServers(void(__fastcall *callback)(S_ServerEntry *)) { H::N_Search(this, H::Fn(callback)); }
void C_NetGame::PingServer(void(__fastcall *callback)(S_ServerEntry *), S_ServerEntry *server) { H::N_Ping(this, H::Fn(callback), server); }
void C_NetGame::PingServers(void(__fastcall *callback)(S_ServerEntry *), std::vector<S_ServerEntry *> &servers) { H::NetPings(H::Fn(callback), &servers); }
int C_NetGame::QueryServerStatus(void(__fastcall *callback)(S_ServerStatus *), S_ServerEntry *server) { return H::N_Query(this, H::Fn(callback), server); }
int C_NetGame::Connect(S_ServerEntry *server) { return H::N_Connect(this, reinterpret_cast<const uint8_t *>(server)); }
int C_NetGame::Host(const S_NetSessionDesc &desc, bool firewall) { return H::N_Host(this, &desc, firewall); }
bool C_NetGame::HostDedicated(bool firewall) { return H::N_HostDedicated(this, firewall); }
bool C_NetGame::FirewallBlocks(uint16_t port) { return H::N_Firewall(this, port); }
void C_NetGame::PollSearch() { H::N_Poll(this); }
void S_MultiplayerSettings::Reset() { H::SessionReset(this); }

// (mp_game_setup.cpp's, as they are there; its files aside.)
C_MpGameSetup::~C_MpGameSetup() {}
C_MpMenuSettings::C_MpMenuSettings() { H::SettingsReset(this); }
C_MpMenuSettings::~C_MpMenuSettings() { H::Log("settings deleted"); }
void C_MpMenuSettings::Load() { H::SettingsLoad(this); }
void C_MpMenuSettings::Save() { H::Log("settings Save"); }
void C_MpMenuSettings::LoadServerList() { H::ListLoad(this); }
void C_MpMenuSettings::SaveServerList() { H::Log("SaveServerList"); }
void C_MpMenuSettings::SetListKind(int kind)
{
    if (kind > 0 && kind < 3)
        m_listKind = kind;
}
std::vector<S_ServerEntry *> &C_MpMenuSettings::GetList(int kind)
{
    if (kind == 0)
        kind = m_listKind;
    return kind == 2 ? m_servers2 : m_servers;
}
void C_MpMenuSettings::ClearServers()
{
    for (size_t i = m_servers.size(); i-- > 0;)
        delete m_servers[i];
    m_servers.clear();
}
void C_MpMenuSettings::ResetServers()
{
    std::vector<S_ServerEntry *> &list = m_listKind == 1 ? m_servers : m_servers2;
    for (size_t i = list.size(); i-- > 0;)
        list[i]->Reset();
}
void S_ServerEntry::Reset()
{
    std::strcpy(map, " ??? ");
    maxPlayers = players = 0;
    dedicated = internet = password = voice = listed = false;
    gameType = 4;
    ping = 9999;
}
void C_MpMenuSettings::CountServers()
{
    m_playerCount = 0;
    m_serverCount = int(m_servers.size());
    for (const S_ServerEntry *s : m_servers)
        m_playerCount += int(s->players);
}
bool C_MpMenuSettings::IsInFirstList(const S_ServerEntry *server) const { return std::find(m_servers.begin(), m_servers.end(), server) != m_servers.end(); }
bool C_MpMenuSettings::IsInSecondList(const S_ServerEntry *server) const { return std::find(m_servers2.begin(), m_servers2.end(), server) != m_servers2.end(); }
static int SetUpType(int type) { return type >= 0 && type < 3 ? type : 3; }
S_MpMapGroup &C_MpGameSetup::GetCurrentGroup() { return rotations[rotation].types[SetUpType(gameType)]; }
S_MpMapGroup &C_MpGameSetup::GetCurrentMaps() { return maps[SetUpType(gameType)]; }
S_MpGameRules &C_MpGameSetup::GetCurrentRules() { return rules[SetUpType(gameType)]; }
void C_MpGameSetup::SelectRotation(int index)
{
    if (index < 0 || index >= MP_ROTATIONS)
        return;
    rotation = index;
    for (int type = 0; index == 0 && type < MP_GAME_TYPES; ++type)
        rotations[0].types[type].maps = maps[type].maps;
}
void C_MpGameSetup::RemoveMap(int index, int)
{
    std::vector<C_MpMap *> &group = GetCurrentGroup().maps;
    if (index >= 0 && size_t(index) < group.size())
        group.erase(group.begin() + index);
}
void C_MpGameSetup::AddMap(int index, int)
{
    const std::vector<C_MpMap *> &list = GetCurrentMaps().maps;
    if (index >= 0 && size_t(index) < list.size())
        GetCurrentGroup().maps.push_back(list[size_t(index)]);
}
void C_MpGameSetup::MoveMap(int from, int to)
{
    std::vector<C_MpMap *> &group = GetCurrentGroup().maps;
    C_MpMap *map = group[size_t(from)];
    group.erase(group.begin() + from);
    group.insert(group.begin() + to, map);
}

int main()
{
    using namespace H;
    int exitCode = 0;
    if (!StartKit("main_menu_diff", exitCode))
        return exitCode;
    SetUp();
    const int rounds = Rounds();
    g_case = "MainMenu";
    for (g_round = 0; g_round < rounds; ++g_round) {
        std::vector<std::string> logs[2];
        Test(logs);
        CompareLogs(logs[0], logs[1]);
        ShowLogs(logs[0], logs[1]);
    }
    std::printf("main_menu_diff: %d checks, %d failures\n", checks, failures);
    return failures != 0;
}
