#include "game/app.h"

#include <cfloat>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include "common/win_shim.h"
#if !LS3D_POSIX
#include <process.h>

#include <objbase.h>
#include <mmsystem.h>
#endif

#include "common/c_str.h"
#include "common/chunk.h"
#include "game/game.h"
#include "game/human.h"
#include "game/human_anim_tables.h"
#include "game/module.h"
#include "game/pending.h"
#include "game/profile.h"
#include "game/console.h"
#include "game/copy_protection.h"
#include "game/crash_report.h"
#include "ls3d/i3d.h"
#include "ls3d/igraph.h"
#include "ls3d/rw_data.h"
#include "net/net_autorestart.h"
#ifdef HD2_DEDICATED
#include "net/rpc_game.h"
#endif
#include "net/transport_backends.h"
#include "script/script_module.h"

// The engine's diagnostic event schema (header only: this module keeps its own stream; nothing
// crosses the DLL boundary). Off unless LS3DF.ini [Diagnostics] Events=1.
#include "../../ls3df/src/diag/events.h"
#include "common/ms_rand.h"
#if LS3D_PORTABLE
#include <string>
#include <vector>
#include "game/setup_settings.h"
#if LS3D_POSIX && !defined(_WIN32)
#include <dlfcn.h>
#endif
#endif
namespace diag = ls3d::diag;

static void LoadStringResource(HINSTANCE module, UINT id, LPSTR buffer, int size)    // 0x006ed840 (DS 0x00738bd0)
{
#if !LS3D_POSIX
    LoadStringA(module, id, buffer, size);
#else
    // No resources off Windows: hd2.rc's one string, the window's caption (3).
    (void)module;
    std::snprintf(buffer, static_cast<size_t>(size), "%s", id == 3 ? "HIDDEN & DANGEROUS II" : "");
#endif
}

// Note: the original interleaves calls into the copy-protection layer and shuffled
// indirection tables with this code. They have no effect on the game logic and are
// not reproduced (game/copy_protection.h).

S_LS3DSetup g_setup = {                            // 0x008aedf8, defaults from 0x006db380
    0x0C, 0, 1024, 768, 32, 0,
    0, 0, 0, 0, 1, 0,
    0, 1, 1, 1,
    0, 0, 0, 1,
    1, 4, 0,
};
HINSTANCE g_instance;                              // 0x008aedf4

// Microseconds from the performance counter (exported; the meleeTracker's sighting timestamps use its low half).
uint64_t MicrosecondsNow()
{
    LARGE_INTEGER frequency, counter;
    QueryPerformanceFrequency(&frequency);
    QueryPerformanceCounter(&counter);
    return static_cast<uint64_t>(counter.QuadPart) * 1000000ull / static_cast<uint64_t>(frequency.QuadPart);
}

#if !LS3D_POSIX
namespace {

// (1.12-improved) The user's Sticky Keys setting as it was at start-up, and its restoring (by WinMain on exit, by the
// crash handler on a crash).
STICKYKEYS g_savedStickyKeys = {sizeof(STICKYKEYS), 0};

void RestoreStickyKeys()
{
    SystemParametersInfoA(SPI_SETSTICKYKEYS, sizeof(g_savedStickyKeys), &g_savedStickyKeys, 0);
}

} // namespace
#endif

