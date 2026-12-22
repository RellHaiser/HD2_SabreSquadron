// The render device: everything the engine draws goes through gfx::Device (g_pGfx).
//
// The engine describes rendering in Direct3D 8's fixed-function terms (dx/d3d8_types.h): render
// states, texture stage combiners, lights, fog, transforms, vertex formats. That vocabulary stays:
// the engine's look is defined by those settings, so a backend has to reproduce exactly that
// model whatever API it draws with. What the device hides is the API itself: no engine code
// outside gfx/<backend> sees a Direct3D interface. It owns the API and the device's life too:
// IGraph asks it for the adapter's display modes, formats and capabilities (Direct3D 8's terms
// again), and creates, resets and presents the device through it.
//
// Resources (textures, surfaces, vertex and index buffers) are opaque handles that only the
// backend looks inside; the engine stores them where the original stored Direct3D pointers (the
// game reads some of those structures directly, so they keep their size and place). The Direct3D 8
// backend's handles are the Direct3D objects themselves.
//
// The methods mean what their Direct3D 8 namesakes mean, and only those the engine calls are here.
#pragma once

#include "dx/d3d8_types.h"

namespace ls3d::gfx {

// Opaque resource handles (defined only by a backend).
struct Texture;
struct Surface;
struct VertexBuffer;
struct IndexBuffer;

// Still water (Device::MarkStillWater; LS3DF.ini WaterMotion, WaterGlint): the time it moves by, and the sun that
// glints on it.
struct S_stillWater {
    int32_t time;                           // the driver's time, in milliseconds
    float sun[3];                           // where the sun's light goes, in world space (unit length; 0, 0, 0: no sun)
    float sunColor[3];                      // its colour (its Direct3D light's diffuse)
};

// Triangles of a sun shadow's caster cut out by a texture's alpha, as the alpha test cuts the surface out when it is
// drawn (LS3DF.ini DetailedShadows: a grille, a wheel's spokes): a texel of alpha below one half casts no shadow.
struct S_sunCutout {
    Texture *texture;
    const uint16_t *indices;        // a triangle list of the caster's vertices
    uint32_t numIndices;
};

// A shadow that the sun casts (LS3DF.ini SunShadows; Device::SetSunShadows): the engine's projected
// shadow (i3d/shadow.h), its casters' mesh in world space (simplified, the shadow file's; LS3DF.ini
// DetailedShadows: the model's own), and its volume along the light.
struct S_sunCaster {
    const float *vertices;          // x, y, z of each, 4 floats apart (the engine's S_vector4)
    uint32_t numVertices;
    const uint16_t *indices;        // a triangle list (of what casts whatever its texture)
    uint32_t numIndices;
    float start;                    // where the volume starts, as light-space z (along the light)
    float depth;                    // its length (the shadow fades to nothing over it)
    float intensity;                // how dark the shadow is at the start (0 - 1)
    float opacity;                  // the engine's opacity: a surface facing away from the light this
                                    // much (its cosine squared above it) takes no shadow
    // (LS3DF.ini DetailedShadows.) The triangles cut out by a texture, and the vertices' texture coordinates
    // (u, v of each, 2 floats apart) they need; none: null, 0.
    const S_sunCutout *cutouts;
    uint32_t numCutouts;
    const float *uvs;
};
// The most casters a frame (the rest keep the engine's own projected shadows).
constexpr int kMaxSunCasters = 64;

class Device {
public:
    virtual ~Device() = default;

