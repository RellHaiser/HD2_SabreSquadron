// The menu base as loggers (the menus' own tests: game/session_menu.cpp, hero_stats_menu.cpp and the others), over
// menu_kit.inc and text_box_fake.inc: C_MenuState's functions on both sides (the models loaded, the messages, the frames
// made), the screens (the menus' `new C_Screen` is C_TestScreen: menu_screen.h), the
// frames found by name, fake controls to be found by id. screen.cpp and control.cpp are linked: the descriptions are real.
// A part gives the frames with INTERFACE_FRAMES 160: 0 .. 7 the models, 8 .. 39 the frames made, the others by name.
#include <malloc.h>

#include "game/cursor.h"
#include "menu_screen.h"

namespace H {

// ---- the menu ----
const S_vector *g_cursorGiven;                          // (a part's: where the port's cursor is)
void *g_menu;                                           // the side's
C_MenuState *PortMenu() { return static_cast<C_MenuState *>(g_menu); }
int g_modelsMissing, g_framesMissing, g_buildsFailing;  // percent
uint32_t g_missingSeed;
bool (*g_neverMissing)(const char *name);               // (a part's: what the original does not look for before using it)
bool Missing(const char *name, int percent)
{
    if (g_neverMissing && g_neverMissing(name))
        return false;
    uint32_t h = g_missingSeed;
    for (const char *c = name; *c; ++c)
        h = (h ^ uint8_t(*c)) * 16777619u;
    return int((h >> 8) % 100) < percent;
}
int g_nextModel, g_nextMade;
#ifndef MENU_FIRST_NAMED                                // (a part that makes more frames: before the include)
#define MENU_FIRST_NAMED 40
#endif
constexpr int FIRST_MADE = 8, FIRST_NAMED = MENU_FIRST_NAMED;
std::map<std::string, int> g_namedFrames;               // (kept through the run: the same on both sides)
I3D_frame *NamedFrame(I3D_frame *, const char *name)
{
    if (Missing(name, g_framesMissing))
        return nullptr;
    const auto it = g_namedFrames.emplace(name, FIRST_NAMED + int(g_namedFrames.size())).first;
    if (it->second >= FRAMES) {
        std::printf("too many frames by name\n");
        std::exit(3);
    }
    return FrameAt(it->second);
}
I3D_frame *MadeFrame()
{
    if (FIRST_MADE + g_nextMade >= FIRST_NAMED) {
        std::printf("too many frames made\n");
        std::exit(3);
    }
    return FrameAt(FIRST_MADE + g_nextMade++);
}
void *MenuLoadModel(const char *name, const char *file)
{
    char key[16];
    std::snprintf(key, sizeof key, "model%d", g_nextModel);
    I3D_frame *f = Missing(key, g_modelsMissing) ? nullptr : FrameAt(g_nextModel % FIRST_MADE);
    ++g_nextModel;
    Log("LoadModel %s %s -> %s", name, file, Name(f).c_str());
    return f;
}
void (*g_menuAnswered)(S_ControlMessage *m);            // (a part's: what the menu's controls answer)
void MenuMessage(S_ControlMessage *m)
{
    LogMessage("menu HandleMessage", *m);
    if (g_menuAnswered)
        g_menuAnswered(m);
}
void MenuShow(int kind, uint32_t text, uint32_t yes, uint32_t no) { Log("ShowMessageId %d %x %x %x", kind, text, yes, no); }
void MenuShowText(int kind, const C_str &text, uint32_t yes, uint32_t no)
{
    g_log.push_back("ShowMessage " + std::to_string(kind) + " " + Quote(text) + " " + HexWord(yes) + " " + HexWord(no));
}
void *MenuFrame(const char *what, const C_str &name, const void *parent, const void *source)
{
    I3D_frame *f = MadeFrame();
    g_log.push_back(std::string(what) + " " + Quote(name) + " " + Name(parent) + " " + Name(source) + " -> " + Name(f));
    return f;
}
bool g_framesAddedByName;                               // (a part's: each may be missing, not all or none)
void *MenuAddFrame(const C_str &name, int type, const void *parent, const S_vector &pos)
{
    I3D_frame *f = Missing(g_framesAddedByName ? name.c_str() : "added", g_framesMissing) ? nullptr : MadeFrame();
    g_log.push_back("AddFrame " + Quote(name) + " " + std::to_string(type) + " " + Name(parent) + " " + VecText(pos) + " -> " + Name(f));
    return f;
}
void *TC OM_LoadModel(void *, const char *name, const char *file) { return MenuLoadModel(name, file); }
void TC OM_HandleMessage(void *, S_ControlMessage *m) { MenuMessage(m); }
void TC OM_ShowId(void *, int kind, uint32_t text, uint32_t yes, uint32_t no) { MenuShow(kind, text, yes, no); }
void TC OM_Show(void *, int kind, const C_str &text, uint32_t yes, uint32_t no) { MenuShowText(kind, text, yes, no); }
void TC OM_CloseMessage(void *) { Log("CloseMessage"); }
void TC OM_PlayClick(void *) { Log("PlayClick"); }
void TC O_CursorRelease(void *c) { Log("%s Release", Name(c).c_str()); }
void *TC OM_AddFrame(void *, const C_str &name, int type, const void *parent, const S_vector &pos) { return MenuAddFrame(name, type, parent, pos); }
void *TC OM_CloneVisual(void *, const C_str &name, const void *parent, const void *source) { return MenuFrame("CloneVisual", name, parent, source); }
void *TC OM_CloneFrame(void *, const C_str &name, const void *parent, const void *source) { return MenuFrame("CloneFrame", name, parent, source); }
void *__stdcall D_CreateFrame(void *, int type)
{
    char key[16];
    std::snprintf(key, sizeof key, "made%d", g_nextMade);
    I3D_frame *f = Missing(key, g_framesMissing) ? nullptr : MadeFrame();
    Log("CreateFrame %d -> %s", type, Name(f).c_str());
    return f;
}
void __stdcall F_SetName(void *f, const char *name) { Log("%s SetName %s", Name(f).c_str(), name); }
void __stdcall F_AddModelFrame(void *f, void *frame) { Log("%s AddModelFrame %s", Name(f).c_str(), Name(frame).c_str()); }
bool CloneTree(I3D_frame **copy, I3D_frame *source, I3D_frame *parent)
{
    Log("CloneFrameTree %s %s", Name(source).c_str(), Name(parent).c_str());
    *copy = MadeFrame();
    return true;
}
bool __fastcall O_CloneTree(I3D_frame **copy, I3D_frame *source, I3D_frame *parent) { return CloneTree(copy, source, parent); }

// ---- the screens ----
void ScreenMade(const void *s, const void *scene, const void *frame)
{
    g_fakes[g_side].push_back(s);
    Log("c%d new screen %s %s", FakeIndex(s), Name(scene).c_str(), Name(frame).c_str());
}
template <class D> bool ScreenBuild(const void *s, const D *desc)
{
    const bool answer = !Missing(("build" + HexWord(desc->id)).c_str(), g_buildsFailing);
    Log("c%d Build -> %d", FakeIndex(s), answer);
    LogScreenDesc(*desc);
    return answer;
}
template <class V> bool ScreenMessages(const void *s, const V &messages)
{
    for (size_t k = 0; k < Size(messages); ++k)
        LogMessage("c" + std::to_string(FakeIndex(s)) + " message", Data(messages)[k]);
    return true;
}
void *g_screenVt[64], *g_controlVt[64];
void *TC OS_Ctor(void *s, void *scene, void *frame)
{
    std::memset(s, 0, 0x84);
    Ref<void *>(s, 0) = g_screenVt;
    Ref<void *>(s, 0x74) = frame;
    Ref<void *>(s, 0x68) = scene;
    ScreenMade(s, scene, frame);
    return s;
}
bool TC OS_Build(void *s, const S_OScreenDesc *desc) { return ScreenBuild(s, desc); }
bool TC OS_Messages(void *s, const S_OVec<S_ControlMessage> &messages) { return ScreenMessages(s, messages); }
bool TC OS_HasPopup(void *) { return false; }
void TC OS_Open(void *s, int id) { FakeVoid(s, "Open", id); }

// ---- the controls found by id, the screens shown ----
std::map<uint32_t, void *> g_found[2];
void *NewControl(uint32_t id, bool shown = true)
{
    void *c;
    if (g_side) {
        auto *p = new C_Fake<C_Control>(nullptr, id, nullptr);
        p->m_shown = shown;
        c = static_cast<C_Control *>(p);
    } else {
        c = std::calloc(1, 0x100);
        Ref<void *>(c, 0) = g_controlVt;
        Ref<uint32_t>(c, 0x60) = id;
        Ref<bool>(c, 0x65) = shown;
        Ref<bool>(c, 0x66) = true;
    }
    g_fakes[g_side].push_back(c);
    return c;
}
void *FoundControl(uint32_t id)
{
    const auto it = g_found[g_side].find(id);
    void *c = it == g_found[g_side].end() ? nullptr : it->second;
    Log("FindControl %x -> %d", id, c ? FakeIndex(c) : -1);
    return c;
}
void *TC OM_FindControl(void *, uint32_t id) { return FoundControl(id); }
// The screens shown (their ids), the last on top; a screen finds its children by the real FindControl.
void *g_shownBlock[64], **g_shownMap[1] = {g_shownBlock};
struct S_OPointerDeque {
    uint32_t allocator;
    void **first, **last, **next, ***map;
    void **lastFirst, **lastLast, **lastNext, ***lastMap;
    void ***blocks;
    uint32_t mapSize, size;
};
static_assert(sizeof(S_OPointerDeque) == 0x30, "the original's deque");
void ShowScreens(const std::vector<void *> &screens)
{
    if (g_side) {
        g_menuScreens.clear();
        for (void *s : screens)
            g_menuScreens.push_back(static_cast<C_Screen *>(s));
        return;
    }
    std::copy(screens.begin(), screens.end(), g_shownBlock);
    *OriginalAt<S_OPointerDeque *>(0x008ae5c4) = S_OPointerDeque{0, g_shownBlock, g_shownBlock + 64, g_shownBlock, g_shownMap, g_shownBlock, g_shownBlock + 64,
                                                                  g_shownBlock + screens.size(), g_shownMap, g_shownMap, 1, uint32_t(screens.size())};
}
void *NewScreenWith(uint32_t id, const std::vector<uint32_t> &children)
{
    std::vector<void *> made;
    for (uint32_t c : children)
        made.push_back(NewControl(c));
    if (g_side) {
        C_Screen *s = new C_Fake<C_Screen>(nullptr, nullptr);
        s->m_id = id;
        for (void *c : made)
            s->m_children.push_back(static_cast<C_Control *>(c));
        g_fakes[1].push_back(s);
        return s;
    }
    auto *s = static_cast<uint8_t *>(std::calloc(1, 0x84));
    Ref<void *>(s, 0) = g_screenVt;
    Ref<uint32_t>(s, 0x60) = id;
    auto **list = static_cast<void **>(std::calloc(made.size() + 1, 4));
    std::copy(made.begin(), made.end(), list);
    Ref<S_OVec<void *>>(s, 4) = S_OVec<void *>{0, list, list + made.size(), list + made.size()};
    g_fakes[0].push_back(s);
    return s;
}

// ---- a round ----
// The frames, what is missing: drawn once for both sides.
void RollMenu(int modelsMissing, int framesMissing, int buildsFailing)
{
    g_modelsMissing = modelsMissing;
    g_framesMissing = framesMissing;
    g_buildsFailing = buildsFailing;
    g_missingSeed = U32();
    for (int k = 0; k < FRAMES; ++k)
        RandomFrame(k);
    g_arenaStart = g_arena;
    g_answers.clear();
    for (int k = 0; k < 64; ++k)
        g_answers.push_back(uint8_t(I(0, 255)));
}
// A side's start: the menu made (T, or a block of `size`), its mode.
template <class T> T *StartMenu(int side, uint32_t size, int mode)
{
    StartSide(side, {});
    ResetBoxes();
    g_arena = g_arenaStart;
    g_nextModel = g_nextMade = 0;
    g_nextAnswer = 0;
    g_fakes[side].clear();
    g_found[side].clear();
    if (side) {
        T *menu = new (_aligned_malloc(sizeof(T), 16)) T();
        g_menu = static_cast<C_MenuState *>(menu);
        PortMenu()->m_mode = mode;
        PortMenu()->m_scene = reinterpret_cast<I3D_scene *>(&g_scene);
        g_log.clear();
        return menu;
    }
    g_menu = _aligned_malloc(size, 16);
    std::memset(g_menu, 0, size);
    Ref<int>(g_menu, 8) = GAME_STATE_NO_PENDING;
    Ref<int>(g_menu, 0x20) = mode;
    Ref<void *>(g_menu, 0x30) = &g_scene;
    g_log.clear();
    return nullptr;
}
// What every menu has: its state, models, frames, screens.
template <class T> void LogList(const char *what, const std::vector<T *> &port, uint32_t off)
{
    const S_OVec<T *> &o = Ref<S_OVec<T *>>(g_menu, off);
    std::string line = what;
    for (size_t k = 0; k < (g_side ? port.size() : o.Size()); ++k) {
        const void *p = g_side ? port[k] : o.first[k];
        line += FakeIndex(p) >= 0 ? " c" + std::to_string(FakeIndex(p)) : " " + Name(p);
    }
    g_log.push_back(line);
}
void SnapMenu()
{
    TakePosted();
    const C_MenuState *p = PortMenu();
    Log("menu state %d pending %d", g_side ? p->m_state : Ref<int>(g_menu, 4), g_side ? p->m_pendingState : Ref<int>(g_menu, 8));
    LogList("models", p->m_models, 0x104);
    LogList("frames", p->m_frames, 0x118);
    LogList("screens", p->m_screens, 0x140);
}
// The frames' own words (what is written without a call).
void SnapFrames()
{
    for (int k = 0; k < FRAMES; ++k)
        if (std::memcmp(g_arena.frames[k], g_arenaStart.frames[k], FRAME_BYTES) != 0)
            Log("%s flags %x pos %s", Name(FrameAt(k)).c_str(), FrameAt(k)->m_frameFlags, VecText(FrameAt(k)->m_localMatrix(3)).c_str());
}

void *__cdecl O_AlignedMalloc(size_t size, size_t alignment) { return _aligned_malloc(size, alignment); }
// The list's origin (its 16 bytes), a skill bar's suffix.
std::string Value2Text(const S_ControlMessage &m)
{
    const uint32_t code = m.id & CONTROL_MSG_MASK;
    if (code == CONTROL_MSG_SET_ORIGIN && m.value2)
        return Hex(Raw(reinterpret_cast<const void *>(m.value2), 16));
    if (code == CONTROL_MSG_SET_BAR_VALUE && m.value == 2 && m.value2)
        return std::string("'") + reinterpret_cast<const char *>(m.value2) + "'";
    return "";
}
void SetUpMenus()
{
    g_value2Text = Value2Text;
    for (uint32_t code : {CONTROL_MSG_ADD_TEXT_ID, CONTROL_MSG_SET_DOWN_STEP, CONTROL_MSG_SET_ACROSS_STEP, CONTROL_MSG_SET_TEXTURE, CONTROL_MSG_SET_BAR_MIN,
                          CONTROL_MSG_SET_BAR_MAX, CONTROL_MSG_SET_BAR_VALUE})
        g_value2Codes.push_back(uint32_t(code));
    g_findChild = NamedFrame;
    g_frameVt[0x34 / 4] = const_cast<void *>(Fn(F_SetName));
    g_frameVt[0x7C / 4] = const_cast<void *>(Fn(F_AddModelFrame));
    g_driverVt[0x54 / 4] = const_cast<void *>(Fn(D_CreateFrame));
    FillFakeVt(g_controlVt, 0x00813dd0, 0x84 / 4);
    FillFakeVt(g_screenVt, 0x00815540, 0x90 / 4);
    g_screenVt[0x70 / 4] = const_cast<void *>(Fn(OS_Messages));
    g_screenVt[0x84 / 4] = const_cast<void *>(Fn(OS_Open));
    g_screenVt[0x88 / 4] = const_cast<void *>(Fn(OS_HasPopup));
    g_screenVt[0x8C / 4] = const_cast<void *>(Fn(OS_Build));
    const S_Redirect redirects[] = {
        {0x0066c2a0, Fn(OM_LoadModel)},    {0x0066cc50, Fn(OM_HandleMessage)}, {0x0066da30, Fn(OM_FindControl)}, {0x0066da80, Fn(OM_Show)},
        {0x0066daa0, Fn(OM_ShowId)},       {0x0066dac0, Fn(OM_CloseMessage)},  {0x0066dad0, Fn(OM_CloneVisual)}, {0x0066dcf0, Fn(OM_CloneFrame)},
        {0x0066def0, Fn(OM_AddFrame)},     {0x00668420, Fn(OS_Ctor)},          {0x007dc800, Fn(O_CloneTree)},
        {0x007e53c2, Fn(O_AlignedMalloc)}, {0x0066b410, Fn(OM_PlayClick)},     {0x0066aa80, Fn(O_CursorRelease)},
    };
    for (const S_Redirect &r : redirects)
        RedirectOriginal(r.at, r.to);
}

}  // namespace H

