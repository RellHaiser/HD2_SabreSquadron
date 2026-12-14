// The campaign's squad screen (game/squad_menu.cpp, 0x00690ba0 .. 0x00696ef0, GetProfileName) against the original
// executable's. The menu base, the screens, the medals' popup and the frames are loggers (menu_fake.inc), so are the squad's
// soldiers' functions, the roster's files and the cursor; the roster and the squad are each side's own blocks; screen.cpp
// and control.cpp are linked (the controls looked up by id are a real tree of fakes).
//
// A round: a roster (to 33 soldiers, or one to be loaded), a squad of it, a play mode, an operation; the menu started, its
// screens built, then soldiers picked, assigned, detached, dragged and dropped, selected automatically, renamed, the medals
// hovered, the messages; the menu's fields, the slots, the squad and the roster logged after every step.
//
// Not given (the original goes on with null, past its lists or without end): the medals' frames missing, a soldier twice in
// the slots (the pictures of those in them are hidden), fewer than 30 soldiers selected from automatically or given their
// medals, nobody living to select, more than four soldiers in the squad, a picture moved without its copy.
// The copy protection is answered as a good copy's.
// build_squad_menu_diff.bat; HD2_PROFILE_ROUNDS (1,500; HD2_PROFILE_QUICK: 300), HD2_PROFILE_SEED.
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

#include "test_medal_description.h"

#include "game/campaign.h"
#include "game/cursor.h"
#include "game/pending.h"
#include "game/profile.h"
#include "game/soldier.h"
#include "game/squad_menu.h"

#include "original_exe.h"

#define INTERFACE_FRAMES 260
#define MENU_FIRST_NAMED 120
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

S_RankName g_rankNames[8];

