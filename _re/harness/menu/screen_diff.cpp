// The menus' screens (game/screen.cpp: the descriptions, C_Screen, C_MessageBox, the two description popups) against the
// original executable's (0x00615360, 0x00625f60 .. 0x00626420, 0x00668420 .. 0x0066a2a0, 0x00676040, 0x00691920).
// screen.cpp is compiled into this file over menu_kit.inc; control.cpp is linked, the original's control base and posted
// messages are its own. The control group's enter and leave, the factory (CreateChild), the titles, the cursor, the
// frames and the screens' children are the test's on both sides, logged.
//
// Each round, one of:
// - the descriptions: a menu's screens, controls, children and messages added, the whole logged, deleted;
// - a screen, a message box or a popup: its children, focus, routes and a callback for every notification, then steps:
//   Open, Hide, Tick, the keys, the messages, Build; the box's ShowText, ShowTextId, Close, its buttons; the popups' Tick
//   with the cursor still or not, the medals. After each step: the answer, the calls, the messages posted, the fields.
//
// Not given (the original crashes): a popup's text, box or cursor missing where it is used.
// build_screen_diff.bat; HD2_PROFILE_ROUNDS (1,500; HD2_PROFILE_QUICK: 300), HD2_PROFILE_SEED, HD2_INTERFACE_SHOW (a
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
#include <vector>

#define protected public
#define private public
#include "game/cursor.h"
#include "game/screen.cpp"
#include "ls3d/igraph.h"
#undef private
#undef protected

#include "original_exe.h"

#include "../interface/interface_kit.inc"
#include "../profile/profile_kit.inc"
#include "menu_kit.inc"

