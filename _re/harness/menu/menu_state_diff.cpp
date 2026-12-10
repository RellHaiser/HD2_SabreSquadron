// The menu states' base (game/menu_state.cpp: C_MenuState, the hint, the typed characters; game_state.cpp: C_GameState)
// against the original executable's (0x0066b010 .. 0x0066e4a0, 0x0067ecf0 .. 0x0067f080). Both sources are compiled into
// this file over menu_kit.inc; control.cpp is linked, the original's control base and posted messages are its own. The
// screens, the message box, the controls, the cursor, the engine (scene, camera, light, sound, models), the caches, the
// sound module, the text box, the profile and the menus' own virtual functions are the test's on both sides, logged.
//
// Each round: a menu made, started (with a campaign screen, 0, -1 or -2), steps, stopped, deleted. The steps: a message
// handled or posted, the updates (the queue, the cursor's input, the ticks), the keys and typed characters, the drawing
// and the scene's callback, the frames, the message box, the hint, the state's functions, fields set. After each step:
// the answer, the calls, the queues, the stack and the fields. First of all: the base state's functions.
//
// Not given (the original crashes or reads past its lists): a target or a screen past the screens, a popup or the message
// box over an empty stack, no control to edit, 0x3FF typed characters, the popup drawn or a frame picked without a screen.
// build_menu_state_diff.bat; HD2_PROFILE_ROUNDS (1,500; HD2_PROFILE_QUICK: 300), HD2_PROFILE_SEED, HD2_INTERFACE_SHOW (a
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
#include <new>
#include <random>
#include <string>
#include <vector>

#define protected public
#define private public
#include "game/resource_cache.h"
template <> HRESULT C_ResourceCache<I3D_model>::OpenInto(I3D_model *, const char *, uint32_t, void *, void *, int);
template <> HRESULT C_ResourceCache<I3D_sound>::OpenInto(I3D_sound *, const char *, uint32_t, void *, void *, int);
#include "game/menu_state.cpp"
#include "game/game_state.cpp"
#undef private
#undef protected

#include "original_exe.h"

#define INTERFACE_FRAMES 64
#include "../interface/interface_kit.inc"
#include "../profile/profile_kit.inc"
#include "menu_kit.inc"

