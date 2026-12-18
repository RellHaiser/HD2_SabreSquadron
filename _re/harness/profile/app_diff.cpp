// The application core (game/app.cpp: the start, the engine's set-up, the archives, the main loop, the end) against the
// original executable's (0x006db440 .. 0x006ddac0). app.cpp is compiled into this file. Windows' functions, the engine,
// the files, the copy protection's call (0x00a59000) and everything the game behind it does are the test's on both
// sides (the original's import slots and redirected functions, the port's macros and stubs), logged; nothing is started.
//
// Each round: a machine (the registry's set-up, the archives there are, the command line, window.cfg, the timer), then
// steps: WinMain (its RunGame the test's), RunGame whole (a few frames: before each, a new role, state, command, key,
// game speed ...), InitGame and ShutdownGame alone, LimitFrameTime, the window's messages, SetKeyboardPolling. After
// each step: the answer, every call with its arguments, the core's variables.
//
// Not given, the port's deliberate differences: a set-up of another version in the registry (the original compares the
// wrong variable), the port's switches -window and -nowait. Not compared: the searches closed (the original leaves one
// open per screenshot there is). Nor what the original leaves unset: window.cfg under 8 bytes, no computer name.
//
// In the server review's mode (ds_translate.py, HD2_DEDICATED) the server's core instead: no registry, setup.exe, window,
// sound or input; its loop polls the console's messages (a frame's new state is put there), its frame time's least is
// 1000 / maxfreq. Not given there: window messages, SetKeyboardPolling, the message registered (the server has none).
// build_app_diff.bat; HD2_PROFILE_ROUNDS (1,500; HD2_PROFILE_QUICK: 300), HD2_PROFILE_SEED, HD2_INTERFACE_SHOW (a
// round's logs), HD2_INTERFACE_ECHO, HD2_INTERFACE_FIRST_CHANCE.
#include <windows.h>

#include <mmsystem.h>
#include <objbase.h>
#include <process.h>

#include <algorithm>
#include <cfloat>
#include <cmath>
#include <cstdarg>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <map>
#include <random>
#include <string>
#include <vector>

#define protected public
#define private public
#include "common/c_str.h"
#include "common/chunk.h"
#include "game/game.h"
#include "game/geffects.h"
#include "game/human.h"
#include "game/pending.h"
#include "game/profile.h"
#include "game/resource_cache.h"
#include "ls3d/i3d.h"
#include "ls3d/igraph.h"
#include "net/net_game.h"
#include "script/script_module.h"

extern "C" unsigned int __cdecl _controlfp(unsigned int value, unsigned int mask);
IGraph *TestGetIGraph();                                // (the kit's GetIGraph and I3DGetDriver always answer)
I3D_driver *TestI3DGetDriver();
template <> void C_ResourceCache<I3D_model>::Clear();
template <> void C_ResourceCache<I3D_sound>::Clear();
template <> void C_ResourceCache<I3D_shadow>::Clear();
int __attribute__((noipa)) RunGame();                   // (WinMain's call goes to the test's: patched at its start)

HRESULT WINAPI TestCoInitializeEx(void *reserved, DWORD mode);
void WINAPI TestCoUninitialize();
LONG WINAPI TestRegOpenKeyA(HKEY key, const char *name, HKEY *out);
LONG WINAPI TestRegQueryValueExA(HKEY key, const char *name, DWORD *reserved, DWORD *type, BYTE *data, DWORD *size);
LONG WINAPI TestRegCloseKey(HKEY key);
HANDLE WINAPI TestCreateMutexA(SECURITY_ATTRIBUTES *security, BOOL owned, const char *name);
HANDLE WINAPI TestCreateEventA(SECURITY_ATTRIBUTES *security, BOOL manual, BOOL set, const char *name);
HANDLE WINAPI TestGetCurrentThread();
BOOL WINAPI TestSetThreadPriority(HANDLE thread, int priority);
BOOL WINAPI TestGetComputerNameA(char *name, DWORD *size);
HANDLE WINAPI TestFindFirstFileA(const char *name, WIN32_FIND_DATAA *data);
BOOL WINAPI TestFindClose(HANDLE search);
BOOL WINAPI TestCloseHandle(HANDLE handle);
DWORD WINAPI TestWaitForSingleObject(HANDLE handle, DWORD time);
HMODULE WINAPI TestGetModuleHandleA(const char *name);
DWORD WINAPI TestGetModuleFileNameA(HMODULE module, char *name, DWORD size);
BOOL WINAPI TestSetCurrentDirectoryA(const char *name);
char *WINAPI TestGetCommandLineA();
DWORD WINAPI TestGetLastError();
BOOL WINAPI TestFrequency(LARGE_INTEGER *value);
BOOL WINAPI TestCounter(LARGE_INTEGER *value);
int WINAPI TestLoadStringA(HINSTANCE module, UINT id, char *buffer, int size);
LRESULT WINAPI TestSendMessageTimeoutA(HWND window, UINT message, WPARAM w, LPARAM l, UINT flags, UINT time, DWORD_PTR *result);
BOOL WINAPI TestSystemParametersInfoA(UINT action, UINT param, void *data, UINT flags);
UINT WINAPI TestRegisterWindowMessageA(const char *name);
LONG WINAPI TestGetWindowLongA(HWND window, int index);
LONG WINAPI TestSetWindowLongA(HWND window, int index, LONG value);
HWND WINAPI TestGetForegroundWindow();
BOOL WINAPI TestGetWindowRect(HWND window, RECT *rect);
HICON WINAPI TestLoadIconA(HINSTANCE module, const char *name);
DWORD WINAPI TestSetClassLongA(HWND window, int index, LONG value);
BOOL WINAPI TestSetWindowPos(HWND window, HWND after, int x, int y, int w, int h, UINT flags);
HWND WINAPI TestSetFocus(HWND window);
MMRESULT WINAPI TestTimeSetEvent(UINT delay, UINT resolution, LPTIMECALLBACK callback, DWORD_PTR user, UINT flags);
LRESULT WINAPI TestCallWindowProcA(WNDPROC proc, HWND window, UINT message, WPARAM w, LPARAM l);
BOOL WINAPI TestShowWindow(HWND window, int show);
BOOL WINAPI TestSetForegroundWindow(HWND window);
#ifdef HD2_DEDICATED
BOOL WINAPI TestPeekMessageA(MSG *message, HWND window, UINT first, UINT last, UINT flags);
BOOL WINAPI TestTranslateMessage(const MSG *message);
LRESULT WINAPI TestDispatchMessageA(const MSG *message);
HANDLE WINAPI TestGetCurrentProcess();
BOOL WINAPI TestSetPriorityClass(HANDLE process, DWORD priority);
#endif
intptr_t __cdecl TestSpawnl(int mode, const char *path, const char *arg0, ...);
unsigned int __cdecl TestControlfp(unsigned int value, unsigned int mask);
namespace std {
void TestSrand(unsigned seed);
time_t TestTime(time_t *out);
}  // namespace std

#undef _PC_24
#undef _PC_53
#undef _MCW_PC
#define _PC_24 0x00020000
#define _PC_53 0x00010000
#define _MCW_PC 0x00030000
#define CoInitializeEx TestCoInitializeEx
#define CoUninitialize TestCoUninitialize
#define RegOpenKeyA TestRegOpenKeyA
#define RegQueryValueExA TestRegQueryValueExA
#define RegCloseKey TestRegCloseKey
#define CreateMutexA TestCreateMutexA
#define CreateEventA TestCreateEventA
#define GetCurrentThread TestGetCurrentThread
#define SetThreadPriority TestSetThreadPriority
#define GetComputerNameA TestGetComputerNameA
#define FindFirstFileA TestFindFirstFileA
#define FindClose TestFindClose
#define CloseHandle TestCloseHandle
#define WaitForSingleObject TestWaitForSingleObject
#define GetModuleHandleA TestGetModuleHandleA
#define GetModuleFileNameA TestGetModuleFileNameA
#define SetCurrentDirectoryA TestSetCurrentDirectoryA
#define GetCommandLineA TestGetCommandLineA
#define GetLastError TestGetLastError
#define QueryPerformanceFrequency TestFrequency
#define QueryPerformanceCounter TestCounter
#define LoadStringA TestLoadStringA
#define SendMessageTimeoutA TestSendMessageTimeoutA
#define SystemParametersInfoA TestSystemParametersInfoA
#define RegisterWindowMessageA TestRegisterWindowMessageA
#define GetWindowLongA TestGetWindowLongA
#define SetWindowLongA TestSetWindowLongA
#define GetForegroundWindow TestGetForegroundWindow
#define GetWindowRect TestGetWindowRect
#define LoadIconA TestLoadIconA
#define SetClassLongA TestSetClassLongA
#define SetWindowPos TestSetWindowPos
#define SetFocus TestSetFocus
#define timeSetEvent TestTimeSetEvent
#define CallWindowProcA TestCallWindowProcA
#define ShowWindow TestShowWindow
#define SetForegroundWindow TestSetForegroundWindow
#ifdef HD2_DEDICATED
#define PeekMessageA TestPeekMessageA
#define TranslateMessage TestTranslateMessage
#define DispatchMessageA TestDispatchMessageA
#define GetCurrentProcess TestGetCurrentProcess
#define SetPriorityClass TestSetPriorityClass
#define DS_ONLY(address) (address)
#endif
#define _spawnl TestSpawnl
#define _controlfp TestControlfp
#define srand TestSrand
#define time TestTime
#define WinMain PortWinMain
#define GetIGraph TestGetIGraph
#define I3DGetDriver TestI3DGetDriver
#include "game/app.cpp"
#undef CoInitializeEx
#undef CoUninitialize
#undef RegOpenKeyA
#undef RegQueryValueExA
#undef RegCloseKey
#undef CreateMutexA
#undef CreateEventA
#undef GetCurrentThread
#undef SetThreadPriority
#undef GetComputerNameA
#undef FindFirstFileA
#undef FindClose
#undef CloseHandle
#undef WaitForSingleObject
#undef GetModuleHandleA
#undef GetModuleFileNameA
#undef SetCurrentDirectoryA
#undef GetCommandLineA
#undef GetLastError
#undef QueryPerformanceFrequency
#undef QueryPerformanceCounter
#undef LoadStringA
#undef SendMessageTimeoutA
#undef SystemParametersInfoA
#undef RegisterWindowMessageA
#undef GetWindowLongA
#undef SetWindowLongA
#undef GetForegroundWindow
#undef GetWindowRect
#undef LoadIconA
#undef SetClassLongA
#undef SetWindowPos
#undef SetFocus
#undef timeSetEvent
#undef CallWindowProcA
#undef ShowWindow
#undef SetForegroundWindow
#undef PeekMessageA
#undef TranslateMessage
#undef DispatchMessageA
#undef GetCurrentProcess
#undef SetPriorityClass
#undef _spawnl
#undef _controlfp
#undef srand
#undef time
#undef WinMain
#undef GetIGraph
#undef I3DGetDriver
#undef private
#undef protected

