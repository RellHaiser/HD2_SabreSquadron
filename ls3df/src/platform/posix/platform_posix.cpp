// The platform off Windows (platform/platform.h): shared libraries, the process (the executable's
// directory, the stop message, what IGraph checks before it starts) and the window-less
// implementation that keeps the clock until SDL3 takes the window (platform/windowing.h). The
// window, its messages and the cursor are SDL3's (platform/sdl3); there is no other window system
// here. Threads, locks and events are the standard library's (platform/std).
#include "platform/windowing.h"

#include "platform/posix/ci_path.h"

#include <chrono>
#include <cstdio>
#include <cstring>
#include <thread>

#if !defined(_WIN32)
#include <dlfcn.h>
#endif
#if defined(__linux__)
#include <unistd.h>
#elif defined(__APPLE__)
#include <mach-o/dyld.h>
#elif defined(__FreeBSD__)
#include <sys/types.h>
#include <sys/sysctl.h>
#endif

#if defined(_WIN32)
// A LS3D_FORCE_POSIX check build on Windows (MinGW's) has no dlopen and no executable path of its
// own: kernel32's functions stand in, declared here because <windows.h> is not part of that build.
// They are the only Windows calls of the check build outside the Windows backends.
extern "C" {
__declspec(dllimport) void *__stdcall LoadLibraryA(const char *name);
__declspec(dllimport) void *__stdcall GetProcAddress(void *module, const char *name);
__declspec(dllimport) int __stdcall FreeLibrary(void *module);
__declspec(dllimport) unsigned long __stdcall GetModuleFileNameA(void *module, char *path, unsigned long size);
}
#define RTLD_NOW 0
#define RTLD_LOCAL 0
inline void *dlopen(const char *name, int) { return LoadLibraryA(name); }
inline void *dlsym(void *library, const char *name) { return GetProcAddress(library, name); }
inline int dlclose(void *library) { return FreeLibrary(library) ? 0 : -1; }
#endif

namespace ls3d::platform {

// ---------------------------------------------------------------- shared libraries

// A bare name is looked for beside the executable first, as Windows looks for a DLL in the program's folder: a
// package's own copies of SDL3, OpenAL Soft and FFmpeg win over the system's (dlopen alone would not look there,
// the engine's library having no rpath of its own).
Library *OpenLibrary(const char *name)
{
    if (!std::strchr(name, '/')) {
        const std::string beside = ExecutableDirectory() + name;
        if (void *library = dlopen(beside.c_str(), RTLD_NOW | RTLD_LOCAL))
            return static_cast<Library *>(library);
    }
    return static_cast<Library *>(dlopen(name, RTLD_NOW | RTLD_LOCAL));
}
void *LibrarySymbol(Library *library, const char *name) { return dlsym(library, name); }
void CloseLibrary(Library *library) { dlclose(library); }

// ---------------------------------------------------------------- the process

std::string ExecutableDirectory()
{
    std::string path;
    char buffer[4096];
#if defined(_WIN32)
    const unsigned long n = GetModuleFileNameA(nullptr, buffer, sizeof buffer);
    if (n && n < sizeof buffer)
        path.assign(buffer, n);
    for (char &c : path)
        c = c == '\\' ? '/' : c;
#elif defined(__linux__)
    const ssize_t n = readlink("/proc/self/exe", buffer, sizeof buffer - 1);
    if (n > 0)
        path.assign(buffer, static_cast<size_t>(n));
#elif defined(__APPLE__)
    uint32_t size = sizeof buffer;
    if (_NSGetExecutablePath(buffer, &size) == 0)
        path = buffer;
#elif defined(__FreeBSD__)
    int mib[4] = {CTL_KERN, KERN_PROC, KERN_PROC_PATHNAME, -1};
    size_t size = sizeof buffer;
    if (sysctl(mib, 4, buffer, &size, nullptr, 0) == 0 && size)
        path.assign(buffer, size - 1);
#endif
    const size_t slash = path.find_last_of('/');
    return slash == std::string::npos ? std::string() : path.substr(0, slash + 1);
}

int StopMessage(const char *caption, const char *text)
{
    if (!Sdl3StopMessage(caption ? caption : "", text ? text : "")) {
        std::fprintf(stderr, "%s: %s\n", caption ? caption : "", text ? text : "");
        std::fflush(stderr);
    }
    return 1;                           // IDOK
}

std::string FileSystemPath(const char *path) { return ci_path::Resolve(path); }

bool SystemReady(const char **missing)
{
    // (A window implementation set by a test counts; the window-less one does not.)
    Windowing *current = CurrentWindowing();
    if ((current && current != DefaultWindowing()) || Sdl3Windowing())
        return true;
    *missing = "SDL3 (or SDL's video)";
    return false;
}

// ---------------------------------------------------------------- the clock, before SDL3

namespace {

// No window: the clock (steady_clock in milliseconds) and nothing else. It is what platform.cpp uses
// until a window call chooses SDL3, and what stays when SDL3 cannot start.
class WindowingHeadless final : public Windowing {
public:
    uint32_t Milliseconds() override
    {
        using namespace std::chrono;
        return static_cast<uint32_t>(duration_cast<milliseconds>(steady_clock::now().time_since_epoch()).count());
    }
    uint32_t TickCount() override { return Milliseconds(); }
    void Pause(uint32_t ms) override
    {
        if (ms)
            std::this_thread::sleep_for(std::chrono::milliseconds(ms));
        else
            std::this_thread::yield();
    }
    bool RegisterWindowClass(HINSTANCE) override { return false; }
    HWND CreateMainWindow(HINSTANCE, bool, int, int, int, int, bool, HMENU) override { return nullptr; }
    void Refresh(HWND) override {}
    void Focus(HWND) override {}
    void Minimize(HWND) override {}
    void SetOnTop(HWND, bool) override {}
    bool SetTitle(HWND, const char *) override { return false; }
    bool ForegroundIsOwn(HWND) override { return false; }
    POINT ClientOrigin(HWND, bool, bool) override { return POINT{0, 0}; }
    void PumpMessages() override {}
    bool SetCursorPosition(int, int) override { return false; }
    void ReleaseCursorClip() override {}
    bool MouseButtonsSwapped() override { return false; }
    void DisableAccessibilityKeys() override {}
    void RestoreAccessibilityKeys() override {}
};

WindowingHeadless s_headless;

}  // namespace

Windowing *DefaultWindowing() { return &s_headless; }

}  // namespace ls3d::platform
