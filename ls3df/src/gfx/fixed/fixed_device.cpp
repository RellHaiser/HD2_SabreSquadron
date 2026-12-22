// The render device shared by the SDL_GPU and OpenGL backends (gfx/fixed/fixed_device.h): Direct3D 8's
// fixed-function model on a modern API.
//
// - The fixed-function pipeline is one vertex and one pixel shader (sdlgpu/shaders/fixed_function.hlsl)
//   driven by uniforms the device's states fill: transforms, lights, material, fog, texture coordinate
//   generation, the texture stages, alpha test. What a GPU pipeline fixes (blending, depth, culling,
//   the vertex format, the primitive type) is a draw's key; the renderers make their states from it.
// - Resources live in memory as Direct3D's do: a texture's levels in their format (the engine locks
//   and writes them at any time), a buffer's bytes. A texture goes to the GPU when a frame first draws
//   with it after a change, converted to a GPU format if it has no equal (16-bit formats become 32-bit
//   BGRA; DXT stays BC).
// - A frame is recorded and run when its picture is needed (Present, a read-back): each draw keeps the
//   vertices and indices it uses, copied out of the buffers at the draw, so the engine may rewrite a
//   buffer mid-frame as Direct3D allows.
// - Direct3D 8's rules kept: a draw from user memory unsets stream 0 (and the indices); a stage
//   without a texture reads white; Clear without rectangles clears the viewport.
#include "gfx/fixed/fixed_device.h"

#include <algorithm>
#include <cfloat>
#include <chrono>
#include <cmath>
#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <iterator>
#include <map>
#include <mutex>
#include <vector>

#include "core/enhance.h"
#include "core/text.h"
#include "diag/events.h"
#include "gfx/trace/trace_format.h"
#include "platform/sdl3/sdl3_api.h"

#ifdef _MSC_VER
#pragma warning(disable : 4324)     // (structures padded for the uniforms' 16-byte alignment, as meant)
#endif

namespace ls3d::gfx::fixed {

using sdl3::api;
using trace::FormatRows;
using trace::PrimitiveVertices;

void Trace(const char *format, ...)
{
    static FILE *log;
    static bool opened;
    if (!Enhancements().sdlGpuDebug && !Enhancements().sdlGpuStats)
        return;
    if (!opened) {
        opened = true;
#if !LS3D_POSIX
        HMODULE module = nullptr;
        char path[MAX_PATH];
        if (GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                               reinterpret_cast<LPCSTR>(&Trace), &module) &&
            GetModuleFileNameA(module, path, MAX_PATH)) {
            if (char *slash = std::strrchr(path, '\\')) {
                slash[1] = 0;
                if (std::strlen(path) + 20 < MAX_PATH) {
                    std::strcat(path, "LS3DF_render.log");
                    log = std::fopen(path, "w");
                }
            }
        }
#endif
    }
    if (!log)
        return;
    va_list args;
    va_start(args, format);
    std::vfprintf(log, format, args);
    va_end(args);
    std::fputc('\n', log);
    std::fflush(log);
}

namespace {
FrameObserver g_frameObserver = nullptr;
void *g_frameObserverContext = nullptr;
}  // namespace

void SetFrameObserver(FrameObserver observer, void *context)
{
    g_frameObserver = observer;
    g_frameObserverContext = context;
}

bool S_pipelineKey::operator<(const S_pipelineKey &o) const { return std::memcmp(this, &o, sizeof *this) < 0; }
bool S_pipelineKey::operator==(const S_pipelineKey &o) const { return std::memcmp(this, &o, sizeof *this) == 0; }
bool S_samplerKey::operator<(const S_samplerKey &o) const { return std::memcmp(this, &o, sizeof *this) < 0; }

S_occlusionUniforms OcclusionUniforms(const S_occlusion &o, UINT width, UINT height, float stepX, float stepY)
{
    S_occlusionUniforms u = {};
    const float w = static_cast<float>(width), h = static_cast<float>(height);
    u.projection = {o.p11, o.p22, o.p33, o.p43};
    u.shape = {Enhancements().occlusionRadius * 0.01f, Enhancements().occlusionStrength * 0.01f, o.fogStart,
               o.fogEnd > o.fogStart ? 1.0f / (o.fogEnd - o.fogStart) : 0.0f};
    u.pixel = {1.0f / w, 1.0f / h, w, h};
    u.direction = {stepX / w, stepY / h, 0, 0};
    return u;
}

namespace {
// The tone curve's k (resample.hlsl): up to 2, where it is level at white.
float ToneCurve()
{
    return Enhancements().toneCurve ? Enhancements().toneCurveStrength * 0.02f : 0.0f;
}
}  // namespace

bool BloomWanted()
{
    return Enhancements().bloom && Enhancements().bloomStrength > 0;
}

bool SceneScaleWanted()
{
    const int scale = Enhancements().renderScale;
    return (scale && scale != 100) || Enhancements().sharpening > 0 || BloomWanted() || ToneCurve() > 0;
}

void SceneSize(UINT width, UINT height, UINT *sceneWidth, UINT *sceneHeight)
{
    const int scale = Enhancements().renderScale ? Enhancements().renderScale : 100;
    const auto side = [&](UINT n) { return std::max<UINT>(1, static_cast<UINT>((static_cast<uint64_t>(n) * scale + 50) / 100)); };
    *sceneWidth = side(width);
    *sceneHeight = side(height);
}

S_viewport ScaledViewport(const S_viewport &v, float sx, float sy)
{
    return {v.x * sx, v.y * sy, v.w * sx, v.h * sy, v.minZ, v.maxZ};
}

S_scissor ScaledScissor(const S_scissor &s, float sx, float sy)
{
    const auto edge = [](int n, float scale) { return static_cast<int>(std::floor(n * scale + 0.5f)); };
    const int x0 = edge(s.x, sx), y0 = edge(s.y, sy), x1 = edge(s.x + s.w, sx), y1 = edge(s.y + s.h, sy);
    return {x0, y0, x1 - x0, y1 - y0};
}

S_resampleUniforms ResampleUniforms(UINT sceneWidth, UINT sceneHeight, UINT width, UINT height, bool bloom)
{
    S_resampleUniforms u = {};
    const float sw = static_cast<float>(sceneWidth), sh = static_cast<float>(sceneHeight);
    const float sx = sw / static_cast<float>(width), sy = sh / static_cast<float>(height);
    u.source = {1.0f / sw, 1.0f / sh, sw, sh};
    u.shape = {sx, sy, sx > 1.0f || sy > 1.0f ? 1.0f : 0.0f, Enhancements().sharpening * 0.01f};
    u.look = {ToneCurve(), bloom ? Enhancements().bloomStrength * 0.01f : 0.0f, 0, 0};
    return u;
}

S_bloomSizes BloomSizes(UINT sceneWidth, UINT sceneHeight)
{
    S_bloomSizes s = {};
    const long wanted = std::lround(std::log2(std::max(1.0, sceneHeight / 34.0)));
    s.count = static_cast<int>(std::clamp<long>(wanted, 1, kBloomLevels));
    for (int i = 0; i < s.count; ++i) {
        s.width[i] = std::max<UINT>(1, sceneWidth >> (i + 1));
        s.height[i] = std::max<UINT>(1, sceneHeight >> (i + 1));
    }
    return s;
}

S_bloomUniforms BloomUniforms(const S_bloomSizes &sizes, UINT sceneWidth, UINT sceneHeight, int level, bool up)
{
    const int from = up ? level + 1 : level - 1;
    S_bloomUniforms u = {};
    u.size = {1.0f / static_cast<float>(sizes.width[level]), 1.0f / static_cast<float>(sizes.height[level]),
              1.0f / static_cast<float>(from < 0 ? sceneWidth : sizes.width[from]),
              1.0f / static_cast<float>(from < 0 ? sceneHeight : sizes.height[from])};
    const float threshold = Enhancements().bloomThreshold * 0.01f;
    // Up: what comes holds the mean of the smaller levels already, n of them against this one.
    const float smaller = static_cast<float>(sizes.count - 1 - level);
    u.shape = {!up && level == 0 ? 1.0f : 0.0f, threshold, 1.0f / (1.0f - threshold), up ? smaller / (smaller + 1.0f) : 0.0f};
    return u;
}

int SamplesWanted(const D3DPRESENT_PARAMETERS &present)
{
    const int wanted = std::max(static_cast<int>(present.MultiSampleType), Enhancements().msaa);
    return wanted >= 8 ? 8 : wanted >= 4 ? 4 : wanted >= 2 ? 2 : 1;
}

void RampTexels(const D3DGAMMARAMP &ramp, uint8_t *bgra)
{
    const auto byte = [](WORD v) { return static_cast<uint8_t>((v + 128u) / 257u); };
    for (int i = 0; i < 256; ++i) {
        bgra[i * 4] = byte(ramp.blue[i]);
        bgra[i * 4 + 1] = byte(ramp.green[i]);
        bgra[i * 4 + 2] = byte(ramp.red[i]);
        bgra[i * 4 + 3] = 255;
    }
}

void *EngineWindow(HWND hwnd, bool opengl, bool *own)
{
    *own = false;
#if !LS3D_POSIX
    if (sdl3::g_window &&
        api.SDL_GetPointerProperty(api.SDL_GetWindowProperties(sdl3::g_window), SDL_PROP_WINDOW_WIN32_HWND_POINTER,
                                   nullptr) == hwnd)
        return sdl3::g_window;
#else
    // (Off Windows the engine's window handle is the SDL window.)
    if (sdl3::g_window && reinterpret_cast<HWND>(sdl3::g_window) == hwnd)
        return sdl3::g_window;
#endif
    const SDL_PropertiesID props = api.SDL_CreateProperties();
    api.SDL_SetPointerProperty(props, SDL_PROP_WINDOW_CREATE_WIN32_HWND_POINTER, hwnd);
    if (opengl)
        api.SDL_SetBooleanProperty(props, SDL_PROP_WINDOW_CREATE_OPENGL_BOOLEAN, true);
    SDL_Window *window = api.SDL_CreateWindowWithProperties(props);
    api.SDL_DestroyProperties(props);
    *own = window != nullptr;
    return window;
}

void FitWindow(void *window, const D3DPRESENT_PARAMETERS &present)
{
    // SDL's full screen, not its borderless window moved over the display: that one keeps a caption in
    // its style, and on Windows frames then reach the display unevenly (with vsync, a frame every 33,
    // 3 and 13 ms; Direct3D 12 at 40 frames a second).
    auto *w = static_cast<SDL_Window *>(window);
    if (present.Windowed && !(api.SDL_GetWindowFlags(w) & SDL_WINDOW_FULLSCREEN))
        return;
    api.SDL_SetWindowFullscreenMode(w, nullptr);        // (the desktop's mode)
    if (!api.SDL_SetWindowFullscreen(w, !present.Windowed))
        Trace("full screen: %s", api.SDL_GetError());
    api.SDL_SyncWindow(w);
}

E_presentMode ChoosePresentMode(const D3DPRESENT_PARAMETERS &present)
{
    const char *asked = Enhancements().presentMode;
    E_presentMode mode = present.FullScreen_PresentationInterval == D3DPRESENT_INTERVAL_IMMEDIATE ? PRESENT_IMMEDIATE : PRESENT_VSYNC;
    if (!ls3d::StrICmp(asked, "vsync"))
        mode = PRESENT_VSYNC;
    else if (!ls3d::StrICmp(asked, "mailbox"))
        mode = PRESENT_MAILBOX;
    else if (!ls3d::StrICmp(asked, "immediate"))
        mode = PRESENT_IMMEDIATE;
    return mode;
}

S_rectangle PictureRectangle(int windowWidth, int windowHeight, UINT backWidth, UINT backHeight)
{
    if (windowWidth <= 0 || windowHeight <= 0 || !backWidth || !backHeight ||
        (Enhancements().stretch && !Enhancements().pillarbox))
        return {0, 0, windowWidth, windowHeight};
    // (In whole pixels: the side that fills the window exactly, the other rounded.)
    const int64_t a = static_cast<int64_t>(windowWidth) * backHeight, b = static_cast<int64_t>(windowHeight) * backWidth;
    int w = windowWidth, h = windowHeight;
    if (a > b)
        w = static_cast<int>((b + backHeight / 2) / backHeight);
    else if (a < b)
        h = static_cast<int>((a + backWidth / 2) / backWidth);
    return {(windowWidth - w) / 2, (windowHeight - h) / 2, w, h};
}

E_gpuFormat GpuFormat(D3DFORMAT format, bool *convert)
{
    *convert = false;
    switch (format) {
    case D3DFMT_A8R8G8B8: return GF_BGRA8;
    case D3DFMT_DXT1: return GF_BC1;
    case D3DFMT_DXT2:
    case D3DFMT_DXT3: return GF_BC2;
    case D3DFMT_DXT4:
    case D3DFMT_DXT5: return GF_BC3;
    case D3DFMT_V8U8: return GF_RG8_SNORM;
    case D3DFMT_X8R8G8B8:
    case D3DFMT_R5G6B5:
    case D3DFMT_X1R5G5B5:
    case D3DFMT_A1R5G5B5:
    case D3DFMT_A4R4G4B4:
    case D3DFMT_X4R4G4B4:
    case D3DFMT_R8G8B8:
    case D3DFMT_A8:
    case D3DFMT_L8:
    case D3DFMT_A8L8:
    case D3DFMT_A4L4:
        *convert = true;
        return GF_BGRA8;
    default: return GF_NONE;
    }
}

