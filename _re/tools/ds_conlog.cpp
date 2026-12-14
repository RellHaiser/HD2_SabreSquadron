// Runs a dedicated server (the original or the port) under the Win32 debug API and logs every line its console gets:
// a breakpoint on C_Console::AddLine (thiscall, the text the one stack argument) reads the text, then steps over the
// original byte and puts the breakpoint back. The console is a GDI window (no text to read from outside), so this is how
// phase 3 of the server review compares the two servers' output.
//
// Build: cl /nologo /EHsc /W3 ds_conlog.cpp user32.lib  (x86: the servers are 32 bits)
// Usage: ds_conlog --rva HEX --log FILE [--timeout SECONDS] [--input FILE] [--cwd DIR] <exe> [arguments]
//   --rva      AddLine's offset from the exe's load address (original DS: 0x3a5570; the port: from HD2DS_Port.map)
//   --timeout  then the console window gets WM_CLOSE (the server's own way to end), and after 10 s more a kill
//   --input    a file of "SECONDS command" lines: each command is typed into the console (WM_CHAR, Enter) at that time
//   --int 1    the breakpoint's function takes numbers, not a text: logs "int <first four stack arguments> from <return
//              address>"
//              (any function at --rva; its calling convention's first stack argument)
// Log lines: "<milliseconds since start> <text>"; the process's end and any second-chance exception are logged too.
// The port's AddLine is inlined into SubmitInputLine, so its echo of a typed command is not seen (ds_conlog_compare.py
// skips the original's); a line two threads add at once can be missed while the breakpoint is lifted for its step.
// Run the port under the original's file name (HD2DS_SabreSquadron.exe in its own game folder): DirectPlay's per-exe
// IPAddressFamilySettings (HKLM\SOFTWARE\WOW6432Node\Microsoft\DirectPlay8) then bind both to the same address.
#define _CRT_SECURE_NO_WARNINGS
#include <windows.h>

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

static FILE *g_log;
static HANDLE g_process;
static DWORD g_pid;
static DWORD g_start;

static void Log(const char *format, ...)
{
    va_list args;
    va_start(args, format);
    std::fprintf(g_log, "%lu ", GetTickCount() - g_start);
    std::vfprintf(g_log, format, args);
    std::fputc('\n', g_log);
    std::fflush(g_log);
    va_end(args);
}

struct S_Typed {
    DWORD at;                                            // ms after the start
    std::string text;
    bool done;
};

static BOOL CALLBACK FindConsole(HWND window, LPARAM out)
{
    DWORD pid = 0;
    GetWindowThreadProcessId(window, &pid);
    char name[64] = {};
    GetClassNameA(window, name, sizeof name);
    if (pid == g_pid && std::strcmp(name, "WndConsole") == 0) {
        *reinterpret_cast<HWND *>(out) = window;
        return FALSE;
    }
    return TRUE;
}

static HWND ConsoleWindow()
{
    HWND window = nullptr;
    EnumWindows(FindConsole, reinterpret_cast<LPARAM>(&window));
    return window;
}

