# LS3DRF review

The dedicated server loads `LS3DRF.dll`, the LS3D engine (5.59.5) built again without sound, video, input, window
and render device. This review proves the port in `ls3drf/` against it, as `_re/LS3DF_REVIEW.md` did for the
client's engine. The rules are the same: main keeps the original's behaviour, bugs included; a `Fix:` may only change
what crashes, leaks or reads out of bounds; everything else is documented, not fixed.

The ls3drf port began as a copy of the LS3DF port, cut down to LS3DRF's classes, and marks each function either with
its LS3DF address (code kept from the LS3DF port) or `LS3DRF 0x... (from LS3DF 0x...)` (ported from LS3DRF's own
body). So the review asks three questions: which LS3DRF functions are LS3DF's compiled the same, which tests reach
the rest, and whether the port's code for each matches the right original.

## Phase 0: the pairing and what the tests reach (2026-12-14)

`_re/tools/ls3drf_compare.py` pairs LS3DRF.dll's functions with LS3DF.dll's and compares each pair instruction by
instruction (it reuses `ds_compare.py`'s objdump disassembly and normalisation). Seeds: the exports by name and the
port's `LS3DRF ... (from LS3DF ...)` marks; then the calls, callbacks and vtable slots of matched pairs until nothing
new is learned. LS3DRF is only lightly analysed in Ghidra, so the function starts also come from call targets,
vtable slots, exports and code pointers in the data, each ended at its last return past every branch. A vtable is
cut where the next named one starts, and its slots are aligned by their code (LS3DRF's classes lack some methods;
several LS3DF slots share one LS3DRF stub such as `ret 4` at 0x1002b0a0). Verdicts: same; offsets (only member
offsets, vtable slots or the stack frame differ: LS3DRF's classes are smaller); callee; data; code.

`_re/tools/ls3df_cov.cpp` (the LS3DF review's breakpoint tracer) now takes the module from `%LS3D_COV_MODULE%`; all 18
ls3drf tests that load LS3DRF.dll ran under it (all pass; `compare_load`: 6,028 files identical).

The engine is 852 functions up to 0x100314a0 (the C runtime follows):

| | functions | bytes | reached by the tests |
|---|---|---|---|
| Same as LS3DF's | 507 | 91,200 | 378 functions, 70,100 bytes |
| Differ, ported from LS3DRF's body | 196 | 89,563 | 140 functions, 77,412 bytes |
| Differ, no LS3DRF mark | 10 | 3,426 | 7 functions, 2,338 bytes |
| Not paired | 139 | 5,164 | 4 functions, 716 bytes |
| **All** | **852** | **189,353** | **529 functions, 150,566 bytes (80%)** |

The unpaired ones are static initialisers and their `atexit` destructors (the port's statics), destructor bodies
reached only from the runtime's unwind funclets (0x100117f0, 0x10022970), an SEH funclet (0x10030154) and
`GetCpuSpeed` (0x10030770, called from start-up; read: the 2 ms and 1,001 ms waits, `cpuid` before both `rdtsc`, the
division by 10^6 as `mul 0x431bde83 / shr 18` all match). The pairing's first runs called many functions different
that were only mis-sized. With the end detection, none of the 10 differing functions without an LS3DRF mark differs
in its code: they differ in member offsets, a vtable slot or a callee (an LS3DRF variant or stub); 7 are reached by
the tests and the other 3 (`DuplicateModel`, `CloneChildren`, the CPUID probe) were read below.

## Phase 1: the reading (2026-12-14)

What no test reaches was read, in three batches, against LS3DRF's disassembly (Ghidra's decompile where it has the
function); every finding was checked again before it was accepted.

- **LS3DRF's own code (22 functions, "code" verdict):** `I3D_driver::Init`, `FreeUnusedResources`, `Close`,
  `SetState` (jump table, the 666 no-op, the fade's x87 order), the scene and emitter destructors, `I3D_light::Load`,
  the lit object's stubs (return values and `ret N` sizes), `C_morph::Apply`, `I3D_emitor::Load`,
  `I3D_scene::SetWeather` (all 16 cases, case 10's buffers, index table and particles), the single mesh's and single
  morph's `Duplicate`, `I3D_sound::Uninit` and the sound stubs.
- **Layout differences only (33 functions, "offsets" / "callee"):** each differing offset mapped to the member of
  ls3drf's headers (most pinned by `static_assert`s), each virtual call's slot checked in LS3DRF's real vtables
  (scene 0x1003c588, driver 0x1003c470, object 0x1003d558, sector 0x1003ca08, model 0x1003c838): `BuildPortals`,
  the tracked models, `DuplicateModel`, `CloneChildren`, `I3D_object::Duplicate`, `GetWeather`,
  `I3D_sector::DeleteSound`, the drawn dummies, the scene's tick, sector location and animation accessors, the
  hierarchy light level / alpha, `I3D_area::Load`, the CPUID probe.
- **The same as LS3DF's (124 functions):** proven by the LS3DF port exactly where the ls3drf copy is the ls3df copy;
  compared function by function between the two ports. No logic differs: only renames (`Square` -> `Magnitude2`,
  `RemoveSound` -> `DeleteSound`, ...), marks, and code LS3DRF lacks outside these functions.
- **IGraph (read here):** LS3DRF's `IGraph::Init` (0x100311a0: `CoInitialize`, 0x80000007 without a block, the 0x38-byte
  copy, `Close` through the vtable, the 32-byte stats cleared, the OS names and branches, both log lines' arguments),
  `Close` (clears the flag, EAX left as it was), `ReadTimer`, `GetTimer` (unsigned compares, `Sleep`), the
  constructor and destructor.

### Findings

**No port bug.** Nothing the server can observe differs from LS3DRF.dll.

The LS3DF review's items in the code both ports share apply here unchanged (checked against LS3DRF's own code; none is
reachable from the server):

1. **Collision `Fix:`es that change more than a crash.** The original's `TestRay` (0x10007110) keeps the excluded
   frame (0x10045b30) under `SKIP_FRAME`, and the sphere queries never write `lodFrame` (0x10045b38); the port clears
   both (`collision_ray.cpp:570`, `collision_sphere.cpp:326-327, 350-351`). Both are pointer compares only.
2. **`I3D_scene::SetBackdropRange`** (0x100273b0, `scene.cpp:598`): the original rejects only "less than", so NaN
   passes; the port rejects it.
3. **Emitters:** `SetParam` 0x15/0x16 (0x10022b30) store the raw byte (`mov [eax+0x284],cl`); the port stores 0/1.
   `EmitOn` (0x10023b50) resets only on exactly 1; the port on any non-zero value.
4. **`I3D_emitor::RemoveGroup`** (0x10023a70, `emitter.cpp:363`): for a negative index the original decrements the
   count and writes before the array; the port does nothing, and its comment ("only removes the last one") is wrong
   for that case.

LS3DRF's own code:

5. **`I3D_lit_object::SetCurrentSet`** (0x10018f20, `litobject.cpp:72`): the original stores any set
   (`mov [eax+0x210],ecx`); the port's `Fix:` ignores sets outside 0-5, also when the bad set would never be used.
   The game never calls it.
6. **`I3D_light::Load`'s cone falloff** (`SetConeCosines`, `light.cpp:45`): the original's `fcom 0.0 / test ah,0x41`
   gives 0 for a NaN difference; the port's `diff <= 0 ? 0 : 1 / diff` gives NaN. Only with NaN cone angles in a file.

### Wrong comments

- `shadow.h:70` and `i3d_hooks.h:27`: `SetSource` is not "0x1004e970: does nothing". LS3DF's 0x1004e970 is the full
  function; LS3DRF's call sites (0x1000eeb3, 0x100122c0, 0x1002022d, 0x10027399) go to the shared `ret 4` stub
  0x1002b0a0. The port's empty body is right.
- `driver_core.cpp:276` (`GetFrameTypeName`): the original does pass the type for the `%x` (0x10010377
  `push ecx`); shared with the LS3DF port's comment.
- `emitter.cpp:363` (`RemoveGroup`): see 4.

### Carrying LS3DF over

`python ls3drf/build.py check` fails: it lists LS3DF files changed since `LS3DF_CARRIED` (d8ced1c). They are
144e2fb2 (the LS3DF.ini options taken off main, which ls3drf never had) and the LS3DF review's fixes (projected
geometry, the projector's `BuildGeometry`, `ITexture`, the sound overlay, the near portal), all in code ls3drf does
not have. Nothing needs carrying; `LS3DF_CARRIED` names a commit of the LS3DF repository, so it moves once that
repository takes `_re/ls3df_patches/review_port_bugs.patch` and `near_portal_off_main.patch`.