#include "original_exe.h"

#define INTERFACE_FRAMES 1
#include "../interface/interface_kit.inc"
#include "profile_kit.inc"

#define OT __attribute__((thiscall))
#define OF __attribute__((fastcall))

namespace H {

// ---- the machine ----
struct S_Setup {                                        // what the registry holds
    bool key = true, value = true;
    std::string data;
};
struct S_World {
    S_Setup setup[2];                                   // before setup.exe ran, after
    std::string exe, commandLine, title, language, computer;
    bool tev, graph, i3d, sound, graphInit, i3dInit, appInit, openFails, processor, speech, windowProc, mutex, closes;
    uint32_t archives;                                  // which of the names are there
    int screenshots, frames;
    DWORD error;
    uint32_t stickyFlags;
    int cdKey;                                          // 0: none, 1: wrong, 2: right
    int runResult;
    uint64_t frequency, counter;
    std::string windowCfg;
    RECT rect;
    uint32_t graphFlags, frameSeed, listeners;
    int maxFreq;                                        // (the server's frames a second)
    S_IGraphViewport viewport;
    float viewportDepth[2];
} g_w;
struct S_Frame {                                        // what changes from frame to frame
    uint32_t role = 0;
    bool foreground = true;
    int state = 1, key = 0;                             // (state 0: none)
    float speed = 1.0f;
};
S_Frame g_f;
std::mt19937 g_frameRng;
int g_frameCount;
bool g_ready, g_setupRan, g_fakeRun;
uint64_t g_now;
uint32_t FU32() { return uint32_t(g_frameRng()); }
int FI(int n) { return int(FU32() % uint32_t(n)); }

char g_window, g_otherWindow, g_thread, g_process, g_keyObject, g_mutexObject, g_eventObject, g_searchObject, g_iconObject, g_module, g_instanceObject;
const char *ObjectName(const void *p)
{
    return !p                        ? "null"
           : p == &g_window          ? "window"
           : p == &g_otherWindow     ? "other window"
           : p == &g_thread          ? "thread"
           : p == &g_process         ? "process"
           : p == &g_keyObject       ? "key"
           : p == &g_mutexObject     ? "mutex"
           : p == &g_eventObject     ? "event"
           : p == &g_searchObject    ? "search"
           : p == &g_iconObject      ? "icon"
           : p == &g_module          ? "module"
           : p == &g_instanceObject  ? "instance"
           : p == HWND_BROADCAST     ? "broadcast"
           : p == INVALID_HANDLE_VALUE ? "invalid"
                                     : "?";
}

// ---- the application's object and the game's, on each side ----
alignas(16) uint8_t g_appBytes[2][0x400], g_gameBytes[sizeof(C_game) + 0x200], g_settingsBytes[0x600], g_stateBytes[16];
uint8_t *g_app;                                         // (the one made last)
bool g_gamePresent;
int &Command() { return g_side ? reinterpret_cast<C_GameApp *>(g_app)->m_pendingCommand : Ref<int>(g_app, 4); }
void PutState(void *state)
{
    if (g_side)
        reinterpret_cast<C_GameApp *>(g_app)->m_state = static_cast<C_GameState *>(state);
    else
        Ref<void *>(g_app, 0x14) = state;
}
void PutRole(uint32_t role) { (g_side ? g_gameRole : *OriginalAt<uint32_t *>(0x00982100)) = role; }
#ifndef HD2_DEDICATED
void SetKeyboard(bool on) { (g_side ? g_pollKeyboard : *OriginalAt<bool *>(0x00843534)) = on; }
#else
void SetKeyboard(bool) {}                               // (the server has no such flag)
#endif
extern "C" S_MultiplayerSettings ***g_settingsStorage asm("_g_mpSettings");
S_MultiplayerSettings *g_settingsPointer = reinterpret_cast<S_MultiplayerSettings *>(g_settingsBytes);

void NextFrame()
{
    if (g_frameCount++)
        Log("the command left %d", Command());
    static const uint32_t roles[] = {0, 1, 2, 3, 7, 7, 7, 7, 0x12, 0x13, 5, 0x17};
    g_f.role = roles[FI(12)];
    g_f.foreground = FI(3) != 0;
    static const int states[] = {1, 1, 1, 1, 5, 6, 2, 3, 0, 9};
    g_f.state = states[FI(10)];
    static const int keys[] = {'W', 'W', 'w', 0, 0x157, 200};
    g_f.key = keys[FI(6)];
    static const float speeds[] = {1.0f, 0.5f, 0.1f, 0.29f, 2.0f, 0.0f, 3.7f, 0.3f};
    g_f.speed = FI(3) ? speeds[FI(8)] : 0.01f * float(1 + FI(400));
    g_gamePresent = FI(3) != 0;
    const bool input = FI(4) != 0, cutscene = FI(3) == 0, dedicated = FI(2) != 0, poll = FI(5) != 0;
    // (The last: one that ends.)
    if (g_frameCount > 40)
        g_f.role |= 1;
    PutRole(g_f.role);
    PutState(g_f.state ? g_stateBytes : nullptr);
    Command() = FI(3) ? FI(8) : 0;
    SetKeyboard(poll);
    if (g_side) {
        reinterpret_cast<C_game *>(g_gameBytes)->m_playerInputEnabled = input;
        g_scriptModule.m_cutsceneRunning = cutscene;
        reinterpret_cast<S_MultiplayerSettings *>(g_settingsBytes)->dedicated = dedicated;
    } else {
        g_gameBytes[0x6E] = input;
        *OriginalAt<bool *>(0x0086933c) = cutscene;
        g_settingsBytes[0x170] = dedicated;
    }
    Log("frame %d: role %x state %d key %x speed %s game %d input %d cutscene %d dedicated %d poll %d command %d", g_frameCount, g_f.role,
        g_f.state, g_f.key, FloatText(g_f.speed).c_str(), g_gamePresent, input, cutscene, dedicated, poll, Command());
}

// ---- the engine ----
uint32_t __stdcall G_Init(void *, const S_IGraphInit *init)
{
    S_IGraphInit copy = *init;
    const bool handler = g_side ? copy.errorCallback == IgnoreEngineError : OriginalFunction(reinterpret_cast<uint32_t>(copy.errorCallback)) == 0x006db430;
    copy.errorCallback(1, 2, "text", 3);
    copy.errorCallback = nullptr;
    const char *const instance = ObjectName(copy.instance);
    copy.instance = nullptr;
    Log("graph Init %s handler %d %s", instance, handler, Hex(Raw(&copy, sizeof copy)).c_str());
    return g_w.graphInit ? uint32_t(g_w.frameSeed & 1) : 0x80004005;
}
S_IGraphInfo g_info;
const S_IGraphInfo *__stdcall G_GetInfo(void *) { return &g_info; }
void __stdcall G_SetFlags(void *, uint32_t flags)
{
    Log("graph SetFlags %x", flags);
    g_info.flags = flags;
}
void __stdcall G_Close(void *) { Log("graph Close"); }
void __stdcall G_Messages(void *) { Log("graph ProcessWinMessages"); }
int __stdcall G_ScrnX(void *) { return 1024; }
int __stdcall G_ScrnY(void *) { return 768; }
bool __stdcall G_SaveShot(void *, const char *name, int x, int y, int flags)
{
    Log("graph SaveShot %s %d %d %d", name, x, y, flags);
    return true;
}
HWND __stdcall G_GetHwnd(void *) { return reinterpret_cast<HWND>(&g_window); }
void __stdcall G_SetAppName(void *, const char *name) { Log("graph SetAppName %s", name); }
void __stdcall G_Clear(void *, uint32_t color, float z, uint32_t flags) { Log("graph Clear %x %s %u", color, FloatText(z).c_str(), flags); }
bool __stdcall G_Flip(void *)
{
    Log("graph Flip");
    return true;
}
void __stdcall G_SetViewport(void *, const S_IGraphViewport *v) { Log("graph SetViewport %s", Hex(Raw(v, sizeof *v)).c_str()); }
const S_IGraphViewport *__stdcall G_GetViewport(void *) { return &g_w.viewport; }
void __stdcall G_InitInput(void *, uint32_t flags) { Log("graph InitInput %u", flags); }
void __stdcall G_ReadKeyboard(void *) { Log("graph ReadKeyboard"); }
int __stdcall G_GetKey(void *) { return g_f.key; }
void __stdcall G_BeginFrame(void *)
{
    Log("graph BeginFrame; speech sets %d", (g_side ? static_cast<void *>(g_speechSets) : *OriginalAt<void **>(0x008ac448)) != nullptr);
    NextFrame();
}
void __stdcall G_ReadTimer(void *) { Log("graph ReadTimer"); }
uint32_t __stdcall D_Init(void *, uint32_t flags)
{
    Log("driver Init %u", flags);
    return g_w.i3dInit ? 0 : 0x80004005;
}
void __stdcall D_Close(void *) { Log("driver Close"); }
void __stdcall D_Tick(void *, int time) { Log("driver Tick %d", time); }
void *g_soundVt[16];
S_Fake g_soundDriver{g_soundVt};
uint32_t __stdcall N_Init(void *, HWND window, int frequency, int channels, int bits, uint32_t flags)
{
    Log("sound Init %s %d %d %d %x", ObjectName(window), frequency, channels, bits, flags);
    return 0;
}
void __stdcall N_Close(void *) { Log("sound Close"); }
void __stdcall N_Other(void *) { Log("sound other slot"); }
void *__cdecl MyGraph() { return g_w.graph ? &g_graph : nullptr; }
void *__cdecl MyDriver() { return g_w.i3d ? &g_driver : nullptr; }
void *__cdecl MySound() { return g_w.sound ? &g_soundDriver : nullptr; }
bool __cdecl MyTev(const char *who, int version)
{
    Log("TEV '%s' %x", who, version);
    return g_w.tev;
}
void __cdecl MyDbgPrintf(const char *text, ...) { Log("dbgPrintf %s", text); }

// ---- the archives ----
struct S_Archive {
    void **vt;
    int index;
    uint64_t key;
};
void *g_archiveVt[10];
S_Archive g_archiveObjects[16 * 8];                     // (up to 5 starts a round)
int g_archiveCount;
int OT A_Release(S_Archive *a)
{
    Log("archive %d Release", a->index);
    return 0;
}
bool OT A_XorKey(S_Archive *a, uint32_t low, uint32_t high)
{
    a->key ^= uint64_t(high) << 32 | low;
    Log("archive %d XorKey %08x %08x -> %08x %08x", a->index, low, high, uint32_t(a->key), uint32_t(a->key >> 32));
    return true;
}
uint64_t OT A_GetKey(S_Archive *a) { return a->key; }
void OT A_Other(S_Archive *a) { Log("archive %d other slot", a->index); }
C_DtaArchive *__stdcall MyCreate(const char *name)
{
    static const char *const names[] = {"PatchX03.dta", "PatchX02.dta", "PatchX01.dta", "SabreSquadron.dta", "LangEnglish.dta", "Patch.dta",
                                        "Models.dta",   "Missions.dta", "Maps.dta",     "Sounds.dta",        "Scripts.dta",     "Others.dta",
                                        "Maps_C.dta",   "Maps_U.dta"};
    int at = 14;                                        // (another language's)
    for (int i = 0; i < 14; ++i)
        if (!std::strcmp(name, names[i]))
            at = i;
    const bool there = g_w.archives >> at & 1;
    Log("dtaCreate %s -> %d", name, there ? g_archiveCount : -1);
    if (!there)
        return nullptr;
    S_Archive &a = g_archiveObjects[g_archiveCount];
    a = S_Archive{g_archiveVt, g_archiveCount, uint64_t(0x12345678u + uint32_t(g_archiveCount)) << 20};
    ++g_archiveCount;
    return reinterpret_cast<C_DtaArchive *>(&a);
}

// ---- the game behind the core ----
#define SIMPLE(name, text) \
    void __cdecl name() { Log(text); }
SIMPLE(ModulesInit, "modules Init")
SIMPLE(ModulesDone, "modules Done")
SIMPLE(AnimInit, "InitHumanAnimTables")
SIMPLE(AnimDone, "DoneHumanAnimTables")
SIMPLE(InitUnknown, "InitUnknown8CA4C8")
SIMPLE(FreeUnknown, "FreeUnknown8CA4C8")
#undef SIMPLE
void OT NetInit(void *) { Log("net Init"); }
void OT NetShutdown(void *) { Log("net Shutdown"); }
void OT NetReceive(void *, int time, uint32_t first) { Log("net ReceiveMessages %d %d", time, int(first & 0xFF)); }
void OT NetSend(void *, int time) { Log("net SendMessages %d", time); }
void OT FreeProfile(void *) { Log("profile FreeObjects"); }
C_str *OT O_GetLanguage(void *, C_str *out) { return new (out) C_str(g_w.language.c_str()); }
void OT O_LoadTexts(void *, const char *language) { Log("LoadGameTexts %s", language); }
void OT O_InitControls(void *controls) { Log("InitControls %d", controls == (g_side ? static_cast<void *>(&g_controls) : OriginalAt<void *>(0x008aeb58))); }
void *g_listenerList[4];
void OT O_BindControls(void *controls, void *graph, void *listeners, uint32_t count)
{
    Log("BindControls %d %s %d %u", controls == (g_side ? static_cast<void *>(&g_controls) : OriginalAt<void *>(0x008aeb58)), Name(graph).c_str(),
        listeners ? int(listeners == g_listenerList) : -1, count);
}
void OT O_ControlsUpdate(void *, uint32_t all) { Log("controls Update %d", int(all & 0xFF)); }
void OF O_AddDirectory(const char *path, int type) { Log("AddDataDirectory %s %d", path, type); }
int OF O_ShowMessage(const char *text, const char *title, uint32_t flags)
{
    Log("ShowMessage '%s' '%s' %u", text, title, flags);
    return 1;
}
#ifdef HD2_DEDICATED
void __cdecl O_Watchdog() { Log("RunAutoRestartWatchdog"); }
#endif
const char *OT O_GetCdKey(void *) { return g_w.cdKey ? g_w.cdKey == 1 ? "wrong" : "right" : nullptr; }
uint32_t OF O_ValidateCdKey(const char *key)
{
    (void)key;   // (1.12-improved, X4: the port checks no key, so the original's check is not logged.)
    return g_w.cdKey == 2;
}
void __cdecl O_Protection() {}

// The listeners (the joysticks).
struct S_Listener {
    void **vt;
    int index;
};
void *g_listenerVt[2][0x18 + 1], *g_stateVt[2][16], *g_effectsVt[2][0x60];
S_Listener g_listenerObjects[4];
bool OT L_OnFrame(S_Listener *l, uint32_t flags)
{
    Log("listener %d OnFrame %u", l->index, flags);
    return true;
}
void OT L_Other(void *) { Log("another virtual function"); }
int OT T_GetState(void *) { return g_f.state; }
float OT E_TimeScale(void *) { return g_f.speed; }
S_Fake g_effects;
void *__cdecl O_GetGEffects()
{
    g_effects.vt = g_effectsVt[g_side];
    return &g_effects;
}
void *__cdecl O_GetGame() { return g_gamePresent ? g_gameBytes : nullptr; }

// The application's functions.
void *OT O_AppConstruct(uint8_t *app)
{
    Log("app made");
    g_app = app;
    return app;
}
void OT O_AppDestroy(void *app) { Log("app destroyed %d", app == g_app); }
uint32_t OT O_AppInit(void *, uint32_t resume)
{
    Log("app Init %d -> %d", int(resume & 0xFF), int(g_w.appInit));
    return g_w.appInit;
}
void OT O_AppShutdown(void *) { Log("app Shutdown"); }
void OT O_AppRender(void *) { Log("app RenderState"); }
uint32_t AppUpdate(const char *which, int time)
{
    const bool go = g_frameCount < g_w.frames;
    Log("app %s %d -> %d", which, time, go);
    return go;
}
uint32_t OT O_AppServer(void *, int time) { return AppUpdate("UpdateServer", time); }
uint32_t OT O_AppClient(void *, int time) { return AppUpdate("UpdateClient", time); }
uint32_t AppCommand(const char *which)
{
    Log("app %s, command %d", which, Command());
    return 1;
}
uint32_t OT O_AppRestart(void *) { return AppCommand("RestartMission"); }
uint32_t OT O_AppSave(void *) { return AppCommand("SaveCommand"); }
uint32_t OT O_AppLoad(void *) { return AppCommand("LoadCommand"); }
uint32_t OT O_AppFromMenu(void *) { return AppCommand("LoadFromMenu"); }

// The caches forgotten at the end (the original's inline: the names' erase tells which).
const char *CacheName(uint32_t names)
{
    return names == 0x008aeda4 ? "model" : names == 0x008aed68 ? "sound" : names == 0x008aecf0 ? "shadow" : names == 0x008aecb4 ? "version" : "?";
}
void *OT O_EraseNames(void *names, void *out, void *, void *)
{
    Log("%s cache forgotten", CacheName(reinterpret_cast<uint32_t>(names)));
    return out;
}
void *OT O_Begin(void *, void **out)
{
    static void *none;
    *out = &none;
    return out;
}
void OT O_EraseEntries(void *, void *, void *) {}
void OT O_ClearSpeech(void *) { Log("speech sets cleared"); }

// The command processor (made if it was not, then deleted; the functions called between do nothing).
void *g_processorVt[4];
S_Fake g_processorObject{g_processorVt};
void *OT P_Construct(void *)
{
    Log("command processor made");
    return &g_processorObject;
}
void OT P_Nothing(void *) {}
void OT P_Delete(void *p, uint32_t flags) { Log("command processor deleted %d", p == &g_processorObject || flags == 77); }
bool g_portProcessor;

int __cdecl FakeRunGame()
{
    Log("RunGame -> %d", g_w.runResult);
    return g_w.runResult;
}
intptr_t SpawnLog(int mode, const char *path, const char *arg0, va_list args)
{
    std::string text = std::string("spawn ") + std::to_string(mode) + " '" + path + "'";
    for (const char *a = arg0; a; a = va_arg(args, const char *))
        text += std::string(" '") + a + "'";
    g_log.push_back(text);
    g_setupRan = true;
    return 0;
}
int __cdecl O_Chdir(const char *path) { return TestSetCurrentDirectoryA(path) ? 0 : -1; }
void __cdecl O_Srand(unsigned seed) { std::TestSrand(seed); }
long __cdecl O_Time(long *) { return long(std::TestTime(nullptr)); }

}  // namespace H

