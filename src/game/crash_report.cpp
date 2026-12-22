// See crash_report.h. All of it runs after the process has faulted, so it asks little of it: fixed buffers, no game state but the role.
#include "game/crash_report.h"

#include "common/win_shim.h"
#if !LS3D_POSIX
#include <dbghelp.h>
#include <tlhelp32.h>
#elif !defined(_WIN32)   // (a LS3D_FORCE_POSIX check build on Windows: no signal handler)
#include <csignal>
#include <ctime>
#include <cxxabi.h>
#include <dlfcn.h>
#include <unistd.h>
#include <unwind.h>
#if !defined(__APPLE__)
#include <sys/ucontext.h>
#endif
#endif

#include <cstdarg>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>

#include "game/game_texts.h"
#include "game/pending.h"
#include "ls3d/igraph.h"

void (*g_fatalErrorHandler)(const char *report);

namespace {

const size_t REPORT_SIZE = 0x10000;
char s_report[REPORT_SIZE];                             // 0x008af0c0
#if !LS3D_POSIX
char s_exceptionText[0x200];                            // 0x008bf128
LPTOP_LEVEL_EXCEPTION_FILTER s_previousFilter;          // 0x008bf0c0
#endif

const char *const LINE_OF_HASHES =
    "##################################################################################################################################\n";
const char *const UNKNOWN_NAME = "-Unknown-";

#if !LS3D_POSIX
// dbghelp's addresses and the names of its address functions: the original's 32-bit ones, and in a 64-bit
// build their ...64 forms (dbghelp.h renames the types and these members to them there).
#if defined(_M_IX86)
using DbgAddress = DWORD;
#define DBGHELP_NAME(name) #name
#else
using DbgAddress = DWORD64;
#define DBGHELP_NAME(name) #name "64"
#endif

// dbghelp's functions: the dll is only looked for on a crash (0x008bf0e8...).
struct S_DbgHelp {
    HMODULE module;
    LPAPI_VERSION(WINAPI *ImagehlpApiVersion)();
    BOOL(WINAPI *SymCleanup)(HANDLE);
    PVOID(WINAPI *SymFunctionTableAccess)(HANDLE, DbgAddress);
    BOOL(WINAPI *SymGetLineFromAddr)(HANDLE, DbgAddress, PDWORD, PIMAGEHLP_LINE);
    DbgAddress(WINAPI *SymGetModuleBase)(HANDLE, DbgAddress);
    FARPROC SymGetModuleInfo;                           // (only looked for)
    FARPROC SymGetOptions;                              // (only looked for)
    BOOL(WINAPI *SymGetSymFromAddr)(HANDLE, DbgAddress, DbgAddress *, PIMAGEHLP_SYMBOL);
    BOOL(WINAPI *SymInitialize)(HANDLE, PCSTR, BOOL);
    DWORD(WINAPI *SymSetOptions)(DWORD);
    BOOL(WINAPI *StackWalk)(DWORD, HANDLE, HANDLE, LPSTACKFRAME, PVOID, PREAD_PROCESS_MEMORY_ROUTINE, PFUNCTION_TABLE_ACCESS_ROUTINE,
                            PGET_MODULE_BASE_ROUTINE, PTRANSLATE_ADDRESS_ROUTINE);
    FARPROC UnDecorateSymbolName;                       // (only looked for)
    DbgAddress(WINAPI *SymLoadModule)(HANDLE, HANDLE, PCSTR, PCSTR, DbgAddress, DWORD);
    BOOL(WINAPI *SymSetContext)(HANDLE, PIMAGEHLP_STACK_FRAME, PIMAGEHLP_CONTEXT);
    BOOL(WINAPI *SymEnumSymbols)(HANDLE, ULONG64, PCSTR, PSYM_ENUMERATESYMBOLS_CALLBACK, PVOID);
};
S_DbgHelp s_dbgHelp;

template <class T>
bool Find(T &function, const char *name)
{
    function = reinterpret_cast<T>(reinterpret_cast<void *>(GetProcAddress(s_dbgHelp.module, name)));
    return function != nullptr;
}

bool FindDbgHelpFunctions()
{
    // (All are looked for before any is tested, and the original tests all but SymGetLineFromAddr. Fix: that one too, it is called.)
    bool all = Find(s_dbgHelp.ImagehlpApiVersion, "ImagehlpApiVersion");
    all &= Find(s_dbgHelp.SymCleanup, "SymCleanup");
    all &= Find(s_dbgHelp.SymFunctionTableAccess, DBGHELP_NAME(SymFunctionTableAccess));
    all &= Find(s_dbgHelp.SymGetLineFromAddr, DBGHELP_NAME(SymGetLineFromAddr));
    all &= Find(s_dbgHelp.SymGetModuleBase, DBGHELP_NAME(SymGetModuleBase));
    all &= Find(s_dbgHelp.SymGetModuleInfo, DBGHELP_NAME(SymGetModuleInfo));
    all &= Find(s_dbgHelp.SymGetOptions, "SymGetOptions");
    all &= Find(s_dbgHelp.SymGetSymFromAddr, DBGHELP_NAME(SymGetSymFromAddr));
    all &= Find(s_dbgHelp.SymInitialize, "SymInitialize");
    all &= Find(s_dbgHelp.SymSetOptions, "SymSetOptions");
    all &= Find(s_dbgHelp.StackWalk, DBGHELP_NAME(StackWalk));
    all &= Find(s_dbgHelp.UnDecorateSymbolName, "UnDecorateSymbolName");
    all &= Find(s_dbgHelp.SymLoadModule, DBGHELP_NAME(SymLoadModule));
    all &= Find(s_dbgHelp.SymSetContext, "SymSetContext");
    all &= Find(s_dbgHelp.SymEnumSymbols, "SymEnumSymbols");
    return all;
}

// Each module's symbols: its .pdb, else the module itself (0x006e31b0; its list of modules, 0x006e2e80, is walked directly here).
void LoadSymbolFiles(HANDLE process, DWORD processId)
{
    ReportLine("Loading all symbol files...\n");
    HANDLE snapshot = CreateToolhelp32Snapshot(TH32CS_SNAPMODULE, processId);
    if (snapshot == INVALID_HANDLE_VALUE)
        return;
    MODULEENTRY32 entry = {};
    entry.dwSize = sizeof(entry);
    for (BOOL more = Module32First(snapshot, &entry); more; more = Module32Next(snapshot, &entry)) {
        char pdb[MAX_PATH + 1];
        std::strcpy(pdb, entry.szExePath);
        const size_t length = std::strlen(pdb);
        if (length >= 3)
            std::memcpy(pdb + length - 3, "pdb", 3);
        const DbgAddress base = static_cast<DbgAddress>(reinterpret_cast<DWORD_PTR>(entry.modBaseAddr));
        if (s_dbgHelp.SymLoadModule(process, nullptr, pdb, entry.szModule, base, entry.modBaseSize))
            ReportLine("\t%s\n", pdb);
        else
            s_dbgHelp.SymLoadModule(process, nullptr, entry.szExePath, entry.szModule, base, entry.modBaseSize);
    }
    CloseHandle(snapshot);
}

#if defined(_M_IX86)
// A frame's local variable. The context is the fault's ESP.
BOOL CALLBACK ReportLocalVariable(PSYMBOL_INFO symbol, ULONG, PVOID context)   // 0x006e3cf0 (DS 0x0072e3a0)
{
    const DWORD address = static_cast<DWORD>(reinterpret_cast<DWORD_PTR>(context)) + static_cast<DWORD>(symbol->Address) - 8;
    // Fix: the original reads it directly, and a bad address faults inside the filter.
    DWORD value = 0;
    SIZE_T got = 0;
    ReadProcessMemory(GetCurrentProcess(), reinterpret_cast<const void *>(address), &value, sizeof(value), &got);
    ReportLine("\t[%c,%08x] %-20s = %08x\n", (symbol->Flags & SYMFLAG_PARAMETER) ? 'P' : ' ', address, symbol->Name, value);
    return TRUE;
}

// (0x006e3bc0)
bool GetModuleOfAddress(const void *address, char *module, DWORD size)
{
    MEMORY_BASIC_INFORMATION info;
    if (!VirtualQuery(address, &info, sizeof(info)))
        return false;
    return GetModuleFileNameA(static_cast<HMODULE>(info.AllocationBase), module, size) != 0;
}

// (0x006e3d30)
void ReportCallStack(CONTEXT *context)
{
    STACKFRAME frame = {};
    frame.AddrPC.Offset = context->Eip;
    frame.AddrPC.Mode = AddrModeFlat;
    frame.AddrStack.Offset = context->Esp;
    frame.AddrStack.Mode = AddrModeFlat;
    frame.AddrFrame.Offset = context->Ebp;
    frame.AddrFrame.Mode = AddrModeFlat;
    ReportLine("\nCall stack:\n");

    while (s_dbgHelp.StackWalk(IMAGE_FILE_MACHINE_I386, GetCurrentProcess(), GetCurrentThread(), &frame, context, nullptr,
                               s_dbgHelp.SymFunctionTableAccess, s_dbgHelp.SymGetModuleBase, nullptr)
           && frame.AddrFrame.Offset != 0) {
        char module[0x1000];
        std::strcpy(module, UNKNOWN_NAME);
        GetModuleOfAddress(reinterpret_cast<const void *>(frame.AddrPC.Offset), module, sizeof(module) - 1);

        DWORD displacement = 0;
        IMAGEHLP_LINE line = {};
        line.SizeOfStruct = sizeof(line);
        const BOOL hasLine = s_dbgHelp.SymGetLineFromAddr(GetCurrentProcess(), frame.AddrPC.Offset, &displacement, &line);

        union {
            IMAGEHLP_SYMBOL symbol;
            char bytes[0x218];
        } block = {};
        block.symbol.SizeOfStruct = sizeof(block);
        block.symbol.MaxNameLength = 0x200;
        if (!s_dbgHelp.SymGetSymFromAddr(GetCurrentProcess(), frame.AddrPC.Offset, &displacement, &block.symbol)) {
            ReportLine("  [0x%08X] (%s)\n", frame.AddrPC.Offset, module);
            continue;
        }
        if (!hasLine) {
            ReportLine("  [0x%08X] %s()+0x%X[line:???]  (%s)\n", frame.AddrPC.Offset, block.symbol.Name, displacement, module);
            continue;
        }
        ReportLine("  [0x%08X] %s()+0x%X[line:%i]  (%s, %s)\n", frame.AddrPC.Offset, block.symbol.Name, displacement, line.LineNumber,
                   line.FileName, module);

        IMAGEHLP_STACK_FRAME locals = {};
        locals.InstructionOffset = frame.AddrPC.Offset;
        locals.ReturnOffset = frame.AddrReturn.Offset;
        locals.FrameOffset = frame.AddrFrame.Offset;
        locals.StackOffset = frame.AddrStack.Offset;
        locals.BackingStoreOffset = frame.AddrBStore.Offset;
        locals.FuncTableEntry = static_cast<LONG>(reinterpret_cast<DWORD_PTR>(frame.FuncTableEntry));
        for (int i = 0; i < 4; ++i)
            locals.Params[i] = frame.Params[i];
        locals.Virtual = frame.Virtual;
        if (s_dbgHelp.SymSetContext(GetCurrentProcess(), &locals, nullptr))
            s_dbgHelp.SymEnumSymbols(GetCurrentProcess(), 0, "[a-zA-Z0-9_]*", ReportLocalVariable, reinterpret_cast<PVOID>(static_cast<DWORD_PTR>(context->Esp)));
    }
}
#else
// The 64-bit build's: the same report from dbghelp's 64-bit functions and x64's (or ARM64's) registers.
#if defined(_M_X64)
#define CONTEXT_PC Rip
#define CONTEXT_SP Rsp
#define CONTEXT_FP Rbp
const DWORD kMachine = IMAGE_FILE_MACHINE_AMD64;
#else
#define CONTEXT_PC Pc
#define CONTEXT_SP Sp
#define CONTEXT_FP Fp
const DWORD kMachine = IMAGE_FILE_MACHINE_ARM64;
#endif

// A frame's local variable. The context is the fault's stack pointer.
BOOL CALLBACK ReportLocalVariable(PSYMBOL_INFO symbol, ULONG, PVOID context)
{
    const uintptr_t address = reinterpret_cast<uintptr_t>(context) + static_cast<uintptr_t>(symbol->Address) - 8;
    uintptr_t value = 0;
    SIZE_T got = 0;
    ReadProcessMemory(GetCurrentProcess(), reinterpret_cast<const void *>(address), &value, sizeof(value), &got);
    ReportLine("\t[%c,%016llx] %-20s = %016llx\n", (symbol->Flags & SYMFLAG_PARAMETER) ? 'P' : ' ',
               static_cast<unsigned long long>(address), symbol->Name, static_cast<unsigned long long>(value));
    return TRUE;
}

bool GetModuleOfAddress(const void *address, char *module, DWORD size)
{
    MEMORY_BASIC_INFORMATION info;
    if (!VirtualQuery(address, &info, sizeof(info)))
        return false;
    return GetModuleFileNameA(static_cast<HMODULE>(info.AllocationBase), module, size) != 0;
}

void ReportCallStack(CONTEXT *context)
{
    STACKFRAME64 frame = {};
    frame.AddrPC.Offset = context->CONTEXT_PC;
    frame.AddrPC.Mode = AddrModeFlat;
    frame.AddrStack.Offset = context->CONTEXT_SP;
    frame.AddrStack.Mode = AddrModeFlat;
    frame.AddrFrame.Offset = context->CONTEXT_FP;
    frame.AddrFrame.Mode = AddrModeFlat;
    ReportLine("\nCall stack:\n");

    while (s_dbgHelp.StackWalk(kMachine, GetCurrentProcess(), GetCurrentThread(), &frame, context, nullptr,
                               s_dbgHelp.SymFunctionTableAccess, s_dbgHelp.SymGetModuleBase, nullptr)
           && frame.AddrFrame.Offset != 0) {
        const unsigned long long pc = frame.AddrPC.Offset;
        char module[0x1000];
        std::strcpy(module, UNKNOWN_NAME);
        GetModuleOfAddress(reinterpret_cast<const void *>(static_cast<uintptr_t>(pc)), module, sizeof(module) - 1);

        DWORD lineDisplacement = 0;
        IMAGEHLP_LINE64 line = {};
        line.SizeOfStruct = sizeof(line);
        const BOOL hasLine = s_dbgHelp.SymGetLineFromAddr(GetCurrentProcess(), pc, &lineDisplacement, &line);

        union {
            IMAGEHLP_SYMBOL64 symbol;
            char bytes[0x228];
        } block = {};
        block.symbol.SizeOfStruct = sizeof(block.symbol);
        block.symbol.MaxNameLength = 0x200;
        DbgAddress displacement = 0;
        if (!s_dbgHelp.SymGetSymFromAddr(GetCurrentProcess(), pc, &displacement, &block.symbol)) {
            ReportLine("  [0x%016llX] (%s)\n", pc, module);
            continue;
        }
        if (!hasLine) {
            ReportLine("  [0x%016llX] %s()+0x%llX[line:???]  (%s)\n", pc, block.symbol.Name,
                       static_cast<unsigned long long>(displacement), module);
            continue;
        }
        ReportLine("  [0x%016llX] %s()+0x%llX[line:%i]  (%s, %s)\n", pc, block.symbol.Name,
                   static_cast<unsigned long long>(displacement), static_cast<int>(line.LineNumber), line.FileName, module);

        IMAGEHLP_STACK_FRAME locals = {};
        locals.InstructionOffset = frame.AddrPC.Offset;
        locals.ReturnOffset = frame.AddrReturn.Offset;
        locals.FrameOffset = frame.AddrFrame.Offset;
        locals.StackOffset = frame.AddrStack.Offset;
        locals.BackingStoreOffset = frame.AddrBStore.Offset;
        locals.FuncTableEntry = reinterpret_cast<ULONG64>(frame.FuncTableEntry);
        for (int i = 0; i < 4; ++i)
            locals.Params[i] = frame.Params[i];
        locals.Virtual = frame.Virtual;
        if (s_dbgHelp.SymSetContext(GetCurrentProcess(), &locals, nullptr))
            s_dbgHelp.SymEnumSymbols(GetCurrentProcess(), 0, "[a-zA-Z0-9_]*", ReportLocalVariable,
                                     reinterpret_cast<PVOID>(static_cast<uintptr_t>(context->CONTEXT_SP)));
    }
}
#endif

// The exception, the registers and the call stack (0x006e3700).
void ReportException(EXCEPTION_POINTERS *exception)
{
    const EXCEPTION_RECORD *record = exception->ExceptionRecord;
    char machine[0x1000];
    std::strcpy(machine, UNKNOWN_NAME);
    DWORD machineSize = sizeof(machine);
    GetComputerNameA(machine, &machineSize);

    SYSTEMTIME time;
    GetLocalTime(&time);
    char date[0x40];
    std::sprintf(date, "%2.2d.%2.2d.%4.4d  (%2.2d:%2.2d:%2.2d)", time.wDay, time.wMonth, time.wYear, time.wHour, time.wMinute, time.wSecond);
    // (The build's date and time as they stand in the original; the server was built seven minutes later.)
#ifdef HD2_DEDICATED
    const char *const buildTime = "16:45:07";
#else
    const char *const buildTime = "16:38:15";
#endif
    ReportLine("Machine: \"%s\"  LS3DVer: %d  BuildID: [%s %s]  Date: %s \nException code: %08X %s\n", machine, GetEngineVersion(), "Aug 18 2004",
               buildTime, date, record->ExceptionCode, ExceptionName(record->ExceptionCode));

    char module[0x1000];
    std::strcpy(module, UNKNOWN_NAME);
    int section = 0, offset = 0;
    if (GetLogicalAddress(record->ExceptionAddress, module, sizeof(module), &section, &offset))
        ReportLine("Fault address:  %08X %02X:%08X %s\n", record->ExceptionAddress, section, offset, module);
    else
        ReportLine("Fault address:  %08X ??:???????? %s\n", record->ExceptionAddress, module);

    CONTEXT *context = exception->ContextRecord;
#if defined(_M_IX86)
    ReportLine("\n[EAX=%08X] [EBX=%08X] [ECX=%08X] [EDX=%08X] [ESI=%08X] [EDI=%08X]\n", context->Eax, context->Ebx, context->Ecx, context->Edx,
               context->Esi, context->Edi);
    ReportLine("[CS:EIP=%04X:%08X] [SS:ESP=%04X:%08X] [EBP=%08X]\n[DS=%04X] [ES=%04X] [FS=%04X] [GS=%04X]\n", context->SegCs, context->Eip,
               context->SegSs, context->Esp, context->Ebp, context->SegDs, context->SegEs, context->SegFs, context->SegGs);
    ReportLine("Flags:%08X\n", context->EFlags);
#else
    ReportLine("\n[PC=%016llX] [SP=%016llX] [FP=%016llX]\n", static_cast<unsigned long long>(context->CONTEXT_PC),
               static_cast<unsigned long long>(context->CONTEXT_SP), static_cast<unsigned long long>(context->CONTEXT_FP));
#endif
    ReportCallStack(context);
    ReportLine("\n");
}

void ReportWithDbgHelp(EXCEPTION_POINTERS *exception)
{
    s_dbgHelp.module = LoadLibraryA("dbghelp.dll");
    if (!s_dbgHelp.module) {
        ReportLine("C_ExceptionHandler::C_ExceptionHandler() - Error LoadLibrary( \"owndbghelp.dll\" ): GetLastError() = %lu\n", GetLastError());
        return;
    }
    if (!FindDbgHelpFunctions()) {
        ReportLine("C_ExceptionHandler::C_ExceptionHandler() - GetProcAddress(): some required function not found.");
        FreeLibrary(s_dbgHelp.module);
        return;
    }
    s_dbgHelp.SymSetOptions(0x112);                     // SYMOPT_UNDNAME, SYMOPT_LOAD_LINES, SYMOPT_NO_UNQUALIFIED_LOADS
    s_dbgHelp.SymInitialize(GetCurrentProcess(), nullptr, FALSE);
    LoadSymbolFiles(GetCurrentProcess(), GetCurrentProcessId());
    const LPAPI_VERSION version = s_dbgHelp.ImagehlpApiVersion();
    ReportLine("Using ImageHlp API version: %i.%i.%i\n", version->MajorVersion, version->MinorVersion, version->Revision);
    ReportException(exception);
    s_dbgHelp.SymCleanup(GetCurrentProcess());
    FreeLibrary(s_dbgHelp.module);
}

// Installed before WinMain, removed after it (0x006e33d0, 0x006e33f0).
struct S_FilterInstaller {
    S_FilterInstaller() { s_previousFilter = SetUnhandledExceptionFilter(ReportUnhandledException); }
    ~S_FilterInstaller() { SetUnhandledExceptionFilter(s_previousFilter); }   // 0x006e33f0 (DS 0x0072d860)
};
S_FilterInstaller s_filterInstaller;                    // 0x008bf0e0
#elif !defined(_WIN32)
void ReportSignal(int signal, siginfo_t *info, void *context);

// The stack the handler runs on: the main thread's own may be what overflowed.
alignas(16) char s_signalStack[0x20000];

// The crash signals' handler, installed before main as the filter is; the signal's default action is
// put back first, so that raising it again ends the process.
struct S_SignalInstaller {
    S_SignalInstaller()
    {
        stack_t stack = {};
        stack.ss_sp = s_signalStack;
        stack.ss_size = sizeof(s_signalStack);
        sigaltstack(&stack, nullptr);
        struct sigaction action = {};
        action.sa_sigaction = ReportSignal;
        action.sa_flags = SA_SIGINFO | SA_RESETHAND | SA_ONSTACK;
        sigemptyset(&action.sa_mask);
        for (int signal : {SIGSEGV, SIGBUS, SIGFPE, SIGILL, SIGABRT})
            sigaction(signal, &action, nullptr);
    }
};
S_SignalInstaller s_signalInstaller;

// The faulting thread's registers: the instruction, the stack and the frame pointer (0 where unknown).
struct S_Registers {
    unsigned long long pc = 0, sp = 0, fp = 0;
};
S_Registers RegistersOf(void *context)
{
    S_Registers r;
    const auto *uc = static_cast<const ucontext_t *>(context);
    if (!uc)
        return r;
#if defined(__linux__) && defined(__x86_64__)
    r.pc = uc->uc_mcontext.gregs[REG_RIP];
    r.sp = uc->uc_mcontext.gregs[REG_RSP];
    r.fp = uc->uc_mcontext.gregs[REG_RBP];
#elif defined(__linux__) && defined(__i386__)
    r.pc = uc->uc_mcontext.gregs[REG_EIP];
    r.sp = uc->uc_mcontext.gregs[REG_ESP];
    r.fp = uc->uc_mcontext.gregs[REG_EBP];
#elif defined(__linux__) && defined(__aarch64__)
    r.pc = uc->uc_mcontext.pc;
    r.sp = uc->uc_mcontext.sp;
    r.fp = uc->uc_mcontext.regs[29];
#elif defined(__FreeBSD__) && defined(__x86_64__)
    r.pc = uc->uc_mcontext.mc_rip;
    r.sp = uc->uc_mcontext.mc_rsp;
    r.fp = uc->uc_mcontext.mc_rbp;
#elif defined(__FreeBSD__) && defined(__aarch64__)
    r.pc = uc->uc_mcontext.mc_gpregs.gp_elr;
    r.sp = uc->uc_mcontext.mc_gpregs.gp_sp;
    r.fp = uc->uc_mcontext.mc_gpregs.gp_x[29];
#elif defined(__APPLE__) && defined(__x86_64__)
    r.pc = uc->uc_mcontext->__ss.__rip;
    r.sp = uc->uc_mcontext->__ss.__rsp;
    r.fp = uc->uc_mcontext->__ss.__rbp;
#elif defined(__APPLE__) && defined(__aarch64__)
    r.pc = __darwin_arm_thread_state64_get_pc(uc->uc_mcontext->__ss);
    r.sp = __darwin_arm_thread_state64_get_sp(uc->uc_mcontext->__ss);
    r.fp = __darwin_arm_thread_state64_get_fp(uc->uc_mcontext->__ss);
#endif
    return r;
}

// The Windows exception a signal stands for, as its code and name in the report's "Exception code" line.
void ExceptionOfSignal(int signal, int code, unsigned *exception, const char **name)
{
    *exception = 0;
    *name = "";
    switch (signal) {
    case SIGSEGV:
    case SIGBUS:
        *exception = 0xC0000005;
        *name = "ACCESS_VIOLATION";
        break;
    case SIGILL:
        *exception = 0xC000001D;
        *name = "ILLEGAL_INSTRUCTION";
        break;
    case SIGFPE:
        if (code == FPE_INTDIV) {
            *exception = 0xC0000094;
            *name = "INT_DIVIDE_BY_ZERO";
        } else if (code == FPE_INTOVF) {
            *exception = 0xC0000095;
            *name = "INT_OVERFLOW";
        } else if (code == FPE_FLTDIV) {
            *exception = 0xC000008E;
            *name = "FLT_DIVIDE_BY_ZERO";
        } else if (code == FPE_FLTOVF) {
            *exception = 0xC0000091;
            *name = "FLT_OVERFLOW";
        } else if (code == FPE_FLTUND) {
            *exception = 0xC0000093;
            *name = "FLT_UNDERFLOW";
        } else if (code == FPE_FLTRES) {
            *exception = 0xC000008F;
            *name = "FLT_INEXACT_RESULT";
        } else {
            *exception = 0xC0000090;
            *name = "FLT_INVALID_OPERATION";
        }
        break;
    case SIGABRT:
        *exception = 0x40000015;   // STATUS_FATAL_APP_EXIT: what abort() raises on Windows
        *name = "FATAL_APP_EXIT";
        break;
    default:
        break;
    }
}

// An address's module and its offset in it (dladdr: the module's start, not a section); its symbol when the module
// exports one, demangled into `symbol`, with the displacement.
bool DescribeAddress(unsigned long long address, char *module, size_t moduleSize, unsigned long long *offset,
                     char *symbol, size_t symbolSize, unsigned long long *displacement)
{
    std::strcpy(module, UNKNOWN_NAME);
    symbol[0] = 0;
    Dl_info info = {};
    if (!dladdr(reinterpret_cast<void *>(static_cast<uintptr_t>(address)), &info) || !info.dli_fbase)
        return false;
    if (info.dli_fname)
        std::snprintf(module, moduleSize, "%s", info.dli_fname);
    *offset = address - reinterpret_cast<uintptr_t>(info.dli_fbase);
    if (info.dli_sname && info.dli_saddr) {
        int status = -1;
        char *demangled = abi::__cxa_demangle(info.dli_sname, nullptr, nullptr, &status);
        std::snprintf(symbol, symbolSize, "%s", status == 0 && demangled ? demangled : info.dli_sname);
        std::free(demangled);
        *displacement = address - reinterpret_cast<uintptr_t>(info.dli_saddr);
    }
    return true;
}

// The return addresses of the handler's stack, up to `max` (the unwinder crosses the signal's frame into the
// faulting code).
struct S_Frames {
    unsigned long long pc[64];
    int count = 0;
};
_Unwind_Reason_Code CollectFrame(_Unwind_Context *context, void *argument)
{
    auto *frames = static_cast<S_Frames *>(argument);
    if (frames->count >= 64)
        return _URC_END_OF_STACK;
    int beforeInstruction = 0;
    const uintptr_t pc = _Unwind_GetIPInfo(context, &beforeInstruction);
    if (!pc)
        return _URC_END_OF_STACK;
    frames->pc[frames->count++] = pc;
    return _URC_NO_REASON;
}

// The call stack, from the faulting instruction outwards: each frame's address, its symbol when known (only
// exported ones are: the line is "???", as without a .pdb on Windows), and its module with the offset there
// (addr2line -e <module> <offset> finds the line).
void ReportCallStack(unsigned long long faultPc)
{
    static S_Frames frames;
    frames.count = 0;
    _Unwind_Backtrace(CollectFrame, &frames);
    // The handler's own frames come first: start at the faulting instruction (a return address is past its call,
    // the fault's is exact).
    int first = 0;
    for (int i = 0; i < frames.count; ++i)
        if (frames.pc[i] == faultPc) {
            first = i;
            break;
        }
    ReportLine("\nCall stack:\n");
    if (faultPc && (frames.count == 0 || frames.pc[first] != faultPc)) {
        // (The unwinder did not reach it: the fault's own frame alone, then what it did find.)
        frames.pc[0] = faultPc;
        frames.count = frames.count ? frames.count : 1;
        first = 0;
    }
    static char module[0x1000];
    static char symbol[0x200];
    for (int i = first; i < frames.count; ++i) {
        const unsigned long long pc = frames.pc[i];
        unsigned long long offset = 0, displacement = 0;
        if (!DescribeAddress(pc, module, sizeof(module), &offset, symbol, sizeof(symbol), &displacement)) {
            ReportLine("  [0x%016llX] (%s)\n", pc, module);
            continue;
        }
        if (symbol[0])
            ReportLine("  [0x%016llX] %s()+0x%llX[line:???]  (%s+0x%llX)\n", pc, symbol, displacement, module, offset);
        else
            ReportLine("  [0x%016llX] (%s+0x%llX)\n", pc, module, offset);
    }
}

// The report's first part, as ReportException writes it on Windows: the machine, the build, the time, the exception
// (the signal's Windows code and name, then the signal itself), the faulting address and the registers.
void ReportSignalException(int signal, siginfo_t *info, void *context)
{
    char machine[0x1000];
    std::strcpy(machine, UNKNOWN_NAME);
    DWORD machineSize = sizeof(machine);
    GetComputerNameA(machine, &machineSize);

    const std::time_t now = std::time(nullptr);
    std::tm local = {};
    localtime_r(&now, &local);
    char date[0x40];
    std::snprintf(date, sizeof(date), "%2.2d.%2.2d.%4.4d  (%2.2d:%2.2d:%2.2d)", local.tm_mday, local.tm_mon + 1,
                  local.tm_year + 1900, local.tm_hour, local.tm_min, local.tm_sec);
#ifdef HD2_DEDICATED
    const char *const buildTime = "16:45:07";
#else
    const char *const buildTime = "16:38:15";
#endif
    unsigned exception = 0;
    const char *name = "";
    ExceptionOfSignal(signal, info ? info->si_code : 0, &exception, &name);
    ReportLine("Machine: \"%s\"  LS3DVer: %d  BuildID: [%s %s]  Date: %s \nException code: %08X %s\n", machine,
               GetEngineVersion(), "Aug 18 2004", buildTime, date, exception, name);
    ReportLine("Signal: %d (%s)  code %d  address %p\n", signal, strsignal(signal), info ? info->si_code : 0,
               info ? info->si_addr : nullptr);

    const S_Registers registers = RegistersOf(context);
    static char module[0x1000];
    static char symbol[0x200];
    unsigned long long offset = 0, displacement = 0;
    if (registers.pc && DescribeAddress(registers.pc, module, sizeof(module), &offset, symbol, sizeof(symbol), &displacement))
        ReportLine("Fault address:  %016llX 00:%08llX %s\n", registers.pc, offset, module);
    else
        ReportLine("Fault address:  %016llX ??:???????? %s\n", registers.pc, UNKNOWN_NAME);
    ReportLine("\n[PC=%016llX] [SP=%016llX] [FP=%016llX]\n", registers.pc, registers.sp, registers.fp);
    ReportCallStack(registers.pc);
    ReportLine("\n");
}
#endif

// (Port: LS3DF.dll's GPU breadcrumbs, its gfx/gpu_report.h.) LS3DF_GpuReport, a named export the original DLL and the
// server's LS3DRF lack (null then: the report has no GPU part). Looked up once at start, not in the crash handler.
using T_gpuReport = int (*)(char *buffer, int size);
#if !LS3D_POSIX
const T_gpuReport s_gpuReport = [] {
    const HMODULE engine = GetModuleHandleA("LS3DF.dll");
    return engine ? reinterpret_cast<T_gpuReport>(reinterpret_cast<void *>(GetProcAddress(engine, "LS3DF_GpuReport"))) : nullptr;
}();
#elif !defined(_WIN32)
const T_gpuReport s_gpuReport = reinterpret_cast<T_gpuReport>(dlsym(RTLD_DEFAULT, "LS3DF_GpuReport"));
#else
const T_gpuReport s_gpuReport = nullptr;    // (a LS3D_FORCE_POSIX check build on Windows)
#endif

// Adds one copy of the report to a file (the ends of OnFatalError).
void AppendToFile(const char *path, const char *text)
{
    FILE *file = std::fopen(path, "at");
    if (!file)
        return;
    std::fseek(file, 0, SEEK_END);
    std::fwrite(text, 1, std::strlen(text), file);
    std::fclose(file);
}

}  // namespace

