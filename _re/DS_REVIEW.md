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
