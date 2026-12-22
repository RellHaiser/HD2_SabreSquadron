# Plan: 64-bit, and Linux, macOS and FreeBSD

The goal: the game (`HD2_Port.exe`), the dedicated server (`HD2DS_SabreSquadron.exe`) and their DLLs
(`LS3DF`, `LS3DRF`, `rw_data`, `IJoy`) built as 64-bit programs that run on Windows, Linux, macOS and
FreeBSD. This plan extends LS3DF's [cross_platform.md](../ls3df/docs/cross_platform.md) phases 4 and 5
to the whole repository and adds FreeBSD.

Written 2026-12-14 from a survey of `devel64` at `d2bf31b6`.

## Where things stand

| Part | Ready | Not ready |
|---|---|---|
| **LS3DF** | Seams for rendering, sound, input, window and video, each with a portable backend that works in the game: SDL3, OpenAL Soft, FFmpeg, SDL_GPU (D3D12/Vulkan) and OpenGL 3.3, all chosen in LS3DF.ini. | Still 32-bit only. No `win_types.h`, POSIX platform, `LS3D_LAYOUT32` or `check64` (that work exists only in LS3DRF). Win32 is still used for threads, locks, events, COM, `FindFirstFile`, `MessageBox`, the INI path, the command line, the editors' windows and the DX 8.1 check. About 25 files outside the backends include `<windows.h>`. *(2026-12-16: all of these have POSIX sides, and the POSIX build makes no Windows call outside the Windows backends: phase 2, "LS3DF's leftovers".)* Shaders are built as DXIL and SPIR-V only, with no MSL for Metal. |
| **LS3DRF** | `win_types.h` and `platform/posix`. `LS3D_LAYOUT32` gates layout checks. Parameters that carry pointers are `uintptr_t`. The animation table is widened for 64-bit. `check64` compiles clean under Clang's 64-bit warnings, and `build.py gcc` exists. | Never run as 64-bit, never built on Linux. |
| **Game and DS** (`src/`, 463 files, about 240k lines) | No inline assembly and no SEH. The MSVC `printf` and `sort` behaviours are already re-implemented (`msvc_printf.h`, `msvc_sort.h`). `uintptr_t` is already used in about 70 files. | DirectPlay 8 and DirectPlay Voice are used for all multiplayer. Winsock is used in 15 net files. The registry is used in 4 places. `windows.h` is included in 46 files. Explicit calling conventions appear about 700 times. `_controlfp(_PC_24)` (x87). `std::rand` is called 224 times and must keep MSVC's sequence. *(2026-12-17: MsRand/MsSrand, ms_rand.h.)* Layout `static_assert`s are in about 40 files. Pointers are squeezed into `uint32_t` (collision, car effects, controls). `long` appears 152 times and `wchar_t` 33 times. The XP firewall goes through COM. The crash report uses `dbghelp`. `build_game.py` is MSVC x86 only (`/arch:IA32`). |
| **rw_data** | Small. A POSIX side (2026-12-15, stream D): files over POSIX descriptors, a recursive mutex, the case-insensitive path layer; `build_rw_data.py --toolchain gcc` links `librw_data.so`, and `--test` checks it against the original DLL's log. | Never built on Linux, macOS or FreeBSD (only by MinGW in POSIX mode). |
| **IJoy** | Optional. The game runs without it. *(2026-12-16: no build of the game calls it, the original's included; it stays a 32-bit Windows DLL, see phase 2.)* | Built on DirectInput 7 with force-feedback effects. |

## Decisions (taken 2026-12-14)

1. **Multiplayer with the original game: kept, for now.** 64-bit and non-Windows builds play
   against original 1.12 clients and servers. That means implementing DirectPlay 8's wire protocol
   ourselves, from Microsoft's published Open Specifications for the DirectPlay 8 core, reliable,
   and host/port enumeration protocols. **Long term, the transport moves to Valve's
   GameNetworkingSockets.** So the transport seam is designed to take GameNetworkingSockets as a
   second implementation, beside DirectPlay 8 (see phase 2).
2. **Voice chat: out of scope.** It never worked properly in the original. No build implements
   DirectPlay Voice. The only requirement is that a port must cope with an original client or
   server that tries to start a voice session: refuse it or ignore it, without disturbing the game
   session. Voice is left for later improvement work, most likely on GameNetworkingSockets.
3. **The engine's editors** (child windows, menus, dialogs) stay Windows-only and are compiled out
   elsewhere.
4. **The reference build** is the 32-bit Windows x87 build, with the original DLLs and the existing
   differential tests. It stays the single reference and must stay bit-identical through every
   step. The 64-bit builds use SSE2 or NEON, so they cannot be bit-exact. They are checked against
   the 32-bit port within a tolerance (see Verification).
5. **User data** (saves, profiles, `log.txt`, the settings that now live in the registry) goes in
   the game folder when it is writable, as today. Otherwise it goes in the XDG directories on Linux
   and FreeBSD, and in `~/Library/Application Support` on macOS.
6. **Build system, for now:** extend the existing `build.py` scripts with one shared toolchain
   module (MSVC x86/x64, clang-cl, GCC/Clang, Apple Clang), following `ls3drf/build.py gcc`. This
   keeps the boundary checks the scripts already run. Readher has suggested CMake, Ninja and Clang
   instead. To keep that move cheap later, the toolchain module keeps each target's sources, flags
   and dependencies in one data file that a `CMakeLists.txt` could be generated from, and the
   boundary checks stay standalone Python scripts that CMake could run as a custom target.
7. **What 64-bit builds ship:** only the portable backends (SDL3, OpenAL Soft, FFmpeg,
   SDL_GPU/GL). Direct3D 8, DirectSound/EAX, DirectInput, DirectShow and Bink stay in the 32-bit
   reference build only. Bink 1's `binkw32` has no 64-bit version anyway.

## Phases

Each phase ends with something that runs. Phases 0–2 happen entirely on Windows, so the existing
test machinery keeps working the whole way.

### Phase 0: groundwork

- **One portability layer.** LS3DRF's `win_types.h`, `layout.h` (`LS3D_LAYOUT32`) and
  `platform/posix`, used by LS3DF, LS3DRF, rw_data, IJoy and `src/`. Off Windows x86,
  calling-convention macros expand to nothing. `ls3df/`, `rw_data/` and `ijoy/` are subtrees of
  their own repositories and must build alone, so the layer cannot live outside them: each keeps
  an identical copy, and `_re/tools/check_shared.py` compares the copies (`win_types.h` and
  `layout.h` so far, in LS3DF and LS3DRF).
- **Bring LS3DF up to LS3DRF's 64-bit work.** This is LS3DRF's carry-over, run backwards. **Done**
  (2026-12-14): the headers, `LS3D_LAYOUT32` on the 175 layout checks a 64-bit build fails,
  `check64`, the `uintptr_t` parameters, the animation `TableShift` and 32-bit note values.
  `check64`'s 64-bit Win32 pass is clean; the 32-bit code is unchanged but for the animation
  loader, and `compare_frame` still matches the original.
- **LS3DF's POSIX-types pass. Done** (2026-12-14): `check64`'s POSIX pass is clean, the SDL3,
  OpenAL and FFmpeg backends included. `win_types.h` declares the Win32 types and `RECT` helpers
  LS3DF's interfaces use; `dx/dsound_types.h` and `dx/dinput_types.h` declare DirectSound's and
  DirectInput's vocabulary with the SDK's values; the Windows-only calls left in the engine
  (`igraph.cpp`'s DirectX check, OS name and COM, `engine.cpp`'s `DllMain`, `version.cpp`'s
  message box, `debug.cpp`'s log path, the driver's bitmap resource, the texture folders' listing,
  `isnd_driver.cpp`'s driver versions) have POSIX branches beside the unchanged Windows code. The
  new header-only `platform/module.h` (module path, INI files, the counter) also fixed the
  `diag/events.h` seam failure: `build.py check` passes again. The 32-bit code differs from
  before only in the diagnostics recorder (standard threads and atomics instead of Win32's), the
  LS3DF.ini reader and the animation loader.
- **LS3DF's `build.py gcc`. Done** (2026-12-14), as LS3DRF's: the POSIX platform
  (`platform/posix`: threads, locks, events, `dlopen`, a window-less clock until SDL3 takes the
  window; the threads, locks and events are `platform/std`'s since 2026-12-16) and the portable backends only, which off Windows are the defaults (OpenGL 3.3 unless
  LS3DF.ini asks for SDL_GPU or the driver has no 3.3 context, OpenAL Soft, FFmpeg, SDL3's input), loading the systems' library
  names. With MinGW it is a check of the POSIX side that refuses MSVC's own C library names (GCC's
  poison): `_stricmp`, `_itoa`, `_mkdir`, `_strdate` and `_aligned_malloc` went behind
  `core/text.h` and POSIX branches. It compiles and links there (32-bit: this machine has no 64-bit
  GCC, no Linux and no WSL distribution). **Still to do:**
  - Built by CI on Ubuntu (x86_64, arm64; GCC and Clang), macOS arm64 and FreeBSD, with the
    dependencies' headers from `tools/build/engine_headers.sh` (2026-12-15); not yet seen to pass.
    Then run it there. Untested so far: the
    POSIX platform's behaviour, the library names, a missing OpenAL or FFmpeg (the device is then
    null, which the engine does not expect).
  - The game's paths keep their backslashes; that is phase 3's file layer.
- **Stream B, first pass. Done** (2026-12-15): the game and the dedicated server compile for x64
  with MSVC (`build_game.py --arch x64`, `hd2ds_sabresquadron/build.py --arch x64`), and their
  32-bit objects are unchanged (every function's instructions and code relocations compared).
  - The game's engine mirror (`src/ls3d/`) has the engines' `layout.h` and `win_types.h` (copies
    checked by `_re/tools/check_shared.py`), no `dllimport` off Windows, and the engine's types
    for `I3D_CALLBACK` (`uintptr_t param1, uint32_t param2`) and IGraph's error callback context.
  - 88 of the game's 144 layout checks, those a 64-bit build fails, became `LS3D_LAYOUT32`.
  - `crash_report.cpp` has a 64-bit branch (dbghelp's `...64` functions, x64's or ARM64's
    registers); `app.cpp` uses the pointer-sized window functions; a gun barrel's frame data
    (`S_FrameData::unknown1C`) holds its `C_SeatWeapon` pointer-sized.
  - **The pointer-width pass. Done** (2026-12-15): every place that cut a pointer to 32 bits is
    pointer-sized now, with the 32-bit objects' instructions unchanged (in a 32-bit build `intptr_t`
    is `int` and `uintptr_t` is `unsigned int`, so the types and the symbols' names are the same).
    - The actors' collision and hit messages (`OnCollision`, `OnCollisionEx`, `Hit`) take
      `T_ActorArg` (`game/actor_arg.h`, `intptr_t`): vectors, the driver, the frame hit.
    - Body commands: `S_BodyCommand::arg1` (the frame of a work animation or an action) and the
      interaction's argument through `S_HumanBody`, `C_HumanWork`, `C_HumanIdle` (`INTERACT_SIT`:
      the chair's frame).
    - The control callbacks' value (`ControlCallback`, `C_Control::Notify`; the chat's line) and
      `C_Control::m_index` (a server list row's entry, the side indicator's zone).
    - The climb target (the ladder), AI tasks 8 and 12 (the order's actor), `ScanProfiles`' context,
      the human's two speech frames.
    - The engine mirror: `I3D_particle_visual::SetRenderState` is LS3DF's `SetParam(int, uintptr_t)`
      (the car effects' colour pointers).
    - A local game's action command sends its member and actor pointers with their high half in a
      64-bit build.
    - Integers kept in a pointer (frame and sound data ids, the firewall thread id, the network
      connection's player slot, bone chain indices) are safe both ways and stay.
  - **The level collision loader. Done** (2026-12-15): `tree.klz`'s mesh block holds the 32-bit
    layouts, with 32-bit offsets where the structures hold pointers. A 32-bit build still reads it in
    place (unchanged); any other build unpacks it into native structures
    (`UnpackCollisionMesh`, `game/collision_file.cpp`, whose file structures have plain size checks).
    - `_re/tools/test_collision.py` extracts the 82 `tree.klz` of the game's archives and compares
      the original's in-place mesh with the unpacked one built for x86 and for x64, every value and
      every cell entry: the same for all 81 readable files. (Missions.dta's
      `Normandy3_MP_Zone\tree.klz` is 16 bytes, shorter than its header: the original reads garbage
      from it, the 64-bit path loads no mesh.) It needs the game's archives, so CI does not run it.
  - **The game's sources on POSIX. Done** (2026-12-15): every `src/` file compiles with POSIX types, the client's
    277 and the server's 272 (`HD2_DEDICATED`), and the 32-bit objects are unchanged (every function's
    instructions and code relocations; `app.obj` only gains debug records). Checked here with MinGW g++ and
    `LS3D_FORCE_POSIX`, with stand-ins for the socket headers MinGW lacks; CI's Linux, macOS and FreeBSD jobs are
    the real check.
    - `common/win_shim.h` replaces `<windows.h>` in the game: on Windows it is `<windows.h>` (`<mmsystem.h>`, which
      renames `PlaySound`, stays where it was, Windows-only); elsewhere it implements the calls the portable code
      makes with the C++ library and POSIX: clocks, `Sleep`, critical sections, threads and events, `GetLastError`,
      the executable's path (with backslashes, as the game's paths), the command line, `GetPrivateProfileIntA`
      (LS3DF's INI reader), message boxes (standard error, the default button), UTF-8 and Latin-1 conversions.
    - `common/registry.h`: the registry off Windows is the settings store (see **Registry** below), `settings.ini` in
      the user data directory, a section per key (`[HKEY_LOCAL_MACHINE\Software\Illusion Softworks\Hidden & Dangerous 2]`),
      `name=text` or `name=hex:..`: the CD key, the language, `LS3D_setup` (without it the defaults: there is no
      setup.exe) and GameSpy's id.
    - `common/crt.h`: `_aligned_malloc`, `_stricmp`, `_strnicmp` off Windows. `net/sockets.h`: Winsock's names over
      BSD sockets (`socklen_t` for the address lengths, `int` on Windows; `select` counts the descriptor).
    - The shared `win_types.h` has a named guard too: the engine's copy and the game's mirror meet in one file.
    - Windows-only, fenced: the game window's procedure, icon, position, single instance and Sticky Keys; COM and
      DirectPlay (off Windows `NetCreateInstance` finds no class, as a Windows without DirectPlay: no hosting or
      joining until the portable transport); Windows XP's firewall; the crash reporter's dbghelp (a signal handler
      writes the report's frame, the signal and the address); the GDI font (the Unicode menu font is not made: it
      needs a rasterizer of its own); `ShowWindow` does nothing (the engine's SDL3 window).
    - Ported: the server's console is the terminal (standard output, commands from standard input); the
      `-autorestart` watchdog uses lock files (`flock`), a FIFO and `posix_spawn`; hosting a dedicated server spawns
      `./hd2ds_sabresquadron`; a POSIX `main` does `WinMain`'s work.
    - Not yet: linking the game on POSIX (its window and input through LS3DF's SDL3 platform), the Unicode font,
      the console window's widgets.
  - Then `long` (LP64) and the Clang checks of the next item.
- **`check64` for the game.** Compile every `src/` file with Clang 64-bit (`-Wshorten-64-to-32
  -Wpointer-to-int-cast -Wint-to-pointer-cast`), once for Windows types and once for POSIX types.
  The warning count is the backlog for phase 1.
- **CI.** Compile-only jobs at first, growing to link and run:
  - Windows x86 MSVC (the reference)
  - Windows x64 MSVC
  - Ubuntu x86_64 GCC and Clang
  - Ubuntu arm64
  - macOS arm64
  - FreeBSD x86_64, in a VM action
- **Common compiler flags for every non-MSVC build:**
  - `-fno-strict-aliasing`
  - `-fsigned-char`, because ARM Linux makes `char` unsigned
  - `-ffp-contract=off`, so GCC on arm64 does not fuse multiply-adds and change results
  - `-fwrapv`, where the original relies on wrap-around

### Phase 1: 64-bit Windows

This is the smallest step that can be run, and it can be tested with tools that already exist.

- **Engine layouts.** Gate every class-layout `static_assert` in LS3DF and the game behind
  `LS3D_LAYOUT32`. Keep the asserts on plain data and on-disk structures for every build.
  `src/ls3d/i3d.h` and `igraph.h` are the game's mirror of the engine's classes, so they must
  follow the engine's 64-bit layouts exactly. A later simplification worth weighing: the game
  includes the engine's own headers instead of a mirror.
- **Pointer-width bugs.** Fix pointers stored in `uint32_t` (`collision.cpp`, `car_effects.cpp`
  `Bits()`, `control.cpp`, and whatever `check64` finds). Change `long` to fixed-width types
  wherever the size matters. This is harmless on Windows (LLP64) but required on LP64 later.
- **What crosses a process or the disk must stay 32-bit.** Audit for structures copied whole that
  contain pointers, `long`, `wchar_t` or `size_t`:
  - save games (`chunk`, `game_save`)
  - net messages (`net_messages`, quantization, replication)
  - `S_LS3DSetup`
  - the 4DS/5DS/scene loaders

  Write them field by field, or give them fixed-width types.
- **Floating point.** Leave out `_controlfp(_PC_24)` where there is no x87. Use `/fp:precise`
  with SSE2. Record each place where the game's behaviour depended on x87 precision (the reviews
  and `x87cmps.py` already list many) and decide whether to emulate it, for example by rounding
  to `float` at the same points. **Done** (2026-12-16):
  - `_controlfp(_PC_24)` is now in the 32-bit x86 build only (`app.cpp`).
  - Where x64 can differ: at 24-bit precision the x87 rounds every addition, product, quotient and
    square root to a float's 24 bits, the port's `double` arithmetic included; SSE2 rounds `float`
    operations the same way, so the port's `float` code gives the same bits. A `double` result
    rounded once to `float` gives the same bits too when its operands are two floats (53 ≥ 2·24 + 2).
    What is left: a float with a `double` constant (`0.6`, `1e-6`, `1 / 1.4f`), a `double` truncated to
    an int, and the x87 transcendentals (FSIN, FPATAN), which the port already works out in `double`.
  - Every such place in the game was listed (275 lines of `double`) and the ones whose result is an
    int, a choice or a saved value were tried exhaustively, x87 at 24 bits against SSE2 doing what
    the x64 code does, in one 32-bit program: the glyph widths (`height * 0.4`), the debriefing's
    stat factor (every `rand()`), the movement spread, every 32-bit speech code (`code * 1e-6`), the
    speech timers to 2^28 ms, and `LogRate` (every positive float): the same but for one `LogRate`
    input of 2.1 billion (x = 2.9e-12, a double rounding no cast can remove). The test is
    `_re/tools/x87_vs_sse2.cpp` (`x87_vs_sse2.bat`, two minutes).
  - One real difference, now emulated: the animation delays (`human_anim_player.cpp`,
    `n * (1 / 1.4f) - 560 * (1 / 1.4f)` and the like) differed in 28% of the delays, by 1 ms. Each
    step is now rounded through a float where there is no x87 (`FPU24`, nothing on x86): the same
    as the x87 for every delay from -10^6 to 10^8 ms.
  - Left at x64's precision: the camera, compass, particles, volumetrics and decorators' `double`
    paths (seen only, never saved or sent). The harnesses already build the port's code with SSE2
    and compare it with the original's x87 within their tolerances (`net_quantization`: 1142 of 1142).
  - `AngleToUnrounded` (`ls3d/math.h`) read LS3DF's `AngleTo` result as `ST0`, which x64 does not
    have: it read the low half of XMM0 with whatever was above it. It is now worked out in the game
    where there is no x87, as the engine does, its acos unrounded: on x64 its float equals LS3DF's
    `AngleTo` for 20 million vector pairs. (On x86 the ported LS3DF, built for SSE2, leaves its
    rounded float in `ST0`, where the original DLL leaves FPATAN's unrounded value: a difference of up
    to one float step against the original, in the 32-bit build only, not changed here.)
- **MSVC library behaviour.** Add `msvc_rand` (MSVC's LCG, per thread as MSVC keeps it) behind
  all 224 `std::rand` calls. Check `msvc_printf` covers every format the game uses, including
  floats. Put `_stricmp`, `_snprintf` and similar in one compatibility header. (The x64 build uses
  MSVC's own library, so its `rand` sequence and formatting are the 32-bit build's: `msvc_rand` and
  the `msvc_printf` check are needed for GCC and Clang, phase 2 on. The compatibility header is
  `common/crt.h`.)
- **Build.** `build_game.py --x64`, LS3DF, LS3DRF and rw_data at x64, and the dependencies (SDL3,
  OpenAL Soft, FFmpeg) built 64-bit.
  - **The x64 game and server link. Done** (2026-12-15), with MSVC, and CI's Windows x64 job builds them. The 32-bit
    builds are unchanged.
    - `--arch x64` builds every piece: `build_rw_data.py`, `ls3df/build.py dll`, `ls3drf/build.py dll`,
      `build_game.py` and `hd2ds_sabresquadron/build.py`. The DLLs go to `build/msvc_x64`, next to x86's `build/msvc`.
    - `LS3D_PORTABLE` (the shared `win_types.h`) is 1 off Windows and in a 64-bit build. LS3DF then picks only the
      portable backends, and the x64 build leaves out the reference ones (Direct3D 8, DirectSound, DirectInput,
      Bink, DirectShow).
    - x64 has no decorated `__stdcall` names. rw_data's exports are its `.def`'s names without the decoration
      (`dtaOpen`, same ordinals). The engines' C++ exports take x64's names: their build matches each x86 name in
      the `.def` to the object symbol with the same undecorated form.
    - `targets.json`'s per-arch link values: x86 keeps the XP subsystem (5.01) and `/SAFESEH:NO`; x64 has neither.
    - **The x64 game starts** (2026-12-15) and plays the intro movie, through SDL3, OpenAL Soft and FFmpeg.
      - Its dependencies, built 64-bit into `deps\<name>-x64` the way the x86 ones were: SDL 3.4.20 and OpenAL Soft
        1.24.3 (CMake, static C runtime), FFmpeg 7.1.1 (the x86 options; Nim's 64-bit MinGW, no assembly), and
        libogg 1.3.6 with libvorbis 1.3.7 (CMake, static C runtime). The game's `ogg.dll`, `vorbis.dll` and
        `vorbisfile.dll` are 32-bit, so x64 brings its own. `ls3df/build.py --arch x64` copies all of them next
        to the DLL (`VORBIS_DIR` for the Xiph ones).
      - Fixed on the way: a 64-bit program sees another `HKEY_LOCAL_MACHINE\Software` from the 32-bit installer's,
        so `common/win_shim.h` opens the 32-bit view (`KEY_WOW64_32KEY`) in a 64-bit build. Without it the CD key
        is "wrong".
      - Fixed on the way: the portable video device was null until the first `IShow::Open`, but `IShow`'s
        constructor already asks it for the video's size. It now starts as a "no video" device, which FFmpeg
        replaces (or which stays without FFmpeg).
    - **The x64 server hosts, and clients join it** (2026-12-15). The x64 server loads Africa1 and runs it; the
      port's 32-bit client and the x64 client join it on LAN and reach the player setup. (Rounds: below.)
      - The game reads some engine fields by offset (`src/ls3d/i3d.h`'s `Field<T>` and the like): the original's
        32-bit ones. Each is now `LS3D_OFFSET(x86, x64)`, and `LS3D_ENGINE(client, server)` where LS3DF's and
        LS3DRF's 64-bit classes differ. `_re/tools/engine_layout.py` finds each offset's engine field in MSVC's
        class layouts of the engines' headers, x86 and x64, and checks the mirror's own members too (`--write`
        writes the x64 offsets; CI's x64 job checks them). `I3D_frame`'s 4-byte packing is now 32-bit only.
      - Fixed on the way: `DPN_APPLICATION_DESC` is 0x60 bytes for 64-bit DirectPlay (its size was the constant
        0x48), and the spawn message read `S_PendingSpawn` as 4-byte slots. The crowd read a car's box at a raw
        offset that the port's own `C_Car` puts elsewhere, also in the 32-bit build: it now reads the vehicle's
        body box by name (the original's field; the 32-bit build changes there, and only there).
      - DirectPlay binds to IPv4 only for the programs listed in `HKLM\SOFTWARE\Microsoft\DirectPlay8\
        IPAddressFamilySettings` (value 2). The 32-bit view (`WOW6432Node`) lists the original programs; a 64-bit
        program reads the 64-bit view, where `HD2DS_Port` is not listed. Unlisted, the x64 server bound an IPv6
        link-local address only and no client reached it. The test above ran it under a listed name.
    - **Rounds played, and a single-player save resumed** (2026-12-15), by script (`_re/tools/send_keys.ps1`'s
      clicks, keys, `fire` and `look`): spawn, walk, turn, fire, reload, and a one-minute round's end into the
      next round's setup. Every pairing: the x64 client on the x64 server, the x64 client on the original
      server, the original 2004 client on the x64 server. In single player the x64 game resumed a save the
      32-bit port had made, Operation Nomad, through its briefing to the squad in their Jeep.
      - Fixed on the way: the window is SDL3's in every portable build (the x64 Win32 window had no input);
        LS3DF allocated a shadow's casters as 8 bytes each, 16 on x64 (the heap broke at the first spawn); the
        stains read the null texture's size at its 32-bit offset (`I3D_texture::GetWidth`, `GetHeight` now);
        the morph's offset in a visual, and engine signatures that only break in 64-bit (see P8 in
        `HD2_Known_Bugs_and_Quirks.md`).
      - AddressSanitizer found the last two: `build_game.py --asan`, with an LS3DF built with `/fsanitize=address`
        added to `ls3df/build.py`'s `cflags`. Still reported, harmless: the projector's `SetColor` reads an
        `S_vector4` from the game's `S_vector` (4 bytes of stack past it, also in 32-bit), and
        `C_NetGame::SetPlayer` copies a name onto itself.
      - A tank driven by script, on Africa5 occupation (a tank stands by the Allied spawn): Space held opens
        the action menu, 1 is the driver's seat; drive and turn; the main gun's seat, a shell fired; out
        again. Every pairing, and the 32-bit port's client on the x64 server too, with no exception logged.
      - Saves both ways: the saved records were checked for a 64-bit layout (every type `C_chunk`'s templates
        write, and each raw `sizeof` write). Two were written as the 64-bit structure: the move request
        (`S_MoveRequest`, with three pointers; a 32-bit save's was skipped, a 64-bit one's misread) and the
        squad order still to be carried out (`S_ActionCommand`: 4 bytes past the 0x40-byte record, its fields
        shifted). Both are now written at the original's offsets in a 64-bit build, the 32-bit code unchanged.
        Tested: in x64, Advance given to the squad and a quick save straight away; the order is in the save as
        the original lays it out, and the squad carries it out after a quick load in x64 and after Resume Game
        in the 32-bit port.
      - Missions picked for what they exercise, each saved and loaded in x64, its x64 save resumed by the
        32-bit port, and (but for Spaghetti Airport) a 32-bit save of it resumed in x64; no exception logged:
        - Spaghetti Airport (Africa1): the opening cutscene; a fuel tank blown up (explosion, debris, the
          charred wreck after a load), and a firefight by the parked aircraft.
        - Iceberg (Arctic4): the guard dogs `pes_1` and `pes_2` and their scripts are in the save; the dogs
          were not reached (they are by the German camp, across the iceberg), so not saved while chasing.
        - Birds of Prey (Africa6): saved and loaded aboard the Ju 88 in the canyon, on its rear gun, with an
          engine burning and the fighters attacking; the scripted flight goes on after every load.
        - Steam Piping (Norway): saved and loaded at the start, under water, with the SAS craft
          (`V_Nor_saslod.scr`) in the save; it was not driven.
      - Not done yet: the dogs saved while chasing; the Norway craft driven, then saved.
    - MSVC x64's 22 narrowing warnings, each checked (2026-12-16) and made explicit: none loses a value. The
      controls' notification value is a pointer only for the chat's line (`CONTROL_NOTIFY_SEND`), which no
      equipment or store callback receives; a human's hit zone is a zone index; a door's or seat's
      interaction argument is a flag or a seat index; the particles' blend is a 32-bit mask. The x64 game and
      server build without warnings.
    - Found on the way (2026-12-16): `IGraph::GetInfo`'s flags were read at +0x2C, the 32-bit offset (the
      engine's copy of `S_IGraphInit`, whose first member is the instance, a pointer: +0x30 on x64). On x64
      the gamma option was always off, and each mission load and save wrote the bit depth's and refresh rate's
      bytes back as IGraph's flags. `S_IGraphInfo` is now the mirror's `S_IGraphInit`. `engine_layout.py` now
      checks every class and structure of `i3d.h` and `igraph.h` that the engine has by the same name, members
      and sizes, in both builds (it found that one; `S_dummyBox` and `S_IGraphInit` broken on purpose were
      caught).
    - Tried again in x64 with these changes: the tank on Africa5 occupation (driven, turned, the gun fired, out
      again) on the x64 server; in Africa1, a resumed save, a grenade thrown, the inventory, the tactical map,
      pause, leaving the mission; the gamma slider in full screen. No exception logged. The 32-bit game's and
      server's code is unchanged: every object's disassembly equals the previous commit's (549 objects).
    - Not tried in x64: windowed mode; launchers and explosives, fixed machine guns, stealth and disguise
      (all played in 32-bit, README); the aqualung and the Norway craft.
- **Milestone.** On Windows, the x64 game plays the README's test list and the x64 server hosts.
  An **original** 32-bit client joins the x64 server, and an x64 client joins the original
  server. This is the first proof that the wire format did not change. Saves move both ways
  between 32- and 64-bit.

### Phase 2: Windows out of the core

This phase still runs on Windows. Everything is built in POSIX mode with MinGW/Clang
(`LS3D_FORCE_POSIX`, as LS3DRF's check DLL already does), so the non-Windows code paths run under
the existing Windows test tools before any other OS is involved.

- **LS3DF's leftovers.** Threads, locks and events move to SDL3 or `std::`. Win32 events stay only
  inside the DirectSound backend. Also cover COM start-up, texture directory listing,
  `MessageBox`, the INI path, the command line and the DX 8.1 check. The editors are compiled out.
  **Done** (2026-12-16; details in `ls3df/docs/platform.md`, "Outside the seam" and "Threads, locks
  and events in the portable builds"):
  - Measured first: in POSIX mode only `platform/win_types.h` could include `<windows.h>`, and every
    item above already had a `!LS3D_POSIX` branch (the POSIX-types pass); what was left were stubs
    and gaps behind them.
  - **Threads, locks and events** are the standard library's (`src/platform/std`, new) in every
    portable build: POSIX and 64-bit Windows, which has no DirectSound. `platform/posix` lost its
    pthreads. Windows' stay in `platform/win32` for the 32-bit reference only (`build.py` leaves
    `platform/std` out of it), where DirectSound sets the events. Terminate is cooperative: the
    thread ends at its next WaitEvent (IShow's Ogg stream is the only one terminated). Fixed on the
    way: IGraph's Close terminated its texture thread after releasing it, a use after free with any
    thread object that is not a Windows handle.
  - **The process** (`platform.h`, POSIX only): `ExecutableDirectory` for the log (the command line's
    directory on Windows; `/proc/self/exe`, `_NSGetExecutablePath`, FreeBSD's `KERN_PROC_PATHNAME`),
    `StopMessage` for the version check (SDL's message box, else the error output; SDL3 is loaded
    as `SDL3.dll` in a MinGW check build too), `SystemReady` in place of the DirectX 8.1 check
    (SDL3, which every window and render device off Windows needs), `FileSystemPath` for the texture
    folders (a third copy of `ci_path.h`, `ls3df/src/platform/posix/`, in `check_shared.py`). COM:
    nothing off Windows uses it. The INI path stays next to the library (`platform/module.h`).
  - **The editors** (child window, window menu, modeless dialogs) are compiled out of POSIX builds:
    IGraph's Init drops `IG_MENU` and `IG_CHILD_WINDOW` there (with a log line), `AddDlg` and
    `DelDlg` return false. Fixed on the way: off Windows SDL3's `RegisterWindowClass` failed (Init
    could never succeed), and the window handle was SDL's Win32 property, null on Linux; it is now
    the `SDL_Window`.
  - **Checked:** `build.py gcc` (MinGW 64-bit, `LS3D_FORCE_POSIX`) compiles; the objects' undefined
    symbols are the C runtime, rw_data, vorbisfile and kernel32's `LoadLibraryA`, `GetProcAddress`,
    `FreeLibrary` and `GetModuleFileNameA`, the MinGW check build's stand-ins for `dlopen` and the
    executable path (declared in `platform/posix` only). LS3DRF's POSIX build likewise (it also had
    MSVC's `_aligned_malloc`: LS3DF's branch carried over; FreeBSD's executable path added). The
    32-bit MSVC objects of both DLLs have the same code as before (every function's instructions
    and code relocations); `check64` passes for both; the x86 tests of both pass. In x64,
    `test_audio_openal` (now given the platform's events where the build has no Windows ones) and
    `test_enhance` pass; LS3DF's other tests need the reference backends or the 32-bit original. The
    standard threads were also tried alone (wake-ups, the 10 ms timeouts, Terminate, the recursive
    lock), built with MSVC x64 and with MinGW.
  - **Not done:** the link of the POSIX-mode DLLs (rw_data and Vorbis built by MinGW: another
    stream). Nothing of this has run off Windows yet. `ls3drf/build.py check` still lists LS3DF
    files changed since `LS3DF_CARRIED` (`d8ced1c`): that predates this work (the 64-bit pass), and
    what applies to LS3DRF of this pass is carried over.
- **Files (rw_data and `os_files`).** Replace Win32 file I/O with POSIX/stdio. Add one
  **case-insensitive path layer** that accepts backslashes, because game data and scripts name
  files in mixed case with `\`. Linux and FreeBSD are case-sensitive, and macOS can be.
  **Done** (2026-12-15, stream D):
  - **The path layer** is `ci_path.h`, header-only, with identical copies in
    `rw_data/src/platform/` and `src/common/` (`check_shared.py` compares them; an engine takes a
    third copy when it needs one). `ci_path::Resolve` turns `\` into `/`, keeps a name that exists
    as written, and otherwise looks each part up in its directory ignoring ASCII case (the exact
    spelling wins among case variants, else the smallest). The first part found in no case ends the
    lookup and the rest is kept as written, so a new file takes its existing directories' spelling.
    Listings are cached per directory with its modification time and reused only while that time
    is unchanged and at least 2 s old, so files created later are found. On Windows `Resolve`
    returns the name unchanged. The resolver takes the file system as an interface:
    `rw_data/tests/test_ci_path.cpp` tests it on a case-sensitive file system in memory, and on the
    real one in a POSIX build.
  - **rw_data.** `dta_posix.{h,cpp}` implement, for `LS3D_POSIX` builds only, the Win32 file
    functions rw_data calls (`CreateFileA`, `ReadFile`, `SetFilePointer`, `MoveFileA`, ...) over POSIX
    descriptors, every name through `ci_path::Resolve`, keeping the behaviours rw_data relies on
    (a directory does not open, `MoveFileA` does not replace a file, a read-only file does not open
    for writing). The DLL's own code is untouched, so the Windows build calls Win32 exactly as before.
    `C_CriticalSection` is a `std::recursive_mutex` there (the lock is re-entered: `dtaCreate`'s
    `AddRef`, the error callback). rw_data has a copy of `win_types.h`, and its `rw_data.h` is now
    the engines' copy (no `thiscall` attribute off 32-bit Windows; `check_shared.py` compares the
    three). `build_rw_data.py` links `librw_data.so` / `.dylib` with GCC and Clang, and `--test` runs
    `test_ci_path` and `test_dta`: the library on an archive packed by `dta_pack.py`, read whole, in
    pieces and with seeks, disk files under names in other cases, writes direct and through `.tmp`,
    a file log, FQL recording and playback. Its log must equal `rw_data/tests/test_dta.expected`,
    which the original `rw_data.dll` wrote; the MSVC run also runs the original (from PATH or
    `RW_DATA_ORIGINAL`) and compares.
  - **64-bit audit of rw_data:** nothing to change. No pointer is kept in an integer, no `long`,
    `wchar_t` or `size_t` crosses the disk; the archive structures (`S_DtaFileEntry`, 0x1C,
    `S_DtaFileHeader`, 0x20 with its `FILETIME` of two `DWORD`s) are fixed-width with size asserts;
    handles are `int` indexes; positions stay 32-bit as the format is. Clang's
    `-Wshorten-64-to-32 -Wpointer-to-int-cast -Wint-to-pointer-cast` find nothing.
  - **`os_files`** has POSIX branches beside the unchanged Windows code: `mkdir`, `chdir`,
    `getcwd`, `rmdir`, `unlink`, `chmod` (only the read-only attribute means something), rename
    without replacing, and `_findfirst`/`_findnext` over `readdir` with Windows' wildcards matched
    ignoring case (`*.*` matches every name), all through `ci_path::Resolve`. Off Windows
    `os_files.h` declares `_finddata_t`, its `_A_*` attributes and the `FILE_ATTRIBUTE_*` values the
    callers pass.
  - **Checked:** the 32-bit MSVC `rw_data.dll`'s disassembly is identical to before, and every
    object's code too (only `.debug$S` grew); the game's `os_files.obj` is identical once MSVC's
    anonymous-namespace hashes are normalised. `build_rw_data.py --test`: the port's log equals the
    original DLL's and `test_dta.expected`. The POSIX side built by `build_rw_data.py --toolchain gcc
    --test` with MinGW g++ 11, 32- and 64-bit (`CXXFLAGS=-DLS3D_FORCE_POSIX`): no warnings, both tests
    pass, and its log equals the original's. Clang 23 with the 64-bit warnings above, against the
    64-bit MinGW headers: clean. `os_files`' POSIX side passed an ad hoc test with both MinGWs.
  - **Still to do:**
    - Build and run on Linux, macOS and FreeBSD (CI's `build_rw_data.py --toolchain gcc|clang` jobs;
      add `--test` once they pass). There is no Linux sysroot on the Windows machine, so Clang's
      `--target=x86_64-linux-gnu` check could not run there; the MinGW builds stand in for it, and
      they see a case-insensitive file system, so only the in-memory tests exercise the lookup.
    - The game's other file users go around `os_files` and rw_data: `app.cpp`, `crash_report.cpp`,
      `mp_settings.cpp`, `resource_cache.cpp` (directory attributes), `net_game.cpp`,
      `net_console_commands.cpp` and `net_autorestart.cpp` (a named pipe). They need
      `ci_path::Resolve` or `os_files` calls. In the engines: `debug.cpp` (both),
      `igraph_image.cpp`, `fixed_device.cpp`, `gfx_recorder.cpp`, and the texture folders' listing.
    - User data in XDG / Application Support when the game folder is not writable (decision 5): the directory is
      chosen (2026-12-16); only `settings.ini` uses it so far.
      - `common/user_data.h` (portable builds, header-only): `user_data::Directory()` is the executable's folder when a
        file can be made there (tried, not guessed from permissions). Otherwise it is `$XDG_DATA_HOME/HD2SabreSquadron/`,
        or `~/.local/share/HD2SabreSquadron/` when `XDG_DATA_HOME` is unset or relative, on Linux and FreeBSD;
        `~/Library/Application Support/HD2SabreSquadron/` on macOS; and `%APPDATA%\HD2SabreSquadron\` on 64-bit
        Windows. The fallback is created when first needed. `user_data::Path(name)` gives a file in it.
      - The other writers, none moved yet. Each still writes relative to the working directory (the game folder) or
        beside the executable or DLL:
        - **Profiles and saves** (`PlayersProfiles\...`): `profile.sav` and `Options.bin` (`player_profile.cpp`),
          saved games and quicksaves (`game_app.cpp` through `C_GameProfile::GetProfileDirectory`), `usernames.sav`,
          the loadout presets, `MPSetings.sav` and `ServerList.bin` (`mp_game_setup.cpp`). The folder's name is a
          literal in three files (`player_profile.cpp`, `profile.cpp`, `mp_game_setup.cpp`), and its directory work
          (make, rename, delete, list) goes through `SetWorkingDirectory` (`config_file.cpp`), which changes into
          the game folder plus `PlayersProfiles`. To move them: one `ProfilesDirectory()` from
          `user_data::Path("PlayersProfiles")` for the three literals and `SetWorkingDirectory`. Readers and
          writers share those names, so the readers follow. `SetWorkingDirectory(nullptr)` must still return to the
          game folder, because the assets load from the working directory. Existing players need a one-time copy
          from `<game>\PlayersProfiles`.
        - **`game.cfg`** (`profile_misc.cpp`): it is read from the game folder's absolute path but written as a
          relative name. Both sides would use `user_data::Path` (one line each).
        - **`window.cfg`** (`app.cpp`, Windows-only): both its reader and its writer are in one function.
        - **Screenshots** (`<computer name>[NNNN].tga`, `app.cpp`, written by LS3DF's `SaveShot`): one prefix,
          including the probe for a free name.
        - **Crash reports** (`<exe>.RPT` beside the executable, `crash_report.cpp`): one line. The directory must be
          chosen before a crash, so `Directory()` should be called at start-up.
        - **`log.txt`** (LS3DF `core/debug.cpp`, LS3DRF `core/debug.cpp` through `platform::LogDirectory`): the
          engines cannot include the game's header. The game would pass the directory to them, or their platform
          layers would get their own copy of the choice.
        - **The server's description file** (`XDServer_<port>.txt` or `mpdesc.txt`, `mp_settings.cpp`): its writer,
          the `-exec` reader (`net_console_commands.cpp`), the `-autorestart` watchdog's command line
          (`net_autorestart.cpp`) and its deletion (`net_game.cpp`) must all agree on the path.
        - Left where they are: LS3DF's texture caches under `Maps\` and `Missions\<mission>\items.dat`, which
          sit in the install's asset tree and are read back from there. Also the opt-in diagnostics
          (`HD2_events.csv`, `LS3DF_*`, frame captures, `LS3DF_render.log`), written beside the module.
    - `dtaGetPackDirectAccess` returns a handle only rw_data's own POSIX functions understand (no
      caller in the port uses it).
    - Case folding is ASCII only: names with letters of the game's code page (cp1250) outside A–Z
      must match their case exactly.
- **Registry.** Put the four registry users behind a settings store: an INI file in the user data
  directory. On Windows, its first run imports the existing registry values.
  - **Changed** (2026-12-22, the in-game settings menu's first step): the portable builds no longer read the registry
    at all, on Windows too, and no longer run setup.exe. `settings.ini` is the only store; the set-up is its
    `[Display]` and `[Sound]` keys and the language `[Game] Language` (`game/setup_settings.h`); an `LS3D_setup` value
    an earlier build imported is converted to those keys once. `LS3DF.ini` and `HD2_Improved.ini` are taken into it
    on the first run (`ls3df/docs/ls3df_ini.md`). GOG's language tool and setup.exe change only the 32-bit build. The
    import described below is gone.
  - **Done** (2026-12-16). The portable builds (`LS3D_PORTABLE`: 64-bit Windows and POSIX) keep the game's registry
    values in `settings.ini` in the user data directory; the 32-bit reference build calls the registry as before.
    - `common/settings_store.h`: the store. One section per registry key, named as its full path
      (`[HKEY_LOCAL_MACHINE\Software\Illusion Softworks\Hidden & Dangerous 2]`), one line per value as `.reg` files
      write them: `name=text` for a one-line `REG_SZ`, `name=hex:..` for `REG_BINARY`, `name=hex(<type>):..` for any
      other type (and a string with a line break), `@=` for a key's default value. Names ignore case; a section or
      value named twice is merged; setting a value rewrites the file. Its users: the CD key (`net_console.cpp`
      `GetCDKey`, the client's and the server's), the language (`profile.cpp`, which off Windows read English
      before: it now reads the store), `LS3D_setup` (`app.cpp`) and GameSpy's id (`gamespy_util.cpp` `GetUniqueId`,
      `HKCU\Software\GameSpy\GameSpy 3D\Registration`). `hd2ds_sabresquadron/` has no registry users of its own.
    - On Windows the first run (no `settings.ini` yet) imports
      `HKLM\Software\Illusion Softworks\Hidden & Dangerous 2` and `HKCU\Software\GameSpy\GameSpy 3D\Registration`
      whole, in the registry's 32-bit view (`KEY_WOW64_32KEY`, where the 32-bit installer and setup.exe write). Later
      a key or value the file lacks is still looked up in the registry and kept (setup.exe, which the game runs when
      `LS3D_setup` is missing, writes it after the first run). The file wins over the registry, and the store never
      writes to the registry: a 64-bit build no longer writes GameSpy's id to HKCU. A setup.exe run by hand after
      `LS3D_setup` is in the file is not seen: delete that line to import it again.
    - `common/registry.h` keeps the callers unchanged: in a portable build function-like macros send
      `RegOpenKeyExA`, `RegOpenKeyA`, `RegCreateKeyExA`, `RegCloseKey`, `RegQueryValueExA` and `RegSetValueExA` to
      the store, with Windows' semantics for the sizes (`ERROR_MORE_DATA`, a string's terminator). `common/win_shim.h`
      includes it for 64-bit Windows (it replaces the `KEY_WOW64_32KEY` wrappers) and off Windows.
    - **Checked:** `_re/tools/test_settings_store.py` builds `test_settings_store.cpp` and runs it: with MSVC x64
      (106 checks: the file's text, the store, the user data directory, the game's registry calls, and the import of a
      test key made under `HKCU\Software\HD2SettingsStoreTest` and deleted after: the first run, the file winning,
      missing keys and values found later), and with MinGW g++ and `LS3D_FORCE_POSIX` (73 checks, no registry). The
      32-bit game's and server's objects (277 and 272) have the same instructions and code relocations as before
      (`dumpbin /disasm /relocations`, MSVC's anonymous-namespace hashes normalised, the section-size summary and the
      debug sections' `SECREL`/`SECTION` relocations left out). MSVC x64 builds the game (linked) and the server;
      MinGW's POSIX compile fails only in the 19 files of the socket header, as before. The x64 game in
      `H:\HD2_PortRun64` imported both keys on its first run and started; with a wrong key put in `settings.ini` only
      it stopped with "Wrong CDKey" (-3000); with the imported key back it started again.
- **Sockets.** A thin layer over Winsock and BSD sockets (`closesocket`, error codes, `ioctlsocket`,
  `WSAStartup`) for GameSpy and the net code. **In POSIX mode on Windows** (2026-12-16) `src/net/sockets.h`
  declares Winsock itself (`<winsock2.h>` brings `windows.h`'s types, which clash with `win_types.h`) and links
  `ws2_32`; on the other systems it is BSD sockets.
- **DirectPlay 8 (the largest item and the highest risk; can start right away).**
  - A `net::Transport` seam over the roughly 15 DirectPlay calls in `net_session` and `net_game`
    (`Host`, `Connect`, `EnumHosts`, `SendTo`, `GetConnectionInfo`, `DestroyClient`, and so on),
    with the real `dpnet.dll` behind it on Windows.
  - The seam is shaped so GameNetworkingSockets fits behind it later without touching the game.
    It speaks in connection handles, messages sent reliably or unreliably, and connection events
    delivered on the game's thread. DirectPlay's own types (`DPNID`, `IDirectPlay8Address`, its
    message structures and callbacks) stay inside the DirectPlay implementations. Finding a server
    (LAN enumeration, GameSpy) stays separate from the transport, because GameNetworkingSockets
    has no LAN enumeration of its own.
  - Then a native implementation of the DirectPlay 8 protocol, built from the Open
    Specifications.
    - **Done (2026-12-16), x64 tested.** `src/net/transport_native*.{h,cpp}`, chosen with
      `-nettransport=native|dplay8` (native is the default off Windows). An original 1.12 client
      joined the x64 DS on the native transport, spawned and played in Africa1, and left cleanly.
      The x64 game on the native transport found the original DS on the LAN, joined, spawned and
      played. The 32-bit build's objects are unchanged. Details, the interoperability notes and
      what is not yet tested are in `src/net/transport.md`.
  - Verify it the way this project verifies everything. Run the port's transport against Windows'
    own DirectPlay, both as host and as client, with the 32-bit game on Windows. Use the existing
    DS packet tools (`ds_packets.py`, `ds_relay.py`, `ds_compare.py`) to compare traffic.
  - The NAT helper (`dpnhpast`) and the XP firewall code (HNetCfg COM) stay Windows-only, or are
    dropped.
- **Voice.** Off in every port build (decision 2). `net_voice.cpp` is compiled out or stubbed.
  The native transport refuses or ignores the voice traffic of original peers, and a test with an
  original client that has voice switched on confirms the game session is unaffected.
    - **Done** (2026-12-16). The native transport refuses a voice connection as a server hosting no voice session
      does (`DVERR_NOTHOSTING`, [MC-DPLVP]), and a native server tells its clients the session has no voice
      (`TransportCarriesVoice`), so they start none. Tested with `voicechat gsm` in the server's config both ways:
      the original 32-bit server hosted with it and a POSIX-mode client joined, spawned and moved; a POSIX-mode
      server hosted with it and the original 32-bit client joined, spawned and moved. Windows 11's DirectPlay has
      no DirectPlay Voice (`dpnet.dll` only, no `dpvoice.dll`): the original's voice server and client fail to
      start there and the game goes on without them, so an original peer that really opens a voice session needs
      an older Windows.
- **Text and characters.** DirectPlay's strings are UTF-16: use `char16_t` there, not `wchar_t`
  (which is 4 bytes on POSIX). SDL's UTF-8 text input is converted to the game's code page, which
  the SDL3 backend already does for Windows' ANSI code page. That conversion needs its own table
  off Windows.
    - **Done** (2026-12-16). The game keeps `wchar_t` inside; the only place it meets the wire is the transport,
      and the native one converts to UTF-16LE and back there (`ToUtf16`, surrogate pairs for a 4-byte
      `wchar_t`). The ANSI page off Windows is Windows-1252 (it was Latin-1), the page of every language the game
      ships with a byte font (English, French, German, Italian, Spanish); Russian and Japanese use the UTF-8 font,
      and Russian typing off Windows would need Windows-1251 (no such version is installed here). The game's
      `MultiByteToWideChar`/`WideCharToMultiByte` (`common/win_shim.h`) and LS3DF's SDL3 backends in POSIX mode
      (`platform/sdl3/ansi_page.h`: the typed characters, the window's title, the key names, which were copied
      byte by byte) use it. Both match Windows' own Windows-1252 conversion for all 255 bytes and both
      directions, and refuse the same characters. The 32-bit objects are unchanged.
- **Crash report.** `dbghelp` on Windows. Elsewhere, a signal handler with a `backtrace()` /
  libunwind stack in the same `.RPT` format.
    - **Done** (2026-12-16). The signal handler (SIGSEGV, SIGBUS, SIGFPE, SIGILL, SIGABRT; on a stack of its own,
      so a stack overflow is reported) writes the Windows report's parts: the machine and build line, the signal as
      the exception it stands for (`C0000005 ACCESS_VIOLATION`, ...) and the signal itself, the fault's module and
      offset, PC/SP/FP from the signal's context (Linux, FreeBSD and macOS, x86-64 and arm64), and the call stack
      from `_Unwind_Backtrace` with `dladdr`'s modules, offsets and exported symbols (lines come from `addr2line`).
      Fixed on the way: `OnFatalError` named the file from a backslashed path with no extension, which off Windows
      would have written a file named with backslashes into the working folder; it is `<exe>.RPT` beside the
      executable now. `_re/tools/test_crash_report.py` crashes a child three ways (a null write, `abort()`, a stack
      overflow) and checks its report; CI runs it in the Linux, macOS and FreeBSD jobs (on Windows it only builds).
- **IJoy.** An SDL3 joystick and haptic backend behind IJoy's interface, or IJoy left out on
  non-Windows systems. It is optional today.
    - **Left out** (2026-12-16), everywhere but the 32-bit Windows folder it ships in. The original 1.12 executable
      imports `CreateJoyBase` but never calls it, and the joysticks' list the controls read is never filled (the
      options' joystick page is hidden), so no build of the game uses a joystick; the port does not import IJoy at
      all. A joystick for the port would be a new feature (SDL3's gamepad API over the controls' bindings), not a
      port of IJoy.
- **First run in POSIX mode** (2026-12-16). The game, the server, LS3DF and LS3DRF built by MinGW-w64 g++ 11
  (x64) with `LS3D_FORCE_POSIX`; LS3DF loads SDL3, OpenAL Soft and FFmpeg under their Linux names (Windows DLLs
  copied to those names, which the MinGW `dlopen` shim opens). The game plays: intro movie, main menu, a resumed
  single-player save (Africa1), and quits cleanly. The server starts from its command line and takes console
  commands from stdin, and stops at "DirectX 8 not installed": no transport yet in POSIX mode (DirectPlay above).
  What running it found, all fixed:
    - **The engine's virtual destructor.** The Itanium C++ ABI (GCC's and Clang's, every system but Windows)
      gives a virtual destructor two table slots, MSVC one, so every slot after the frame's and the material's
      destructor moved by one. `src/ls3d/i3d.h`'s `I3D_SLOT_DTOR` adds the second slot outside MSVC, and
      `I3D_SLOT_INDEX` does the same for the slots `human_stains.cpp` calls through the raw table.
      `_re/tools/engine_vtables.py` compares the mirror's tables with the engines' (client and server) in both
      ABIs: Clang's `-fdump-vtable-layouts` against MSVC x64's class report.
    - **Tail padding.** The Itanium ABI puts a subclass's first member in its base's tail padding, where MSVC
      starts after the padding. The engine classes the game reads past (`I3D_frame`, `I3D_material`,
      `I3D_object`, `I3D_singlemesh`, `C_morph`, `ISND_sound`) name their 4 bytes of 64-bit tail padding
      (`paddingTail`, not in a 32-bit build); `_re/tools/engine_layout.py` checks the Itanium offsets too.
    - **No window** on any POSIX system: the SDL3 window's `RegisterWindowClass` asked the headless default,
      which refuses. It succeeds in POSIX mode now.
    - **In the MinGW build only:** the game's folder (`GetModuleFileNameA`) and the command line
      (`GetCommandLineA`) were empty; they come from the C library's `_pgmptr` and `__argv`.
    - Settings: `registry.ini` beside the executable (`src/common/registry.h`), here exported from this PC's
      registry. (Since the settings store it is `settings.ini` in the user data directory, in the same format: the
      run folder's is a copy of `registry.ini`. A POSIX build has no registry to import from.)
  The run folder is `H:\HD2_PortRunPosix` (the game's files linked or copied, the port's binaries and the
  renamed DLLs). The 32-bit objects are unchanged (549, every function's instructions and relocations equal
  HEAD's).
    - **The gnu link** (2026-12-16): `build_game.py` and the server's `build.py` link with GCC and Clang (and MinGW)
      against the engine's and rw_data's shared libraries, which each library's `gnu_lib` in `targets.json` locates
      (or `LS3DF_LIB`, `LS3DRF_LIB`, `RW_DATA_LIB`); off Windows the executables find them beside themselves
      (rpath). In POSIX mode on Windows, rw_data is MinGW's own now (`build_rw_data.py --toolchain gcc` with
      `LS3D_FORCE_POSIX`): the game reads its archives through it and resumes the save. CI still compiles only.
    - **Together** (2026-12-16): the native DirectPlay 8 transport, LS3DF's leftovers and the settings store merged
      into one branch. The 32-bit objects are unchanged (game 277, server 272, LS3DF 94, LS3DRF 46: instructions and
      relocations equal the merge base's); the transport's three new files compile to nothing there. MSVC x64: the
      game imports the registry into `settings.ini` and resumes the save; an x64 client joins an x64 server with
      `-nettransport=native` on both. POSIX mode (MinGW; the engines with `build.py gcc --arch x64`, which links
      rw_data's x64 import library): the game resumes the save; the server hosts on the native transport by default
      (UDP 31567 and 31568); an MSVC x64 client on `dpnet.dll` joins it, and a POSIX-mode client joins it, spawns
      and walks.
- **Milestone.** On Windows, the whole program set built in POSIX mode plays and hosts. The native
  DirectPlay transport interoperates with `dpnet.dll`. *(Reached 2026-12-16, with every item above done or
  decided. Nothing of it has run off Windows yet: that is phase 3.)*

### Phase 3: Linux (x86_64, then arm64)

- GCC or Clang. The libraries are `libls3df.so`, `libls3drf.so` and `librw_data.so`, with
  `$ORIGIN` rpath. The game and the engine must be built by compilers with the same C++ ABI
  (Itanium), which is no change in practice.
- Without `DllMain`, the engine starts from a static object, linked so that it initialises last
  (LS3DRF's way).
- Rendering is SDL_GPU on Vulkan (SPIR-V shaders already built), with OpenGL 3.3 as the fallback.
  Sound is OpenAL Soft, and video is FFmpeg (LGPL, dynamic).
- Game data comes from an installed copy (GOG, or Steam's files): run from that folder, or with
  `--data DIR`.
- Run the harness suites natively. Play the README's checklist. Multiplayer in every pairing: a
  Linux client and a Linux server against original Windows clients and servers.
- Packaging: a tarball first. An AppImage or Flatpak, or the Steam Linux Runtime, later.

*(2026-12-17, x86_64 on Linux Mint 22.3 (Intel HD 630 and a GTX 1070 on NVK): CI links the game and
the server with GCC and packages `hd2-port-linux-<arch>.tar.gz` (the executables, the three libraries,
SDL3 and a Bink-only FFmpeg 7.1; tools/build/package.py and linux_bundle.sh). The server hosts; the
client draws through OpenGL and SDL_GPU on Vulkan, plays sound, takes the keyboard and the mouse, spawns
and plays. Multiplayer works in every pairing tried: Linux client and server with each other, with the
original Windows client and server, and with the x64 Windows port. Fixed on the way: the libraries'
SONAMEs; the CD key's `%I64x`; SPIR-V kept in the repository (ls3df/src/gfx/sdlgpu/spirv) for builds
without dxc; a windowed back buffer the window's size; Microsoft's `rand()` everywhere (ms_rand.h:
glibc's RAND_MAX broke `RandFloat` and the first-person animations); the default user presets without
a profile; movies opened by the file system's name (FFmpeg bypassed the path layer), and they
play; a fullscreen size the display lacks drawn at that size, pillarboxed; the menus, HUD and loader screen kept to their 4:3 layout in a
16:9 size (stretched alike, not cut); SIGTERM and SIGINT close the game. Open: the harness suites and the README checklist (arm64: played on a Raspberry Pi 5, below)
not run.)*

*(2026-12-17, the harness suites natively on Linux Mint 22.3, x86_64, g++ 13.3: `run_suites.py` runs on POSIX
hosts, each suite's `.bat` translated by `_re/harness/posix_bat.py` (set, cd, pushd, if, copy, del, the g++ lines
without the Windows libraries and link options, the test's run); `--portable` chooses the suites that need neither
the original executable nor MSVC. Of those 44, 43 pass: the 12 vehicle_setup builds (every checker 0 models
differing), car_tables, checkpoints, vehicle_params, net_quantization, the 9 net suites, the 10 script_module ones,
shots, equipment, items, items.human, actors, collision, physics and profile. mp_setup reports its map lists missing
(`--mp-data`: they are not on the Windows machine either). On 32-bit Windows (MinGW) the same 43 pass but
net.firewall, whose 5 failing checks of the XP firewall are older than this work; at least 20 of them crashed or did
not build there before: the tests had fallen behind `I3D_SLOT_DTOR`'s second
destructor slot, the 1.12-improved fixes (`improved_options.cpp` not linked, changed behaviour) and the 4:3 cameras.
The tests' 32-bit assumptions became `LS3D_OFFSET`, `I3D_SLOT_INDEX`, `offsetof` and pointer-sized values; a few
checks of Windows-only behaviour (GDI fonts, the XP firewall, SEH and dbghelp, Windows file sharing and read-only
folders) run on Windows only and print a note elsewhere. Game fixes found on the way: `GetTickCount` and
`timeGetTime` counted from the process's start, not the system's (GameSpy's first heartbeat, activity stamps);
`DPNERR_*` and `E_PENDING` were positive where `long` has 64 bits (the native transport's refusals and a pending
connect taken for success and failure); `FD_SET` of a closed socket aborted under glibc; GameSpy's keep-alive went
out at once with a 1 ms tick. The 203 suites that call the original executable in-process report it missing off
32-bit Windows: they wait for the golden traces (Verification, 2). Seen on Windows and older than this work:
the human suites crash at start.)*

### Phase 4: FreeBSD (x86_64)

Mostly the Linux build. The differences:

- the executable's path (`sysctl KERN_PROC_PATHNAME` instead of `/proc/self/exe`)
- no Linux-only APIs (use `poll`, not `epoll`, and no `eventfd`)
- the dependencies come from ports and pkg; Vulkan from Mesa or NVIDIA's driver
- CI in a FreeBSD VM

arm64 is optional.

*(2026-12-17: deferred. The only FreeBSD machine at hand runs without a desktop, as a server, so the
client cannot be played there. The plan for it is the dedicated server alone, once the server's console
is moved from its drawn console window to stdin, stdout and stderr (done: the server's default everywhere; `-window`
on Windows for the original's window). CI keeps
compiling the engine and the game for FreeBSD meanwhile.)*

*(2026-12-17: the dedicated server runs on FreeBSD 14.5 (x86_64, a VM, base clang 21). `rw_data`, `LS3DRF` and
the server built and linked with no change; `ldd` shows only the two libraries and the base system's. In a run
folder copied from the original install it loads Africa5 (occupation), listens on UDP 31567/31568, answers
`help` and `listplayers` on stdin, and the Linux client on Mint joined it and was sent the game's state; the original client on Windows joined and played on it (by hand). `quit`,
SIGTERM and SIGINT each end it within a second, with no crash report; with stdin at `/dev/null` it keeps running.
CI now links the server in its FreeBSD job. The client remains untested there.)*

*(arm64, Linux and FreeBSD alike: no arm64 hardware is at hand. CI builds and packages Linux arm64 and
runs its crash-report test there; the game itself has not run on arm64.)*

*(2026-12-18: Linux arm64 tested by a colleague on a Raspberry Pi 5: CI's arm64 package plays. Its GPU's
driver (Mesa's V3D) gives OpenGL 3.1 at most, so the OpenGL renderer could not start and `[Render] SDLGPU=1`
(Vulkan) was needed. Since then the portable builds try for OpenGL's 3.3 context when they make the window
and, without one, draw through SDL_GPU on their own (`platform/sdl3`; checked on Mint with Mesa held to 3.1).)*

### Phase 5: macOS (arm64 and x86_64)

- SDL_GPU on Metal. This needs **MSL shaders**: add SPIR-V → MSL through SPIRV-Cross or
  SDL_shadercross in `build_shaders()`. OpenGL 3.3 core works as a fallback, on macOS's 4.1.
- Dylibs with `@rpath`/`@loader_path`. A `.app` bundle, universal2 via `lipo`, code signing and
  notarisation.
- High-DPI scaling, the mouse's relative mode, the case-insensitive file system by default (the
  path layer must not depend on it).
- No x86 on arm64: `cpu.cpp`/`fpu.h` (CPUID, x87 control words) get portable versions. There are
  no SSE intrinsics to replace (`os_files.h`, the one other hit, has none: its `<io.h>` is now
  Windows-only).

*(2026-12-17: no Mac is at hand, so nothing here can be played or tested. CI compiles the engine and the
game on macOS arm64 and runs the crash-report test. What can be done without one is build work only:
linking and packaging in CI, and the MSL shaders.)*

## Verification

1. **32-bit reference.** Every change keeps the 32-bit Windows build passing the differential tests
   against the original DLLs, and the DS packet and console comparisons. A refactor that changes
   32-bit behaviour fails here.
2. **64-bit against 32-bit.** The current tests load the original 32-bit DLLs into the same
   process, which a 64-bit process cannot do. So:
   - the 32-bit harnesses record **golden traces** (operations and results) to files
   - the 64-bit builds on each OS replay them
   - integer and logic results must match exactly; floats within a tolerance in ULPs
   - physics and AI scenarios are compared over time, within a tolerance
3. **Frame captures.** `test_render_replay` runs on every OS and backend against the Direct3D 8
   pictures, as phase 3 of LS3DF already does on Windows.
4. **Interoperability.** Save games exchanged between builds. Multiplayer in every pairing of
   original, 32-bit port and 64-bit port across operating systems.
5. **Play tests.** The README's list on each OS and architecture.

## Work streams that can run in parallel

| Stream | Depends on |
|---|---|
| A. Shared portability layer, and LS3DF given LS3DRF's 64-bit work | — |
| B. Game `check64` audit and its fixes (layouts, pointer widths, `long`, `msvc_rand`) | A's headers |
| C. `net::Transport` seam, then the native DirectPlay 8 protocol | — (fully independent) |
| D. rw_data and `os_files` on POSIX, with the case-insensitive path layer (done on Windows, 2026-12-15; see phase 2's Files) | A's headers |
| E. Toolchain module in `build.py`, and CI | — |
| F. MSL shaders, macOS packaging | E |

C carries the most risk and is the longest. Start it first.

## Later: GameNetworkingSockets

This comes after the phases above, when compatibility with the original game is no longer needed.
GameNetworkingSockets goes behind the same `net::Transport` seam as a second implementation,
chosen at start-up as LS3DF's backends are. DirectPlay 8 stays available as long as anyone plays
with the original game. Voice chat, if it comes back, belongs on this transport.

## Risks

- **DirectPlay 8 protocol fidelity.** Timing, retries and keep-alives must match closely enough
  for original clients. Mitigation: differential testing against `dpnet.dll` on Windows, before
  any other OS is involved.
- **Hidden x87 dependence.** Gameplay that only works because of 80-bit or 24-bit precision, such
  as comparisons at thresholds or accumulated physics. Mitigation: golden-trace tolerance tests,
  and the x87 list from the reviews.
- **The engine mirror drifting.** The game's `src/ls3d` headers diverging from the 64-bit engine.
  Mitigation: layout checks shared between the two, or one header.
- **Licences.** FFmpeg stays LGPL and dynamic. OpenAL Soft is LGPL. SDL3 is zlib.