namespace {

constexpr HRESULT D3D_OK = S_OK;

struct S_buffer {
    std::vector<uint8_t> data;
    DWORD usage = 0, fvf = 0;
    D3DFORMAT format = D3DFMT_UNKNOWN;
    ULONG refs = 1;
};

// mode.w flags
enum : int32_t {
    F_NORMAL = 1,
    F_DIFFUSE = 2,
    F_SPECULAR = 4,
    F_NORMALIZE = 8,
    F_LOCALVIEWER = 16,
    F_SPECULARENABLE = 32,
    F_PERPIXEL = 64,                // LS3DF.ini PerPixelLighting: the pixel stage lights the draw
};

F4 Color(D3DCOLOR c)
{
    return {((c >> 16) & 255) / 255.0f, ((c >> 8) & 255) / 255.0f, (c & 255) / 255.0f, (c >> 24) / 255.0f};
}
F4 Color(const D3DCOLORVALUE &c) { return {c.r, c.g, c.b, c.a}; }
float AsFloat(DWORD d)
{
    float f;
    std::memcpy(&f, &d, 4);
    return f;
}

// Row-vector matrices: a * b.
D3DMATRIX Multiply(const D3DMATRIX &a, const D3DMATRIX &b)
{
    D3DMATRIX r;
    for (int i = 0; i < 4; ++i)
        for (int j = 0; j < 4; ++j)
            r.m[i][j] = a.m[i][0] * b.m[0][j] + a.m[i][1] * b.m[1][j] + a.m[i][2] * b.m[2][j] + a.m[i][3] * b.m[3][j];
    return r;
}
// The inverse of `a` (false: it has none).
bool Invert(const D3DMATRIX &a, D3DMATRIX *out)
{
    // (Gauss-Jordan on [a | I], each column's largest pivot.)
    double m[4][8];
    for (int i = 0; i < 4; ++i)
        for (int j = 0; j < 8; ++j)
            m[i][j] = j < 4 ? a.m[i][j] : (j - 4 == i ? 1.0 : 0.0);
    for (int c = 0; c < 4; ++c) {
        int pivot = c;
        for (int r = c + 1; r < 4; ++r)
            if (std::fabs(m[r][c]) > std::fabs(m[pivot][c]))
                pivot = r;
        if (std::fabs(m[pivot][c]) < 1e-12)
            return false;
        for (int j = 0; j < 8; ++j)
            std::swap(m[c][j], m[pivot][j]);
        const double inv = 1.0 / m[c][c];
        for (int j = 0; j < 8; ++j)
            m[c][j] *= inv;
        for (int r = 0; r < 4; ++r) {
            if (r == c)
                continue;
            const double f = m[r][c];
            for (int j = 0; j < 8; ++j)
                m[r][j] -= f * m[c][j];
        }
    }
    for (int i = 0; i < 4; ++i)
        for (int j = 0; j < 4; ++j)
            out->m[i][j] = static_cast<float>(m[i][j + 4]);
    return true;
}
// What a device starts with: each value as it is, in 16 bits.
D3DGAMMARAMP IdentityRamp()
{
    D3DGAMMARAMP ramp;
    for (int i = 0; i < 256; ++i)
        ramp.red[i] = ramp.green[i] = ramp.blue[i] = static_cast<WORD>(i * 257);
    return ramp;
}

D3DMATRIX Identity()
{
    D3DMATRIX m = {};
    m.m[0][0] = m.m[1][1] = m.m[2][2] = m.m[3][3] = 1;
    return m;
}
F4 TransformPoint(const D3DVECTOR &v, const D3DMATRIX &m)
{
    return {v.x * m.m[0][0] + v.y * m.m[1][0] + v.z * m.m[2][0] + m.m[3][0],
            v.x * m.m[0][1] + v.y * m.m[1][1] + v.z * m.m[2][1] + m.m[3][1],
            v.x * m.m[0][2] + v.y * m.m[1][2] + v.z * m.m[2][2] + m.m[3][2], 1};
}
F4 TransformDirection(const D3DVECTOR &v, const D3DMATRIX &m)
{
    F4 d = {v.x * m.m[0][0] + v.y * m.m[1][0] + v.z * m.m[2][0], v.x * m.m[0][1] + v.y * m.m[1][1] + v.z * m.m[2][1],
            v.x * m.m[0][2] + v.y * m.m[1][2] + v.z * m.m[2][2], 0};
    const float n = std::sqrt(d.x * d.x + d.y * d.y + d.z * d.z);
    if (n > 0)
        d = {d.x / n, d.y / n, d.z / n, 0};
    return d;
}

S_layout LayoutOfFvf(DWORD fvf)
{
    S_layout l;
    uint32_t offset = 0;
    switch (fvf & D3DFVF_POSITION_MASK) {
    case D3DFVF_XYZRHW:
        l.attributes.push_back({0, offset, EL_FLOAT4});
        l.pretransformed = true;
        offset += 16;
        break;
    case D3DFVF_XYZ:
        l.attributes.push_back({0, offset, EL_FLOAT3});
        offset += 12;
        break;
    default: {
        // XYZB1 - XYZB5: the position, then blend weights the engine does not use.
        l.attributes.push_back({0, offset, EL_FLOAT3});
        const DWORD weights = ((fvf & D3DFVF_POSITION_MASK) - D3DFVF_XYZB1) / 2 + 1;
        offset += 12 + 4 * weights;
        break;
    }
    }
    if (fvf & D3DFVF_NORMAL) {
        l.attributes.push_back({1, offset, EL_FLOAT3});
        l.flags |= F_NORMAL;
        offset += 12;
    }
    if (fvf & D3DFVF_PSIZE)
        offset += 4;
    if (fvf & D3DFVF_DIFFUSE) {
        l.attributes.push_back({2, offset, EL_COLOR});
        l.flags |= F_DIFFUSE;
        offset += 4;
    }
    if (fvf & D3DFVF_SPECULAR) {
        l.attributes.push_back({3, offset, EL_COLOR});
        l.flags |= F_SPECULAR;
        offset += 4;
    }
    const DWORD sets = (fvf & D3DFVF_TEXCOUNT_MASK) >> D3DFVF_TEXCOUNT_SHIFT;
    for (DWORD s = 0; s < sets; ++s) {
        static const E_element kFormats[4] = {
            EL_FLOAT2, EL_FLOAT3,
            EL_FLOAT4, EL_FLOAT1};
        static const uint32_t kBytes[4] = {8, 12, 16, 4};
        const DWORD size = (fvf >> (16 + 2 * s)) & 3;
        if (s < 2)
            l.attributes.push_back({4 + s, offset, kFormats[size]});
        offset += kBytes[size];
    }
    return l;
}

// A vertex declaration (D3DVSD tokens; stream 0 only, as the engine's), its registers as the
// locations; a programmable shader's registers as its function reads them.
S_layout LayoutOfDeclaration(const std::vector<DWORD> &declaration, const int *registerLocation)
{
    S_layout l;
    uint32_t offset = 0;
    for (DWORD token : declaration) {
        const DWORD type = (token >> 29) & 7;
        if (token == D3DVSD_END())
            break;
        if (type == 2 && (token & 0x10000000)) {            // D3DVSD_SKIP: DWORDs
            offset += 4 * ((token >> 16) & 15);
            continue;
        }
        if (type != 2)
            continue;
        const DWORD dataType = (token >> 16) & 15;
        const DWORD reg = token & 31;
        E_element format = EL_FLOAT3;
        uint32_t bytes = 12;
        switch (dataType) {
        case D3DVSDT_FLOAT1: format = EL_FLOAT1, bytes = 4; break;
        case D3DVSDT_FLOAT2: format = EL_FLOAT2, bytes = 8; break;
        case D3DVSDT_FLOAT3: format = EL_FLOAT3, bytes = 12; break;
        case D3DVSDT_FLOAT4: format = EL_FLOAT4, bytes = 16; break;
        case D3DVSDT_D3DCOLOR: format = EL_COLOR, bytes = 4; break;
        case D3DVSDT_UBYTE4: format = EL_UBYTE4, bytes = 4; break;
        case D3DVSDT_SHORT2: format = EL_SHORT2, bytes = 4; break;
        case D3DVSDT_SHORT4: format = EL_SHORT4, bytes = 8; break;
        default: break;
        }
        const int location = reg < 16 ? registerLocation[reg] : -1;
        if (location >= 0) {
            l.attributes.push_back({static_cast<uint32_t>(location), offset, format});
            if (location == 1)
                l.flags |= F_NORMAL;
            else if (location == 2)
                l.flags |= F_DIFFUSE;
            else if (location == 3)
                l.flags |= F_SPECULAR;
        }
        offset += bytes;
    }
    return l;
}

// The fixed-function registers (D3DVSDE_*) as the shaders' locations.
const int kFixedRegisters[16] = {0, -1, -1, 1, -1, 2, 3, 4, 5, -1, -1, -1, -1, -1, -1, -1};

struct S_shader {
    std::vector<DWORD> declaration;
    S_layout layout;
};

// A vs.1.x function of the form the engine's sky uses: dp4 oPos.<c>, v0, c<n> for each component and
// mov oD0, v<k>. False for anything else.
bool ParseProgram(const DWORD *function, S_layout *layout, int *colorRegister)
{
    if (!function || (function[0] & 0xffff0000) != 0xfffe0000)
        return false;
    bool position[4] = {};
    *colorRegister = -1;
    for (const DWORD *t = function + 1; *t != 0x0000ffff; ) {
        const DWORD op = *t & 0xffff;
        if (op == 0xfffe) {                     // comment
            t += 1 + ((*t >> 16) & 0x7fff);
            continue;
        }
        if (op == 9 && (t[1] & 0x70000000) == 0x40000000) {     // dp4 oPos, ...
            const DWORD mask = (t[1] >> 16) & 15;
            const DWORD c = t[3] & 0x7ff;
            for (int i = 0; i < 4; ++i) {
                if (mask & (1u << i)) {
                    layout->rowRegister[i] = static_cast<int>(c);
                    position[i] = true;
                }
            }
            t += 4;
        } else if (op == 1 && (t[1] & 0x70000000) == 0x50000000) {   // mov oD0, v<k>
            *colorRegister = static_cast<int>(t[2] & 0x7ff);
            t += 3;
        } else {
            return false;
        }
    }
    return position[0] && position[1] && position[2] && position[3];
}

// One row of `format` as BGRA8.
void ToBgra(D3DFORMAT format, const uint8_t *src, uint32_t width, uint8_t *dst)
{
    auto expand = [](uint32_t v, int bits) { return static_cast<uint8_t>(bits ? (v * 255 + ((1u << bits) - 1) / 2) / ((1u << bits) - 1) : 255); };
    for (uint32_t x = 0; x < width; ++x, dst += 4) {
        uint32_t b = 0, g = 0, r = 0, a = 255;
        switch (format) {
        case D3DFMT_X8R8G8B8: b = src[x * 4], g = src[x * 4 + 1], r = src[x * 4 + 2]; break;
        case D3DFMT_R8G8B8: b = src[x * 3], g = src[x * 3 + 1], r = src[x * 3 + 2]; break;
        case D3DFMT_R5G6B5: {
            const uint32_t v = src[x * 2] | src[x * 2 + 1] << 8;
            b = expand(v & 31, 5), g = expand(v >> 5 & 63, 6), r = expand(v >> 11 & 31, 5);
            break;
        }
        case D3DFMT_X1R5G5B5:
        case D3DFMT_A1R5G5B5: {
            const uint32_t v = src[x * 2] | src[x * 2 + 1] << 8;
            b = expand(v & 31, 5), g = expand(v >> 5 & 31, 5), r = expand(v >> 10 & 31, 5);
            a = format == D3DFMT_A1R5G5B5 ? (v & 0x8000 ? 255 : 0) : 255;
            break;
        }
        case D3DFMT_A4R4G4B4:
        case D3DFMT_X4R4G4B4: {
            const uint32_t v = src[x * 2] | src[x * 2 + 1] << 8;
            b = expand(v & 15, 4), g = expand(v >> 4 & 15, 4), r = expand(v >> 8 & 15, 4);
            a = format == D3DFMT_A4R4G4B4 ? expand(v >> 12, 4) : 255;
            break;
        }
        case D3DFMT_A8: b = g = r = 0, a = src[x]; break;
        case D3DFMT_L8: b = g = r = src[x]; break;
        case D3DFMT_A8L8: b = g = r = src[x * 2], a = src[x * 2 + 1]; break;
        case D3DFMT_A4L4: b = g = r = expand(src[x] & 15, 4), a = expand(src[x] >> 4, 4); break;
        default: break;
        }
        dst[0] = static_cast<uint8_t>(b);
        dst[1] = static_cast<uint8_t>(g);
        dst[2] = static_cast<uint8_t>(r);
        dst[3] = static_cast<uint8_t>(a);
    }
}

// (LS3DF.ini WaterFrameBlend.) A texture's first level as brightness (0 - 1), averaged down in square blocks to at
// most kDriftWidth across: what an animation's frames are compared by. False for a format it cannot read or a level
// not filled yet.
constexpr UINT kDriftWidth = 128;
struct S_luma {
    int w = 0, h = 0;
    std::vector<float> v;
    float At(int x, int y) const { return v[static_cast<size_t>(((y % h) + h) % h) * w + ((x % w) + w) % w]; }
    // Bilinear, wrapped (texel centres at whole coordinates).
    float Sample(double x, double y) const
    {
        const double fx = std::floor(x), fy = std::floor(y);
        const int x0 = static_cast<int>(fx), y0 = static_cast<int>(fy);
        const float tx = static_cast<float>(x - fx), ty = static_cast<float>(y - fy);
        return (At(x0, y0) * (1 - tx) + At(x0 + 1, y0) * tx) * (1 - ty) + (At(x0, y0 + 1) * (1 - tx) + At(x0 + 1, y0 + 1) * tx) * ty;
    }
};

bool TextureLuma(const S_texture &t, S_luma *out)
{
    if (t.data.empty() || t.surfaces.empty())
        return false;
    const UINT w = t.surfaces[0].width, h = t.surfaces[0].height;
    const std::vector<uint8_t> &d = t.data[0];
    uint32_t rowBytes, rowCount;
    if (!w || !h || !FormatRows(t.format, w, h, &rowBytes, &rowCount) || d.size() < static_cast<size_t>(rowBytes) * rowCount)
        return false;
    std::vector<float> full(static_cast<size_t>(w) * h);
    const auto put = [&](UINT x, UINT y, uint32_t b, uint32_t g, uint32_t r) {
        full[static_cast<size_t>(y) * w + x] = (0.114f * b + 0.587f * g + 0.299f * r) / 255.0f;
    };
    switch (t.format) {
    case D3DFMT_DXT1:
    case D3DFMT_DXT2:
    case D3DFMT_DXT3:
    case D3DFMT_DXT4:
    case D3DFMT_DXT5: {
        // The colour block of each 4 x 4 (after the alpha block but in DXT1).
        const bool dxt1 = t.format == D3DFMT_DXT1;
        const size_t blockBytes = dxt1 ? 8 : 16;
        for (UINT by = 0; by < rowCount; ++by)
            for (UINT bx = 0; bx * blockBytes < rowBytes; ++bx) {
                const uint8_t *b = d.data() + static_cast<size_t>(by) * rowBytes + bx * blockBytes + (dxt1 ? 0 : 8);
                const uint32_t c0 = b[0] | b[1] << 8, c1 = b[2] | b[3] << 8;
                uint32_t p[4][3];
                for (int k = 0; k < 2; ++k) {
                    const uint32_t c = k ? c1 : c0;
                    p[k][0] = (c & 31) * 255 / 31, p[k][1] = (c >> 5 & 63) * 255 / 63, p[k][2] = (c >> 11) * 255 / 31;
                }
                for (int ch = 0; ch < 3; ++ch) {
                    if (!dxt1 || c0 > c1) {
                        p[2][ch] = (2 * p[0][ch] + p[1][ch]) / 3;
                        p[3][ch] = (p[0][ch] + 2 * p[1][ch]) / 3;
                    } else {
                        p[2][ch] = (p[0][ch] + p[1][ch]) / 2;
                        p[3][ch] = 0;
                    }
                }
                const uint32_t bits = b[4] | b[5] << 8 | b[6] << 16 | static_cast<uint32_t>(b[7]) << 24;
                for (UINT py = 0; py < 4; ++py)
                    for (UINT px = 0; px < 4; ++px) {
                        const UINT x = bx * 4 + px, y = by * 4 + py;
                        if (x < w && y < h) {
                            const uint32_t *c = p[bits >> (2 * (py * 4 + px)) & 3];
                            put(x, y, c[0], c[1], c[2]);
                        }
                    }
            }
        break;
    }
    case D3DFMT_A8R8G8B8:
    case D3DFMT_X8R8G8B8:
        for (UINT y = 0; y < h; ++y)
            for (UINT x = 0; x < w; ++x) {
                const uint8_t *px = d.data() + static_cast<size_t>(y) * rowBytes + x * 4;
                put(x, y, px[0], px[1], px[2]);
            }
        break;
    case D3DFMT_R8G8B8:
    case D3DFMT_R5G6B5:
    case D3DFMT_X1R5G5B5:
    case D3DFMT_A1R5G5B5:
    case D3DFMT_A4R4G4B4:
    case D3DFMT_X4R4G4B4:
    case D3DFMT_L8:
    case D3DFMT_A8L8:
    case D3DFMT_A4L4: {
        std::vector<uint8_t> row(static_cast<size_t>(w) * 4);
        for (UINT y = 0; y < h; ++y) {
            ToBgra(t.format, d.data() + static_cast<size_t>(y) * rowBytes, w, row.data());
            for (UINT x = 0; x < w; ++x)
                put(x, y, row[x * 4], row[x * 4 + 1], row[x * 4 + 2]);
        }
        break;
    }
    default:
        return false;
    }
    UINT block = 1;
    while (w / block > kDriftWidth && (w / block) % 2 == 0 && (h / block) % 2 == 0)
        block *= 2;
    out->w = static_cast<int>(w / block), out->h = static_cast<int>(h / block);
    out->v.assign(static_cast<size_t>(out->w) * out->h, 0.0f);
    for (UINT y = 0; y < h / block * block; ++y)
        for (UINT x = 0; x < w / block * block; ++x)
            out->v[static_cast<size_t>(y / block) * out->w + x / block] += full[static_cast<size_t>(y) * w + x];
    for (float &f : out->v)
        f /= static_cast<float>(block * block);
    return true;
}

// How far `b`'s picture lies from `a`'s, as one shift of the whole: `d` (texels) with b(p + d) nearest a(p), found
// from the brightness gradients (Lucas and Kanade) coarse to fine. False (d 0) when no shift matches much better
// than none: the frames change in place.
bool PictureShift(const S_luma &a, const S_luma &b, double d[2])
{
    d[0] = d[1] = 0;
    if (a.w != b.w || a.h != b.h || a.w < 4 || a.h < 4)
        return false;
    std::vector<std::pair<S_luma, S_luma>> levels{{a, b}};
    const auto half = [](const S_luma &s) {
        S_luma r;
        r.w = s.w / 2, r.h = s.h / 2;
        r.v.resize(static_cast<size_t>(r.w) * r.h);
        for (int y = 0; y < r.h; ++y)
            for (int x = 0; x < r.w; ++x)
                r.v[static_cast<size_t>(y) * r.w + x] =
                    (s.At(2 * x, 2 * y) + s.At(2 * x + 1, 2 * y) + s.At(2 * x, 2 * y + 1) + s.At(2 * x + 1, 2 * y + 1)) * 0.25f;
        return r;
    };
    while (levels.back().first.w > 32 && levels.back().first.h > 16 && levels.back().first.w % 2 == 0 && levels.back().first.h % 2 == 0)
        levels.push_back({half(levels.back().first), half(levels.back().second)});
    double dx = 0, dy = 0;
    for (size_t l = levels.size(); l-- > 0;) {
        const S_luma &la = levels[l].first, &lb = levels[l].second;
        if (l + 1 < levels.size())
            dx *= 2, dy *= 2;
        for (int iteration = 0; iteration < 10; ++iteration) {
            double sxx = 0, sxy = 0, syy = 0, sxt = 0, syt = 0;
            for (int y = 0; y < la.h; ++y)
                for (int x = 0; x < la.w; ++x) {
                    const double px = x + dx, py = y + dy;
                    const double gx = (lb.Sample(px + 1, py) - lb.Sample(px - 1, py)) * 0.5;
                    const double gy = (lb.Sample(px, py + 1) - lb.Sample(px, py - 1)) * 0.5;
                    const double e = lb.Sample(px, py) - la.At(x, y);
                    sxx += gx * gx, sxy += gx * gy, syy += gy * gy, sxt += gx * e, syt += gy * e;
                }
            const double det = sxx * syy - sxy * sxy;
            if (!(det > 1e-12 * (sxx + syy) * (sxx + syy)) || !(sxx + syy > 0))
                break;
            const double stepX = std::clamp(-(syy * sxt - sxy * syt) / det, -1.0, 1.0);
            const double stepY = std::clamp(-(sxx * syt - sxy * sxt) / det, -1.0, 1.0);
            dx += stepX, dy += stepY;
            if (std::abs(stepX) < 0.005 && std::abs(stepY) < 0.005)
                break;
        }
    }
    if (!std::isfinite(dx) || !std::isfinite(dy) || std::abs(dx) > a.w / 4.0 || std::abs(dy) > a.h / 4.0)
        return false;
    // (It must match clearly better than the opposite shift, which blurs as much between texels.)
    double shifted = 0, opposite = 0;
    for (int y = 0; y < a.h; ++y)
        for (int x = 0; x < a.w; ++x) {
            shifted += std::abs(b.Sample(x + dx, y + dy) - a.At(x, y));
            opposite += std::abs(b.Sample(x - dx, y - dy) - a.At(x, y));
        }
    if (!(shifted < 0.9 * opposite))
        return false;
    d[0] = dx, d[1] = dy;
    return true;
}

// The defaults Direct3D 8 starts a device with (render and stage states).
void DefaultStates(DWORD *rs, DWORD (*tss)[32], bool depth)
{
    std::fill(rs, rs + 256, 0u);
    rs[D3DRS_ZENABLE] = depth ? D3DZB_TRUE : D3DZB_FALSE;
    rs[D3DRS_FILLMODE] = D3DFILL_SOLID;
    rs[D3DRS_SHADEMODE] = D3DSHADE_GOURAUD;
    rs[D3DRS_ZWRITEENABLE] = TRUE;
    rs[D3DRS_LASTPIXEL] = TRUE;
    rs[D3DRS_SRCBLEND] = D3DBLEND_ONE;
    rs[D3DRS_DESTBLEND] = D3DBLEND_ZERO;
    rs[D3DRS_CULLMODE] = D3DCULL_CCW;
    rs[D3DRS_ZFUNC] = D3DCMP_LESSEQUAL;
    rs[D3DRS_ALPHAFUNC] = D3DCMP_ALWAYS;
    rs[D3DRS_FOGEND] = 0x3f800000;          // 1.0
    rs[D3DRS_FOGDENSITY] = 0x3f800000;
    rs[D3DRS_STENCILFUNC] = D3DCMP_ALWAYS;
    rs[D3DRS_STENCILMASK] = rs[D3DRS_STENCILWRITEMASK] = 0xffffffff;
    rs[D3DRS_TEXTUREFACTOR] = 0xffffffff;
    rs[D3DRS_CLIPPING] = TRUE;
    rs[D3DRS_LIGHTING] = TRUE;
    rs[D3DRS_COLORVERTEX] = TRUE;
    rs[D3DRS_LOCALVIEWER] = TRUE;
    rs[D3DRS_DIFFUSEMATERIALSOURCE] = D3DMCS_COLOR1;
    rs[D3DRS_SPECULARMATERIALSOURCE] = D3DMCS_COLOR2;
    rs[D3DRS_AMBIENTMATERIALSOURCE] = D3DMCS_MATERIAL;
    rs[D3DRS_EMISSIVEMATERIALSOURCE] = D3DMCS_MATERIAL;
    rs[D3DRS_MULTISAMPLEANTIALIAS] = TRUE;
    rs[D3DRS_MULTISAMPLEMASK] = 0xffffffff;
    rs[D3DRS_COLORWRITEENABLE] = 15;
    rs[D3DRS_POINTSIZE] = 0x3f800000;
    for (int s = 0; s < 8; ++s) {
        std::fill(tss[s], tss[s] + 32, 0u);
        tss[s][D3DTSS_COLOROP] = s == 0 ? D3DTOP_MODULATE : D3DTOP_DISABLE;
        tss[s][D3DTSS_COLORARG1] = D3DTA_TEXTURE;
        tss[s][D3DTSS_COLORARG2] = D3DTA_CURRENT;
        tss[s][D3DTSS_ALPHAOP] = s == 0 ? D3DTOP_SELECTARG1 : D3DTOP_DISABLE;
        tss[s][D3DTSS_ALPHAARG1] = D3DTA_TEXTURE;
        tss[s][D3DTSS_ALPHAARG2] = D3DTA_CURRENT;
        tss[s][D3DTSS_TEXCOORDINDEX] = static_cast<DWORD>(s);
        tss[s][D3DTSS_ADDRESSU] = tss[s][D3DTSS_ADDRESSV] = tss[s][D3DTSS_ADDRESSW] = D3DTADDRESS_WRAP;
        tss[s][D3DTSS_MAGFILTER] = tss[s][D3DTSS_MINFILTER] = D3DTEXF_POINT;
        tss[s][D3DTSS_MIPFILTER] = D3DTEXF_NONE;
        tss[s][D3DTSS_MAXANISOTROPY] = 1;
    }
}

class DeviceFixed final : public Device {
public:
    explicit DeviceFixed(Renderer *r) : renderer(r) {}