    // ---- the API and its adapters (no device needed)
    // Loads the API; false when it is not available.
    virtual bool Open() = 0;
    virtual bool IsOpen() = 0;
    // Releases the API (after the device).
    virtual void Close() = 0;
    virtual UINT GetAdapterModeCount(UINT adapter) = 0;
    virtual HRESULT EnumAdapterModes(UINT adapter, UINT mode, D3DDISPLAYMODE *displayMode) = 0;
    virtual HRESULT GetAdapterDisplayMode(UINT adapter, D3DDISPLAYMODE *displayMode) = 0;
    virtual HRESULT GetAdapterIdentifier(UINT adapter, DWORD flags, D3DADAPTER_IDENTIFIER8 *identifier) = 0;
    virtual HRESULT GetDeviceCaps(UINT adapter, D3DDEVTYPE type, D3DCAPS8 *caps) = 0;
    virtual HRESULT CheckDeviceFormat(UINT adapter, D3DDEVTYPE type, D3DFORMAT adapterFormat, DWORD usage,
                                      D3DRESOURCETYPE resourceType, D3DFORMAT format) = 0;
    virtual HRESULT CheckDepthStencilMatch(UINT adapter, D3DDEVTYPE type, D3DFORMAT adapterFormat,
                                           D3DFORMAT renderTargetFormat, D3DFORMAT depthStencilFormat) = 0;
    virtual HRESULT CheckDeviceMultiSampleType(UINT adapter, D3DDEVTYPE type, D3DFORMAT surfaceFormat,
                                               BOOL windowed, D3DMULTISAMPLE_TYPE samples) = 0;

    // ---- the device
    virtual HRESULT CreateDevice(UINT adapter, D3DDEVTYPE type, HWND focusWindow, DWORD behaviorFlags,
                                 D3DPRESENT_PARAMETERS *params) = 0;
    virtual bool HasDevice() = 0;
    virtual void ReleaseDevice() = 0;
    virtual HRESULT Reset(D3DPRESENT_PARAMETERS *params) = 0;
    virtual HRESULT TestCooperativeLevel() = 0;
    // True when full screen is only a window over the display: nothing like Direct3D's exclusive mode
    // takes it away when the focus goes to another program.
    virtual bool BorderlessFullScreen() { return false; }
    // True when full screen keeps the desktop's display mode and scales the back buffer into it, so any
    // back buffer size can be shown (known before the device is made).
    virtual bool DesktopFullScreen() { return false; }
    // Port enhancement (the Options menu's monitor choice): the displays the adapter numbers name (SDL_GPU and OpenGL:
    // SDL's displays in its order, a missing one the primary display), one's name, and its top-left corner on the
    // desktop (false: not known). Others: one display, unnamed, at 0, 0.
    virtual int DisplayCount() { return 1; }
    virtual bool DisplayName(UINT adapter, char *name, size_t size)
    {
        (void)adapter;
        if (size)
            *name = 0;
        return false;
    }
    virtual bool DisplayOrigin(UINT adapter, int *x, int *y)
    {
        (void)adapter;
        *x = *y = 0;
        return false;
    }
    // Port enhancement (LS3DF.ini BicubicLightmaps): true when the backend draws the textures marked
    // with MarkLightmap through a cubic filter (SDL_GPU and OpenGL with the option). The lightmap atlas
    // then gives each patch a border of its edge texels, which that filter reads past the patch.
    virtual bool CubicLightmaps() { return false; }
    // `texture` is a lightmap atlas (each draw of a lightmapped mesh says so; marking again is cheap).
    virtual void MarkLightmap(Texture *) {}
    // Port enhancement (LS3DF.ini SoftParticles): true when the backend fades particles where they come
    // near what is behind them (SDL_GPU and OpenGL with the option).
    virtual bool SoftParticles() { return false; }
    // The draws that follow, until MarkParticles(false), are particles: camera-facing quads, two triangles
    // each, in world space (an emitter's draw says so; the device sizes each draw's fade from its quads).
    virtual void MarkParticles(bool) {}
    // Port enhancement (LS3DF.ini SunShadows): true when the backend draws the shadows the sun casts from a
    // map of its own (SDL_GPU and OpenGL with the option), which SetSunShadows fills each frame.
    virtual bool SunShadows() { return false; }
    // The frame's sun shadows (its first call counts; at most kMaxSunCasters): `light` turns world space
    // into the light's (rows as the engine's matrices, z along the light; a rotation). False: not taken (no
    // such shadows, or the frame has its casters already), and no draw takes them.
    virtual bool SetSunShadows(const D3DMATRIX &, const S_sunCaster *, int) { return false; }
    // The draws that follow take the shadows of the casters whose bits are set (bit i of `low`, then of
    // `high`: SetSunShadows' caster i, then 32 + i); none set: they take none, as before.
    virtual void MarkShadowReceiver(uint32_t /*low*/, uint32_t /*high*/) {}
    // Port enhancement (LS3DF.ini WaterReflections, WaterShoreline, WaterMotion, WaterGlint, WaterFrameBlend): true
    // when the backend draws water surfaces with reflections, a soft shore, motion, the sun's glint or animations
    // that fade between their frames (SDL_GPU and OpenGL with any of the options).
    virtual bool WaterSurfaces() { return false; }
    // The draws that follow, until MarkWater(false), are a water surface: an animated material's (a river, a lake,
    // the sea). The device finds its plane from the vertices; a draw that is not flat is drawn as before.
    virtual void MarkWater(bool) {}
    // (LS3DF.ini WaterMotion, WaterGlint.) The water surface MarkWater(true) is about to begin is still water: a
    // plain mesh on the level's collision water (no animated material), horizontal, which the device moves and on
    // which the sun glints. Until MarkWater(false).
    virtual void MarkStillWater(const S_stillWater &) {}
    // (LS3DF.ini WaterFrameBlend.) The water surface MarkWater(true) is about to begin is an animated material's
    // that shows `current`, a frame of its animation: `next` follows it, `fraction` (0 - 1) of the way there. The
    // device fades between the two. Until MarkWater(false).
    virtual void MarkWaterFrame(Texture * /*current*/, Texture * /*next*/, float /*fraction*/) {}
    // Port enhancement (LS3DF.ini LodFades): true when the backend can keep a share of a draw's pixels through a
    // screen pattern (SDL_GPU and OpenGL with the option), so two levels of detail can cross-fade.
    virtual bool LodFades() { return false; }
    // The draws that follow keep only the pixels whose place in the pattern (0 - 1, the same for every draw) is at
    // least `from` and below `to`: draws given complementary ranges cover each pixel once between them. (0, 1):
    // all of them, as before.
    virtual void MarkDither(float /*from*/, float /*to*/) {}
    // Shows the whole back buffer in the device window.
    virtual HRESULT Present() = 0;
    virtual void SetGammaRamp(DWORD flags, const D3DGAMMARAMP *ramp) = 0;
    virtual void GetGammaRamp(D3DGAMMARAMP *ramp) = 0;

