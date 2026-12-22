// Direct3D 8's fixed-function model on a modern graphics API, shared by the SDL_GPU and OpenGL render
// devices (gfx/gfx.h, docs/render_device.md).
//
// The device (fixed_device.cpp) is the part no API differs in: the states, the resources in memory
// as Direct3D's managed ones are (the engine locks and writes them at any time), the frame recorded
// as draws with their own vertices and uniforms, the rules of Direct3D 8. A Renderer does the rest:
// it makes the API's objects, uploads textures, runs a recorded frame into the back buffer, presents
// it and reads it back. Only the render thread (the one that presents) enters a Renderer; the engine's
// texture thread touches memory only.
#pragma once

#include <chrono>
#include <cstdint>
#include <vector>

#include "gfx/gfx.h"

namespace ls3d::gfx::fixed {

constexpr int kStages = 3;          // texture stages the shaders draw (the engine uses up to 3)
constexpr int kMaxLights = 8;
// LS3DF.ini SunShadows: the casters' map, a depth texture of kSunTiles x kSunTiles tiles, one a caster.
constexpr int kSunTile = 256;
constexpr int kSunTiles = 8;
constexpr int kSunMapSize = kSunTile * kSunTiles;
static_assert(kSunTiles * kSunTiles >= kMaxSunCasters, "a tile for each caster");
// LS3DF.ini WaterReflections: the reflection's target, half the back buffer's size (rounded up).
inline UINT ReflectionSize(UINT backBufferSize) { return (backBufferSize + 1) / 2; }

// ---------------------------------------------------------------- uniforms (fixed_function.hlsl)

struct alignas(16) F4 {
    float x, y, z, w;
};
struct alignas(16) I4 {
    int32_t x, y, z, w;
};
struct S_lightUniform {
    F4 diffuse, specular, ambient, position, direction, rangeFalloffAtt0Att1, att2CosThetaCosPhiType;
};
// What lighting reads, the vertex block's first part: per-pixel lighting (LS3DF.ini PerPixelLighting) gives
// the pixel stage the same bytes (SDL_GPU pushes them again; OpenGL's pixel stage binds the vertex block).
struct S_lightingUniforms {
    F4 globalAmbient;
    F4 materialDiffuse, materialAmbient, materialSpecular, materialEmissive;
    F4 materialPower;
    I4 materialSource;
    I4 lightCount;                  // x; y: the flags (S_vertexUniforms::mode.w)
    S_lightUniform lights[kMaxLights];
};
struct S_vertexUniforms {
    S_lightingUniforms lighting;
    float worldView[16];
    float projection[16];
    float textureMatrix[kStages][16];
    F4 rows[4];
    F4 viewport;
    F4 pixelOffset;
    I4 mode;
    I4 texGen[kStages];
    F4 fog;
};
struct S_pixelUniforms {
    I4 colorStage[kStages];
    I4 alphaStage[kStages];
    F4 bumpMatrix[kStages];
    F4 textureFactor;
    F4 fogColor;
    I4 pixelFlags;
    I4 coverage;                    // x: the alpha test is alpha to coverage; y: bit s, stage s's texture is a
                                    // lightmap, sampled through the cubic filter; z: a soft particle's fade (0
                                    // none, 1 alpha, 2 colour, 3 towards white, 4 towards grey: by its blend);
                                    // w: the draw is lit for each pixel (LS3DF.ini PerPixelLighting)
    F4 soft;                        // a soft particle's: the scene's projection _33, _43, 1 / its fade distance
    I4 shadow;                      // LS3DF.ini SunShadows: x 1, the draw takes sun shadows; y, z: the casters
                                    // whose shadows it takes (bit i: caster i, then 32 + i)
    F4 shadowRows[3];               // camera space to the light's: x, y, z as dot products with (position, 1)
    // LS3DF.ini WaterReflections: a water draw's reflection (slot 2, the frame's reflection of the scene).
    F4 water;                       // x: the most it reflects (0: none), y, z: 1 / the back buffer's width and
                                    // height, w: the ripples' reach (texture coordinates of the reflection at a
                                    // camera depth of 1, for a unit of the water texture's change)
    F4 waterPlane;                  // the water's normal in camera space (towards the camera)
    I4 waterFlags;                  // x: the stage of the water's texture (its ripples), y: 1, the draw's alpha
                                    // weighs its blend (source alpha, inverse source alpha); z: 1, it moves
                                    // (LS3DF.ini WaterMotion); w: 1, the sun glints on it (WaterGlint)
    // LS3DF.ini WaterMotion, WaterGlint: still water.
    F4 waterMotion;                 // x, y: its texture's drift (texture coordinates); z, w: the drift of the
                                    // second layer that sways it
    F4 waterWave;                   // x: the second layer's scale (of the texture coordinates); y: how far it sways
                                    // the texture (texture coordinates for a unit of its change over 2 texels);
                                    // z: the waves' height for a unit of the texture's brightness (metres); w:
                                    // the glint's sharpness (the power of its highlight)
    F4 waterSun;                    // x, y, z: towards the sun, in camera space; w: the glint's strength
    F4 waterSunColor;               // the sun's colour
    F4 waterUp;                     // up, in camera space (still water is level)
    F4 dither;                      // LS3DF.ini LodFades: x, y the pattern's range of the pixels kept (MarkDither);
                                    // z: 1, the draw keeps only those
    F4 waterFrame;                  // LS3DF.ini WaterFrameBlend: x how far its animation is to the next frame (slot 4),
                                    // y the stage it is drawn on, z: 1, it fades between them
    F4 waterDrift;                  // x, y: how far the frame's picture moves into the next's (texture coordinates)
};
// The frame's sun shadows (LS3DF.ini SunShadows; fixed_function.hlsl's ShadowUniforms): the casters' map
// and their volumes, for every draw that takes them.
struct S_shadowUniforms {
    F4 sun;                         // x: casters, y: light-space z at the map's depth 0, z: the map's depth for a
                                    // unit of it, w: the bias, in the map's depth
    F4 casterMap[kMaxSunCasters];   // light-space x, y to the map's texels: x * map.x + map.z, y * map.y + map.w
    F4 casterTile[kMaxSunCasters];  // where in the map a point takes the caster's shadow: x0, y0, x1, y1 (texels)
    F4 casterFade[kMaxSunCasters];  // the volume's start (light-space z), 1 / its length, the intensity, the
                                    // facing limit (a surface facing away from the light more takes none)
};

// ---------------------------------------------------------------- resources

// What a texture is drawn from on the GPU.
enum E_gpuFormat {
    GF_NONE,
    GF_BGRA8,                       // 8-bit B, G, R, A in memory (formats without an equal convert to it)
    GF_BC1,
    GF_BC2,
    GF_BC3,
    GF_RG8_SNORM,
};

struct S_texture;

struct S_surface {
    ULONG refs = 1;                 // an image surface's own (a level's are its texture's)
    S_texture *texture = nullptr;   // a texture's level (null: an image surface, or the back / depth buffer)
    UINT level = 0;
    UINT width = 0, height = 0;
    D3DFORMAT format = D3DFMT_UNKNOWN;
    std::vector<uint8_t> data;      // an image surface's rows (trace::FormatRows)
    bool backBuffer = false, depthBuffer = false;
    bool locked = false;
    RECT lockedRect = {};
};

struct S_texture {
    ULONG refs = 1;
    UINT width, height, levels;
    DWORD usage;
    D3DFORMAT format;
    D3DPOOL pool;
    std::vector<std::vector<uint8_t>> data;    // each level's rows in `format` (trace::FormatRows)
    std::vector<S_surface> surfaces;            // each level as a surface
    void *gpu = nullptr;                        // the renderer's texture
    bool dirty = true;                          // the GPU's copy is older than `data`
    bool lightmap = false;                      // a lightmap atlas (MarkLightmap; LS3DF.ini BicubicLightmaps)
    uint32_t version = 0;                       // counts the changes to `data`
    uint64_t serial = 0;                        // the device's number for it (a later texture at its address differs)
    // (LS3DF.ini WaterFrameBlend.) As an animation's frame: how far its picture moves into the next frame's (texture
    // coordinates), measured for that frame (`driftNext`, its serial; 0: none yet) at these versions of both.
    uint64_t driftNext = 0;
    uint32_t driftVersion = 0, driftNextVersion = 0;
    float drift[2] = {};
};

// The GPU format of a Direct3D format (GF_NONE: none); `convert`: through BGRA8.
E_gpuFormat GpuFormat(D3DFORMAT format, bool *convert);
// A level's bytes as the GPU format wants them (`scratch` holds a conversion).
const std::vector<uint8_t> &LevelBytes(const S_texture &t, UINT level, std::vector<uint8_t> *scratch);

// ---------------------------------------------------------------- what a draw needs

enum E_element {
    EL_FLOAT1,
    EL_FLOAT2,
    EL_FLOAT3,
    EL_FLOAT4,
    EL_COLOR,                       // four bytes as 0 - 1 (D3DCOLOR: B, G, R, A)
    EL_UBYTE4,
    EL_SHORT2,
    EL_SHORT4,
};

// A vertex format's attributes (location: 0 position, 1 normal, 2 diffuse, 3 specular, 4 and 5 the
// texture coordinate sets), and what the shaders need to know about it.
struct S_layout {
    struct S_attribute {
        uint32_t location, offset;
        E_element format;
    };
    std::vector<S_attribute> attributes;
    bool pretransformed = false, programmable = false;
    int32_t flags = 0;              // F_NORMAL, F_DIFFUSE, F_SPECULAR
    int rowRegister[4] = {0, 1, 2, 3};      // programmable: the constants that make oPos.x, y, z, w
    uint32_t Key() const
    {
        uint32_t h = 2166136261u ^ (pretransformed ? 1u : 0u) ^ (programmable ? 2u : 0u);
        for (const S_attribute &a : attributes)
            h = (h ^ (a.location | a.offset << 4 | static_cast<uint32_t>(a.format) << 20)) * 16777619u;
        return h;
    }
};

// What a draw's fixed state is, in Direct3D's values.
struct S_pipelineKey {
    uint32_t layout, stride;
    uint8_t primitive, blend, srcBlend, dstBlend, writeMask, depthTest, depthWrite, depthFunc, cull, fill,
        zbias, alphaToCoverage;
    bool operator<(const S_pipelineKey &o) const;
    bool operator==(const S_pipelineKey &o) const;
};

struct S_samplerKey {
    uint8_t minFilter, magFilter, mipFilter, addressU, addressV, anisotropy;
    int16_t lodBias;
    bool operator<(const S_samplerKey &o) const;
};

// How a water draw reads the reflection (LS3DF.ini WaterReflections): linear, clamped (the ripples read it aside,
// past its edge too).
constexpr S_samplerKey kReflectionSampler = {D3DTEXF_LINEAR, D3DTEXF_LINEAR, D3DTEXF_NONE, D3DTADDRESS_CLAMP, D3DTADDRESS_CLAMP, 0, 0};

struct S_viewport {
    float x, y, w, h, minZ, maxZ;
};
struct S_scissor {
    int x, y, w, h;
};

// One recorded draw (or clear) of the frame.
struct S_command {
    S_pipelineKey key = {};
    const S_layout *layout = nullptr;
    S_viewport viewport = {};
    S_scissor scissor = {};
    uint32_t vertexOffset = 0;      // bytes in the frame's vertices
    uint32_t indexOffset = 0;       // 16-bit indices in the frame's indices
    uint32_t count = 0;             // indices (indexed) or vertices
    bool indexed = false;
    uint32_t vertexUniforms = 0, pixelUniforms = 0;     // in the frame's blocks
    S_texture *textures[kStages] = {};
    S_samplerKey samplers[kStages] = {};
    bool shadowed = false;          // the draw takes sun shadows: slot 3 is the casters' map (LS3DF.ini SunShadows)
    bool water = false;             // slot 2 is the frame's reflection (LS3DF.ini WaterReflections)
    S_texture *nextFrame = nullptr;     // slot 4: an animated water texture's next frame (LS3DF.ini WaterFrameBlend)
    S_samplerKey nextSampler = {};      // (its stage's)
    bool clearsDepth = false;       // a Clear of the whole back buffer's depth (LS3DF.ini RenderScale: the HUD follows
                                    // the frame's last one)
};

// Where a frame's opaque scene ends: after it, before what is alpha-tested or blended and what follows the next
// depth clear (the weapon in the hand, the HUD). The renderer draws the scene's depth alone into a texture of its
// own, which ambient occlusion (LS3DF.ini AmbientOcclusion) reads there and soft particles (SoftParticles) after.
struct S_occlusion {
    bool seen = false;              // a perspective opaque draw has come (the fields below are set)
    bool active = false;            // `split` is set: the renderer does it
    uint32_t split = 0;             // the first command after it
    float p11 = 0, p22 = 0, p33 = 0, p43 = 0;   // the scene's projection
    float fogStart = 0, fogEnd = 0;             // (equal: no fog)
};

// The frame's sun shadows (LS3DF.ini SunShadows): its casters drawn into the map, which the renderer does
// before the frame's commands (each a tile of it, pre-transformed: its depth alone), and what reads it.
struct S_sunShadows {
    uint32_t count = 0;             // the casters (0: none this frame)
    std::vector<S_command> commands;
    S_shadowUniforms uniforms = {};
};

// The frame's reflection (LS3DF.ini WaterReflections): the scene drawn again, mirrored in the water's plane and
// clipped there, into a target of ReflectionSize, which the renderer does before the frame's commands. The water's
// draws (S_command::water) read it.
struct S_reflection {
    bool active = false;            // `commands` are this frame's
    float clear[3] = {};            // the colour the target starts as (the fog's: R, G, B)
    std::vector<S_command> commands;
};

struct S_frame {
    std::vector<S_command> commands;
    // LS3DF.ini RenderScale, Sharpening, Bloom, ToneCurve (a renderer with sceneScaled): commands [0, scaledEnd) are the scene's, drawn
    // into the scene's targets, a viewport or scissor of the back buffer's pixels scaled to them, and then resampled
    // into the back buffer; the rest (the HUD, after a clear of the whole depth) are drawn on it. 0: all of
    // them are drawn on the back buffer.
    uint32_t scaledEnd = 0;
    S_occlusion occlusion;
    S_sunShadows sun;
    S_reflection reflection;
    std::vector<uint8_t> vertices;
    std::vector<uint16_t> indices;
    std::vector<S_vertexUniforms> vertexBlocks;
    std::vector<S_pixelUniforms> pixelBlocks;
};

// fixed/occlusion.hlsl's block.
struct S_occlusionUniforms {
    F4 projection, shape, pixel, direction;
};
// Its values for a frame on a back buffer of that size, and a blur's step in pixels.
S_occlusionUniforms OcclusionUniforms(const S_occlusion &o, UINT width, UINT height, float stepX, float stepY);

// LS3DF.ini RenderScale, Sharpening, Bloom, ToneCurve: whether the scene has targets of its own, and their size for a back buffer of
// that size (each side scaled and rounded, at least 1).
bool SceneScaleWanted();
void SceneSize(UINT width, UINT height, UINT *sceneWidth, UINT *sceneHeight);
// A command's viewport or scissor (the back buffer's pixels) in the scene's targets, `sx`, `sy` of their pixels for
// one of the back buffer's (the scissor's edges rounded as the viewport's whole is).
S_viewport ScaledViewport(const S_viewport &v, float sx, float sy);
S_scissor ScaledScissor(const S_scissor &s, float sx, float sy);
// fixed/resample.hlsl's block, and its values for a scene of that size resampled into a back buffer of that size.
struct S_resampleUniforms {
    F4 source, shape, look;
};
// (`bloom`: the renderer has the glow in the shader's slot 1.)
S_resampleUniforms ResampleUniforms(UINT sceneWidth, UINT sceneHeight, UINT width, UINT height, bool bloom);

// LS3DF.ini Bloom: the glow's targets, from half the scene's size down, each half the one before. As many as bring
// the last to about 1 / 32 of a 1080 line picture's height, so the glow is about as wide on the picture at any size.
constexpr int kBloomLevels = 7;
bool BloomWanted();
struct S_bloomSizes {
    int count;
    UINT width[kBloomLevels], height[kBloomLevels];
};
S_bloomSizes BloomSizes(UINT sceneWidth, UINT sceneHeight);
// fixed/bloom.hlsl's block, and its values for a pass: down into `level` (from the level before, or the scene), or up
// into it from the level after.
struct S_bloomUniforms {
    F4 size, shape;
};
S_bloomUniforms BloomUniforms(const S_bloomSizes &sizes, UINT sceneWidth, UINT sceneHeight, int level, bool up);

// What the frames cost since the last report (LS3DF.ini SDLGPUStats).
struct S_stats {
    std::chrono::steady_clock::time_point since;
    std::chrono::steady_clock::time_point last;     // the last frame's end
    std::chrono::steady_clock::duration build{}, acquire{}, uploadWait{}, worst{};
    size_t frames = 0, draws = 0, vertexBytes = 0, uploadBatches = 0, uploadBytes = 0, slow = 0;
    size_t gaps[6] = {};                            // frames apart: under 6, 14, 20, 30, 40 ms, longer
    struct S_sample {
        float work, build, present, acquire;        // ms: the game's, RunFrame, renderer's Present, of it the swapchain
    } samples[24] = {};                             // the first frames, one by one
};

// ---------------------------------------------------------------- the API's part

class Renderer {
public:
    virtual ~Renderer() = default;
    // The API's device on the engine's window (false: none; the reason is logged).
    virtual bool MakeDevice(HWND window) = 0;
    virtual void ReleaseDevice() = 0;
    // The back and depth buffers (`present`: the sizes and formats settled).
    virtual bool MakeTargets(const D3DPRESENT_PARAMETERS &present) = 0;
    virtual void ReleaseTargets() = 0;
    virtual void WaitIdle() = 0;
    virtual bool SupportsFormat(E_gpuFormat format) = 0;
    // A texture's levels to the GPU (t->gpu made if it is not yet).
    virtual void UploadTexture(S_texture *t) = 0;
    virtual void ReleaseTexture(void *gpu) = 0;
    // The frame drawn into the back buffer. A Present or a ReadBack follows, once.
    virtual bool Run(const S_frame &frame) = 0;
    // The back buffer shown in the window, scaled to it, through `ramp` if there is one (the ramp changes
    // only what is shown: ReadBack never sees it).
    virtual void Present(const D3DGAMMARAMP *ramp) = 0;
    // The back buffer as BGRA8 rows, top first.
    virtual bool ReadBack(std::vector<uint8_t> *rows) = 0;

