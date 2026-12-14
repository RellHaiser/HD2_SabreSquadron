// Which functions of the original LS3DF.dll a program runs: starts it under the Win32 debug API, and when the original
// (a module named LS3DF.dll built by linker 6, MSVC 6) loads, puts a one-shot INT3 on every function entry listed in
// FUNCS. Each hit restores the byte and records the entry. At the end the hit entries (RVAs, hex) are merged into OUT:
// the entries already there are kept, so several runs accumulate. The port's own LS3DF.dll (a modern linker) is left
// alone.
//
// Used by the LS3DF review (_re/LS3DF_REVIEW.md) on the differential tests in ls3df/tests: an original function no test
// reaches has never been compared with the port. %LS3D_COV_MODULE% names another module than LS3DF.dll (LS3DRF.dll for
// the LS3DRF review, _re/LS3DRF_REVIEW.md).
//
// Build: cl /nologo /EHsc /W3 /O2 ls3df_cov.cpp  (x86: the tests are 32 bits)
// Usage: ls3df_cov FUNCS OUT <exe> [arguments]
//   FUNCS  one function entry per line, an RVA or an address in the original's image (0x10000000), hex
//   OUT    the hit entries, one RVA per line (read first if it exists, then rewritten)
// The program's exit code is passed on.
#include <windows.h>

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <set>
#include <string>

static int LinkerVersionOfFile(HANDLE file)
{
    if (!file)
        return -1;
    char path[MAX_PATH * 2];
    if (!GetFinalPathNameByHandleA(file, path, sizeof path, 0))
        return -1;
    FILE *f = std::fopen(path, "rb");
    if (!f)
        return -1;
    int version = -1;
    IMAGE_DOS_HEADER dos = {};
    IMAGE_NT_HEADERS32 nt = {};
    if (std::fread(&dos, sizeof dos, 1, f) == 1 && dos.e_magic == IMAGE_DOS_SIGNATURE &&
        !std::fseek(f, dos.e_lfanew, SEEK_SET) && std::fread(&nt, sizeof nt, 1, f) == 1 &&
        nt.Signature == IMAGE_NT_SIGNATURE)
        version = nt.OptionalHeader.MajorLinkerVersion;
    std::fclose(f);
    return version;
}

static std::string BaseName(HANDLE file)
{
    char path[MAX_PATH * 2];
    if (!file || !GetFinalPathNameByHandleA(file, path, sizeof path, 0))
        return "";
    const char *slash = std::strrchr(path, '\\');
    return slash ? slash + 1 : path;
}

