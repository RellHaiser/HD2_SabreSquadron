// See original_exe.h.
#include "original_exe.h"

#if defined(_WIN32) && !defined(_WIN64)
#include <windows.h>

#include <algorithm>
#include <cstdio>
#include <cstdlib>
extern "C" unsigned int __cdecl _controlfp(unsigned int, unsigned int);
#include <cstring>
#include <string>
#include <vector>

namespace {
bool g_loaded;
std::string Env(const char *name, const char *fallback)
{
    const char *v = std::getenv(name);
    return v && *v ? v : fallback;
}
}  // namespace

bool OriginalExeLoaded() { return g_loaded; }

namespace {
const char kReservedVar[] = "HD2_ORIGINAL_RESERVED";
uint32_t ImageSize(const std::string &exe)
{
    FILE *f = std::fopen(exe.c_str(), "rb");
    if (!f)
        return 0;
    uint8_t head[0x2000] = {};
    const size_t got = std::fread(head, 1, sizeof head, f);
    std::fclose(f);
    uint32_t pe = 0, size = 0;
    if (got < 0x40)
        return 0;
    std::memcpy(&pe, head + 0x3C, 4);
    if (pe + 0x54 > got)
        return 0;
    std::memcpy(&size, head + pe + 0x50, 4);
    return size;
}
std::string ExePath() { return Env("HD2_ORIGINAL_EXE", "H:\\Other HD2 Files\\HD2_SabreSquadron_unpacked.exe"); }
}  // namespace

bool RunReservingOriginalBase(int &exitCode)
{
    if (std::getenv(kReservedVar))
        return false;                                   // the child: carry on
    const uint32_t size = ImageSize(ExePath());
    if (!size)
        return false;                                   // no executable: run without it
    char self[MAX_PATH];
    GetModuleFileNameA(nullptr, self, sizeof self);
    SetEnvironmentVariableA(kReservedVar, "1");
    HANDLE job = CreateJobObjectA(nullptr, nullptr);
    JOBOBJECT_EXTENDED_LIMIT_INFORMATION limits = {};
    limits.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
    SetInformationJobObject(job, JobObjectExtendedLimitInformation, &limits, sizeof limits);
    for (int attempt = 0; attempt < 32; ++attempt) {
        STARTUPINFOA si = {};
        si.cb = sizeof si;
        PROCESS_INFORMATION pi = {};
        std::string line = GetCommandLineA();
        if (!CreateProcessA(self, &line[0], nullptr, nullptr, TRUE, CREATE_SUSPENDED, nullptr, nullptr, &si, &pi))
            break;
        AssignProcessToJobObject(job, pi.hProcess);
        // Before the child starts (only its image, ntdll and the first thread's stack are there): hold the
        // original's range, released by LoadOriginalExe just before mapping it.
        if (!VirtualAllocEx(pi.hProcess, reinterpret_cast<void *>(0x400000), size, MEM_RESERVE, PAGE_NOACCESS)) {
            TerminateProcess(pi.hProcess, 1);
            WaitForSingleObject(pi.hProcess, INFINITE);
            CloseHandle(pi.hThread);
            CloseHandle(pi.hProcess);
            continue;                                   // its stack took the range: another layout
        }
        ResumeThread(pi.hThread);
        WaitForSingleObject(pi.hProcess, INFINITE);
        DWORD code = 1;
        GetExitCodeProcess(pi.hProcess, &code);
        CloseHandle(pi.hThread);
        CloseHandle(pi.hProcess);
        CloseHandle(job);
        exitCode = static_cast<int>(code);
        return true;
    }
    CloseHandle(job);
    SetEnvironmentVariableA(kReservedVar, nullptr);
    std::printf("  (could not start a copy with the original's range free: run without it)\n");
    return false;
}

