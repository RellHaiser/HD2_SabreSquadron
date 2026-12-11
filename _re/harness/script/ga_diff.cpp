// The application: the state machine (game/game_app.cpp) against the original executable's (0x006c0a70..0x006c5260).
// cmd_diff.cpp's world, fakes and call logger are included (CMD_DIFF_NO_MAIN); what the application calls goes through
// ga_calls.s / ga_calls.inc (gen_cmd_calls.py ga). The states (the movies, the menus, the game, the in-game menu, the
// console) are the test's: each class's virtual table, the port's and the original's, holds loggers; the menus' inline
// constructors run, their bases' are the test's. A state's value after an update is the step's. IGraph, Windows' command
// line and ShowWindow, the original's copy protection call (0x00a59000) are fakes, the files in memory.
//
// Each case: a campaign (its number, its mission's number), the settings, a command line, then the same random sequence
// on each side: Init, Shutdown, Close, UpdateServer, UpdateClient (every state value), RenderState, StartStep (every
// node), the commands (restart, save, load, from the menu), SaveGame, LoadGame, HasQuickSave, GetQuickSaveMission,
// PrintMessage, the state replaced, the fields, the settings, the role, the files (good, other chunks, cut off) changed.
// Compared after each step: the answer, every call with its texts, the application's fields, every state there is, the
// file written.
//
// Not given, what the original crashes on or leaves undefined: a step or an update without a state; the in-game menu's
// values in another state, or without its game; a movie's end without a state to return to; a campaign screen of kind 7
// or more ("Fix:"). Not compared: the copy protection.
// MinGW; build_ga.bat; runs ga_diff.exe ("ga_diff: N cases ..., N checks, 0 failures"). Env: HD2_GA_CASES (default
// 1,500; HD2_GA_QUICK: 300), HD2_GA_SEED, HD2_GA_SHOW (1: the port's lines; 2: both), HD2_GA_ONLY (the case shown),
// HD2_GA_TRACE (each step named as it starts).
#define HARNESS_NAME "ga_diff"
#define CMD_CALLS_INC "ga_calls.inc"
#define CMD_DIFF_NO_MAIN
#include "cmd_diff.cpp"

#include <windows.h>

namespace H {
std::string g_commandLine;
char *__stdcall FakeGetCommandLine() { return &g_commandLine[0]; }
int __stdcall FakeShowWindow(void *window, int show);
}  // namespace H
#define private public
#define protected public
#include "common/chunk.h"
#include "game/resource_cache.h"
#undef GetCommandLineA
#define GetCommandLineA H::FakeGetCommandLine
#define ShowWindow H::FakeShowWindow
#include "game/game_app.cpp"
#undef GetCommandLineA
#undef ShowWindow
#undef protected
#undef private

// The words behind the port's references (their link stubs).
extern C_Campaign ***g_campaignStorage asm("_g_campaign");
extern S_MultiplayerSettings ***g_mpSettingsStorage asm("_g_mpSettings");

// ---- the port's side of what the test provides ----
int RW_DATA_CALL dtaOpenWrite(const char *name, int) { return H::FileOpenWrite(name); }
int RW_DATA_CALL dtaSeek(int h, int offset, int origin) { return H::FileSeek(h, offset, origin); }
int RW_DATA_CALL dtaWrite(int h, const void *data, int size) { return H::FileWrite(h, data, size); }
void *operator new(size_t n) { return std::calloc(n ? n : 1, 1); }
// (A string the original made and the test or the port frees is a guarded block: sc_shared.inc.)
namespace H { void FreeBlock(void *q); }
void operator delete(void *p) noexcept
{
    if (p)
        H::FreeBlock(p);
}
void operator delete(void *p, size_t) noexcept { operator delete(p); }
void *operator new(size_t n, std::align_val_t a)
{
    void *p = _aligned_malloc(n ? n : 1, size_t(a));
    std::memset(p, 0, n ? n : 1);
    return p;
}
void operator delete(void *p, std::align_val_t) noexcept { _aligned_free(p); }
void operator delete(void *p, size_t, std::align_val_t) noexcept { _aligned_free(p); }

namespace H {

#define OT __attribute__((thiscall))
std::string ProfileText(const char *which)
{
    g_log[g_side].push_back(F("C_GameProfile::%s", which));
    if (std::strcmp(which, "GetProfileDirectory") == 0)
        return "profiles\\x\\";
    const uint32_t r = NextFake();
    if (std::strcmp(which, "GetLastSavePath") == 0)
        return r % 4 == 0 ? "" : r % 4 == 1 ? "save1.sav" : "quick.sav";
    return "quick.sav";
}
std::string GameText(int id)
{
    g_log[g_side].push_back(F("C_GameTexts::Get(%d)", id));
    return F("title %d", id);
}
void LogMessage(const float *color, const char *format, va_list args)
{
    char text[1024];
    std::vsnprintf(text, sizeof text, format, args);
    g_log[g_side].push_back(F("C_game::PrintMessage(%g %g %g, \"%s\")", color[0], color[1], color[2], text));
}
void __cdecl O_PrintMessage(void *, const float *color, const char *format, ...)
{
    va_list args;
    va_start(args, format);
    LogMessage(color, format, args);
    va_end(args);
}
C_str *OT O_QuickSave(void *, C_str *out) { return new (out) C_str(ProfileText("GetQuickSaveFileName").c_str()); }
C_str *OT O_Directory(void *, C_str *out) { return new (out) C_str(ProfileText("GetProfileDirectory").c_str()); }
C_str *OT O_LastSave(void *, C_str *out) { return new (out) C_str(ProfileText("GetLastSavePath").c_str()); }
C_str *OT O_Text(void *, C_str *out, int id) { return new (out) C_str(GameText(id).c_str()); }
}  // namespace H
C_str C_GameProfile::GetQuickSaveFileName() { return C_str(H::ProfileText("GetQuickSaveFileName").c_str()); }
C_str C_GameProfile::GetProfileDirectory() { return C_str(H::ProfileText("GetProfileDirectory").c_str()); }
C_str C_GameProfile::GetLastSavePath() { return C_str(H::ProfileText("GetLastSavePath").c_str()); }
C_str C_GameTexts::Get(int id) const { return C_str(H::GameText(id).c_str()); }
void C_game::PrintMessage(const S_vector &color, const char *format, ...)
{
    va_list args;
    va_start(args, format);
    H::LogMessage(&color.x, format, args);
    va_end(args);
}

