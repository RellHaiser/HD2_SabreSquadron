// Volumetrics part 1: the light shafts and the clouds (game/volumetrics.cpp, the original's 0x00480390..0x00483eb0)
// against the original executable's. cmd_diff.cpp's world, fakes and call logger are included (CMD_DIFF_NO_MAIN); the
// module's calls go through vo_calls.s / vo_calls.inc (gen_cmd_calls.py vo). The lights are fake light frames of the
// test's under sectors (their visible bit), a dummy or nothing; the camera is the scene's active one; the textures are
// IGraph::LoadTexture's (images of the test's, a failure at the case's texture); the render states and the driver's
// states are kept per side (Get answers the last Set); DrawPrimitives logs the vertices it is given (their words; the
// clouds' as a hash); AngleBetween2D is the original's (0x00788a10, human_movement's) on both sides.
//
// Each case starts on each side with the module emptied (Free) and the clouds freed, the lights placed (near the camera,
// turned, on or off, in a visible sector or not), the render states. Then the same sequence: volumetrics.bin loaded (made
// by the test: the shafts' fields and cones in any order, some left out, unknown chunks, lights not found or not
// lights, cut short where a shaft's chunk or field starts, a header short, the root not 1, empty or missing; or one of
// the game's files with lights of its names), Prune, Render (the camera turned and moved, the lights moved, switched,
// moved to another parent or none, the sectors shown or hidden), a shaft drawn directly (its distance across the
// fades), a cone built or drawn directly (fades under 0, 0, between, 1), the clouds loaded, freed and drawn, Free, the
// fields poked (the shafts' fades and turns, the cones' shapes). After each step: the module's fields, every shaft
// (its light, fields, cones: texture, image, every byte past the name), the clouds' images and buffers, every call made
// into the game and the engine.
// MinGW; build_vo.bat; runs vo_diff.exe ("vo_diff: N checks, 0 failures"). Env: HD2_VO_CASES (default 1,500;
// HD2_VO_QUICK: 300), HD2_VO_SEED, HD2_VO_SHOW (1: the port's lines; 2: both), HD2_VO_ONLY (the case shown),
// HD2_VO_TRACE (each step named as it starts), HD2_VO_GAME (the game's MISSIONS folder; default
// H:\HD2_Unpacked\MISSIONS: its volumetrics.bin files are loaded too when there), HD2_VO_FPU (the FPU control
// word printed before each step).
#define HARNESS_NAME "vo_diff"
#define CMD_CALLS_INC "vo_calls.inc"
#define CMD_DIFF_NO_MAIN
#include "cmd_diff.cpp"

#include <functional>

#define private public
#define protected public
#include "common/chunk.h"
#include "game/volumetrics.cpp"
#undef protected
#undef private

static_assert(offsetof(S_VolumetricCone, angle) == 0x004, "cone layout");
static_assert(offsetof(S_VolumetricCone, flat) == 0x018, "cone layout");
static_assert(offsetof(S_VolumetricCone, image) == 0x01C, "cone layout");
static_assert(offsetof(S_VolumetricCone, fan) == 0x020, "cone layout");
static_assert(offsetof(S_VolumetricCone, fanUV) == 0x068, "cone layout");
static_assert(offsetof(S_VolumetricCone, cone) == 0x080, "cone layout");
static_assert(offsetof(S_VolumetricCone, alphas) == 0x350, "cone layout");
static_assert(offsetof(S_VolumetricCone, rotate) == 0x3C8, "cone layout");
static_assert(offsetof(S_VolumetricCone, uvScale) == 0x3DC, "cone layout");
static_assert(sizeof(S_VolumetricCone) == 0x3E0, "cone layout");

// ---- the port's side of what the module calls and the test provides ----
int RW_DATA_CALL dtaOpenWrite(const char *name, int) { return H::FileOpenWrite(name); }
int RW_DATA_CALL dtaSeek(int h, int offset, int origin) { return H::FileSeek(h, offset, origin); }
int RW_DATA_CALL dtaWrite(int h, const void *data, int size) { return H::FileWrite(h, data, size); }
namespace H {
void LogDebugText(const char *format, va_list args)
{
    char text[2048];
    std::vsnprintf(text, sizeof text, format, args);
    if (*g_case)
        g_log[g_side].push_back(std::string("dbgPrintf ") + text);
}
void __cdecl O_dbgPrintf(const char *format, ...)
{
    va_list args;
    va_start(args, format);
    LogDebugText(format, args);
    va_end(args);
}
}  // namespace H
extern "C" void dbgPrintf(const char *format, ...)
{
    va_list args;
    va_start(args, format);
    H::LogDebugText(format, args);
    va_end(args);
}

void *operator new(size_t n) { return std::calloc(n ? n : 1, 1); }
void operator delete(void *p) noexcept { std::free(p); }
void operator delete(void *p, size_t) noexcept { std::free(p); }
static C_ActorCreator *g_creatorTable[ACTOR_TYPE_COUNT];
C_ActorCreator **g_actorCreators = g_creatorTable;
void C_Actor::Init() {}
void C_Actor::Done() {}
int C_Actor::GetSeatAmmoCount(int) { return 0; }
void C_Actor::GetBoxCorners(S_vector4 *) {}
int ShowMessage(const char *, const char *, unsigned int) { return 0; }

// LS3DF.dll's math (the original's calls go there too).
template <class T> T Ls3dfFn(const char *name) { return reinterpret_cast<T>(reinterpret_cast<void *>(Ls3df(name))); }
void __stdcall S_matrix::SetDir3(const S_vector &dir, const S_vector &up)
{
    static const auto f =
        Ls3dfFn<void(__stdcall *)(S_matrix *, const S_vector &, const S_vector &)>("?SetDir3@S_matrix@@QAGXABUS_vector@@0@Z");
    f(this, dir, up);
}
void __stdcall S_matrix::SetDir(const S_vector &dir, const S_vector &up)
{
    static const auto f =
        Ls3dfFn<void(__stdcall *)(S_matrix *, const S_vector &, const S_vector &)>("?SetDir@S_matrix@@QAGXABUS_vector@@0@Z");
    f(this, dir, up);
}
// (human_movement.cpp's, not linked: the original's on both sides; ECX, EDX, the answer in ST0.)
float AngleBetween2D(const float *a, const float *b)
{
    using T = float(__attribute__((fastcall)) *)(const float *, const float *);
    return OriginalAt<T>(0x00788a10)(a, b);
}