    // ---- the API and its adapters
    bool Open() override
    {
        Guard g(m);
        if (open)
            return true;
        open = sdl3::StartGpu();
        return open;
    }
    bool IsOpen() override { return open; }
    void Close() override { open = false; }
    UINT GetAdapterModeCount(UINT adapter) override
    {
        Guard g(m);
        Modes(adapter);
        return static_cast<UINT>(modes.size());
    }
    HRESULT EnumAdapterModes(UINT adapter, UINT mode, D3DDISPLAYMODE *displayMode) override
    {
        Guard g(m);
        Modes(adapter);
        if (mode >= modes.size())
            return D3DERR_INVALIDCALL;
        *displayMode = modes[mode];
        return D3D_OK;
    }
    // The adapter number's display: SDL's list's, the primary display when there is no such one.
    SDL_DisplayID Display(UINT adapter)
    {
        int count = 0;
        SDL_DisplayID *list = api.SDL_GetDisplays(&count);
        const SDL_DisplayID id = list && adapter < static_cast<UINT>(count) ? list[adapter] : 0;
        if (list)
            api.SDL_free(list);
        return id ? id : api.SDL_GetPrimaryDisplay();
    }
    int DisplayCount() override
    {
        if (!open)
            return 1;
        int count = 0;
        if (SDL_DisplayID *list = api.SDL_GetDisplays(&count))
            api.SDL_free(list);
        return count > 0 ? count : 1;
    }
    bool DisplayName(UINT adapter, char *name, size_t size) override
    {
        if (!size)
            return false;
        *name = 0;
        const char *text = open ? api.SDL_GetDisplayName(Display(adapter)) : nullptr;
        if (!text)
            return false;
        std::snprintf(name, size, "%s", text);
        return true;
    }
    bool DisplayOrigin(UINT adapter, int *x, int *y) override
    {
        *x = *y = 0;
        SDL_Rect bounds;
        if (!open || !api.SDL_GetDisplayBounds(Display(adapter), &bounds))
            return false;
        *x = bounds.x;
        *y = bounds.y;
        return true;
    }
    HRESULT GetAdapterDisplayMode(UINT adapter, D3DDISPLAYMODE *displayMode) override
    {
        displayMode->Width = 1024;
        displayMode->Height = 768;
        displayMode->RefreshRate = 60;
        displayMode->Format = D3DFMT_X8R8G8B8;
        if (open) {
            if (const SDL_DisplayMode *d = api.SDL_GetDesktopDisplayMode(Display(adapter))) {
                displayMode->Width = static_cast<UINT>(d->w);
                displayMode->Height = static_cast<UINT>(d->h);
                displayMode->RefreshRate = static_cast<UINT>(d->refresh_rate + 0.5f);
            }
        }
        return D3D_OK;
    }
    HRESULT GetAdapterIdentifier(UINT, DWORD, D3DADAPTER_IDENTIFIER8 *identifier) override
    {
        std::memset(identifier, 0, sizeof *identifier);
        std::strcpy(identifier->Driver, "SDL3.dll");
        std::strcpy(identifier->Description, "LS3DF fixed-function renderer");
        return D3D_OK;
    }
    HRESULT GetDeviceCaps(UINT, D3DDEVTYPE type, D3DCAPS8 *caps) override
    {
        std::memset(caps, 0, sizeof *caps);
        caps->DeviceType = type;
        caps->Caps2 = D3DCAPS2_FULLSCREENGAMMA;
        caps->DevCaps = D3DDEVCAPS_HWTRANSFORMANDLIGHT;
        caps->PrimitiveMiscCaps = 0x2 | 0x4 | 0x8 | 0x20 | 0x40 | 0x80;   // mask z, cull none/cw/ccw, colour write
        caps->RasterCaps = D3DPRASTERCAPS_FOGVERTEX | D3DPRASTERCAPS_FOGTABLE | 0x04000000 /* ZBIAS */ |
                           0x20000 /* MIPMAPLODBIAS */ | 0x10 /* ZTEST */ | 0x20000000 /* ANISOTROPY */;
        caps->ZCmpCaps = caps->AlphaCmpCaps = 0xff;
        caps->SrcBlendCaps = caps->DestBlendCaps = 0x1fff;
        caps->ShadeCaps = 0x8 | 0x200 | 0x4000 | 0x80000;    // Gouraud colour, specular, alpha, fog
        caps->TextureCaps = D3DPTEXTURECAPS_POW2 | 0x4 /* ALPHA */ | 0x2000 /* MIPMAP */ | 0x10000 /* PROJECTED */;
        caps->TextureFilterCaps = 0x100 | 0x200 | D3DPTFILTERCAPS_MINFANISOTROPIC | 0x10000 | 0x20000 |
                                  0x1000000 | 0x2000000;     // min / mip / mag point and linear
        caps->TextureAddressCaps = 0x1 | 0x2 | 0x4 | 0x8 | 0x20;
        caps->MaxTextureWidth = caps->MaxTextureHeight = 4096;
        caps->MaxTextureRepeat = 8192;
        caps->MaxTextureAspectRatio = 4096;
        caps->MaxAnisotropy = 16;
        caps->MaxVertexW = 1e10f;
        caps->GuardBandLeft = caps->GuardBandTop = -8192;
        caps->GuardBandRight = caps->GuardBandBottom = 8192;
        caps->FVFCaps = 8;                                    // texture coordinate sets
        caps->TextureOpCaps = D3DTEXOPCAPS_DISABLE | D3DTEXOPCAPS_SELECTARG1 | D3DTEXOPCAPS_SELECTARG2 |
                              D3DTEXOPCAPS_MODULATE | D3DTEXOPCAPS_MODULATE2X | D3DTEXOPCAPS_MODULATE4X |
                              D3DTEXOPCAPS_ADD | D3DTEXOPCAPS_ADDSIGNED | D3DTEXOPCAPS_ADDSIGNED2X |
                              D3DTEXOPCAPS_SUBTRACT | D3DTEXOPCAPS_ADDSMOOTH | D3DTEXOPCAPS_BLENDDIFFUSEALPHA |
                              D3DTEXOPCAPS_BLENDTEXTUREALPHA | D3DTEXOPCAPS_BLENDFACTORALPHA |
                              D3DTEXOPCAPS_BLENDTEXTUREALPHAPM | D3DTEXOPCAPS_BLENDCURRENTALPHA |
                              D3DTEXOPCAPS_MODULATEALPHA_ADDCOLOR | D3DTEXOPCAPS_MODULATECOLOR_ADDALPHA |
                              D3DTEXOPCAPS_MODULATEINVALPHA_ADDCOLOR | D3DTEXOPCAPS_MODULATEINVCOLOR_ADDALPHA |
                              D3DTEXOPCAPS_BUMPENVMAP | D3DTEXOPCAPS_DOTPRODUCT3;
        caps->MaxTextureBlendStages = kStages;
        caps->MaxSimultaneousTextures = kStages;
        caps->VertexProcessingCaps = 0x1 | 0x2 | 0x8 | 0x10 | 0x20;   // texgen, colour material, local viewer
        caps->MaxActiveLights = kMaxLights;
        caps->MaxPointSize = 1;
        caps->MaxPrimitiveCount = 0xfffff;
        caps->MaxVertexIndex = 0xffff;
        caps->MaxStreams = 1;
        caps->MaxStreamStride = 256;
        caps->VertexShaderVersion = D3DVS_VERSION(1, 1);
        caps->MaxVertexShaderConst = 96;
        return D3D_OK;
    }
    HRESULT CheckDeviceFormat(UINT, D3DDEVTYPE, D3DFORMAT, DWORD usage, D3DRESOURCETYPE resourceType,
                              D3DFORMAT format) override
    {
        if (usage & D3DUSAGE_DEPTHSTENCIL)
            return format == D3DFMT_D16 || format == D3DFMT_D24S8 || format == D3DFMT_D24X8 || format == D3DFMT_D32
                       ? D3D_OK : D3DERR_NOTAVAILABLE;
        if (usage & D3DUSAGE_RENDERTARGET)
            return format == D3DFMT_X8R8G8B8 || format == D3DFMT_A8R8G8B8 ? D3D_OK : D3DERR_NOTAVAILABLE;
        if (resourceType != D3DRTYPE_TEXTURE && resourceType != D3DRTYPE_SURFACE)
            return D3DERR_NOTAVAILABLE;
        bool convert;
        const E_gpuFormat f = GpuFormat(format, &convert);
        if (f == GF_NONE || (made && !renderer->SupportsFormat(f)))
            return D3DERR_NOTAVAILABLE;
        return D3D_OK;
    }
    HRESULT CheckDepthStencilMatch(UINT, D3DDEVTYPE, D3DFORMAT, D3DFORMAT, D3DFORMAT) override { return D3D_OK; }
    HRESULT CheckDeviceMultiSampleType(UINT, D3DDEVTYPE, D3DFORMAT, BOOL, D3DMULTISAMPLE_TYPE samples) override
    {
        // (A renderer settles on what the GPU can do when the device is made.)
        return samples == D3DMULTISAMPLE_NONE || samples == D3DMULTISAMPLE_2_SAMPLES || samples == D3DMULTISAMPLE_4_SAMPLES ||
                       samples == D3DMULTISAMPLE_8_SAMPLES
                   ? D3D_OK : D3DERR_NOTAVAILABLE;
    }

    // ---- the device
    HRESULT CreateDevice(UINT, D3DDEVTYPE, HWND focusWindow, DWORD, D3DPRESENT_PARAMETERS *params) override
    {
        Guard g(m);
        if (!open || made)
            return D3DERR_INVALIDCALL;
        renderer->stats = &stats;
        if (!renderer->MakeDevice(params->hDeviceWindow ? params->hDeviceWindow : focusWindow))
            return D3DERR_NOTAVAILABLE;
        made = true;
        if (!MakeTargets(*params)) {
            ReleaseDevice();
            return D3DERR_OUTOFVIDEOMEMORY;
        }
        ResetState();
        return D3D_OK;
    }
    bool HasDevice() override { return made; }
    void ReleaseDevice() override
    {
        Guard g(m);
        if (!made)
            return;
        renderer->WaitIdle();
        DropFrame();
        renderer->ReleaseTargets();
        // (Textures keep their bytes; their GPU copies go with the device.)
        DropDeadTextures();
        for (S_texture *t : liveTextures) {
            if (t->gpu)
                renderer->ReleaseTexture(t->gpu);
            t->gpu = nullptr;
            t->dirty = true, ++t->version;
        }
        renderer->ReleaseDevice();
        made = false;
    }
    HRESULT Reset(D3DPRESENT_PARAMETERS *params) override
    {
        Guard g(m);
        if (!made)
            return D3DERR_INVALIDCALL;
        renderer->WaitIdle();
        DropFrame();
        renderer->ReleaseTargets();
        if (!MakeTargets(*params))
            return D3DERR_OUTOFVIDEOMEMORY;
        ResetState();
        return D3D_OK;
    }
    HRESULT TestCooperativeLevel() override { return made ? D3D_OK : D3DERR_DEVICELOST; }
    bool BorderlessFullScreen() override { return made && !present.Windowed; }
    bool DesktopFullScreen() override { return true; }
    bool CubicLightmaps() override { return Enhancements().bicubicLightmaps; }
    bool SoftParticles() override { return Enhancements().softParticles; }
    void MarkParticles(bool on) override
    {
        Guard g(m);
        particles = on;
    }
    bool LodFades() override { return Enhancements().lodFades; }
    void MarkDither(float from, float to) override
    {
        Guard g(m);
        ditherFrom = from;
        ditherTo = to;
    }
    void MarkLightmap(Texture *texture) override
    {
        Guard g(m);
        if (texture)
            reinterpret_cast<S_texture *>(texture)->lightmap = true;
    }
    bool SunShadows() override { return Enhancements().sunShadows && renderer->sunMap; }
    // A caster with its vertices, a volume, and some triangles (each list's indices in range; cutouts with a texture
    // and texture coordinates).
    static bool SunCasterValid(const S_sunCaster &c)
    {
        if (!c.vertices || !c.numVertices || c.numVertices > 65536 || !(c.depth > 0.0f))
            return false;
        const auto inRange = [&c](const uint16_t *indices, uint32_t n) {
            for (uint32_t k = 0; k < n; ++k)
                if (indices[k] >= c.numVertices)
                    return false;
            return true;
        };
        bool any = false;
        if (c.indices) {
            if (!inRange(c.indices, c.numIndices))
                return false;
            any = c.numIndices >= 3;
        }
        if (c.numCutouts) {
            if (!c.cutouts || !c.uvs)
                return false;
            for (uint32_t k = 0; k < c.numCutouts; ++k) {
                const S_sunCutout &t = c.cutouts[k];
                if (!t.texture || (t.numIndices && !t.indices) || !inRange(t.indices, t.numIndices))
                    return false;
                any = any || t.numIndices >= 3;
            }
        }
        return any;
    }
    // A cutout's draw into the map: its texture's alpha tested as the scene's alpha-tested draws are (above one half
    // passes).
    static S_pixelUniforms CutoutUniforms()
    {
        S_pixelUniforms pu = {};
        pu.colorStage[0] = {D3DTOP_SELECTARG1, D3DTA_TEXTURE, 0, 1};
        pu.alphaStage[0] = {D3DTOP_SELECTARG1, D3DTA_TEXTURE, 0, 0};
        pu.colorStage[1] = {D3DTOP_DISABLE, 0, 0, 0};
        pu.pixelFlags = {0, 0, D3DCMP_GREATEREQUAL, 128};
        return pu;
    }
    static constexpr S_samplerKey kCutoutSampler = {D3DTEXF_LINEAR, D3DTEXF_LINEAR, D3DTEXF_LINEAR, D3DTADDRESS_WRAP,
                                                    D3DTADDRESS_WRAP, 0, 0};
    // (LS3DF.ini SunShadows.) Each caster into a tile of the map: in the light's space, its x and y fitted to the
    // tile, its z as the frame's depth range along the light (every caster and volume in it); for the draws that
    // take the shadows, where each tile is and each volume (the engine's projected shadow's).
    bool SetSunShadows(const D3DMATRIX &light, const S_sunCaster *casters, int count) override
    {
        Guard g(m);
        S_sunShadows &sun = frame.sun;
        if (!made || !SunShadows() || sun.count || !casters || count <= 0)
            return false;
        count = std::min(count, kMaxSunCasters);
        struct S_box {
            float x0, y0, x1, y1;
            size_t first;                   // its vertices in `lightVertices`
            bool ok;
        };
        S_box boxes[kMaxSunCasters];
        std::vector<float> &lightVertices = sunScratch;
        lightVertices.clear();
        float zMin = FLT_MAX, zMax = -FLT_MAX;
        for (int i = 0; i < count; ++i) {
            const S_sunCaster &c = casters[i];
            S_box &b = boxes[i];
            b = {FLT_MAX, FLT_MAX, -FLT_MAX, -FLT_MAX, lightVertices.size(), false};
            if (!SunCasterValid(c))
                continue;
            float casterMin = FLT_MAX;
            for (uint32_t v = 0; v < c.numVertices; ++v) {
                const float *p = c.vertices + static_cast<size_t>(v) * 4;
                const float x = p[0] * light.m[0][0] + p[1] * light.m[1][0] + p[2] * light.m[2][0] + light.m[3][0];
                const float y = p[0] * light.m[0][1] + p[1] * light.m[1][1] + p[2] * light.m[2][1] + light.m[3][1];
                const float z = p[0] * light.m[0][2] + p[1] * light.m[1][2] + p[2] * light.m[2][2] + light.m[3][2];
                lightVertices.insert(lightVertices.end(), {x, y, z});
                b.x0 = std::min(b.x0, x);
                b.y0 = std::min(b.y0, y);
                b.x1 = std::max(b.x1, x);
                b.y1 = std::max(b.y1, y);
                casterMin = std::min(casterMin, z);
                zMax = std::max(zMax, z);
            }
            if (!(b.x1 - b.x0 > 1e-4f) || !(b.y1 - b.y0 > 1e-4f) || !std::isfinite(b.x1 - b.x0) || !std::isfinite(b.y1 - b.y0))
                continue;
            b.ok = true;
            zMin = std::min(zMin, std::min(casterMin, c.start));
            zMax = std::max(zMax, c.start + c.depth);       // (no volume reaches past the map's far depth)
        }
        if (!(zMax > zMin) || !std::isfinite(zMax - zMin))
            return false;
        constexpr float kBias = 0.05f;                      // metres along the light: nearer than this is not behind
        zMin -= 0.01f;
        zMax += 0.01f + kBias;
        const float zScale = 1.0f / (zMax - zMin);
        S_shadowUniforms &u = sun.uniforms;
        u = {};
        u.sun = {static_cast<float>(count), zMin, zScale, kBias * zScale};
        // (The tile's edge texels stay clear: the filter's footprint reaches 2 past a point.)
        constexpr float kSpan = kSunTile - 6.0f;
        static const S_layout kCasterLayout = LayoutOfFvf(D3DFVF_XYZRHW);
        static const S_layout kCutoutLayout = LayoutOfFvf(D3DFVF_XYZRHW | D3DFVF_TEX1);
        uint32_t cutoutUniforms = ~0u;
        S_vertexUniforms vu = {};
        vu.mode = {1, 0, 0, 0};
        vu.viewport = {0, 0, 2.0f / kSunMapSize, -2.0f / kSunMapSize};
        vu.pixelOffset = {0, 0, 0, 1};
        S_pixelUniforms pu = {};
        pu.colorStage[0] = {D3DTOP_SELECTARG1, D3DTA_DIFFUSE, 0, 0};
        pu.alphaStage[0] = {D3DTOP_SELECTARG1, D3DTA_DIFFUSE, 0, 0};
        pu.colorStage[1] = {D3DTOP_DISABLE, 0, 0, 0};
        const uint32_t vertexUniforms = AddUniforms(frame.vertexBlocks, vu), pixelUniforms = AddUniforms(frame.pixelBlocks, pu);
        std::vector<float> tileVertices;
        for (int i = 0; i < count; ++i) {
            const S_sunCaster &c = casters[i];
            const S_box &b = boxes[i];
            if (!b.ok) {
                u.casterTile[i] = {1, 1, 0, 0};         // (nowhere)
                continue;
            }
            const float tx = static_cast<float>((i % kSunTiles) * kSunTile), ty = static_cast<float>((i / kSunTiles) * kSunTile);
            const float sx = kSpan / (b.x1 - b.x0), sy = kSpan / (b.y1 - b.y0);
            const F4 map = {sx, sy, tx + 3 - b.x0 * sx, ty + 3 - b.y0 * sy};
            u.casterMap[i] = map;
            u.casterTile[i] = {tx + 1, ty + 1, tx + kSunTile - 3, ty + kSunTile - 3};
            u.casterFade[i] = {c.start, 1.0f / c.depth, std::min(std::max(c.intensity, 0.0f), 1.0f),
                               c.opacity > 0.9999f ? 2.0f : std::sqrt(std::max(c.opacity, 0.0f))};
            // The caster pre-transformed into its tile (x, y in the map's pixels, z its depth, rhw 1; with cutouts,
            // then u, v).
            const bool cut = c.numCutouts != 0;
            const size_t stride = cut ? 6 : 4;
            tileVertices.resize(static_cast<size_t>(c.numVertices) * stride);
            for (uint32_t v = 0; v < c.numVertices; ++v) {
                const float *p = &lightVertices[b.first + static_cast<size_t>(v) * 3];
                float *t = &tileVertices[static_cast<size_t>(v) * stride];
                t[0] = p[0] * map.x + map.z;
                t[1] = p[1] * map.y + map.w;
                t[2] = (p[2] - zMin) * zScale;
                t[3] = 1;
                if (cut) {
                    t[4] = c.uvs[static_cast<size_t>(v) * 2];
                    t[5] = c.uvs[static_cast<size_t>(v) * 2 + 1];
                }
            }
            const uint32_t vertexOffset = AddVertices(tileVertices.data(), tileVertices.size() * 4, static_cast<uint32_t>(stride * 4));
            const auto draw = [&](const uint16_t *indices, uint32_t numIndices, S_texture *texture) {
                if (numIndices < 3)
                    return;
                S_command cmd;
                cmd.vertexOffset = vertexOffset;
                cmd.indexed = true;
                cmd.indexOffset = static_cast<uint32_t>(frame.indices.size());
                frame.indices.insert(frame.indices.end(), indices, indices + numIndices);
                if (frame.indices.size() & 1)
                    frame.indices.push_back(0);
                cmd.count = numIndices - numIndices % 3;
                cmd.layout = cut ? &kCutoutLayout : &kCasterLayout;
                cmd.key.layout = cmd.layout->Key();
                cmd.key.stride = static_cast<uint32_t>(stride * 4);
                cmd.key.primitive = D3DPT_TRIANGLELIST;
                cmd.key.writeMask = 0;
                cmd.key.depthTest = 1;
                cmd.key.depthWrite = 1;
                cmd.key.depthFunc = D3DCMP_LESSEQUAL;
                cmd.key.cull = D3DCULL_NONE;
                cmd.key.fill = D3DFILL_SOLID;
                for (int s = 0; s < kStages; ++s)
                    cmd.samplers[s] = Sampler(s);
                cmd.viewport = {0, 0, static_cast<float>(kSunMapSize), static_cast<float>(kSunMapSize), 0, 1};
                cmd.scissor = {static_cast<int>(tx), static_cast<int>(ty), kSunTile, kSunTile};
                cmd.vertexUniforms = vertexUniforms;
                cmd.pixelUniforms = pixelUniforms;
                if (texture) {
                    // (Held until the frame runs, as a draw's.)
                    ++texture->refs;
                    cmd.textures[0] = texture;
                    cmd.samplers[0] = kCutoutSampler;
                    if (cutoutUniforms == ~0u)
                        cutoutUniforms = AddUniforms(frame.pixelBlocks, CutoutUniforms());
                    cmd.pixelUniforms = cutoutUniforms;
                }
                sun.commands.push_back(cmd);
            };
            if (c.indices)
                draw(c.indices, c.numIndices, nullptr);
            for (uint32_t k = 0; k < c.numCutouts; ++k) {
                S_texture *t = reinterpret_cast<S_texture *>(c.cutouts[k].texture);
                if (t->refs)
                    draw(c.cutouts[k].indices, c.cutouts[k].numIndices, t);
            }
        }
        sun.count = static_cast<uint32_t>(count);
        sunLight = light;
        shadowViewKnown = false;
        return true;
    }
    void MarkShadowReceiver(uint32_t low, uint32_t high) override
    {
        Guard g(m);
        receiver[0] = low;
        receiver[1] = high;
    }
    bool WaterSurfaces() override
    {
        return (Enhancements().waterReflections && renderer->reflection) || (Enhancements().waterShoreline && renderer->sceneDepth) ||
               Enhancements().waterMotion || Enhancements().waterGlint || Enhancements().waterFrameBlend;
    }
    void MarkWater(bool on) override
    {
        Guard g(m);
        waterMark = on;
        if (!on) {
            stillMark = false;
            frameCurrent = frameNext = nullptr;
        }
    }
    void MarkWaterFrame(Texture *current, Texture *next, float fraction) override
    {
        Guard g(m);
        frameCurrent = reinterpret_cast<S_texture *>(current);
        frameNext = reinterpret_cast<S_texture *>(next);
        frameFraction = fraction;
    }
    void MarkStillWater(const S_stillWater &water) override
    {
        Guard g(m);
        stillWater = water;
        stillMark = true;
    }
    HRESULT Present() override
    {
        Guard g(m);
        if (!made)
            return D3DERR_INVALIDCALL;
        // (Diagnostics: the present's begin and end, whichever way it returns.)
        struct S_marks {
            uint32_t id;
            explicit S_marks(uint32_t present) : id(present) { diag::Mark(diag::EV_PRESENT_BEGIN, id); }
            ~S_marks() { diag::Mark(diag::EV_PRESENT_END, id); }
        } marks(++presents);
        using Clock = std::chrono::steady_clock;
        const auto start = Clock::now();
        stats.draws += frame.commands.size();
        stats.vertexBytes += frame.vertices.size() + frame.indices.size() * 2;
        if (!RunFrame())
            return D3DERR_DRIVERINTERNALERROR;
        const auto built = Clock::now();
        stats.build += built - start;
        const auto acquired = stats.acquire;
        // (Direct3D has a gamma ramp in full screen only.)
        renderer->Present(rampActive && !present.Windowed ? &gamma : nullptr);
        occlusionDone = false;
        sceneOver = false;
        backBufferDrawn = false;
        // Every 5 seconds, what a frame cost (LS3DF.ini SDLGPUStats).
        const auto now = Clock::now();
        const auto toMs = [](Clock::duration d) { return std::chrono::duration<float, std::milli>(d).count(); };
        if (stats.frames < std::size(stats.samples))
            stats.samples[stats.frames] = {stats.frames ? toMs(start - stats.last) : 0, toMs(built - start), toMs(now - built),
                                           toMs(stats.acquire - acquired)};
        if (stats.frames++ == 0) {
            stats.since = now;
        } else {
            const auto gap = now - stats.last;
            stats.worst = std::max(stats.worst, gap);
            if (gap > std::chrono::milliseconds(20))
                ++stats.slow;
            const float ms = toMs(gap);
            ++stats.gaps[ms < 6 ? 0 : ms < 14 ? 1 : ms < 20 ? 2 : ms < 30 ? 3 : ms < 40 ? 4 : 5];
        }
        stats.last = now;
        if (now - stats.since >= std::chrono::seconds(5)) {
            const double n = static_cast<double>(stats.frames);
            auto ms = [&](Clock::duration d) { return std::chrono::duration<double, std::milli>(d).count() / n; };
            Trace("frames: %.0f, %.2f ms apart, worst %.1f ms, %zu over 20 ms; building %.2f ms, waiting for the swapchain %.2f ms, for uploads %.2f ms; "
                  "%.0f draws, %.2f MB of vertices; %.1f upload batches, %.2f MB",
                  n, ms(now - stats.since), std::chrono::duration<double, std::milli>(stats.worst).count(), stats.slow, ms(stats.build), ms(stats.acquire), ms(stats.uploadWait), stats.draws / n,
                  stats.vertexBytes / n / 1048576.0, stats.uploadBatches / n, stats.uploadBytes / n / 1048576.0);
            Trace("  frames apart under 6 / 14 / 20 / 30 / 40 ms / longer: %zu %zu %zu %zu %zu %zu", stats.gaps[0], stats.gaps[1],
                  stats.gaps[2], stats.gaps[3], stats.gaps[4], stats.gaps[5]);
            char line[1024];
            int used = 0;
            for (const auto &s : stats.samples)
                used += std::snprintf(line + used, sizeof line - used, " %.1f+%.1f+%.1f(%.1f)", s.work, s.build, s.present, s.acquire);
            Trace("  the first frames, game+building+present(of it the swapchain):%s", line);
            // (LS3DF.ini WaterReflections, WaterShoreline: what became of the water's draws.)
            const S_waterStats &w = waterStats;
            if (w.marked)
                Trace("  water: %.1f draws a frame, %.1f faded at the shore, %.1f flat; %u of the frames reflect (%.0f draws "
                      "mirrored, %.1f water draws read it); not reflected a frame: %.1f not in the scene, %.1f blended "
                      "otherwise, %.1f with more stages, %.1f without triangles, %.1f not flat (the largest: %.2f m apart "
                      "over %.1f m), %.1f too near or behind",
                      w.marked / n, w.shore / n, w.candidates / n, w.reflections,
                      w.reflections ? static_cast<double>(w.mirrored) / w.reflections : 0.0, w.readers / n,
                      w.refused[WATER_NOT_SCENE] / n, w.refused[WATER_BLEND] / n, w.refused[WATER_STAGES] / n,
                      w.refused[WATER_NO_TRIANGLES] / n, w.refused[WATER_NOT_FLAT] / n, w.unevenSpread, w.unevenSize,
                      w.refused[WATER_CAMERA] / n);
            if (w.still)
                Trace("  still water: %.1f draws a frame, %.1f moving, %.1f glinting", w.still / n, w.moving / n, w.glinting / n);
            if (w.animated)
                Trace("  animated water: %.1f draws a frame, %.1f fading between frames, %.1f gliding with their pictures' "
                      "drift (%u frame pairs measured)", w.animated / n, w.blended / n, w.drifting / n, w.measured);
            // (LS3DF.ini LodFades: the draws of models cross-fading between two levels of detail.)
            if (Enhancements().lodFades)
                Trace("  level-of-detail fades: %.1f draws a frame cross-fading", ditherDraws / n);
            ditherDraws = 0;
            waterStats = {};
            stats = {};
        }
        return D3D_OK;
    }
    void SetGammaRamp(DWORD, const D3DGAMMARAMP *ramp) override
    {
        Guard g(m);
        gamma = *ramp;
        // (An identity shows the picture as it is, with no pass through the table.)
        uint8_t texels[1024];
        RampTexels(gamma, texels);
        rampActive = false;
        for (int i = 0; i < 256; ++i)
            rampActive = rampActive || texels[i * 4] != i || texels[i * 4 + 1] != i || texels[i * 4 + 2] != i;
    }
    void GetGammaRamp(D3DGAMMARAMP *ramp) override
    {
        Guard g(m);
        *ramp = gamma;
    }