namespace H {

template <class T> T &Ref(void *p, uint32_t off) { return *reinterpret_cast<T *>(static_cast<uint8_t *>(p) + off); }
uint32_t Ptr(const void *p) { return reinterpret_cast<uint32_t>(p); }
std::string Hex(const std::string &bytes)
{
    std::string s;
    for (char c : bytes)
        s += F("%02x", uint8_t(c));
    return s;
}
struct S_Rng {
    uint32_t s;
    explicit S_Rng(uint32_t seed) : s(seed * 2654435761u + 12345u) { s += s == 0; }
    uint32_t Next()
    {
        s ^= s << 13;
        s ^= s >> 17;
        s ^= s << 5;
        return s;
    }
    int I(int lo, int hi) { return lo + int(Next() % uint32_t(hi - lo + 1)); }
    bool P(double p) { return (Next() & 0xFFFFFF) < uint32_t(p * 0x1000000); }
};
int __cdecl O_Atexit(void *) { return 0; }
void *__cdecl O_AlignedMalloc(size_t size, size_t align)
{
    void *p = _aligned_malloc(size ? size : 1, align);
    std::memset(p, 0, size ? size : 1);
    return p;
}
void __cdecl O_AlignedFree(void *p) { _aligned_free(p); }
int __stdcall FakeShowWindow(void *window, int show)
{
    g_log[g_side].push_back(F("ShowWindow(%08x, %d)", Ptr(window), show));
    return 1;
}

// ---- the states ----
enum { S_GAME, S_MAIN_MENU, S_SQUAD, S_EQUIPMENT, S_DEBRIEFING, S_VIDEO, S_SESSION, S_HERO, S_MOVIE, S_GAME_MENU, S_CONSOLE, S_OPERATION, S_CLASSES };
const struct {
    const char *name;
    int type;
    uint32_t vtable;                                    // the original's
} CLASSES[S_CLASSES] = {{"game", 1, 0x008159ac},      {"main menu", 2, 0x00815e30},  {"squad", 3, 0x00815d50},
                        {"equipment", 4, 0x00815db0}, {"debriefing", 5, 0x00815cf0}, {"video", 7, 0x00815bfc},
                        {"session", 8, 0x00815e98},   {"hero stats", 9, 0x00815c30}, {"movie", 10, 0x00815bc8},
                        {"game menu", 11, 0x00815750}, {"console", 12, 0x008165a8},  {"operation end", 14, 0x00815c90}};
void **g_tables[2][S_CLASSES];
struct S_State {
    int cls = 0, state = 0, number = 0;
};
std::map<void *, S_State> g_states[2];
int g_stateCount[2];
int g_nextState = -1, g_gaSwitches;
S_State &StateOf(void *p)
{
    auto &states = g_states[g_side];
    auto it = states.find(p);
    if (it == states.end()) {
        int cls = -1;
        for (int i = 0; i < S_CLASSES; ++i)
            if (*reinterpret_cast<void ***>(p) == g_tables[g_side][i])
                cls = i;
        if (cls < 0) {
            std::printf("ga_diff: a state of an unknown class (%s, %s)\n", g_current.c_str(), g_case);
            std::exit(3);
        }
        S_State s;
        s.cls = cls;
        s.number = g_stateCount[g_side]++;
        it = states.emplace(p, s).first;
        g_gaSwitches += g_side;
    }
    return it->second;
}
std::string StateName(void *p)
{
    if (!p)
        return "none";
    const S_State &s = StateOf(p);
    return F("%s#%d", CLASSES[s.cls].name, s.number);
}
void LogState(void *p, const std::string &what) { g_log[g_side].push_back(StateName(p) + "." + what); }
void DeleteState(void *p)
{
    LogState(p, "delete");
    g_states[g_side].erase(p);
    _aligned_free(p);
}
std::string NodeName(const void *p) { return NameOf(Ptr(p)); }
void OT StDelete(void *p) { DeleteState(p); }
void *OT O_DeleteState(void *p, uint32_t flags)
{
    if ((flags & 0xFF) != 1)
        LogState(p, F("delete flags %u", flags & 0xFF));
    DeleteState(p);
    return p;
}
void OT StDestroy(void *p) { LogState(p, "destroyed in place"); }
uint32_t OT StStart(void *p, void *arg)
{
    const uint32_t r = NextFake() % 5 != 0;
    LogState(p, "Start(" + NodeName(arg) + F(") -> %u", r));
    StateOf(p).state = 1;
    return r;
}
uint32_t OT StStop(void *p)
{
    LogState(p, "Stop");
    return 1;
}
uint32_t OT StHandleInput(void *p, float *held, float *pressed)
{
    LogState(p, "HandleInput(" + (held ? F("%g", held[0]) : std::string("null")) + ", " + (pressed ? F("%g", pressed[0]) : std::string("null")) + ")");
    return 1;
}
int UpdatePhase();
void OT StTick(void *p, int time) { LogState(p, F("Tick(%d) in phase %d", time, UpdatePhase())); }
void OT StUpdate(void *p, int time) { LogState(p, F("Update(%d) in phase %d", time, UpdatePhase())); }
void OT StRender(void *p) { LogState(p, "Render"); }
int OT StTypeId(void *p) { return CLASSES[StateOf(p).cls].type; }
int OT StGetState(void *p) { return StateOf(p).state; }
void OT StSetState(void *p, int state)
{
    LogState(p, F("SetState(%d)", state));
    StateOf(p).state = state;
}
int OT StGetPending(void *) { return 2; }
void OT StSetPending(void *p, int state) { LogState(p, F("SetPendingState(%d)", state)); }
void OT StCommit(void *p)
{
    LogState(p, "Commit");
    if (g_nextState >= 0)
        StateOf(p).state = g_nextState;
}
void *const GAME_STATE_SLOTS[] = {
    reinterpret_cast<void *>(&StStart), reinterpret_cast<void *>(&StStop), reinterpret_cast<void *>(&StHandleInput),
    reinterpret_cast<void *>(&StTick), reinterpret_cast<void *>(&StUpdate), reinterpret_cast<void *>(&StRender),
    reinterpret_cast<void *>(&StTypeId), reinterpret_cast<void *>(&StGetState), reinterpret_cast<void *>(&StSetState),
    reinterpret_cast<void *>(&StGetPending), reinterpret_cast<void *>(&StSetPending), reinterpret_cast<void *>(&StCommit)};
void FillTable(int side, int cls, void **table)
{
    g_tables[side][cls] = table;
    DWORD old;
    VirtualProtect(table, 14 * 4, PAGE_READWRITE, &old);
    int at = 0;
    if (side) {
        table[at++] = reinterpret_cast<void *>(&O_DeleteState);
    } else {                                            // (g++: the complete destructor, the deleting one)
        table[at++] = reinterpret_cast<void *>(&StDestroy);
        table[at++] = reinterpret_cast<void *>(&StDelete);
    }
    for (void *f : GAME_STATE_SLOTS)
        table[at++] = f;
}
size_t StateBytes(int cls)
{
    static const size_t port[S_CLASSES] = {sizeof(C_game), sizeof(C_MainMenu), sizeof(C_SquadMenu), sizeof(C_EquipmentMenu),
                                           sizeof(C_DebriefingMenu), sizeof(C_VideoState), sizeof(C_SessionMenu),
                                           sizeof(C_HeroStatsMenu), sizeof(C_MovieState), sizeof(C_GameMenu),
                                           sizeof(C_ConsoleState), sizeof(C_OperationEndMenu)};
    return std::max(port[cls], size_t(0x600)) + 0x40;
}
// The states' fields the application reads, on each side.
C_GameState *&MenuGame(void *p) { return g_side ? Ref<C_GameState *>(p, 0x5B8) : static_cast<C_GameMenu *>(p)->m_game; }
#ifdef HD2_DEDICATED   // (the server's is 0x14 bytes: no movie)
constexpr uint32_t SEQUENCE_AT = 0x0C, RETURN_STATE_AT = 0x10;
#else
constexpr uint32_t SEQUENCE_AT = 0x7C, RETURN_STATE_AT = 0x80;
#endif
int &Sequence(void *p) { return g_side ? Ref<int>(p, SEQUENCE_AT) : static_cast<C_MovieState *>(p)->m_sequence; }
C_GameState *&ReturnState(void *p) { return g_side ? Ref<C_GameState *>(p, RETURN_STATE_AT) : static_cast<C_MovieState *>(p)->m_returnState; }
bool &Paused(void *p) { return g_side ? Ref<bool>(p, 0x64) : static_cast<C_game *>(p)->m_paused; }
bool &PlayerInput(void *p) { return g_side ? Ref<bool>(p, 0x6E) : static_cast<C_game *>(p)->m_playerInputEnabled; }
C_str &AviName(void *p) { return g_side ? Ref<C_str>(p, 0xAC) : static_cast<C_game *>(p)->m_aviName; }
C_str &MenuMovie(void *p) { return g_side ? Ref<C_str>(p, 0x1E8) : static_cast<C_MainMenu *>(p)->m_movie; }
bool &Shown(void *p) { return g_side ? Ref<bool>(p, 0x210) : static_cast<C_ConsoleState *>(p)->m_shown; }
std::string StateFields(void *p)
{
    const S_State &s = StateOf(p);
    std::string t = StateName(p) + F(" state %d", s.state);
    if (s.cls == S_GAME)
        t += F(" paused %d input %d", int(Paused(p)), int(PlayerInput(p)));
    else if (s.cls == S_GAME_MENU)
        t += " over " + StateName(MenuGame(p));
    else if (s.cls == S_MOVIE)
        t += F(" sequence %d return ", Sequence(p)) + StateName(ReturnState(p));
    return t;
}

// ---- one case ----
enum {
    OP_INIT, OP_SHUTDOWN, OP_CLOSE, OP_SERVER, OP_CLIENT, OP_RENDER, OP_STEP, OP_RESTART, OP_SAVE_COMMAND, OP_LOAD_COMMAND, OP_REQUEST,
    OP_FROM_MENU, OP_SAVE, OP_LOAD, OP_HAS_QUICK, OP_QUICK_MISSION, OP_PRINT, OP_PUT_STATE, OP_FIELDS, OP_WORLD, OP_FILE, OP_COUNT
};
const char *const OP_NAMES[] = {"Init", "Shutdown", "Close", "UpdateServer", "UpdateClient", "RenderState", "StartStep", "RestartMission",
                                "SaveCommand", "LoadCommand", "RequestLoad", "LoadFromMenu", "SaveGame", "LoadGame", "HasQuickSave",
                                "GetQuickSaveMission", "PrintMessage", "PutState", "Fields", "World", "File"};
const int OP_WEIGHTS[OP_COUNT] = {4, 1, 1, 6, 40, 2, 8, 3, 3, 5, 3, 8, 4, 6, 4, 5, 4, 20, 5, 8, 8};
struct S_GaOp {
    int kind = OP_INIT;
    uint32_t a = 0, b = 0, c = 0, d = 0;
};
struct S_GaCase {
    uint32_t seed = 0;
    std::vector<S_GaOp> ops;
};
int g_gaCases, g_opCounts[OP_COUNT], g_gaStates[20];

S_GaCase RandomGaCase()
{
    S_GaCase c;
    c.seed = U32();
    int all = 0;
    for (int w : OP_WEIGHTS)
        all += w;
    for (int n = I(5, 40); n > 0; --n) {
        S_GaOp op;
        int r = I(0, all - 1);
        for (op.kind = 0; r >= OP_WEIGHTS[op.kind]; ++op.kind)
            r -= OP_WEIGHTS[op.kind];
        op.a = U32();
        op.b = U32();
        op.c = U32();
        op.d = U32();
        c.ops.push_back(op);
    }
    return c;
}

constexpr int PLAYERS = 4;
struct S_GaBuilt {
    void *app = nullptr;
    uint8_t *settings = nullptr, *campaign = nullptr, *diary = nullptr, *profile = nullptr, *mode = nullptr;
    uint8_t *origPlayers = nullptr;                     // (the original's vector of players)
    int missionNumber = 0, missionCount = 0;
    std::vector<uint8_t *> nodes;
    float values[2] = {};
    C_str movie;
};
S_GaBuilt g_built[2];
S_GaBuilt &B() { return g_built[g_side]; }
C_GameApp *App() { return static_cast<C_GameApp *>(B().app); }
// The application's fields on each side.
C_str &AppName() { return g_side ? Ref<C_str>(B().app, 0x00) : App()->m_name; }
int &AppCommand() { return g_side ? Ref<int>(B().app, 0x04) : App()->m_pendingCommand; }
bool &AppResume() { return g_side ? Ref<bool>(B().app, 0x11) : App()->m_resume; }
bool &AppSuspended() { return g_side ? Ref<bool>(B().app, 0x12) : App()->m_suspended; }
C_GameState *&AppState() { return g_side ? Ref<C_GameState *>(B().app, 0x14) : App()->m_state; }
int &AppServerTime() { return g_side ? Ref<int>(B().app, 0x18) : App()->m_serverTime; }
uint32_t &AppRandomId() { return g_side ? Ref<uint32_t>(B().app, 0x1C) : App()->m_randomId; }
bool &AppGamePaused() { return g_side ? Ref<bool>(B().app, 0x20) : App()->m_gamePaused; }
int &AppVolumeDelay() { return g_side ? Ref<int>(B().app, 0x24) : App()->m_volumeDelay; }
int &AppUpdatePhase() { return g_side ? Ref<int>(B().app, 0x28) : App()->m_updatePhase; }
int UpdatePhase() { return AppUpdatePhase(); }
bool &DiaryLocked() { return g_side ? *reinterpret_cast<bool *>(B().diary) : reinterpret_cast<C_Diary *>(B().diary)->locked; }

void *MakeState(int cls, uint32_t pick)
{
    void *p = _aligned_malloc(StateBytes(cls), 16);
    std::memset(p, 0, StateBytes(cls));
    *reinterpret_cast<void ***>(p) = g_tables[g_side][cls];
    S_Rng r(pick);
    StateOf(p).state = r.P(0.8) ? (r.P(0.7) ? 1 : r.I(5, 6)) : r.I(0, 17);
    static const char *const movies[] = {"", "intro2.bik", "x.avi"};
    if (cls == S_GAME) {
        Paused(p) = r.P(0.5);
        PlayerInput(p) = r.P(0.5);
        if (r.P(0.7))
            AviName(p) = movies[r.I(0, 2)];
    } else if (cls == S_MAIN_MENU) {
        if (r.P(0.7))
            MenuMovie(p) = movies[r.I(0, 2)];
    } else if (cls == S_CONSOLE) {
        Shown(p) = r.P(0.5);
    } else if (cls == S_GAME_MENU) {
        MenuGame(p) = r.P(0.95) ? static_cast<C_GameState *>(MakeState(r.P(0.93) ? S_GAME : S_MAIN_MENU, r.Next())) : nullptr;
    } else if (cls == S_MOVIE) {
        Sequence(p) = r.I(0, 7);
        ReturnState(p) = r.P(0.9) ? static_cast<C_GameState *>(MakeState(r.P(0.5) ? S_GAME : S_MAIN_MENU, r.Next())) : nullptr;
    }
    return p;
}

// ---- the fakes ----
std::string TextOf(uint32_t p) { return std::string("\"") + reinterpret_cast<const C_str *>(p)->c_str() + "\""; }
struct S_Graph {
    void **vtable;
} g_graph;
void __stdcall G_InitMouse(void *, int on) { g_log[g_side].push_back(F("IGraph::InitMouse(%d)", on)); }
void __stdcall G_CloseMouse(void *) { g_log[g_side].push_back("IGraph::CloseMouse"); }
void __stdcall G_Clear(void *, uint32_t color, float z, uint32_t flags) { g_log[g_side].push_back(F("IGraph::Clear(%u, %g, %u)", color, z, flags)); }
uint32_t __stdcall G_Flip(void *)
{
    g_log[g_side].push_back("IGraph::Flip");
    return 1;
}
void *__stdcall G_GetHwnd(void *) { return reinterpret_cast<void *>(0x1234); }
void __stdcall G_Trap(void *)
{
    std::printf("ga_diff: another IGraph slot called (%s)\n", g_current.c_str());
    std::exit(3);
}
// The copy protection's call: from LoadFromMenu it takes the window (popped), from the others nothing.
extern "C" void GaProtection();
asm(".text\n"
    ".globl _GaProtection\n"
    "_GaProtection:\n"
    "    xorl %eax, %eax\n"
    "    cmpl $0x006c4423, (%esp)\n"
    "    jne 1f\n"
    "    ret $4\n"
    "1:  ret\n");
// The original's caches emptied (inline in Close): the entries' erase logged by the cache, the names' nothing.
void LogCache(const char *name) { g_log[g_side].push_back(F("%s cache cleared", name)); }
void *OT O_EraseSounds(void *, void *, void *) { return LogCache("sound"), nullptr; }
void *OT O_EraseModels(void *v, void *, void *) { return LogCache(Ptr(v) == 0x008aecc4 ? "version" : "model"), nullptr; }
void *OT O_EraseAnims(void *, void *, void *) { return LogCache("animation"), nullptr; }
void *OT O_EraseShadows(void *, void *, void *) { return LogCache("shadow"), nullptr; }
void *OT O_EraseNames(void *, void *out, void *, void *) { return out; }
#ifdef HD2_DEDICATED
void OT O_DestroySounds(void *, void *, void *) { LogCache("sound"); }   // (the sound cache's erase, inline there)
void OT O_ClearNames(void *) {}
#endif
void *OT O_Begin(void *, void **out)
{
    static void *none;
    *out = &none;
    return out;
}
void *OT O_Nothing(void *p) { return p; }
void *OT O_Base(void *p) { return p; }

void SetUpGaAnswers()
{
    g_answers["GetIGraph"] = [](const std::vector<uint32_t> &) { return Ptr(&g_graph); };
    g_extraQuiet.insert("GetIGraph");
    // (GetQuickSaveMission counts the missions unused, StartStep's copy protection asks the number: unlogged.)
    g_answers["C_Campaign::GetMissionNumber"] = [](const std::vector<uint32_t> &a) { return uint32_t(B().missionNumber + (a[1] ? 1 : 0)); };
    g_answers["C_Campaign::CountMissions"] = [](const std::vector<uint32_t> &a) { return uint32_t(B().missionCount + int(a[1])); };
    g_extraQuiet.insert("C_Campaign::GetMissionNumber");
    g_extraQuiet.insert("C_Campaign::CountMissions");
    const T_Answer node = [](const std::vector<uint32_t> &) {
        const uint32_t r = NextFake();
        return r % 7 == 0 ? 0u : Ptr(B().nodes[r / 7 % B().nodes.size()]);
    };
    g_answers["C_Campaign::NextStep"] = node;
    g_answers["C_Campaign::PreviousScreen"] = node;
    g_answers["C_Campaign::GetCurrentMission"] = [](const std::vector<uint32_t> &) { return Ptr(B().nodes[0]); };
    // The constructors: the base menu's (the original's inline now and then) and the equipment's nothing but the table.
    g_answers["C_MenuState::C_MenuState"] = [](const std::vector<uint32_t> &a) { return a[0]; };
    g_extraQuiet.insert("C_MenuState::C_MenuState");
    g_answers["C_EquipmentMenu::C_EquipmentMenu"] = [](const std::vector<uint32_t> &a) {
        *reinterpret_cast<void ***>(a[0]) = g_tables[g_side][S_EQUIPMENT];
        return a[0];
    };
    g_extraQuiet.insert("C_EquipmentMenu::C_EquipmentMenu");
    g_answers["C_game::C_game"] = [](const std::vector<uint32_t> &a) {
        *reinterpret_cast<void ***>(a[0]) = g_tables[g_side][S_GAME];
        Paused(reinterpret_cast<void *>(a[0])) = NextFake() % 2 != 0;
        return a[0];
    };
    g_answers["C_ConsoleState::C_ConsoleState"] = [](const std::vector<uint32_t> &a) {
        *reinterpret_cast<void ***>(a[0]) = g_tables[g_side][S_CONSOLE];
        return a[0];
    };
    g_answers["C_MenuState::Start"] = [](const std::vector<uint32_t> &a) {
        return StStart(reinterpret_cast<void *>(a[0]), reinterpret_cast<void *>(a[1]));
    };
    g_extraQuiet.insert("C_MenuState::Start");
    g_answers["C_MovieState::Play"] = [](const std::vector<uint32_t> &a) {
        LogState(reinterpret_cast<void *>(a[0]), "play");
        Sequence(reinterpret_cast<void *>(a[0])) = int(a[2]);
        StateOf(reinterpret_cast<void *>(a[0])).state = 1;
        return 0u;
    };
    const T_Answer thisState = [](const std::vector<uint32_t> &a) {
        LogState(reinterpret_cast<void *>(a[0]), "the game's");
        return 0u;
    };
    g_answers["C_game::EndMission"] = thisState;
    g_answers["C_ConsoleState::ShowBanner"] = thisState;
    g_answers["C_game::SetPaused"] = [](const std::vector<uint32_t> &a) {
        LogState(reinterpret_cast<void *>(a[0]), "the game's");
        Paused(reinterpret_cast<void *>(a[0])) = (a[1] & 0xFF) != 0;
        return 0u;
    };
    g_answers["C_game::OpenGameMenu"] = [](const std::vector<uint32_t> &a) {
        LogState(reinterpret_cast<void *>(a[0]), "the game's");
        void *menu = MakeState(S_GAME_MENU, 1);
        if (MenuGame(menu)) {
            g_states[g_side].erase(MenuGame(menu));
            _aligned_free(MenuGame(menu));
        }
        MenuGame(menu) = reinterpret_cast<C_GameState *>(a[0]);
        return Ptr(menu);
    };
    // The diary is locked around these; a chunk written to or read from where it stands.
    const auto locked = [](const std::vector<uint32_t> &a) {
        LogState(reinterpret_cast<void *>(a[0]), F("the diary locked %d", int(DiaryLocked())));
    };
    const auto chunkText = [](uint32_t p) {
        C_chunk *c = reinterpret_cast<C_chunk *>(p);
        g_log[g_side].push_back(F(" chunk depth %d writing %d at %d left %d", c->m_depth, int(c->m_writing), c->GetPosition(),
                                  c->m_writing ? 0 : int(c->RemainingSize())));
        return c;
    };
    g_answers["C_game::RestartMission"] = [locked](const std::vector<uint32_t> &a) { return locked(a), 0u; };
    g_answers["C_game::SaveGame"] = [locked, chunkText](const std::vector<uint32_t> &a) {
        locked(a);
        C_chunk *c = chunkText(a[1]);
        c->Write(0x77665544);
        if (NextFake() % 4 == 0)                        // (a chunk left open)
            c->Begin(5);
        return uint32_t(NextFake() % 2);
    };
    g_answers["C_game::LoadGame"] = [locked, chunkText](const std::vector<uint32_t> &a) { return locked(a), chunkText(a[1]), 1u; };
    g_answers["C_game::LoadSavedGame"] = g_answers["C_game::LoadGame"];
    g_answers["C_GameProfile::SaveGameChunk"] = [chunkText](const std::vector<uint32_t> &a) {
        chunkText(a[1])->Write(0x33221100);
        return uint32_t(NextFake() % 2);
    };
    g_answers["C_GameProfile::LoadGameChunk"] = [chunkText](const std::vector<uint32_t> &a) { return chunkText(a[1]), uint32_t(NextFake() % 2); };
    g_answers["C_GameProfile::LoadSavedGame"] = g_answers["C_GameProfile::LoadGameChunk"];
    g_answers["C_GameProfile::SetLastSave"] = [](const std::vector<uint32_t> &a) {
        g_log[g_side].push_back(" name " + TextOf(a[1]));
        return 0u;
    };
    g_answers["GetCameraModule"] = g_answers["C_game::GetCameraModule"];
    g_answers["C_PlayerProfile::GetDiary"] = [](const std::vector<uint32_t> &) { return Ptr(B().diary); };
    g_answers["C_Controls::GetValues"] = [](const std::vector<uint32_t> &a) {
        const bool pressed = (a[2] & 0xFF) != 0;
        const uint32_t r = NextFake();
        *reinterpret_cast<float **>(a[1]) = r % 5 ? &B().values[pressed] : nullptr;
        B().values[pressed] = float(r % 100);
        return r / 5 % 6 == 0 ? 0xFFFFFFFFu : r / 5 % 6 - 1;
    };
    g_answers["ReadConsoleToken"] = [](const std::vector<uint32_t> &) { return NextFake() % 3 ? 0u : NextFake() % 4; };
    g_answers["C_NetGame::LockPlayers"] = [](const std::vector<uint32_t> &) {
        return g_side ? Ptr(B().origPlayers) : Ptr(g_netGame.m_players.data());
    };
    const std::pair<const char *, const void *> caches[] = {{"sound", &g_soundCache}, {"model", &g_modelCache}, {"animation", &g_animationCache},
                                                            {"shadow", &g_shadowCache}, {"version", &g_versionModelCache}};
    for (const char *type : {"I3D_sound", "I3D_model", "I3D_animation_set", "I3D_shadow"}) {
        const std::string key = F("C_ResourceCache<%s>::Clear", type);
        g_answers[key] = [caches](const std::vector<uint32_t> &a) {
            for (const auto &c : caches)
                if (Ptr(c.second) == a[0])
                    LogCache(c.first);
            return 0u;
        };
        g_extraQuiet.insert(key);
    }
}

// ---- the files ----
int CampaignIndex() { return g_side ? Ref<int>(B().campaign, 0xE8) : reinterpret_cast<C_Campaign *>(B().campaign)->m_current; }
void PutChunk(std::string &out, uint16_t id, const std::string &body)
{
    const uint32_t size = uint32_t(body.size()) + 6;
    out.append(reinterpret_cast<const char *>(&id), 2);
    out.append(reinterpret_cast<const char *>(&size), 4);
    out += body;
}
const char *const FILE_NAMES[] = {"quick.sav", "save1.sav", "profiles\\x\\quick.sav", "quick2.sav", "profiles\\x\\quick2.sav"};
std::string MakeFile(S_Rng &r)
{
    const int number = B().missionNumber + (CampaignIndex() ? 1 : 0) + (CampaignIndex() == 1 ? B().missionCount : 0);
    std::string mission, body, out;
    const int saved = r.P(0.7) ? number : r.I(0, 40);
    mission.assign(reinterpret_cast<const char *>(&saved), 4);
    static const uint16_t inner[] = {0x0BB7, 0x0BB7, 0x0BB7, 0x0BB6, 0x0BB8, 1}, outer[] = {0x4E8C, 0x4E8C, 0x4E8C, 0x4E8C, 0x4E8D, 0x4E8B};
    PutChunk(body, inner[r.I(0, 5)], mission);
    body += "0123456789";
    const bool empty = r.P(0.08);                       // (nothing or too little in it, the rest after it)
    const std::string rest = body;
    if (empty)
        body.resize(size_t(r.I(0, 2)));
    PutChunk(out, outer[r.I(0, 5)], body);
    if (empty)
        out += rest.substr(body.size());
    if (r.P(0.25))                                      // (cut off: in a header, in the mission's number)
        out.resize(size_t(r.P(0.5) ? r.I(12, 15) : r.I(0, int(out.size()))));
#ifdef HD2_DEDICATED   // (its LoadGame reads the number over an undefined local, not its argument: cut before it instead)
    if (out.size() >= 12 && out.size() < 16)
        out.resize(11);
#endif
    return out;
}

// ---- the steps ----

std::string RunOp(const S_GaOp &op)
{
    const bool o = g_side != 0;
    C_GameApp *app = App();
    void *state = AppState();
    std::string s = OP_NAMES[op.kind];
    using T_This = uint32_t(OT *)(void *);
    using T_Int = uint32_t(OT *)(void *, int);
    using T_File = uint32_t(OT *)(void *, const C_str *, uint32_t);
    const C_str name = op.c % 15 == 0 ? "" : op.c % 15 == 1 ? "none.sav" : FILE_NAMES[op.c % 15 % 5];
    switch (op.kind) {
    case OP_INIT: {
        const bool resume = state && op.a % 3 == 0;
        const uint32_t r = o ? OriginalAt<T_Int>(0x006c0b40)(app, resume) & 0xFF : uint32_t(app->Init(resume));
        return s + F(" %d -> %u", int(resume), r);
    }
    case OP_SHUTDOWN:
        if (!state)
            return s + " (no state)";
        o ? (void)OriginalAt<T_This>(0x006c0bf0)(app) : app->Shutdown();
        return s;
    case OP_CLOSE:
        if (!state)
            return s + " (no state)";
        return s + F(" -> %u", o ? OriginalAt<T_This>(0x006c0c40)(app) & 0xFF : uint32_t(app->Close()));
    case OP_SERVER: {
        if (!state)
            return s + " (no state)";
        static const int times[] = {0, 1, 16, 50, 99, 100, 101, 250};
        const int time = times[op.a % 8];
        return s + F(" %d -> %u", time, o ? OriginalAt<T_Int>(0x006c3420)(app, time) & 0xFF : uint32_t(app->UpdateServer(time)));
    }
    case OP_CLIENT: {
        if (!state)
            return s + " (no state)";
        const int cls = StateOf(state).cls;
        int next = op.a % 8 == 0 ? -1 : int(op.a / 8 % 20);
        // (Each class's own values oftener.)
        if (cls == S_MOVIE && op.b % 3 == 0)
            next = GAME_STATE_MOVIE_FINISHED;
        else if (cls == S_GAME && op.b % 3 == 0)
            next = op.b % 2 ? GAME_STATE_GAME_MENU : GAME_STATE_MP_GAME_MENU;
        else if (cls == S_GAME_MENU && op.b % 3 == 0)
            next = op.b % 2 ? GAME_STATE_CLOSE_GAME_MENU : GAME_STATE_MENU_END_MISSION;
        // Not given: the crashes.
        const bool overGame = cls == S_GAME_MENU && MenuGame(state) && StateOf(MenuGame(state)).cls == S_GAME;
        if ((next == GAME_STATE_CLOSE_GAME_MENU || next == GAME_STATE_MENU_END_MISSION) && !overGame)
            next = GAME_STATE_RUNNING;
        if (cls == S_GAME_MENU && !MenuGame(state) && (next == GAME_STATE_NEXT_MAP || next == GAME_STATE_LOBBY))
            next = GAME_STATE_RUNNING;
        if (next == GAME_STATE_MOVIE_FINISHED && cls == S_MOVIE && Sequence(state) == 0 && !ReturnState(state))
            next = GAME_STATE_RUNNING;
        g_nextState = next;
        g_gaStates[next + 1] += o;
        const int time = int(op.c % 120);
        s += " " + StateName(state) + F(" %d next %d", time, next);
        const uint32_t r = o ? OriginalAt<T_Int>(0x006c2410)(app, time) & 0xFF : uint32_t(app->UpdateClient(time));
        g_nextState = -1;
        return s + F(" -> %u", r);
    }
    case OP_RENDER:
        o ? (void)OriginalAt<T_This>(0x006c34b0)(app) : app->RenderState();
        return s;
    case OP_STEP: {
        uint8_t *node = !state || op.a % 8 == 0 ? nullptr : B().nodes[op.b % B().nodes.size()];
        using T = uint32_t(OT *)(void *, void *, int);
        const uint32_t r = o ? OriginalAt<T>(0x006c1210)(app, node, 0) & 0xFF : uint32_t(app->StartStep(reinterpret_cast<C_CampaignNode *>(node), 0));
        return s + " " + NodeName(node) + F(" -> %u", r);
    }
    case OP_RESTART:
        if (!state)
            return s + " (no state)";
        o ? (void)OriginalAt<T_This>(0x006c4200)(app) : app->RestartMission();
        return s;
    case OP_SAVE_COMMAND: case OP_LOAD_COMMAND: {
        if (!state)
            return s + " (no state)";
        const bool save = op.kind == OP_SAVE_COMMAND;
        AppCommand() = op.a % 2 ? (save ? APP_COMMAND_SAVE : APP_COMMAND_LOAD) : (save ? APP_COMMAND_QUICK_SAVE : APP_COMMAND_QUICK_LOAD);
        const uint32_t r = o ? OriginalAt<T_This>(save ? 0x006c3c20 : 0x006c3550)(app) & 0xFF
                             : uint32_t(save ? app->SaveCommand() : app->LoadCommand());
        return s + F(" -> %u", r);
    }
    case OP_REQUEST:
        o ? (void)OriginalAt<uint32_t(OT *)(void *, const C_str *)>(0x006c42b0)(app, &name) : app->RequestLoad(name);
        return s + " " + name.c_str();
    case OP_FROM_MENU: {
        if (!state)
            return s + " (no state)";
        if (op.a % 10) {                                // (mostly from the main menu, a name or none given)
            if (StateOf(state).cls != S_MAIN_MENU)
                AppState() = static_cast<C_GameState *>(MakeState(S_MAIN_MENU, op.b));
            AppCommand() = APP_COMMAND_LOAD_FROM_MENU;
            AppName() = op.d % 3 ? name : C_str();
        }
        return s + F(" -> %u", o ? OriginalAt<T_This>(0x006c43a0)(app) & 0xFF : uint32_t(app->LoadFromMenu()));
    }
    case OP_SAVE: case OP_LOAD: {
        const bool inGame = state && op.a % 3 != 0, save = op.kind == OP_SAVE;
        const uint32_t r = o ? OriginalAt<T_File>(save ? 0x006c3d20 : 0x006c3660)(app, &name, inGame) & 0xFF
                             : uint32_t(save ? app->SaveGame(name, inGame) : app->LoadGame(name, inGame));
        return s + " " + name.c_str() + F(" %d -> %u", int(inGame), r);
    }
    case OP_HAS_QUICK:
        return s + F(" -> %u", o ? OriginalAt<T_This>(0x006c4f10)(app) & 0xFF : uint32_t(app->HasQuickSave()));
    case OP_QUICK_MISSION: {
        int mission = -77;
        int *to = op.a % 4 ? &mission : nullptr;
        using T = uint32_t(OT *)(void *, const C_str *, int *);
        const uint32_t r = o ? OriginalAt<T>(0x006c4b00)(app, &name, to) & 0xFF : uint32_t(app->GetQuickSaveMission(name, to));
        return s + " " + name.c_str() + F(" -> %u mission %d", r, mission);
    }
    case OP_PRINT:
        o ? (void)OriginalAt<uint32_t(OT *)(void *, const char *)>(0x006c4e80)(app, "A message") : app->PrintMessage("A message");
        return s;
    case OP_PUT_STATE: {
        // (The old one forgotten: the case's end frees it.)
        static const int kinds[] = {S_GAME, S_GAME, S_GAME, S_GAME_MENU, S_GAME_MENU, S_GAME_MENU, S_MOVIE, S_MOVIE, S_MAIN_MENU, S_MAIN_MENU, S_CONSOLE, S_SQUAD};
        AppState() = op.a % 20 == 0 ? nullptr : static_cast<C_GameState *>(MakeState(kinds[op.a / 20 % 12], op.b));
        return s + " " + (AppState() ? StateFields(AppState()) : std::string("none"));
    }
    case OP_FIELDS:
        AppResume() = op.a % 5 == 0;
        AppSuspended() = op.a / 5 % 6 == 0;
        AppGamePaused() = op.b % 2 != 0;
        AppVolumeDelay() = op.b / 2 % 3 ? int(op.c % 130) : 0;
        AppServerTime() = int(op.d % 260);
        AppCommand() = int(op.d / 260 % 7);
        AppName() = name;
        return s;
    case OP_WORLD: {
        static const uint32_t roles[] = {GAME_ROLE_LOCAL, GAME_ROLE_LOCAL, GAME_ROLE_SERVER, GAME_ROLE_SERVER | GAME_ROLE_CLIENT, GAME_ROLE_CLIENT};
        SetRole(roles[op.a % 5]);
        S_MultiplayerSettings *m = reinterpret_cast<S_MultiplayerSettings *>(B().settings);
        (o ? Ref<int>(m, 4) : m->sessionType) = int(op.b % 3);
        (o ? Ref<bool>(m, 0x170) : m->dedicated) = op.b / 3 % 3 == 0;
        const bool cutscene = op.c % 6 == 0;
        if (o)
            *OriginalAt<uint8_t *>(O_SCRIPT_MODULE + 0x824) = cutscene;
        else
            g_scriptModule.m_cutsceneRunning = cutscene;
        const int current = int(op.d % 3), mode = int(op.d / 3 % 4);
        (o ? Ref<int>(B().campaign, 0xE8) : reinterpret_cast<C_Campaign *>(B().campaign)->m_current) = current;
        static const int numbers[] = {6, 7, 8, 21, 22, 23};     // (the campaigns' last)
        B().missionNumber = op.d / 12 % 12 == 0 ? -1 : op.d / 12 % 12 < 6 ? numbers[op.d / 144 % 6] : int(op.d / 144 % 26);
        Ref<int>(B().mode, 8) = mode;
        static const char *const lines[] = {"hd2.exe", "hd2.exe -cmd host x", "hd2.exe -c", "hd2.exe -c script.txt", "hd2.exe -x -cmd "};
        g_commandLine = lines[op.b / 9 % 9 < 5 ? op.b / 9 % 9 : 0];
        return s + F(" role %u session %d dedicated %d cutscene %d campaign %d mission %d mode %d ", roles[op.a % 5], int(op.b % 3),
                     int(op.b / 3 % 3 == 0), int(cutscene), current, B().missionNumber, mode) + g_commandLine;
    }
    case OP_FILE: {
        S_Rng r(op.a);
        const char *file = FILE_NAMES[op.b % 5];
        if (op.b / 5 % 8 == 0)
            g_overrides.erase(Lower(file));
        else
            g_overrides[Lower(file)] = MakeFile(r);
        return s + " " + file;
    }
    }
    return "?";
}

void StateText(std::vector<std::string> &out)
{
    out.push_back(F("  app name \"%s\" command %d resume %d suspended %d state %s time %d id %08x paused %d delay %d phase %d locked %d",
                    AppName().c_str(), AppCommand(), int(AppResume()), int(AppSuspended()), StateName(AppState()).c_str(),
                    AppServerTime(), AppRandomId(), int(AppGamePaused()), AppVolumeDelay(), AppUpdatePhase(), int(DiaryLocked())));
    const S_MultiplayerSettings *m = reinterpret_cast<S_MultiplayerSettings *>(B().settings);
    out.back() += F(" session %d", g_side ? At<int>(m, 4) : m->sessionType);
    std::map<int, std::string> states;                  // (in the order they were made)
    for (const auto &s : std::map<void *, S_State>(g_states[g_side]))
        states[s.second.number] = StateFields(s.first);
    for (const auto &s : states)
        out.push_back("   " + s.second);
    for (const char *name : FILE_NAMES) {
        auto it = g_overrides.find(Lower(name));
        out.push_back(F("   %s ", name) + (it == g_overrides.end() ? std::string("none") : Hex(it->second)));
    }
}

void BuildCase(const S_GaCase &c)
{
    S_GaBuilt &b = B();
    S_Rng r(c.seed);
    b = S_GaBuilt();
    b.app = Block(0x100);
    if (g_side)
        OriginalAt<void *(OT *)(void *)>(0x006c0a70)(b.app);
    else
        new (b.app) C_GameApp();
    b.settings = Block(std::max(sizeof(S_MultiplayerSettings), size_t(0x400)));
    b.campaign = Block(std::max(sizeof(C_Campaign), size_t(0x400)));
    b.diary = Block(std::max(sizeof(C_Diary), size_t(0x100)));
    b.profile = Block(std::max(sizeof(C_PlayerProfile), size_t(0x400)));
    b.mode = Block(0x40);
    Name(b.diary, "diary");
    Name(b.profile, "player");
    b.missionNumber = r.P(0.5) ? r.I(5, 8) : r.I(0, 26);
    b.missionCount = r.I(1, 24);
    g_commandLine = "hd2.exe";
    (g_side ? Ref<int>(b.campaign, 0xE8) : reinterpret_cast<C_Campaign *>(b.campaign)->m_current) = r.I(0, 2);
    for (const char *file : FILE_NAMES)                 // (some saved games from the start)
        if (r.P(0.5))
            g_overrides[Lower(file)] = MakeFile(r);
    // The nodes: a mission, every screen, a video, the mission played, others.
    auto node = [&](int type, int kind) {
        uint8_t *n = Block(std::max(sizeof(C_CampaignScreen), size_t(0x80)));
        Name(n, F("node %d kind %d", type, kind));
        if (g_side) {
            Ref<int>(n, 4) = type;
            Ref<int>(n, 0x10) = kind;
        } else {
            reinterpret_cast<C_CampaignScreen *>(n)->m_type = type;
            reinterpret_cast<C_CampaignScreen *>(n)->m_kind = kind;
        }
        b.nodes.push_back(n);
    };
    node(CAMPAIGN_NODE_MISSION, 1);
    for (int kind = 0; kind < 7; ++kind)
        node(CAMPAIGN_NODE_SCREEN, kind);
    node(CAMPAIGN_NODE_SCREEN, 1);
    node(CAMPAIGN_NODE_VIDEO, 1);
    node(CAMPAIGN_NODE_PLAY, 1);
    node(CAMPAIGN_NODE_PLAY, 0);
    // The players (the loading screen's).
    const int players = r.I(0, PLAYERS);
    b.origPlayers = Block(0x10);
    uint8_t *records = Block(0xC4 * (PLAYERS + 1) + 0x10);
    for (int i = 0; i <= players; ++i) {                // (one more after the last)
        uint8_t *p = records + 0xC4 * i;
        std::strcpy(reinterpret_cast<char *>(p + 8), r.P(0.25) ? "" : F("player %d", i).c_str());
        Ref<int>(p, 0x54) = r.I(0, 9);
        Ref<int>(p, 0x64) = r.I(0, 3);
    }
    if (g_side) {
        Ref<uint8_t *>(b.origPlayers, 4) = players ? records : nullptr;
        Ref<uint8_t *>(b.origPlayers, 8) = records + 0xC4 * players;
        *OriginalAt<uint8_t **>(O_GAME_PROFILE + 4) = b.campaign;
        *OriginalAt<uint8_t **>(O_GAME_PROFILE + 0x20) = b.profile;
        *OriginalAt<uint8_t **>(O_GAME_PROFILE + 0x24) = b.settings;
        *OriginalAt<uint8_t **>(O_GAME_PROFILE + 0x28) = b.mode;
    } else {
        static_assert(sizeof(S_NetPlayerState) == 0xC4, "player layout");
        S_NetPlayerState *first = reinterpret_cast<S_NetPlayerState *>(records);
        S_NetPlayerState **raw = reinterpret_cast<S_NetPlayerState **>(&g_netGame.m_players);
        raw[0] = first;
        raw[1] = raw[2] = first + players;
        static uint8_t *campaign, *settings, *mode;
        campaign = b.campaign;
        settings = b.settings;
        mode = b.mode;
        g_campaignStorage = reinterpret_cast<C_Campaign **>(&campaign) ? reinterpret_cast<C_Campaign ***>(&campaign) : nullptr;
        g_mpSettingsStorage = reinterpret_cast<S_MultiplayerSettings ***>(&settings);
        g_playModeStorage = &mode;
        g_gameProfile.m_player = reinterpret_cast<C_PlayerProfile *>(b.profile);
    }
}
void FreeCase()
{
    g_case = "";
    AppState() = nullptr;                           // (the states are freed below)
    if (g_side)
        OriginalAt<void(OT *)(void *)>(0x006c0ab0)(B().app);
    else
        App()->~C_GameApp();
    for (const auto &s : g_states[g_side])
        _aligned_free(s.first);
    g_states[g_side].clear();
    g_stateCount[g_side] = 0;
    g_log[g_side].clear();
}

volatile DWORD g_caseStart;
DWORD WINAPI Watchdog(void *)
{
    for (;;) {
        Sleep(1000);
        const DWORD start = g_caseStart;
        if (start && GetTickCount() - start > 60000) {
            std::printf("ga_diff: HANG in %s (%s)\n", g_current.c_str(), g_case);
            std::fflush(stdout);
            ExitProcess(4);
        }
    }
}

int g_gaShow;
void RunGaCase(const S_GaCase &c)
{
    g_caseStart = GetTickCount();
    ++g_gaCases;
    g_holdFrees = true;
    g_current = F("case %d", g_gaCases);
    const uint32_t worldSeed = U32(), fakeBase = U32();
    S_Result r;
    for (int side = 1; side >= 0; --side) {
        g_side = side;
        FreeWorld(side);
        BuildWorld(side, worldSeed);
        g_fakeBase = fakeBase;
        g_fakeCount = 0;
        std::srand(fakeBase);
        g_overrides.clear();
        BuildCase(c);
        g_log[side].clear();
        std::vector<std::string> &out = side ? r.orig : r.port;
        g_case = SIDE_NAMES[side];
        for (const S_GaOp &op : c.ops) {
            g_opCounts[op.kind] += side == 0;
            static const bool trace = std::getenv("HD2_GA_TRACE") != nullptr;
            if (trace)
                std::printf("trace %s case %d op %s\n", SIDE_NAMES[side], g_gaCases, OP_NAMES[op.kind]);
            out.push_back(RunOp(op));
            for (std::string s : g_log[side]) {
                // (SetSpecialMode's last argument, a frame or a number: the original's one slot, the port's overloads.)
                if (s.compare(0, 30, "C_CameraModule::SetSpecialMode") == 0) {
                    const size_t comma = s.rfind(", ");
                    const std::string last = s.substr(comma + 2);
                    s = s.substr(0, comma) + (last[0] == 'n' || last[0] == '0' ? ", 0)" : ", 1)");
                }
                out.push_back("  call " + s);
            }
            g_log[side].clear();
            StateText(out);
        }
        FreeCase();
    }
    static const int only = std::getenv("HD2_GA_ONLY") ? std::atoi(std::getenv("HD2_GA_ONLY")) : 0;
    if (g_gaShow && (!only || only == g_gaCases)) {
        std::printf("%s\n", g_current.c_str());
        for (const std::string &s : r.port)
            std::printf("  %s\n", s.c_str());
        if (g_gaShow == 2)
            for (const std::string &s : r.orig)
                std::printf("  orig: %s\n", s.c_str());
    }
    Compare(g_current, r);
    ReleaseHeldFrees();
    if (!g_overrun.empty()) {
        ++failures;
        std::printf("FAIL %s: the original wrote past a block\n", g_overrun.c_str());
        g_overrun.clear();
    }
    g_overrides.clear();
    FreeWorld(0);
    FreeWorld(1);
}

template <class T> void PortTable(int cls)
{
    T *p = new T();
    FillTable(0, cls, *reinterpret_cast<void ***>(p));  // (left: the destructors are not linked)
}
void SetOriginal(uint32_t at, uint32_t value)
{
    DWORD old;
    VirtualProtect(OriginalAt<void *>(at), 4, PAGE_EXECUTE_READWRITE, &old);
    *OriginalAt<uint32_t *>(at) = value;
}
void SetUpGa()
{
    SetUpCmd();
    SetUpGaAnswers();
    const struct {
        uint32_t at;
        const void *to;
    } redirects[] = {
        {0x007e562e, reinterpret_cast<const void *>(&O_Atexit)},
        {0x007e53c2, reinterpret_cast<const void *>(&O_AlignedMalloc)},
        {0x007e559c, reinterpret_cast<const void *>(&O_AlignedFree)},
        {0x007e53aa, reinterpret_cast<const void *>(&O_dtaOpenWrite)},
        {0x007e5398, reinterpret_cast<const void *>(&O_dtaSeek)},
        {0x007e5392, reinterpret_cast<const void *>(&O_dtaWrite)},
        {0x006b7d20, reinterpret_cast<const void *>(&O_QuickSave)},
        {0x006b7420, reinterpret_cast<const void *>(&O_Directory)},
        {0x006b8050, reinterpret_cast<const void *>(&O_LastSave)},
        {0x006e5380, reinterpret_cast<const void *>(&O_Text)},
        {0x0069c240, reinterpret_cast<const void *>(&O_PrintMessage)},
        {0x006c1810, reinterpret_cast<const void *>(&O_Base)},      // C_EquipmentMenuBase's constructor
        {0x006c3090, reinterpret_cast<const void *>(&O_Nothing)},   // the parts of C_MenuState's, inline
        {0x006c1db0, reinterpret_cast<const void *>(&O_Nothing)},   // the equipment menu's presets, its items
        {0x0067e460, reinterpret_cast<const void *>(&O_Nothing)},
        {0x0067e500, reinterpret_cast<const void *>(&O_Nothing)},
        {0x006c5720, reinterpret_cast<const void *>(&O_EraseSounds)},
        {0x006c55a0, reinterpret_cast<const void *>(&O_EraseModels)},
        {0x006c58b0, reinterpret_cast<const void *>(&O_EraseAnims)},
        {0x006c5410, reinterpret_cast<const void *>(&O_EraseShadows)},
        {0x006c5640, reinterpret_cast<const void *>(&O_EraseNames)},
        {0x006c54c0, reinterpret_cast<const void *>(&O_EraseNames)},
        {0x006c57d0, reinterpret_cast<const void *>(&O_EraseNames)},
        {0x006c5330, reinterpret_cast<const void *>(&O_EraseNames)},
        {0x006c57c0, reinterpret_cast<const void *>(&O_Begin)},
        {0x006c5320, reinterpret_cast<const void *>(&O_Begin)},
        {0x006c54b0, reinterpret_cast<const void *>(&O_Begin)},
    };
    for (const auto &x : redirects)
        RedirectOriginal(x.at, x.to);
    static uint32_t head[4];                            // (the name maps' heads, read inline)
    SetOriginal(0x008aed6c, Ptr(head));
    SetOriginal(0x008aeda8, Ptr(head));
#ifdef HD2_DEDICATED   // (the server's Close has the maps' begin() inline)
#define DS_ONLY(address) (address)
    RedirectOriginal(DS_ONLY(0x0070be40u), reinterpret_cast<const void *>(&O_EraseNames));   // (and erases of its own)
    RedirectOriginal(DS_ONLY(0x004b13e0u), reinterpret_cast<const void *>(&O_DestroySounds));
    RedirectOriginal(DS_ONLY(0x0070bb60u), reinterpret_cast<const void *>(&O_ClearNames));
    for (uint32_t at : {0x008aed30u, 0x008aecf4u, 0x008aecb8u})
        SetOriginal(at, Ptr(head));
#endif
    SetOriginal(0x0080f194, Ptr(reinterpret_cast<void *>(&FakeGetCommandLine)));
    SetOriginal(0x0080f3dc, Ptr(reinterpret_cast<void *>(&FakeShowWindow)));
    SetOriginal(0x00a59000, Ptr(reinterpret_cast<void *>(&GaProtection)));
    static void *graph[0x80];
    for (void *&slot : graph)
        slot = reinterpret_cast<void *>(&G_Trap);
    graph[0x48 / 4] = reinterpret_cast<void *>(&G_GetHwnd);
    graph[0x64 / 4] = reinterpret_cast<void *>(&G_Clear);
    graph[0x70 / 4] = reinterpret_cast<void *>(&G_Flip);
    graph[0xDC / 4] = reinterpret_cast<void *>(&G_InitMouse);
    graph[0xE4 / 4] = reinterpret_cast<void *>(&G_CloseMouse);
    g_graph.vtable = graph;
    // The states' tables: the original's own, the port's as the inline constructors set them; the others the test's.
    for (int cls = 0; cls < S_CLASSES; ++cls)
        FillTable(1, cls, OriginalAt<void **>(CLASSES[cls].vtable));
    g_side = 0;
    PortTable<C_MainMenu>(S_MAIN_MENU);
    PortTable<C_SquadMenu>(S_SQUAD);
    PortTable<C_DebriefingMenu>(S_DEBRIEFING);
    PortTable<C_VideoState>(S_VIDEO);
    PortTable<C_SessionMenu>(S_SESSION);
    PortTable<C_HeroStatsMenu>(S_HERO);
    PortTable<C_MovieState>(S_MOVIE);
    PortTable<C_OperationEndMenu>(S_OPERATION);
    for (int cls : {S_GAME, S_EQUIPMENT, S_GAME_MENU, S_CONSOLE})
        FillTable(0, cls, new void *[0x20]());
    g_log[0].clear();
}

}  // namespace H

