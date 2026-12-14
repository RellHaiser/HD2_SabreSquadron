// The campaign's equipment screen (game/equipment_screen.cpp, 0x00673080 .. 0x0067a3f0) against the original executable's.
// The menu base, the screens, the frames, the item types and the menu's soldier are loggers (menu_fake.inc, equip_kit.inc),
// the presets, the stocks, the drag's cursor and the store list's description the test's (loadout_fake.inc); the mission's
// record is each side's own block. The equipment panel, the store's list and the squad's functions are real on both sides.
//
// A round: a kind (3, 4), a mission with its record, a squad, presets, item types, stocks; the menu started, its screens
// built (the soldiers to equip equipped), then every function in any order; after each the menu's fields, the panel, the
// squad, the stocks, the record's required items and the messages posted.
//
// Not given (the original goes on with null): squad soldiers without a profile (but for the stats), nobody alive, more than
// ten soldiers, no record where it is not looked for, frames missing with a record, unknown types, a soldier without strength, a negative pick on the
// selection screen, a soldier picked that is not there. The copy protection is answered as a good copy's. Not run: the
// destructor.
// build_equipment_screen_diff.bat; HD2_PROFILE_ROUNDS (1,500; HD2_PROFILE_QUICK: 300), HD2_PROFILE_SEED.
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
#include "game/equipment_screen.h"
#include "game/items.h"
#include "game/pending.h"
#include "game/profile.h"

#include "original_exe.h"

#define INTERFACE_FRAMES 300
#define MENU_FIRST_NAMED 150
#define EQUIP_TYPES 0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 0x16, 0x26, 0x104, 0x105, 0x79, 231
#include "../interface/interface_kit.inc"
#include "../profile/profile_kit.inc"
#include "text_box_fake.inc"
#include "menu_kit.inc"
#include "menu_fake.inc"
#include "equip_kit.inc"
#include "loadout_fake.inc"