    // ---- frame
    HRESULT BeginScene() override { return D3D_OK; }
    HRESULT EndScene() override { return D3D_OK; }
    HRESULT Clear(DWORD count, const D3DRECT *rects, DWORD flags, D3DCOLOR color, float z, DWORD) override
    {
        Guard g(m);
        if (!made)
            return D3DERR_INVALIDCALL;
        // Each rectangle (none: the viewport), within the viewport.
        std::vector<D3DRECT> areas;
        const LONG vx = static_cast<LONG>(viewport.X), vy = static_cast<LONG>(viewport.Y);
        const D3DRECT whole = {vx, vy, vx + static_cast<LONG>(viewport.Width), vy + static_cast<LONG>(viewport.Height)};
        if (!count || !rects)
            areas.push_back(whole);
        for (DWORD i = 0; rects && i < count; ++i) {
            D3DRECT r = {std::max(rects[i].x1, whole.x1), std::max(rects[i].y1, whole.y1),
                         std::min(rects[i].x2, whole.x2), std::min(rects[i].y2, whole.y2)};
            if (r.x2 > r.x1 && r.y2 > r.y1)
                areas.push_back(r);
        }
        const bool target = (flags & D3DCLEAR_TARGET) != 0, depthClear = (flags & D3DCLEAR_ZBUFFER) && depth;
        if (!target && !depthClear)
            return D3D_OK;
        if (depthClear) {
            SplitForOcclusion();
            // (After the scene, what follows has its own depth: the weapon in the hand, the HUD. A clear before it
            // starts the frame.)
            if (frame.occlusion.active) {
                if (!sceneOver)
                    sceneEnd = static_cast<uint32_t>(frame.commands.size());
                sceneOver = true;
            }
        }
        for (const D3DRECT &r : areas) {
            struct V {
                float x, y, z, rhw;
                DWORD color;
            } quad[6];
            const float x1 = static_cast<float>(r.x1) - 0.5f, y1 = static_cast<float>(r.y1) - 0.5f;
            const float x2 = static_cast<float>(r.x2) - 0.5f, y2 = static_cast<float>(r.y2) - 0.5f;
            const float zz = viewport.MinZ + z * (viewport.MaxZ - viewport.MinZ);
            quad[0] = {x1, y1, zz, 1, color};
            quad[1] = {x2, y1, zz, 1, color};
            quad[2] = {x1, y2, zz, 1, color};
            quad[3] = {x2, y1, zz, 1, color};
            quad[4] = {x2, y2, zz, 1, color};
            quad[5] = {x1, y2, zz, 1, color};
            S_command c;
            c.vertexOffset = AddVertices(quad, sizeof quad, sizeof quad[0]);
            c.count = 6;
            static const S_layout kClearLayout = LayoutOfFvf(D3DFVF_XYZRHW | D3DFVF_DIFFUSE);
            c.layout = &kClearLayout;
            c.key.layout = kClearLayout.Key();
            c.key.stride = sizeof quad[0];
            c.key.primitive = D3DPT_TRIANGLELIST;
            c.key.writeMask = target ? 15 : 0;
            c.key.depthTest = depth ? 1 : 0;
            c.key.depthWrite = depthClear ? 1 : 0;
            c.key.depthFunc = D3DCMP_ALWAYS;
            c.key.cull = D3DCULL_NONE;
            c.key.fill = D3DFILL_SOLID;
            c.clearsDepth = depthClear && r.x1 <= 0 && r.y1 <= 0 && r.x2 >= static_cast<LONG>(present.BackBufferWidth) &&
                            r.y2 >= static_cast<LONG>(present.BackBufferHeight);
            for (int s = 0; s < kStages; ++s)
                c.samplers[s] = Sampler(s);
            c.viewport = {0, 0, static_cast<float>(present.BackBufferWidth), static_cast<float>(present.BackBufferHeight), 0, 1};
            c.scissor = {0, 0, static_cast<int>(present.BackBufferWidth), static_cast<int>(present.BackBufferHeight)};
            S_vertexUniforms vu = {};
            vu.mode = {1, 0, 0, F_DIFFUSE};
            vu.viewport = {0, 0, 2.0f / present.BackBufferWidth, -2.0f / present.BackBufferHeight};
            vu.pixelOffset = {0, 0, 0, 1};
            S_pixelUniforms pu = {};
            pu.colorStage[0] = {D3DTOP_SELECTARG1, D3DTA_DIFFUSE, 0, 0};
            pu.alphaStage[0] = {D3DTOP_SELECTARG1, D3DTA_DIFFUSE, 0, 0};
            pu.colorStage[1] = {D3DTOP_DISABLE, 0, 0, 0};
            c.vertexUniforms = AddUniforms(frame.vertexBlocks, vu);
            c.pixelUniforms = AddUniforms(frame.pixelBlocks, pu);
            frame.commands.push_back(c);
        }
        return D3D_OK;
    }
    UINT GetAvailableTextureMem() override { return 512u << 20; }
    HRESULT ResourceManagerDiscardBytes(DWORD) override { return D3D_OK; }

    // ---- states
    HRESULT SetRenderState(D3DRENDERSTATETYPE state, DWORD value) override
    {
        if (static_cast<DWORD>(state) < 256)
            rs[state] = value;
        return D3D_OK;
    }
    HRESULT GetRenderState(D3DRENDERSTATETYPE state, DWORD *value) override
    {
        *value = static_cast<DWORD>(state) < 256 ? rs[state] : 0;
        return D3D_OK;
    }
    HRESULT SetTextureStageState(DWORD stage, D3DTEXTURESTAGESTATETYPE type, DWORD value) override
    {
        if (stage < 8 && static_cast<DWORD>(type) < 32)
            tss[stage][type] = value;
        return D3D_OK;
    }
    HRESULT SetTexture(DWORD stage, Texture *texture) override
    {
        Guard g(m);
        if (stage >= 8)
            return D3DERR_INVALIDCALL;
        S_texture *t = reinterpret_cast<S_texture *>(texture);
        if (t)
            ++t->refs;
        if (textures[stage])
            Release(reinterpret_cast<Texture *>(textures[stage]));
        textures[stage] = t;
        return D3D_OK;
    }
    HRESULT SetTransform(D3DTRANSFORMSTATETYPE state, const D3DMATRIX *matrix) override
    {
        const uint32_t s = static_cast<uint32_t>(state);
        if (s == D3DTS_VIEW)
            view = *matrix;
        else if (s == D3DTS_PROJECTION)
            projection = *matrix;
        else if (s >= D3DTS_TEXTURE0 && s < D3DTS_TEXTURE0 + 8)
            textureMatrix[s - D3DTS_TEXTURE0] = *matrix;
        else if (s == 256)
            world = *matrix;
        return D3D_OK;
    }
    HRESULT SetViewport(const D3DVIEWPORT8 *v) override
    {
        viewport = *v;
        return D3D_OK;
    }
    HRESULT SetMaterial(const D3DMATERIAL8 *material) override
    {
        currentMaterial = *material;
        return D3D_OK;
    }
    HRESULT SetLight(DWORD index, const D3DLIGHT8 *light) override
    {
        Guard g(m);
        lights[index].light = *light;
        return D3D_OK;
    }
    HRESULT LightEnable(DWORD index, BOOL enable) override
    {
        Guard g(m);
        auto l = lights.find(index);
        if (l == lights.end()) {
            // A light never set: Direct3D's default, white and directional along +z.
            D3DLIGHT8 d = {};
            d.Type = D3DLIGHT_DIRECTIONAL;
            d.Diffuse = {1, 1, 1, 0};
            d.Direction = {0, 0, 1};
            l = lights.emplace(index, S_light{d, false, 0}).first;
        }
        if (enable && !l->second.on)
            l->second.order = ++lightOrder;
        l->second.on = enable != FALSE;
        return D3D_OK;
    }
    HRESULT CreateVertexShader(const DWORD *declaration, const DWORD *function, DWORD *handle, DWORD) override
    {
        Guard g(m);
        S_shader s;
        if (declaration) {
            for (const DWORD *d = declaration;; ++d) {
                s.declaration.push_back(*d);
                if (*d == D3DVSD_END())
                    break;
            }
        }
        if (function) {
            int colorRegister = -1;
            if (!ParseProgram(function, &s.layout, &colorRegister))
                return D3DERR_INVALIDCALL;
            int map[16];
            std::fill(map, map + 16, -1);
            map[0] = 0;
            if (colorRegister >= 0 && colorRegister < 16)
                map[colorRegister] = 2;
            S_layout parsed = LayoutOfDeclaration(s.declaration, map);
            std::copy(s.layout.rowRegister, s.layout.rowRegister + 4, parsed.rowRegister);
            parsed.programmable = true;
            s.layout = parsed;
        } else {
            s.layout = LayoutOfDeclaration(s.declaration, kFixedRegisters);
        }
        nextShader += 2;
        *handle = nextShader;               // (odd: Direct3D 8's shader handles are; FVF codes are even)
        shaders[*handle] = s;
        return D3D_OK;
    }
    HRESULT SetVertexShader(DWORD handle) override
    {
        vertexFormat = handle;
        return D3D_OK;
    }
    HRESULT SetVertexShaderConstant(DWORD reg, const void *data, DWORD count) override
    {
        for (DWORD i = 0; i < count && reg + i < 96; ++i)
            std::memcpy(&constants[reg + i], static_cast<const float *>(data) + 4 * i, 16);
        return D3D_OK;
    }
    HRESULT SetStreamSource(UINT stream, VertexBuffer *buffer, UINT stride) override
    {
        Guard g(m);
        if (stream != 0)
            return D3D_OK;
        Hold(stream0, reinterpret_cast<S_buffer *>(buffer));
        streamStride = stride;
        return D3D_OK;
    }
    HRESULT SetIndices(IndexBuffer *buffer, UINT baseVertexIndex) override
    {
        Guard g(m);
        Hold(indices, reinterpret_cast<S_buffer *>(buffer));
        baseVertex = baseVertexIndex;
        return D3D_OK;
    }