int main(int argc, char **argv)
{
    DWORD rva = 0;
    const char *logName = nullptr, *inputName = nullptr, *cwd = nullptr;
    int timeout = 60;
    bool asInt = false;
    int i = 1;
    for (; i < argc && argv[i][0] == '-' && argv[i][1] == '-'; i += 2) {
        if (i + 1 >= argc)
            break;
        if (!std::strcmp(argv[i], "--rva"))
            rva = std::strtoul(argv[i + 1], nullptr, 16);
        else if (!std::strcmp(argv[i], "--log"))
            logName = argv[i + 1];
        else if (!std::strcmp(argv[i], "--timeout"))
            timeout = std::atoi(argv[i + 1]);
        else if (!std::strcmp(argv[i], "--input"))
            inputName = argv[i + 1];
        else if (!std::strcmp(argv[i], "--cwd"))
            cwd = argv[i + 1];
        else if (!std::strcmp(argv[i], "--int"))
            asInt = std::atoi(argv[i + 1]) != 0;
    }
    if (i >= argc || !rva || !logName) {
        std::fprintf(stderr, "usage: ds_conlog --rva HEX --log FILE [--timeout S] [--input FILE] [--cwd DIR] [--int 1] exe [args]\n");
        return 2;
    }
    g_log = std::fopen(logName, "w");
    if (!g_log)
        return 2;
    std::vector<S_Typed> typed;
    if (inputName) {
        FILE *in = std::fopen(inputName, "r");
        char line[512];
        while (in && std::fgets(line, sizeof line, in)) {
            char *end = nullptr;
            const double seconds = std::strtod(line, &end);
            if (end == line)
                continue;
            while (*end == ' ')
                ++end;
            std::string text(end);
            while (!text.empty() && (text.back() == '\n' || text.back() == '\r'))
                text.pop_back();
            typed.push_back({static_cast<DWORD>(seconds * 1000), text, false});
        }
        if (in)
            std::fclose(in);
    }
    std::string command = "\"" + std::string(argv[i]) + "\"";
    for (int j = i + 1; j < argc; ++j)
        command += " " + std::string(argv[j]);
    STARTUPINFOA startup = {sizeof startup};
    PROCESS_INFORMATION info = {};
    std::vector<char> line(command.begin(), command.end());
    line.push_back(0);
    if (!CreateProcessA(nullptr, line.data(), nullptr, nullptr, FALSE, DEBUG_ONLY_THIS_PROCESS, nullptr, cwd, &startup, &info)) {
        std::fprintf(stderr, "CreateProcess failed: %lu\n", GetLastError());
        return 2;
    }
    g_process = info.hProcess;
    g_pid = info.dwProcessId;
    g_start = GetTickCount();
    Log("(start) %s", command.c_str());

    DWORD breakAt = 0;
    BYTE saved = 0;
    bool closing = false;
    DWORD closedAt = 0;
    int exitCode = -1;
    for (;;) {
        DEBUG_EVENT event = {};
        const DWORD now = GetTickCount() - g_start;
        if (!WaitForDebugEvent(&event, 100)) {
            for (S_Typed &t : typed) {
                if (!t.done && now >= t.at) {
                    t.done = true;
                    if (HWND window = ConsoleWindow()) {
                        Log("(typed) %s", t.text.c_str());
                        for (char c : t.text)
                            PostMessageA(window, WM_CHAR, static_cast<unsigned char>(c), 0);
                        PostMessageA(window, WM_CHAR, '\r', 0);
                    } else {
                        Log("(no console window for) %s", t.text.c_str());
                    }
                }
            }
            if (!closing && now >= static_cast<DWORD>(timeout) * 1000) {
                closing = true;
                closedAt = now;
                HWND window = ConsoleWindow();
                Log("(timeout) WM_CLOSE to %p", static_cast<void *>(window));
                if (window)
                    PostMessageA(window, WM_CLOSE, 0, 0);
            }
            if (closing && now >= closedAt + 10000) {
                Log("(killed)");
                TerminateProcess(g_process, 99);
                closedAt = 0xFFFFFFFF - 20000;
            }
            continue;
        }
        DWORD status = DBG_CONTINUE;
        switch (event.dwDebugEventCode) {
        case CREATE_PROCESS_DEBUG_EVENT: {
            breakAt = static_cast<DWORD>(reinterpret_cast<size_t>(event.u.CreateProcessInfo.lpBaseOfImage)) + rva;
            const BYTE cc = 0xCC;
            SIZE_T n = 0;
            ReadProcessMemory(g_process, reinterpret_cast<void *>(static_cast<size_t>(breakAt)), &saved, 1, &n);
            WriteProcessMemory(g_process, reinterpret_cast<void *>(static_cast<size_t>(breakAt)), &cc, 1, &n);
            FlushInstructionCache(g_process, nullptr, 0);
            Log("(breakpoint) %08lx (byte %02x)", breakAt, saved);
            if (event.u.CreateProcessInfo.hFile)
                CloseHandle(event.u.CreateProcessInfo.hFile);
            break;
        }
        case LOAD_DLL_DEBUG_EVENT:
            if (event.u.LoadDll.hFile)
                CloseHandle(event.u.LoadDll.hFile);
            break;
        case EXCEPTION_DEBUG_EVENT: {
            const EXCEPTION_RECORD &record = event.u.Exception.ExceptionRecord;
            const DWORD where = static_cast<DWORD>(reinterpret_cast<size_t>(record.ExceptionAddress));
            HANDLE thread = OpenThread(THREAD_GET_CONTEXT | THREAD_SET_CONTEXT, FALSE, event.dwThreadId);
            if (record.ExceptionCode == EXCEPTION_BREAKPOINT && where == breakAt && thread) {
                CONTEXT context = {};
                context.ContextFlags = CONTEXT_CONTROL;
                GetThreadContext(thread, &context);
                DWORD argument = 0;
                SIZE_T n = 0;
                ReadProcessMemory(g_process, reinterpret_cast<void *>(static_cast<size_t>(context.Esp + 4)), &argument, 4, &n);
                char text[1024] = {};
                for (int k = 0; !asInt && k < 1023; ++k) {
                    if (!ReadProcessMemory(g_process, reinterpret_cast<void *>(static_cast<size_t>(argument + k)), &text[k], 1, &n) || !text[k])
                        break;
                }
                if (asInt) {
                    DWORD stack[5] = {};
                    ReadProcessMemory(g_process, reinterpret_cast<void *>(static_cast<size_t>(context.Esp)), stack, sizeof stack, &n);
                    Log("int %ld %ld %ld %ld from %08lx", static_cast<long>(stack[1]), static_cast<long>(stack[2]),
                        static_cast<long>(stack[3]), static_cast<long>(stack[4]), stack[0]);
                } else {
                    Log("%s", text);
                }
                WriteProcessMemory(g_process, reinterpret_cast<void *>(static_cast<size_t>(breakAt)), &saved, 1, &n);
                FlushInstructionCache(g_process, nullptr, 0);
                context.Eip = breakAt;
                context.EFlags |= 0x100;                 // one step, then the breakpoint goes back
                SetThreadContext(thread, &context);
            } else if (record.ExceptionCode == EXCEPTION_SINGLE_STEP) {
                const BYTE cc = 0xCC;
                SIZE_T n = 0;
                WriteProcessMemory(g_process, reinterpret_cast<void *>(static_cast<size_t>(breakAt)), &cc, 1, &n);
                FlushInstructionCache(g_process, nullptr, 0);
            } else if (record.ExceptionCode == EXCEPTION_BREAKPOINT) {
                // the loader's breakpoint
            } else {
                if (!event.u.Exception.dwFirstChance)
                    Log("(second-chance exception) %08lx at %08lx", record.ExceptionCode, where);
                status = DBG_EXCEPTION_NOT_HANDLED;
            }
            if (thread)
                CloseHandle(thread);
            break;
        }
        case EXIT_PROCESS_DEBUG_EVENT:
            exitCode = static_cast<int>(event.u.ExitProcess.dwExitCode);
            Log("(exit) %d", exitCode);
            ContinueDebugEvent(event.dwProcessId, event.dwThreadId, DBG_CONTINUE);
            std::fclose(g_log);
            return 0;
        default:
            break;
        }
        ContinueDebugEvent(event.dwProcessId, event.dwThreadId, status);
    }
}