namespace H {

constexpr int DRAG_FRAME = 7;
constexpr uint32_t ROSTER = 0x4101000, PLACES = 0x4800000;

// ---- a round's world, drawn once ----
struct S_Man {
    std::string full, custom;
    int rank, text;
    std::vector<int> medals;
    float stats[9];
    bool dead;
    uint32_t face;
};
struct S_Member {
    int profile, speech;
    bool deployed, autoEquip;
};
struct S_World {
    std::vector<S_Man> roster;
    std::vector<S_Member> squad;
    bool empty, load;
    int single, mode, current, mission, operation;
    uint32_t seed;
} g_w;
void RollWorld()
{
    S_World &w = g_w;
    w = S_World();
    const double dead = P(0.05) ? 1 : P(0.2) ? 0.94 : 0.2;
    for (int k = P(0.75) ? I(30, 33) : P(0.5) ? I(1, 5) : I(1, 29); k-- > 0;) {
        S_Man m;
        m.full = Pick({"John Smith", "A B", ""});
        m.custom = P(0.6) ? "" : "Custom %d";
        m.rank = I(0, 7);
        m.text = I(1, 30000);
        const double most = P(0.3) ? 0.8 : 0.2;
        for (int medal = 0; medal < 12; ++medal)
            if (P(most))
                m.medals.push_back(medal);
        std::shuffle(m.medals.begin(), m.medals.end(), g_rng);
        for (float &s : m.stats)
            s = P(0.3) ? Pick({100.0f, 99.5f, 0.0f, 800.0f, 12.5f}) : P(0.4) ? float(I(60, 64)) : F(0, 105);
        m.dead = P(dead);
        m.face = P(0.2) ? 0 : 0x1234 + uint32_t(k);
        w.roster.push_back(m);
    }
    w.empty = P(0.06);
    w.load = P(0.7);
    std::vector<int> order;
    for (int k = 0; k < int(w.roster.size()); ++k)
        order.push_back(k);
    std::shuffle(order.begin(), order.end(), g_rng);
    for (int k = P(0.2) ? 0 : I(1, 4); k-- > 0 && !w.empty;)
        if (size_t(k) < order.size())
            w.squad.push_back(S_Member{P(0.1) ? -1 : order[size_t(k)], P(0.4) ? -1 : I(0, 5), P(0.5), P(0.5)});
    w.single = P(0.7) ? 0 : 1;
    w.mode = P(0.75) ? I(0, 1) : 2;
    w.current = P(0.7) ? 0 : I(1, 2);
    w.mission = Pick({1, 2, 2, 15, 15, 20});
    w.operation = P(0.4) ? 0 : I(1, 7);
    w.seed = U32();
}

// ---- each side's blocks ----
alignas(16) uint8_t g_campaign[2][0x200], g_squad[2][0x40], g_play[2][0x40], g_cursorBlock[2][0x100], g_scenes[0x400];
void *g_meshVt[16], *g_mesh[4] = {g_meshVt};
uint8_t g_store[2][0x40];
void *g_men[2][40];
S_vector g_cursorPos, g_move;
int Men() { return int(g_w.roster.size()); }
void *ManAt(int index);
S_SoldierProfile *PMan(int k) { return static_cast<S_SoldierProfile *>(g_men[1][k]); }
S_MissionSquad *PSquad() { return reinterpret_cast<S_MissionSquad *>(g_squad[1]); }
S_OVec<void *> &OSquad() { return Ref<S_OVec<void *>>(g_squad[0], 4); }
S_OVec<void *> &OStore() { return Ref<S_OVec<void *>>(g_store[0], 0); }
template <class T> S_OVec<T> OList(const std::vector<T> &v)
{
    T *p = static_cast<T *>(std::malloc((v.size() + 1) * sizeof(T)));
    std::copy(v.begin(), v.end(), p);
    return S_OVec<T>{0, p, p + v.size(), p + v.size() + 1};
}
int Count() { return int(g_side ? g_gameProfile.m_humanStore->m_profiles.size() : OStore().Size()); }
void *ManAt(int index) { return index >= 0 && index < Count() ? g_men[g_side][index] : nullptr; }
void FillStore(bool full)
{
    const std::vector<void *> men(g_men[g_side], g_men[g_side] + (full ? Men() : 0));
    if (!g_side) {
        OStore() = OList(men);
        return;
    }
    auto &profiles = g_gameProfile.m_humanStore->m_profiles;
    profiles.clear();
    for (void *m : men)
        profiles.push_back(static_cast<S_SoldierProfile *>(m));
}
size_t SquadSize() { return g_side ? PSquad()->states.size() : OSquad().Size(); }
void *SquadAt(size_t k) { return g_side ? static_cast<void *>(PSquad()->states[k]) : OSquad().first[k]; }
#define SF(S, OFF, MEMBER) (g_side ? static_cast<S_SquadSoldier *>(S)->MEMBER : Ref<decltype(S_SquadSoldier::MEMBER)>(S, OFF))
#define SETF(S, OFF, MEMBER, VALUE) \
    (g_side ? static_cast<S_SquadSoldier *>(S)->MEMBER : Ref<decltype(S_SquadSoldier::MEMBER)>(S, OFF)) = VALUE
void *AddMember(int profile, int speech, bool deployed, bool autoEquip)
{
    void *s = g_side ? static_cast<void *>(new S_SquadSoldier()) : std::calloc(1, 0x100);
    SETF(s, 0x3C, profileIndex, profile);
    SETF(s, 0x48, speechSet, speech);
    SETF(s, 0x44, deployed, deployed);
    SETF(s, 0x0A, autoEquip, autoEquip);
    if (g_side) {
        PSquad()->states.push_back(static_cast<S_SquadSoldier *>(s));
    } else {
        std::vector<void *> all(OSquad().first, OSquad().last);
        all.push_back(s);
        OSquad() = OList(all);
    }
    return s;
}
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
            q->unknown44 = m.text;
            std::copy(m.stats, m.stats + 9, q->stats);
            q->dead = m.dead;
        } else {
            Ref<S_OVec<int>>(p, 0x28) = OList(m.medals);
            Ref<int>(p, 0x44) = m.text;
            std::copy(m.stats, m.stats + 9, &Ref<float>(p, 0x48));
            Ref<bool>(p, 0x70) = m.dead;
        }
    }
    FillStore(!w.empty);
    if (s)
        PSquad()->states.clear();
    else
        OSquad() = S_OVec<void *>{0, nullptr, nullptr, nullptr};
    for (const S_Member &m : w.squad)
        AddMember(m.profile, m.speech, m.deployed, m.autoEquip);
    Ref<int>(g_play[s], 4) = w.single;
    Ref<int>(g_play[s], 8) = w.mode;
    if (s)
        g_gameProfile.m_campaign->m_current = w.current;
    else
        Ref<int>(g_campaign[0], 0xE8) = w.current;
}

