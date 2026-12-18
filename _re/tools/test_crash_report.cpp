// The crash report off Windows (src/game/crash_report.cpp's signal handler). Built and run by test_crash_report.py;
// exit code 0 = passed.
//
// It runs itself as a child that really crashes, three ways (a write through a null pointer, abort(), a stack
// overflow, which the handler reports from its own stack), and reads the report the child appended to <exe>.RPT
// beside the executable: the original's frame, the signal as a Windows exception, the registers, the call stack
// starting in the faulting function, and OnFatalError's ending. A POSIX build only (not MinGW's LS3D_FORCE_POSIX
// check build, which has no signal handler).
#include "common/win_shim.h"

#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>

#include "game/crash_report.h"
#include "game/pending.h"
#include "ls3d/igraph.h"

uint32_t g_gameRole = 7;
extern "C" uint32_t GetEngineVersion() { return 1234; }
extern "C" void dbgPrintf2(const char *, ...) {}

#if !LS3D_POSIX || defined(_WIN32)
int main()
{
    std::printf("test_crash_report: the signal handler is the POSIX systems' (skipped)\n");
    return 0;
}
#else
#include <csignal>
#include <sys/wait.h>
#include <unistd.h>


namespace {

int g_checks = 0;
int g_failures = 0;

void Check(bool ok, const char *what, const std::string &report)
{
    ++g_checks;
    if (!ok) {
        ++g_failures;
        std::printf("FAILED: %s\n", what);
        if (!report.empty())
            std::printf("---- the report ----\n%s\n--------------------\n", report.c_str());
    }
}

bool Has(const std::string &text, const char *part) { return text.find(part) != std::string::npos; }

std::string ReadAll(const std::string &path)
{
    std::string text;
    if (FILE *file = std::fopen(path.c_str(), "rb")) {
        char block[4096];
        size_t got;
        while ((got = std::fread(block, 1, sizeof(block), file)) != 0)
            text.append(block, got);
        std::fclose(file);
    }
    return text;
}

// The executable's path as the file system's, and its report's.
std::string ExePath()
{
    char path[4096];
    const DWORD length = GetModuleFileNameA(nullptr, path, sizeof(path));
    std::string exe(path, length);
    for (char &c : exe)
        if (c == '\\')
            c = '/';
    return exe;
}

}  // namespace

// (Exported, with -rdynamic: the report names them. The target is read at run time, so that Clang does not make a
// copy of the function for a null argument, which it names TestCrashWriteNull.specialized.1 and does not export.)
volatile int *volatile g_crashTarget = nullptr;

extern "C" __attribute__((noinline)) void TestCrashWriteNull(volatile int *target)
{
    *target = 0x1234;
}

extern "C" __attribute__((noinline)) int TestCrashRecurse(int depth)
{
    volatile char pad[512];
    pad[0] = static_cast<char>(depth);
    return TestCrashRecurse(depth + 1) + pad[0];
}

namespace {

int Child(const char *kind)
{
    g_fatalErrorHandler = OnFatalError;
    if (!std::strcmp(kind, "null"))
        TestCrashWriteNull(g_crashTarget);
    else if (!std::strcmp(kind, "abort"))
        std::abort();
    else if (!std::strcmp(kind, "overflow"))
        return TestCrashRecurse(0);
    return 3;   // (not reached)
}

// Runs the child; its report, and the signal that ended it (0: none).
std::string RunChild(const std::string &exe, const char *kind, int *signal)
{
    const std::string report = exe + ".RPT";
    std::remove(report.c_str());
    *signal = 0;
    const pid_t pid = fork();
    if (pid == 0) {
        execl(exe.c_str(), exe.c_str(), "child", kind, static_cast<char *>(nullptr));
        _exit(127);
    }
    int status = 0;
    waitpid(pid, &status, 0);
    if (WIFSIGNALED(status))
        *signal = WTERMSIG(status);
    return ReadAll(report);
}

// The parts every report has.
void CheckFrame(const char *kind, const std::string &report)
{
    const std::string what = std::string(kind) + ": ";
    Check(!report.empty(), (what + "the report is written to <exe>.RPT").c_str(), report);
    Check(Has(report, "C_ExceptionHandler::UnhandledExceptionFilter() : exception raised"),
          (what + "the original's first line").c_str(), report);
    Check(Has(report, "Machine: \"") && Has(report, "LS3DVer: 1234") && Has(report, "BuildID: [Aug 18 2004 16:38:15]"),
          (what + "the machine, the engine and the build").c_str(), report);
    Check(Has(report, "Fault address:  ") && Has(report, " 00:"), (what + "the fault's address in its module").c_str(),
          report);
    Check(Has(report, "[PC=") && !Has(report, "[PC=0000000000000000]"), (what + "the registers").c_str(), report);
    Check(Has(report, "\nCall stack:\n  [0x"), (what + "the call stack").c_str(), report);
    Check(Has(report, "RELEASE - SINGLEPLAYER"), (what + "OnFatalError's ending").c_str(), report);
}

}  // namespace

int main(int argc, char **argv)
{
    if (argc == 3 && !std::strcmp(argv[1], "child"))
        return Child(argv[2]);

    const std::string exe = ExePath();
    const std::string name = exe.substr(exe.find_last_of('/') + 1);
    int signal = 0;

    std::string report = RunChild(exe, "null", &signal);
    CheckFrame("null", report);
    Check(signal == SIGSEGV || signal == SIGBUS, "null: the child ends by its signal", "");
    Check(Has(report, "Exception code: C0000005 ACCESS_VIOLATION"), "null: the signal as Windows' exception", report);
    Check(Has(report, ("Signal: " + std::to_string(signal) + " (").c_str()), "null: the signal itself", report);
    // The call stack starts in the faulting function, then its caller, the child's.
    const size_t stack = report.find("Call stack:");
    const size_t first = report.find("TestCrashWriteNull", stack == std::string::npos ? 0 : stack);
    Check(stack != std::string::npos && first != std::string::npos && report.find("\n", stack + 12) > first,
          "null: the first frame is the faulting function's", report);
    // (By its file name: macOS gives the module's real path, /private/var/... for /var/...)
    Check(Has(report, ("/" + name + "+0x").c_str()), "null: the frames' module and offset", report);

    report = RunChild(exe, "abort", &signal);
    CheckFrame("abort", report);
    Check(signal == SIGABRT, "abort: the child ends by SIGABRT", "");
    Check(Has(report, "Exception code: 40000015 FATAL_APP_EXIT"), "abort: the signal as Windows' exception", report);

    report = RunChild(exe, "overflow", &signal);
    CheckFrame("overflow", report);
    Check(signal == SIGSEGV || signal == SIGBUS, "overflow: the child ends by its signal", "");
    Check(Has(report, "TestCrashRecurse"), "overflow: reported from the handler's own stack", report);

    // Nothing named with the path's backslashes in the working folder (the report's path is the file system's; an
    // executable without an extension gets .RPT added).
    std::string backslashed = exe;
    for (char &c : backslashed)
        if (c == '/')
            c = '\\';
    Check(access(backslashed.c_str(), F_OK) != 0 && access((backslashed + ".RPT").c_str(), F_OK) != 0,
          "no file named with backslashes", "");
    std::remove((exe + ".RPT").c_str());

    std::printf("test_crash_report: %d checks, %d failed (%s)\n", g_checks, g_failures, name.c_str());
    return g_failures ? 1 : 0;
}
#endif