    S_stats *stats = nullptr;       // (the device's: uploads and waits are added here)
    int samples = 1;                // the samples a pixel MakeTargets settled on (1: no multisampling)
    bool sceneDepth = false;        // MakeTargets made the scene's depth texture, which soft particles read
    bool sunMap = false;            // the casters' map is made (LS3DF.ini SunShadows)
    bool reflection = false;        // the reflection's target is made (LS3DF.ini WaterReflections)
    // LS3DF.ini RenderScale, Sharpening, Bloom, ToneCurve: MakeTargets made the scene's targets, of this size (the scene's depth texture
    // and the occlusion's are of it too); without them, the back buffer's.
    bool sceneScaled = false;
    UINT sceneWidth = 0, sceneHeight = 0;
    bool bloom = false;             // the glow's targets are made (LS3DF.ini Bloom)
};

// The render device on a renderer (kept for the process's life).
Device *MakeDevice(Renderer *renderer);

// The engine's window as an SDL window: the SDL3 platform's own, else the window wrapped (`own`:
// the caller destroys it). `opengl`: a window OpenGL can draw on. Null when SDL cannot.
void *EngineWindow(HWND hwnd, bool opengl, bool *own);
// Direct3D's full screen on these APIs: SDL's full screen in the desktop's mode, with no change of
// display mode; back in a window when the device is windowed again.
void FitWindow(void *window, const D3DPRESENT_PARAMETERS &present);
// How frames reach the display: LS3DF.ini's PresentMode, otherwise what the game asked for.
enum E_presentMode {
    PRESENT_VSYNC,          // each frame shown whole, one per refresh; the game waits for it
    PRESENT_MAILBOX,        // no waiting: each refresh shows the newest frame whole
    PRESENT_IMMEDIATE,      // no waiting: shown at once, tearing if need be
};
E_presentMode ChoosePresentMode(const D3DPRESENT_PARAMETERS &present);
// The samples a pixel wanted, 1, 2, 4 or 8: what the game asks for or LS3DF.ini's MSAA, the more of them.
// (A renderer settles on as many as the GPU can do.)
int SamplesWanted(const D3DPRESENT_PARAMETERS &present);
// A gamma ramp as a 256 x 1 BGRA8 texture's 1024 bytes.
void RampTexels(const D3DGAMMARAMP &ramp, uint8_t *bgra);
// Where a back buffer goes in a window of that many pixels: as large as fits, its shape kept, centred.
struct S_rectangle {
    int x, y, w, h;
};
S_rectangle PictureRectangle(int windowWidth, int windowHeight, UINT backWidth, UINT backHeight);

// A line in LS3DF_render.log next to the DLL, flushed before the caller goes on (a driver that crashes
// leaves the last line as the culprit), with [Render] SDLGPUDebug=1 or SDLGPUStats=1.
void Trace(const char *format, ...);

// For tests (test_render_divergence reports the pipeline a draw got): called with each recorded frame
// just before a renderer runs it, on the render thread. Null, the default: nothing is called. The
// observer only reads the frame and keeps nothing of it.
using FrameObserver = void (*)(const S_frame &frame, void *context);
void SetFrameObserver(FrameObserver observer, void *context);

}  // namespace ls3d::gfx::fixed