int main()
{
    using namespace H;
    std::puts("ga_diff: main");
    std::fflush(stdout);
    SetUnhandledExceptionFilter(OnCrash);
    if (std::getenv("HD2_SC_FIRST_CHANCE"))
        AddVectoredExceptionHandler(1, FirstChance);
    int exitCode = 0;
    if (RunReservingOriginalBase(exitCode))
        return exitCode;
    std::setvbuf(stdout, nullptr, _IONBF, 0);
    SetErrorMode(SEM_FAILCRITICALERRORS | SEM_NOGPFAULTERRORBOX);
    if (!LoadOriginalExe()) {
        std::printf("ga_diff: no original executable (HD2_ORIGINAL_EXE): nothing to compare with\n");
        return 1;
    }
    _controlfp(0x00020000u, 0x00030000u);                       // _PC_24, _MCW_PC: the game's precision
    if (const char *s = std::getenv("HD2_GA_SEED"))
        g_seed = uint32_t(std::strtoul(s, nullptr, 10)) | 1;
    if (const char *s = std::getenv("HD2_GA_SHOW"))
        g_gaShow = std::atoi(s) ? std::atoi(s) : 1;
    int cases = std::getenv("HD2_GA_QUICK") ? 300 : 1500;
    if (const char *s = std::getenv("HD2_GA_CASES"))
        cases = std::atoi(s);
    new (&reinterpret_cast<C_game *>(g_portGameBuf)->m_missionName) C_str();
    SetUp();
    SetUpGa();
    SetMission("AFRICA1");
    CreateThread(nullptr, 0, Watchdog, nullptr, 0, nullptr);
    for (int n = 0; n < cases; ++n)
        RunGaCase(RandomGaCase());
    std::printf("ga_diff: %d cases (", g_gaCases);
    for (int k = 0; k < OP_COUNT; ++k)
        std::printf("%s%s %d", k ? ", " : "", OP_NAMES[k], g_opCounts[k]);
    std::printf("), values asked for");
    for (int n : g_gaStates)
        std::printf(" %d", n);
    std::printf(", states made %d, %d calls logged, %d skipped (overruns), %d checks, %d failures\n", g_gaSwitches, g_calls[0], g_overruns, checks,
                failures);
    return failures != 0;
}
