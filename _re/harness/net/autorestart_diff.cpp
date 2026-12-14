// net/net_autorestart.cpp (the dedicated server's -autorestart watchdog) against the original dedicated server's
// functions (HD2DS_SabreSquadron.exe: RunAutoRestartWatchdog 0x007ab1a0, its pipe thread 0x007aaeb0,
// StartAutoRestartWatchdog 0x007ab470, WatchSession 0x007aae40, UnwatchSession 0x007aadf0). MinGW;
// build_autorestart_diff.bat; runs autorestart_diff.exe ("autorestart_diff: N checks, 0 failures").
// The server executable is mapped in place of the game's (env HD2_DS_EXE, default H:\Other HD2 Files\HD2DS_SabreSquadron.exe;
// its DLLs from HD2_GAME_DIR). Every Windows call both make is the test's, logged (its 20 import slots; the port's
// renamed: autorestart_system.h); its operator new / delete the test's heap's. Nothing real is opened or started.
// The pipe thread runs on each Sleep of the watchdog's: the messages scripted for that round are read, then the thread,
// waiting for the next client, is left (a jump) until the next round; once its read fails it has ended. A run is cut
// after a number of rounds. The logs of the two sides and the sessions they watch are compared.
// Not given (the original reads or writes past a buffer): a pipe message without a 0 in its first 50 bytes; a session
// name of 49 characters or more for WatchSession / UnwatchSession (a "Fix:", tested apart).
// Not compared: the process and thread handles CreateProcessA gives (the port closes them, a "Fix:"; checked apart); the
// pipe handle the original's WatchSession leaves in the watchdog's global (unused in a server process).
// HD2_AUTORESTART_ROUNDS: cases (default 3,000); HD2_AUTORESTART_SEED; HD2_AUTORESTART_SHOW=case: both logs.
#include <windows.h>

#include <cstdarg>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <random>
#include <set>
#include <string>
#include <vector>

#define HD2_DEDICATED 1
#include "autorestart_system.h"
#include "net/net_autorestart.h"
#include "original_exe.h"

namespace {

int checks, failures, g_round, g_side, g_show = -1;
const char *g_case = "";
std::mt19937 g_rng, g_answers;
std::vector<std::string> g_log;

int I(int lo, int hi) { return lo + int(g_rng() % uint32_t(hi - lo + 1)); }
bool P(double p) { return (g_rng() & 0xFFFFFF) < uint32_t(p * 0x1000000); }
uint32_t Answer(uint32_t n) { return uint32_t(g_answers()) % n; }

void Log(const char *format, ...)
{
    char text[1200];
    va_list args;
    va_start(args, format);
    std::vsnprintf(text, sizeof text, format, args);
    va_end(args);
    g_log.push_back(text);
}
#define CHECK(cond, ...)                                                                                                         \
    do {                                                                                                                         \
        ++checks;                                                                                                                \
        if (!(cond)) {                                                                                                           \
            ++failures;                                                                                                          \
            if (failures <= 30) {                                                                                                \
                std::printf("FAIL [%s round %d] ", g_case, g_round);                                                             \
                std::printf(__VA_ARGS__);                                                                                        \
                std::printf("\n");                                                                                               \
            }                                                                                                                    \
        }                                                                                                                        \
    } while (0)
void CompareLogs(const std::vector<std::string> &a, const std::vector<std::string> &b)
{
    if (g_show == g_round)
        for (size_t i = 0; i < std::max(a.size(), b.size()); ++i)
            std::printf("%s\n  %s\n", i < a.size() ? a[i].c_str() : "-", i < b.size() ? b[i].c_str() : "-");
    size_t i = 0;
    while (i < a.size() && i < b.size() && a[i] == b[i])
        ++i;
    CHECK(i == a.size() && i == b.size(), "log line %u of %u / %u:\n  orig %s\n  port %s\n  after %s", unsigned(i + 1), unsigned(a.size()),
          unsigned(b.size()), i < a.size() ? a[i].c_str() : "(end)", i < b.size() ? b[i].c_str() : "(end)",
          i ? a[i - 1].c_str() : "(start)");
}
std::string Hex(const void *data, size_t size)
{
    std::string s;
    char b[4];
    for (size_t i = 0; i < size; ++i) {
        std::snprintf(b, sizeof b, "%02x", static_cast<const uint8_t *>(data)[i]);
        s += b;
    }
    return s;
}

// --- The script of a case: the same on each side ---------------------------------------------------------------------
std::vector<std::vector<std::string>> g_batches;   // per round of the watchdog, the pipe's messages
int g_sleepLimit;
// The run's state.
int g_sleeps, g_handles, g_processHandles, g_processClosed;
size_t g_batch, g_message;
DWORD g_lastError;
bool g_threadAlive, g_spun;
LPTHREAD_START_ROUTINE g_thread;
void *g_runJump[5], *g_pipeJump[5];

constexpr uintptr_t PROCESS_HANDLES = 0x5000;
HANDLE NewHandle() { return reinterpret_cast<HANDLE>(uintptr_t(0x100 + 4 * ++g_handles)); }

void LogSessions()
{
    S_AutorestartState s = {};
    if (g_side) {
        PortAutorestartState(s);
    } else {
        const uint8_t *const first = OriginalAt<uint8_t *const *>(0x009ddd60)[0], *const last = OriginalAt<uint8_t *const *>(0x009ddd64)[0];
        s.sessions = first ? int((last - first) / 0x32) : 0;
        for (int i = 0; i < s.sessions && i < 64; ++i)
            s.names[i] = reinterpret_cast<const char *>(first + 0x32 * i);
        s.stopping = *OriginalAt<bool *>(0x009ddd54);
    }
    std::string text = "sessions";
    for (int i = 0; i < s.sessions && i < 64; ++i)
        text += std::string(" '") + s.names[i] + "'";
    Log("%s stopping %d", text.c_str(), s.stopping);
}

}  // namespace

