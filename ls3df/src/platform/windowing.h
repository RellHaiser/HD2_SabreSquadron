// The platform's window, message, cursor and clock functions behind one interface, so that the
// implementation is chosen when the engine starts (platform/platform.cpp):
// - Win32 (platform/win32): IGraph's own Windows code, the default;
// - SDL3 (platform/sdl3): LS3DF.ini [Platform] SDL3=1, when SDL3.dll can be loaded.
// Off Windows (platform/posix) there is SDL3's, and one without a window that keeps the clock until
// SDL3 takes over. Threads, locks, events and libraries are not the window's: platform_win32.cpp,
// platform_posix.cpp and platform/std have them. The accessibility keys are the Win32
// implementation's for both Windows implementations: SDL has no notion of them.
//
// Only the platform's sources and the backends that work with one implementation (the SDL3 input
// device) include this.
#pragma once

#include "platform/platform.h"

namespace ls3d::platform {

class Windowing {
public:
    virtual ~Windowing() = default;

    // The functions of platform.h of the same names.
    virtual uint32_t Milliseconds() = 0;
    virtual uint32_t TickCount() = 0;
    virtual void Pause(uint32_t ms) = 0;
    virtual bool RegisterWindowClass(HINSTANCE instance) = 0;
    virtual HWND CreateMainWindow(HINSTANCE instance, bool fullscreen, int x, int y, int width, int height,
                                  bool withMenu, HMENU menu) = 0;
#if !LS3D_POSIX
    virtual HWND CreateChildWindow(HINSTANCE instance, HWND parent, int x, int y, int width, int height) = 0;
    virtual HMENU LoadDefaultMenu() = 0;
#endif
    virtual void Refresh(HWND window) = 0;
    virtual void Focus(HWND window) = 0;
    virtual void Minimize(HWND window) = 0;
    virtual void SetOnTop(HWND window, bool onTop) = 0;
    virtual bool SetTitle(HWND window, const char *title) = 0;
    virtual bool ForegroundIsOwn(HWND window) = 0;
    virtual POINT ClientOrigin(HWND window, bool framed, bool withMenu) = 0;
#if !LS3D_POSIX
    virtual bool AddDialog(HWND dialog) = 0;
    virtual bool RemoveDialog(HWND dialog) = 0;
#endif
    virtual void PumpMessages() = 0;
    virtual bool SetCursorPosition(int x, int y) = 0;
    virtual void ReleaseCursorClip() = 0;
    virtual bool MouseButtonsSwapped() = 0;
    virtual void DisableAccessibilityKeys() = 0;
    virtual void RestoreAccessibilityKeys() = 0;
};

// The implementations. Sdl3Windowing is null when SDL3.dll cannot be loaded or SDL's video cannot
// start (it loads and starts SDL on the first call: never from DllMain).
Windowing *Win32Windowing();
Windowing *Sdl3Windowing();

// The implementation until a window call chooses: Win32's on Windows; elsewhere one without a
// window, only the clock (platform/posix), which also stays when SDL3 cannot start.
#if !LS3D_POSIX
inline Windowing *DefaultWindowing() { return Win32Windowing(); }
#else
Windowing *DefaultWindowing();
#endif

// The implementation in use (chosen on the first window call; until then the clock is Win32's).
Windowing *CurrentWindowing();
// Tests: this implementation from now on.
void UseWindowing(Windowing *windowing);
// The engine's decisions (SetWindowEvents).
WindowEvents *Events();

#if LS3D_POSIX
// SDL's message box (platform::StopMessage): false when SDL3 cannot be loaded.
bool Sdl3StopMessage(const char *caption, const char *text);
#endif

#if !LS3D_POSIX
// Windows' modeless dialogs (AddDialog): true when `msg` was one of theirs, handled (the SDL3
// implementation's message hook).
bool Win32DialogMessage(MSG *msg);
#endif

}  // namespace ls3d::platform
