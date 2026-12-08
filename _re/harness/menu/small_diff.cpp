// The small menus against the original executable's: the session's (game/session_menu.cpp, 0x0068a680 .. 0x0068bf50), the
// hero stats' (hero_stats_menu.cpp, 0x00696fb0 .. 0x00698520), the operation's end (operation_end.cpp, 0x0068c000 ..
// 0x0068c4f0). The menu base, the screens and the frames are loggers (menu_fake.inc), so are the network game, the roster,
// the squad and the text styles; screen.cpp and control.cpp are linked.
//
// A round: a menu started and its screens built (models, frames missing at times, a screen not built), or its messages,
// callbacks and input from any of its states, the screens shown and the controls found drawn.
//
// Not given: a skill asked for with no screen shown, the password's OK without its input ("Fix:" guards), a message box
// without a menu.
// build_small_diff.bat; HD2_PROFILE_ROUNDS (1,500; HD2_PROFILE_QUICK: 300), HD2_PROFILE_SEED.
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

#include "game/campaign.h"
#include "game/hero_stats_menu.h"
#include "game/operation_end.h"
#include "game/pending.h"
#include "game/profile.h"
#include "game/session_menu.h"
#include "game/soldier.h"
#include "game/text_style.h"

#include "original_exe.h"

#define INTERFACE_FRAMES 160
#include "../interface/interface_kit.inc"
#include "../profile/profile_kit.inc"
#include "text_box_fake.inc"
#include "menu_kit.inc"
#include "menu_fake.inc"

