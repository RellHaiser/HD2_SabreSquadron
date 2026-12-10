// What the in-game menu's and the equipment screen's tests share besides equip_kit.inc: the presets, the item stocks (by
// their address), the store's list without its controls, the drag's driver, cursor and picked frame, the texts.
// g_storeBase: the store list's control.
#include "game/loadout_presets.h"
#include "game/store_list.h"

namespace H {

constexpr uint32_t PRESET_BYTES = sizeof(S_LoadoutPreset);
constexpr int PICK_FRAME = 5, DRAG_FRAME = 6, INFO_FRAME = 7;
uint32_t g_storeBase = 0xC300000;
std::vector<S_LoadoutPreset *> g_presets[2][2];         // [side][user]
int g_loads, g_setups;
void *g_meshVt[16], *g_mesh[4] = {g_meshVt};

S_LoadoutPreset RollPreset(bool user)
{
    S_LoadoutPreset p;
    std::strcpy(p.name, Pick({"Allied gunner", "Axis sniper", "Medic", "100%%", "", "Scout"}));
    p.textId = P(0.5) ? -1 : I(1, 2000);
    p.flags = (user ? uint32_t(LOADOUT_USER) : 0u) | Pick({uint32_t(LOADOUT_AXIS), uint32_t(LOADOUT_ALLIED), uint32_t(LOADOUT_DEATHMATCH), 0x72u, 2u, 0x32u});
    p.unknown1b4 = P(0.2) ? Pick({29, 30}) : I(0, 59);
    if (P(0.2))
        return p;
    for (int *place : {&p.head, &p.hands, &p.longGun, &p.uniform, &p.backpack})
        *place = P(0.3) ? -1 : TypeId(I(0, TYPES - 1));
    p.beltCount = P(0.1) ? 14 : I(0, 6);
    p.backpackCount = P(0.1) ? 32 : I(0, 6);
    for (int k = 0; k < p.beltCount; ++k)
        p.belt[k] = S_PresetItem{TypeId(I(0, TYPES - 1)), I(0, 12)};
    for (int k = 0; k < p.backpackCount; ++k)
        p.backpackItems[k] = S_PresetItem{TypeId(I(0, TYPES - 1)), I(0, 12)};
    if (P(0.15)) {                                      // (only one of them left)
        const int keep = I(0, 6);
        int *const places[] = {&p.head, &p.hands, &p.longGun, &p.uniform, &p.backpack};
        for (int k = 0; k < 5; ++k)
            if (k != keep)
                *places[k] = -1;
        p.beltCount = keep == 5 ? 1 : 0;
        p.backpackCount = keep == 6 ? 1 : 0;
        p.belt[0].typeId = p.backpackItems[0].typeId = TypeId(I(0, TYPES - 1));
    }
    return p;
}
template <class T> void SetList(void *at, const std::vector<T> &v)   // (a vector where the side has it)
{
    const S_OVec<T> made = OVec(v);
    if (!g_side)
        Ref<S_OVec<T>>(at, 0) = made;
    else {
        Ref<T *>(at, 0) = made.first;
        Ref<T *>(at, 4) = made.last;
        Ref<T *>(at, 8) = made.end;
    }
}

// ---- the stocks (by their address, in the order they are first used) ----
std::map<const void *, std::vector<int>> g_counts;
std::vector<const void *> g_stockOrder;
std::vector<int> &Counts(const void *stock)
{
    if (!g_counts.count(stock))
        g_stockOrder.push_back(stock);
    return g_counts[stock];
}
std::string StockText(const void *stock)
{
    const std::string name = StockName(stock);
    if (!stock || !name.empty())
        return stock ? name : "none";
    for (size_t k = g_stockOrder.size(); k-- > 0;)
        if (g_stockOrder[k] == stock)
            return "made" + std::to_string(k);
    return "?";
}
void TC ST_Reset(const void *stock)
{
    Log("%s Reset", StockText(stock).c_str());
    g_counts.erase(stock);
}
void TC ST_Set(const void *stock, int type, int count)
{
    std::vector<int> &c = Counts(stock);
    if (type < 0)
        return;
    c.resize(std::max(c.size(), size_t(type) + 1));
    c[size_t(type)] = count;
}
int TC ST_Get(const void *stock, int type)
{
    const std::vector<int> &c = Counts(stock);
    return type < 0 || size_t(type) >= c.size() ? 0 : c[size_t(type)];
}
void StockAdded(void *stock, int type, int count)
{
    if (type >= 0)
        ST_Set(stock, type, ST_Get(stock, type) + count);
}
int TC ST_Take(const void *stock, int type, int count)
{
    const int taken = std::min(count, std::max(ST_Get(stock, type), 0));
    if (type >= 0 && size_t(type) < Counts(stock).size())
        ST_Set(stock, type, ST_Get(stock, type) - taken);
    Log("%s Take %d %d -> %d", StockText(stock).c_str(), type, count, taken);
    return taken;
}
void *TC ST_Ctor(void *stock) { return stock; }
void TC ST_Dtor(void *) {}
void SnapStock(const char *what, const void *stock)
{
    std::string line = std::string(what) + " " + StockText(stock);
    if (stock && g_counts.count(stock))
        for (size_t k = 0; k < g_counts[stock].size(); ++k)
            if (g_counts[stock][k] != -1 && g_counts[stock][k] != 0)
                line += " " + std::to_string(k) + ":" + std::to_string(g_counts[stock][k]);
    g_log.push_back(line);
}

// ---- the presets ----
void *FindPreset(int user, int index, uint32_t flags)
{
    for (S_LoadoutPreset *p : g_presets[g_side][user])
        if ((p->flags & flags) == flags && index-- == 0)
            return p;
    return nullptr;
}
void *TC PR_Get(void *, int index, uint32_t flags) { return FindPreset(0, index, flags); }
void *TC PR_GetUser(void *, int index, uint32_t flags) { return FindPreset(1, index, flags); }
bool TC PR_Save(void *)
{
    Log("presets SaveUser");
    return true;
}
bool TC PR_Load(void *)
{
    ++g_loads;
    return true;
}
void *TC MI_Ctor(void *m) { return m; }
void TC MI_Setup(void *) { ++g_setups; }
void TC O_ClearPlaces(S_LoadoutPreset *p)
{
    p->head = p->uniform = p->backpack = p->longGun = p->hands = -1;
    p->beltCount = p->backpackCount = 0;
}
int TC O_CountItems(const S_LoadoutPreset *p, int type)
{
    int count = (p->head == type) + (p->uniform == type) + (p->backpack == type) + (p->longGun == type) + (p->hands == type);
    for (int k = 0; k < p->beltCount; ++k)
        if (p->belt[k].typeId == type) {
            count += p->belt[k].count;
            break;
        }
    for (int k = 0; k < p->backpackCount; ++k)
        if (p->backpackItems[k].typeId == type) {
            count += p->backpackItems[k].count;
            break;
        }
    return count;
}
// A store's list without its controls: its screen's and every type's entry.
void StoreDescription(void *store, const void *model)
{
    Log("store BuildDescription %s", Name(model).c_str());
    std::vector<uint32_t> entries(500);
    for (int id : TYPE_IDS)
        entries[size_t(id)] = g_storeBase + 0x1000 + uint32_t(id) * 16;
    auto *const s = static_cast<uint8_t *>(store);
    SetList(s + (g_side ? offsetof(C_StoreList, m_entries) : 4), entries);
    Ref<uint32_t>(s, g_side ? offsetof(C_StoreList, m_screenIndex) : 0x30) = g_storeBase >> 26;
    Ref<int>(s, g_side ? offsetof(C_StoreList, m_controlIndex) : 0x34) = int(g_storeBase >> 20 & 0x3F);
    Ref<uint32_t>(s, g_side ? offsetof(C_StoreList, m_shownPage) : 0x18) = g_storeBase + 0x3000;
}
void TC O_StoreDescription(void *store, void *, void *model) { StoreDescription(store, model); }

// ---- the texts, the cursor, the drag ----
C_str TextOf(int id)
{
    char text[24];
    std::snprintf(text, sizeof text, id == 0x804 ? "T%d '%%s'" : "T%d", id);   // (a format: the required item missing)
    return C_str(text);
}
C_str *TC O_GetText(void *, C_str *out, int id) { return new (out) C_str(TextOf(id)); }
S_vector g_move;
S_vector *TC O_Move(void *, S_vector *out)
{
    *out = g_move;
    return out;
}
uint32_t g_target;                                      // (under the cursor; -1: no frame)
void *TC O_Pick(void *)
{
    Log("PickFrame");
    return g_target == ~0u ? nullptr : FrameAt(PICK_FRAME);
}
bool g_noVisual;
I3D_frame *NewVisual(uint32_t) { return g_noVisual ? nullptr : FrameAt(DRAG_FRAME); }
uint32_t __stdcall F_VisualType(void *f)
{
    Log("%s GetVisualType", Name(f).c_str());
    return 7;
}
void __stdcall F_OwnMesh(void *f) { Log("%s DuplicateMesh", Name(f).c_str()); }
void __stdcall M_Materials(void *) { Log("mesh DuplicateMaterials"); }
void *__stdcall G_Window(void *) { return nullptr; }
int __stdcall O_Protection(void *) { return 0; }

const S_Redirect LOADOUT_REDIRECTS[] = {
    {0x0067d960, Fn(PR_Load)},       {0x0067dc30, Fn(PR_Save)},     {0x0067de40, Fn(PR_Get)},       {0x0067de90, Fn(PR_GetUser)},
    {0x0067a3d0, Fn(O_ClearPlaces)}, {0x0067d450, Fn(O_CountItems)}, {0x0067aa70, Fn(O_StoreDescription)}, {0x0067c570, Fn(O_StoreDescription)},
    {0x006a5f30, Fn(ST_Ctor)},       {0x006a5f50, Fn(ST_Dtor)},     {0x006a5fa0, Fn(ST_Reset)},     {0x006a5cf0, Fn(ST_Set)},
    {0x006a5f00, Fn(ST_Get)},        {0x006a5df0, Fn(ST_Take)},     {0x006e5380, Fn(O_GetText)},    {0x0066a450, Fn(O_Move)},
    {0x0066bb80, Fn(O_Pick)},        {0x0067e460, Fn(MI_Ctor)},     {0x0067e500, Fn(MI_Setup)},
};
void SetUpLoadout()
{
    g_stockAdded = StockAdded;
    g_createVisual = NewVisual;
    g_frameVt[0x04 / 4] = const_cast<void *>(Fn(F_VisualType));
    g_frameVt[0xA0 / 4] = const_cast<void *>(Fn(F_OwnMesh));
    g_meshVt[0x18 / 4] = const_cast<void *>(Fn(M_Materials));
    g_graphVt[0x48 / 4] = const_cast<void *>(Fn(G_Window));
#ifndef HD2_DEDICATED   // (the server has no copy protection: nothing calls the slot)
    *OriginalAt<const void **>(0x00a59000) = Fn(O_Protection);
#endif
    for (const S_Redirect &r : LOADOUT_REDIRECTS)
        RedirectOriginal(r.at, r.to);
    NameFn(&C_EquipmentPanel::OnScroll, 0x00671ac0, "OnScroll");
    NameFn(&C_EquipmentMenuBase::CallItemNotify13, 0x00672fb0, "Notify13");
    NameFn(&C_EquipmentMenuBase::CallItemNotify0A, 0x00672fc0, "Notify0A");
    NameFn(&C_EquipmentMenuBase::CallItemNotify08, 0x00672fd0, "Notify08");
    NameFn(&C_EquipmentMenuBase::CallItemNotify09, 0x00672fe0, "Notify09");
    NameFn(&C_EquipmentMenuBase::CallItemHover, 0x00672ff0, "Hover");
    NameFn(&C_EquipmentMenuBase::CallItemNotify60, 0x00677870, "Notify60");
}

}  // namespace H