    // ---- drawing
    HRESULT DrawIndexedPrimitive(D3DPRIMITIVETYPE type, UINT minIndex, UINT numVertices, UINT startIndex,
                                 UINT primitiveCount) override
    {
        Guard g(m);
        if (!made || !stream0 || !indices || !streamStride)
            return D3DERR_INVALIDCALL;
        const uint32_t n = PrimitiveVertices(type, primitiveCount);
        const size_t indexBytes = indices->format == D3DFMT_INDEX32 ? 4 : 2;
        if ((static_cast<size_t>(startIndex) + n) * indexBytes > indices->data.size())
            return D3DERR_INVALIDCALL;
        const size_t first = static_cast<size_t>(baseVertex + minIndex) * streamStride;
        const size_t bytes = static_cast<size_t>(numVertices) * streamStride;
        if (first + bytes > stream0->data.size())
            return D3DERR_INVALIDCALL;
        std::vector<uint16_t> list;
        list.reserve(n);
        for (uint32_t i = 0; i < n; ++i) {
            uint32_t v;
            if (indexBytes == 4)
                std::memcpy(&v, indices->data.data() + (startIndex + i) * 4, 4);
            else
                v = reinterpret_cast<const uint16_t *>(indices->data.data())[startIndex + i];
            list.push_back(static_cast<uint16_t>(v - minIndex));
        }
        return Draw(type, stream0->data.data() + first, bytes, streamStride, &list);
    }
    HRESULT DrawPrimitiveUP(D3DPRIMITIVETYPE type, UINT primitiveCount, const void *vertices, UINT stride) override
    {
        Guard g(m);
        const HRESULT hr = made ? Draw(type, vertices, static_cast<size_t>(PrimitiveVertices(type, primitiveCount)) * stride,
                                      stride, nullptr)
                               : D3DERR_INVALIDCALL;
        // (Direct3D 8 leaves stream 0 unset after a draw from user memory.)
        Hold(stream0, nullptr);
        streamStride = 0;
        return hr;
    }
    HRESULT DrawIndexedPrimitiveUP(D3DPRIMITIVETYPE type, UINT minIndex, UINT numVertices, UINT primitiveCount,
                                   const void *indexData, D3DFORMAT indexFormat, const void *vertices,
                                   UINT stride) override
    {
        Guard g(m);
        HRESULT hr = D3DERR_INVALIDCALL;
        if (made) {
            const uint32_t n = PrimitiveVertices(type, primitiveCount);
            std::vector<uint16_t> list;
            list.reserve(n);
            for (uint32_t i = 0; i < n; ++i) {
                const uint32_t v = indexFormat == D3DFMT_INDEX32 ? static_cast<const uint32_t *>(indexData)[i]
                                                                 : static_cast<const uint16_t *>(indexData)[i];
                list.push_back(static_cast<uint16_t>(v - minIndex));
            }
            hr = Draw(type, static_cast<const uint8_t *>(vertices) + static_cast<size_t>(minIndex) * stride,
                      static_cast<size_t>(numVertices) * stride, stride, &list);
        }
        // (And the index buffer, after an indexed one.)
        Hold(stream0, nullptr);
        Hold(indices, nullptr);
        streamStride = 0;
        baseVertex = 0;
        return hr;
    }

    // ---- textures and surfaces
    HRESULT CreateTexture(UINT width, UINT height, UINT levels, DWORD usage, D3DFORMAT format, D3DPOOL pool,
                          Texture **texture) override
    {
        Guard g(m);
        *texture = nullptr;
        bool convert;
        uint32_t rowBytes, rows;
        if (!width || !height || GpuFormat(format, &convert) == GF_NONE ||
            !FormatRows(format, 1, 1, &rowBytes, &rows))
            return D3DERR_INVALIDCALL;
        UINT full = 1;
        for (UINT w = width, h = height; w > 1 || h > 1; w = std::max(1u, w / 2), h = std::max(1u, h / 2))
            ++full;
        if (!levels || levels > full)
            levels = full;
        auto *t = new S_texture{1, width, height, levels, usage, format, pool};
        t->serial = ++textureSerial;
        t->data.resize(levels);
        t->surfaces.resize(levels);
        for (UINT l = 0; l < levels; ++l) {
            const UINT w = std::max(1u, width >> l), h = std::max(1u, height >> l);
            FormatRows(format, w, h, &rowBytes, &rows);
            t->data[l].assign(static_cast<size_t>(rowBytes) * rows, 0);
            S_surface &s = t->surfaces[l];
            s.texture = t;
            s.level = l;
            s.width = w;
            s.height = h;
            s.format = format;
        }
        liveTextures.push_back(t);
        *texture = reinterpret_cast<Texture *>(t);
        return D3D_OK;
    }
    HRESULT CreateImageSurface(UINT width, UINT height, D3DFORMAT format, Surface **surface) override
    {
        uint32_t rowBytes, rows;
        if (!FormatRows(format, width, height, &rowBytes, &rows))
            return D3DERR_INVALIDCALL;
        auto *s = new S_surface;
        s->width = width;
        s->height = height;
        s->format = format;
        s->data.assign(static_cast<size_t>(rowBytes) * rows, 0);
        *surface = reinterpret_cast<Surface *>(s);
        return D3D_OK;
    }
    HRESULT UpdateTexture(Texture *source, Texture *destination) override
    {
        Guard g(m);
        auto *s = reinterpret_cast<S_texture *>(source);
        auto *d = reinterpret_cast<S_texture *>(destination);
        if (!s || !d || s->format != d->format)
            return D3DERR_INVALIDCALL;
        // Level by level from the top level of the same size.
        for (UINT dl = 0; dl < d->levels; ++dl) {
            for (UINT sl = 0; sl < s->levels; ++sl) {
                if (s->surfaces[sl].width == d->surfaces[dl].width && s->surfaces[sl].height == d->surfaces[dl].height) {
                    d->data[dl] = s->data[sl];
                    break;
                }
            }
        }
        d->dirty = true, ++d->version;
        return D3D_OK;
    }
    HRESULT CopyRects(Surface *source, const RECT *sourceRects, UINT count, Surface *destination,
                      const POINT *destinationPoints) override
    {
        Guard g(m);
        auto *s = reinterpret_cast<S_surface *>(source);
        auto *d = reinterpret_cast<S_surface *>(destination);
        if (!s || !d || s->depthBuffer)
            return D3DERR_INVALIDCALL;
        std::vector<uint8_t> backRows;
        const std::vector<uint8_t> *from = SurfaceBytes(s);
        D3DFORMAT fromFormat = s->format;
        if (s->backBuffer) {
            diag::Mark(diag::EV_READBACK_BEGIN);
            const bool read = RunFrame(true) && renderer->ReadBack(&backRows);
            diag::Mark(diag::EV_READBACK_END);
            if (!read)
                return D3DERR_DRIVERINTERNALERROR;
            from = &backRows;
            fromFormat = D3DFMT_A8R8G8B8;
        }
        std::vector<uint8_t> *to = SurfaceBytes(d);
        if (!from || !to)
            return D3DERR_INVALIDCALL;
        // A whole surface into one like it: its bytes (DXT too).
        if (!sourceRects && fromFormat == d->format && s->width == d->width && s->height == d->height &&
            from->size() == to->size()) {
            *to = *from;
            if (d->texture)
                d->texture->dirty = true, ++d->texture->version;
            return D3D_OK;
        }
        const RECT all = {0, 0, static_cast<LONG>(s->width), static_cast<LONG>(s->height)};
        const POINT origin = {0, 0};
        for (UINT i = 0; i < (sourceRects ? count : 1); ++i) {
            const RECT r = sourceRects ? sourceRects[i] : all;
            const POINT p = destinationPoints ? destinationPoints[i] : (sourceRects ? POINT{r.left, r.top} : origin);
            CopyRect(*from, fromFormat, s->width, r, to, d->format, d->width, d->height, p);
        }
        if (d->texture)
            d->texture->dirty = true, ++d->texture->version;
        return D3D_OK;
    }
    HRESULT GetRenderTarget(Surface **surface) override
    {
        ++backSurface.refs;
        *surface = reinterpret_cast<Surface *>(&backSurface);
        return D3D_OK;
    }
    HRESULT GetDepthStencilSurface(Surface **surface) override
    {
        if (!depth) {
            *surface = nullptr;
            return D3DERR_NOTFOUND;
        }
        ++depthSurface.refs;
        *surface = reinterpret_cast<Surface *>(&depthSurface);
        return D3D_OK;
    }

    ULONG AddRef(Texture *texture) override
    {
        Guard g(m);
        return ++reinterpret_cast<S_texture *>(texture)->refs;
    }
    ULONG Release(Texture *texture) override
    {
        Guard g(m);
        auto *t = reinterpret_cast<S_texture *>(texture);
        const ULONG left = --t->refs;
        if (!left) {
            // (The texture thread may release textures: the render thread lets their GPU copies go.)
            if (t->gpu)
                deadTextures.push_back(t->gpu);
            liveTextures.erase(std::remove(liveTextures.begin(), liveTextures.end(), t), liveTextures.end());
            delete t;
        }
        return left;
    }
    DWORD GetLevelCount(Texture *texture) override { return reinterpret_cast<S_texture *>(texture)->levels; }
    HRESULT GetLevelDesc(Texture *texture, UINT level, D3DSURFACE_DESC *desc) override
    {
        auto *t = reinterpret_cast<S_texture *>(texture);
        if (level >= t->levels)
            return D3DERR_INVALIDCALL;
        Describe(t->surfaces[level], desc);
        return D3D_OK;
    }
    HRESULT GetSurfaceLevel(Texture *texture, UINT level, Surface **surface) override
    {
        Guard g(m);
        auto *t = reinterpret_cast<S_texture *>(texture);
        if (level >= t->levels)
            return D3DERR_INVALIDCALL;
        ++t->refs;
        *surface = reinterpret_cast<Surface *>(&t->surfaces[level]);
        return D3D_OK;
    }

    ULONG Release(Surface *surface) override
    {
        Guard g(m);
        auto *s = reinterpret_cast<S_surface *>(surface);
        if (s->texture)
            return Release(reinterpret_cast<Texture *>(s->texture));
        const ULONG left = --s->refs;
        if (!left && !s->backBuffer && !s->depthBuffer)
            delete s;
        return left;
    }
    HRESULT GetDesc(Surface *surface, D3DSURFACE_DESC *desc) override
    {
        Describe(*reinterpret_cast<S_surface *>(surface), desc);
        return D3D_OK;
    }
    HRESULT LockRect(Surface *surface, D3DLOCKED_RECT *locked, const RECT *rect, DWORD) override
    {
        Guard g(m);
        auto *s = reinterpret_cast<S_surface *>(surface);
        std::vector<uint8_t> *bytes = SurfaceBytes(s);
        if (!bytes || s->locked)
            return D3DERR_INVALIDCALL;
        uint32_t rowBytes, rows;
        FormatRows(s->format, s->width, s->height, &rowBytes, &rows);
        const RECT r = rect ? *rect : RECT{0, 0, static_cast<LONG>(s->width), static_cast<LONG>(s->height)};
        // (DXT: whole blocks.)
        const bool block = rows != s->height || (s->height == 1 && rowBytes != s->width);
        uint32_t unitBytes, unitRows;
        FormatRows(s->format, 1, 1, &unitBytes, &unitRows);
        const size_t x = block ? static_cast<size_t>(r.left / 4) * unitBytes : static_cast<size_t>(r.left) * unitBytes;
        const size_t y = block ? static_cast<size_t>(r.top / 4) : static_cast<size_t>(r.top);
        locked->Pitch = static_cast<INT>(rowBytes);
        locked->pBits = bytes->data() + y * rowBytes + x;
        s->locked = true;
        s->lockedRect = r;
        return D3D_OK;
    }
    HRESULT UnlockRect(Surface *surface) override
    {
        Guard g(m);
        auto *s = reinterpret_cast<S_surface *>(surface);
        if (!s->locked)
            return D3DERR_INVALIDCALL;
        s->locked = false;
        if (s->texture)
            s->texture->dirty = true, ++s->texture->version;
        return D3D_OK;
    }

    // ---- vertex and index buffers
    HRESULT CreateVertexBuffer(UINT length, DWORD usage, DWORD fvf, D3DPOOL, VertexBuffer **buffer) override
    {
        auto *b = new S_buffer;
        b->data.assign(length, 0);
        b->usage = usage;
        b->fvf = fvf;
        *buffer = reinterpret_cast<VertexBuffer *>(b);
        return D3D_OK;
    }
    HRESULT CreateIndexBuffer(UINT length, DWORD usage, D3DFORMAT format, D3DPOOL, IndexBuffer **buffer) override
    {
        auto *b = new S_buffer;
        b->data.assign(length, 0);
        b->usage = usage;
        b->format = format;
        *buffer = reinterpret_cast<IndexBuffer *>(b);
        return D3D_OK;
    }
    ULONG Release(VertexBuffer *buffer) override { return ReleaseBuffer(reinterpret_cast<S_buffer *>(buffer)); }
    HRESULT Lock(VertexBuffer *buffer, UINT offset, UINT, BYTE **data, DWORD) override
    {
        return LockBuffer(reinterpret_cast<S_buffer *>(buffer), offset, data);
    }
    HRESULT Unlock(VertexBuffer *) override { return D3D_OK; }
    ULONG Release(IndexBuffer *buffer) override { return ReleaseBuffer(reinterpret_cast<S_buffer *>(buffer)); }
    HRESULT Lock(IndexBuffer *buffer, UINT offset, UINT, BYTE **data, DWORD) override
    {
        return LockBuffer(reinterpret_cast<S_buffer *>(buffer), offset, data);
    }
    HRESULT Unlock(IndexBuffer *) override { return D3D_OK; }

private:
    using Guard = std::lock_guard<std::recursive_mutex>;

    struct S_light {
        D3DLIGHT8 light;
        bool on;
        unsigned order;
    };

    // ---- the device's making
    bool MakeTargets(const D3DPRESENT_PARAMETERS &p)
    {
        present = p;
        if (!present.BackBufferWidth || !present.BackBufferHeight) {
            int w = 0, h = 0;
#if !LS3D_POSIX
            RECT r = {};
            if (GetClientRect(p.hDeviceWindow, &r))
                w = r.right - r.left, h = r.bottom - r.top;
#else
            // (The window's handle is its SDL window off Windows. Without this a windowed game drew into 1 x 1.)
            if (p.hDeviceWindow)
                api.SDL_GetWindowSizeInPixels(reinterpret_cast<SDL_Window *>(p.hDeviceWindow), &w, &h);
#endif
            present.BackBufferWidth = static_cast<UINT>(std::max(w, 1));
            present.BackBufferHeight = static_cast<UINT>(std::max(h, 1));
        }
        if (present.BackBufferFormat == D3DFMT_UNKNOWN)
            present.BackBufferFormat = D3DFMT_X8R8G8B8;
        depth = present.EnableAutoDepthStencil != FALSE;
        occlusionDone = false;
        sceneOver = false;
        backBufferDrawn = false;
        backSurface.backBuffer = true;
        backSurface.width = present.BackBufferWidth;
        backSurface.height = present.BackBufferHeight;
        backSurface.format = present.BackBufferFormat;
        depthSurface.depthBuffer = true;
        depthSurface.width = present.BackBufferWidth;
        depthSurface.height = present.BackBufferHeight;
        depthSurface.format = present.AutoDepthStencilFormat;
        if (!renderer->MakeTargets(present))
            return false;
        if (renderer->sceneScaled)
            Trace("scene %ux%u (RenderScale %d%%), sharpening %d%%", renderer->sceneWidth, renderer->sceneHeight,
                  Enhancements().renderScale, Enhancements().sharpening);
        else if (SceneScaleWanted())
            Trace("RenderScale, Sharpening, Bloom, ToneCurve: the scene's targets cannot be made, drawn on the back buffer");
        if (renderer->sceneScaled && (BloomWanted() || ToneCurve() > 0))
            Trace("bloom %s (strength %d%%, threshold %d%%), tone curve %d%%", !BloomWanted() ? "off" : renderer->bloom ? "on" : "off (no targets)",
                  Enhancements().bloomStrength, Enhancements().bloomThreshold,
                  Enhancements().toneCurve ? Enhancements().toneCurveStrength : 0);
        Trace("back buffer %ux%u, %d samples a pixel, alpha to coverage %s, ambient occlusion %s, cubic lightmaps %s, "
              "soft particles %s, water reflections %s, water shoreline %s, water motion %s, water glint %s, "
              "water frame blending %s, level-of-detail fades %s",
              present.BackBufferWidth, present.BackBufferHeight, renderer->samples,
              renderer->samples > 1 && Enhancements().alphaToCoverage ? "on" : "off", Enhancements().occlusion ? "on" : "off",
              Enhancements().bicubicLightmaps ? "on" : "off",
              !Enhancements().softParticles ? "off" : renderer->sceneDepth ? "on" : "off (no depth buffer)",
              !Enhancements().waterReflections ? "off" : renderer->reflection ? "on" : "off (no target)",
              !Enhancements().waterShoreline ? "off" : renderer->sceneDepth ? "on" : "off (no depth buffer)",
              Enhancements().waterMotion ? "on" : "off", Enhancements().waterGlint ? "on" : "off",
              Enhancements().waterFrameBlend ? "on" : "off", Enhancements().lodFades ? "on" : "off");
        return true;
    }

    void ResetState()
    {
        DefaultStates(rs, tss, present.EnableAutoDepthStencil != FALSE);
        for (S_texture *&t : textures) {
            if (t)
                Release(reinterpret_cast<Texture *>(t));
            t = nullptr;
        }
        Hold(stream0, nullptr);
        Hold(indices, nullptr);
        streamStride = baseVertex = 0;
        world = view = projection = Identity();
        for (D3DMATRIX &t : textureMatrix)
            t = Identity();
        viewport = {0, 0, present.BackBufferWidth, present.BackBufferHeight, 0, 1};
        currentMaterial = {};
        lights.clear();
        vertexFormat = 0;
        std::memset(constants, 0, sizeof constants);
    }

    void Modes(UINT adapter)
    {
        if ((!modes.empty() && modesAdapter == adapter) || !open)
            return;
        modes.clear();
        modesAdapter = adapter;
        int count = 0;
        SDL_DisplayMode **list = api.SDL_GetFullscreenDisplayModes(Display(adapter), &count);
        for (int i = 0; list && i < count; ++i) {
            for (D3DFORMAT f : {D3DFMT_X8R8G8B8, D3DFMT_R5G6B5}) {
                D3DDISPLAYMODE d = {static_cast<UINT>(list[i]->w), static_cast<UINT>(list[i]->h),
                                    static_cast<UINT>(list[i]->refresh_rate + 0.5f), f};
                modes.push_back(d);
            }
        }
        if (list)
            api.SDL_free(list);
        if (modes.empty()) {
            D3DDISPLAYMODE d;
            GetAdapterDisplayMode(adapter, &d);
            modes.push_back(d);
        }
    }

    // ---- resources
    void Hold(S_buffer *&slot, S_buffer *b)
    {
        if (b)
            ++b->refs;
        if (slot)
            ReleaseBuffer(slot);
        slot = b;
    }
    ULONG ReleaseBuffer(S_buffer *b)
    {
        Guard g(m);
        const ULONG left = --b->refs;
        if (!left)
            delete b;
        return left;
    }
    HRESULT LockBuffer(S_buffer *b, UINT offset, BYTE **data)
    {
        if (offset > b->data.size())
            return D3DERR_INVALIDCALL;
        *data = b->data.data() + offset;
        return D3D_OK;
    }
    std::vector<uint8_t> *SurfaceBytes(S_surface *s)
    {
        if (s->texture)
            return &s->texture->data[s->level];
        if (s->backBuffer || s->depthBuffer)
            return nullptr;
        return &s->data;
    }
    void Describe(const S_surface &s, D3DSURFACE_DESC *desc)
    {
        std::memset(desc, 0, sizeof *desc);
        desc->Format = s.format;
        desc->Type = D3DRTYPE_SURFACE;
        desc->Pool = s.texture ? s.texture->pool : D3DPOOL_SYSTEMMEM;
        desc->Usage = s.backBuffer ? D3DUSAGE_RENDERTARGET : s.depthBuffer ? D3DUSAGE_DEPTHSTENCIL : 0;
        desc->Width = s.width;
        desc->Height = s.height;
        uint32_t rowBytes = 0, rows = 0;
        FormatRows(s.format, s.width, s.height, &rowBytes, &rows);
        desc->Size = rowBytes * rows;
    }
    // A rectangle of `from` (in `fromFormat`, `fromWidth` wide) to `to` at `at`; formats must match,
    // but for the back buffer's BGRA8 into X8R8G8B8 / A8R8G8B8 / R5G6B5.
    void CopyRect(const std::vector<uint8_t> &from, D3DFORMAT fromFormat, UINT fromWidth, RECT r,
                  std::vector<uint8_t> *to, D3DFORMAT toFormat, UINT toWidth, UINT toHeight, POINT at)
    {
        uint32_t fromRow, fromRows, toRow, toRows;
        FormatRows(fromFormat, fromWidth, 1, &fromRow, &fromRows);
        FormatRows(toFormat, toWidth, 1, &toRow, &toRows);
        const int w = std::min<int>(r.right - r.left, static_cast<int>(toWidth) - at.x);
        const int h = std::min<int>(r.bottom - r.top, static_cast<int>(toHeight) - at.y);
        for (int y = 0; y < h; ++y) {
            const uint8_t *src = from.data() + static_cast<size_t>(r.top + y) * fromRow;
            uint8_t *dst = to->data() + static_cast<size_t>(at.y + y) * toRow;
            for (int x = 0; x < w; ++x) {
                const uint8_t *p = src + static_cast<size_t>(r.left + x) * 4;
                if (fromFormat == toFormat && toFormat != D3DFMT_A8R8G8B8 && toFormat != D3DFMT_X8R8G8B8) {
                    uint32_t unit, unitRows;
                    FormatRows(toFormat, 1, 1, &unit, &unitRows);
                    std::memcpy(dst + static_cast<size_t>(at.x + x) * unit, src + static_cast<size_t>(r.left + x) * unit, unit);
                } else if (toFormat == D3DFMT_R5G6B5) {
                    const uint16_t v = static_cast<uint16_t>((p[2] >> 3) << 11 | (p[1] >> 2) << 5 | p[0] >> 3);
                    std::memcpy(dst + static_cast<size_t>(at.x + x) * 2, &v, 2);
                } else {
                    uint8_t *q = dst + static_cast<size_t>(at.x + x) * 4;
                    std::memcpy(q, p, 4);
                    if (toFormat == D3DFMT_X8R8G8B8 || fromFormat == D3DFMT_A8R8G8B8 && present.BackBufferFormat == D3DFMT_X8R8G8B8)
                        q[3] = 255;
                }
            }
        }
    }

