# Dedicated server review

The client's suites prove the port against `HD2_SabreSquadron.exe`. This review carries that to the dedicated server,
`HD2DS_SabreSquadron.exe`: a server function counts as tested when its original matches the client's and the port
compiles the same for both builds; the rest is tested against the server exe or read. The sorting is in
`DS_INVENTORY.md` (phase 0); the parts below follow it.

## Phase 0: the inventory (2026-12-09)

`_re/tools/ds_compare.py` pairs the client's and the server's original functions (the `(DS 0x...)` marks of `src/`,
then calls, vtables, unique fingerprints and link order: 9,850 pairs) and compares them instruction by instruction;
`ds_port_compare.py` compiles the port as client and as server (`/FAs` listings) and compares each function;
`ds_inventory.py` joins them into `DS_INVENTORY.md`: groups A (6,059, covered by the client's suites), A2 (357,
layout only), B (312, server versions to test), C (366) and C2 (60) to read, D (69, server only), E (368 unpaired
server functions), F (98 stand-ins), N (2,674 not in `src/`).

## Part 1: LS3DRF's slots and offsets (group A2, 2026-12-09)

`_re/tools/ds_slots.py`: in each group A2 pair, the numbers the server's original changes (vtable slots of calls, the
displacements of other memory operands) against the changes the port's server build makes.

- **Slot calls: all 224 agree.** 151 in the same function; 71 in a helper the port moved the call into
  (`physics::HierarchyBound` and the like: the same change elsewhere in the server build); 2 checked by hand (the
  scene's `Open`, slot 0xF4 -> 0xF0, in `C_MissionLoader::LoadScene` and `C_LoaderScreen::Start`: the port loads the
  slot into a register first). None is kept at the client's slot or moved to another.
- **Other offsets: the game's own objects.** The car's fields from +0x5B0 on are 0x20 lower in the server (a member
  0x20 smaller in it), the sound module's 8 lower, the projectile shot's 0xA0 lower, a GameSpy thread-local at +0x104
  (the server's TLS block is larger). The port keeps its own (the client's) layout for its own objects, so they do not
  change what it does; the engine's own fields (the scene's, the light's) are read through `src/ls3d` accessors and
  agree where the port has them.
- **Group A2 is therefore covered by the client's suites, as group A.**
- A slot loaded into a register (`mov ecx, [eax+N]` ... `call ecx`) and the compiler's temporaries made most of the
  first run's apparent differences; the tool counts the first as a call and the port compare ignores the second.

## Part 2: the harness's server mode, first baseline (2026-12-09)