namespace {

const char REGISTRY_KEY[] = "Software\\Illusion Softworks\\Hidden & Dangerous 2";
const char INSTANCE_GUID[] = "D54BD597-ACC7-4870-9122-C1D03E7F617D";   // 0x00843548

#if !LS3D_POSIX
UINT g_activateMessage;                            // 0x008aee34  broadcast to the running instance
HANDLE g_instanceMutex;                            // 0x008aee38
#endif
HANDLE g_frameTimerEvent;                          // 0x008aee20
C_GameApp *g_gameApp;                              // 0x008aee24
bool g_lowPriority;                                // 0x008aee28
uint32_t g_lastFrameMicros;                        // 0x008aee2c
int g_timeScaleRemainder;                          // 0x008aee30
#if !LS3D_POSIX
LONG_PTR g_originalWndProc;                        // 0x008aee3c
#endif
bool g_pollKeyboard = true;                        // 0x00843534
C_DtaArchive *g_archives[16];                      // 0x008aeb08

// Make the executable's directory the working directory.  0x006dc330
void SetCurrentDirectoryToExe()
{
    char path[1000];
    GetModuleFileNameA(g_instance, path, sizeof(path));
    if (char *slash = std::strrchr(path, '\\'))
        *slash = '\0';
    SetCurrentDirectoryA(path);
}

#if !defined(HD2_DEDICATED) && !LS3D_PORTABLE   // (the server never reads it: the defaults above are its set-up; the
                                                 // port's builds read settings.ini: game/setup_settings.h)
// Reads the LS3D_setup registry blob into `setup`; false if missing or invalid.
bool ReadSetupFromRegistry(S_LS3DSetup &setup)
{
    HKEY key;
    if (RegOpenKeyA(HKEY_LOCAL_MACHINE, REGISTRY_KEY, &key) != ERROR_SUCCESS)
        return false;
    DWORD type;
    DWORD size = sizeof(setup);
    if (RegQueryValueExA(key, "LS3D_setup", nullptr, &type, reinterpret_cast<BYTE *>(&setup), &size) != ERROR_SUCCESS)
        size = 0;
    RegCloseKey(key);
    // The original compares the version byte of the *current* settings (always
    // 0x0C at this point) instead of the value just read; the intent is checked here.
    return size == sizeof(setup) && setup.version == 0x0C;
}
#endif

// (0x006db430)
void __cdecl IgnoreEngineError(uint32_t, int, const char *, uintptr_t)
{
}

// Creates the window and Direct3D device from the setup.  0x006db440 (DS 0x00724800)
bool InitGraphics()
{
#ifndef HD2_DEDICATED   // no copy protection on the server: its rand is first seeded at the end of InitGame
    InitProtectionTables();
#endif
    S_IGraphInit init = {};
    init.instance = g_instance;
    init.adapter = g_setup.adapter;
    init.x = init.y = 50;
    init.width = init.childWidth = g_setup.width;
    init.height = init.childHeight = g_setup.height;
    init.errorCallback = IgnoreEngineError;

    uint32_t flags = IG_INIT_CHILD_WINDOW;
    if (g_setup.antialiasing == 4)
        flags |= IG_INIT_FSAA4;
    if (g_setup.antialiasing == 2)
        flags |= IG_INIT_FSAA2;
    if (g_setup.hardwareTnl)
        flags |= IG_INIT_HW_TNL;
#ifndef HD2_DEDICATED   // (DS 0x007248a0: the server tests the command line and changes nothing)
    // (The port's own switch: a window whatever the setup says, without touching the registry that the installed game shares.)
    if (g_setup.fullscreen && !std::strstr(GetCommandLineA(), " -window")) {
        // Console mode ("-c") stays windowed unless it is joining a game ("-join").
        const char *commandLine = GetCommandLineA();
        const bool consoleMode = std::strstr(commandLine, "-c") && !std::strstr(commandLine, "-join");
        if (!consoleMode) {
            flags |= g_setup.tripleBuffer ? (IG_INIT_FULLSCREEN | IG_INIT_TRIPLE_BUFFER) : IG_INIT_FULLSCREEN;
            init.bitDepth = static_cast<uint8_t>(g_setup.bitsPerPixel);
            if (g_setup.vsync)
                flags |= IG_INIT_VSYNC;
            init.refreshRate = static_cast<uint8_t>(g_setup.refreshRate);
        }
    }
    // (The port's own switch " -nowait": keeps running without the focus, for unattended runs such as coverage.)
    if (g_setup.waitInactive && !std::strstr(GetCommandLineA(), " -nowait"))
        flags |= IG_INIT_WAIT_INACTIVE;
#endif
    init.flags = flags;

    IGraph *graph = GetIGraph();
    if (!graph || FAILED(graph->Init(init)))
        return false;
    g_graphFlags = graph->GetInfo()->flags;

#ifndef HD2_DEDICATED   // no rendering in LS3DRF.dll
    graph->Clear(0, 1.0f, 3);
    graph->Flip();
#endif
    return true;
}

// Window caption from string resource 3.  0x006db650 (DS 0x00724970)
void SetWindowTitle()
{
    char title[0x80];
    LoadStringResource(g_instance, 3, title, 0x7F);
    GetIGraph()->SetAppName(title);
}

#ifndef HD2_DEDICATED   // (DS 0x007249c0: an empty ret, not called)
// Starts DirectSound unless disabled in the setup.  0x006db700
void InitSound()
{
    if (g_setup.soundDisabled)
        return;

    uint32_t flags = g_setup.soundFlag10 ? 0x12 : 0x02;
    if (g_setup.soundFlag20)
        flags |= 0x20;
    switch (g_setup.soundQuality) {
    case 0: flags |= 0x400; break;
    case 1: flags |= 0x800; break;
    case 2: flags |= 0x1000; break;
    case 3: flags |= 0x2000; break;
    default: break;
    }
    ISndGetDriver()->Init(GetIGraph()->GetHWND(), 22050, 2, 16, flags);
}
#endif

bool InitRenderer()                                // 0x006db810
{
    return SUCCEEDED(I3DGetDriver()->Init(0));
}

void ApplyRenderSettings()                         // 0x006db830
{
    I3D_driver *driver = I3DGetDriver();
    driver->SetState(0x11, g_setup.renderState11);
    driver->SetState(0x19, g_setup.renderState19);
    driver->SetState(0x0D, 1);
    driver->SetState(0x13, 1);
    driver->SetState(0x15, g_setup.renderState15);
    driver->SetState(0x22, 1);
}

// Keyboard set-up, language selection and game texts.  0x006db970 (DS 0x00724ab0)
void InitInputAndTexts()
{
#ifndef HD2_DEDICATED   // no input in LS3DRF.dll: the server's controls are never set up
    GetIGraph()->InitInput(0);
    InitControls(g_controls);
    const unsigned listenerCount = g_frameListenersBegin
        ? static_cast<unsigned>(g_frameListenersEnd - g_frameListenersBegin) : 0;
    BindControls(g_controls, GetIGraph(), g_frameListenersBegin, listenerCount);
#endif
    const C_str language = g_gameProfile.GetLanguage();
    LoadGameTexts(language.c_str());
}

// Mounts the data archives in priority order (patches first).  0x006dba30 (DS 0x00724b50)
void MountDataArchives()
{
    struct S_ArchiveKey {
        uint32_t low, high;
    };
    // Per-archive decryption keys, in g_archives order.
    static const S_ArchiveKey keys[16] = {
        {0xA0A0A0A4, 0xA0A0A0A0}, {0xA0A0A0A3, 0xA0A0A0A0}, {0xA0A0A0A2, 0xA0A0A0A0},
        {0xA0A0A0A1, 0xA0A0A0A0}, {0xA0A0A0F1, 0xA0A0A0A0}, {0xA0A0A0A0, 0xA0A0A0A0},
        {0xA0A0A0A0, 0xA0A0A0A0}, {0x5D805270, 0x10ACB252}, {0x5D805259, 0x10ACB252},
        {0x7654A3F0, 0x22BCDA98}, {0xB438D0A5, 0xF26527FA}, {0x4FE85106, 0x8D2965CA},
        {0x0AB4E72D, 0xCF761298}, {0xEA85902A, 0x65F7AB23}, {0xB038D0A0, 0xE26520FA},
        {0xB038D1A1, 0xF26520FA},
    };

    // The random masks of the keys below. The numbers drawn matter to the modules started later
    // (the generator is seeded at the end of InitGame).
    uint32_t maskHigh = MsRand() & 0xFFFF;
    uint32_t maskLow = static_cast<uint32_t>(MsRand()) << 16;
    maskLow |= MsRand() & 0xFFFF;

    const C_str language = g_gameProfile.GetLanguage();
    const C_fstr languageArchive("Lang%s.dta", static_cast<const char *>(language));

    const char *names[16] = {
        "PatchX03.dta", "PatchX02.dta", "PatchX01.dta", "SabreSquadron.dta", "",
        languageArchive, "LangEnglish.dta", "Patch.dta", "Models.dta", "Missions.dta",
        "Maps.dta", "Sounds.dta", "Scripts.dta", "Others.dta", "Maps_C.dta", "Maps_U.dta",
    };

    for (int i = 0; i < 16; ++i)
        g_archives[i] = nullptr;
    for (int i = 0; i < 16; ++i) {
        if (i == 4)
            continue;                              // (an archive left out of the release)
        if (i == 6 && g_archives[5])
            continue;                              // English only when the language archive is missing
#ifdef HD2_DEDICATED
        if (i == 10 || i == 11)
            continue;                              // (DS 0x00724db7) textures and sounds: the server opens neither
#endif
        g_archives[i] = dtaCreate(names[i]);
    }

    for (int i = 0; i < 16; ++i) {
        if (C_DtaArchive *archive = g_archives[i]) {
            // The key is applied in two steps with a random mask in between; the resulting key is exactly keys[i].
            maskHigh = maskHigh << 16 | maskLow >> 16;
            maskLow = maskLow << 16 | (MsRand() & 0xFFFF);
            archive->XorKey(keys[i].low ^ maskLow, keys[i].high ^ maskHigh);
            const uint64_t current = archive->GetKey();
            archive->XorKey(static_cast<uint32_t>(current) ^ keys[i].low,
                            static_cast<uint32_t>(current >> 32) ^ keys[i].high);
        } else {                                   // (said of the archives not tried too)
            dbgPrintf(C_fstr("# ERROR DATAFILE : datafile '%s' missing", names[i]));
        }
    }
}

// Search directories of the resource caches.  0x006dc230
void RegisterDataDirectories()
{
    AddDataDirectory("Maps", DATA_DIR_MAPS);
    AddDataDirectory("Maps_C", DATA_DIR_MAPS);
    AddDataDirectory("Maps_U", DATA_DIR_MAPS);
    AddDataDirectory("Models", DATA_DIR_MODELS);
    AddDataDirectory("Sounds", DATA_DIR_SOUNDS);
    AddDataDirectory("Models", DATA_DIR_ANIMATIONS);
    AddDataDirectory("Models", DATA_DIR_SHADOWS);
    AddDataDirectory("Models", DATA_DIR_VERSIONS);
}

bool InitModules()                                 // 0x006dc380
{
    InitInputAndTexts();
    ModuleManager::BroadcastInit();
    return true;
}

#if !defined(HD2_DEDICATED) && !LS3D_POSIX   // no window on the server, nor the message below (nor its window elsewhere yet)
// Restores the window position saved by ShutdownGame.
void RestoreWindowPosition()
{
    const int file = dtaOpen("window.cfg", 0);
    if (file < 0)
        return;
    int x = 0, y = 0;
    dtaRead(file, &x, sizeof(x));
    dtaRead(file, &y, sizeof(y));
    dtaClose(file);
    HWND window = GetIGraph()->GetHWND();
    SetWindowPos(window, nullptr, x, y, 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
    SetFocus(GetIGraph()->GetHWND());
}

void SaveWindowPosition()
{
    const int file = dtaOpenWrite("window.cfg", 0x10000);
    if (file < 0)
        return;
    RECT rect;
    GetWindowRect(GetIGraph()->GetHWND(), &rect);
    dtaWrite(file, &rect.left, sizeof(rect.left));
    dtaWrite(file, &rect.top, sizeof(rect.top));
    dtaClose(file);
}

// Registers the message a second instance broadcasts to bring the first one up.
struct S_RegisterActivateMessage {                 // static initializer 0x006dd8b0
    S_RegisterActivateMessage() { g_activateMessage = RegisterWindowMessageA(INSTANCE_GUID); }
} g_registerActivateMessage;
#endif

} // namespace

#if LS3D_PORTABLE && !defined(HD2_DEDICATED)
// (Port) The port's first start on this machine: no settings file yet and neither legacy file (a GOG tool's or an
// earlier port's settings are kept as they are).
static bool IsFirstStart()
{
    if (settings::LegacyFilesOnly())
        return false;
    const auto exists = [](const std::string &path) {
        FILE *file = std::fopen(path.c_str(), "rb");
        if (file)
            std::fclose(file);
        return file != nullptr;
    };
    if (exists(settings::Store().FilePath()))
        return false;
    for (const char *name : settings::kLegacyFiles) {
        if (exists(user_data::GameDirectory() + name))
            return false;
    }
    return true;
}

// The first start's settings where the original's defaults are dated: the view widened for a wide screen with the menus
// kept 4:3 (the Widescreen choice 4:3 MENUS), and full screen at the display's own size (the engine's LS3DF_DisplayModes,
// the desktop's first). Returns what was written, for the log.
static std::string WriteFirstStartSettings()
{
    std::vector<settings::S_Section> sections = {
        {"Graphics", {{"HorPlus", settings::TYPE_TEXT, "1"}, {"MenuBars", settings::TYPE_TEXT, "1"}}}};
    std::string done = "first start: the view widened, the menus 4:3";
    using T_modes = int (*)(int *, int);
#if !LS3D_POSIX
    const HMODULE engine = GetModuleHandleA("LS3DF.dll");
    const auto modes = engine ? reinterpret_cast<T_modes>(GetProcAddress(engine, "LS3DF_DisplayModes")) : nullptr;
#elif !defined(_WIN32)
    const auto modes = reinterpret_cast<T_modes>(dlsym(RTLD_DEFAULT, "LS3DF_DisplayModes"));
#else
    const T_modes modes = nullptr;      // (a LS3D_FORCE_POSIX check build on Windows)
#endif
    int size[2] = {};
    if (modes && modes(size, 1) == 1 && size[0] >= 640 && size[1] >= 480) {
        sections.push_back({"Display",
                            {{"Fullscreen", settings::TYPE_TEXT, "1"},
                             {"Width", settings::TYPE_TEXT, std::to_string(size[0])},
                             {"Height", settings::TYPE_TEXT, std::to_string(size[1])}}});
        done += ", full screen at " + std::to_string(size[0]) + "x" + std::to_string(size[1]);
    }
    if (!settings::Store().AddMissing(sections))
        return std::string();
    return done;
}
#endif

bool InitGame(HINSTANCE instance)                  // 0x006dc390 (DS 0x00725690)
{
#if !LS3D_POSIX
    CoInitializeEx(nullptr, COINIT_MULTITHREADED);
#endif
    g_instance = instance;
    SetCurrentDirectoryToExe();
#if LS3D_PORTABLE && !defined(HD2_DEDICATED)
    // The port's settings in one file: the first run takes LS3DF.ini and HD2_Improved.ini into settings.ini, before the
    // engine or the game reads them (common/settings_store.h).
    // (Logged once the engine's log is open.)
    const bool firstStart = IsFirstStart();
    const std::string settingsTaken = settings::TakeInLegacyFiles(settings::Store(), user_data::GameDirectory());
    // (Before the set-up is read: it starts with them.)
    const std::string firstSettings = firstStart ? WriteFirstStartSettings() : std::string();
#endif
    if (!TEV("Game.exe :", 0x22F))
        return false;

#ifndef HD2_DEDICATED   // the server keeps the default set-up: no registry, no setup.exe
#if LS3D_PORTABLE
    // (Port) The set-up of settings.ini's [Display] and [Sound] keys (game/setup_settings.h): no registry, no setup.exe;
    // what the file does not set keeps the defaults above. (Logged once the engine's log is open.)
    const std::string setupConverted =
        setup_settings::ReadSetup(settings::Store(), g_setup, !settings::LegacyFilesOnly(), g_setup);
#else
    S_LS3DSetup setup;
    if (!ReadSetupFromRegistry(setup)) {
        // No (valid) configuration yet: run the setup program and try again.
        _spawnl(_P_WAIT, "setup.exe", "setup.exe", nullptr);
        if (!ReadSetupFromRegistry(setup))
            return false;
    }
    g_setup = setup;
#endif
#endif

    g_netGame.Init();
    if (!InitGraphics())
        return false;
#if LS3D_PORTABLE && !defined(HD2_DEDICATED)
    if (!settingsTaken.empty())
        dbgPrintf("Settings: %s", settingsTaken.c_str());
    if (!firstSettings.empty())
        dbgPrintf("Settings: %s", firstSettings.c_str());
    if (!setupConverted.empty())
        dbgPrintf("Settings: %s", setupConverted.c_str());
#endif

#if !defined(HD2_DEDICATED) && !LS3D_POSIX   // no window (no icon resource elsewhere)
    HWND window = GetIGraph()->GetHWND();
    SetClassLongPtrA(window, GCLP_HICON, reinterpret_cast<LONG_PTR>(LoadIconA(GetModuleHandleA(nullptr), MAKEINTRESOURCEA(1))));
#endif
    SetWindowTitle();
#ifndef HD2_DEDICATED   // no sound on the server
    InitSound();
#endif
    if (!InitRenderer())
        return false;
    ApplyRenderSettings();
    MountDataArchives();
    RegisterDataDirectories();
    if (!InitModules())
        return false;

#ifndef HD2_DEDICATED   // no window, no debug font on the server
#if !LS3D_POSIX
    RestoreWindowPosition();
#endif
    InitUnknown8CA4C8();
#endif
    InitHumanAnimTables();
    MsSrand(static_cast<unsigned>(std::time(nullptr)));
    return true;
}

void ShutdownGame()                                // 0x006dc770 (DS 0x00725770)
{
    g_netGame.Shutdown();
    g_gameProfile.FreeObjects();
    ModuleManager::BroadcastDone();
    DoneHumanAnimTables();
#ifndef HD2_DEDICATED   // (as in InitGame)
    FreeUnknown8CA4C8();
#if !LS3D_POSIX
    SaveWindowPosition();
#endif
#endif
    FreeResourceCaches();

    if (I3DGetDriver())
        I3DGetDriver()->Close();
#ifndef HD2_DEDICATED   // no sound on the server
    if (ISndGetDriver())
        ISndGetDriver()->Close();
#endif
    if (GetIGraph())
        GetIGraph()->Close();
    for (C_DtaArchive *&archive : g_archives) {
        if (archive) {
            archive->Release();
            archive = nullptr;
        }
    }
#if !LS3D_POSIX
    CoUninitialize();
#endif
}

C_GameApp *GetGameApp()                            // 0x006dcd10
{
    return g_gameApp;
}

uint32_t LimitFrameTime(uint32_t minMs, uint32_t maxMs)
{
    const uint32_t elapsed = static_cast<uint32_t>(MicrosecondsNow()) - g_lastFrameMicros;
    const uint32_t elapsedMs = elapsed / 1000;
    if (elapsedMs > maxMs) {
        g_lastFrameMicros = static_cast<uint32_t>(MicrosecondsNow());
        return maxMs;
    }
    if (elapsedMs < minMs) {
#if !LS3D_POSIX
        // Sleep the rest of the minimum frame time on a one-shot multimedia timer.
        timeSetEvent(minMs - elapsedMs, 0, reinterpret_cast<LPTIMECALLBACK>(g_frameTimerEvent), 0,
                     TIME_ONESHOT | TIME_CALLBACK_EVENT_PULSE);
        WaitForSingleObject(g_frameTimerEvent, 100);
#else
        Sleep(minMs - elapsedMs < 100 ? minMs - elapsedMs : 100);   // (the timer's wait, at most 100 ms)
#endif
        g_lastFrameMicros = static_cast<uint32_t>(MicrosecondsNow());
        return minMs;
    }
    g_lastFrameMicros = static_cast<uint32_t>(MicrosecondsNow());
    return elapsedMs;
}

void SetKeyboardPolling(bool enable)
{
    g_pollKeyboard = enable;
}

#ifndef HD2_DEDICATED   // (the server draws nothing: its loop stays the original's)
// (Port enhancement, [Render] LowLatency, read from the settings file as the diagnostics' keys are: settings.ini, or the
// LS3DF.ini next to the executable before it) The loop draws each frame after the update that used the frame's input:
// see RunGame.
static bool LowLatencyLoop()
{
    static const bool on = [] {
        char ini[diag::kPathSize];
        return diag::SettingsFile(ini, sizeof ini) && ls3d::platform::FileExists(ini) &&
               ls3d::platform::IniInt("Render", "LowLatency", 0, ini) != 0;
    }();
    return on;
}
#endif

namespace {

#ifndef HD2_DEDICATED   // no window: the server's priority is set once, in WinMain
// Lowers the thread priority while the game window is in the background, except
// for a server that is not also the local client.
void UpdateThreadPriority()
{
#if !LS3D_POSIX
    const bool background = GetIGraph()->GetHWND() != GetForegroundWindow();
#else
    const bool background = false;   // (the engine's window: its focus not asked yet)
#endif
    const bool mayIdle = (g_gameRole & GAME_ROLE_LOCAL) == GAME_ROLE_LOCAL || !(g_gameRole & GAME_ROLE_SERVER);
    if (mayIdle && background) {
        if (!g_lowPriority) {
            SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_IDLE);
            g_lowPriority = true;
        }
    } else if (g_lowPriority) {
        SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_NORMAL);
        g_lowPriority = false;
    }
}
#endif

