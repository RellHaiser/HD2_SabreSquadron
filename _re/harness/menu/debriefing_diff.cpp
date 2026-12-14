// The mission's debriefing (game/debriefing.cpp, debriefing_screens.cpp: 0x0068c5d0 .. 0x00690900) against the original
// executable's. The menu base, the screens and the frames are loggers (menu_fake.inc), so are the campaign, the saved games,
// the diary and the music; the roster, the squad and the mission are each side's own blocks; screen.cpp and control.cpp are
// linked.
//
// A round: a roster (to 33 soldiers), a squad of it with its gains, the mission's objectives; the menu started, its screens
// built, then messages, diary pages, the soldiers scrolled, soldiers shown straight (none, ranks out of range), the results
// kept; the rosters, the squads and the menu's fields logged after every step.
//
// Not given (the original goes on with null or past its lists): a missing medal frame, diary page frame or debriefing model
// with a squad, a soldier below 0, ranks over 7 where their name is shown, no diary control, experience over 16 million.
// The copy protection is answered as a good copy's.
// build_debriefing_diff.bat; HD2_PROFILE_ROUNDS (1,500; HD2_PROFILE_QUICK: 300), HD2_PROFILE_SEED.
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
#include "game/debriefing.h"
#include "game/game_app.h"
#include "game/pending.h"
#include "game/profile.h"
#include "game/soldier.h"
#include "game/sound_module.h"

#include "original_exe.h"

#define INTERFACE_FRAMES 160
#include "../interface/interface_kit.inc"
#include "../profile/profile_kit.inc"
#include "text_box_fake.inc"
#include "menu_kit.inc"
#include "menu_fake.inc"

S_RankName g_rankNames[8];
int g_rosterTexts[24];

