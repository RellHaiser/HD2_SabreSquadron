// The crash report (game/crash_report.cpp) against the original executable's (OnFatalError 0x006e1ad0, the filter and what
// it calls 0x006e2db0 .. 0x006e4060, the dialog's CrashReportProc 0x00731e10). crash_report.cpp is compiled into this file.
// Windows' functions, dbghelp's and the files are the test's on both sides (the original's import slots, the port's
// macros), logged; nothing faults here and no file is written. (script_module/crash_test.cpp crashes for real.)
//
// Each round: a machine, modules with random section tables, a call stack with symbols, lines and local variables (each
// missing at times; dbghelp.dll or one of its functions too), then steps over every function. After each step: the
// answer, the calls, the whole report.
//
// Not given, the header's deliberate differences: the copy on the developer's network (the original's fopen of it fails
// here), a report past 10,000 bytes in OnFatalError, a '%' in it, a '.' in the executable's directory or two in its name,
// SymGetLineFromAddr missing, a local variable that cannot be read. Nor what the original overruns, crashes on or prints
// unset: a module's path under three characters, an executable without a directory, a fault in a module without a name.
// build_crash_diff.bat; HD2_PROFILE_ROUNDS (1,500; HD2_PROFILE_QUICK: 300), HD2_PROFILE_SEED, HD2_INTERFACE_SHOW (a
// round's logs), HD2_INTERFACE_ECHO, HD2_INTERFACE_FIRST_CHANCE.
#include <windows.h>

#include <dbghelp.h>
#include <tlhelp32.h>

#include <algorithm>
#include <cmath>
#include <cstdarg>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <random>
#include <string>
#include <vector>

#define protected public
#define private public
#include "game/game_texts.h"
#include "game/pending.h"
#include "ls3d/igraph.h"
#undef private
#undef protected

SIZE_T WINAPI TestVirtualQuery(const void *address, MEMORY_BASIC_INFORMATION *info, SIZE_T size);
DWORD WINAPI TestFormatMessageA(DWORD flags, const void *source, DWORD id, DWORD language, char *buffer, DWORD size, va_list *args);
void WINAPI TestGetLocalTime(SYSTEMTIME *time);
LPTOP_LEVEL_EXCEPTION_FILTER WINAPI TestSetFilter(LPTOP_LEVEL_EXCEPTION_FILTER filter);
HMODULE WINAPI TestLoadLibraryA(const char *name);
FARPROC WINAPI TestGetProcAddress(HMODULE module, const char *name);
BOOL WINAPI TestFreeLibrary(HMODULE module);
BOOL WINAPI TestGetComputerNameA(char *name, DWORD *size);
BOOL WINAPI TestCloseHandle(HANDLE handle);
HMODULE WINAPI TestGetModuleHandleA(const char *name);
DWORD WINAPI TestGetModuleFileNameA(HMODULE module, char *name, DWORD size);
DWORD WINAPI TestGetLastError();
BOOL WINAPI TestEndDialog(HWND dialog, INT_PTR result);
BOOL WINAPI TestSetDlgItemTextA(HWND dialog, int item, const char *text);
HANDLE WINAPI TestSnapshot(DWORD flags, DWORD process);
BOOL WINAPI TestModuleFirst(HANDLE snapshot, MODULEENTRY32 *entry);
BOOL WINAPI TestModuleNext(HANDLE snapshot, MODULEENTRY32 *entry);
namespace std {
FILE *TestFopen(const char *name, const char *mode);
int TestFseek(FILE *file, long offset, int origin);
size_t TestFwrite(const void *data, size_t size, size_t count, FILE *file);
int TestFclose(FILE *file);
}  // namespace std

#define VirtualQuery TestVirtualQuery
#define FormatMessageA TestFormatMessageA
#define GetLocalTime TestGetLocalTime
#define SetUnhandledExceptionFilter TestSetFilter
#define LoadLibraryA TestLoadLibraryA
#define GetProcAddress TestGetProcAddress
#define FreeLibrary TestFreeLibrary
#define GetComputerNameA TestGetComputerNameA
#define CloseHandle TestCloseHandle
#define GetModuleHandleA TestGetModuleHandleA
#define GetModuleFileNameA TestGetModuleFileNameA
#define GetLastError TestGetLastError
#define EndDialog TestEndDialog
#define SetDlgItemTextA TestSetDlgItemTextA
#define CreateToolhelp32Snapshot TestSnapshot
#define Module32First TestModuleFirst
#define Module32Next TestModuleNext
#define fopen TestFopen
#define fseek TestFseek
#define fwrite TestFwrite
#define fclose TestFclose
// (The server's filter ends the process: both sides' _exit jumps back to the round.)
#include <csetjmp>
jmp_buf g_exitJump;
int g_exitCode = -1;
extern "C" void __cdecl TestExit(int code)
{
    g_exitCode = code;
    longjmp(g_exitJump, 1);
}
#define _exit TestExit
#include "game/crash_report.cpp"
#undef _exit
#undef VirtualQuery
#undef FormatMessageA
#undef GetLocalTime
#undef SetUnhandledExceptionFilter
#undef LoadLibraryA
#undef GetProcAddress
#undef FreeLibrary
#undef GetComputerNameA
#undef CloseHandle
#undef GetModuleHandleA
#undef GetModuleFileNameA
#undef GetLastError
#undef EndDialog
#undef SetDlgItemTextA
#undef CreateToolhelp32Snapshot
#undef Module32First
#undef Module32Next
#undef fopen
#undef fseek
#undef fwrite
#undef fclose