    // ---- frame
    virtual HRESULT BeginScene() = 0;
    virtual HRESULT EndScene() = 0;
    virtual HRESULT Clear(DWORD count, const D3DRECT *rects, DWORD flags, D3DCOLOR color, float z, DWORD stencil) = 0;
    virtual UINT GetAvailableTextureMem() = 0;
    virtual HRESULT ResourceManagerDiscardBytes(DWORD bytes) = 0;

    // ---- states
    virtual HRESULT SetRenderState(D3DRENDERSTATETYPE state, DWORD value) = 0;
    virtual HRESULT GetRenderState(D3DRENDERSTATETYPE state, DWORD *value) = 0;
    virtual HRESULT SetTextureStageState(DWORD stage, D3DTEXTURESTAGESTATETYPE type, DWORD value) = 0;
    virtual HRESULT SetTexture(DWORD stage, Texture *texture) = 0;
    virtual HRESULT SetTransform(D3DTRANSFORMSTATETYPE state, const D3DMATRIX *matrix) = 0;
    virtual HRESULT SetViewport(const D3DVIEWPORT8 *viewport) = 0;
    virtual HRESULT SetMaterial(const D3DMATERIAL8 *material) = 0;
    virtual HRESULT SetLight(DWORD index, const D3DLIGHT8 *light) = 0;
    virtual HRESULT LightEnable(DWORD index, BOOL enable) = 0;
    // A vertex format: an FVF code or a handle CreateVertexShader returned.
    virtual HRESULT CreateVertexShader(const DWORD *declaration, const DWORD *function, DWORD *handle,
                                       DWORD usage) = 0;
    virtual HRESULT SetVertexShader(DWORD handle) = 0;
    virtual HRESULT SetVertexShaderConstant(DWORD reg, const void *data, DWORD count) = 0;
    virtual HRESULT SetStreamSource(UINT stream, VertexBuffer *buffer, UINT stride) = 0;
    virtual HRESULT SetIndices(IndexBuffer *buffer, UINT baseVertexIndex) = 0;

