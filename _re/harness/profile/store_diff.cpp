// The equipment menus' store lists (game/store_list.cpp: C_StoreList, C_EquipmentStoreList) against the original
// executable's (0x0067aa70 .. 0x0067cb60, the destructor 0x0067f3a0). store_list.cpp is compiled into this file. The
// descriptions and the posted messages' deque are the original's own on its side, the test's on the port's; the engine's
// frames, CloneFrameTree, the item definitions, the stock, the menu and the controls are the test's, logged.
//
// Each round: up to 40 item types, a screen's model (frames missing at times), then steps over every function. After each
// step: the answer, the calls, the messages posted, the list's fields, its entries, the menu's frames, the descriptions
// with every message; at the end the frames' bytes.
//
// Not given (the original crashes): a description without its highlight, a page or an item type's entry before the
// description, a menu or a stock missing but where it is checked. Not compared: which copies the menu's frames hold (the
// port's "Fix:"; only their number, and that the port's are the copies made).
// build_store_diff.bat; HD2_PROFILE_ROUNDS (1,500; HD2_PROFILE_QUICK: 300), HD2_PROFILE_SEED, HD2_INTERFACE_SHOW (a
// round's logs), HD2_INTERFACE_ECHO, HD2_INTERFACE_FIRST_CHANCE.
#include <windows.h>

#include <algorithm>
#include <cmath>
#include <cstdarg>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <map>
#include <random>
#include <string>
#include <utility>
#include <vector>

#define INTERFACE_FRAMES 256
#define protected public
#define private public
#include "game/store_list.cpp"
#include "ls3d/igraph.h"
#undef private
#undef protected

#include "original_exe.h"

#include "../interface/interface_kit.inc"
#include "profile_kit.inc"