// ---- Windows' functions ----
HRESULT WINAPI TestCoInitializeEx(void *reserved, DWORD mode)
{
    H::Log("CoInitializeEx %d %lu", reserved == nullptr, mode);
    return S_OK;
}
void WINAPI TestCoUninitialize() { H::Log("CoUninitialize"); }
LONG WINAPI TestRegOpenKeyA(HKEY key, const char *name, HKEY *out)
{
    const bool there = H::g_w.setup[H::g_setupRan].key;
    H::Log("RegOpenKey %d %s -> %d", key == HKEY_LOCAL_MACHINE, name, there);
    if (!there)
        return 2;
    *out = reinterpret_cast<HKEY>(&H::g_keyObject);
    return 0;
}
LONG WINAPI TestRegQueryValueExA(HKEY key, const char *name, DWORD *reserved, DWORD *, BYTE *data, DWORD *size)
{
    const H::S_Setup &s = H::g_w.setup[H::g_setupRan];
    H::Log("RegQueryValueEx %s %s %d %lu -> %d", H::ObjectName(key), name, reserved == nullptr, *size, s.value);
    const bool fits = s.data.size() <= *size;
    if (fits)
        std::memcpy(data, s.data.data(), s.data.size());
    if (!s.value)   // (an error all the same: the size is left as the caller set it)
        return 2;
    *size = DWORD(s.data.size());
    return fits ? 0 : ERROR_MORE_DATA;
}
LONG WINAPI TestRegCloseKey(HKEY key)
{
    H::Log("RegCloseKey %s", H::ObjectName(key));
    return 0;
}
HANDLE WINAPI TestCreateMutexA(SECURITY_ATTRIBUTES *security, BOOL owned, const char *name)
{
    H::Log("CreateMutex %d %d %s", security == nullptr, owned, name);
    return H::g_w.mutex ? &H::g_mutexObject : nullptr;
}
HANDLE WINAPI TestCreateEventA(SECURITY_ATTRIBUTES *security, BOOL manual, BOOL set, const char *name)
{
    H::Log("CreateEvent %d %d %d %d", security == nullptr, manual, set, name == nullptr);
    return &H::g_eventObject;
}
HANDLE WINAPI TestGetCurrentThread() { return &H::g_thread; }
BOOL WINAPI TestSetThreadPriority(HANDLE thread, int priority)
{
    H::Log("SetThreadPriority %s %d", H::ObjectName(thread), priority);
    return TRUE;
}
BOOL WINAPI TestGetComputerNameA(char *name, DWORD *size)
{
    if (*size != 0xFF)
        H::Log("GetComputerName %lu", *size);
    std::strcpy(name, H::g_w.computer.c_str());
    *size = DWORD(H::g_w.computer.size());
    return TRUE;
}
HANDLE WINAPI TestFindFirstFileA(const char *name, WIN32_FIND_DATAA *)
{
    H::Log("FindFirstFile %s", name);
    const char *bracket = std::strchr(name, '[');
    return bracket && std::atoi(bracket + 1) < H::g_w.screenshots ? &H::g_searchObject : INVALID_HANDLE_VALUE;
}
BOOL WINAPI TestFindClose(HANDLE) { return TRUE; }
BOOL WINAPI TestCloseHandle(HANDLE handle)
{
    H::Log("CloseHandle %s", H::ObjectName(handle));
    return H::g_w.closes;
}
DWORD WINAPI TestWaitForSingleObject(HANDLE handle, DWORD time)
{
    H::Log("WaitForSingleObject %s %lu", H::ObjectName(handle), time);
    return 0;
}
HMODULE WINAPI TestGetModuleHandleA(const char *name)
{
    if (name)
        H::Log("GetModuleHandle %s", name);
    return reinterpret_cast<HMODULE>(&H::g_module);
}
DWORD WINAPI TestGetModuleFileNameA(HMODULE module, char *name, DWORD size)
{
    H::Log("GetModuleFileName %s %lu", H::ObjectName(module), size);
    std::strcpy(name, H::g_w.exe.c_str());
    return DWORD(H::g_w.exe.size());
}
BOOL WINAPI TestSetCurrentDirectoryA(const char *name)
{
    H::Log("SetCurrentDirectory %s", name);
    return TRUE;
}
char *WINAPI TestGetCommandLineA() { return &H::g_w.commandLine[0]; }
DWORD WINAPI TestGetLastError() { return H::g_w.error; }
BOOL WINAPI TestFrequency(LARGE_INTEGER *value)
{
    value->QuadPart = LONGLONG(H::g_w.frequency);
    return TRUE;
}
BOOL WINAPI TestCounter(LARGE_INTEGER *value)
{
    // (From a hundredth of a millisecond to 200 ms later each time.)
    const uint64_t ms = H::g_w.frequency / 1000;
    H::g_now += H::FI(3) ? ms * uint64_t(H::FI(20)) + uint64_t(H::FI(1000)) * ms / 1000 : ms * uint64_t(H::FI(200));
    value->QuadPart = LONGLONG(H::g_now);
    return TRUE;
}
int WINAPI TestLoadStringA(HINSTANCE module, UINT id, char *buffer, int size)
{
    H::Log("LoadString %s %u %d", H::ObjectName(module), id, size);
    std::strcpy(buffer, H::g_w.title.c_str());
    return int(H::g_w.title.size());
}
LRESULT WINAPI TestSendMessageTimeoutA(HWND window, UINT message, WPARAM w, LPARAM l, UINT flags, UINT time, DWORD_PTR *)
{
    H::Log("SendMessageTimeout %s %x %u %ld %u %u", H::ObjectName(window), message, unsigned(w), l, flags, time);
    return 1;
}
BOOL WINAPI TestSystemParametersInfoA(UINT action, UINT param, void *data, UINT flags)
{
    auto *const keys = static_cast<STICKYKEYS *>(data);
    H::Log("SystemParametersInfo %x %u size %u flags %lx, %u", action, param, keys->cbSize, action == SPI_SETSTICKYKEYS ? keys->dwFlags : 0, flags);
    if (action == SPI_GETSTICKYKEYS)
        keys->dwFlags = H::g_w.stickyFlags;
    return TRUE;
}
UINT WINAPI TestRegisterWindowMessageA(const char *name)
{
    if (H::g_ready)                                     // (The port's static initialiser runs before the test.)
        H::Log("RegisterWindowMessage %s", name);
    return 0xC123;
}
#ifdef HD2_DEDICATED
// A few messages (the first frame's none, half the others'), then none: the frame starts.
BOOL WINAPI TestPeekMessageA(MSG *message, HWND window, UINT first, UINT last, UINT flags)
{
    static int waiting;
    if (H::g_frameCount == 0)
        waiting = 0;
    if (waiting == 0)
        waiting = 1 + (H::g_frameCount ? H::FI(4) : 0);
    H::Log("PeekMessage %d %u %u %x", window == nullptr, first, last, flags);
    if (--waiting > 0) {
        std::memset(message, 0, sizeof *message);
        message->message = UINT(0x100 + waiting);
        return TRUE;
    }
    H::Log("speech sets %d", (H::g_side ? static_cast<void *>(g_speechSets) : *OriginalAt<void **>(0x008ac448)) != nullptr);
    H::NextFrame();
    return FALSE;
}
BOOL WINAPI TestTranslateMessage(const MSG *message)
{
    H::Log("TranslateMessage %x", message->message);
    return TRUE;
}
LRESULT WINAPI TestDispatchMessageA(const MSG *message)
{
    H::Log("DispatchMessage %x", message->message);
    return 0;
}
HANDLE WINAPI TestGetCurrentProcess() { return &H::g_process; }
BOOL WINAPI TestSetPriorityClass(HANDLE process, DWORD priority)
{
    H::Log("SetPriorityClass %s %lx", H::ObjectName(process), priority);
    return TRUE;
}
#endif
LONG WINAPI TestGetWindowLongA(HWND window, int index)
{
    H::Log("GetWindowLong %s %d", H::ObjectName(window), index);
    return H::g_w.windowProc ? 0x1234 : 0;
}
LONG WINAPI TestSetWindowLongA(HWND window, int index, LONG value)
{
    const LONG ours = H::g_side ? reinterpret_cast<LONG>(GameWindowProc) : 0x006dd8d0;
    H::Log("SetWindowLong %s %d %s", H::ObjectName(window), index, value == ours ? "ours" : std::to_string(value).c_str());
    return 0;
}
HWND WINAPI TestGetForegroundWindow() { return reinterpret_cast<HWND>(H::g_f.foreground ? &H::g_window : &H::g_otherWindow); }
BOOL WINAPI TestGetWindowRect(HWND window, RECT *rect)
{
    H::Log("GetWindowRect %s", H::ObjectName(window));
    *rect = H::g_w.rect;
    return TRUE;
}
HICON WINAPI TestLoadIconA(HINSTANCE module, const char *name)
{
    H::Log("LoadIcon %s %lu", H::ObjectName(module), reinterpret_cast<unsigned long>(name));
    return reinterpret_cast<HICON>(&H::g_iconObject);
}
DWORD WINAPI TestSetClassLongA(HWND window, int index, LONG value)
{
    H::Log("SetClassLong %s %d %s", H::ObjectName(window), index, H::ObjectName(reinterpret_cast<void *>(value)));
    return 0;
}
BOOL WINAPI TestSetWindowPos(HWND window, HWND after, int x, int y, int w, int h, UINT flags)
{
    H::Log("SetWindowPos %s %s %d %d %d %d %x", H::ObjectName(window), H::ObjectName(after), x, y, w, h, flags);
    return TRUE;
}
HWND WINAPI TestSetFocus(HWND window)
{
    H::Log("SetFocus %s", H::ObjectName(window));
    return nullptr;
}
MMRESULT WINAPI TestTimeSetEvent(UINT delay, UINT resolution, LPTIMECALLBACK callback, DWORD_PTR user, UINT flags)
{
    H::Log("timeSetEvent %u %u %s %lu %x", delay, resolution, H::ObjectName(reinterpret_cast<void *>(callback)), static_cast<unsigned long>(user), flags);
    return 1;
}
LRESULT WINAPI TestCallWindowProcA(WNDPROC proc, HWND window, UINT message, WPARAM w, LPARAM l)
{
    H::Log("CallWindowProc %lx %s %x %x %lx", reinterpret_cast<unsigned long>(proc), H::ObjectName(window), message, unsigned(w), l);
    return LRESULT(message * 3 + w);
}
BOOL WINAPI TestShowWindow(HWND window, int show)
{
    H::Log("ShowWindow %s %d", H::ObjectName(window), show);
    return TRUE;
}
BOOL WINAPI TestSetForegroundWindow(HWND window)
{
    H::Log("SetForegroundWindow %s", H::ObjectName(window));
    return TRUE;
}
intptr_t __cdecl TestSpawnl(int mode, const char *path, const char *arg0, ...)
{
    va_list args;
    va_start(args, arg0);
    const intptr_t r = H::SpawnLog(mode, path, arg0, args);
    va_end(args);
    return r;
}
unsigned int __cdecl TestControlfp(unsigned int value, unsigned int mask)
{
    H::Log("_controlfp %x %x", value, mask);
    return value;
}
namespace std {
void TestSrand(unsigned seed)
{
    H::Log("srand %u, the next number was %d", seed, std::rand());
    std::srand(seed);
}
time_t TestTime(time_t *) { return 1234567; }
}  // namespace std