// ---- the port's base ----
C_TestScreen::C_TestScreen(I3D_scene *scene, I3D_frame *frame) : C_Screen(scene, frame) { H::ScreenMade(this, scene, frame); }
bool C_TestScreen::Build(const S_ScreenDesc *desc) { return H::ScreenBuild(this, desc); }
bool C_TestScreen::HandleMessages(std::vector<S_ControlMessage> &messages) { return H::ScreenMessages(this, messages); }
std::deque<C_Screen *> g_menuScreens;
#ifndef MENU_HINT_RESET                                 // (a part's own)
void S_MenuHint::Reset() {}
#endif
C_MenuState::C_MenuState() {}
C_MenuState::~C_MenuState() {}
bool C_MenuState::Start(void *) { return false; }
bool C_MenuState::Stop() { return false; }
bool C_MenuState::HandleInput(float *, float *) { return false; }
void C_MenuState::Update(int) {}
void C_MenuState::Render() {}
void C_MenuState::DrawScreens() {}
void C_MenuState::HandleMessage(S_ControlMessage *message) { H::MenuMessage(message); }
C_Control *C_MenuState::FindControl(uint32_t id) { return static_cast<C_Control *>(H::FoundControl(id)); }
void C_MenuState::ShowMessage(int kind, const C_str &text, uint32_t yes, uint32_t no) { H::MenuShowText(kind, text, yes, no); }
void C_MenuState::ShowMessageId(int kind, uint32_t text, uint32_t yes, uint32_t no) { H::MenuShow(kind, text, yes, no); }
void C_MenuState::CloseMessage() { H::Log("CloseMessage"); }
void C_MenuState::PlayClick() { H::OM_PlayClick(this); }
I3D_frame *C_MenuState::CloneVisual(const C_str &name, I3D_frame *parent, I3D_frame *source)
{
    return static_cast<I3D_frame *>(H::MenuFrame("CloneVisual", name, parent, source));
}
I3D_frame *C_MenuState::CloneFrame(const C_str &name, I3D_frame *parent, I3D_frame *source)
{
    return static_cast<I3D_frame *>(H::MenuFrame("CloneFrame", name, parent, source));
}
I3D_frame *C_MenuState::AddFrame(const C_str &name, int type, I3D_frame *parent, const S_vector &pos)
{
    return static_cast<I3D_frame *>(H::MenuAddFrame(name, type, parent, pos));
}
I3D_frame *C_MenuState::LoadModel(const char *name, const char *file) { return static_cast<I3D_frame *>(H::MenuLoadModel(name, file)); }
bool CloneFrameTree(I3D_frame *&copy, I3D_frame *source, I3D_frame *parent) { return H::CloneTree(&copy, source, parent); }