// ---- the menu's fields ----
C_SquadMenu *M() { return static_cast<C_SquadMenu *>(g_menu); }
#define MF(OFF, MEMBER) (g_side ? M()->MEMBER : Ref<decltype(M()->MEMBER)>(g_menu, OFF))
S_SquadSlot *Slots() { return g_side ? M()->m_slots : &Ref<S_SquadSlot>(g_menu, 0x1C8); }
static_assert(sizeof(S_SquadSlot) == 0x14, "the original's slot");
I3D_frame *MedalFrame() { return g_side ? M()->m_medalFrames[0][0] : Ref<I3D_frame *>(g_menu, 0x218); }
void *Popup() { return Ref<void *>(g_menu, g_side ? offsetof(C_MenuState, m_popup) : 0xFC); }
bool InSlots(int profile)
{
    for (int k = 0; k < 4; ++k)
        if (Slots()[k].profile == profile)
            return true;
    return false;
}
void Snap()
{
    SnapMenu();
    std::string line = "slot " + std::to_string(MF(0x1B0, m_selectedSlot)) + " soldier " + std::to_string(MF(0x1B4, m_selectedSoldier)) + " roster " +
                       std::to_string(MF(0x1B8, m_rosterSelected)) + " " + Name(MF(0x1BC, m_dragged)) + " " + Name(MF(0x1C0, m_rosterSelector)) + " " +
                       Name(MF(0x1C4, m_selector)) + " popup " + std::to_string(Popup() != nullptr) + " info " +
                       std::to_string(g_side ? g_squadInfoShown : *OriginalAt<bool *>(0x008ae692));
    for (int k = 0; k < 4; ++k) {
        const S_SquadSlot &s = Slots()[k];
        line += " [" + std::to_string(s.removable) + " " + std::to_string(s.profile) + " " + HexWord(s.picture) + " " + HexWord(s.name) + " " + HexWord(s.rank) + "]";
    }
    g_log.push_back(line);
    I3D_frame *const *frames = g_side ? &M()->m_medalFrames[0][0] : &Ref<I3D_frame *>(g_menu, 0x218);
    I3D_frame *const *places = g_side ? M()->m_medalSlots : &Ref<I3D_frame *>(g_menu, 0x278);
    line = "medals";
    for (int k = 0; k < 24; ++k)
        line += " " + Name(frames[k]);
    for (int k = 0; k < 12; ++k)
        line += " " + Name(places[k]);
    g_log.push_back(line);
    line = "squad";
    for (size_t k = 0; k < SquadSize(); ++k) {
        void *s = SquadAt(k);
        line += " [" + std::to_string(SF(s, 0x3C, profileIndex)) + " " + std::to_string(SF(s, 0x48, speechSet)) + " " + std::to_string(SF(s, 0x44, deployed)) + " " +
                std::to_string(SF(s, 0x0A, autoEquip)) + "]";
    }
    g_log.push_back(line);
    line = "roster " + std::to_string(Count());
    for (int k = 0; k < Men(); ++k) {
        const void *p = g_men[g_side][k];
        const std::vector<int> medals =
            g_side ? PMan(k)->unknown28 : std::vector<int>(Ref<S_OVec<int>>(p, 0x28).first, Ref<S_OVec<int>>(p, 0x28).last);
        line += " ";
        for (int m : medals)
            line += char('a' + m);
        line += Quote(Ref<C_str>(p, 0x14));
    }
    g_log.push_back(line);
}

