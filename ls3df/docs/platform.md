# The platform (platform)

The operating system services the engine uses besides drawing, sound and input are in
[`src/platform/platform.h`](../src/platform/platform.h). They are the window and its messages,
the mouse cursor, time, threads and locks. The Win32 implementation in
[`src/platform/win32`](../src/platform/win32) is IGraph's own Windows code, moved there unchanged.
The SDL3 implementation in [`src/platform/sdl3`](../src/platform/sdl3) takes over the window, its
messages, the cursor and the clock when LS3DF.ini says `[Platform] SDL3=1`
([below](#the-sdl3-implementation)).

## Design

**Functions, with the window part chosen at start-up.** The engine calls plain functions
(`platform::Milliseconds`, `platform::CreateMainWindow`, ...). The window, message, cursor and clock
functions go to a `platform::Windowing` object
([`windowing.h`](../src/platform/windowing.h)): Win32's, or SDL3's when LS3DF.ini asks for it and
`SDL3.dll` loads. The choice is made on the first window call (IGraph's Init, on the game's
thread), never from `DllMain`, where loading SDL is not allowed. The engine reads the clock from
static initialisers too (IGraph's FPS counter); until the choice, the clock is Win32's. Threads,
locks, events and libraries are plain functions, chosen when the DLL is built: in the 32-bit
Windows build, the reference, Windows' own, because DirectSound sets the events itself; in the
portable builds (64-bit Windows, POSIX), which have no DirectSound, the standard library's
([below](#threads-locks-and-events-in-the-portable-builds)).

**IGraph keeps its decisions.** The backend does the operating system's part: it registers the
window class, creates the main and child windows with their frames, runs the window procedure and
the message loop, passes dialog messages to the editors' dialogs, and handles the cursor and the
accessibility keys. Whenever the original decided something, the backend asks IGraph through
`platform::WindowEvents`:

| Event | IGraph's decision |
|---|---|
| `OnClose` (WM_CLOSE) | ignored before Init; otherwise IGraph closes and the process exits |
| `OnDestroy` (WM_DESTROY) | ignored before Init; otherwise the message loop ends |
| `OnActivate` (WM_ACTIVATE) | deactivation: the "..zzZZ" title, suspending the texture thread; reactivation: the title back, device states reapplied, video volumes restored, the thread resumed |
| `WaitWhileIdle` | the message loop waits while the game is in the background (IG_WAIT_INACTIVE) |
| `OnChar` | typed characters for ReadChar |
| `KeyboardFromMessages`, `OnKeyMessage` | the window-message keyboard (IGKEY_WINDOW_MESSAGES) |

The backend's own policy stays with it. It swallows background erases, the F10 and Alt keys that
would open the window menu, and the screen saver and monitor power-off.

**Handles.** Windows, menus and instances are the native handles (`HWND`, `HMENU`, `HINSTANCE`),
because IGraph's interface hands them to the game; off Windows a window's handle is its
`SDL_Window`. Threads, locks and events are opaque (`platform::Thread`, `platform::Mutex`,
`platform::Event`); with Win32 they are thread handles, critical sections and auto-reset events.
IShow's Ogg stream thread waits on an event that DirectSound sets, so `NativeEvent` gives the sound
device the handle (the OpenAL backend sets it through `EventFromNative`).

**Time.** `Milliseconds()` is the engine's clock (`timeGetTime`), and every module reads it through
the platform now. `TickCount()` is `GetTickCount`, which the voice manager reads in one place, as
the original does.

**The boundary is checked.** `python build.py` (and `check`) fails when code outside
`src/platform/win32` calls one of the Windows functions the platform covers: the window, message,
cursor, thread, lock, event and time functions, `Sleep`, and `<mmsystem.h>`. Only the DirectShow
base classes keep theirs, as part of the Windows video backend ([the video device](video_device.md)).

## The SDL3 implementation

Chosen with `[Platform] SDL3=1` in LS3DF.ini ([ls3df_ini.md](ls3df_ini.md#platform)); without
`SDL3.dll` the DLL falls back to Win32 and says so in `log.txt`. It is the window half of phase 2 of
the [cross-platform plan](cross_platform.md); the [SDL3 input device](input_device.md#the-sdl3-backend)
goes with it. SDL3 is loaded at run time (`platform::OpenLibrary`, a table of the functions used in
[`sdl3_api.h`](../src/platform/sdl3/sdl3_api.h)), so the DLL needs it only when it is asked for.

- **The main window is SDL's.** It is captioned when windowed, and borderless and on top when
  fullscreen, as the original's popup was; Direct3D 8 takes it over as before. SDL places and sizes
  its client area. Its native handle (`SDL_PROP_WINDOW_WIN32_HWND_POINTER`) is what IGraph and the
  game get, so the game's own window calls still work. The editors' menu is put on it with
  Windows' `SetMenu`.
- **The message loop is SDL's event loop.** IGraph's decisions come from SDL's events:
  - a close request → `OnClose`;
  - focus gained, lost, or minimised → `OnActivate`;
  - typed text → `OnChar`, in the system's ANSI code page, and for the window-message keyboard
    its key, found with `SDL_GetScancodeFromKey`;
  - Backspace, Tab, Return (both) and Escape → the control characters Windows typed for them;
  - the arrows and Delete → keys of the window-message keyboard;
  - wheel notches → the input device.

  `WaitWhileIdle` waits on `SDL_WaitEvent`.
- **The clock is SDL's** (`SDL_GetTicks`), counted from where `timeGetTime` and `GetTickCount`
  were when SDL started. The game reads `timeGetTime` itself and compares it with the engine's.
- **Still Windows':** the editors' child windows, their menu and modeless dialogs (SDL's message
  hook gives the dialogs their messages first), and the accessibility keys. SDL handles the screen
  saver and the window menu's keys itself. It also reports the mouse buttons as the user set them
  up, so IGraph is told nothing is swapped.

**Building.** `build.py` needs SDL3's headers (3.2 or later, 32-bit) in `%SDL3_DIR%`, by default
`deps\sdl3-x86` next to the checkout. It copies `SDL3.dll` next to the DLL and the tests. To build
it from source with Visual Studio's CMake, run in an x86 developer prompt:

```bat
git clone --depth 1 --branch release-3.4.20 https://github.com/libsdl-org/SDL.git deps\SDL
cmake -S deps\SDL -B deps\SDL\build-x86 -G Ninja -DCMAKE_BUILD_TYPE=Release ^
  -DCMAKE_POLICY_DEFAULT_CMP0091=NEW -DCMAKE_MSVC_RUNTIME_LIBRARY=MultiThreaded ^
  -DSDL_SHARED=ON -DSDL_STATIC=OFF -DSDL_TESTS=OFF -DSDL_TEST_LIBRARY=OFF -DSDL_EXAMPLES=OFF ^
  -DCMAKE_INSTALL_PREFIX=deps\sdl3-x86
cmake --build deps\SDL\build-x86
cmake --install deps\SDL\build-x86
```

The 32-bit `SDL3-devel-*-VC.zip` from SDL's releases works too: point `SDL3_DIR` at its folder,
and `build.py` takes `lib\SDL3.dll`.

`python build.py` (and `check`) fails when code outside `src/platform/sdl3` and `src/input/sdl3`
includes SDL's headers or calls an SDL function.

## Outside the seam

Some Windows calls are not part of this seam, because they are small. Each has a POSIX branch
beside the Windows code, which is unchanged (`LS3D_POSIX`, `platform/win_types.h`); where the POSIX
side needs the system, it goes through the platform's process functions (`platform.h`:
`ExecutableDirectory`, `StopMessage`, `FileSystemPath`, `SystemReady`, POSIX builds only):

- the DirectX 8.1 check (`dpnhpast.dll`): off Windows IGraph's Init checks for SDL3 instead, which
  every window and render device there needs (`SystemReady`: "ERROR! SDL3 (or SDL's video) is
  missing !", `I3DERR_UNSUPPORTED`); the OS name in the log: the system's name;
- COM start-up (DirectShow and EAX need it): Windows only; nothing off Windows uses COM;
- `RECT` helpers: `win_types.h` declares `CopyRect`, `EqualRect`, `IntersectRect` and the rest;
- the texture directories' enumeration (`FindFirstFile`): `std::filesystem`, the folders' names
  found through the case-insensitive path layer (`FileSystemPath`: `platform/posix/ci_path.h`, a
  copy of rw_data's): the game names them the Windows way, `\` and any case;
- the engine's bitmap resource: elsewhere, as in the port's DLL (which has no resources), not
  found;
- `MessageBox` for a bad engine version: SDL's message box (`StopMessage`), or the error output when
  SDL3 cannot be loaded;
- the log's path from the command line: the executable's directory as the system tells it
  (`/proc/self/exe`, `_NSGetExecutablePath`, FreeBSD's `KERN_PROC_PATHNAME`), else next to the
  engine's library;
- LS3DF.ini: next to the engine's library on every system (`platform/module.h`).

**The editors are Windows only.** Their child window (`IG_CHILD_WINDOW`), the window menu
(`IG_MENU`) and their modeless dialogs (`AddDlg`, `DelDlg`) are Win32 windows, which SDL has no
notion of. The POSIX builds compile them out: the platform has no `CreateChildWindow`,
`LoadDefaultMenu`, `AddDialog` or `RemoveDialog` there, IGraph's Init clears the two flags (and
says so in the log), and `AddDlg` and `DelDlg` return false. SDL3's window needs no window class
there, so `RegisterWindowClass` succeeds.

## The POSIX implementation

`src/platform/posix` (December 2026), built by `build.py gcc` instead of `platform/win32`: shared
libraries (`dlopen`), the process functions above, and a window-less implementation that keeps the
clock until a window call chooses SDL3, which off Windows is the only window system. A
`LS3D_FORCE_POSIX` check build on Windows (MinGW) has no `dlopen` and no executable path of its
own: kernel32's `LoadLibraryA`, `GetProcAddress`, `FreeLibrary` and `GetModuleFileNameA` stand in,
declared there, and are the only Windows calls of that build outside the Windows backends. It loads
`SDL3.dll`, so its SDL3 parts can run under the Windows test tools.

## Threads, locks and events in the portable builds

`src/platform/std` (December 2026): the standard library's threads (`std::thread`), locks
(`std::recursive_mutex`, as critical sections) and events (auto-reset, a condition variable), in
every build but 32-bit Windows (`LS3D_PORTABLE`; `build.py` leaves the folder out of the reference
build, whose Windows events DirectSound sets). Where they differ from Windows':

- SetPriority, Suspend and Resume do nothing: IGraph's texture thread keeps streaming while the
  game is inactive.
- Terminate asks the thread to end and waits for it: the thread ends at its next WaitEvent (an
  exception caught where the thread started). The engine terminates only threads that loop on an
  event (IShow's Ogg stream). A thread that does not get there within two seconds is detached.
  IGraph's Close forgets its texture thread once it has joined it, so the Terminate that follows
  sees none (Windows' fails on the closed handle).
- WaitEvent wakes after 10 ms without the event (false), as Windows' does for window messages.
- An event's native handle is the event itself.

`platform/module.h` is a header-only part of the platform, because the game includes LS3DF's
diagnostics (`diag/events.h`) in its own code and does not link the engine's platform functions:
the module's own file, a file next to it, its link time, the high-resolution counter
(`QueryPerformanceCounter`, elsewhere `std::chrono::steady_clock`) and INI files
(`GetPrivateProfileInt` and `String`, elsewhere a reader with their rules). `core/enhance.cpp`
(LS3DF.ini) and `diag/events.h` read through it.

## Tests

`compare_window` is new. The original DLL's window procedure (0x1006b820) and the port's (the
platform's "LS3D" window class) get the same messages for a hidden test window, which both sides
take as their main window. The same posted messages go through each side's `ProcessWinMessages`.
Everything must match:

- return values, the activation state and the application name;
- the titles each side gives the window and the quit messages;
- the typed characters (`ReadChar`) and the window-message keyboard (`GetKey`, `GetKeyChar`);
- the dialog list.

The test's windows live on a desktop of their own. The activation gives them the keyboard focus,
and on the user's desktop real typing would reach the queue; an early run caught exactly that.

Result: 100,000 operations identical on each of four seeds. Each run covers about 5,200
deactivations and reactivations, 19,000 messages swallowed, 1,400 quit messages, 33,000 typed
characters and 10,000 window-message keys. Four deliberate bugs are caught: two in the backend's
system-key filter and key mapping, one in its typed-character condition, and one in IGraph's
activation decision.

The rest of the suite runs through the platform's clock. `compare_isnd` and `compare_input` patch
`timeGetTime`, and the backend compiled into them calls it through their own import table. It
gives the same results as before.

Not covered: creating the windows (that needs IGraph::Init, and with it a Direct3D device), WM_CLOSE
while initialised (the process exits), the message loop waiting while inactive, the cursor, the
accessibility keys and the texture thread.

### The SDL3 implementation

`test_platform_sdl3` is new. The original has no SDL, so the reference is the Win32
implementation. Both create their main window on a desktop of the test's own. Each window then gets
the same Windows messages:
- focus;
- 16 keys, typed with the window-message keyboard on and off;
- a close;
- focus lost and back.

What IGraph is told must be the same, event for event. It also checks:
- the client origins and the title;
- that SDL's clock is at `timeGetTime`'s count and moves with it;
- the SDL3 input device, chosen with the SDL3 window:
  - all 132 keys of its table, each sent as Windows sends it (scan code, extended flag, virtual
    key), must read as their own DIK code and nothing else;
  - mouse motion, wheel and buttons;
  - key names;
  - focus rules: input lost with the focus, no acquiring without it, acquiring again once it
    is back.

The desktop has no foreground window, no real cursor over the window, and no real key state behind
posted messages. SDL reads all three while it pumps, so the test points SDL3.dll's imports of
`GetForegroundWindow`, `GetFocus`, `GetCursorPos`, `GetKeyState`, `GetAsyncKeyState` and
`TrackMouseEvent` at its own answers.

Result: 26 checks pass. 27 of 28 deliberate bugs are caught, in the event mapping, the clock, the
window, the key table and the input device. The one missed (typed control characters let through) can't
happen: SDL never puts control characters in its text events.

Not covered: fullscreen with Direct3D 8 on the SDL window, the exclusive mouse (SDL's relative mode
reads raw input, which posted messages cannot fake), the editors' menu and dialogs on the SDL
window, and minimising.