`_re/harness/ds_translate.py` runs the client's suites against the server's original: it copies `src/`, the DLL
ports and `_re/harness/` to a work folder, rewrites every client address in the harness copy to the server's (the
pair map for functions, the same instruction in a pair of equal length for addresses inside one, imports by name,
`ds_compare.py`'s voted data map for globals and the nearest vote's delta between them), points the harness's
`LS3DF.dll` lookups at `LS3DRF.dll`, compiles the suites' port side with `-DHD2_DEDICATED`
(`ds_server_stubs.cpp`: the autorestart watchdog's calls) and runs them with `HD2_ORIGINAL_EXE` set to the server.
`--all` runs every suite through the copy's `run_suites.py`; `ds_bats.json` lists, per suite, the original
functions it reaches and their `ds_compare` verdicts, and `absent.json` the client functions the server lacks.

A client function with no server counterpart becomes a sentinel address in the null page (one per function), so a
suite that reaches one faults at an address naming it; `RedirectOriginal` and `RestoreOriginal` skip sentinels
(`original_exe.h`'s `kAbsentLimit`). Without this, a redirect of an untranslated client address wrote a jump into
whatever server code was there. The harness keeps its client behaviour: `controls_kit.inc`'s cursor bridge and two
`ng_diff_calls.inc` cases are left out only under `HD2_DEDICATED`; the ten suites they touch pass in client mode.

First run, 246 suites:

| Result | Suites | What it means |
| --- | ---: | --- |
| pass | 50 | 39 of them compare with the server's original (the net layer: bits, chan, sock, trans, track, repl, cons, gcd, qr2, voice, autorestart; the menus' bar, edit, hide, list, skill, control base; the animation tables, campaign, speech sets, mixer...) |
| fail | 9 | 4 port-only suites whose expectations are the client's (console's window and `dedicated`, quick messages' render, the crash handler); 5 comparisons to read (controls group / medium / server, game save, `net.fw`) |
| crashed, at a sentinel | 52 | the suite drives client-only code (the interface's HUD, `IsPlayerSpectating`, the movie control) or a static initialiser the server merged (`net.cvar`): suite-specific work or out of scope |
| crashed, silently or elsewhere | 92 | to read one by one (a fault under an MSVC6 exception frame leaves no report) |
| build-failed | 25 | the port's server build has a different interface (stand-ins `IGraph` lacks, a server-only call such as `GetSoundModule` / `GetConsole` in `net_session` / `net_commands`) |
| missing data, timeout | 18 | as in client mode (`cars`, `missions`, `mp_data`); `net.msgs` timed out |

Next: the five comparison fails, then the silent crashes by harness (net, physics, items, human), and suite variants
where the server inlined or merged what a suite calls.

## Part 3: the five comparison fails (2026-12-09)

All five pass now; four were port bugs of the server build, one a harness gap.

- **The client bit (systemic).** None of the server's role reads tests `GAME_ROLE_CLIENT` (0 tests, against the
  client's 199; its server-bit and `GAME_ROLE_LOCAL` tests stay), though it still stores the bit when it joins: its
  "is client" was constant false. `pending.h`'s `GAME_ROLE_CLIENT_TEST` is 0 under `HD2_DEDICATED`, and the port's
  86 client tests (48 files: the `IsClient` helpers, versions, the script VM, physics, the car, the net layer) read
  it. `net.fw` (114,777 differences: `ConfigureFirewall`'s message) and most of the controls' differences were this.
- **The cursor's unwritten outputs.** The server's cursor is inline and writes nothing (`cursor.h`), so its compiler
  reads stack slots nothing wrote: `C_Slider::Drag` (DS 0x0069d4d0: the move and cursor share the world position's
  slots), `C_ScrollBar::StepToCursor` (DS 0x0069e580: y is the bound's min.y slot) and `C_SelectList::OnInput05`
  (DS 0x00692ad0: the `PUSH ECX` slot, `this`). The port mirrors those slots under `HD2_DEDICATED` (`controls.cpp`).
  StepToCursor's x reads a slot truly never written (a wide bar); `original_exe.cpp` pins the original's
  `FLD [ESP+0x10]` at 0x0069e606 to the bound's min.x, the value the port uses (`kPins`, server mode only).
- **The harness.** `original_exe.h`'s `OriginalFunction` follows the server's ILT thunks (below 0x41A010), so the
  controls' and `net.fw`'s callback compares name the same function on both sides. `game_save_diff.cpp` skips the
  client's copy protection patches (the server has none) and leaves the message colour out of the log (the
  server's `PrintMessage` never reads it; its `LoadGame` passes an unwritten one, DS 0x006de7e7).
  `playerctl_test.inc`'s copy protection tables are left out under `HD2_DEDICATED` too; `firewall_test.cpp` expects
  the message from a "client" in server mode.
- **The translator.** A global with no voted pair is aligned by instruction (`difflib` over the mnemonics of the
  paired functions naming it, or its neighbours within 0x10 / 0x40; the delta must be unanimous, and only a server
  operand in the server's data counts); what stays unmapped becomes an absent-data sentinel. Files already written
  against the server (`net/autorestart_diff.cpp`) are not translated.

Client mode after the change: all 245 suites pass (`mp_setup` lacks its data). The vehicle harness's stub
`pending.h` has the constant too.

Server mode, 246 suites:

| Result | Part 2 | Part 3 |
| --- | ---: | ---: |
| pass | 50 | 56 |
| fail | 9 | 4 (the port-only suites whose expectations are the client's) |
| crashed | 144 | 144 |
| build-failed | 25 | 25 |
| missing data, timeout | 18 | 17 (`net.msgs` passes) |

Next: the crashes (the 92 silent ones by harness, then the 52 sentinel ones: suite variants or out of scope), the
build failures, then the four port-only suites.

## Part 4a: the crashes the translator caused (2026-12-10)

Most of part 3's 144 crashes were the translator's, not the port's: the original was called at client offsets or
client addresses. Fixed in `ds_translate.py` and the new `ds_vtslots.py`; the port was not changed.

- **Fake engine vtables at client offsets.** LS3DRF.dll lacks the render slots, so the server's original and the
  port's server build call the harness's fake engine objects at the server's slots (`I3D_driver::FindFrame` 0x88 ->
  0x58: `C_CollisionWorld::Load` called a null slot). `ds_vtslots.py` preprocesses `src/ls3d/i3d.h` and `igraph.h`
  both ways and maps each class's client slot to its server slot (or none). The translator moves `NAME[0xNN / 4]`
  for fake vtables named after a moving class (driver, scene, IGraph, the particle / lmap / projector / billboard /
  object visuals; a dropped slot goes to a dummy), and the script tests' generated `ENGINE_SLOTS` rows (a dropped
  slot's row is commented out): the cmd_diff family's "a call through an unknown slot".
- **Wrong Phase 0 pairs.** `ds_compare.py` learned 18 pairs that cannot be right: another client function owns the
  same server function with the verdict "same" and this one, of another size, does not, or the two share no code
  and differ more than twice in size. `ShowSquadMember` (186 bytes) sat on the server's `GetGame` (6 bytes): its
  redirect replaced `GetGame`, and the logger's `RET 4` broke the stack of every caller (`C_AIDriver`'s
  constructor). The translator drops them (`drop_wrong_pairs`); DS_INVENTORY's groups still list them.
- **Functions with no pair, by shape.** A client function with no pair (a static initialiser, an inline-only
  helper) is looked for in the server's whole instruction stream: the same mnemonics at a 16-aligned start, with
  the operands that can be checked agreeing (functions by their pairs, through the server's ILT thunks; data voted
  or near a voted address). A short body (`mov ecx, G / jmp ctor`) counts only when every function it names
  resolves (recursively: `StaticInit_CheckpointDirections` jumps to `InitCheckpointDirections`); several places of
  one shape (`InitCheckpointDirections` and `InitSquadCompass`) are told apart by their operands. 111 of the 847
  absent functions the suites name are found (`InitHumanJointNames`, the model / sound / shadow caches, the
  creators' static initialisers, `StartMission`). Matching by call sites was tried and dropped: where the server
  left a call out, the alignment named a neighbouring call (`ShowSquadMember` again on `GetGame`).
- **Suffixed literals.** `0x00773ef0u` was not translated (`\b` after the digits); the mixer's restores and seven
  other human suites stopped on "was not redirected".
- **Diagnosis.** `original_exe.cpp` prints first-chance faults (`HD2_FIRST_CHANCE=1`: registers, stack, the code
  words on the stack with the harness's rebased to its link address) and traces single steps from a breakpoint
  (`HD2_TRACE_AT=<hex>`: the last 64 steps before an access violation). Off unless set.

Server mode, 246 suites:

| Result | Part 3 | Part 4a |
| --- | ---: | ---: |
| pass | 56 | 89 |
| fail | 4 | 25 |
| crashed | 144 | 90 |
| build-failed | 25 | 25 |
| missing data, timeout | 17 | 17 |

No suite got worse: 27 crashed suites pass, 9 fail, one fail passes. Client mode: all 245 pass (`mp_setup`
lacks its data).

A port finding the new fails show: the server's `C_HumanWeaponPose` is a 0x24-byte stub (its constructor, DS
0x00805cc0, clears 0x00 .. 0x20; the destructor is empty). The server keeps the weapon at +0x08 (client +0x62E0),
the hand at +0x0C (+0x62D8) and the stance at +0x10 (+0x62D0), and its `ChangeStance` / `UpdateInteraction` set no
prone fit. The port's server build keeps the client's class, so the human suites differ at `weaponPose+16`.

The 90 crashes left: 41 call a client function the server lacks (the HUD's `Init`s and the inventory screens, the
pose / ragdoll / IK solvers, menus, `C_SightModule`, volumetrics, particles: client-only suites or cases), 12 read
an absent global, the other 37 are silent or fault in the server's own code (`human.squad` / `commander` at DS
0x00595101, the checkpoint pair at DS 0x0055dac8, the net browser family).

Next (part 4b): the server weapon pose, then the remaining crashes by cluster, marking the client-only suites.

## Part 4b: the server's weapon pose and the client-only suites (2026-12-10)

- **Server stand-ins in the suites.** The server build (`hd2ds_sabresquadron/build.py`) replaces the client-only
  game files with `hd2ds_sabresquadron/src/*_ds.cpp`, which follow the server's own code (the 0x24-byte weapon
  pose: DS 0x00805cc0 constructor, `SetModel`, `RaiseWeapon`, `LowerWeapon`, `SetMode`, `SetSupportHand`). The
  harness's server mode still compiled the client's files. `ds_translate.py` now swaps each client-only file in
  a suite's g++ lines for its stand-in, or drops it where the server build has none (`human_pose_ragdoll.cpp`,
  `human_pose_hold.cpp`). Part 4a's note that "the port's server build keeps the client's class" was wrong: only
  the harness did.
- **The pose in the server's layout.** The human harness shared one pose object between the two sides. Under
  `HD2_DEDICATED` the original now gets its own copy in the server's layout (flags +0x00, movement +0x04, weapon
  +0x08, hand +0x0C, stance +0x10, raised +0x14, blend +0x18), filled from the port's before each call and
  compared field by field after it. The harness's `SetStanceChange` / `SetSeatStance` fakes set the stance only
  in server mode, as the server's inline versions do. `human`: 633 failures before, none now.
- **Out of scope.** 17 suites test only code the server does not have: the ragdoll, IK, weapon / body / dead
  pose solvers and the pose's saves (`human.base`, `.ik`, `.weapon`, `.body`, `.dead`, `.core`, `.save`), the
  stains (`stains`, `human.stains`), `car_effects` and the HUD (`human.interface_overlays`, `_signals`, `_ui`,
  `_compass`, `_command`, `_commandb`, `_commandc`). `ds_translate.py --all` leaves them out and lists them with
  the reason (`OUT_OF_SCOPE`). `human_pose_ik.cpp` is still in the server build although the server has none of
  its functions.
- **A timing flake.** `net.replication`'s loopback test read the sender's counter before the sender thread had
  counted the message (once in a loaded run); it now waits 20 ms first.

Server mode, 246 suites:

| Result | Part 4a | Part 4b |
| --- | ---: | ---: |
| pass | 89 | 90 |
| fail | 25 | 24 |
| crashed | 90 | 79 |
| build-failed | 25 | 19 |
| missing data, timeout | 17 | 17 |
| out of scope | - | 17 |

No suite got worse. Client mode: all 245 pass (`mp_setup` lacks its data).

Left for later parts:

- 19 build failures, all harness gaps in server code: the net suites (`session`, `messages`, `commands`,
  `cmds`, `sess`) and `app_diff` miss `GetSoundModule` / `GetConsole` / `g_netMaxFreq` in the server build; the
  menus and `human.controls_hotkey` define fake `C_Cursor` methods the server header already has inline (no
  cursor on the server); `geffects` tests the client's module, not the server's shell.
- 24 fails, 79 crashes, by cluster: `human.squad` / `commander` (DS 0x00595101), the checkpoint pair (DS
  0x0055dac8), the net family (`ng`, `search`, `gsutil`, `browser`, `misc`, `cvar`, `game`), the `controls_*`
  jumps, `human.morph` / `work` (DS 0x007ee800), menus, profiles, and sentinel calls into absent functions.

## Part 4c: the net suites in server mode (2026-12-10)

The five net build failures had one cause: the port's `HD2_DEDICATED` branches call server-only code (the sound
module's music, the auto-restart watchdog, the console, `g_netMaxFreq`) that the harness never faked. With fakes
in place `net.sess` and `net.cmds` now compare hosting, closing and chat against the server exe, and the tests
found two port bugs.

- **Port fix: no voice client on the server.** The port's server build created a voice client in
  `StartVoiceClient`. The server's (DS 0x0077bcc0) is an empty `ret 4`, and the server has no voice client
  handler. The body is now client-only (`src/net/net_session.cpp`).
- **Port fix: chat order.** The server's command handler sends a chat line to the players
  (`SendGameMessage(4, ...)`, DS 0x00780a0c) before it writes the line to its console (DS 0x00780a41). The port
  wrote the console line first (`src/net/net_commands.cpp`).
- **Fakes for the server's hosting.** `Host` on the server (DS 0x00779880) stops the background music, writes
  `XDServer_<port>.txt`, and with auto-restart on starts the watchdog, sleeps 100 ms and watches the session;
  `Close` deletes the file and stops watching it. `sess_diff` logs each of these on both sides (sound module,
  watchdog, `Sleep`, `DeleteFileA`; the original's console object is a harness buffer so its inline
  `GetConsole` never opens a window) and its rounds turn auto-restart on half the time.
  `ds_server_stubs.cpp` leaves `WatchSession` / `UnwatchSession` to a suite that defines
  `HD2_DS_OWN_AUTORESTART_FAKES`.
- **The server's thunks.** The server often stores or passes its ILT jump thunks instead of the functions
  (message handlers, the replication's factory and state reader). The harness follows an `E9` jump before
  comparing such a pointer.
- **Translator.** Four client-to-server pairs the matcher got wrong are now set by hand (`PAIR_FIXES`):
  `StartVoiceClient`, `StopVoiceServer`, and the replication's factory and state reader. A harness file can
  name a server address directly with `DS_ONLY(0x...)`, and a comment's "DS 0x..." is no longer translated.
- **Port-only suites.** `net.session` and `net.messages` now expect the server's behaviour in server mode (no
  voice client, no player slot for the client role, music stopped on hosting); `net.commands` needed only the
  console fake.
- **Correction to part 4b:** some of `human_pose_ik.cpp`'s helpers are in the server; none of the functions its
  `human.ik` suite marks is. The out-of-scope reason now says so.

The port's server build: 267 files, no messages, links. The six changed net suites pass in client mode.

Server mode, 246 suites:

| Result | Part 4b | Part 4c |
| --- | ---: | ---: |
| pass | 90 | 95 |
| fail | 24 | 23 |
| crashed | 79 | 80 |
| build-failed | 19 | 14 |
| missing data, timeout | 17 | 17 |
| out of scope | 17 | 17 |

`net.session`, `.messages`, `.commands`, `.cmds` (224,660 checks) and `.sess` (7,435 checks) went from
build-failed to pass. `physics` crashed once in the full run; run alone three times it gives part 4b's 48
failures each time, so the crash is intermittent and goes with its failures.

Left for part 4d: the menus and `human.controls_hotkey` (fake `C_Cursor` methods clash with the server's inline
no-op cursor), `app_diff` (the server's core differs; needs `g_netMaxFreq` and the watchdog) and `geffects`
(the server's effects shell). Then the crash clusters listed under part 4b.

## Part 4d: the menus and hot keys in server mode (2026-12-10)

The thirteen remaining build failures were mostly the menus: their harnesses defined `C_Cursor` methods, and
the server's cursor is `cursor.h`'s inline no-op. With the fakes client-only, the suites built and showed real
differences: three port bugs and a set of translator gaps.

- **Port fix: no hot keys on the server.** The server's `C_HotKeyControl::Tick` (DS 0x00681dd0) is an empty
  `ret 4`. The port's server build armed and fired bound keys from it (`src/game/controls.cpp`).
- **Port fix: no mouse or gamma settings on the server.** `C_PlayerProfile::ApplyMouse` (DS 0x006f58e0) and
  `ApplyGamma` (DS 0x006f5850) are a bare `ret` on the server. The port set the controls' mouse scale and
  inversion, and kept ApplyGamma's ramp calculation (`src/game/player_profile.cpp`).
- **Port fix: no keyboard polling on the server.** The server has no `SetKeyboardPolling`, and its menu
  state's `HandleMessage` (DS 0x006a53d0) calls none. The port called it when an edit stopped and on the
  keyboard-off message (`src/game/menu_state.cpp`).
- **Translator.**
  - The server engine's scene has no render fields, so its fields from the camera on are 0x20 lower (camera
    0x13C, primary sector 0x1D8, backdrop 0x1DC, dynamic 0x1E0, viewport 0x224). `SCENE_FIELD` rewrites a
    harness's raw scene offsets; the port's `i3d.h` already had them.
  - `set(VT_..., 0x.., ...)` vtable writes now move with the server's slot map, or are dropped.
  - Data the matcher could not place is now found by its vtable: two or more paired slots, one unique
    server table (`data_by_vtable`). This placed several vtables of the crashing suites.
  - Code with no server pair becomes an absent sentinel instead of a wrong guess.
  - Three pairs set by hand: `IgnoreServer` and `DeleteProfile` (reached through thunks) and
    `ApplyMusicVolume` (the matcher had put it on `ApplyMouse`).
  - Out of scope: `menu_cursor` (the server's cursor is the inline no-op) and `geffects` (the server's module is
    stubs under `HD2_DEDICATED`; their returns, 1.0f, true, false and null, checked by hand against DS).
- **Harness.** In server mode the menu suites leave the copy-protection slot alone (nothing on the server calls
  it), skip drag steps (no cursor: the original reads an unset stack place) and steps for functions the server
  lacks (`RenderSoldier`, `ReadTypedChars`), and name the server's thunks by their targets. The menu state's
  scene and slot writes go through the translator's rewrites.
- **Shared flaw, not compared.** The server news its `C_InfoScreen` but never initialises it; an escape
  message or an item hover reads its null frame in both the original server (DS 0x006bce43) and the port.
  A dedicated server shows no menus, so this is probably unreachable; `game_menu_diff` skips the two steps.
  If it can be reached, the fix belongs on its own branch.

The port's server build: 267 files, no messages, links. The eleven changed suites pass in client mode.

Server mode, 246 suites:

| Result | Part 4c | Part 4d |
| --- | ---: | ---: |
| pass | 95 | 108 |
| fail | 23 | 29 |
| crashed | 80 | 73 |
| build-failed | 14 | 1 |
| missing data, timeout | 17 | 17 |
| out of scope | 17 | 18 |

New passes: the nine menu suites, `human.controls_hotkey` (10.6 million checks), and `air.attack`, `birds`,
`fowl_generator` (crashed before). `decorators`, `junkers`, `net.game`, `net.ng`, `physics` (9 failures, was
48) and `script.commands` went from crashed to fail: they now run to the end. The one build failure is
`geffects`, marked out of scope after the run. No suite got worse.

Left: `app_diff` builds but stops at its first absent function (the client's window, graphics and input
set-up; part 4e). `menu_squad_menu` crashes in `DescribeRoster` (DS 0x006d14bc) on a stack word holding a
harness string: a fake pops the wrong amount on the server; it goes with the crash clusters.

## Part 4e: the application core in server mode (2026-12-10)

`app_diff` now runs the server's start, main loop and end (WinMain DS 0x007263d0 and what it calls) against the
port's server build: 277,004 checks, no differences once these were fixed.

- **Port fixes, server build only (`src/game/app.cpp`).** The port's server still did parts of the client's start:
  - `InitGame` (DS 0x00725690) reads no set-up from the registry and never runs `setup.exe`: the server keeps its
    default set-up. The port read the client's registry set-up, and refused to start without a valid one.
  - No sound is started or closed (DS 0x007249c0 is an empty `ret`), no window position is read or saved, no debug
    font is made or freed, and no window message is registered.
  - `InitGraphics` (DS 0x00724800) makes no copy protection tables and adds no fullscreen, vsync or
    wait-when-inactive flags.
  - `InitInputAndTexts` (DS 0x00724ab0) only loads the texts: the controls are never set up.
  - `MountDataArchives` (DS 0x00724b50) opens neither `Maps.dta` nor `Sounds.dta`.
- **Translator.** Thirteen pairs set by hand: the core's own functions, `UpdateClient`, the shadow cache's names,
  `CoUninitialize`, `TEV` and `dtaCreate`.
- **Harness.** The server mode fakes the message pump, the priority class and the watchdog, and varies `maxfreq`,
  `-autorestart` and the set-up. Nineteen bugs planted by hand in the port were all caught.
- **A harness coincidence.** In the full run `menu_equipment_screen` failed one check of 3.5 million: the fake
  menu was allocated at 0x0410A040, also a control's id, and the log named the id "menu". The three suites that log
  the equipment panel now name only its real menu pointer. They pass in both modes.
- **Real run.** The original server and the port's were each run twice for a minute with the same Africa1
  configuration. Both stayed up at high priority, opened UDP ports 11001 to 11004 and wrote the same
  `XDServer_11001.txt`. No client joined, and the console's text was not compared. (`domain local` before
  `port` has no effect: the `port` command switches the session to internet, in the original too.)

The port's server build: 267 files, no messages, links. `app_diff` passes in client mode (222,901 checks).

Server mode, 246 suites:

| Result | Part 4d | Part 4e |
| --- | ---: | ---: |
| pass | 108 | 109 |
| fail | 29 | 29 |
| crashed | 73 | 72 |
| build-failed | 1 | 0 |
| missing data, timeout | 17 | 17 |
| out of scope | 18 | 19 |

(`menu_equipment_screen` counted as a pass, from its rerun after the fix.) `app_diff` went from crashed to pass;
`geffects` is out of scope. No other suite's result changed.

Left: every suite in scope now builds. Next are the crash clusters listed under part 4b with `menu_squad_menu`,
then the 29 failing suites.

## Part 4f: the crashing suites (2026-12-10)

No suite crashes in server mode any more. Of the 72 that did, 50 pass and 22 are out of scope (client-only code).

- **Port fixes, server build only.** The port's server still ran client code that the original server leaves empty or
  does differently:
  - *Footsteps.* `C_HumanMovement::Footstep` (DS 0x007c4080) and `PlaySound` (DS 0x007c4a40) are empty. The port's AI
    heard soldiers' steps on a dedicated server; the original's does not. This one changes the game played.
  - *Death pose.* `C_HumanSpecialMoves::Die` (DS 0x007b1f0d) zeroes the pose's ragdoll weight. The port dropped the
    pose's movement instead.
  - *Keys and input.* The default key sets, `Apply` and `GetBindingName` do nothing, no key is reserved, `HandleInput`
    (DS 0x00709430) is empty and the console's `sensitivity` is accepted and ignored.
  - *Sound.* `C_SoundModule::Update`, `SetDopplerWobble`, `PlayMusic` and `C_Vehicle::OpenSound` are empty.
  - *Particles.* The particle module's mission start, stop, load, restart and update are empty, as are
    `PlayExplosionEffects` (DS 0x0046c910) and the version keeper's particles.
  - *Drawing.* No intro movie, volumetric cones, text box or page drawing, menu soldier drawing or pose, map marks,
    first-person view, surface marks or interface calls.
  - *Crash report.* The server's build time is 16:45:07 (the client's 16:38:15).