// ---- what the menu calls ----
void *TC O_Get(void *, int index) { return ManAt(index); }
void ReturnedItems(const void *soldier)
{
    for (size_t k = 0; k < SquadSize(); ++k)
        if (soldier == SquadAt(k))
            Log("ReturnItems %d", int(k));
}
void TC O_ReturnItems(void *soldier) { ReturnedItems(soldier); }
void *TC O_AddSoldier(void *)
{
    Log("AddSoldier");
    return AddMember(-1, -1, true, false);
}
bool TC O_SetProfile(void *soldier, int profile, int level)
{
    Log("SetProfile %d %d", profile, level);
    SETF(soldier, 0x3C, profileIndex, profile);
    return true;
}
void *TC O_FindState(void *, int profile)
{
    for (size_t k = 0; k < SquadSize(); ++k)
        if (SF(SquadAt(k), 0x3C, profileIndex) == profile)
            return SquadAt(k);
    return nullptr;
}
int TC O_MissionNumber(void *, int current) { return current == g_w.current ? g_w.mission : -50; }
int TC O_Operation(void *, int current) { return current == g_w.current ? g_w.operation : 3; }
bool LoadStore(const C_str &name)
{
    g_log.push_back("store Load " + Quote(name));
    if (g_w.load)
        FillStore(true);
    return g_w.load;
}
bool TC O_LoadStore(void *, uint32_t name) { return LoadStore(reinterpret_cast<const C_str &>(name)); }
bool TC O_SaveNames(void *)
{
    Log("SaveCustomNames");
    return true;
}
bool TC O_HasMedal(void *p, int medal)
{
    const S_OVec<int> &v = Ref<S_OVec<int>>(p, 0x28);
    return std::find(v.first, v.last, medal) != v.last;
}
void SetName(void *man, const C_str &name) { Ref<C_str>(man, 0x14) = name; }
void TC O_SetName(void *man, const C_str &name) { SetName(man, name); }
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
bool PopupBuilt(const void *s, const void *desc)
{
    Log("c%d popup Build %d", FakeIndex(s), desc != nullptr);
    return true;
}
bool TC OP_Build(void *s, const void *desc) { return PopupBuilt(s, desc); }
bool g_noVisual;
I3D_frame *NewVisual(uint32_t) { return g_noVisual ? nullptr : FrameAt(DRAG_FRAME); }
uint32_t __stdcall F_VisualType(void *f)
{
    Log("%s GetVisualType", Name(f).c_str());
    return 7;
}
void __stdcall F_OwnMesh(void *f) { Log("%s DuplicateMesh", Name(f).c_str()); }
void __stdcall F_Alpha(void *f, float alpha) { Log("%s SetAlpha %s", Name(f).c_str(), FloatText(alpha).c_str()); }
void __stdcall M_Materials(void *) { Log("mesh DuplicateMaterials"); }

uint32_t g_index;
std::string g_newName;
void Answered(S_ControlMessage *m, int)
{
    const uint32_t code = m->id & CONTROL_MSG_MASK;
    if (code == CONTROL_MSG_GET_INDEX)
        m->value = g_index;
    if (code == CONTROL_MSG_GET_TEXT)
        m->text = C_str(g_newName.c_str());
}
std::string PartName(const void *p) { return p && p == g_menu ? "menu" : p == g_scenes ? "scene" : ""; }
bool g_placesMissing;
bool NeverMissing(const char *name)
{
    const std::string n = name;
    const std::string end = n.size() > 2 ? n.substr(n.size() - 2) : "";
    if (n.compare(0, 4, "made") == 0)                   // (the places' frame may: the third made, after the roster's pictures)
        return !g_placesMissing || std::atoi(name + 4) != std::min(Count(), 30) + 2;
    return end == "_a" || end == "_b" || n == "panel01" || n == "death" || n == "photo04";
}

// ---- the controls ----
void *AddTo(void *parent, uint32_t id, int index = -1, int frame = 4)
{
    void *c = NewControl(id);
    if (g_side) {
        auto *p = static_cast<C_Control *>(parent), *q = static_cast<C_Control *>(c);
        q->m_parent = p;
        q->m_frame = FrameAt(frame);
        q->m_index = index;
        p->m_children.push_back(q);
        return c;
    }
    Ref<void *>(c, 0x4C) = parent;
    Ref<void *>(c, 0x50) = FrameAt(frame);
    Ref<int>(c, 0x5C) = index;
    auto &list = Ref<S_OVec<void *>>(parent, 4);
    std::vector<void *> all(list.first, list.last);
    all.push_back(c);
    list = OList(all);
    return c;
}
struct S_Tree {
    void *screen, *button, *roster[40], *places[12];
} g_tree;
void MakeTree(bool soldiers)
{
    g_tree = S_Tree();
    g_tree.screen = NewScreenWith(0x4000000, {});
    void *list = AddTo(AddTo(g_tree.screen, 0x4100000), ROSTER);
    for (int k = 0; soldiers && k < Count(); ++k)
        g_tree.roster[k] = AddTo(list, ROSTER | uint32_t(k + 1) << 4, k, 4 + k % 2);
    void *places = AddTo(g_tree.screen, PLACES);
    for (int k = 0; k < 12; ++k)
        g_tree.places[k] = AddTo(places, PLACES | uint32_t(k + 1) << 12, -1, 6);
    g_tree.button = AddTo(g_tree.screen, 0x4900000);
}
void SetIndexes()
{
    for (int k = 0; k < 4; ++k)
        Ref<int>(g_tree.places[k * 3 + 2], g_side ? offsetof(C_Control, m_index) : 0x5C) = Slots()[k].profile;
}