namespace H {

// ---- the engine's objects: the arena's frames, a table per type ----
enum { SECTOR = 12, MESH = 13, POOL = 14 };             // (0 .. 11: the screens' frames)
int g_nextFrame;
enum { VT_FRAME, VT_SCENE, VT_CAMERA, VT_LIGHT, VT_SOUND, VT_SECTOR, VT_MESH, VT_COUNT };
void *g_vts[VT_COUNT][96];
bool g_playing, g_soundReady;
int g_modelFails, g_modelsOpened;                       // (a bit per model opened)
int g_screenW, g_screenH, g_viewport[4];
const void *g_failed;                                   // the model that did not load (the port alone releases it)
std::string StrText(const char *s) { return s ? "'" + std::string(s) + "'" : "null"; }
// A slot whose arguments are words or frames.
template <int VT, int SLOT> void __stdcall F_0(void *f) { Log("%s v%d %x", Name(f).c_str(), VT, SLOT); }
template <int VT, int SLOT> void __stdcall F_1(void *f, uintptr_t a) { Log("%s v%d %x %s", Name(f).c_str(), VT, SLOT, Word(a).c_str()); }
template <int VT, int SLOT> void __stdcall F_2(void *f, uintptr_t a, uintptr_t b)
{
    Log("%s v%d %x %s %s", Name(f).c_str(), VT, SLOT, Word(a).c_str(), Word(b).c_str());
}
uint32_t __stdcall F_ReleaseAny(void *f)
{
    if (f != g_failed)
        Log("%s Release", Name(f).c_str());
    return 0;
}
void __stdcall F_SetName(void *f, const char *name) { Log("%s SetName %s", Name(f).c_str(), StrText(name).c_str()); }
void __stdcall F_Viewport(void *f, int l, int t, int r, int b) { Log("%s SetViewport %d %d %d %d", Name(f).c_str(), l, t, r, b); }
void __stdcall F_Ambient(void *f, const S_vector &c) { Log("%s SetAmbientColor %s", Name(f).c_str(), VecText(c).c_str()); }
bool __stdcall F_IsPlaying(void *f, int a)
{
    Log("%s IsPlaying %d -> %d", Name(f).c_str(), a, g_playing);
    return g_playing;
}
using T_Callback = int(__stdcall *)(int, int, int);
T_Callback g_callback;
void *__stdcall F_SetCallback(void *f, void *callback, uint32_t flags)
{
    Log("%s SetRenderCallback %s %u", Name(f).c_str(), Word(reinterpret_cast<uintptr_t>(callback)).c_str(), flags);
    g_callback = reinterpret_cast<T_Callback>(callback);
    return nullptr;
}
int g_hitFrame;
I3D_frame *__stdcall F_Intersect(void *f, const S_vector &from, const S_vector &dir, I3D_frame *under, void *info, uint32_t flags, uint32_t a, uint32_t b,
                                 uint32_t c)
{
    Log("%s IntersectFrame %s %s %s %d %x %x %x %x", Name(f).c_str(), VecText(from).c_str(), VecText(dir).c_str(), Name(under).c_str(), info != nullptr, flags,
        a, b, c);
    return g_hitFrame < 0 ? nullptr : FrameAt(g_hitFrame);
}
I3D_frame *NewFrame(int type)
{
    const int i = g_nextFrame;
    g_nextFrame = i + 1 < FRAMES ? i + 1 : POOL + 8;    // (the scene and its own kept)
    I3D_frame *f = FrameAt(i);
    const int vt = type == FRAME_SCENE    ? VT_SCENE
                   : type == FRAME_CAMERA ? VT_CAMERA
                   : type == FRAME_LIGHT  ? VT_LIGHT
                   : type == FRAME_SOUND  ? VT_SOUND
                                          : VT_FRAME;
    Ref<void **>(f, 0) = g_vts[vt];
    Ref<void *>(f, 0x1E0) = FrameAt(MESH);
    if (type == FRAME_SCENE) {
        auto *const scene = f;
        Ref<void *>(scene, 0x1F8) = FrameAt(SECTOR);
        std::memcpy(&Ref<int>(scene, 0x244), g_viewport, sizeof g_viewport);
    }
    return f;
}
void *__stdcall D_CreateFrame(void *, int type)
{
    I3D_frame *f = NewFrame(type);
    Log("driver CreateFrame %d -> %s", type, Name(f).c_str());
    return f;
}
uint32_t g_states[32];
void __stdcall D_Set(void *, int state, uint32_t value)
{
    Log("driver SetState %d %x", state, value);
    g_states[state & 31] = value;
}
uint32_t __stdcall D_Get(void *, int state)
{
    Log("driver GetState %d", state);
    return g_states[state & 31];
}
HRESULT OpenModel(const void *object, const char *file, uint32_t flags, const void *callback, const void *context, int unused)
{
    const bool fails = g_modelFails >> g_modelsOpened++ & 1;
    Log("model OpenInto %s %s %x %d %d %d -> %d", Name(object).c_str(), file, flags, callback != nullptr, context != nullptr, unused, fails);
    g_failed = fails ? object : nullptr;
    return fails ? 1 : 0;
}
HRESULT OpenSound(const void *object, const char *file, uint32_t flags, const void *callback, const void *context, int unused)
{
    Log("sound OpenInto %s %s %x %d %d %d", Name(object).c_str(), file, flags, callback != nullptr, context != nullptr, unused);
    return 0;
}
HRESULT TC O_OpenModel(void *, void *o, const char *file, uint32_t flags, void *cb, void *ctx, int u) { return OpenModel(o, file, flags, cb, ctx, u); }
HRESULT TC O_OpenSound(void *, void *o, const char *file, uint32_t flags, void *cb, void *ctx, int u) { return OpenSound(o, file, flags, cb, ctx, u); }
bool __stdcall S_Initialized(void *)
{
    Log("sound driver IsInitialized");
    return g_soundReady;
}
void *g_sndVt[16];
S_Fake g_sndDriver{g_sndVt};
void *__cdecl O_SndDriver() { return &g_sndDriver; }
bool CloneTree(I3D_frame **copy, I3D_frame *source, I3D_frame *parent)
{
    Log("CloneFrameTree %s %s %s", Name(*copy).c_str(), Name(source).c_str(), Name(parent).c_str());
    *copy = NewFrame(FRAME_VISUAL);
    return true;
}
bool __fastcall O_CloneTree(I3D_frame **copy, I3D_frame *source, I3D_frame *parent) { return CloneTree(copy, source, parent); }
void __fastcall O_ReleaseTree(I3D_frame *f) { Log("ReleaseFrameTree %s", Name(f).c_str()); }

// ---- the keyboard ----
struct S_Keys {
    int pressed;
    bool shift, ctrl, alt, down;                        // down: IsKeyDown's answer
    std::string typed;
} g_keys;
size_t g_nextChar;
int __stdcall G_ScrnX(void *) { return g_screenW; }
int __stdcall G_ScrnY(void *) { return g_screenH; }
int __stdcall G_AsciiKey(void *) { return g_keys.pressed; }
uint32_t __stdcall G_ReadChar(void *) { return g_nextChar < g_keys.typed.size() ? uint8_t(g_keys.typed[g_nextChar++]) : 0; }
bool __stdcall G_KeyDown(void *, int key)
{
    Log("IsKeyDown %x", key);
    return g_keys.down;
}
bool __stdcall G_Shift(void *) { return g_keys.shift; }
bool __stdcall G_Ctrl(void *) { return g_keys.ctrl; }
bool __stdcall G_Alt(void *) { return g_keys.alt; }
C_str *__cdecl O_Fstr(C_str *out, const char *, ...) { return new (out) C_str(); }

// ---- the cursor (one block for both sides; the port's layout is the original's) ----
alignas(8) uint8_t g_cursorBlock[0x54];
#ifndef HD2_DEDICATED   // (the server review's mode: the server has no cursor; cursor.h's inline constants)
static_assert(sizeof(C_Cursor) == 0x54 && offsetof(C_Cursor, m_clicked) == 0x49 && offsetof(C_Cursor, m_wheel) == 0x1C, "the cursor's layout");
#endif
struct S_CursorState {
    bool updated, moved, pressed, released, down, clicked, doubleClicked;
    float wheel;
    uint32_t picked[2];
    S_vector pos;
} g_cursor;
int g_picks;
void *__fastcall O_Acquire(void *scene)
{
    Log("cursor Acquire %s", Name(scene).c_str());
    return g_cursorBlock;
}
void __fastcall O_CursorRelease(void *c) { Log("cursor %d Release", c == g_cursorBlock); }
void __fastcall O_CursorDraw(const void *c) { Log("cursor %d Draw", c == g_cursorBlock); }
bool TC O_CursorUpdate(void *, int time)
{
    Log("cursor Update %d", time);
    return g_cursor.updated;
}
uint32_t TC O_CursorPick(void *, void *scene, void *frame)
{
    Log("cursor Pick %s %s", Name(scene).c_str(), Name(frame).c_str());
    return g_cursor.picked[g_picks++ & 1];
}
bool TC O_ButtonDown(const void *, uint32_t b)
{
    Log("cursor IsButtonDown %u", b);
    return g_cursor.down;
}
bool TC O_Pressed(const void *, uint32_t b)
{
    Log("cursor IsPressed %u", b);
    return g_cursor.pressed;
}
bool TC O_Released(const void *, uint32_t b)
{
    Log("cursor IsReleased %u", b);
    return g_cursor.released;
}
void TC O_Position(const void *, S_vector *pos) { *pos = g_cursor.pos; }
bool __fastcall O_Moved(const void *) { return g_cursor.moved; }

// ---- the sound module, the profile, the application ----
int g_music;
void TC SM_Update(void *, int time) { Log("sound Update %d", time); }
void TC SM_StopAll(void *, bool tables, bool keep) { Log("sound StopAll %d %d", tables, keep); }
void TC SM_SetMusic(void *, int track, int position) { Log("sound SetBackgroundMusic %d %d", track, position); }
void TC SM_Crossfade(void *, int track, int time, int position) { Log("sound CrossfadeMusic %d %d %d", track, time, position); }
int TC SM_GetMusic(void *) { return g_music; }
void TC SM_Other(void *) { Log("sound module's other slot"); }
void *g_soundVt[48], *g_portSoundVt[48];                // (the port's module: its one virtual function called is Update)
S_Fake g_soundModule{g_soundVt};
alignas(16) uint8_t g_portSoundModule[sizeof(C_SoundModule)];
void *__cdecl O_SoundModule() { return &g_soundModule; }
int g_player, g_diary;
void *__fastcall O_GetDiary(void *player)
{
    Log("GetDiary %d", player == &g_player);
    return &g_diary;
}
void TC O_DiaryAdd(void *diary, int text) { Log("diary %d AddText %d", diary == &g_diary, text); }
void __fastcall O_ResetGame(void *) { Log("ResetGame"); }
void __fastcall O_Polling(int on) { Log("SetKeyboardPolling %d", on & 0xFF); }

// ---- the hint's text box ----
void *TC OB_Ctor(void *box)
{
    std::memset(box, 0, 0x9C);
    Ref<uint32_t>(box, 0) = 0x00810458;
    return box;
}
void TC OB_Nothing(void *) {}
void __fastcall OB_Fonts(void *) {}
void TC OB_Clear(void *) { Log("box Clear"); }
bool TC OB_SetText(void *, const C_str &text, uint8_t style, int index)
{
    g_log.push_back("box SetText " + Quote(text) + " " + std::to_string(style) + " " + std::to_string(index));
    return true;
}
void TC OB_AttachTo(void *, const void *scene, const void *visual) { Log("box AttachTo %s %s", Name(scene).c_str(), Name(visual).c_str()); }
void TC OB_Render(void *) { Log("box Render"); }

// ---- the controls (c0 .. c4), the message box (c5, when its model loads), the screens ----
enum { CONTROLS = 5 };
void *g_controls[CONTROLS];
const uint32_t CONTROL_IDS[CONTROLS] = {0x4100000, 0x4200000, 0x8100000, 0, 0xC300000};
void NewScreen(const void *s, const void *scene, const void *frame)
{
    g_fakes[g_side].push_back(s);
    Log("c%d new screen %s %s", FakeIndex(s), Name(scene).c_str(), Name(frame).c_str());
}
bool FakePopup(const void *s)
{
    const bool answer = Answer() & 1;
    Log("c%d HasPopup -> %d", FakeIndex(s), answer);
    return answer;
}
template <class D> bool FakeBuild(const void *s, const D *desc)
{
    const bool answer = Answer() > 25;
    Log("c%d Build -> %d", FakeIndex(s), answer);
    LogScreenDesc(*desc);
    return answer;
}
void ShowText(const void *s, int kind, const C_str &text, uint32_t yes, uint32_t no)
{
    g_log.push_back("c" + std::to_string(FakeIndex(s)) + " ShowText " + std::to_string(kind) + " " + Quote(text) + " " + HexWord(yes) + " " + HexWord(no));
}
void ShowTextId(const void *s, int kind, uint32_t text, uint32_t yes, uint32_t no) { Log("c%d ShowTextId %d %u %x %x", FakeIndex(s), kind, text, yes, no); }
void TC OS_Hide(void *s) { FakeVoid(s, "Hide", 0); }
void TC OS_Open(void *s, int id) { FakeVoid(s, "Open", id); }
bool TC OS_HasPopup(void *s) { return FakePopup(s); }
bool TC OS_Build(void *s, const S_OScreenDesc *desc) { return FakeBuild(s, desc); }
void TC OS_ShowText(void *s, int kind, const C_str &text, uint32_t yes, uint32_t no) { ShowText(s, kind, text, yes, no); }
void TC OS_ShowTextId(void *s, int kind, uint32_t text, uint32_t yes, uint32_t no) { ShowTextId(s, kind, text, yes, no); }
void __fastcall OS_Close(void *s) { Log("c%d Close", FakeIndex(s)); }
void *TC OS_Ctor(void *s, void *scene, void *frame)
{
    std::memset(s, 0, 0x84);
    Ref<void *>(s, 0x74) = frame;
    NewScreen(s, scene, frame);
    return s;
}
class C_FakeScreen : public C_Screen {
public:
    using C_Screen::C_Screen;
    void Refresh() override { FakeVoid(this, "Refresh", 0); }
    bool HasPopup() const override { return FakePopup(this); }
};
void *g_screenVt[64], *g_controlVt[64];

// ---- the menu: its own functions ----
void *g_menu;                                           // the side's
C_MenuState *PortMenu() { return static_cast<C_MenuState *>(g_menu); }
int g_screenCount;
uint32_t g_screenIds[16];
bool MenuBuildScreens()
{
    Log("menu BuildScreens");
    I3D_scene *scene = g_side ? PortMenu()->m_scene : Ref<I3D_scene *>(g_menu, 0x30);
    if (g_side) {
        for (int k = 0; k < g_screenCount; ++k) {
            auto *s = new C_FakeScreen(scene, FrameAt(k));
            s->m_id = g_screenIds[k];
            PortMenu()->m_screens.push_back(s);
        }
        return true;
    }
    S_OVec<void *> &list = Ref<S_OVec<void *>>(g_menu, 0x140);
    const size_t had = list.Size();
    auto **all = static_cast<void **>(std::calloc(had + size_t(g_screenCount), 4));
    for (size_t k = 0; k < had; ++k)
        all[k] = list.first[k];
    std::free(list.first);
    list.first = all;
    list.last = list.end = all + had + g_screenCount;
    for (int k = 0; k < g_screenCount; ++k) {
        auto *s = static_cast<uint8_t *>(std::calloc(1, 0x90));
        OS_Ctor(s, scene, FrameAt(k));
        Ref<void *>(s, 0) = g_screenVt;
        Ref<uint32_t>(s, 0x60) = g_screenIds[k];
        all[had + size_t(k)] = s;
    }
    return true;
}
size_t ScreenTotal() { return g_side ? PortMenu()->m_screens.size() : Ref<S_OVec<void *>>(g_menu, 0x140).Size(); }
bool MenuRender()
{
    const bool answer = Answer() < 40;
    Log("menu OnRender -> %d", answer);
    return answer;
}
bool MenuInput(const float *held, const float *pressed)
{
    Log("menu OnInput %d %d", held != nullptr, pressed != nullptr);
    return Answer() & 1;
}
bool MenuStart(const void *arg)
{
    Log("menu OnStart %s", Word(reinterpret_cast<uintptr_t>(arg)).c_str());
    return Answer() & 1;
}
bool MenuDraw()
{
    Log("menu OnDrawScreens");
    return Answer() & 1;
}
class C_TestMenu : public C_MenuState {
public:
    void OnMessage(S_ControlMessage *m) override { LogMessage("menu OnMessage", *m); }
    bool BuildScreens() override { return MenuBuildScreens(); }
    void OnStop() override { Log("menu OnStop"); }
    bool OnStart(void *arg) override { return MenuStart(arg); }
    bool OnInput(float *held, float *pressed) override { return MenuInput(held, pressed); }
    void OnUpdate(int time) override { Log("menu OnUpdate %d", time); }
    void OnTick(int time) override { Log("menu OnTick %d", time); }
    bool OnRender() override { return MenuRender(); }
    bool OnDrawScreens() override { return MenuDraw(); }
};
void TC OM_Message(void *, S_ControlMessage *m) { LogMessage("menu OnMessage", *m); }
bool TC OM_Build(void *) { return MenuBuildScreens(); }
void TC OM_Stop(void *) { Log("menu OnStop"); }
bool TC OM_Start(void *, void *arg) { return MenuStart(arg); }
bool TC OM_Input(void *, float *held, float *pressed) { return MenuInput(held, pressed); }
void TC OM_Update(void *, int time) { Log("menu OnUpdate %d", time); }
void TC OM_Tick(void *, int time) { Log("menu OnTick %d", time); }
bool TC OM_Render(void *) { return MenuRender(); }
bool TC OM_Draw(void *) { return MenuDraw(); }
void *g_menuVt[32];
alignas(16) uint8_t g_menuBlock[0x1B0];
int g_menuFrees;
void __cdecl O_AlignedFree(void *p) { g_menuFrees += p == g_menuBlock; }

const void *g_campaign;
std::string PartName(const void *p)
{
    if (p == g_campaign)
        return "campaign";
    const int i = FakeIndex(p);
    return i < 0 ? "" : "c" + std::to_string(i);
}

// ---- what is compared after a step ----
struct S_PtrDeque {                                     // (MSVC 6's of pointers: blocks of 1,024)
    uint32_t allocator;
    void **first, **last, **next, ***map;
    void **lastFirst, **lastLast, **lastNext, ***lastMap;
    void ***blocks;
    uint32_t mapSize, size;
};
size_t StackSize() { return g_side ? g_menuScreens.size() : OriginalAt<S_PtrDeque *>(0x008ae5c4)->size; }
std::vector<S_ControlMessage> Queue(bool deferred)
{
    if (g_side == 0)
        return DequeMessages(deferred ? 0x008ae55c : 0x008ae590);
    const auto &q = deferred ? g_deferredMessages : g_controlMessages;
    return std::vector<S_ControlMessage>(q.begin(), q.end());
}
template <class T> void LogList(const char *what, const std::vector<T> *p, uint32_t at)
{
    std::string text = what;
    const S_OVec<void *> &o = Ref<S_OVec<void *>>(g_menu, at);
    const size_t n = g_side ? p->size() : o.Size();
    for (size_t k = 0; k < n; ++k)
        text += " " + Name(g_side ? static_cast<const void *>((*p)[k]) : o.first[k]);
    g_log.push_back(text);
}
void Snap()
{
    for (const S_ControlMessage &m : Queue(false))
        LogMessage("queue", m);
    for (const S_ControlMessage &m : Queue(true))
        LogMessage("deferred", m);
    const bool o = g_side == 0;
    const void *m = g_menu;
    const C_MenuState *p = PortMenu();
    std::string stack = "stack";
    if (o) {
        const S_PtrDeque &d = *OriginalAt<S_PtrDeque *>(0x008ae5c4);
        void **at = d.next, **last = d.last, ***map = d.map;
        for (uint32_t k = 0; k < d.size; ++k, ++at) {
            if (at == last) {
                at = *++map;
                last = at + 1024;
            }
            stack += " " + Name(*at);
        }
    } else {
        for (const C_Screen *s : g_menuScreens)
            stack += " " + Name(s);
    }
    g_log.push_back(stack);
#define V(TYPE, OFF, FIELD) (o ? Ref<TYPE>(m, OFF) : TYPE(p->FIELD))
    Log("menu state %d pending %d hovered %x timing %d time %d 1c %d mode %d lock %d 28 %d drag %d off %d", V(int, 4, m_state), V(int, 8, m_pendingState),
        V(uint32_t, 0xC, m_hoveredId), V(bool, 0x14, m_timing), V(int, 0x18, m_time), V(int, 0x1C, m_unknown1C), V(int, 0x20, m_mode),
        V(int, 0x24, m_inputLock), V(int, 0x28, m_unknown28), V(bool, 0x2C, m_dragging), V(bool, 0x2D, m_keyboardOff));
#define N(OFF, FIELD) Name(o ? Ref<void *>(m, OFF) : static_cast<const void *>(p->FIELD)).c_str()
    Log("editing %s scene %s camera %s light %s click %s under %s popup %s box %s", N(0x10, m_editing), N(0x30, m_scene), N(0x34, m_camera), N(0x38, m_light),
        N(0x3C, m_clickSound), N(0xF8, m_underPopup), N(0xFC, m_popup), N(0x100, m_messageBox));
    Log("hint %d %d %d on %d text %d frame %s arg %s cursor %d self %d off %d", V(int, 0x40, m_hint.m_unknown00), V(int, 0x44, m_hint.m_unknown04),
        V(int, 0x48, m_hint.m_unknown08), V(bool, 0x4C, m_hint.m_on), V(bool, 0x4D, m_hint.m_hasText), N(0xEC, m_hint.m_frame),
        Word(reinterpret_cast<uintptr_t>(o ? Ref<void *>(m, 0xF0) : p->m_startArg)).c_str(), (o ? Ref<void *>(m, 0xF4) : p->m_cursor) == g_cursorBlock,
        (o ? *OriginalAt<void **>(0x008ae5f8) : static_cast<void *>(g_menuState)) == m, Ref<bool>(g_cursorBlock, 0x48));
#undef N
#undef V
    LogList("models", &p->m_models, 0x104);
    LogList("frames", &p->m_frames, 0x118);
    LogList("ticked", &p->m_tickedControls, 0x12C);
    LogList("screens", &p->m_screens, 0x140);
}

// ---- the steps ----
enum { OP_MESSAGE, OP_POST, OP_UPDATE, OP_INPUT, OP_RENDER, OP_CALLBACK, OP_PICK, OP_CLONE_VISUAL, OP_CLONE, OP_ADD_FRAME, OP_FIND, OP_SHOW, OP_SHOW_ID,
       OP_CLOSE, OP_CLICK, OP_STATE, OP_HINT, OP_FIELD, OP_TICK, OP_TYPED, OP_COUNT };
const int WEIGHTS[OP_COUNT] = {30, 12, 30, 25, 8, 6, 2, 2, 2, 2, 3, 2, 2, 1, 2, 4, 5, 8, 1, 2};
int g_opCounts[OP_COUNT];
struct S_Op {
    int kind, a, b, c;
    uint32_t value;
    S_ControlMessage message;
    int object;                                         // value2: 0 .. 4 a control, 5 a frame of the menu's, 6 another, -1 none
    S_Keys keys;
    S_CursorState cursor;
    bool playing;
    S_vector pos;
};
uint32_t AnId() { return P(0.6) ? CONTROL_IDS[I(0, CONTROLS - 1)] : P(0.3) ? 0 : U32(); }
bool g_manyTicked;                                      // (a round of ticked controls added and removed)
S_Op RandomOp()
{
    S_Op op{};
    int all = 0;
    for (int w : WEIGHTS)
        all += w;
    int at = I(0, all - 1);
    while (at >= WEIGHTS[op.kind])
        at -= WEIGHTS[op.kind++];
    op.a = I(0, 99);
    op.b = I(0, 99);
    op.c = I(0, 99);
    op.value = U32();
    op.pos = S_vector(F(-1, 1), F(-1, 1), F(-1, 1));
    op.playing = P(0.4);
    S_ControlMessage &m = op.message;
    static const uint32_t codes[] = {MENU_MSG_OPEN_SCREEN,      MENU_MSG_OPEN_SCREEN,       MENU_MSG_OPEN_SCREEN,        MENU_MSG_OPEN_SCREEN,
                                     MENU_MSG_OPEN_POPUP,       MENU_MSG_OPEN_POPUP,        MENU_MSG_OPEN_POPUP,         MENU_MSG_BACK,
                                     MENU_MSG_BACK,             MENU_MSG_BACK,              MENU_MSG_QUIT,               MENU_MSG_CLOSE_POPUP,
                                     MENU_MSG_PREVIOUS,         MENU_MSG_NEXT,              MENU_MSG_MAIN_MENU,          MENU_MSG_RESET_GAME,
                                     MENU_MSG_RELEASE_FRAME,    MENU_MSG_ADD_TICKED,        MENU_MSG_ADD_TICKED,         MENU_MSG_REMOVE_TICKED,
                                     MENU_MSG_KEYBOARD_OFF,     MENU_MSG_ESCAPE,            MENU_MSG_SECRET_KEY,         CONTROL_MSG_NOTIFY,
                                     CONTROL_MSG_NOTIFY,        MENU_MSG_MESSAGE_BOX_SHOWN, MENU_MSG_MESSAGE_BOX_SHOWN,  MENU_MSG_MESSAGE_BOX_CLOSED,
                                     MENU_MSG_MESSAGE_BOX_CLOSED, CONTROL_MSG_START_EDITING, CONTROL_MSG_START_EDITING,  CONTROL_MSG_STOP_EDITING,
                                     0x2000006,                 0x2000033,                  0x1000007};
    m.id = !g_manyTicked || P(0.4) ? Pick(codes) : P(0.65) ? MENU_MSG_ADD_TICKED : MENU_MSG_REMOVE_TICKED;
    if (P(0.3))
        m.id |= U32() & 0x0C0FF000;                     // (bits the menu does not look at)
    if (P(0.12))
        m.id |= MENU_MSG_DEFER | (P(0.2) ? MENU_MSG_DEFERRED : 0);
    else if (P(0.12))
        m.id = MENU_MSG_DEFERRED | (U32() & 0x3000FFF);
    m.target = P(0.12) ? uint32_t(I(0, g_screenCount - 1)) << 26 | (U32() & 0x3FFFFFF) : 0;
    const uint32_t code = m.id & CONTROL_MSG_MASK;
    m.value = P(0.3) ? QUIT_SCREEN << 26 | uint32_t(I(0, 3)) << 20 : uint32_t(I(0, g_screenCount - 1));
    if (code == MENU_MSG_OPEN_POPUP || (code == MENU_MSG_OPEN_SCREEN && P(0.9)))
        m.value = uint32_t(I(0, g_screenCount - 1));
    else if (code == MENU_MSG_OPEN_SCREEN)
        m.value = uint32_t(g_screenCount) + 2 + (U32() & 0xFF);   // (past the screens by more than one: none opened)
    else if (code == MENU_MSG_KEYBOARD_OFF)
        m.value = P(0.6) ? 0 : U32();
    else if (code == CONTROL_MSG_NOTIFY)
        m.value = P(0.45) ? CONTROL_NOTIFY_05 : P(0.8) ? CONTROL_NOTIFY_LEAVE : U32();
    op.object = P(0.75) ? I(0, CONTROLS - 1) : I(-1, 6);
    if (code == MENU_MSG_RELEASE_FRAME)
        op.object = P(0.8) ? 5 : 6;
    if (code == MENU_MSG_ADD_TICKED && op.object >= CONTROLS)
        op.object = -1;
    if (code == CONTROL_MSG_START_EDITING)
        op.object = I(0, CONTROLS - 1);
    m.value3 = U32();
    m.text = C_str(P(0.5) ? "a text" : "");
    static const int keys[] = {KEY_ESCAPE, KEY_N, 0x1C, 0x100, 0x101};
    S_Keys &k = op.keys;
    k.pressed = P(0.45) ? 0 : P(0.5) ? Pick(keys) : int(U32());
    k.shift = P(0.4);
    k.ctrl = P(0.4);
    k.alt = P(0.4);
    if (k.pressed == KEY_N && P(0.5))
        k.shift = k.ctrl = k.alt = true;
    k.down = P(0.5);
    if (P(0.5))
        for (int n = P(0.02) ? I(1021, 1022) : I(1, 5); n > 0; --n)
            k.typed += char(I(1, 255));
    S_CursorState &c = op.cursor;
    c.updated = P(0.8);
    c.moved = P(0.6);
    c.pressed = P(0.35);
    c.released = P(0.35);
    c.down = P(0.5);
    c.clicked = P(0.4);
    c.doubleClicked = P(0.2);
    c.wheel = P(0.5) ? 0.0f : P(0.7) ? F(-3, 3) : P(0.5) ? 120.0f : -120.0f;
    c.picked[0] = AnId();
    c.picked[1] = AnId();
    c.pos = S_vector(F(0, 1), F(-0.75f, 0), -1.0f);
    return op;
}
// A queue the original would crash on: a popup or the box over a stack that is or may become empty.
bool Risky(const std::vector<S_ControlMessage> &all, const std::vector<S_ControlMessage> &kept)
{
    int opens = 0, closes = 0, back = 0;
    bool posts = false;
    const auto count = [&](uint32_t id) {
        const uint32_t code = id & CONTROL_MSG_MASK;
        opens += code == MENU_MSG_OPEN_POPUP || code == MENU_MSG_MESSAGE_BOX_SHOWN;
        back += code == MENU_MSG_BACK;
        closes += code == MENU_MSG_BACK || code == MENU_MSG_CLOSE_POPUP || code == MENU_MSG_PREVIOUS || code == MENU_MSG_NEXT ||
                  code == MENU_MSG_MESSAGE_BOX_CLOSED;
    };
    for (const S_ControlMessage &m : all) {
        posts |= !(m.id & MENU_MSG_DEFER) && (m.id & MENU_MSG_DEFERRED) && (m.id & MENU_DEFERRED_POST);
        if (m.target == 0)
            count(m.id);
    }
    if (posts)
        for (const S_ControlMessage &m : kept) {
            if (m.target == 0)
                count(m.id);
            if ((m.id & MENU_MSG_DEFERRED) && closes + opens > 0)
                return true;
        }
    if (opens && (closes || StackSize() == 0))
        return true;
    return back && closes > 1;
}
S_ControlMessage MakeMessage(const S_Op &op)
{
    S_ControlMessage m = op.message;
    const void *v = nullptr;
    if (op.object >= 0 && op.object < CONTROLS) {
        v = g_controls[op.object];
    } else if (op.object == 5) {
        const S_OVec<void *> &o = Ref<S_OVec<void *>>(g_menu, 0x118);
        const size_t n = g_side ? PortMenu()->m_frames.size() : o.Size();
        if (n)
            v = g_side ? PortMenu()->m_frames[size_t(op.a) % n] : o.first[size_t(op.a) % n];
    } else if (op.object == 6) {
        v = FrameAt(3);
    }
    m.value2 = reinterpret_cast<uintptr_t>(v);
    return m;
}
template <class R, class... A> R Virtual(int slot, A... args)
{
    void **vt = *static_cast<void ***>(g_menu);
    return reinterpret_cast<R(TC *)(void *, A...)>(vt[slot / 4])(g_menu, args...);
}
template <class T> T &Field(uint32_t off, T &port) { return g_side ? port : Ref<T>(g_menu, off); }

void Run(const S_Op &op)
{
    const bool o = g_side == 0;
    C_MenuState *p = PortMenu();
    g_keys = op.keys;
    g_nextChar = 0;
    g_cursor = op.cursor;
    g_picks = 0;
    g_playing = op.playing;
    g_hitFrame = op.a % 8 - 1;
    Ref<bool>(g_cursorBlock, 0x49) = op.cursor.clicked;
    Ref<bool>(g_cursorBlock, 0x4A) = op.cursor.doubleClicked;
    Ref<float>(g_cursorBlock, 0x1C) = op.cursor.wheel;
    g_opCounts[op.kind] += g_side;
    Log("-- %d", op.kind);
    switch (op.kind) {
    case OP_MESSAGE: {
        S_ControlMessage m = MakeMessage(op);
        if (Risky({m}, {}))
            break;
        LogMessage("HandleMessage", m);
        o ? OThis<void>(0x0066cc50, g_menu, &m) : p->HandleMessage(&m);
        break;
    }
    case OP_POST: {
        const S_ControlMessage m = MakeMessage(op);
        o ? OThis<void>(0x00615a90, OriginalAt<void *>(0x008ae590), &m) : PostControlMessage(m);
        break;
    }
    case OP_UPDATE:
        if (Risky(Queue(false), Queue(true))) {
            Log("dropped");
            TakePosted();
        }
        o ? Virtual<void>(0x14, op.b) : p->Update(op.b);
        break;
    case OP_INPUT: {
        float held[64] = {}, pressed[64] = {};
        pressed[CONTROL_ESCAPE] = op.a & 1 ? 1.0f : 0.0f;
        pressed[CONTROL_ESCAPE - 1] = pressed[CONTROL_ESCAPE + 1] = op.a & 2 ? 1.0f : 0.0f;
        float *h = op.b < 85 ? held : nullptr, *q = op.b < 85 ? pressed : nullptr;
        Log("HandleInput -> %d", o ? int(Virtual<uint8_t>(0x0C, h, q)) : int(p->HandleInput(h, q)));
        break;
    }
    case OP_RENDER:
        if (StackSize() == 0 && (o ? Ref<void *>(g_menu, 0xFC) : p->m_popup))
            break;
        o ? Virtual<void>(0x18) : p->Render();
        break;
    case OP_CALLBACK:
        Log("callback -> %d", g_callback(op.a < 70 ? 2 : op.a % 5, op.b, op.c));
        break;
    case OP_PICK:
        if (StackSize())
            Log("PickFrame -> %s", Name(o ? OThis<void *>(0x0066bb80, g_menu) : p->PickFrame()).c_str());
        break;
    case OP_CLONE_VISUAL:
    case OP_CLONE: {
        const C_str name(op.b < 80 ? "a copy" : "");
        I3D_frame *parent = FrameAt(op.a % 12), *source = FrameAt(op.b % 12);
        const bool visual = op.kind == OP_CLONE_VISUAL;
        const void *copy = o        ? OThis<void *>(visual ? 0x0066dad0 : 0x0066dcf0, g_menu, &name, parent, source)
                           : visual ? p->CloneVisual(name, parent, source)
                                    : p->CloneFrame(name, parent, source);
        Log("copy %s", Name(copy).c_str());
        break;
    }
    case OP_ADD_FRAME: {
        const C_str name(op.b < 80 ? "a frame" : "");
        static const int types[] = {FRAME_DUMMY, FRAME_VISUAL, FRAME_MODEL};
        const int type = types[op.c % 3];
        I3D_frame *parent = FrameAt(op.a % 12);
        const void *f = o ? OThis<void *>(0x0066def0, g_menu, &name, type, parent, &op.pos) : p->AddFrame(name, type, parent, op.pos);
        Log("frame %s", Name(f).c_str());
        break;
    }
    case OP_FIND: {
        const uint32_t id = op.a < 20 ? 0 : op.a < 70 ? g_screenIds[op.b % g_screenCount] : uint32_t(op.b % 20) << 26 | (op.value & 0x3FFFFFF);
        const void *c = o ? OThis<void *>(0x0066da30, g_menu, id) : p->FindControl(id);
        Log("FindControl %x -> %s", id, Name(c).c_str());
        break;
    }
    case OP_SHOW: {
        const C_str text(op.b < 80 ? "a question" : "");
        o ? OThis<void>(0x0066da80, g_menu, op.a, &text, op.value, uint32_t(op.c)) : p->ShowMessage(op.a, text, op.value, uint32_t(op.c));
        break;
    }
    case OP_SHOW_ID:
        o ? OThis<void>(0x0066daa0, g_menu, op.a, uint32_t(op.b), op.value, uint32_t(op.c)) : p->ShowMessageId(op.a, uint32_t(op.b), op.value, uint32_t(op.c));
        break;
    case OP_CLOSE:
        o ? OFast<void>(0x0066dac0, g_menu) : p->CloseMessage();
        break;
    case OP_CLICK:
        o ? OFast<void>(0x0066b410, g_menu) : p->PlayClick();
        break;
    case OP_STATE:
        switch (op.a % 4) {
        case 0: o ? Virtual<void>(0x24, op.b) : p->SetState(op.b); break;
        case 1: o ? Virtual<void>(0x2C, op.b % 5) : p->SetPendingState(op.b % 5); break;
        case 2: o ? Virtual<void>(0x30) : p->CommitPendingState(); break;
        default:
            Log("type %d state %d pending %d", o ? Virtual<int>(0x1C) : p->GetTypeId(), o ? Virtual<int>(0x20) : p->GetState(),
                o ? Virtual<int>(0x28) : p->GetPendingState());
        }
        break;
    case OP_HINT: {
        void *hint = static_cast<uint8_t *>(g_menu) + 0x40;
        const C_str text(op.b < 80 ? "a hint" : "");
        if (op.a < 20) {
            o ? OFast<void>(0x0066e480, hint) : p->m_hint.Reset();
        } else if (op.a < 60) {
            o ? OThis<void>(0x0066e430, hint, &text, op.c) : p->m_hint.SetText(text, uint8_t(op.c));
        } else {
            Field(0x4C, p->m_hint.m_on) = op.a < 90;
            Field(0xEC, p->m_hint.m_frame) = FrameAt(op.b % 12);
            Field(0x40, p->m_hint.m_unknown00) = Field(0x44, p->m_hint.m_unknown04) = Field(0x48, p->m_hint.m_unknown08) = op.c;
        }
        break;
    }
    case OP_FIELD:
        switch (op.a % 7) {
        case 0: Field(0x24, p->m_inputLock) = op.b < 70 ? -1 : op.b % 3; break;
        case 1: Field(0x14, p->m_timing) = op.b & 1; break;
        case 2:
        case 3: {
            // (A screen of the menu's, not the message box: they are made last.)
            const auto &all = g_fakes[g_side];
            void *s = op.b < 25 ? nullptr : const_cast<void *>(all[all.size() - 1 - size_t(op.b % g_screenCount)]);
            if (o)
                Ref<void *>(g_menu, 0xFC) = s;
            else
                p->m_popup = static_cast<C_Screen *>(s);
            break;
        }
        case 4: Field(0x0C, p->m_hoveredId) = op.cursor.picked[0]; break;
        case 5: FrameAt(op.b % g_screenCount)->m_frameFlags ^= 1u; break;
        default: Field(0x2C, p->m_dragging) = op.b & 1;
        }
        break;
    case OP_TICK:
        o ? Virtual<void>(0x10, op.b) : p->Tick(op.b);
        break;
    case OP_TYPED: {
        if (0x0066b680 < kAbsentLimit)     // (the server has no ReadTypedChars: no keyboard)
            break;
        wchar_t out[16];
        for (wchar_t &c : out)
            c = 0x1234;
        const int size = op.a % 14 + 1;
        const bool any = o ? OFast<bool>(0x0066b680, static_cast<void *>(out), size) : ReadTypedChars(out, size);
        g_log.push_back("typed " + std::to_string(any) + " " + Hex(Raw(out, sizeof out)));
        break;
    }
    default:
        break;
    }
}

// ---- a round ----
void MakeControls()
{
    for (int k = 0; k < CONTROLS; ++k) {
        if (g_side) {
            g_controls[k] = new C_Fake<C_Control>(nullptr, CONTROL_IDS[k], nullptr);
        } else {
            g_controls[k] = std::calloc(1, 0x6C);
            Ref<void *>(g_controls[k], 0) = g_controlVt;
            Ref<uint32_t>(g_controls[k], 0x60) = CONTROL_IDS[k];
        }
        g_fakes[g_side].push_back(g_controls[k]);
    }
}
struct S_StartArg {
    int what, kind;                                     // 0 .. 2: none, -1, -2; 3: a campaign screen
    std::vector<int> texts;
};
// The campaign screen (only its kind and its texts are looked at).
void *MakeStartArg(const S_StartArg &a)
{
    g_campaign = nullptr;
    if (a.what < 3)
        return reinterpret_cast<void *>(-a.what);
    alignas(8) static uint8_t block[0x80];
    std::memset(block, 0, sizeof block);
    static std::vector<int> texts;
    texts = a.texts;
    if (g_side) {
        auto *s = reinterpret_cast<C_CampaignScreen *>(block);
        s->m_kind = a.kind;
        std::memcpy(static_cast<void *>(&s->m_diaryTexts), &texts, sizeof texts);   // (a view: never destroyed)
    } else {
        Ref<int>(block, 0x10) = a.kind;
        Ref<int *>(block, 0x2C) = texts.data();
        Ref<int *>(block, 0x30) = Ref<int *>(block, 0x34) = texts.data() + texts.size();
    }
    g_campaign = block;
    return block;
}

void TestMenu(std::vector<std::string> (&logs)[2])
{
    g_screenCount = I(5, 8);
    for (int k = 0; k < g_screenCount; ++k)
        g_screenIds[k] = uint32_t(P(0.15) ? 0 : P(0.6) ? k + 1 : k) << 26 | (P(0.2) ? U32() & 0x3FFFFFF : 0);
    S_StartArg arg{P(0.5) ? 3 : I(0, 2), P(0.9) ? I(1, 6) : Pick({10, 11}), {}};
    for (int n = I(0, 4); n > 0; --n)
        arg.texts.push_back(I(0, 5000));
    static const int tracks[] = {-1, 37, 0, 36, 5};
    g_music = Pick(tracks);
    g_soundReady = P(0.7);
    g_modelFails = P(0.1) ? I(1, 3) : 0;
    g_screenW = P(0.5) ? 1024 : 800;
    g_screenH = P(0.5) ? 768 : 600;
    const int viewport[4] = {P(0.15), P(0.15), P(0.15) ? 640 : g_screenW, P(0.15) ? 480 : g_screenH};
    std::memcpy(g_viewport, viewport, sizeof viewport);
    const uint32_t role = P(0.5) ? 7 : U32() & 15;
    g_gameRole = role;
    *OriginalAt<uint32_t *>(0x00982100) = role;
    const bool unicode = P(0.5);
    uint32_t states[32];
    for (uint32_t &s : states)
        s = P(0.5) ? 0 : P(0.5) ? 1 : U32();
    g_answers.clear();
    for (int k = 0; k < 16; ++k)
        g_answers.push_back(uint8_t(I(0, 255)));
    for (int i = 0; i < FRAMES; ++i) {
        RandomFrame(i);
        Ref<void **>(FrameAt(i), 0) = g_vts[i == SECTOR ? VT_SECTOR : i == MESH ? VT_MESH : VT_FRAME];
    }
    g_arenaStart = g_arena;
    std::vector<S_Op> ops;
    g_manyTicked = P(0.1);
    for (int n = I(5, 50); n > 0; --n)
        ops.push_back(RandomOp());
    if (P(0.9)) {                                       // (a screen first)
        ops[0].kind = OP_MESSAGE;
        ops[0].message.id = MENU_MSG_OPEN_SCREEN;
        ops[0].message.target = 0;
        ops[0].message.value = uint32_t(I(0, g_screenCount - 1));
    }
    const bool stopTwice = P(0.2);
    static S_Arena ends[2];
    for (int side = 0; side < 2; ++side) {
        StartSide(side, {});
        g_arena = g_arenaStart;
        g_nextAnswer = 0;
        g_nextFrame = POOL;
        g_modelsOpened = 0;
        g_failed = nullptr;
        g_callback = nullptr;
        g_fakes[side].clear();
        std::memcpy(g_states, states, sizeof states);
        std::memset(g_cursorBlock, 0, sizeof g_cursorBlock);
        g_gameProfile.m_unicodeFont = unicode;
        g_gameProfile.m_player = reinterpret_cast<C_PlayerProfile *>(&g_player);
        *OriginalAt<bool *>(0x008aea3c) = unicode;
        reinterpret_cast<C_SoundModule *>(g_portSoundModule)->m_musicTrack = g_music;
        MakeControls();
        if (side) {
            g_menu = static_cast<C_MenuState *>(new C_TestMenu());
        } else {
            std::memset(g_menuBlock, 0, sizeof g_menuBlock);
            g_menu = OThis<void *>(0x0067edd0, g_menuBlock);
            Ref<void *>(g_menu, 0) = g_menuVt;
        }
        g_log.push_back("sound " + Hex(Raw(side ? static_cast<const void *>(&PortMenu()->m_sound) : g_menuBlock + 0x160, sizeof(S_SoundRequest))));
        Snap();
        Field(0x24, PortMenu()->m_inputLock) = 1;
        void *a = MakeStartArg(arg);
        Log("Start -> %d", side ? int(PortMenu()->Start(a)) : int(Virtual<uint8_t>(0x04, a)));
        // (A popup or the original's targets past the screens: the box may be missing.)
        Log("%u screens", unsigned(ScreenTotal()));
        Snap();
        for (const S_Op &op : ops) {
            Run(op);
            Snap();
        }
        for (int k = 0; k <= int(stopTwice); ++k) {
            Log("Stop -> %d", side ? int(PortMenu()->Stop()) : int(Virtual<uint8_t>(0x08)));
            Snap();
        }
        // (The kept messages live on, as in the game: dropped for the next round.)
        if (side) {
            g_deferredMessages.clear();
            delete static_cast<C_TestMenu *>(PortMenu());
            Log("deleted %d", g_menuState != nullptr);
        } else {
            *OriginalAt<S_ODeque *>(0x008ae55c) = S_ODeque();
            const int frees = g_menuFrees;
            Virtual<void *>(0x00, 1u);
            CHECK(g_menuFrees == frees + 1, "the original's menu freed");
            Log("deleted %d", *OriginalAt<void **>(0x008ae5f8) != nullptr);
        }
        for (void *c : g_controls) {
            if (side)
                delete static_cast<C_Fake<C_Control> *>(c);
            else
                std::free(c);
        }
        ends[side] = g_arena;
        if (side)                                       // (the controls' own deletions: the port's alone)
            g_log.resize(g_log.size() - CONTROLS);
        logs[side].swap(g_log);
    }
    CompareArenas(ends[0], ends[1]);
}

// The base state: its functions' answers, its states.
void TestBase()
{
    g_case = "Base";
    static uint32_t block[4];
    block[0] = 0x008158ac;
    block[1] = 5;
    block[2] = GAME_STATE_NO_PENDING;
    g_menu = block;
    C_GameState port;
    C_GameState *p = &port;
    p->m_state = 5;
    CHECK(p->m_pendingState == GAME_STATE_NO_PENDING, "no pending state");
    CHECK(Virtual<uint8_t>(0x04, 1) == uint8_t(p->Start(nullptr)), "Start");
    CHECK(Virtual<uint8_t>(0x08) == uint8_t(p->Stop()), "Stop");
    CHECK(Virtual<uint8_t>(0x0C, 0, 0) == uint8_t(p->HandleInput(nullptr, nullptr)), "HandleInput");
    Virtual<void>(0x10, 3);
    Virtual<void>(0x14, 3);
    Virtual<void>(0x18);
    p->Tick(3);
    p->Update(3);
    p->Render();
    const auto same = [&](const char *what) {
        CHECK(int(block[1]) == p->m_state && int(block[2]) == p->m_pendingState, "%s: %d %d / %d %d", what, int(block[1]), int(block[2]), p->m_state,
              p->m_pendingState);
        CHECK(Virtual<int>(0x1C) == p->GetTypeId() && Virtual<int>(0x20) == p->GetState() && Virtual<int>(0x28) == p->GetPendingState(), "%s: the getters", what);
    };
    same("made");
    for (int pending = 0; pending < 18; ++pending) {
        Virtual<void>(0x24, pending + 3);
        p->SetState(pending + 3);
        Virtual<void>(0x2C, pending);
        p->SetPendingState(pending);
        same("set");
        Virtual<void>(0x30);
        p->CommitPendingState();
        same("committed");
    }
}

void SetUp()
{
    SetUpProfileKit();
    g_partName = PartName;
    for (auto &vt : g_vts) {
        for (void *&s : vt)
            s = const_cast<void *>(Fn(F_Other));
        std::memcpy(vt, g_frameVt, sizeof g_frameVt);
        vt[0x00 / 4] = const_cast<void *>(Fn(F_ReleaseAny));
        vt[0x34 / 4] = const_cast<void *>(Fn(F_SetName));
    }
    const auto set = [](int vt, int slot, const void *f) { g_vts[vt][slot / 4] = const_cast<void *>(f); };
    set(VT_FRAME, 0xA0, Fn(F_0<VT_FRAME, 0xA0>));
    set(VT_SCENE, 0x74, Fn(F_SetCallback));
    set(VT_SCENE, 0x78, Fn(F_1<VT_SCENE, 0x78>));
    set(VT_SCENE, 0x80, Fn(F_1<VT_SCENE, 0x80>));
    set(VT_SCENE, 0x90, Fn(F_1<VT_SCENE, 0x90>));
    set(VT_SCENE, 0xF8, Fn(F_0<VT_SCENE, 0xF8>));
    set(VT_SCENE, 0x104, Fn(F_Intersect));
    set(VT_SCENE, 0x148, Fn(F_Viewport));
    set(VT_CAMERA, 0x74, Fn(F_1<VT_CAMERA, 0x74>));
    set(VT_CAMERA, 0x7C, Fn(F_2<VT_CAMERA, 0x7C>));
    set(VT_CAMERA, 0x84, Fn(F_1<VT_CAMERA, 0x84>));
    set(VT_CAMERA, 0x88, Fn(F_1<VT_CAMERA, 0x88>));
    set(VT_LIGHT, 0x74, Fn(F_1<VT_LIGHT, 0x74>));
    set(VT_LIGHT, 0x84, Fn(F_Ambient));
    set(VT_LIGHT, 0x90, Fn(F_1<VT_LIGHT, 0x90>));
    set(VT_SOUND, 0x78, Fn(F_IsPlaying));
    set(VT_SOUND, 0x7C, Fn(F_1<VT_SOUND, 0x7C>));
    set(VT_SOUND, 0x8C, Fn(F_1<VT_SOUND, 0x8C>));
    set(VT_SECTOR, 0x74, Fn(F_1<VT_SECTOR, 0x74>));
    set(VT_SECTOR, 0x7C, Fn(F_1<VT_SECTOR, 0x7C>));
    set(VT_MESH, 0x18, Fn(F_0<VT_MESH, 0x18>));
    g_driverVt[0x18 / 4] = const_cast<void *>(Fn(D_Set));
    g_driverVt[0x1C / 4] = const_cast<void *>(Fn(D_Get));
    g_driverVt[0x54 / 4] = const_cast<void *>(Fn(D_CreateFrame));
    const S_Redirect graph[] = {{0x18, Fn(G_ScrnX)}, {0x1C, Fn(G_ScrnY)}, {0xA0, Fn(G_AsciiKey)}, {0xA8, Fn(G_ReadChar)}, {0xB0, Fn(G_KeyDown)},
                                {0xBC, Fn(G_Shift)}, {0xC0, Fn(G_Ctrl)},  {0xC4, Fn(G_Alt)}};
    for (const S_Redirect &r : graph)
        g_graphVt[r.at / 4] = const_cast<void *>(r.to);
    for (void *&s : g_soundVt)
        s = const_cast<void *>(Fn(SM_Other));
    const S_Redirect sound[] = {{0x10, Fn(SM_Update)}, {0x48, Fn(SM_StopAll)}, {0x60, Fn(SM_SetMusic)}, {0x6C, Fn(SM_Crossfade)}, {0x70, Fn(SM_GetMusic)}};
    for (const S_Redirect &r : sound)
        g_soundVt[r.at / 4] = const_cast<void *>(r.to);
    for (void *&s : g_portSoundVt)
        s = const_cast<void *>(Fn(SM_Update));
    Ref<void *>(g_portSoundModule, 0) = g_portSoundVt;
    g_sndVt[0x0C / 4] = const_cast<void *>(Fn(S_Initialized));
    const S_Redirect redirects[] = {
        {0x00405100, Fn(O_Fstr)},        {0x004290a0, Fn(O_OpenModel)},   {0x0044a1c0, Fn(O_OpenSound)},  {0x004336c0, Fn(O_SoundModule)},
        {0x00496cc0, Fn(OB_Ctor)},       {0x0063df60, Fn(OB_Fonts)},      {0x00644ec0, Fn(OB_Nothing)},   {0x00644c80, Fn(OB_Clear)},
        {0x006446e0, Fn(OB_SetText)},    {0x00644da0, Fn(OB_AttachTo)},   {0x00648200, Fn(OB_Render)},    {0x00668420, Fn(OS_Ctor)},
        {0x00668ba0, Fn(OS_ShowText)},   {0x00668fd0, Fn(OS_ShowTextId)}, {0x00669390, Fn(OS_Close)},     {0x0066a2f0, Fn(O_Moved)},
        {0x0066a3a0, Fn(O_ButtonDown)},  {0x0066a3c0, Fn(O_Pressed)},     {0x0066a3f0, Fn(O_Released)},   {0x0066a420, Fn(O_Position)},
        {0x0066a520, Fn(O_CursorUpdate)}, {0x0066a9e0, Fn(O_Acquire)},    {0x0066aa80, Fn(O_CursorRelease)}, {0x0066aac0, Fn(O_CursorPick)},
        {0x0066ab70, Fn(O_CursorDraw)},  {0x006a7ad0, Fn(O_DiaryAdd)},    {0x006ae7c0, Fn(O_GetDiary)},   {0x006b6850, Fn(O_ResetGame)},
        {0x006dcea0, Fn(O_Polling)},     {0x007dc800, Fn(O_CloneTree)},   {0x007dc8c0, Fn(O_ReleaseTree)}, {0x007e531a, Fn(O_SndDriver)},
        {0x007e559c, Fn(O_AlignedFree)},
    };
    for (const S_Redirect &r : redirects)
        RedirectOriginal(r.at, r.to);
    Ref<void *>(OriginalAt<void *>(0x008aea0c), offsetof(C_GameProfile, m_player)) = &g_player;
    const auto screenSlots = [](void **vt) {
        vt[0x14 / 4] = const_cast<void *>(Fn(OS_Hide));
        vt[0x84 / 4] = const_cast<void *>(Fn(OS_Open));
        vt[0x8C / 4] = const_cast<void *>(Fn(OS_Build));
    };
    FillFakeVt(g_controlVt, 0x00813dd0, 0x84 / 4);
    FillFakeVt(g_screenVt, 0x00815540, 0x90 / 4);
    screenSlots(g_screenVt);
    g_screenVt[0x88 / 4] = const_cast<void *>(Fn(OS_HasPopup));
    // The message box's own table, in place (its Refresh and HasPopup its class's: without children, nothing).
    void **box = OriginalAt<void **>(0x008155d8);
    void *const refresh = box[0x18 / 4];
    FillFakeVt(box, 0x008155d8, 0x90 / 4);
    screenSlots(box);
    box[0x18 / 4] = refresh;
    std::memcpy(g_menuVt, OriginalAt<void *>(0x00815850), 0x5C);
    const S_Redirect menu[] = {{0x34, Fn(OM_Message)}, {0x38, Fn(OM_Build)}, {0x3C, Fn(OM_Stop)},   {0x40, Fn(OM_Start)}, {0x44, Fn(OM_Input)},
                               {0x48, Fn(OM_Update)},  {0x4C, Fn(OM_Tick)},  {0x50, Fn(OM_Render)}, {0x54, Fn(OM_Draw)}};
    for (const S_Redirect &r : menu)
        g_menuVt[r.at / 4] = const_cast<void *>(r.to);
    NameFn(&MenuRenderCallback, 0x0066e3f0, "MenuRenderCallback");
    // (The values of the messages the test gives: all set.)
    for (uint32_t code : {0x2000006u, 0x2000033u, 0x1000007u, uint32_t(MENU_MSG_ADD_TICKED), uint32_t(MENU_MSG_REMOVE_TICKED),
                          uint32_t(CONTROL_MSG_START_EDITING), uint32_t(CONTROL_MSG_STOP_EDITING)}) {
        g_value2Codes.push_back(code);
        g_value3Codes.push_back(code);
    }
    g_log.clear();
}

}  // namespace H