    // ---- the frame's recording
    uint32_t AddVertices(const void *data, size_t bytes, uint32_t stride)
    {
        (void)stride;
        const size_t at = (frame.vertices.size() + 15) & ~static_cast<size_t>(15);   // (each draw binds its own start)
        frame.vertices.resize(at + bytes);
        std::memcpy(frame.vertices.data() + at, data, bytes);
        return static_cast<uint32_t>(at);
    }
    template <class U>
    static uint32_t AddUniforms(std::vector<U> &blocks, const U &u)
    {
        if (!blocks.empty() && std::memcmp(&blocks.back(), &u, sizeof u) == 0)
            return static_cast<uint32_t>(blocks.size() - 1);
        blocks.push_back(u);
        return static_cast<uint32_t>(blocks.size() - 1);
    }

    const S_layout *CurrentLayout()
    {
        if (vertexFormat & 1) {
            auto s = shaders.find(vertexFormat);
            return s != shaders.end() ? &s->second.layout : nullptr;
        }
        auto l = fvfLayouts.find(vertexFormat);
        if (l == fvfLayouts.end())
            l = fvfLayouts.emplace(vertexFormat, LayoutOfFvf(vertexFormat)).first;
        return &l->second;
    }

    HRESULT Draw(D3DPRIMITIVETYPE type, const void *vertexData, size_t bytes, UINT stride,
                 const std::vector<uint16_t> *indexList)
    {
        const S_layout *layout = CurrentLayout();
        if (!layout || !stride || !bytes)
            return D3DERR_INVALIDCALL;
        // Fans become lists (SDL_GPU has none).
        std::vector<uint16_t> fan;
        D3DPRIMITIVETYPE primitive = type;
        switch (type) {
        case D3DPT_TRIANGLEFAN: {
            primitive = D3DPT_TRIANGLELIST;
            const size_t n = indexList ? indexList->size() : bytes / stride;
            for (size_t i = 1; i + 1 < n; ++i) {
                fan.push_back(indexList ? (*indexList)[0] : 0);
                fan.push_back(indexList ? (*indexList)[i] : static_cast<uint16_t>(i));
                fan.push_back(indexList ? (*indexList)[i + 1] : static_cast<uint16_t>(i + 1));
            }
            indexList = &fan;
            break;
        }
        default: break;
        }
        S_command c;
        c.vertexOffset = AddVertices(vertexData, bytes, stride);
        if (indexList) {
            c.indexed = true;
            c.indexOffset = static_cast<uint32_t>(frame.indices.size());
            frame.indices.insert(frame.indices.end(), indexList->begin(), indexList->end());
            if (frame.indices.size() & 1)
                frame.indices.push_back(0);             // (4-byte aligned starts)
            c.count = static_cast<uint32_t>(indexList->size());
        } else {
            c.count = static_cast<uint32_t>(bytes / stride);
        }
        if (!c.count)
            return D3D_OK;

        // The pipeline.
        S_pipelineKey &key = c.key;
        c.layout = layout;
        key.layout = layout->Key();
        key.stride = stride;
        key.primitive = static_cast<uint8_t>(primitive);
        key.blend = rs[D3DRS_ALPHABLENDENABLE] ? 1 : 0;
        key.srcBlend = static_cast<uint8_t>(rs[D3DRS_SRCBLEND]);
        key.dstBlend = static_cast<uint8_t>(rs[D3DRS_DESTBLEND]);
        if (rs[D3DRS_SRCBLEND] == D3DBLEND_BOTHSRCALPHA)
            key.srcBlend = D3DBLEND_SRCALPHA, key.dstBlend = D3DBLEND_INVSRCALPHA;
        else if (rs[D3DRS_SRCBLEND] == D3DBLEND_BOTHINVSRCALPHA)
            key.srcBlend = D3DBLEND_INVSRCALPHA, key.dstBlend = D3DBLEND_SRCALPHA;
        key.writeMask = static_cast<uint8_t>(rs[D3DRS_COLORWRITEENABLE] & 15);
        key.depthTest = depth && rs[D3DRS_ZENABLE] ? 1 : 0;
        key.depthWrite = depth && rs[D3DRS_ZENABLE] && rs[D3DRS_ZWRITEENABLE] ? 1 : 0;
        key.depthFunc = static_cast<uint8_t>(rs[D3DRS_ZFUNC] >= 1 && rs[D3DRS_ZFUNC] <= 8 ? rs[D3DRS_ZFUNC] : D3DCMP_LESSEQUAL);
        key.cull = static_cast<uint8_t>(rs[D3DRS_CULLMODE]);
        key.fill = static_cast<uint8_t>(rs[D3DRS_FILLMODE] == D3DFILL_WIREFRAME ? D3DFILL_WIREFRAME : D3DFILL_SOLID);
        key.zbias = static_cast<uint8_t>(std::min<DWORD>(rs[D3DRS_ZBIAS], 16));
        // (LS3DF.ini AmbientOcclusion: the opaque scene, then what is alpha-tested or blended. Leaves and the
        // like are flat cards crossing each other: occlusion would show their shape.)
        if (key.blend || rs[D3DRS_ALPHATESTENABLE])
            SplitForOcclusion();
        else if ((Enhancements().occlusion || Enhancements().softParticles || Enhancements().sunShadows ||
                  Enhancements().waterReflections || Enhancements().waterShoreline) && !occlusionDone && key.depthTest &&
                 key.depthWrite && !layout->pretransformed &&
                 !layout->programmable && projection.m[2][3] == 1.0f && projection.m[3][3] == 0.0f && viewport.Width == present.BackBufferWidth &&
                 viewport.Height == present.BackBufferHeight) {
            S_occlusion &o = frame.occlusion;
            o.seen = true;
            o.p11 = projection.m[0][0];
            o.p22 = projection.m[1][1];
            o.p33 = projection.m[2][2];
            o.p43 = projection.m[3][2];
            if (rs[D3DRS_FOGENABLE]) {
                o.fogStart = AsFloat(rs[D3DRS_FOGSTART]);
                o.fogEnd = AsFloat(rs[D3DRS_FOGEND]);
            }
        }
        // (LS3DF.ini AlphaToCoverage: 3D only, so the 2D drawing's edges stay what the game drew. A blended
        // draw's alpha is its blend's. A test for less than the reference has no edge to smooth this way.)
        key.alphaToCoverage = renderer->samples > 1 && Enhancements().alphaToCoverage && rs[D3DRS_ALPHATESTENABLE] && !key.blend &&
                              !layout->pretransformed && (rs[D3DRS_ALPHAFUNC] == D3DCMP_GREATER || rs[D3DRS_ALPHAFUNC] == D3DCMP_GREATEREQUAL);
        c.viewport = {static_cast<float>(viewport.X), static_cast<float>(viewport.Y), static_cast<float>(viewport.Width),
                      static_cast<float>(viewport.Height), viewport.MinZ, viewport.MaxZ};
        c.scissor = {static_cast<int>(viewport.X), static_cast<int>(viewport.Y), static_cast<int>(viewport.Width),
                     static_cast<int>(viewport.Height)};
        c.vertexUniforms = AddUniforms(frame.vertexBlocks, VertexUniforms(*layout));
        S_pixelUniforms pixel = PixelUniforms(c);
        if (particles) {
            SoftParticle(c, primitive, vertexData, bytes, stride, indexList, &pixel);
        } else {
            if ((receiver[0] | receiver[1]) && frame.sun.count && !sceneOver && !layout->pretransformed && !layout->programmable)
                ShadowReceiver(&c, &pixel);
            if (waterMark)
                Water(c, primitive, vertexData, bytes, stride, indexList, &pixel);
        }
        c.pixelUniforms = AddUniforms(frame.pixelBlocks, pixel);
        frame.commands.push_back(c);
        return D3D_OK;
    }

    S_vertexUniforms VertexUniforms(const S_layout &layout)
    {
        S_vertexUniforms u = {};
        const D3DMATRIX worldView = Multiply(world, view);
        std::memcpy(u.worldView, &worldView, 64);
        std::memcpy(u.projection, &projection, 64);
        for (int s = 0; s < kStages; ++s)
            std::memcpy(u.textureMatrix[s], &textureMatrix[s], 64);
        for (int i = 0; i < 4; ++i) {
            const int r = layout.rowRegister[i];
            u.rows[i] = r >= 0 && r < 96 ? constants[r] : F4{};
        }
        const float vw = static_cast<float>(std::max<DWORD>(viewport.Width, 1)),
                    vh = static_cast<float>(std::max<DWORD>(viewport.Height, 1));
        u.viewport = {static_cast<float>(viewport.X), static_cast<float>(viewport.Y), 2.0f / vw, -2.0f / vh};
        // Half a pixel right and down (Direct3D 9's pixel centres); pre-transformed z within MinZ - MaxZ.
        u.pixelOffset = {1.0f / vw, -1.0f / vh, viewport.MinZ, viewport.MaxZ - viewport.MinZ};
        int32_t fogMode = 0;
        if (rs[D3DRS_FOGENABLE]) {
            if (layout.pretransformed)
                fogMode = rs[D3DRS_FOGTABLEMODE] == D3DFOG_NONE ? 4 : 0;
            else
                fogMode = static_cast<int32_t>(rs[D3DRS_FOGTABLEMODE] != D3DFOG_NONE ? rs[D3DRS_FOGTABLEMODE]
                                                                                     : rs[D3DRS_FOGVERTEXMODE]);
        }
        int32_t flags = layout.flags;
        if (rs[D3DRS_NORMALIZENORMALS])
            flags |= F_NORMALIZE;
        if (rs[D3DRS_LOCALVIEWER])
            flags |= F_LOCALVIEWER;
        if (rs[D3DRS_SPECULARENABLE])
            flags |= F_SPECULARENABLE;
        if (PerPixelLit(layout))
            flags |= F_PERPIXEL;
        u.mode = {layout.pretransformed ? 1 : layout.programmable ? 2 : 0, rs[D3DRS_LIGHTING] ? 1 : 0, fogMode, flags};
        if (!rs[D3DRS_COLORVERTEX]) {
            // (Lit, the material alone; unlit, the vertex colours still pass.)
            u.lighting.materialSource = {0, 0, 0, 0};
        } else {
            u.lighting.materialSource = {static_cast<int32_t>(rs[D3DRS_DIFFUSEMATERIALSOURCE]),
                                static_cast<int32_t>(rs[D3DRS_SPECULARMATERIALSOURCE]),
                                static_cast<int32_t>(rs[D3DRS_AMBIENTMATERIALSOURCE]),
                                static_cast<int32_t>(rs[D3DRS_EMISSIVEMATERIALSOURCE])};
        }
        for (int s = 0; s < kStages; ++s) {
            const DWORD index = tss[s][D3DTSS_TEXCOORDINDEX];
            const DWORD flagsT = tss[s][D3DTSS_TEXTURETRANSFORMFLAGS];
            u.texGen[s] = {static_cast<int32_t>(index & 0xffff), static_cast<int32_t>((index >> 16) & 3),
                           static_cast<int32_t>(flagsT & 0x1ff), 0};
        }
        const float fogStart = AsFloat(rs[D3DRS_FOGSTART]), fogEnd = AsFloat(rs[D3DRS_FOGEND]);
        u.fog = {fogStart, fogEnd, AsFloat(rs[D3DRS_FOGDENSITY]), fogEnd != fogStart ? 1.0f / (fogEnd - fogStart) : 0.0f};
        u.lighting.globalAmbient = Color(static_cast<D3DCOLOR>(rs[D3DRS_AMBIENT]));
        u.lighting.materialDiffuse = Color(currentMaterial.Diffuse);
        u.lighting.materialAmbient = Color(currentMaterial.Ambient);
        u.lighting.materialSpecular = Color(currentMaterial.Specular);
        u.lighting.materialEmissive = Color(currentMaterial.Emissive);
        u.lighting.materialPower = {currentMaterial.Power, 0, 0, 0};
        // The enabled lights (the first 8, in the order they were enabled).
        std::vector<const S_light *> on;
        for (const auto &l : lights)
            if (l.second.on)
                on.push_back(&l.second);
        std::sort(on.begin(), on.end(), [](const S_light *a, const S_light *b) { return a->order < b->order; });
        int n = 0;
        for (const S_light *l : on) {
            if (n == kMaxLights)
                break;
            const D3DLIGHT8 &d = l->light;
            S_lightUniform &o = u.lighting.lights[n++];
            o.diffuse = Color(d.Diffuse);
            o.specular = Color(d.Specular);
            o.ambient = Color(d.Ambient);
            o.position = TransformPoint(d.Position, view);
            o.direction = TransformDirection(d.Direction, view);
            o.rangeFalloffAtt0Att1 = {d.Range, d.Falloff, d.Attenuation0, d.Attenuation1};
            o.att2CosThetaCosPhiType = {d.Attenuation2, std::cos(d.Theta * 0.5f), std::cos(d.Phi * 0.5f),
                                        static_cast<float>(d.Type)};
        }
        u.lighting.lightCount = {n, flags, 0, 0};
        return u;
    }

    // LS3DF.ini PerPixelLighting: a draw Direct3D would light per vertex is lit for each pixel instead, by the
    // same rules (characters, vehicles, weapons: what the engine lights with lights; lightmapped scenery is not
    // lit this way and stays as it is).
    bool PerPixelLit(const S_layout &layout) const
    {
        return Enhancements().perPixelLighting && rs[D3DRS_LIGHTING] && (layout.flags & F_NORMAL) && !layout.pretransformed &&
               !layout.programmable;
    }

    // (LS3DF.ini SoftParticles.) A particle draw's fade where it nears the scene behind it: the scene's depth is
    // read at each pixel, and both depths made distances from the camera. Only a blended 3D draw after the opaque
    // scene and before the next depth clear (the weapon in the hand and the HUD have depths of their own), with the
    // scene's projection over the whole back buffer. The fade reaches half the draw's mean particle size (a quad's
    // side: each of its triangles' longest edge is the diagonal), at most SoftParticlesDistance: a small spark
    // near a wall stays, a smoke puff on the ground fades over most of its height.
    void SoftParticle(const S_command &c, D3DPRIMITIVETYPE primitive, const void *vertexData, size_t vertexBytes,
                      UINT stride, const std::vector<uint16_t> *indexList, S_pixelUniforms *u) const
    {
        const S_occlusion &o = frame.occlusion;
        if (!Enhancements().softParticles || primitive != D3DPT_TRIANGLELIST || !FadesWithScene(c))
            return;
        // How the fade applies, by the blend: the alpha that weighs it, or the colour added; a multiply's colour
        // eased towards what changes nothing.
        const uint8_t src = c.key.srcBlend, dst = c.key.dstBlend;
        int32_t mode = 0;
        if (src == D3DBLEND_SRCALPHA)
            mode = 1;
        else if (src == D3DBLEND_ONE && (dst == D3DBLEND_ONE || dst == D3DBLEND_INVSRCALPHA))
            mode = 2;
        else if ((src == D3DBLEND_DESTCOLOR && dst == D3DBLEND_ZERO) || (src == D3DBLEND_ZERO && dst == D3DBLEND_SRCCOLOR))
            mode = 3;
        else if (src == D3DBLEND_DESTCOLOR && dst == D3DBLEND_SRCCOLOR)
            mode = 4;
        if (!mode)
            return;
        // The particles' mean size.
        uint32_t position = ~0u;
        for (const S_layout::S_attribute &a : c.layout->attributes)
            if (a.location == 0 && a.format == EL_FLOAT3)
                position = a.offset;
        if (position == ~0u)
            return;
        const auto *bytes = static_cast<const uint8_t *>(vertexData);
        const size_t corners = indexList ? indexList->size() : c.count;
        double sum = 0;
        size_t triangles = 0;
        for (size_t t = 0; t + 2 < corners; t += 3) {
            float p[3][3];
            bool inside = true;
            for (int k = 0; k < 3 && inside; ++k) {
                const size_t v = indexList ? (*indexList)[t + k] : t + k;
                inside = v * stride + position + 12 <= vertexBytes;
                if (inside)
                    std::memcpy(p[k], bytes + v * stride + position, 12);
            }
            if (!inside)
                continue;
            float longest = 0;
            for (int k = 0; k < 3; ++k) {
                const float *a = p[k], *b = p[(k + 1) % 3];
                const float dx = a[0] - b[0], dy = a[1] - b[1], dz = a[2] - b[2];
                longest = std::max(longest, dx * dx + dy * dy + dz * dz);
            }
            sum += std::sqrt(longest);
            ++triangles;
        }
        if (!triangles)
            return;
        const float size = static_cast<float>(sum / triangles) * 0.70710678f;
        const float distance = std::min(size * 0.5f, std::max(Enhancements().softParticlesDistance, 1) * 0.01f);
        if (!(distance > 0.0f))
            return;
        u->coverage.z = mode;
        u->soft = {o.p33, o.p43, 1.0f / distance, 0.0f};
    }

    // (LS3DF.ini SoftParticles, WaterShoreline.) A draw can fade where the scene behind it is near: a blended 3D draw
    // after the opaque scene and before the next depth clear (the weapon in the hand and the HUD have depths of their
    // own), with the scene's projection over the whole back buffer.
    bool FadesWithScene(const S_command &c) const
    {
        const S_occlusion &o = frame.occlusion;
        return renderer->sceneDepth && o.active && !sceneOver && c.key.blend && !c.layout->pretransformed && !c.layout->programmable &&
               projection.m[0][0] == o.p11 && projection.m[1][1] == o.p22 && projection.m[2][2] == o.p33 &&
               projection.m[3][2] == o.p43 && projection.m[2][3] == 1.0f && projection.m[3][3] == 0.0f && viewport.X == 0 &&
               viewport.Y == 0 && viewport.Width == present.BackBufferWidth && viewport.Height == present.BackBufferHeight &&
               viewport.MinZ == 0.0f && viewport.MaxZ == 1.0f;
    }

