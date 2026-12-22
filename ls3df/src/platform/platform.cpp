// The platform's window, message, cursor and clock functions (platform/platform.h): they go to the
// implementation chosen on the first window call (platform/windowing.h).
#include "platform/windowing.h"

#include "core/enhance.h"

namespace ls3d::platform {

namespace {

Windowing *s_current;
WindowEvents *s_events;

// The implementation, chosen now if it was not yet: LS3DF.ini [Platform] SDL3, Win32 otherwise.
// With only the portable backends (off Windows, and a 64-bit Windows build) SDL3 always: off Windows there is nothing
// else to draw a window with, and the only input device there is SDL3's, which reads SDL's window.
Windowing &Chosen()
{
#if LS3D_PORTABLE
    if (!s_current) {
        s_current = Sdl3Windowing();
        if (!s_current) {
            s_current = DefaultWindowing();
            EnhancementLog(LS3D_POSIX ? "SDL3 not found (or SDL's video did not start): no window"
                                      : "SDL3 not found (or SDL's video did not start): the window through Win32, "
                                        "without input");
        }
    }
#else
    if (!s_current) {
        s_current = Win32Windowing();
        if (Enhancements().sdl3) {
            if (Windowing *sdl3 = Sdl3Windowing()) {
                s_current = sdl3;
                EnhancementLog("LS3DF.ini SDL3: the window, its input and the clock through SDL3");
            } else {
                EnhancementLog("LS3DF.ini SDL3: SDL3.dll not found (or SDL's video did not start), "
                               "the window through Win32");
            }
        }
    }
#endif
    return *s_current;
}

}  // namespace

Windowing *CurrentWindowing() { return s_current; }
void UseWindowing(Windowing *windowing) { s_current = windowing; }
WindowEvents *Events() { return s_events; }

// (The clock is read from static initialisers too: Win32's until a window call chose.)
uint32_t Milliseconds() { return (s_current ? s_current : DefaultWindowing())->Milliseconds(); }
uint32_t TickCount() { return (s_current ? s_current : DefaultWindowing())->TickCount(); }
void Pause(uint32_t ms) { (s_current ? s_current : DefaultWindowing())->Pause(ms); }

void SetWindowEvents(WindowEvents *events) { s_events = events; }
bool RegisterWindowClass(HINSTANCE instance) { return Chosen().RegisterWindowClass(instance); }
HWND CreateMainWindow(HINSTANCE instance, bool fullscreen, int x, int y, int width, int height, bool withMenu,
                      HMENU menu)
{
    return Chosen().CreateMainWindow(instance, fullscreen, x, y, width, height, withMenu, menu);
}
#if !LS3D_POSIX
HWND CreateChildWindow(HINSTANCE instance, HWND parent, int x, int y, int width, int height)
{
    return Chosen().CreateChildWindow(instance, parent, x, y, width, height);
}
HMENU LoadDefaultMenu() { return Chosen().LoadDefaultMenu(); }
#endif
void Refresh(HWND window) { Chosen().Refresh(window); }
void Focus(HWND window) { Chosen().Focus(window); }
void Minimize(HWND window) { Chosen().Minimize(window); }
void SetOnTop(HWND window, bool onTop) { Chosen().SetOnTop(window, onTop); }
bool SetTitle(HWND window, const char *title) { return Chosen().SetTitle(window, title); }
bool ForegroundIsOwn(HWND window) { return Chosen().ForegroundIsOwn(window); }
POINT ClientOrigin(HWND window, bool framed, bool withMenu) { return Chosen().ClientOrigin(window, framed, withMenu); }
#if !LS3D_POSIX
bool AddDialog(HWND dialog) { return Chosen().AddDialog(dialog); }
bool RemoveDialog(HWND dialog) { return Chosen().RemoveDialog(dialog); }
#endif
void PumpMessages() { Chosen().PumpMessages(); }
bool SetCursorPosition(int x, int y) { return Chosen().SetCursorPosition(x, y); }
// (IGraph's destructor calls it, possibly from DllMain: it does not choose.)
void ReleaseCursorClip() { (s_current ? s_current : DefaultWindowing())->ReleaseCursorClip(); }
bool MouseButtonsSwapped() { return Chosen().MouseButtonsSwapped(); }
void DisableAccessibilityKeys() { Chosen().DisableAccessibilityKeys(); }
void RestoreAccessibilityKeys() { Chosen().RestoreAccessibilityKeys(); }

}  // namespace ls3d::platform