// ---- the port's side ----
uint32_t g_gameRole;
#ifndef HD2_DEDICATED   // (the server review's mode: the server has no cursor; cursor.h's inline constants)
C_Cursor *C_Cursor::Acquire(I3D_scene *scene) { return static_cast<C_Cursor *>(H::O_Acquire(scene)); }
void C_Cursor::Release() { H::O_CursorRelease(this); }
bool C_Cursor::Update(int time) { return H::O_CursorUpdate(this, time); }
void C_Cursor::Draw() const { H::O_CursorDraw(this); }
uint32_t C_Cursor::Pick(I3D_scene *scene, I3D_frame *frame) { return H::O_CursorPick(this, scene, frame); }
bool C_Cursor::IsButtonDown(uint32_t buttons) const { return H::O_ButtonDown(this, buttons); }
bool C_Cursor::IsPressed(uint32_t buttons) const { return H::O_Pressed(this, buttons); }
bool C_Cursor::IsReleased(uint32_t buttons) const { return H::O_Released(this, buttons); }
void C_Cursor::GetPosition(S_vector *pos) const { H::O_Position(this, pos); }
bool C_Cursor::HasMoved() const { return H::O_Moved(this); }
#endif
template <> HRESULT C_ResourceCache<I3D_model>::OpenInto(I3D_model *o, const char *file, uint32_t flags, void *cb, void *ctx, int u)
{
    return H::OpenModel(o, file, flags, cb, ctx, u);
}
template <> HRESULT C_ResourceCache<I3D_sound>::OpenInto(I3D_sound *o, const char *file, uint32_t flags, void *cb, void *ctx, int u)
{
    return H::OpenSound(o, file, flags, cb, ctx, u);
}
extern "C" ISND_driver *ISndGetDriver() { return reinterpret_cast<ISND_driver *>(&H::g_sndDriver); }
bool CloneFrameTree(I3D_frame *&copy, I3D_frame *source, I3D_frame *parent) { return H::CloneTree(&copy, source, parent); }
void ReleaseFrameTree(I3D_frame *frame) { H::O_ReleaseTree(frame); }
C_SoundModule *GetSoundModule() { return reinterpret_cast<C_SoundModule *>(H::g_portSoundModule); }
void C_SoundModule::StopAll(bool tables, bool keep) { H::SM_StopAll(this, tables, keep); }
void C_SoundModule::SetBackgroundMusic(int track, int position) { H::SM_SetMusic(this, track, position); }
void C_SoundModule::CrossfadeMusic(int track, int time, int position) { H::SM_Crossfade(this, track, time, position); }
C_Diary *C_PlayerProfile::GetDiary() { return static_cast<C_Diary *>(H::O_GetDiary(this)); }
void C_Diary::AddText(int text) { H::O_DiaryAdd(this, text); }
void C_GameProfile::ResetGame() { H::O_ResetGame(this); }
void SetKeyboardPolling(bool on) { H::O_Polling(on); }
C_TextBox::C_TextBox() {}
C_TextBox::~C_TextBox() {}
void C_TextBox::UpdateScrollRange() {}
bool C_TextBox::ScrollTo(int) { return false; }
void C_TextBox::Render() { H::OB_Render(this); }
void C_TextBox::Clear() { H::OB_Clear(this); }
bool C_TextBox::SetText(const C_str &text, uint8_t style, int index) { return H::OB_SetText(this, text, style, index); }
void C_TextBox::AttachTo(I3D_scene *scene, I3D_frame *visual) { H::OB_AttachTo(this, scene, visual); }