namespace H {

constexpr uint32_t THE_PANEL = 0x1D0, THE_STORE = 0x274;
using RequiredItems = std::vector<std::pair<int, int>>;

// ---- a round's world, drawn once ----
struct S_World {
    int mode, single, mission, campaign, profiles;
    bool record, start;
    S_MissionItems::S_Slot slots[S_MissionItems::SLOTS];
    RequiredItems required;
    std::vector<S_LoadoutPreset> presets;
    std::vector<S_CampaignItem> items;
    int counts[2][TYPES];
    float stats[MEN][9];
    bool dead[MEN];
    const char *full[MEN], *custom[MEN];
    std::vector<int> flags;                             // (a soldier's: 1 to equip, 2 deployed, 4 unarmed)
} g_w;
int RollType(double none) { return P(none) ? -1 : TypeId(I(0, TYPES - 1)); }
void RollWorld(bool whole)
{
    S_World &w = g_w;
    w = S_World();
    w.mode = I(3, 4);
    w.single = P(0.3);
    w.mission = P(0.5) ? Pick({2, 15, 11, 12}) : I(1, 25);
    w.campaign = P(0.7) ? 0 : 1;
    w.profiles = P(0.3) ? 0 : I(1, 30);
    w.record = whole && P(0.95);
    w.start = P(0.9);
    for (int k = I(0, 14); k-- > 0;) {
        w.presets.push_back(RollPreset(false));
        w.presets.back().flags = Pick({5u, 5u, 5u, 4u, 1u, 7u});
    }
    for (S_MissionItems::S_Slot &s : w.slots) {
        s.a = P(0.15) ? -1 : I(0, int(w.presets.size()));
        s.b = RollType(0.6);
        s.c = RollType(0.6);
    }
    for (int k = P(0.2) ? 0 : I(1, 5); k-- > 0;)
        w.required.push_back(std::make_pair(RollType(0), P(0.1) ? 0 : I(1, 6)));
    for (int k = I(0, 25); k-- > 0;) {
        S_CampaignItem item = {};
        item.itemId = P(0.9) ? RollType(0) : Pick({-1, 100, 500, 499});
        item.count = I(1, 20);
        item.ammunition = P(0.3);
        w.items.push_back(item);
    }
    for (S_Type &t : g_e.types)                         // (rifles, scoped ones, for the best shots)
        if (g_e.squad.size() > 1 && P(0.35)) {
            t.behaviour = 4;
            t.scopeKind = 4;
            t.weight *= 0.3f;
        }
    const bool rich = P(0.6);
    for (auto &stock : w.counts)
        for (int &count : stock)
            count = P(rich ? 0.15 : 0.7) ? 0 : I(1, 30);
    for (int k = 0; k < MEN; ++k) {
        for (float &s : w.stats[k])
            s = P(0.3) ? float(I(60, 62)) : P(0.5) ? float(I(0, 100)) : F(0, 110);
        w.stats[k][STAT_STRENGTH] = g_e.men[k].strength = std::max(g_e.men[k].strength, 1.0f);
        w.dead[k] = P(0.2);
        w.full[k] = Pick({"John (Jack) Smith", "Max Muster", ""});
        w.custom[k] = Pick({"", "", "Renamed"});
    }
    // (The types of every behaviour, at more places.)
    for (S_Type &t : g_e.types) {
        t.behaviour = P(0.4) ? Pick({4, 4, 15, 16, 17, 9, 13, 2}) : I(0, 23);
        t.team = P(0.4) ? 1 : I(0, 3);
        for (int k = 0; k < 2; ++k)
            t.fits |= 1u << I(0, 6);
    }
    // (Every soldier has a profile, the first is alive.)
    const int alive = g_e.squad.empty() ? I(0, MEN - 1) : std::max(g_e.squad[0].profile, 0);
    w.dead[alive] = false;
    for (S_Soldier &s : g_e.squad) {
        s.profile = std::max(s.profile, 0);
        w.flags.push_back(I(0, 7));
    }
}

// ---- each side's blocks ----
alignas(16) uint8_t g_theScene[0x400], g_cursorBlock[0x100], g_campaignBlock[2][sizeof(C_Campaign) + 0x100], g_screenArg[2][0x100];
int g_playMode[2][8];
S_MissionItems *g_record;
struct S_ORecord {
    int kind;
    S_MissionItems::S_Slot slots[S_MissionItems::SLOTS];
    S_OVec<std::pair<int, int>> required;
} g_oRecord;
static_assert(sizeof(S_ORecord) == 0x8C, "the original's record");
void Dress(int k, int flags)
{
    void *const s = SquadAt(k);
    (g_side ? Ref<uint8_t>(&static_cast<S_SquadSoldier *>(s)->autoEquip, 0) : static_cast<S_OSoldier *>(s)->autoEquip) = flags & 1;
    (g_side ? Ref<uint8_t>(&static_cast<S_SquadSoldier *>(s)->deployed, 0) : static_cast<S_OSoldier *>(s)->deployed) = flags >> 1 & 1;
    if (flags & 4)
        for (int place : {3, 4})
            *SquadItems(s, place) = S_SoldierItem();
}
void StartWorld()
{
    const S_World &w = g_w;
    const int s = g_side;
    Ref<int>(g_campaignBlock[s], s ? offsetof(C_Campaign, m_current) : 0xE8) = w.campaign;
    Ref<int>(g_playMode[s], s ? offsetof(S_PlayMode, singleMission) : 4) = w.single;
    SetList(g_screenArg[s] + (s ? offsetof(C_CampaignScreen, m_items) : 0x18), w.items);
    SetList(g_stocks[0], std::vector<void *>(size_t(w.profiles), g_men[s][0]));
    if (s) {
        g_record = new S_MissionItems();
        std::copy(w.slots, w.slots + S_MissionItems::SLOTS, g_record->slots);
        g_record->required = w.required;
    } else {
        std::copy(w.slots, w.slots + S_MissionItems::SLOTS, g_oRecord.slots);
        g_oRecord.required = OVec(w.required);
    }
    g_presets[s][0].clear();
    for (const S_LoadoutPreset &p : w.presets)
        g_presets[s][0].push_back(new S_LoadoutPreset(p));
    SetList(static_cast<uint8_t *>(g_menu) + (s ? offsetof(C_EquipmentMenu, m_presets) + offsetof(C_LoadoutPresets, m_presets) : 0x558), g_presets[s][0]);
    for (int k = 0; k < MEN; ++k) {
        uint8_t *const m = g_men[s][k];
        std::memcpy(&Ref<float>(m, s ? offsetof(S_SoldierProfile, stats) : 0x48), w.stats[k], sizeof w.stats[k]);
        Ref<bool>(m, s ? offsetof(S_SoldierProfile, dead) : 0x70) = w.dead[k];
        Ref<C_str>(m, s ? offsetof(S_SoldierProfile, fullName) : 0x0C) = w.full[k];
        Ref<C_str>(m, s ? offsetof(S_SoldierProfile, customName) : 0x14) = w.custom[k];
        Ref<void *>(m, s ? offsetof(S_SoldierProfile, faceImage) : 0x20) = &g_images[k];
    }
    for (size_t k = 0; k < w.flags.size(); ++k)
        Dress(int(k), w.flags[k]);
    g_gameRole = *OriginalAt<uint32_t *>(0x00982100) = 7;
    g_equipmentStatsShown = *OriginalAt<bool *>(0x008ae61a) = false;
    g_requiredCarrier = *OriginalAt<int *>(0x00840d5c) = -1;
}

// ---- what the screen calls ----
int TC O_Number(void *, int campaign) { return campaign == g_w.campaign ? g_w.mission : -1; }   // (the copy protection's too)
void *Record(int mission)
{
    Log("GetMissionRecord %d", mission);
    return !g_w.record ? nullptr : g_side ? static_cast<void *>(g_record) : &g_oRecord;
}
void *TC O_Record(void *, int mission) { return Record(mission); }
void RosterLoad(const char *file) { Log("roster Load %s", file); }
void TC O_RosterLoad(void *, const char *rep) { RosterLoad(rep ? rep + 8 : ""); }
S_vector g_cursorAt;
S_vector *TC O_Position(void *, S_vector *out)
{
    *out = g_cursorAt;
    return out;
}
void __stdcall V_UpdateBound(void *f)
{
    Log("%s UpdateWBoundProc", Name(f).c_str());
    Ref<uint32_t>(f, 0x1D0) |= 0x40000;
}
bool TC OD_Build(void *s, const void *desc)
{
    Log("c%d description Build %d", FakeIndex(s), desc != nullptr);
    return true;
}

// ---- the messages answered ----
int g_index;
uint32_t g_line;
void Answered(S_ControlMessage *m, int)
{
    const uint32_t code = m->id & CONTROL_MSG_MASK;
    if (code == CONTROL_MSG_GET_INDEX)
        m->value = uint32_t(g_index);
    if (code == CONTROL_MSG_GET_TEXT)
        m->value = g_line;
}

// ---- what is compared ----
C_EquipmentMenu *G() { return static_cast<C_EquipmentMenu *>(g_menu); }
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
    if (p == g_theScene)
        return "menuscene";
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
    Log("drag %d visual %s item %d %d weapons %x popup %d", GF(0x1C0, m_dragType), Name(GF(0x1B4, m_dragVisual)).c_str(), GF(0x1B8, m_dragItem).typeId,
        GF(0x1B8, m_dragItem).present, GF(0x1B0, m_weaponsInfo), GF(0xFC, m_popup) != nullptr);
    Log("selectors %s %s soldier %d selected %d stats %d carrier %d", Name(GF(0x578, m_selector)).c_str(), Name(GF(0x57C, m_soldierSelector)).c_str(),
        GF(0x580, m_soldier), GF(0x584, m_selected), g_side ? g_equipmentStatsShown : *OriginalAt<bool *>(0x008ae61a),
        g_side ? g_requiredCarrier : *OriginalAt<int *>(0x00840d5c));
    Log("store menu %d", GF(THE_STORE + 0x20, m_storeList.m_menu) != nullptr);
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
        Log("squad deployed %d", g_side ? int(g_pSquad->states[size_t(k)]->deployed) : int(g_oSquad.states.first[k]->deployed));
    SnapStock("shown", Stock());
    SnapStock("first", g_stocks[3]);
    SnapStock("second", g_stocks[1]);
    line = "required";
    for (size_t k = 0; k < g_w.required.size(); ++k) {
        const std::pair<int, int> &r = g_side ? g_record->required[k] : g_oRecord.required.first[k];
        line += " " + std::to_string(r.first) + "x" + std::to_string(r.second);
    }
    g_log.push_back(line);
}