#if !LS3D_POSIX
// (For the test: stands in for the filter found when installing.)
LPTOP_LEVEL_EXCEPTION_FILTER CrashPreviousFilterForTest(LPTOP_LEVEL_EXCEPTION_FILTER filter)
{
    const LPTOP_LEVEL_EXCEPTION_FILTER before = s_previousFilter;
    s_previousFilter = filter;
    return before;
}
#endif

const char *CrashReportText()
{
    return s_report;
}

void ClearCrashReport()
{
    s_report[0] = '\0';
}

void ReportLine(const char *format, ...)
{
    char line[0x4000];
    va_list args;
    va_start(args, format);
#if !LS3D_POSIX
    wvsprintfA(line, format, args);
#else
    std::vsnprintf(line, sizeof(line), format, args);
#endif
    va_end(args);
    const size_t used = std::strlen(s_report);
    const size_t added = std::strlen(line);
    if (used + added < REPORT_SIZE - 1)
        std::memcpy(s_report + used, line, added + 1);
}

#if !LS3D_POSIX
const char *ExceptionName(DWORD code)
{
    switch (code) {
    case EXCEPTION_FLT_DENORMAL_OPERAND: return "FLT_DENORMAL_OPERAND";
    case EXCEPTION_IN_PAGE_ERROR: return "IN_PAGE_ERROR";
    case EXCEPTION_BREAKPOINT: return "BREAKPOINT";
    case EXCEPTION_GUARD_PAGE: return "GUARD_PAGE";
    case EXCEPTION_DATATYPE_MISALIGNMENT: return "DATATYPE_MISALIGNMENT";
    case EXCEPTION_SINGLE_STEP: return "SINGLE_STEP";
    case EXCEPTION_ACCESS_VIOLATION: return "ACCESS_VIOLATION";
    case EXCEPTION_INVALID_HANDLE: return "INVALID_HANDLE";
    case EXCEPTION_ILLEGAL_INSTRUCTION: return "ILLEGAL_INSTRUCTION";
    case EXCEPTION_NONCONTINUABLE_EXCEPTION: return "NONCONTINUABLE_EXCEPTION";
    case EXCEPTION_INVALID_DISPOSITION: return "INVALID_DISPOSITION";
    case EXCEPTION_ARRAY_BOUNDS_EXCEEDED: return "ARRAY_BOUNDS_EXCEEDED";
    case EXCEPTION_FLT_DIVIDE_BY_ZERO: return "FLT_DIVIDE_BY_ZERO";
    case EXCEPTION_FLT_INEXACT_RESULT: return "FLT_INEXACT_RESULT";
    case EXCEPTION_FLT_INVALID_OPERATION: return "FLT_INVALID_OPERATION";
    case EXCEPTION_FLT_OVERFLOW: return "FLT_OVERFLOW";
    case EXCEPTION_FLT_STACK_CHECK: return "FLT_STACK_CHECK";
    case EXCEPTION_FLT_UNDERFLOW: return "FLT_UNDERFLOW";
    case EXCEPTION_INT_DIVIDE_BY_ZERO: return "INT_DIVIDE_BY_ZERO";
    case EXCEPTION_INT_OVERFLOW: return "INT_OVERFLOW";
    case EXCEPTION_PRIV_INSTRUCTION: return "PRIV_INSTRUCTION";
    case EXCEPTION_STACK_OVERFLOW: return "STACK_OVERFLOW";
    default: break;
    }
    FormatMessageA(FORMAT_MESSAGE_FROM_HMODULE | FORMAT_MESSAGE_IGNORE_INSERTS, GetModuleHandleA("NTDLL.DLL"), code, 0, s_exceptionText,
                   sizeof(s_exceptionText), nullptr);
    return s_exceptionText;
}

