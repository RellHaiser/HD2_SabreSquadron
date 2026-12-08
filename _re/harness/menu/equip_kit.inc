// What the equipment menus' tests share (game/equipment_panel.cpp, game_menu.cpp, equipment_screen.cpp), over menu_fake.inc:
// the item types, the mission's squad (profile_squad.cpp linked, the original's own functions on its side), a roster, the
// item stocks' Add and the menus' soldier as loggers. RollEquipment draws them, StartEquipment sets a side up, SnapSquad
// logs the squad.
#include "game/item_defs.h"
#include "game/items_module.h"
#include "game/menu_soldier.h"
#include "game/profile.h"

uint32_t g_gameRole = 7;                                // GAME_ROLE_LOCAL

namespace H {

#ifndef EQUIP_TYPES                                     // (a part with other types: before the include)
#define EQUIP_TYPES 0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 0x16, 0x26, 0x104, 0x105
#endif
constexpr int TYPE_IDS[] = {EQUIP_TYPES};
constexpr int TYPES = int(sizeof TYPE_IDS / sizeof TYPE_IDS[0]);
constexpr int MEN = 4;                                  // (the profiles there are, by turns)
int g_profiles = MEN;                                   // (how many there seem to be)
struct S_Type {
    int record, carry, behaviour, size, subtype;
    uint32_t fits;
    float weight, ammo, maxWeight, capacity;
    bool backpack;
    // (The in-game menu's and the equipment screen's.)
    int text, team, group, ammoId, headgear, kind, scopeKind, aimMode;
    float velocity, fov;
    bool scope;
};
struct S_Man {
    const char *face;
    float strength;
};
struct S_Soldier {
    int profile;
    S_SoldierItem items[5];                             // head, uniform, backpack, long gun, hands
    std::vector<S_SoldierItem> belt, contents;
    S_SoldierLoad load;
};
struct S_Equipment {
    S_Type types[TYPES];
    S_Man men[MEN];
    std::vector<S_Soldier> squad;
} g_e;
int TypeId(int index) { return TYPE_IDS[index]; }
int TypeIndex(int id)
{
    const int *at = std::find(TYPE_IDS, TYPE_IDS + TYPES, id);
    return at == TYPE_IDS + TYPES ? -1 : int(at - TYPE_IDS);
}
template <class M> int VirtualSlot(M m)                 // (a port virtual's byte offset in its vtable)
{
    int at;
    std::memcpy(&at, &m, sizeof at);
    return at - 1;
}

// ---- the types: the port's a class, the original's blocks ----
class C_TestDef : public C_ItemDef {
public:
    C_TestDef() : C_ItemDef(ITEM_AMMO, 0) {}
    int index = 0;
    int GetCarryMode() override { return g_e.types[index].carry; }
    int GetBehaviour() override { return g_e.types[index].behaviour; }
    float GetAmmoAmount() override { return g_e.types[index].ammo; }
    int GetAmmoItemId() override { return g_e.types[index].ammoId; }
    int GetHeadgearItemId() override { return g_e.types[index].headgear; }
};
C_TestDef *g_portDefs;
struct S_ODef {
    void **vt;
    uint32_t words[0x13];
    int index;
} g_oDefs[TYPES];
void *g_defVt[16];
int TC OD_Carry(S_ODef *d) { return g_e.types[d->index].carry; }
int TC OD_Behaviour(S_ODef *d) { return g_e.types[d->index].behaviour; }
float TC OD_Ammo(S_ODef *d) { return g_e.types[d->index].ammo; }
int TC OD_AmmoId(S_ODef *d) { return g_e.types[d->index].ammoId; }
int TC OD_Headgear(S_ODef *d) { return g_e.types[d->index].headgear; }
void *g_compVt[2][32];
float TC OC_Velocity(const void *c) { return Ref<float>(c, 0x100); }
int __fastcall DefGroup(const void *d);
int DefIndex(const void *d) { return g_side ? static_cast<const C_TestDef *>(d)->index : static_cast<const S_ODef *>(d)->index; }
int __fastcall DefGroup(const void *d) { return g_e.types[DefIndex(d)].group; }
uint32_t __fastcall DefFits(void *d) { return g_e.types[DefIndex(d)].fits; }
uint8_t g_images[TYPES];
void *__fastcall DefImage(void *d) { return DefIndex(d) % 5 == 4 ? nullptr : &g_images[DefIndex(d)]; }
I3D_frame *__fastcall DefModel(void *d)
{
    Log("type %d GetModel", DefIndex(d));
    return FrameAt(FRAMES - 1);
}

// ---- the squad ----
struct S_OSoldier {
    C_str name;
    int spawnZone;
    uint8_t spectating, vip, autoEquip, pad0b;
    int health;
    S_SoldierProgress progress;                         // +0x10
    int unknown34, unknown38, profileIndex, team;
    uint8_t deployed, unknown45[3];
    int speechSet;
    S_SoldierItem items[5];                             // +0x4C head, uniform, backpack, long gun, hands
    uint16_t pad6a;
    S_OVec<S_SoldierItem> belt, contents;               // +0x6C, +0x7C
    S_SoldierLoad load;                                 // +0x8C
};
static_assert(sizeof(S_OSoldier) == 0xAC, "the original's squad soldier");
struct S_OSquad {
    uint32_t vt;
    S_OVec<S_OSoldier *> states;
} g_oSquad;
S_MissionSquad *g_pSquad;
S_SoldierItem *SquadItems(const void *s, int k)
{
    auto *p = static_cast<S_SquadSoldier *>(const_cast<void *>(s));
    S_SoldierItem *const port[] = {&p->head, &p->uniform, &p->backpack, &p->longGun, &p->hands};
    return g_side ? port[k] : &Ref<S_OSoldier>(s, 0).items[k];
}
// The belt (0) or the backpack's contents (1).
int ListSize(const void *s, int list)
{
    const auto *p = static_cast<const S_SquadSoldier *>(s);
    return int(g_side ? (list ? p->backpackContents : p->belt).size() : Ref<S_OVec<S_SoldierItem>>(s, list ? 0x7C : 0x6C).Size());
}
const S_SoldierItem &Listed(const void *s, int list, int k)
{
    const auto *p = static_cast<const S_SquadSoldier *>(s);
    return g_side ? (list ? p->backpackContents : p->belt)[size_t(k)] : Ref<S_OVec<S_SoldierItem>>(s, list ? 0x7C : 0x6C).first[k];
}
int SquadSize() { return int(g_side ? g_pSquad->states.size() : g_oSquad.states.Size()); }
void *SquadAt(int k) { return g_side ? static_cast<void *>(g_pSquad->states[size_t(k)]) : g_oSquad.states.first[k]; }
int SquadIndex(const void *s)
{
    for (int k = 0; k < SquadSize(); ++k)
        if (s == SquadAt(k))
            return k;
    return -1;
}
std::string ItemText(const S_SoldierItem &i) { return " " + std::to_string(i.uid) + "/" + std::to_string(i.typeId) + "/" + std::to_string(i.present); }
void SnapSquad()
{
    for (int k = 0; k < SquadSize(); ++k) {
        const void *s = SquadAt(k);
        const auto *p = static_cast<const S_SquadSoldier *>(s);
        const S_OSoldier &o = Ref<S_OSoldier>(s, 0);
        std::string line = "squad " + std::to_string(k);
        for (int i = 0; i < 5; ++i)
            line += ItemText(*SquadItems(s, i));
        for (int list = 0; list < 2; ++list) {
            line += list ? " contents" : " belt";
            for (int i = 0; i < ListSize(s, list); ++i)
                line += ItemText(Listed(s, list, i));
        }
        g_log.push_back(line + " load " + Hex(Raw(g_side ? &p->load : &o.load, sizeof(S_SoldierLoad))) + " profile " +
                        std::to_string(g_side ? p->profileIndex : o.profileIndex) + " " + std::to_string(g_side ? int(p->autoEquip) : int(o.autoEquip)));
    }
}
uint8_t *g_men[2][MEN];
void *ManAt(int index) { return index >= 0 && index < g_profiles ? g_men[g_side][index % MEN] : nullptr; }
void *TC O_ManAt(void *, int index) { return ManAt(index); }
void ManStats(int *, int index, int level) { Log("GetStats %d %d", index, level); }
void TC O_ManStats(void *, int *stats, int index, int level) { ManStats(stats, index, level); }
void TC O_EnsureItems(void *) {}
uint32_t g_stocks[4][4];
std::string StockName(const void *p)
{
    for (int k = 0; k < 4; ++k)
        if (p == g_stocks[k])
            return "stock" + std::to_string(k);
    return "";
}

// ---- the soldier ----
// (As made: what the original's constructor sets.)
std::string SoldierText(const void *s)
{
    return Hex(Raw(s, 12)) + " " + Hex(Raw(&Ref<uint8_t>(s, 0x10), 12)) + " " + Hex(Raw(&Ref<uint8_t>(s, 0x20), 0x51)) + " " + Hex(Raw(&Ref<uint8_t>(s, 0x74), 0x10)) + " " +
           Hex(Raw(&Ref<uint8_t>(s, 0x8C), 0x210 - 0x8C));
}
void TC MS_Setup(void *s, float left, float top, float right, float bottom)
{
    g_log.push_back("soldier Setup " + FloatText(left) + " " + FloatText(top) + " " + FloatText(right) + " " + FloatText(bottom) + " " + SoldierText(s));
}
void TC MS_Release(void *) { Log("soldier Release"); }
void TC MS_Add(void *, uint32_t place, int type) { Log("soldier AddItem %x %d", unsigned(place), type); }
void TC MS_Remove(void *, uint32_t place, int type, int all) { Log("soldier RemoveItem %x %d %d", unsigned(place), type, all & 0xFF); }
void TC MS_Reset(void *) { Log("soldier ResetItems"); }
void TC MS_Face(void *, const char *texture) { Log("soldier SetFace '%s'", texture); }
void TC MS_Tick(void *, int time) { Log("soldier Tick %d", time); }
void TC MS_Render(void *) { Log("soldier Render"); }
void __cdecl O_AlignedFree(void *p)
{
    Log("freed");
    _aligned_free(p);
}
void *__cdecl O_AlignedZeroed(size_t size, size_t alignment) { return std::memset(_aligned_malloc(size, alignment), 0, size); }

// ---- a round ----
S_SoldierItem RollItem(int index)
{
    S_SoldierItem i;
    i.uid = int16_t(P(0.5) ? -1 : I(0, 300));
    i.typeId = int16_t(index < 0 ? -1 : TypeId(index));
    i.present = int16_t(index < 0 ? 0 : P(0.6) ? 1 : P(0.05) ? 0 : I(1, 6));
    return i;
}
void RollEquipment(int most = 3)
{
    S_Equipment &e = g_e;
    for (S_Type &t : e.types) {
        t.record = I(0, 2);
        t.carry = I(0, 6);
        t.behaviour = P(0.3) ? 6 : I(0, 12);
        t.size = P(0.2) ? 0 : I(1, 5);
        t.fits = 0;
        for (int k = I(1, 3); k-- > 0;)
            t.fits |= 1u << I(0, 6);
        t.weight = P(0.1) ? 0.0f : P(0.7) ? float(I(1, 60)) * 0.1f : F(0.01f, 9.0f);
        t.ammo = P(0.3) ? Pick({-1.0f, 0.0f, 0.9f}) : F(1, 60);
        t.backpack = P(0.3);
        t.subtype = P(0.7) ? 0 : I(1, 2);
        t.maxWeight = P(0.5) ? float(I(0, 20)) : F(0, 25);
        t.capacity = P(0.5) ? float(I(0, 40)) : F(0, 45);
        t.text = I(1, 30000);
        t.team = I(0, 3);
        t.group = I(0, 6);
        t.ammoId = P(0.3) ? -1 : TypeId(I(0, TYPES - 1));
        t.headgear = P(0.3) ? -1 : TypeId(I(0, TYPES - 1));
        t.kind = Pick({-1, 2, 2, 3, 3, 5});
        t.scope = P(0.6);
        t.scopeKind = P(0.8) ? 4 : 3;
        t.aimMode = I(0, 5);
        t.velocity = P(0.3) ? float(I(0, 900)) : F(1, 900);
        t.fov = F(0.05f, 1.5f);
    }
    for (S_Man &m : e.men) {
        m.face = Pick({"", "e_f001.bmp", "face"});
        m.strength = P(0.5) ? float(I(0, 60)) : F(0, 70);
    }
    e.squad.clear();
    for (int k = P(0.1) ? 0 : I(1, most); k-- > 0;) {
        S_Soldier s;
        s.profile = P(0.1) ? -1 : I(0, MEN - 1);
        for (S_SoldierItem &i : s.items)
            i = RollItem(P(0.35) ? -1 : I(0, TYPES - 1));
        for (int n = P(0.3) ? 0 : I(0, 8); n-- > 0;)
            s.belt.push_back(RollItem(I(0, TYPES - 1)));
        for (int n = P(0.3) ? 0 : I(0, 8); n-- > 0;)
            s.contents.push_back(RollItem(I(0, TYPES - 1)));
        S_SoldierLoad &l = s.load;
        l.capacity = I(1, 80);
        l.weight = P(0.5) ? float(I(0, 300)) * 0.1f : F(0, 60);
        l.backpackMaxWeight = P(0.3) ? 0.0f : P(0.5) ? float(I(0, 30)) : F(0, 30);
        l.backpackMaxVolume = I(1, 40);
        l.backpackWeight = P(0.5) ? float(I(0, 100)) * 0.1f : F(0, 12);
        l.backpackVolume = I(0, 20);
        l.beltWeight = F(0, 9);
        l.beltVolume = I(0, 14);
        e.squad.push_back(s);
    }
}
template <class T> S_OVec<T> OVec(const std::vector<T> &v)
{
    if (v.empty())
        return S_OVec<T>{0, nullptr, nullptr, nullptr};
    T *block = static_cast<T *>(std::calloc(v.size(), sizeof(T)));
    std::copy(v.begin(), v.end(), block);
    return S_OVec<T>{0, block, block + v.size(), block + v.size()};
}
// (After StartMenu.)
void StartEquipment()
{
    for (int k = 0; k < TYPES; ++k) {
        const S_Type &t = g_e.types[k];
        auto *c = static_cast<uint8_t *>(std::calloc(1, 0x104));
        Ref<void *>(c, 0) = g_compVt[g_side];
        Ref<int>(c, g_side ? offsetof(C_BackpackComp, m_kind) : 8) = t.backpack || t.kind < 0 ? int(ICK_BACKPACK) : t.kind;
        Ref<int>(c, g_side ? offsetof(C_BackpackComp, m_subtype) : 0xC) = t.subtype;
        Ref<float>(c, g_side ? offsetof(C_BackpackComp, m_maxWeight) : 0x10) = t.maxWeight;
        Ref<float>(c, g_side ? offsetof(C_BackpackComp, m_capacity) : 0x14) = t.capacity;
        Ref<float>(c, 0x100) = t.velocity;
        uint8_t *const scope = t.scope ? static_cast<uint8_t *>(std::calloc(1, 0x40)) : nullptr;
        if (scope) {
            Ref<int>(scope, g_side ? offsetof(C_ScopeComp, m_kind) : 8) = t.scopeKind;
            Ref<int>(scope, g_side ? offsetof(C_ScopeComp, m_aimMode) : 0xC) = t.aimMode;
            Ref<float>(scope, g_side ? offsetof(C_ScopeComp, m_aimedFovFactor) : 0x10) = t.fov;
        }
        if (g_side) {
            C_TestDef &d = g_portDefs[k];
            d.m_recordType = E_ItemRecordType(t.record);
            d.m_id = TypeId(k);
            d.m_weight = t.weight;
            d.m_inventorySize = t.size;
            d.m_textId = t.text;
            d.m_team = t.team;
            std::free(static_cast<void *>(d.m_secondaryComponent));
            d.m_secondaryComponent = reinterpret_cast<C_ItemComponent *>(scope);
            std::free(static_cast<void *>(d.m_component));
            d.m_component = reinterpret_cast<C_ItemComponent *>(c);
        } else {
            S_ODef *d = &g_oDefs[k];
            Ref<int>(d, 4) = t.record;
            Ref<int>(d, 8) = TypeId(k);
            Ref<float>(d, 0x18) = t.weight;
            Ref<int>(d, 0x1C) = t.size;
            Ref<int>(d, 0x14) = t.text;
            Ref<int>(d, 0x44) = t.team;
            std::free(Ref<void *>(d, 0x4C));
            Ref<void *>(d, 0x4C) = scope;
            std::free(Ref<void *>(d, 0x48));
            Ref<void *>(d, 0x48) = c;
        }
    }
    for (int k = 0; k < MEN; ++k) {
        uint8_t *&m = g_men[g_side][k];
        if (!m)
            m = static_cast<uint8_t *>(std::calloc(1, sizeof(S_SoldierProfile) + 0x80));
        Ref<C_str>(m, g_side ? offsetof(S_SoldierProfile, faceTexture) : 0x1C) = g_e.men[k].face;
        Ref<float>(m, g_side ? offsetof(S_SoldierProfile, stats) + 4 : 0x4C) = g_e.men[k].strength;
    }
    std::vector<S_OSoldier *> made;
    if (g_side)
        g_pSquad = new S_MissionSquad();
    for (const S_Soldier &s : g_e.squad) {
        if (g_side) {
            auto *p = new S_SquadSoldier();
            p->profileIndex = s.profile;
            for (int i = 0; i < 5; ++i)
                *SquadItems(p, i) = s.items[i];
            p->belt = s.belt;
            p->backpackContents = s.contents;
            p->load = s.load;
            g_pSquad->states.push_back(p);
        } else {
            auto *o = static_cast<S_OSoldier *>(std::calloc(1, sizeof(S_OSoldier)));
            o->profileIndex = s.profile;
            std::copy(s.items, s.items + 5, o->items);
            o->belt = OVec(s.belt);
            o->contents = OVec(s.contents);
            o->load = s.load;
            made.push_back(o);
        }
    }
    if (g_side) {
        g_gameProfile.m_missionSquad = g_pSquad;
        g_gameProfile.m_humanStore = reinterpret_cast<C_HumanStore *>(g_stocks[0]);
        g_gameProfile.m_itemStock1C = reinterpret_cast<C_ItemStock *>(g_stocks[1]);
    } else {
        void *const profile = OriginalAt<void *>(0x008aea0c);
        g_oSquad = S_OSquad{0x008159fc, OVec(made)};
        Ref<void *>(profile, 0x10) = g_stocks[0];
        Ref<void *>(profile, 0x14) = &g_oSquad;
        Ref<void *>(profile, 0x1C) = g_stocks[1];
    }
}
void (*g_stockAdded)(void *stock, int type, int count); // (a part with real stocks)
void TC O_StockAdd(void *stock, int type, int count)
{
    Log("%s Add %d %d", StockName(stock).c_str(), type, count);
    if (g_stockAdded)
        g_stockAdded(stock, type, count);
}

void SetUpEquipment()
{
    g_defVt[0x0C / 4] = const_cast<void *>(Fn(OD_Carry));
    g_defVt[0x10 / 4] = const_cast<void *>(Fn(OD_Behaviour));
    g_defVt[0x14 / 4] = const_cast<void *>(Fn(OD_Ammo));
    g_defVt[0x18 / 4] = const_cast<void *>(Fn(OD_AmmoId));
    g_defVt[0x1C / 4] = const_cast<void *>(Fn(OD_Headgear));
    g_compVt[0][0x14 / 4] = const_cast<void *>(Fn(OC_Velocity));
    g_compVt[1][VirtualSlot(&C_WeaponComp::GetMuzzleVelocity) / 4] = const_cast<void *>(Fn(OC_Velocity));
    g_portDefs = new C_TestDef[TYPES];
    for (int k = 0; k < TYPES; ++k) {
        g_portDefs[k].index = k;
        g_oDefs[k] = S_ODef{g_defVt, {}, k};
        OriginalAt<void **>(0x0098b030)[TypeId(k)] = &g_oDefs[k];
    }
    // (The original's floats as text: its CRT's own start.)
    OriginalAt<void(__cdecl *)()>(0x007e599c)();
    const S_Redirect redirects[] = {
        {0x006a1f50, Fn(O_ManAt)},  {0x006a1f80, Fn(O_ManStats)}, {0x007dc940, Fn(O_EnsureItems)}, {0x006a5d70, Fn(O_StockAdd)},
        {0x007d02c0, Fn(MS_Setup)}, {0x007d0ee0, Fn(MS_Release)}, {0x007d1fc0, Fn(MS_Add)},        {0x007d3080, Fn(MS_Remove)},
        {0x007d3220, Fn(MS_Reset)}, {0x007d3360, Fn(MS_Face)},    {0x007d3510, Fn(MS_Tick)},       {0x007d35d0, Fn(MS_Render)},
        {0x007dfdb0, Fn(DefFits)},  {0x007dfab0, Fn(DefImage)},   {0x007dfbb0, Fn(DefModel)},      {0x007e559c, Fn(O_AlignedFree)},
        {0x007e53c2, Fn(O_AlignedZeroed)}, {0x007dfe70, Fn(DefGroup)},
    };
    for (const S_Redirect &r : redirects)
        RedirectOriginal(r.at, r.to);
}

}  // namespace H