namespace H {

// ---- the world of a round ----
int g_key, g_operation, g_hostAnswer, g_nextStyle, g_squadCount;
bool g_loadAnswer;
alignas(16) uint8_t g_settings[2][0x400], g_campaign[2][0x200], g_squad[2][0x40], g_store[2][0x40];
S_SoldierProfile *g_soldier;
uint8_t g_oSoldier[0x200];

int __stdcall G_Key(void *)
{
    Log("GetAsciiKey");
    return g_key;
}
void __stdcall G_Clear(void *, uint32_t color, float z, uint32_t flags) { Log("Clear %x %s %x", color, FloatText(z).c_str(), flags); }
bool __stdcall G_Flip(void *)
{
    Log("Flip");
    return true;
}
// (The description's two bytes before its last word are not set by the original.)
int __fastcall O_NewStyle(const void *desc)
{
    g_log.push_back("CreateTextStyle " + Hex(Raw(desc, 0x2E)) + " " + Hex(Raw(static_cast<const uint8_t *>(desc) + 0x30, 4)));
    return g_nextStyle++;
}
void __fastcall O_FreeStyle(int style) { Log("ReleaseTextStyle %d", style); }
int TC O_Host(void *, const void *desc, int firewall)
{
    g_log.push_back("Host " + std::to_string(firewall & 0xFF) + " " + Hex(Raw(desc, 0x168)));
    return g_hostAnswer;
}
int TC O_Connect(void *, const uint8_t *server)
{
    Log("Connect settings + %x", unsigned(server - g_settings[g_side]));
    return 0;
}
void SoldierDeleted() { Log("squad soldier deleted"); }
void *TC O_SoldierDelete(void *s, unsigned)
{
    SoldierDeleted();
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
    return g_loadAnswer;
}
bool TC O_Load(void *, uintptr_t name) { return StoreLoad(*reinterpret_cast<const C_str *>(&name)); }
void StoreGet(int index) { Log("store Get %d", index); }
void *TC O_Get(void *, int index)
{
    StoreGet(index);
    return g_oSoldier;
}
std::string PartName(const void *p) { return p == g_menu ? "menu" : ""; }

// Both sides' profile objects (drawn once).
struct S_World {
    int sessionType, join, squad, roster, campaign;
    std::string password;
    std::vector<uint8_t> session;
} g_w;
void RollWorld()
{
    g_w.sessionType = I(0, 3);
    g_w.join = I(0, 9);
    g_w.squad = I(0, 3);
    g_w.roster = P(0.5) ? 0 : I(1, 3);
    g_w.campaign = Pick({0, 0, 1, 1, 2, -1});
    g_w.password = Pick({"", "old", "x"});
    g_w.session.clear();
    for (int k = 0; k < 0x168; ++k)
        g_w.session.push_back(uint8_t(U32()));
    g_key = Pick({0, 1, 0x39, 0x1C, 2});
    g_operation = I(-1, 9);
    g_hostAnswer = Pick({-1, 0, 1, -100, 5});
    g_loadAnswer = P(0.7);
}
// (Not logged: the original asks once more than the port.)
int TC O_OperationIndex(void *, int campaign) { return campaign == g_w.campaign ? g_operation : 8; }
void StartWorld()
{
    const int s = g_side;
    g_nextStyle = 40;
    g_settings[s][0x170] = 0;
    Ref<int>(g_settings[s], 4) = g_w.sessionType;
    std::memcpy(g_settings[s] + 8, g_w.session.data(), g_w.session.size());
    Ref<C_str>(g_settings[s], 0x218) = C_str(g_w.password.c_str());
    if (s) {
        g_gameProfile.m_mpSettings = reinterpret_cast<S_MultiplayerSettings *>(g_settings[1]);
        g_gameProfile.m_campaign = reinterpret_cast<C_Campaign *>(g_campaign[1]);
        g_gameProfile.m_missionSquad = reinterpret_cast<S_MissionSquad *>(g_squad[1]);
        g_gameProfile.m_humanStore = reinterpret_cast<C_HumanStore *>(g_store[1]);
        g_gameProfile.m_campaign->m_current = g_w.campaign;
        g_gameProfile.m_humanStore->m_profiles.assign(size_t(g_w.roster), g_soldier);
        g_netGame.m_joinStatus = g_w.join;
        g_squadCount = g_w.squad;
        g_sessionPasswordSet = false;
        for (float &v : g_soldier->stats)
            v = 0.25f;
        return;
    }
    Ref<void *>(OriginalAt<void *>(0x008aea0c), 0x24) = g_settings[0];
    Ref<void *>(OriginalAt<void *>(0x008aea0c), 0x04) = g_campaign[0];
    Ref<void *>(OriginalAt<void *>(0x008aea0c), 0x14) = g_squad[0];
    Ref<void *>(OriginalAt<void *>(0x008aea0c), 0x10) = g_store[0];
    Ref<int>(g_campaign[0], 0xE8) = g_w.campaign;
    static void *list[4] = {g_oSoldier, g_oSoldier, g_oSoldier, g_oSoldier}, *squad[4];
    std::fill(squad, squad + 4, static_cast<void *>(g_oSoldier));
    Ref<S_OVec<void *>>(g_store[0], 0) = S_OVec<void *>{0, list, list + g_w.roster, list + 4};
    Ref<S_OVec<void *>>(g_squad[0], 4) = S_OVec<void *>{0, squad, squad + g_w.squad, squad + 4};
    *OriginalAt<int *>(0x0097d070 + 0x5044) = g_w.join;
    *OriginalAt<bool *>(0x008ae5c2) = false;
    for (int k = 0; k < 9; ++k)
        Ref<float>(g_oSoldier, 0x48 + uint32_t(k) * 4) = 0.25f;
}
void SnapWorld()
{
    const int s = g_side;
    g_log.push_back("password " + Quote(Ref<C_str>(g_settings[s], 0x218)) + " " + std::to_string(s ? g_sessionPasswordSet : *OriginalAt<bool *>(0x008ae5c2)));
    Log("squad %d", s ? g_squadCount : int(Ref<S_OVec<void *>>(g_squad[0], 4).Size()));
    const float *stats = s ? g_soldier->stats : &Ref<float>(g_oSoldier, 0x48);
    g_log.push_back("stats " + Hex(Raw(stats, 36)));
}

// ---- the session's menu ----
S_ControlMessage MenuMessageOf(uint32_t id)
{
    S_ControlMessage m;
    m.id = id;
    m.value = 3;
    return m;
}
void SnapSession(const C_SessionMenu *p)
{
    g_side ? Log("wait %d style %d step %d", p->m_wait, p->m_style, p->m_step)
           : Log("wait %d style %d step %d", Ref<int>(g_menu, 0x1B8), Ref<int>(g_menu, 0x1BC), Ref<int>(g_menu, 0x1C0));
    SnapMenu();
    SnapWorld();
}
struct S_Step {
    int op, a;
    uint32_t id, notify, value;
    bool shown;
};
std::vector<S_Step> RollSteps(const std::vector<uint32_t> &messages)
{
    std::vector<S_Step> steps;
    for (int k = I(1, 8); k-- > 0;) {
        S_Step s;
        s.op = I(0, 9);
        s.a = I(0, 7);
        s.id = messages[size_t(I(0, int(messages.size()) - 1))] | (P(0.3) ? Pick({0x4001000u, 0x1000u, 0x8000000u}) : 0u);
        s.notify = Pick({uint32_t(CONTROL_NOTIFY_RETURN), uint32_t(CONTROL_NOTIFY_ESCAPE), uint32_t(CONTROL_NOTIFY_CLICK), 0u});
        s.value = uint32_t(Pick({10, 100, 300, 1000, 3000}));
        s.shown = P(0.9);
        steps.push_back(s);
    }
    return steps;
}
// The screens shown: none (as `allowNone`) to three of ids 1 .. 5.
std::vector<uint32_t> RollShown(bool allowNone)
{
    std::vector<uint32_t> ids;
    for (int k = I(allowNone ? 0 : 1, 3); k-- > 0;)
        ids.push_back(uint32_t(I(1, 5)) << 26 | (P(0.2) ? 0x100000u : 0u));
    return ids;
}
void TestSession(std::vector<std::string> *logs)
{
    RollMenu(P(0.3) ? 40 : 0, P(0.3) ? 20 : 0, P(0.3) ? 40 : 0);
    RollWorld();
    const int wait = P(0.7) ? 0 : I(-5, 400), step = I(0, 8);
    const bool start = P(0.5);
    const std::vector<S_Step> steps = RollSteps({MENU_MSG_ESCAPE, MENU_MSG_ESCAPE, 0x2000069, MENU_MSG_QUIT, 0x2000068});
    const std::vector<uint32_t> shown = RollShown(true);
    for (int side = 0; side < 2; ++side) {
        C_SessionMenu *p = StartMenu<C_SessionMenu>(side, 0x1D0, 0);
        StartWorld();
        std::vector<void *> screens;
        for (uint32_t id : shown)
            screens.push_back(NewScreenWith(id, {}));
        ShowScreens(screens);
        if (start) {
            Log("OnStart %d", side ? p->OnStart(nullptr) : OThis<bool>(0x0068a680, g_menu, nullptr));
            Log("BuildScreens %d", side ? p->BuildScreens() : OThis<bool>(0x0068a750, g_menu));
            SnapSession(p);
        } else if (side) {
            p->m_wait = wait;
            p->m_step = step;
            p->m_style = 12;
        } else {
            Ref<int>(g_menu, 0x1B8) = wait;
            Ref<int>(g_menu, 0x1C0) = step;
            Ref<int>(g_menu, 0x1BC) = 12;
        }
        for (const S_Step &s : steps) {
            if (s.op < 5) {
                void *c = NewControl(s.a < 6 ? 1u << 26 : s.a == 6 ? 2u << 26 : 0x41u << 26, s.shown);
                Log("tick %d", side ? C_SessionMenu::OnConsoleTick(p, nullptr, static_cast<C_Control *>(c), s.notify, s.value)
                                    : OThis<bool>(0x0068b1c0, g_menu, nullptr, c, s.notify, s.value));
            } else if (s.op < 8) {
                static const uint32_t ids[] = {0x8200000, 0x8300000, 0x8400000, 0x8200000, 0x8300000, 0x8500000, 0x8100000, 0};
                void *c = ids[s.a] ? NewControl(ids[s.a]) : nullptr;
                g_found[side][0x8200000] = NewControl(0x8200000);
                Log("password %d", side ? C_SessionMenu::OnPasswordNotify(p, nullptr, static_cast<C_Control *>(c), s.notify, s.value)
                                        : OThis<bool>(0x0068bce0, g_menu, nullptr, c, s.notify, s.value));
            } else {
                S_ControlMessage m = MenuMessageOf(s.id);
                side ? p->OnMessage(&m) : OThis<void>(0x0068aa00, g_menu, &m);
            }
            SnapSession(p);
        }
        side ? p->OnStop() : OThis<void>(0x0068a720, g_menu);
        Log("hidden %d", side ? C_SessionMenu::OnConsoleHidden(p, nullptr, nullptr, 0, 0) : OThis<bool>(0x0068b1b0, g_menu, nullptr, nullptr, 0u, 0u));
        SnapFrames();
        logs[side].swap(g_log);
    }
}

// ---- the hero stats' menu ----
void TestHero(std::vector<std::string> *logs)
{
    RollMenu(P(0.3) ? 40 : 0, P(0.4) ? Pick({3, 10, 30}) : 0, P(0.3) ? 40 : 0);
    RollWorld();
    const bool build = P(0.5);
    const std::vector<S_Step> steps = RollSteps({MENU_MSG_ESCAPE, MENU_MSG_ESCAPE, 0x200006A, 0x200006A, MENU_MSG_QUIT, 0x2000069});
    const std::vector<uint32_t> shown = RollShown(false);
    std::vector<uint32_t> rows;
    for (uint32_t k = 1; k <= 18; ++k)
        if (P(0.9))
            rows.push_back(0x4500000 + k * 0x1000);
    const bool none = P(0.15);
    for (int side = 0; side < 2; ++side) {
        C_HeroStatsMenu *p = StartMenu<C_HeroStatsMenu>(side, 0x1B0, 0);
        StartWorld();
        std::vector<void *> screens;
        for (uint32_t id : shown)
            screens.push_back(NewScreenWith(id, rows));
        ShowScreens(screens);
        if (build) {
            Log("BuildScreens %d", side ? p->BuildScreens() : OThis<bool>(0x00697480, g_menu));
            SnapMenu();
        }
        for (const S_Step &s : steps) {
            S_ControlMessage m = MenuMessageOf(s.id);
            // (No screen shown: the escape alone.)
            const bool escape = none && (s.id & CONTROL_MSG_MASK) == MENU_MSG_ESCAPE;
            ShowScreens(escape ? std::vector<void *>() : screens);
            side ? p->OnMessage(&m) : OThis<void>(0x00697090, g_menu, &m);
            SnapMenu();
            SnapWorld();
        }
        SnapFrames();
        logs[side].swap(g_log);
    }
}

// ---- the operation's end ----
void TestOperation(std::vector<std::string> *logs)
{
    RollMenu(P(0.2) ? 60 : 0, P(0.5) ? 40 : 0, P(0.3) ? 40 : 0);
    RollWorld();
    for (int side = 0; side < 2; ++side) {
        C_OperationEndMenu *p = StartMenu<C_OperationEndMenu>(side, 0x1B0, 6);
        StartWorld();
        ShowScreens({});
        const S_OperationEnd *e = side ? C_OperationEndMenu::GetOperationEnd() : OriginalAt<const S_OperationEnd *(__cdecl *)()>(0x0068c000)();
        Log("end %s %x %d %d %d %d", e->model ? e->model : "(none)", e->colour, e->bigTitle, int(e->titleText), int(e->historyText), e->unknown14);
        Log("BuildScreens %d", side ? p->BuildScreens() : OThis<bool>(0x0068c0d0, g_menu));
        SnapMenu();
        Log("OnInput %d", side ? p->OnInput(nullptr, nullptr) : OThis<bool>(0x0068c070, g_menu, nullptr, nullptr));
        SnapMenu();
        SnapFrames();
        logs[side].swap(g_log);
    }
}

// (A password typed, or none.)
void TextAnswer(S_ControlMessage *m, int answer)
{
    if ((m->id & CONTROL_MSG_MASK) == CONTROL_MSG_GET_TEXT && answer & 8)
        m->text = C_str("new");
}
void SetUp()
{
    SetUpProfileKit();
    SetUpBoxes();
    SetUpMenus();
    g_messageAnswered = TextAnswer;
    g_partName = PartName;
    g_soldier = static_cast<S_SoldierProfile *>(std::calloc(1, sizeof(S_SoldierProfile)));
    NameFn(&C_SessionMenu::OnConsoleTick, 0x0068b1c0, "OnConsoleTick");
    NameFn(&C_SessionMenu::OnConsoleHidden, 0x0068b1b0, "OnConsoleHidden");
    NameFn(&C_SessionMenu::OnPasswordNotify, 0x0068bce0, "OnPasswordNotify");
    g_graphVt[0xA0 / 4] = const_cast<void *>(Fn(G_Key));
    g_graphVt[0x64 / 4] = const_cast<void *>(Fn(G_Clear));
    g_graphVt[0x70 / 4] = const_cast<void *>(Fn(G_Flip));
    const S_Redirect redirects[] = {
        {0x00643c00, Fn(O_NewStyle)}, {0x00643bf0, Fn(O_FreeStyle)},     {0x006b92b0, Fn(O_OperationIndex)}, {0x00722b60, Fn(O_Host)},
        {0x007240f0, Fn(O_Connect)},  {0x00633300, Fn(O_SoldierDelete)}, {0x006a1ba0, Fn(O_Reload)},         {0x006a1bb0, Fn(O_Load)},
        {0x006a1f50, Fn(O_Get)},
    };
    for (const S_Redirect &r : redirects)
        RedirectOriginal(r.at, r.to);
}

}  // namespace H

