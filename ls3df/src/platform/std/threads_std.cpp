// The platform's threads, locks and events (platform/platform.h) on the C++ standard library: the
// portable builds' (off Windows, and 64-bit Windows). The 32-bit Windows build, the reference, keeps
// Windows' own (platform/win32): its DirectSound backend sets the events itself.
//
// Differences from Windows, where the engine's use allows them:
// - SetPriority, Suspend and Resume do nothing. IGraph suspends its texture thread while the game is
//   inactive (IG_WAIT_INACTIVE); here it keeps streaming, which only costs time while nothing is
//   drawn.
// - Terminate asks the thread to end and waits for it. The thread ends at its next WaitEvent: the
//   engine terminates only threads that loop on an event (the movie player's), which wakes at least
//   every 10 ms. A thread that does not get there within two seconds is left to run, detached.
// - WaitEvent wakes up after 10 ms without the event (false), as Windows' wakes for the thread's
//   window messages: the movie player's thread loops on it.
// - An event's native handle is the event itself: there is no DirectSound here, and the OpenAL
//   backend that emulates DirectSound's notifications sets it through EventFromNative.
#include "platform/platform.h"

#if LS3D_PORTABLE

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <memory>
#include <mutex>
#include <new>
#include <thread>

namespace ls3d::platform {

namespace {

// What a thread and the one that started it share; it outlives a detached thread's Thread.
struct S_threadState {
    ThreadProc proc = nullptr;
    void *param = nullptr;
    std::atomic<bool> terminate{false};
    std::mutex lock;
    std::condition_variable ended;
    bool done = false;
};

// Thrown by WaitEvent in a thread asked to terminate; caught where the thread started.
struct S_terminated {};

thread_local S_threadState *t_current;

void ThreadMain(std::shared_ptr<S_threadState> state)
{
    t_current = state.get();
    try {
        state->proc(state->param);
    } catch (const S_terminated &) {
    }
    {
        std::lock_guard<std::mutex> guard(state->lock);
        state->done = true;
    }
    state->ended.notify_all();
}

struct S_event {
    std::mutex lock;
    std::condition_variable changed;
    bool set = false;
};

}  // namespace

struct Thread {
    std::thread thread;
    std::shared_ptr<S_threadState> state;
};
struct Mutex : std::recursive_mutex {};       // (a critical section: the owner may lock it again)
struct Event : S_event {};

// ---------------------------------------------------------------- threads

Thread *StartThread(ThreadProc proc, void *param)
{
    Thread *t = new (std::nothrow) Thread;
    if (!t)
        return nullptr;
    try {
        t->state = std::make_shared<S_threadState>();
        t->state->proc = proc;
        t->state->param = param;
        t->thread = std::thread(ThreadMain, t->state);
    } catch (...) {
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
    if (!thread || !thread->thread.joinable())
        return;
    S_threadState &state = *thread->state;
    state.terminate = true;
    std::unique_lock<std::mutex> guard(state.lock);
    const bool ended = state.ended.wait_for(guard, std::chrono::seconds(2), [&] { return state.done; });
    guard.unlock();
    if (ended)
        thread->thread.join();
    else
        thread->thread.detach();
}
void Join(Thread *thread)
{
    if (thread && thread->thread.joinable())
        thread->thread.join();
}
void Release(Thread *thread)
{
    if (!thread)
        return;
    if (thread->thread.joinable())
        thread->thread.detach();
    delete thread;
}

// ---------------------------------------------------------------- locks

Mutex *NewMutex() { return new (std::nothrow) Mutex; }
void DeleteMutex(Mutex *mutex) { delete mutex; }
void Lock(Mutex *mutex) { mutex->lock(); }
void Unlock(Mutex *mutex) { mutex->unlock(); }

// ---------------------------------------------------------------- events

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
    if (t_current && t_current->terminate)
        throw S_terminated();
    std::unique_lock<std::mutex> guard(event->lock);
    if (!event->changed.wait_for(guard, std::chrono::milliseconds(10), [&] { return event->set; }))
        return false;
    event->set = false;     // (auto-reset)
    return true;
}
HANDLE NativeEvent(Event *event) { return static_cast<HANDLE>(event); }
Event *EventFromNative(HANDLE handle) { return static_cast<Event *>(handle); }

}  // namespace ls3d::platform

#endif  // LS3D_PORTABLE
