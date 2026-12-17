// The Win32 functions the game calls, on every platform.
//
// On Windows they are <windows.h>'s: the reference build is unchanged. (<mmsystem.h>, which renames
// PlaySound and others, stays in the files that included it, as `#if !LS3D_POSIX`.) Elsewhere
// ls3d/win_types.h gives the types, and this header implements the functions the game's portable
// code calls with the C++ library and POSIX: clocks, sleeping, debug output, critical sections,
// threads and events, the last error, the executable's path, INI integers, message boxes (written to
// standard error, answered with the default button, as the dedicated server's), the code pages'
// conversions (UTF-8; Windows-1252 for the ANSI page), the registry (common/registry.h: the settings store, a file, which
// a 64-bit Windows build uses too). Windows-only
// parts of the game (the window, DirectPlay, the firewall, the crash reporter's dbghelp) stay behind
// `#if !LS3D_POSIX` in their own files instead.
//
// The game's paths keep Windows' backslashes (ci_path::Resolve turns them into the file system's
// names): GetModuleFileNameA gives the executable's path with backslashes too.
#pragma once

#include <cstdint>

#include "ls3d/win_types.h"

#if !LS3D_POSIX
#include <windows.h>
#if LS3D_PORTABLE
// A 64-bit build keeps its settings in the settings store too, as the portable builds do: common/registry.h sends the
// game's registry calls there (its first run imports the registry's values, from the 32-bit view where the installer
// and setup.exe write them). The 32-bit reference build calls the registry itself.
#include "common/registry.h"
#endif
#else
#include <cerrno>
#include <chrono>
#include <condition_variable>
#include <cstdio>
#include <cstring>
#include <cwchar>
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <thread>

#if defined(__APPLE__)
#include <crt_externs.h>
#include <mach-o/dyld.h>
#elif defined(__FreeBSD__)
#include <sys/sysctl.h>
#include <sys/types.h>
#endif
#if !defined(_WIN32)
#include <unistd.h>
#else
#include <direct.h>   // (MinGW, for LS3D_FORCE_POSIX checks: chdir)
#endif

#include "common/ci_path.h"
#include "../../ls3df/src/platform/module.h"   // IniInt (GetPrivateProfileIntA's rules)

// Windows' message and drawing handle types, for declarations the portable code keeps (a console
// widget's Draw, the window procedures): nothing creates such a handle here.
typedef intptr_t LONG_PTR;
typedef uintptr_t UINT_PTR;
typedef intptr_t INT_PTR;
typedef intptr_t LRESULT;
typedef uintptr_t WPARAM;
typedef intptr_t LPARAM;
typedef wchar_t WCHAR;
typedef struct HDC__ *HDC;
typedef struct HFONT__ *HFONT;
typedef struct HBITMAP__ *HBITMAP;
typedef void *HGDIOBJ;

namespace win_shim {
// The clocks' common start (the first call), as Windows' count from the system's start.
inline std::chrono::steady_clock::time_point Start()
{
    static const std::chrono::steady_clock::time_point start = std::chrono::steady_clock::now();
    return start;
}
inline uint64_t Milliseconds()
{
    return static_cast<uint64_t>(
        std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - Start()).count());
}
}  // namespace win_shim

namespace win_shim {
// Milliseconds since the system's start, as Windows' tick count (the steady clock's epoch: CLOCK_MONOTONIC's, the
// boot, on Linux). Not from the process's start: the game takes a 0 time stamp as long ago (GameSpy's first heartbeat
// and keep-alive, a player's activity) and a stamp ahead of now as the count having wrapped.
inline uint64_t TickMilliseconds()
{
    return static_cast<uint64_t>(
        std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count());
}
}  // namespace win_shim

// Milliseconds, wrapping at 2^32 as Windows' do.
inline DWORD timeGetTime() { return static_cast<DWORD>(win_shim::TickMilliseconds()); }
inline DWORD GetTickCount() { return static_cast<DWORD>(win_shim::TickMilliseconds()); }
inline void Sleep(DWORD milliseconds) { std::this_thread::sleep_for(std::chrono::milliseconds(milliseconds)); }