// ---- the port's side ----
void C_ItemStock::Reset() { H::ST_Reset(this); }
void C_ItemStock::Set(int type, int count) { H::ST_Set(this, type, count); }
int C_ItemStock::Take(int type, int count) { return H::ST_Take(this, type, count); }
int C_ItemStock::Get(int type) const { return H::ST_Get(this, type); }
void C_LoadoutPresets::Clear() {}
bool C_LoadoutPresets::Load() { return H::PR_Load(this); }
bool C_LoadoutPresets::SaveUser() { return H::PR_Save(this); }
S_LoadoutPreset *C_LoadoutPresets::GetPreset(int index, uint32_t flags) const { return static_cast<S_LoadoutPreset *>(H::FindPreset(0, index, flags)); }
S_LoadoutPreset *C_LoadoutPresets::GetUserPreset(int index, uint32_t flags) const { return static_cast<S_LoadoutPreset *>(H::FindPreset(1, index, flags)); }
void S_LoadoutPreset::ClearPlaces() { H::O_ClearPlaces(this); }
int S_LoadoutPreset::CountItems(int type) const { return H::O_CountItems(this, type); }
C_MissionItems::C_MissionItems() {}
void C_MissionItems::Release() {}
void C_MissionItems::Setup() { H::MI_Setup(this); }
void C_StoreList::BuildDescription(S_ScreenDesc *, I3D_frame *model) { H::StoreDescription(this, model); }
void C_StoreList::BuildEquipmentDescription(S_ScreenDesc *, I3D_frame *model) { H::StoreDescription(this, model); }
C_str C_GameTexts::Get(int id) const { return H::TextOf(id); }
#ifndef HD2_DEDICATED   // (the server review's mode: the server has no cursor; cursor.h's inline constants)
void C_Cursor::GetMove(S_vector *move) const { *move = H::g_move; }
#endif
I3D_frame *C_MenuState::PickFrame() { return static_cast<I3D_frame *>(H::O_Pick(this)); }