// Applies the game speed (slow motion etc.) to a frame time, carrying the rounding.
int ScaleFrameTime(int timeDelta)
{
    const float speed = GetGEffects()->GetTimeScale();
    if (speed == 1.0f)
        return timeDelta;
    const int total = timeDelta + g_timeScaleRemainder;
    const int scaled = static_cast<int>(static_cast<float>(total) * speed);
    // (Time stopped, 0: the original's 0 / 0 is 0 as a whole number, all of it is carried.)
    g_timeScaleRemainder = speed != 0.0f ? total - static_cast<int>(static_cast<float>(scaled) / speed) : total;
    return scaled;
}

// Writes <computer>[NNNN].tga with the first free number.
void SaveScreenshot()
{
    for (int i = 0; i < 10000; ++i) {
        char computer[256];
        DWORD size = 0xFF;
        GetComputerNameA(computer, &size);
        char fileName[128];
        std::sprintf(fileName, "%s[%04i].tga", computer, i);
#if !LS3D_POSIX
        WIN32_FIND_DATAA found;
        const HANDLE search = FindFirstFileA(fileName, &found);
        if (search == INVALID_HANDLE_VALUE) {
            FindClose(search);
#else
        if (FILE *existing = std::fopen(ci_path::Resolve(fileName).c_str(), "rb")) {
            std::fclose(existing);
        } else {
#endif
#ifndef HD2_DEDICATED   // no rendering in LS3DRF.dll
            GetIGraph()->SaveShot(fileName, 0, 0, 0);
#endif
            return;
        }
#if !LS3D_POSIX
        FindClose(search);
#endif
    }
}

// Executes the command queued on the application (local game only).
void ExecutePendingCommand(C_GameApp &app)
{
    if (app.m_pendingCommand == APP_COMMAND_NONE)
        return;
    IGraph *graph = GetIGraph();
    const uint32_t savedFlags = graph->GetInfo()->flags;
    graph->SetFlags(savedFlags & ~IGRAPH_FLAG_20);
    switch (app.m_pendingCommand) {
    case APP_COMMAND_RESTART:
        app.RestartMission();
        break;
    case APP_COMMAND_QUICK_SAVE:
    case APP_COMMAND_SAVE:
        app.SaveCommand();
        break;
    case APP_COMMAND_QUICK_LOAD:
    case APP_COMMAND_LOAD:
        app.LoadCommand();
        break;
    default:
        break;
    }
    graph->SetFlags(savedFlags);
    app.m_pendingCommand = APP_COMMAND_NONE;
}

} // namespace