// The performance counter: nanoseconds.
inline BOOL QueryPerformanceFrequency(LARGE_INTEGER *frequency)
{
    frequency->QuadPart = 1000000000;
    return TRUE;
}
inline BOOL QueryPerformanceCounter(LARGE_INTEGER *count)
{
    count->QuadPart = static_cast<int64_t>(
        std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now() - win_shim::Start()).count());
    return TRUE;
}

// The debugger's output: standard error.
inline void OutputDebugStringA(const char *text) { std::fputs(text, stderr); }

inline DWORD GetCurrentThreadId() { return static_cast<DWORD>(std::hash<std::thread::id>()(std::this_thread::get_id())); }

// A critical section: a recursive mutex (Windows' are recursive too), made by InitializeCriticalSection.
typedef struct _RTL_CRITICAL_SECTION {
    std::recursive_mutex *mutex;
} CRITICAL_SECTION, *LPCRITICAL_SECTION;
inline void InitializeCriticalSection(CRITICAL_SECTION *section) { section->mutex = new std::recursive_mutex; }
inline void DeleteCriticalSection(CRITICAL_SECTION *section)
{
    delete section->mutex;
    section->mutex = nullptr;
}
inline void EnterCriticalSection(CRITICAL_SECTION *section) { section->mutex->lock(); }
inline void LeaveCriticalSection(CRITICAL_SECTION *section) { section->mutex->unlock(); }

// ---------------------------------------------------------------- the last error

#define ERROR_SUCCESS 0L
#define ERROR_FILE_NOT_FOUND 2L
#define ERROR_PATH_NOT_FOUND 3L
#define ERROR_ACCESS_DENIED 5L
#define ERROR_ALREADY_EXISTS 183L

// errno as Windows' codes, for those the game tests; any other errno as it is.
inline DWORD GetLastError()
{
    switch (errno) {
    case 0: return ERROR_SUCCESS;
    case ENOENT: return ERROR_FILE_NOT_FOUND;
    case ENOTDIR: return ERROR_PATH_NOT_FOUND;
    case EACCES:
    case EPERM: return ERROR_ACCESS_DENIED;
    case EEXIST:
    case ENOTEMPTY: return ERROR_ALREADY_EXISTS;
    default: return static_cast<DWORD>(errno);
    }
}

// ---------------------------------------------------------------- threads and events

#define INFINITE 0xFFFFFFFFu
#define WAIT_OBJECT_0 0u
#define WAIT_TIMEOUT 258u
#define WAIT_FAILED 0xFFFFFFFFu
#define INVALID_HANDLE_VALUE (reinterpret_cast<HANDLE>(static_cast<intptr_t>(-1)))
#define THREAD_PRIORITY_IDLE (-15)
#define THREAD_PRIORITY_LOWEST (-2)
#define THREAD_PRIORITY_BELOW_NORMAL (-1)
#define THREAD_PRIORITY_ABOVE_NORMAL 1
#define THREAD_PRIORITY_HIGHEST 2
#define THREAD_PRIORITY_TIME_CRITICAL 15

typedef DWORD(WINAPI *LPTHREAD_START_ROUTINE)(LPVOID);