#include "original_exe.h"

#define INTERFACE_FRAMES 1
#include "../interface/interface_kit.inc"
#include "profile_kit.inc"

namespace H {

// ---- the machine ----
constexpr int IMAGES = 3;
constexpr uint32_t IMAGE_BYTES = 0x400;
alignas(16) uint8_t g_images[IMAGES][IMAGE_BYTES];      // (modules' headers; their sections only as numbers)
uint8_t g_stackMemory[0x200];
struct S_Local {
    uint32_t flags, address;
    std::string name;
};
struct S_Frame {
    STACKFRAME frame;
    bool symbol, line, context, displaced;
    uint32_t symbolOffset, lineOffset, lineNumber;
    std::string name, file;
    std::vector<S_Local> locals;
};
struct S_Module {
    std::string path, name;
    uint32_t base, size;
    bool pdb;
};
struct S_World {
    std::string exe, computer;                          // (empty: no name)
    std::string files[IMAGES];                          // (empty: none)
    SYSTEMTIME time;
    uint32_t engine, error, role;
    bool dbgHelp, snapshot;
    std::string missing;                                // (dbghelp's function not found)
    API_VERSION version;
    std::vector<S_Module> modules;
    std::vector<S_Frame> frames;
    LONG previous;
    bool openFails;
} g_w;
size_t g_module, g_frame;
bool g_ready;                                           // (The port's static installer runs before the test.)

char g_dbgHelpModule, g_kernelModule, g_ntdllModule, g_snapshot, g_file;
std::string ModuleName(const void *m)
{
    return m == &g_dbgHelpModule ? "dbghelp" : m == &g_kernelModule ? "kernel32" : m == &g_ntdllModule ? "ntdll" : m ? "?" : "null";
}

// ---- dbghelp's functions ----
API_VERSION *WINAPI S_Version()
{
    Log("ImagehlpApiVersion");
    return &g_w.version;
}
BOOL WINAPI S_Cleanup(HANDLE process)
{
    Log("SymCleanup %p", process);
    return TRUE;
}
PVOID WINAPI S_TableAccess(HANDLE, DWORD) { return nullptr; }
DWORD WINAPI S_ModuleBase(HANDLE, DWORD) { return 0; }
BOOL WINAPI S_Line(HANDLE process, DWORD address, DWORD *displacement, IMAGEHLP_LINE *line)
{
    const S_Frame &f = g_w.frames[g_frame - 1];
    Log("SymGetLineFromAddr %p %lx %lx %s", process, address, *displacement, Hex(Raw(line, sizeof *line)).c_str());
    if (!f.line)
        return FALSE;
    *displacement = f.lineOffset;
    line->LineNumber = f.lineNumber;
    line->FileName = const_cast<char *>(f.file.c_str());
    return TRUE;
}
BOOL WINAPI S_Symbol(HANDLE process, DWORD address, DWORD *displacement, IMAGEHLP_SYMBOL *symbol)
{
    const S_Frame &f = g_w.frames[g_frame - 1];
    const std::string bytes = Raw(symbol, 0x218);
    Log("SymGetSymFromAddr %p %lx %lx %s rest %d", process, address, *displacement, Hex(bytes.substr(0, 0x20)).c_str(),
        int(bytes.find_first_not_of('\0', 0x20) == std::string::npos));
    if (!f.symbol)
        return FALSE;
    if (f.displaced)
        *displacement = f.symbolOffset;
    std::strcpy(symbol->Name, f.name.c_str());
    return TRUE;
}
BOOL WINAPI S_Initialize(HANDLE process, const char *path, BOOL invade)
{
    Log("SymInitialize %p %d %d", process, path != nullptr, invade);
    return TRUE;
}
DWORD WINAPI S_Options(DWORD options)
{
    Log("SymSetOptions %lx", options);
    return 0;
}
BOOL WINAPI S_Walk(DWORD machine, HANDLE process, HANDLE thread, STACKFRAME *frame, void *context, PREAD_PROCESS_MEMORY_ROUTINE read,
                   PFUNCTION_TABLE_ACCESS_ROUTINE table, PGET_MODULE_BASE_ROUTINE base, PTRANSLATE_ADDRESS_ROUTINE translate);
DWORD WINAPI S_Load(HANDLE process, HANDLE file, const char *image, const char *module, DWORD base, DWORD size)
{
    Log("SymLoadModule %p %p %s %s %lx %lx", process, file, image, module, base, size);
    for (const S_Module &m : g_w.modules)
        if (m.base == base)
            return m.pdb;
    return 0;
}
BOOL WINAPI S_Context(HANDLE process, IMAGEHLP_STACK_FRAME *frame, void *context)
{
    Log("SymSetContext %p %d %s", process, context != nullptr, Hex(Raw(frame, sizeof *frame)).c_str());
    return g_w.frames[g_frame - 1].context;
}
BOOL WINAPI S_Enumerate(HANDLE process, ULONG64 base, const char *mask, PSYM_ENUMERATESYMBOLS_CALLBACK callback, void *context)
{
    Log("SymEnumSymbols %p %llx %s %d", process, base, mask, int(static_cast<uint8_t *>(context) - g_stackMemory));
    for (const S_Local &l : g_w.frames[g_frame - 1].locals) {
        struct {
            SYMBOL_INFO info;
            char more[64];
        } s;
        std::memset(static_cast<void *>(&s), 0, sizeof s);
        s.info.Flags = l.flags;
        s.info.Address = l.address;
        std::strcpy(s.info.Name, l.name.c_str());
        Log("callback -> %d", callback(&s.info, 4, context));
    }
    return TRUE;
}
void WINAPI S_Unused() { Log("a function only looked for"); }
const struct {
    const char *name;
    void *function;
} FUNCTIONS[] = {
    {"ImagehlpApiVersion", reinterpret_cast<void *>(S_Version)}, {"SymCleanup", reinterpret_cast<void *>(S_Cleanup)},
    {"SymFunctionTableAccess", reinterpret_cast<void *>(S_TableAccess)}, {"SymGetLineFromAddr", reinterpret_cast<void *>(S_Line)},
    {"SymGetModuleBase", reinterpret_cast<void *>(S_ModuleBase)}, {"SymGetModuleInfo", reinterpret_cast<void *>(S_Unused)},
    {"SymGetOptions", reinterpret_cast<void *>(S_Unused)}, {"SymGetSymFromAddr", reinterpret_cast<void *>(S_Symbol)},
    {"SymInitialize", reinterpret_cast<void *>(S_Initialize)}, {"SymSetOptions", reinterpret_cast<void *>(S_Options)},
    {"StackWalk", reinterpret_cast<void *>(S_Walk)}, {"UnDecorateSymbolName", reinterpret_cast<void *>(S_Unused)},
    {"SymLoadModule", reinterpret_cast<void *>(S_Load)}, {"SymSetContext", reinterpret_cast<void *>(S_Context)},
    {"SymEnumSymbols", reinterpret_cast<void *>(S_Enumerate)},
    // (kernel32's, the original's way to them.)
    {"CreateToolhelp32Snapshot", reinterpret_cast<void *>(TestSnapshot)}, {"Module32First", reinterpret_cast<void *>(TestModuleFirst)},
    {"Module32Next", reinterpret_cast<void *>(TestModuleNext)},
};
CONTEXT g_context;
BOOL WINAPI S_Walk(DWORD machine, HANDLE process, HANDLE thread, STACKFRAME *frame, void *context, PREAD_PROCESS_MEMORY_ROUTINE read,
                   PFUNCTION_TABLE_ACCESS_ROUTINE table, PGET_MODULE_BASE_ROUTINE base, PTRANSLATE_ADDRESS_ROUTINE translate)
{
    Log("StackWalk %lx %p %p context %d %d %d %d %d", machine, process, thread, context == &g_context, read == nullptr,
        table == reinterpret_cast<PFUNCTION_TABLE_ACCESS_ROUTINE>(S_TableAccess), base == reinterpret_cast<PGET_MODULE_BASE_ROUTINE>(S_ModuleBase),
        translate == nullptr);
    Log("frame %s", Hex(Raw(frame, sizeof *frame)).c_str());
    if (g_frame >= g_w.frames.size())
        return FALSE;
    *frame = g_w.frames[g_frame++].frame;
    return TRUE;
}

// ---- the handlers the filter calls ----
bool g_realHandler;
void __cdecl Handler(const char *report);
LONG WINAPI Previous(EXCEPTION_POINTERS *)
{
    Log("previous filter");
    return g_w.previous;
}
std::string FilterName(void *f)
{
    if (!g_side)
        f = reinterpret_cast<void *>(uintptr_t(OriginalFunction(uint32_t(reinterpret_cast<uintptr_t>(f)))));
    return !f                                                                                             ? "null"
           : f == reinterpret_cast<void *>(Previous)                                                      ? "previous"
           : f == (g_side ? reinterpret_cast<void *>(ReportUnhandledException) : OriginalAt<void *>(0x006e3400)) ? "ours"
                                                                                                          : "?";
}

// ---- the original's CRT files ----
std::string g_written;
FILE *__cdecl O_Fopen(const char *name, const char *mode) { return std::TestFopen(name, mode); }
int __cdecl O_Fseek(FILE *file, long offset, int origin) { return std::TestFseek(file, offset, origin); }
size_t __cdecl O_Fwrite(const void *data, size_t size, size_t count, FILE *file) { return std::TestFwrite(data, size, count, file); }
int __cdecl O_Fclose(FILE *file) { return std::TestFclose(file); }

std::string TextOf(int id) { return id == 0x578 ? "The game has crashed" : "text " + std::to_string(id); }
C_str *__attribute__((thiscall)) O_GetText(void *, C_str *out, int id)
{
    new (out) C_str(TextOf(id).c_str());
    return out;
}

}  // namespace H

