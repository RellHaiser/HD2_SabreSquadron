// The dedicated server's `-autorestart` (only in HD2_DEDICATED). A server hosting with `autorestart 1` starts a copy of
// itself with that switch and keeps a mutex named after its session, telling the copy the name over a named pipe. Every
// 10 s the copy tries the mutexes of its sessions: one no process holds is a server that has gone, and is started again.
#ifdef HD2_DEDICATED

#include "net/net_autorestart.h"

#include "common/win_shim.h"

#include <cstdio>
#include <cstring>
#include <vector>

#include "game/pending.h"
#include "game/profile.h"

#if !LS3D_POSIX
namespace {

const char kPipeName[] = "\\\\.\\pipe\\autorestart";
const char kWatchdogMutex[] = "HD2AutoRestart";
const char kServerExe[] = "hd2ds_sabresquadron.exe";

constexpr DWORD kCheckInterval = 10000;
constexpr DWORD kPipeWait = 3000;
constexpr int kIdleRounds = 10;                     // rounds without a session before the watchdog gives up
constexpr int kMessageSize = 0x32;                  // a pipe message: 'A' or 'R', the name and its 0

struct S_WatchedSession {
    char name[kMessageSize];
    // (1.12-improved) The session's port, sent after the name's 0 (-1: not sent, an original server's message).
    int port = -1;
};

bool g_watchStopping;                               // (DS 0x009ddd54) the last session has said it has ended
HANDLE g_watchPipe;                                 // (DS 0x009ddd58)
std::vector<S_WatchedSession> g_watchedSessions;    // (DS 0x009ddd5c)
CRITICAL_SECTION g_watchedLock;                     // (DS 0x009ddd6c)
HANDLE g_watchMutex;                                // (DS 0x009ddd84) kept open while the process lives

bool MutexAlreadyExisted()
{
    const DWORD error = GetLastError();
    return error == ERROR_ALREADY_EXISTS || error == ERROR_ACCESS_DENIED;
}

int FindSession(const char *name)
{
    for (int i = 0; i < static_cast<int>(g_watchedSessions.size()); ++i) {
        if (std::strcmp(g_watchedSessions[i].name, name) == 0)
            return i;
    }
    return -1;
}

// The messages of the servers, one client at a time.
DWORD WINAPI WatchPipeThread(void *)                // (DS 0x007aaeb0)
{
    for (;;) {
        while (!ConnectNamedPipe(g_watchPipe, nullptr) && GetLastError() != ERROR_PIPE_CONNECTED) {
        }
        char message[kMessageSize + 2];
        DWORD read = 0;
        if (!ReadFile(g_watchPipe, message, kMessageSize, &read, nullptr) || read == 0)
            return 0;
        // (Fix: a message without its 0 stops here; the original read on.)
        message[kMessageSize] = 0;
        message[kMessageSize + 1] = 0;
        const char *const name = message + 1;
        // (1.12-improved) The port that follows the name's 0, if the message has it.
        int port = -1;
        const size_t nameEnd = 1 + std::strlen(name) + 1;
        if (nameEnd < read) {
            int value = 0;
            if (std::sscanf(message + nameEnd, "%d", &value) == 1 && value > 0 && value < 0x10000)
                port = value;
        }
        EnterCriticalSection(&g_watchedLock);
        if (message[0] == 'A') {
            const int known = FindSession(name);
            if (known < 0) {
                S_WatchedSession session;
                std::strcpy(session.name, name);
                session.port = port;
                g_watchedSessions.push_back(session);
            } else if (port != -1) {
                g_watchedSessions[known].port = port;
            }
        } else if (message[0] == 'R') {
            const int index = FindSession(name);
            if (index >= 0)
                g_watchedSessions.erase(g_watchedSessions.begin() + index);
            if (g_watchedSessions.empty())
                g_watchStopping = true;
        }
        LeaveCriticalSection(&g_watchedLock);
        FlushFileBuffers(g_watchPipe);
        DisconnectNamedPipe(g_watchPipe);
    }
}

// Fix (1.12-improved, G1): the server started is this executable, by its own path. The original started
// hd2ds_sabresquadron.exe from the working folder, so a renamed server (HD2DS_Port.exe) started the original or nothing.
const char *ServerPath()
{
    static char path[MAX_PATH] = {};
    if (!path[0]) {
        const DWORD length = GetModuleFileNameA(nullptr, path, sizeof path);
        if (length == 0 || length >= sizeof path)
            std::strcpy(path, kServerExe);
    }
    return path;
}

bool StartServerProcess(char *commandLine)
{
    STARTUPINFOA startup;
    GetStartupInfoA(&startup);
    PROCESS_INFORMATION process;
    if (!CreateProcessA(ServerPath(), commandLine, nullptr, nullptr, FALSE, 0, nullptr, nullptr, &startup, &process))
        return false;
    // (Fix: the handles closed; the original leaked them.)
    CloseHandle(process.hThread);
    CloseHandle(process.hProcess);
    return true;
}

// A session's message: 'A' / 'R' and its name, cut to the size of a pipe message. (1.12-improved) An 'A' message
// carries the session's port after the name's 0 when it fits (an original watchdog reads only up to the 0); the
// message's size is returned.
DWORD MakeMessage(char (&message)[kMessageSize], char kind, const char *session, int port = -1)
{
    // (Fix: cut to the size; the original's sprintf wrote past 52 bytes, and a longer message stops the watchdog's pipe.)
    std::snprintf(message, sizeof message, "%c%s", kind, session);
    size_t size = std::strlen(message) + 1;
    if (port > 0) {
        char digits[8];
        const int length = std::snprintf(digits, sizeof digits, "%d", port);
        if (length > 0 && size + static_cast<size_t>(length) + 1 <= sizeof message) {
            std::memcpy(message + size, digits, static_cast<size_t>(length) + 1);
            size += static_cast<size_t>(length) + 1;
        }
    }
    return static_cast<DWORD>(size);
}

void SendMessageToWatchdog(const char (&message)[kMessageSize], DWORD size)     // (DS 0x007aad60)
{
    WaitNamedPipeA(kPipeName, kPipeWait);
    HANDLE pipe = CreateFileA(kPipeName, GENERIC_WRITE, 0, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (pipe == INVALID_HANDLE_VALUE)
        return;
    DWORD written;
    WriteFile(pipe, message, size, &written, nullptr);
    CloseHandle(pipe);
}

}  // namespace

void RunAutoRestartWatchdog()                       // (DS 0x007ab1a0)
{
    g_watchStopping = false;
    g_watchMutex = CreateMutexA(nullptr, FALSE, kWatchdogMutex);
    InitializeCriticalSection(&g_watchedLock);
    g_watchedSessions.clear();
    g_watchPipe = CreateNamedPipeA(kPipeName, PIPE_ACCESS_INBOUND, PIPE_TYPE_MESSAGE | PIPE_READMODE_MESSAGE,
                                   PIPE_UNLIMITED_INSTANCES, 1000, 1000, 100, nullptr);
    DWORD threadId;
    HANDLE thread = CreateThread(nullptr, 0x2000, WatchPipeThread, nullptr, 0, &threadId);
    int idleRounds = 0;
    size_t sessions;
    do {
        Sleep(kCheckInterval);
        EnterCriticalSection(&g_watchedLock);
        for (size_t i = 0; i < g_watchedSessions.size(); ++i) {
            idleRounds = 0;
            HANDLE mutex = CreateMutexA(nullptr, FALSE, g_watchedSessions[i].name);
            const bool held = MutexAlreadyExisted();
            CloseHandle(mutex);
            if (held)
                continue;
            // Fix (1.12-improved, S1): the file Host wrote, XDServer_<port>.txt, of the session's port. The original's
            // format "...-exec %DServer_%5d.txt" printed "%D" as "D", so it started a server on DServer_<port>.txt that
            // hosted nothing and took no mutex, another every round; and <port> was this process's, the default. (A
            // session whose server sent no port, an original's, still gets this process's.)
            const int port = g_watchedSessions[i].port != -1 ? g_watchedSessions[i].port : g_gameProfile.m_mpSettings->port;
            char command[MAX_PATH + 64];
            std::snprintf(command, sizeof command, "\"%s\" -cmd -exec XDServer_%5d.txt", ServerPath(), port);
            LeaveCriticalSection(&g_watchedLock);
            StartServerProcess(command);
            EnterCriticalSection(&g_watchedLock);
        }
        ++idleRounds;
        sessions = g_watchedSessions.size();
        LeaveCriticalSection(&g_watchedLock);
    } while (sessions != 0 || (idleRounds < kIdleRounds && !g_watchStopping));
    TerminateThread(thread, 0);
    CloseHandle(g_watchPipe);
    DeleteCriticalSection(&g_watchedLock);
}

void StartAutoRestartWatchdog()                     // (DS 0x007ab470)
{
    g_watchMutex = CreateMutexA(nullptr, FALSE, kWatchdogMutex);
    const bool running = MutexAlreadyExisted();
    CloseHandle(g_watchMutex);
    if (running)
        return;
    char command[MAX_PATH + 32];
    std::snprintf(command, sizeof command, "\"%s\" -autorestart", ServerPath());
    StartServerProcess(command);
}

void WatchSession(const char *session)              // (DS 0x007aae40)
{
    char message[kMessageSize];
    const DWORD size = MakeMessage(message, 'A', session, g_gameProfile.m_mpSettings->port);
    g_watchMutex = CreateMutexA(nullptr, FALSE, message + 1);
    SendMessageToWatchdog(message, size);
}

void UnwatchSession(const char *session)            // (DS 0x007aadf0)
{
    char message[kMessageSize];
    const DWORD size = MakeMessage(message, 'R', session);
    SendMessageToWatchdog(message, size);
}

#else
// Off Windows the same design on POSIX's terms: a named mutex is a lock (flock) on a file in the temporary directory,
// which the system releases when its process ends, as Windows does a mutex's; the named pipe is a FIFO there, carrying
// messages of a fixed size (kMessageSize: written at once, read whole); the processes are spawned.
#if !defined(_WIN32)   // (a LS3D_FORCE_POSIX check build on Windows: none of this, the switch does nothing)
#include <fcntl.h>
#include <spawn.h>
#include <sys/file.h>
#include <sys/stat.h>
#include <unistd.h>

#include <cctype>
#include <cstdlib>
#include <mutex>
#include <string>
#include <thread>

extern char **environ;

namespace {

const char kPipeName[] = "autorestart";
const char kWatchdogMutex[] = "HD2AutoRestart";
const char kServerExe[] = "hd2ds_sabresquadron";

constexpr unsigned kCheckInterval = 10000;
constexpr int kPipeWait = 3000;
constexpr int kIdleRounds = 10;
constexpr int kMessageSize = 0x32;

struct S_WatchedSession {
    char name[kMessageSize];
    int port = -1;
};

bool g_watchStopping;
std::vector<S_WatchedSession> g_watchedSessions;
std::mutex g_watchedLock;
int g_watchMutex = -1;                              // the lock kept while the process lives

// A name in the temporary directory: hd2ds_<name>, its characters other than letters and digits as '_'.
std::string TempPath(const char *name, const char *suffix)
{
    const char *dir = std::getenv("TMPDIR");
    std::string path = dir && *dir ? dir : "/tmp";
    path += "/hd2ds_";
    for (const char *p = name; *p; ++p)
        path += std::isalnum(static_cast<unsigned char>(*p)) ? *p : '_';
    return path + suffix;
}

// The named mutex taken: its lock's descriptor, or -1 when another process holds it (or the file cannot be made,
// as Windows' ERROR_ACCESS_DENIED: held).
int TakeLock(const char *name)
{
    const int file = open(TempPath(name, ".lock").c_str(), O_RDWR | O_CREAT | O_CLOEXEC, 0600);
    if (file < 0)
        return -1;
    if (flock(file, LOCK_EX | LOCK_NB) != 0) {
        close(file);
        return -1;
    }
    return file;
}

bool LockHeld(const char *name)
{
    const int file = TakeLock(name);
    if (file < 0)
        return true;
    close(file);
    return false;
}

int FindSession(const char *name)
{
    for (int i = 0; i < static_cast<int>(g_watchedSessions.size()); ++i) {
        if (std::strcmp(g_watchedSessions[i].name, name) == 0)
            return i;
    }
    return -1;
}

// The messages of the servers (WatchPipeThread's).
void WatchPipe(int pipe)
{
    for (;;) {
        char message[kMessageSize + 2] = {};
        ssize_t read = 0;
        while (read < kMessageSize) {
            const ssize_t got = ::read(pipe, message + read, static_cast<size_t>(kMessageSize - read));
            if (got <= 0)
                return;
            read += got;
        }
        const char *const name = message + 1;
        int port = -1;
        const size_t nameEnd = 1 + std::strlen(name) + 1;
        if (nameEnd < static_cast<size_t>(kMessageSize)) {
            int value = 0;
            if (std::sscanf(message + nameEnd, "%d", &value) == 1 && value > 0 && value < 0x10000)
                port = value;
        }
        std::lock_guard<std::mutex> lock(g_watchedLock);
        if (message[0] == 'A') {
            const int known = FindSession(name);
            if (known < 0) {
                S_WatchedSession session;
                std::strcpy(session.name, name);
                session.port = port;
                g_watchedSessions.push_back(session);
            } else if (port != -1) {
                g_watchedSessions[known].port = port;
            }
        } else if (message[0] == 'R') {
            const int index = FindSession(name);
            if (index >= 0)
                g_watchedSessions.erase(g_watchedSessions.begin() + index);
            if (g_watchedSessions.empty())
                g_watchStopping = true;
        }
    }
}

// This executable, by its own path (G1).
std::string ServerPath()
{
    char path[MAX_PATH] = {};
    const DWORD length = GetModuleFileNameA(nullptr, path, sizeof path);
    return length == 0 || length >= sizeof path ? std::string("./") + kServerExe : ci_path::Resolve(path);
}

bool StartServerProcess(std::vector<std::string> arguments)
{
    std::vector<char *> argv;
    for (std::string &argument : arguments)
        argv.push_back(&argument[0]);
    argv.push_back(nullptr);
    pid_t process;
    return posix_spawn(&process, argv[0], nullptr, nullptr, argv.data(), environ) == 0;
}

// A session's message, in the FIFO's fixed size (MakeMessage's content: 'A' / 'R', the name, its 0, the port).
void MakeMessage(char (&message)[kMessageSize], char kind, const char *session, int port = -1)
{
    std::memset(message, 0, sizeof message);
    std::snprintf(message, sizeof message, "%c%s", kind, session);
    const size_t size = std::strlen(message) + 1;
    if (port > 0) {
        char digits[8];
        const int length = std::snprintf(digits, sizeof digits, "%d", port);
        if (length > 0 && size + static_cast<size_t>(length) + 1 <= sizeof message)
            std::memcpy(message + size, digits, static_cast<size_t>(length) + 1);
    }
}

// Waits up to kPipeWait for the watchdog's FIFO to have its reader (WaitNamedPipeA's wait).
void SendMessageToWatchdog(const char (&message)[kMessageSize])
{
    const std::string path = TempPath(kPipeName, ".fifo");
    for (int waited = 0; waited <= kPipeWait; waited += 100) {
        const int pipe = open(path.c_str(), O_WRONLY | O_NONBLOCK | O_CLOEXEC);
        if (pipe >= 0) {
            const ssize_t written = write(pipe, message, kMessageSize);
            (void)written;
            close(pipe);
            return;
        }
        if (errno != ENXIO)
            return;
        Sleep(100);
    }
}

}  // namespace

void RunAutoRestartWatchdog()
{
    g_watchStopping = false;
    g_watchMutex = TakeLock(kWatchdogMutex);
    g_watchedSessions.clear();
    const std::string path = TempPath(kPipeName, ".fifo");
    mkfifo(path.c_str(), 0600);
    // (Read and write: the FIFO keeps a writer, so a server closing its end is no end of file.)
    const int pipe = open(path.c_str(), O_RDWR | O_CLOEXEC);
    if (pipe >= 0)
        std::thread(WatchPipe, pipe).detach();
    int idleRounds = 0;
    size_t sessions;
    do {
        Sleep(kCheckInterval);
        std::unique_lock<std::mutex> lock(g_watchedLock);
        for (size_t i = 0; i < g_watchedSessions.size(); ++i) {
            idleRounds = 0;
            if (LockHeld(g_watchedSessions[i].name))
                continue;
            const int port = g_watchedSessions[i].port != -1 ? g_watchedSessions[i].port : g_gameProfile.m_mpSettings->port;
            char file[64];
            std::snprintf(file, sizeof file, "XDServer_%5d.txt", port);
            lock.unlock();
            StartServerProcess({ServerPath(), "-cmd", "-exec", file});
            lock.lock();
        }
        ++idleRounds;
        sessions = g_watchedSessions.size();
    } while (sessions != 0 || (idleRounds < kIdleRounds && !g_watchStopping));
    // (The reader thread ends with the process.)
}

void StartAutoRestartWatchdog()
{
    if (LockHeld(kWatchdogMutex))
        return;
    StartServerProcess({ServerPath(), "-autorestart"});
}

void WatchSession(const char *session)
{
    char message[kMessageSize];
    MakeMessage(message, 'A', session, g_gameProfile.m_mpSettings->port);
    g_watchMutex = TakeLock(message + 1);
    SendMessageToWatchdog(message);
}

void UnwatchSession(const char *session)
{
    char message[kMessageSize];
    MakeMessage(message, 'R', session);
    SendMessageToWatchdog(message);
}
#else
void RunAutoRestartWatchdog() {}
void StartAutoRestartWatchdog() {}
void WatchSession(const char *) {}
void UnwatchSession(const char *) {}
#endif
#endif

#endif