HANDLE WINAPI X_CreateNamedPipeA(const char *name, DWORD openMode, DWORD pipeMode, DWORD instances, DWORD outSize, DWORD inSize,
                                 DWORD timeout, SECURITY_ATTRIBUTES *attributes)
{
    Log("CreateNamedPipeA %s %lx %lx %lu %lu %lu %lu %p", name, openMode, pipeMode, instances, outSize, inSize, timeout,
        static_cast<void *>(attributes));
    return reinterpret_cast<HANDLE>(uintptr_t(0x77));
}
BOOL WINAPI X_TerminateThread(HANDLE thread, DWORD code)
{
    Log("TerminateThread %p %lu", thread, code);
    return TRUE;
}
BOOL WINAPI X_ConnectNamedPipe(HANDLE pipe, OVERLAPPED *overlapped)
{
    if (g_message >= g_batches[g_batch].size())   // (no client: the thread waits until the next round)
        __builtin_longjmp(g_pipeJump, 1);
    const uint32_t a = Answer(5);
    Log("ConnectNamedPipe %p %p", pipe, static_cast<void *>(overlapped));
    if (a == 0 && !g_spun) {   // (failed: tried again)
        g_spun = true;
        g_lastError = ERROR_NO_DATA;
        return FALSE;
    }
    g_spun = false;
    g_lastError = ERROR_PIPE_CONNECTED;
    return a == 1 ? FALSE : TRUE;
}
BOOL WINAPI X_FlushFileBuffers(HANDLE file)
{
    Log("FlushFileBuffers %p", file);
    return TRUE;
}
BOOL WINAPI X_DisconnectNamedPipe(HANDLE pipe)
{
    Log("DisconnectNamedPipe %p", pipe);
    return TRUE;
}
HANDLE WINAPI X_CreateMutexA(SECURITY_ATTRIBUTES *attributes, BOOL owner, const char *name)
{
    static const DWORD ERRORS[] = {0, ERROR_ALREADY_EXISTS, ERROR_ALREADY_EXISTS, ERROR_ACCESS_DENIED, ERROR_INVALID_HANDLE};
    g_lastError = ERRORS[Answer(5)];
    HANDLE const h = NewHandle();
    Log("CreateMutexA %p %d '%s' -> %p (%lu)", static_cast<void *>(attributes), owner, name, h, g_lastError);
    return h;
}
BOOL WINAPI X_WaitNamedPipeA(const char *name, DWORD timeout)
{
    Log("WaitNamedPipeA %s %lu", name, timeout);
    return Answer(2);
}
HANDLE WINAPI X_CreateThread(SECURITY_ATTRIBUTES *attributes, SIZE_T stack, LPTHREAD_START_ROUTINE start, void *parameter, DWORD flags,
                             DWORD *id)
{
    Log("CreateThread %p %lu %p %lu %d", static_cast<void *>(attributes), static_cast<unsigned long>(stack), parameter, flags, id != nullptr);
    g_thread = start;
    g_threadAlive = true;
    *id = 99;
    return reinterpret_cast<HANDLE>(uintptr_t(0x88));
}
void WINAPI X_GetStartupInfoA(STARTUPINFOA *info)
{
    Log("GetStartupInfoA");
    std::memset(info, 0, sizeof *info);
    info->cb = sizeof *info;
}
BOOL WINAPI X_CreateProcessA(const char *application, char *commandLine, SECURITY_ATTRIBUTES *process, SECURITY_ATTRIBUTES *thread,
                             BOOL inherit, DWORD flags, void *environment, const char *directory, STARTUPINFOA *startup,
                             PROCESS_INFORMATION *information)
{
    const BOOL ok = Answer(4) != 0;
    Log("CreateProcessA '%s' '%s' %p %p %d %lx %p %p %lu -> %d", application, commandLine, static_cast<void *>(process),
        static_cast<void *>(thread), inherit, flags, environment, static_cast<const void *>(directory), startup ? startup->cb : 0, ok);
    if (ok) {
        information->hProcess = reinterpret_cast<HANDLE>(PROCESS_HANDLES + 8 * g_processHandles++);
        information->hThread = reinterpret_cast<HANDLE>(PROCESS_HANDLES + 8 * g_processHandles++);
        information->dwProcessId = information->dwThreadId = 5;
    }
    return ok;
}
void WINAPI X_Sleep(DWORD ms)
{
    Log("Sleep %lu", ms);
    if (++g_sleeps > g_sleepLimit)
        __builtin_longjmp(g_runJump, 1);
    g_batch = size_t(g_sleeps - 1) % g_batches.size();
    g_message = 0;
    if (g_threadAlive && !__builtin_setjmp(g_pipeJump)) {
        const DWORD r = g_thread(nullptr);
        Log("thread ended %lu", r);
        g_threadAlive = false;
    }
    LogSessions();
}
BOOL WINAPI X_WriteFile(HANDLE file, const void *data, DWORD size, DWORD *written, OVERLAPPED *overlapped)
{
    Log("WriteFile %p %s %d %p", file, Hex(data, size).c_str(), written != nullptr, static_cast<void *>(overlapped));
    *written = size;
    return TRUE;
}
BOOL WINAPI X_ReadFile(HANDLE file, void *data, DWORD size, DWORD *read, OVERLAPPED *overlapped)
{
    const std::string &m = g_batches[g_batch][g_message++];
    Log("ReadFile %p %lu %d %p: %s", file, size, read != nullptr, static_cast<void *>(overlapped), Hex(m.data(), m.size()).c_str());
    if (m == "fail") {
        *read = 0;
        g_lastError = ERROR_BROKEN_PIPE;
        return FALSE;
    }
    *read = std::min<DWORD>(size, DWORD(m.size()));
    std::memcpy(data, m.data(), *read);
    if (m.size() > size) {
        g_lastError = ERROR_MORE_DATA;
        return FALSE;
    }
    return TRUE;
}
HANDLE WINAPI X_CreateFileA(const char *name, DWORD access, DWORD share, SECURITY_ATTRIBUTES *attributes, DWORD disposition, DWORD flags,
                            HANDLE templateFile)
{
    HANDLE const h = Answer(4) ? NewHandle() : INVALID_HANDLE_VALUE;
    Log("CreateFileA %s %lx %lx %p %lu %lx %p -> %p", name, access, share, static_cast<void *>(attributes), disposition, flags, templateFile, h);
    return h;
}
BOOL WINAPI X_CloseHandle(HANDLE handle)
{
    if (uintptr_t(handle) >= PROCESS_HANDLES)
        ++g_processClosed;
    else
        Log("CloseHandle %p", handle);
    return TRUE;
}
DWORD WINAPI X_GetLastError() { return g_lastError; }
void WINAPI X_EnterCriticalSection(CRITICAL_SECTION *) { Log("EnterCriticalSection"); }
void WINAPI X_LeaveCriticalSection(CRITICAL_SECTION *) { Log("LeaveCriticalSection"); }
void WINAPI X_DeleteCriticalSection(CRITICAL_SECTION *) { Log("DeleteCriticalSection"); }
void WINAPI X_InitializeCriticalSection(CRITICAL_SECTION *) { Log("InitializeCriticalSection"); }