bool GetLogicalAddress(const void *address, char *module, DWORD moduleSize, int *section, int *offset)
{
    MEMORY_BASIC_INFORMATION info;
    if (!VirtualQuery(address, &info, sizeof(info))) {
        ReportLine("C_ExceptionHandler::GetLogicalAddress() : generic error 1\n");
        return false;
    }
    if (!GetModuleFileNameA(static_cast<HMODULE>(info.AllocationBase), module, moduleSize)) {
        ReportLine("C_ExceptionHandler::GetLogicalAddress() : generic error 2 ( GetLastError() = %i )\n", GetLastError());
        return false;
    }
    if (info.AllocationBase) {
        const char *base = static_cast<const char *>(info.AllocationBase);
        const IMAGE_NT_HEADERS *headers = reinterpret_cast<const IMAGE_NT_HEADERS *>(base + reinterpret_cast<const IMAGE_DOS_HEADER *>(base)->e_lfanew);
        const IMAGE_SECTION_HEADER *sections = IMAGE_FIRST_SECTION(headers);
        const DWORD rva = static_cast<DWORD>(static_cast<const char *>(address) - base);
        for (unsigned i = 0; i < headers->FileHeader.NumberOfSections; ++i) {
            const DWORD start = sections[i].VirtualAddress;
            const DWORD size = sections[i].Misc.VirtualSize > sections[i].SizeOfRawData ? sections[i].Misc.VirtualSize : sections[i].SizeOfRawData;
            if (start <= rva && rva <= start + size) {
                *section = static_cast<int>(i) + 1;
                *offset = static_cast<int>(rva - start);
                return true;
            }
        }
    }
    ReportLine("C_ExceptionHandler::GetLogicalAddress() : generic error 3\n");
    return false;
}