int main(int argc, char **argv)
{
    if (argc < 4) {
        std::fprintf(stderr, "usage: ls3df_cov FUNCS OUT <exe> [arguments]\n");
        return 2;
    }
    std::set<DWORD> entries, hits;
    if (FILE *f = std::fopen(argv[1], "r")) {
        char line[128];
        while (std::fgets(line, sizeof line, f)) {
            DWORD a = std::strtoul(line, nullptr, 16);
            if (a >= 0x10000000)
                a -= 0x10000000;
            if (a)
                entries.insert(a);
        }
        std::fclose(f);
    }
    if (FILE *f = std::fopen(argv[2], "r")) {
        char line[128];
        while (std::fgets(line, sizeof line, f))
            if (DWORD a = std::strtoul(line, nullptr, 16))
                hits.insert(a);
        std::fclose(f);
    }
    const size_t before = hits.size();

    std::string command;
    for (int i = 3; i < argc; ++i) {
        if (i > 3)
            command += ' ';
        command += '"';
        command += argv[i];
        command += '"';
    }
    STARTUPINFOA si = {sizeof si};
    PROCESS_INFORMATION pi = {};
    if (!CreateProcessA(nullptr, &command[0], nullptr, nullptr, FALSE, DEBUG_ONLY_THIS_PROCESS, nullptr, nullptr, &si,
                        &pi)) {
        std::fprintf(stderr, "cannot start %s (%lu)\n", argv[3], GetLastError());
        return 2;
    }
    HANDLE process = pi.hProcess;
    std::map<DWORD, BYTE> armed;  // address -> the byte the INT3 replaced
    DWORD base = 0;
    DWORD exitCode = 0;
    bool done = false;
    while (!done) {
        DEBUG_EVENT ev;
        if (!WaitForDebugEvent(&ev, INFINITE))
            break;
        DWORD status = DBG_CONTINUE;
        switch (ev.dwDebugEventCode) {
        case CREATE_PROCESS_DEBUG_EVENT:
            if (ev.u.CreateProcessInfo.hFile)
                CloseHandle(ev.u.CreateProcessInfo.hFile);
            break;
        case LOAD_DLL_DEBUG_EVENT: {
            HANDLE file = ev.u.LoadDll.hFile;
            const char *module = std::getenv("LS3D_COV_MODULE");
            if (!base && _stricmp(BaseName(file).c_str(), module && *module ? module : "LS3DF.dll") == 0 &&
                LinkerVersionOfFile(file) == 6) {
                base = reinterpret_cast<DWORD>(ev.u.LoadDll.lpBaseOfDll);
                for (DWORD rva : entries) {
                    if (hits.count(rva))
                        continue;  // already known: no need to stop there again
                    const DWORD a = base + rva;
                    BYTE old = 0, cc = 0xCC;
                    SIZE_T n = 0;
                    if (ReadProcessMemory(process, reinterpret_cast<void *>(a), &old, 1, &n) && n == 1 &&
                        WriteProcessMemory(process, reinterpret_cast<void *>(a), &cc, 1, &n) && n == 1)
                        armed[a] = old;
                }
                FlushInstructionCache(process, nullptr, 0);
                std::fprintf(stderr, "ls3df_cov: original at 0x%08lx, %zu entries armed\n", base, armed.size());
            }
            if (file)
                CloseHandle(file);
            break;
        }
        case UNLOAD_DLL_DEBUG_EVENT:
            if (base && reinterpret_cast<DWORD>(ev.u.UnloadDll.lpBaseOfDll) == base) {
                armed.clear();
                base = 0;
            }
            break;
        case EXCEPTION_DEBUG_EVENT: {
            const EXCEPTION_RECORD &er = ev.u.Exception.ExceptionRecord;
            const DWORD a = reinterpret_cast<DWORD>(er.ExceptionAddress);
            if (er.ExceptionCode == EXCEPTION_BREAKPOINT) {
                auto it = armed.find(a);
                if (it != armed.end()) {
                    SIZE_T n = 0;
                    WriteProcessMemory(process, reinterpret_cast<void *>(a), &it->second, 1, &n);
                    FlushInstructionCache(process, reinterpret_cast<void *>(a), 1);
                    armed.erase(it);
                    hits.insert(a - base);
                    if (HANDLE thread = OpenThread(THREAD_GET_CONTEXT | THREAD_SET_CONTEXT, FALSE, ev.dwThreadId)) {
                        CONTEXT c = {};
                        c.ContextFlags = CONTEXT_CONTROL;
                        GetThreadContext(thread, &c);
                        c.Eip = a;
                        SetThreadContext(thread, &c);
                        CloseHandle(thread);
                    }
                }
                // Otherwise the loader's breakpoint or the program's own: continue past it.
            } else {
                status = DBG_EXCEPTION_NOT_HANDLED;
            }
            break;
        }
        case EXIT_PROCESS_DEBUG_EVENT:
            exitCode = ev.u.ExitProcess.dwExitCode;
            done = true;
            break;
        default:
            break;
        }
        ContinueDebugEvent(ev.dwProcessId, ev.dwThreadId, status);
    }
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);

    if (FILE *f = std::fopen(argv[2], "w")) {
        for (DWORD rva : hits)
            std::fprintf(f, "%lx\n", rva);
        std::fclose(f);
    }
    std::fprintf(stderr, "ls3df_cov: %zu entries hit (%zu new), exit code %lu\n", hits.size(), hits.size() - before,
                 exitCode);
    return static_cast<int>(exitCode);
}