// ---- Windows' functions ----
SIZE_T WINAPI TestVirtualQuery(const void *address, MEMORY_BASIC_INFORMATION *info, SIZE_T size)
{
    const uintptr_t a = reinterpret_cast<uintptr_t>(address);
    H::Log("VirtualQuery %lx %lu", static_cast<unsigned long>(a - reinterpret_cast<uintptr_t>(H::g_images)), static_cast<unsigned long>(size));
    if (a % 11 == 0)
        return 0;
    std::memset(info, 0, sizeof *info);
    info->AllocationBase = a % 11 == 1 ? nullptr : H::g_images[a % 3];
    return sizeof *info;
}
DWORD WINAPI TestFormatMessageA(DWORD flags, const void *source, DWORD id, DWORD language, char *buffer, DWORD size, va_list *args)
{
    H::Log("FormatMessage %lx %s %lx %lu %lu %d", flags, H::ModuleName(source).c_str(), id, language, size, args == nullptr);
    return id % 3 == 0 ? 0 : DWORD(std::sprintf(buffer, "message %lx\r\n", id));
}
void WINAPI TestGetLocalTime(SYSTEMTIME *time) { *time = H::g_w.time; }
LPTOP_LEVEL_EXCEPTION_FILTER WINAPI TestSetFilter(LPTOP_LEVEL_EXCEPTION_FILTER filter)
{
    if (!H::g_ready)
        return nullptr;
    H::Log("SetUnhandledExceptionFilter %s", H::FilterName(reinterpret_cast<void *>(filter)).c_str());
    return H::Previous;
}
HMODULE WINAPI TestLoadLibraryA(const char *name)
{
    // (The original asks kernel32 for the module list's functions by name.)
    if (!std::strcmp(name, "kernel32.dll"))
        return reinterpret_cast<HMODULE>(&H::g_kernelModule);
    H::Log("LoadLibrary %s", name);
    return H::g_w.dbgHelp ? reinterpret_cast<HMODULE>(&H::g_dbgHelpModule) : nullptr;
}
FARPROC WINAPI TestGetProcAddress(HMODULE module, const char *name)
{
    if (H::ModuleName(module) != "kernel32")
        H::Log("GetProcAddress %s %s", H::ModuleName(module).c_str(), name);
    if (H::g_w.missing == name)
        return nullptr;
    for (const auto &f : H::FUNCTIONS)
        if (!std::strcmp(name, f.name))
            return reinterpret_cast<FARPROC>(f.function);
    H::Log("no such function");
    return nullptr;
}
BOOL WINAPI TestFreeLibrary(HMODULE module)
{
    if (H::ModuleName(module) != "kernel32")
        H::Log("FreeLibrary %s", H::ModuleName(module).c_str());
    return TRUE;
}
BOOL WINAPI TestGetComputerNameA(char *name, DWORD *size)
{
    H::Log("GetComputerName %lu", *size);
    if (H::g_w.computer.empty())
        return FALSE;
    std::strcpy(name, H::g_w.computer.c_str());
    return TRUE;
}
// (The port's module list is closed after its symbols are loaded, the original's before: not logged.)
BOOL WINAPI TestCloseHandle(HANDLE) { return TRUE; }
HMODULE WINAPI TestGetModuleHandleA(const char *name)
{
    H::Log("GetModuleHandle %s", name);
    return reinterpret_cast<HMODULE>(&H::g_ntdllModule);
}
DWORD WINAPI TestGetModuleFileNameA(HMODULE module, char *name, DWORD size)
{
    int image = -1;
    for (int k = 0; k < H::IMAGES; ++k)
        if (reinterpret_cast<uint8_t *>(module) == H::g_images[k])
            image = k;
    H::Log("GetModuleFileName %d %lu", module ? image : -2, size);
    const std::string &file = image < 0 ? H::g_w.exe : H::g_w.files[image];
    if (file.empty())
        return 0;
    std::strcpy(name, file.c_str());
    return DWORD(file.size());
}
DWORD WINAPI TestGetLastError() { return H::g_w.error; }
BOOL WINAPI TestEndDialog(HWND dialog, INT_PTR result)
{
    H::Log("EndDialog %p %d", static_cast<void *>(dialog), int(result));
    return TRUE;
}
BOOL WINAPI TestSetDlgItemTextA(HWND dialog, int item, const char *text)
{
    H::Log("SetDlgItemText %p %x %s", static_cast<void *>(dialog), item, text);
    return TRUE;
}
// The modules' list: not logged (the original reads it whole, then loads the symbols).
BOOL FillModule(MODULEENTRY32 *entry)
{
    if (H::g_module >= H::g_w.modules.size())
        return FALSE;
    const H::S_Module &m = H::g_w.modules[H::g_module++];
    std::strcpy(entry->szExePath, m.path.c_str());
    std::strcpy(entry->szModule, m.name.c_str());
    entry->modBaseAddr = reinterpret_cast<BYTE *>(uintptr_t(m.base));
    entry->modBaseSize = m.size;
    return TRUE;
}
HANDLE WINAPI TestSnapshot(DWORD flags, DWORD process)
{
    H::Log("CreateToolhelp32Snapshot %lx %d", flags, process == GetCurrentProcessId());
    return H::g_w.snapshot ? static_cast<HANDLE>(&H::g_snapshot) : INVALID_HANDLE_VALUE;
}
BOOL WINAPI TestModuleFirst(HANDLE snapshot, MODULEENTRY32 *entry)
{
    H::g_module = 0;
    return snapshot == &H::g_snapshot && FillModule(entry);
}
BOOL WINAPI TestModuleNext(HANDLE snapshot, MODULEENTRY32 *entry) { return snapshot == &H::g_snapshot && FillModule(entry); }

