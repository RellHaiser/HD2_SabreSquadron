// Replays captured frames (LS3DF.ini [Render] CaptureFrames, src/gfx/trace) on a render backend and
// compares each picture with the one the game drew when it was captured.
// - On the Direct3D 8 backend (the default) the same driver must draw the same frame, which shows
//   the capture holds everything the frame needs.
// - On the SDL_GPU backend (--backend sdlgpu, on --driver direct3d12 or vulkan, SDL's choice
//   otherwise; --debug for the API's validation) the picture is Direct3D 8's model drawn by shaders:
//   how far it is from the game's is the measure.
// - On the OpenGL 3.3 backend (--backend opengl) likewise.
//
// Usage: test_render_replay.exe <capture.ls3dframe> ... [--tolerance N] [--d3d8 <d3d8.dll>]
//                               [--backend d3d8 | sdlgpu | opengl] [--driver direct3d12 | vulkan] [--debug]
//                               [--min-psnr DB] [--repeat N] [--no-vsync]
//   --repeat N draws and presents each frame N more times after it and prints the time a frame took
//   (the last one waited for): the backend's speed on the game's own frames.
//        test_render_replay.exe --selftest   (draws a scene through the recorder, captures it and
//                                              replays the capture: the two pictures must be equal)
//          [--live sdlgpu | opengl]            (the scene drawn on that backend, live: Present, and
//                                              the picture read back as IGraph's screenshots are)
//          [--present vsync | mailbox | immediate]  (LS3DF.ini's PresentMode, for SDL_GPU and OpenGL)
//          [--sdl-window LETTERS]              (with --show: SDL's window, as with [Platform] SDL3=1: see below)
//          [--show] [--work MS] [--limit MS]   (with --repeat: the window over the display, how far apart
//                                              the frames were; each frame first busy for MS, and at
//                                              least --limit MS apart, as the game's)
//          [--fullscreen]                      (with --live: the device in full screen: the window must
//                                              cover the display, and a gamma ramp must change what
//                                              it shows; it reads the display, so nothing may cover it)
//   --msaa N, --alpha-coverage: LS3DF.ini's MSAA and AlphaToCoverage, for SDL_GPU and OpenGL; the pictures
//   written are then named <capture>.msaa<N>[.a2c].<backend>.png. (A self-test's capture has no samples
//   in it and is replayed on Direct3D 8 without any, so its edges differ: a low figure there is expected.)
//   --ao, --ao-strength PERCENT, --ao-radius CM: LS3DF.ini's AmbientOcclusion, for SDL_GPU and OpenGL; the
//   pictures written are then named <capture>...ao.<backend>.png.
//   --bicubic: LS3DF.ini's BicubicLightmaps, for SDL_GPU and OpenGL; a capture made without the option
//   (no lightmap marks, no patch borders) has its lit meshes' lightmaps marked by their stages, so the
//   seams between patches the borders prevent show. The pictures are named <capture>...cubic.<backend>.png.
//   --soft, --soft-distance CM: LS3DF.ini's SoftParticles and SoftParticlesDistance, for SDL_GPU and OpenGL; a
//   capture made without the option (no particle marks) has the draws made as an emitter's marked. The pictures
//   are named <capture>...soft.<backend>.png, and each capture's line says how many draws were particles.
//   --per-pixel: LS3DF.ini's PerPixelLighting, for SDL_GPU and OpenGL; the pictures are named
//   <capture>...ppl.<backend>.png.
//   --sun-shadows: LS3DF.ini's SunShadows, for SDL_GPU and OpenGL; with --selftest --live sdlgpu | opengl a
//   caster's shadow on a floor is checked (SunShadowCheck), and its frame's capture replayed. A capture's own
//   sun shadows (the game's, with the option) are drawn; the pictures are named <capture>...sun.<backend>.png.
//   --water, --water-strength PERCENT, --shoreline-distance CM: LS3DF.ini's WaterReflections and WaterShoreline (both),
//   WaterReflectionStrength and WaterShorelineDistance, for SDL_GPU and OpenGL; with --selftest --live sdlgpu | opengl
//   a wall's reflection in water and a shore are checked (WaterCheck), and the frame's capture replayed. A capture's
//   own water marks (the game's, with the options) are drawn; the pictures are named <capture>...water.<backend>.png.
//   --water-motion, --water-glint: LS3DF.ini's WaterMotion and WaterGlint, for SDL_GPU and OpenGL; a capture's still
//   water marks (the game's) are drawn so. --still-water MS [X,Y,Z]: a capture made without them has every water
//   mark replayed as still water at that time (ms), the sun's light going along X, Y, Z (world space; default
//   0.5,-0.5,0.7), white; --water-draw N marks the frame's indexed draw N (from 0) as still water as well. The pictures are named <capture>...motion|.glint|.still<MS>.<backend>.png.
//   --water-frame-blend: LS3DF.ini's WaterFrameBlend, for SDL_GPU and OpenGL; with --selftest --live sdlgpu | opengl
//   a quad of animated water a quarter of the way from a red frame to a blue one is checked (WaterFrameCheck), and the
//   frame's capture replayed. A capture's own frame marks (the game's) are drawn; --water-frame F replays each as F of
//   the way to its next frame (0 - 1). The pictures are named <capture>...frames.<backend>.png.
//   --lod-fades: LS3DF.ini's LodFades, for SDL_GPU and OpenGL; with --selftest --live sdlgpu | opengl two quads
//   given complementary ranges of the screen pattern are checked (LodFadeCheck: each pixel drawn once, the farther
//   one the pattern's share), and the frame's capture replayed. A capture's own pattern marks are drawn.
//   --render-scale PERCENT, --sharpening PERCENT: LS3DF.ini's RenderScale and Sharpening, for SDL_GPU and OpenGL; the
//   pictures are named <capture>...scale<P>[.sharp<P>].<backend>.png.
//   --bloom, --bloom-strength PERCENT, --bloom-threshold PERCENT, --tone, --tone-strength PERCENT: LS3DF.ini's Bloom
//   and ToneCurve and their settings, for SDL_GPU and OpenGL; with --selftest --live sdlgpu | opengl and both, their
//   effect on a small scene and none on its HUD are checked (LookCheck), and its frame's capture replayed. The pictures
//   are named <capture>...bloom<S>.tone<S>.<backend>.png.
//   --gamma: with --repeat, those frames are shown through a ramp like the game's own.
//   --anisotropy N: anisotropic filtering as IGraph sets it for LS3DF.ini's AnisotropicFiltering. With
//   --selftest the scene is drawn so, with point and no mip filters; a capture's linear minification
//   becomes anisotropic, and its pictures are named <capture>[.msaa<N>[.a2c]].aniso.<backend>.png.
//   The game's frame was drawn by the d3d8.dll of its folder (a wrapper such as dgVoodoo's, or
//   Windows'); the replay must use the same one to draw the same picture: --d3d8 names it, else a
//   d3d8.dll in the folder above the capture's (the game's, for LS3DF_frames\) is used, else
//   Windows'.
//   Writes <capture>.d3d8.png, <capture>.game.png and <capture>.diff.png (differences x4) next to
//   each capture. Fails when a pixel's channel is more than N (default 0) apart.
//
// test-sources: src/gfx/d3d8/gfx_d3d8.cpp src/gfx/trace/*.cpp src/gfx/sdlgpu/*.cpp src/gfx/fixed/*.cpp src/gfx/opengl/*.cpp
// test-sources: src/core/enhance.cpp src/core/debug.cpp src/gfx/gpu_report.cpp
// test-sources: src/platform/*.cpp src/platform/win32/*.cpp src/platform/std/*.cpp src/platform/sdl3/*.cpp
#include <windows.h>

#include <array>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

#include "render_replay.h"
#include "../src/core/enhance.h"
#include "../src/gfx/fixed/fixed_device.h"
#include "../src/platform/sdl3/sdl3_api.h"
#include "../src/gfx/opengl/opengl_device.h"
#include "../src/gfx/sdlgpu/sdlgpu_device.h"
#include "../src/gfx/trace/recorder.h"