// ---- the port's side ----
uint32_t g_gameRole, g_graphFlags;
C_SpeechSets *g_speechSets;
C_FrameListener **g_frameListenersBegin, **g_frameListenersEnd;
void (*g_fatalErrorHandler)(const char *report);
void OnFatalError(const char *) {}
IGraph *TestGetIGraph() { return static_cast<IGraph *>(H::MyGraph()); }
I3D_driver *TestI3DGetDriver() { return static_cast<I3D_driver *>(H::MyDriver()); }
extern "C" {
ISND_driver *ISndGetDriver() { return static_cast<ISND_driver *>(H::MySound()); }
bool TEV(const char *who, int version) { return H::MyTev(who, version); }
void dbgPrintf(const char *text, ...) { H::MyDbgPrintf(text); }
}
C_DtaArchive *RW_DATA_CALL dtaCreate(const char *name) { return H::MyCreate(name); }
void InitProtectionTables() {}
C_GEffectsModule *GetGEffects() { return static_cast<C_GEffectsModule *>(H::O_GetGEffects()); }
C_game *GetGame() { return static_cast<C_game *>(H::O_GetGame()); }
int ShowMessage(const char *text, const char *title, unsigned int flags) { return H::O_ShowMessage(text, title, flags); }
const char *GetCDKey() { return H::O_GetCdKey(nullptr); }
bool ValidateCDKey(const char *key) { return H::O_ValidateCdKey(key) != 0; }
void InitControls(C_Controls &controls) { H::O_InitControls(&controls); }
void BindControls(C_Controls &controls, IGraph *graph, C_FrameListener **listeners, unsigned count)
{
    H::O_BindControls(&controls, graph, listeners, count);
}
void C_Controls::Update(bool all) { H::O_ControlsUpdate(this, all); }
void LoadGameTexts(const char *language) { H::O_LoadTexts(nullptr, language); }
void AddDataDirectory(const char *path, E_DataDirectory type) { H::O_AddDirectory(path, type); }
void InitUnknown8CA4C8() { H::InitUnknown(); }
void FreeUnknown8CA4C8() { H::FreeUnknown(); }
void InitHumanAnimTables() { H::AnimInit(); }
void DoneHumanAnimTables() { H::AnimDone(); }
void ModuleManager::BroadcastInit() { H::ModulesInit(); }
void ModuleManager::BroadcastDone() { H::ModulesDone(); }
void C_NetGame::Init() { H::NetInit(this); }
void C_NetGame::Shutdown() { H::NetShutdown(this); }
void C_NetGame::ReceiveMessages(int time, bool first) { H::NetReceive(this, time, first); }
void C_NetGame::SendMessages(int time) { H::NetSend(this, time); }
void C_GameProfile::FreeObjects() { H::FreeProfile(this); }
C_str C_GameProfile::GetLanguage() { return C_str(H::g_w.language.c_str()); }
template <> void C_ResourceCache<I3D_model>::Clear()
{
    H::Log("%s cache forgotten", static_cast<void *>(this) == static_cast<void *>(&g_modelCache) ? "model" : "version");
}
template <> void C_ResourceCache<I3D_sound>::Clear() { H::Log("sound cache forgotten"); }
template <> void C_ResourceCache<I3D_shadow>::Clear() { H::Log("shadow cache forgotten"); }
void C_SpeechSets::Clear() { H::Log("speech sets cleared"); }
C_SpeechSets *C_Human::GetSpeechSets()
{
    if (!g_speechSets)
        g_speechSets = new C_SpeechSets();
    return g_speechSets;
}
C_CommandProcessor::~C_CommandProcessor() { H::P_Delete(nullptr, 77); }
C_CommandProcessor *GetCommandProcessor()
{
    if (!H::g_portProcessor)
        H::Log("command processor made");
    H::g_portProcessor = true;
    return static_cast<C_CommandProcessor *>(::operator new(sizeof(C_CommandProcessor)));
}
void ClearCommandProcessor() { H::g_portProcessor = false; }
C_GameApp::C_GameApp() { H::O_AppConstruct(reinterpret_cast<uint8_t *>(this)); }
C_GameApp::~C_GameApp() { H::O_AppDestroy(this); }
bool C_GameApp::Init(bool resume) { return H::O_AppInit(this, resume) != 0; }
void C_GameApp::Shutdown() { H::O_AppShutdown(this); }
void C_GameApp::RenderState() { H::O_AppRender(this); }
bool C_GameApp::UpdateServer(int time) { return H::O_AppServer(this, time) != 0; }
bool C_GameApp::UpdateClient(int time) { return H::O_AppClient(this, time) != 0; }
void C_GameApp::RestartMission() { H::O_AppRestart(this); }
bool C_GameApp::SaveCommand() { return H::O_AppSave(this) != 0; }
bool C_GameApp::LoadCommand() { return H::O_AppLoad(this) != 0; }
bool C_GameApp::LoadFromMenu() { return H::O_AppFromMenu(this) != 0; }
#ifdef HD2_DEDICATED
int g_netMaxFreq = 20;
void RunAutoRestartWatchdog() { H::O_Watchdog(); }
#endif