struct S_Step {
    int op, a, b, type, line, dress;
    uint32_t control, target, message, notify, answers;
    S_vector move, cursor;
};
uint32_t RollItemControl()
{
    if (P(0.4))
        return 0x4400000u | uint32_t(I(0, 3)) << 12 | uint32_t(I(0, 5)) << 4;
    if (P(0.1))
        return 0x4000000;
    return 0x4100000u | uint32_t(I(1, 11)) << 12 | uint32_t(P(0.4) ? 0 : I(0, 5)) << 4;
}
void Test(std::vector<std::string> *logs)
{
    const bool whole = P(0.85);
    RollMenu(whole ? 0 : 20, whole ? 0 : Pick({5, 15, 40}), P(0.2) ? 40 : 0);
    for (int k = 0; k < FRAMES; ++k)
        Ref<void *>(FrameAt(k), 0x1E0) = g_mesh;
    g_arenaStart = g_arena;
    do
        RollEquipment(P(0.15) ? 10 : 4);
    while (!whole && g_e.squad.empty());
    RollWorld(whole);
    std::vector<S_Step> steps;
    for (int k = I(3, 16); k-- > 0;) {
        S_Step s;
        s.op = I(0, 28);
        s.a = I(0, 9);
        s.b = I(0, 60);
        s.type = P(0.95) ? RollType(0) : Pick({-1, 100, 499, 500});
        s.line = P(0.15) ? 0 : I(1, 10);
        s.dress = P(0.5) ? I(0, 7) : -1;
        s.control = RollItemControl();
        s.target = P(0.15) ? ~0u : P(0.1) ? 0 : RollItemControl();
        const uint32_t ids[] = {MENU_MSG_ESCAPE, 0x200000B, 0x200000B, 0x200006A, 0x200006A, 0x20000C1, 0x20000C1, 0x20000C1, 0x20000C6, 0x2000071};
        s.message = Pick(ids) | (P(0.3) ? 0x4001000u : 0u);
        s.notify = P(0.75) ? uint32_t(CONTROL_NOTIFY_ENTER) : P(0.7) ? uint32_t(CONTROL_NOTIFY_LEAVE) : 0x4001000u;
        s.answers = U32();
        s.move = S_vector(F(-1, 1), F(-1, 1), F(-1, 1));
        s.cursor = S_vector(P(0.1) ? 0.5f : F(0, 1), F(0, 1), 0);
        steps.push_back(s);
    }
    for (int side = 0; side < 2; ++side) {
        g_loads = g_setups = 0;
        g_side = side;
        C_EquipmentMenu *p = StartMenu<C_EquipmentMenu>(side, 0x590, g_w.mode);
        void *const o = g_menu;
        g_counts.clear();
        g_stockOrder.clear();
        if (!side) {                                    // (its constructor is inline in the game app's StartStep)
            Ref<int16_t>(o, 0x1BA) = -1;
            Ref<int16_t>(o, 0x1B8) = -1;
            Ref<int>(o, 0x1C0) = -1;
            Ref<int>(o, THE_PANEL) = 0x008157cc;
            Ref<int>(o, THE_PANEL + 0x64) = -1;
            OThis<void *>(0x006c1d00, static_cast<uint8_t *>(o) + THE_STORE);
            g_loads = g_setups = 1;
        }
        Log("made: presets loaded %d, missions' items set up %d", g_loads, g_setups);
        StartEquipment();
        StartWorld();
        Ref<void *>(g_menu, side ? offsetof(C_MenuState, m_scene) : 0x30) = g_theScene;
        Ref<void *>(g_menu, side ? offsetof(C_MenuState, m_cursor) : 0xF4) = g_cursorBlock;
        Snap();
        void *const arg = g_w.start ? g_screenArg[side] : nullptr;
        Log("OnStart %d", side ? p->OnStart(arg) : OThis<bool>(0x006739d0, o, arg));
        Snap();
        for (int k = 0; k < TYPES; ++k) {
            ST_Set(g_stocks[3], TypeId(k), ST_Get(g_stocks[3], TypeId(k)) + g_w.counts[0][k]);
            ST_Set(g_stocks[1], TypeId(k), g_w.counts[1][k]);
        }
        Log("BuildScreens %d", side ? p->BuildScreens() : OThis<bool>(0x00675c80, o));
        Snap();
        bool allowed = true;
        for (uint32_t k = 0; k < 8; ++k)
            allowed = allowed && Ref<void *>(Panel(), 0x24 + k * 4);
        for (const S_Step &s : steps) {
            Log("step %d", s.op);
            g_index = s.type;
            g_target = s.target;
            g_line = uint32_t(s.line);
            g_move = s.move;
            g_cursorAt = s.cursor;
            g_noVisual = s.answers % 8 == 0;
            Ref<uint32_t>(FrameAt(PICK_FRAME), 0xEC) = s.target;
            const int man = s.b % SquadSize();
            if (s.dress >= 0)
                for (int k = 0; k < SquadSize(); ++k)
                    Dress(k, int(s.answers >> (k * 3)) & 7 & (s.dress | 3));
            const bool ready = allowed && Man() && Stock();
            void *const c = NewControl(s.control);
            Ref<int>(c, side ? offsetof(C_Control, m_index) : 0x5C) = s.type;
            Ref<void *>(c, side ? offsetof(C_Control, m_frame) : 0x50) = FrameAt(4);
            const uint32_t slot = C_EquipmentPanel::SlotOfControl(s.control);
            const bool onPanel = (s.control & 0x3F00000) == 0x100000;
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
            switch (s.op) {
            case 0:
            case 1:
            case 2:                                     // a double click
                if (!ready || (!known && (type >= 0 || Soldier())))
                    break;
                Ref<int>(c, side ? offsetof(C_Control, m_index) : 0x5C) = type;
                Log("OnItemNotify13 %d", menuCall(&C_EquipmentMenu::OnItemNotify13, 0x006731d0, c));
                break;
            case 3:
            case 4:
            case 5:
            case 6:
            case 7:                                     // a drag: its start, its moves, its drop
#ifdef HD2_DEDICATED   // (the server has no cursor: its menus are never dragged; the original reads an unset place)
                break;
#endif
                if (!ready || (!known && type >= 0))
                    break;
                g_index = type;
                if (s.b % 10)
                    Log("OnItemNotify0A %d", menuCall(&C_EquipmentMenu::OnItemNotify0A, 0x00673450, c));
                Snap();
                for (int k = s.a % 3; k-- > 0;)
                    if (GF(0x1B4, m_dragVisual) || GF(0x1C0, m_dragType) == -1)
                        Log("OnItemNotify08 %d", menuCall(&C_EquipmentMenu::OnItemNotify08, 0x006735f0, c));
                if (s.a == 9)
                    (side ? p->m_dragType : Ref<int>(o, 0x1C0)) = -1;
                Log("OnItemNotify09 %d", menuCall(&C_EquipmentMenu::OnItemNotify09, 0x00673690, c));
                break;
            case 8:
            case 9:
            case 10:
            case 11:                                    // a soldier type picked
                if (ready && g_w.record)
                    Log("OnItemNotify60 %d", menuCall(&C_EquipmentMenu::OnItemNotify60, 0x00678fe0, s.a || s.b > 10 ? c : nullptr));
                break;
            case 12:
            case 13:
            case 14: {                                  // the automatic equipping: the button's, the menu's own
                if (!ready)
                    break;
                const uint32_t notify = s.a == 1, value = s.a == 2;
                void *const control = s.a > 3 ? c : nullptr, *const argument = s.a == 3 ? c : nullptr;
                Log("AutoEquip %d", side ? C_EquipmentMenu::CallAutoEquip(p, argument, static_cast<C_Control *>(control), notify, value)
                                         : OThis<bool>(0x00678000, o, argument, control, notify, value));
                break;
            }
            case 15:
            case 16:
                Log("OnItemHover %d", menuCall(&C_EquipmentMenu::OnItemHover, 0x00673080, s.b ? c : nullptr, s.notify));
                break;
            case 17: {                                  // the stats, a soldier without a profile too
                const int shown = GF(0x580, m_soldier);
                int &profile = side ? g_pSquad->states[size_t(shown)]->profileIndex : g_oSquad.states.first[shown]->profileIndex;
                const int before = profile;
                if (s.a < 3)
                    profile = s.a ? 64 + s.a : -1;
                Log("OnStatsToggle %d", side ? C_EquipmentMenu::CallStatsToggle(p, nullptr, nullptr, 0, 0) : OThis<bool>(0x006755f0, o, nullptr, nullptr, 0, 0));
                profile = before;
                break;
            }
            case 18:
            case 19:
                g_index = man;
                if (GF(0x57C, m_soldierSelector))
                    Log("OnSoldierPicked %d", side ? C_EquipmentMenu::OnSoldierPicked(p, nullptr, static_cast<C_Control *>(c), 0, 0)
                                                   : OThis<bool>(0x00677490, o, nullptr, c, 0, 0));
                break;
            case 20:
                g_index = s.b % 12;
                if (GF(0x578, m_selector))
                    Log("OnSelectionPicked %d", side ? C_EquipmentMenu::CallSelectionPicked(p, nullptr, static_cast<C_Control *>(c), 0, 0)
                                                     : OThis<bool>(0x006773a0, o, nullptr, c, 0, 0));
                break;
            case 21:
            case 22:
            case 23:
            case 24:
            case 25: {
                S_ControlMessage m;
                m.id = s.message;
                if ((m.id & CONTROL_MSG_MASK) == 0x20000C1 && !g_w.record)
                    break;
                if (s.a < 7)                            // (light enough; the required carried)
                    for (int k = 0; k < SquadSize(); ++k)
                        Ref<float>(side ? &static_cast<S_SquadSoldier *>(SquadAt(k))->load : &static_cast<S_OSoldier *>(SquadAt(k))->load, offsetof(S_SoldierLoad, weight)) =
                            float(s.b) * 0.02f;
                RequiredItems kept = side ? g_record->required : RequiredItems(g_oRecord.required.first, g_oRecord.required.last);
                if (s.a < 5)
                    for (size_t k = 0; k < kept.size(); ++k) {
                        std::pair<int, int> &r = side ? g_record->required[k] : g_oRecord.required.first[k];
                        const int belt = ListSize(SquadAt(man), 0);
                        if (belt)
                            r = std::make_pair(int(Listed(SquadAt(man), 0, int(k) % belt).typeId), 1);
                    }
                if (s.a < 5 && s.b % 4 == 0 && !kept.empty())   // (more diving gear than soldiers)
                    (side ? g_record->required[0] : g_oRecord.required.first[0]) = std::make_pair(231, 6);
                std::vector<void *> screens;
                for (int k = s.a % 3; k-- > 0;)
                    screens.push_back(NewScreenWith(uint32_t(s.b % 4) << 26 | (s.b > 30 ? 0x80000000u : 0u), {}));
                ShowScreens(screens);
                side ? p->OnMessage(&m) : OThis<void>(0x006740d0, o, &m);
                if (!kept.empty())
                    Log("first required %d", side ? g_record->required[0].second : g_oRecord.required.first[0].second);
                std::copy(kept.begin(), kept.end(), side ? g_record->required.data() : g_oRecord.required.first);
                break;
            }
            case 26:
                if (ready && g_w.record)
                    side ? p->ReturnUnrequired(man, s.a & 1) : OThis<void>(0x00679790, o, man, s.a & 1);
                break;
            case 27:
                if (ready)
                    side ? p->TakeSquadItems() : OFast<void>(0x00673730, o);
                break;
            default:
                if (s.a < 5) {
                    side ? p->OnStop() : OThis<void>(0x00673b80, o);
                    Snap();
                    goto stopped;
                }
            }
            Snap();
        }
    stopped:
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
    SetUpLoadout();
    g_profiles = 64;
    g_storeBase = 0x4400000;
    g_partName = PartName;
    g_messageAnswered = Answered;
    g_cursorGiven = &g_cursorAt;
    g_neverMissing = [](const char *name) { return !std::strcmp(name, "bscroll") || !std::strcmp(name, "itemselector01"); };
    g_value2Codes.push_back(uint32_t(CONTROL_MSG_SET_HEADER_TEXT_ID));
    NameFn(&C_EquipmentMenu::OnSoldierPicked, 0x00677490, "OnSoldierPicked");
    NameFn(&C_EquipmentMenu::CallStatsToggle, 0x00677880, "StatsToggle");
    NameFn(&C_EquipmentMenu::CallSelectionPicked, 0x00677890, "SelectionPicked");
    NameFn(&C_EquipmentMenu::CallAutoEquip, 0x00678000, "AutoEquip");
    Ref<void *>(g_theScene, 0) = g_sceneVt;
    Ref<void *>(g_theScene, 0x1F8) = FrameAt(0);
    g_gameProfile.m_campaign = reinterpret_cast<C_Campaign *>(g_campaignBlock[1]);
    g_gameProfile.m_itemStock18 = reinterpret_cast<C_ItemStock *>(g_stocks[3]);
    g_gameProfile.m_playMode = reinterpret_cast<S_PlayMode *>(g_playMode[1]);
    uint8_t *profile = OriginalAt<uint8_t *>(0x008aea0c);
    Ref<void *>(profile, 0x04) = g_campaignBlock[0];
    Ref<void *>(profile, 0x18) = g_stocks[3];
    Ref<void *>(profile, 0x28) = g_playMode[0];
    RedirectSlot(0x008156b8, 0x6C, Fn(OF_Message));
    RedirectSlot(0x008156b8, 0x80, Fn(OF_Delete));
    RedirectSlot(0x008156b8, 0x8C, Fn(OD_Build));
    RedirectOriginal(0x006b91e0, Fn(O_Number));
    RedirectOriginal(0x0067e620, Fn(O_Record));
    RedirectOriginal(0x006a1bb0, Fn(O_RosterLoad));
    RedirectOriginal(0x0066a420, Fn(O_Position));
    RedirectOriginal(0x007e5356, Fn(V_UpdateBound));
}

}  // namespace H