namespace {

void *__cdecl OrigNew(size_t size) { return std::malloc(size ? size : 1); }
void __cdecl OrigDelete(void *p) { std::free(p); }

void PatchImport(uint32_t slot, const void *to)
{
    DWORD old;
    VirtualProtect(OriginalAt<void *>(slot), 4, PAGE_READWRITE, &old);
    *OriginalAt<const void **>(slot) = to;
}
template <class T> const void *Fn(T f) { return reinterpret_cast<const void *>(f); }

void SetUp()
{
    RedirectOriginal(0x00821bdb, Fn(OrigNew));
    RedirectOriginal(0x0081e6a4, Fn(OrigDelete));
    PatchImport(0x009ea870, Fn(X_CreateNamedPipeA));
    PatchImport(0x009ea874, Fn(X_TerminateThread));
    PatchImport(0x009ea878, Fn(X_ConnectNamedPipe));
    PatchImport(0x009ea87c, Fn(X_FlushFileBuffers));
    PatchImport(0x009ea880, Fn(X_DisconnectNamedPipe));
    PatchImport(0x009ea884, Fn(X_CreateMutexA));
    PatchImport(0x009ea888, Fn(X_WaitNamedPipeA));
    PatchImport(0x009ea8a4, Fn(X_CreateThread));
    PatchImport(0x009ea8b0, Fn(X_GetStartupInfoA));
    PatchImport(0x009ea8b4, Fn(X_CreateProcessA));
    PatchImport(0x009ea908, Fn(X_Sleep));
    PatchImport(0x009ea974, Fn(X_WriteFile));
    PatchImport(0x009ea97c, Fn(X_ReadFile));
    PatchImport(0x009ea980, Fn(X_CreateFileA));
    PatchImport(0x009ea9a0, Fn(X_CloseHandle));
    PatchImport(0x009ea9b4, Fn(X_GetLastError));
    PatchImport(0x009ea9bc, Fn(X_EnterCriticalSection));
    PatchImport(0x009ea9c0, Fn(X_LeaveCriticalSection));
    PatchImport(0x009ea9e8, Fn(X_DeleteCriticalSection));
    PatchImport(0x009ea9ec, Fn(X_InitializeCriticalSection));
}

const char *const NAMES[] = {"Server", "server", "Sabre Squadron 1", "x", "", "Serv", "Sabre Squadron 2",
                             "012345678901234567890123456789012345678901234567"};   // (48 characters)
std::string RandomName() { return P(0.05) ? std::string(size_t(I(0, 48)), char('a' + I(0, 3))) : NAMES[I(0, 7)]; }

// A pipe message: a kind, a name and its 0, sometimes more bytes after; or one longer than 50 bytes, empty, or a failed read.
std::string RandomMessage()
{
    if (P(0.03))
        return "fail";
    if (P(0.03))
        return "";
    if (P(0.03))
        return std::string(size_t(I(51, 60)), 'q');
    std::string m = std::string(1, P(0.9) ? (P(0.6) ? 'A' : 'R') : char(I(0, 255))) + RandomName();
    m += '\0';
    if (P(0.1))
        m += std::string(size_t(I(1, 20)), char(I(0, 255)));
    return m.substr(0, std::max(m.find('\0') + 1, std::min<size_t>(m.size(), 50)));
}

void RunCase(int op, const std::string &session, int port)
{
    g_sleeps = g_handles = 0;
    g_threadAlive = g_spun = false;
    g_lastError = 0;
    static int settings[0x100];   // (the original's S_MultiplayerSettings: the port at +0x220)
    g_side ? SetPortServerPort(port) : void(settings[0x220 / 4] = port);
    *OriginalAt<void **>(0x008eb99c) = settings;
    switch (op) {
    case 0:
        if (!__builtin_setjmp(g_runJump)) {
            g_side ? RunAutoRestartWatchdog() : OriginalAt<void(__cdecl *)()>(0x007ab1a0)();
            Log("ended");
        } else {
            Log("cut");
        }
        LogSessions();
        break;
    case 1: g_side ? StartAutoRestartWatchdog() : OriginalAt<void(__cdecl *)()>(0x007ab470)(); break;
    case 2: g_side ? WatchSession(session.c_str()) : OriginalAt<void(__fastcall *)(const char *)>(0x007aae40)(session.c_str()); break;
    default: g_side ? UnwatchSession(session.c_str()) : OriginalAt<void(__fastcall *)(const char *)>(0x007aadf0)(session.c_str()); break;
    }
}

void Round()
{
    const int op = P(0.7) ? 0 : I(1, 3);
    const std::string session = RandomName();
    const int port = P(0.7) ? I(1024, 65535) : I(-99999, 999999);
    g_sleepLimit = I(1, 25);
    g_batches.assign(size_t(I(1, 6)), {});
    for (auto &b : g_batches)
        for (int n = P(0.4) ? 0 : I(1, 4); n > 0; --n)
            b.push_back(RandomMessage());
    const uint32_t seed = uint32_t(g_rng());
    std::vector<std::string> logs[2];
    int processHandles[2], closed[2];
    g_case = op == 0 ? "Watchdog" : op == 1 ? "Start" : op == 2 ? "Watch" : "Unwatch";
    for (g_side = 0; g_side < 2; ++g_side) {
        g_log.clear();
        g_answers.seed(seed);
        g_processHandles = g_processClosed = 0;
        RunCase(op, session, port);
        logs[g_side] = g_log;
        processHandles[g_side] = g_processHandles;
        closed[g_side] = g_processClosed;
    }
    g_side = 0;
    CompareLogs(logs[0], logs[1]);
    // The port's fix: the started processes' handles closed (the original leaks them).
    CHECK(closed[0] == 0 && closed[1] == processHandles[1], "process handles closed %d %d of %d", closed[0], closed[1], processHandles[1]);
}

}  // namespace