S_MultiplayerSettings *&g_mpSettings = g_gameProfile.m_mpSettings;
int CreateTextStyle(const S_TextStyleDesc &desc) { return H::O_NewStyle(&desc); }
void ReleaseTextStyle(int style) { H::O_FreeStyle(style); }
int C_Campaign::GetOperationIndex(int campaign) { return H::O_OperationIndex(this, campaign); }
int C_NetGame::Host(const S_NetSessionDesc &desc, bool firewall) { return H::O_Host(this, &desc, firewall); }
int C_NetGame::Connect(S_ServerEntry *server) { return H::O_Connect(this, reinterpret_cast<const uint8_t *>(server)); }
void S_MissionSquad::Clear()
{
    for (; H::g_squadCount > 0; --H::g_squadCount)
        H::SoldierDeleted();
}
bool C_HumanStore::Reload() { return H::O_Reload(this); }
bool C_HumanStore::Load(C_str fileName) { return H::StoreLoad(fileName); }
S_SoldierProfile *C_HumanStore::Get(int index) const
{
    H::StoreGet(index);
    return H::g_soldier;
}

int main()
{
    using namespace H;
    int exitCode = 0;
    if (!StartKit("small_diff", exitCode))
        return exitCode;
    SetUp();
    const int rounds = Rounds();
    for (g_round = 0; g_round < rounds * 3; ++g_round) {
        std::vector<std::string> logs[2];
        g_case = g_round % 3 == 0 ? "Session" : g_round % 3 == 1 ? "Hero" : "Operation";
        g_round % 3 == 0 ? TestSession(logs) : g_round % 3 == 1 ? TestHero(logs) : TestOperation(logs);
        CompareLogs(logs[0], logs[1]);
        ShowLogs(logs[0], logs[1]);
    }
    std::printf("small_diff: %d checks, %d failures\n", checks, failures);
    return failures != 0;
}