FILE *std::TestFopen(const char *name, const char *mode)
{
    // (The original's second copy.)
    if (!H::g_side && !std::strncmp(name, "\\\\Intra", 7))
        return nullptr;
    H::Log("fopen %s %s", name, mode);
    H::g_written.clear();
    return H::g_w.openFails ? nullptr : reinterpret_cast<FILE *>(&H::g_file);
}
int std::TestFseek(FILE *file, long offset, int origin)
{
    H::Log("fseek %d %ld %d", file == reinterpret_cast<FILE *>(&H::g_file), offset, origin);
    return 0;
}
size_t std::TestFwrite(const void *data, size_t size, size_t count, FILE *file)
{
    H::g_written.assign(static_cast<const char *>(data), size * count);
    H::Log("fwrite %d", file == reinterpret_cast<FILE *>(&H::g_file));
    return count;
}
int std::TestFclose(FILE *file)
{
    H::g_log.push_back("fclose " + std::to_string(file == reinterpret_cast<FILE *>(&H::g_file)) + " " + H::g_written);
    return 0;
}

extern "C" uint32_t GetEngineVersion() { return H::g_w.engine; }
extern "C" void dbgPrintf2(const char *format, ...)
{
    static char text[0x11000];
    va_list args;
    va_start(args, format);
    std::vsnprintf(text, sizeof text, format, args);
    va_end(args);
    H::g_log.push_back(std::string("dbgPrintf2 ") + text);
}
C_str C_GameTexts::Get(int id) const { return C_str(H::TextOf(id).c_str()); }
uint32_t g_gameRole;