// (What screen.cpp and control.cpp name besides: not called.)
#ifndef HD2_DEDICATED   // (the server review's mode: the server has no cursor; cursor.h's inline constants)
C_Cursor *C_Cursor::Acquire(I3D_scene *) { return nullptr; }
void C_Cursor::Release() { H::O_CursorRelease(this); }
bool C_Cursor::IsButtonDown(uint32_t) const { return false; }
void C_Cursor::GetPosition(S_vector *position) const
{
    if (H::g_cursorGiven)
        *position = *H::g_cursorGiven;
}
int C_Cursor::GetStillTime() const { return 0; }
#endif
bool C_Control::CreateChild(I3D_frame *, I3D_frame *, const S_ControlDesc *) { return false; }
#define GROUP_UNUSED(NAME) \
    int C_ControlGroup::NAME(int) { return 0; }
GROUP_UNUSED(OnEnter) GROUP_UNUSED(OnLeave) GROUP_UNUSED(OnClick) GROUP_UNUSED(OnInput02) GROUP_UNUSED(OnInput05) GROUP_UNUSED(OnRelease)
GROUP_UNUSED(OnPress) GROUP_UNUSED(OnInput08) GROUP_UNUSED(OnInput09) GROUP_UNUSED(OnInput0A) GROUP_UNUSED(OnKeyClick) GROUP_UNUSED(OnInput13)
int C_ControlGroup::OnWheel(int, int) { return 0; }
void C_ControlGroup::Tick(int) {}
bool C_ControlGroup::Unknown20(int) { return false; }
bool C_ControlGroup::Create(I3D_frame *, I3D_frame *, const S_ControlDesc *) { return false; }
bool C_ControlGroup::HandleMessage(S_ControlMessage *) { return false; }
C_TextControl::C_TextControl(I3D_scene *scene, uint32_t id, C_Control *parent) : C_Control(scene, id, parent) {}
C_TextControl::~C_TextControl() {}
void C_TextControl::Refresh() {}
bool C_TextControl::Create(I3D_frame *, I3D_frame *, const S_ControlDesc *) { return false; }
bool C_TextControl::HandleMessage(S_ControlMessage *) { return false; }
void C_TextControl::SetInactive(bool) {}
C_TitleControl::C_TitleControl(I3D_scene *scene, uint32_t id, C_Control *parent) : C_TextControl(scene, id, parent) {}
bool C_TitleControl::Create(I3D_frame *, I3D_frame *, const S_ControlDesc *) { return false; }