namespace win_shim {
// What a HANDLE points to: something to wait for.
struct Object {
    virtual ~Object() = default;
    virtual bool Wait(DWORD milliseconds) = 0;
};

struct Event final : Object {
    std::mutex mutex;
    std::condition_variable changed;
    bool manualReset;
    bool signalled;
    Event(bool manual, bool initial) : manualReset(manual), signalled(initial) {}
    bool Wait(DWORD milliseconds) override
    {
        std::unique_lock<std::mutex> lock(mutex);
        auto ready = [this] { return signalled; };
        if (milliseconds == INFINITE)
            changed.wait(lock, ready);
        else if (!changed.wait_for(lock, std::chrono::milliseconds(milliseconds), ready))
            return false;
        if (!manualReset)
            signalled = false;
        return true;
    }
    void Set(bool on)
    {
        {
            std::lock_guard<std::mutex> lock(mutex);
            signalled = on;
        }
        if (on)
            changed.notify_all();
    }
};

// A thread: signalled once its function returned. Closing its handle lets it run on, as Windows' does.
struct Thread final : Object {
    std::shared_ptr<Event> done = std::make_shared<Event>(true, false);
    std::thread thread;
    bool Wait(DWORD milliseconds) override { return done->Wait(milliseconds); }
    ~Thread() override
    {
        if (thread.joinable())
            thread.detach();
    }
};

// GetCurrentThread's pseudo handle (Windows' value): nothing to wait for or close.
inline HANDLE CurrentThread() { return reinterpret_cast<HANDLE>(static_cast<intptr_t>(-2)); }
inline Object *ObjectOf(HANDLE handle)
{
    return handle && handle != INVALID_HANDLE_VALUE && handle != CurrentThread() ? static_cast<Object *>(handle)
                                                                                  : nullptr;
}
}  // namespace win_shim

inline HANDLE CreateEventA(void *, BOOL manualReset, BOOL initialState, const char *)
{
    return static_cast<win_shim::Object *>(new win_shim::Event(manualReset != FALSE, initialState != FALSE));
}
inline BOOL SetEvent(HANDLE handle)
{
    auto *event = dynamic_cast<win_shim::Event *>(win_shim::ObjectOf(handle));
    if (!event)
        return FALSE;
    event->Set(true);
    return TRUE;
}
inline BOOL ResetEvent(HANDLE handle)
{
    auto *event = dynamic_cast<win_shim::Event *>(win_shim::ObjectOf(handle));
    if (!event)
        return FALSE;
    event->Set(false);
    return TRUE;
}

// The stack size and the creation flags are not used (no thread is created suspended).
inline HANDLE CreateThread(void *, size_t, LPTHREAD_START_ROUTINE start, LPVOID parameter, DWORD, DWORD *threadId)
{
    auto *thread = new win_shim::Thread;
    std::shared_ptr<win_shim::Event> done = thread->done;
    thread->thread = std::thread([start, parameter, done] {
        start(parameter);
        done->Set(true);
    });
    if (threadId)
        *threadId = static_cast<DWORD>(std::hash<std::thread::id>()(thread->thread.get_id()));
    return static_cast<win_shim::Object *>(thread);
}

inline DWORD WaitForSingleObject(HANDLE handle, DWORD milliseconds)
{
    win_shim::Object *object = win_shim::ObjectOf(handle);
    if (!object)
        return WAIT_FAILED;
    return object->Wait(milliseconds) ? WAIT_OBJECT_0 : WAIT_TIMEOUT;
}

inline BOOL CloseHandle(HANDLE handle)
{
    if (handle == win_shim::CurrentThread())
        return TRUE;
    win_shim::Object *object = win_shim::ObjectOf(handle);
    if (!object)
        return FALSE;
    delete object;
    return TRUE;
}

inline HANDLE GetCurrentThread() { return win_shim::CurrentThread(); }
// Threads' priorities are the system's to give here: the request is accepted and changes nothing.
inline BOOL SetThreadPriority(HANDLE, int) { return TRUE; }

// ---------------------------------------------------------------- the executable and its INI files