bool g_restartRequested = false;

int RunGame()
{
    g_frameTimerEvent = CreateEventA(nullptr, TRUE, FALSE, nullptr);
    C_GameApp *app = new C_GameApp();
    g_gameApp = app;

#if !LS3D_POSIX
    HINSTANCE const instance = GetModuleHandleA(nullptr);
#else
    HINSTANCE const instance = nullptr;
#endif
    if (!InitGame(instance)) {
        delete app;
        return -1;
    }
    GetIGraph()->ReadTimer();
    if (!app->Init(false))
        return -1;

    C_Human::GetSpeechSets();                      // (made here; the original also closes its file)

    // Route the window messages through the game first.
#if !defined(HD2_DEDICATED) && !LS3D_POSIX   // no window (nor its messages elsewhere)
    HWND window = GetIGraph()->GetHWND();
    g_originalWndProc = GetWindowLongPtrA(window, GWLP_WNDPROC);
    if (g_originalWndProc)
        SetWindowLongPtrA(window, GWLP_WNDPROC, reinterpret_cast<LONG_PTR>(GameWindowProc));
#endif

    // The loop's markers (LS3DF.ini [Diagnostics] Events), on this thread: timestamps only, no effect on the loop.
    diag::Start(diag::ConfiguredCapacity());
    diag::S_hitchConfig hitches;
    if (diag::Enabled() && diag::ConfiguredHitches(&hitches)) {
        hitches.captures = 0;       // (the engine's recorder asks for captures)
        diag::StartHitches(hitches, "game", diag::EV_LOOP_BEGIN, "HD2_hitches.jsonl", "\"loop_floor_ms\":10");
    }
    uint32_t iteration = 0;
#ifndef HD2_DEDICATED
    // (Port enhancement, LS3DF.ini [Render] LowLatency) The original draws a frame before the update that reads the
    // frame's input (the frame shows the input of the iteration before) and reads the input before the frame time's
    // sleep. With the option the iteration is turned round: sleep, input, update, then the engine's tick and the
    // drawing, and the flip. The steps keep their cyclic order (tick, drawing, update, tick ...), so the game runs
    // the same steps in the same order, each frame one iteration fresher; only the first update has no drawing before
    // it, and the engine's tick takes the frame time of the update before it rather than after. Every role that draws (a listen
    // server too) and every backend: with Direct3D 8 the engine presents as before, but the turn still saves an update.
    const bool lateRender = LowLatencyLoop();
#endif
    for (;;) {
        diag::Mark(diag::EV_LOOP_BEGIN, ++iteration);
#ifdef HD2_DEDICATED
        // (DS 0x00725d8c) The server's own message loop, for its console: LS3DRF.dll's ProcessWinMessages does
        // nothing. The frame is at most net rate `maxfreq` a second.
        const char key = 0;
#if !LS3D_POSIX   // (elsewhere the console is the terminal: its reader thread queues the commands)
        MSG message;
        while (PeekMessageA(&message, nullptr, 0, 0, PM_REMOVE)) {
            TranslateMessage(&message);
            DispatchMessageA(&message);
        }
#endif
        // Ctrl+C, a service's stop, SIGTERM (console.h): as the console window's close button.
        if (C_Console::QuitRequested() && app->m_state->GetState() != GAME_STATE_QUIT)
            app->m_state->SetState(GAME_STATE_QUIT);
        diag::Mark(diag::EV_FRAME_FLOOR_BEGIN);
        // (1.12-improved, S5: maxfreq kept within 1..1000 here too: a config's or a rule's 0 divided by zero.)
        const int maxFreq = g_netMaxFreq < 1 ? 1 : g_netMaxFreq > 1000 ? 1000 : g_netMaxFreq;
        int timeDelta = static_cast<int>(LimitFrameTime(1000 / maxFreq, 100));
        diag::Mark(diag::EV_FRAME_FLOOR_END, 0, static_cast<uint32_t>(timeDelta));
#else
        UpdateThreadPriority();

        char key = 0;
        const auto pollInput = [&key] {
            if (g_pollKeyboard) {
                diag::Mark(diag::EV_INPUT_POLL_BEGIN);
                IGraph *graph = GetIGraph();
                graph->ProcessWinMessages();
                graph->ReadKeyboard();
                key = graph->GetAsciiKey();
                diag::Mark(diag::EV_INPUT_POLL_END);
            }
        };
        if (!lateRender)
            pollInput();

        diag::Mark(diag::EV_FRAME_FLOOR_BEGIN);
        int timeDelta = static_cast<int>(LimitFrameTime(10, 100));
        diag::Mark(diag::EV_FRAME_FLOOR_END, 0, static_cast<uint32_t>(timeDelta));
        if (lateRender)
            pollInput();
#endif
        if (app->IsStateActive())
            timeDelta = ScaleFrameTime(timeDelta);

#ifndef HD2_DEDICATED   // no input in LS3DRF.dll; the server's loop has no frame listeners or controls
        diag::Mark(diag::EV_CONTROLS_BEGIN);
        GetIGraph()->BeginFrame();
        if (g_frameListenersBegin) {
            for (C_FrameListener **it = g_frameListenersEnd; it != g_frameListenersBegin;)
                (*--it)->OnFrame(true);
        }
        g_controls.Update(false);
        diag::Mark(diag::EV_CONTROLS_END);
#endif
        // The engine's tick and the frame's drawing.
        const auto tickAndRender = [&] {
            diag::Mark(diag::EV_ENGINE_TICK_BEGIN);
            I3DGetDriver()->Tick(timeDelta);
            diag::Mark(diag::EV_ENGINE_TICK_END);

#ifndef HD2_DEDICATED   // no rendering in LS3DRF.dll; (DS 0x00725e71) the server goes on to the messages
            if (g_gameRole & GAME_ROLE_CLIENT_TEST) {
                diag::Mark(diag::EV_RENDER_RECORD_BEGIN);
                if (g_scriptModule.IsCutsceneRunning()) {
                    // Full-screen pass (the cutscene's letterbox bars): temporarily widen the viewport
                    // and clear it.
                    IGraph *graph = GetIGraph();
                    S_IGraphViewport viewport = *graph->GetViewport();
                    viewport.x = 0;
                    viewport.y = 0;
                    viewport.width = graph->ScrnX();
                    viewport.height = graph->ScrnY();
                    graph->SetViewport(viewport);
                    graph->Clear(0, 1.0f, 3);
                }
                app->RenderState();
                diag::Mark(diag::EV_RENDER_RECORD_END);
            }
#endif
        };
#ifdef HD2_DEDICATED
        tickAndRender();
#else
        if (!lateRender)
            tickAndRender();
#endif

#if NET_TRANSPORT_NATIVE
        // A polled session transport's events (net/transport.h; DirectPlay's come on its own threads).
        g_netGame.SessionTransport().Poll();
#endif
        diag::Mark(diag::EV_NET_RECEIVE_BEGIN, 0, 1);
        g_netGame.ReceiveMessages(timeDelta, true);
        diag::Mark(diag::EV_NET_RECEIVE_END, 0, 1);
        bool keepRunning = true;
        if ((g_gameRole & GAME_ROLE_SERVER) || g_gameRole == 0x12) {
            diag::Mark(diag::EV_UPDATE_SERVER_BEGIN);
            keepRunning = app->UpdateServer(timeDelta);
            diag::Mark(diag::EV_UPDATE_SERVER_END);
        }
        if (keepRunning) {
            diag::Mark(diag::EV_NET_RECEIVE_BEGIN);
            g_netGame.ReceiveMessages(timeDelta, false);
            diag::Mark(diag::EV_NET_RECEIVE_END);
#ifdef HD2_DEDICATED
            diag::Mark(diag::EV_UPDATE_CLIENT_BEGIN);
            keepRunning = app->UpdateClient(timeDelta);     // (DS 0x00725eab) whatever the role
            diag::Mark(diag::EV_UPDATE_CLIENT_END);
#else
            const bool runClient = (g_gameRole & GAME_ROLE_CLIENT_TEST) ||
                                   ((g_gameRole & GAME_ROLE_LOCAL) != GAME_ROLE_LOCAL && g_mpSettings->dedicated);
            if (runClient) {
                diag::Mark(diag::EV_UPDATE_CLIENT_BEGIN);
                keepRunning = app->UpdateClient(timeDelta);
                diag::Mark(diag::EV_UPDATE_CLIENT_END);
            }
#endif
        }
        if (!keepRunning)
            break;
        diag::Mark(diag::EV_NET_SEND_BEGIN);
        g_netGame.SendMessages(timeDelta);
        diag::Mark(diag::EV_NET_SEND_END);
#ifdef HD2_DEDICATED
        // The management protocol's connections (the port's own: net/rpc_game.h), where the console's typed
        // commands are run too: on this thread, between two frames. It never waits.
        rpc::Poll();
#endif

#ifndef HD2_DEDICATED
        if (!lateRender && app->IsStateActive() && key == 'W')
#else
        if (app->IsStateActive() && key == 'W')
#endif
            SaveScreenshot();

        if ((g_gameRole & GAME_ROLE_LOCAL) == GAME_ROLE_LOCAL && app->IsStateActive()) {
            // In a game the command waits until the player's controls are on again; in the menus (no game) only a load from the menu is done.
            if (GetGame()) {
                if (GetGame()->IsPlayerInputEnabled())
                    ExecutePendingCommand(*app);
            } else if (app->m_pendingCommand != APP_COMMAND_NONE) {
                if (app->m_pendingCommand == APP_COMMAND_LOAD_FROM_MENU)
                    app->LoadFromMenu();
                app->m_pendingCommand = APP_COMMAND_NONE;
            }
        }

#ifndef HD2_DEDICATED   // no rendering in LS3DRF.dll
        if (lateRender) {
            tickAndRender();
            if (app->IsStateActive() && key == 'W')
                SaveScreenshot();       // (of the frame just drawn, as without the option)
        }
        if (g_gameRole & GAME_ROLE_CLIENT_TEST) {
            diag::Mark(diag::EV_FLIP_CALL_BEGIN, iteration);
            GetIGraph()->Flip();
            diag::Mark(diag::EV_FLIP_CALL_END, iteration);
        }
#endif
        diag::Mark(diag::EV_LOOP_END, iteration);
#if !LS3D_POSIX && LS3D_ABI32   // (x87's precision: x64's SSE2 and the other platforms' SSE / NEON have no such control)
        _controlfp(_PC_24, _MCW_PC);                // (0x006dd626: Direct3D's single precision, kept)
#endif
    }
#ifdef HD2_DEDICATED
    rpc::Shutdown();                    // (the managers told, their connections closed)
#endif
    if (diag::Enabled()) {
        char path[MAX_PATH];
        if (diag::ModuleFilePath("HD2_events.csv", path, sizeof path))
            diag::WriteCsv(path, "game");
        diag::Stop();
    }

#if !defined(HD2_DEDICATED) && !LS3D_POSIX   // no window
    if (g_originalWndProc)
        SetWindowLongPtrA(GetIGraph()->GetHWND(), GWLP_WNDPROC, g_originalWndProc);
#endif
    if (app->IsStateActive() && (g_gameRole & GAME_ROLE_SERVER))
        app->Shutdown();
    delete app;

    delete g_speechSets;
    g_speechSets = nullptr;

    RunExitSequence();
    ShutdownGame();
    CloseHandle(g_frameTimerEvent);
    return g_restartRequested ? 2 : 1;
}

