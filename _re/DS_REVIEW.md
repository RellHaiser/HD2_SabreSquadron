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
