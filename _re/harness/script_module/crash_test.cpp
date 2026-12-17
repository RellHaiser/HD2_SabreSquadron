// Crash reporting (part 11e: game/crash_report.cpp). MinGW; build_crash.bat; run crash_test.exe ("crash: N checks, 0 failures").
// Parts are direct calls; the end runs itself as a child that really faults, and reads the report the child left beside the exe.
#if defined(_WIN32)
#include <windows.h>
#else
#include "common/win_shim.h"
#endif

#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#if LS3D_POSIX && !defined(_WIN32)
#include <csignal>
#include <ctime>
#include <dlfcn.h>
#include <sys/wait.h>
#include <unistd.h>
#endif

#include "game/crash_report.h"
#include "game/game_texts.h"
#include "game/pending.h"
#include "ls3d/igraph.h"

uint32_t g_gameRole;
// The crash report dialog's text (CrashReportProc, not run here).
C_GameTexts g_texts;
C_str C_GameTexts::Get(int) const { return C_str(); }
extern "C" uint32_t GetEngineVersion() { return 1234; }
static std::string g_debugText;
extern "C" void dbgPrintf2(const char *format, ...)
{
    char text[0x11000];
    va_list args;
    va_start(args, format);
    std::vsnprintf(text, sizeof(text), format, args);
    va_end(args);
    g_debugText = text;
}