namespace H {

// ---- a round's world, drawn once ----
struct S_Man {                                          // a roster soldier
    std::string full, custom;
    int rank, experience, missions, missions2;
    std::vector<int> medals;
    float stats[9];
    bool dead;
    uint32_t face;
};
struct S_Member {                                       // a squad soldier
    int promotion, medal, profile;
    float gains[8];
    int experience;
};
struct S_Objective {
    int id, status;
    bool bonus;
};
struct S_World {
    std::vector<S_Man> roster;
    std::vector<S_Member> squad;
    std::vector<S_Objective> objectives;
    std::vector<int> diary;
    bool hasMission, tutorial, advance, load;
    int single, current, mission, operation, progress;
    uint32_t seed;
} g_w;
void RollWorld()
{
    S_World &w = g_w;
    w = S_World();
    const bool medal8 = P(0.3), allDead = P(0.1), third = P(0.12);   // (third: the second operation's medal by rank)
    for (int k = P(0.1) ? I(28, 33) : I(1, 8); k-- > 0;) {
        S_Man m;
        m.full = Pick({"John Smith", "A B", ""});
        m.custom = P(0.6) ? "" : "Custom %d";
        m.rank = P(0.3) ? I(0, 7) : I(0, 3);
        m.experience = P(0.5) ? Pick({10000, 25000, 50000, 80000, 115000, 160000, 210000}) + I(-12000, 2) : I(0, 250000);
        m.missions = I(3, 8);
        m.missions2 = I(0, 6);
        const bool most = P(0.2);
        for (int medal = 0; medal < 12; ++medal)
            if (medal == 8 ? medal8 && P(0.3) : most || P(0.3))
                m.medals.push_back(medal);
        std::shuffle(m.medals.begin(), m.medals.end(), g_rng);
        for (float &s : m.stats)
            s = P(0.3) ? Pick({100.0f, 99.0f, 0.0f, 800.0f}) : F(0, 105);
        m.dead = allDead || P(0.25);
        if (third) {
            m.medals = {10};
            m.missions2 = I(1, 6);
            m.rank = I(0, 3);
        }
        m.face = P(0.5) ? 0 : 0x1234 + uint32_t(k);
        w.roster.push_back(m);
    }
    for (int k = P(0.1) ? 0 : I(1, 4); k-- > 0;) {
        S_Member m;
        m.promotion = P(0.6) ? -1 : I(0, 7);
        m.medal = P(0.6) ? -1 : I(0, 11);
        m.profile = I(0, int(w.roster.size()) - 1);
        for (float &g : m.gains)
            g = P(0.2) ? 0.0f : F(0, 5);
        m.experience = P(0.6) ? Pick({15000, 12000, 11000, 10000, 9000}) - I(0, 1) : I(0, 20000);
        w.squad.push_back(m);
    }
    for (int k = I(0, 5); k-- > 0;)
        w.objectives.push_back(S_Objective{I(1, 30000), P(0.4) ? 1 : I(0, 4), P(0.2)});
    for (int k = I(0, 4); k-- > 0;)
        w.diary.push_back(Pick({1, 999, 1000, 0x3E89, 0x3E8A, 0x3E93, 0x3E94, 17000, -1}));
    w.hasMission = P(0.9);
    w.tutorial = P(0.15);
    w.advance = P(0.7);
    w.load = P(0.7);
    w.single = P(0.7) ? 0 : 1;
    w.current = Pick({0, 0, 0, 1, 2, -1});
    w.mission = Pick({-1, 0, 1, 2, 5, 16, 20});
    w.operation = P(0.7) ? Pick({2, 2, 4, 5, 6}) : I(-1, 8);
    if (third) {
        w.current = 0;
        w.operation = 2;
    }
    w.progress = I(-1, 6);
    w.seed = U32();
}

// ---- each side's blocks ----
alignas(16) uint8_t g_campaign[2][0x200], g_squad[2][0x40], g_play[2][0x40], g_player[0x40], g_app[0x40], g_module[0x100], g_oDiary[0x40];
void *g_moduleVt[48], *g_men[2][40], *g_mission[2];
C_Diary *g_pDiary;
int Men() { return int(g_w.roster.size()); }
void *ManAt(int index)
{
    Log("store Get %d", index);
    return index >= 0 && index < Men() ? g_men[g_side][index] : nullptr;
}
S_SoldierProfile *PMan(int k) { return static_cast<S_SoldierProfile *>(g_men[1][k]); }
S_MissionSquad *PSquad() { return reinterpret_cast<S_MissionSquad *>(g_squad[1]); }
S_OVec<void *> &OSquad() { return Ref<S_OVec<void *>>(g_squad[0], 4); }
template <class T> S_OVec<T> OList(const std::vector<T> &v)
{
    T *p = static_cast<T *>(std::malloc((v.size() + 1) * sizeof(T)));
    std::copy(v.begin(), v.end(), p);
    return S_OVec<T>{0, p, p + v.size(), p + v.size() + 1};
}
// (The strings and lists of the last round are let go.)
void StartWorld()
{
    const S_World &w = g_w;
    const int s = g_side;
    std::srand(w.seed);
    for (int k = 0; k < Men(); ++k) {
        const S_Man &m = w.roster[size_t(k)];
        void *p = g_men[s][k] = std::calloc(1, 0x100);
        new (&Ref<C_str>(p, 0x0C)) C_str(m.full.c_str());
        new (&Ref<C_str>(p, 0x14)) C_str(m.custom.c_str());
        Ref<uint32_t>(p, 0x20) = m.face;
        Ref<int>(p, 0x24) = m.rank;
        if (s) {
            S_SoldierProfile *q = PMan(k);
            q->unknown28 = m.medals;
            q->unknown38 = m.experience;
            q->unknown3C = m.missions;
            q->unknown40 = m.missions2;
            std::copy(m.stats, m.stats + 9, q->stats);
            q->dead = m.dead;
        } else {
            Ref<S_OVec<int>>(p, 0x28) = OList(m.medals);
            Ref<int>(p, 0x38) = m.experience;
            Ref<int>(p, 0x3C) = m.missions;
            Ref<int>(p, 0x40) = m.missions2;
            std::copy(m.stats, m.stats + 9, &Ref<float>(p, 0x48));
            Ref<bool>(p, 0x70) = m.dead;
        }
    }
    std::vector<void *> squad;
    for (const S_Member &m : w.squad) {
        void *p = std::calloc(1, 0x100);
        std::copy(m.gains, m.gains + 8, &Ref<float>(p, 0x10));
        Ref<int>(p, 0x30) = m.experience;
        Ref<int>(p, 0x34) = m.promotion;
        Ref<int>(p, 0x38) = m.medal;
        Ref<int>(p, 0x3C) = m.profile;
        squad.push_back(p);
    }
    std::vector<void *> objectives;
    for (const S_Objective &o : w.objectives) {
        void *p = std::calloc(1, 0x40);
        Ref<int>(p, 8) = o.id;
        Ref<int>(p, 0x10) = o.status;
        Ref<bool>(p, 0x14) = o.bonus;
        objectives.push_back(p);
    }
    void *mission = std::calloc(1, 0x100);
    g_mission[s] = w.hasMission ? mission : nullptr;
    Ref<int>(g_play[s], 4) = w.single;
    if (s) {
        PSquad()->states.clear();
        for (void *p : squad)
            PSquad()->states.push_back(static_cast<S_SquadSoldier *>(p));
        auto *m = static_cast<C_MissionDef *>(mission);
        m->m_unknown2C = w.tutorial;
        for (void *p : objectives)
            m->m_objectives.push_back(static_cast<S_MissionObjective *>(p));
        auto &store = *g_gameProfile.m_humanStore;
        store.m_profiles.clear();
        for (int k = 0; k < Men(); ++k)
            store.m_profiles.push_back(PMan(k));
        g_gameProfile.m_campaign->m_current = w.current;
        g_pDiary->m_texts = w.diary;
        return;
    }
    OSquad() = OList(squad);
    Ref<bool>(mission, 0x2C) = w.tutorial;
    Ref<S_OVec<void *>>(mission, 0x30) = OList(objectives);
    Ref<S_OVec<void *>>(OriginalAt<void **>(0x008aea1c)[0], 0) = OList(std::vector<void *>(g_men[0], g_men[0] + Men()));
    Ref<int>(g_campaign[0], 0xE8) = w.current;
    Ref<S_OVec<int>>(g_oDiary, 4) = OList(w.diary);
}
void SnapWorld()
{
    for (int k = 0; k < Men(); ++k) {
        const void *p = g_men[g_side][k];
        const S_SoldierProfile *q = PMan(k);
        std::vector<int> medals;
        if (g_side)
            medals = q->unknown28;
        else
            medals.assign(Ref<S_OVec<int>>(p, 0x28).first, Ref<S_OVec<int>>(p, 0x28).last);
        std::string line = "man " + std::to_string(k) + " rank " + std::to_string(Ref<int>(p, 0x24)) + " ";
        line += g_side ? std::to_string(q->unknown38) + " " + std::to_string(q->unknown3C) + " " + std::to_string(q->unknown40) + " " + std::to_string(q->dead)
                       : std::to_string(Ref<int>(p, 0x38)) + " " + std::to_string(Ref<int>(p, 0x3C)) + " " + std::to_string(Ref<int>(p, 0x40)) + " " +
                             std::to_string(Ref<bool>(p, 0x70));
        line += " " + Hex(Raw(g_side ? q->stats : &Ref<float>(p, 0x48), 36)) + " medals";
        for (int m : medals)
            line += " " + std::to_string(m);
        g_log.push_back(line);
    }
    const size_t squad = g_side ? PSquad()->states.size() : OSquad().Size();
    for (size_t k = 0; k < squad; ++k) {
        const void *p = g_side ? PSquad()->states[k] : OSquad().first[k];
        g_log.push_back("squad " + Hex(Raw(static_cast<const uint8_t *>(p) + 0x10, 0x30)));
    }
}
void SnapDebriefing(const C_DebriefingMenu *p)
{
    std::string line = "page " + std::to_string(g_side ? p->m_diaryPage : Ref<int>(g_menu, 0x1B0)) + " shown " +
                       std::to_string(g_side ? p->m_shownSoldier : Ref<int>(g_menu, 0x1B4)) + " frames";
    I3D_frame *const *frames = g_side ? &p->m_medalFrames[0][0] : &Ref<I3D_frame *>(g_menu, 0x1B8);
    for (int k = 0; k < (0x268 - 0x1B8) / 4; ++k)
        line += " " + Name(frames[k]);
    frames = g_side ? &p->m_newMedalSlot : &Ref<I3D_frame *>(g_menu, 0x278);
    for (int k = 0; k < 3; ++k)
        line += " " + Name(frames[k]);
    g_log.push_back(line);
    SnapMenu();
    SnapWorld();
}

// ---- what the debriefing calls ----
void *TC O_Get(void *, int index) { return ManAt(index); }
int MemberIndex(const void *soldier)
{
    const size_t squad = g_side ? PSquad()->states.size() : OSquad().Size();
    for (size_t k = 0; k < squad; ++k)
        if (soldier == (g_side ? PSquad()->states[k] : OSquad().first[k]))
            return int(k);
    return -1;
}
void TC O_ReturnItems(void *soldier) { Log("ReturnItems %d", MemberIndex(soldier)); }
// (Getters, not logged: the copy protection asks for the mission too.)
int TC O_MissionNumber(void *, int current) { return current == g_w.current ? g_w.mission : -50; }
int TC O_Operation(void *, int current) { return current == g_w.current ? g_w.operation : -50; }
void *TC O_Mission(void *) { return g_mission[g_side]; }
void *TC O_Diary(void *) { return g_oDiary; }
void *__cdecl O_App() { return g_app; }
void *__cdecl O_Module() { return g_module; }
void TC O_Commit(void *) { Log("diary CommitCurrent"); }
void TC O_ClearCurrent(void *) { Log("diary ClearCurrent"); }
bool TC O_SetProgress(void *, int campaign, int mission)
{
    Log("SetProgress %d %d", campaign, mission);
    return true;
}
int TC O_GetProgress(void *, int campaign)
{
    Log("GetProgress %d", campaign);
    return g_w.progress;
}
void TC O_Reset(void *) { Log("ResetGame"); }
C_str SaveName(int campaign, int mission)
{
    char text[40];
    std::snprintf(text, sizeof text, "save %d %d", campaign, mission);
    Log("GetSaveFileName %d %d", campaign, mission);
    return C_str(text);
}
void *TC O_SaveName(void *, void *out, int campaign, int mission)
{
    new (out) C_str(SaveName(campaign, mission));
    return out;
}
bool TC O_Advance(void *)
{
    Log("AdvanceToMission");
    return g_w.advance;
}
void TC O_Single(void *, int campaign, int mission) { Log("SetupSingleMission %d %d", campaign, mission); }
bool SaveOrLoad(const char *what, const C_str &name, bool flag, bool answer)
{
    g_log.push_back(what + (" " + Quote(name)) + " " + std::to_string(flag));
    return answer;
}
bool TC O_Load(void *, const C_str &name, bool flag) { return SaveOrLoad("LoadGame", name, flag, g_w.load); }
bool TC O_Save(void *, const C_str &name, bool flag) { return SaveOrLoad("SaveGame", name, flag, true); }
void TC O_SetMusic(void *, int track, int position) { Log("SetBackgroundMusic %d %d", track, position); }
void TC O_Fade(void *, float volume, int time) { Log("FadeBackgroundMusic %s %d", FloatText(volume).c_str(), time); }
int __cdecl O_Protection() { return 0; }

std::string PartName(const void *p) { return p == g_menu ? "menu" : ""; }
bool NeverMissing(const char *name)
{
    const std::string n = name;
    const std::string end = n.size() > 2 ? n.substr(n.size() - 2) : "";
    return end == "_a" || end == "_b" || n == "text_01" || n == "text_02" || (n == "model0" && !g_w.squad.empty());
}

struct S_Step {
    int op, a, b;
    uint32_t id;
};
void Test(std::vector<std::string> *logs)
{
    RollWorld();
    RollMenu(P(0.3) ? 40 : 0, P(0.4) ? 25 : 0, P(0.3) ? 40 : 0);
    const int mode = Pick({5, 5, 5, 6, 0});
    const std::vector<uint32_t> shown = [] {
        std::vector<uint32_t> ids;
        for (int k = I(0, 3); k-- > 0;)
            ids.push_back(uint32_t(I(1, 3)) << 26 | (P(0.2) ? 0x100000u : 0u));
        return ids;
    }();
    std::vector<S_Step> steps;
    for (int k = I(1, 8); k-- > 0;) {
        const uint32_t ids[] = {MENU_MSG_ESCAPE, MENU_MSG_ESCAPE, 0x2000034, 0x20000C8, 0x2000075, 0x200007C, MENU_MSG_QUIT};
        steps.push_back(S_Step{I(0, 11), I(0, 5), I(-1, 9), Pick(ids) | (P(0.3) ? 0x4001000u : 0u)});
    }
    const bool start = P(0.7);
    for (int side = 0; side < 2; ++side) {
        C_DebriefingMenu *p = StartMenu<C_DebriefingMenu>(side, 0x290, mode);
        if (!side)
            Ref<int>(g_menu, 0x1B0) = Ref<int>(g_menu, 0x1B4) = -1;
        StartWorld();
        std::vector<void *> screens;
        for (uint32_t id : shown)
            screens.push_back(NewScreenWith(id, {}));
        ShowScreens(screens);
        if (start) {
            Log("OnStart %d", side ? p->OnStart(nullptr) : OThis<bool>(0x0068cfe0, g_menu, nullptr));
            SnapDebriefing(p);
        }
        Log("BuildScreens %d", side ? p->BuildScreens() : OThis<bool>(0x0068d5e0, g_menu));
        SnapDebriefing(p);
        const bool built = side ? p->m_medalFrames[0][0] != nullptr : Ref<void *>(g_menu, 0x1B8) != nullptr;
        for (const S_Step &s : steps) {
            g_valueAnswers.clear();
            if (s.op < 4) {
                S_ControlMessage m;
                m.id = s.id;
                side ? p->OnMessage(&m) : OThis<void>(0x0068d0f0, g_menu, &m);
            } else if (s.op < 7) {
                g_valueAnswers = {0, 1, 2, 3, 4, 5, 8, uint32_t(-1), uint32_t(-2), uint32_t(-3)};
                static const uint32_t ids[] = {0, 0x8300000, 0x8400000, 0x8400000, 0x4900000, 0x4900000};
                g_found[side][0x8200000] = NewControl(0x8200000);
                void *c = ids[s.a] ? NewControl(ids[s.a]) : nullptr;
                Log("OnDiaryPage %d", side ? C_DebriefingMenu::OnDiaryPage(p, nullptr, static_cast<C_Control *>(c), 0, 0)
                                           : OThis<bool>(0x0068e160, g_menu, nullptr, c, 0u, 0u));
            } else if (s.op < 10) {
                g_valueAnswers = {0, 1, 2, 3, 4};
                void *c = s.a ? NewControl(0x4700000) : nullptr;
                Log("OnSoldierScroll %d", side ? C_DebriefingMenu::OnSoldierScroll(p, nullptr, static_cast<C_Control *>(c), 0, 0)
                                               : OThis<bool>(0x0068ff70, g_menu, nullptr, c, 0u, 0u));
            } else if (built) {
                // Shown straight: without the man or the member at times, a rank up to 9.
                const size_t squad = side ? PSquad()->states.size() : OSquad().Size();
                void *member = s.b >= 0 && size_t(s.b) < squad ? (side ? PSquad()->states[size_t(s.b)] : OSquad().first[s.b]) : nullptr;
                void *man = s.a ? g_men[side][0] : nullptr;
                const int rank = man ? Ref<int>(man, 0x24) : 0;
                if (man && s.a > 3)
                    Ref<int>(man, 0x24) = 4 + s.b / 2 + s.a - 4;
                auto *pm = static_cast<S_SoldierProfile *>(man);
                auto *ps = static_cast<S_SquadSoldier *>(member);
                side ? C_DebriefingMenu::ShowSkills(pm, ps) : OThis<void>(0x006905d0, g_menu, man, member);
                side ? p->ShowRank(pm, ps) : OThis<void>(0x006907b0, g_menu, man, member);
                if (!man || member)
                    side ? p->ShowMedals(pm, ps) : OThis<void>(0x00690020, g_menu, man, member);
                if (man)
                    Ref<int>(man, 0x24) = rank;
            }
            SnapDebriefing(p);
        }
        g_valueAnswers.clear();
        SnapFrames();
        logs[side].swap(g_log);
    }
}

// (The diary's page break: none, or a page.)
void PageAnswer(S_ControlMessage *m, int answer)
{
    if ((m->id & CONTROL_MSG_MASK) == CONTROL_MSG_GET_PAGE_BREAK)
        m->value = uint32_t((answer >> 3) % 8 - 3);
}
void SetUp()
{
    SetUpProfileKit();
    SetUpBoxes();
    SetUpMenus();
    g_messageAnswered = PageAnswer;
    g_partName = PartName;
    g_neverMissing = NeverMissing;
    NameFn(&C_DebriefingMenu::OnDiaryPage, 0x0068e160, "OnDiaryPage");
    NameFn(&C_DebriefingMenu::OnSoldierScroll, 0x0068ff70, "OnSoldierScroll");
    for (int k = 0; k < 8; ++k)
        g_rankNames[k].textId2 = OriginalAt<int *>(0x008ae960)[k * 4 + 1] = 0x2792 + k;
    for (int k = 0; k < 24; ++k)
        g_rosterTexts[k] = OriginalAt<int *>(0x008ae900)[k] = 0x2774 + k;
    static uint8_t oStore[0x40], pStore[0x40], pDiary[0x80];
    g_pDiary = reinterpret_cast<C_Diary *>(pDiary);
    g_gameProfile.m_campaign = reinterpret_cast<C_Campaign *>(g_campaign[1]);
    g_gameProfile.m_missionSquad = PSquad();
    g_gameProfile.m_humanStore = reinterpret_cast<C_HumanStore *>(pStore);
    g_gameProfile.m_player = reinterpret_cast<C_PlayerProfile *>(g_player);
    g_gameProfile.m_playMode = reinterpret_cast<decltype(g_gameProfile.m_playMode)>(g_play[1]);
    uint8_t *profile = OriginalAt<uint8_t *>(0x008aea0c);
    Ref<void *>(profile, 0x04) = g_campaign[0];
    Ref<void *>(profile, 0x10) = oStore;
    Ref<void *>(profile, 0x14) = g_squad[0];
    Ref<void *>(profile, 0x20) = g_player;
    Ref<void *>(profile, 0x28) = g_play[0];
    g_moduleVt[0x60 / 4] = const_cast<void *>(Fn(O_SetMusic));
    g_moduleVt[0x64 / 4] = const_cast<void *>(Fn(O_Fade));
    Ref<void *>(g_module, 0) = g_moduleVt;
#ifndef HD2_DEDICATED   // (the server has no copy protection: nothing calls the slot)
    *OriginalAt<const void **>(0x00a59000) = Fn(O_Protection);
#endif
    const S_Redirect redirects[] = {
        {0x006a1f50, Fn(O_Get)},     {0x006a2bf0, Fn(O_ReturnItems)}, {0x006b91e0, Fn(O_MissionNumber)}, {0x006b92b0, Fn(O_Operation)},
        {0x006b94b0, Fn(O_Mission)}, {0x006ae7c0, Fn(O_Diary)},       {0x006dcd10, Fn(O_App)},           {0x004336c0, Fn(O_Module)},
        {0x006a7c80, Fn(O_Commit)},  {0x006a8390, Fn(O_ClearCurrent)}, {0x006b15f0, Fn(O_SetProgress)},  {0x006b16e0, Fn(O_GetProgress)},
        {0x006b6850, Fn(O_Reset)},   {0x006b7a00, Fn(O_SaveName)},    {0x006b8d40, Fn(O_Advance)},       {0x006b99a0, Fn(O_Single)},
        {0x006c3660, Fn(O_Load)},    {0x006c3d20, Fn(O_Save)},
    };
    for (const S_Redirect &r : redirects)
        RedirectOriginal(r.at, r.to);
}

}  // namespace H