namespace H {

// ---- the steps ----
enum { OP_WINMAIN, OP_RUN, OP_INIT, OP_SHUTDOWN, OP_LIMIT, OP_MESSAGE, OP_POLLING, OP_REGISTER, OP_COUNT };
const char *const OP_NAMES[] = {"WinMain", "RunGame", "InitGame", "ShutdownGame", "LimitFrameTime", "window message", "SetKeyboardPolling", "register message"};
struct S_Op {
    int kind;
    uint32_t a, b, c, d;
};
int g_opCounts[OP_COUNT], g_framesRun;

std::string RandomSetup()
{
    S_LS3DSetup s;
    for (size_t i = 0; i < sizeof s; ++i)
        reinterpret_cast<uint8_t *>(&s)[i] = uint8_t(P(0.5) ? U32() : U32() & 1);
    s.version = 0x0C;
    s.antialiasing = uint8_t(I(0, 5));
    s.soundQuality = uint8_t(I(0, 5));
    s.soundDisabled = P(0.2);
    std::string data = Raw(&s, sizeof s);
    if (P(0.1))
        data.resize(size_t(I(0, 60)));
    return data;
}
S_World RandomWorld()
{
    S_World w;
    for (S_Setup &s : w.setup) {
        s.key = P(0.95);
        s.value = P(0.95);
        s.data = RandomSetup();
    }
    w.exe = Pick({"C:\\Games\\HD2\\hd2.exe", "hd2.exe", "D:\\hd2.exe", "T:\\a.b\\c d\\game.exe"});
    w.commandLine = std::string("\"hd2.exe\"") + Pick({"", "", "", " -c server.txt", " -join 1.2.3.4", " -c x -join y", " -cmd a", " -x", " -autorestart", "-autorestart 5"});
    w.title = Pick({"Hidden & Dangerous 2", "", "Game"});
    w.language = Pick({"English", "Czech", "German", ""});
    w.computer = Pick({"PC", "MY-COMPUTER", "a"});
    w.tev = P(0.97);
    w.graph = P(0.97);
    w.i3d = w.graph;
    w.sound = w.graph;
    w.graphInit = P(0.95);
    w.i3dInit = P(0.95);
    w.appInit = P(0.95);
    w.openFails = P(0.2);
    w.processor = P(0.3);
    w.speech = P(0.3);
    w.windowProc = P(0.85);
    w.mutex = P(0.9);
    w.closes = P(0.8);
    w.archives = P(0.3) ? 0xFFFFFFFF : U32();
    w.screenshots = P(0.5) ? 0 : I(0, 12);
    w.frames = I(1, 12);
    w.error = Pick({0ul, 0ul, 0ul, 183ul, 5ul, 2ul});
    w.stickyFlags = P(0.5) ? U32() : uint32_t(I(0, 7));
    w.cdKey = 2;   // (1.12-improved, X4: the port starts without a key; the original only with a right one.)
    w.runResult = Pick({1, 1, -1, 2});
    w.frequency = Pick({uint64_t(1000000), uint64_t(3579545), uint64_t(10000000), uint64_t(2400000000u)});
    w.counter = uint64_t(U32()) << I(0, 16);
    w.windowCfg = P(0.2) ? std::string() : Pod(I(-100, 2000)) + Pod(I(-100, 2000)) + (P(0.2) ? "more" : "");
    w.rect = RECT{I(-50, 500), I(-50, 500), I(600, 900), I(600, 900)};
    w.graphFlags = U32();
    w.frameSeed = U32();
    w.listeners = uint32_t(I(0, 4));
    w.maxFreq = P(0.7) ? I(10, 100) : I(1, 1500);
    for (size_t i = 0; i < sizeof w.viewport; ++i)
        reinterpret_cast<uint8_t *>(&w.viewport)[i] = uint8_t(U32() & 0x3F);
    return w;
}
S_Op RandomOp()
{
#ifndef HD2_DEDICATED
    static const int kinds[] = {OP_WINMAIN, OP_RUN, OP_RUN, OP_INIT, OP_SHUTDOWN, OP_LIMIT, OP_LIMIT, OP_MESSAGE, OP_MESSAGE, OP_POLLING, OP_REGISTER};
#else
    static const int kinds[] = {OP_WINMAIN, OP_RUN, OP_RUN, OP_INIT, OP_SHUTDOWN, OP_LIMIT, OP_LIMIT};
#endif
    return S_Op{Pick(kinds), U32(), U32(), U32(), U32()};
}

// RunGame's first bytes, on each side (a jump to the test's for WinMain's step).
uint8_t *RunGameStart() { return g_side ? reinterpret_cast<uint8_t *>(reinterpret_cast<void *>(&RunGame)) : OriginalAt<uint8_t *>(0x006dceb0); }
struct S_RunPatch {
    uint8_t saved[5];
    uint8_t *at;
    S_RunPatch() : at(RunGameStart())
    {
        DWORD old;
        VirtualProtect(at, 5, PAGE_EXECUTE_READWRITE, &old);
        std::memcpy(saved, at, 5);
        const int32_t to = int32_t(reinterpret_cast<uint8_t *>(reinterpret_cast<void *>(&FakeRunGame)) - (at + 5));
        at[0] = 0xE9;
        std::memcpy(at + 1, &to, 4);
        FlushInstructionCache(GetCurrentProcess(), at, 5);
    }
    ~S_RunPatch()
    {
        std::memcpy(at, saved, 5);
        FlushInstructionCache(GetCurrentProcess(), at, 5);
    }
};

template <class T> T Var(uint32_t original, const T &port) { return g_side ? port : *OriginalAt<T *>(original); }
void Snap()
{
    Log("setup %s", Hex(g_side ? Raw(&g_setup, sizeof g_setup) : Raw(OriginalAt<void *>(0x008aedf8), 0x23)).c_str());
#ifndef HD2_DEDICATED
    Log("instance %s mutex %s event %s low %d micros %u remainder %d proc %lx message %x poll %d graph flags %x info %x", ObjectName(Var<HINSTANCE>(0x008aedf4, g_instance)),
        ObjectName(Var<HANDLE>(0x008aee38, g_instanceMutex)), ObjectName(Var<HANDLE>(0x008aee20, g_frameTimerEvent)), int(Var<bool>(0x008aee28, g_lowPriority)),
        Var<uint32_t>(0x008aee2c, g_lastFrameMicros), Var<int>(0x008aee30, g_timeScaleRemainder), Var<LONG>(0x008aee3c, g_originalWndProc),
        Var<UINT>(0x008aee34, g_activateMessage), int(Var<bool>(0x00843534, g_pollKeyboard)), Var<uint32_t>(0x00981e6c, g_graphFlags), g_info.flags);
#else   // (the server has no mutex, low priority, window procedure, message or keyboard flag)
    Log("instance %s event %s micros %u remainder %d graph flags %x info %x", ObjectName(Var<HINSTANCE>(0x008aedf4, g_instance)),
        ObjectName(Var<HANDLE>(0x008aee20, g_frameTimerEvent)), Var<uint32_t>(0x008aee2c, g_lastFrameMicros), Var<int>(0x008aee30, g_timeScaleRemainder),
        Var<uint32_t>(0x00981e6c, g_graphFlags), g_info.flags);
#endif
    std::string text = "archives";
    for (int i = 0; i < 16; ++i) {
        const S_Archive *a = reinterpret_cast<const S_Archive *>(g_side ? g_archives[i] : OriginalAt<C_DtaArchive **>(0x008aeb08)[i]);
        text += a ? " " + std::to_string(a->index) : " -";
    }
    g_log.push_back(text);
    const auto handler = g_side ? reinterpret_cast<void *>(g_fatalErrorHandler) : *OriginalAt<void **>(0x008bf0e4);
    Log("handler %s speech sets %d processor %d", (g_side ? handler == reinterpret_cast<void *>(OnFatalError) : handler && OriginalFunction(reinterpret_cast<uint32_t>(handler)) == 0x006e1ad0) ? "ours" : handler ? "?" : "none",
        int((g_side ? static_cast<void *>(g_speechSets) : *OriginalAt<void **>(0x008ac448)) != nullptr), int(g_side ? g_portProcessor : *OriginalAt<void **>(0x0098c0fc) != nullptr));
}

void Run(int side, const S_Op &op)
{
    const bool o = side == 0;
    g_opCounts[op.kind] += side;
    g_frameRng.seed(op.d);
    g_frameCount = 0;
    const HINSTANCE instance = reinterpret_cast<HINSTANCE>(&g_instanceObject);
    switch (op.kind) {
    case OP_WINMAIN: {
        S_RunPatch patch;
        char arguments[] = "-x the rest";
        using T = int(WINAPI *)(HINSTANCE, HINSTANCE, char *, int);
        Log("-> %d", o ? OriginalAt<T>(0x006dd920)(instance, nullptr, arguments, 1) : PortWinMain(instance, nullptr, arguments, 1));
        break;
    }
    case OP_RUN:
        g_f = S_Frame();
        g_f.foreground = op.a & 1;
        PutRole(op.a & 2 ? 7 : op.a >> 2 & 7);
        Log("-> %d", o ? OriginalAt<int(__cdecl *)()>(0x006dceb0)() : RunGame());
        g_framesRun += side ? g_frameCount : 0;
        Log("app the one of GetGameApp %d", (o ? OriginalAt<void *(__cdecl *)()>(0x006dcd10)() : GetGameApp()) == g_app);
        break;
    case OP_INIT:
        Log("-> %u", o ? OriginalAt<uint32_t(__stdcall *)(HINSTANCE)>(0x006dc390)(instance) & 0xFF : uint32_t(InitGame(instance)));
        break;
    case OP_SHUTDOWN:
        // (Without the engine no window to ask for its place.)
        g_writeFails = g_w.openFails || !g_w.graph;
        o ? OriginalAt<void(__cdecl *)()>(0x006dc770)() : ShutdownGame();
        break;
    case OP_LIMIT: {
        const uint32_t least = op.a % 30, most = op.b % 4 ? 100 : least + op.b / 4 % 60;
        Log("-> %u", o ? OFast<uint32_t>(0x006dcd20, least, most) : LimitFrameTime(least, most));
        break;
    }
#ifndef HD2_DEDICATED
    case OP_MESSAGE: {
        const UINT message = op.a % 2 ? 0xC123 : op.a % 0x400;
        const HWND window = reinterpret_cast<HWND>(&g_window);
        Log("-> %ld", o ? OriginalAt<LRESULT(CALLBACK *)(HWND, UINT, WPARAM, LPARAM)>(0x006dd8d0)(window, message, op.b, LPARAM(op.c))
                        : GameWindowProc(window, message, op.b, LPARAM(op.c)));
        break;
    }
    case OP_POLLING:
        o ? OFast<void, uint32_t>(0x006dcea0, op.a & 1) : SetKeyboardPolling(op.a & 1);
        break;
    case OP_REGISTER:
        if (o)
            OriginalAt<void(__cdecl *)()>(0x006dd8b0)();
        else
            new (&g_registerActivateMessage) S_RegisterActivateMessage();
        break;
#endif
    default:
        break;
    }
    Snap();
    SnapFiles();
}

void TestRound()
{
    g_w = RandomWorld();
    std::vector<S_Op> ops;
    for (int n = I(1, 5); n > 0; --n)
        ops.push_back(RandomOp());
    std::map<std::string, std::string> files;
    if (!g_w.windowCfg.empty())
        files["window.cfg"] = g_w.windowCfg;
    const uint32_t seed = U32();
    std::vector<std::string> logs[2];
    for (int side = 0; side < 2; ++side) {
        StartSide(side, files);
        g_writeFails = g_w.openFails;
        g_now = g_w.counter;
        g_setupRan = false;
        g_archiveCount = 0;
        g_info.flags = g_w.graphFlags;
        g_f = S_Frame();
        std::srand(seed);
        std::memset(g_appBytes, 0, sizeof g_appBytes);
        for (uint32_t i = 0; i < 4; ++i) {
            g_listenerObjects[i] = S_Listener{g_listenerVt[side], int(i)};
            g_listenerList[i] = &g_listenerObjects[i];
        }
        *reinterpret_cast<void ***>(g_stateBytes) = g_stateVt[side];
        void **const first = g_w.listeners ? g_listenerList : nullptr, **const last = first ? g_listenerList + g_w.listeners - 1 : nullptr;
        S_LS3DSetup defaults = {0x0C, 0, 1024, 768, 32, 0, 0, 0, 0, 0, 1, 0, 0, 1, 1, 1, 0, 0, 0, 1, 1, 4, 0};
#ifdef HD2_DEDICATED   // (no registry on the server: half the rounds another set-up in the variable itself)
        if (g_w.setup[1].key && g_w.frameSeed & 2)
            std::memcpy(&defaults, g_w.setup[0].data.data(), std::min(g_w.setup[0].data.size(), sizeof defaults));
#endif
        if (side) {
            g_setup = defaults;
            g_instance = nullptr;
            g_instanceMutex = g_frameTimerEvent = nullptr;
            g_lowPriority = false;
            g_lastFrameMicros = 0;
            g_timeScaleRemainder = 0;
            g_originalWndProc = 0;
            g_activateMessage = 0xC123;
            g_pollKeyboard = true;
            g_graphFlags = 0;
            std::memset(g_archives, 0, sizeof g_archives);
            g_fatalErrorHandler = nullptr;
            g_speechSets = g_w.speech ? new C_SpeechSets() : nullptr;
            g_portProcessor = g_w.processor;
            g_frameListenersBegin = reinterpret_cast<C_FrameListener **>(first);
            g_frameListenersEnd = reinterpret_cast<C_FrameListener **>(last);
#ifdef HD2_DEDICATED
            g_netMaxFreq = g_w.maxFreq;
#endif
        } else {
            std::memcpy(OriginalAt<void *>(0x008aedf8), &defaults, sizeof defaults);
            for (uint32_t at : {0x008aedf4, 0x008aee38, 0x008aee20, 0x008aee2c, 0x008aee30, 0x008aee3c, 0x00981e6c, 0x008bf0e4})
                if (OriginalHas(at))
                    *OriginalAt<uint32_t *>(at) = 0;
#ifndef HD2_DEDICATED
            *OriginalAt<bool *>(0x008aee28) = false;
            *OriginalAt<uint32_t *>(0x008aee34) = 0xC123;
            *OriginalAt<bool *>(0x00843534) = true;
            *OriginalAt<void ***>(0x008aeb4c) = first;
            *OriginalAt<void ***>(0x008aeb50) = last;
#else
            *OriginalAt<int *>(DS_ONLY(0x009DB8D8)) = g_w.maxFreq;
#endif
            std::memset(OriginalAt<void *>(0x008aeb08), 0, 64);
            *OriginalAt<void **>(0x008ac448) = g_w.speech ? std::calloc(1, 0x424) : nullptr;
            *OriginalAt<void **>(0x0098c0fc) = g_w.processor ? &g_processorObject : nullptr;
            *OriginalAt<void **>(0x008aea30) = g_settingsBytes;
        }
        for (const S_Op &op : ops) {
            Log("-- %s", OP_NAMES[op.kind]);
            Run(side, op);
        }
        logs[side].swap(g_log);
    }
    CompareLogs(logs[0], logs[1]);
    ShowLogs(logs[0], logs[1]);
}

// The copy protection's call: where the window was pushed before it (push eax; mov [reg], eax; call), it is popped.
extern "C" void AppProtection();
asm(".text\n"
    ".globl _AppProtection\n"
    "_AppProtection:\n"
    "    movl (%esp), %eax\n"
    "    cmpb $0x89, -8(%eax)\n"
    "    movl $0, %eax\n"
    "    jne 1f\n"
    "    ret $4\n"
    "1:  ret\n");

template <class T> const void *Fn(T *f) { return reinterpret_cast<const void *>(f); }
void SetUp()
{
    SetUpProfileKit();
    const S_Redirect redirects[] = {
        {0x007e530e, Fn(MyGraph)}, {0x007e529c, Fn(MyDriver)}, {0x007e531a, Fn(MySound)}, {0x007e5374, Fn(MyTev)},
        {0x007e52d8, Fn(MyDbgPrintf)}, {0x007e53b6, Fn(MyCreate)}, {0x007e205a, Fn(TestCoInitializeEx)},
        {0x007e2060, Fn(TestCoUninitialize)}, {0x006ea270, Fn(O_Protection)}, {0x0048da60, Fn(ModulesInit)},
        {0x0048da80, Fn(ModulesDone)}, {0x00783420, Fn(AnimInit)}, {0x00783680, Fn(AnimDone)},
        {0x006e8960, Fn(InitUnknown)}, {0x006e8970, Fn(FreeUnknown)}, {0x0072e570, Fn(NetInit)},
        {0x0072e830, Fn(NetShutdown)}, {0x0072c780, Fn(NetReceive)}, {0x0072d240, Fn(NetSend)},
        {0x006b6330, Fn(FreeProfile)}, {0x006b6ad0, Fn(O_GetLanguage)}, {0x006b13b0, Fn(O_LoadTexts)},
        {0x006c7340, Fn(O_InitControls)}, {0x006c7010, Fn(O_BindControls)}, {0x006c7bc0, Fn(O_ControlsUpdate)},
        {0x006edb30, Fn(O_AddDirectory)}, {0x006ed2a0, Fn(O_ShowMessage)}, {0x00732000, Fn(O_GetCdKey)},
        {0x007350a0, Fn(O_ValidateCdKey)}, {0x00486510, Fn(O_GetGEffects)}, {0x006987d0, Fn(O_GetGame)},
        {0x006c0a70, Fn(O_AppConstruct)}, {0x006c0ab0, Fn(O_AppDestroy)}, {0x006c0b40, Fn(O_AppInit)},
        {0x006c0bf0, Fn(O_AppShutdown)}, {0x006c34b0, Fn(O_AppRender)}, {0x006c3420, Fn(O_AppServer)},
        {0x006c2410, Fn(O_AppClient)}, {0x006c4200, Fn(O_AppRestart)}, {0x006c3c20, Fn(O_AppSave)},
        {0x006c3550, Fn(O_AppLoad)}, {0x006c43a0, Fn(O_AppFromMenu)}, {0x006c5640, Fn(O_EraseNames)},
        {0x006c54c0, Fn(O_EraseNames)}, {0x006c5330, Fn(O_EraseNames)}, {0x006c5320, Fn(O_Begin)},
        {0x006c55a0, Fn(O_EraseEntries)}, {0x005afd60, Fn(O_ClearSpeech)}, {0x007426a0, Fn(P_Construct)},
        {0x007f9738, Fn(TestSpawnl)}, {0x007e81b0, Fn(O_Chdir)}, {0x007e6386, Fn(O_Srand)},
        {0x007e767a, Fn(O_Time)}, {0x007e777d, Fn(TestControlfp)},
    };
    for (const S_Redirect &r : redirects)
        RedirectOriginal(r.at, r.to);
#ifdef HD2_DEDICATED
    RedirectOriginal(DS_ONLY(0x007AB1A0), Fn(O_Watchdog));
#endif
    const struct {
        uint32_t slot;
        const void *function;
    } imports[] = {
        {0x0080f000, Fn(TestRegCloseKey)}, {0x0080f004, Fn(TestRegQueryValueExA)}, {0x0080f014, Fn(TestRegOpenKeyA)},
        {0x0080f164, Fn(TestCreateMutexA)}, {0x0080f168, Fn(TestCreateEventA)}, {0x0080f16c, Fn(TestGetCurrentThread)},
        {0x0080f170, Fn(TestSetThreadPriority)}, {0x0080f174, Fn(TestGetComputerNameA)}, {0x0080f178, Fn(TestFindFirstFileA)},
        {0x0080f17c, Fn(TestFindClose)}, {0x0080f180, Fn(TestCloseHandle)}, {0x0080f184, Fn(TestWaitForSingleObject)},
        {0x0080f188, Fn(TestGetModuleHandleA)}, {0x0080f18c, Fn(TestGetModuleFileNameA)}, {0x0080f194, Fn(TestGetCommandLineA)},
        {0x0080f19c, Fn(TestGetLastError)}, {0x0080f1c4, Fn(TestFrequency)}, {0x0080f1c8, Fn(TestCounter)},
        {0x0080f394, Fn(TestLoadStringA)}, {0x0080f39c, Fn(TestSendMessageTimeoutA)}, {0x0080f3a0, Fn(TestSystemParametersInfoA)},
        {0x0080f3a4, Fn(TestSetForegroundWindow)}, {0x0080f3a8, Fn(TestCallWindowProcA)}, {0x0080f3ac, Fn(TestRegisterWindowMessageA)},
        {0x0080f3b0, Fn(TestGetWindowLongA)}, {0x0080f3b4, Fn(TestSetWindowLongA)}, {0x0080f3b8, Fn(TestGetForegroundWindow)},
        {0x0080f3bc, Fn(TestGetWindowRect)}, {0x0080f3c0, Fn(TestLoadIconA)}, {0x0080f3c4, Fn(TestSetClassLongA)},
        {0x0080f3c8, Fn(TestSetWindowPos)}, {0x0080f3cc, Fn(TestSetFocus)}, {0x0080f3d4, Fn(SetRect)},
        {0x0080f3dc, Fn(TestShowWindow)}, {0x0080f3fc, Fn(TestTimeSetEvent)},
#ifndef HD2_DEDICATED
        {0x00a59000, Fn(AppProtection)},
#else
        {DS_ONLY(0x009EA988), Fn(TestGetCurrentProcess)}, {DS_ONLY(0x009EA98C), Fn(TestSetPriorityClass)},
        {DS_ONLY(0x009EACC4), Fn(TestPeekMessageA)}, {DS_ONLY(0x009EACC8), Fn(TestTranslateMessage)},
        {DS_ONLY(0x009EACCC), Fn(TestDispatchMessageA)},
#endif
    };
    for (const auto &i : imports) {
        if (!OriginalHas(i.slot))                      // (the server does not import it)
            continue;
        DWORD old;
        VirtualProtect(OriginalAt<void *>(i.slot), 4, PAGE_EXECUTE_READWRITE, &old);
        *OriginalAt<const void **>(i.slot) = i.function;
    }
    static uint32_t head[4];                            // (the name maps' heads, read inline)
    *OriginalAt<void **>(0x008aed6c) = head;
    *OriginalAt<void **>(0x008aeda8) = head;
    *OriginalAt<void **>(0x008aecb8) = head;
    *OriginalAt<void **>(0x008aecf4) = head;

    // (One line each: ds_translate.py moves them to the server engine's slots.)
    g_graphVt[0x00 / 4] = const_cast<void *>(Fn(G_Init));
    g_graphVt[0x04 / 4] = const_cast<void *>(Fn(G_GetInfo));
    g_graphVt[0x08 / 4] = const_cast<void *>(Fn(G_SetFlags));
    g_graphVt[0x10 / 4] = const_cast<void *>(Fn(G_Close));
    g_graphVt[0x14 / 4] = const_cast<void *>(Fn(G_Messages));
    g_graphVt[0x18 / 4] = const_cast<void *>(Fn(G_ScrnX));
    g_graphVt[0x1C / 4] = const_cast<void *>(Fn(G_ScrnY));
    g_graphVt[0x34 / 4] = const_cast<void *>(Fn(G_SaveShot));
    g_graphVt[0x48 / 4] = const_cast<void *>(Fn(G_GetHwnd));
    g_graphVt[0x50 / 4] = const_cast<void *>(Fn(G_SetAppName));
    g_graphVt[0x64 / 4] = const_cast<void *>(Fn(G_Clear));
    g_graphVt[0x70 / 4] = const_cast<void *>(Fn(G_Flip));
    g_graphVt[0x7C / 4] = const_cast<void *>(Fn(G_SetViewport));
    g_graphVt[0x80 / 4] = const_cast<void *>(Fn(G_GetViewport));
    g_graphVt[0x90 / 4] = const_cast<void *>(Fn(G_InitInput));
    g_graphVt[0x9C / 4] = const_cast<void *>(Fn(G_ReadKeyboard));
    g_graphVt[0xA0 / 4] = const_cast<void *>(Fn(G_GetKey));
    g_graphVt[0xE8 / 4] = const_cast<void *>(Fn(G_BeginFrame));
    g_graphVt[0x108 / 4] = const_cast<void *>(Fn(G_ReadTimer));
    g_driverVt[0x00 / 4] = const_cast<void *>(Fn(D_Init));
    g_driverVt[0x04 / 4] = const_cast<void *>(Fn(D_Close));
    g_driverVt[0x0C / 4] = const_cast<void *>(Fn(D_Tick));
    for (void *&s : g_soundVt)
        s = const_cast<void *>(Fn(N_Other));
    g_soundVt[1] = const_cast<void *>(Fn(N_Init));
    g_soundVt[2] = const_cast<void *>(Fn(N_Close));
    for (void *&s : g_archiveVt)
        s = const_cast<void *>(Fn(A_Other));
    g_archiveVt[2] = const_cast<void *>(Fn(A_Release));
    g_archiveVt[3] = const_cast<void *>(Fn(A_XorKey));
    g_archiveVt[4] = const_cast<void *>(Fn(A_GetKey));
    // (g++'s classes have two destructors: the port's slots are one further.)
    for (int side = 0; side < 2; ++side) {
        for (void *&s : g_listenerVt[side])
            s = const_cast<void *>(Fn(L_Other));
        for (void *&s : g_stateVt[side])
            s = const_cast<void *>(Fn(L_Other));
        for (void *&s : g_effectsVt[side])
            s = const_cast<void *>(Fn(L_Other));
        g_listenerVt[side][0x58 / 4 + side] = const_cast<void *>(Fn(L_OnFrame));
        g_stateVt[side][0x20 / 4 + side] = const_cast<void *>(Fn(T_GetState));
        g_effectsVt[side][0x9C / 4 + side] = const_cast<void *>(Fn(E_TimeScale));
    }
    g_processorVt[0] = g_processorVt[1] = const_cast<void *>(Fn(P_Nothing));
    g_processorVt[2] = const_cast<void *>(Fn(P_Delete));
    g_settingsStorage = reinterpret_cast<S_MultiplayerSettings ***>(&g_settingsPointer);
    g_ready = true;
    g_log.clear();
    // The variables' first values (the set-up's from the original's static initialiser).
    OriginalAt<void(__cdecl *)()>(0x006db380)();
    CHECK(Raw(OriginalAt<void *>(0x008aedf8), 0x23) == Raw(&g_setup, sizeof g_setup), "the set-up's defaults");
#ifndef HD2_DEDICATED
    CHECK(*OriginalAt<bool *>(0x00843534) == g_pollKeyboard, "the keyboard polled from the start");
#endif
}

}  // namespace H
asm(".comm _g_mpSettings, 4, 2\n");

int main()
{
    using namespace H;
    int exitCode = 0;
    if (!StartKit("app_diff", exitCode))
        return exitCode;
    SetUp();
    const int rounds = Rounds();
    g_case = "App";
    for (g_round = 0; g_round < rounds; ++g_round)
        TestRound();
    std::printf("app_diff: steps");
    for (int k = 0; k < OP_COUNT; ++k)
        std::printf("%s %s %d", k ? "," : "", OP_NAMES[k], g_opCounts[k]);
    std::printf(", frames %d\napp_diff: %d checks, %d failures\n", g_framesRun, checks, failures);
    return failures != 0;
}