// The executable's path (hModule must be null: the game asks for nothing else), with backslashes; the
// length written, or 0. (A LS3D_FORCE_POSIX check build on Windows asks the C library: _pgmptr.)
inline DWORD GetModuleFileNameA(HMODULE module, char *path, DWORD size)
{
    if (module || !size)
        return 0;
    std::string found;
#if defined(__APPLE__)
    uint32_t length = 0;
    _NSGetExecutablePath(nullptr, &length);
    found.resize(length);
    if (_NSGetExecutablePath(&found[0], &length) != 0)
        return 0;
    found.resize(std::strlen(found.c_str()));
#elif defined(__FreeBSD__)
    int mib[4] = {CTL_KERN, KERN_PROC, KERN_PROC_PATHNAME, -1};
    char buffer[1024];
    size_t length = sizeof buffer;
    if (sysctl(mib, 4, buffer, &length, nullptr, 0) != 0)
        return 0;
    found = buffer;
#elif !defined(_WIN32)
    char buffer[4096];
    const ssize_t length = readlink("/proc/self/exe", buffer, sizeof buffer - 1);
    if (length <= 0)
        return 0;
    found.assign(buffer, static_cast<size_t>(length));
#else
    if (!_pgmptr)
        return 0;
    found = _pgmptr;
#endif
    if (found.empty() || found.size() >= size)
        return 0;
    for (char &c : found)
        if (c == '/')
            c = '\\';
    std::memcpy(path, found.c_str(), found.size() + 1);
    return static_cast<DWORD>(found.size());
}

// The process's command line as Windows gives it: the arguments joined by spaces, those with a space quoted.
inline const char *GetCommandLineA()
{
    static const std::string line = [] {
        std::string joined;
        auto add = [&joined](const char *argument) {
            if (!joined.empty())
                joined += ' ';
            const bool quote = std::strchr(argument, ' ') != nullptr;
            if (quote)
                joined += '"';
            joined += argument;
            if (quote)
                joined += '"';
        };
#if defined(__APPLE__)
        for (int i = 0; i < *_NSGetArgc(); ++i)
            add((*_NSGetArgv())[i]);
#elif defined(__FreeBSD__)
        int mib[4] = {CTL_KERN, KERN_PROC, KERN_PROC_ARGS, -1};
        char buffer[8192];
        size_t length = sizeof buffer;
        if (sysctl(mib, 4, buffer, &length, nullptr, 0) == 0)
            for (size_t i = 0; i < length; i += std::strlen(buffer + i) + 1)
                add(buffer + i);
#elif !defined(_WIN32)
        if (FILE *file = std::fopen("/proc/self/cmdline", "rb")) {
            std::string all;
            char buffer[4096];
            for (size_t read; (read = std::fread(buffer, 1, sizeof buffer, file)) > 0;)
                all.append(buffer, read);
            std::fclose(file);
            for (size_t i = 0; i < all.size(); i += std::strlen(all.c_str() + i) + 1)
                add(all.c_str() + i);
        }
#else   // (a LS3D_FORCE_POSIX check build on Windows: the C library's arguments)
        for (int i = 0; i < __argc; ++i)
            add(__argv[i]);
#endif
        return joined;
    }();
    return line.c_str();
}

inline UINT GetPrivateProfileIntA(const char *section, const char *key, int fallback, const char *path)
{
    return static_cast<UINT>(ls3d::platform::IniInt(section, key, fallback, ci_path::Resolve(path).c_str()));
}

inline BOOL SetCurrentDirectoryA(const char *path) { return chdir(ci_path::Resolve(path).c_str()) == 0 ? TRUE : FALSE; }

// GetComputerNameA: the host's name (cut to the buffer, as Windows fails instead).
inline BOOL GetComputerNameA(char *name, DWORD *size)
{
#if defined(_WIN32)   // (a LS3D_FORCE_POSIX check build: no host name)
    (void)name, (void)size;
    return FALSE;
#else
    if (!size || !*size || gethostname(name, *size) != 0)
        return FALSE;
#endif
    name[*size - 1] = '\0';
    *size = static_cast<DWORD>(std::strlen(name));
    return TRUE;
}

// ---------------------------------------------------------------- the registry (the settings store)

#include "common/registry.h"

// ---------------------------------------------------------------- message boxes

