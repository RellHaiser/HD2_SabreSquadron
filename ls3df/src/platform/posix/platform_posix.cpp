// The platform off Windows (platform/platform.h): threads, locks, events and shared libraries on
// POSIX, and the window-less implementation that keeps the clock until SDL3 takes the window
// (platform/windowing.h). The window, its messages and the cursor are SDL3's (platform/sdl3); there
// is no other window system here.
//
// Differences from Windows, where the engine's use allows them:
// - Suspend and Resume do nothing. IGraph suspends its texture thread while the game is inactive
//   (IG_WAIT_INACTIVE); here it keeps streaming, which only costs time while nothing is drawn.
// - Terminate cancels the thread (pthread_cancel) and waits for it. The engine terminates only
//   threads that wait on an event (the movie player's, the texture stream's), which is where a
//   cancellation takes effect.
// - WaitEvent wakes up after 10 ms without the event (false), as Windows' wakes for the thread's
//   window messages: the movie player's thread loops on it.
#include "platform/windowing.h"

#include <chrono>
#include <condition_variable>
#include <mutex>
#include <new>
#include <thread>

#include <pthread.h>
#if !defined(_WIN32)
#include <dlfcn.h>
#else
// (A LS3D_FORCE_POSIX check build on Windows, MinGW's, has POSIX threads but no dlopen: kernel32's
// three functions, declared here because <windows.h> is not part of that build.)
extern "C" {
__declspec(dllimport) void *__stdcall LoadLibraryA(const char *name);
__declspec(dllimport) void *__stdcall GetProcAddress(void *module, const char *name);
__declspec(dllimport) int __stdcall FreeLibrary(void *module);
}
#define RTLD_NOW 0
#define RTLD_LOCAL 0
inline void *dlopen(const char *name, int) { return LoadLibraryA(name); }
inline void *dlsym(void *library, const char *name) { return GetProcAddress(library, name); }
inline int dlclose(void *library) { return FreeLibrary(library) ? 0 : -1; }
#endif

namespace ls3d::platform {

// ---------------------------------------------------------------- threads and locks

namespace {

struct S_thread {
    pthread_t thread;
    ThreadProc proc;
    void *param;
};

void *ThreadMain(void *param)
{
    S_thread *t = static_cast<S_thread *>(param);
    t->proc(t->param);
    return nullptr;
}

struct S_event {
    std::mutex lock;
    std::condition_variable changed;
    bool set = false;
};

}  // namespace

struct Thread : S_thread {};
struct Mutex : std::recursive_mutex {};       // (a critical section: the owner may lock it again)
struct Event : S_event {};

Thread *StartThread(ThreadProc proc, void *param)
{
    Thread *t = new (std::nothrow) Thread;
    if (!t)
        return nullptr;
    t->proc = proc;
    t->param = param;
    if (pthread_create(&t->thread, nullptr, ThreadMain, t) != 0) {
        delete t;
        return nullptr;
    }
    return t;
}
void SetPriority(Thread *, int) {}
void Suspend(Thread *) {}
void Resume(Thread *) {}
void Terminate(Thread *thread, uint32_t)
{
    pthread_cancel(thread->thread);
    pthread_join(thread->thread, nullptr);
    thread->thread = pthread_t();
}
void Join(Thread *thread)
{
    if (thread->thread != pthread_t())
        pthread_join(thread->thread, nullptr);
    thread->thread = pthread_t();
}
void Release(Thread *thread)
{
    if (thread->thread != pthread_t())
        pthread_detach(thread->thread);
    delete thread;
}

Mutex *NewMutex() { return new (std::nothrow) Mutex; }
void DeleteMutex(Mutex *mutex) { delete mutex; }
void Lock(Mutex *mutex) { mutex->lock(); }
void Unlock(Mutex *mutex) { mutex->unlock(); }

Event *NewEvent() { return new (std::nothrow) Event; }
void DeleteEvent(Event *event) { delete event; }
void SetEvent(Event *event)
{
    {
        std::lock_guard<std::mutex> guard(event->lock);
        event->set = true;
    }
    event->changed.notify_one();
}
bool WaitEvent(Event *event)
{
    std::unique_lock<std::mutex> guard(event->lock);
    if (!event->changed.wait_for(guard, std::chrono::milliseconds(10), [&] { return event->set; }))
        return false;
    event->set = false;     // (auto-reset)
    return true;
}
HANDLE NativeEvent(Event *event) { return static_cast<HANDLE>(event); }
Event *EventFromNative(HANDLE handle) { return static_cast<Event *>(handle); }

Library *OpenLibrary(const char *name) { return static_cast<Library *>(dlopen(name, RTLD_NOW | RTLD_LOCAL)); }
void *LibrarySymbol(Library *library, const char *name) { return dlsym(library, name); }
void CloseLibrary(Library *library) { dlclose(library); }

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
    HWND CreateChildWindow(HINSTANCE, HWND, int, int, int, int) override { return nullptr; }
    HMENU LoadDefaultMenu() override { return nullptr; }
    void Refresh(HWND) override {}
    void Focus(HWND) override {}
    void Minimize(HWND) override {}
    bool SetTitle(HWND, const char *) override { return false; }
    bool ForegroundIsOwn(HWND) override { return false; }
    POINT ClientOrigin(HWND, bool, bool) override { return POINT{0, 0}; }
    bool AddDialog(HWND) override { return false; }
    bool RemoveDialog(HWND) override { return false; }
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