#if !LS3D_POSIX
// (0x006dd8d0) The running instance woken by another; everything else to the window's own.
LRESULT CALLBACK GameWindowProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam)
{
    if (msg == g_activateMessage) {
        ShowWindow(hwnd, SW_RESTORE);
        SetForegroundWindow(hwnd);
    }
    return CallWindowProcA(reinterpret_cast<WNDPROC>(g_originalWndProc), hwnd, msg, wParam, lParam);
}
#endif

// (The end of 0x006dceb0.) Made if it was not: the set-up it makes is deleted with it.
void RunExitSequence()
{
    delete GetCommandProcessor();
    ClearCommandProcessor();
}

// (The middle of 0x006dc770.) The caches, but the animations'.
void FreeResourceCaches()
{
    g_modelCache.Clear();
    g_soundCache.Clear();
    g_shadowCache.Clear();
    g_versionModelCache.Clear();
}

#if !LS3D_POSIX
int WINAPI WinMain(HINSTANCE instance, HINSTANCE /*prevInstance*/, LPSTR cmdLine, int /*showCmd*/)
{
#ifdef HD2_DEDICATED
    // (DS 0x007263d0) Any number of servers may run, beside a client too. (1.12-improved, S9: the CD key is not read;
    // the original read it here and did not use it.)
    SetPriorityClass(GetCurrentProcess(), HIGH_PRIORITY_CLASS);
    SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_TIME_CRITICAL);
    // (DS 0x007263fa; looked for outside the management switches' values: rpc_game.h)
    if (std::strstr(rpc::CommandLine(), "-autorestart")) {
        RunAutoRestartWatchdog();
        return 0;
    }
    rpc::ReadCommandLine();
    g_fatalErrorHandler = OnFatalError;