namespace {

using namespace ls3d;
using namespace ls3d::gfx;

struct S_litVertex {
    float x, y, z, nx, ny, nz, u, v;
};
struct S_screenVertex {
    float x, y, z, rhw;
    DWORD diffuse;
};
struct S_texturedScreen {
    S_screenVertex v;
    float u, t;
};

DWORD FloatBits(float f)
{
    DWORD d;
    std::memcpy(&d, &f, 4);
    return d;
}

// LS3DF.ini SoftParticles on a backend: an opaque floor, and a particle quad standing on it, facing the camera,
// white and opaque in its alpha, drawn as an emitter draws (blended, no depth written, marked). Where the quad
// meets the floor, the floor is just behind it: marked, its pixels there must show mostly the floor; well above,
// all white. Not marked, white everywhere (the game's own). The pixels' green, marked and not: just above where
// they meet, high up.
struct S_softCheck {
    int nearMarked = -1, highMarked = -1, nearPlain = -1, highPlain = -1;
};
bool SoftParticleCheck(Device *d, HWND window, S_softCheck *out)
{
    if (!d->Open())
        return false;
    D3DDISPLAYMODE mode = {};
    d->GetAdapterDisplayMode(0, &mode);
    D3DPRESENT_PARAMETERS p = {};
    p.BackBufferWidth = 256;
    p.BackBufferHeight = 192;
    p.BackBufferFormat = mode.Format;
    p.BackBufferCount = 1;
    p.SwapEffect = D3DSWAPEFFECT_DISCARD;
    p.hDeviceWindow = window;
    p.Windowed = TRUE;
    p.EnableAutoDepthStencil = TRUE;
    p.AutoDepthStencilFormat = D3DFMT_D16;
    if (FAILED(d->CreateDevice(0, D3DDEVTYPE_HAL, window, D3DCREATE_SOFTWARE_VERTEXPROCESSING | D3DCREATE_MULTITHREADED, &p))) {
        d->Close();
        return false;
    }
    // The camera at the origin looking along z (near 0.1, far 10, as the self-test's); the floor at y = -1. The
    // quad 2 wide, at z = 4, from y = -1.5 to 0.5: the floor's line crosses it at row 144, its top is at row 72.
    D3DMATRIX identity = {};
    identity.m[0][0] = identity.m[1][1] = identity.m[2][2] = identity.m[3][3] = 1;
    D3DMATRIX projection = {};
    projection.m[0][0] = 1.5f;
    projection.m[1][1] = 2.0f;
    projection.m[2][2] = 1.01f;
    projection.m[2][3] = 1;
    projection.m[3][2] = -0.101f;
    struct V {
        float x, y, z;
        DWORD diffuse;
    };
    const DWORD floorColour = 0xff404040, white = 0xffffffff;
    const V floor[6] = {{-10, -1, 1, floorColour}, {-10, -1, 9.5f, floorColour}, {10, -1, 1, floorColour},
                        {10, -1, 1, floorColour}, {-10, -1, 9.5f, floorColour}, {10, -1, 9.5f, floorColour}};
    const V quad[6] = {{-1, -1.5f, 4, white}, {-1, 0.5f, 4, white}, {1, -1.5f, 4, white},
                       {1, -1.5f, 4, white}, {-1, 0.5f, 4, white}, {1, 0.5f, 4, white}};
    bool ok = true;
    for (int marked = 1; marked >= 0 && ok; --marked) {
        d->SetTransform(D3DTS_WORLD, &identity);
        d->SetTransform(D3DTS_VIEW, &identity);
        d->SetTransform(D3DTS_PROJECTION, &projection);
        d->SetVertexShader(D3DFVF_XYZ | D3DFVF_DIFFUSE);
        d->SetRenderState(D3DRS_LIGHTING, FALSE);
        d->SetRenderState(D3DRS_CULLMODE, D3DCULL_NONE);
        d->SetRenderState(D3DRS_ZENABLE, TRUE);
        d->SetTextureStageState(0, D3DTSS_COLOROP, D3DTOP_SELECTARG1);
        d->SetTextureStageState(0, D3DTSS_COLORARG1, D3DTA_DIFFUSE);
        d->SetTextureStageState(0, D3DTSS_ALPHAOP, D3DTOP_SELECTARG1);
        d->SetTextureStageState(0, D3DTSS_ALPHAARG1, D3DTA_DIFFUSE);
        d->SetTextureStageState(1, D3DTSS_COLOROP, D3DTOP_DISABLE);
        d->Clear(0, nullptr, D3DCLEAR_TARGET | D3DCLEAR_ZBUFFER, 0xff000000, 1.0f, 0);
        d->BeginScene();
        d->SetRenderState(D3DRS_ALPHABLENDENABLE, FALSE);
        d->SetRenderState(D3DRS_ZWRITEENABLE, TRUE);
        d->DrawPrimitiveUP(D3DPT_TRIANGLELIST, 2, floor, sizeof(V));
        d->SetRenderState(D3DRS_ALPHABLENDENABLE, TRUE);
        d->SetRenderState(D3DRS_SRCBLEND, D3DBLEND_SRCALPHA);
        d->SetRenderState(D3DRS_DESTBLEND, D3DBLEND_INVSRCALPHA);
        d->SetRenderState(D3DRS_ZWRITEENABLE, FALSE);
        if (marked)
            d->MarkParticles(true);
        d->DrawPrimitiveUP(D3DPT_TRIANGLELIST, 2, quad, sizeof(V));
        if (marked)
            d->MarkParticles(false);
        // (The depth cleared before the HUD, as the game's frames have it: with --render-scale the scene is drawn
        // scaled, up to this clear.)
        d->Clear(0, nullptr, D3DCLEAR_ZBUFFER, 0, 1.0f, 0);
        d->EndScene();
        // The picture's green at the quad's middle column, one row above the floor's line and well above it.
        Surface *target = nullptr, *image = nullptr;
        D3DSURFACE_DESC desc = {};
        D3DLOCKED_RECT locked = {};
        ok = SUCCEEDED(d->GetRenderTarget(&target)) && target && SUCCEEDED(d->GetDesc(target, &desc)) &&
             (desc.Format == D3DFMT_X8R8G8B8 || desc.Format == D3DFMT_A8R8G8B8) &&
             SUCCEEDED(d->CreateImageSurface(desc.Width, desc.Height, desc.Format, &image)) && image &&
             SUCCEEDED(d->CopyRects(target, nullptr, 0, image, nullptr)) &&
             SUCCEEDED(d->LockRect(image, &locked, nullptr, D3DLOCK_READONLY));
        if (ok) {
            const auto green = [&](int x, int y) {
                return static_cast<int>(static_cast<const uint8_t *>(locked.pBits)[y * locked.Pitch + x * 4 + 1]);
            };
            (marked ? out->nearMarked : out->nearPlain) = green(128, 142);
            (marked ? out->highMarked : out->highPlain) = green(128, 80);
            d->UnlockRect(image);
        }
        if (image)
            d->Release(image);
        if (target)
            d->Release(target);
        d->Present();
    }
    d->ReleaseDevice();
    d->Close();
    return ok;
}

// LS3DF.ini SunShadows on a backend: a grey floor and, 1 m above it, a caster (a square 1 m across, given to the
// device as a sun shadow's, not drawn) with the sun straight down. The floor drawn marked for the caster must be
// darker under it as the engine's shadow would be there (intensity 0.6, a volume from the caster 4 m long: at
// 1 m, 0.45 of the light gone) and as lit as ever away from it; marked for another caster, or not marked, lit
// everywhere. A second caster, the same square, overlaps the first: the floor marked for both darkens as much as
// for one (the darkest shadow, not each in turn). A third caster (LS3DF.ini DetailedShadows' cutouts), a square
// beside the first, is cut out by its texture: opaque on its left half, clear on its right; marked for it, the floor
// darkens under its left half only. The marked frame is captured too: replayed, it must draw the same picture.
struct S_sunCheck {
    bool taken = false;                 // SetSunShadows took the caster
    int under = -1, away = -1;          // marked: the floor's green under the caster, and away from it
    int otherBit = -1, unmarked = -1;   // under it, marked for another caster, and not marked
    int both = -1;                      // under it, marked for it and the second caster over it
    int cutOpaque = -1, cutClear = -1;  // marked for the third: under its opaque half, and its clear half
    std::string capture;                // the marked frame's capture
};
bool SunShadowCheck(Device *d, HWND window, S_sunCheck *out)
{
    if (!d->Open())
        return false;
    D3DDISPLAYMODE mode = {};
    d->GetAdapterDisplayMode(0, &mode);
    D3DPRESENT_PARAMETERS p = {};
    p.BackBufferWidth = 256;
    p.BackBufferHeight = 192;
    p.BackBufferFormat = mode.Format;
    p.BackBufferCount = 1;
    p.SwapEffect = D3DSWAPEFFECT_DISCARD;
    p.hDeviceWindow = window;
    p.Windowed = TRUE;
    p.EnableAutoDepthStencil = TRUE;
    p.AutoDepthStencilFormat = D3DFMT_D16;
    if (FAILED(d->CreateDevice(0, D3DDEVTYPE_HAL, window, D3DCREATE_SOFTWARE_VERTEXPROCESSING | D3DCREATE_MULTITHREADED, &p))) {
        d->Close();
        return false;
    }
    // The camera at the origin looking along z (as the soft particles' check); the floor at y = -1. The caster's
    // square at y = 0 over x -0.5 - 0.5, z 3.5 - 4.5: its shadow on the floor around row 144, columns 104 - 152.
    D3DMATRIX identity = {};
    identity.m[0][0] = identity.m[1][1] = identity.m[2][2] = identity.m[3][3] = 1;
    D3DMATRIX projection = {};
    projection.m[0][0] = 1.5f;
    projection.m[1][1] = 2.0f;
    projection.m[2][2] = 1.01f;
    projection.m[2][3] = 1;
    projection.m[3][2] = -0.101f;
    // The light's space: x along world x, y along world z, z (along the light) down.
    D3DMATRIX light = {};
    light.m[0][0] = 1;
    light.m[1][2] = -1;
    light.m[2][1] = 1;
    light.m[3][3] = 1;
    const float square[4][4] = {{-0.5f, 0, 3.5f, 1}, {0.5f, 0, 3.5f, 1}, {-0.5f, 0, 4.5f, 1}, {0.5f, 0, 4.5f, 1}};
    const uint16_t faces[6] = {0, 1, 2, 2, 1, 3};
    S_sunCaster casters[2] = {};
    S_sunCaster &caster = casters[0];
    caster.vertices = &square[0][0];
    caster.numVertices = 4;
    caster.indices = faces;
    caster.numIndices = 6;
    caster.start = 0;
    caster.depth = 4;
    caster.intensity = 0.6f;
    caster.opacity = 0.117f;
    casters[1] = caster;
    // The third: x 1.5 - 2.5 (its shadow's columns 200 - 248), its texture 4 x 1 texels, the left two opaque, the
    // right two clear, mapped from texel centre to centre (u 0.125 - 0.875): alpha one half at x 2.
    Texture *cutTexture = nullptr;
    d->CreateTexture(4, 1, 1, 0, D3DFMT_A8R8G8B8, D3DPOOL_MANAGED, &cutTexture);
    if (cutTexture) {
        Surface *s = nullptr;
        d->GetSurfaceLevel(cutTexture, 0, &s);
        D3DLOCKED_RECT r;
        if (s && SUCCEEDED(d->LockRect(s, &r, nullptr, 0))) {
            for (UINT x = 0; x < 4; ++x)
                static_cast<DWORD *>(r.pBits)[x] = x < 2 ? 0xffffffffu : 0x00ffffffu;
            d->UnlockRect(s);
        }
        if (s)
            d->Release(s);
    }
    const float cutSquare[4][4] = {{1.5f, 0, 3.5f, 1}, {2.5f, 0, 3.5f, 1}, {1.5f, 0, 4.5f, 1}, {2.5f, 0, 4.5f, 1}};
    const float cutUvs[4][2] = {{0.125f, 0}, {0.875f, 0}, {0.125f, 0}, {0.875f, 0}};
    S_sunCutout cutout = {cutTexture, faces, 6};
    S_sunCaster cutCaster = caster;
    cutCaster.vertices = &cutSquare[0][0];
    cutCaster.indices = nullptr;
    cutCaster.numIndices = 0;
    cutCaster.cutouts = &cutout;
    cutCaster.numCutouts = 1;
    cutCaster.uvs = &cutUvs[0][0];
    const S_sunCaster all[3] = {casters[0], casters[1], cutCaster};
    struct V {
        float x, y, z;
        DWORD diffuse;
    };
    const DWORD grey = 0xff808080;
    const V floor[6] = {{-10, -1, 1, grey}, {-10, -1, 9.5f, grey}, {10, -1, 1, grey},
                        {10, -1, 1, grey}, {-10, -1, 9.5f, grey}, {10, -1, 9.5f, grey}};
    // Frames: one before the capture, then the floor marked for the caster (captured), for another (none: the
    // third), not marked, and for both casters.
    bool ok = true;
    for (int frame = 0; frame < 5 && ok; ++frame) {
        d->SetTransform(D3DTS_WORLD, &identity);
        d->SetTransform(D3DTS_VIEW, &identity);
        d->SetTransform(D3DTS_PROJECTION, &projection);
        d->SetVertexShader(D3DFVF_XYZ | D3DFVF_DIFFUSE);
        d->SetRenderState(D3DRS_LIGHTING, FALSE);
        d->SetRenderState(D3DRS_CULLMODE, D3DCULL_NONE);
        d->SetRenderState(D3DRS_ZENABLE, TRUE);
        d->SetRenderState(D3DRS_ZWRITEENABLE, TRUE);
        d->SetRenderState(D3DRS_ALPHABLENDENABLE, FALSE);
        d->SetTextureStageState(0, D3DTSS_COLOROP, D3DTOP_SELECTARG1);
        d->SetTextureStageState(0, D3DTSS_COLORARG1, D3DTA_DIFFUSE);
        d->SetTextureStageState(0, D3DTSS_ALPHAOP, D3DTOP_SELECTARG1);
        d->SetTextureStageState(0, D3DTSS_ALPHAARG1, D3DTA_DIFFUSE);
        d->SetTextureStageState(1, D3DTSS_COLOROP, D3DTOP_DISABLE);
        d->Clear(0, nullptr, D3DCLEAR_TARGET | D3DCLEAR_ZBUFFER, 0xff000000, 1.0f, 0);
        d->BeginScene();
        const bool taken = d->SetSunShadows(light, all, cutTexture ? 3 : 2);
        if (frame == 1)
            out->taken = taken;
        const uint32_t bits = frame == 1 ? 5u : frame == 2 ? 8u : frame == 4 ? 3u : 0u;
        if (bits)
            d->MarkShadowReceiver(bits, 0);
        d->DrawPrimitiveUP(D3DPT_TRIANGLELIST, 2, floor, sizeof(V));
        if (bits)
            d->MarkShadowReceiver(0, 0);
        d->EndScene();
        if (frame >= 1) {
            Surface *target = nullptr, *image = nullptr;
            D3DSURFACE_DESC desc = {};
            D3DLOCKED_RECT locked = {};
            ok = SUCCEEDED(d->GetRenderTarget(&target)) && target && SUCCEEDED(d->GetDesc(target, &desc)) &&
                 (desc.Format == D3DFMT_X8R8G8B8 || desc.Format == D3DFMT_A8R8G8B8) &&
                 SUCCEEDED(d->CreateImageSurface(desc.Width, desc.Height, desc.Format, &image)) && image &&
                 SUCCEEDED(d->CopyRects(target, nullptr, 0, image, nullptr)) &&
                 SUCCEEDED(d->LockRect(image, &locked, nullptr, D3DLOCK_READONLY));
            if (ok) {
                const auto green = [&](int x, int y) {
                    return static_cast<int>(static_cast<const uint8_t *>(locked.pBits)[y * locked.Pitch + x * 4 + 1]);
                };
                if (frame == 1) {
                    out->under = green(128, 144);
                    out->away = green(40, 144);
                    out->cutOpaque = green(212, 144);
                    out->cutClear = green(236, 144);
                } else {
                    (frame == 2 ? out->otherBit : frame == 3 ? out->unmarked : out->both) = green(128, 144);
                }
                d->UnlockRect(image);
            }
            if (image)
                d->Release(image);
            if (target)
                d->Release(target);
        }
        if (frame == 0)
            RequestFrameCapture();
        d->Present();
        if (frame == 1)
            out->capture = LastFrameCapture();
    }
    if (cutTexture)
        d->Release(cutTexture);
    d->ReleaseDevice();
    d->Close();
    return ok;
}

// LS3DF.ini WaterReflections and WaterShoreline on a backend. Water 1 m below the camera, and a red wall standing
// in it 6 m ahead: the water drawn marked (opaque, textured, as the game's) must show the wall's reflection below
// the wall, redder than unmarked water there. Then see-through water 5 cm over a grey floor: marked, it must fade
// there (the shore), showing more of the floor than unmarked. The first marked frame is captured too: replayed,
// it must draw the same picture.
struct S_waterCheck {
    int wallMarked = -1, wallPlain = -1;        // the water's red where the wall is reflected
    int shoreMarked = -1, shorePlain = -1;      // the see-through water's blue over the floor
    std::string capture;
};
bool WaterCheck(Device *d, HWND window, S_waterCheck *out)
{
    if (!d->Open())
        return false;
    D3DDISPLAYMODE mode = {};
    d->GetAdapterDisplayMode(0, &mode);
    D3DPRESENT_PARAMETERS p = {};
    p.BackBufferWidth = 256;
    p.BackBufferHeight = 192;
    p.BackBufferFormat = mode.Format;
    p.BackBufferCount = 1;
    p.SwapEffect = D3DSWAPEFFECT_DISCARD;
    p.hDeviceWindow = window;
    p.Windowed = TRUE;
    p.EnableAutoDepthStencil = TRUE;
    p.AutoDepthStencilFormat = D3DFMT_D16;
    if (FAILED(d->CreateDevice(0, D3DDEVTYPE_HAL, window, D3DCREATE_SOFTWARE_VERTEXPROCESSING | D3DCREATE_MULTITHREADED, &p))) {
        d->Close();
        return false;
    }
    // The camera at the origin looking along z (as the soft particles' check); the water at y = -1 (row 96 + 192 / z
    // at a depth z). The wall over x -1 - 1, y -1 - 1 at z = 6: rows 64 - 128, columns 96 - 160; its reflection in
    // the water below it, rows 128 - 192. Pixel (128, 150) is the water 3.6 m ahead.
    D3DMATRIX identity = {};
    identity.m[0][0] = identity.m[1][1] = identity.m[2][2] = identity.m[3][3] = 1;
    D3DMATRIX projection = {};
    projection.m[0][0] = 1.5f;
    projection.m[1][1] = 2.0f;
    projection.m[2][2] = 1.01f;
    projection.m[2][3] = 1;
    projection.m[3][2] = -0.101f;
    // The water's texture: white (the game's water has one; its stage is where the ripples are read).
    Texture *white = nullptr;
    d->CreateTexture(4, 4, 1, 0, D3DFMT_A8R8G8B8, D3DPOOL_MANAGED, &white);
    if (white) {
        Surface *s = nullptr;
        d->GetSurfaceLevel(white, 0, &s);
        D3DLOCKED_RECT r;
        if (s && SUCCEEDED(d->LockRect(s, &r, nullptr, 0))) {
            for (UINT y = 0; y < 4; ++y)
                for (UINT x = 0; x < 4; ++x)
                    reinterpret_cast<DWORD *>(static_cast<BYTE *>(r.pBits) + y * r.Pitch)[x] = 0xffffffffu;
            d->UnlockRect(s);
        }
        if (s)
            d->Release(s);
    }
    struct V {
        float x, y, z;
        DWORD diffuse;
        float u, v;
    };
    const auto plane = [](float y, DWORD c, V *q) {
        const V corners[6] = {{-10, y, 1, c, 0, 0}, {-10, y, 9.5f, c, 0, 1}, {10, y, 1, c, 1, 0},
                              {10, y, 1, c, 1, 0}, {-10, y, 9.5f, c, 0, 1}, {10, y, 9.5f, c, 1, 1}};
        std::memcpy(q, corners, sizeof corners);
    };
    V water[6], seeThrough[6], floor[6];
    plane(-1, 0xff203080, water);
    plane(-1, 0x80203080, seeThrough);
    plane(-1.05f, 0xff404040, floor);
    const DWORD red = 0xffc02020;
    const V wall[6] = {{-1, -1, 6, red, 0, 0}, {-1, 1, 6, red, 0, 1}, {1, -1, 6, red, 1, 0},
                       {1, -1, 6, red, 1, 0}, {-1, 1, 6, red, 0, 1}, {1, 1, 6, red, 1, 1}};
    // Frames: one before the capture, the wall's water marked (captured), not marked; the shore marked, not marked.
    bool ok = white != nullptr;
    for (int frame = 0; frame < 5 && ok; ++frame) {
        const bool shore = frame >= 3, marked = frame <= 1 || frame == 3;
        d->SetTransform(D3DTS_WORLD, &identity);
        d->SetTransform(D3DTS_VIEW, &identity);
        d->SetTransform(D3DTS_PROJECTION, &projection);
        d->SetVertexShader(D3DFVF_XYZ | D3DFVF_DIFFUSE | D3DFVF_TEX1);
        d->SetRenderState(D3DRS_LIGHTING, FALSE);
        d->SetRenderState(D3DRS_CULLMODE, D3DCULL_NONE);
        d->SetRenderState(D3DRS_ZENABLE, TRUE);
        d->SetRenderState(D3DRS_ZWRITEENABLE, TRUE);
        d->SetRenderState(D3DRS_ALPHABLENDENABLE, FALSE);
        d->SetTexture(0, white);
        d->SetTextureStageState(0, D3DTSS_COLOROP, D3DTOP_MODULATE);
        d->SetTextureStageState(0, D3DTSS_COLORARG1, D3DTA_TEXTURE);
        d->SetTextureStageState(0, D3DTSS_COLORARG2, D3DTA_DIFFUSE);
        d->SetTextureStageState(0, D3DTSS_ALPHAOP, D3DTOP_MODULATE);
        d->SetTextureStageState(0, D3DTSS_ALPHAARG1, D3DTA_TEXTURE);
        d->SetTextureStageState(0, D3DTSS_ALPHAARG2, D3DTA_DIFFUSE);
        d->SetTextureStageState(1, D3DTSS_COLOROP, D3DTOP_DISABLE);
        d->Clear(0, nullptr, D3DCLEAR_TARGET | D3DCLEAR_ZBUFFER, 0xff000000, 1.0f, 0);
        d->BeginScene();
        if (shore) {
            d->DrawPrimitiveUP(D3DPT_TRIANGLELIST, 2, floor, sizeof(V));
            d->SetRenderState(D3DRS_ALPHABLENDENABLE, TRUE);
            d->SetRenderState(D3DRS_SRCBLEND, D3DBLEND_SRCALPHA);
            d->SetRenderState(D3DRS_DESTBLEND, D3DBLEND_INVSRCALPHA);
            d->SetRenderState(D3DRS_ZWRITEENABLE, FALSE);
        } else {
            d->DrawPrimitiveUP(D3DPT_TRIANGLELIST, 2, wall, sizeof(V));
        }
        if (marked)
            d->MarkWater(true);
        d->DrawPrimitiveUP(D3DPT_TRIANGLELIST, 2, shore ? seeThrough : water, sizeof(V));
        if (marked)
            d->MarkWater(false);
        d->Clear(0, nullptr, D3DCLEAR_ZBUFFER, 0, 1.0f, 0);      // (as SoftParticleCheck's)
        d->EndScene();
        if (frame >= 1) {
            Surface *target = nullptr, *image = nullptr;
            D3DSURFACE_DESC desc = {};
            D3DLOCKED_RECT locked = {};
            ok = SUCCEEDED(d->GetRenderTarget(&target)) && target && SUCCEEDED(d->GetDesc(target, &desc)) &&
                 (desc.Format == D3DFMT_X8R8G8B8 || desc.Format == D3DFMT_A8R8G8B8) &&
                 SUCCEEDED(d->CreateImageSurface(desc.Width, desc.Height, desc.Format, &image)) && image &&
                 SUCCEEDED(d->CopyRects(target, nullptr, 0, image, nullptr)) &&
                 SUCCEEDED(d->LockRect(image, &locked, nullptr, D3DLOCK_READONLY));
            if (ok) {
                const auto channel = [&](int x, int y, int c) {
                    return static_cast<int>(static_cast<const uint8_t *>(locked.pBits)[y * locked.Pitch + x * 4 + c]);
                };
                if (frame == 1)
                    out->wallMarked = channel(128, 150, 2);
                else if (frame == 2)
                    out->wallPlain = channel(128, 150, 2);
                else
                    (frame == 3 ? out->shoreMarked : out->shorePlain) = channel(128, 150, 0);
                d->UnlockRect(image);
            }
            if (image)
                d->Release(image);
            if (target)
                d->Release(target);
        }
        if (frame == 0)
            RequestFrameCapture();
        d->Present();
        if (frame == 1)
            out->capture = LastFrameCapture();
    }
    d->SetTexture(0, nullptr);
    if (white)
        d->Release(white);
    d->ReleaseDevice();
    d->Close();
    return ok;
}

// LS3DF.ini Bloom and ToneCurve on a backend: a dark grey scene with a white square and a light grey one, then, after
// the depth clear that ends it, a HUD square. Four frames are read: bloom alone, the tone curve alone, both at strength
// 0, and both. Beside the white square the scene must glow; the curve must give the greys its own values; at strength
// 0 everything must be as drawn; the HUD must always be. The frame with both is captured too: replayed, it must draw
// the same picture.
struct S_lookCheck {
    struct S_read {
        int beside = -1, away = -1, light = -1, hud = -1;    // (green)
    } bloom, tone, none, both;
    std::string capture;
};
bool LookCheck(Device *d, HWND window, S_lookCheck *out)
{
    if (!d->Open())
        return false;
    D3DDISPLAYMODE mode = {};
    d->GetAdapterDisplayMode(0, &mode);
    D3DPRESENT_PARAMETERS p = {};
    p.BackBufferWidth = 256;
    p.BackBufferHeight = 192;
    p.BackBufferFormat = mode.Format;
    p.BackBufferCount = 1;
    p.SwapEffect = D3DSWAPEFFECT_DISCARD;
    p.hDeviceWindow = window;
    p.Windowed = TRUE;
    p.EnableAutoDepthStencil = TRUE;
    p.AutoDepthStencilFormat = D3DFMT_D16;
    const S_enhancements asked = Enhancements();
    if (FAILED(d->CreateDevice(0, D3DDEVTYPE_HAL, window, D3DCREATE_SOFTWARE_VERTEXPROCESSING | D3DCREATE_MULTITHREADED, &p))) {
        d->Close();
        return false;
    }
    D3DMATRIX identity = {};
    identity.m[0][0] = identity.m[1][1] = identity.m[2][2] = identity.m[3][3] = 1;
    struct V {
        float x, y, z;
        DWORD diffuse;
    };
    // (Pixels to clip space, the matrices being the identity.)
    const auto quad = [](V *v, float x0, float y0, float x1, float y1, float z, DWORD colour) {
        const float xs[6] = {x0, x0, x1, x1, x0, x1}, ys[6] = {y1, y0, y1, y1, y0, y0};
        for (int i = 0; i < 6; ++i)
            v[i] = {xs[i] / 128.0f - 1.0f, 1.0f - ys[i] / 96.0f, z, colour};
    };
    V scene[18];
    quad(scene, -2, -2, 258, 194, 0.9f, 0xff404040);
    quad(scene + 6, 112, 80, 144, 112, 0.5f, 0xffffffff);
    quad(scene + 12, 192, 0, 256, 48, 0.5f, 0xffbfbfbf);
    S_screenVertex hud[6];
    {
        const float xs[6] = {8, 8, 40, 40, 8, 40}, ys[6] = {184, 152, 184, 184, 152, 152};
        for (int i = 0; i < 6; ++i)
            hud[i] = {xs[i], ys[i], 0.1f, 1.0f, 0xff80c040};
    }
    S_lookCheck::S_read *const reads[5] = {nullptr, &out->bloom, &out->tone, &out->none, &out->both};
    bool ok = true;
    for (int frame = 0; frame < 5 && ok; ++frame) {
        S_enhancements e = asked;
        e.toneCurveStrength = frame == 1 || frame == 3 ? 0 : 50;
        e.bloomStrength = frame == 2 || frame == 3 ? 0 : 100;     // (all of it, to be sure of what is read)
        SetEnhancements(e);
        d->SetTransform(D3DTS_WORLD, &identity);
        d->SetTransform(D3DTS_VIEW, &identity);
        d->SetTransform(D3DTS_PROJECTION, &identity);
        d->SetVertexShader(D3DFVF_XYZ | D3DFVF_DIFFUSE);
        d->SetRenderState(D3DRS_LIGHTING, FALSE);
        d->SetRenderState(D3DRS_CULLMODE, D3DCULL_NONE);
        d->SetRenderState(D3DRS_ZENABLE, TRUE);
        d->SetRenderState(D3DRS_ZWRITEENABLE, TRUE);
        d->SetRenderState(D3DRS_ALPHABLENDENABLE, FALSE);
        d->SetTextureStageState(0, D3DTSS_COLOROP, D3DTOP_SELECTARG1);
        d->SetTextureStageState(0, D3DTSS_COLORARG1, D3DTA_DIFFUSE);
        d->SetTextureStageState(0, D3DTSS_ALPHAOP, D3DTOP_SELECTARG1);
        d->SetTextureStageState(0, D3DTSS_ALPHAARG1, D3DTA_DIFFUSE);
        d->Clear(0, nullptr, D3DCLEAR_TARGET | D3DCLEAR_ZBUFFER, 0xff000000, 1.0f, 0);
        d->BeginScene();
        d->DrawPrimitiveUP(D3DPT_TRIANGLELIST, 6, scene, sizeof(V));
        d->Clear(0, nullptr, D3DCLEAR_ZBUFFER, 0, 1.0f, 0);
        d->SetVertexShader(D3DFVF_XYZRHW | D3DFVF_DIFFUSE);
        d->DrawPrimitiveUP(D3DPT_TRIANGLELIST, 2, hud, sizeof(S_screenVertex));
        d->EndScene();
        if (reads[frame]) {
            Surface *target = nullptr, *image = nullptr;
            D3DSURFACE_DESC desc = {};
            D3DLOCKED_RECT locked = {};
            ok = SUCCEEDED(d->GetRenderTarget(&target)) && target && SUCCEEDED(d->GetDesc(target, &desc)) &&
                 (desc.Format == D3DFMT_X8R8G8B8 || desc.Format == D3DFMT_A8R8G8B8) &&
                 SUCCEEDED(d->CreateImageSurface(desc.Width, desc.Height, desc.Format, &image)) && image &&
                 SUCCEEDED(d->CopyRects(target, nullptr, 0, image, nullptr)) &&
                 SUCCEEDED(d->LockRect(image, &locked, nullptr, D3DLOCK_READONLY));
            if (ok) {
                const auto green = [&](int x, int y) {
                    return static_cast<int>(static_cast<const uint8_t *>(locked.pBits)[y * locked.Pitch + x * 4 + 1]);
                };
                *reads[frame] = {green(147, 96), green(60, 60), green(224, 24), green(24, 168)};
                d->UnlockRect(image);
            }
            if (image)
                d->Release(image);
            if (target)
                d->Release(target);
        }
        if (frame == 3)
            RequestFrameCapture();
        d->Present();
        if (frame == 4)
            out->capture = LastFrameCapture();
    }
    SetEnhancements(asked);
    d->ReleaseDevice();
    d->Close();
    return ok;
}

// LS3DF.ini LodFades on a backend: two levels of detail cross-fading, as two quads over the whole picture, the
// nearer red keeping the pattern's places from `split` up, the farther green (behind it) those below. Each pixel
// must be drawn once, by one of them (none left black), the green ones the pattern's share below the split (19
// of each 64 for 77 / 255), and a draw given the whole range all red. The cross-faded frame is captured too:
// replayed, it must draw the same picture.
struct S_lodFadeCheck {
    int red = -1, green = -1, black = -1;   // cross-faded: the pixels each level drew, and those neither did
    int plainRed = -1;                      // given the whole range: the red pixels
    int pixels = 0;
    std::string capture;
};
bool LodFadeCheck(Device *d, HWND window, S_lodFadeCheck *out)
{
    if (!d->Open())
        return false;
    D3DDISPLAYMODE mode = {};
    d->GetAdapterDisplayMode(0, &mode);
    D3DPRESENT_PARAMETERS p = {};
    p.BackBufferWidth = 256;
    p.BackBufferHeight = 192;
    p.BackBufferFormat = mode.Format;
    p.BackBufferCount = 1;
    p.SwapEffect = D3DSWAPEFFECT_DISCARD;
    p.hDeviceWindow = window;
    p.Windowed = TRUE;
    p.EnableAutoDepthStencil = TRUE;
    p.AutoDepthStencilFormat = D3DFMT_D16;
    if (FAILED(d->CreateDevice(0, D3DDEVTYPE_HAL, window, D3DCREATE_SOFTWARE_VERTEXPROCESSING | D3DCREATE_MULTITHREADED, &p))) {
        d->Close();
        return false;
    }
    struct V {
        float x, y, z, rhw;
        DWORD diffuse;
    };
    const auto quad = [](V *v, float z, DWORD colour) {
        const float xs[6] = {-1, 257, -1, -1, 257, 257}, ys[6] = {-1, -1, 193, 193, -1, 193};
        for (int i = 0; i < 6; ++i)
            v[i] = {xs[i], ys[i], z, 1.0f, colour};
    };
    V nearer[6], farther[6];
    quad(nearer, 0.3f, 0xffff0000);
    quad(farther, 0.6f, 0xff00ff00);
    const float split = 77.0f / 255.0f;
    // Frames: one before the capture, the cross-fade (captured), then the nearer one given the whole range.
    bool ok = true;
    for (int frame = 0; frame < 3 && ok; ++frame) {
        d->SetVertexShader(D3DFVF_XYZRHW | D3DFVF_DIFFUSE);
        d->SetRenderState(D3DRS_LIGHTING, FALSE);
        d->SetRenderState(D3DRS_CULLMODE, D3DCULL_NONE);
        d->SetRenderState(D3DRS_ZENABLE, TRUE);
        d->SetRenderState(D3DRS_ZWRITEENABLE, TRUE);
        d->SetRenderState(D3DRS_ALPHABLENDENABLE, FALSE);
        d->SetTextureStageState(0, D3DTSS_COLOROP, D3DTOP_SELECTARG1);
        d->SetTextureStageState(0, D3DTSS_COLORARG1, D3DTA_DIFFUSE);
        d->SetTextureStageState(0, D3DTSS_ALPHAOP, D3DTOP_SELECTARG1);
        d->SetTextureStageState(0, D3DTSS_ALPHAARG1, D3DTA_DIFFUSE);
        d->SetTextureStageState(1, D3DTSS_COLOROP, D3DTOP_DISABLE);
        d->Clear(0, nullptr, D3DCLEAR_TARGET | D3DCLEAR_ZBUFFER, 0xff000000, 1.0f, 0);
        d->BeginScene();
        if (frame == 2) {
            d->MarkDither(0.0f, 1.0f);
            d->DrawPrimitiveUP(D3DPT_TRIANGLELIST, 2, nearer, sizeof(V));
        } else {
            d->MarkDither(split, 1.0f);
            d->DrawPrimitiveUP(D3DPT_TRIANGLELIST, 2, nearer, sizeof(V));
            d->MarkDither(0.0f, split);
            d->DrawPrimitiveUP(D3DPT_TRIANGLELIST, 2, farther, sizeof(V));
            d->MarkDither(0.0f, 1.0f);
        }
        d->EndScene();
        if (frame >= 1) {
            Surface *target = nullptr, *image = nullptr;
            D3DSURFACE_DESC desc = {};
            D3DLOCKED_RECT locked = {};
            ok = SUCCEEDED(d->GetRenderTarget(&target)) && target && SUCCEEDED(d->GetDesc(target, &desc)) &&
                 (desc.Format == D3DFMT_X8R8G8B8 || desc.Format == D3DFMT_A8R8G8B8) &&
                 SUCCEEDED(d->CreateImageSurface(desc.Width, desc.Height, desc.Format, &image)) && image &&
                 SUCCEEDED(d->CopyRects(target, nullptr, 0, image, nullptr)) &&
                 SUCCEEDED(d->LockRect(image, &locked, nullptr, D3DLOCK_READONLY));
            if (ok) {
                int red = 0, green = 0, black = 0;
                for (UINT y = 0; y < desc.Height; ++y) {
                    for (UINT x = 0; x < desc.Width; ++x) {
                        const uint8_t *px = static_cast<const uint8_t *>(locked.pBits) + y * locked.Pitch + x * 4;
                        if (px[2] > 200 && px[1] < 50)
                            ++red;
                        else if (px[1] > 200 && px[2] < 50)
                            ++green;
                        else
                            ++black;
                    }
                }
                out->pixels = static_cast<int>(desc.Width * desc.Height);
                if (frame == 1) {
                    out->red = red;
                    out->green = green;
                    out->black = black;
                } else {
                    out->plainRed = red;
                }
                d->UnlockRect(image);
            }
            if (image)
                d->Release(image);
            if (target)
                d->Release(target);
        }
        if (frame == 0)
            RequestFrameCapture();
        d->Present();
        if (frame == 1)
            out->capture = LastFrameCapture();
    }
    d->ReleaseDevice();
    d->Close();
    return ok;
}

// (LS3DF.ini WaterFrameBlend.) Pre-transformed quads drawn as animated water, the second frame captured: over the
// lower half, a frame of red whose next is blue, a quarter of the way there (its colour, as read back); over the upper
// half, point-sampled, a white square on black (texels 4 - 7 of 16) whose next frame has it a texel further right
// and down, half way there: it glides, a sharp square half a texel on (not two squares fading).
struct S_waterFrameCheck {
    int red = -1, green = -1, blue = -1;    // the lower half's middle pixel's
    int uneven = -1;                        // pixels of the lower half more than 2 from it in any channel
    int glide[4] = {-1, -1, -1, -1};        // the upper half's brightness across the square's row: at texels 4.3, 4.8,
                                            // 8.3, 8.8 (black, white, white, black when it glides)
    std::string capture;
};
bool WaterFrameCheck(Device *d, HWND window, S_waterFrameCheck *out)
{
    if (!d->Open())
        return false;
    D3DDISPLAYMODE mode = {};
    d->GetAdapterDisplayMode(0, &mode);
    D3DPRESENT_PARAMETERS p = {};
    p.BackBufferWidth = 256;
    p.BackBufferHeight = 192;
    p.BackBufferFormat = mode.Format;
    p.BackBufferCount = 1;
    p.SwapEffect = D3DSWAPEFFECT_DISCARD;
    p.hDeviceWindow = window;
    p.Windowed = TRUE;
    p.EnableAutoDepthStencil = TRUE;
    p.AutoDepthStencilFormat = D3DFMT_D16;
    if (FAILED(d->CreateDevice(0, D3DDEVTYPE_HAL, window, D3DCREATE_SOFTWARE_VERTEXPROCESSING | D3DCREATE_MULTITHREADED, &p))) {
        d->Close();
        return false;
    }
    const auto solid = [&](DWORD colour) {
        Texture *t = nullptr;
        d->CreateTexture(4, 4, 1, 0, D3DFMT_A8R8G8B8, D3DPOOL_MANAGED, &t);
        Surface *s = nullptr;
        if (t)
            d->GetSurfaceLevel(t, 0, &s);
        D3DLOCKED_RECT r;
        if (s && SUCCEEDED(d->LockRect(s, &r, nullptr, 0))) {
            for (UINT y = 0; y < 4; ++y)
                for (UINT x = 0; x < 4; ++x)
                    reinterpret_cast<DWORD *>(static_cast<BYTE *>(r.pBits) + y * r.Pitch)[x] = colour;
            d->UnlockRect(s);
        }
        if (s)
            d->Release(s);
        return t;
    };
    Texture *red = solid(0xffff0000), *blue = solid(0xff0000ff);
    const auto square = [&](UINT at) {
        Texture *t = nullptr;
        d->CreateTexture(16, 16, 1, 0, D3DFMT_A8R8G8B8, D3DPOOL_MANAGED, &t);
        Surface *s = nullptr;
        if (t)
            d->GetSurfaceLevel(t, 0, &s);
        D3DLOCKED_RECT r;
        if (s && SUCCEEDED(d->LockRect(s, &r, nullptr, 0))) {
            for (UINT y = 0; y < 16; ++y)
                for (UINT x = 0; x < 16; ++x)
                    reinterpret_cast<DWORD *>(static_cast<BYTE *>(r.pBits) + y * r.Pitch)[x] =
                        x >= at && x < at + 4 && y >= at && y < at + 4 ? 0xffffffffu : 0xff000000u;
            d->UnlockRect(s);
        }
        if (s)
            d->Release(s);
        return t;
    };
    Texture *before = square(4), *after = square(5);
    struct V {
        float x, y, z, rhw;
        float u, v;
    };
    const float xs[6] = {-1, 257, -1, -1, 257, 257}, ys[6] = {0, 0, 1, 1, 0, 1};
    V lower[6], upper[6];
    for (int i = 0; i < 6; ++i) {
        const float u = xs[i] < 0 ? 0.0f : 1.0f, v = ys[i];
        lower[i] = {xs[i], 96 + ys[i] * 97, 0.5f, 1.0f, u, v};
        upper[i] = {xs[i], ys[i] * 96, 0.5f, 1.0f, u, v};
    }
    bool ok = red && blue && before && after;
    for (int frame = 0; frame < 2 && ok; ++frame) {
        d->SetVertexShader(D3DFVF_XYZRHW | D3DFVF_TEX1);
        d->SetRenderState(D3DRS_LIGHTING, FALSE);
        d->SetRenderState(D3DRS_CULLMODE, D3DCULL_NONE);
        d->SetRenderState(D3DRS_ZENABLE, TRUE);
        d->SetRenderState(D3DRS_ZWRITEENABLE, TRUE);
        d->SetRenderState(D3DRS_ALPHABLENDENABLE, FALSE);
        d->SetTexture(0, red);
        d->SetTextureStageState(0, D3DTSS_COLOROP, D3DTOP_SELECTARG1);
        d->SetTextureStageState(0, D3DTSS_COLORARG1, D3DTA_TEXTURE);
        d->SetTextureStageState(0, D3DTSS_ALPHAOP, D3DTOP_SELECTARG1);
        d->SetTextureStageState(0, D3DTSS_ALPHAARG1, D3DTA_TEXTURE);
        d->SetTextureStageState(1, D3DTSS_COLOROP, D3DTOP_DISABLE);
        d->Clear(0, nullptr, D3DCLEAR_TARGET | D3DCLEAR_ZBUFFER, 0xff000000, 1.0f, 0);
        d->BeginScene();
        d->MarkWaterFrame(red, blue, 0.25f);
        d->MarkWater(true);
        d->DrawPrimitiveUP(D3DPT_TRIANGLELIST, 2, lower, sizeof(V));
        d->MarkWater(false);
        d->SetTexture(0, before);
        d->SetTextureStageState(0, D3DTSS_MAGFILTER, D3DTEXF_POINT);
        d->SetTextureStageState(0, D3DTSS_MINFILTER, D3DTEXF_POINT);
        d->MarkWaterFrame(before, after, 0.5f);
        d->MarkWater(true);
        d->DrawPrimitiveUP(D3DPT_TRIANGLELIST, 2, upper, sizeof(V));
        d->MarkWater(false);
        d->SetTextureStageState(0, D3DTSS_MAGFILTER, D3DTEXF_LINEAR);
        d->SetTextureStageState(0, D3DTSS_MINFILTER, D3DTEXF_LINEAR);
        d->EndScene();
        d->SetTexture(0, nullptr);
        if (frame == 1) {
            Surface *target = nullptr, *image = nullptr;
            D3DSURFACE_DESC desc = {};
            D3DLOCKED_RECT locked = {};
            ok = SUCCEEDED(d->GetRenderTarget(&target)) && target && SUCCEEDED(d->GetDesc(target, &desc)) &&
                 (desc.Format == D3DFMT_X8R8G8B8 || desc.Format == D3DFMT_A8R8G8B8) &&
                 SUCCEEDED(d->CreateImageSurface(desc.Width, desc.Height, desc.Format, &image)) && image &&
                 SUCCEEDED(d->CopyRects(target, nullptr, 0, image, nullptr)) &&
                 SUCCEEDED(d->LockRect(image, &locked, nullptr, D3DLOCK_READONLY));
            if (ok) {
                const auto at = [&](UINT x, UINT y) { return static_cast<const uint8_t *>(locked.pBits) + y * locked.Pitch + x * 4; };
                const uint8_t *middle = at(desc.Width / 2, desc.Height * 3 / 4);
                out->red = middle[2], out->green = middle[1], out->blue = middle[0];
                // (The square's row: texel 6.5 of the upper half's 96 pixels.)
                const UINT xs4[4] = {68, 76, 132, 140};
                for (int k = 0; k < 4; ++k)
                    out->glide[k] = at(xs4[k], 39)[1];
                int uneven = 0;
                for (UINT y = desc.Height / 2 + 1; y < desc.Height; ++y)
                    for (UINT x = 0; x < desc.Width; ++x)
                        for (int k = 0; k < 3; ++k)
                            if (std::abs(at(x, y)[k] - middle[k]) > 2) {
                                ++uneven;
                                break;
                            }
                out->uneven = uneven;
                d->UnlockRect(image);
            }
            if (image)
                d->Release(image);
            if (target)
                d->Release(target);
        }
        if (frame == 0)
            RequestFrameCapture();
        d->Present();
        if (frame == 1)
            out->capture = LastFrameCapture();
    }
    for (Texture *t : {red, blue, before, after})
        if (t)
            d->Release(t);
    d->ReleaseDevice();
    d->Close();
    return ok;
}

// A scene drawn through `d` on `window` for two frames, the second captured: what the recorder must
// carry over from before the capture (states, a write-only vertex buffer, a default-pool texture
// filled by UpdateTexture, lights, fog) and what changes during it (a buffer and a texture written
// mid-frame, user-memory draws). The capture's path (empty: none).
// What the display shows of a flat frame, in the middle and in a corner, through ramps.
bool GammaOnDisplay(Device *d, HWND window)
{
    SetWindowPos(window, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_SHOWWINDOW);
    SetForegroundWindow(window);
    const auto shown = [&](D3DCOLOR colour, POINT at) {
        for (int i = 0; i < 12; ++i) {
            d->Clear(0, nullptr, D3DCLEAR_TARGET, colour, 1.0f, 0);
            d->Present();
            Sleep(16);
        }
        HDC screen = GetDC(nullptr);
        const COLORREF pixel = GetPixel(screen, at.x, at.y);
        ReleaseDC(nullptr, screen);
        return pixel;
    };
    const POINT middle = {GetSystemMetrics(SM_CXSCREEN) / 2, GetSystemMetrics(SM_CYSCREEN) / 2};
    const POINT corner = {0, 0};
    D3DGAMMARAMP identity, inverted;
    d->GetGammaRamp(&identity);
    for (int i = 0; i < 256; ++i) {
        inverted.red[i] = static_cast<WORD>((255 - i) * 257);
        inverted.green[i] = static_cast<WORD>(i * 257 / 2);
        inverted.blue[i] = static_cast<WORD>(255 * 257);
    }
    const COLORREF plain = shown(0xff204060, middle);
    d->SetGammaRamp(D3DSGR_NO_CALIBRATION, &inverted);
    const COLORREF through = shown(0xff204060, middle);
    const COLORREF bars = GetSystemMetrics(SM_CXSCREEN) * 3 != GetSystemMetrics(SM_CYSCREEN) * 4 ? shown(0xff204060, corner) : RGB(0, 0, 0);
    d->SetGammaRamp(D3DSGR_NO_CALIBRATION, &identity);
    const COLORREF back = shown(0xff204060, middle);
    const auto isNear = [](COLORREF c, int r, int g, int b) {
        return std::abs(GetRValue(c) - r) <= 1 && std::abs(GetGValue(c) - g) <= 1 && std::abs(GetBValue(c) - b) <= 1;
    };
    const bool ok = isNear(plain, 0x20, 0x40, 0x60) && isNear(through, 0xdf, 0x20, 0xff) && isNear(bars, 0, 0, 0) && isNear(back, 0x20, 0x40, 0x60);
    std::printf("self-test: on the display: %06lx, through a ramp %06lx, its bars %06lx, back %06lx (as BGR)%s\n",
                static_cast<unsigned long>(plain), static_cast<unsigned long>(through), static_cast<unsigned long>(bars),
                static_cast<unsigned long>(back), ok ? "" : "  FAIL");
    return ok;
}

int g_anisotropy = 0;

std::string SelfTestCapture(Device *d, HWND window, bool fullscreen)
{
    if (!d->Open())
        return "";
    D3DDISPLAYMODE mode = {};
    d->GetAdapterDisplayMode(0, &mode);
    D3DPRESENT_PARAMETERS p = {};
    p.BackBufferWidth = 256;
    p.BackBufferHeight = 192;
    p.BackBufferFormat = mode.Format;
    p.BackBufferCount = 1;
    p.SwapEffect = D3DSWAPEFFECT_DISCARD;
    p.hDeviceWindow = window;
    p.Windowed = fullscreen ? FALSE : TRUE;
    if (fullscreen)
        ShowWindow(window, SW_SHOW);
    p.EnableAutoDepthStencil = TRUE;
    p.AutoDepthStencilFormat = D3DFMT_D16;
    if (FAILED(d->CreateDevice(0, D3DDEVTYPE_HAL, window, D3DCREATE_MIXED_VERTEXPROCESSING | D3DCREATE_MULTITHREADED,
                               &p)) &&
        FAILED(d->CreateDevice(0, D3DDEVTYPE_HAL, window,
                               D3DCREATE_SOFTWARE_VERTEXPROCESSING | D3DCREATE_MULTITHREADED, &p)))
        return "";
    {
        // A device starts with an identity ramp of 16-bit values, so IGraph does not take it for 8-bit.
        D3DGAMMARAMP ramp;
        d->GetGammaRamp(&ramp);
        if (ramp.red[255] != 0xffff || ramp.green[128] != 128 * 257 || ramp.blue[1] != 257) {
            std::printf("self-test: the first gamma ramp: red 255 %u, green 128 %u, blue 1 %u  FAIL\n", ramp.red[255], ramp.green[128], ramp.blue[1]);
            if (fullscreen)
                return "";
        }
    }
    if (fullscreen) {
        // The window covers the display, the picture in it the back buffer's shape.
        RECT r = {};
        GetClientRect(window, &r);
        const int w = GetSystemMetrics(SM_CXSCREEN), h = GetSystemMetrics(SM_CYSCREEN);
        std::printf("self-test: full screen: window %ldx%ld, display %dx%d%s\n", r.right, r.bottom, w, h,
                    r.right == w && r.bottom == h ? "" : "  FAIL");
        if (r.right != w || r.bottom != h)
            return "";
        for (const auto &c : {std::array<int, 8>{1600, 1200, 1600, 1200, 0, 0, 1600, 1200},
                              std::array<int, 8>{1920, 1080, 1600, 1200, 240, 0, 1440, 1080},
                              std::array<int, 8>{1000, 1000, 1600, 800, 0, 250, 1000, 500}}) {
            const fixed::S_rectangle a = fixed::PictureRectangle(c[0], c[1], static_cast<UINT>(c[2]), static_cast<UINT>(c[3]));
            if (a.x != c[4] || a.y != c[5] || a.w != c[6] || a.h != c[7]) {
                std::printf("self-test: the picture in %dx%d: %d,%d %dx%d  FAIL\n", c[0], c[1], a.x, a.y, a.w, a.h);
                return "";
            }
        }
    }

    // A managed checker texture with its mip levels.
    Texture *checker = nullptr;
    d->CreateTexture(64, 64, 0, 0, D3DFMT_A8R8G8B8, D3DPOOL_MANAGED, &checker);
    for (DWORD level = 0; level < d->GetLevelCount(checker); ++level) {
        Surface *s = nullptr;
        d->GetSurfaceLevel(checker, level, &s);
        D3DSURFACE_DESC desc;
        d->GetDesc(s, &desc);
        D3DLOCKED_RECT r;
        d->LockRect(s, &r, nullptr, 0);
        for (UINT y = 0; y < desc.Height; ++y)
            for (UINT x = 0; x < desc.Width; ++x)
                reinterpret_cast<DWORD *>(static_cast<BYTE *>(r.pBits) + y * r.Pitch)[x] =
                    ((x / 8 + y / 8) & 1) ? 0xffe0c040u : 0x80304080u + level * 0x101010u;
        d->UnlockRect(s);
        d->Release(s);
    }
    // A default-pool texture filled from system memory.
    Texture *stage = nullptr, *streamed = nullptr;
    d->CreateTexture(32, 32, 1, 0, D3DFMT_R5G6B5, D3DPOOL_SYSTEMMEM, &stage);
    d->CreateTexture(32, 32, 1, 0, D3DFMT_R5G6B5, D3DPOOL_DEFAULT, &streamed);
    {
        Surface *s = nullptr;
        d->GetSurfaceLevel(stage, 0, &s);
        D3DLOCKED_RECT r;
        d->LockRect(s, &r, nullptr, 0);
        for (UINT y = 0; y < 32; ++y)
            for (UINT x = 0; x < 32; ++x)
                reinterpret_cast<WORD *>(static_cast<BYTE *>(r.pBits) + y * r.Pitch)[x] =
                    static_cast<WORD>((x << 11) | (y << 6) | ((x ^ y) & 31));
        d->UnlockRect(s);
        d->Release(s);
        d->UpdateTexture(stage, streamed);
    }
    // A write-only vertex buffer and an index buffer: a lit, textured grid.
    const int n = 8;
    VertexBuffer *vb = nullptr;
    IndexBuffer *ib = nullptr;
    d->CreateVertexBuffer((n + 1) * (n + 1) * sizeof(S_litVertex), D3DUSAGE_WRITEONLY, 0x112, D3DPOOL_DEFAULT, &vb);
    d->CreateIndexBuffer(n * n * 6 * 2, D3DUSAGE_WRITEONLY, D3DFMT_INDEX16, D3DPOOL_DEFAULT, &ib);
    auto fillGrid = [&](float bend) {
        BYTE *data = nullptr;
        d->Lock(vb, 0, 0, &data, 0);
        auto *v = reinterpret_cast<S_litVertex *>(data);
        for (int y = 0; y <= n; ++y)
            for (int x = 0; x <= n; ++x) {
                const float fx = x / float(n) - 0.5f, fy = y / float(n) - 0.5f;
                *v++ = {fx * 3, fy * 3, bend * (fx * fx + fy * fy), -fx * bend, -fy * bend, -1, x / 2.0f, y / 2.0f};
            }
        d->Unlock(vb);
    };
    fillGrid(1.0f);
    BYTE *data = nullptr;
    d->Lock(ib, 0, 0, &data, 0);
    auto *index = reinterpret_cast<WORD *>(data);
    for (int y = 0; y < n; ++y)
        for (int x = 0; x < n; ++x) {
            const WORD a = static_cast<WORD>(y * (n + 1) + x), b = static_cast<WORD>(a + 1),
                       c = static_cast<WORD>(a + n + 1), e = static_cast<WORD>(c + 1);
            *index++ = a;
            *index++ = c;
            *index++ = b;
            *index++ = b;
            *index++ = c;
            *index++ = e;
        }
    d->Unlock(ib);

    // States set before the captured frame.
    D3DMATRIX world = {};
    world.m[0][0] = world.m[1][1] = world.m[2][2] = world.m[3][3] = 1;
    world.m[3][2] = 4;
    D3DMATRIX view = {};
    view.m[0][0] = view.m[1][1] = view.m[2][2] = view.m[3][3] = 1;
    D3DMATRIX projection = {};
    projection.m[0][0] = 1.5f;
    projection.m[1][1] = 2.0f;
    projection.m[2][2] = 1.01f;
    projection.m[2][3] = 1;
    projection.m[3][2] = -0.101f;
    d->SetTransform(D3DTS_WORLD, &world);
    d->SetTransform(D3DTS_VIEW, &view);
    d->SetTransform(D3DTS_PROJECTION, &projection);
    D3DMATERIAL8 material = {};
    material.Diffuse = {1, 1, 1, 1};
    material.Ambient = {0.3f, 0.3f, 0.3f, 1};
    d->SetMaterial(&material);
    D3DLIGHT8 light = {};
    light.Type = D3DLIGHT_DIRECTIONAL;
    light.Diffuse = {1.0f, 0.9f, 0.7f, 1};
    light.Direction = {0.4f, -0.5f, 1};
    d->SetLight(0, &light);
    d->LightEnable(0, TRUE);
    d->SetRenderState(D3DRS_LIGHTING, TRUE);
    d->SetRenderState(D3DRS_AMBIENT, 0xff202020);
    d->SetRenderState(D3DRS_FOGENABLE, TRUE);
    d->SetRenderState(D3DRS_FOGCOLOR, 0xff406080);
    d->SetRenderState(D3DRS_FOGTABLEMODE, D3DFOG_LINEAR);
    d->SetRenderState(D3DRS_FOGSTART, FloatBits(3.5f));
    d->SetRenderState(D3DRS_FOGEND, FloatBits(6.0f));
    d->SetTextureStageState(0, D3DTSS_MINFILTER, D3DTEXF_LINEAR);
    d->SetTextureStageState(0, D3DTSS_MAGFILTER, D3DTEXF_LINEAR);
    d->SetTextureStageState(0, D3DTSS_MIPFILTER, D3DTEXF_LINEAR);
    d->SetTextureStageState(0, D3DTSS_COLOROP, D3DTOP_MODULATE);
    d->SetTexture(0, checker);
    d->SetStreamSource(0, vb, sizeof(S_litVertex));
    d->SetIndices(ib, 0);
    d->SetVertexShader(0x112);
    if (g_anisotropy) {
        for (DWORD stage = 0; stage < 3; ++stage) {
            d->SetTextureStageState(stage, D3DTSS_MAXANISOTROPY, static_cast<DWORD>(g_anisotropy));
            d->SetTextureStageState(stage, D3DTSS_MINFILTER, D3DTEXF_ANISOTROPIC);
            d->SetTextureStageState(stage, D3DTSS_MIPFILTER, D3DTEXF_POINT);
        }
    }

    for (int frame = 0; frame < 2; ++frame) {
        d->Clear(0, nullptr, D3DCLEAR_TARGET | D3DCLEAR_ZBUFFER, 0xff101828, 1.0f, 0);
        d->BeginScene();
        // The draws from user memory below leave stream 0 and the indices unset: a draw now draws
        // nothing (Direct3D refuses it), and the capture must say so.
        if (frame == 1) {
            D3DMATRIX left = world;
            left.m[3][0] = -1.5f;
            d->SetTransform(D3DTS_WORLD, &left);
            d->DrawIndexedPrimitive(D3DPT_TRIANGLELIST, 0, (n + 1) * (n + 1), 0, n * n * 2);
            d->SetTransform(D3DTS_WORLD, &world);
        }
        d->SetStreamSource(0, vb, sizeof(S_litVertex));
        d->SetIndices(ib, 0);
        d->DrawIndexedPrimitive(D3DPT_TRIANGLELIST, 0, (n + 1) * (n + 1), 0, n * n * 2);
        if (frame == 1) {
            // Mid-frame: the grid re-bent and texel rows rewritten, then drawn again, moved.
            fillGrid(-1.5f);
            Surface *s = nullptr;
            d->GetSurfaceLevel(checker, 0, &s);
            RECT rows = {0, 20, 64, 28};
            D3DLOCKED_RECT r;
            d->LockRect(s, &r, &rows, 0);
            for (UINT y = 0; y < 8; ++y)
                for (UINT x = 0; x < 64; ++x)
                    reinterpret_cast<DWORD *>(static_cast<BYTE *>(r.pBits) + y * r.Pitch)[x] = 0xff20ff20u;
            d->UnlockRect(s);
            d->Release(s);
            D3DMATRIX moved = world;
            moved.m[3][0] = 1.2f;
            moved.m[3][2] = 5.0f;
            d->SetTransform(D3DTS_WORLD, &moved);
            d->SetTextureStageState(0, D3DTSS_MIPFILTER, D3DTEXF_NONE);   // (level 0, rewritten, shows)
            d->DrawIndexedPrimitive(D3DPT_TRIANGLELIST, 0, (n + 1) * (n + 1), 0, n * n * 2);
            d->SetTextureStageState(0, D3DTSS_MIPFILTER, g_anisotropy ? D3DTEXF_POINT : D3DTEXF_LINEAR);
            d->SetTransform(D3DTS_WORLD, &world);
        }
        // Pre-transformed, blended quads from user memory: the streamed texture, then plain colour.
        d->SetRenderState(D3DRS_LIGHTING, FALSE);
        d->SetRenderState(D3DRS_FOGENABLE, FALSE);
        d->SetRenderState(D3DRS_ALPHABLENDENABLE, TRUE);
        d->SetRenderState(D3DRS_SRCBLEND, D3DBLEND_SRCALPHA);
        d->SetRenderState(D3DRS_DESTBLEND, D3DBLEND_INVSRCALPHA);
        d->SetTexture(0, streamed);
        d->SetVertexShader(0x144);
        const S_screenVertex quad[4] = {{10, 10, 0.1f, 1, 0xc0ffffff}, {90, 10, 0.1f, 1, 0xc0ffffff},
                                        {10, 70, 0.1f, 1, 0xc0ffffff}, {90, 70, 0.1f, 1, 0xc0ffffff}};
        const S_texturedScreen textured[4] = {{quad[0], 0, 0}, {quad[1], 1, 0}, {quad[2], 0, 1}, {quad[3], 1, 1}};
        d->DrawPrimitiveUP(D3DPT_TRIANGLESTRIP, 2, textured, sizeof textured[0]);
        d->SetTexture(0, nullptr);
        d->SetVertexShader(0x44);
        const S_screenVertex bar[3] = {{150, 20, 0.2f, 1, 0x80ff4040}, {240, 60, 0.2f, 1, 0x8040ff40},
                                       {170, 120, 0.2f, 1, 0x804040ff}};
        const WORD order[3] = {0, 1, 2};
        d->DrawIndexedPrimitiveUP(D3DPT_TRIANGLELIST, 0, 3, 1, order, D3DFMT_INDEX16, bar, sizeof bar[0]);
        // Back to the grid's states.
        d->SetRenderState(D3DRS_ALPHABLENDENABLE, FALSE);
        d->SetRenderState(D3DRS_LIGHTING, TRUE);
        d->SetRenderState(D3DRS_FOGENABLE, TRUE);
        d->SetTexture(0, checker);
        d->SetVertexShader(0x112);
        d->EndScene();
        if (frame == 0)
            RequestFrameCapture();
        d->Present();
    }
    std::string path = LastFrameCapture();
    if (fullscreen && !GammaOnDisplay(d, window))
        path.clear();
    d->SetTexture(0, nullptr);
    d->SetStreamSource(0, nullptr, 0);
    d->SetIndices(nullptr, 0);
    d->Release(vb);
    d->Release(ib);
    d->Release(checker);
    d->Release(streamed);
    d->Release(stage);
    d->ReleaseDevice();
    d->Close();
    return path;
}

}  // namespace