#endif

void (*g_crashRestoreHandler)() = nullptr;

#if !LS3D_POSIX

LONG WINAPI ReportUnhandledException(EXCEPTION_POINTERS *exception)   // 0x006e3400 (DS 0x0072d880)
{
    // Fix (1.12-improved, S7, X2): the system's settings put back before anything else can fail (the original
    // restored Sticky Keys only on a clean exit, so a crash left the user's hot key off).
    if (void (*restore)() = g_crashRestoreHandler) {
        g_crashRestoreHandler = nullptr;
        restore();
    }
    ClearCrashReport();
    ReportLine("\n%s", LINE_OF_HASHES);
    ReportLine("C_ExceptionHandler::UnhandledExceptionFilter() : exception raised\n");
    ReportLine("%s", LINE_OF_HASHES);
    ReportWithDbgHelp(exception);
    ReportLine("%s", LINE_OF_HASHES);
    if (g_fatalErrorHandler)
        g_fatalErrorHandler(s_report);
#ifdef HD2_DEDICATED   // the server ends there, without the previous filter
    _exit(1);
#else
    if (s_previousFilter)
        return s_previousFilter(exception);
    return EXCEPTION_CONTINUE_SEARCH;
#endif
}
#elif !defined(_WIN32)
namespace {
// The crash signals' report: the filter's, with the signal's registers and the unwinder's call stack in place of
// dbghelp's.
void ReportSignal(int signal, siginfo_t *info, void *context)
{
    if (void (*restore)() = g_crashRestoreHandler) {
        g_crashRestoreHandler = nullptr;
        restore();
    }
    ClearCrashReport();
    ReportLine("\n%s", LINE_OF_HASHES);
    ReportLine("C_ExceptionHandler::UnhandledExceptionFilter() : exception raised\n");
    ReportLine("%s", LINE_OF_HASHES);
    ReportSignalException(signal, info, context);
    ReportLine("%s", LINE_OF_HASHES);
    if (g_fatalErrorHandler)
        g_fatalErrorHandler(s_report);
#ifdef HD2_DEDICATED   // the server ends there
    _exit(1);
#else
    raise(signal);   // (the default action, SA_RESETHAND's)
#endif
}
}  // namespace
#endif