    // ---- drawing
    virtual HRESULT DrawIndexedPrimitive(D3DPRIMITIVETYPE type, UINT minIndex, UINT numVertices, UINT startIndex,
                                         UINT primitiveCount) = 0;
    virtual HRESULT DrawPrimitiveUP(D3DPRIMITIVETYPE type, UINT primitiveCount, const void *vertices,
                                    UINT stride) = 0;
    virtual HRESULT DrawIndexedPrimitiveUP(D3DPRIMITIVETYPE type, UINT minIndex, UINT numVertices,
                                           UINT primitiveCount, const void *indices, D3DFORMAT indexFormat,
                                           const void *vertices, UINT stride) = 0;

    // ---- textures and surfaces
    virtual HRESULT CreateTexture(UINT width, UINT height, UINT levels, DWORD usage, D3DFORMAT format,
                                  D3DPOOL pool, Texture **texture) = 0;
    virtual HRESULT CreateImageSurface(UINT width, UINT height, D3DFORMAT format, Surface **surface) = 0;
    virtual HRESULT UpdateTexture(Texture *source, Texture *destination) = 0;
    virtual HRESULT CopyRects(Surface *source, const RECT *sourceRects, UINT count, Surface *destination,
                              const POINT *destinationPoints) = 0;
    virtual HRESULT GetRenderTarget(Surface **surface) = 0;
    virtual HRESULT GetDepthStencilSurface(Surface **surface) = 0;

    virtual ULONG AddRef(Texture *texture) = 0;
    virtual ULONG Release(Texture *texture) = 0;
    virtual DWORD GetLevelCount(Texture *texture) = 0;
    virtual HRESULT GetLevelDesc(Texture *texture, UINT level, D3DSURFACE_DESC *desc) = 0;
    virtual HRESULT GetSurfaceLevel(Texture *texture, UINT level, Surface **surface) = 0;

    virtual ULONG Release(Surface *surface) = 0;
    virtual HRESULT GetDesc(Surface *surface, D3DSURFACE_DESC *desc) = 0;
    virtual HRESULT LockRect(Surface *surface, D3DLOCKED_RECT *locked, const RECT *rect, DWORD flags) = 0;
    virtual HRESULT UnlockRect(Surface *surface) = 0;

    // ---- vertex and index buffers
    virtual HRESULT CreateVertexBuffer(UINT length, DWORD usage, DWORD fvf, D3DPOOL pool, VertexBuffer **buffer) = 0;
    virtual HRESULT CreateIndexBuffer(UINT length, DWORD usage, D3DFORMAT format, D3DPOOL pool,
                                      IndexBuffer **buffer) = 0;
    virtual ULONG Release(VertexBuffer *buffer) = 0;
    virtual HRESULT Lock(VertexBuffer *buffer, UINT offset, UINT size, BYTE **data, DWORD flags) = 0;
    virtual HRESULT Unlock(VertexBuffer *buffer) = 0;
    virtual ULONG Release(IndexBuffer *buffer) = 0;
    virtual HRESULT Lock(IndexBuffer *buffer, UINT offset, UINT size, BYTE **data, DWORD flags) = 0;
    virtual HRESULT Unlock(IndexBuffer *buffer) = 0;
};

// The device in use (the Direct3D 8 backend's, gfx/d3d8).
extern Device *g_pGfx;

// Puts in the devices LS3DF.ini asks for (gfx/gfx.cpp): the frame recorder in front of the backend
// ([Render] CaptureFrames). IGraph calls it before it opens the API.
void ChooseDevice();

}  // namespace ls3d::gfx