// ---- the port's side ----
bool S_SoldierProfile::HasUnknown28(int value) const { return std::find(unknown28.begin(), unknown28.end(), value) != unknown28.end(); }
S_SoldierProfile *C_HumanStore::Get(int index) const { return static_cast<S_SoldierProfile *>(H::ManAt(index)); }
void S_SquadSoldier::ReturnItems() { H::O_ReturnItems(this); }
int C_Campaign::GetMissionNumber(int campaign) { return H::O_MissionNumber(this, campaign); }
int C_Campaign::GetOperationIndex(int campaign) { return H::O_Operation(this, campaign); }
C_MissionDef *C_Campaign::GetCurrentMission() { return static_cast<C_MissionDef *>(H::O_Mission(this)); }
bool C_Campaign::AdvanceToMission() { return H::O_Advance(this); }
bool C_Campaign::SetupSingleMission(int campaign, int mission)
{
    H::O_Single(this, campaign, mission);
    return true;
}
S_MissionObjective *C_MissionDef::GetObjective(int index) const { return m_objectives[size_t(index)]; }
C_Diary *C_PlayerProfile::GetDiary() { return H::g_pDiary; }
void C_Diary::CommitCurrent() { H::O_Commit(this); }
void C_Diary::ClearCurrent() { H::O_ClearCurrent(this); }
bool C_PlayerProfile::SetProgress(int campaign, int mission) { return H::O_SetProgress(this, campaign, mission); }
int C_PlayerProfile::GetProgress(int campaign) const { return H::O_GetProgress(nullptr, campaign); }
void C_GameProfile::ResetGame() { H::O_Reset(this); }
C_str C_GameProfile::GetSaveFileName(int campaign, int mission) { return H::SaveName(campaign, mission); }
C_GameApp *GetGameApp() { return reinterpret_cast<C_GameApp *>(H::g_app); }
bool C_GameApp::LoadGame(const C_str &name, bool flag) { return H::O_Load(this, name, flag); }
bool C_GameApp::SaveGame(const C_str &name, bool flag) { return H::O_Save(this, name, flag); }
C_SoundModule *GetSoundModule() { return reinterpret_cast<C_SoundModule *>(H::g_module); }
void C_SoundModule::SetBackgroundMusic(int track, int position) { H::O_SetMusic(this, track, position); }
void C_SoundModule::FadeBackgroundMusic(float volume, int time) { H::O_Fade(this, volume, time); }

int main()
{
    using namespace H;
    int exitCode = 0;
    if (!StartKit("debriefing_diff", exitCode))
        return exitCode;
    SetUp();
    const int rounds = Rounds();
    g_case = "Debriefing";
    for (g_round = 0; g_round < rounds; ++g_round) {
        std::vector<std::string> logs[2];
        Test(logs);
        CompareLogs(logs[0], logs[1]);
        ShowLogs(logs[0], logs[1]);
    }
    std::printf("debriefing_diff: %d checks, %d failures\n", checks, failures);
    return failures != 0;
}
