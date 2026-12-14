# LS3DF review

The client's and the dedicated server's reviews proved the game against its originals. This one does the same for the
engine: the port in `ls3df/` against the original `LS3DF.dll` (LS3D 5.59.5, MSVC 6, base 0x10000000). The rules are
the same: main keeps the original's behaviour, bugs included; a `Fix:` may only change what crashes, leaks or reads
out of bounds; everything else is documented, not fixed.

Before this review, play turned up three port bugs, all fixed and in the tree (`_re/ls3df_patches/`): the sky
(`Render` tested the backdrop sector where the original tests the primary sector, +0x1F8), the rain (`SetWeather` took
float parameters 5 and 7 as ints) and the saved-game crash (`I3D_joint::Uninit` read `mesh` after clearing it).

## Phase 0: what the tests reach (2026-12-14)

`_re/tools/ls3df_cov.cpp` is a small Win32 debugger: `ls3df_cov FUNCS OUT <exe> [args]` runs a test, and when
the original `LS3DF.dll` loads (the module whose linker version is 6) it puts a one-shot `INT3` on every function entry
in FUNCS (RVAs or addresses, hex), records each one hit and merges the hits into OUT. Built with
`_re/tools/cl32.bat /nologo /EHsc /W3 /O2 ls3df_cov.cpp`.

The 2,393 function entries Ghidra finds (2,422 less thunks), mapped onto the modules of `ls3df/docs/porting_notes.md`,
under all 17 `ls3df/tests/compare_*` (all pass; `compare_loader`: 6,214 models, 6,206 loaded on both sides, 8 failed
on both, 0 differ):

- **Reached: 991 of 1,472 engine functions, 287,478 of 509,030 bytes (56%).** The rest is CRT, DirectX glue and
  compiler helpers.
- **Not reached, largest first:** the renderer's helpers (portal traversal, blended sort, lights), IGraph's device
  code, the driver, sector and portal building, projected geometry, emitters, the lightmap atlas, the scene, the
  projector, lit objects, objects, mirrors, `I3D_sound`, lens flares, shadows, skinned meshes. These were read
  instead.

## Phase 1: the reading (2026-12-14)

The unreached functions were read against Ghidra's decompile, and against the disassembly wherever the result hangs on
x87 operation order, comparison polarity (`TEST AH,0x5/0x41/0x44` with `JP`/`JNP`), stack slots or float constants.
Seven batches (A-G), plus `I3D_driver::Render` and `IGraph::Init` in full. Every finding below was checked again in
the disassembly before it was accepted.

### Port bugs: the port does what the original does not

These are porting errors, not original bugs: putting them back is what main's rule asks for. **All five fixed
(2026-12-14)**: `PushNewVertices` takes the original's normal and, from `ClipPerspective`, its sum order;
`BuildGeometry` returns with no vertices; `ITexture::Draw` / `DrawRect` return true off the screen; the two voice
lines end in `\n`.

1. **The clipped vertices of projected geometry are pushed the wrong way.** `proj_geometry.cpp:187-189`
   (`PushNewVertices`, shared by 0x10001b20 `ClipOrthogonal` and 0x10002ce0 `ClipPerspective`). The original's normal
   is `(v2-v1) x (v0-v1)` (0x10002898-0x10002931: P = [ESP+0x9c]-[ESP+0x98] = v2-v1, Q = [ESP+0x8c]-v1 = v0-v1,
   n = P x Q; the perspective copy at 0x10003f1c is the same), the same normal `Culled` uses; the port computes
   `(v0-v1) x (v2-v1)`, the opposite. The new vertices move by the normal bias (driver state 0x3C/0x3D, 0.001 by
   default) into the surface instead of off it, and the +-1 fallback for a degenerate normal is flipped too.
   Visible as a small offset: projector decals and shadow volumes cut at the volume's edge.
2. **`I3D_projector::BuildGeometry` goes on with no vertices.** `projector.cpp:557-559`. The original (0x1004460c)
   sets `numVertices` (+0x220) to 0 and returns. The port carries on: it zeroes `numOpaque`/`numBlended` (the original
   keeps them, so its next `QueueItems` still queues the projector), frees the vertex and index buffers in the
   unbuffered path, and in the buffered path allocates and locks an 8-vertex buffer. Reached whenever a projector
   loses every receiver.