namespace H {

// ---- the cursor (one block for both sides) ----
alignas(8) uint8_t g_cursorBlock[0x54];
bool g_cursorMade, g_cursorDown;
S_vector g_cursorPos;
void *__fastcall O_Acquire(void *scene)
{
    Log("cursor Acquire %s", Name(scene).c_str());
    return g_cursorMade ? g_cursorBlock : nullptr;
}
void __fastcall O_CursorRelease(void *c) { Log("cursor %d Release", c == g_cursorBlock); }
bool TC O_ButtonDown(void *, uint32_t buttons)
{
    Log("cursor IsButtonDown %u", buttons);
    return g_cursorDown;
}
void TC O_Position(void *, S_vector *pos)
{
    Log("cursor GetPosition");
    *pos = g_cursorPos;
}

// ---- the group's enter and leave: the focus as the step has it ----
enum { SCREEN, BOX, DESCRIPTION, MEDAL };
int g_kind, g_newFocus, g_groupAnswer;
int &FocusOf(void *screen);
int GroupEnter(void *s, int id)
{
    Log("group OnEnter %x", id);
    FocusOf(s) = g_newFocus;
    return g_groupAnswer;
}
int GroupLeave(void *s, int id)
{
    Log("group OnLeave %x", id);
    if (g_groupAnswer)
        FocusOf(s) = -1;
    return g_groupAnswer;
}
int TC O_GroupEnter(void *s, int id) { return GroupEnter(s, id); }
int TC O_GroupLeave(void *s, int id) { return GroupLeave(s, id); }
template <class D> void CreateChildOf(const void *frame, const void *root, const D *desc)
{
    Log("CreateChild %s %s", Name(frame).c_str(), Name(root).c_str());
    LogControlDesc(*desc);
}
bool TC O_CreateChild(void *, void *frame, void *root, const S_ODesc *desc)
{
    CreateChildOf(frame, root, desc);
    return true;
}

// ---- the titles ----
std::vector<const void *> g_titles;
std::string TitleName(const void *t)
{
    for (size_t k = 0; k < g_titles.size(); ++k)
        if (g_titles[k] == t)
            return "title" + std::to_string(k);
    return "title?";
}
bool TitleCreate(const void *t, uint32_t id, const void *parent, const void *screen, const void *scene, const void *frame, const void *root,
                 const void *desc)
{
    g_titles.push_back(t);
    Log("%s Create %x %d %s %s %s %d", TitleName(t).c_str(), id, parent == screen, Name(scene).c_str(), Name(frame).c_str(), Name(root).c_str(),
        desc == nullptr);
    return true;
}
bool TitleMessage(const void *t, S_ControlMessage *m)
{
    const bool answer = Answer() & 1;
    LogMessage(TitleName(t) + (answer ? " true" : " false"), *m);
    return answer;
}
void *g_screen;                                         // the side's
bool TC O_TitleCreate(void *t, void *frame, void *root, void *desc)
{
    return TitleCreate(t, Ref<uint32_t>(t, 0x60), Ref<void *>(t, 0x4C), g_screen, Ref<void *>(t, 0x68), frame, root, desc);
}
bool TC O_TitleMessage(void *t, S_ControlMessage *m) { return TitleMessage(t, m); }
void TC O_TitleRefresh(void *t) { Log("%s Refresh", TitleName(t).c_str()); }
void *TC O_TitleDelete(void *t, unsigned)
{
    Log("%s deleted", TitleName(t).c_str());
    std::free(t);
    return t;
}

// ---- the screens' fields, either side's ----
int &FocusOf(void *screen) { return g_side ? static_cast<C_Screen *>(screen)->m_focus : Ref<int>(screen, 0x6C); }
bool OnAny(void *object, void *argument, const void *control, uint32_t notification, uint32_t value)
{
    Log("notified %d %d %d %x %x", object == g_cursorBlock, argument == nullptr, control == g_screen, notification, value);
    return true;
}
bool PortAny(void *object, void *argument, C_Control *control, uint32_t notification, uint32_t value)
{
    return OnAny(object, argument, control, notification, value);
}
bool TC OrigAny(void *object, void *argument, void *control, uint32_t notification, uint32_t value)
{
    return OnAny(object, argument, control, notification, value);
}
std::string PartName(const void *p) { return p == g_screen ? "self" : ""; }

// ---- a round ----
struct S_World {
    int frames;                                         // the popup's frames there (bits)
    uint32_t id, value;
    int index;
    std::vector<uint32_t> children;                     // their ids
    uint32_t inactive;
    int focus;
    bool any, shown;
} g_w;
const char *const POPUP_FRAMES[] = {"text", "description", "description01", "text01", "text02", "new_medal"};
I3D_frame *FindChild(I3D_frame *, const char *name)
{
    for (int k = 0; k < 6; ++k)
        if (std::strcmp(name, POPUP_FRAMES[k]) == 0)
            return g_w.frames >> k & 1 ? FrameAt(1 + k) : nullptr;
    return nullptr;
}
void *g_childVt[64];
void MakeScreen()
{
    static const uint32_t vtables[] = {0x00815540, 0x008155d8, 0x008156b8, 0x00815918}, sizes[] = {0x84, 0x90, 0x8C, 0x98};
    const uint32_t childIds = uint32_t(g_w.children.size());
    if (g_side) {
        auto *scene = reinterpret_cast<I3D_scene *>(&g_scene);
        C_Screen *s = g_kind == SCREEN  ? new C_Screen(scene, FrameAt(0))
                      : g_kind == BOX   ? new C_MessageBox(scene, FrameAt(0))
                      : g_kind == MEDAL ? static_cast<C_Screen *>(new C_MedalDescriptionScreen(scene, FrameAt(0)))
                                        : new C_DescriptionScreen(scene, FrameAt(0));
        g_screen = s;
        if (g_kind <= BOX)
            s->m_id = g_w.id;
        s->m_focus = g_w.focus;
        s->m_shown = g_w.shown;
        if (g_w.any)
            s->m_anyCallback = S_ControlCallback{CONTROL_NOTIFY_ANY, g_cursorBlock, PortAny};
        for (uint32_t k = 0; k < childIds; ++k) {
            auto *c = new C_Fake<C_Control>(scene, g_w.children[k], s);
            c->m_inactive = g_w.inactive >> k & 1;
            s->m_children.push_back(c);
            g_fakes[1].push_back(c);
        }
        return;
    }
    auto *s = static_cast<uint8_t *>(std::calloc(1, sizes[g_kind]));
    g_screen = s;
    OThis<void *>(0x00668420, s, static_cast<void *>(&g_scene), static_cast<void *>(FrameAt(0)));
    Ref<uint32_t>(s, 0) = vtables[g_kind];
    if (g_kind == BOX)
        Ref<int>(s, 0x84) = -1;
    if (g_kind <= BOX)
        Ref<uint32_t>(s, 0x60) = g_w.id;
    Ref<int>(s, 0x6C) = g_w.focus;
    Ref<bool>(s, 0x65) = g_w.shown;
    if (g_w.any) {
        Ref<uint32_t>(s, 0x40) = CONTROL_NOTIFY_ANY;
        Ref<void *>(s, 0x44) = g_cursorBlock;
        Ref<const void *>(s, 0x48) = Fn(OrigAny);
    }
    S_OVec<void *> &children = Ref<S_OVec<void *>>(s, 4);
    if (childIds)
        children.first = static_cast<void **>(std::calloc(childIds, 4));
    children.last = children.end = children.first + childIds;
    for (uint32_t k = 0; k < childIds; ++k) {
        auto *c = static_cast<uint8_t *>(std::calloc(1, 0x6C));
        Ref<void *>(c, 0) = g_childVt;
        Ref<uint32_t>(c, 0x60) = g_w.children[k];
        Ref<bool>(c, 0x64) = g_w.inactive >> k & 1;
        Ref<bool>(c, 0x65) = Ref<bool>(c, 0x66) = true;
        children.first[k] = c;
        g_fakes[0].push_back(c);
    }
}
void Snap()
{
    TakePosted();
    const void *s = g_screen;
    const auto *p = static_cast<const C_Screen *>(s);
    const bool o = g_side == 0;
    Log("screen id %x value %x index %d inactive %d shown %d input %d focus %d cursor %d frame %s own %s type %d flag %d", o ? Ref<uint32_t>(s, 0x60) : p->m_id,
        o ? Ref<uint32_t>(s, 0x58) : p->m_value, o ? Ref<int>(s, 0x5C) : p->m_index, o ? Ref<bool>(s, 0x64) : p->m_inactive,
        o ? Ref<bool>(s, 0x65) : p->m_shown, o ? Ref<bool>(s, 0x66) : p->m_takesInput, o ? Ref<int>(s, 0x6C) : p->m_focus,
        (o ? Ref<void *>(s, 0x70) : p->m_cursor) != nullptr, Name(o ? Ref<void *>(s, 0x74) : p->m_screenFrame).c_str(),
        Name(o ? Ref<void *>(s, 0x50) : p->m_frame).c_str(), o ? Ref<int>(s, 0x54) : p->m_type, o ? Ref<bool>(s, 0x80) : p->m_80);
    g_log.push_back("name " + Quote(o ? Ref<C_str>(s, 0x7C) : p->m_name) + " parent " + Name(o ? Ref<void *>(s, 0x4C) : p->m_parent) + " scene " +
                    Name(o ? Ref<void *>(s, 0x68) : p->m_scene));
    const size_t routes = o ? Ref<S_OVec<S_ControlMessage>>(s, 0x18).Size() : p->m_routes.size();
    for (size_t k = 0; k < routes; ++k)
        LogMessage(" route", o ? Ref<S_OVec<S_ControlMessage>>(s, 0x18).first[k] : p->m_routes[k]);
    if (g_kind == BOX) {
        const auto *b = static_cast<const C_MessageBox *>(p);
        Log("box %d %x %x", o ? Ref<int>(s, 0x84) : b->GetKind(), o ? Ref<uint32_t>(s, 0x88) : b->m_yesMessage,
            o ? Ref<uint32_t>(s, 0x8C) : b->m_noMessage);
    } else if (g_kind == DESCRIPTION) {
        const auto *d = static_cast<const C_DescriptionScreen *>(p);
        Log("popup %d %d %d", (o ? Ref<void *>(s, 0x84) : d->m_text) != nullptr, o ? Ref<bool>(s, 0x88) : d->m_boxShown, o ? Ref<bool>(s, 0x89) : d->m_shown);
    } else if (g_kind == MEDAL) {
        const auto *d = static_cast<const C_MedalDescriptionScreen *>(p);
        Log("medals %d %d %s %s %d %d", (o ? Ref<void *>(s, 0x84) : d->m_name) != nullptr, (o ? Ref<void *>(s, 0x88) : d->m_description) != nullptr,
            Name(o ? Ref<void *>(s, 0x8C) : d->m_place).c_str(), Name(o ? Ref<void *>(s, 0x90) : d->m_medal).c_str(), o ? Ref<bool>(s, 0x94) : d->m_boxShown,
            o ? Ref<bool>(s, 0x95) : d->m_shown);
    }
}

// ---- the steps ----
enum { OP_OPEN, OP_HIDE, OP_TICK, OP_KEY, OP_MESSAGE, OP_BUILD, OP_REFRESH, OP_POPUP, OP_FOCUS, OP_SHOW, OP_SHOW_ID, OP_CLOSE, OP_BUTTON, OP_FRAME,
       OP_COUNT };
const int WEIGHTS[OP_COUNT] = {6, 5, 8, 10, 14, 2, 3, 2, 3, 6, 6, 2, 8, 2};
int g_opCounts[OP_COUNT];
struct S_Op {
    int kind, a, b, c, focus, answer;
    uint32_t value;
    S_ControlMessage message;
    int still;
    bool down;
    S_vector pos;
};
uint32_t AnId(const S_World &w) { return w.children.empty() || P(0.15) ? (P(0.5) ? 0 : U32()) : w.children[size_t(I(0, int(w.children.size()) - 1))] | (P(0.2) ? 0x1000 : 0); }
S_Op RandomOp(int kind)
{
    S_Op op{};
    int all = 0;
    for (int w : WEIGHTS)
        all += w;
    int at = I(0, all - 1);
    while (at >= WEIGHTS[op.kind])
        at -= WEIGHTS[op.kind++];
    if (kind >= DESCRIPTION && P(0.6))
        op.kind = P(0.6) ? OP_TICK : OP_MESSAGE;
    op.a = I(0, 99);
    op.b = I(0, 99);
    op.c = I(0, 99);
    op.value = U32();
    op.focus = I(-1, int(g_w.children.size()));
    op.answer = P(0.7) ? 1 : Pick({0, 7});
    S_ControlMessage &m = op.message;
    m.target = P(0.15) ? 0 : AnId(g_w);
    m.value = P(0.5) ? uint32_t(I(0, 40)) : U32();
    m.text = C_str(P(0.5) ? "a text" : "");
    if (kind >= DESCRIPTION) {
        m.id = P(0.3) ? CONTROL_MSG_SHOW : P(0.2) ? CONTROL_MSG_HIDE : P(0.5) ? MEDAL_POPUP_MSG_SHOW : P(0.5) ? CONTROL_MSG_SET_TEXT_ID : U32() & 0x7FFFFFF;
        m.value2 = P(0.8) ? 1 : 0;                      // (a frame: the run's)
    } else {
        // (Those that reach the screen itself without a frame of its own.)
        static const uint32_t own[] = {CONTROL_MSG_SET_INDEX, CONTROL_MSG_GET_INDEX, CONTROL_MSG_SET_VALUE, CONTROL_MSG_GET_VALUE, CONTROL_MSG_IGNORE_INPUT,
                                       CONTROL_MSG_TAKE_INPUT, CONTROL_MSG_DEACTIVATE, CONTROL_MSG_ACTIVATE, CONTROL_MSG_REFRESH, CONTROL_MSG_EDIT};
        static const uint32_t notifications[] = {CONTROL_NOTIFY_SHOWN, CONTROL_NOTIFY_HIDDEN, CONTROL_NOTIFY_SCREEN_TICK, CONTROL_NOTIFY_CLICK};
        m.id = Pick(own);
        if (P(0.3))
            m.id = CONTROL_MSG_EDIT;
        if (P(0.25))
            m.id |= Pick(notifications);
        if (P(0.05) && m.target)
            m.id |= U32() & 0xF8000000;
        if (P(0.1)) {
            m.id = CONTROL_MSG_NOTIFY;
            m.value = Pick(notifications);
        }
    }
    op.still = P(0.3) ? Pick({499, 500, 501}) : I(0, 1500);
    op.down = P(0.2);
    op.pos = S_vector(F(0, 1), F(-0.75f, 0), -1.0f);
    return op;
}
bool HasTexts()
{
    const void *s = g_screen;
    if (g_kind == DESCRIPTION)
        return g_side ? static_cast<const C_DescriptionScreen *>(s)->m_text != nullptr : Ref<void *>(s, 0x84) != nullptr;
    return g_side ? static_cast<const C_MedalDescriptionScreen *>(s)->m_name && static_cast<const C_MedalDescriptionScreen *>(s)->m_description
                  : Ref<void *>(s, 0x84) && Ref<void *>(s, 0x88);
}
template <class R, class... A> R Virtual(int slot, A... args)
{
    void **vt = *static_cast<void ***>(g_screen);
    return reinterpret_cast<R(TC *)(void *, A...)>(vt[slot / 4])(g_screen, args...);
}

void Run(const S_Op &op)
{
    const bool o = g_side == 0;
    auto *p = static_cast<C_Screen *>(g_screen);
    auto *box = static_cast<C_MessageBox *>(p);
    g_newFocus = op.focus < int(g_w.children.size()) ? op.focus : -1;
    g_groupAnswer = op.answer;
    g_cursorDown = op.down;
    g_cursorPos = op.pos;
    Ref<int>(g_cursorBlock, 0x40) = op.still;
    const bool popup = g_kind >= DESCRIPTION;
    if ((op.kind >= OP_SHOW && op.kind <= OP_BUTTON) != (g_kind == BOX) && op.kind >= OP_SHOW && op.kind <= OP_BUTTON)
        return;
    g_opCounts[op.kind] += g_side;
    Log("-- %d", op.kind);
    switch (op.kind) {
    case OP_OPEN:
        o ? Virtual<void>(0x84, int(op.value)) : p->Open(int(op.value));
        break;
    case OP_HIDE:
        o ? Virtual<void>(0x14) : p->Hide();
        break;
    case OP_TICK:
        if (popup && !(HasTexts() && (o ? Ref<void *>(g_screen, 0x50) : p->m_frame) && (o ? Ref<void *>(g_screen, 0x70) : p->m_cursor)))
            break;
        o ? Virtual<void>(0x1C, op.a) : p->Tick(op.a);
        break;
    case OP_KEY: {
        static const uint32_t keys[] = {0x1C, 0x39, 0x9C, 1, 0x1B, 0x3A, 0x9D, 0xF};
        const uint32_t key = keys[op.a % 8] | (op.b < 30 ? op.value << 8 : 0);
        Log("key %x -> %d", key, o ? int(Virtual<uint8_t>(0x20, int(key))) : int(p->Unknown20(int(key))));
        break;
    }
    case OP_MESSAGE: {
        S_ControlMessage m = op.message;
        if (popup) {
            if (!HasTexts())
                break;
            m.value2 = m.value2 ? reinterpret_cast<uintptr_t>(FrameAt(10 + op.a % 3)) : 0;
        }
        Log("HandleMessage -> %d value %x", o ? int(Virtual<uint8_t>(0x6C, &m)) : int(p->HandleMessage(&m)), 0);
        g_log.push_back("after " + MessageText(m));
        break;
    }
    case OP_BUILD: {
        if (popup) {
            if (HasTexts())
                break;                                  // (once: the original leaks the first texts)
            Log("Build -> %d", o ? int(Virtual<uint8_t>(0x8C, static_cast<void *>(nullptr))) : int(p->Build(nullptr)));
            break;
        }
        static const char *const names[] = {"MAIN", "", "a longer name", nullptr};
        const int controls = op.b % 4;
        if (o) {
            auto *d = static_cast<S_OScreenDesc *>(std::calloc(1, sizeof(S_OScreenDesc)));
            OThis<void *>(0x00626000, d, names[op.a % 4], "file", op.value);
            for (int k = 0; k < controls; ++k)
                OThis<void *>(0x00615360, d, k + op.c, "control");
            Log("Build -> %d", int(Virtual<uint8_t>(0x8C, static_cast<void *>(d))));
            LogScreenDesc(*d);
            OThis<void *>(0x00626170, d, 1u);
        } else {
            S_ScreenDesc d(names[op.a % 4], "file", op.value);
            for (int k = 0; k < controls; ++k)
                d.AddControl(k + op.c, "control");
            Log("Build -> %d", int(p->Build(&d)));
            LogScreenDesc(d);
        }
        break;
    }
    case OP_REFRESH:
        if (popup && !HasTexts())
            break;
        o ? Virtual<void>(0x18) : p->Refresh();
        break;
    case OP_POPUP:
        Log("HasPopup -> %d", o ? int(Virtual<uint8_t>(0x88)) : int(p->HasPopup()));
        break;
    case OP_FOCUS:
        FocusOf(g_screen) = op.focus;
        break;
    case OP_SHOW: {
        const int kind = op.a < 80 ? op.a % 4 : op.a - 85;
        const C_str text(op.b < 80 ? "a question" : "");
        const uint32_t yes = op.b & 1 ? op.value : 0, no = op.b & 2 ? op.value * 3 : 0;
        o ? OThis<void>(0x00668ba0, g_screen, kind, &text, yes, no) : box->ShowText(kind, text, yes, no);
        break;
    }
    case OP_SHOW_ID: {
        const int kind = op.a < 80 ? op.a % 4 : op.a - 85;
        const uint32_t yes = op.b & 1 ? op.value : 0, no = op.b & 2 ? op.value * 3 : 0;
        o ? OThis<void>(0x00668fd0, g_screen, kind, uint32_t(op.c), yes, no) : box->ShowTextId(kind, uint32_t(op.c), yes, no);
        break;
    }
    case OP_CLOSE:
        o ? OFast<void>(0x00669390, g_screen) : box->Close();
        break;
    case OP_BUTTON: {
        alignas(8) static uint8_t control[0x70];
        static C_Fake<C_Control> *portControl = new C_Fake<C_Control>(nullptr, 0, nullptr);
        const uint32_t id = uint32_t(op.a < 85 ? 2 + op.a % 3 : op.a % 8) << 20 | (op.value & 0xFC0FFFFF);
        Ref<uint32_t>(control, 0x60) = portControl->m_id = id;
        const bool none = op.b < 5;
        Log("OnButton -> %d", o ? int(OThis<uint8_t>(0x006696a0, g_screen, g_screen, static_cast<void *>(none ? nullptr : control), 0x4001000u, 0u))
                                : int(C_MessageBox::OnButton(box, box, none ? nullptr : portControl, 0x4001000, 0)));
        break;
    }
    case OP_FRAME:
        FrameAt(op.a & 1 ? 0 : 2 + (op.a >> 1 & 1))->m_frameFlags ^= 1u;
        break;
    default:
        break;
    }
}

void TestScreen(std::vector<std::string> (&logs)[2])
{
    static const uint32_t ids[] = {0x4000000, 0x8000000, 0, 0xFC000000};
    g_kind = P(0.35) ? SCREEN : P(0.5) ? BOX : I(DESCRIPTION, MEDAL);
    g_w = S_World();
    g_w.frames = P(0.85) ? 63 : I(0, 63);
    g_w.id = Pick(ids);
    const int children = g_kind >= DESCRIPTION ? 0 : I(0, 5);
    for (int k = 0; k < children; ++k)
        g_w.children.push_back(g_w.id | uint32_t(k + 1) << 20);
    g_w.inactive = U32() & U32();
    g_w.focus = I(-1, children - 1);
    g_w.any = P(0.8);
    g_w.shown = P(0.95);
    g_cursorMade = P(0.95);
    g_answers.clear();
    for (int k = 0; k < 16; ++k)
        g_answers.push_back(uint8_t(I(0, 255)));
    for (int i = 0; i < FRAMES; ++i)
        RandomFrame(i);
    g_arenaStart = g_arena;
    std::vector<S_Op> ops;
    if (g_kind >= DESCRIPTION || P(0.4)) {
        ops.push_back(RandomOp(g_kind));
        ops.back().kind = OP_BUILD;
    }
    for (int n = I(5, 30); n > 0; --n)
        ops.push_back(RandomOp(g_kind));
    static S_Arena ends[2];
    for (int side = 0; side < 2; ++side) {
        StartSide(side, {});
        g_arena = g_arenaStart;
        g_nextAnswer = 0;
        g_fakes[side].clear();
        g_titles.clear();
        MakeScreen();
        Snap();
        for (const S_Op &op : ops) {
            Run(op);
            Snap();
        }
        if (side)
            delete static_cast<C_Screen *>(g_screen);
        else
            Virtual<void *>(0x80, 1u);
        TakePosted();
        ends[side] = g_arena;
        logs[side].swap(g_log);
    }
    CompareArenas(ends[0], ends[1]);
}

// ---- the descriptions ----
struct S_Add {
    int what, a;
    uint32_t value[5];
};
void TestDescs(std::vector<std::string> (&logs)[2])
{
    std::vector<S_Add> adds;
    for (int n = P(0.1) ? I(64, 300) : I(1, 40); n > 0; --n)
        adds.push_back(S_Add{I(0, 9), I(0, 999), {U32(), U32(), U32(), U32(), U32()}});
    const bool many = P(0.5);                           // (mostly controls on one screen, or screens)
    g_screen = nullptr;
    static const char *const names[] = {"MAIN", "menu_main", "b*", "", nullptr};
    for (int side = 0; side < 2; ++side) {
        StartSide(side, {});
        S_MenuDesc *p = nullptr;
        S_OMenuDesc *m = nullptr;
        if (side) {
            p = new S_MenuDesc();
        } else {
            m = static_cast<S_OMenuDesc *>(std::calloc(1, sizeof *m));
            m->vtable = 0x00813ab8;
        }
        S_ScreenDesc *ps = nullptr;
        S_OScreenDesc *os = nullptr;
        for (const S_Add &a : adds) {
            const char *n1 = names[a.a % 5], *n2 = names[a.a / 5 % 5];
            const uint32_t *v = a.value;
            if (a.what == 0 || (many && a.what < 4) || (side ? !ps : !os)) {
                if (side)
                    ps = p->AddScreen(n1, n2);
                else
                    os = OThis<S_OScreenDesc *>(0x00626300, m, n1, n2);
                Log("added %d", side ? ps == p->screens.back() : os == m->screens.last[-1]);
            } else if (a.what < 8) {
                if (side) {
                    Log("added %d", ps->AddControl(int(a.a), n1) == ps->controls.back());
                } else {
                    const void *c = OThis<void *>(0x00615360, os, int(a.a), n1);
                    Log("added %d", c == os->controls.last[-1]);
                }
            } else {
                // (All its values compared: the callback's code.)
                side ? AddScreenMessage(ps, v[0], 0x1000007, v[2], v[3], v[4])
                     : OriginalAt<void(__cdecl *)(void *, uint32_t, uint32_t, uint32_t, uint32_t, uint32_t)>(0x00625f60)(os, v[0], 0x1000007, v[2], v[3], v[4]);
            }
        }
        if (side) {
            LogMenuDesc(*p);
            delete p;
        } else {
            LogMenuDesc(*m);
            OThis<void *>(0x00626400, m, 1u);
        }
        logs[side].swap(g_log);
    }
}

void SetUp()
{
    SetUpProfileKit();
    g_partName = PartName;
    g_findChild = FindChild;
    const struct {
        uint32_t at;
        const void *to;
    } redirects[] = {{0x0066a9e0, Fn(O_Acquire)}, {0x0066aa80, Fn(O_CursorRelease)}, {0x0066a3a0, Fn(O_ButtonDown)}, {0x0066a420, Fn(O_Position)},
                     {0x00656e40, Fn(O_GroupEnter)}, {0x00656eb0, Fn(O_GroupLeave)}, {0x0065d470, Fn(O_CreateChild)}};
    for (const auto &r : redirects)
        RedirectOriginal(r.at, r.to);
    CHECK(OriginalFunction(OriginalAt<uint32_t *>(0x00815540)[0x30 / 4]) == 0x00656e40 &&
              OriginalFunction(OriginalAt<uint32_t *>(0x00815540)[0x34 / 4]) == 0x00656eb0, "the screen's enter and leave");
    RedirectSlot(0x00813cc0, 0x18, Fn(O_TitleRefresh));
    RedirectSlot(0x00813cc0, 0x2C, Fn(O_TitleCreate));
    RedirectSlot(0x00813cc0, 0x6C, Fn(O_TitleMessage));
    RedirectSlot(0x00813cc0, 0x80, Fn(O_TitleDelete));
    FillFakeVt(g_childVt, 0x00813dd0, 0x84 / 4);
    NameFn(&C_MessageBox::OnButton, 0x006696a0, "OnButton");
    g_log.clear();
}

}  // namespace H