namespace {
// HD2_FIRST_CHANCE=1: every suite's faults as they happen (an original's MSVC6 exception frame otherwise hides one:
// the suite ends with no crash report). The first 16, to stderr: code, EIP, the address read, the stack's top words.
// HD2_TRACE_AT=<hex address in the original>: from there on, single steps; a fault prints the last 64 (EIP, ESP).
uint32_t g_traceAt;
uint8_t g_traceByte;
struct S_Step {
    uint32_t eip, esp;
};
S_Step g_steps[64];
unsigned g_stepCount;
LONG CALLBACK FirstChanceFault(EXCEPTION_POINTERS *e)
{
    static int shown;
    const DWORD code = e->ExceptionRecord->ExceptionCode;
    CONTEXT *ctx = e->ContextRecord;
    if (g_traceAt && code == EXCEPTION_BREAKPOINT && ctx->Eip == g_traceAt) {
        *reinterpret_cast<uint8_t *>(g_traceAt) = g_traceByte;
        FlushInstructionCache(GetCurrentProcess(), reinterpret_cast<void *>(g_traceAt), 1);
        ctx->EFlags |= 0x100;
        return EXCEPTION_CONTINUE_EXECUTION;
    }
    if (g_traceAt && code == EXCEPTION_SINGLE_STEP) {
        g_steps[g_stepCount++ % 64] = {static_cast<uint32_t>(ctx->Eip), static_cast<uint32_t>(ctx->Esp)};
        ctx->EFlags |= 0x100;
        return EXCEPTION_CONTINUE_EXECUTION;
    }
    if (g_traceAt && g_stepCount && code == EXCEPTION_ACCESS_VIOLATION) {
        std::fprintf(stderr, "trace (%u steps), last:", g_stepCount);
        for (unsigned i = g_stepCount > 64 ? g_stepCount - 64 : 0; i < g_stepCount; ++i)
            std::fprintf(stderr, " %08x/%08x", g_steps[i % 64].eip, g_steps[i % 64].esp);
        std::fprintf(stderr, "\n");
    }
    if (code != 0x406D1388u && code != DBG_PRINTEXCEPTION_C && shown < 16) {   // (not thread names, OutputDebugString)
        ++shown;
        const CONTEXT *c = e->ContextRecord;
        const ULONG_PTR at = e->ExceptionRecord->NumberParameters > 1 ? e->ExceptionRecord->ExceptionInformation[1] : 0;
        std::fprintf(stderr, "first chance %08lx at %08lx (address %08lx); eax %08lx ebx %08lx ecx %08lx edx %08lx "
                     "esi %08lx edi %08lx ebp %08lx esp %08lx; stack:", static_cast<unsigned long>(code),
                     static_cast<unsigned long>(c->Eip), static_cast<unsigned long>(at), c->Eax, c->Ebx, c->Ecx,
                     c->Edx, c->Esi, c->Edi, c->Ebp, c->Esp);
        const uint32_t *sp = reinterpret_cast<const uint32_t *>(c->Esp);
        for (int i = 0; i < 12 && !IsBadReadPtr(sp + i, 4); ++i)
            std::fprintf(stderr, " %08x", sp[i]);
        // (Deeper: the words that look like return addresses, the original's code or this program's; this program's
        // shown as at its link base, 0x20000000, for addr2line: the relaunched copy is relocated.)
        const uint32_t self = static_cast<uint32_t>(reinterpret_cast<uintptr_t>(GetModuleHandleA(nullptr)));
        std::fprintf(stderr, "; code words:");
        int found = 0;
        for (int i = 0; i < 4096 && found < 24 && !IsBadReadPtr(sp + i, 4); ++i)
            if (sp[i] >= 0x401000u && sp[i] < 0x880000u && sp[i] % 16) {
                std::fprintf(stderr, " %08x", sp[i]);
                ++found;
            } else if (sp[i] >= self + 0x1000u && sp[i] < self + 0x400000u) {
                std::fprintf(stderr, " P%08x", sp[i] - self + 0x20000000u);
                ++found;
            }
        std::fprintf(stderr, "\n");
        std::fflush(stderr);
    }
    return EXCEPTION_CONTINUE_SEARCH;
}
}  // namespace