namespace H {

#define TC __attribute__((thiscall))

// ---- the item types ----
struct S_Type {
    bool there;
    int record, team, group, behaviour, ammo, headgear;
};
struct S_World {
    S_Type types[500];
    bool dummy, anchor, highlight, frameTemplate;
    uint32_t ammoFrames;
    int screen, controls;
} g_w;
struct alignas(8) S_Def {
    uint8_t bytes[0x60];
} g_defs[500];
int TypeOf(const void *def) { return int(static_cast<const S_Def *>(def) - g_defs); }
int __fastcall D_Behaviour(void *def) { return g_w.types[TypeOf(def)].behaviour; }
int __fastcall D_Ammo(void *def) { return g_w.types[TypeOf(def)].ammo; }
int __fastcall D_Headgear(void *def) { return g_w.types[TypeOf(def)].headgear; }
int __fastcall D_Group(void *def) { return g_w.types[TypeOf(def)].group; }
int __fastcall D_OtherSlot(void *def)
{
    Log("type %d another slot", TypeOf(def));
    return 0;
}
void *g_defVt[2][12];                                   // (g++: a second destructor's slot)

// ---- the stock ----
std::map<int, int> g_counts;
char g_stock[2][16];
// (Not logged: the original's TakeItem asks twice.)
int StockGet(int type) { return g_counts[type]; }
void StockAdd(int type, int count)
{
    Log("stock Add %d %d", type, count);
    g_counts[type] += count;
}
int StockTake(int type, int count)
{
    const int taken = std::max(0, std::min(g_counts[type], count));
    Log("stock Take %d %d -> %d", type, count, taken);
    g_counts[type] -= taken;
    return taken;
}
int TC O_StockGet(void *, int type) { return StockGet(type); }
void TC O_StockAdd(void *, int type, int count) { StockAdd(type, count); }
int TC O_StockTake(void *, int type, int count) { return StockTake(type, count); }

// ---- the frames: 0 the model, 1 the anchor, 2 the highlight, 3 the template, 4 .. 7 ammo frames, then those made ----
constexpr int FIRST_MADE = 8;
int g_made;
std::vector<I3D_frame *> g_copies;
struct S_Mesh {
    void **vt;
} g_meshes[FRAMES];
void *g_meshVt[16];
void __stdcall M_Materials(void *mesh) { Log("mesh %d DuplicateMaterials", int(static_cast<S_Mesh *>(mesh) - g_meshes)); }
void __stdcall M_Other(void *) { Log("mesh another slot"); }
I3D_frame *FindChild(I3D_frame *f, const char *name)
{
    const std::string n = name;
    const int at = FrameIndex(f);
    if (at == 0)
        return n == "P_visualstore" && g_w.anchor ? FrameAt(1)
               : (n == "selitem08" || n == "itemselector") && g_w.highlight ? FrameAt(2)
               : n == "vi_template" && g_w.frameTemplate ? FrameAt(3)
                                                        : nullptr;
    return n == "ammo" && (g_w.ammoFrames >> (at & 31) & 1) ? FrameAt(4 + (at & 3)) : nullptr;
}
I3D_frame *Make()
{
    if (g_made >= FRAMES) {
        std::printf("FAIL [%s round %d] out of frames\n", g_case, g_round);
        std::exit(3);
    }
    return FrameAt(g_made++);
}
void *__stdcall D_CreateFrame(void *, int type)
{
    I3D_frame *f = g_w.dummy ? Make() : nullptr;
    Log("driver CreateFrame %d -> %s", type, Name(f).c_str());
    return f;
}
bool Clone(I3D_frame **copy, I3D_frame *source, I3D_frame *parent)
{
    *copy = Make();
    g_copies.push_back(*copy);
    Log("CloneFrameTree %s %s -> %s", Name(source).c_str(), Name(parent).c_str(), Name(*copy).c_str());
    return true;
}
bool __fastcall O_Clone(I3D_frame **copy, I3D_frame *source, I3D_frame *parent) { return Clone(copy, source, parent); }
void __stdcall F_SetName(void *f, const char *name) { Log("%s SetName %s", Name(f).c_str(), name); }
void __stdcall F_AddModelFrame(void *f, void *frame) { Log("%s AddModelFrame %s", Name(f).c_str(), Name(frame).c_str()); }
void __stdcall F_DuplicateMesh(void *f) { Log("%s DuplicateMesh", Name(f).c_str()); }
void *__cdecl O_AlignedMalloc(size_t size, size_t alignment) { return _aligned_malloc(size, alignment); }

// ---- the menu and the controls ----
alignas(16) uint8_t g_menu[2][0x1000];
void *g_menuVt[2][48], *g_controlVt[48];
alignas(16) uint8_t g_control[2][0x200];
template <int SLOT> bool TC MenuSlot(void *menu, void *argument, void *control, uint32_t notification, uint32_t value)
{
    Log("menu %d slot %x: %p %d %x %x", menu == g_menu[g_side], (SLOT - g_side) * 4, argument, control == g_control[g_side], notification, value);
    return false;
}
template <int... S> void FillMenu(std::integer_sequence<int, S...>)
{
    for (auto &vt : g_menuVt)
        ((vt[S] = reinterpret_cast<void *>(MenuSlot<S>)), ...);
}
int g_answer;
bool TC C_Message(void *control, S_ControlMessage *message)
{
    Log("control %d HandleMessage %x %x %x %x %x text %d", control == g_control[g_side], message->target, message->id, message->value,
        unsigned(message->value2 * g_side), unsigned(message->value3 * g_side), message->text.IsEmpty());
    message->value = uint32_t(g_answer);
    return true;
}

// ---- the messages posted ----
std::deque<S_ControlMessage> g_posted;
struct S_ODeque {                                       // (MSVC 6's, at 0x008ae590; blocks of 170 messages)
    uint32_t allocator;
    S_ControlMessage *first, *last, *next, **map;
    S_ControlMessage *lastFirst, *lastLast, *lastNext, **lastMap;
    S_ControlMessage **blocks;
    uint32_t mapSize, size;
};
void LogMessage(const char *what, const S_ControlMessage &m);
void TakePosted(int side)
{
    if (side) {
        for (const S_ControlMessage &m : g_posted)
            LogMessage("posted", m);
        g_posted.clear();
        return;
    }
    S_ODeque &d = *OriginalAt<S_ODeque *>(0x008ae590);
    S_ControlMessage *at = d.next, *last = d.last, **map = d.map;
    for (uint32_t k = 0; k < d.size; ++k, ++at) {
        if (at == last) {
            at = *++map;
            last = at + 4096 / 0x18;
        }
        LogMessage("posted", *at);
    }
    // (Its blocks are left.)
    d = S_ODeque();
}

// ---- the list ----
struct S_OList {
    uint32_t vtable;
    S_OVec<uint32_t> entries;                           // (+0x04)
    uint32_t unknown14, shownPage;
    int unknown1c;
    void *menu, *stock, *frameTemplate, *highlight;
    uint32_t screen;
    int control;
};
static_assert(sizeof(S_OList) == 0x38, "the original's list");
S_OList *g_orig;
C_StoreList *g_port;

// ---- the descriptions ----
struct S_ODesc {                                        // S_ControlDesc
    uint32_t vtable;
    C_str name;
    uint32_t id;
    int type;
    S_OVec<S_ControlMessage> messages;
    S_OVec<C_str> strings;
    S_OVec<S_ODesc *> children;
};
static_assert(sizeof(S_ODesc) == 0x40, "the original's description");
uint8_t *g_origScreen;                                  // S_ScreenDesc (0x44 bytes)
S_ScreenDesc *g_portScreen;

void LogMessage(const char *what, const S_ControlMessage &m)
{
    const void *const list = g_side ? static_cast<void *>(g_port) : g_orig;
    // (Values a message does not have are left unset by the original's constructors.)
    std::string two, three;
    if (m.id == 0x1000081 || m.id == 0x1000017 || m.id == 0x1000029 || m.id == 0x100002A)
        two = std::to_string(m.value2);
    if (m.id == 0x1000007) {
        const uintptr_t tab = g_side ? reinterpret_cast<uintptr_t>(&C_StoreList::OnTab) : 0x0067b950;
        const uintptr_t item = g_side ? reinterpret_cast<uintptr_t>(&C_StoreList::OnItem) : 0x0067bc00;
        two = reinterpret_cast<void *>(m.value2) == list ? "list" : "?";
        three = (g_side ? m.value3 : OriginalFunction(m.value3)) == tab ? "OnTab" : (g_side ? m.value3 : OriginalFunction(m.value3)) == item ? "OnItem" : "?";
    } else if (m.id == 0x100006B) {
        two = Hex(Raw(reinterpret_cast<void *>(m.value2), 16));
    }
    char text[96];
    std::snprintf(text, sizeof text, "%s %x %x %x ", what, m.target, m.id, m.value);
    g_log.push_back(text + two + " " + three + " text " + std::to_string(m.text.IsEmpty()));
}
void LogDesc(const std::string &name, uint32_t id, int type, size_t strings, size_t children)
{
    g_log.push_back("desc " + name + " " + std::to_string(id) + " type " + std::to_string(type) + " strings " + std::to_string(strings) +
                    " children " + std::to_string(children));
}
void SnapDesc(const S_ODesc &d)
{
    LogDesc(Quote(d.name), d.id, d.type, d.strings.Size(), d.children.Size());
    for (size_t k = 0; k < d.messages.Size(); ++k)
        LogMessage(" message", d.messages.first[k]);
    for (size_t k = 0; k < d.children.Size(); ++k)
        SnapDesc(*d.children.first[k]);
}
void SnapDesc(const S_ControlDesc &d)
{
    LogDesc(Quote(d.name), d.id, d.type, d.strings.size(), d.children.size());
    for (const S_ControlMessage &m : d.messages)
        LogMessage(" message", m);
    for (const S_ControlDesc *c : d.children)
        SnapDesc(*c);
}
// The controls the screen had before the list's are null.
size_t Groups(int side) { return (side ? g_portScreen->controls.size() : Ref<S_OVec<S_ODesc *>>(g_origScreen, 0x24).Size()) - size_t(g_w.controls); }
size_t Entries(int side) { return side ? g_port->m_entries.size() : g_orig->entries.Size(); }
void SnapDescs(int side)
{
    for (size_t k = size_t(g_w.controls), n = k + Groups(side); k < n; ++k) {
        if (side)
            SnapDesc(*g_portScreen->controls[k]);
        else
            SnapDesc(*Ref<S_OVec<S_ODesc *>>(g_origScreen, 0x24).first[k]);
    }
}
void Snap(int side)
{
    TakePosted(side);
    const S_OList &o = *g_orig;
    const C_StoreList &p = *g_port;
    const auto *menu = reinterpret_cast<const C_EquipmentMenuBase *>(g_menu[1]);
    std::string s = "list page " + std::to_string(side ? p.m_shownPage : o.shownPage) + " " + std::to_string(side ? p.m_unknown14 : o.unknown14) + " " +
                    std::to_string(side ? p.m_unknown1c : o.unknown1c) + " template " + Name(side ? p.m_template : o.frameTemplate) + " highlight " +
                    Name(side ? p.m_highlight : o.highlight) + " screen " + std::to_string(side ? p.m_screenIndex : o.screen) + " control " +
                    std::to_string(side ? p.m_controlIndex : o.control) + " menu " +
                    std::to_string((side ? static_cast<void *>(p.m_menu) : o.menu) == g_menu[side]) + " stock " +
                    std::to_string((side ? static_cast<void *>(p.m_stock) : o.stock) == g_stock[side]) + " frames " +
                    std::to_string(side ? menu->m_frames.size() : Ref<S_OVec<void *>>(g_menu[0], 0x118).Size()) + " models";
    const size_t models = side ? menu->m_models.size() : Ref<S_OVec<void *>>(g_menu[0], 0x104).Size();
    for (size_t k = 0; k < models; ++k)
        s += " " + Name(side ? menu->m_models[k] : Ref<S_OVec<void *>>(g_menu[0], 0x104).first[k]);
    g_log.push_back(s);
    s = "entries " + std::to_string(Entries(side));
    for (size_t k = 0; k < Entries(side); ++k)
        if (const uint32_t e = side ? p.m_entries[k] : o.entries.first[k])
            s += " " + std::to_string(k) + ":" + std::to_string(e);
    g_log.push_back(s);
    if (side)
        CHECK(menu->m_frames == g_copies, "the menu's frames are the copies made");
}

}  // namespace H