int main()
{
    if (!std::getenv("HD2_ORIGINAL_EXE")) {
        const char *ds = std::getenv("HD2_DS_EXE");
        static std::string set = std::string("HD2_ORIGINAL_EXE=") + (ds ? ds : "H:\\Other HD2 Files\\HD2DS_SabreSquadron.exe");
        _putenv(set.c_str());
    }
    int exitCode = 0;
    if (RunReservingOriginalBase(exitCode))
        return exitCode;
    if (!LoadOriginalExe()) {
        std::printf("autorestart_diff: the server executable could not be loaded\n");
        return 2;
    }
    SetUp();
    int rounds = 3000;
    if (const char *r = std::getenv("HD2_AUTORESTART_ROUNDS"))
        rounds = std::atoi(r);
    if (const char *s = std::getenv("HD2_AUTORESTART_SEED"))
        g_rng.seed(uint32_t(std::atoi(s)));
    if (const char *s = std::getenv("HD2_AUTORESTART_SHOW"))
        g_show = std::atoi(s);
    for (g_round = 0; g_round < rounds; ++g_round)
        Round();
    // The port's fix: a session name of 49 characters or more is cut to the message's 50 bytes (the original's
    // sprintf writes past its buffer, and the watchdog's pipe ends on a longer message).
    g_case = "Watch, fix";
    g_log.clear();
    g_answers.seed(1);
    g_side = 1;
    const std::string longName(200, 'n');
    while (g_log.empty() || g_log.back().rfind("WriteFile", 0) != 0) {
        g_log.clear();
        WatchSession(longName.c_str());
    }
    CHECK(g_log[0].find("'" + std::string(48, 'n') + "'") != std::string::npos &&
              g_log.back().find(" 41" + Hex(longName.data(), 48) + "00 ") != std::string::npos,
          "a long session: %s / %s", g_log[0].c_str(), g_log.back().c_str());
    // The port's fix: a pipe message of 50 bytes without its 0 ends there (the original reads on).
    g_case = "Thread, fix";
    g_batches = {{"A" + std::string(49, 'm')}};
    g_batch = g_message = 0;
    g_answers.seed(3);
    if (!__builtin_setjmp(g_pipeJump))
        PortWatchPipeThread(nullptr);
    S_AutorestartState state = {};
    PortAutorestartState(state);
    CHECK(state.sessions > 0 && state.names[state.sessions - 1] == std::string(49, 'm'), "a message without its 0: %d '%s'", state.sessions,
          state.sessions ? state.names[state.sessions - 1] : "");
    g_side = 0;
    std::printf("autorestart_diff: %d checks, %d failures\n", checks, failures);
    std::fflush(stdout);
    return failures != 0;
}
