// The mission squad (game/profile_squad.cpp) against the original executable's (0x006a22f0 .. 0x006a51b7, AddSoldier
// 0x00673cf0, the squad's destructor 0x006b61a0). profile_squad.cpp is compiled into this file; the chunks are real on both
// sides over data files in memory (profile_kit.inc). The item definitions, the roster (Get, GetStats), the item stock and
// the items module are the test's.
//
// Each round: item definitions (weights of tenths, sizes with 0, backpacks with fractional limits), a roster, a game role,
// a saved squad (every chunk, the old load, chunks too short, unknown ones, the file cut behind the last soldier), then
// steps over every function on the squad's soldiers, their items, counts and loads poked between. After each: the answer,
// the calls, every soldier's fields, the files written byte by byte.
//
// Not given (the original crashes or reads what it never set): a soldier profile that does not exist (the port's answer
// checked on its own), an unknown item type worn in a slot that PutItem weighs (likewise), a number chunk under 4 bytes, a
// chunk past its parent's end.
// build_squad_diff.bat; HD2_PROFILE_ROUNDS (1,500; HD2_PROFILE_QUICK: 300), HD2_PROFILE_SEED, HD2_INTERFACE_SHOW (a
// round's logs), HD2_INTERFACE_ECHO, HD2_INTERFACE_FIRST_CHANCE.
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

#define INTERFACE_FRAMES 1
#define protected public
#define private public
#include "game/profile_squad.cpp"
#undef private
#undef protected
#include "ls3d/i3d.h"
#include "ls3d/igraph.h"

#include "original_exe.h"

#include "../interface/interface_kit.inc"
#include "profile_kit.inc"

uint32_t g_gameRole = 7;                                // GAME_ROLE_LOCAL

namespace H {

constexpr uint32_t O_GAME_PROFILE = 0x008aea0c, O_ITEM_DEFS = 0x0098b030, O_GAME_ROLE = 0x00982100;
constexpr int TYPES = 12;                               // item types 0 .. 11 (10, 11: none)
constexpr int PROFILES = 4;

// ---- the original's records ----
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
};
S_OSquad *g_orig;
S_MissionSquad *g_port;

// ---- what the squad calls ----
uint8_t *g_defs[2][TYPES], *g_profiles[2][PROFILES];
int g_stock;                                            // (its address: the profile's second stock)
int g_otherStock;
std::string StockName(const void *p) { return p == &g_stock ? "stock" : p == &g_otherStock ? "other stock" : "?"; }
void StockAdd(const void *stock, int type, int count) { Log("%s Add %d %d", StockName(stock).c_str(), type, count); }
void __attribute__((thiscall)) O_StockAdd(void *stock, int type, int count) { StockAdd(stock, type, count); }
void __attribute__((thiscall)) O_EnsureItemsLoaded(void *) { Log("EnsureItemsLoaded"); }
void RosterStats(int *stats, int index, int level)
{
    std::string s = "GetStats " + std::to_string(index) + " " + std::to_string(level);
    for (int k = 0; k < STAT_COUNT; ++k)
        s += " " + std::to_string(stats[k]);
    g_log.push_back(s);
    if (index != 2)                                     // (2: the caller's values stay)
        for (int k = 0; k < STAT_COUNT; ++k)
            stats[k] = 20 + 10 * index + k;
}
void *__attribute__((thiscall)) O_RosterGet(void *, int index)
{
    return index >= 0 && index < PROFILES ? g_profiles[0][index] : nullptr;
}
void __attribute__((thiscall)) O_RosterStats(void *, int *stats, int index, int level) { RosterStats(stats, index, level); }

}  // namespace H

C_ItemDef *GetItemDef(int type) { return type >= 0 && type < H::TYPES ? reinterpret_cast<C_ItemDef *>(H::g_defs[1][type]) : nullptr; }
void C_ItemsModule::EnsureItemsLoaded() { H::Log("EnsureItemsLoaded"); }
void C_ItemStock::Add(int type, int count) { H::StockAdd(this, type, count); }
S_SoldierProfile *GetSoldierProfile(int index)
{
    return index >= 0 && index < H::PROFILES ? reinterpret_cast<S_SoldierProfile *>(H::g_profiles[1][index]) : nullptr;
}
void C_HumanStore::GetStats(int *stats, int index, int level) const { H::RosterStats(stats, index, level); }