#define MB_OK 0x0u
#define MB_OKCANCEL 0x1u
#define MB_ABORTRETRYIGNORE 0x2u
#define MB_YESNOCANCEL 0x3u
#define MB_YESNO 0x4u
#define MB_RETRYCANCEL 0x5u
#define MB_ICONERROR 0x10u
#define MB_ICONQUESTION 0x20u
#define MB_ICONWARNING 0x30u
#define MB_ICONINFORMATION 0x40u
#define MB_DEFBUTTON2 0x100u
#define MB_DEFBUTTON3 0x200u
#define IDOK 1
#define IDCANCEL 2
#define IDABORT 3
#define IDRETRY 4
#define IDIGNORE 5
#define IDYES 6
#define IDNO 7

// No window to show it in: the message goes to standard error, and the answer is the box's default
// button (as the dedicated server's G6 fix).
inline int MessageBoxA(HWND, const char *text, const char *caption, UINT type)
{
    static const int buttons[6][3] = {{IDOK}, {IDOK, IDCANCEL}, {IDABORT, IDRETRY, IDIGNORE},
                                      {IDYES, IDNO, IDCANCEL}, {IDYES, IDNO}, {IDRETRY, IDCANCEL}};
    std::fprintf(stderr, "%s: %s\n", caption ? caption : "", text ? text : "");
    std::fflush(stderr);
    const unsigned kind = type & 0xF, button = (type >> 8) & 0xF;
    if (kind > 5 || button > 2 || !buttons[kind][button])
        return IDOK;
    return buttons[kind][button];
}
inline BOOL MessageBeep(UINT) { return TRUE; }

// ---------------------------------------------------------------- the code pages

#define CP_ACP 0u
#define CP_UTF8 65001u

namespace win_shim {
// The ANSI page off Windows is Windows-1252, the page of every language the game ships with a byte font (English,
// French, German, Italian, Spanish; Russian and Japanese use the UTF-8 font). It is Latin-1 but for 0x80-0x9F, whose
// characters are these; the five bytes Windows-1252 leaves undefined are the control characters of the same number,
// as Windows' own conversion makes them.
constexpr uint16_t kWindows1252High[32] = {
    0x20AC, 0x0081, 0x201A, 0x0192, 0x201E, 0x2026, 0x2020, 0x2021,   // 0x80
    0x02C6, 0x2030, 0x0160, 0x2039, 0x0152, 0x008D, 0x017D, 0x008F,   // 0x88
    0x0090, 0x2018, 0x2019, 0x201C, 0x201D, 0x2022, 0x2013, 0x2014,   // 0x90
    0x02DC, 0x2122, 0x0161, 0x203A, 0x0153, 0x009D, 0x017E, 0x0178};  // 0x98

// A Windows-1252 byte's character.
inline unsigned AnsiChar(unsigned char byte)
{
    return byte >= 0x80 && byte < 0xA0 ? kWindows1252High[byte - 0x80] : byte;
}
// A character's Windows-1252 byte; -1: the page has none.
inline int AnsiByte(unsigned long c)
{
    if (c < 0x80 || (c >= 0xA0 && c <= 0xFF))
        return static_cast<int>(c);
    for (int i = 0; i < 32; ++i)
        if (kWindows1252High[i] == c)
            return 0x80 + i;
    return -1;
}

// The characters of `text` (`length` bytes, -1: terminated, the terminator counted) in `page`: CP_UTF8 decoded (a
// malformed byte is U+FFFD), any other page as the ANSI page (Windows-1252).
inline std::wstring Decode(UINT page, const char *text, int length)
{
    const size_t count = length < 0 ? std::strlen(text) + 1 : static_cast<size_t>(length);
    const auto *bytes = reinterpret_cast<const unsigned char *>(text);
    std::wstring out;
    for (size_t i = 0; i < count;) {
        unsigned c = bytes[i++];
        if (page == CP_UTF8 && c >= 0x80) {
            const int extra = c >= 0xF0 && c < 0xF8 ? 3 : c >= 0xE0 ? 2 : c >= 0xC0 ? 1 : -1;
            c &= extra == 3 ? 0x07 : extra == 2 ? 0x0F : 0x1F;
            bool ok = extra > 0 && i + static_cast<size_t>(extra) <= count;
            for (int k = 0; ok && k < extra; ++k, ++i) {
                ok = (bytes[i] & 0xC0) == 0x80;
                c = c << 6 | (bytes[i] & 0x3F);
            }
            if (!ok)
                c = 0xFFFD;
        } else if (page != CP_UTF8) {
            c = AnsiChar(static_cast<unsigned char>(c));
        }
        out += static_cast<wchar_t>(c);
    }
    return out;
}
// `text`'s characters as bytes of `page`: CP_UTF8 encoded, any other page as the ANSI page (Windows-1252; a
// character it lacks is `fallback`, '?' without one).
inline std::string Encode(UINT page, const wchar_t *text, int length, const char *fallback, BOOL *usedFallback)
{
    const size_t count = length < 0 ? std::wcslen(text) + 1 : static_cast<size_t>(length);
    std::string out;
    for (size_t i = 0; i < count; ++i) {
        const unsigned long c = static_cast<unsigned long>(text[i]);
        if (page != CP_UTF8) {
            const int byte = AnsiByte(c);
            if (byte >= 0) {
                out += static_cast<char>(byte);
            } else {
                out += fallback ? *fallback : '?';
                if (usedFallback)
                    *usedFallback = TRUE;
            }
        } else if (c < 0x80) {
            out += static_cast<char>(c);
        } else if (c < 0x800) {
            out += static_cast<char>(0xC0 | c >> 6);
            out += static_cast<char>(0x80 | (c & 0x3F));
        } else if (c < 0x10000) {
            out += static_cast<char>(0xE0 | c >> 12);
            out += static_cast<char>(0x80 | (c >> 6 & 0x3F));
            out += static_cast<char>(0x80 | (c & 0x3F));
        } else {
            out += static_cast<char>(0xF0 | (c >> 18 & 0x07));
            out += static_cast<char>(0x80 | (c >> 12 & 0x3F));
            out += static_cast<char>(0x80 | (c >> 6 & 0x3F));
            out += static_cast<char>(0x80 | (c & 0x3F));
        }
    }
    return out;
}
}  // namespace win_shim