namespace H {

#define OT __attribute__((thiscall))
int __cdecl O_Atexit(void *) { return 0; }

// ---- the original's module ----
constexpr uint32_t O_CONE_CTOR = 0x00481080, O_CONE_DTOR = 0x00480d00, O_CONE_LOAD = 0x00481440,
                   O_CONE_BUILD = 0x00480740, O_CONE_RENDER = 0x00480390, O_SHAFT_CTOR = 0x00481320,
                   O_SHAFT_DTOR = 0x00481380, O_SHAFT_DELETE_CONES = 0x004813d0, O_SHAFT_LOAD = 0x00481810,
                   O_SHAFT_REFRESH = 0x00480fa0, O_SHAFT_DRAW = 0x00480d80, O_FREE = 0x00482d70, O_LOAD = 0x00482a00,
                   O_PRUNE = 0x00482980, O_RENDER = 0x00482260, O_FREE_CLOUDS = 0x00483de0,
                   O_LOAD_CLOUDS = 0x00483e50, O_DRAW_CLOUDS = 0x00482e50;
constexpr uint32_t O_CLOUDS = 0x0089b74c, O_CLOUD_VERTICES = 0x0089b754;
using T_This = void(OT *)(void *);
using T_ThisBool = void(OT *)(void *, uint32_t);
using T_ThisInt = void(OT *)(void *, int);
using T_Load = uint32_t(OT *)(void *, C_chunk *);
using T_Build = void(OT *)(void *, uint32_t, float);
using T_ConeRender = void(OT *)(void *, int, float, float);
using T_Draw = uint32_t(OT *)(void *, int, const S_vector *, float);

template <typename T> T &O(uint32_t at) { return *OriginalAt<T *>(at); }

uint8_t *g_origVol;                                     // (the original's C_Volumetrics: 0x20 bytes)
C_Volumetrics *g_portVol;
// The shafts: the original's vector at +4 (begin, end, capacity); the port's m_shafts.
std::vector<uint8_t *> Shafts()
{
    std::vector<uint8_t *> v;
    if (g_side) {
        uint8_t **b = *reinterpret_cast<uint8_t ***>(g_origVol + 4), **e = *reinterpret_cast<uint8_t ***>(g_origVol + 8);
        for (uint8_t **p = b; b && p != e; ++p)
            v.push_back(*p);
    } else {
        for (S_Volumetric *s : g_portVol->m_shafts)
            v.push_back(reinterpret_cast<uint8_t *>(s));
    }
    return v;
}
// A shaft's cones: the original's vector at +4 (its allocator byte; begin +8, end +0xC); the port's member.
std::vector<uint8_t *> Cones(uint8_t *shaft)
{
    std::vector<uint8_t *> v;
    if (g_side) {
        uint8_t **b = *reinterpret_cast<uint8_t ***>(shaft + 8), **e = *reinterpret_cast<uint8_t ***>(shaft + 0xC);
        for (uint8_t **p = b; b && p != e; ++p)
            v.push_back(*p);
    } else {
        for (S_VolumetricCone *c : reinterpret_cast<S_Volumetric *>(shaft)->cones)
            v.push_back(reinterpret_cast<uint8_t *>(c));
    }
    return v;
}
// A shaft's fields: the original's offsets, the port's.
struct S_Field {
    const char *name;
    uint32_t orig;
    size_t port;
};
const S_Field SHAFT_FIELDS[] = {
    {"distance", 0x14, offsetof(S_Volumetric, distance)},
    {"depth", 0x18, offsetof(S_Volumetric, depthDistance)},
    {"inEnd", 0x1C, offsetof(S_Volumetric, fadeInEnd)},
    {"inStart", 0x20, offsetof(S_Volumetric, fadeInStart)},
    {"distanceTurn", 0x28, offsetof(S_Volumetric, distanceTurn)},
    {"viewTurn", 0x2C, offsetof(S_Volumetric, viewTurn)},
    {"outEnd", 0x30, offsetof(S_Volumetric, fadeOutEnd)},
    {"outStart", 0x34, offsetof(S_Volumetric, fadeOutStart)},
    {"base", 0x38, offsetof(S_Volumetric, base)},
    {"viewX", 0x3C, offsetof(S_Volumetric, viewDir)},
    {"viewZ", 0x40, offsetof(S_Volumetric, viewDir) + 4},
    {"viewAngle", 0x44, offsetof(S_Volumetric, viewAngle)},
};
constexpr int SHAFT_FIELD_COUNT = int(sizeof SHAFT_FIELDS / sizeof *SHAFT_FIELDS);
float &ShaftFloat(uint8_t *shaft, int k) { return *reinterpret_cast<float *>(shaft + (g_side ? SHAFT_FIELDS[k].orig : SHAFT_FIELDS[k].port)); }
uint8_t &ShaftVisible(uint8_t *shaft) { return g_side ? shaft[0x24] : *reinterpret_cast<uint8_t *>(&reinterpret_cast<S_Volumetric *>(shaft)->visible); }
uint8_t *ShaftFrame(uint8_t *shaft) { return *reinterpret_cast<uint8_t **>(shaft); }
// The module's fields: the turn, +0x14, the last direction.
float &VolFloat(int k)
{
    static const size_t port[] = {offsetof(C_Volumetrics, m_yaw), offsetof(C_Volumetrics, m_unknown14),
                                  offsetof(C_Volumetrics, m_viewDir), offsetof(C_Volumetrics, m_viewDir) + 4};
    return *reinterpret_cast<float *>(g_side ? g_origVol + 0x10 + 4 * k : reinterpret_cast<uint8_t *>(g_portVol) + port[k]);
}
std::string ConeTexture(const uint8_t *cone)
{
    if (g_side) {
        const uint8_t *rep = *reinterpret_cast<const uint8_t *const *>(cone);
        return rep ? F("%d:", *reinterpret_cast<const int *>(rep + 4)) + reinterpret_cast<const char *>(rep + 8) : "none";
    }
    const C_str &t = reinterpret_cast<const S_VolumetricCone *>(cone)->texture;
    return t.m_rep ? F("%d:", int(t.Size())) + t.c_str() : "none";
}
IImage *&CloudImage(int k) { return g_side ? O<IImage *>(O_CLOUDS + 4 * uint32_t(k)) : g_clouds.images[k]; }
S_LitVertex *&CloudVertices(int k)
{
    return g_side ? O<S_LitVertex *>(O_CLOUD_VERTICES + 4 * uint32_t(k)) : g_cloudVertices[k];
}

// The module's functions on the current side.
void CallFree()
{
    if (g_side)
        OriginalAt<T_This>(O_FREE)(g_origVol);
    else
        g_portVol->Free();
}
void CallLoad()
{
    if (g_side)
        OriginalAt<T_This>(O_LOAD)(g_origVol);
    else
        g_portVol->Load();
}
void CallPrune(bool load)
{
    if (g_side)
        OriginalAt<T_ThisBool>(O_PRUNE)(g_origVol, load);
    else
        g_portVol->Prune(load);
}
void CallRender(int time)
{
    if (!OriginalHas(O_RENDER))     // (the server has none)
        return;
    if (g_side)
        OriginalAt<T_ThisInt>(O_RENDER)(g_origVol, time);
    else
        g_portVol->Render(time);
}
bool CallDraw(uint8_t *shaft, int time, const S_vector &camera, float yaw)
{
    if (!OriginalHas(O_SHAFT_DRAW))     // (the server has none)
        return 0;
    if (g_side)
        return OriginalAt<T_Draw>(O_SHAFT_DRAW)(shaft, time, &camera, yaw) & 0xFF;
    return reinterpret_cast<S_Volumetric *>(shaft)->Draw(time, camera, yaw);
}
void CallBuild(uint8_t *cone, bool load, float base)
{
    if (!OriginalHas(O_CONE_BUILD))     // (the server has none)
        return;
    if (g_side)
        OriginalAt<T_Build>(O_CONE_BUILD)(cone, load, base);
    else
        reinterpret_cast<S_VolumetricCone *>(cone)->Build(load, base);
}
void CallConeRender(uint8_t *cone, int time, float phase, float fade)
{
    if (!OriginalHas(O_CONE_RENDER))     // (the server has none)
        return;
    if (g_side)
        OriginalAt<T_ConeRender>(O_CONE_RENDER)(cone, time, phase, fade);
    else
        reinterpret_cast<S_VolumetricCone *>(cone)->Render(time, phase, fade);
}
void CallRefresh(uint8_t *shaft, bool load)
{
    if (g_side)
        OriginalAt<T_ThisBool>(O_SHAFT_REFRESH)(shaft, load);
    else
        reinterpret_cast<S_Volumetric *>(shaft)->Refresh(load);
}
void CallDeleteCones(uint8_t *shaft)
{
    if (g_side)
        OriginalAt<T_This>(O_SHAFT_DELETE_CONES)(shaft);
    else
        reinterpret_cast<S_Volumetric *>(shaft)->DeleteCones();
}
void CallFreeClouds()
{
    if (g_side)
        OriginalAt<T_This>(O_FREE_CLOUDS)(OriginalAt<void *>(O_CLOUDS));
    else
        FreeClouds();
}
void CallLoadClouds()
{
    if (g_side)
        OriginalAt<T_This>(O_LOAD_CLOUDS)(OriginalAt<void *>(O_CLOUDS));
    else
        LoadClouds();
}
void CallDrawClouds(int time)
{
    if (!OriginalHas(O_DRAW_CLOUDS))     // (the server has none)
        return;
    if (g_side)
        OriginalAt<T_ThisInt>(O_DRAW_CLOUDS)(OriginalAt<void *>(O_CLOUDS), time);
    else
        DrawClouds(time);
}

// ---- a small generator of its own (a made file's, from one word) ----
struct S_Rng {
    uint32_t s;
    explicit S_Rng(uint32_t seed) : s(seed * 2654435761u + 12345u) {}
    uint32_t Next()
    {
        s ^= s << 13;
        s ^= s >> 17;
        s ^= s << 5;
        return s;
    }
    int I(int lo, int hi) { return lo + int(Next() % uint32_t(hi - lo + 1)); }
    bool P(double p) { return (Next() & 0xFFFFFF) < uint32_t(p * 0x1000000); }
    float Q(int lo, int hi, float step) { return float(I(lo, hi)) * step; }
};

// ---- one case ----
enum {
    OP_LOAD, OP_PRUNE, OP_RENDER, OP_MOVE, OP_DRAW, OP_BUILD, OP_CONE_RENDER, OP_CLOUDS_LOAD, OP_CLOUDS_FREE,
    OP_CLOUDS_DRAW, OP_FREE, OP_POKE, OP_REFRESH, OP_COUNT
};
const char *const OP_NAMES[] = {"Load", "Prune", "Render", "Move", "Draw", "Build", "ConeRender", "LoadClouds",
                                "FreeClouds", "DrawClouds", "Free", "Poke", "Refresh"};
struct S_VoOp {
    int kind = OP_RENDER;
    uint32_t a = 0, b = 0, c = 0, d = 0, e = 0;
};
constexpr int VO_LIGHTS = 8, VO_SECTORS = 3;
struct S_VoLight {
    std::string name;
    int parent = 0;                                     // 0..2 a sector, 3 the dummy, 4 none
    S_vector pos;
    S_quat rot = S_quat(1.0f, 0.0f, 0.0f, 0.0f);
    bool on = true;
};
struct S_VoCase {
    std::vector<S_VoLight> lights;
    uint32_t sectorsVisible = 7;
    S_vector camera;
    S_quat cameraRot = S_quat(1.0f, 0.0f, 0.0f, 0.0f);
    int state3 = 1, state0E = 1, state0D = 0;
    int textureFail = -1;                               // (the LoadTexture call that fails; -1 none)
    int gameFile = -1;                                  // (the game's file its loads use mostly; -1 made ones)
    bool clouds = false;
    std::vector<S_VoOp> ops;
};
int g_voCases, g_voOps, g_voLoads, g_voDrawn, g_voCones, g_voCloudDraws;

// The game's volumetrics.bin files (HD2_VO_GAME) and their lights' names.
struct S_GameFile {
    std::string name, bytes;
    std::vector<std::string> lights;
};
std::vector<S_GameFile> g_gameFiles;

S_quat RandomRot(S_Rng &r)
{
    if (r.P(0.08)) {                                    // (looking straight up or down, or nearly: no ground direction)
        static const float tiny[] = {0.0f, 0.0f, 1e-5f, -1e-5f, 1e-3f};
        const float c = 0.70710677f, e = tiny[r.I(0, 4)];
        const float n = std::sqrt(c * c + c * c + e * e);
        return r.P(0.5) ? S_quat(c / n, (r.P(0.5) ? c : -c) / n, e / n, 0.0f)
                        : S_quat(c / n, (r.P(0.5) ? c : -c) / n, 0.0f, e / n);
    }
    if (r.P(0.3)) {                                     // (about y alone: a level light or camera)
        const float a = r.Q(-314, 314, 0.01f);
        return S_quat(std::cos(a * 0.5f), 0.0f, std::sin(a * 0.5f), 0.0f);
    }
    S_quat q(r.Q(-100, 100, 1.0f), r.Q(-100, 100, 1.0f), r.Q(-100, 100, 1.0f), r.Q(-100, 100, 1.0f));
    if (q.s == 0.0f && q.v.x == 0.0f && q.v.y == 0.0f && q.v.z == 0.0f)
        q.s = 1.0f;
    const float n = std::sqrt(q.s * q.s + q.v.x * q.v.x + q.v.y * q.v.y + q.v.z * q.v.z);
    return S_quat(q.s / n, q.v.x / n, q.v.y / n, q.v.z / n);
}
S_vector NearCamera(S_Rng &r, const S_vector &camera, int reach)
{
    if (r.P(0.06)) {                                    // (straight above or below it, 1 m off, or nearly above)
        static const float dx[] = {0.0f, 1.0f, 0.0f, -1.0f, 0.0f, 0x1p-20f, 0.0f, -0x1p-20f};
        static const float dz[] = {0.0f, 0.0f, 1.0f, 0.0f, 0x1p-20f, 0.0f, -0x1p-20f, 0.0f};
        const int k = r.I(0, 7);
        return S_vector(camera.x + dx[k], camera.y + r.Q(-16, 16, 0.25f), camera.z + dz[k]);
    }
    return S_vector(camera.x + r.Q(-reach * 4, reach * 4, 0.25f), camera.y + r.Q(-16, 16, 0.25f),
                    camera.z + r.Q(-reach * 4, reach * 4, 0.25f));
}

S_VoCase RandomVoCase()
{
    S_VoCase c;
    S_Rng r(U32());
    c.camera = r.P(0.8) ? S_vector(r.Q(-80, 80, 0.25f), r.Q(0, 12, 0.25f), r.Q(-80, 80, 0.25f))
                        : S_vector(r.Q(-4000, 4000, 0.5f), r.Q(-100, 400, 0.5f), r.Q(-4000, 4000, 0.5f));
    c.cameraRot = RandomRot(r);
    if (!g_gameFiles.empty() && r.P(0.2))
        c.gameFile = r.I(0, int(g_gameFiles.size()) - 1);
    for (int i = 0; i < VO_LIGHTS; ++i) {
        S_VoLight l;
        if (c.gameFile >= 0) {
            const auto &names = g_gameFiles[size_t(c.gameFile)].lights;
            l.name = i < int(names.size()) && r.P(0.85) ? names[size_t(i)] : F("vl%d", i);
        } else {
            l.name = F("vl%d", i);
        }
        l.parent = r.P(0.75) ? r.I(0, 2) : r.P(0.6) ? 3 : 4;
        l.pos = NearCamera(r, c.camera, r.P(0.7) ? 30 : 60);
        l.rot = RandomRot(r);
        l.on = r.P(0.85);
        c.lights.push_back(l);
    }
    c.sectorsVisible = r.P(0.6) ? 7u : uint32_t(r.I(0, 7));
    c.state3 = r.I(0, 2);
    c.state0E = r.I(0, 2);
    c.state0D = r.I(0, 2);
    c.textureFail = r.P(0.85) ? -1 : r.I(0, 20);
    c.clouds = r.P(0.15);
    if (r.P(0.9))
        c.ops.push_back({OP_LOAD, r.Next(), r.Next(), r.Next(), r.Next(), r.Next()});
    for (int n = r.I(3, 40); n > 0; --n) {
        S_VoOp op;
        const int k = r.I(0, 99);
        op.kind = k < 8 ? OP_LOAD : k < 12 ? OP_PRUNE : k < 40 ? OP_RENDER : k < 60 ? OP_MOVE : k < 68 ? OP_DRAW
                  : k < 73 ? OP_BUILD : k < 81 ? OP_CONE_RENDER : k < 83 ? OP_CLOUDS_LOAD : k < 84 ? OP_CLOUDS_FREE
                  : k < 86 ? OP_CLOUDS_DRAW : k < 87 ? OP_FREE : k < 97 ? OP_POKE : OP_REFRESH;
        op.a = r.Next();
        op.b = r.Next();
        op.c = r.Next();
        op.d = r.Next();
        op.e = r.Next();
        c.ops.push_back(op);
    }
    return c;
}

// ---- volumetrics.bin ----
struct S_Writer {
    std::string out;
    std::vector<size_t> open;
    void Begin(uint16_t id)
    {
        open.push_back(out.size());
        out.append(reinterpret_cast<const char *>(&id), 2);
        out.append(4, '\0');
    }
    void End()
    {
        const size_t at = open.back();
        open.pop_back();
        const uint32_t size = uint32_t(out.size() - at);
        std::memcpy(&out[at + 2], &size, 4);
    }
    template <class T> void Field(uint16_t id, T value)
    {
        Begin(id);
        out.append(reinterpret_cast<const char *>(&value), sizeof value);
        End();
    }
    void Text(uint16_t id, const std::string &s)
    {
        Begin(id);
        out += s;
        out += '\0';
        End();
    }
};
const uint16_t UNKNOWN_IDS[] = {0, 1, 2, 0x0B, 0x15, 0x27, 0x29, 0x3F3, 0x461, 0x500, 0xFFFF};

void MakeCone(S_Writer &w, S_Rng &r)
{
    w.Begin(uint16_t(r.P(0.9) ? 0 : r.I(1, 5)));
    std::vector<std::function<void()>> fields;
    if (r.P(0.92)) {
        static const char *const names[] = {"g_vlight1_1", "g_vlight1_3", "vol.tga", "a.b", "x", "", "lights\\shaft",
                                            "g_vlight1_2.bmp"};
        const std::string name = names[r.I(0, 7)];
        fields.push_back([&w, name] { w.Text(0x3F2, name); });
    }
    auto f = [&](uint16_t id, float v, double p) {
        if (r.P(p))
            fields.push_back([&w, id, v] { w.Field(id, v); });
    };
    static const float angles[] = {150.0f, 110.0f, 90.0f, 45.0f, 10.0f, 180.0f, 0.0f, 359.0f};
    f(0x3FC, r.P(0.8) ? angles[r.I(0, 7)] : r.Q(-90, 400, 1.0f), 0.9);
    f(0x406, r.P(0.8) ? r.Q(1, 8, 1.0f) : r.Q(-4, 40, 0.25f), 0.9);
    f(0x410, r.Q(0, 10, 0.1f), 0.9);
    f(0x41A, r.P(0.6) ? 0.0f : r.Q(0, 10, 0.1f), 0.9);
    if (r.P(0.9)) {
        const int flat = r.P(0.6) ? 0 : r.P(0.85) ? 1 : r.I(2, 300);
        fields.push_back([&w, flat] { w.Field(uint16_t(0x424), flat); });
    }
    f(0x42E, r.P(0.5) ? 0.1f : r.Q(-20, 20, 0.05f), 0.7);
    if (r.P(0.85)) {
        const int segments = r.P(0.8) ? r.I(1, 7) : r.I(-1, 10);
        fields.push_back([&w, segments] { w.Field(uint16_t(0x438), segments); });
    }
    f(0x442, r.P(0.7) ? 180.0f : r.Q(-30, 400, 1.0f), 0.8);
    f(0x44C, r.P(0.5) ? 0.01f : r.Q(-20, 20, 0.005f), 0.6);
    f(0x456, r.P(0.5) ? 0.025f : r.Q(-20, 20, 0.005f), 0.6);
    f(0x460, r.P(0.6) ? 1.0f : r.Q(-8, 30, 0.125f), 0.6);
    for (int n = r.P(0.8) ? 0 : r.I(1, 3); n > 0; --n) {
        const uint16_t id = UNKNOWN_IDS[r.I(0, 10)];
        const int v = r.I(-5, 5);
        fields.push_back([&w, id, v] { w.Field(id, v); });
    }
    if (r.P(0.4))
        for (size_t i = fields.size(); i > 1; --i)
            std::swap(fields[i - 1], fields[size_t(r.I(0, int(i) - 1))]);
    for (auto &x : fields)
        x();
    w.End();
}

// A shaft's chunk; `cuts`: where a cut may go (a field's start in it).
void MakeShaft(S_Writer &w, S_Rng &r, const S_VoCase &c, std::vector<size_t> &cuts)
{
    cuts.push_back(w.out.size());
    w.Begin(uint16_t(r.P(0.9) ? 0 : r.I(1, 7)));
    std::vector<std::function<void()>> fields;
    if (r.P(0.95)) {
        std::string name;
        const int k = r.I(0, 99);
        name = k < 80 ? c.lights[size_t(r.I(0, VO_LIGHTS - 1))].name : k < 88 ? "missing" : k < 94 ? "vfake" : "";
        fields.push_back([&w, name] { w.Text(10, name); });
    }
    auto f = [&](uint16_t id, float v, double p) {
        if (r.P(p))
            fields.push_back([&w, id, v] { w.Field(id, v); });
    };
    f(0x14, r.P(0.6) ? 1.0f : r.Q(0, 80, 0.5f), 0.8);
    const float inEnd = r.P(0.5) ? 10.0f : r.P(0.3) ? 0.0f : r.Q(0, 80, 0.5f);
    f(0x19, inEnd, 0.8);
    f(0x1C, r.P(0.5) ? 4.0f : r.P(0.2) ? inEnd : r.Q(0, 80, 0.5f), 0.8);
    f(0x1E, r.P(0.6) ? 0.0f : r.Q(-20, 20, 0.05f), 0.7);
    f(0x23, r.P(0.6) ? 0.0f : r.Q(-20, 20, 0.05f), 0.7);
    f(0x26, r.Q(-8, 8, 0.05f), 0.8);
    const float outStart = r.P(0.6) ? 25.0f : r.Q(0, 80, 0.5f);
    f(0x32, outStart, 0.8);
    f(0x3C, r.P(0.6) ? 30.0f : r.P(0.2) ? outStart : r.Q(0, 100, 0.5f), 0.8);
    for (int n = r.P(0.85) ? r.I(1, 2) : r.I(0, 4); n > 0; --n) {
        const uint32_t seed = r.Next();
        const int cones = r.P(0.8) ? 1 : r.I(0, 3);
        fields.push_back([&w, seed, cones] {
            S_Rng cr(seed);
            w.Begin(0x28);
            for (int k = 0; k < cones; ++k)
                MakeCone(w, cr);
            w.End();
        });
    }
    for (int n = r.P(0.8) ? 0 : r.I(1, 3); n > 0; --n) {
        const uint16_t id = UNKNOWN_IDS[r.I(0, 10)];
        const int v = r.I(-5, 5);
        fields.push_back([&w, id, v] { w.Field(id, v); });
    }
    if (r.P(0.3))
        for (size_t i = fields.size(); i > 1; --i)
            std::swap(fields[i - 1], fields[size_t(r.I(0, int(i) - 1))]);
    for (auto &x : fields) {
        cuts.push_back(w.out.size());
        x();
    }
    w.End();
}

std::string MadeFile(uint32_t seed, const S_VoCase &c)
{
    S_Rng r(seed);
    if (c.gameFile >= 0 && r.P(0.8))
        return g_gameFiles[size_t(c.gameFile)].bytes;
    S_Writer w;
    std::vector<size_t> cuts;
    w.Begin(uint16_t(r.P(0.95) ? 1 : r.P(0.5) ? 0 : 2));
    for (int n = r.I(0, 6); n > 0; --n)
        MakeShaft(w, r, c, cuts);
    w.End();
    if (r.P(0.03))
        w.Field(uint16_t(0x99), 5);
    std::string bytes = w.out;
    // Cut short where a shaft or a shaft's field starts, perhaps with a header's first bytes after.
    if (r.P(0.08) && !cuts.empty()) {
        const size_t at = cuts[size_t(r.I(0, int(cuts.size()) - 1))];
        bytes.resize(at + size_t(r.P(0.5) ? 0 : r.I(1, 5)));
    }
    if (r.P(0.02))
        bytes.resize(size_t(r.I(0, 5)));
    return bytes;
}

// ---- the world ----
struct S_VoBuilt {
    uint8_t *lights[VO_LIGHTS] = {};
    uint8_t *sectors[VO_SECTORS] = {};
    uint8_t *dummy = nullptr, *fake = nullptr, *camera = nullptr;
    std::map<int, int> renderStates, driverStates;
    int textureCalls = 0;
};
S_VoBuilt g_voBuilt[2];
const S_VoCase *g_voCase;
const char *const MISSION = "VOLTEST";

std::string FrameName(const void *frame)
{
    if (!frame)
        return "null";
    for (const S_FakeFrame &f : W().frames)
        if (f.bytes == frame)
            return f.name;
    return NameOf(reinterpret_cast<uint32_t>(frame));
}
// Every frame of the test's: its world matrix to be made again.
void Invalidate()
{
    S_VoBuilt &b = g_voBuilt[g_side];
    std::vector<uint8_t *> all(b.lights, b.lights + VO_LIGHTS);
    all.insert(all.end(), b.sectors, b.sectors + VO_SECTORS);
    all.push_back(b.dummy);
    all.push_back(b.fake);
    all.push_back(b.camera);
    for (uint8_t *f : all)
        AsFrame(f)->m_frameFlags &= ~uint32_t(FRMFLAGS_WMATRIX_VALID);
}
void Place(uint8_t *frame, const S_vector &pos, const S_quat &rot, bool on)
{
    I3D_frame *f = AsFrame(frame);
    f->m_rot = rot;
    f->m_localMatrix.Identity();
    f->m_localMatrix.SetRot3(rot);
    f->m_localMatrix(3) = pos;
    f->m_scale = S_vector(1.0f, 1.0f, 1.0f);
    f->m_frameFlags = (on ? 1u : 0u) | FRMFLAGS_LMATRIX_VALID | FRMFLAGS_ROT_VALID;
}
void Reparent(uint8_t *light, int parent)
{
    S_VoBuilt &b = g_voBuilt[g_side];
    I3D_frame *l = AsFrame(light);
    // (Out of the old parent's children.)
    if (I3D_frame *p = l->m_parent) {
        for (I3D_frame **c = &p->m_firstChild; *c; c = &(*c)->m_nextSibling)
            if (*c == l) {
                *c = l->m_nextSibling;
                break;
            }
    }
    l->m_parent = nullptr;
    l->m_nextSibling = nullptr;
    if (parent < VO_SECTORS)
        LinkUnder(light, b.sectors[parent]);
    else if (parent == VO_SECTORS)
        LinkUnder(light, b.dummy);
}
void SetSectors(uint32_t visible)
{
    for (int i = 0; i < VO_SECTORS; ++i) {
        uint32_t &bits = *reinterpret_cast<uint32_t *>(g_voBuilt[g_side].sectors[i] + 0x160);
        bits = (bits & ~1u) | ((visible >> i) & 1u);
    }
}
void BuildVo(const S_VoCase &c)
{
    S_VoBuilt &b = g_voBuilt[g_side];
    b = S_VoBuilt();
    auto frame = [](int type, const std::string &name) {
        uint8_t *f = NewFrame(type, name);
        AsFrame(f)->m_name = W().frames.back().name.c_str();
        return f;
    };
    for (int i = 0; i < VO_SECTORS; ++i) {
        b.sectors[i] = frame(FRAME_SECTOR, F("vsec%d", i));
        Place(b.sectors[i], S_vector(0.0f, 0.0f, 0.0f), S_quat(1.0f, 0.0f, 0.0f, 0.0f), true);
    }
    b.dummy = frame(FRAME_DUMMY, "vdummy");
    Place(b.dummy, S_vector(0.0f, 0.0f, 0.0f), S_quat(1.0f, 0.0f, 0.0f, 0.0f), true);
    b.fake = frame(FRAME_DUMMY, "vfake");
    Place(b.fake, c.lights[0].pos, c.lights[0].rot, true);
    for (int i = 0; i < VO_LIGHTS; ++i) {
        const S_VoLight &l = c.lights[size_t(i)];
        b.lights[i] = frame(FRAME_LIGHT, l.name);
        Place(b.lights[i], l.pos, l.rot, l.on);
        Reparent(b.lights[i], l.parent);
    }
    LinkUnder(b.fake, b.sectors[0]);
    b.camera = frame(FRAME_CAMERA, "vcam");
    Place(b.camera, c.camera, c.cameraRot, true);
    *reinterpret_cast<uint8_t **>(W().scene + 0x15C) = b.camera;
    SetSectors(c.sectorsVisible);
    b.renderStates[0xE] = c.state0E;
    b.renderStates[0xD] = c.state0D;
    b.driverStates[3] = c.state3;
}

uint32_t Word(float f)
{
    uint32_t u;
    std::memcpy(&u, &f, 4);
    return u;
}
uint32_t Hash(const void *p, size_t n, uint32_t h = 2166136261u)
{
    for (size_t i = 0; i < n; ++i)
        h = (h ^ static_cast<const uint8_t *>(p)[i]) * 16777619u;
    return h;
}
std::string WordsText(const void *p, int n)
{
    std::string s;
    for (int i = 0; i < n; ++i) {
        uint32_t u;
        std::memcpy(&u, static_cast<const uint8_t *>(p) + 4 * i, 4);
        s += F(i ? " %08x" : "%08x", u);
    }
    return s;
}

void SetUpVoAnswers()
{
    g_answers["GetIGraph"] = [](const std::vector<uint32_t> &) {
        static uint8_t *igraph[2];
        if (!igraph[g_side]) {
            igraph[g_side] = static_cast<uint8_t *>(std::calloc(1, 0x100));
            *reinterpret_cast<void ***>(igraph[g_side]) = EngineVtable("IGraph");
        }
        Name(igraph[g_side], "igraph");
        return reinterpret_cast<uint32_t>(igraph[g_side]);
    };
    g_extraQuiet.insert("GetIGraph");
    // The textures: each an image of the test's (named by the file), the case's failing one none.
    g_answers["IGraph::LoadTexture"] = [](const std::vector<uint32_t> &a) {
        S_VoBuilt &b = g_voBuilt[g_side];
        if (g_voCase && b.textureCalls++ == g_voCase->textureFail)
            return 0x80004005u;
        uint8_t *image = Block(0x20);
        *reinterpret_cast<void ***>(image) = EngineVtable("IImage");
        Name(image, std::string("image ") + reinterpret_cast<const char *>(a[1]) + F(" %d", b.textureCalls));
        *reinterpret_cast<uint8_t **>(a[4]) = image;
        return 0u;
    };
    g_answers["IImage::Release"] = [](const std::vector<uint32_t> &) { return 0u; };
    g_answers["IGraph::GetRenderState"] = [](const std::vector<uint32_t> &a) {
        return uint32_t(g_voBuilt[g_side].renderStates[int(a[1])]);
    };
    g_answers["IGraph::SetRenderState"] = [](const std::vector<uint32_t> &a) {
        g_voBuilt[g_side].renderStates[int(a[1])] = int(a[2]);
        return 0u;
    };
    g_answers["I3D_driver::GetState"] = [](const std::vector<uint32_t> &a) {
        return uint32_t(g_voBuilt[g_side].driverStates[int(a[1])]);
    };
    g_answers["I3D_driver::SetState"] = [](const std::vector<uint32_t> &a) {
        g_voBuilt[g_side].driverStates[int(a[1])] = int(a[2]);
        return 0u;
    };
    // The vertices drawn (kind 3: triangles, 3 each): their words; many as a hash.
    g_answers["IGraph::DrawPrimitives"] = [](const std::vector<uint32_t> &a) {
        const int count = int(a[2]);
        const uint8_t *v = reinterpret_cast<const uint8_t *>(a[3]);
        std::string s = F("vertices kind %d count %d", int(a[1]), count);
        if (count > 0 && v) {
            const size_t bytes = size_t(count) * 3 * sizeof(S_LitVertex);
            if (count <= 12)
                s += " " + WordsText(v, int(bytes / 4));
            else
                s += F(" hash %08x", Hash(v, bytes));
        }
        g_log[g_side].push_back(s);
        return 0u;
    };
    // A light frame of the world's by name (the mask's types only).
    g_answers["I3D_scene::FindFrame"] = [](const std::vector<uint32_t> &a) {
        const char *name = reinterpret_cast<const char *>(a[1]);
        for (S_FakeFrame &f : W().frames)
            if (name && f.name == name && ((a[2] >> (AsFrame(f.bytes)->m_type - 1)) & 1))
                return reinterpret_cast<uint32_t>(f.bytes);
        return 0u;
    };
    // (Uniform in [0, 1): a shaft's starting turn.)
    g_answers["RandFloat"] = [](const std::vector<uint32_t> &) {
        const float f = float(NextFake() % 1000) * 0.001f;
        return Word(f);
    };
}

// ---- the dumps ----
// The server's original cone has no image: its fields after +0x1C are 4 bytes lower (0x3DC bytes in all).
#ifdef HD2_DEDICATED
size_t ConeAt(size_t port) { return g_side && port > 0x1C ? port - 4 : port; }
bool ConeHasImage() { return !g_side; }
#else
size_t ConeAt(size_t port) { return port; }
bool ConeHasImage() { return true; }
#endif
std::string ConeText(const uint8_t *cone)
{
    return "cone " + ConeTexture(cone) + " image " +
           NameOf(ConeHasImage() ? *reinterpret_cast<const uint32_t *>(cone + 0x1C) : 0) + " " + WordsText(cone + 4, 6) + " | " +
           WordsText(cone + ConeAt(0x20), (0x3E0 - 0x20) / 4);
}
void StateText(std::vector<std::string> &out)
{
    out.push_back("  vol " + F("%08x %08x %08x %08x", Word(VolFloat(0)), Word(VolFloat(1)), Word(VolFloat(2)),
                                Word(VolFloat(3))));
    for (uint8_t *s : Shafts()) {
        std::string t = "  shaft " + FrameName(ShaftFrame(s)) + F(" visible %d", int(ShaftVisible(s)));
        for (int k = 0; k < SHAFT_FIELD_COUNT; ++k)
            t += F(" %s %08x", SHAFT_FIELDS[k].name, Word(ShaftFloat(s, k)));
        out.push_back(t);
        for (uint8_t *c : Cones(s))
            out.push_back("    " + ConeText(c));
    }
    out.push_back("  clouds " + NameOf(reinterpret_cast<uint32_t>(CloudImage(0))) + " " +
                  NameOf(reinterpret_cast<uint32_t>(CloudImage(1))) + F(" %d %d", int(CloudVertices(0) != nullptr),
                                                                         int(CloudVertices(1) != nullptr)));
}

// ---- the steps ----
uint8_t *PickShaft(uint32_t n)
{
    const std::vector<uint8_t *> s = Shafts();
    return s.empty() ? nullptr : s[n % s.size()];
}
uint8_t *PickCone(uint32_t n, uint32_t m)
{
    uint8_t *s = PickShaft(n);
    if (!s)
        return nullptr;
    const std::vector<uint8_t *> c = Cones(s);
    return c.empty() ? nullptr : c[m % c.size()];
}
float PickFloat(uint32_t x, float lo, float hi)
{
    return lo + (hi - lo) * float(x % 1001) * 0.001f;
}
const float SPECIAL[] = {0.0f, 1.0f, -1.0f, 0.5f, 25.0f, 30.0f, 10.0f, 4.0f, 1e-8f, -0.0f, -3e7f, 3e7f};

std::string RunOp(const S_VoCase &c, const S_VoOp &op)
{
    S_VoBuilt &b = g_voBuilt[g_side];
    std::string s = OP_NAMES[op.kind];
    static const bool fpu = std::getenv("HD2_VO_FPU") != nullptr;
    if (fpu)
        std::printf("fpu %s %s %08x\n", SIDE_NAMES[g_side], s.c_str(), _controlfp(0, 0));
    switch (op.kind) {
    case OP_LOAD: {
        ++g_voLoads;
        const std::string key = Lower(std::string("missions\\") + MISSION + "\\volumetrics.bin");
        if (op.b % 40 == 0) {
            g_overrides.erase(key);
            s += " (no file)";
        } else {
            const std::string bytes = MadeFile(op.a, c);
            g_overrides[key] = bytes;
            s += F(" %u bytes hash %08x", unsigned(bytes.size()), Hash(bytes.data(), bytes.size()));
        }
        CallLoad();
        return s;
    }
    case OP_PRUNE:
        CallPrune(op.a & 1);
        return s + F(" %d", int(op.a & 1));
    case OP_REFRESH: {
        uint8_t *shaft = PickShaft(op.a);
        if (!shaft)
            return s + " none";
        if (op.c % 5 == 0) {
            CallDeleteCones(shaft);
            return s + " cones deleted";
        }
        CallRefresh(shaft, op.b & 1);
        return s + F(" %d", int(op.b & 1));
    }
    case OP_RENDER: {
        ++g_voDrawn;
        const int time = op.a % 8 ? int(op.b % 600000) : int(op.b);
        CallRender(time);
        return s + F(" %d", time);
    }
    case OP_MOVE: {
        S_Rng r(op.a);
        const int what = r.I(0, 9);
        if (what < 4) {                                 // the camera: turned a little or anywhere, moved
            I3D_frame *cam = AsFrame(b.camera);
            S_vector pos = cam->m_localMatrix(3);
            if (r.P(0.6))
                pos = S_vector(pos.x + r.Q(-8, 8, 0.25f), pos.y + r.Q(-2, 2, 0.25f), pos.z + r.Q(-8, 8, 0.25f));
            S_quat q = cam->m_rot;
            if (r.P(0.5)) {
                const float a = r.Q(-40, 40, 0.01f);
                const S_quat t(std::cos(a * 0.5f), 0.0f, std::sin(a * 0.5f), 0.0f);
                q = S_quat(t.s * q.s - t.v.y * q.v.y, t.s * q.v.x + t.v.y * q.v.z, t.s * q.v.y + t.v.y * q.s,
                           t.s * q.v.z - t.v.y * q.v.x);
            } else if (r.P(0.5)) {
                q = RandomRot(r);
            }
            Place(b.camera, pos, q, true);
            if (r.P(0.06)) {                            // (looking exactly up or down: its forward on y alone, or nearly)
                static const float zs[] = {0.0f, 1e-9f, -1e-9f};
                const float y = r.P(0.5) ? 1.0f : -1.0f, z = zs[r.I(0, 2)];
                S_matrix &m = AsFrame(b.camera)->m_localMatrix;
                m.m[0][0] = 1.0f, m.m[0][1] = 0.0f, m.m[0][2] = 0.0f;
                m.m[1][0] = 0.0f, m.m[1][1] = -z, m.m[1][2] = y;
                m.m[2][0] = 0.0f, m.m[2][1] = y, m.m[2][2] = z;
                s += F(" up %d %08x", int(y), Word(z));
            }
            s += F(" camera %08x %08x %08x", Word(pos.x), Word(pos.y), Word(pos.z));
        } else if (what < 6) {                          // a light moved and turned
            const int i = r.I(0, VO_LIGHTS - 1);
            const S_vector pos = NearCamera(r, AsFrame(b.camera)->m_localMatrix(3), r.P(0.7) ? 30 : 60);
            Place(b.lights[i], pos, RandomRot(r), (AsFrame(b.lights[i])->m_frameFlags & 1) != 0);
            s += F(" light %d", i);
        } else if (what < 7) {                          // a light switched
            const int i = r.I(0, VO_LIGHTS - 1);
            AsFrame(b.lights[i])->m_frameFlags ^= 1;
            s += F(" light %d on %d", i, int(AsFrame(b.lights[i])->m_frameFlags & 1));
        } else if (what < 8) {                          // a light to another parent, or none
            const int i = r.I(0, VO_LIGHTS - 1), parent = r.I(0, 4);
            Reparent(b.lights[i], parent);
            s += F(" light %d parent %d", i, parent);
        } else {                                        // the sectors shown or hidden
            const uint32_t v = uint32_t(r.I(0, 7));
            SetSectors(v);
            s += F(" sectors %u", v);
        }
        Invalidate();
        return s;
    }
    case OP_DRAW: {
        uint8_t *shaft = PickShaft(op.a);
        if (!shaft)
            return s + " none";
        // Its distance across the fades: their ends, between, past.
        static const int fields[] = {2, 3, 6, 7};
        float d = op.b % 3 ? ShaftFloat(shaft, fields[op.c % 4]) : PickFloat(op.c, -1.0f, 45.0f);
        if (op.b % 5 == 0)
            d += op.d & 1 ? 0.25f : -0.25f;
        else if (op.b % 13 == 0) {                      // (the fade out from far below: its fade rounds to 0)
            ShaftFloat(shaft, 7) = -3e7f;
            d = std::nextafter(ShaftFloat(shaft, 6), -1e30f);
        } else if (op.b % 7 == 0 && std::fabs(d) >= 1.0f) // (a float below or above it; not a denormal: the x87's
            d = std::nextafter(d, op.d & 1 ? 1e30f : -1e30f);   // exponent is wider, not given)
        ShaftFloat(shaft, 0) = d;
        const S_vector camera = op.e % 3 ? AsFrame(b.camera)->GetWorldPos()
                                         : S_vector(PickFloat(op.e, -40.0f, 40.0f), PickFloat(op.e >> 10, -5.0f, 5.0f),
                                                    PickFloat(op.e >> 20, -40.0f, 40.0f));
        const int time = int(op.d % 100000);
        const float yaw = op.d % 3 ? PickFloat(op.e, -20.0f, 20.0f) : 0.0f;
        const bool r = CallDraw(shaft, time, camera, yaw);
        return s + F(" distance %08x -> %d", Word(d), int(r));
    }
    case OP_BUILD: {
        uint8_t *cone = PickCone(op.a, op.b);
        if (!cone)
            return s + " none";
        ++g_voCones;
        const float base = op.c % 3 ? PickFloat(op.d, -2.0f, 2.0f) : 0.0f;
        CallBuild(cone, op.e & 1, base);
        return s + F(" load %d base %08x", int(op.e & 1), Word(base));
    }
    case OP_CONE_RENDER: {
        uint8_t *cone = PickCone(op.a, op.b);
        if (!cone)
            return s + " none";
        ++g_voCones;
        static const float fades[] = {-1.0f, -0.5f, 0.0f, 0.25f, 0.5f, 1.0f, 1.5f, -0.0f};
        const float fade = fades[op.c % 8];
        const float phase = op.d % 4 ? PickFloat(op.d, -100.0f, 100.0f) : 0.0f;
        const int time = op.e % 5 ? int(op.e % 1000000) : -int(op.e % 100000);
        CallConeRender(cone, time, phase, fade);
        return s + F(" time %d phase %08x fade %08x", time, Word(phase), Word(fade));
    }
    case OP_CLOUDS_LOAD:
        CallLoadClouds();
        return s;
    case OP_CLOUDS_FREE:
        CallFreeClouds();
        return s;
    case OP_CLOUDS_DRAW:
        ++g_voCloudDraws;
        CallDrawClouds(int(op.a % 1000));
        return s;
    case OP_FREE:
        CallFree();
        return s;
    case OP_POKE: {
        S_Rng r(op.a);
        const int what = r.I(0, 9);
        if (what < 4) {                                 // a shaft's field
            uint8_t *shaft = PickShaft(op.b);
            if (!shaft)
                return s + " none";
            const int k = r.I(1, SHAFT_FIELD_COUNT - 1);
            const float v = r.P(0.4) ? SPECIAL[r.I(0, 11)] : r.Q(-200, 200, 0.25f);
            ShaftFloat(shaft, k) = v;
            return s + F(" shaft %s %08x", SHAFT_FIELDS[k].name, Word(v));
        }
        if (what < 8) {                                 // a cone's
            uint8_t *cone = PickCone(op.b, op.c);
            if (!cone)
                return s + " none";
            static const uint32_t offs[] = {0x04, 0x08, 0x0C, 0x10, 0x14, 0x18, 0x3C8, 0x3CC, 0x3D0, 0x3D4, 0x3D8, 0x3DC};
            const uint32_t off = offs[r.I(0, 11)];
            if (off == 0x18) {
                cone[off] = uint8_t(!cone[off]);
                return s + F(" cone flat %d", int(cone[off]));
            }
            if (off == 0x3CC) {
                const int v = r.I(-1, 10);
                std::memcpy(cone + ConeAt(off), &v, 4);
                return s + F(" cone segments %d", v);
            }
            // (Not +-3e7: a cone turned by 1e9 rad, past where the x87's 66-bit pi reduces its angle exactly.)
            const float v = r.P(0.4) ? SPECIAL[r.I(0, 9)] : r.Q(-400, 400, 0.25f);
            std::memcpy(cone + ConeAt(off), &v, 4);
            return s + F(" cone %x %08x", off, Word(v));
        }
        const int k = r.I(0, 3);                        // the module's
        const float v = r.P(0.5) ? SPECIAL[r.I(0, 11)] : r.Q(-40, 40, 0.125f);
        VolFloat(k) = v;
        return s + F(" vol %d %08x", k, Word(v));
    }
    }
    return s;
}

// The module emptied: its shafts, the clouds.
void ResetVo()
{
    g_case = "";
    CallFree();
    CallFreeClouds();
}

volatile DWORD g_caseStart;
DWORD WINAPI Watchdog(void *)
{
    for (;;) {
        Sleep(1000);
        const DWORD start = g_caseStart;
        if (start && GetTickCount() - start > 60000) {
            std::printf("vo_diff: HANG in %s (%s)\n", g_current.c_str(), g_case);
            std::fflush(stdout);
            ExitProcess(4);
        }
    }
}

int g_voShow;
void RunVoCase(const S_VoCase &c)
{
    g_caseStart = GetTickCount();
    ++g_voCases;
    g_holdFrees = true;
    g_current = F("case %d", g_voCases);
    g_voCase = &c;
    const uint32_t worldSeed = U32(), fakeBase = U32();
    S_Result r;
    for (int side = 1; side >= 0; --side) {
        g_side = side;
        FreeWorld(side);
        BuildWorld(side, worldSeed);
        g_case = "";
        BuildVo(c);
        SetRole(GAME_ROLE_CLIENT);
        if (side) {
            g_origVol = Block(0x20);
            Name(g_origVol, "volumetrics");
        } else {
            g_portVol = new C_Volumetrics();
            Name(g_portVol, "volumetrics");
        }
        ResetVo();
        g_fakeBase = fakeBase;
        g_fakeCount = 0;
        g_log[side].clear();
        g_opened.clear();
        std::vector<std::string> &out = side ? r.orig : r.port;
        g_case = SIDE_NAMES[side];
        if (c.clouds) {
            CallLoadClouds();
            out.push_back("clouds loaded");
        }
        for (const S_VoOp &op : c.ops) {
            ++g_voOps;
            static const bool trace = std::getenv("HD2_VO_TRACE") != nullptr;
            if (trace)
                std::printf("trace %s op %s\n", SIDE_NAMES[side], OP_NAMES[op.kind]);
            out.push_back(RunOp(c, op));
            for (const std::string &s : g_opened)
                out.push_back("  open " + Lower(s));
            g_opened.clear();
            for (const std::string &s : g_log[side])
                out.push_back("  call " + s);
            g_log[side].clear();
            StateText(out);
        }
        g_case = "";
        ResetVo();
        g_log[side].clear();
        if (!side) {
            delete g_portVol;
            g_portVol = nullptr;
        }
    }
    g_voCase = nullptr;
    static const int only = std::getenv("HD2_VO_ONLY") ? std::atoi(std::getenv("HD2_VO_ONLY")) : 0;
    if (g_voShow && (!only || only == g_voCases)) {
        std::printf("%s\n", g_current.c_str());
        for (const std::string &s : r.port)
            std::printf("  %s\n", s.c_str());
        if (g_voShow == 2)
            for (const std::string &s : r.orig)
                std::printf("  orig: %s\n", s.c_str());
    }
    Compare(g_current, r);
    ReleaseHeldFrees();
    if (!g_overrun.empty()) {
        ++failures;
        std::printf("FAIL %s: the original wrote past a block\n", g_overrun.c_str());
        g_overrun.clear();
    }
    FreeWorld(0);
    FreeWorld(1);
}

// The game's files: each volumetrics.bin under HD2_VO_GAME, its lights' names (the shafts' chunk 10).
void LoadGameFiles()
{
    const char *env = std::getenv("HD2_VO_GAME");
    const std::string root = env ? env : "H:\\HD2_Unpacked\\MISSIONS";
    WIN32_FIND_DATAA fd;
    HANDLE h = FindFirstFileA((root + "\\*").c_str(), &fd);
    if (h == INVALID_HANDLE_VALUE)
        return;
    do {
        if (!(fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) || fd.cFileName[0] == '.')
            continue;
        const std::string path = root + "\\" + fd.cFileName + "\\volumetrics.bin";
        FILE *f = std::fopen(path.c_str(), "rb");
        if (!f)
            continue;
        S_GameFile g;
        g.name = fd.cFileName;
        char buf[4096];
        size_t n;
        while ((n = std::fread(buf, 1, sizeof buf, f)) > 0)
            g.bytes.append(buf, n);
        std::fclose(f);
        // The names: chunk 10's strings anywhere (a shaft's first field).
        for (size_t at = 0; at + 6 < g.bytes.size(); ++at) {
            uint16_t id;
            uint32_t size;
            std::memcpy(&id, &g.bytes[at], 2);
            std::memcpy(&size, &g.bytes[at + 2], 4);
            if (id == 10 && size > 7 && size < 200 && at + size <= g.bytes.size() && g.bytes[at + size - 1] == '\0') {
                const std::string name(g.bytes.c_str() + at + 6);
                if (name.size() == size - 7 &&
                    std::find(g.lights.begin(), g.lights.end(), name) == g.lights.end())
                    g.lights.push_back(name);
            }
        }
        g_gameFiles.push_back(g);
    } while (FindNextFileA(h, &fd));
    FindClose(h);
}

void SetUpVo()
{
    SetUpCmd();
    SetUpVoAnswers();
    const struct {
        uint32_t at;
        const void *to;
    } redirects[] = {
        {0x007e52d8, reinterpret_cast<const void *>(&O_dbgPrintf)},
        {0x007e562e, reinterpret_cast<const void *>(&O_Atexit)},
        {0x007e5398, reinterpret_cast<const void *>(&O_dtaSeek)},
    };
    for (const auto &x : redirects)
        RedirectOriginal(x.at, x.to);
    // (The clouds' static initialiser, 0x00482df0, never ran: no images, no buffers.)
    std::memset(OriginalAt<uint8_t *>(O_CLOUDS), 0, 0x10);
    LoadGameFiles();
}

}  // namespace H