3. **`ClipPerspective`'s edge expansion sums in the wrong order.** `proj_geometry.cpp:226` uses
   `(dx*dx + dz*dz) + dy*dy` for both clip types; that is the orthogonal one's order. The perspective one
   (0x1000420b) is `(dz*dz + dy*dy) + dx*dx`. Last-bit differences in perspective volumes only.
4. **`ITexture::Draw` and `ITexture::DrawRect` return false for a rectangle off the screen.** `itexture.cpp:591,621`.
   The original returns true (0x10077051 `JZ 0x10077151`; 0x10077151 `MOV AL,0x1`). The game never uses `ITexture`.
5. **The sound debug overlay's lines lack the original's trailing `\n`.** `isnd_voices.cpp:140,155`
   (Ctrl+Alt+Shift+F11): the original draws one more glyph per line.

### Fixes that change more than a crash

1. **The near portal.** `portal_render.cpp:484-561`. The original's `ParsePortal` (0x10041dc0) returns at once for a
   portal all of whose vertices are behind the camera (0x10041f1d `TEST AL,0x2 / JNZ 0x100425ea`). The port enters
   the sector beyond with the full view when the portal belongs to the camera's own sector and the camera is within 1
   unit of its opening. This is commit 65b5de05 ("Rendering fix: Enter neighbouring sectors within 1 meter even if they
   are completely behind the camera"), deliberate (a bunker gun's camera outside its embrasure); the devel branch has
   it as the `NearPortalDistance` LS3DF.ini option (51e5fc9c), main hard-codes 1.0. Its comment still says
   "LS3DF.ini NearPortalDistance", which main does not have (144e2fb2 took the ini options off main), and it is not
   in `porting_notes.md`. Visible: more sectors drawn in doorways. **Taken off main (2026-12-14):** an enhancement,
   it belongs to devel (and to later modernisation work elsewhere); `ParsePortal` returns as the original does.
2. **The emitter's catch-up update gets the list index, not the slot.** `emitter.cpp:713-719`, 0x1003c530. The
   original passes the particle's slot (0x1003d072 `MOV EAX,[ESP+0xc]` / `PUSH EAX` / `CALL 0x1003bfe0`); the port
   `active.Size()-1`. They differ once particles have died out of order. The `Fix:` guards a write past the list, but
   within the list's capacity the original's is memory-safe and kills another live particle; the port's does not.
   Only when one tick is longer than the emit interval plus a particle's life (a hitch).
3. **`I3D_emitor::Prepare`'s frame guards.** `emitter.cpp:1032-1046`, 0x1003d980: the port needs `frameTime > 0` and
   `loopLength > 0`; only zero divides by zero. Negative values (a loop frame past `numFrames`) draw the whole texture
   instead of the original's frame. Car effects use one frame.
4. **`CompareBlended`'s plane when no edge test holds.** `render.cpp:394`, 0x10062620. The strict compares at
   0x10062920-0x10062990 leave no edge flag on ties (two box edges of equal length), not only on NaN as the comment
   says. The original then uses an uninitialised plane (x and y the two items' pointers, z and w stale stack) and
   caches it (0x10062f70); the port uses zero. Fixing the read of garbage is fair; it needs a `Fix:` comment with the
   right cause. Visible only in the order of overlapping blended items.
5. **The perspective step clamp.** `proj_geometry.cpp:422` (`room = 510 - count`), 0x10002ce0: the original has no
   bound; the clamp also cuts counts 511-512, which fit the original's 512-entry buffers. Commented, without `Fix:`.
6. **Skinning joints.** `singlemesh.cpp:42-45`, 0x10065c60 / 0x10052a10: a vertex joint of 0 or above 64 indexes
   beside the original's matrices; the port uses identity. Documented `Fix:`. A parent of 0 is no such case: both
   originals test it (0x10065d90, 0x10052e29 `TEST / JZ`) and keep the bind pose, as the port's identity does.
   **Not reached by the game:** a scratch build of `compare_loader` counting the skins of all the game's models found
   88,606 weighted vertices, none with joint 0 or above 64 (5,601 with a weight on a parent of 0, the same on both
   sides), and no level with more weighted vertices than vertices.
7. **Collision.** The original's `TestRay` (0x1000c7a0) keeps the excluded frame (0x100adb00) under `SKIP_FRAME`, and
   the sphere queries keep `lodFrame`; the port clears them. The game never sets `SKIP_FRAME` or `LOD_FRAME`, nor calls
   `TestRay` or `MoveSphere*` (it calls `PickFrame` and `IntersectFrame` with query frame 0).

### Nits (not observable in HD2)

- `I3D_scene::SetBackdropRange` (0x10048270, `scene.cpp:605`): the original rejects only "less than", so NaN passes;
  the port rejects it.
- `I3D_sound::Refresh` (0x10055210): the area fade loads its times exactly (`FILD qword`, `FIMUL`); the port converts
  them to float (differs above 2^24 ms).
- `I3D_object::Draw` / `I3D_lit_object::Draw` (0x10037010, 0x10029c90): `!(alpha) && 1.0 <= fade` in the original,
  so a NaN fade is blended; the port's form makes it opaque.
- `I3D_singlemesh::SkinnedVertices`: the unweighted tail loops `n != 0`; the port `n > 0` (corrupt data only).
- Emitter: `SetParam` 0x15/0x16 store the raw byte (the port 0/1), `EmitOn` resets only on exactly 1;
  `RemoveGroup`'s negative-index guard is incomplete (`RemoveGroup(0)` with no groups leaves -1).
- Mirror: `MirrorPrepare` uses `FCOS` (the port the CRT's `cos`); `MirrorBeginReflection` and `SetPlane` copy a stale
  fourth dword the port does not (`scaleW`, `m[3][3]`, uncommented); `SetColor` returns a leftover `EAX`.
- Shadows and projectors: stale `w` words copied in `UpdateCasters`, `UpdateLight` and the shadow visual's `Build`;
  `BuildGeometry` on a failed vertex buffer allocation reports `I3DERR_OUTOFMEM` and returns with `numVertices` as it
  was (0x100446b3 -> 0x10045716); the port reports nothing and sets 0.
- `IGraph::SetState` (0x1006abc0) return values for unknown states and ZWRITE/SPECULAR; `Flip`'s return on a lost
  device; `IGraph::Close` and `ISND_driver::Close` return values.
- `I3D_joint::MatrixChanged` returns a value in the original, `I3D_sector::AddSound`/`RemoveSound` a garbage int.
- `I3D_driver::Render`'s lens flare scale: the CRT's `sin`/`cos` in double where the original uses `FSIN`/`FCOS`
  (sub-ULP).
- `IGraph::Init`: the original keeps the bit depth in the init block (+0x28), so `GetInitData()->bitDepth` is the
  windowed desktop's; the port keeps it apart. The game reads only `flags`.

### Wrong comments

- `driver_core.cpp:411` (`GetFrameTypeName`): the original does pass the `%x` argument.
- `driver_core.cpp:436` (`GetVisualTypeName`): the original does not format an empty string.
- `render.cpp:54-65` (`RadixSort`): the fourth pass's skip test checks buckets 128/127 (0x100d0f60/0x100d0f5c), not
  0/255; the scatter is unsigned, so the order is the same.
- `igraph.cpp:555` (`SetState`).
- `projector.cpp:599,676`: "the original locks a failed allocation": it reports the error and returns.
- `render.cpp:394`: see fix 4 above.
- `portal_render.cpp:484`: named an ini key main does not have (gone with the near portal).

### Read and matching

`I3D_driver::Render` (0x1005edc0, all of it: backdrop key order `(x*x+y*y)+z*z`, the saved COLORWRITEENABLE restored),
`IGraph::Init` (0x1006c2d0: window, modes, present parameters, depth format, FSAA, device flags, states, texture
formats, the accessibility quirk, gamma), IGraph's device loss and reset, `Flip`; the driver and lightmap atlas
(batch E); the scene, `I3D_sound` and the EAX environment (F); the portal traversal, blended sort, lights, joints,
sectors (A); skinned meshes, objects, lit objects, morphs, lens flares (B); emitters and mirrors, with the CRT `rand`
calls in the same number and order (C); projected geometry, projectors and shadows (D). Each batch's list of
functions is in its report; not reached: the loaders `I3D_sector::Load`, `I3D_model::Open`, `I3D_target::Load`,
`I3D_animation_set::Open`, `I3D_occluder::Load`, `I3D_lit_object::LoadLightmaps`' levels (all covered by
`compare_loader`), and `RasterizeShadowMap` / `FillTriangles` (0x10015c40-0x10016390).