#else
    // Only one instance: wake the running one instead.
    g_instanceMutex = CreateMutexA(nullptr, FALSE, INSTANCE_GUID);
    const DWORD error = GetLastError();
    if (error == ERROR_ALREADY_EXISTS || error == ERROR_ACCESS_DENIED) {
        CloseHandle(g_instanceMutex);
        DWORD_PTR result;
        SendMessageTimeoutA(HWND_BROADCAST, g_activateMessage, 0, 0, SMTO_ABORTIFHUNG | SMTO_BLOCK, 200, &result);
        return 0;
    }

    g_fatalErrorHandler = OnFatalError;
    // (1.12-improved, X4: no CD key. The original stopped here with "Wrong CDKey" (-3000) unless the registry held a
    // valid one; Steam and GOG copies have no unique key.)
#endif

    // Disable the Sticky Keys hot key while the game runs.
    STICKYKEYS &stickyKeys = g_savedStickyKeys;
    stickyKeys = {sizeof(STICKYKEYS), 0};
    SystemParametersInfoA(SPI_GETSTICKYKEYS, sizeof(stickyKeys), &stickyKeys, 0);
    if (stickyKeys.dwFlags & SKF_AVAILABLE) {
        STICKYKEYS disabled = {sizeof(STICKYKEYS), 0};
        SystemParametersInfoA(SPI_SETSTICKYKEYS, sizeof(disabled), &disabled, 0);
    }
    // (1.12-improved, S7, X2: a crash puts the setting back too.)
    g_crashRestoreHandler = RestoreStickyKeys;
    const int result = RunGame();
    g_crashRestoreHandler = nullptr;
    SystemParametersInfoA(SPI_SETSTICKYKEYS, sizeof(stickyKeys), &stickyKeys, 0);

    if (result == 2) {
        // Restart requested (e.g. after changing the video setup).
        // Fix: the single instance's mutex let go first; the original closed it after the spawn, so the new process
        // could find this one still running, wake it and quit.
        if (g_instanceMutex && CloseHandle(g_instanceMutex))
            g_instanceMutex = nullptr;
        char exePath[MAX_PATH + 4];
        GetModuleFileNameA(instance, exePath, MAX_PATH);
        // Fix: the path quoted (a folder with spaces split it into arguments).
        const C_fstr command("\"%s\" %s", exePath, cmdLine);
        _spawnl(_P_NOWAIT, exePath, static_cast<const char *>(command), nullptr);
    }
    if (g_instanceMutex && !CloseHandle(g_instanceMutex))
        GetLastError();
    return result;
}
#else
// WinMain's work off Windows. Not here yet: the single instance (and the message that wakes it), the Sticky Keys
// setting (no such setting), the restart's spawn keeps the arguments but not a quoted path's spaces.
int main(int, char **argv)
{
#ifdef HD2_DEDICATED
    if (std::strstr(rpc::CommandLine(), "-autorestart")) {
        RunAutoRestartWatchdog();
        return 0;
    }
    rpc::ReadCommandLine();
    g_fatalErrorHandler = OnFatalError;
#else
    g_fatalErrorHandler = OnFatalError;
    // (1.12-improved, X4: no CD key. The original stopped here with "Wrong CDKey" (-3000) unless the registry held a
    // valid one; Steam and GOG copies have no unique key.)
#endif
    const int result = RunGame();
#if !defined(_WIN32)   // (a LS3D_FORCE_POSIX check build on Windows: no restart)
    if (result == 2) {
        // Restart requested (e.g. after changing the video setup): the same program and arguments.
        execv("/proc/self/exe", argv);
        execvp(argv[0], argv);
    }
#else
    (void)argv;
#endif
    return result;
}
#endif