- **Translator.** Functions the byte comparison missed are paired by their neighbours (`by_neighbours`) and, where that
  fails, by hand (`PAIR_FIXES`, `DATA_FIXES`, `PAIR_WRONG`). Client-only variables get a scratch place of their own,
  and an address inside a function is found by aligning the two listings. The float mask 0x007FFFFF is no longer
  taken for an address. `--suites` runs a chosen few.
- **Class layouts.** The server's `C_Car` is 0x20 bytes shorter from about +0x628 on, its volumetric cone has no image,
  and its sound module and movie state are smaller. The suites that read those fields know both layouts.
- **Comparisons narrowed.** The tests no longer compare these:
  - `C_GameApp::LoadGame` (DS 0x007095b0) reads the saved mission's number into a local it never set, where the client
    reads it over its argument. On a save cut off inside that number the original compares an undefined value; the port
    keeps the client's. The test cuts the file before the number instead.
  - The console script's word is read into a buffer that is undefined on entry, so it is not logged.
  - The server's `Play` tells the AI listeners of a sound without checking the table's group or sample. Requests for a
    null one crash the original, and the test skips them.
  - A squad menu drop reads an undefined stack word, because the server's cursor has no position. Skipped.

The port's server build has no messages and links.

Client mode, all 246 suites: 245 pass; `mp_setup` lacks its data files.

Server mode, 246 suites:

| Result | Part 4e | Part 4f |
| --- | ---: | ---: |
| pass | 109 | 164 |
| fail | 29 | 24 |
| crashed | 72 | 0 |
| build-failed | 0 | 0 |
| missing data, timeout | 17 | 17 |
| out of scope | 19 | 41 |