int main(int argc, char **argv)
{
    std::setvbuf(stdout, nullptr, _IONBF, 0);
    uint32_t tolerance = 0;
    std::vector<std::string> captures;
    bool selfTest = false;
    std::string d3d8Path, backend = "d3d8", driver, live = "d3d8";
    bool debug = false;
    double minPsnr = 0;
    int repeat = 0;
    const char *presentMode = "";
    bool show = false;
    double workMs = 0;
    int limitMs = 0;
    const char *sdlWindow = nullptr;
    bool noVsync = false, fullscreen = false;             // (the SDL_GPU backend: the least it must reach; 0: report only)
    int msaa = 0;
    bool alphaCoverage = false, gamma = false, occlusion = false, bicubic = false, soft = false, perPixel = false, sun = false;
    bool water = false, waterMotion = false, waterGlint = false, waterFrameBlend = false, lodFades = false;
    int renderScale = 0, sharpening = 0;
    bool bloom = false, tone = false;
    int bloomStrength = 25, bloomThreshold = 60, toneStrength = 50;
    int occlusionStrength = 75, occlusionRadius = 60, softDistance = 100, waterStrength = 80, shorelineDistance = 60;
    for (int i = 1; i < argc; ++i) {
        if (!std::strcmp(argv[i], "--selftest"))
            selfTest = true;
        else if (!std::strcmp(argv[i], "--tolerance") && i + 1 < argc)
            tolerance = static_cast<uint32_t>(std::atoi(argv[++i]));
        else if (!std::strcmp(argv[i], "--d3d8") && i + 1 < argc)
            d3d8Path = argv[++i];
        else if (!std::strcmp(argv[i], "--backend") && i + 1 < argc)
            backend = argv[++i];
        else if (!std::strcmp(argv[i], "--driver") && i + 1 < argc)
            driver = argv[++i];
        else if (!std::strcmp(argv[i], "--debug"))
            debug = true;
        else if (!std::strcmp(argv[i], "--live") && i + 1 < argc)
            live = argv[++i];
        else if (!std::strcmp(argv[i], "--min-psnr") && i + 1 < argc)
            minPsnr = std::atof(argv[++i]);
        else if (!std::strcmp(argv[i], "--repeat") && i + 1 < argc)
            repeat = std::atoi(argv[++i]);
        else if (!std::strcmp(argv[i], "--no-vsync"))
            noVsync = true;
        else if (!std::strcmp(argv[i], "--fullscreen"))
            fullscreen = true;
        else if (!std::strcmp(argv[i], "--present") && i + 1 < argc)
            presentMode = argv[++i];
        else if (!std::strcmp(argv[i], "--show"))
            show = true;
        else if (!std::strcmp(argv[i], "--work") && i + 1 < argc)
            workMs = std::atof(argv[++i]);
        else if (!std::strcmp(argv[i], "--limit") && i + 1 < argc)
            limitMs = std::atoi(argv[++i]);
        else if (!std::strcmp(argv[i], "--sdl-window") && i + 1 < argc)
            sdlWindow = argv[++i];
        else if (!std::strcmp(argv[i], "--msaa") && i + 1 < argc)
            msaa = std::atoi(argv[++i]);
        else if (!std::strcmp(argv[i], "--alpha-coverage"))
            alphaCoverage = true;
        else if (!std::strcmp(argv[i], "--gamma"))
            gamma = true;
        else if (!std::strcmp(argv[i], "--ao"))
            occlusion = true;
        else if (!std::strcmp(argv[i], "--bicubic"))
            bicubic = true;
        else if (!std::strcmp(argv[i], "--soft"))
            soft = true;
        else if (!std::strcmp(argv[i], "--per-pixel"))
            perPixel = true;
        else if (!std::strcmp(argv[i], "--sun-shadows"))
            sun = true;
        else if (!std::strcmp(argv[i], "--lod-fades"))
            lodFades = true;
        else if (!std::strcmp(argv[i], "--render-scale") && i + 1 < argc)
            renderScale = std::atoi(argv[++i]);
        else if (!std::strcmp(argv[i], "--sharpening") && i + 1 < argc)
            sharpening = std::atoi(argv[++i]);
        else if (!std::strcmp(argv[i], "--bloom"))
            bloom = true;
        else if (!std::strcmp(argv[i], "--bloom-strength") && i + 1 < argc)
            bloomStrength = std::atoi(argv[++i]);
        else if (!std::strcmp(argv[i], "--bloom-threshold") && i + 1 < argc)
            bloomThreshold = std::atoi(argv[++i]);
        else if (!std::strcmp(argv[i], "--tone"))
            tone = true;
        else if (!std::strcmp(argv[i], "--tone-strength") && i + 1 < argc)
            toneStrength = std::atoi(argv[++i]);
        else if (!std::strcmp(argv[i], "--water"))
            water = true;
        else if (!std::strcmp(argv[i], "--water-draw") && i + 1 < argc)
            replay::g_waterDraw = std::atoi(argv[++i]);
        else if (!std::strcmp(argv[i], "--water-motion"))
            waterMotion = true;
        else if (!std::strcmp(argv[i], "--water-glint"))
            waterGlint = true;
        else if (!std::strcmp(argv[i], "--water-frame-blend"))
            waterFrameBlend = true;
        else if (!std::strcmp(argv[i], "--water-frame") && i + 1 < argc)
            replay::g_waterFrameFraction = static_cast<float>(std::atof(argv[++i]));
        else if (!std::strcmp(argv[i], "--still-water") && i + 1 < argc) {
            replay::g_stillWaterForced = true;
            replay::g_stillWater.time = std::atoi(argv[++i]);
            float light[3] = {0.5f, -0.5f, 0.7f};
            if (i + 1 < argc && std::sscanf(argv[i + 1], "%f,%f,%f", &light[0], &light[1], &light[2]) == 3)
                ++i;
            const float length = std::sqrt(light[0] * light[0] + light[1] * light[1] + light[2] * light[2]);
            for (int k = 0; k < 3; ++k) {
                replay::g_stillWater.sun[k] = length > 0 ? light[k] / length : 0.0f;
                replay::g_stillWater.sunColor[k] = 1.0f;
            }
        }
        else if (!std::strcmp(argv[i], "--water-strength") && i + 1 < argc)
            waterStrength = std::atoi(argv[++i]);
        else if (!std::strcmp(argv[i], "--shoreline-distance") && i + 1 < argc)
            shorelineDistance = std::atoi(argv[++i]);
        else if (!std::strcmp(argv[i], "--soft-distance") && i + 1 < argc)
            softDistance = std::atoi(argv[++i]);
        else if (!std::strcmp(argv[i], "--ao-strength") && i + 1 < argc)
            occlusionStrength = std::atoi(argv[++i]);
        else if (!std::strcmp(argv[i], "--ao-radius") && i + 1 < argc)
            occlusionRadius = std::atoi(argv[++i]);
        else if (!std::strcmp(argv[i], "--anisotropy") && i + 1 < argc)
            g_anisotropy = std::atoi(argv[++i]);
        else
            captures.push_back(argv[i]);
    }
    if (msaa || alphaCoverage || occlusion || bicubic || soft || perPixel || sun || water || waterMotion || waterGlint ||
        waterFrameBlend || lodFades ||
        renderScale || sharpening || bloom || tone) {
        S_enhancements e = Enhancements();
        e.renderScale = renderScale ? renderScale : 100;
        e.sharpening = sharpening;
        e.bloom = bloom;
        e.bloomStrength = bloomStrength;
        e.bloomThreshold = bloomThreshold;
        e.toneCurve = tone;
        e.toneCurveStrength = toneStrength;
        e.lodFades = lodFades;
        e.waterReflections = e.waterShoreline = water;
        e.waterMotion = waterMotion;
        e.waterGlint = waterGlint;
        e.waterFrameBlend = waterFrameBlend;
        e.waterReflectionStrength = waterStrength;
        e.waterShorelineDistance = shorelineDistance;
        e.perPixelLighting = perPixel;
        e.sunShadows = sun;
        e.bicubicLightmaps = bicubic;
        e.softParticles = soft;
        e.softParticlesDistance = softDistance;
        e.msaa = msaa;
        e.alphaToCoverage = alphaCoverage;
        e.occlusion = occlusion;
        e.occlusionStrength = occlusionStrength;
        e.occlusionRadius = occlusionRadius;
        SetEnhancements(e);
    }
    const std::string tag = (msaa ? ".msaa" + std::to_string(msaa) + (alphaCoverage ? ".a2c" : "") : "") + (g_anisotropy ? ".aniso" : "") + (occlusion ? ".ao" : "") + (bicubic ? ".cubic" : "") + (soft ? ".soft" : "") + (perPixel ? ".ppl" : "") + (sun ? ".sun" : "") + (water ? ".water" : "") +
                            (waterMotion ? ".motion" : "") + (waterGlint ? ".glint" : "") + (waterFrameBlend ? ".frames" : "") +
                            (replay::g_stillWaterForced ? ".still" + std::to_string(replay::g_stillWater.time) : "") +
                            (renderScale ? ".scale" + std::to_string(renderScale) : "") + (sharpening ? ".sharp" + std::to_string(sharpening) : "") +
                            (bloom ? ".bloom" + std::to_string(bloomStrength) : "") + (tone ? ".tone" + std::to_string(toneStrength) : "");
    WNDCLASSA wc = {};
    wc.lpfnWndProc = DefWindowProcA;
    wc.hInstance = GetModuleHandleA(nullptr);
    wc.lpszClassName = "LS3DFReplay";
    RegisterClassA(&wc);
    if (selfTest) {
        HWND window = CreateWindowA("LS3DFReplay", "self-test", WS_POPUP, 0, 0, 256, 192, nullptr, nullptr,
                                    GetModuleHandleA(nullptr), nullptr);
        Device *direct = g_pGfx;
        if (live == "sdlgpu") {
            S_enhancements e = Enhancements();
            std::snprintf(e.sdlGpuDriver, sizeof e.sdlGpuDriver, "%s", driver.c_str());
            std::snprintf(e.presentMode, sizeof e.presentMode, "%s", presentMode);
            e.sdlGpuDebug = debug;
            SetEnhancements(e);
            g_pGfx = FrameRecorder(SdlGpuDevice());
            std::printf("self-test: drawn live on SDL_GPU\n");
        } else if (live == "opengl") {
            g_pGfx = FrameRecorder(OpenGlDevice());
            std::printf("self-test: drawn live on OpenGL\n");
        } else {
            g_pGfx = FrameRecorder(direct);
        }
        if (soft && (live == "sdlgpu" || live == "opengl")) {
            S_softCheck c;
            const bool drawn = SoftParticleCheck(g_pGfx, window, &c);
            // Marked: mostly the floor's 64 where the quad meets it (about 80 with a fade over 1 m), white high up.
            const bool ok = drawn && c.nearMarked < 160 && c.highMarked > 240 && c.nearPlain > 240 && c.highPlain > 240;
            std::printf("self-test: soft particles: by the floor %d (unmarked %d), high up %d (unmarked %d)%s\n", c.nearMarked,
                        c.nearPlain, c.highMarked, c.highPlain, ok ? "" : "  FAIL");
            if (!ok)
                return 1;
        }
        if (sun && (live == "sdlgpu" || live == "opengl")) {
            S_sunCheck c;
            const bool drawn = SunShadowCheck(g_pGfx, window, &c);
            // Under the caster 128 x (1 - 0.45): about 70, and as much under both (not 128 x 0.55 x 0.55: 39), and
            // under the cut out caster's opaque half; everywhere else 128.
            const auto within = [](int v, int want) { return v >= want - 3 && v <= want + 3; };
            bool ok = drawn && c.taken && within(c.under, 70) && within(c.away, 128) && within(c.otherBit, 128) &&
                      within(c.unmarked, 128) && c.both == c.under && c.cutOpaque == c.under && within(c.cutClear, 128);
            std::printf("self-test: sun shadows: under the caster %d (another caster's mark %d, unmarked %d, both casters' %d), away from it %d; "
                        "the cut out caster: opaque half %d, clear half %d%s%s\n",
                        c.under, c.otherBit, c.unmarked, c.both, c.away, c.cutOpaque, c.cutClear, c.taken ? "" : ", the caster not taken",
                        ok ? "" : "  FAIL");
            // Its capture replayed on the same backend: the same picture.
            replay::Capture capture;
            if (ok && (c.capture.empty() || !capture.Open(c.capture.c_str()))) {
                std::printf("self-test: sun shadows: no capture  FAIL\n");
                ok = false;
            } else if (ok) {
                replay::Replayer r(g_pGfx, window);
                const bool ran = r.Run(capture);
                const replay::S_difference d = ran && !r.reference.bgr.empty() ? replay::Compare(r.reference, r.picture, 0, nullptr)
                                                                             : replay::S_difference{};
                const bool same = ran && !r.reference.bgr.empty() && d.pixelsOver == 0;
                std::printf("self-test: sun shadows: the capture replayed: %s, %llu pixels apart (largest %u)%s\n", ran ? "drawn" : r.error.c_str(),
                            static_cast<unsigned long long>(d.pixelsOver), d.maxChannel, same ? "" : "  FAIL");
                ok = same;
            }
            if (!ok)
                return 1;
        }
        if (water && (live == "sdlgpu" || live == "opengl")) {
            S_waterCheck c;
            const bool drawn = WaterCheck(g_pGfx, window, &c);
            // The wall's red (192) in the reflection at about a quarter, over the water's 32; the shore's blue nearer the
            // floor's 64 than half way to the water's 128 (96).
            bool ok = drawn && c.wallMarked >= c.wallPlain + 20 && c.shoreMarked <= c.shorePlain - 10;
            std::printf("self-test: water: the wall's reflection, red %d (unmarked %d); the shore, blue %d (unmarked %d)%s\n",
                        c.wallMarked, c.wallPlain, c.shoreMarked, c.shorePlain, ok ? "" : "  FAIL");
            replay::Capture capture;
            if (ok && (c.capture.empty() || !capture.Open(c.capture.c_str()))) {
                std::printf("self-test: water: no capture  FAIL\n");
                ok = false;
            } else if (ok) {
                replay::Replayer r(g_pGfx, window);
                const bool ran = r.Run(capture);
                const replay::S_difference d = ran && !r.reference.bgr.empty() ? replay::Compare(r.reference, r.picture, 0, nullptr)
                                                                             : replay::S_difference{};
                const bool same = ran && !r.reference.bgr.empty() && d.pixelsOver == 0;
                std::printf("self-test: water: the capture replayed: %s, %llu pixels apart (largest %u)%s\n", ran ? "drawn" : r.error.c_str(),
                            static_cast<unsigned long long>(d.pixelsOver), d.maxChannel, same ? "" : "  FAIL");
                ok = same;
            }
            if (!ok)
                return 1;
        }
        if (bloom && tone && (live == "sdlgpu" || live == "opengl")) {
            S_lookCheck c;
            const bool drawn = LookCheck(g_pGfx, window, &c);
            // The curve at half strength (k = 1): 64 to 61.0, 191 to 199.9.
            const auto about = [](int v, int want) { return v >= want - 1 && v <= want + 1; };
            const bool hud = c.bloom.hud == 192 && c.tone.hud == 192 && c.none.hud == 192 && c.both.hud == 192;
            bool ok = drawn && hud && c.bloom.beside >= 64 + 12 && about(c.bloom.away, 64) && about(c.tone.beside, 61) && about(c.tone.away, 61) &&
                      about(c.tone.light, 200) && c.none.beside == 64 && c.none.away == 64 && c.none.light == 191 &&
                      c.both.beside > c.tone.beside && about(c.both.away, 61);
            std::printf("self-test: bloom and tone curve: beside the white square %d with bloom, %d with the curve, %d without, %d with both; "
                        "away from it %d, %d, %d, %d; the light grey %d, %d, %d, %d; the HUD %d, %d, %d, %d%s\n",
                        c.bloom.beside, c.tone.beside, c.none.beside, c.both.beside, c.bloom.away, c.tone.away, c.none.away, c.both.away,
                        c.bloom.light, c.tone.light, c.none.light, c.both.light, c.bloom.hud, c.tone.hud, c.none.hud, c.both.hud,
                        ok ? "" : "  FAIL");
            replay::Capture capture;
            if (ok && (c.capture.empty() || !capture.Open(c.capture.c_str()))) {
                std::printf("self-test: bloom and tone curve: no capture  FAIL\n");
                ok = false;
            } else if (ok) {
                S_enhancements e = Enhancements();      // (the captured frame's strengths)
                e.bloomStrength = 100;
                e.toneCurveStrength = 50;
                SetEnhancements(e);
                replay::Replayer r(g_pGfx, window);
                const bool ran = r.Run(capture);
                const replay::S_difference d = ran && !r.reference.bgr.empty() ? replay::Compare(r.reference, r.picture, 0, nullptr)
                                                                             : replay::S_difference{};
                const bool same = ran && !r.reference.bgr.empty() && d.pixelsOver == 0;
                std::printf("self-test: bloom and tone curve: the capture replayed: %s, %llu pixels apart (largest %u)%s\n",
                            ran ? "drawn" : r.error.c_str(), static_cast<unsigned long long>(d.pixelsOver), d.maxChannel,
                            same ? "" : "  FAIL");
                ok = same;
            }
            if (!ok)
                return 1;
        }
        if (lodFades && (live == "sdlgpu" || live == "opengl")) {
            S_lodFadeCheck c;
            const bool drawn = LodFadeCheck(g_pGfx, window, &c);
            // The farther level's share: 19 of each 64 pixels (the pattern's places below 77 / 255); every pixel drawn.
            const int wantGreen = c.pixels / 64 * 19;
            bool ok = drawn && c.black == 0 && c.green == wantGreen && c.red == c.pixels - wantGreen && c.plainRed == c.pixels;
            std::printf("self-test: level-of-detail fades: nearer %d, farther %d (want %d), neither %d of %d; the whole range: %d%s\n",
                        c.red, c.green, wantGreen, c.black, c.pixels, c.plainRed, ok ? "" : "  FAIL");
            replay::Capture capture;
            if (ok && (c.capture.empty() || !capture.Open(c.capture.c_str()))) {
                std::printf("self-test: level-of-detail fades: no capture  FAIL\n");
                ok = false;
            } else if (ok) {
                replay::Replayer r(g_pGfx, window);
                const bool ran = r.Run(capture);
                const replay::S_difference d = ran && !r.reference.bgr.empty() ? replay::Compare(r.reference, r.picture, 0, nullptr)
                                                                             : replay::S_difference{};
                const bool same = ran && !r.reference.bgr.empty() && d.pixelsOver == 0;
                std::printf("self-test: level-of-detail fades: the capture replayed: %s, %llu pixels apart (largest %u)%s\n",
                            ran ? "drawn" : r.error.c_str(), static_cast<unsigned long long>(d.pixelsOver), d.maxChannel,
                            same ? "" : "  FAIL");
                ok = same;
            }
            if (!ok)
                return 1;
        }
        if (waterFrameBlend && (live == "sdlgpu" || live == "opengl")) {
            S_waterFrameCheck c;
            const bool drawn = WaterFrameCheck(g_pGfx, window, &c);
            // A quarter of the way from red to blue: 191, 0, 64.
            const bool glides = c.glide[0] < 30 && c.glide[1] > 225 && c.glide[2] > 225 && c.glide[3] < 30;
            bool ok = drawn && std::abs(c.red - 191) <= 2 && c.green <= 2 && std::abs(c.blue - 64) <= 2 && c.uneven == 0 && glides;
            std::printf("self-test: water frame blending: %d, %d, %d (want 191, 0, 64), %d pixels otherwise; the moving square "
                        "across: %d %d %d %d (want dark, white, white, dark)%s\n",
                        c.red, c.green, c.blue, c.uneven, c.glide[0], c.glide[1], c.glide[2], c.glide[3], ok ? "" : "  FAIL");
            replay::Capture capture;
            if (ok && (c.capture.empty() || !capture.Open(c.capture.c_str()))) {
                std::printf("self-test: water frame blending: no capture  FAIL\n");
                ok = false;
            } else if (ok) {
                replay::Replayer r(g_pGfx, window);
                const bool ran = r.Run(capture);
                const replay::S_difference d = ran && !r.reference.bgr.empty() ? replay::Compare(r.reference, r.picture, 0, nullptr)
                                                                             : replay::S_difference{};
                const bool same = ran && !r.reference.bgr.empty() && d.pixelsOver == 0;
                std::printf("self-test: water frame blending: the capture replayed: %s, %llu pixels apart (largest %u)%s\n",
                            ran ? "drawn" : r.error.c_str(), static_cast<unsigned long long>(d.pixelsOver), d.maxChannel,
                            same ? "" : "  FAIL");
                ok = same;
            }
            if (!ok)
                return 1;
        }
        const std::string path = SelfTestCapture(g_pGfx, window, fullscreen);
        g_pGfx = direct;
        DestroyWindow(window);
        if (path.empty()) {
            std::printf("self-test: no capture written\n");
            return 1;
        }
        std::printf("self-test: captured %s\n", path.c_str());
        captures.push_back(path);
    }
    if (captures.empty()) {
        std::printf("usage: test_render_replay <capture.ls3dframe> ... [--tolerance N] | --selftest\n");
        return 2;
    }

    // (Absolute paths: the current directory changes below.)
    for (std::string &path : captures) {
        char full[MAX_PATH];
        if (GetFullPathNameA(path.c_str(), MAX_PATH, full, nullptr))
            path = full;
    }
    // The game's d3d8.dll (the backend loads "d3d8.dll", which is then this one).
    if (d3d8Path.empty() && !selfTest) {
        std::string dir = captures[0];
        for (int up = 0; up < 2; ++up) {
            const size_t slash = dir.find_last_of("\\/");
            dir = slash == std::string::npos ? "." : dir.substr(0, slash);
        }
        const std::string candidate = dir + "\\d3d8.dll";
        if (GetFileAttributesA(candidate.c_str()) != INVALID_FILE_ATTRIBUTES)
            d3d8Path = candidate;
    }
    if (!d3d8Path.empty()) {
        // (Its own settings, a wrapper's, are found next to it.)
        const size_t slash = d3d8Path.find_last_of("\\/");
        if (slash != std::string::npos)
            SetCurrentDirectoryA(d3d8Path.substr(0, slash).c_str());
        if (!LoadLibraryA(d3d8Path.c_str())) {
            std::printf("cannot load %s\n", d3d8Path.c_str());
            return 2;
        }
        std::printf("drawing with %s\n", d3d8Path.c_str());
    } else {
        std::printf("drawing with Windows' d3d8.dll\n");
    }

    // The backend.
    Device *device = g_pGfx;
    const bool sdlGpu = backend == "sdlgpu", openGl = backend == "opengl";
    if (openGl) {
        S_enhancements e = Enhancements();
        e.sdlGpuDebug = debug;
        std::snprintf(e.presentMode, sizeof e.presentMode, "%s", presentMode);
        SetEnhancements(e);
        device = OpenGlDevice();
        std::printf("replaying on OpenGL\n");
    }
    if (sdlGpu) {
        S_enhancements e = Enhancements();
        std::snprintf(e.sdlGpuDriver, sizeof e.sdlGpuDriver, "%s", driver.c_str());
        e.sdlGpuDebug = debug;
        std::snprintf(e.presentMode, sizeof e.presentMode, "%s", presentMode);
        SetEnhancements(e);
        device = SdlGpuDevice();
        std::printf("replaying on SDL_GPU%s%s\n", driver.empty() ? "" : " / ", driver.c_str());
    }

    int failures = 0;
    for (const std::string &path : captures) {
        replay::Capture capture;
        if (!capture.Open(path.c_str())) {
            std::printf("%s: not a capture\n", path.c_str());
            ++failures;
            continue;
        }
        // A hidden window: Direct3D draws into the back buffer anyway.
        HWND window = CreateWindowA("LS3DFReplay", "replay", WS_POPUP, 0, 0, 64, 64, nullptr, nullptr,
                                    GetModuleHandleA(nullptr), nullptr);
        // SDL's own window, as the game's with [Platform] SDL3=1. The letters say what it has as the
        // game's has: t always on top, b borderless, x text input, p its events read each frame.
        if (sdlWindow) {
            using sdl3::api;
            if (!sdl3::StartGpu()) {
                std::printf("no SDL3\n");
                return 1;
            }
            const auto has = [&](char c) { return std::strchr(sdlWindow, c) != nullptr; };
            const SDL_WindowFlags flags = SDL_WINDOW_HIDDEN | (has('b') ? SDL_WINDOW_BORDERLESS : 0) | (has('t') ? SDL_WINDOW_ALWAYS_ON_TOP : 0) |
                                          (openGl ? SDL_WINDOW_OPENGL : 0);
            SDL_Window *w = api.SDL_CreateWindow("replay", GetSystemMetrics(SM_CXSCREEN), GetSystemMetrics(SM_CYSCREEN), flags);
            api.SDL_SetWindowPosition(w, 0, 0);
            DestroyWindow(window);
            window = static_cast<HWND>(api.SDL_GetPointerProperty(api.SDL_GetWindowProperties(w), SDL_PROP_WINDOW_WIN32_HWND_POINTER, nullptr));
            api.SDL_ShowWindow(w);
            if (has('x'))
                api.SDL_StartTextInput(w);
            sdl3::g_window = w;
        }
        replay::Replayer r(device, window);
        r.noVsync = noVsync;
        r.anisotropy = g_anisotropy;
        r.markLightmaps = bicubic;
        r.markParticles = soft;
        if (sdlWindow) {
            r.fullScreen = true;
            if (std::strchr(sdlWindow, 'p')) {
                r.pump = [] {
                    SDL_Event e;
                    while (sdl3::api.SDL_PollEvent(&e)) {
                    }
                };
            }
        } else if (show) {
            // The window over the display, as a full-screen game's.
            SetWindowPos(window, HWND_TOPMOST, 0, 0, GetSystemMetrics(SM_CXSCREEN), GetSystemMetrics(SM_CYSCREEN), SWP_SHOWWINDOW);
        }
        const bool ran = r.Run(capture);
        if (!ran) {
            std::printf("%s: %s\n", path.c_str(), r.error.c_str());
            ++failures;
        } else if (r.reference.bgr.empty()) {
            std::printf("%s: no picture of the game's in the capture\n", path.c_str());
            ++failures;
        } else if (r.reference.width != r.picture.width || r.reference.height != r.picture.height) {
            std::printf("%s: %ux%u drawn, the game's is %ux%u\n", path.c_str(), r.picture.width, r.picture.height,
                        r.reference.width, r.reference.height);
            ++failures;
        } else {
            replay::S_image diff;
            const replay::S_difference d = replay::Compare(r.reference, r.picture, tolerance, &diff);
            const bool ok = sdlGpu || openGl ? d.psnr >= minPsnr : d.pixelsOver == 0;
            std::printf("%s: %ux%u, %llu pixels over %u apart (largest %u), %.1f dB, %d device calls failed%s%s%s\n",
                        path.c_str(), r.picture.width, r.picture.height,
                        static_cast<unsigned long long>(d.pixelsOver), tolerance, d.maxChannel, d.psnr,
                        r.failedCalls, r.depthFallback ? " (another depth format: the driver lacks the game's)" : "",
                        soft ? (", " + std::to_string(r.particleDraws) + " particle draws").c_str() : "",
                        ok ? "" : "  FAIL");
            if (!ok)
                ++failures;
            replay::WritePng((path + tag + (openGl ? ".opengl.png" : sdlGpu ? ".sdlgpu.png" : ".d3d8.png")).c_str(), r.picture);
            replay::WritePng((path + ".game.png").c_str(), r.reference);
            replay::WritePng((path + tag + (openGl ? ".opengl.diff.png" : sdlGpu ? ".sdlgpu.diff.png" : ".diff.png")).c_str(), diff);
        }
        if (ran && repeat > 0) {
            if (gamma) {
                // (C_PlayerProfile::ApplyGamma's ramp at the option's middle: a step of 255.)
                D3DGAMMARAMP ramp;
                for (int i = 0; i < 256; ++i)
                    ramp.red[i] = ramp.green[i] = ramp.blue[i] = static_cast<WORD>(i * 255);
                device->SetGammaRamp(D3DSGR_NO_CALIBRATION, &ramp);
            }
            std::vector<double> gaps;
            const double ms = r.Repeat(repeat, show ? &gaps : nullptr, workMs, limitMs);
            std::printf("    %d more frames: %.2f ms a frame\n", repeat, ms);
            if (show) {
                int counts[6] = {};
                for (const double g : gaps)
                    ++counts[g < 6 ? 0 : g < 14 ? 1 : g < 20 ? 2 : g < 30 ? 3 : g < 40 ? 4 : 5];
                std::printf("    apart under 6 / 14 / 20 / 30 / 40 ms / longer: %d %d %d %d %d %d\n    the last:", counts[0], counts[1],
                            counts[2], counts[3], counts[4], counts[5]);
                for (size_t i = gaps.size() > 24 ? gaps.size() - 24 : 0; i < gaps.size(); ++i)
                    std::printf(" %.1f", gaps[i]);
                std::printf("\n");
            }
        }
        DestroyWindow(window);
    }
    std::printf("test_render_replay: %zu captures, %d failed\n", captures.size(), failures);
    return failures ? 1 : 0;
}