int main()
{
    using namespace H;
    std::puts("vo_diff: main");
    std::fflush(stdout);
    SetUnhandledExceptionFilter(OnCrash);
    if (std::getenv("HD2_SC_FIRST_CHANCE"))
        AddVectoredExceptionHandler(1, FirstChance);
    int exitCode = 0;
    if (RunReservingOriginalBase(exitCode))
        return exitCode;
    std::setvbuf(stdout, nullptr, _IONBF, 0);
    SetErrorMode(SEM_FAILCRITICALERRORS | SEM_NOGPFAULTERRORBOX);
    if (!LoadOriginalExe()) {
        std::printf("vo_diff: no original executable (HD2_ORIGINAL_EXE): nothing to compare with\n");
        return 1;
    }
    _controlfp(0x00020000u, 0x00030000u);                       // _PC_24, _MCW_PC: the game's precision
    if (const char *s = std::getenv("HD2_VO_SEED"))
        g_seed = uint32_t(std::strtoul(s, nullptr, 10)) | 1;
    if (const char *s = std::getenv("HD2_VO_SHOW"))
        g_voShow = std::atoi(s) ? std::atoi(s) : 1;
    int cases = std::getenv("HD2_VO_QUICK") ? 300 : 1500;
    if (const char *s = std::getenv("HD2_VO_CASES"))
        cases = std::atoi(s);
    new (&reinterpret_cast<C_game *>(g_portGameBuf)->m_missionName) C_str();
    SetUp();
    SetUpVo();
    SetMission(MISSION);
    CreateThread(nullptr, 0, Watchdog, nullptr, 0, nullptr);
    for (int n = 0; n < cases; ++n)
        RunVoCase(RandomVoCase());
    std::printf("vo_diff: %d cases, %d steps, %d loads (%d game files), %d renders, %d cones drawn or built, %d cloud "
                "draws, %d calls logged, %d skipped (overruns), %d checks, %d failures\n",
                g_voCases, g_voOps, g_voLoads, int(g_gameFiles.size()), g_voDrawn, g_voCones, g_voCloudDraws,
                g_calls[0], g_overruns, checks, failures);
    return failures != 0;
}