void OnFatalError(const char *report)
{
    static char s_buffer[REPORT_SIZE + 64];             // (fix: the original's new char[10000] overflows on a long report)
    static char s_path[MAX_PATH];                       // 0x008aefa0
    if (!report)
        report = "### NO crash info generated ###";
    std::strcpy(s_buffer, report);
    std::strcat(s_buffer, "\r\n");
    std::strcat(s_buffer, "RELEASE - ");
    std::strcat(s_buffer, (g_gameRole & 7) == 7 ? "SINGLEPLAYER" : "MULTIPLAYER");
    dbgPrintf2("%s", s_buffer);                         // (the original passes the report as the format)

    GetModuleFileNameA(nullptr, s_path, sizeof(s_path));
    // Fix: the file name's last '.' (the original's is the first of the whole path, so a '.' in a directory's name cut the path there).
    char *fileName = std::strrchr(s_path, '\\');
    fileName = fileName ? fileName + 1 : s_path;
    char *dot = std::strrchr(fileName, '.');
    if (dot && std::strlen(dot + 1) >= 3)
        std::strcpy(dot + 1, "RPT");
#if LS3D_POSIX
    // Off Windows the executable has no extension (HD2_Port.RPT beside it then), and the path is the file system's
    // again (GetModuleFileNameA gives it with backslashes).
    else if (std::strlen(s_path) + 4 < sizeof(s_path))
        std::strcat(s_path, ".RPT");
#if !defined(_WIN32)
    for (char *c = s_path; *c; ++c)
        if (*c == '\\')
            *c = '/';
#endif
#endif
    AppendToFile(s_path, s_buffer);
    // (Port) What the engine knows of the GPU: its identity, the frames presented, its last lifecycle events and failures.
    if (s_gpuReport) {
        static char s_gpu[8192];
        std::strcpy(s_gpu, "\n");     // (a text-mode file: \n is the line end)
        const int written = s_gpuReport(s_gpu + 1, static_cast<int>(sizeof(s_gpu)) - 1);
        if (written > 0)
            AppendToFile(s_path, s_gpu);
    }
    // Left out: the second copy, to \\Intra\HD2_graf\CRASH_REPORTS\<file name>, the developer's own network share.
}

#if !LS3D_POSIX
// The crash report dialog: its explanation and the report (`lParam`). OK (0) sends it; Cancel or closing (1) does not.
INT_PTR CALLBACK CrashReportProc(HWND dialog, UINT message, WPARAM wParam, LPARAM lParam)   // 0x00731e10 (DS 0x0078ca60)
{
    switch (message) {
    case WM_CLOSE:
        EndDialog(dialog, 1);
        break;
    case WM_INITDIALOG:
        SetDlgItemTextA(dialog, 0x3FC, g_texts.Get(0x578).c_str());
        SetDlgItemTextA(dialog, 0x3FA, reinterpret_cast<LPCSTR>(lParam));
        return TRUE;
    case WM_COMMAND:
        if (LOWORD(wParam) == IDOK)
            EndDialog(dialog, 0);
        else if (LOWORD(wParam) == IDCANCEL)
            EndDialog(dialog, 1);
        break;
    default:
        break;
    }
    return FALSE;
}
#endif