    // (LS3DF.ini WaterReflections, WaterShoreline.) A water draw (MarkWater). See-through water fades where the scene
    // behind it is near, as a soft particle does (the shore: WaterShoreline). A flat one is a candidate for the
    // frame's reflection (WaterReflections): its plane in camera space, its normal towards the camera, weighed by its
    // area over its distance squared (as large as it is seen). Its blend must be none or by its alpha, and stage 2
    // free for the reflection.
    void Water(S_command &c, D3DPRIMITIVETYPE primitive, const void *vertexData, size_t vertexBytes, UINT stride,
               const std::vector<uint16_t> *indexList, S_pixelUniforms *u)
    {
        ++waterStats.marked;
        if (frameCurrent && Enhancements().waterFrameBlend)
            WaterFrame(c, u);
        if (sceneOver || c.layout->pretransformed || c.layout->programmable || primitive != D3DPT_TRIANGLELIST) {
            ++waterStats.refused[WATER_NOT_SCENE];
            return;
        }
        const uint32_t index = static_cast<uint32_t>(frame.commands.size());     // (the command's, once it is in)
        waterCommands.push_back(index);
        const bool alphaBlend = c.key.blend && c.key.srcBlend == D3DBLEND_SRCALPHA && c.key.dstBlend == D3DBLEND_INVSRCALPHA;
        if (Enhancements().waterShoreline && alphaBlend && !c.shadowed && FadesWithScene(c)) {
            const float distance = std::max(Enhancements().waterShorelineDistance, 1) * 0.01f;
            u->coverage.z = 1;
            u->soft = {frame.occlusion.p33, frame.occlusion.p43, 1.0f / distance, 0.0f};
            ++waterStats.shore;
        }
        if (stillMark && (Enhancements().waterMotion || Enhancements().waterGlint))
            StillWater(c, vertexData, vertexBytes, stride, indexList, u);
        if (!Enhancements().waterReflections || !renderer->reflection)
            return;
        if (c.key.blend && !alphaBlend) {
            ++waterStats.refused[WATER_BLEND];
            return;
        }
        // The water's texture: the last stage's that has one (a lightmapped mesh's stage 1, after its lightmap).
        int stage = -1, stages = 0;
        for (; stages < kStages && tss[stages][D3DTSS_COLOROP] != D3DTOP_DISABLE; ++stages)
            if (c.textures[stages])
                stage = stages;
        if (stages > 2 || stage < 0) {
            ++waterStats.refused[WATER_STAGES];
            return;
        }
        uint32_t position = ~0u;
        for (const S_layout::S_attribute &a : c.layout->attributes)
            if (a.location == 0 && a.format == EL_FLOAT3)
                position = a.offset;
        if (position == ~0u) {
            ++waterStats.refused[WATER_NO_TRIANGLES];
            return;
        }
        // Its triangles' corners in camera space, and the sum of their normals (each turned as the first is).
        const D3DMATRIX worldView = Multiply(world, view);
        const auto *bytes = static_cast<const uint8_t *>(vertexData);
        const size_t corners = indexList ? indexList->size() : c.count;
        std::vector<float> &points = waterScratch;
        points.clear();
        double sum[3] = {}, first[3] = {};
        bool haveFirst = false;
        for (size_t t = 0; t + 2 < corners; t += 3) {
            float q[3][3];
            bool inside = true;
            for (int k = 0; k < 3 && inside; ++k) {
                const size_t v = indexList ? (*indexList)[t + k] : t + k;
                inside = v * stride + position + 12 <= vertexBytes;
                if (!inside)
                    break;
                D3DVECTOR p;
                std::memcpy(&p, bytes + v * stride + position, 12);
                const F4 cp = TransformPoint(p, worldView);
                q[k][0] = cp.x, q[k][1] = cp.y, q[k][2] = cp.z;
            }
            if (!inside)
                continue;
            const double ax = q[1][0] - q[0][0], ay = q[1][1] - q[0][1], az = q[1][2] - q[0][2];
            const double bx = q[2][0] - q[0][0], by = q[2][1] - q[0][1], bz = q[2][2] - q[0][2];
            double n[3] = {ay * bz - az * by, az * bx - ax * bz, ax * by - ay * bx};
            if (!haveFirst && n[0] * n[0] + n[1] * n[1] + n[2] * n[2] > 1e-12) {
                std::memcpy(first, n, sizeof n);
                haveFirst = true;
            }
            const double s = n[0] * first[0] + n[1] * first[1] + n[2] * first[2] < 0 ? -1.0 : 1.0;
            for (int k = 0; k < 3; ++k)
                sum[k] += s * n[k];
            points.insert(points.end(), &q[0][0], &q[0][0] + 9);
        }
        const double length = std::sqrt(sum[0] * sum[0] + sum[1] * sum[1] + sum[2] * sum[2]);
        if (!(length > 1e-6) || !std::isfinite(length)) {
            ++waterStats.refused[WATER_NO_TRIANGLES];
            return;
        }
        float n[3] = {static_cast<float>(sum[0] / length), static_cast<float>(sum[1] / length), static_cast<float>(sum[2] / length)};
        // Flat: every corner near the mean plane (2 cm, and 0.2 % of its size: a surface's float precision).
        float low = FLT_MAX, high = -FLT_MAX, box[2][3] = {{FLT_MAX, FLT_MAX, FLT_MAX}, {-FLT_MAX, -FLT_MAX, -FLT_MAX}};
        double offset = 0;
        const size_t count = points.size() / 3;
        for (size_t i = 0; i < count; ++i) {
            const float *p = &points[i * 3];
            const float s = n[0] * p[0] + n[1] * p[1] + n[2] * p[2];
            low = std::min(low, s);
            high = std::max(high, s);
            offset += s;
            for (int k = 0; k < 3; ++k) {
                box[0][k] = std::min(box[0][k], p[k]);
                box[1][k] = std::max(box[1][k], p[k]);
            }
        }
        const float size = std::sqrt((box[1][0] - box[0][0]) * (box[1][0] - box[0][0]) + (box[1][1] - box[0][1]) * (box[1][1] - box[0][1]) +
                                     (box[1][2] - box[0][2]) * (box[1][2] - box[0][2]));
        if (!(high - low <= 0.02f + 0.002f * size)) {
            ++waterStats.refused[WATER_NOT_FLAT];
            if (size > waterStats.unevenSize)
                waterStats.unevenSize = size, waterStats.unevenSpread = high - low;
            return;
        }
        // The plane n . p + d = 0, the camera (the origin) on the side n points to, 5 cm above it at least.
        float d = -static_cast<float>(offset / static_cast<double>(count));
        if (d < 0) {
            for (float &x : n)
                x = -x;
            d = -d;
        }
        if (!(d >= 0.05f)) {
            ++waterStats.refused[WATER_CAMERA];
            return;
        }
        float distance2 = 0;
        for (int k = 0; k < 3; ++k) {
            const float out = std::max(0.0f, std::max(box[0][k], -box[1][k]));
            distance2 += out * out;
        }
        S_waterDraw w;
        w.command = index;
        std::memcpy(w.normal, n, sizeof n);
        w.offset = d;
        w.weight = static_cast<float>(length * 0.5) / std::max(distance2, 1.0f);
        w.stage = stage;
        w.blended = alphaBlend;
        w.projection = projection;
        waterDraws.push_back(w);
        ++waterStats.candidates;
    }

    // (LS3DF.ini WaterMotion, WaterGlint.) Still water (MarkStillWater): its texture (the last stage's that has
    // one) drifts slowly and sways as a second, larger layer of it drifts across, by the driver's time; the sun
    // glints on the waves its brightness gives. Speeds and heights are in metres: the texture's scale on the mesh
    // from its first triangles (8 m a repeat when they do not tell).
    // (LS3DF.ini WaterFrameBlend.) An animated water draw (MarkWaterFrame): the stage that draws its frame reads the
    // next at slot 4 too, and fades into it as far as the animation has gone.
    void WaterFrame(S_command &c, S_pixelUniforms *u)
    {
        ++waterStats.animated;
        int stage = -1;
        for (int s = 0; s < kStages; ++s)
            if (c.textures[s] && c.textures[s] == frameCurrent)
                stage = s;
        if (stage < 0 || !frameNext || !frameNext->refs)
            return;
        ++frameNext->refs;                  // (held until the frame runs, as the stages' textures)
        c.nextFrame = frameNext;
        c.nextSampler = c.samplers[stage];
        u->waterFrame = {std::min(std::max(frameFraction, 0.0f), 1.0f), static_cast<float>(stage), 1.0f, 0.0f};
        ++waterStats.blended;
        // The frames' pictures drift (the surf rolls in): each is read moved along as the fade goes, the next from as
        // far behind, so the picture glides instead of stepping. On a texture that repeats (wrapped).
        if (c.nextSampler.addressU != D3DTADDRESS_WRAP || c.nextSampler.addressV != D3DTADDRESS_WRAP)
            return;
        S_texture &t = *frameCurrent;
        if (t.driftNext != frameNext->serial || t.driftVersion != t.version || t.driftNextVersion != frameNext->version) {
            t.driftNext = frameNext->serial;
            t.driftVersion = t.version;
            t.driftNextVersion = frameNext->version;
            t.drift[0] = t.drift[1] = 0.0f;
            S_luma a, b;
            double d[2] = {};
            const bool read = TextureLuma(t, &a) && TextureLuma(*frameNext, &b);
            if (read && PictureShift(a, b, d))
                t.drift[0] = static_cast<float>(d[0] / a.w), t.drift[1] = static_cast<float>(d[1] / a.h);
            Trace("water: an animation's frame (%ux%u) drifts %.4f, %.4f of its width and height into the next%s", t.width,
                  t.height, t.drift[0], t.drift[1], read ? "" : " (not read: its format, or not filled yet)");
            ++waterStats.measured;
        }
        if (t.drift[0] != 0.0f || t.drift[1] != 0.0f) {
            u->waterDrift = {t.drift[0], t.drift[1], 0.0f, 0.0f};
            ++waterStats.drifting;
        }
    }

    void StillWater(const S_command &c, const void *vertexData, size_t vertexBytes, UINT stride,
                    const std::vector<uint16_t> *indexList, S_pixelUniforms *u)
    {
        ++waterStats.still;
        int stage = -1, stages = 0;
        for (; stages < kStages && tss[stages][D3DTSS_COLOROP] != D3DTOP_DISABLE; ++stages)
            if (c.textures[stages])
                stage = stages;
        if (stages > 2 || stage < 0)
            return;
        // Texture coordinates per metre.
        double perMetre = 1.0 / 8.0;
        const DWORD index = tss[stage][D3DTSS_TEXCOORDINDEX];
        uint32_t position = ~0u, coordinates = ~0u;
        for (const S_layout::S_attribute &a : c.layout->attributes) {
            if (a.location == 0 && a.format == EL_FLOAT3)
                position = a.offset;
            if (a.location == 4 + (index & 0xffff) && a.format == EL_FLOAT2)
                coordinates = a.offset;
        }
        if (position != ~0u && coordinates != ~0u && (index >> 16) == 0 && tss[stage][D3DTSS_TEXTURETRANSFORMFLAGS] == 0) {
            const auto *bytes = static_cast<const uint8_t *>(vertexData);
            const size_t corners = std::min<size_t>(indexList ? indexList->size() : c.count, 3 * 64);
            double metres = 0, units = 0;
            for (size_t t = 0; t + 2 < corners; t += 3) {
                F4 p[3];
                float uv[3][2];
                bool inside = true;
                for (int k = 0; k < 3 && inside; ++k) {
                    const size_t v = indexList ? (*indexList)[t + k] : t + k;
                    inside = v * stride + std::max(position + 12, coordinates + 8) <= vertexBytes;
                    if (!inside)
                        break;
                    D3DVECTOR q;
                    std::memcpy(&q, bytes + v * stride + position, 12);
                    p[k] = TransformPoint(q, world);
                    std::memcpy(uv[k], bytes + v * stride + coordinates, 8);
                }
                for (int k = 0; inside && k < 3; ++k) {
                    const int j = (k + 1) % 3;
                    const double dx = p[j].x - p[k].x, dy = p[j].y - p[k].y, dz = p[j].z - p[k].z;
                    const double du = uv[j][0] - uv[k][0], dv = uv[j][1] - uv[k][1];
                    metres += std::sqrt(dx * dx + dy * dy + dz * dz);
                    units += std::sqrt(du * du + dv * dv);
                }
            }
            if (metres > 1e-3 && units > 1e-6 && std::isfinite(units / metres))
                perMetre = units / metres;
        }
        u->waterFlags.x = stage;
        const double seconds = stillWater.time * 0.001;
        const bool wraps = tss[stage][D3DTSS_ADDRESSU] == D3DTADDRESS_WRAP && tss[stage][D3DTSS_ADDRESSV] == D3DTADDRESS_WRAP;
        if (Enhancements().waterMotion && wraps) {
            // The texture drifts 12 cm a second; the layer that sways it, 2.6 times its size, 35 cm a second across
            // it, swaying it by up to about 30 cm.
            const auto drift = [&](double metresPerSecond, double x, double y, double scale) {
                const double along = metresPerSecond * perMetre * scale * seconds;
                return F4{static_cast<float>(along * x - std::floor(along * x)), static_cast<float>(along * y - std::floor(along * y)), 0, 0};
            };
            const float scale = 0.38f;
            const F4 a = drift(0.12, 0.8, 0.6, 1.0), b = drift(0.35, -0.6, 0.8, scale);
            u->waterMotion = {a.x, a.y, b.x, b.y};
            u->waterWave.x = scale;
            u->waterWave.y = static_cast<float>(3.0 * perMetre);
            u->waterFlags.z = 1;
            ++waterStats.moving;
        }
        const float *sun = stillWater.sun;
        if (Enhancements().waterGlint && sun[1] < -0.05f) {
            // Towards the sun and up, in camera space (directions: the view's rotation).
            const float toSun[3] = {-sun[0], -sun[1], -sun[2]};
            float cs[3], up[3];
            for (int j = 0; j < 3; ++j) {
                cs[j] = toSun[0] * view.m[0][j] + toSun[1] * view.m[1][j] + toSun[2] * view.m[2][j];
                up[j] = view.m[1][j];
            }
            // A sharp highlight (a power of 2000: the sun's reflection, a degree or so wide), 16 times the sun's light
            // where it peaks: past white, so a glint is white but where the waves turn from it.
            u->waterSun = {cs[0], cs[1], cs[2], 16.0f};
            u->waterWave.w = 2000.0f;
            u->waterSunColor = {stillWater.sunColor[0], stillWater.sunColor[1], stillWater.sunColor[2], 0};
            u->waterUp = {up[0], up[1], up[2], 0};
            // The waves: a metre high for the texture's whole range of brightness (its few tenths' changes: slopes of
            // some degrees, which break the sun's reflection into glints along its path).
            u->waterWave.z = 1.0f;
            u->waterFlags.w = 1;
            ++waterStats.glinting;
        }
    }

    // Lengyel's oblique near plane: Direct3D's `projection` (clip z from 0 to w) with its near plane made `plane` (camera
    // space; kept where plane . (x, y, z, 1) >= 0), its far plane through the frustum's far corner opposite it.
    static D3DMATRIX Oblique(const D3DMATRIX &projection, const float plane[4])
    {
        D3DMATRIX inverse;
        if (!Invert(projection, &inverse))
            return projection;
        float clipPlane[2];
        for (int i = 0; i < 2; ++i)
            clipPlane[i] = inverse.m[i][0] * plane[0] + inverse.m[i][1] * plane[1] + inverse.m[i][2] * plane[2] + inverse.m[i][3] * plane[3];
        const float corner[4] = {clipPlane[0] > 0 ? 1.0f : clipPlane[0] < 0 ? -1.0f : 0.0f,
                                 clipPlane[1] > 0 ? 1.0f : clipPlane[1] < 0 ? -1.0f : 0.0f, 1.0f, 1.0f};
        float q[4], w = 0, along = 0;
        for (int j = 0; j < 4; ++j)
            q[j] = corner[0] * inverse.m[0][j] + corner[1] * inverse.m[1][j] + corner[2] * inverse.m[2][j] + corner[3] * inverse.m[3][j];
        for (int j = 0; j < 4; ++j) {
            w += q[j] * projection.m[j][3];
            along += q[j] * plane[j];
        }
        if (!(std::fabs(along) > 1e-12f))
            return projection;
        D3DMATRIX r = projection;
        for (int j = 0; j < 4; ++j)
            r.m[j][2] = w / along * plane[j];
        return r;
    }

    // A draw's vertex block for the reflection: mirrored (`mirror`, camera space), clipped at the water (`clip`), its
    // lights mirrored too; a vertex shader's (the sky) turned in clip space (`skyTurn`: its directions mirrored in a
    // plane through the camera, the sky being as far as anything). Half a pixel of the reflection's target.
    static void MirrorUniforms(S_vertexUniforms *u, const D3DMATRIX &mirror, const D3DMATRIX &skyTurn, const float clip[4],
                               float pixelX, float pixelY)
    {
        u->pixelOffset.x *= pixelX;
        u->pixelOffset.y *= pixelY;
        if (u->mode.x == 2) {
            // (oPos = v . M, M's column i rows[i].)
            float rows[4][4];
            std::memcpy(rows, u->rows, sizeof rows);
            D3DMATRIX m;
            for (int i = 0; i < 4; ++i)
                for (int k = 0; k < 4; ++k)
                    m.m[k][i] = rows[i][k];
            const D3DMATRIX t = Multiply(m, skyTurn);
            for (int i = 0; i < 4; ++i)
                for (int k = 0; k < 4; ++k)
                    rows[i][k] = t.m[k][i];
            std::memcpy(u->rows, rows, sizeof rows);
            return;
        }
        D3DMATRIX worldView, projection;
        std::memcpy(&worldView, u->worldView, 64);
        std::memcpy(&projection, u->projection, 64);
        worldView = Multiply(worldView, mirror);
        projection = Oblique(projection, clip);
        std::memcpy(u->worldView, &worldView, 64);
        std::memcpy(u->projection, &projection, 64);
        for (int i = 0; i < std::min(u->lighting.lightCount.x, kMaxLights); ++i) {
            S_lightUniform &l = u->lighting.lights[i];
            const D3DVECTOR p = {l.position.x, l.position.y, l.position.z}, d = {l.direction.x, l.direction.y, l.direction.z};
            l.position = TransformPoint(p, mirror);
            l.direction = TransformDirection(d, mirror);
        }
    }