S_ScreenDesc::S_ScreenDesc(const char *n, const char *f, uint32_t i) : file(f), name(n), id(i) {}
S_ScreenDesc::~S_ScreenDesc() = default;
C_Screen::C_Screen(I3D_scene *scene, I3D_frame *frame) : C_ControlGroup(scene, 0, nullptr), m_cursor(nullptr), m_screenFrame(frame)
{
    H::NewScreen(this, scene, frame);
}
C_Screen::~C_Screen() { H::FakeDelete(this); }
void C_Screen::Hide() { H::FakeVoid(this, "Hide", 0); }
void C_Screen::Tick(int time) { H::FakeVoid(this, "Tick", time); }
bool C_Screen::Unknown20(int key) { return H::FakeBool(this, "Unknown20", key & 0xFF); }
bool C_Screen::HandleMessage(S_ControlMessage *message) { return H::FakeMessage(this, "HandleMessage", message); }
void C_Screen::Open(int id) { H::FakeVoid(this, "Open", id); }
bool C_Screen::Build(const S_ScreenDesc *desc) { return H::FakeBuild(this, desc); }
bool C_MessageBox::Unknown20(int key) { return C_Screen::Unknown20(key); }
bool C_MessageBox::Build(const S_ScreenDesc *desc) { return C_Screen::Build(desc); }
void C_MessageBox::ShowText(int kind, const C_str &text, uint32_t yes, uint32_t no) { H::ShowText(this, kind, text, yes, no); }
void C_MessageBox::ShowTextId(int kind, uint32_t text, uint32_t yes, uint32_t no) { H::ShowTextId(this, kind, text, yes, no); }
void C_MessageBox::Close() { H::OS_Close(this); }
#define GROUP_INPUT(NAME) \
    int C_ControlGroup::NAME(int id) { return H::FakeInput(this, #NAME, id); }
GROUP_INPUT(OnEnter) GROUP_INPUT(OnLeave) GROUP_INPUT(OnClick) GROUP_INPUT(OnInput02) GROUP_INPUT(OnInput05) GROUP_INPUT(OnRelease) GROUP_INPUT(OnPress)
GROUP_INPUT(OnInput08) GROUP_INPUT(OnInput09) GROUP_INPUT(OnInput0A) GROUP_INPUT(OnKeyClick) GROUP_INPUT(OnInput13)
int C_ControlGroup::OnWheel(int id, int amount) { return H::FakeInput(this, "OnWheel", id, amount); }
void C_ControlGroup::Tick(int) {}
bool C_ControlGroup::Unknown20(int) { return false; }
bool C_ControlGroup::Create(I3D_frame *, I3D_frame *, const S_ControlDesc *) { return false; }
bool C_ControlGroup::HandleMessage(S_ControlMessage *) { return false; }
bool C_Control::CreateChild(I3D_frame *, I3D_frame *, const S_ControlDesc *) { return false; }

int main()
{
    using namespace H;
    int exitCode = 0;
    if (!StartKit("menu_state_diff", exitCode))
        return exitCode;
    SetUp();
    const int rounds = Rounds();
    TestBase();
    g_case = "Menu";
    for (g_round = 0; g_round < rounds; ++g_round) {
        std::vector<std::string> logs[2];
        TestMenu(logs);
        CompareLogs(logs[0], logs[1]);
        ShowLogs(logs[0], logs[1]);
    }
    std::printf("menu_state_diff: steps");
    for (int n : g_opCounts)
        std::printf(" %d", n);
    std::printf("\nmenu_state_diff: %d checks, %d failures\n", checks, failures);
    return failures != 0;
}