// ---- the port's side ----
#ifndef HD2_DEDICATED   // (the server review's mode: the server has no cursor; cursor.h's inline constants)
C_Cursor *C_Cursor::Acquire(I3D_scene *scene) { return static_cast<C_Cursor *>(H::O_Acquire(scene)); }
void C_Cursor::Release() { H::O_CursorRelease(this); }
bool C_Cursor::IsButtonDown(uint32_t buttons) const { return H::O_ButtonDown(nullptr, buttons); }
void C_Cursor::GetPosition(S_vector *pos) const { H::O_Position(nullptr, pos); }
int C_Cursor::GetStillTime() const { return m_stillTime; }
#endif
bool C_Control::CreateChild(I3D_frame *frame, I3D_frame *root, const S_ControlDesc *desc)
{
    H::CreateChildOf(frame, root, desc);
    return true;
}
#define GROUP_UNUSED(NAME)                                                                                                   \
    int C_ControlGroup::NAME(int)                                                                                            \
    {                                                                                                                        \
        H::Log("group " #NAME);                                                                                              \
        return 0;                                                                                                            \
    }
GROUP_UNUSED(OnClick) GROUP_UNUSED(OnInput02) GROUP_UNUSED(OnInput05) GROUP_UNUSED(OnRelease) GROUP_UNUSED(OnPress) GROUP_UNUSED(OnInput08)
GROUP_UNUSED(OnInput09) GROUP_UNUSED(OnInput0A) GROUP_UNUSED(OnKeyClick) GROUP_UNUSED(OnInput13)
int C_ControlGroup::OnWheel(int, int) { return 0; }
void C_ControlGroup::Tick(int) { H::Log("group Tick"); }
bool C_ControlGroup::Unknown20(int) { H::Log("group Unknown20"); return false; }
bool C_ControlGroup::Create(I3D_frame *, I3D_frame *, const S_ControlDesc *) { H::Log("group Create"); return false; }
bool C_ControlGroup::HandleMessage(S_ControlMessage *) { H::Log("group HandleMessage"); return false; }
int C_ControlGroup::OnEnter(int id) { return H::GroupEnter(this, id); }
int C_ControlGroup::OnLeave(int id) { return H::GroupLeave(this, id); }
C_TextControl::C_TextControl(I3D_scene *scene, uint32_t id, C_Control *parent) : C_Control(scene, id, parent) {}
C_TextControl::~C_TextControl() { H::Log("%s deleted", H::TitleName(this).c_str()); }
void C_TextControl::Refresh() { H::O_TitleRefresh(this); }
bool C_TextControl::Create(I3D_frame *, I3D_frame *, const S_ControlDesc *) { H::Log("text Create"); return false; }
bool C_TextControl::HandleMessage(S_ControlMessage *message) { return H::TitleMessage(this, message); }
void C_TextControl::SetInactive(bool) { H::Log("text SetInactive"); }
C_TitleControl::C_TitleControl(I3D_scene *scene, uint32_t id, C_Control *parent) : C_TextControl(scene, id, parent) {}
bool C_TitleControl::Create(I3D_frame *frame, I3D_frame *root, const S_ControlDesc *desc)
{
    return H::TitleCreate(this, m_id, m_parent, H::g_screen, m_scene, frame, root, desc);
}

int main()
{
    using namespace H;
    int exitCode = 0;
    if (!StartKit("screen_diff", exitCode))
        return exitCode;
    SetUp();
    const int rounds = Rounds();
    for (g_round = 0; g_round < rounds; ++g_round) {
        std::vector<std::string> logs[2];
        const bool descs = P(0.15);
        g_case = descs ? "Descs" : "Screen";
        descs ? TestDescs(logs) : TestScreen(logs);
        CompareLogs(logs[0], logs[1]);
        ShowLogs(logs[0], logs[1]);
    }
    std::printf("screen_diff: steps");
    for (int n : g_opCounts)
        std::printf(" %d", n);
    std::printf("\nscreen_diff: %d checks, %d failures\n", checks, failures);
    return failures != 0;
}