bool LoadOriginalExe()
{
    static bool tried;
    if (tried)
        return g_loaded;
    tried = true;
    if (std::getenv("HD2_FIRST_CHANCE"))
        AddVectoredExceptionHandler(1, FirstChanceFault);
    const std::string exe = ExePath();
    const std::string game = Env("HD2_GAME_DIR", "H:\\HD2_Unmodified");
    // The file's sections copied to their places at its base by hand (the loader maps files of its own while
    // loading one, into the range just freed): in the range RunReservingOriginalBase holds, else where free.
    std::vector<uint8_t> file;
    if (FILE *f = std::fopen(exe.c_str(), "rb")) {
        std::fseek(f, 0, SEEK_END);
        file.resize(static_cast<size_t>(std::ftell(f)));
        std::fseek(f, 0, SEEK_SET);
        if (std::fread(file.data(), 1, file.size(), f) != file.size())
            file.clear();
        std::fclose(f);
    }
    if (file.size() < 0x400) {
        std::printf("  (the original executable %s: not read)\n", exe.c_str());
        return false;
    }
    const auto *fileNt = reinterpret_cast<const IMAGE_NT_HEADERS32 *>(file.data() + reinterpret_cast<const IMAGE_DOS_HEADER *>(file.data())->e_lfanew);
    const uint32_t size = fileNt->OptionalHeader.SizeOfImage;
    if (fileNt->OptionalHeader.ImageBase != 0x400000) {
        std::printf("  (the original executable's base is not 0x400000: not used)\n");
        return false;
    }
    void *at = VirtualAlloc(reinterpret_cast<void *>(0x400000), size, std::getenv(kReservedVar) ? MEM_COMMIT : MEM_RESERVE | MEM_COMMIT,
                            PAGE_EXECUTE_READWRITE);
    if (at != reinterpret_cast<void *>(0x400000)) {
        MEMORY_BASIC_INFORMATION mbi = {};
        VirtualQuery(reinterpret_cast<void *>(0x400000), &mbi, sizeof mbi);
        std::printf("  (the original executable's range at 0x400000 is taken: not used; error %lu, state %lx type %lx size %lx, %s)\n",
                    GetLastError(), mbi.State, mbi.Type, static_cast<unsigned long>(mbi.RegionSize), std::getenv(kReservedVar) ? "held" : "not held");
        return false;
    }
    auto *base = static_cast<uint8_t *>(at);
    std::memcpy(base, file.data(), fileNt->OptionalHeader.SizeOfHeaders);
    const auto *sections = IMAGE_FIRST_SECTION(fileNt);
    for (int i = 0; i < fileNt->FileHeader.NumberOfSections; ++i) {
        const IMAGE_SECTION_HEADER &sec = sections[i];
        const uint32_t bytes = std::min(sec.SizeOfRawData, sec.Misc.VirtualSize ? sec.Misc.VirtualSize : sec.SizeOfRawData);
        if (sec.PointerToRawData + bytes <= file.size() && sec.VirtualAddress + bytes <= size)
            std::memcpy(base + sec.VirtualAddress, file.data() + sec.PointerToRawData, bytes);
    }
    // The game's DLLs (LS3DF.dll and what it needs) from its folder.
    SetDllDirectoryA(game.c_str());
    const unsigned int control = _controlfp(0, 0);   // (the DLLs reset the FPU: put the caller's precision back)
    // Resolve the imports (by name or ordinal) into its import address tables.
    const auto *dos = reinterpret_cast<const IMAGE_DOS_HEADER *>(base);
    const auto *nt = reinterpret_cast<const IMAGE_NT_HEADERS32 *>(base + dos->e_lfanew);
    const IMAGE_DATA_DIRECTORY &dir = nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT];
    int missing = 0;
    for (auto *imp = reinterpret_cast<const IMAGE_IMPORT_DESCRIPTOR *>(base + dir.VirtualAddress); imp->Name; ++imp) {
        const char *dll = reinterpret_cast<const char *>(base + imp->Name);
        HMODULE module = LoadLibraryA(dll);
        if (!module) {
            std::string path = game + "\\";
            path.append(dll, strnlen(dll, MAX_PATH));
            module = LoadLibraryA(path.c_str());
        }
        auto *thunk = reinterpret_cast<IMAGE_THUNK_DATA32 *>(base + imp->FirstThunk);
        const auto *names = reinterpret_cast<const IMAGE_THUNK_DATA32 *>(base + (imp->OriginalFirstThunk ? imp->OriginalFirstThunk : imp->FirstThunk));
        for (; names->u1.AddressOfData; ++thunk, ++names) {
            FARPROC proc = nullptr;
            if (module) {
                if (names->u1.Ordinal & IMAGE_ORDINAL_FLAG32)
                    proc = GetProcAddress(module, reinterpret_cast<LPCSTR>(static_cast<uintptr_t>(names->u1.Ordinal & 0xFFFF)));
                else
                    proc = GetProcAddress(module, reinterpret_cast<const IMAGE_IMPORT_BY_NAME *>(base + names->u1.AddressOfData)->Name);
            }
            if (!proc)
                ++missing;
            thunk->u1.Function = static_cast<DWORD>(reinterpret_cast<uintptr_t>(proc));
        }
    }
    if (missing)
        std::printf("  (the original executable: %d imports not resolved; functions using them cannot be called)\n", missing);
    _controlfp(control, 0x000B031Fu);                      // (_MCW_PC | _MCW_RC | _MCW_EM)