// ---- the port's side ----
C_ItemDef *GetItemDef(int type)
{
    return type >= 0 && type < 500 && H::g_w.types[type].there ? reinterpret_cast<C_ItemDef *>(&H::g_defs[type]) : nullptr;
}
int C_ItemDef::GetInventoryGroup() { return H::D_Group(this); }
int C_ItemStock::Get(int type) const { return H::StockGet(type); }
void C_ItemStock::Add(int type, int count) { H::StockAdd(type, count); }
int C_ItemStock::Take(int type, int count) { return H::StockTake(type, count); }
bool CloneFrameTree(I3D_frame *&copy, I3D_frame *source, I3D_frame *parent) { return H::Clone(&copy, source, parent); }
void PostControlMessage(const S_ControlMessage &message) { H::g_posted.push_back(message); }
// (control.cpp's and screen.cpp's; the original's are inline in the list's functions.)
S_ControlDesc::S_ControlDesc(int type, const char *name, uint32_t id) : name(name), id(id), type(type) {}
S_ControlDesc::~S_ControlDesc() {}
S_ControlDesc *S_ControlDesc::AddChild(int childType, const char *childName)
{
    const uint32_t index = static_cast<uint32_t>(children.size() + 1) & 0xFF;
    children.push_back(new S_ControlDesc(childType, childName, id | index << ((id & 0xFF000) != 0 ? 4 : 12)));
    return children.back();
}
S_ScreenDesc::S_ScreenDesc(const char *name, const char *file, uint32_t id) : file(file), name(name), id(id) {}
S_ScreenDesc::~S_ScreenDesc() {}
S_ControlDesc *S_ScreenDesc::AddControl(int type, const char *controlName)
{
    controls.push_back(new S_ControlDesc(type, controlName, id | (static_cast<uint32_t>(controls.size() + 1) & 0x3F) << 20));
    return controls.back();
}
void AddDescMessage(S_ControlDesc *desc, uint32_t target, uint32_t id, uint32_t value) { AddDescMessage(desc, target, id, value, uintptr_t(0), uintptr_t(0)); }
void AddDescMessage(S_ControlDesc *desc, uint32_t target, uint32_t id, uint32_t value, uintptr_t value2)
{
    AddDescMessage(desc, target, id, value, value2, uintptr_t(0));
}
void AddDescMessage(S_ControlDesc *desc, uint32_t target, uint32_t id, uint32_t value, uintptr_t value2, uintptr_t value3)
{
    S_ControlMessage message;
    message.target = target;
    message.id = id;
    message.value = value;
    message.value2 = value2;
    message.value3 = value3;
    desc->messages.push_back(message);
}