// ---- the port's side ----
S_MissionItems *C_MissionItems::GetMissionRecord(int mission) const { return static_cast<S_MissionItems *>(H::Record(mission)); }
int S_MissionItems::GetRequiredCount(int type) const
{
    for (const std::pair<int, int> &r : required)
        if (r.first == type)
            return r.second;
    return 0;
}
bool C_HumanStore::Load(C_str file)
{
    H::RosterLoad(file.c_str());
    return true;
}
int C_Campaign::GetMissionNumber(int campaign) { return H::O_Number(this, campaign); }
void __stdcall I3D_visual::UpdateWBoundProc() { H::V_UpdateBound(this); }
C_TestDescription::~C_TestDescription() { H::FakeDelete(this); }
bool C_TestDescription::HandleMessage(S_ControlMessage *message) { return H::FakeMessage(this, "HandleMessage", message); }
bool C_TestDescription::Build(const S_ScreenDesc *desc)
{
    H::ScreenMade(this, m_scene, m_screenFrame);        // (the original's constructor calls the screen's)
    return H::OD_Build(this, desc);
}

int main()
{
    using namespace H;
    int exitCode = 0;
    if (!StartKit("equipment_screen_diff", exitCode))
        return exitCode;
    SetUp();
    const int rounds = Rounds();
    g_case = "EquipmentScreen";
    for (g_round = 0; g_round < rounds; ++g_round) {
        std::vector<std::string> logs[2];
        Test(logs);
        CompareLogs(logs[0], logs[1]);
        ShowLogs(logs[0], logs[1]);
    }
    std::printf("equipment_screen_diff: %d checks, %d failures\n", checks, failures);
    return failures != 0;
}