    // (LS3DF.ini WaterReflections.) The frame's reflection, before it runs. The plane is the water draw's that weighs
    // most. The scene's draws up to the depth clear that ended it (but the water's own, what is pre-transformed and
    // what draws on part of the back buffer: a view of its own) are drawn again into the reflection's target, mirrored
    // in that plane and clipped at it, their triangles' facing turned; without sun shadows, alpha to coverage or a
    // soft fade (which read the frame's own targets). The water draws on that plane read it.
    void Reflect()
    {
        S_reflection &r = frame.reflection;
        if (waterDraws.empty() || !renderer->reflection)
            return;
        const uint32_t end = sceneEnd ? sceneEnd : static_cast<uint32_t>(frame.commands.size());
        const S_waterDraw *best = nullptr;
        for (const S_waterDraw &w : waterDraws)
            if (w.command < end && (!best || w.weight > best->weight))
                best = &w;
        if (!best)
            return;
        const float *n = best->normal, d = best->offset;
        D3DMATRIX mirror = Identity();
        for (int i = 0; i < 3; ++i)
            for (int j = 0; j < 3; ++j)
                mirror.m[i][j] = (i == j ? 1.0f : 0.0f) - 2.0f * n[i] * n[j];
        D3DMATRIX turn = mirror, inverse;
        for (int j = 0; j < 3; ++j)
            mirror.m[3][j] = -2.0f * d * n[j];
        if (!Invert(best->projection, &inverse))
            return;
        const D3DMATRIX skyTurn = Multiply(Multiply(inverse, turn), best->projection);
        const float clip[4] = {-n[0], -n[1], -n[2], 0.02f - d};     // (what is below the water, and 2 cm above it)
        const UINT width = present.BackBufferWidth, height = present.BackBufferHeight;
        const UINT targetWidth = ReflectionSize(width), targetHeight = ReflectionSize(height);
        std::vector<uint8_t> water(end, 0);
        for (uint32_t i : waterCommands)
            if (i < end)
                water[i] = 1;
        std::vector<uint32_t> vertexMap(frame.vertexBlocks.size(), ~0u), pixelMap(frame.pixelBlocks.size(), ~0u);
        for (uint32_t i = 0; i < end; ++i) {
            const S_command &c = frame.commands[i];
            if (water[i] || c.layout->pretransformed || c.viewport.x != 0 || c.viewport.y != 0 ||
                c.viewport.w != static_cast<float>(width) || c.viewport.h != static_cast<float>(height))
                continue;
            S_command mirrored = c;
            mirrored.shadowed = mirrored.water = false;
            mirrored.key.alphaToCoverage = 0;
            mirrored.key.cull = c.key.cull == D3DCULL_CW ? D3DCULL_CCW : c.key.cull == D3DCULL_CCW ? D3DCULL_CW : c.key.cull;
            mirrored.viewport = {0, 0, static_cast<float>(targetWidth), static_cast<float>(targetHeight), c.viewport.minZ, c.viewport.maxZ};
            mirrored.scissor = {0, 0, static_cast<int>(targetWidth), static_cast<int>(targetHeight)};
            if (vertexMap[c.vertexUniforms] == ~0u) {
                S_vertexUniforms u = frame.vertexBlocks[c.vertexUniforms];
                MirrorUniforms(&u, mirror, skyTurn, clip, static_cast<float>(width) / targetWidth, static_cast<float>(height) / targetHeight);
                frame.vertexBlocks.push_back(u);
                vertexMap[c.vertexUniforms] = static_cast<uint32_t>(frame.vertexBlocks.size() - 1);
            }
            mirrored.vertexUniforms = vertexMap[c.vertexUniforms];
            if (pixelMap[c.pixelUniforms] == ~0u) {
                S_pixelUniforms u = frame.pixelBlocks[c.pixelUniforms];
                if (u.coverage.x || u.coverage.z || u.shadow.x) {
                    u.coverage.x = u.coverage.z = 0;
                    u.shadow = {};
                    frame.pixelBlocks.push_back(u);
                    pixelMap[c.pixelUniforms] = static_cast<uint32_t>(frame.pixelBlocks.size() - 1);
                } else {
                    pixelMap[c.pixelUniforms] = c.pixelUniforms;
                }
            }
            mirrored.pixelUniforms = pixelMap[c.pixelUniforms];
            r.commands.push_back(mirrored);
        }
        if (r.commands.empty())
            return;
        // The water on the plane: how much it reflects, and its ripples (half a metre of the reflection's shift for a
        // unit of the water texture's change, at the projection's scale).
        const float strength = std::min(std::max(Enhancements().waterReflectionStrength, 0), 100) * 0.01f;
        const float ripples = 0.5f * 0.5f * best->projection.m[1][1];
        const S_pixelUniforms &bestPixels = frame.pixelBlocks[frame.commands[best->command].pixelUniforms];
        const F4 clear = bestPixels.pixelFlags.x ? bestPixels.fogColor : F4{0, 0, 0, 1};
        r.clear[0] = clear.x, r.clear[1] = clear.y, r.clear[2] = clear.z;
        for (const S_waterDraw &w : waterDraws) {
            if (w.command >= end || n[0] * w.normal[0] + n[1] * w.normal[1] + n[2] * w.normal[2] < 0.999f ||
                std::fabs(w.offset - d) > 0.05f + 0.01f * d)
                continue;
            S_command &c = frame.commands[w.command];
            S_pixelUniforms u = frame.pixelBlocks[c.pixelUniforms];
            // (LS3DF.ini RenderScale: read by the scene's pixel, where it is drawn into the scene's targets.)
            const bool scaled = w.command < frame.scaledEnd;
            u.water = {strength, 1.0f / (scaled ? renderer->sceneWidth : width), 1.0f / (scaled ? renderer->sceneHeight : height),
                       ripples};
            u.waterPlane = {w.normal[0], w.normal[1], w.normal[2], 0};
            u.waterFlags = {w.stage, w.blended ? 1 : 0, u.waterFlags.z, u.waterFlags.w};
            frame.pixelBlocks.push_back(u);
            c.pixelUniforms = static_cast<uint32_t>(frame.pixelBlocks.size() - 1);
            c.water = true;
            ++waterStats.readers;
        }
        r.active = true;
        ++waterStats.reflections;
        waterStats.mirrored += static_cast<uint32_t>(r.commands.size());
    }

    // (LS3DF.ini SunShadows.) A draw that takes the frame's sun shadows: which casters', and its camera space in the
    // light's (the camera's own: a mirror's draws take them as well).
    void ShadowReceiver(S_command *c, S_pixelUniforms *u)
    {
        if (!shadowViewKnown || std::memcmp(&view, &shadowView, sizeof view) != 0) {
            D3DMATRIX inverseView;
            shadowViewInvertible = Invert(view, &inverseView);
            if (shadowViewInvertible)
                shadowToLight = Multiply(inverseView, sunLight);
            shadowView = view;
            shadowViewKnown = true;
        }
        if (!shadowViewInvertible)
            return;
        u->shadow = {1, static_cast<int32_t>(receiver[0]), static_cast<int32_t>(receiver[1]), 0};
        for (int k = 0; k < 3; ++k)
            u->shadowRows[k] = {shadowToLight.m[0][k], shadowToLight.m[1][k], shadowToLight.m[2][k], shadowToLight.m[3][k]};
        c->shadowed = true;
    }

    S_pixelUniforms PixelUniforms(S_command &c)
    {
        S_pixelUniforms u = {};
        for (int s = 0; s < kStages; ++s) {
            S_texture *t = textures[s];
            c.textures[s] = t;
            if (t && t->refs)
                ++t->refs;                  // (held until the frame runs)
            else
                c.textures[s] = nullptr;
            u.colorStage[s] = {static_cast<int32_t>(tss[s][D3DTSS_COLOROP]), static_cast<int32_t>(tss[s][D3DTSS_COLORARG1]),
                               static_cast<int32_t>(tss[s][D3DTSS_COLORARG2]), c.textures[s] ? 1 : 0};
            u.alphaStage[s] = {static_cast<int32_t>(tss[s][D3DTSS_ALPHAOP]), static_cast<int32_t>(tss[s][D3DTSS_ALPHAARG1]),
                               static_cast<int32_t>(tss[s][D3DTSS_ALPHAARG2]), 0};
            u.bumpMatrix[s] = {AsFloat(tss[s][D3DTSS_BUMPENVMAT00]), AsFloat(tss[s][D3DTSS_BUMPENVMAT01]),
                               AsFloat(tss[s][D3DTSS_BUMPENVMAT10]), AsFloat(tss[s][D3DTSS_BUMPENVMAT11])};
            c.samplers[s] = Sampler(s);
        }
        u.textureFactor = Color(static_cast<D3DCOLOR>(rs[D3DRS_TEXTUREFACTOR]));
        u.fogColor = Color(static_cast<D3DCOLOR>(rs[D3DRS_FOGCOLOR]));
        u.pixelFlags = {rs[D3DRS_FOGENABLE] ? 1 : 0, rs[D3DRS_SPECULARENABLE] ? 1 : 0,
                        rs[D3DRS_ALPHATESTENABLE] ? static_cast<int32_t>(rs[D3DRS_ALPHAFUNC]) : 0,
                        static_cast<int32_t>(rs[D3DRS_ALPHAREF] & 255)};
        // y: the stages whose texture is a lightmap, drawn through the cubic filter (LS3DF.ini BicubicLightmaps).
        int32_t cubic = 0;
        if (Enhancements().bicubicLightmaps) {
            for (int s = 0; s < kStages; ++s) {
                if (c.textures[s] && c.textures[s]->lightmap)
                    cubic |= 1 << s;
            }
        }
        u.coverage = {c.key.alphaToCoverage, cubic, 0, PerPixelLit(*c.layout) ? 1 : 0};
        // (LS3DF.ini LodFades.) A level of detail's share of the pixels, while it cross-fades with the next.
        if (ditherFrom > 0.0f || ditherTo < 1.0f) {
            u.dither = {ditherFrom, ditherTo, 1.0f, 0.0f};
            ++ditherDraws;
        }
        return u;
    }

    S_samplerKey Sampler(int stage) const
    {
        const DWORD *t = tss[stage];
        S_samplerKey key = {};
        key.minFilter = static_cast<uint8_t>(t[D3DTSS_MINFILTER]);
        key.magFilter = static_cast<uint8_t>(t[D3DTSS_MAGFILTER]);
        key.mipFilter = static_cast<uint8_t>(t[D3DTSS_MIPFILTER]);
        key.addressU = static_cast<uint8_t>(t[D3DTSS_ADDRESSU]);
        key.addressV = static_cast<uint8_t>(t[D3DTSS_ADDRESSV]);
        key.anisotropy = static_cast<uint8_t>(std::min<DWORD>(t[D3DTSS_MAXANISOTROPY], 16));
        key.lodBias = static_cast<int16_t>(AsFloat(t[D3DTSS_MIPMAPLODBIAS]) * 256);
        // Anisotropic filtering is of all three filters: the only form Direct3D 12 takes on every driver
        // (with a point mip filter, or a point filter for minification or magnification, CreateSampler
        // refuses the filter and removes the device). The other APIs draw the same, for the same pictures.
        if ((key.minFilter == D3DTEXF_ANISOTROPIC || key.magFilter == D3DTEXF_ANISOTROPIC) && key.anisotropy > 1) {
            key.minFilter = key.magFilter = D3DTEXF_ANISOTROPIC;
            if (key.mipFilter == D3DTEXF_POINT)
                key.mipFilter = D3DTEXF_LINEAR;
        }
        return key;
    }

    // ---- the frame's run
    // The frame's textures to the GPU and its draws into the back buffer; the frame is then done with.
    // Ambient occlusion comes before the next command, if a scene was drawn and it has not been done.
    void SplitForOcclusion()
    {
        S_occlusion &o = frame.occlusion;
        if (!o.seen || o.active || occlusionDone)
            return;
        o.active = true;
        o.split = static_cast<uint32_t>(frame.commands.size());
        occlusionDone = true;
    }
    // (LS3DF.ini RenderScale, Sharpening, Bloom, ToneCurve.) The commands drawn into the scene's targets: up to the frame's last clear
    // of the whole depth that follows a 3D draw, and at least the scene that ambient occlusion ends. In a mission the
    // game draws the world, clears the depth, draws the weapon in the hand, clears it again and draws the HUD: its 3D
    // models (the compass, the order icons, the crosshair) and then its 2D. What follows that clear is drawn on the
    // back buffer, over a cleared depth as the game's own was. A run without such a clear (the menus, whose 3D desk is
    // drawn under their 2D text with no clear between them; movies) is drawn on the back buffer whole, and once a
    // frame has drawn on it (the rest of a frame read back in the middle), the rest of the frame is drawn there. The
    // scene's depth (soft particles, the shore) is of the scene's size, so a draw that fades with it and is drawn on
    // the back buffer is drawn as the game drew it.
    void SplitForScale()
    {
        frame.scaledEnd = 0;
        const uint32_t n = static_cast<uint32_t>(frame.commands.size());
        if (!renderer->sceneScaled || backBufferDrawn || !n)
            return;
        uint32_t first3d = n, end = 0;
        for (uint32_t i = 0; i < n; ++i) {
            const S_command &c = frame.commands[i];
            if (first3d == n && !c.layout->pretransformed)
                first3d = i;
            else if (first3d < i && c.clearsDepth)
                end = i;
        }
        if (end && frame.occlusion.active)
            end = std::max(end, frame.occlusion.split);
        frame.scaledEnd = end;
        backBufferDrawn = end < n;
        for (uint32_t i = end; i < n; ++i) {
            S_command &c = frame.commands[i];
            if (frame.pixelBlocks[c.pixelUniforms].coverage.z == 0)
                continue;
            S_pixelUniforms u = frame.pixelBlocks[c.pixelUniforms];
            u.coverage.z = 0;
            frame.pixelBlocks.push_back(u);
            c.pixelUniforms = static_cast<uint32_t>(frame.pixelBlocks.size() - 1);
        }
    }
    // `readBack`: run for a back-buffer read, not a present (only the diagnostic markers tell them apart).
    bool RunFrame(bool readBack = false)
    {
        const uint32_t job = ++renderJobs;
        diag::g_renderJob = job;
        const uint32_t commands = static_cast<uint32_t>(frame.commands.size());
        diag::Mark(diag::EV_RUN_FRAME_BEGIN, job, readBack ? 1 : 0);
        SplitForOcclusion();            // (a frame read back before its first blended draw)
        SplitForScale();
        Reflect();
        DropDeadTextures();
        diag::Mark(diag::EV_TEXTURE_UPLOAD_BEGIN, job);
        uint32_t uploaded = 0;
        // (The sun shadows' cutouts read textures too: LS3DF.ini DetailedShadows.)
        for (std::vector<S_command> *list : {&frame.commands, &frame.sun.commands})
            for (S_command &c : *list) {
                for (S_texture *t : c.textures)
                    if (t && (t->dirty || !t->gpu)) {
                        renderer->UploadTexture(t);
                        t->dirty = false;
                        ++uploaded;
                    }
                if (S_texture *t = c.nextFrame; t && (t->dirty || !t->gpu)) {
                    renderer->UploadTexture(t);
                    t->dirty = false;
                    ++uploaded;
                }
            }
        diag::Mark(diag::EV_TEXTURE_UPLOAD_END, job, uploaded);
        if (g_frameObserver)
            g_frameObserver(frame, g_frameObserverContext);
        diag::Mark(diag::EV_RENDERER_RUN_BEGIN, job);
        const bool ok = renderer->Run(frame);
        diag::Mark(diag::EV_RENDERER_RUN_END, job);
        DropFrame();
        diag::Mark(diag::EV_RUN_FRAME_END, job, commands);
        return ok;
    }
    void DropFrame()
    {
        for (S_command &c : frame.commands) {
            for (S_texture *t : c.textures)
                if (t)
                    Release(reinterpret_cast<Texture *>(t));
            if (c.nextFrame)
                Release(reinterpret_cast<Texture *>(c.nextFrame));
        }
        for (S_command &c : frame.sun.commands)
            for (S_texture *t : c.textures)
                if (t)
                    Release(reinterpret_cast<Texture *>(t));
        frame.commands.clear();
        frame.vertices.clear();
        frame.indices.clear();
        frame.vertexBlocks.clear();
        frame.pixelBlocks.clear();
        frame.occlusion = {};
        frame.scaledEnd = 0;
        frame.sun.count = 0;
        frame.sun.commands.clear();
        frame.reflection.active = false;
        frame.reflection.commands.clear();
        waterCommands.clear();
        waterDraws.clear();
        sceneEnd = 0;
    }
    void DropDeadTextures()
    {
        for (void *dead : deadTextures)
            renderer->ReleaseTexture(dead);
        deadTextures.clear();
    }

    Renderer *renderer;
    S_stats stats;
    std::recursive_mutex m;
    bool open = false, made = false, depth = false;
    D3DPRESENT_PARAMETERS present = {};
    S_surface backSurface, depthSurface;
    std::vector<D3DDISPLAYMODE> modes;
    UINT modesAdapter = 0;              // the adapter `modes` lists
    D3DGAMMARAMP gamma = IdentityRamp();
    bool rampActive = false;
    bool occlusionDone = false;         // ambient occlusion has been done in this frame
    bool backBufferDrawn = false;       // this frame has drawn on the back buffer after its scene (LS3DF.ini RenderScale)
    bool sceneOver = false;             // a depth clear has come since the frame's scene (LS3DF.ini SoftParticles)
    bool particles = false;             // the draws are particles (MarkParticles; LS3DF.ini SoftParticles)
    float ditherFrom = 0.0f, ditherTo = 1.0f;   // the pixels the draws keep (MarkDither; LS3DF.ini LodFades)
    size_t ditherDraws = 0;                     // the draws given part of the pixels, since the last stats
    // LS3DF.ini SunShadows: the casters whose shadows the draws take (MarkShadowReceiver), the light's space
    // (SetSunShadows), and the camera's space in it for the view last seen.
    uint32_t receiver[2] = {};
    D3DMATRIX sunLight = Identity(), shadowView = Identity(), shadowToLight = Identity();
    bool shadowViewKnown = false, shadowViewInvertible = false;
    std::vector<float> sunScratch;
    // LS3DF.ini WaterReflections, WaterShoreline: the draws are water (MarkWater); this frame's water draws, and those
    // of them that are flat (the reflection's candidates); the command after the scene (0: it has not ended).
    struct S_waterDraw {
        uint32_t command;
        float normal[3], offset;            // its plane in camera space: normal . p + offset = 0, the camera in front
        float weight;                       // how large it is seen
        int32_t stage;                      // its texture's
        bool blended;                       // by its alpha
        D3DMATRIX projection;
    };
    bool waterMark = false;
    // (LS3DF.ini WaterMotion, WaterGlint.) The water drawn is still water (MarkStillWater): its time and sun.
    bool stillMark = false;
    S_stillWater stillWater = {};
    // (LS3DF.ini WaterFrameBlend.) The water drawn is an animation's frame, and its next (MarkWaterFrame).
    S_texture *frameCurrent = nullptr, *frameNext = nullptr;
    float frameFraction = 0.0f;
    uint64_t textureSerial = 0;         // (the last texture's S_texture::serial)
    // (SDLGPUStats: what became of them, over the stats' 5 seconds.)
    enum E_waterRefusal { WATER_NOT_SCENE, WATER_BLEND, WATER_STAGES, WATER_NO_TRIANGLES, WATER_NOT_FLAT, WATER_CAMERA, WATER_REFUSALS };
    struct S_waterStats {
        uint32_t marked, shore, candidates, reflections, mirrored, readers, still, moving, glinting, animated, blended,
            drifting, measured, refused[WATER_REFUSALS];
        float unevenSpread, unevenSize;
    } waterStats = {};
    std::vector<uint32_t> waterCommands;
    std::vector<S_waterDraw> waterDraws;
    std::vector<float> waterScratch;
    uint32_t sceneEnd = 0;
    uint32_t presents = 0, renderJobs = 0;      // (the diagnostic markers' ids)
    // The device's state.
    DWORD rs[256] = {};
    DWORD tss[8][32] = {};
    S_texture *textures[8] = {};
    S_buffer *stream0 = nullptr, *indices = nullptr;
    UINT streamStride = 0, baseVertex = 0;
    D3DMATRIX world = Identity(), view = Identity(), projection = Identity(), textureMatrix[8];
    D3DVIEWPORT8 viewport = {};
    D3DMATERIAL8 currentMaterial = {};
    std::map<DWORD, S_light> lights;
    unsigned lightOrder = 0;
    DWORD vertexFormat = 0;
    F4 constants[96] = {};
    std::map<DWORD, S_shader> shaders;
    DWORD nextShader = 1;
    std::map<DWORD, S_layout> fvfLayouts;
    std::vector<S_texture *> liveTextures;

    std::vector<void *> deadTextures;

    // The frame being recorded.
    S_frame frame;
};

}  // namespace

const std::vector<uint8_t> &LevelBytes(const S_texture &t, UINT level, std::vector<uint8_t> *scratch)
{
    bool convert;
    GpuFormat(t.format, &convert);
    if (!convert)
        return t.data[level];
    const S_surface &s = t.surfaces[level];
    uint32_t rowBytes, rowCount;
    FormatRows(t.format, s.width, s.height, &rowBytes, &rowCount);
    scratch->resize(static_cast<size_t>(s.width) * s.height * 4);
    for (UINT y = 0; y < s.height; ++y)
        ToBgra(t.format, t.data[level].data() + static_cast<size_t>(y) * rowBytes, s.width,
               scratch->data() + static_cast<size_t>(y) * s.width * 4);
    return *scratch;
}

Device *MakeDevice(Renderer *renderer) { return new DeviceFixed(renderer); }

}  // namespace ls3d::gfx::fixed