namespace {
int checks, failures;
#define CHECK(cond)                                                                 \
    do {                                                                            \
        ++checks;                                                                   \
        if (!(cond)) {                                                              \
            ++failures;                                                             \
            std::printf("FAIL %s:%d: %s\n", __func__, __LINE__, #cond);             \
        }                                                                           \
    } while (0)

bool Has(const std::string &text, const char *part) { return text.find(part) != std::string::npos; }

std::string ReportFile()
{
    char path[MAX_PATH];
    GetModuleFileNameA(nullptr, path, sizeof(path));
    std::strcpy(std::strrchr(path, '.') + 1, "RPT");
#if !defined(_WIN32)
    for (char *c = path; *c; ++c)
        if (*c == '\\')
            *c = '/';
#endif
    return path;
}
#if !defined(_WIN32)
bool DeleteFileA(const char *path) { return std::remove(path) == 0; }
#endif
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

#if !LS3D_POSIX   // (the exception filter's own: off Windows there is a signal handler instead, tested below)
void TestNames()
{
    CHECK(!std::strcmp(ExceptionName(0xC0000005), "ACCESS_VIOLATION"));
    CHECK(!std::strcmp(ExceptionName(0xC0000094), "INT_DIVIDE_BY_ZERO"));
    CHECK(!std::strcmp(ExceptionName(0xC00000FD), "STACK_OVERFLOW"));
    CHECK(!std::strcmp(ExceptionName(0x80000003), "BREAKPOINT"));
    CHECK(!std::strcmp(ExceptionName(0xC000008E), "FLT_DIVIDE_BY_ZERO"));
    CHECK(!std::strcmp(ExceptionName(0xC0000006), "IN_PAGE_ERROR"));
    CHECK(!std::strcmp(ExceptionName(0xC000001D), "ILLEGAL_INSTRUCTION"));
    CHECK(!std::strcmp(ExceptionName(0xC0000096), "PRIV_INSTRUCTION"));
    // Not among them: NTDLL's message.
    CHECK(std::strlen(ExceptionName(0xC0000022)) > 0);
}

#endif

void TestReportLimit()
{
    ClearCrashReport();
    CHECK(CrashReportText()[0] == '\0');
    ReportLine("a=%d %s\n", 5, "b");
    CHECK(!std::strcmp(CrashReportText(), "a=5 b\n"));
    // Full: a line that would not fit is dropped whole, a smaller one is still added.
    std::string big(1000, 'x');
    for (int i = 0; i < 200; ++i)
        ReportLine("%s", big.c_str());
    const size_t length = std::strlen(CrashReportText());
    CHECK(length < 0xFFFF && length > 0xFFFF - 1000);
    ReportLine("%s", big.c_str());
    CHECK(std::strlen(CrashReportText()) == length);
    ReportLine("yz");
    CHECK(std::strlen(CrashReportText()) == length + 2);
    ClearCrashReport();
}

#if !LS3D_POSIX
void TestLogicalAddress()
{
    char module[MAX_PATH] = "-";
    int section = 0, offset = 0;
    ClearCrashReport();
    CHECK(GetLogicalAddress(reinterpret_cast<const void *>(&TestNames), module, sizeof(module), &section, &offset));
    char self[MAX_PATH];
    GetModuleFileNameA(nullptr, self, sizeof(self));
    CHECK(!std::strcmp(module, self));
    CHECK(section == 1);                                // (.text)
    const char *base = reinterpret_cast<const char *>(GetModuleHandleA(nullptr));
    const IMAGE_NT_HEADERS *headers = reinterpret_cast<const IMAGE_NT_HEADERS *>(base + reinterpret_cast<const IMAGE_DOS_HEADER *>(base)->e_lfanew);
    const IMAGE_SECTION_HEADER *sections = IMAGE_FIRST_SECTION(headers);
    CHECK(offset == reinterpret_cast<const char *>(&TestNames) - base - static_cast<int>(sections[0].VirtualAddress));
    // The second section's offset counts from that section.
    CHECK(GetLogicalAddress(base + sections[1].VirtualAddress + 8, module, sizeof(module), &section, &offset));
    CHECK(section == 2 && offset == 8);
    CHECK(CrashReportText()[0] == '\0');
    // In no module: a line.
    CHECK(!GetLogicalAddress(reinterpret_cast<const void *>(0x10), module, sizeof(module), &section, &offset));
    CHECK(Has(CrashReportText(), "generic error 1") || Has(CrashReportText(), "generic error 2") || Has(CrashReportText(), "generic error 3"));
    CHECK(Has(CrashReportText(), "GetLogicalAddress() : generic error"));
    ClearCrashReport();
}

#endif

void TestFatalErrorFile()
{
    const std::string path = ReportFile();
    DeleteFileA(path.c_str());
    g_gameRole = 7;
    OnFatalError("first");
    std::string text = ReadAll(path);
    CHECK(text.find("first\r\r\nRELEASE - SINGLEPLAYER") == 0 || text.find("first\r\nRELEASE - SINGLEPLAYER") == 0);
    CHECK(Has(g_debugText, "first") && Has(g_debugText, "RELEASE - SINGLEPLAYER"));
    // Appended; the role's other values are multiplayer; no report.
    g_gameRole = 3;
    OnFatalError(nullptr);
    text = ReadAll(path);
    CHECK(Has(text, "first") && Has(text, "### NO crash info generated ###") && Has(text, "RELEASE - MULTIPLAYER"));
    g_gameRole = 0xF8;
    OnFatalError("third");
    CHECK(Has(ReadAll(path), "third"));
    CHECK(Has(g_debugText, "MULTIPLAYER"));
    g_gameRole = 0xF;
    OnFatalError("fourth");
    CHECK(Has(g_debugText, "SINGLEPLAYER"));
    // A report as long as the buffer goes whole (the original overflows at 10,000 bytes). A '%' is plain text.
    DeleteFileA(path.c_str());
    std::string big(0xFFFE, 'r');
    big[100] = '%';
    OnFatalError(big.c_str());
    text = ReadAll(path);
    CHECK(text.size() >= big.size() && text.compare(0, big.size(), big) == 0);
    CHECK(g_debugText.size() >= big.size());
    DeleteFileA(path.c_str());
}

// ---- a real crash, in a child ----
#if !LS3D_POSIX
#ifdef _MSC_VER
__declspec(noinline)
#else
__attribute__((noinline))
#endif
int FaultingFunction(volatile int *address)
{
    return *address = 7;
}

int ChildCrash()
{
    SetErrorMode(SEM_FAILCRITICALERRORS | SEM_NOGPFAULTERRORBOX);
    g_fatalErrorHandler = OnFatalError;
    g_gameRole = 7;
    return FaultingFunction(reinterpret_cast<volatile int *>(0x10));
}
int ChildNoHandler()
{
    SetErrorMode(SEM_FAILCRITICALERRORS | SEM_NOGPFAULTERRORBOX);
    g_fatalErrorHandler = nullptr;
    return FaultingFunction(reinterpret_cast<volatile int *>(0x10));
}
LONG WINAPI PreviousFilter(EXCEPTION_POINTERS *) { ExitProcess(0x5150); }

DWORD RunChild(const char *argument)
{
    char path[MAX_PATH];
    GetModuleFileNameA(nullptr, path, sizeof(path));
    char command[MAX_PATH + 32];
    std::sprintf(command, "\"%s\" %s", path, argument);
    STARTUPINFOA startup = {};
    startup.cb = sizeof(startup);
    PROCESS_INFORMATION process = {};
    if (!CreateProcessA(nullptr, command, nullptr, nullptr, FALSE, 0, nullptr, nullptr, &startup, &process))
        return 0xFFFFFFFF;
    WaitForSingleObject(process.hProcess, 60000);
    DWORD code = 0;
    GetExitCodeProcess(process.hProcess, &code);
    TerminateProcess(process.hProcess, 1);
    CloseHandle(process.hThread);
    CloseHandle(process.hProcess);
    return code;
}

void TestRealCrash()
{
    const std::string path = ReportFile();
    DeleteFileA(path.c_str());
#ifdef HD2_DEDICATED   // (the server's filter ends the process itself: _exit(1), no filter after it)
    constexpr DWORD crashed = 1, noHandler = 1, previous = 1;
#else                  // (the filter passes it on: the process dies of it)
    constexpr DWORD crashed = 0xC0000005, noHandler = 0xC0000005, previous = 0x5150;
#endif
    const DWORD code = RunChild("crash");
    CHECK(code == crashed);
    const std::string text = ReadAll(path);
    CHECK(Has(text, "C_ExceptionHandler::UnhandledExceptionFilter() : exception raised"));
    CHECK(Has(text, "Loading all symbol files..."));
    CHECK(Has(text, "Using ImageHlp API version: "));
#ifdef HD2_DEDICATED   // (the server's build)
    CHECK(Has(text, "LS3DVer: 1234  BuildID: [Aug 18 2004 16:45:07]"));
#else
    CHECK(Has(text, "LS3DVer: 1234  BuildID: [Aug 18 2004 16:38:15]"));
#endif
    CHECK(Has(text, "Exception code: C0000005 ACCESS_VIOLATION"));
    CHECK(Has(text, "Fault address:  ") && Has(text, " 01:") && Has(text, ".exe"));
    CHECK(Has(text, "[EAX=") && Has(text, "[EDI=") && Has(text, "[CS:EIP=") && Has(text, "[SS:ESP=") && Has(text, "[EBP=") && Has(text, "[GS="));
    CHECK(Has(text, "Flags:"));
    CHECK(Has(text, "Call stack:"));
    CHECK(Has(text, "  [0x"));
    CHECK(Has(text, "RELEASE - SINGLEPLAYER"));
    // The frames name their module; the date is today's; the machine is named; three lines of hashes and the blank line before the last.
    char self[MAX_PATH];
    GetModuleFileNameA(nullptr, self, sizeof(self));
    CHECK(Has(text, ("(" + std::string(self) + ")").c_str()) || Has(text, (", " + std::string(self) + ")").c_str()));
    SYSTEMTIME now;
    GetLocalTime(&now);
    char date[32];
    std::sprintf(date, "Date: %2.2d.%2.2d.%4.4d  (", now.wDay, now.wMonth, now.wYear);
    CHECK(Has(text, date));
    char machine[256];
    DWORD machineSize = sizeof(machine);
    GetComputerNameA(machine, &machineSize);
    CHECK(Has(text, ("Machine: \"" + std::string(machine) + "\"").c_str()));
    size_t hashes = 0;
    for (size_t at = text.find("#\r\n"); at != std::string::npos; at = text.find("#\r\n", at + 1))
        ++hashes;
    CHECK(hashes == 3);
    CHECK(text.compare(0, 2, "\r\n") == 0 || text[0] == '\n');
#ifdef _MSC_VER
    // With a .pdb beside the exe (MSVC): the symbols loaded, the fault's own frame with its line and its parameter.
    CHECK(Has(text, ".pdb\n") || Has(text, ".pdb\r\n"));
    CHECK(Has(text, "FaultingFunction()+0x") && Has(text, "[line:"));
    CHECK(Has(text, "crash_test.cpp"));
    CHECK(Has(text, "\t[P,") && Has(text, "address"));
    CHECK(Has(text, "ChildCrash()+0x"));
#endif
    // The fault's own address starts the stack, and the registers are those of the fault.
    const size_t eip = text.find("[CS:EIP=");
    CHECK(eip != std::string::npos);
    if (eip != std::string::npos) {
        const std::string address = text.substr(eip + 13, 8);
        CHECK(Has(text, ("Fault address:  " + address).c_str()));
        CHECK(Has(text, ("  [0x" + address).c_str()));
    }
    // Without a handler nothing is written, and it still dies of it.
    DeleteFileA(path.c_str());
    CHECK(RunChild("nohandler") == noHandler);
    CHECK(ReadAll(path).empty());
    // The filter that stood before is called last, after the report.
    DeleteFileA(path.c_str());
    CHECK(RunChild("previous") == previous);
    CHECK(Has(ReadAll(path), "ACCESS_VIOLATION"));
    DeleteFileA(path.c_str());
}
#elif !defined(_WIN32)
// Off Windows: the crash signals' handler (installed before main, as the filter is), run in children that really fault:
// fork and exec of this executable, as the Windows side's CreateProcess.
__attribute__((noinline)) int FaultingFunction(volatile int *address)
{
    return *address = 7;
}
volatile int g_zero = 0;
// (Read at run time: no copy of FaultingFunction made for a constant address, under another name and address.)
volatile int *volatile g_faultTarget = reinterpret_cast<volatile int *>(0x10);
__attribute__((noinline)) int Divide(int value)
{
    return value / g_zero;
}
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Winfinite-recursion"
__attribute__((noinline)) int Recurse(int depth)
{
    volatile char pad[512];
    pad[0] = static_cast<char>(depth);
    return Recurse(depth + 1) + pad[0];
}
#pragma GCC diagnostic pop
// Run first by the handler: the role it changes shows in the report's ending.
void Restore() { g_gameRole = 3; }

int Child(const char *kind)
{
    g_fatalErrorHandler = OnFatalError;
    g_gameRole = 7;
    if (!std::strcmp(kind, "crash"))
        return FaultingFunction(g_faultTarget);
    if (!std::strcmp(kind, "nohandler")) {
        g_fatalErrorHandler = nullptr;
        return FaultingFunction(g_faultTarget);
    }
    if (!std::strcmp(kind, "restore")) {
        g_crashRestoreHandler = Restore;
        return FaultingFunction(g_faultTarget);
    }
    if (!std::strcmp(kind, "abort"))
        std::abort();
    if (!std::strcmp(kind, "divide"))
        return Divide(5);
    if (!std::strcmp(kind, "overflow"))
        return Recurse(0);
    return 3;
}

std::string ExePath()
{
    char path[MAX_PATH];
    const DWORD length = GetModuleFileNameA(nullptr, path, sizeof(path));
    std::string exe(path, length);
    for (char &c : exe)
        if (c == '\\')
            c = '/';
    return exe;
}

// The child's end: the signal that ended it, or 0x100 + its exit code.
int RunChild(const char *argument)
{
    const std::string exe = ExePath();
    std::fflush(stdout);
    const pid_t pid = fork();
    if (pid == 0) {
        execl(exe.c_str(), exe.c_str(), argument, static_cast<char *>(nullptr));
        _exit(127);
    }
    int status = 0;
    if (pid < 0 || waitpid(pid, &status, 0) != pid)
        return -1;
    return WIFSIGNALED(status) ? WTERMSIG(status) : 0x100 + WEXITSTATUS(status);
}

void TestSignalsInstalled()
{
    for (int signal : {SIGSEGV, SIGBUS, SIGFPE, SIGILL, SIGABRT}) {
        struct sigaction action = {};
        CHECK(sigaction(signal, nullptr, &action) == 0);
        CHECK((action.sa_flags & SA_SIGINFO) && (action.sa_flags & SA_ONSTACK) && (action.sa_flags & SA_RESETHAND));
        CHECK(action.sa_sigaction != nullptr && reinterpret_cast<void *>(action.sa_sigaction) != reinterpret_cast<void *>(SIG_DFL));
    }
    // Its own stack, for an overflow.
    stack_t stack = {};
    CHECK(sigaltstack(nullptr, &stack) == 0 && !(stack.ss_flags & SS_DISABLE) && stack.ss_size >= 0x10000);
}

void TestRealCrash()
{
    const std::string path = ReportFile();
    DeleteFileA(path.c_str());
#ifdef HD2_DEDICATED   // (the server's handler ends the process itself: _exit(1))
    const int segv = 0x101, abrt = 0x101, fpe = 0x101;
#else                  // (the handler raises it again: the process dies of it)
    const int segv = SIGSEGV, abrt = SIGABRT, fpe = SIGFPE;
#endif
    const int code = RunChild("crash");
    CHECK(code == segv);
    const std::string text = ReadAll(path);
    CHECK(Has(text, "C_ExceptionHandler::UnhandledExceptionFilter() : exception raised"));
#ifdef HD2_DEDICATED
    CHECK(Has(text, "LS3DVer: 1234  BuildID: [Aug 18 2004 16:45:07]"));
#else
    CHECK(Has(text, "LS3DVer: 1234  BuildID: [Aug 18 2004 16:38:15]"));
#endif
    CHECK(Has(text, "Exception code: C0000005 ACCESS_VIOLATION"));
    CHECK(Has(text, ("Signal: " + std::to_string(SIGSEGV) + " (").c_str()));
    CHECK(Has(text, "address 0x10"));
    // The fault's address in its module (section 00: the module's start), this executable.
    const std::string exe = ExePath();
    CHECK(Has(text, "Fault address:  ") && Has(text, (" 00:")) && Has(text, (" " + exe + "\n").c_str()));
    CHECK(Has(text, "[PC=") && Has(text, "[SP=") && Has(text, "[FP=") && !Has(text, "[PC=0000000000000000]"));
    CHECK(Has(text, "\nCall stack:\n  [0x"));
    CHECK(Has(text, ("(" + exe + "+0x").c_str()));
    CHECK(Has(text, "RELEASE - SINGLEPLAYER"));
    // The date is today's; the machine is named; three lines of hashes and the blank line before the first.
    const std::time_t now = std::time(nullptr);
    std::tm local = {};
    localtime_r(&now, &local);
    char date[64];
    std::snprintf(date, sizeof(date), "Date: %2.2d.%2.2d.%4.4d  (", local.tm_mday, local.tm_mon + 1, local.tm_year + 1900);
    CHECK(Has(text, date));
    char machine[256];
    DWORD machineSize = sizeof(machine);
    CHECK(GetComputerNameA(machine, &machineSize));
    CHECK(Has(text, ("Machine: \"" + std::string(machine) + "\"").c_str()));
    size_t hashes = 0;
    for (size_t at = text.find("#\n"); at != std::string::npos; at = text.find("#\n", at + 1))
        ++hashes;
    CHECK(hashes == 3);
    CHECK(!text.empty() && text[0] == '\n');
    // The fault's own address starts the stack, and the registers are those of the fault.
    const size_t pc = text.find("[PC=");
    CHECK(pc != std::string::npos);
    if (pc != std::string::npos) {
        const std::string address = text.substr(pc + 4, 16);
        CHECK(Has(text, ("Fault address:  " + address).c_str()));
        CHECK(Has(text, ("Call stack:\n  [0x" + address).c_str()));
    }
    // In FaultingFunction: the fault's offset in the module is within the function's first bytes (offsets: the
    // child's executable is loaded at another address).
    const size_t at = text.find("Fault address:  ");
    Dl_info info = {};
    CHECK(at != std::string::npos && dladdr(reinterpret_cast<void *>(&FaultingFunction), &info) && info.dli_fbase);
    if (at != std::string::npos && info.dli_fbase) {
        const unsigned long long offset = std::strtoull(text.c_str() + at + 16 + 16 + 4, nullptr, 16);
        const unsigned long long start = reinterpret_cast<uintptr_t>(&FaultingFunction) - reinterpret_cast<uintptr_t>(info.dli_fbase);
        CHECK(text.compare(at + 16 + 16, 4, " 00:") == 0);
        CHECK(offset >= start && offset < start + 64);
    }
    // Without a handler nothing is written, and it still dies of it.
    DeleteFileA(path.c_str());
    CHECK(RunChild("nohandler") == segv);
    CHECK(ReadAll(path).empty());
    // What the process changed is put back first, before the report (the role it sets is the report's).
    DeleteFileA(path.c_str());
    CHECK(RunChild("restore") == segv);
    CHECK(Has(ReadAll(path), "RELEASE - MULTIPLAYER"));
    // abort(): Windows' FATAL_APP_EXIT.
    DeleteFileA(path.c_str());
    CHECK(RunChild("abort") == abrt);
    CHECK(Has(ReadAll(path), "Exception code: 40000015 FATAL_APP_EXIT"));
    // An integer divided by zero (x86's #DE; other processors do not fault on it).
#if defined(__x86_64__) || defined(__i386__)
    DeleteFileA(path.c_str());
    CHECK(RunChild("divide") == fpe);
    CHECK(Has(ReadAll(path), "Exception code: C0000094 INT_DIVIDE_BY_ZERO"));
#else
    (void)fpe;
#endif
    // A stack overflow: reported from the handler's own stack.
    DeleteFileA(path.c_str());
    CHECK(RunChild("overflow") == segv);
    {
        const std::string overflow = ReadAll(path);
        CHECK(Has(overflow, "Exception code: C0000005 ACCESS_VIOLATION") && Has(overflow, "\nCall stack:\n  [0x"));
        CHECK(Has(overflow, "RELEASE - SINGLEPLAYER"));
    }
    DeleteFileA(path.c_str());
}
#endif
}  // namespace

#if !LS3D_POSIX
LPTOP_LEVEL_EXCEPTION_FILTER CrashPreviousFilterForTest(LPTOP_LEVEL_EXCEPTION_FILTER filter);
#endif

int main(int argc, char **argv)
{
    std::setvbuf(stdout, nullptr, _IONBF, 0);
#if LS3D_POSIX
#if !defined(_WIN32)
    if (argc > 1)
        return Child(argv[1]);
    TestSignalsInstalled();
#else
    (void)argc, (void)argv;
    std::printf("crash: a LS3D_FORCE_POSIX check build has no signal handler: the real crashes are skipped\n");
#endif
    TestReportLimit();
    TestFatalErrorFile();
#if !defined(_WIN32)
    TestRealCrash();
#endif
    std::printf("crash: %d checks, %d failures\n", checks, failures);
    return failures != 0;
#else
    if (argc > 1 && !std::strcmp(argv[1], "crash"))
        return ChildCrash();
    if (argc > 1 && !std::strcmp(argv[1], "nohandler"))
        return ChildNoHandler();
    if (argc > 1 && !std::strcmp(argv[1], "previous")) {
        // (Stands in for the filter found when installing: the handler's own is replaced, and calls this after reporting.)
        SetErrorMode(SEM_FAILCRITICALERRORS | SEM_NOGPFAULTERRORBOX);
        g_fatalErrorHandler = OnFatalError;
        CrashPreviousFilterForTest(PreviousFilter);
        return FaultingFunction(reinterpret_cast<volatile int *>(0x10));
    }
    // Installed before main, as the original's.
    LPTOP_LEVEL_EXCEPTION_FILTER installed = SetUnhandledExceptionFilter(nullptr);
    CHECK(installed == ReportUnhandledException);
    SetUnhandledExceptionFilter(installed);

    TestNames();
    TestReportLimit();
    TestLogicalAddress();
    TestFatalErrorFile();
    TestRealCrash();
    std::printf("crash: %d checks, %d failures\n", checks, failures);
    return failures != 0;
#endif
}