struct S_Step {
    int op, a, b, soldier;
    uint32_t id, index, notify, hovered;
    bool flag, visual;
    S_vector pos, move;
    std::string text;
};
void Test(std::vector<std::string> *logs)
{
    RollWorld();
    g_side = 0;
    g_placesMissing = P(0.05);
    RollMenu(P(0.1) ? 40 : 0, P(0.4) ? 25 : g_placesMissing ? 60 : 0, P(0.2) ? 40 : 0);
    for (int k = 0; k < FRAMES; ++k)
        Ref<void *>(FrameAt(k), 0x1E0) = g_mesh;
    g_arenaStart = g_arena;
    const int count = g_w.empty && !g_w.load ? 0 : Men();
    const int mode = count >= 30 || g_w.single ? I(1, 2) : 1;
    const bool start = g_w.empty || P(0.8);
    std::vector<S_Step> steps;
    for (int k = I(2, 18); k-- > 0;) {
        S_Step s;
        s.op = P(0.7) ? I(0, 9) : I(10, 19);
        s.a = I(0, 11);
        s.b = I(-1, 34);
        s.soldier = P(0.5) ? I(0, 3) : I(0, 32);
        const uint32_t ids[] = {MENU_MSG_ESCAPE, 0x200006A, 0x200006A, 0x2000072, 0x2000072, MENU_MSG_QUIT};
        s.id = Pick(ids) | (P(0.3) ? 0x4001000u : 0u);
        s.index = P(0.9) ? uint32_t(I(0, 3)) : uint32_t(Pick({-1, 4, 5}));
        s.notify = P(0.5) ? uint32_t(CONTROL_NOTIFY_ENTER) : P(0.8) ? uint32_t(CONTROL_NOTIFY_LEAVE) : uint32_t(CONTROL_NOTIFY_CLICK);
        s.hovered = P(0.8) ? PLACES | uint32_t(I(1, 12)) << 12 : Pick({0u, ~0u, 0x4101010u});
        s.flag = P(0.5);
        s.visual = P(0.9);
        s.pos = S_vector(P(0.1) ? 0.5f : F(0, 1), F(0, 1), F(0, 1));
        s.move = S_vector(F(-1, 1), F(-1, 1), F(-1, 1));
        s.text = Pick({"", "New name", "x"});
        steps.push_back(s);
    }
    for (int side = 0; side < 2; ++side) {
        C_SquadMenu *p = StartMenu<C_SquadMenu>(side, 0x2B0, mode);
        void *const o = g_menu;
        if (!side) {
            Ref<int>(o, 0x1B4) = -1;
            Ref<bool>(o, 0x1B8) = true;
            for (int k = 0; k < 4; ++k)
                Slots()[k] = S_SquadSlot();
        }
        (side ? g_squadInfoShown : *OriginalAt<bool *>(0x008ae692)) = false;
        Ref<void *>(g_menu, side ? offsetof(C_MenuState, m_scene) : 0x30) = g_scenes;
        Ref<void *>(g_menu, side ? offsetof(C_MenuState, m_cursor) : 0xF4) = g_cursorBlock[side];
        StartWorld();
        bool started = true;
        if (start) {
            started = side ? p->OnStart(nullptr) : OThis<bool>(0x00690be0, o, nullptr);
            Log("OnStart %d", started);
            Snap();
        }
        if (started) {
            MakeTree(!Missing("model0", g_modelsMissing));
            ShowScreens({g_tree.screen});
            Log("BuildScreens %d", side ? p->BuildScreens() : OThis<bool>(0x00691570, o));
            Snap();
        }
        const bool medals = MedalFrame() != nullptr, places = Slots()[0].picture == (PLACES | 3u << 12);
        for (const S_Step &s : steps) {
            if (!started)
                break;
            Log("step %d", s.op);
            SetIndexes();
            g_index = s.index;
            g_newName = s.text;
            g_cursorPos = s.pos;
            g_move = s.move;
            g_noVisual = !s.visual;
            Ref<uint32_t>(g_cursorBlock[side], HOVERED_ID_AT(side)) = s.hovered;
            const int selected = MF(0x1B4, m_selectedSoldier);
            // (A roster soldier once only in the slots.)
            const bool twice = selected >= 0 && MF(0x1B8, m_rosterSelected) && InSlots(selected);
            void *picture = s.flag ? g_tree.places[s.a] : g_tree.roster[s.soldier];
            if (!s.flag && InSlots(s.soldier))
                picture = g_tree.places[2];
            auto *const pc = static_cast<C_Control *>(picture);
            const auto call = [&](ControlCallback port, uint32_t orig, void *control, uint32_t notify = 0) {
                return side ? port(p, p, static_cast<C_Control *>(control), notify, 0) : OThis<bool>(orig, o, o, control, notify, 0);
            };
            switch (s.op) {
            case 0:
            case 1:
            case 2:
                if (medals)
                    Log("OnSoldierControl %d", call(&C_SquadMenu::OnSoldierControl, 0x00694bc0, s.b == 0 ? nullptr : s.b == 1 ? g_tree.button : s.b == 2 ? AddTo(g_tree.button, 0x4405000, s.soldier) : picture));
                break;
            case 3:
            case 4:
                if (medals && places && !twice)
                    Log("OnAssign %d", call(&C_SquadMenu::OnAssign, 0x00694f30, g_tree.button));
                break;
            case 5:
            case 6:
            case 7: {                                   // dragged, moved, dropped
                if (!medals || !places || (!picture && s.b))
                    break;
                if (!OriginalHas(0x0066a420))               // (the server's cursor has no position: a stack word)
                    break;
                // (At times only picked: the drop of a soldier who stays.)
                const bool ok = s.b < 26 ? call(&C_SquadMenu::OnDragStart, 0x00693ae0, s.b ? picture : nullptr) : call(&C_SquadMenu::OnSoldierControl, 0x00694bc0, picture);
                Log("OnDragStart %d", ok);
                Snap();
                g_cursorPos.x = s.a % 4 == 0 ? s.pos.x : s.a % 4 == 1 ? 1.0f - s.pos.x : s.a % 4 == 2 ? 0.9f : 0.1f;
                if (MF(0x1B4, m_selectedSoldier) < 0 || MF(0x1BC, m_dragged))
                    Log("OnDragMove %d", call(&C_SquadMenu::OnDragMove, 0x00693e50, picture));
                const int now = MF(0x1B4, m_selectedSoldier);
                if (picture && !(now >= 0 && MF(0x1B8, m_rosterSelected) && InSlots(now)))
                    Log("OnDrop %d", call(&C_SquadMenu::OnDrop, 0x00693f00, picture));
                break;
            }
            case 8:
                if (medals && places && picture && !twice && OriginalHas(0x0066a420))
                    Log("OnSoldierNotify13 %d", call(&C_SquadMenu::OnSoldierNotify13, 0x006945c0, picture));
                break;
            case 9:
            case 10: {
                int living = 0;
                for (int k = 0; k < 30 && k < Count(); ++k)
                    living += !g_w.roster[size_t(k)].dead && !InSlots(k);
                if (medals && Count() >= 30 && living)
                    Log("OnAutoSelect %d", call(&C_SquadMenu::OnAutoSelect, 0x00695740, nullptr));
                break;
            }
            case 11:
            case 12: {
                S_ControlMessage m;
                m.id = s.id;
                m.value = uint32_t(s.b);
                std::vector<void *> screens = {g_tree.screen};
                if (s.a == 0 && (s.id & CONTROL_MSG_MASK) == MENU_MSG_ESCAPE)
                    screens.clear();
                else if (s.a < 6 && (s.id & CONTROL_MSG_MASK) == MENU_MSG_ESCAPE)
                    screens.push_back(NewScreenWith(0x8000000, {}));
                ShowScreens(screens);
                if (medals || (s.id & CONTROL_MSG_MASK) != 0x2000072)
                    side ? p->OnMessage(&m) : OThis<void>(0x00691310, o, &m);
                ShowScreens({g_tree.screen});
                break;
            }
            case 13:
                Log("SyncSquad %d", call(&C_SquadMenu::SyncSquad, 0x00695e20, nullptr));
                break;
            case 14: {
                void *c = AddTo(g_tree.button, 0x4401000, s.a);
                if (medals || !Popup())
                    Log("OnMedalHover %d", call(&C_SquadMenu::OnMedalHover, 0x00690d50, s.b ? c : nullptr, s.notify));
                break;
            }
            case 15:
                Log("OnSoldierInfo %d", call(&C_SquadMenu::OnSoldierInfo, 0x00694930, nullptr));
                Log("OnScreenTick %d", call(&C_SquadMenu::OnScreenTick, 0x00696d60, nullptr));
                Log("OnScreenHidden %d", call(&C_SquadMenu::OnScreenHidden, 0x00696ef0, nullptr));
                break;
            case 16:
                if (medals && selected >= 0)
                    Log("OnNameEdited %d", call(&C_SquadMenu::OnNameEdited, 0x00696c90, g_tree.button));
                break;
            case 17:
                if (MF(0x1C4, m_selector))
                    Log("OnSelectionPicked %d", call(&C_SquadMenu::OnSelectionPicked, 0x00691cc0, g_tree.places[s.a]));
                break;
            case 18:
                Log("OnSelectionShown %d", call(&C_SquadMenu::OnSelectionShown, 0x00691db0, nullptr));
                if (medals && s.a == 0) {
                    (side ? p->m_selectedSoldier : Ref<int>(o, 0x1B4)) = -1;
                    side ? p->ShowStats() : OFast<void>(0x00696140, o);
                }
                break;
            default:
                if (s.a == 0)
                    side ? p->OnStop() : OThis<void>(0x00693a50, o);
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
    OriginalAt<void(__cdecl *)()>(0x007e599c)();        // (the original's floats as text)
    g_partName = PartName;
    g_cursorGiven = &g_cursorPos;
    g_neverMissing = NeverMissing;
    g_messageAnswered = Answered;
    g_createVisual = NewVisual;
    for (uint32_t code : {uint32_t(CONTROL_MSG_SET_TEXT_ID)})
        g_value2Codes.push_back(code);
#define NAME_FN(FN, AT) NameFn(&C_SquadMenu::FN, AT, #FN)
    NAME_FN(SyncSquad, 0x00695e20);
    NAME_FN(OnSoldierControl, 0x00694bc0);
    NAME_FN(OnSelectionPicked, 0x00691cc0);
    NAME_FN(OnSelectionShown, 0x00691db0);
    NAME_FN(OnMedalHover, 0x00690d50);
    NAME_FN(OnDragStart, 0x00693ae0);
    NAME_FN(OnDragMove, 0x00693e50);
    NAME_FN(OnDrop, 0x00693f00);
    NAME_FN(OnSoldierNotify13, 0x006945c0);
    NAME_FN(OnAssign, 0x00694f30);
    NAME_FN(OnAutoSelect, 0x00695740);
    NAME_FN(OnScreenTick, 0x00696d60);
    NAME_FN(OnScreenHidden, 0x00696ef0);
    NAME_FN(OnNameEdited, 0x00696c90);
    NAME_FN(OnSoldierInfo, 0x00694930);
    for (int k = 0; k < 8; ++k)
        g_rankNames[k].textId2 = OriginalAt<int *>(0x008ae960)[k * 4 + 1] = 0x2792 + k;
    const auto vf = [](const void *f) { return const_cast<void *>(f); };
    Ref<void *>(g_scenes, 0) = g_sceneVt;
    Ref<void *>(g_scenes, 0x1F8) = FrameAt(3);
    g_frameVt[0x04 / 4] = vf(Fn(F_VisualType));
    g_frameVt[0xA0 / 4] = vf(Fn(F_OwnMesh));
    g_frameVt[0xA8 / 4] = vf(Fn(F_Alpha));
    g_meshVt[0x18 / 4] = vf(Fn(M_Materials));
    g_gameProfile.m_campaign = reinterpret_cast<C_Campaign *>(g_campaign[1]);
    g_gameProfile.m_missionSquad = PSquad();
    g_gameProfile.m_humanStore = reinterpret_cast<C_HumanStore *>(g_store[1]);
    g_gameProfile.m_playMode = reinterpret_cast<decltype(g_gameProfile.m_playMode)>(g_play[1]);
    uint8_t *profile = OriginalAt<uint8_t *>(0x008aea0c);
    Ref<void *>(profile, 0x04) = g_campaign[0];
    Ref<void *>(profile, 0x10) = g_store[0];
    Ref<void *>(profile, 0x14) = g_squad[0];
    Ref<void *>(profile, 0x28) = g_play[0];
#ifndef HD2_DEDICATED   // (the server has no copy protection: nothing calls the slot)
    *OriginalAt<const void **>(0x00a59000) = Fn(O_Protection);
#endif
    RedirectSlot(0x00815918, 0x6C, Fn(OF_Message));
    RedirectSlot(0x00815918, 0x80, Fn(OF_Delete));
    RedirectSlot(0x00815918, 0x8C, Fn(OP_Build));
    const S_Redirect redirects[] = {
        {0x006a1f50, Fn(O_Get)},       {0x006a2bf0, Fn(O_ReturnItems)}, {0x006b91e0, Fn(O_MissionNumber)}, {0x006b92b0, Fn(O_Operation)},
        {0x00673cf0, Fn(O_AddSoldier)}, {0x006a2610, Fn(O_SetProfile)}, {0x006b76b0, Fn(O_FindState)},     {0x006a1bb0, Fn(O_LoadStore)},
        {0x006a1680, Fn(O_SaveNames)}, {0x006a11c0, Fn(O_HasMedal)},    {0x006a0d70, Fn(O_SetName)},       {0x0066a420, Fn(O_Position)},
        {0x0066a450, Fn(O_Move)},
    };
    for (const S_Redirect &r : redirects)
        RedirectOriginal(r.at, r.to);
}

}  // namespace H

// ---- the port's side ----
S_SoldierProfile *C_HumanStore::Get(int index) const { return static_cast<S_SoldierProfile *>(H::ManAt(index)); }
bool C_HumanStore::Load(C_str name) { return H::LoadStore(name); }
bool C_HumanStore::SaveCustomNames() { return H::O_SaveNames(this); }
bool S_SoldierProfile::HasUnknown28(int value) const { return std::find(unknown28.begin(), unknown28.end(), value) != unknown28.end(); }
void S_SoldierProfile::SetCustomName(const C_str &name) { H::SetName(this, name); }
void S_SquadSoldier::ReturnItems() { H::ReturnedItems(this); }
bool S_SquadSoldier::SetProfile(int profile, int level) { return H::O_SetProfile(this, profile, level); }
S_SquadSoldier *S_MissionSquad::AddSoldier() { return static_cast<S_SquadSoldier *>(H::O_AddSoldier(this)); }
S_SquadSoldier *C_GameProfile::FindSoldierState(int profile) { return static_cast<S_SquadSoldier *>(H::O_FindState(nullptr, profile)); }
int C_Campaign::GetMissionNumber(int current) { return H::O_MissionNumber(this, current); }
int C_Campaign::GetOperationIndex(int current) { return H::O_Operation(this, current); }
#ifndef HD2_DEDICATED   // (the server review's mode: the server has no cursor; cursor.h's inline constants)
void C_Cursor::GetMove(S_vector *move) const { *move = H::g_move; }
#endif
C_TestMedalDescription::C_TestMedalDescription(I3D_scene *scene, I3D_frame *frame) : C_MedalDescriptionScreen(scene, frame) { H::ScreenMade(this, scene, frame); }
C_TestMedalDescription::~C_TestMedalDescription() { H::FakeDelete(this); }
bool C_TestMedalDescription::HandleMessage(S_ControlMessage *message) { return H::FakeMessage(this, "HandleMessage", message); }
bool C_TestMedalDescription::Build(const S_ScreenDesc *desc) { return H::PopupBuilt(this, desc); }

int main()
{
    using namespace H;
    int exitCode = 0;
    if (!StartKit("squad_menu_diff", exitCode))
        return exitCode;
    SetUp();
    const int rounds = Rounds();
    g_case = "SquadMenu";
    for (g_round = 0; g_round < rounds; ++g_round) {
        std::vector<std::string> logs[2];
        Test(logs);
        CompareLogs(logs[0], logs[1]);
        ShowLogs(logs[0], logs[1]);
    }
    std::printf("squad_menu_diff: %d checks, %d failures\n", checks, failures);
    return failures != 0;
}