#ifdef HD2_DEDICATED
    // The server review's mode: the server's original reads stack slots nothing writes (its cursor functions are
    // inline and write nothing, cursor.h); where the port cannot know the value, the original is pinned to the one the
    // port uses. (Addresses without leading zeros: ds_translate.py rewrites 0x00...... literals.)
    struct S_Pin {
        uint32_t at;
        uint8_t was[4], now[4];
    };
    std::memset(base + (kAbsentDataFirst - 0x400000u), 0, kAbsentDataEnd - kAbsentDataFirst);
    static const S_Pin kPins[] = {
        // C_ScrollBar::StepToCursor: a wide bar's position.x, FLD [ESP+0x10] -> FLD ST(1) (the bound's min.x); NOP.
        {0x69E606u, {0xD9, 0x44, 0x24, 0x10}, {0xD9, 0xC1, 0x66, 0x90}},
    };
    for (const S_Pin &pin : kPins)
        if (std::memcmp(base + (pin.at - 0x400000u), pin.was, 4) == 0)
            std::memcpy(base + (pin.at - 0x400000u), pin.now, 4);
        else
            std::printf("  (the server pin at %08x: other bytes there, not applied)\n", pin.at);
#endif
    if (const char *t = std::getenv("HD2_TRACE_AT")) {
        g_traceAt = static_cast<uint32_t>(std::strtoul(t, nullptr, 16));
        g_traceByte = base[g_traceAt - 0x400000u];
        base[g_traceAt - 0x400000u] = 0xCC;
        if (!std::getenv("HD2_FIRST_CHANCE"))
            AddVectoredExceptionHandler(1, FirstChanceFault);
    }
    g_loaded = true;
    return true;
}

// The first five bytes of each function entry patched (RestoreOriginal puts them back).
struct S_SavedEntry {
    uint32_t at;
    uint8_t bytes[5];
};
static std::vector<S_SavedEntry> g_savedEntries;

void RedirectOriginal(uint32_t at, const void *to)
{
    if (at < kAbsentLimit)
        return;     // (the server review's mode: a client function the server does not have; nothing calls it)
    uint8_t *p = OriginalAt<uint8_t *>(at);
    if (p[0] == 0xFF && p[1] == 0x25) {
        uint32_t slot;
        std::memcpy(&slot, p + 2, 4);
        *OriginalAt<const void **>(slot) = to;
        return;
    }
    if (std::none_of(g_savedEntries.begin(), g_savedEntries.end(), [at](const S_SavedEntry &e) { return e.at == at; })) {
        S_SavedEntry e{at, {}};
        std::memcpy(e.bytes, p, 5);
        g_savedEntries.push_back(e);
    }
    const int32_t rel = static_cast<int32_t>(reinterpret_cast<uintptr_t>(to) - (reinterpret_cast<uintptr_t>(p) + 5));
    p[0] = 0xE9;
    std::memcpy(p + 1, &rel, 4);
}

bool RestoreOriginal(uint32_t at)
{
    if (at < kAbsentLimit)
        return true;
    for (const S_SavedEntry &e : g_savedEntries)
        if (e.at == at) {
            std::memcpy(OriginalAt<uint8_t *>(at), e.bytes, 5);
            return true;
        }
    return false;
}

#else  // !(_WIN32 && !_WIN64)

// The original is a 32-bit Windows executable: it can only be mapped into a 32-bit Windows process. Elsewhere (a
// 64-bit or POSIX build) it is never available, and the tests skip their comparisons with it as they do on Windows
// without HD2_ORIGINAL_EXE.
#include <cstdio>

bool OriginalExeLoaded() { return false; }
bool RunReservingOriginalBase(int &) { return false; }
bool LoadOriginalExe()
{
    static bool said;
    if (!said) {
        said = true;
        std::printf("  (the original executable: not available in a 64-bit or non-Windows build)\n");
    }
    return false;
}
void RedirectOriginal(uint32_t, const void *) {}
bool RestoreOriginal(uint32_t) { return false; }

#endif  // _WIN32 && !_WIN64