namespace H {

S_World RandomWorld()
{
    S_World w{};
    const int known = I(0, 40);
    std::vector<int> ids;
    for (int k = 0; k < known; ++k)
        ids.push_back(P(0.1) ? Pick({0, 1, 498, 499}) : I(0, 499));
    const auto other = [&] { return ids.empty() || P(0.2) ? I(-1, 499) : ids[size_t(I(0, known - 1))]; };
    for (int id : ids)
        w.types[id] = S_Type{true, I(0, 3), I(0, 3), I(0, 7), P(0.6) ? I(14, 17) : I(0, 20), other(), other()};
    w.dummy = P(0.97);
    w.anchor = P(0.97);
    w.highlight = P(0.97);
    w.frameTemplate = P(0.97);
    w.ammoFrames = U32();
    w.screen = P(0.1) ? 63 : I(0, 10);
    w.controls = P(0.1) ? I(60, 64) : I(0, 5);
    return w;
}

// ---- the steps ----
enum { OP_DESCRIBE, OP_PAGE, OP_COUNT_OF, OP_TAB, OP_SHOW, OP_ITEM, OP_UPDATE, OP_UPDATE_ALL, OP_IF_STOCK, OP_SET_STOCK, OP_ADD, OP_TAKE,
       OP_CLEAR, OP_ACTIVE, OP_MENU, OP_COUNTS, OP_COUNT };
const int WEIGHTS[OP_COUNT] = {4, 3, 4, 5, 5, 14, 12, 2, 2, 4, 6, 10, 2, 4, 3, 4};
int g_opCounts[OP_COUNT];
int g_builds, g_pages;
struct S_Op {
    int kind, a, b, c;
    uint32_t value;
    int type;
};
S_Op RandomOp()
{
    int all = 0;
    for (int w : WEIGHTS)
        all += w;
    int at = I(0, all - 1), kind = 0;
    while (at >= WEIGHTS[kind])
        at -= WEIGHTS[kind++];
    int type = P(0.1) ? Pick({-1, 500, 501, 30000, -30000}) : I(0, 499);
    if (P(0.85))
        for (int k = 0; k < 500 && type >= 0 && type < 500 && !g_w.types[type].there; ++k)
            type = (type + 1) % 500;
    return S_Op{kind, I(0, 99), I(0, 99), I(0, 99), U32(), type};
}

// An item type whose entry the original reads needs the entries.
bool Updatable(int side, int type)
{
    if (type < 0 || type >= 500 || !g_w.types[type].there)
        return true;
    const bool stock = side ? g_port->m_stock != nullptr : g_orig->stock != nullptr;
    return stock && Entries(side) != 0;
}

void Run(int side, const S_Op &op, bool equipment)
{
    const bool o = side == 0;
    g_opCounts[op.kind] += side;
    S_OList *os = g_orig;
    C_StoreList *ps = g_port;
    const bool stock = o ? os->stock != nullptr : ps->m_stock != nullptr;
    void *const menu = o ? os->menu : ps->m_menu;
    I3D_frame *const model = FrameAt(0);
    static const char *const names[] = {"GR_SmallWeapons", "GR_Other", "x", ""};
    static const uint32_t notifications[] = {0x4003000, 0x4004000, 0x4008000, 0x4009000, 0x400A000, 0x4013000, 0x4001000, 0x4003001, 0x4021000, 0};
    switch (op.kind) {
    case OP_DESCRIBE:
        if (!menu || !g_w.highlight || g_builds >= 2)
            break;
        ++g_builds;
        // (Either description with either list's pages.)
        if (o)
            OThis<void>(op.a < 50 ? 0x0067aa70 : 0x0067c570, os, g_origScreen, model);
        else if (op.a < 50)
            ps->BuildDescription(g_portScreen, model);
        else
            ps->BuildEquipmentDescription(g_portScreen, model);
        SnapDescs(side);
        break;
    case OP_PAGE: {
        if (!menu || !Groups(side) || g_pages >= 3)
            break;
        ++g_pages;
        const int group = op.b % 8;
        const bool child = op.a < 30;
        const C_str name(names[op.c % 4]);
        bool built;
        if (o) {
            S_ODesc *parent = Ref<S_OVec<S_ODesc *>>(g_origScreen, 0x24).first[g_w.controls];
            alignas(C_str) uint8_t copy[sizeof(C_str)];
            new (copy) C_str(name);                     // (The original's argument: released by it.)
            built = OThis<uint8_t>(equipment ? 0x0067cb60 : 0x0067b070, os, child ? parent->children.first[0] : parent, model, Ref<void *>(copy, 0), group);
        } else {
            S_ControlDesc *parent = g_portScreen->controls[size_t(g_w.controls)];
            built = ps->BuildPage(child ? parent->children[0] : parent, model, name, group);
        }
        Log("BuildPage %s %d -> %d", name.c_str(), group, built);
        SnapDescs(side);
        break;
    }
    case OP_COUNT_OF:
        Log("GetCount %d -> %d", op.type, o ? OThis<int>(0x0067b930, os, op.type) : ps->GetCount(op.type));
        break;
    case OP_TAB: {
        g_answer = op.b < 80 ? op.b % 6 : op.b < 90 ? -1 : int(op.value);
        void *const control = op.a < 90 ? g_control[side] : nullptr;
        Log("OnTab %d -> %d", g_answer, o ? int(OThis<uint8_t>(0x0067b950, os, os, control, 0x400E000u, op.value))
                                          : int(C_StoreList::OnTab(ps, ps, static_cast<C_Control *>(control), 0x400E000u, op.value)));
        break;
    }
    case OP_SHOW: {
        const int page = op.b < 80 ? op.b % 6 : op.b < 90 ? -1 : int(op.value);
        o ? OThis<void>(0x0067b9e0, os, page) : ps->ShowPage(page);
        break;
    }
    case OP_ITEM: {
        void *const control = op.a < 85 && (o ? os->highlight : ps->m_highlight) ? g_control[side] : nullptr;
        void *const argument = reinterpret_cast<void *>(uintptr_t(op.c));
        const uint32_t notification = notifications[op.b % 10];
        Log("OnItem %x -> %d", notification, o ? int(OThis<uint8_t>(0x0067bc00, os, argument, control, notification, op.value))
                                               : int(C_StoreList::OnItem(ps, argument, static_cast<C_Control *>(control), notification, op.value)));
        break;
    }
    case OP_UPDATE:
        if (Updatable(side, op.type))
            Log("UpdateType %d -> %d", op.type, o ? int(OThis<uint8_t>(0x0067bd60, os, op.type)) : int(ps->UpdateType(op.type)));
        break;
    case OP_UPDATE_ALL:
        if (stock && Entries(side))
            o ? OFast<void>(0x0067c040, os) : ps->UpdateAll();
        break;
    case OP_IF_STOCK:
        if (!stock || Entries(side))
            Log("UpdateAllIfStock -> %d", o ? int(OFast<uint8_t>(0x0067c060, os)) : int(ps->UpdateAllIfStock()));
        break;
    case OP_SET_STOCK: {
        void *const which = op.a < 80 && Entries(side) ? g_stock[side] : nullptr;
        o ? OThis<void>(0x0067c090, os, which) : ps->SetStock(static_cast<C_ItemStock *>(which));
        break;
    }
    case OP_ADD:
    case OP_TAKE: {
        if (!stock || !Updatable(side, op.type))
            break;
        S_SoldierItem item;
        item.uid = int16_t(op.a);
        item.typeId = int16_t(op.type);
        item.present = op.b < 90 ? int16_t(op.b % 6 - 1) : int16_t(op.value);
        if (op.kind == OP_ADD) {
            o ? OThis<void>(0x0067c0a0, os, &item) : ps->AddItem(item);
        } else {
            const bool fill = op.c & 1;
            Log("TakeItem %d -> %d", fill, o ? int(OThis<uint8_t>(0x0067c0d0, os, &item, fill)) : int(ps->TakeItem(item, fill)));
        }
        Log("item %d %d %d", item.uid, item.typeId, item.present);
        break;
    }
    case OP_CLEAR:
        o ? OFast<void>(0x0067c150, os) : ps->ClearPages();
        break;
    case OP_ACTIVE:
        o ? OThis<void>(0x0067c390, os, (op.a & 1) != 0) : ps->SetActive(op.a & 1);
        break;
    case OP_MENU: {
        void *const which = op.a < 85 ? g_menu[side] : nullptr;
        if (o)
            os->menu = which;
        else
            ps->SetMenu(reinterpret_cast<C_EquipmentMenuBase *>(which));
        break;
    }
    case OP_COUNTS:
        for (int k = 0; k < 500; ++k)
            if (g_w.types[k].there)
                g_counts[k] = int((op.value >> (k % 24)) & 7);
        break;
    default:
        break;
    }
}

void StartLists(int side, bool equipment)
{
    g_arena = g_arenaStart;
    g_made = FIRST_MADE;
    g_copies.clear();
    g_counts.clear();
    g_builds = g_pages = 0;
    g_posted.clear();
    *OriginalAt<S_ODeque *>(0x008ae590) = S_ODeque();
    for (int k = 0; k < 500; ++k) {
        std::memset(g_defs[k].bytes, 0, sizeof g_defs[k].bytes);
        Ref<void *>(&g_defs[k], 0) = g_defVt[side];
        Ref<int>(&g_defs[k], 4) = g_w.types[k].record;
        Ref<int>(&g_defs[k], 0x44) = g_w.types[k].team;
        OriginalAt<void **>(0x0098b030)[k] = g_w.types[k].there ? &g_defs[k] : nullptr;
    }
    std::memset(g_menu[side], 0, sizeof g_menu[side]);
    Ref<void *>(g_menu[side], 0) = g_menuVt[side];
    std::memset(g_control[side], 0, sizeof g_control[side]);
    Ref<void *>(g_control[side], 0) = g_controlVt;
    if (side) {
        reinterpret_cast<C_Control *>(g_control[1])->m_frame = FrameAt(5);
        g_port = equipment ? new C_EquipmentStoreList() : new C_StoreList();
        g_port->SetMenu(reinterpret_cast<C_EquipmentMenuBase *>(g_menu[1]));
        g_portScreen = new S_ScreenDesc("", "", uint32_t(g_w.screen) << 26);
        g_portScreen->controls.resize(size_t(g_w.controls));
    } else {
        Ref<void *>(g_control[0], 0x50) = FrameAt(5);
        g_orig = static_cast<S_OList *>(std::calloc(1, sizeof(S_OList)));
        g_orig->vtable = equipment ? 0x00815e8c : 0x008157c4;
        g_orig->vtable = uint32_t(reinterpret_cast<uintptr_t>(OriginalAt<void *>(g_orig->vtable)));
        g_orig->unknown1c = -1;
        g_orig->menu = g_menu[0];
        g_origScreen = static_cast<uint8_t *>(std::calloc(1, 0x44));
        Ref<uint32_t>(g_origScreen, 0x40) = uint32_t(g_w.screen) << 26;
        S_OVec<void *> &controls = Ref<S_OVec<void *>>(g_origScreen, 0x24);
        controls.first = static_cast<void **>(std::calloc(size_t(g_w.controls) + 1, 4));
        controls.last = controls.end = controls.first + g_w.controls;
    }
}

void TestRound()
{
    g_w = RandomWorld();
    const bool equipment = P(0.5);
    for (int i = 0; i < FRAMES; ++i) {
        RandomFrame(i);
        Ref<void *>(g_arena.frames[i], 0x1E0) = &g_meshes[i];
    }
    g_arenaStart = g_arena;
    std::vector<S_Op> ops;
    if (P(0.9))
        ops.push_back(S_Op{OP_DESCRIBE, I(0, 99), 0, 0, 0, 0});
    for (int n = I(4, 30); n > 0; --n)
        ops.push_back(RandomOp());
    std::vector<std::string> logs[2];
    static S_Arena ends[2];
    for (int side = 0; side < 2; ++side) {
        StartSide(side, {});
        StartLists(side, equipment);
        Snap(side);
        for (const S_Op &op : ops) {
            Log("-- %d", op.kind);
            Run(side, op, equipment);
            Snap(side);
        }
        if (side) {
            delete g_port;
        } else {
            OThis<void *>(0x0067f370, g_orig, 0u);
            CHECK(!g_orig->entries.first, "the original's entries freed");
            std::free(g_orig);
        }
        ends[side] = g_arena;
        logs[side].swap(g_log);
    }
    CompareLogs(logs[0], logs[1]);
    ShowLogs(logs[0], logs[1]);
    for (int i = 0; i < FRAMES; ++i)
        CHECK(!std::memcmp(ends[0].frames[i], ends[1].frames[i], FRAME_BYTES), "frame %d's bytes", i);
}

void SetUp()
{
    static_assert(offsetof(S_SoldierItem, typeId) == 2 && offsetof(S_SoldierItem, present) == 4, "an item");
    static_assert(offsetof(C_ItemDef, m_recordType) == 4 && offsetof(C_ItemDef, m_team) == 0x44, "a definition");
    SetUpProfileKit();
    const S_Redirect redirects[] = {
        {0x007dc800, reinterpret_cast<const void *>(O_Clone)},
        {0x007dfe70, reinterpret_cast<const void *>(D_Group)},
        {0x006a5f00, reinterpret_cast<const void *>(O_StockGet)},
        {0x006a5d70, reinterpret_cast<const void *>(O_StockAdd)},
        {0x006a5df0, reinterpret_cast<const void *>(O_StockTake)},
        {0x007e53c2, reinterpret_cast<const void *>(O_AlignedMalloc)},
    };
    for (const S_Redirect &r : redirects)
        RedirectOriginal(r.at, r.to);
    g_findChild = FindChild;
    g_driverVt[0x54 / 4] = reinterpret_cast<void *>(D_CreateFrame);
    g_frameVt[0x34 / 4] = reinterpret_cast<void *>(F_SetName);
    g_frameVt[0x7C / 4] = reinterpret_cast<void *>(F_AddModelFrame);
    g_frameVt[0xA0 / 4] = reinterpret_cast<void *>(F_DuplicateMesh);
    for (void *&s : g_meshVt)
        s = reinterpret_cast<void *>(M_Other);
    g_meshVt[0x18 / 4] = reinterpret_cast<void *>(M_Materials);
    for (S_Mesh &m : g_meshes)
        m.vt = g_meshVt;
    for (int side = 0; side < 2; ++side) {
        for (void *&s : g_defVt[side])
            s = reinterpret_cast<void *>(D_OtherSlot);
        g_defVt[side][0x10 / 4 + side] = reinterpret_cast<void *>(D_Behaviour);
        g_defVt[side][0x18 / 4 + side] = reinterpret_cast<void *>(D_Ammo);
        g_defVt[side][0x1C / 4 + side] = reinterpret_cast<void *>(D_Headgear);
    }
    FillMenu(std::make_integer_sequence<int, 48>());
    for (void *&s : g_controlVt)
        s = reinterpret_cast<void *>(C_Message);
    g_log.clear();
}

}  // namespace H

int main()
{
    using namespace H;
    int exitCode = 0;
    if (!StartKit("store_diff", exitCode))
        return exitCode;
    SetUp();
    const int rounds = Rounds();
    g_case = "Store";
    for (g_round = 0; g_round < rounds; ++g_round)
        TestRound();
    std::printf("store_diff: steps");
    for (int n : g_opCounts)
        std::printf(" %d", n);
    std::printf("\nstore_diff: %d checks, %d failures\n", checks, failures);
    return failures != 0;
}