(`menu_panel` is counted from its rerun. The full run showed 48 failures there: the better pairing found the server's
empty `C_MenuSoldier::Render` for the first time, and the port's was then emptied too.)

Five failing suites also pass now: `human.visual`, `human.crowd`, `human.aiparts`, `human.sniper` and `human.aimove`.

Left: the 24 failing suites. The largest are `human.player`, `net.ng` and `human.self` (17,000 to 27,000 failed
checks each), then `human.remote`, `human.senses`, `human.idle`, `store_list`, `script.commands` and
`human.playerctl`. `item_actor` fails in all of its 1,500 random cases and `animation_actor` in 870. The rest fail 1 to
125 checks each.

## Part 4g: the last failing suites (2026-12-11)

Of the 24 suites that failed, 23 pass and one (`speech`) is out of scope: it tests the speech slots, whose play, attach
and update functions the server lacks. Three suites are left, found in this part (below): the cars.

- **Port fixes, server build only.**
  - *Messages to a player.* `C_RemoteController::OnMessage` (DS 0x0059d0a0) is empty. The port's server still acted on
    the messages only a client receives (hits, uniforms, controls and so on). The original's server ignores them.
  - *Respawn and death.* `C_Human::Respawn` no longer calls the interface. `C_PlayerController::OnKilled`
    (DS 0x0052fd20) still reads the lives left, as the original does, but shows nothing.
  - *Wire cutting by script.* The direction's length is summed y, z, x (DS 0x00436c5d), where the client sums x, y, z.
  - *Rigid bodies.* `StepBox` adds the hit's products x, y, z in another order (DS 0x004b72fe). The two sums round
    differently now and then, so a thrown item could come to rest at a slightly different place. The two
    listings look alike there, because only the operands' stack offsets differ; the random cases found it (86 of 1,500).
  - *Saved player commands.* The vtable word in a saved command is the server's (0x0084f964). Nothing reads it back.
  - *Order of calls only.* `IsTeamMemberDead` asks for the alive count first, and the Junkers' `EngineFire` brings the
    propeller's matrix up to date without making smoke.
- **Harness.**
  - The server's functions are reached through jump thunks. Tests that recognise a callback by its address now follow
    the thunk first.
  - The tests written by hand for the client role are not asserted in server mode (`CHECK_CLIENT`, 72 checks). The
    original's server has those branches compiled out and its role never changes. The random comparisons cover the same
    functions against the original server.
  - The pose's blend time is not compared: the original's server writes it and nothing there reads it.
  - `C_Car`'s speed, wheel count and wheels are read 0x20 bytes lower in the decorator suite.
- **Suites that never ran.** 16 of the 17 suites reported as "missing data" since part 2 were not missing any. The
  translated tree had no `tools` folder, so exporting the car models failed, and the run went on without those suites.
  The earlier notes that this was "as in client mode" are wrong: there only `mp_setup` lacks its data. With the folder
  copied:
  - `collision` (1,275,855 checks) and `vehicle.game_texts` pass.
  - The 11 other `vehicle.*` suites check the port alone against hand-written values, and call no original function.
    They are out of scope.
  - `vehicle.orig` and `car.orig` do not build: the car effects are not in the server. `seat.weapon.orig` crashes.
    These are part 4h. Until then the server's cars are only covered by the byte comparison and by other suites' use
    of them.

The port's server build has no messages and links.

Client mode, all 246 suites: 245 pass; `mp_setup` lacks its data files.

Server mode, 246 suites:

| Result | Part 4f | Part 4g |
| --- | ---: | ---: |
| pass | 164 | 189 |
| fail | 24 | 0 |
| crashed | 0 | 1 |
| build-failed | 0 | 2 |
| missing data | 17 | 1 |
| out of scope | 41 | 53 |

(187 from the full run; `collision` and `vehicle.game_texts` from their own run after it.)

## Part 4h: the cars in server mode (2026-12-11)

The three car suites that compare against the original (`vehicle.orig`, `car.orig`, `seat.weapon.orig`) now build and
pass in server mode, 1,500 random cases each.

- **Port fixes, server build only.**
  - *Wheel contacts.* `UpdateWheelContacts` sums the velocity along the contact normal as (x + z) + y
    (DS 0x0050360e), where the client sums z, y, x. One case in 1,500 differed in the last bit of the impact.
  - *Doors.* `UpdateDoors` sums its dot product as (y + x) + z (DS 0x004f4dae).
- **Port fixes, both builds: comparisons with NaN.** Case 761 of `car.orig` gave the car a NaN wheel force and
  followed it through the solver. The original's compares (MSVC 6, x87) treat NaN in a fixed way: `test ah,5; jp`
  jumps when `!(a < b)`, NaN included, and `test ah,0x41; jnp` only on `a <= b`. The port had written several of them
  as the opposite comparison, which is the same for numbers and differs for NaN. Changed to the original's form:
  - `S_vector::Normalize` and `NormalizedGame` (`src/ls3d/math.h`) and the 24 copies of the SDK's inline normalize
    in the game code now test `!(sq < 1e-8f)` (checked in the vehicle solver, 0x00510b45; the other copies are the same
    inline and were changed without a check of each site).
  - The vehicle's rest tests (0x0050b0d3, 0x00512261), the grip caps (0x0050e4c1), the lean test (0x0050e3e2), the
    steering step (0x0050757b), a rate test (0x00514447) and a wheel's height test (0x00513ab7).
  These matter only once a NaN is already in the physics; the client run below covers the shared code.
- **Harness.**
  - The server's `C_Vehicle` has no lamps or projectors vectors (the client's +0x590, +0x5A0), so its fields from
    +0x5B0 are 0x20 bytes lower, and so are `C_Car`'s from +0x640. `gen_vfields.py` writes the field tables through
    `VO()`/`CO()`, and the hand-written offsets in the three suites use them too (the lights, the speed, the parts,
    the owner's mass in `sw_diff`). Members the server lacks are left out.
  - The server has no car effects (`StartEffect`, the wheel bursts, the door sounds) and no emitter pool. The client's
    pool address translates onto the server's car creator: the suite's writes to the pool wiped the creator's vtable,
    which crashed the creator test. Those ops do nothing on the server now. `collide.py` found no other client data
    address that lands on a different server object.
  - The role is always the server's. In the server, the seat weapon's `Tick` calls `Update` in every role
    (DS 0x004ad4e4) and `Update` calls `Tick` unless the role is the server's, so the client roles recursed until the
    stack overflowed (a crash with no report). The car suite's callback, collision and net-state ops no longer switch
    to client roles.
  - The save hash clears the sign of NaNs: x87 and the harness's SSE give a NaN result different signs.
  - `ds_translate.py` pairs the car getters (0x004F4C50 to 0x004FBB40) by hand.
- **Not checked yet.** 284 functions outside the car code are paired by position only and may contain operand swaps
  like `StepBox`'s. The NaN compare forms may be wrong elsewhere in the port, where no case reaches them.

The port's server build has no messages and links.

Client mode, all 246 suites: 245 pass; `mp_setup` lacks its data files.

Server mode, 246 suites:

| Result | Part 4g | Part 4h |
| --- | ---: | ---: |
| pass | 189 | 192 |
| fail | 0 | 0 |
| crashed | 1 | 0 |
| build-failed | 2 | 0 |
| missing data | 1 | 1 |
| out of scope | 53 | 53 |

Every suite that calls the original passes against the server, except `mp_setup`, which lacks its
data in both modes.

## Part 5a: group C2, server branches the original lacks (2026-12-11)

`DS_INVENTORY.md` is regenerated from the current sources (the three tools, in `T:\mutwork\ds5`). The server versions
added since phase 0 moved functions into group B (312 to 391) and D (69 to 84); C is now 292 and C2 82.

C2 is a function whose two originals are identical but whose port compiles differently for the server. Each of the 82
was read: the port's two listings side by side, the source of the difference, and the server exe where the source
claims something about it. Six of the 82 are only linked to a port function by an address written inside it (that
function is the same, or read under another row). **No port bug was found.** The differences come from six causes:

- **An inlined callee with its own server version** (the most common). The original calls the callee; the port inlines it, so
  the callee's server branch shows up in its caller. The callees are group B (or A2) and are tested there: for example
  `SpawnParticles` in `SetVersion`, `PlayHitEffect` in `TickClient`, `Refresh` and `FreeClouds` in the volumetrics,
  `S_Dust`'s constructor in `AddDust`, `ApplyObjectiveStatus` in `ReadObjectiveStates`, the slider's `Drag`, the font
  adders (in the server `mov al,1; ret`), the key bindings' default sets (an empty range, DS 0x006ec2d0; the reserved
  keys' list is empty, 0x008eb954), `GetSound`, `UpdateBreathSound`, `InitInputAndTexts`, and the fowl generator's
  `Start`.
- **A client-role branch left out**. `IsClient()` or the client-test bit is false on the server, so the
  original server never runs the branch: the damage effects in `DamageAll`, the teams' and the artillery's ticks, the
  temporary actors, the seat weapon's `Update`, the zone's objective icon, `SetAlarm`'s music, the script module's
  client messages, and the loader screen (its scene is made only for the client-test role).
- **The engine's layout** (14). LS3DRF's vtable slots and structure offsets in inlined header code: the birds, the
  animation collision, the camera module, the explosion wave, the submarine and the Junkers (the scene's primary
  sector, DS 0x0043de90), the supply box, `AttachTo` (the active camera, DS 0x0043de70), the hero stats, and the
  checkpoint frames (their reader, group A2, uses the same 0x58 and 0x78 in the server exe).
- **The null cursor** (10). Part 4d's server `C_Cursor` is null and its calls inline constants: the controls' and
  screens' destructors no longer call `Release`, and the equipment menu reads no position.
- **Code the server cannot reach** (2). The soldier profiles' faces and the items' images call IGraph's slot 0x3C,
  which LS3DRF.dll's 13-slot IGraph does not have: the original server would call past the vtable if it ran them.
- **The compiler only** (8). Other inlining or register choices (`RequestThrowItem`'s `NormalizeBy`, `NoteProc`'s sound
  request, `Execute`'s block order, the shot manager's destructor), `~C_ProjectileShot` (no trail on the server, so
  its `Destroy` is skipped either way), the saved player command's vtable word (part 4g), and the crash report's build
  time (the server's "16:45:07", as in its exe).

One finding was checked further: the server's explosion message still draws `rand()` for the effect it no longer
shows, so the random sequence stays the original server's.

No source changed, so no suite was run for this part.

## Part 5b: group C, server originals the port compiles the same (2026-12-12)

Group C is a function whose two originals differ but whose port compiles the same for both builds (or is not linked
to a port function). These are the places where a server version could have been missed, like the sum orders of
parts 4g and 4h. Before reading them, the pairing tools were made more exact, because many C rows were tool noise.

**Tool changes.** `ds_compare.py`:

- A recursive call counts as a call on both sides (the server's goes through its thunk).
- A body that objdump's whole-text sweep lost is disassembled again from its start.
- Learned call pairs are voted. A vote needs a majority and a free server function, except a server stub of 5 bytes
  or less (the linker folds those). Two clients that claim one server function keep only the exact match.
- Round immediates are constants: 64K-round ones, and 4K-round ones outside the data sections unless a function
  starts there (`or eax,0xb04000` is a flag, `push 0x678000` a callback). An exception handler stub is one token.
- A jump table just past a function's measured end counts as the function's own.
- Position pairing matches exact bodies first and pairs the rest in order only between them (client `GetSize` had
  been paired with the server copy of `GetEngineRpm`'s neighbour).
- When one body is a prefix of the other, the short one is extended to the other's length if no known function starts
  in the way (Ghidra measured `SweepSpherePrimitive`'s server copy 253 bytes short).

`ds_inventory.py` now names a declaration split over lines from its first line, and reads `class alignas(16) X`
heads (the human, its movement, the camera module and the menu soldier were unlinked before).

**Marks.** `gamespy_util.cpp`'s pair of marks put both DS addresses after the second client address. The learning
had paired `TickLocal` with the server's `UpdateRemote`: they are 0x0053f9b0 (DS 0x005347e0) and 0x0053f520
(DS 0x00534220). The server's `ApplyMusicVolume` is DS 0x006f58b0; its folded stub 0x006f58e0 is `ApplyMouse`.

**Counts.** A 6151, A2 374, B 462, C 116, C2 92, D 83, E 215, F 98, N 2779. Linking moved 27 + 52 rows from C to B
(the port's server build does differ there). C2 gained 13 rows and lost 3 (`C_Shot`'s destructors, which were
linked to `Release` before and now link to the destructor, same in both builds).

**The new C2 rows** (part 5a read 82) are harmless like the others:

- a client-role branch left out: the air strike's and the artillery's sounds and blasts, `C_Human::Update`'s
  respawn command, `SayQuickMessage`'s chat line;
- calls to functions that are empty in the server, inlined or tail-merged: `LoadGame`'s `Refresh`, `DoneBase`'s
  `UpdateSounds`, `ApplyWeaponControls`' `NotifyHud`, `OnConnected`'s `StartVoiceClient`;
- the engine's layout: the camera module's frame creation (slot 0x54 to 0x24), the temporary actors' `LoadGame`;
- the compiler only: `UpdateHitSpheres`, `SnapToGround` and `StartUseSound`.

**Group C.** Each row was read: the two originals' hunks, their x87 streams (all of group C, with operands reduced to
their kind) and their callees (client callees mapped to server addresses). **No port bug was found.** The causes:

- **Copy protection** (25). The server never had it and the port drops it: `ApplySpread`, `UseMedkit` and the weapon
  drop in `WeaponControls`, `HitDamage`'s multiplier, the equipment and debriefing menus, `SetObjectiveStatus`, and
  the app's start-up. Every `rand()` the server does not draw is in one of these, so the port draws none there either.
- **Client-role branches** (18). The port tests the role at run time, and the server's role has no client bit. One
  more: `C_PlayerController::Tick` only calls `TickLocal` for the client, so the server's `TickLocal` is never run.
- **Functions the server emptied** (15). The port's server versions are empty too, or end at once on the server: the
  particles' `Create` returns -1 (no effects loaded), the vehicle's lights and projectors stay empty (so
  `AddLightsToSectors` and `RemoveLights` do nothing), the interface, menu click, music and speech calls go to empty
  stand-ins, and the movie states never start a stream.
- **Work in a helper**. `SetSpecialMode`'s body is in `SpecialMode`, and `C_StoreList::BuildPage`'s is in
  `BuildPageOf`. Both helpers use the server's slots (0x78/0x8C, 0x24/0x98).
- **Files the server lacks** (5). The weapon pose is a stand-in in `hd2ds_sabresquadron/src`, and its
  `SetSupportHand` copies DS 0x00805e80 (no grip test, no timing).
- **Layout**. The vehicle's 0x20 shift, the sound module, the shell, the human's movement, and the scene's camera
  (`GetActiveCamera` in `i3d.h`, +0x13C on the server). These are the port's own objects or are already handled.
- **The compiler and tool noise**. Register and stack-slot swaps that agree throughout (`HandleEvent`, `InitSeats`),
  block order (`ChangeStance` calls the same functions), padding, vtable stores, misvoted data addresses, and
  `push 0x820000` (the same constant, but a server function starts there).

The x87 comparison found no changed sum or product order in group C. Its only float differences are dropped calls,
layout offsets, and the copy protection's multiply.

Only comments changed in `src`, so no suite was run for this part.

## Part 6: group E and F, the server functions with no client pair (2026-12-12)

Group E is a server function no client function is paired with; group F a stand-in in `hd2ds_sabresquadron/src`
whose server copy is not empty. Reading group E showed the inventory had missed server code, so the tools changed
first.

**Tool changes.** `ds_compare.py`:

- A marked client function Ghidra made no function at (reached only through a pointer, like `OnFatalError` and
  `DeleteProfile`) was dropped with its mark (24 marks). It is now sized by its server copy's instruction count,
  unless a known client function starts in the way.
- Every function of the server's incremental link has a thunk in the ILT (0x401005..). The 2,063 thunk targets
  Ghidra made no function at are now server functions too (`ILT_` in the inventory), ending at their padding. Paired,
  one is sized by its client like an address without a function (its extent runs on into a jump table).
- A server function is unreferenced when no call, jump, operand or data word names it or its thunk (782). The client's
  link dropped its unreferenced functions and the incremental link kept the server's, so these take no part in the
  position and the unique-fingerprint pairing (a dead copy had made a live one's fingerprint not unique). Written to
  `ds_extra.json`.

`ds_inventory.py` lists the `ILT_` functions in group E, marks the unreferenced ones, and counts them in the report.

**Marks.** The port had the server versions; only the marks were missing: `RunGame` (DS 0x00725c80),
`StartFromCommandLine` (DS 0x00706990), `StartIntro` (DS 0x00706bb0), `StartStep` (DS 0x00706bd0),
`EndClientUpdate` (DS 0x00708210), `UpdateClient` (DS 0x00708230), and the volumetrics' `Load`s (DS 0x0049fd00,
DS 0x004a01d0). All but `StartStep` and the loads went to group B (phase 2).

**Counts.** A 6159, A2 374, B 469, C 116, C2 91, D 83, E 972, F 98, N 2694. 85 rows lost their pair, and 83 of
them have a server copy that is dead (nothing reaches it): the CD key's GameSpy client (`ValidateCDKey`, the server
checks no key), the command map's paths (`UpdatePath`, `BuildPathPoints`), the camera's `MoveCamera`, the
decorators and birds. The other 2 are 6-byte `GetTypeId` stubs that moved to their identical neighbours.

**Group E** (972, 190,568 bytes):

- **Dead** (796, 182,338 bytes): unreferenced (742 in the report), or named only by dead functions (the GameSpy
  CD key's file-local helpers, the server's copy of `MoveCamera`, the team's `GetSeenEnemies` copies).
- **The same code as a client function** (164): static objects' set-up and their `atexit` destructors, template
  copies (vector insert, tidy, copy), cache destructors, scalar deleting destructors, unwind helpers.
- **Read** (12). No port bug:
  - library code: the watchdog thread's `std::vector` of 50-byte messages (`007ab530`), a `map::clear()` the
    server inlined where the client erases begin to end (`0070bb60`, `Close`'s), a range destroy of 0x3c-byte items
    (`004ee630`, the vehicle's `Release`), a catch block (`00420099`);
  - `007262f0`: the server's own copy of the 0x424-byte start-up object's constructor, which the client builds inline
    in `RunGame` with the same fields;
  - `ILT_00675940`: `g_textStyles`' static constructor (the client's 0x00643b40);
  - `005a6670`: only calls itself (dead);
  - `007910b0`, `00792000`, `00792050`, `007922d0`, `00792d50`: called only from the dead GameSpy CD key code.

**Group F.** The 12 stub copies return what the port's stand-ins return: `InitCarEffects` true, `SetupCarEmitter`
false, `ReuseCarEmitter` -1, `StopEffect` true, `UpdateEngineSmoke` true; `SetTimer`, `SetBeamScale`,
`UpdateLamps`, the three effect updates and `RemoveSoundsFromSectors` are empty. The weapon pose's 4 (constructor,
destructor, `BindSkeleton`, `Reset`) were tested against the server in part 4b.

**New C and C2 rows** (5 and 1), all harmless:

- `StartStep`: the client's copy protection (a failed check from the third mission sends the campaign back to its
  start) is not in the server, and the port drops it. The server's video step makes a 12-byte state whose slots the
  port's `C_VideoState` already copies under `HD2_DEDICATED` (`Start`, `Stop`, `HandleInput` return true).
- Wrong position pairs: the `C_VideoState` constructor with the server's `GetTypeId` stub, `StaticInit_405c60` with a
  `ret`.
- `C_TrackModule`'s constructor: the same code, only its vtable is mapped to another address.
- `007380f0`: the client calls `GetTickCount` through its `.dogui` section (the copy protection's wrapper), the server
  through the import.
- C2 `CloseThunk`: `Close`'s thunk (`Close` is in group B).

**Code past Ghidra's ends.** Outside every measured function, 46 runs are tails of the function before them (code
reached by a branch, past Ghidra's end). For the A and A2 rows the whole server function was compared with as many
client instructions: every one agrees up to its last `ret`; what follows is jump table data (`RayTestWaterCell`'s
one other difference is a call to the next function, `RayTestWaterRect`, in both). The B rows with tails
(`C_MissionLoader::LoadObject`, `MoveItem`, `UpdateClient`, `AttachModel`, `DropItem`, `RestartCoop`, ...) are
tested whole in phase 2. The rest outside every function is data (jump tables) or the dead GameSpy CD key's
file-local functions, which have no thunks.

Five GameSpy marks (0x0073a290..0x0073aad0) still pair nothing: their server copies have neither a Ghidra function nor
a thunk. Only comments changed in `src`, so no suite was run for this part.

## Part 7: phase 2 starts; what the server-mode suites run, and the networking (2026-12-12)

Phase 2 tests groups B (469 rows: the port's server build compiles them differently) and D (83: server only) against
the server's original.

**What the suites already run.**
- `ds_translate.py --all --coverage` runs the server-mode suites with gcov (`run_suites.py --coverage`).
- `_re/tools/ds_coverage.py` links each B and D row to its port functions, as `ds_inventory.py` does, and looks them
  up in that report. Server-only marks are linked the same way.
- The suites in scope compare against the server's original, so a row whose function runs there is tested.

Full run, 193 suites: 191 pass, `mp_setup` lacks its data, and `human.small_files` failed only in the coverage build
(below).

| State | B | D |
| --- | ---: | ---: |
| run | 364 | 23 |
| compiled into a suite, never run | 35 | 8 |
| no suite compiles it | 70 | 9 |
| a mark on an instruction or data | - | 43 |

The rows not run are the work of the next parts. Most are in files whose suites are out of scope in server mode:
- the shots, the game effects, the particles, the first-person view and the fonts;
- the movie and video states, the speech slots and the items.

**The networking and the server's start, loop and settings.** Every B and D row of `src/net`, `app.cpp`,
`game_app.cpp`, `mp_settings.cpp`, `globals.cpp` and `crash_report.cpp` runs, except these:
- the GameSpy SDK's list sort and count (8 rows, `gamespy_browser.cpp`): nothing in the server calls them;
- `C_GameApp::HandleInput`: empty in both servers (DS 0x00709430), and g++ inlines it into `UpdateClient`, which runs;
- `ReadUnicodeInput`'s and `InitUnknown8CA4C8`'s server lines: the server build never calls them (only the client's
  chat line and its `InitGame` do).

The marks on instructions in these files all run (their line counts are in `ds_coverage.py`'s output).

**Mutants.** The client's mutants already cover the code both builds share, so these target only the lines the
server build alone compiles. `_re/tools/ds_ranges.py` finds those lines (`#ifdef HD2_DEDICATED` bodies and
`#ifndef`'s `#else`), and `_re/harness/ds_mutrun.py` runs `mutrun.py` in the translated tree against the server's
original.

| File | Suite | Killed | Equivalent | Not compiling |
| --- | --- | ---: | ---: | ---: |
| `net_commands.cpp` (the console line) | `net.cmds` | 9 | 0 | 2 |
| `net_console_commands.cpp` | `net.cons` | 3 | 0 | 0 |
| `net_game.cpp` (Close) | `net.sess` | 3 | 1 | 1 |
| `net_session.cpp` (Host, the voice) | `net.sess` | 9 | 1 | 0 |
| `app.cpp` | `app_diff` | 10 | 2 | 1 |
| `game_app.cpp` | `game_app` | 4 | 0 | 1 |
| `mp_settings.cpp` | `mp_settings` | 2 | 0 | 0 |
| `crash_report.cpp` | `crash_report_diff` | 3 | 0 | 0 |

The equivalents are explained in each list's header:
- a buffer a byte longer;
- `(void)onServer;`;
- a key constant only ever compared with 'W';
- the server's `GetCDKey`, whose result is unused.

`net_autorestart.cpp` was mutation-tested against the server on 2026-12-09, before this review
(`COVERAGE.md`). `ng_diff` does not reach Close's server lines, but `sess_diff` does.

**Harness.** `human.small_files`'s lightmap test cut a saved name 1 to 4 bytes short. With 1 or 2 bytes cut, the
name's length is read from the lightmap's bytes and the name itself is not read. Both sides then look up a stack buffer
that nothing wrote. The bytes there differed only in the coverage build. The cut is now 3 or 4 bytes. The original
reads its saved names just as the port does (DS 0x004a2400), so there was no port bug. The suite passes in both
modes.

No port bug was found, and only test code changed: no suite outside the two runs above was rerun. The Ghidra database
is unchanged.

## Part 8: the rules of play; client-role mutants (2026-12-12)

The rules of play are `game.cpp` (rounds, scores, the end), `mp_zone.cpp`, `team.cpp`, `spawn_point.cpp`,
`mission_loader.cpp`, the campaign's objectives, `squad_order.cpp` and `actors_module.cpp`. Their group B and D rows
all run in the server-mode suites (`ds_coverage.py`), except one.
- `C_MissionDef::AreObjectivesInactive` (D, DS 0x0047a4a0). The server keeps it as its own function, while the client
  and the port inline it. I read it against the port. Both return false at the first objective whose status (+0x10)
  is not inactive (4), and true otherwise, including when there are none.

**Client-role mutants.** In the port's server build, `GAME_ROLE_CLIENT_TEST` is 0 (part 3), so these files' client
tests (`IsClient()`, `IsNetClient()`, the constant) are false at compile time. That changes the build without an
`#ifdef`.
- `_re/tools/ds_mutations.py` writes the server-mode lists. It applies `gen_mutations.py`'s kinds to the lines only the
  server compiles, and adds a "role" mutant for each client test outside client-only blocks. The role mutant makes the
  test read `GAME_ROLE_CLIENT` again, so the client's branch runs whenever the role has the bit: `GAME_ROLE_LOCAL` at
  the start, `GAME_ROLE_CLIENT` after a join.
- A killed role mutant means a suite drives that line in such a role and the server's original does not take the
  client's branch there.
- A line whose text repeats in its file is widened by the lines before it until it is unique. Part 7's lists had
  skipped those lines.

| File | Suite | Killed | Equivalent |
| --- | --- | ---: | ---: |
| `game.cpp` | `human.game` | 7 | 1 |
| `mp_zone.cpp` | `mp_zone` | 2 | 1 |
| `team.cpp` | `human.team` | 2 | 3 |
| `spawn_point.cpp` | `spawn_point` | 4 | 1 |
| `mission_loader.cpp` | `mission.loader` | 1 | 0 |
| `actors_module.cpp` | `actors` | 7 | 0 |

The equivalents:
- the interface's input filter, an empty stand-in in the server build;
- `mp_zone.cpp`'s own `IsClient`, whose calls are all in client-only blocks;
- three bare `GetGame()` calls, kept as the server's copy has them;
- a line in `C_SpawnPoint::OnMessage`, which returns at its first test on the server.

`squad_order.cpp`, the campaign and `operation_end.cpp` have no such lines.

**The networking again, with role mutants.** Each line below was killed, and none of the new mutants survived for a
non-equivalent reason:
- `net_firewall.cpp`'s message on opening the firewall (`net.fw`);
- `net_messages.cpp`'s server message (`net.msgs`);
- `net_players.cpp`'s score line (`net.players`);
- `net_game.cpp`'s loopback queue and bandwidth step (`net.ng`);
- three repeated server-only lines of `Host` that part 7 had skipped (`net.sess`).

Three new mutants are equivalent:
- `SetPlayer`'s own test: every call of it in the server build is behind a client test;
- `Host`'s voice client: `StartVoiceClient` is empty in the server build;
- a buffer a byte longer.

One more does not compile. Close's and Host's lists are now one, `net/mutations/mutate_ds_sess.py`.

`ds_mutrun.py` gained `--inc` (include directories) and `--only` (labels). No port bug was found. Only test code
changed, so no suite was rerun. The Ghidra database is unchanged.

## Part 9: the soldiers: shots, items and equipment (2026-12-12)

The soldiers' server versions are `shots.cpp` (bullets, projectiles, grenades, their manager), the items
(`item_instances.cpp`, `item_defs.cpp`, `items_module.cpp`, `item_actor.cpp`), `human_equipment.cpp`, the first-person
view, the equipment screen, and the two modules the server keeps as shells: graphic effects and particles.

**A shots differential, `shots_diff`** (`_re/harness/script/sh_diff.cpp`, `build_sh.bat`, in `run_suites.py`). No suite
compared the shot manager with the original before; `shots` (part 1 of the human) tests the port alone. Each case
builds a manager on both sides and runs random operations against them: firing bullets, projectiles and thrown items,
ticks and updates, hits and their effects, near misses, blood, mission stop and restart. It compares the managers'
fields, every shot's state and the logged engine calls. 1,500 cases a run; client mode against
`HD2_SabreSquadron_unpacked.exe`, server mode (through `ds_translate.py`) against the server. The server's manager
is smaller (0xA4 bytes, no decals or blood stains), so the test reads its fields at the server's offsets.

**Port bugs found and fixed** (all on main: the original does not share them):
- `C_BulletShot`'s trace distance (+0x54) was an int. The original adds each tick's length to it as a float
  (0x0044b525). A tracer is hidden for its first 30 m of that distance (a flare lights within 100 m). The port dropped
  each frame's fraction, so a tracer showed later than in the original, and at under 1 m a frame (high frame rates) it
  never showed.
- `C_ThrownShot::Tick` returned true for every state but flying. The original returns the state (0x0044d285) and the
  manager removes a shot that returns 1 (finished). An impact grenade (state 2) was removed on a client before its
  `Update` exploded it.
- The order of the sums in the original's inline vector code. Its copies of Normalize, Magnitude and Dot add the
  squares or products z first at most sites in `shots.cpp` (y first in the client bullets' and the ejected shells'),
  and the port used the SDK's x first. The results differ in the last bit, enough to change a ricochet, a near miss
  or a hit's damage. `shots.cpp` now sums in each site's order (`NormalizeIn`, `MagnitudeZyx`, `DotZyx`); the
  near-zero test is the copies' integer compare.
- On the server, `FireBulletFrom` passed the flare flag. The server's copy (DS 0x0046b9e8) passes none, so its
  signal flares fly at a bullet's speed.
- On the server, `SprayBlood` added a blood drop. The server's copy is empty (DS 0x0046a750).

**The other rows**, none of which a server-mode suite runs, were read against the server's copies (call sequences of
the client's and the server's functions, side by side). The server's copies leave out the same calls as the port's
server branches:
- the items module's surface marks (`Done`, `Update`, `SaveGame`, `LoadGame`), the stains in `AttachModel` and
  `DetachModel`, the item images (`~C_ItemDef`, `GetImage` returns null), the item actor's hit sound;
- `PutAwayHandsItem`'s first-person events, and the first-person view: `GetAimOrigin` returns the camera's position,
  the rest are empty (each starts with the port's client test);
- the weapon's sounds: `PlayEmptySound` and `PlayActionSounds` are empty, `PlayShotSound` keeps only the AI's noise,
  `Reload` plays no sound, `Fire` creates no particles;
- the equipment screen's null cursor (part 4d);
- the graphic effects' server module, whose 25 stubs return what the server's do (1.0f for the time scale and the
  ground cover), and the particles module (`Create` returns -1, saves and loads nothing);
- the server-only `SprayBloodRandom` (empty) and the shots' unused slot 0x1C (returns 1).

**Coverage.** In server mode `shots_diff` runs every `shots.cpp` row of groups B and D but five, read against the
server: `C_BulletShot::Release` (no particles to destroy), `PlayExplosionEffects` (empty), the two unused slots 0x1C,
and `C_ThrownShot::OnContact`. `OnContact` does run (the test's contact operation); `ds_coverage.py` misses it
because it is `__fastcall`. Its server copy has no bounce sound, like the port's.

**Mutants.**
- Server mode (`script/mutate_ds_sh.py`): 16 of 16 non-equivalent killed. The 10 equivalent are `(void)` casts and
  a flare's sparks, which the server never makes. Two role mutants (a projectile's hit effect, a grenade's bounce
  sound) first survived: the test's materials never had a hit effect, and its items no category (the bounce sound's
  group). Both were added to the test.
- Client mode: the fixes changed lines that 36 entries of the shots lists named; they were removed from
  `mutate_shots1.py` through `2c.py`. `shots/mutations/mutate_shots9.py` lists the changed lines: 44 of 63 building
  killed. Of the 19 left, 10 are equivalent, 3 are float boundaries, and 6 are near-zero vectors with x = 0, which
  no test normalizes.

**A test fix.** `human.aictl` failed in server mode after these changes (14 of 60,402). When `UseItem` returns early
(a networked player that is not the local one), both sides' `OnBodyFlags` send the unwritten `origin`, and the
original's copy read what the port's earlier calls had left on the shared stack. The test now zeroes the stack before
each side's call. The original has the same flaw, so it is not a port bug.

`GetWorldDir` in `i3d.h` sums x first; the original's copy inlined in `EjectShell` sums y first. Other callers of it
were not checked: it is shared engine code, left for a later part. The full client suites pass (246, `mp_setup`
without its data), and so do the server-mode suites (193, `mp_setup` the same). `human.aictl` and `shots_diff` changed
after those runs and were rerun alone in both modes. The Ghidra database is unchanged.

## Part 10: the vehicles (2026-12-12)

The vehicles' server versions: the car actor (`car_*.cpp`), the vehicle physics (`vehicle_*.cpp`), the seat weapons,
the Junkers, the submarine and the physics module. Their group B and D rows all run in the server-mode suites
(`car.orig`, `vehicle.orig`, `seat.weapon.orig`, `junkers`, `submarine`), except four, which were read against the
server's copies:
- `CarOnVehicleImpact` (DS 0x004c2020): the server's copy leaves out the local driver's test, which folds away in the
  port's server build (`GAME_ROLE_CLIENT_TEST` is 0).
- `CarOnPartOff` (DS 0x004c2700): no lamp breaks with the part (the port's `#ifndef`); the server inlines the debris'
  `SetVelocity`, and its push sums match the port's.
- `C_Vehicle::LoadGlassTextures` (DS 0x004f1a50) returns true; `OpenSound` (DS 0x004bd8b0) returns 0.

The physics suite tests the port alone, so `physics.cpp`'s two server lines were read instead: the server's
`C_PhysicsModule::Tick` (DS 0x0042d3a0) drops the doors' client test, and its `Update` is a bare `ret 4`, as the
port's server build has them.

**Mutants** (`script/mutate_ds_cr.py`, `_vh`, `_sw`, `_jk`, `_sb`). `ds_mutrun.py` takes the server build's own sources
(`hd2ds_sabresquadron/src/*_ds.cpp`, named in the translated bats) as `--extra`. The car and vehicle tests run 300
cases per mutant, and the weak survivors run again on 1,500.

| File | Suite | Killed | Equivalent | Not reached |
| --- | --- | ---: | ---: | ---: |
| `car_*.cpp` | `car.orig` | 5 | 17 | 0 |
| `vehicle_*.cpp` | `vehicle.orig` | 11 | 6 | 5 |
| `seat_weapon.cpp` | `seat.weapon.orig` | 1 | 2 | 0 |
| `junkers88.cpp` | `junkers` | 3 | 9 | 0 |
| `submarine.cpp` | `submarine` | 0 | 1 | 0 |

- **The role mutants are equivalent here.** In server mode `cr_diff` and `sw_diff` fix the role at the server's,
  because in other roles the original server's Update and Tick call each other without end. A dedicated server is
  in that role for the whole of a mission. So the client branches these mutants open never run, and their 15
  mutants (13 for the car, 2 for the seat weapon) are equivalent.
- The other equivalents are `(void)` casts, the wreck's particle handles (-1 already on the server), extra matrix
  reads after the frame is up to date, a result nobody reads, and a door turn about the y axis.
- **Not reached:** the automatic gearbox dropping more than one gear at once, in `Step` (DS 0x004f835a). The 1,500
  cases reach it 13 times and never its second test. It was read against the server's loop instead, and matches the
  port's server branch: the ratio product first, then the shift-down and shift-up compares one gear down.

No port bug was found. Only mutation lists and docs changed, so no suite was rerun. The Ghidra database is
unchanged.

## Part 11: the AI, the scripts and the rest of group B (2026-12-12)

The AI's and the scripts' group B and D rows all run in the server-mode suites (`ds_coverage.py`). This part takes
the rest of group B: the rows that no suite runs, and the server-only lines of every file the earlier parts left.

**The rows no suite runs, read against the server's copies.** Most of them are menu, font, video and sound stubs.
These match the server's copies:
- the stubs' return values:
  - `C_MovieControl::Create` false, `HandleMessage` true;
  - the fonts' `Add*Font` true;
  - `C_PagedTextBox::RenderPage`, `ApplyGamma`, `ApplyMouse`, `SetDopplerWobble`, `ResetSpeechSlots` and
    `StopFrameSpeech` empty;
  - `IsHumanSpeaking` false;
  - the video and movie states' `Start`, `Stop` and `HandleInput` true;
- the graphic effects' stubs (`LoadGame` true, the model setters false, `GetGroundCover` and `GetTimeScale` 1.0);
- the particles' `SaveGame` and `LoadGame` (true), and `OpenSound` (0).
- `C_Cursor::SetClicksOff`: the server writes a byte at 0x883e20 that nothing reads, while the port's server cursor
  does nothing.
- `DrawClouds`: the server never loads the cloud textures, so the port returns at its first test. The server's copy
  is an empty `ret`.
- `C_DescriptionScreen::Tick` and `C_MedalDescriptionScreen::Tick` (DS 0x006a3180, 0x006a3870): the server keeps
  only the hiding branch. The port's server cursor has a still time of 0, so it takes the same branch.
- The menus' drag-and-drop functions, the game menu's item notify and the squad menu's soldier notify: these differ
  from the client's only by the cursor's calls, which do nothing on the server. `S_VertexAnimPlayer::Reset` differs
  by one virtual slot of the engine's interface.
- The GameSpy SDK's list sort and count: nothing calls them. `SBServerListSort` and `CompareIntKey` match their
  server copies (DS 0x0079ac70, 0x0079acf0).

**Port bugs fixed** (two server stubs the port had left as the client's code):
- `C_MovieControl::Refresh` (DS 0x006a1770) is an empty `ret` in the server. The port's server build read the stream
  that its `Create` never makes.
- `GameRenderCallback` (DS 0x0070da40) returns 0 in the server. The port's server build ran the client's overlay
  code.

**Mutants.** These lists cover the server-only lines and client-role tests of 49 files, all but `net_autorestart.cpp`
(tested 2026-12-09). Each list's header names its suite, how it is run, and why each survivor survived.
- `_re/harness/ds_mutsuite.py` is new. It runs a list on a suite by name. It takes everything from the suite's bat:
  every define, the `--wrap` options and response files, the helper objects, and the sources the line includes.
  `ds_mutrun.py` reads only part of that, so the human suites (`HUMAN_*` defines, `%WRAP%`) and `human.mt`
  (`--wrap`) did not build or did not pass under it.
- `items.human` also needs the equipment save that `run_suites.py` finds in the user's temp folder.

| | Mutants |
| --- | ---: |
| killed | 82 |
| do not build | 9 |
| survived: a `(void)` cast or a read with no effect | 56 |
| survived: a client-role test the suite runs in the server role only | 37 |
| survived: the GameSpy list sort and count, which nothing calls | 23 |
| survived: other, explained one by one in the lists | 30 |

- **The role survivors.** Part 3's audit found that the server's original never tests the client bit, and the port's
  constant 0 does the same. These suites run the lines in the server role only, so the mutant's client branch never
  opens. Where a suite does drive the line in a client role, the role mutant was killed: 57 of them, in
  22 files (`human_combat.cpp`, `script_vm.cpp`, `actor.cpp` among them).
- **The other survivors**:
  - stubs no suite calls, whose values were read against the server;
  - `C_CameraModule::Update`, which is empty in the server (DS 0x004873e0), so its mouse lines are unreached;
  - particle ids and a stream that are already -1 or null;
  - `ReadUnicodeInput` and `InitUnknown8CA4C8`, which the server build never calls;
  - three fields the tests do not compare. Each was read against the server's asm:
    - the melee tracker's tick count (DS 0x005e8290);
    - the human's `m_deadTime` (DS 0x005abfd9);
    - the weapon pose a server death settles (DS 0x007b0ce0).
- `script_vm.cpp`'s lines are tested on `script.commands`: all 10 killed. Its first suite, `game_app`, did not reach
  them.

The server build links with the two fixes (`hd2ds_sabresquadron/build.py`: 0 unresolved). The Ghidra database is
unchanged.

## Part 12: what phase 0 turned up: group C's port bugs and group E (2026-12-13)

This part closes phase 2. It covers what phase 0 left open: the group C rows (the port's code differs from both
originals) and group E's live functions.

**The inventory does not regenerate the same.** The full regeneration (`ds_compare.py`, then `ds_port_compare.py`
and `ds_inventory.py`, in `T:\mutwork\ds0`) gave a different pair map from the one phase 2 used:
- 192 pairs lost, 261 new and 9 moved (`Refresh` 0x004922a0 to DS 0x004a7860, for one);
- most lost pairs are "unique" or "position" pairs whose server function is now unpaired (`RemovePlayer`,
  `HermiteInterpolate`, `BroadcastGlobalAlarm`);
- 172 data-map entries changed.

The server-mode suites (`ds_translate.py --all`) translate addresses through that map. On the new map 4 suites
crashed in the original's code and 4 failed: `human`, `human.move`, `path_points`, `volumetrics`, `human.squad`,
`camera.module`, `game_app`, `menu_game_menu`. On the earlier map, with the same sources, all 8 pass.

`ds_compare.py` reads the live Ghidra function lists, so a changed function set moves the position and unique
pairs. Which change caused this is not yet known. `T:\mutwork\ds0` keeps the earlier map (the new one is in
`T:\mutwork\ds6\regen`), and `DS_INVENTORY.md` is unchanged in this part. Making the pairing reproducible is left for
its own part.

**The GameSpy marks that pair nothing.** Five functions are marked with server addresses that have no pair in the
map: the two hash tables' hash and compare (DS 0x00797700, 0x00797720, 0x00798270, 0x00798290) and
`FreeSharedString` (DS 0x00797750). These were read against the server's asm. The hash (DS 0x00798130) multiplies by
-0x63306CE7, the port's 0x9CCF9319, and lowercases each character. The compare is `_stricmp` of the first fields, and
the free releases the first field. The server passes the element in ECX, but the port's tables call their own
callbacks, so the convention does not matter.

**Port bugs fixed: the order of a normalize's square** (on main: both originals agree, and the port differed). The
game's inline copies of `S_vector::Normalize` sum the square in one of three orders. Float addition is not
associative, so the order can change the last bit. `I3D_frame::GetWorldDir` (0x0041d200, DS 0x0043da40) sums
`(y² + z²) + x²`. The port's `GetWorldDir` summed `(x² + y²) + z²`, the order of `S_vector::Normalize`.

`T:\mutwork\ds6\wdir.py` lists every inline normalize in a function and its server pair: whether it reads a frame's
world z axis (frame +0x60) and which square is summed last. The port's 18 `GetWorldDir` calls compared:

| Site | Client | Server | Port now |
| --- | --- | --- | --- |
| `C_HumanEquipment::AttachModel`, `DetachModel` (cases 4, 8), `Unknown7938f0` | x last | x last | `GetWorldDir` |
| `C_HumanIdle::Update`, `C_HumanVisual::ProcessAnimEvents` | x last | no normalize (a `(void)` read) | `GetWorldDir` |
| `C_HumanVisual::SetNetworkDirection`, `SetDirection` | x last | x last | `GetWorldDir` |
| `C_HumanIdle::UpdateInteraction` (the model's facing) | x last (0x00756e8b) | z last (DS 0x007bbdda) | split by `HD2_DEDICATED` |
| `AnimationActor::Step`, the car's `ThrowOff`, `DetachModel` case 9 (twice) | z last | z last | `GetWorldDirXyz` |
| the seat weapon's `TurnToView` and `Fire`, `Footstep` (client only) | z last | z last / `ret 4` | `GetWorldDirXyz` |
| `ExecuteCommand`'s wire cut (client branch) | z last | x last (already `NormalizedGame`) | `GetWorldDirXyz` |

- `I3D_frame::GetWorldDir` (`src/ls3d/i3d.h`) now sums as the original's own copy. It is `NormalizedGame()`, whose
  tests, fall-back axes (x, z, y) and scaling match 0x0041d200 line by line.
- The new `GetWorldDirXyz` keeps the x-first order for the sites whose inline copy sums z last.
- The vehicle setup harness's `ThrowOff` check expects the debris direction exactly, so it now uses
  `GetWorldDirXyz` too.

**How the tests missed it.** The human harness compares floats within 2e-4 (`g_tol`), so a one-bit difference in a
direction passes. All the suites passed with the old order. `human_test.cpp` now reads env `HUMAN_TOL`, and
`HUMAN_TOL=0` compares exactly. Exact runs of `human.visual` and `human.idle` found two more sites with the same
kind of slip, in both originals:
- `C_HumanLocomotion::UpdateCollisionVolumes` (0x00764748, DS 0x007cb6d8) sums the world z axis's square
  `(x² + z²) + y²`, a third order. `m_volumesDir` differed in its last bit.
- `C_HumanMovement::UpdateHitSpheres` (0x0075be9b, DS 0x007c21bb) sums a dead body's axis `(y² + z²) + x²`. The first
  hit sphere's y and the volumes' places differed in their last bit.

`S_vector::NormalizedBy(square)` is new (`src/ls3d/math.h`): the same rules with the caller's square.
`NormalizedGame` calls it.

With these fixes, `human.visual` and `human.idle` pass with `HUMAN_TOL=0` (they failed 16 and 10 checks).

**Left for a later sweep.** Twenty-one of the 45 human suites still fail with `HUMAN_TOL=0`. Some fail a few checks
(`human.scripted` 1, `human.sniper` 3, `human.player` 17), others thousands (`human.self`, `human.weapon`,
`human.body`, `human.ik`). The differences are one-bit float differences, for example:
- `DropItem`'s place (`OnHit`, `OnDeath`);
- `TrackSetDirection`'s argument;
- the mixer's +592.

Some will be the same kind of order slip. Others are the harness's own trig and library calls, which the tolerance is
there for. Each needs its asm read; that is a sweep of its own.

**Runs.**
- Client: all 246 suites pass (`mp_setup` lacks its data, as before), and the server build links
  (`hd2ds_sabresquadron/build.py`: 267 compiled, 0 unresolved).
- Server mode (`ds_translate.py --all`, the earlier pair map): all 193 suites in scope pass (`mp_setup` lacks its
  data). In the last full run `human.aictl` failed 14 checks; it passes now.

The Ghidra database is unchanged.

## Part 13: a stable pair map (2026-12-13)

`ds_compare.py`, run again on 2026-12-12, gave a pair map that crashed or failed 8 server-mode suites (`human`,
`human.move`, `path_points`, `volumetrics`, `human.squad`, `camera.module`, `game_app`, `menu_game_menu`). Against
the map phase 2 used, it lost 192 pairs, gained 261, moved 9 and changed 172 data-map entries.

**Cause.** The tool is deterministic: run again on the same inputs, it gives the same map byte for byte. The map
phase 2 used was made before part 6's change, and the marks grew by 44 since (phase 2). Part 6 kept unreferenced
server functions out of the unique-fingerprint and position pairing. But a dead server copy is often the server's
only copy of a live client function, like `RemovePlayer` (0x00401a90, DS 0x0041ad90),
`HermiteInterpolate` or `BroadcastGlobalAlarm`. 131 "unique, same" pairs and 33 position pairs were lost that way,
and the data votes their bodies gave went with them. The new marks then changed which pairs were learned first. A
pair learned from a stretch that only aligns by shape can take a server function before an exact match does:
`BindSkeleton` (0x0079c780, 3,501 bytes) took `FindHeadDummy`'s 30-byte server copy (DS 0x007ea5e0), and
`FUN_006c58b0` took the wrong one of `EraseAnims`/`EraseNames`.

**Tool changes.** `ds_compare.py`:
- The fingerprint pass takes unreferenced server functions again. A live match wins; a dead copy pairs only when no
  live one matches and it is the only one.
- A learned pair whose own verdict is length or code is weak. A unique fingerprint match takes its server function
  (or its client function) from it.
- Position pairing pairs a dead server copy only when it is the same code (same or offsets). Most dead copies in a
  gap are the server's emptied versions (`ReadTypedChars`, 22 bytes), which the server-mode suites take for absent.
- Position pairs need the same RET pops on both sides. `DrawClouds` (`ret 4`) had paired with a lone `ret`
  (DS 0x004a1560), and the volumetrics suite crashed on the stack; `DrawString`, `DrawCaret` and `C_VideoState`
  went the same way.
- A fixed order: marks read in sorted file order, fingerprints kept as tuples (Python randomizes string hashes;
  only a collision could have changed the grouping). Two runs with different `PYTHONHASHSEED`s write the same
  `ds_pairs.json` and `ds_extra.json`.

`ds_translate.py` pairs `StartSwimSound` (0x00770a40) by hand with the server's emptied copy (DS 0x007da670, 22
bytes: the aligned frame and the sound request's `Init`). Nothing calls that copy, and it is not the same code, so
the tool no longer pairs it.

**The map.** Against phase 2's map: 25 pairs lost (14 learned and 8 position "length" pairs, 3 learned
"same"), 339 gained, 10 moved. Every moved pair now lands on a "same" pair or on a mark; four of them match
`ds_translate.py`'s hand fixes (`ApplyMusicVolume`, `Refresh`, `GetSize`, `StartVoiceClient`). One data-map entry
changed. `SetViewDir` (0x007b92e0) lost its position pair: DS 0x007df8c0 is `Set`'s exact copy (18 bytes each).

**Runs.** Server mode (`ds_translate.py --all` on the new map): all 193 suites in scope pass (`mp_setup` lacks its
data), the same as on the earlier map. The new map is in `T:\mutwork\ds0` (the earlier one is kept in
`T:\mutwork\ds6\before`).

**Inventory.** Regenerated: A 6280, A2 375, B 475, C 117, C2 93, D 84, E 728, F 98, N 2810 (from a clean checkout of
the last commit). Group E is 244 smaller: the dead copies paired again.

The Ghidra database is unchanged.

## Part 14: the human float fixes on the server (2026-12-13)

The exact-compare sweep (`85230778`, `294db13d`, `d76b40ae`: sum orders, float rounding, unrounded angles, double
constants) changed 82 functions, by the original addresses its comments give. The server's side of them:

- **31 have a "same" pair.** objdump of client and server, addresses masked, is the same instruction for
  instruction, so the fixes hold for the server as they are.
- **11 have a pair that differs** (A2 / B / C). In `Hit`, `ApplyRemoteHit`, `Update` (0x00763c30), `Die`,
  `ApplyHit`, `SteerForward`, `Interact` and `MoveOnGround`, the x87 trace at every changed site sums in the
  server's order too (other stack offsets; in `ApplyHit` the first two terms the other way round, the same float).
  `Footstep` and `UpdateDetail` are empty on the server, and the weapon pose's `SetMode` (DS 0x00805df0) has no
  float code.
- **40 have no server copy.** The pose files the server build leaves out (body, dead, hold, ragdoll, seats,
  weapon, weapon pose) and the ragdoll / IK helpers of `human_pose_physics.cpp` and `human_pose_ik.cpp`. The
  stand-ins in `hd2ds_sabresquadron/src` have no float math. `AddBloodPool` (0x00787570) is built, but only the
  client-only `human_pose_dead.cpp` calls it.

No change was needed. **Runs:** the server build links (0 unresolved); server mode (`ds_translate.py --all`): all
193 suites in scope pass (`mp_setup` lacks its data).

The Ghidra database is unchanged.

## Part 15: AngleTo outside the human code (2026-12-13)

LS3DF's `S_vector::AngleTo` leaves FPATAN's result on the x87 stack, finer than a float; a caller that computes
or compares on it before storing it sees those bits (`AngleToUnrounded`). The client calls it 42 times
(`CALL 0x007e533e`). By the instruction after each call:

- **7 store it as a float first** (FSTP): `CanTurnTo`, `AlignToSlope`, the bike's `Update`, `Solve`'s last
  (0x00512375), `HasRoomToFall`'s second, `PitchTowards`' first, `AlignDeadBody`. The port's plain `AngleTo`
  matches.
- **35 use the x87 value.** Already ported unrounded: the camera (`MoveCamera`, `PlaceCamera`), the compass
  heading, the rigid body (`StepWheel`, `Collide`), the vehicle (`Solve` 4, `UpdateWheelContacts`, `CollideBody`,
  `LoadState`), `LookToward` and the human sites the float sweep fixed. Not ported, and dead (no caller, no pointer
  to them): 0x004633c0, 0x004f4cc0, 0x00788b60, 0x00789220, and 0x005c63f0 (called only by the unreferenced
  0x005c1ec0).
- **Two were port bugs**, compared rounded to a float: `CarOnVehicleImpact`'s roof test (`> 2.7`, 0x004d4877)
  and the melee tracker's `FollowPath` turn limit (0x005cc0bc). Both now use `AngleToUnrounded`. The server's
  copies compare unrounded too (`FollowPath` DS 0x005e3ca0 is the same code; `CarOnVehicleImpact` DS 0x004c212d).

**Runs:** client: the 11 vehicle suites, `car.orig` and the four melee tracker suites pass; server mode: `car.orig`
and the melee tracker suites pass; the server build links.

The Ghidra database is unchanged.

## Phase 3, part 1: both servers alone, side by side (2026-12-13)

**Set-up.** The original runs from `H:\HD2_PortRun`. The port needs its own game folder, because both servers change
into their exe's folder and the port loads its own `LS3DRF.dll`: `H:\HD2_DSPortRun` is a copy of the run folder
made of hard links (no extra space), with the port's `LS3DRF.dll` and the port's server under the original's file
name, `HD2DS_SabreSquadron.exe`. The name matters: DirectPlay's `IPAddressFamilySettings`
(`HKLM\SOFTWARE\WOW6432Node\Microsoft\DirectPlay8`) force IPv4 per exe name, and this machine has an entry for
`HD2DS_SabreSquadron` but none for `HD2DS_Port`. Under its own name the port bound its game port to a link-local IPv6
address while the original bound `192.168.1.29:11101`; under the original's name both bind the same four sockets
(the DirectPlay port on the LAN address, port + 1 the game's transport, + 2 the CD-key socket, + 3 GameSpy's
queries). Both use one config from `ServerConfigs` (`domain local`: no GameSpy master is contacted).

**Tools.**

- `_re/tools/ds_conlog.cpp`: runs a server under the debug API with a breakpoint on `C_Console::AddLine` (the
  console is a GDI window, its text not readable from outside) and logs each line with its time; it types commands
  into the console at given times (`--input`) and closes it with `WM_CLOSE`. The port's `AddLine` is inlined into
  `SubmitInputLine`, so its echoes of typed commands are not seen.
- `_re/tools/ds_conlog_compare.py`: the two logs' lines in order, without times, the tool's lines and the echoes.
- `_re/tools/ds_query.py`: GameSpy queries to the query port (legacy `\status\` and the like, qr2's 0xFE 0xFD).

**Results.**

- *Start-up*: the same lines ("Creating H&D2 Server v1.12", "Loading mission  Africa1", "Game running").
- *Queries*: the replies to all 11 requests are the same bytes (server keys, players, teams; no reply to a qr2
  challenge or to garbage).
- *Console commands* (help, listmaps, listplayers, listobjectives, mapname of a map the style lacks, nextmap,
  restart, removemap, an unknown command, svcmd, adminpass, kickplayer, dumpentity, vote): the same 314 lines, once
  one difference was fixed:
  - **`svcmd` on the server's console (port bug, fixed).** `IsPlayerAdmin(g_localPlayerSlot)` asks for slot -1 on
    a dedicated server, and both read the 0xC4-byte entry in front of the player table's heap block. The original
    said "You don't have admin rights!"; the port's heap gave it admin rights, so it posted the command instead.
    `IsPlayerAdmin` now answers false for a negative slot (`Fix:`), as the original does.
- *Map rotation* (Africa1, Poland, Arctic1; 1-minute rounds, one round a map; 270 s): the same 71 lines, the map
  changes at the same times within 0.6 s.
- *No config* (`-cmd` alone): both print "Can't open file md" (Q15), and `listobjectives` before hosting crashes
  both (S2).

No client joined yet: that, the recorded traffic between a client and each server, and the long run come next.

The Ghidra database is unchanged.

## Phase 3, part 2: a client joins each server

One client joined each server, for every pairing: the original client (`HD2_SabreSquadron.exe`) and the port's
(`HD2_Port.exe -window -nowait`), each against the original server and the port's. The config was `p3join.cfg`:
deathmatch on Africa1, `domain local`, port 11001, `warmup 10`. Each server ran under `ds_conlog` as before. The
client ran with `-cmd domain local port 11001 join ADDRESS` from the test profile "test" in `H:\HD2_DSPortRun`.
The test profile got the deathmatch presets of the user's own profile. After 30 s on the Player Setup screen, a
script opened the equipment list, picked "Soldier-SMG" and pressed Accept, and the soldier spawned. Pictures were
taken at fixed times, and each run lasted 95 s.

**Tools.**

- `_re/tools/ds_relay.py`: a recording UDP relay on the four ports (DirectPlay, the game's transport, the CD-key
  socket, the queries). The client joins the relay, which forwards to the server and logs every datagram. Through
  127.0.0.1 the client's DirectPlay connect never reached the server, and the client waited at "Connecting to server
  ..." (with the original server too). Through another local address (VMnet1's 192.168.58.1) the join works.
- `_re/tools/ds_packets.py`: decodes the transport's datagrams. It unseals them (a 24-bit checksum, then XOR with
  `size * 0x800 + 0x1742BDCD`), then reads the message type, the ack fields and each packet's channel, kind, size
  and data. It counts the packets per run, or dumps them in order.

**Results.**

- *Server console*: the same lines in all four runs ("test connected", "test disconnected" when the client closed).
  Both servers ignore `WM_CLOSE` alike.
- *What the client sees*: the same Player Setup screen and equipment list. After Accept, the soldier spawns with the
  Sten on Africa1. The score sheet (seen on the original server) shows "Host name: \@". In every run the soldier
  stands somewhere else 35 s after the spawn, apparently a respawn when the 10-s warmup ends (the reliable
  messages below mark both at the same times on both servers).
- *The DirectPlay and CD-key ports*: the CD-key exchange is the same in all runs (27 and 3 packets, same sizes).
  The DirectPlay connect opens with the same packets (16, 16, 8, 190 bytes from the
  client; 16, 8, 237 from the server).
- *Reliable messages, server to client*: the same messages with the same kinds and sizes, in the same order and at
  the same times in all four runs (within 0.3 s). Examples: the welcome (162 bytes), the spawn (238), the round
  start (8, 137, 7), the warmup's end (6, 233), and the 37-byte status every 5 s. The bytes are the same except
  bytes 5-9 of the welcome, the spawn's position and time fields, the round restart's 8 bytes, and byte 9 of the
  status. Two runs on the original server differ in exactly those bytes too. The original client gets a second
  copy of the 137-byte message (a resend), on either server.
- *Reliable messages, client to server*: the same bytes in all four runs.
- *Unreliable updates* (the player's state, repeated until it changes): their sizes follow where the soldier
  spawned. In one run on the port server, about 200 of the usual 5-byte updates were 9 bytes. Repeats showed the
  same thing on the original server (194 nine-byte updates in one run, 369 eight-byte in another), so it is not
  the server.

No port bug was found.

The Ghidra database is unchanged.

## Phase 3, part 3: `-autorestart`

Each server hosted `p3auto.cfg` (`p3join.cfg` with `autorestart 1`, session "p3auto"). A script logged every server
process as it appeared and ended: its parent, its command line and when. It ran each server twice: once killing the
hosting server at 40 s, once typing `quit` into its console at 40 s.

**Results** (the same on both servers, to within the 0.5-s polling):

- *Start*: 1.2 s after start, the hosting server starts the watchdog, `hd2ds_sabresquadron.exe -autorestart`. It
  writes `XDServer_11001.txt`, and the two servers' files are byte-identical (476 bytes). Both files say
  `domain internet` and `roundlimit 1`, although the config set `domain local` and `roundlimit 0`.
- *Killed*: 0.6 s after the server is gone, the watchdog starts `hd2ds_sabresquadron.exe -cmd -exec DServer_11001.txt`, then
  another every 10 s (8 in 80 s), until the script stopped them. This is the original's flaw already noted in
  `net_autorestart.cpp`: the format's "%D" prints "D", so the restarted server reads a file that doesn't exist,
  hosts nothing, takes no mutex, and is replaced every round.
- *`quit`*: "Closing game. Wait please.", exit code 1, `XDServer_11001.txt` deleted, and the watchdog gone 0.6 s
  later.

No port bug was found.

## Phase 3, part 4: map changes

Each server hosted `p3rotj.cfg`: the rotation Africa1, Poland, Arctic1 (`roundlimit 1`, `roundcount 1`, port 11001,
session "p3rotj"). One client joined it through the relay and spawned on every map: after each change the client is
back at Player Setup with its preset reset, and Poland and the second Africa1 put it on the Axis side. Four
pairings (original or port server, original or port client) ran 285 s each, twice. Shots at fixed times went into a
contact sheet, and the relay's traffic went through `ds_packets.py`.

**Results**:

- *Console*: the same maps in the same order. Both servers change about 77.0 s after "Game running" (server times
  about 78.4 s, 155.8 s and 233 s). The port loads a map faster (Poland about 0.28 s, the original's 0.48 s), so in
  the port's runs a fourth change at about 310 s raced the logger's closing WM_CLOSE. Both servers exit on WM_CLOSE
  (exit code 1) with no client on, so the logger's ending is the same on both.
- *Client*: all 16 shots show the game in play, on every map, in every run.
- *Client to server*: the reliable messages are byte-identical.
- *Server to client*: the reliable messages and their sequence numbers are the same. Resends differ in timing,
  because the client is silent for about 33 s while it loads each map.
- *The static weapons' stores*: on the change back to Africa1, a 137-byte message holds six static weapons' store
  messages (actors 41 and 81 to 85, `MSG_STORE`, items of type 216). Each gun sets `m_storeChanged` when the map
  starts and sends its store on its first tick. At first it looked as if only the port's servers sent it (3 of 4
  runs, 0 of 4 on the original). A breakpoint on `CreateActorMessage` and then on `C_NetGame::SendToPlayers` (with
  `ds_conlog --int 1`) showed both servers create and send the six stores. The message travels in a fragmented
  datagram, and `ds_packets.py` didn't join fragments then (it does now):
  - The original has the stores ready about 0.33 s after the 424-byte map message. That message's resend is due by
    then, so #366 (the 424) and #367 (the 137) go out in one datagram. It's over 500 bytes, so it's fragmented,
    and the fragments wait in the delayed queue, which lets #368 (8 bytes) out first.
  - The port has them ready about 0.2 s after the map message, before the resend is due. So #367 and #368 go out
    in their own datagrams, and all three are resent later in one fragmented datagram.

  The client receives the same messages, numbered the same. Only the packing into datagrams differs, and that
  follows from the port's faster map load.

No port bug was found. `ds_conlog` gained `--int 1`: it logs a hooked function's first four stack arguments and
its return address instead of a text. `send_keys.ps1` gained `wheel:n`, used to scroll the Axis preset list.

## Phase 3, part 5: clients leaving

Each server hosted `p3join.cfg`, and one client joined through the relay and spawned at 30 s. At 60 s the client
left, either closing its window (the game's own way out) or killed, and at 80 s it joined again and spawned. Each run
took 150 s, on all four pairings, so eight runs in all, with shots at 50, 100 and 140 s.

**Results** (the same on both servers):

- *Console*: "test connected" at about 15.7 s, "test disconnected" at 73.6 s, and "test connected" again at about
  102 s, in all eight runs. A closing client says goodbye no more than a killed one: neither client sends anything
  after it goes. So the server finds out the same way both times, and at the same moment.
- *Game transport*: the server keeps sending to the gone client for about 6 s after its last packet (123 to 132
  datagrams), resending the 37-byte status message with a doubling interval. Then the 5-s silence check
  (`C_NetGame::UpdateLags`) destroys the client. One more resend round before the drop shows up in some runs on
  each server.
- *DirectPlay*: the session goes on for about 20 s after the client's last packet (10 or 11 datagrams), and then the
  console's "disconnected" comes.
- *Rejoin*: the client is back at Player Setup and plays again (all 24 shots as expected). The reliable messages are
  the same as on the original server. The static weapons' stores show up in a separate datagram in some runs, on
  both servers (see part 4).
- *Logger's end*: once a client has been on, both servers ignore the closing WM_CLOSE, and the logger kills them
  (exit code 99).

No port bug was found.

## Phase 3, part 6: a second player joining

**Two clients on one machine can't do it.** Each client's single-instance mutex was closed (a test tool), so a second
copy started, but both servers refused its connect with reply 6, `NET_JOIN_KEY_IN_USE`. The two connect replies
are byte-identical between the servers. The server's own CD-key check (`gcd_authenticate_user`) refuses a key whose
hash is already in use, from any machine. It runs with `domain local` too, since the server ends up with
`domain internet` either way (part 3). A refused client, original or port, stays at "Connecting to server ..."
without a message. The same on both servers, so not a port matter.

**A second computer with its own key.** Each server hosted `p3two.cfg` (`p3join.cfg` on port 11011,
`maxinactivity 0`). The relay listened on 0.0.0.0:11001 (its new `--server-port 11011`), so both clients went through
it: the local original client through VMnet1, and the user's original client on a LAN laptop through 192.168.1.29.
The relay now logs each server datagram's client. A join from the game's menu by IP and port 11001 sends its DirectPlay
connect to 11001, but its game traffic goes straight to the server's own port. The command line's `port 11001` keeps
everything on the relay. Runs on the original server, on the port's server, and the port's again for a kill, each
with the second player joining a running game and the user playing both clients:

- *Console*: the same lines in the same words: "Test2 connected" (the second "test" renamed),
  "test killed Test2.", "Test2 committed suicide !!!", and the disconnects. The rounds end on the same timer,
  "Loading mission Africa1" at 232.4 s and then 463.7 s, on both servers.
- *Play*: the two clients see each other, and damage and the kill work on the port's server.
- *Traffic*: both clients get each reliable message in both runs. After a kill the sequence is the same on both
  servers, to within a second:
  - the death's actor message (20 or 22 bytes);
  - the 43-byte score status;
  - about 4.2 s later, the 13-byte temporary-actors message (the body);
  - the identical 6-byte `b40100008009`;
  - at about 8.5 s, the 146-byte answer to the second player's new setup (103 bytes).
- *Client to server*: the two players' setup and spawn messages have the same sizes on both servers.

No port bug was found.