// ---- the port's side ----
C_ItemDef::C_ItemDef(E_ItemRecordType recordType, int id) : m_recordType(recordType), m_id(id) {}
C_ItemDef::~C_ItemDef() {}
void C_ItemDef::Save(int *, void *) {}
void C_ItemDef::Load(int *, const void *) {}
uint32_t C_ItemDef::GetAllowedContainers() { return H::DefFits(this); }
IImage *C_ItemDef::GetImage() { return static_cast<IImage *>(H::DefImage(this)); }
int C_ItemDef::GetInventoryGroup() { return H::DefGroup(this); }
I3D_frame *C_ItemDef::GetModel() { return H::DefModel(this); }
C_ItemDef *GetItemDef(int type) { return H::TypeIndex(type) < 0 ? nullptr : &H::g_portDefs[H::TypeIndex(type)]; }
void C_ItemsModule::EnsureItemsLoaded() {}
void C_ItemStock::Add(int type, int count) { H::O_StockAdd(this, type, count); }
S_SoldierProfile *GetSoldierProfile(int index) { return static_cast<S_SoldierProfile *>(H::ManAt(index)); }
S_SoldierProfile *C_HumanStore::Get(int index) const { return static_cast<S_SoldierProfile *>(H::ManAt(index)); }
void C_HumanStore::GetStats(int *stats, int index, int level) const { H::ManStats(stats, index, level); }
void C_MenuSoldier::Setup(float left, float top, float right, float bottom) { H::MS_Setup(this, left, top, right, bottom); }
void C_MenuSoldier::Release() { H::MS_Release(this); }
void C_MenuSoldier::ReleaseDivingGear() { H::Log("freed"); }
void C_MenuSoldier::AddItem(uint32_t place, int type) { H::MS_Add(this, place, type); }
void C_MenuSoldier::RemoveItem(uint32_t place, int type, bool all) { H::MS_Remove(this, place, type, all); }
void C_MenuSoldier::ResetItems() { H::MS_Reset(this); }
void C_MenuSoldier::SetFace(const char *texture) { H::MS_Face(this, texture); }
void C_MenuSoldier::Tick(int time) { H::MS_Tick(this, time); }
void C_MenuSoldier::Render() { H::MS_Render(this); }