namespace H {

// ---- the world ----
struct S_World {
    float weight[TYPES], maxWeight[TYPES], capacity[TYPES], strength[PROFILES];
    int size[TYPES], kind[TYPES];                       // -1: no component
    const char *full[PROFILES], *custom[PROFILES];
    int role;
};
S_World RandomWorld()
{
    S_World w;
    for (int t = 0; t < TYPES; ++t) {
        w.weight[t] = P(0.1) ? 0.0f : P(0.7) ? float(I(1, 60)) * 0.1f : F(0.01f, 9.0f);
        w.size[t] = P(0.2) ? 0 : I(1, 5);
        w.kind[t] = t == 3 || t == 4 ? int(ICK_BACKPACK) : P(0.5) ? -1 : int(ICK_BACKPACK) + Pick({-1, 1, 0});
        w.maxWeight[t] = P(0.5) ? float(I(0, 20)) : F(0, 25);
        w.capacity[t] = P(0.5) ? float(I(0, 40)) : F(0, 45);
    }
    for (int k = 0; k < PROFILES; ++k) {
        w.strength[k] = P(0.5) ? float(I(0, 60)) : F(-3, 70);
        w.full[k] = Pick({"", "John Smith", "A B"});
        w.custom[k] = Pick({"", "", "Ace"});
    }
    w.role = P(0.6) ? 7 : Pick({0, 1, 2, 3, 4, 5, 6, 15});
    return w;
}
template <class T> void Set(uint8_t *block, uint32_t at, T value) { std::memcpy(block + at, &value, sizeof value); }
void BuildWorld(int side, const S_World &w)
{
    for (int t = 0; t < TYPES; ++t) {
        uint8_t *&def = g_defs[side][t];
        std::free(def ? Ref<void *>(def, side ? offsetof(C_ItemDef, m_component) : 0x48) : nullptr);
        std::free(def);
        def = nullptr;
        if (t < 10) {
            def = static_cast<uint8_t *>(std::calloc(1, sizeof(C_ItemDef) + 0x200));
            Set(def, side ? offsetof(C_ItemDef, m_weight) : 0x18, w.weight[t]);
            Set(def, side ? offsetof(C_ItemDef, m_inventorySize) : 0x1C, w.size[t]);
            if (w.kind[t] >= 0) {
                uint8_t *comp = static_cast<uint8_t *>(std::calloc(1, sizeof(C_BackpackComp) + 0x40));
                Set(comp, side ? offsetof(C_BackpackComp, m_kind) : 8, w.kind[t]);
                Set(comp, side ? offsetof(C_BackpackComp, m_maxWeight) : 0x10, w.maxWeight[t]);
                Set(comp, side ? offsetof(C_BackpackComp, m_capacity) : 0x14, w.capacity[t]);
                Set(def, side ? offsetof(C_ItemDef, m_component) : 0x48, comp);
            }
        }
        if (!side)
            OriginalAt<uint8_t **>(O_ITEM_DEFS)[t] = def;
    }
    for (int k = 0; k < PROFILES; ++k) {
        uint8_t *&p = g_profiles[side][k];
        if (!p)
            p = static_cast<uint8_t *>(std::calloc(1, sizeof(S_SoldierProfile) + 0x80));
        Ref<C_str>(p, side ? offsetof(S_SoldierProfile, fullName) : 0xC) = w.full[k];
        Ref<C_str>(p, side ? offsetof(S_SoldierProfile, customName) : 0x14) = w.custom[k];
        Ref<float>(p, side ? offsetof(S_SoldierProfile, stats) + 4 : 0x4C) = w.strength[k];
    }
    if (side) {
        g_gameRole = uint32_t(w.role);
        g_gameProfile.m_itemStock1C = reinterpret_cast<C_ItemStock *>(&g_stock);
        g_gameProfile.m_humanStore = reinterpret_cast<C_HumanStore *>(&g_stock);
    } else {
        *OriginalAt<uint32_t *>(O_GAME_ROLE) = uint32_t(w.role);
        Ref<void *>(OriginalAt<void *>(O_GAME_PROFILE), 0x1C) = &g_stock;
        // (An empty store: SetProfile reads its vector's ends.)
        static uint32_t store[4];
        Ref<void *>(OriginalAt<void *>(O_GAME_PROFILE), 0x10) = store;
    }
}

// ---- a soldier's fields on either side ----
struct S_View {
    S_OSoldier *o;
    S_SquadSoldier *p;
    S_SoldierItem &Item(int k) const
    {
        S_SoldierItem *const items[5] = {p ? &p->head : &o->items[0], p ? &p->uniform : &o->items[1], p ? &p->backpack : &o->items[2],
                                         p ? &p->longGun : &o->items[3], p ? &p->hands : &o->items[4]};
        return *items[k];
    }
    int Size(int list) const { return int(p ? (list ? p->backpackContents : p->belt).size() : (list ? o->contents : o->belt).Size()); }
    S_SoldierItem &Listed(int list, int k) const
    {
        return p ? (list ? p->backpackContents : p->belt)[size_t(k)] : (list ? o->contents : o->belt).first[k];
    }
    S_SoldierLoad &Load() const { return p ? p->load : o->load; }
    void *Self() const { return p ? static_cast<void *>(p) : o; }
};
int Count(int side) { return int(side ? g_port->states.size() : g_orig->states.Size()); }
S_View View(int side, int k)
{
    return side ? S_View{nullptr, g_port->states[size_t(k)]} : S_View{g_orig->states.first[k], nullptr};
}
std::string ItemText(const S_SoldierItem &i)
{
    return " " + std::to_string(i.uid) + "/" + std::to_string(i.typeId) + "/" + std::to_string(i.present);
}
std::string LoadText(const S_SoldierLoad &l)
{
    return " load " + std::to_string(l.capacity) + " " + FloatText(l.weight) + " max " + FloatText(l.backpackMaxWeight) + " " +
           std::to_string(l.backpackMaxVolume) + " pack " + FloatText(l.backpackWeight) + " " + std::to_string(l.backpackVolume) + " belt " +
           FloatText(l.beltWeight) + " " + std::to_string(l.beltVolume);
}
void Snap(int side)
{
    for (int k = 0; k < Count(side); ++k) {
        const S_View v = View(side, k);
        const S_OSoldier *o = v.o;
        const S_SquadSoldier *p = v.p;
        std::string s = "soldier " + std::to_string(k) + " " + Quote(p ? p->name : o->name);
        for (int x : {p ? p->spawnZone : o->spawnZone, p ? int(p->spectating) : int(o->spectating), p ? int(p->vip) : int(o->vip),
                      p ? int(p->autoEquip) : int(o->autoEquip), p ? p->health : o->health, p ? p->unknown34 : o->unknown34,
                      p ? p->unknown38 : o->unknown38, p ? p->profileIndex : o->profileIndex, p ? p->team : o->team,
                      p ? int(p->deployed) : int(o->deployed), p ? p->speechSet : o->speechSet})
            s += " " + std::to_string(x);
        s += " progress " + Hex(Raw(p ? &p->progress : &o->progress, sizeof(S_SoldierProgress))) + " items";
        for (int i = 0; i < 5; ++i)
            s += ItemText(v.Item(i));
        for (int list = 0; list < 2; ++list) {
            s += list ? " contents" : " belt";
            for (int i = 0; i < v.Size(list); ++i)
                s += ItemText(v.Listed(list, i));
        }
        g_log.push_back(s + LoadText(v.Load()));
    }
    SnapFiles();
}

// ---- the saved squad ----
S_SoldierItem RandomItem()
{
    S_SoldierItem i;
    i.uid = int16_t(P(0.5) ? -1 : I(0, 300));
    i.typeId = int16_t(P(0.15) ? Pick({-1, 10, 11, 499, -5}) : I(0, 9));
    i.present = int16_t(P(0.1) ? Pick({0, -1, 12}) : I(1, 5));
    return i;
}
S_SoldierItem WornItem()                                // (a type PutItem can weigh)
{
    S_SoldierItem i = RandomItem();
    if (i.typeId > 9)
        i.typeId = 1;
    return i;
}
S_SoldierLoad RandomLoad(bool oldLoad)
{
    S_SoldierLoad l;
    l.capacity = I(0, 80);
    if (oldLoad) {
        const float capacity = P(0.1) ? Pick({3e9f, -5e9f, 1e30f}) : F(-5, 80);
        std::memcpy(&l.capacity, &capacity, 4);
    }
    l.weight = P(0.5) ? float(I(0, 300)) * 0.1f : F(0, 40);
    l.backpackMaxWeight = P(0.5) ? float(I(0, 30)) : F(0, 30);
    l.backpackMaxVolume = I(0, 40);
    l.backpackWeight = P(0.5) ? float(I(0, 100)) * 0.1f : F(0, 12);
    l.backpackVolume = I(0, 20);
    l.beltWeight = F(0, 9);
    l.beltVolume = I(0, 14);
    return l;
}
std::string SoldierChunk(int id)
{
    switch (id) {
    case 0x0B: return Chunk(id, Pod(I(0, PROFILES - 1)));
    case 0x14: case 0x17: return Chunk(id, Pod(I(-1, 5)) + (P(0.1) ? "more" : ""));
    case 0x13: case 0x15: {
        const std::string s = Pod(RandomLoad(id == 0x13));
        return Chunk(id, P(0.1) ? s.substr(0, size_t(I(0, 31))) : s);
    }
    case 0x16: return Chunk(id, P(0.1) ? std::string() : std::string(1, char(P(0.5))));
    case 0x0C: case 0x0D: case 0x0E: case 0x0F: case 0x10: {
        const std::string s = Pod(WornItem());
        return Chunk(id, P(0.1) ? s.substr(0, size_t(I(0, 5))) : s);
    }
    default: {
        const std::string s = Pod(RandomItem());
        return Chunk(id, P(0.1) ? s.substr(0, size_t(I(0, 5))) : s);
    }
    }
}
std::string SoldierBytes()
{
    std::string s;
    if (P(0.5))
        for (int id : {0x0B, 0x14, 0x0C, 0x0D, 0x0E, 0x0F, 0x10, 0x11, 0x11, 0x12, 0x15, 0x16, 0x17})
            s += SoldierChunk(id);
    else
        for (int n = I(0, 10); n > 0; --n)
            s += SoldierChunk(I(0x0B, 0x17));
    if (P(0.08))
        s += Chunk(Pick({0x0A, 0x18, 0xFFFF}), SoldierChunk(0x16)) + (P(0.5) ? SoldierChunk(0x17) : "");
    return s;
}
std::string SquadFile()
{
    std::string s;
    for (int n = I(0, 4); n > 0; --n)
        s += Chunk(P(0.9) ? 10 : Pick({9, 11, 0}), SoldierBytes());
    // (The file ends in the next soldier's header.)
    const bool cut = P(0.15);
    return Chunk(0x3EB, s + (cut ? std::string(size_t(I(1, 5)), 'x') : std::string()));
}

// ---- the steps ----
enum {
    OP_ADD, OP_SAVE, OP_LOAD, OP_PROFILE, OP_COPY, OP_CLEAR, OP_RETURN, OP_RETURN_TO, OP_MERGE, OP_SPLIT, OP_UPDATE, OP_PUT, OP_COUNT_ITEMS,
    OP_REMOVE, OP_EMPTY, OP_FREE, OP_FILL, OP_SOLDIER_SAVE, OP_SOLDIER_LOAD, OP_ITEM, OP_POKE_ITEM, OP_POKE_LIST, OP_POKE_LOAD, OP_POKE_STATE,
    OP_COUNT
};
const int WEIGHTS[OP_COUNT] = {4, 4, 2, 5, 4, 2, 2, 3, 6, 6, 8, 36, 10, 30, 4, 4, 4, 4, 4, 4, 8, 10, 8, 4};
int g_opCounts[OP_COUNT];
struct S_Op {
    int kind, a, b, c;
    S_SoldierItem item;
    S_SoldierLoad load;
    uint32_t slot;
};
S_Op RandomOp()
{
    int all = 0;
    for (int w : WEIGHTS)
        all += w;
    int at = I(0, all - 1), kind = 0;
    while (at >= WEIGHTS[kind])
        at -= WEIGHTS[kind++];
    S_Op op{kind, I(0, 20), I(0, 20), I(0, 99), kind == OP_POKE_ITEM ? WornItem() : RandomItem(), RandomLoad(false),
            P(0.04) ? Pick({0u, 3u, 0x80u, 0xFFu}) : 1u << I(0, 6)};
    if (kind == OP_POKE_LOAD && P(0.6)) {
        // Room for much, or the weight at the limit's edge.
        op.load.capacity = I(60, 200);
        op.load.backpackMaxWeight = 100.0f;
        op.load.backpackMaxVolume = 100;
        op.load.beltVolume = I(0, 12);
        if (P(0.3))
            op.load.weight = float(op.load.capacity) - float(I(0, 30)) * 0.1f;
    }
    return op;
}
void Run(int side, const S_Op &op)
{
    const bool o = side == 0;
    g_opCounts[op.kind] += side;
    const int count = Count(side);
    switch (op.kind) {
    case OP_ADD:
        if (count < 6) {
            const void *added = o ? OThis<void *>(0x00673cf0, g_orig) : g_port->AddSoldier();
            Log("AddSoldier -> last %d", added == View(side, count).Self());
        }
        return;
    case OP_SAVE: {
        C_chunk chunk;
        if (op.b)
            chunk.Open("squad.sav", true);
        Log("SaveGame -> %d", o ? int(OThis<uint32_t>(0x006a22f0, g_orig, &chunk) & 0xFF) : int(g_port->SaveGame(chunk)));
        chunk.Close();
        return;
    }
    case OP_LOAD: {
        C_chunk chunk;
        uint16_t id;
        if (op.b) {
            chunk.Open("squad.bin", false);
            chunk.Descend(id);
        }
        const int ok = o ? int(OThis<uint32_t>(0x006a2420, g_orig, &chunk) & 0xFF) : int(g_port->LoadGame(chunk));
        Log("LoadGame -> %d depth %d at %d", ok, chunk.m_depth, chunk.GetPosition());
        chunk.Close();
        return;
    }
    default:
        break;
    }
    if (!count)
        return;
    const S_View v = View(side, op.a % count), other = View(side, op.b % count);
    S_OSoldier *os = v.o;
    S_SquadSoldier *ps = v.p;
    S_SoldierItem item = op.item;
    Log("soldier %d", op.a % count);
    switch (op.kind) {
    case OP_PROFILE:
        Log("SetProfile -> %d", o ? int(OThis<uint32_t>(0x006a2610, os, op.b % PROFILES, op.c % 5) & 0xFF) : int(ps->SetProfile(op.b % PROFILES, op.c % 5)));
        break;
    case OP_COPY:
        o ? OThis<void>(0x006a2740, os, other.o) : ps->CopyFrom(*other.p);
        break;
    case OP_CLEAR:
        o ? OThis<void>(0x006a2a90, os) : ClearSoldierItems(ps);
        break;
    case OP_RETURN:
        o ? OThis<void>(0x006a2bf0, os) : ps->ReturnItems();
        break;
    case OP_RETURN_TO: {
        void *stock = op.b < 5 ? nullptr : &g_otherStock;
        o ? OThis<void>(0x006a2c10, os, stock) : ps->ReturnItemsTo(static_cast<C_ItemStock *>(stock));
        break;
    }
    case OP_MERGE:
        o ? OThis<void>(0x006a2d60, os) : MergeSoldierItems(ps);
        break;
    case OP_SPLIT:
        o ? OThis<void>(0x006a2f60, os) : ps->SplitStacks();
        break;
    case OP_UPDATE:
        // (A profile index under 0: only the load cleared.)
        o ? OThis<void>(0x006a3120, os) : UpdateSoldierLoad(ps);
        break;
    case OP_PUT: {
        S_SoldierItem left;
        left.uid = 77;
        S_SoldierItem *displaced = op.c < 20 ? &item : &left;
        if (o)
            OThis<void>(0x006a3350, os, displaced, op.slot, &item);
        else
            ps->PutItem(displaced, uint8_t(op.slot), item);
        g_log.push_back("PutItem " + std::to_string(op.slot) + ItemText(op.item) + " ->" + ItemText(*displaced) + ItemText(item));
        break;
    }
    case OP_COUNT_ITEMS:
        Log("CountItems %u %d -> %d", op.slot, item.typeId, o ? OThis<int>(0x006a3cb0, os, op.slot, &item) : ps->CountItems(uint8_t(op.slot), item));
        break;
    case OP_REMOVE: {
        // (Often an item the slot holds.)
        static const int SLOT_ITEMS[] = {0, 1, 4, 2, 3};
        for (int bit = 0; bit < 7; ++bit)
            if (op.slot == 1u << bit && op.c < 75) {
                if (bit < 5)
                    item.typeId = v.Item(SLOT_ITEMS[bit]).typeId;
                else if (v.Size(bit - 5))
                    item.typeId = v.Listed(bit - 5, op.b % v.Size(bit - 5)).typeId;
            }
        const S_SoldierItem asked = item;
        const int n = o ? OThis<int>(0x006a3e90, os, op.slot, &item) : ps->RemoveItem(uint8_t(op.slot), item);
        g_log.push_back("RemoveItem " + std::to_string(op.slot) + ItemText(asked) + " -> " + std::to_string(n) + ItemText(item));
        break;
    }
    case OP_EMPTY:
        Log("IsEmpty -> %d", o ? int(OThis<uint32_t>(0x006a42e0, os) & 0xFF) : int(ps->IsEmpty()));
        break;
    case OP_FREE:
        Log("free %d %d %s", o ? OThis<int>(0x006a2bb0, os) : ps->GetFreeBeltVolume(), o ? OThis<int>(0x006a2bd0, os) : ps->GetFreeBackpackVolume(),
            FloatText(o ? OThis<float>(0x006a2be0, os) : ps->GetFreeWeight()).c_str());
        break;
    case OP_FILL: {
        S_SoldierLoad &l = v.Load();
        if (l.capacity == 0 || l.backpackMaxVolume == 0)
            break;                                      // (x / 0: a menu's test comes first)
        Log("fill %s %s %s", FloatText(o ? OThis<float>(0x006a25e0, &l) : l.GetBeltFill()).c_str(),
            FloatText(o ? OThis<float>(0x006a25f0, &l) : l.GetBackpackFill()).c_str(),
            FloatText(o ? OThis<float>(0x006a2600, &l) : l.GetWeightFill()).c_str());
        break;
    }
    case OP_SOLDIER_SAVE: {
        C_chunk chunk;
        if (op.b)
            chunk.Open("soldier.sav", true);
        Log("soldier SaveGame -> %d", o ? int(OThis<uint32_t>(0x006a49a0, os, &chunk) & 0xFF) : int(ps->SaveGame(chunk)));
        chunk.Close();
        break;
    }
    case OP_SOLDIER_LOAD: {
        C_chunk chunk;
        uint16_t id;
        if (op.b) {
            chunk.Open("soldier.bin", false);
            chunk.Descend(id);
        }
        const int ok = o ? int(OThis<uint32_t>(0x006a4c10, os, &chunk) & 0xFF) : int(ps->LoadGame(chunk));
        Log("soldier LoadGame -> %d depth %d at %d", ok, chunk.m_depth, chunk.GetPosition());
        chunk.Close();
        break;
    }
    case OP_ITEM: {
        C_chunk chunk;
        const bool open = op.b != 0;
        if (op.c & 1) {
            if (open)
                chunk.Open("item.sav", true);
            const int ok = o ? int(OThis<uint32_t>(0x006a4fd0, &item, op.b, &chunk) & 0xFF) : int(item.WriteChunk(op.b, chunk));
            Log("item WriteChunk -> %d", ok);
        } else {
            uint16_t id;
            if (open) {
                chunk.Open("item.bin", false);
                chunk.Descend(id);
            }
            const int ok = o ? int(OThis<uint32_t>(0x006a50d0, &item, &chunk) & 0xFF) : int(item.ReadChunk(chunk));
            Log("item ReadChunk -> %d depth %d%s", ok, chunk.m_depth, ItemText(item).c_str());
        }
        chunk.Close();
        break;
    }
    case OP_POKE_ITEM:
        v.Item(op.b % 5) = item;
        break;
    case OP_POKE_LIST: {
        const int list = op.b & 1;
        if (op.c < 8) {
            while (v.Size(list))
                o ? void(--(list ? os->contents : os->belt).last) : (list ? ps->backpackContents : ps->belt).pop_back();
        } else if (v.Size(list))
            v.Listed(list, op.c % v.Size(list)) = item;
        break;
    }
    case OP_POKE_LOAD:
        v.Load() = op.load;
        break;
    case OP_POKE_STATE: {
        (o ? os->vip : reinterpret_cast<uint8_t &>(ps->vip)) = op.b & 1;
        (o ? os->spectating : reinterpret_cast<uint8_t &>(ps->spectating)) = op.b >> 1 & 1;
        (o ? os->autoEquip : reinterpret_cast<uint8_t &>(ps->autoEquip)) = op.b >> 2 & 1;
        (o ? os->deployed : reinterpret_cast<uint8_t &>(ps->deployed)) = op.b >> 3 & 1;
        int *const ints[] = {o ? &os->spawnZone : &ps->spawnZone, o ? &os->health : &ps->health, o ? &os->team : &ps->team,
                             o ? &os->speechSet : &ps->speechSet, o ? &os->unknown34 : &ps->unknown34};
        for (int *p : ints)
            *p = op.c;
        (o ? os->progress : ps->progress).stealth = op.load.weight;
        (o ? os->profileIndex : ps->profileIndex) = op.c % 5 == 0 ? -1 : op.c % PROFILES;
        break;
    }
    default:
        break;
    }
}

void TestRound()
{
    std::map<std::string, std::string> files;
    files["squad.bin"] = SquadFile();
    files["soldier.bin"] = Chunk(10, SoldierBytes() + (P(0.15) ? "xyz" : ""));
    files["item.bin"] = SoldierChunk(0x0C);
    const S_World world = RandomWorld();
    std::vector<S_Op> ops;
    for (int n = I(4, 60); n > 0; --n) {
        ops.push_back(RandomOp());
        if (ops.size() == 1)
            ops[0].kind = P(0.5) ? OP_LOAD : OP_ADD;
        else if (ops.size() == 2)
            ops[1].kind = OP_ADD;
        else if (ops.size() == 3)
            ops[2].kind = OP_POKE_LOAD;
    }
    std::vector<std::string> logs[2];
    for (int side = 0; side < 2; ++side) {
        StartSide(side, files);
        BuildWorld(side, world);
        if (side)
            g_port = new S_MissionSquad();
        else {
            g_orig = static_cast<S_OSquad *>(std::calloc(1, sizeof(S_OSquad)));
            g_orig->vt = 0x008159fc;
        }
        for (const S_Op &op : ops) {
            Log("-- %d", op.kind);
            Run(side, op);
            Snap(side);
        }
        Log("-- destroy");
        if (side)
            delete g_port;
        else {
            OThis<void>(0x006b61a0, g_orig);
            std::free(g_orig);
        }
        logs[side].swap(g_log);
    }
    CompareLogs(logs[0], logs[1]);
    ShowLogs(logs[0], logs[1]);
}

// The port's answers where the original crashes: a profile that does not exist, an unknown type in a weighed slot.
void TestGuards()
{
    S_MissionSquad squad;
    S_SquadSoldier *s = squad.AddSoldier();
    s->name = "kept";
    for (int index : {-1, PROFILES, INT_MIN})
        CHECK(!s->SetProfile(index, 0) && s->profileIndex == -1 && s->name == "kept", "SetProfile %d", index);
    s->load.capacity = 1000;
    s->head.typeId = 11;
    s->head.present = 1;
    S_SoldierItem item, left;
    item.typeId = 1;
    item.present = 1;
    s->PutItem(&left, SQUAD_SLOT_HEAD, item);
    CHECK(left.typeId == 11 && s->head.typeId == 1 && s->load.weight == GetItemDef(1)->GetWeight(), "PutItem over an unknown type");
}

void SetUp()
{
    SetUpProfileKit();
    const S_Redirect redirects[] = {
        {0x006a5d70, reinterpret_cast<const void *>(O_StockAdd)},
        {0x007dc940, reinterpret_cast<const void *>(O_EnsureItemsLoaded)},
        {0x006a1f50, reinterpret_cast<const void *>(O_RosterGet)},
        {0x006a1f80, reinterpret_cast<const void *>(O_RosterStats)},
    };
    for (const S_Redirect &r : redirects)
        RedirectOriginal(r.at, r.to);
    g_log.clear();
}

}  // namespace H

int main()
{
    using namespace H;
    int exitCode = 0;
    if (!StartKit("squad_diff", exitCode))
        return exitCode;
    SetUp();
    const int rounds = Rounds();
    g_case = "Squad";
    for (g_round = 0; g_round < rounds; ++g_round)
        TestRound();
    g_case = "Guards";
    TestGuards();
    std::printf("squad_diff: steps");
    for (int n : g_opCounts)
        std::printf(" %d", n);
    std::printf("\nsquad_diff: %d checks, %d failures\n", checks, failures);
    return failures != 0;
}