// As Windows': the count written, a 0 size asks for the count needed, and a destination too small is filled and the
// call fails (0).
inline int MultiByteToWideChar(UINT page, DWORD, const char *text, int length, wchar_t *out, int size)
{
    const std::wstring decoded = win_shim::Decode(page, text, length);
    if (size == 0)
        return static_cast<int>(decoded.size());
    const size_t written = decoded.size() < static_cast<size_t>(size) ? decoded.size() : static_cast<size_t>(size);
    std::wmemcpy(out, decoded.data(), written);
    return decoded.size() > static_cast<size_t>(size) ? 0 : static_cast<int>(written);
}
inline int WideCharToMultiByte(UINT page, DWORD, const wchar_t *text, int length, char *out, int size,
                               const char *fallback, BOOL *usedFallback)
{
    if (usedFallback)
        *usedFallback = FALSE;
    const std::string encoded = win_shim::Encode(page, text, length, fallback, usedFallback);
    if (size == 0)
        return static_cast<int>(encoded.size());
    const size_t written = encoded.size() < static_cast<size_t>(size) ? encoded.size() : static_cast<size_t>(size);
    std::memcpy(out, encoded.data(), written);
    return encoded.size() > static_cast<size_t>(size) ? 0 : static_cast<int>(written);
}

// ---------------------------------------------------------------- the window

#define SW_HIDE 0
#define SW_SHOW 5
#define SW_RESTORE 9

// The engine's window off Windows is its own (SDL3's): not shown or hidden from here yet.
inline BOOL ShowWindow(HWND, int) { return FALSE; }

// ---------------------------------------------------------------- file attributes

#define FILE_ATTRIBUTE_READONLY 0x01u
#define FILE_ATTRIBUTE_DIRECTORY 0x10u
#define FILE_ATTRIBUTE_NORMAL 0x80u
#endif