namespace H {

char *Report(int side) { return side ? s_report : OriginalAt<char *>(0x008af0c0); }
void __cdecl Handler(const char *report)
{
    Log("handler %d", report == Report(g_side));
    if (!g_realHandler)
        return;
    if (g_side)
        OnFatalError(report);
    else
        OriginalAt<void(__cdecl *)(const char *)>(0x006e1ad0)(report);
}

std::string Word(int lo, int hi)
{
    std::string s;
    for (int n = I(lo, hi); n > 0; --n)
        s += char('a' + I(0, 25));
    return s;
}
S_World RandomWorld()
{
    S_World w{};
    w.exe = "C:\\" + Word(0, 8) + "\\" + Word(0, 10) + Pick({"", ".", ".e", ".ex", ".exe", ".EXE", ".html"});
    w.computer = P(0.9) ? Word(1, 15) : "";
    for (int k = 0; k < IMAGES; ++k) {
        w.files[k] = P(0.85) ? "C:\\" + Word(1, 60) + ".dll" : "";
        uint8_t *image = g_images[k];
        for (uint32_t b = 0; b < IMAGE_BYTES; ++b)
            image[b] = uint8_t(U32());
        const uint32_t nt = uint32_t(I(16, 32)) * 4, optional = P(0.8) ? 0xE0 : uint32_t(I(0, 60)) * 4, count = uint32_t(I(0, 6));
        Ref<uint32_t>(image, 0x3C) = nt;
        Ref<uint16_t>(image, nt + 6) = uint16_t(count);
        Ref<uint16_t>(image, nt + 0x14) = uint16_t(optional);
        uint32_t at = uint32_t(I(0, 4)) * 0x100;
        for (uint32_t s = 0; s < count; ++s) {
            uint8_t *section = image + nt + 0x18 + optional + 40 * s;
            Ref<uint32_t>(section, 8) = uint32_t(I(0, 0x300));
            Ref<uint32_t>(section, 12) = at;
            Ref<uint32_t>(section, 16) = P(0.2) ? Ref<uint32_t>(section, 8) : uint32_t(I(0, 0x300));
            at += P(0.1) ? 0x80 : 0x400;
        }
    }
    w.time = SYSTEMTIME{WORD(I(0, 2100)), WORD(I(1, 12)), WORD(I(0, 6)), WORD(I(1, 31)), WORD(I(0, 23)), WORD(I(0, 59)), WORD(I(0, 59)), 0};
    w.engine = U32() & 0xFFFF;
    w.error = U32();
    w.role = P(0.5) ? 7 : uint32_t(I(0, 15));
    w.dbgHelp = P(0.93);
    w.snapshot = P(0.95);
    if (P(0.1)) {
        // (But SymGetLineFromAddr, the fourth.)
        const int k = I(0, 13);
        w.missing = FUNCTIONS[k < 3 ? k : k + 1].name;
    }
    w.version.MajorVersion = USHORT(I(0, 9));
    w.version.MinorVersion = USHORT(I(0, 9));
    w.version.Revision = USHORT(I(0, 99));
    for (int n = I(0, 5); n > 0; --n)
        w.modules.push_back(S_Module{P(0.1) ? Word(3, 4) : "C:\\" + Word(0, 40) + ".dll", Word(0, 12), uint32_t(w.modules.size() + 1) << 16 | (U32() & 0x8000FFFF),
                                     U32(), P(0.5)});
    for (int n = I(0, 6); n > 0; --n) {
        S_Frame f{};
        for (size_t b = 0; b < sizeof f.frame / 4; ++b)
            Ref<uint32_t>(&f.frame, uint32_t(b * 4)) = P(0.5) ? U32() : 0;
        f.frame.AddrFrame.Offset = P(0.05) ? 0 : U32() | 1;
        f.symbol = P(0.8);
        f.line = P(0.7);
        f.context = P(0.8);
        f.displaced = P(0.8);
        f.symbolOffset = U32() & 0xFFFF;
        f.lineOffset = U32() & 0xFF;
        f.lineNumber = P(0.9) ? uint32_t(I(0, 5000)) : U32();
        f.name = Word(0, 60);
        f.file = Word(0, 40) + ".cpp";
        for (int l = I(0, 4); l > 0; --l)
            f.locals.push_back(S_Local{P(0.5) ? U32() : U32() & 0x40, uint32_t(I(0, 0x40)) * 4, Word(0, 25)});
        w.frames.push_back(f);
    }
    w.previous = Pick({0, 1, -1});
    w.openFails = P(0.1);
    return w;
}

// ---- the steps ----
enum { OP_LINE, OP_CLEAR, OP_NAME, OP_ADDRESS, OP_FILTER, OP_FATAL, OP_DIALOG, OP_INSTALL, OP_REMOVE, OP_HANDLERS, OP_FILL, OP_COUNT };
const int WEIGHTS[OP_COUNT] = {4, 2, 8, 8, 8, 4, 6, 1, 1, 3, 2};
int g_opCounts[OP_COUNT];
struct S_Op {
    int kind, a, b, c;
    uint32_t code, value;
    std::string text;
    CONTEXT context;
};
const uint32_t CODES[] = {0x80000001, 0x80000002, 0x80000003, 0x80000004, 0xC0000005, 0xC0000006, 0xC0000008, 0xC000001D, 0xC0000025, 0xC0000026, 0xC000008C,
                          0xC000008D, 0xC000008E, 0xC000008F, 0xC0000090, 0xC0000091, 0xC0000092, 0xC0000093, 0xC0000094, 0xC0000095, 0xC0000096, 0xC00000FD};
S_Op RandomOp()
{
    int all = 0;
    for (int w : WEIGHTS)
        all += w;
    int at = I(0, all - 1), kind = 0;
    while (at >= WEIGHTS[kind])
        at -= WEIGHTS[kind++];
    S_Op op{kind, I(0, 99), I(0, 99), I(0, 99), P(0.8) ? Pick(CODES) : P(0.7) ? Pick(CODES) + uint32_t(I(-2, 2)) : U32(), U32(), Word(0, 300), {}};
    for (size_t b = 0; b < sizeof op.context / 4; ++b)
        Ref<uint32_t>(&op.context, uint32_t(b * 4)) = U32();
    // (The local variables' addresses: this and up to 0xF8 on.)
    op.context.Esp = DWORD(reinterpret_cast<uintptr_t>(g_stackMemory + 8 + 4 * I(0, 16)));
    return op;
}
// Some at a section's start, its end or past it (in the module TestVirtualQuery answers).
const void *AddressOf(const S_Op &op)
{
    for (int k = 0; k < IMAGES * 18 && op.c < 30; ++k) {
        const int at = (k + op.b) % (IMAGES * 18), section = at / IMAGES / 3, edge = at / IMAGES % 3;
        const uint8_t *image = g_images[at % IMAGES];
        const uint32_t nt = Ref<uint32_t>(image, 0x3C);
        if (section >= Ref<uint16_t>(image, nt + 6))
            continue;
        const uint8_t *s = image + nt + 0x18 + Ref<uint16_t>(image, nt + 0x14) + 40 * section;
        const uint8_t *address = image + Ref<uint32_t>(s, 12) + (edge ? std::max(Ref<uint32_t>(s, 8), Ref<uint32_t>(s, 16)) + uint32_t(edge) - 1 : 0);
        const uintptr_t a = reinterpret_cast<uintptr_t>(address);
        if (a % 11 > 1 && g_images[a % 3] == image)
            return address;
    }
    return op.a < 90 ? g_images[op.b % IMAGES] + (op.value & 0x1FFF) - 0x100 : reinterpret_cast<const void *>(uintptr_t(op.value));
}

// TestVirtualQuery's answer for the address has a module's name.
bool HasName(const void *address)
{
    const uintptr_t a = reinterpret_cast<uintptr_t>(address);
    return a % 11 != 0 && (a % 11 == 1 || !g_w.files[a % 3].empty());
}

const UINT MESSAGES[] = {WM_CLOSE, WM_INITDIALOG, WM_COMMAND, WM_COMMAND, WM_PAINT};

LONG __attribute__((noinline)) RunFilter(bool original, EXCEPTION_POINTERS *pointers)
{
    g_exitCode = -1;
    if (setjmp(g_exitJump))
        return 0;
    return original ? OriginalAt<LONG(WINAPI *)(EXCEPTION_POINTERS *)>(0x006e3400)(pointers) : ReportUnhandledException(pointers);
}
void Run(int side, const S_Op &op)
{
    const bool o = side == 0;
    g_opCounts[op.kind] += side;
    switch (op.kind) {
    case OP_LINE:
        if (o)
            OriginalAt<int(__cdecl *)(const char *, ...)>(0x006e2df0)("%s %08X %c\n", op.text.c_str(), op.value, 'a' + op.a % 26);
        else
            ReportLine("%s %08X %c\n", op.text.c_str(), op.value, 'a' + op.a % 26);
        break;
    case OP_CLEAR:
        if (o)
            *Report(0) = '\0';
        else
            ClearCrashReport();
        break;
    case OP_NAME:
        Log("ExceptionName %x -> %s", op.code, o ? OFast<const char *>(0x006e3940, op.code) : ExceptionName(op.code));
        break;
    case OP_ADDRESS: {
        char module[300] = "before";
        int section = -5, offset = -6;
        const bool found = o ? OFast<uint8_t>(0x006e3c00, AddressOf(op), module, DWORD(sizeof module), &section, &offset) != 0
                             : GetLogicalAddress(AddressOf(op), module, sizeof module, &section, &offset);
        Log("GetLogicalAddress -> %d %s %d %x", found, module, section, offset);
        break;
    }
    case OP_FILTER: {
        EXCEPTION_RECORD record = {};
        record.ExceptionCode = op.code;
        // (An address in a module with a name: without one the original prints a buffer it never set.)
        const uint8_t *address = static_cast<const uint8_t *>(AddressOf(op));
        for (int k = 0; k < 33 && !HasName(address); ++k)
            ++address;
        if (!HasName(address))
            break;
        record.ExceptionAddress = const_cast<uint8_t *>(address);
        g_context = op.context;
        g_frame = 0;
        EXCEPTION_POINTERS pointers = {&record, &g_context};
        const LONG answer = RunFilter(o, &pointers);
        if (g_exitCode != -1)
            Log("filter exits %d", g_exitCode);
        else
            Log("filter -> %ld", answer);
        break;
    }
    case OP_FATAL: {
        const char *report = op.a < 20 ? nullptr : op.text.c_str();
        o ? OriginalAt<void(__cdecl *)(const char *)>(0x006e1ad0)(report) : OnFatalError(report);
        break;
    }
    case OP_DIALOG: {
        const UINT message = MESSAGES[op.a % 5];
        const WPARAM wParam = (op.value & 0xFFFF0000) | uint32_t(op.b % 4);
        const HWND dialog = reinterpret_cast<HWND>(uintptr_t(op.c));
        const LPARAM lParam = reinterpret_cast<LPARAM>(op.text.c_str());
        Log("CrashReportProc %x %x -> %d", message, unsigned(wParam),
            int(o ? OriginalAt<INT_PTR(CALLBACK *)(HWND, UINT, WPARAM, LPARAM)>(0x00731e10)(dialog, message, wParam, lParam)
                  : CrashReportProc(dialog, message, wParam, lParam)));
        break;
    }
    case OP_INSTALL:
    case OP_REMOVE: {
        alignas(S_FilterInstaller) uint8_t installer[sizeof(S_FilterInstaller)];
        auto *const i = reinterpret_cast<S_FilterInstaller *>(installer);
        if (op.kind == OP_INSTALL)
            o ? static_cast<void>(OFast<void *>(0x006e33d0, installer)) : static_cast<void>(new (installer) S_FilterInstaller());
        else
            o ? OriginalAt<void(__cdecl *)()>(0x006e33f0)() : i->~S_FilterInstaller();
        break;
    }
    case OP_HANDLERS: {
        void (*const handler)(const char *) = op.a < 80 ? Handler : nullptr;
        LPTOP_LEVEL_EXCEPTION_FILTER const filter = op.b < 70 ? Previous : nullptr;
        g_realHandler = op.c & 1;
        if (o) {
            *OriginalAt<void (**)(const char *)>(0x008bf0e4) = handler;
            *OriginalAt<LPTOP_LEVEL_EXCEPTION_FILTER *>(0x008bf0c0) = filter;
        } else {
            g_fatalErrorHandler = handler;
            CrashPreviousFilterForTest(filter);
        }
        break;
    }
    case OP_FILL: {
        // The report nearly full: a line that does not fit is dropped.
        const bool line = op.b < 50;                     // (and a line that just fits, or just does not)
        const size_t n = line ? 0xFFFF - op.text.size() - size_t(op.a % 4) : size_t(0xFFFF - op.a * 4);
        std::memset(Report(side), 'x', n);
        Report(side)[n] = '\0';
        if (line)
            o ? static_cast<void>(OriginalAt<int(__cdecl *)(const char *, ...)>(0x006e2df0)("%s", op.text.c_str())) : ReportLine("%s", op.text.c_str());
        break;
    }
    default:
        break;
    }
    // (A long one by its end and length.)
    const std::string report = Report(side);
    g_log.push_back("report " + std::to_string(report.size()) + " " + (report.size() < 30000 ? report : report.substr(report.size() - 1200)));
    const LPTOP_LEVEL_EXCEPTION_FILTER filter = side ? s_previousFilter : *OriginalAt<LPTOP_LEVEL_EXCEPTION_FILTER *>(0x008bf0c0);
    Log("previous %s", FilterName(reinterpret_cast<void *>(filter)).c_str());
}

void TestRound()
{
    g_w = RandomWorld();
    for (uint8_t &b : g_stackMemory)
        b = uint8_t(U32());
    std::vector<S_Op> ops;
    for (int n = I(3, 12); n > 0; --n)
        ops.push_back(RandomOp());
    std::vector<std::string> logs[2];
    for (int side = 0; side < 2; ++side) {
        StartSide(side, {});
        Report(side)[0] = '\0';
        g_realHandler = false;
        if (side) {
            g_gameRole = g_w.role;
            s_exceptionText[0] = '\0';
            g_fatalErrorHandler = Handler;
            s_previousFilter = nullptr;
        } else {
            *OriginalAt<uint32_t *>(0x00982100) = g_w.role;
            *OriginalAt<char *>(0x008bf128) = '\0';
            *OriginalAt<void (**)(const char *)>(0x008bf0e4) = Handler;
            *OriginalAt<LPTOP_LEVEL_EXCEPTION_FILTER *>(0x008bf0c0) = nullptr;
        }
        for (const S_Op &op : ops) {
            Log("-- %d", op.kind);
            Run(side, op);
        }
        logs[side].swap(g_log);
    }
    CompareLogs(logs[0], logs[1]);
    ShowLogs(logs[0], logs[1]);
}

void SetUp()
{
    SetUpProfileKit();
    const S_Redirect redirects[] = {
        {0x007e536e, reinterpret_cast<const void *>(dbgPrintf2)}, {0x007e537a, reinterpret_cast<const void *>(GetEngineVersion)},
        {0x006e5380, reinterpret_cast<const void *>(O_GetText)},  {0x007e7092, reinterpret_cast<const void *>(O_Fopen)},
        {0x007e7a7c, reinterpret_cast<const void *>(O_Fseek)},    {0x007e7943, reinterpret_cast<const void *>(O_Fwrite)},
        {0x007e6ecd, reinterpret_cast<const void *>(O_Fclose)},
    };
    for (const S_Redirect &r : redirects)
        RedirectOriginal(r.at, r.to);
#ifdef HD2_DEDICATED
    RedirectOriginal(0x007eab24, reinterpret_cast<const void *>(TestExit));
#endif
    const struct {
        uint32_t slot;
        void *function;
    } imports[] = {
        {0x0080f0a4, reinterpret_cast<void *>(TestVirtualQuery)},      {0x0080f0a8, reinterpret_cast<void *>(TestFormatMessageA)},
        {0x0080f0ac, reinterpret_cast<void *>(TestGetLocalTime)},      {0x0080f0b0, reinterpret_cast<void *>(GetCurrentProcess)},
        {0x0080f0b4, reinterpret_cast<void *>(GetCurrentProcessId)},   {0x0080f0b8, reinterpret_cast<void *>(TestSetFilter)},
        {0x0080f0bc, reinterpret_cast<void *>(TestLoadLibraryA)},      {0x0080f134, reinterpret_cast<void *>(TestGetProcAddress)},
        {0x0080f138, reinterpret_cast<void *>(TestFreeLibrary)},       {0x0080f16c, reinterpret_cast<void *>(GetCurrentThread)},
        {0x0080f174, reinterpret_cast<void *>(TestGetComputerNameA)},  {0x0080f180, reinterpret_cast<void *>(TestCloseHandle)},
        {0x0080f188, reinterpret_cast<void *>(TestGetModuleHandleA)},  {0x0080f18c, reinterpret_cast<void *>(TestGetModuleFileNameA)},
        {0x0080f19c, reinterpret_cast<void *>(TestGetLastError)},      {0x0080f380, reinterpret_cast<void *>(TestEndDialog)},
        {0x0080f384, reinterpret_cast<void *>(TestSetDlgItemTextA)},   {0x0080f398, reinterpret_cast<void *>(wvsprintfA)},
    };
    for (const auto &i : imports)
        *OriginalAt<void **>(i.slot) = i.function;
    g_ready = true;
    g_log.clear();
}

}  // namespace H

int main()
{
    using namespace H;
    int exitCode = 0;
    if (!StartKit("crash_diff", exitCode))
        return exitCode;
    SetUp();
    const int rounds = Rounds();
    g_case = "Crash";
    for (g_round = 0; g_round < rounds; ++g_round)
        TestRound();
    g_ready = false;
    std::printf("crash_diff: steps");
    for (int n : g_opCounts)
        std::printf(" %d", n);
    std::printf("\ncrash_diff: %d checks, %d failures\n", checks, failures);
    return failures != 0;
}
