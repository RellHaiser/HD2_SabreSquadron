# The render device (gfx)

All of the engine's drawing goes through one interface, `gfx::Device` (`gfx::g_pGfx`), declared
in [`src/gfx/gfx.h`](../src/gfx/gfx.h). It has three backends:
- **Direct3D 8** ([`src/gfx/d3d8`](../src/gfx/d3d8)), the default, which passes every call to
  Direct3D 8 unchanged. The DLL therefore makes exactly the Direct3D calls the original made, and
  the differential tests compare equal.
- **SDL_GPU** ([`src/gfx/sdlgpu`](../src/gfx/sdlgpu)), chosen with `[Render] SDLGPU=1` in
  LS3DF.ini: Direct3D 8's fixed-function model drawn by shaders, on Direct3D 12 or Vulkan
  ([below](#the-sdl_gpu-backend)).
- **OpenGL 3.3** ([`src/gfx/opengl`](../src/gfx/opengl)), chosen with `[Render] OpenGL=1`: the same
  model on GPUs and drivers without those APIs ([below](#the-opengl-33-backend)).

The last two share [`src/gfx/fixed`](../src/gfx/fixed): the device itself (states, resources in
memory, frames recorded), with a small `Renderer` per API that uploads textures, runs a recorded
frame, presents it and reads it back.

This is the first step towards other backends (a modern graphics API, other operating systems).
It moves no pixels and changes no behaviour; it only makes Direct3D replaceable. Sound has the same
kind of seam: [the sound device](sound_device.md).

## Design

**The vocabulary stays Direct3D 8's.** The renderer describes what it draws in Direct3D 8's
fixed-function terms: render states, texture stage combiners, lights, materials, fog, transforms,
vertex formats. The game's look is defined by those settings, so any backend has to reproduce
exactly that model, whatever API it uses. The types, enumerations and constants are in
[`src/dx/d3d8_types.h`](../src/dx/d3d8_types.h). The COM interfaces are in `src/dx/d3d8.h`, which
only the backend includes.

**Resources are opaque handles.** Textures, surfaces, vertex buffers and index buffers are
`gfx::Texture *`, `gfx::Surface *`, `gfx::VertexBuffer *` and `gfx::IndexBuffer *`. These are
incomplete types that only a backend looks inside, and operations on them go through the device
(`g_pGfx->Lock(vb, ...)`, `g_pGfx->Release(texture)`). The game reads some engine structures
directly, so the handles sit exactly where the Direct3D pointers were and have the same size:

| Structure | Member | Before |
|---|---|---|
| `ITexture` | `deviceTexture` (+0x08), `lockedSurface` (+0x0C) | `d3dTexture` (`IDirect3DTexture8 *`), `IDirect3DSurface8 *` |
| `S_IBAlloc`, `C_IndexBuffer` | `ib` | `IDirect3DIndexBuffer8 *` |
| `S_VBAlloc`, `C_VertexBuffer` | `vb` | `IDirect3DVertexBuffer8 *` |

The Direct3D 8 backend's handles are the Direct3D objects themselves
(`gfx::d3d8::D3D()` / `Handle()` convert them), so these members hold the same values as before.

**The device owns the API and the device's life.** IGraph still makes every decision the original
made (display modes, back buffer and depth formats, texture formats, vendor quirks, multisampling,
lost devices). It asks the device for the facts in Direct3D 8's terms (`GetDeviceCaps`,
`CheckDeviceFormat`, ...) and creates, resets and presents the device through it. The `IDirect3D8`
and `IDirect3DDevice8` pointers belong to the backend. They keep the names `ls3d::ig::g_pD3D` and
`g_pDevice`, which the tests use to put their fake devices in.

**The boundary is checked.** `python build.py` (and `check`) fails when a file outside `src/dx`
and `src/gfx/d3d8` includes the Direct3D interfaces or the backend, names an `IDirect3D*8`
interface, or uses `g_pD3D` / `g_pDevice`.

## What a new backend has to provide

Everything in `gfx::Device`: the adapter queries (answered as a Direct3D 8 device that can do what
the backend emulates), the device's life, and the drawing calls. The renderer names these
fixed-function features (the game can also pass values of its own through `IGraph::SetState`):

- Render states: ALPHABLENDENABLE, ALPHAFUNC, ALPHAREF, ALPHATESTENABLE, AMBIENT, CLIPPING,
  COLORVERTEX, COLORWRITEENABLE, CULLMODE, DESTBLEND, DITHERENABLE, FILLMODE, FOGCOLOR, FOGDENSITY,
  FOGENABLE, FOGEND, FOGSTART, FOGTABLEMODE, FOGVERTEXMODE, LIGHTING, LOCALVIEWER,
  MULTISAMPLEANTIALIAS, NORMALIZENORMALS, SHADEMODE, SOFTWAREVERTEXPROCESSING, SPECULARENABLE,
  SRCBLEND, STENCILENABLE, TEXTUREFACTOR, ZBIAS, ZENABLE (including the w-buffer), ZFUNC,
  ZWRITEENABLE.
- Texture stages 0 to 2: ADDRESSU/V, COLOROP / COLORARG1 / COLORARG2, ALPHAOP / ALPHAARG1 /
  ALPHAARG2, BUMPENVMAT00 to 11, MIN / MAG / MIPFILTER, MAXANISOTROPY, MIPMAPLODBIAS,
  TEXCOORDINDEX (including camera-space reflection vectors), TEXTURETRANSFORMFLAGS.
- Combiner operations: DISABLE, SELECTARG1, MODULATE, MODULATE2X, ADD, BLENDTEXTUREALPHA,
  BLENDFACTORALPHA, BLENDCURRENTALPHA, BUMPENVMAP; arguments DIFFUSE, CURRENT, TEXTURE.
- Blend factors: ZERO, ONE, SRCALPHA, INVSRCALPHA, SRCCOLOR, DESTCOLOR.
- Up to 8 per-vertex lights (point, spot, directional) with materials; linear, exponential and
  squared exponential fog; world, view, projection and texture transforms.
- Vertex formats: four declarations (position + normal or colour, one or two texture coordinate
  sets), pre-transformed vertices (XYZRHW with diffuse, specular and one or two texture
  coordinate sets), and one `vs.1.0` shader (the sky's far-plane transform). (`SetVertexFormat`
  also maps formats 4 and 5 to the FVF codes 0x40 and 0x140, which have no position, as the
  original does; they are reachable only through a buffer's stored format.)
- Point, line and triangle lists, strips and fans, indexed (16-bit) and not, from buffers and from
  user memory.

## Tests

- Tests that compile engine sources calling the device also compile the backend
  (`// test-sources: src/gfx/d3d8/gfx_d3d8.cpp`) and put their fake device into `ig::g_pDevice`
  as before. Tests that reach into the port's objects include `gfx/d3d8/d3d8_device.h` to turn
  handles back into their fakes.
- `compare_loader` recognises the handle types by name (`ls3d::gfx::VertexBuffer` and so on) as
  it recognised the Direct3D ones.
- Run before and after the change on the same machine, every test gave the same result:
  `compare_math`, `compare_dxerr8`, `compare_resize`, `compare_s3tc`, `compare_texture` (plain and
  `enhanced`), `compare_isnd`, `compare_buffers`, `compare_mesh`, `compare_material`,
  `compare_frame`, `compare_collision` and `compare_lightmap` identical, `compare_loader` 6,214
  game files with 0 mismatched, `test_enhance` passed.

## The SDL_GPU backend

Phase 3 of the [cross-platform plan](cross_platform.md): the engine draws through SDL_GPU, which
uses Direct3D 12 or Vulkan on Windows (Vulkan on Linux, Metal on macOS). Chosen with
`[Render] SDLGPU=1` ([ls3df_ini.md](ls3df_ini.md#render)); without SDL3.dll (3.2 or later) the DLL
draws with Direct3D 8. `SDLGPUDriver=direct3d12` or `vulkan` picks the API (otherwise SDL's
choice), and `SDLGPUDebug=1` turns on the API's validation. The window is the SDL3 platform's
([platform.md](platform.md#the-sdl3-implementation)), or the engine's own window wrapped by SDL.

**The fixed-function pipeline as shaders.** One vertex shader and one pixel shader
([`shaders/fixed_function.hlsl`](../src/gfx/sdlgpu/shaders/fixed_function.hlsl)), driven by uniforms
the device fills from its states, follow Direct3D's documented rules:
- the transforms, and the pre-transformed vertices' screen positions;
- Direct3D 9's pixel centres, half a pixel from SDL_GPU's;
- the lights in camera space, with attenuation, spot falloff and specular, and the colour sources
  (COLORVERTEX and the material sources);
- vertex fog, linear and exponential (and the specular alpha as a pre-transformed vertex's fog);
- texture coordinate generation and texture transforms;
- three texture stages with their operations, arguments and modifiers, each result clamped;
- BUMPENVMAP, the specular sum, the alpha test on 8-bit alpha and the fog blend.

A stage that reads a texture it does not have is off, as Direct3D's drivers treat it; the frame
captures showed that. Every stage's texture is sampled outside any branch: Vulkan's drivers give a
sample in a branch no reliable mip level. The engine's one vertex shader (the sky's: `dp4` into
`oPos`, `mov oD0`) is read and run as a mode of the same shader. `build.py` compiles the shaders
with `dxc`: DXIL for Direct3D 12 with the Windows SDK's, SPIR-V for Vulkan with the Vulkan SDK's.

**Pipelines.** What an SDL_GPU pipeline fixes makes the pipeline, cached by those settings:
- blending, the colour write mask;
- the depth test, write and function, ZBIAS;
- culling and the fill mode;
- the vertex format and the primitive type.

**ZBIAS** n is drawn as Direct3D 8's runtime draws it, measured on Windows' `d3d8.dll` and
dgVoodoo's (they agree): nearer by 2n depth steps and by (n + 2) / 8 of the triangle's depth slope.
The slope's part keeps a decal on sloping ground in front of it; with only the steps, the snow's
bootprints (ZBIAS 8) were lost. OpenGL keeps n of its own steps, which on its driver already
measure 2n of 2^-24 or more. `test_render_divergence --zbias-probe --backend B` measures a backend.

The missing vertex inputs come from a buffer of Direct3D's defaults (white diffuse). Samplers are
cached by their filters, addressing, mip bias and anisotropy.

**Resources in memory, frames recorded.** A texture keeps its levels in its own format and a buffer
its bytes, as Direct3D's managed resources do: the engine locks and writes them at any time.
- A texture goes to the GPU when a frame first draws with it after a change. The formats with no
  GPU equal (16-bit, luminance, 24-bit) go as 32-bit BGRA, DXT as BC, V8U8 as RG8 signed.
- A frame is recorded and run when its picture is needed (Present, a read-back). Each draw keeps a
  copy of the vertices and indices it uses, taken at the draw, so a buffer may be rewritten mid-frame
  as Direct3D allows.
- At run time, one copy pass uploads the frame's vertices and indices, and one render pass draws it.
  Fans become lists, and clears are quads over the viewport.
- The back buffer is a texture of the device's size; Present scales it into the window.

Direct3D 8's rules kept: a draw from user memory unsets stream 0 (and the indices); Clear without
rectangles clears the viewport; LightEnable on a light never set makes Direct3D's default one.

**In the game** (November 2026): menus and the Africa1 mission, driven across its whole map, on
Direct3D 12 and on Vulkan: everything looks right, and it runs smoothly, about 95 frames a second,
the backend taking 1.5 - 2.7 ms of CPU for a frame of up to 1,700 draws. The first tries crashed or
stuttered, and taught three things:
- **Uploads must not each take memory.** Every texture upload had a transfer buffer of its own,
  mapped into the process until the GPU was done. A mission's hundreds of textures left the 32-bit
  process without address space, and the driver failed (in AMD's shader compiler, in Direct3D 12's
  debug layer). Textures now go through one 16 MB staging buffer in batches, and each frame's
  vertices through one transfer buffer.
- **Uploads must not wait.** The engine's texture thread loads textures all the time. Each upload
  batch used to wait for the GPU to finish all it had been given, which made the game stutter. Now
  only a fifth batch in flight waits (each holds its 16 MB until the GPU is done).
- **SDL 3.4's Direct3D 12 backend writes past its descriptor heap** when a draw's descriptors
  straddle the heap's end: it checks only that the heap is not full yet. With 3 samplers a draw
  that happens; the backend binds a number that divides 2048 and 65536 and re-binds them only when
  they change: 8 (the stages, the scene's depth or the sun's shadow map, an animated water texture's
  next frame, and three unused).

`SDLGPUStats=1` writes what the frames cost every 5 seconds to `LS3DF_render.log` next to the
DLL: the time between frames, building one, waiting for the swapchain and for uploads, the draws,
vertices and uploads. `SDLGPUDebug=1` also writes there: each pipeline and texture made, the
address space left, each line flushed before the call (a crash leaves the culprit last). Vulkan's
validation layer needs a 32-bit build of the layers, which the Vulkan SDK no longer ships: without
one the device starts without validation.

**Full screen** is SDL's, in the desktop's mode: the display mode does not change (both this backend
and OpenGL). SDL's borderless window moved over the display will not do: it keeps a caption in its
style, and on Windows frames then reach the display unevenly (with vsync, one every 33, 3 and 13 ms on
OpenGL, 40 a second on Direct3D 12). The picture is scaled to fit with its shape kept, black bars filling the
rest, so a 4:3 mode is not stretched on a wide display. Losing the focus to another program minimizes it, as
Direct3D's exclusive mode does.

**The gamma ramp** the game sets (its gamma option) changes what is shown, as Direct3D's does: Present
draws the back buffer through the ramp as a table ([`present.hlsl`](../src/gfx/sdlgpu/shaders/present.hlsl))
instead of blitting it. So read-backs and screenshots never see it, nor does the desktop, and it goes with
the window. It applies in full screen only, as Direct3D's, and an identity ramp takes the plain blit. Both this
backend and OpenGL.

**Multisampling** (`[Render] MSAA`, or the game's setup: both backends). A frame draws into a multisampled
colour and depth target, kept from pass to pass since a read-back runs a frame in parts, and each pass
resolves into the back buffer, so what comes after (Present, read-backs) is unchanged. With
`AlphaToCoverage` an alpha-tested 3D draw that is not blended turns its alpha into how much of the pixel
passes the test, an edge one pixel wide at any distance, and the samples cover that much. What is wholly on
the failing side is still discarded, so if a driver ignored the setting the test would only pass a little more.
The game's captures (made through dgVoodoo with 8 samples) are nearer with 4 samples than without: 31.3 - 41.6
dB against 31.0 - 38.4 on the 3D frames, and 95 dB against 45 on the two that are nearly all 2D.

**Ambient occlusion** (`[Render] AmbientOcclusion`: both backends;
[`occlusion.hlsl`](../src/gfx/sdlgpu/shaders/occlusion.hlsl)). A frame's order is the engine's: the sky, the opaque
world, what is alpha-tested, what is blended, a depth clear, the weapon in the hand with its own projection, another
depth clear, the HUD. The device marks the frame's scene as it records it: from the first perspective opaque draw up
to the first alpha-tested or blended draw or depth clear, once in a frame. A multisampled depth buffer cannot be
read, so the scene's depth-writing draws run first into a plain depth texture, whatever the sampling. After the
scene, the render pass ends for the occlusion's passes: the occlusion from that depth, a blur each way that keeps to
depth edges, and a multiply into the picture. The frame then goes on. What is alpha-tested stays out on purpose:
trees are flat cards crossing each other, and occlusion draws dark bands where they cross. It fades with the fog,
and with no scene (menus, movies) nothing of this runs. Samples that fall off the picture are left out and the
others stand for them (reading the edge's depth there made a wall that is not, flickering at the picture's sides in
a hallway); the radius on the picture is not narrowed near the camera (it made the occlusion grow and shrink as the
camera moved); the blur follows a slanted surface's slope (stairs seen at a slant kept their noise).

In the game (November 2026, Africa1, Direct3D 12, Vulkan and OpenGL; 4x MSAA): smooth, no crashes, no halos; the
hallways no longer flicker; a strength of 75 looks right (the default since). Still left: on the main building's
stairs and their ramp, and on a jeep's bonnet near the first-person camera, the occlusion changes with small moves of
the camera, the way screen-space occlusion knows only what the picture shows. Trees need none: their textures
darken at the foot and the lightmaps shade under them. Replays cost 0.2 - 1.1 ms a frame at 1600x1200 (RX 5700 XT).

**Bicubic lightmaps** (`[Render] BicubicLightmaps`: both backends). A lit object's draw tells the device which
texture is its lightmap (`MarkLightmap`; a capture records it as `OP_LIGHTMAP`), and the device marks that texture.
A draw's pixel uniforms carry a bit for each stage whose texture is marked (`coverage.y`), and the ubershader samples
those stages through a cubic B-spline made of four bilinear samples (GPU Gems 2, chapter 20) instead of one. A
lightmap is an atlas of patches whose texture coordinates run between their edge texels' centres: bilinear sampling
stays inside a patch, the cubic filter reads one texel further. So when the device says it filters lightmaps
cubically (`CubicLightmaps`), the atlas (`i3d/lightmap.cpp`) places each patch with a border of 1 texel, a copy of
its edge texels, and writes it again whenever the patch is written (`RewriteParts`). Only the lighting's
smoothness changes: a uniform area stays the same, and the shape of the B-spline keeps a level between its
neighbours'. `test_render_replay --bicubic` marks a capture's lightmaps by their stages (stage 0 added, stage 1
modulated by 2), but a capture made without the option has no borders, so a patch's edge can take a little of its
neighbour. On the game's captures the lighting moves by at most 25 of 255, in soft gradients.

**Soft particles** (`[Render] SoftParticles`, `SoftParticlesDistance`: both backends). An emitter's draw
(`I3D_emitor::Draw`: not mirrored, not opaque) tells the device that what follows is particles (`MarkParticles`; a
capture records it as `OP_PARTICLES`). The game's particle module writes the quads itself, so the device takes their
size from the draw's vertices: a quad's two triangles each have its diagonal as their longest edge, and the mean of
those over the draw, divided by the square root of 2, is the size. The fade distance is half that, at most
`SoftParticlesDistance`. The fade is only for a marked, blended draw of world-space triangles inside the scene: after
the opaque scene's end (the split ambient occlusion uses), before a later depth clear (the weapon in the hand and the
HUD have their own depth), with the scene's projection and the whole picture as the viewport. The scene's depth
texture, the same one ambient occlusion reads (made when either option is on), is bound at stage slot 3. The
ubershader reads the scene's depth at the pixel, makes both depths linear with the projection's 33 and 43, and
scales the result by how far in front of the scene the particle is, divided by the distance, clamped to 0 - 1. How
it scales depends on the blend (`coverage.z`): the alpha for the source's alpha blends, the whole colour for the
additive `ONE` ones, and towards white or grey 0.5 for the multiplying ones, so that a faded particle leaves the
picture as it was. Draws that are not marked read a white texture there (the far plane) and are left unchanged. With
the option off, the pictures are the same as before, byte for byte. `test_render_replay --soft [--soft-distance CM]`
marks the draws made as an emitter makes them in a capture without marks (blended, unlit, stage 0 modulated by 2
with clamped coordinates); `--selftest --live <backend> --soft` checks a quad standing on a floor: by the floor it
shows mostly the floor, higher up it is drawn as it was. The fade is for a whole draw, from its mean size; trees and
other alpha-tested geometry are not in the scene's depth, so particles do not fade against them.

**Per-pixel lighting** (`[Render] PerPixelLighting`: both backends). Direct3D 8 lights a vertex, and the
rasteriser blends the colours between the corners, so a light's falloff or highlight is only as fine as the mesh. With
the option a draw the device would light (lighting on, a normal, world-space vertices) is lit for each pixel by the
same rules: the same `Light()` in the ubershader, which the vertex stage runs otherwise. The vertex stage then passes
the camera-space position and normal (`litPosition`, `litNormal`) and the raw vertex colours, and the pixel stage
lights there before the texture stages. The normal's direction is blended between the corners and renormalised, and
its length kept as the vertex had it (Direct3D lights a normal that is not unit length as it is, which the engine's
scaled frames rely on without `NORMALIZENORMALS`). `F_PERPIXEL` in the vertex flags and `coverage.w` in the pixel block
say a draw is lit so. The lighting is the vertex block's first part (`S_lighting`), so the pixel stage can have the
same bytes: OpenGL's pixel stage declares the whole vertex block and shares its binding; SDL_GPU's has a second
uniform buffer (b1, space3), pushed with the vertex block when the option is on (once a pass otherwise, unread).
`build.py` compiles each of the ubershader's entry points with its stage alone defined, as OpenGL does. With the
option off, the pictures are the same as before, byte for byte, on Direct3D 12, Vulkan and OpenGL.
`test_render_replay --per-pixel` replays the captures so: on the game's, 8 of 14 frames change, by at most 56 of 255,
on soldiers, a lamp-lit door, rock faces and tree trunks (the scene's lightmapped surfaces do not change); Direct3D
12 and OpenGL agree. At 60 Hz the frames take the same time.

**Sun shadows** (`[Render] SunShadows`: both backends). The engine's shadows (`i3d/shadow.cpp`) are projected: each
shadow rasterises its casters' simplified mesh (`.6ds`) into a 64 x 64 alpha map along its light, and the CPU clips the
meshes it falls on into its volume (a box along the light from the casters, `depth` long) and draws them blended with
that map, alpha `(1 - z) * intensity` along the volume. With the option, a shadow whose light is directional (the
sun's: `SHDF_SUN`, which `UpdateLight` sets) is left out of that: after the shadows are prepared,
`SubmitSunShadows` gives the device the nearest 64 along one light (`SetSunShadows`: each caster's world vertices
and triangles, its volume's start along the light, its length, intensity and opacity; a capture records it as
`OP_SUN_SHADOWS`), takes their visuals out and keeps the rest projected. A queued item the engine's projection would
have picked (`Build`'s tests: an object, morph or skinned mesh with mode A, in the shadow's sector or environment,
not under the shadow's own model) is drawn marked with the casters it takes (`MarkShadowReceiver`, two 32-bit masks;
`OP_SHADOW_RECEIVER`). The device turns each caster into the light's space and draws it, pre-transformed, into its
own 256 x 256 tile of a 2048 x 2048 depth texture (its x and y fitted to the tile's middle 250 texels, its depth the
frame's range along the light), before the frame's draws, with the depth pre-pass's pipelines. A marked draw of the
scene (not pre-transformed, before a later depth clear) has `shadow` and the camera-to-light rows in its pixel block
and the map at stage slot 3 (its scene depth is not needed: it is not a particle); the casters' tiles and volumes are
one block for the frame (`S_shadowUniforms`: SDL_GPU's third fragment uniform buffer, b2 space3; OpenGL's binding 3).
The vertex stage now passes the camera-space position (`litPosition.xyz`) for every transformed draw. For each
caster it takes, inside its tile and its volume, the pixel stage reads 4 x 4 texels around the point as a 3 x 3 box of
bilinear samples (texels nearer the light by more than 5 cm count), and multiplies the colour by
`1 - intensity * (1 - z) * covered` before the fog (which is what the engine's black overlay over the fogged picture
came to), and by none on a face turned away from the light more than the opacity allows (`Culled`'s test, from the
face normal of the position's derivatives). Where casters' shadows overlap, the darkest one is taken: the engine's
overlays, drawn one over another, darkened twice there (a seated soldier's shadow on the vehicle's). With the option off, the pictures are the same as before, byte for byte.
`test_render_replay --selftest --live <backend> --sun-shadows` checks a square 1 m above a floor under a sun straight
down: the floor under it darkens by 0.45 (128 to 70), elsewhere and marked for another caster it does not, and its
captured frame replays to the same picture. The game's captures have no sun shadows in them: one made in the game
with the option does.

**Detailed shadows** (`[Render] DetailedShadows`, with `SunShadows`: both backends). The `.6ds` shapes are coarse (the
SAS jeep's body is 106 triangles; every soldier shares `shdpuppet`'s 26 rigid pieces), so a seated soldier's hands do
not meet the wheel or the gun in the shadows. With the option, `SubmitSunShadows` gives the device each caster's
model's own meshes instead (`DetailedCaster`): every visual under the model that is on (object, lightmapped, morph,
skinned) at the level of detail it is drawn with, a skinned one through `SkinnedVertices` as for the projection's
receivers, in world space; the models linked into it too (a soldier's weapon and gear), except one with a skinned
mesh of its own (a soldier in a vehicle's seat, whose shadow is the game's to decide: `SeatedShadows`). The volume
starts where `UpdateLight` would put it for those vertices. Face groups whose material is additive or below half
opacity (lights, glass) cast nothing; those whose texture has alpha (`MATF_ALPHA`, `MATF_COLORKEY`) go to the device as
cutouts (`S_sunCutout`: the texture and its triangles, with the caster's texture coordinates), which it draws into the
tile with the texture at stage 0 and the alpha test (at least one half passes), so a wheel's spokes or a grille cast
as they are drawn. The cutouts' textures are held and uploaded with the frame's own. A capture records casters with
cutouts as `OP_SUN_CUTOUTS` (`OP_SUN_SHADOWS` and per caster its cutouts: their texture ids and triangles, and the
texture coordinates); without any, as before. The game still makes a shadow only for a model with a `.6ds` (and
picks the casters, the light and the volume's length from it), so the companion mod's shadow files are still what
gives the jeep or the FlaK truck one at all. The self-test's third caster, a square textured opaque on its left half
and clear on its right, darkens the floor under its left half only.

**Water** (`[Render] WaterReflections`, `WaterReflectionStrength`, `WaterShoreline`, `WaterShorelineDistance`: both
backends). The game's water is not one kind of material. Rivers and some seas are animated materials
(`MATF_ANIMATED`) with a texture, often with an opacity map (rivers `ALPR`, the Normandy sea `MORE`, the Africa
lake and rivers `AFRO4`; fire, explosions and the waterfall are animated too, but colour-keyed); the sea of the
Arctic missions and of Normandy3 is a plain textured mesh (`T_more34`, `voda`: the meshes' names follow no rule).
What the game knows is its collision's water surfaces (`COLLISION_FLAG_WATER` triangles and rectangles, what a
soldier swims in): the port's game hands them to the engine in world space after loading a level's collision
(`LS3DF_SetWaterSurfaces`, an export of the port's DLL looked up at run time, so the original DLL is left alone;
none on unloading it, and none from the dedicated server). A mesh's or lightmapped mesh's draw is water
(`i3d/water.cpp`'s `BeginWaterDraw`) if its material is animated, textured and neither colour-keyed nor additive
(`IsWaterMaterial`), or if its visual's world box is at least 4 m across, flat (10 cm, and 0.2 % of its size) and lies over a water
surface, within 50 cm of its height (with SDLGPUStats, `LS3DF_render.log` names each such visual); the device is told
so (`MarkWater`; `OP_WATER` in a capture), when it says it draws water (`WaterSurfaces`). The engine's bump-mapped environment path (`object.cpp`'s
mode 7) is never used by the game's materials. With `WaterShoreline` a marked draw blended by its alpha fades as a
soft particle does (`coverage.z` 1, the scene's depth at slot 3; not for one that takes sun shadows, which has the
map there), over `WaterShorelineDistance`. With `WaterReflections` the device fits a plane to a marked draw's
triangles in camera space (the normals' sum, each turned as the first; every corner within 2 cm and 0.2 % of its size
of the mean plane), with the camera at least 5 cm in front of it; it must be opaque or blended by its alpha, with
stage 2 free. When the frame runs, the plane of the largest such draw as seen (area over distance squared) is the
frame's: every draw of the scene up to the depth clear that ends it (but the water's own, what is pre-transformed
and what does not cover the whole back buffer) is recorded again into `S_reflection` with its vertex block mirrored
in the plane (`worldView` times the reflection; the lights too), its projection's near plane made the water's with
Lengyel's oblique clipping (what was below the water stays out), its facing turned (cull), and without sun shadows,
alpha to coverage or a soft fade. A vertex shader's draw (the sky) has its clip space turned by `P⁻¹ R P`, `R` the
reflection in a plane through the camera (the sky is as far as anything). The renderer draws these into a target of
half the back buffer's size (`ReflectionSize`; one sample a pixel, its own pipelines on SDL_GPU) before the frame,
cleared to the fog's colour. The marked draws on that plane (the same normal, within 5 cm and 1 %) read it at slot 2
(`S_command::water`), linear and clamped, where the pixel is, moved by the ripples: the water texture's change over
2 texels in u and in v, scaled by the projection and the depth. Fresnel's factor for water (Schlick's, 2 % head on)
at the angle between the plane and the view, times `WaterReflectionStrength`, blends the reflection over the water's
colour after the fog (the reflection is fogged as it was drawn); on blended water the reflection also covers what
is behind (the alpha rises to `a + f - a f`). With both options off, the pictures are the same as before, byte for
byte. `test_render_replay --selftest --live <backend> --water` checks a red wall standing in water 1 m below the
camera, whose reflection must redden the water below it (32 to 60), and see-through water 5 cm over a floor, which
must fade there (96 to 68), and replays the reflection's frame to the same picture; Direct3D 12, Vulkan and OpenGL
agree, under their validation too. One plane a frame: water at another height (a river running downhill in steps)
is drawn as before. Trees and other alpha-tested draws are in the reflection, but not in the scene's depth, so the
shore does not fade against them.

**Still water** (`[Render] WaterMotion`, `WaterGlint`: both backends). Water found from the collision (a plain mesh,
not an animated material) is still water: level, and drawn as one unmoving texture, so it looks like ice. Before
marking it the engine tells the device so (`MarkStillWater`; `OP_STILL_WATER` in a capture), with the driver's time
(`g_driverTime`, which a capture keeps, so a replay draws the same moment) and the sun: the light sector's strongest
directional light that is on, its direction and diffuse colour in world space. The device (`StillWater`) takes the
water's texture (the last stage's that has one) and its scale on the mesh, texture units per metre from the first
64 triangles' edges in world space (8 m a repeat when it cannot tell: another coordinate set's layout, generated or
transformed coordinates). With `WaterMotion`, on a texture that repeats (wrapped), the shader reads the texture
shifted: it drifts 12 cm a second, and a second layer of the same texture, 2.6 times as large, drifts 35 cm a second
across it; that layer's brightness change over 2 texels sways where the texture is read (3 m for a unit of change,
so some tens of centimetres). The colours stay the texture's (only where they are read moves), and the reflection's
ripples, read the same way, move with it. With `WaterGlint`, when the sun is more than 3° above the horizon, the
waves' slope comes from the texture's brightness change where it is read (a metre of height for its whole range,
the texture's directions in camera space from how its coordinates change across the pixel); a Blinn-Phong highlight
of the sun (a power of 2000, 16 times the sun's colour where it peaks, times Fresnel's factor at the half-way
vector) is added before the fog, and not in the sun's shadows (`SunShadows`). The slopes break the sun's reflection
into glints along its path. With both options off the pictures are the same as before, byte for byte. A capture
made before still water was marked can be replayed with it: `test_render_replay --water-motion --water-glint
--still-water <ms> [x,y,z] [--water-draw <n>]` marks every water draw (or the frame's indexed draw `n`) as still
water at that time, with that sun. With SDLGPUStats the log counts still water's draws, and those moving and
glinting.

**Animated water's frames** (`[Render] WaterFrameBlend`: both backends). Water's pictures can change in steps:
- An animated water material (a river, Normandy 3's surf) switches between its frames every few tens of
  milliseconds (`I3D_anim_material`: the surf, 40 frames of 64 x 32 texels, every 35 ms), and its frames differ a
  lot, so it jumps rather than flows. Before marking such a draw the engine gives the device the frame it shows and
  the next one (the loop's start after the last), as far between them as the time has gone (not for a material that
  picks a random frame).
- A mission's sea can be a movie copied into a texture as it plays (missions\<name>\meshplayer.bin names it and its
  meshes: Normandy 3's `voda` plays Normandy3.bik, 256 x 256; the Arctic, Normandy 1, Norway and Africa 3 and 4 seas
  others, at 15 or 20 frames a second). Normandy3.bik runs at 25 frames a second, but its picture changes only
  about 10 times a second, held for two frames and three by turns, so the sea steps unevenly. For a movie tile that
  a water draw has shown, the movie player decodes each frame aside, and each new picture waits in a queue: the
  player plays the pictures again on a clock of their own, at their average spacing (counted in the movie's frames
  between changes, averaged slowly), about two pictures behind the newest and a little faster or slower to stay
  so, writing the tile when the clock reaches a picture and the one before it into a second texture. The engine
  gives the device those two and how far the clock is between them. (Simulated on Normandy3.bik's changes at 37 to
  144 frames a second, the playing's speed stays within about 4% of its mean and never waits for a picture; the sea
  shows about 0.2 s late, which water does not show.)

The device finds the stage that draws the frame, holds the other picture for the draw at slot 4 (OpenGL's unit 4),
and the shader fades the stage's texel into it (`MarkWaterFrame`; `OP_WATER_FRAME` in a capture); the reflection's
ripples, read through the same texture, fade alike, and still water's motion (the seas are still water) moves both
pictures. A fade alone still steps where the picture moves (the surf rolls about half a texel of its 64 x 32 right
and down each frame; Normandy 3's sea drifts down about a third of a texel of its 256 each picture). On a wrapped
texture the device measures, once for each pair of pictures (again when either changes), how far the second's
picture lies from the first's, as one shift of the whole (Lucas-Kanade on their brightness, averaged down to at most
128 texels across, coarse to fine; DXT and the plain formats), and keeps it only when it matches clearly better than
the opposite shift. The shader then reads the first moved that far along as the fade goes, and the second from as
far behind as is left, so the picture glides from one into the next; what changes in place still fades. With the
option off the pictures are the same as before, byte for byte. `test_render_replay --water-frame-blend
[--water-frame <f>]` draws a capture's marks (at `f` of the way to the next picture); with SDLGPUStats the log counts
animated water's draws, those fading and those gliding, and gives each pair of pictures' measured drift.

**Level-of-detail fades** (`[Render] LodFades`, `LodFadeTime`: both backends). A mesh draws one level of detail,
chosen by its distance (`I3D_object::SelectLevel`): level k up to `sqrt(lodDistance)` of its own, in the units the
LOD scale and the frame's world scale give, so the whole model changes at once. With the option, when that choice
changes, an object (`OBJ_`, not a texture LOD) or skinned mesh (`SNGM`) draws the level it had too for `LodFadeTime`
(`FadePartner`; a table keyed by the object keeps its level, the one before and when it changed; an object not
prepared for a quarter of a second, or turning back mid-fade, starts over or goes back from where it got to; a
steady clock, not the driver's time, which moves as the game ticks it). It queues both levels' face groups (the
other level's render vertices made, or skinned, as the drawn one's are) and marks each item in its `data08`, which
those visuals' items otherwise leave unused: the level it draws and the range of a screen pattern it keeps
(`MarkFadeItems`, in 255ths). The new level keeps the places below `t`, how far through the time it is, and the old
level the rest, so between them each pixel is drawn once, by one of them. A fade by time rather than over a band of
distances: the game's switches are near (the jeep's body, cla_jeepsas.4ds: 8, 16 and 21 before the LOD scale), so a
band is crossed in a moment, and a model standing in one would stay screened. Only the scene's own pass moves the
fades (not the device reset's pass over every level, nor the game's render callbacks). Where a scene's view cuts
(`S_lodView`: the camera's step differs by over a metre from the one before, or the field of view's scale changes by
over a tenth in a frame), its fades end and the new levels show at once: changing from the third to the first person
in the jeep brings the steering wheel and the machine gun from metres off to right before the camera, where their
fades stood out. `test_lod_fade` checks the cuts and the fades' timing. `DrawMeshItem` draws a marked item with its
own level rather than the visual's and tells the device its range (`MarkDither`; `OP_DITHER` in a capture), only
while the device says it can (`LodFades`). The device puts the range in the pixel block (`dither`), and the
ubershader, after the alpha test, discards a pixel whose place in an 8 x 8 ordered (Bayer) pattern, from its window
position, is outside it. The pattern is fixed on the screen, so a still picture stays still. Morphs (one level's
vertices morphed at a time) and lightmapped objects (their own draw, which reads `data08`) are not faded, nor is the
last level's fade-out to nothing, which stays the engine's own alpha fade. A shadow the CPU projects (not
`SunShadows`) takes a visual once, with the level `SelectLevel` chose, so in the band it is clipped to that level's
surface only. With the option off, the engine queues and draws the same items as before and the pictures are the
same, byte for byte (the game's captures, with the option on too, as they hold no fades). `test_render_replay
--selftest --live <backend> --lod-fades` draws two quads over the whole picture with complementary ranges (77 /
255): every pixel is drawn once, 19 of each 64 by the farther one, and the frame's capture replays to the same
picture; Direct3D 12, Vulkan and OpenGL agree.

**Render scale and sharpening** (`[Render] RenderScale`, `Sharpening`: both backends). With either option the
renderer makes the scene's own targets at `SceneSize` (the back buffer's size times the scale, rounded): a colour
target with as many samples as the back buffer's, resolved into a plain one the resampling reads, and a depth of
the same format; the scene's depth texture and the occlusion's targets are made at that size too, and their
uniforms take it. A frame's commands up to `S_frame::scaledEnd` are drawn into them, each viewport and scissor of the
back buffer's pixels scaled to theirs (`ScaledViewport`, `ScaledScissor`: a pre-transformed draw maps its positions
through its viewport, so 2D drawn in the scene scales with it); then one pass on the back buffer's targets draws the
scene over all of it (`resample.hlsl`) and the rest of the frame on top, over a cleared depth. The device sets
`scaledEnd` as the frame runs (`SplitForScale`): the game's mission frames draw the world, clear the depth, draw the
weapon in the hand, clear it again and draw the HUD (the compass and the order icons are 3D models, then the 2D), so
the scene ends at the frame's last clear of the whole depth that follows a 3D draw (`S_command::clearsDepth`), and
what follows is drawn at the back buffer's size over a cleared depth as the game's own was. The menus draw their 3D
desk and then their text with no clear between, so they have no such clear and are drawn as before, whole; so are
movies and anything else without one. A frame read back in the middle (`CopyRects` from the back buffer) runs in
parts: every part ends with the scene resampled, so the picture read is whole, and once a part has drawn on the back
buffer the rest of the frame is drawn there. A draw that fades with the scene's depth (soft particles, the shore),
which is of the scene's size, is drawn as the game drew it when it lands on the back buffer. The water's reflection
keeps its own target, half the back buffer's size, and the water's screen position (`water.yz`) is the scene's. The
level-of-detail fades' screen pattern is of the scene's pixels: above 100 % the resampling averages it into a
smoother blend, below it is coarser. The
resampling: not larger than the back buffer, one bilinear sample at each pixel's place in the scene; larger, four
bilinear samples a quarter of a pixel's footprint from its centre (at twice the size, exactly the footprint's 2 x 2
texels). The sharpening is the contrast-adaptive filter of AMD's FidelityFX CAS on that result: the cross of the four
neighbours, each resampled the same way, weighs against the centre by how much room the neighbourhood leaves before
black or white against its brightest, so flat areas and strong edges are left as they are and soft detail gains
contrast, without halos. The pipelines are the scene's own (the same samples and formats); if the targets cannot be
made, the frame is drawn as before and the log says so. With the options off, the frames are drawn as before and the
pictures are the same, byte for byte (the game's captures on both backends). On the captures the menus are untouched at
every scale and the HUD's opaque parts are the same to the pixel (its blended edges take the scaled world behind
them). At 200 % edges and alpha-tested leaves are smoothed: the frames with plain geometry come out up to 4 dB
nearer the game's own pictures, the palm grove (frame 13, whose aliased leaves have no
mip levels) 6 dB further; at 50 % the world is softer, 2 - 9 dB further. `test_render_replay --render-scale PERCENT --sharpening
PERCENT` replays captures so; `--selftest --live <backend>` with them and `--soft` or `--water` checks the fades
through the scene's targets (those checks' frames end with a depth clear, as the game's do). Direct3D 12, Vulkan and
OpenGL agree, under their validation too, with MSAA, alpha to coverage, ambient occlusion, soft particles, the water,
sun shadows and per-pixel lighting on as well.

**Bloom and tone curve** (`[Render] Bloom`, `ToneCurve`: both backends). Both are part of the pass that puts the
finished scene in the back buffer, so either makes the scene's targets as the render scale does (at the back
buffer's size when there is none), and what is left alone there is left alone here: the HUD, the menus, the movies.
The bloom (`bloom.hlsl`) runs between the scene's resolve and that pass, in up to `kBloomLevels` targets of 16-bit
floats, each half the size of the one before (`BloomSizes`: as many as bring the last to about 34 lines, so the glow
is about as wide on the picture at any resolution). Down: 13 bilinear samples a pixel, which keeps a small highlight
from flickering as it moves; the first pass takes only what is bright, a share of each colour that grows as
`((m - threshold) / (1 - threshold))^2` with its largest channel `m`. Up: each level smoothed over the next larger one
by a 3 x 3 tent and weighed so that the largest ends as the plain mean of all of them. `resample.hlsl` lays it over
the scene by `c + b * strength * (1 - c)`, on the game's own (gamma) values, so it cannot pass white. The tone curve
then scales a pixel by `1 + k m (1 - m) (m - 1/2)`, `k` up to 2 (1 at the default strength): 0, 1/2 and 1 stay, at 3/4
it adds 9 of 255, at 1/4 it takes 3, and near black it follows the straight line; one factor for the three
channels keeps the hue. The game's gamma option is applied after both, at present. With either on, the
result is dithered by up to half an 8-bit step against bands. If the glow's targets cannot be made, it is left out
and the log says so. On the game's captures the defaults raise a day scene's mean brightness by 3 - 6 % (its clouds
and sand) and leave night and bunker scenes within 4 % of their own; the menu is the same, and with both off so is every
picture, byte for byte. `test_render_replay --bloom --tone` (`--bloom-strength`, `--bloom-threshold`,
`--tone-strength`) replays captures so, and with `--selftest --live <backend>` checks both on a small scene
(`LookCheck`) and that its HUD has neither. Direct3D 12, Vulkan and OpenGL agree.

**In the game** (November 2026, Africa1 with a high-resolution texture pack): the gamma option works in full
screen and the desktop is untouched after Alt-Tab; 4 samples with alpha to coverage stay smooth on both backends
and leave the HUD as it was, with about 2.6 GB of address space free on Direct3D 12. They do not stop the palm
leaves shimmering, as those have no mip levels: `ColorKeyMipmaps=1` does ([ls3df_ini.md](ls3df_ini.md#options)).
`AnisotropicFiltering=16` sharpens ground and walls at shallow angles.

**Not yet:**
- buffers kept on the GPU (each draw's vertices are copied every frame; at about 2 ms a frame it
  has not mattered);
- display mode changes;
- the stencil buffer (the engine does not use it);
- the w-buffer (drawn as the z-buffer).

**Tried and set aside: GPU skinning** (December 2026). Skinned visuals (`SNGM`, `SMMR`) drawn in their bind pose
and moved in the vertex shader by their joints' matrices (a vertex uniform block of 64 joints, each vertex's joint,
parent and weight appended to it), as `SkinVertices` moves them. It drew the CPU's picture exactly on Direct3D 12,
Vulkan and OpenGL, but in the game there was next to nothing to save. The CPU re-skins a level only when one of its
joints moved since it was last drawn, so in a mission with many soldiers in view it skinned about 3,000 vertices a
frame, about 66 µs of a 16.7 ms frame (at most 0.24 ms), while the GPU path cost the CPU its own work (the palettes,
3 KB of joints a draw, the blend appended to every skinned vertex, which the frame copies anyway) and added a vertex
input, a uniform block and a capture operation that every later change would carry. The CPU's skinned positions
would still be needed for the shadows and collision. It is kept, unmerged, on the branch `claude/gpu-skinning`; worth
another look only if the skinned models become much heavier.

## The OpenGL 3.3 backend

For GPUs and drivers without Direct3D 12, Vulkan or Metal. Chosen with `[Render] OpenGL=1`
([ls3df_ini.md](ls3df_ini.md#render)); SDLGPU wins when both are set. SDL3 makes the core-profile
context and finds the functions at run time, so nothing is linked. Everything but the `Renderer`
is the SDL_GPU backend's.

The 64-bit and POSIX builds, which have no Direct3D 8, draw with it by default. Their main window
(`platform/sdl3`) tries for the 3.3 core context first; when the driver has none (the Raspberry Pi 5's
V3D stops at OpenGL 3.1) the window is made again without OpenGL and SDL_GPU draws, as with
`[Render] SDLGPU=1`, and the log says so.

**One shader source.** The driver compiles the same
[`fixed_function.hlsl`](../src/gfx/sdlgpu/shaders/fixed_function.hlsl) as GLSL 3.30: a few macros
cover the differences, and the source keeps to what both languages take. `build.py` embeds the
text, so building needs no OpenGL tools.

**Direct3D's conventions.** The GLSL `main` moves clip depth to OpenGL's -w to w and turns y over.
So the back buffer (a framebuffer object) has Direct3D's rows:
- viewports and scissors are as Direct3D gives them, and read-backs are in order;
- Direct3D's clockwise front faces become counter-clockwise;
- an edge exactly on a pixel centre, as a pre-transformed quad's often is, falls as by Direct3D's
  top-left rule. (Keeping OpenGL's upward rows put such quads one row off.)

Present scales the back buffer into the window, turning it back over.

**In the game** (November 2026): the Africa1 mission runs smoothly with full screen and Alt-Tab
working, about 16.6 ms a frame on a 60 Hz display with `PresentMode=vsync`, though with a few short
bursts of frames over 20 ms that Direct3D 12 through SDL_GPU mostly did not have. Left to what the
game asks for (no vsync, its own limit of about 96 frames a second), Direct3D 12 held about 10.5 ms
and felt no different from its vsync, so the default stays what the game asks for.

**Only the render thread touches OpenGL.** The engine's texture thread works on memory alone; a
texture it releases has its GPU copy deleted at the next frame.

Uniforms go up as one buffer a frame, each block a range of it; vertices and indices likewise. The
pipeline key becomes state changes, made only when it differs. `SDLGPUDebug=1` also asks for a debug
context, and OpenGL's errors go to the log.

Result on the 12 game frames: the pictures are SDL_GPU's (31.0 - 45.6 dB; the menus differ from it
in no pixel count, 1,245,333 and 5,142 over 0 apart), no OpenGL errors, 0.5 - 10 ms a frame without
vsync.

## Frame captures

Phase 3 of the [cross-platform plan](cross_platform.md) puts new backends behind the device. Their
pictures are compared with Direct3D 8's on frames captured from the game.

**The recorder** ([`src/gfx/trace`](../src/gfx/trace)) is a device placed in front of the backend
when LS3DF.ini says `[Render] CaptureFrames=1` ([ls3df_ini.md](ls3df_ini.md#render)). It passes
every call on unchanged. Ctrl+Shift+F11 saves the next frame to
`LS3DF_frames\frame_<n>.ls3dframe` next to the DLL ([`trace_format.h`](../src/gfx/trace/trace_format.h)).
The file holds:
- the state the engine had set, and the resources that state names;
- every call up to Present, with each resource defined before its first use, and the bytes the
  frame writes into buffers and textures as it goes;
- the picture the game drew, read from the back buffer as IGraph's screenshots are.

A frame draws with things made long before it, so while it runs the recorder keeps:
- the states set since the device was made or reset;
- a copy of every vertex and index buffer's bytes (the engine's are write-only);
- the levels `UpdateTexture` puts into default-pool textures, which cannot be locked;
- the vertex shaders' declarations.

Managed textures are read back when the frame first uses them. The texture thread's calls go
through the same lock.

**Direct3D 8's rules the capture follows** (and so must every backend): a draw from user memory
(`DrawPrimitiveUP`, `DrawIndexedPrimitiveUP`) leaves stream 0 unset, and the indexed one leaves
the index buffer unset too.

**`test_render_replay`** replays captures on the Direct3D 8 backend in a hidden window. It reads
the back buffer back and compares it with the game's picture; the same driver must draw the same
frame. It writes `<capture>.d3d8.png`, `.game.png` and `.diff.png` (differences x4) next to each
capture.
- **The same driver:** the game's picture was drawn by its folder's `d3d8.dll`, which may be a
  wrapper such as dgVoodoo's. The replay loads `--d3d8 <path>`, else a `d3d8.dll` in the folder
  above the capture's (the game's), else Windows' own. A depth format the driver lacks (dgVoodoo
  offers D32, Windows' does not) falls back to the nearest one it has.
- **Big files:** a capture of a mission can be several hundred MB (its textures, every level), so
  records are read one at a time. With `--selftest` it draws its own two frames through the recorder and captures the second.
The scene covers:
- states and resources from before the capture;
- a write-only vertex buffer;
- a default-pool texture filled by `UpdateTexture`;
- lighting, fog and blending;
- buffer and texel writes during the frame;
- draws from user memory, and a draw refused after them.

Result on the self-test: the replay matches pixel for pixel (0 apart). Six deliberate bugs in the recorder are all
caught: the frame's buffer writes or texel rows dropped, the user-memory draws' reset of stream 0
ignored, a default-pool texture left empty, the earlier states not saved, the buffer copies not
kept.

Result on the game (November 2026): 12 frames captured in the game, through dgVoodoo, all replayed
pixel for pixel (0 apart), among them a mission at night in rain and fog with trees, a character
and the HUD. The captures run from 10 to 600 MB.

The SDL_GPU backend is compared the same way (`--backend sdlgpu`, `--driver direct3d12` or `vulkan`;
`--live sdlgpu` draws the self-test live on it, through Present and the read-back). On the
12 game frames, against dgVoodoo's pictures (Direct3D 11), first version, November 2026:
- 31 to 45.5 dB; the menus 37.6 - 45.5 dB, the missions 31 - 38.4 dB;
- no frame has a bias of more than 0.6 of 255 in any channel. Most pixels that differ are 1 or 2
  apart (the two APIs' filtering), and the rest are along alpha-tested foliage edges.

**`test_render_divergence`** finds the first draw (or clear) at which two backends' pictures of a
capture stop agreeing, and what that draw was:
```
test_render_divergence.exe <capture> [--d3d8 <dll>] --backend sdlgpu --tolerance 8 --min-pixels 64 [--minimize]
```
- The capture is validated first, without a device: each record's size against the file, each
  payload against its operation's layout, resource ids defined before use and not redefined while
  live. A capture with an error is not replayed (`--index <capture>...` only validates).
- Checkpoint k is the capture up to the k-th clear or draw, then END_SCENE and PRESENT, replayed
  from the start on a newly made device on each side (a read-back in the middle would run the fixed
  renderer's frame early). Every ⌈√N⌉-th checkpoint, then one by one in the first window that
  differs. Before a draw is named, the reference replays its prefix again to the same picture, and
  every pixel that newly differs must be one the draw changed on a side.
- `report.md` lists the capture's Direct3D 8 state at the draw and the pipeline the SDL_GPU or
  OpenGL side recorded for it (`S_pipelineKey`, the shader's mode, samplers and stages, read
  through `fixed::SetFrameObserver`), with expected / actual / difference PNGs.
- `repro.ls3dframe` is that prefix with the reference picture as its game's picture, so
  `test_render_replay repro.ls3dframe --backend <test>` fails on its own. `--minimize` adds
  `minimal.ls3dframe`: delta debugging over the draws before it (clears stay), keeping a candidate
  only when a replay still shows at least 90% of the draw's newly differing pixels, and only the
  textures and buffers the kept draws use. Every candidate is replayed, so the result reproduces.
- `--inject OP:rs:STATE:VALUE` (or `ts`, `tex`) puts a state change on the test side before draw OP,
  for testing the tool; `--selftest` does that on its own scene.
- A difference that later draws paint over completely is found only with `--stride 1`.

Exit codes: 0 no divergence, 3 found, 4 found but not localized (the reason is in the report), 2 bad input.

Result on the game frames (November 2026, dgVoodoo against SDL_GPU on Direct3D 12, tolerance 8,
64 pixels): 10 to 53 s a mission frame. It found the bootprints lost to ZBIAS (frame 3, draw 375,
1478 pixels; since fixed, the frame has no divergence) and depth ties along edges (frame 7, draw
60: 112 of its 120 pixels drawn by Direct3D 8 only, all drawn with ZFUNC ALWAYS). `--minimize`
cut those repros to a clear and one earlier draw each, in 11 - 15 candidates (18 - 34 s): frame 7
114 MB to 13.8 MB, frame 4 53 to 10.3 MB, frame 3 (the bug put back with `--inject 375:rs:47:0`)
134 to 10.8 MB, of which 7.7 MB is the picture. Each keeps all of the draw's differing pixels.

Direct3D 12 and Vulkan draw the same pictures (the self-test: identical, 47.2 dB from Windows'
Direct3D 8). `--repeat N` draws a capture N more times and times it (`--no-vsync` for SDL_GPU;
Direct3D 8 windowed always waits): the mission captures take 5 - 7 ms a frame on SDL_GPU.

## The GPU report

(The niche roadmap's GPU failure breadcrumbs; always on, for SDL_GPU and OpenGL; `src/gfx/gpu_report.h`.)

- **Which GPU:** when the device is made, `log.txt` gets a line `GPU: ...`: the API (Direct3D 12, Vulkan or OpenGL),
  the device's and the driver's names and version, and SDL's version, for example
  `GPU: SDL_GPU vulkan on Intel(R) UHD Graphics 750, driver Intel Corporation 101.7092, SDL 3.4.18`. SDL_GPU's names
  need SDL 3.4 (`SDL_GetGPUDeviceProperties`, loaded only if the SDL3.dll has it: an older one still draws, the
  line then names the API only). Building needs SDL 3.4's headers (as `tools/build/engine_headers.sh` fetches). IGraph's adapter block above it still names the fixed-function renderer.
- **Breadcrumbs:** the device's life (made, released, its targets made and released, so a reset too) and what failed,
  each one line stamped with the frames presented before it, in a ring of the last 32. Nothing is recorded per frame.
- **Failures:** a swapchain image not acquired, a submit refused, SDL_GL_SwapWindow failing, a back buffer or a
  pipeline that cannot be made. The first of each kind goes to `log.txt` with SDL's or the driver's words and the
  breadcrumbs before it; later ones of that kind are counted, and are breadcrumbs only at their 2nd, 4th, 8th ...
  time, so a failure every frame (a lost device) leaves the device's life in the ring. Frames presented counts
  the submits and swaps that succeeded. Nothing is called a lost device: SDL_GPU reports none
  (Direct3D 12's device removal and Vulkan's lost device show as these calls failing), and OpenGL's robustness
  extension is not asked for. Nothing tries to recover.
- **Crashes:** `LS3DF_GpuReport`, an export of the port's DLL looked up at run time like `LS3DF_SetWaterSurfaces`,
  gives the identity, the frames presented, the repeated failures and the breadcrumbs as text. `HD2_Port.exe`'s crash
  report appends it to `HD2_Port.RPT`; with the original DLL, or the server's LS3DRF, there is no GPU part. The text is
  made when each event happens, so the export only copies it (safe in a crash handler).
- **Display sizes:** `LS3DF_DisplayModes`, another such export, gives the game's Options menu the sizes the device lists
  for its display, each once, the desktop's first (SDL_GPU and OpenGL: the primary display's full-screen modes). With
  the original DLL the menu offers only the size the settings already have. `LS3DF_DisplayModesOf` gives them for an
  adapter number, and `LS3DF_Displays` the displays' count and names, for the menu's MONITOR row: with SDL_GPU and
  OpenGL the adapter numbers are SDL's displays in its order, `[Display] Adapter` puts the window (and full screen) on
  that display, and a number with no display means the primary one.
- `test_gpu_report`: the ring (the last 32 kept, oldest first), failures counted, the text cut to the caller's buffer.
  In the game (Intel UHD 750): the line on Direct3D 12, Vulkan and OpenGL; a crash of a Vulkan and an OpenGL run
  writes the GPU part (none with the original DLL); a failure at run time was not provoked.

## Not covered

Like the rest of the renderer, the backend has not run on a real Direct3D device yet. The tests'
fake devices exercise texture, surface and buffer creation, locking and the buffer managers. The
draw path, device creation, resets and presenting only compile.
