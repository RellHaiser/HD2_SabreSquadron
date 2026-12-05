// GEffects part 1: the graphic effects module (game/geffects.cpp, the original's 0x00485b50..0x00489c60: the mission's
// life cycle, Update, the lightning, the fades of visuals, humans and the screen, the underwater view, the rain, the
// time scale, the camera animations and the small slots) against the original executable's. cmd_diff.cpp's world,
// fakes and call logger are included (CMD_DIFF_NO_MAIN); the module's calls go through ge_calls.s / ge_calls.inc
// (gen_cmd_calls.py ge): the decorators', volumetrics', mesh player's, birds' and clouds' (each tested on its own), the
// team's, the camera module's, the particles' CreateAt, RayTestPastBorders, the model cache's OpenInto, and the
// engine's (frames, lights, cameras, sounds, the scene, the driver, IGraph) are logged on both sides. The original's
// module is a block of the test's built by its constructor (0x004860b0; its vtable the original's, so its own virtual
// calls run its code); the port's is g_geffectsModule. RandomFloat is the original's on both sides; the LS3DF math is
// LS3DF.dll's on both sides.
//
// Each case builds the same world on each side (cmd_diff's, with a backdrop sector (a "lensflare" now and then), an
// omni sector, "mirasun", "MP_Lightning", the sea's and the ambient sounds now and then, an "a" visual on some humans'
// models), a made missions\<mission>\watercam.set (version 1 or another, its block enabled or not, a wobbling fov, the
// weather, hierarchies above and under water of the world's names or none such, the backdrop switched; cut short;
// none),
// the module's fields (the time near the start's black screen, the fade, the time scale, the rain), then runs the same
// random sequence: Update (short and long steps; the mission running or not, paused, the command map open; the
// player's head under water or not, in a submarine, the camera above or below the surface, another camera; rain on
// water and ground, onto the team: members in the primary sector, near the camera, drawn, under a drawn dummy's box),
// LoadMissionData, FreeMissionData, StartMission, StopMission, RestartMission (client or server), SaveGame, LoadGame,
// SetRain, SetThunderstorm (a light or none, on, off at once or at the next update), StartMpLightning, SetModelAlpha,
// SetModelTransparency, SetModelLightLevel, ClearModelTransparency, SetHierarchyOn, HideVisual, FadeOutModel, FadeIn,
// FadeInModel, FadeOutHierarchy, FadeHuman, Fade, SetFadeLevel, RenderFade, SetWeatherOn, GetGroundCover,
// SetTimeScale, GetTimeScale, RenderVolumetrics, SetCameraAnimation (a model with a camera frame or not, an empty
// name), SetCloudsOn, SetLensFlareOn, SetShadowParams, GetShadowParams, the fields poked, the world changed (the
// camera moved or swapped, the game's state, pause, role, the active player); at the end Reset. Compared after each
// step (and once, after the constructors, the decorators' global): the module's fields (the water camera's block,
// the shadow parameters), the fades, the human fades, the camera animations, the globals (the water level, the
// rain's time and steps), every world frame (flags, references, place, turn, a visual's alpha, a light's mode and
// power, a camera's fov and range) and every call.
//
// Not given (the original's weaknesses): a frame named "MP_Lightning" that is not a light (the original flickers it as
// one), a camera animation's model without any child (the original reads the null camera frame), watercam.set's
// version chunk shorter than 4 bytes (the original's version is the name's bytes), negative rain rates (both loop
// about 2^32 times), a camera animation on the primary sector or one of its parents (the camera is linked under the
// primary sector: a cycle, LS3DF recursing until the stack overflows). Left out: the fade records the original's
// FadeOutModel and FadeIn drop from the other list without freeing them or giving back their reference (the port
// frees both): the original's freed by the test, the reference given back silently, the port's Release of it left
// out of its log.
//
// MinGW; build_ge.bat; runs ge_diff.exe ("ge_diff: N checks, 0 failures"). Env: HD2_GE_CASES (default 1,500;
// HD2_GE_QUICK: 300), HD2_GE_SEED, HD2_GE_SHOW (1: the port's lines; 2: both), HD2_GE_ONLY (the case shown),
// HD2_GE_TRACE (a case's operations as they start).
#define HARNESS_NAME "ge_diff"
#define CMD_CALLS_INC "ge_calls.inc"
#define CMD_DIFF_NO_MAIN
#include "cmd_diff.cpp"

#include <algorithm>
#include <cfloat>
#include <functional>

#define private public
#define protected public
#include "common/chunk.h"
#define g_noPhysicsObject g_noPhysicsObjectOfPhysicsH   // (cmd_diff.cpp declares the port's its own way)
#include "game/physics.h"
#undef g_noPhysicsObject
#include "game/geffects.cpp"
#undef protected
#undef private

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
void *operator new(size_t n, std::align_val_t a)
{
    void *p = _aligned_malloc(n ? n : 1, size_t(a));
    std::memset(p, 0, n ? n : 1);
    return p;
}
void operator delete(void *p, std::align_val_t) noexcept { _aligned_free(p); }
void operator delete(void *p, size_t, std::align_val_t) noexcept { _aligned_free(p); }
static C_ActorCreator *g_creatorTable[ACTOR_TYPE_COUNT];
C_ActorCreator **g_actorCreators = g_creatorTable;
void C_Actor::Init() {}
void C_Actor::Done() {}
int C_Actor::GetSeatAmmoCount(int) { return 0; }
void C_Actor::GetBoxCorners(S_vector4 *) {}
int ShowMessage(const char *, const char *, unsigned int) { return 0; }
// (module.cpp not linked: the port's module is the static one, never registered.)
C_Module::C_Module(int id, const char *name) : m_name(name), m_id(id) {}
C_Module::~C_Module() {}
template <class T> T Ls3dfFn(const char *name) { return reinterpret_cast<T>(reinterpret_cast<void *>(Ls3df(name))); }
bool __stdcall S_matrix::Inverse(const S_matrix &src)
{
    static const auto f = Ls3dfFn<bool(__stdcall *)(S_matrix *, const S_matrix &)>("?Inverse@S_matrix@@QAG_NABU1@@Z");
    return f(this, src);
}
// RandomFloat: the original's on both sides (its rand the test's).
float RandomFloat(float max) { return OriginalAt<float(__stdcall *)(float)>(0x00475190)(max); }
// (g_cameraHumanEffects is a reference: its link stub's word points to a cell here.)
extern uint8_t **g_humanEffectsStorage asm("_g_cameraHumanEffects");

namespace H {

#define OT __attribute__((thiscall))
int __cdecl O_Atexit(void *) { return 0; }
void *__cdecl O_AlignedMalloc(size_t size, size_t align)
{
    void *p = _aligned_malloc(size ? size : 1, align);
    std::memset(p, 0, size ? size : 1);
    return p;
}
void __cdecl O_AlignedFree(void *p) { _aligned_free(p); }

template <class T> T &Ref(void *p, uint32_t off) { return *reinterpret_cast<T *>(static_cast<uint8_t *>(p) + off); }
uint32_t Ptr(const void *p) { return reinterpret_cast<uint32_t>(p); }
uint32_t FW(float f)
{
    uint32_t u;
    std::memcpy(&u, &f, 4);
    return u;
}
float WF32(uint32_t u)
{
    float f;
    std::memcpy(&f, &u, 4);
    return f;
}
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
};
uint32_t GeHash(const void *p, size_t n)
{
    uint32_t h = 2166136261u;
    for (size_t i = 0; i < n; ++i)
        h = (h ^ static_cast<const uint8_t *>(p)[i]) * 16777619u;
    return h;
}
std::string GeWords(const void *p, int n)
{
    std::string s;
    for (int i = 0; i < n; ++i)
        s += F(i ? " %08x" : "%08x", At<uint32_t>(p, uint32_t(4 * i)));
    return s;
}
uint8_t *Child(uint8_t *parent, int type, const std::string &name)
{
    uint8_t *b = NewFrame(type, name);
    AsFrame(b)->m_name = W().frames.back().name.c_str();
    if (parent)
        LinkUnder(b, parent);
    return b;
}

// ---- the original's module ----
constexpr uint32_t O_GE_CTOR = 0x004860b0, O_GE_RESET = 0x00488b80, O_GE_UPDATE = 0x00487240,
                   O_GE_LOAD_DATA = 0x00488560, O_GE_FREE_DATA = 0x004885a0, O_GE_START = 0x004885d0,
                   O_GE_STOP = 0x004888c0, O_GE_RESTART = 0x004863f0, O_GE_SAVE = 0x00486460, O_GE_LOAD_GAME = 0x00486470,
                   O_SET_RAIN = 0x004863e0, O_SET_THUNDERSTORM = 0x004870a0, O_START_MP_LIGHTNING = 0x004871a0,
                   O_SET_MODEL_ALPHA = 0x00486e60, O_SET_MODEL_TRANSPARENCY = 0x00486d30, O_SET_MODEL_LIGHT = 0x00486df0,
                   O_SET_HIERARCHY_ON = 0x004865e0, O_HIDE_VISUAL = 0x004866f0, O_CLEAR_TRANSPARENCY = 0x00486e90,
                   O_FADE_OUT_MODEL = 0x00488d60, O_FADE_IN = 0x00488ee0, O_FADE_IN_MODEL = 0x00489060,
                   O_FADE_OUT_HIERARCHY = 0x004890f0, O_FADE_HUMAN = 0x00489180, O_SET_SHADOW_PARAMS = 0x00489bd0,
                   O_GET_SHADOW_PARAMS = 0x00489be0, O_SET_FADE_LEVEL = 0x004867f0, O_FADE = 0x00486b30,
                   O_SET_WEATHER_ON = 0x004867b0, O_GET_GROUND_COVER = 0x004867e0, O_SET_TIME_SCALE = 0x00486480,
                   O_GET_TIME_SCALE = 0x004864a0, O_RENDER_FADE = 0x00486c10, O_RENDER_VOLUMETRICS = 0x00486bf0,
                   O_SET_CAMERA_ANIMATION = 0x00485c70, O_SET_CLOUDS_ON = 0x00485b50, O_SET_LENS_FLARE_ON = 0x00485b70;
constexpr uint32_t O_WATER_LEVEL = 0x0089b760, O_RAIN_TIME = 0x0089bbb4, O_RAIN_TEAM_STEPS = 0x008396e8,
                   O_CAMERA_MODULE = 0x0089afb0, O_HUMAN_EFFECTS = 0x0089afbc, O_PARTICLES = 0x008999f8,
                   O_IS_GAME_CAMERA = 0x00465ee0;
using T_Void = void(OT *)(void *);
using T_Int = void(OT *)(void *, int);
using T_Bool = void(OT *)(void *, uint32_t);
using T_BoolRet = uint32_t(OT *)(void *, void *);

uint8_t *g_origGe;                                      // (the original's module: 0x310 bytes)
C_GEffectsModule *const g_portGe = &g_geffectsModule;
uint8_t *GeBase() { return g_side ? g_origGe : reinterpret_cast<uint8_t *>(g_portGe); }

// The module's fields: the original's offsets, the port's members; f a float, i an int, b a byte, p a pointer.
struct S_GeField {
    const char *name;
    uint32_t orig;
    size_t port;
    char kind;
};
#define GE_FIELD(n, o, m, k) {n, o, offsetof(C_GEffectsModule, m), k}
const S_GeField GE_FIELDS[] = {
    GE_FIELD("sunX", 0x10, m_sunPos.x, 'f'), GE_FIELD("sunY", 0x14, m_sunPos.y, 'f'), GE_FIELD("sunZ", 0x18, m_sunPos.z, 'f'),
    GE_FIELD("waterCameraFrame", 0x1AC, m_waterCameraFrame, 'p'), GE_FIELD("sun", 0x1B0, m_sun, 'p'),
    GE_FIELD("unknown220", 0x220, m_unknown220, 'b'), GE_FIELD("time", 0x224, m_time, 'i'),
    GE_FIELD("seaSound", 0x238, m_seaSound, 'p'), GE_FIELD("underwaterSound", 0x23C, m_underwaterSound, 'p'),
    GE_FIELD("ambientSound", 0x240, m_ambientSound, 'p'), GE_FIELD("seaAmbientSound", 0x244, m_seaAmbientSound, 'p'),
    GE_FIELD("started", 0x248, m_started, 'b'), GE_FIELD("rain", 0x24C, m_rain, 'b'),
    GE_FIELD("rainRate", 0x250, m_rainRate, 'i'), GE_FIELD("rainArea", 0x254, m_rainArea, 'f'),
    GE_FIELD("fadeR", 0x2C0, m_fadeColor.x, 'f'), GE_FIELD("fadeG", 0x2C4, m_fadeColor.y, 'f'),
    GE_FIELD("fadeB", 0x2C8, m_fadeColor.z, 'f'), GE_FIELD("fadeLevel", 0x2D0, m_fadeLevel, 'f'),
    GE_FIELD("fadeTarget", 0x2D4, m_fadeTarget, 'f'), GE_FIELD("fadeRate", 0x2D8, m_fadeRate, 'f'),
    GE_FIELD("lightning", 0x2E0, m_lightning, 'p'), GE_FIELD("lightningMode", 0x2E4, m_lightningMode, 'i'),
    GE_FIELD("lightningPower", 0x2E8, m_lightningPower, 'f'), GE_FIELD("lightningStop", 0x2EC, m_lightningStop, 'b'),
    GE_FIELD("lightningTime", 0x2F0, m_lightningTime, 'i'), GE_FIELD("timeScale", 0x2F4, m_timeScale, 'f'),
    GE_FIELD("timeScaleTarget", 0x2F8, m_timeScaleTarget, 'f'), GE_FIELD("timeScaleRate", 0x2FC, m_timeScaleRate, 'f'),
};
#undef GE_FIELD
constexpr int GE_FIELD_COUNT = int(sizeof GE_FIELDS / sizeof *GE_FIELDS);
uint8_t *FieldAt(int k) { return GeBase() + (g_side ? GE_FIELDS[k].orig : uint32_t(GE_FIELDS[k].port)); }
int FieldIndex(const char *name)
{
    for (int k = 0; k < GE_FIELD_COUNT; ++k)
        if (std::strcmp(GE_FIELDS[k].name, name) == 0)
            return k;
    std::printf("ge_diff: no field %s\n", name);
    std::exit(2);
}
float &GeFloat(const char *name) { return *reinterpret_cast<float *>(FieldAt(FieldIndex(name))); }
int &GeInt(const char *name) { return *reinterpret_cast<int *>(FieldAt(FieldIndex(name))); }
uint8_t &GeByte(const char *name) { return *FieldAt(FieldIndex(name)); }
uint8_t *&GePtr(const char *name) { return *reinterpret_cast<uint8_t **>(FieldAt(FieldIndex(name))); }
uint8_t *WaterCamera() { return g_side ? g_origGe + 0x10C : reinterpret_cast<uint8_t *>(&g_portGe->m_waterCamera); }
uint8_t *ShadowParams() { return g_side ? g_origGe + 0x1C0 : reinterpret_cast<uint8_t *>(&g_portGe->m_shadowParams); }
uint8_t *Unknown258() { return g_side ? g_origGe + 0x258 : g_portGe->m_unknown258; }

// The globals: the water level, the rain's time and steps.
float &WaterLevel() { return g_side ? *OriginalAt<float *>(O_WATER_LEVEL) : g_waterLevel; }
int &RainTime() { return g_side ? *OriginalAt<int *>(O_RAIN_TIME) : g_rainTime; }
int &RainTeamSteps() { return g_side ? *OriginalAt<int *>(O_RAIN_TEAM_STEPS) : g_rainTeamSteps; }

// The fades: the original's arrays (data +0x200 / +0x210, count +0x208 / +0x218), the port's vectors.
std::vector<uint8_t *> FadeList(bool in)
{
    std::vector<uint8_t *> v;
    if (g_side) {
        uint8_t **data = At<uint8_t **>(g_origGe, in ? 0x210 : 0x200);
        const int n = At<int>(g_origGe, in ? 0x218 : 0x208);
        for (int i = 0; i < n; ++i)
            v.push_back(data[i]);
    } else {
        for (S_ModelFade *f : in ? g_portGe->m_fadeIns : g_portGe->m_fadeOuts)
            v.push_back(reinterpret_cast<uint8_t *>(f));
    }
    return v;
}
// The human fades: the original's vector (+0x22C / +0x230, 16 bytes each), the port's.
std::vector<uint8_t *> HumanFades()
{
    std::vector<uint8_t *> v;
    if (g_side) {
        uint8_t *b = At<uint8_t *>(g_origGe, 0x22C), *e = At<uint8_t *>(g_origGe, 0x230);
        for (uint8_t *p = b; b && p < e; p += 16)
            v.push_back(p);
    } else {
        for (S_HumanFade &f : g_portGe->m_humanFades)
            v.push_back(reinterpret_cast<uint8_t *>(&f));
    }
    return v;
}
// The camera animations: the original's vector (+0x304 / +0x308), the port's.
std::vector<uint8_t *> CameraAnimations()
{
    std::vector<uint8_t *> v;
    if (g_side) {
        uint8_t **b = At<uint8_t **>(g_origGe, 0x304), **e = At<uint8_t **>(g_origGe, 0x308);
        for (uint8_t **p = b; b && p < e; ++p)
            v.push_back(*p);
    } else {
        for (S_CameraAnimation *a : g_portGe->m_cameraAnimations)
            v.push_back(reinterpret_cast<uint8_t *>(a));
    }
    return v;
}
static_assert(sizeof(S_ModelFade) == 0x10 && offsetof(S_ModelFade, switchOff) == 0xC, "fade layout");
static_assert(sizeof(S_HumanFade) == 0x10 && offsetof(S_HumanFade, alpha) == 0xC, "human fade layout");
static_assert(offsetof(S_CameraAnimation, pos) == 0x10 && offsetof(S_CameraAnimation, rot) == 0x20, "animation layout");

// ---- the world's additions ----
struct S_GeWorld {
    uint8_t *backdrop = nullptr, *omni = nullptr, *sun = nullptr, *mpLight = nullptr;
    std::vector<uint8_t *> boxes;                       // (S_dummyBox, 0x60 bytes each: the drawn dummies)
    uint8_t *water = nullptr, *ground = nullptr;        // (the collision volumes the rain hits)
    uint8_t *humanEffects = nullptr;
    int activePlayer = -1;                              // (an index into the world's humans; -1 none)
    std::map<uint32_t, uint32_t> animations;            // (a model's animation set (0: none), by the model)
    std::map<uint32_t, int> animTimes;                  // (a model's stage 0 time)
    std::map<uint32_t, int> endTimes;                   // (an animation set's end)
    uint8_t *cell = nullptr;                            // (the port's g_cameraHumanEffects)
};
S_GeWorld g_geWorld[2];
S_GeWorld &GW() { return g_geWorld[g_side]; }
uint8_t *Scene() { return W().scene; }
uint8_t *Camera() { return At<uint8_t *>(W().scene, 0x15C); }
uint8_t *Primary() { return At<uint8_t *>(W().scene, 0x1F8); }
uint8_t *Human(int i) { return W().actors[size_t(W().humans[size_t(i)])].bytes; }
uint8_t *HumanFrame(uint8_t *human)
{
    return g_side ? At<uint8_t *>(human, 0x20) : reinterpret_cast<uint8_t *>(reinterpret_cast<C_Actor *>(human)->m_frame);
}

bool Glob(const char *p, const char *s)
{
    if (!*p)
        return !*s;
    if (*p == '*') {
        for (;; ++s) {
            if (Glob(p + 1, s))
                return true;
            if (!*s)
                return false;
        }
    }
    return *s && std::tolower(static_cast<unsigned char>(*p)) == std::tolower(static_cast<unsigned char>(*s)) &&
           Glob(p + 1, s + 1);
}
uint8_t *FindChildGlob(I3D_frame *parent, const char *name)
{
    for (I3D_frame *c = parent->m_firstChild; c; c = c->m_nextSibling) {
        if (c->m_name && Glob(name, c->m_name))
            return reinterpret_cast<uint8_t *>(c);
        if (uint8_t *d = FindChildGlob(c, name))
            return d;
    }
    return nullptr;
}

int g_geCalls[64];                                      // (answers drawn: by kind, for the summary)
enum { A_UNDER_WATER, A_HEAD_WATER, A_RAIN_WATER, A_RAIN_GROUND, A_RAIN_MISS, A_CAM_FRAME, A_NO_ANIM };

void SetUpGeAnswers()
{
    g_answers["I3D_frame::SetOn"] = [](const std::vector<uint32_t> &a) {
        I3D_frame *f = reinterpret_cast<I3D_frame *>(a[0]);
        f->m_frameFlags = (a[1] & 0xFF) ? (f->m_frameFlags | 1u) : (f->m_frameFlags & ~1u);
        return 0u;
    };
    g_answers["I3D_frame::LinkTo"] = [](const std::vector<uint32_t> &a) {
        I3D_frame *c = reinterpret_cast<I3D_frame *>(a[0]);
        if (c->m_parent) {
            I3D_frame **link = &c->m_parent->m_firstChild;
            while (*link && *link != c)
                link = &(*link)->m_nextSibling;
            if (*link)
                *link = c->m_nextSibling;
        }
        c->m_parent = nullptr;
        c->m_nextSibling = nullptr;
        if (I3D_frame *p = reinterpret_cast<I3D_frame *>(a[1])) {
            c->m_parent = p;
            c->m_nextSibling = p->m_firstChild;
            p->m_firstChild = c;
        }
        c->m_frameFlags &= ~uint32_t(FRMFLAGS_SETPOS_CLEAR);
        return 0u;
    };
    g_answers["I3D_frame::FindChildFrame"] = [](const std::vector<uint32_t> &a) {
        const char *name = reinterpret_cast<const char *>(a[1]);
        return name ? Ptr(FindChildGlob(reinterpret_cast<I3D_frame *>(a[0]), name)) : 0u;
    };
    g_answers["I3D_object_visual::SetAlpha"] = [](const std::vector<uint32_t> &a) {
        Ref<uint32_t>(reinterpret_cast<void *>(a[0]), 0x1EC) = a[1];
        return 0u;
    };
    g_answers["I3D_light::SetMode"] = [](const std::vector<uint32_t> &a) {
        Ref<uint32_t>(reinterpret_cast<void *>(a[0]), 0x160) = a[1];
        return 0u;
    };
    g_answers["I3D_light::SetPower"] = [](const std::vector<uint32_t> &a) {
        Ref<uint32_t>(reinterpret_cast<void *>(a[0]), 0x168) = a[1];
        return 0u;
    };
    g_answers["I3D_camera::SetFOV"] = [](const std::vector<uint32_t> &a) {
        Ref<uint32_t>(reinterpret_cast<void *>(a[0]), 0x120) = a[1];
        return 0u;
    };
    g_answers["I3D_camera::SetRange"] = [](const std::vector<uint32_t> &a) {
        Ref<uint32_t>(reinterpret_cast<void *>(a[0]), 0x124) = a[1];
        Ref<uint32_t>(reinterpret_cast<void *>(a[0]), 0x128) = a[2];
        return 0u;
    };
    // A model's animation (stage 0's, decided at the first ask: one in 4 none), its time (Tick adds), its end.
    g_answers["I3D_model::GetAnimation"] = [](const std::vector<uint32_t> &a) {
        S_GeWorld &g = GW();
        auto it = g.animations.find(a[0]);
        if (it == g.animations.end()) {
            uint32_t set = 0;
            if (NextFake() % 4) {
                uint8_t *b = Block(0x100);
                *reinterpret_cast<void ***>(b) = EngineVtable("I3D_animation_set");
                Name(b, "animation of " + NameOf(a[0]));
                set = Ptr(b);
                static const int ends[] = {0, 1, 100, 1000, 5000, 250};
                g.endTimes[set] = ends[NextFake() % 6];
            } else {
                ++g_geCalls[A_NO_ANIM];
            }
            it = g.animations.emplace(a[0], set).first;
        }
        return a[1] == 0 ? it->second : 0u;
    };
    g_answers["I3D_animation_set::GetEndTime"] = [](const std::vector<uint32_t> &a) {
        return uint32_t(GW().endTimes[a[0]]);
    };
    g_answers["I3D_model::GetAnimTime"] = [](const std::vector<uint32_t> &a) { return uint32_t(GW().animTimes[a[0]]); };
    g_answers["I3D_frame::Tick"] = [](const std::vector<uint32_t> &a) {
        GW().animTimes[a[0]] += int(a[1]);
        return 0u;
    };
    // The models the cache opens: always a child or more (the camera frame "*cam*" among them now and then).
    g_answers["C_ResourceCache<I3D_model>::OpenInto"] = [](const std::vector<uint32_t> &a) {
        uint8_t *model = reinterpret_cast<uint8_t *>(a[1]);
        static const char *const names[] = {"Camera01", "body", "xCAMx", "dummy01", "cam", "root"};
        const int n = 1 + int(NextFake() % 3);
        for (int i = 0; i < n; ++i) {
            const char *name = names[NextFake() % 6];
            uint8_t *c = Child(model, NextFake() % 2 ? FRAME_DUMMY : FRAME_VISUAL, name);
            Name(c, NameOf(Ptr(model)) + "'s " + name);
            if (NextFake() % 3 == 0)
                Child(c, FRAME_DUMMY, NextFake() % 2 ? "camera_sub" : "sub");
        }
        if (FindChildGlob(AsFrame(model), "*cam*"))
            ++g_geCalls[A_CAM_FRAME];
        return NextFake() % 8 ? 0u : uint32_t(I3DERR_NOFILE);
    };
    g_answers["I3D_scene::NumDrawnDummies"] = [](const std::vector<uint32_t> &) { return uint32_t(GW().boxes.size()); };
    g_answers["I3D_scene::GetDrawnDummies"] = [](const std::vector<uint32_t> &) {
        return GW().boxes.empty() ? 0u : Ptr(GW().boxes[0]);
    };
    g_answers["GetIGraph"] = [](const std::vector<uint32_t> &) {
        static uint8_t *igraph[2];
        if (!igraph[g_side]) {
            igraph[g_side] = static_cast<uint8_t *>(std::calloc(1, 0x100));
            *reinterpret_cast<void ***>(igraph[g_side]) = EngineVtable("IGraph");
        }
        Name(igraph[g_side], "igraph");
        return Ptr(igraph[g_side]);
    };
    g_extraQuiet.insert("GetIGraph");
    static int renderStates[2][0x100], driverStates[2][0x40];
    g_answers["IGraph::GetRenderState"] = [](const std::vector<uint32_t> &a) { return uint32_t(renderStates[g_side][a[1] & 0xFF]); };
    g_answers["IGraph::SetRenderState"] = [](const std::vector<uint32_t> &a) {
        renderStates[g_side][a[1] & 0xFF] = int(a[2]);
        return 0u;
    };
    g_answers["I3D_driver::GetState"] = [](const std::vector<uint32_t> &a) { return uint32_t(driverStates[g_side][a[1] & 0x3F]); };
    g_answers["I3D_driver::SetState"] = [](const std::vector<uint32_t> &a) {
        driverStates[g_side][a[1] & 0x3F] = int(a[2]);
        return 0u;
    };
    // The screen's size: a few modes.
    g_answers["IGraph::ScrnX"] = [](const std::vector<uint32_t> &) {
        static const uint32_t x[] = {640, 800, 1024, 1600, 0};
        return x[NextFake() % 5];
    };
    g_answers["IGraph::ScrnY"] = [](const std::vector<uint32_t> &) {
        static const uint32_t y[] = {480, 600, 768, 1200, 1};
        return y[NextFake() % 5];
    };
    // The quad drawn: its vertices' words.
    g_answers["IGraph::DrawPrimitives"] = [](const std::vector<uint32_t> &a) {
        const int count = int(a[2]);
        std::string s = F("vertices kind %d count %d transformed %d", int(a[1]), count, int(a[4]));
        if (a[3])
            s += " " + GeWords(reinterpret_cast<const void *>(a[3]), 4 * int(sizeof(S_TLVertex)) / 4);
        g_log[g_side].push_back(s);
        return 0u;
    };
    // (Uniform in [0, 1): the lightning's flicker.)
    g_answers["RandFloat"] = [](const std::vector<uint32_t> &) { return FW(float(NextFake() % 1000) * 0.001f); };
    g_answers["GetCameraModule"] = [](const std::vector<uint32_t> &) { return Ptr(W().cameraModule); };
    g_extraQuiet.insert("GetCameraModule");
    g_answers["C_Team::GetActivePlayer"] = [](const std::vector<uint32_t> &) {
        return GW().activePlayer < 0 ? 0u : Ptr(Human(GW().activePlayer));
    };
    // The player's head: under water or not, the surface near the camera's height.
    g_answers["C_HumanMovement::GetHeadWater"] = [](const std::vector<uint32_t> &a) {
        const bool under = NextFake() % 3 == 0;
        static const float offsets[] = {-3.0f, -0.25f, 0.0f, 0.25f, 3.0f, 50.0f, -50.0f};
        const float y = AsFrame(Camera())->GetWorldPos().y;
        const float surface = y + offsets[NextFake() % 7];
        if (a[1])
            *reinterpret_cast<uint8_t *>(a[1]) = under;
        if (a[2])
            *reinterpret_cast<float *>(a[2]) = surface;
        g_geCalls[A_HEAD_WATER] += under;
        return 1u;
    };
    g_answers["S_HumanBody::GetSector"] = [](const std::vector<uint32_t> &) {
        return NextFake() % 4 ? Ptr(Primary()) : Ptr(FindByName("sector1"));
    };
    g_answers["C_Team::GetRandomVolume"] = [](const std::vector<uint32_t> &) {
        return Ptr(W().frames[NextFake() % W().frames.size()].bytes);
    };
    // The rain's ray: water, ground (one in 6 nothing), 1 to 100 m under its start.
    g_answers["RayTestPastBorders"] = [](const std::vector<uint32_t> &a) {
        const uint32_t r = NextFake() % 6;
        if (r == 0) {
            ++g_geCalls[A_RAIN_MISS];
            return 0u;
        }
        const float *from = reinterpret_cast<const float *>(a[0]);
        if (a[2]) {
            float *hit = reinterpret_cast<float *>(a[2]);
            hit[0] = from[0] + float(int(NextFake() % 5) - 2) * 0.125f;
            hit[1] = from[1] - float(1 + NextFake() % 100);
            hit[2] = from[2];
            hit[3] = from[3];
        }
        ++g_geCalls[r < 3 ? A_RAIN_WATER : A_RAIN_GROUND];
        return Ptr(r < 3 ? GW().water : GW().ground);
    };
}

// ---- the compared state ----
std::string FrameState(uint8_t *b)
{
    I3D_frame *f = AsFrame(b);
    std::string s = NameOf(Ptr(b)) + F(" flags %08x refs %d parent ", f->m_frameFlags, int(f->m_refCount)) +
                    NameOf(Ptr(f->m_parent)) + " pos " + GeWords(b + 0xB0, 3) + " rot " + GeWords(b + 0xC0, 4);
    switch (f->m_type) {
    case FRAME_VISUAL: s += F(" alpha %08x", At<uint32_t>(b, 0x1EC)); break;
    case FRAME_LIGHT: s += F(" mode %08x power %08x", At<uint32_t>(b, 0x160), At<uint32_t>(b, 0x168)); break;
    case FRAME_CAMERA: s += " fov " + GeWords(b + 0x120, 3); break;
    default: break;
    }
    return s;
}
void GeState(std::vector<std::string> &out)
{
    std::string s = " fields";
    for (int k = 0; k < GE_FIELD_COUNT; ++k) {
        const uint8_t *p = FieldAt(k);
        switch (GE_FIELDS[k].kind) {
        case 'f': s += F(" %s %08x", GE_FIELDS[k].name, At<uint32_t>(p, 0)); break;
        case 'i': s += F(" %s %d", GE_FIELDS[k].name, At<int>(p, 0)); break;
        case 'b': s += F(" %s %d", GE_FIELDS[k].name, int(*p)); break;
        default: s += F(" %s ", GE_FIELDS[k].name) + NameOf(At<uint32_t>(p, 0)); break;
        }
    }
    out.push_back(s);
    out.push_back(" water camera " + GeWords(WaterCamera(), 0xA0 / 4));
    out.push_back(" shadow " + GeWords(ShadowParams(), 0x34 / 4) + " unknown258 " + GeWords(Unknown258(), 0x64 / 4));
    out.push_back(F(" globals water %08x rain time %d steps %d", FW(WaterLevel()), RainTime(), RainTeamSteps()));
    for (int in = 0; in < 2; ++in)
        for (uint8_t *r : FadeList(in != 0))
            out.push_back(std::string(in ? " fade in " : " fade out ") + NameOf(At<uint32_t>(r, 0)) +
                          F(" left %d time %d switch %d", At<int>(r, 4), At<int>(r, 8), int(At<uint8_t>(r, 0xC))));
    for (uint8_t *r : HumanFades())
        out.push_back(" human fade " + NameOf(At<uint32_t>(r, 0)) +
                      F(" in %d rate %08x alpha %08x", int(At<uint8_t>(r, 4)), At<uint32_t>(r, 8), At<uint32_t>(r, 0xC)));
    for (uint8_t *r : CameraAnimations())
        out.push_back(" camera animation model " + NameOf(At<uint32_t>(r, 0)) + " camera " + NameOf(At<uint32_t>(r, 4)) +
                      " frame " + NameOf(At<uint32_t>(r, 8)) + " parent " + NameOf(At<uint32_t>(r, 0xC)) + " pos " +
                      GeWords(r + 0x10, 3) + " rot " + GeWords(r + 0x20, 4));
    for (const S_FakeFrame &f : W().frames)
        out.push_back("  " + FrameState(f.bytes));
}

// ---- one case ----
enum {
    OP_UPDATE, OP_LOAD_DATA, OP_FREE_DATA, OP_START, OP_STOP, OP_RESTART, OP_SAVE_LOAD, OP_RAIN, OP_STORM,
    OP_MP_LIGHTNING, OP_ALPHA, OP_HIERARCHY, OP_FADE_MODEL, OP_FADE_HUMAN, OP_SCREEN, OP_MISC, OP_CAMERA_ANIMATION,
    OP_POKE, OP_WORLD, OP_KINDS
};
const char *const OP_KIND_NAMES[] = {"Update", "LoadMissionData", "FreeMissionData", "StartMission", "StopMission",
                                     "RestartMission", "SaveLoad", "Rain", "Storm", "MpLightning", "Alpha", "Hierarchy",
                                     "FadeModel", "FadeHuman", "Screen", "Misc", "CameraAnimation", "Poke", "World"};
struct S_GeOp {
    int kind = 0;
    uint32_t a = 0, b = 0, c = 0, d = 0;
};
struct S_GeCase {
    uint32_t seed = 0;
    bool lensflare = true, sun = false, sunInPrimary = false, mpLight = false, humanEffects = true;
    bool sounds[4] = {};
    int boxes = 0;
    std::vector<S_GeOp> ops;
};
const char *const MISSION = "GETEST";
const char *const SOUND_NAMES[] = {"a_nsea_", "a_undw_", "amb", "sea_amb"};
int g_geCases, g_opCounts[OP_KINDS];

S_GeCase RandomGeCase()
{
    S_GeCase c;
    c.seed = U32();
    c.lensflare = P(0.8);
    c.sun = P(0.6);
    c.sunInPrimary = P(0.5);
    c.mpLight = P(0.5);
    c.humanEffects = P(0.7);
    for (bool &s : c.sounds)
        s = P(0.6);
    c.boxes = P(0.3) ? 0 : I(1, 4);
    const int count = P(0.1) ? I(40, 100) : I(5, 40);
    // (Mostly a started mission first.)
    if (P(0.8))
        c.ops.push_back({OP_START, U32(), U32(), U32(), U32()});
    for (int i = 0; i < count; ++i) {
        S_GeOp op;
        const int r = I(0, 99);
        op.kind = r < 30 ? OP_UPDATE : r < 32 ? OP_LOAD_DATA : r < 34 ? OP_FREE_DATA : r < 38 ? OP_START : r < 41 ? OP_STOP
                  : r < 43 ? OP_RESTART : r < 44 ? OP_SAVE_LOAD : r < 47 ? OP_RAIN : r < 51 ? OP_STORM : r < 53 ? OP_MP_LIGHTNING
                  : r < 56 ? OP_ALPHA : r < 59 ? OP_HIERARCHY : r < 66 ? OP_FADE_MODEL : r < 70 ? OP_FADE_HUMAN
                  : r < 76 ? OP_SCREEN : r < 80 ? OP_MISC : r < 84 ? OP_CAMERA_ANIMATION : r < 92 ? OP_POKE : OP_WORLD;
        op.a = U32();
        op.b = U32();
        op.c = U32();
        op.d = U32();
        c.ops.push_back(op);
    }
    return c;
}

// missions\<mission>\watercam.set: the version's chunk (1 mostly), the block's (0xA0 bytes; now and then cut
// short or longer); now and then no block, no file.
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
    template <class T> void Put(T value) { out.append(reinterpret_cast<const char *>(&value), sizeof value); }
};
std::string WaterCameraFile(uint32_t seed, std::string &s)
{
    S_Rng r(seed);
    if (r.P(0.15)) {
        s += " (no watercam.set)";
        return std::string("none");
    }
    S_WaterCamera w = {};
    w.enabled = r.P(0.85);
    w.fovWobble = r.P(0.6);
    w.weather = r.P(0.5);
    w.unknown03 = uint8_t(r.I(0, 255));
    static const float nears[] = {0.1f, 0.5f, 1.0f, 0.25f};
    static const float fars[] = {30.0f, 100.0f, 250.0f, 2000.0f};
    w.nearRange = nears[r.I(0, 3)];
    w.farRange = fars[r.I(0, 3)];
    w.fov = float(r.I(30, 120)) + (r.P(0.3) ? 0.5f : 0.0f);
    w.savedFov = float(r.I(0, 9));
    w.savedNear = float(r.I(0, 9));
    w.savedFar = float(r.I(0, 9));
    static const char *const names[] = {"model1", "model2", "d", "", "no such frame", "sector1", "pack1"};
    std::strcpy(w.aboveWater, names[r.I(0, 6)]);
    std::strcpy(w.underWater, names[r.I(0, 6)]);
    w.underwaterNow = r.P(0.3);
    w.switchBackdrop = r.P(0.6);
    w.unknown9E[0] = uint8_t(r.I(0, 255));
    w.unknown9E[1] = uint8_t(r.I(0, 255));
    S_Writer f;
    f.Begin(uint16_t(r.I(1, 0xFFFF)));
    const int version = r.P(0.85) ? 1 : r.I(0, 1) ? 0 : 2;
    f.Put(version);
    if (r.P(0.1))
        f.Put(uint32_t(r.Next()));
    f.End();
    if (r.P(0.93)) {
        f.Begin(uint16_t(r.I(1, 0xFFFF)));
        const int cut = r.I(0, 9);
        const size_t bytes = cut == 0 ? 0x9C : cut == 1 ? 0x50 : cut == 2 ? 0x10 : sizeof w;
        f.out.append(reinterpret_cast<const char *>(&w), bytes);
        if (cut == 3)
            f.Put(uint32_t(r.Next()));
        f.End();
    }
    s += F(" watercam.set version %d enabled %d %u bytes hash %08x", version, int(w.enabled), unsigned(f.out.size()),
           GeHash(f.out.data(), f.out.size()));
    return f.out;
}

volatile DWORD g_caseStart;
DWORD WINAPI Watchdog(void *)
{
    for (;;) {
        Sleep(1000);
        const DWORD start = g_caseStart;
        if (start && GetTickCount() - start > 60000) {
            std::printf("ge_diff: HANG in %s (%s)\n", g_current.c_str(), g_case);
            std::fflush(stdout);
            ExitProcess(4);
        }
    }
}

// The world's additions on the current side (the same draws on both).
void BuildGeWorld(const S_GeCase &c)
{
    S_GeWorld &g = GW();
    g = S_GeWorld();
    S_Rng r(c.seed);
    uint8_t *scene = Scene();
    g.backdrop = Child(nullptr, FRAME_SECTOR, "backdrop");
    Ref<uint8_t *>(scene, 0x1FC) = g.backdrop;
    if (c.lensflare)
        Child(g.backdrop, FRAME_VISUAL, "lensflare");
    for (int i = r.I(0, 3); i > 0; --i)
        Child(g.backdrop, i % 2 ? FRAME_VISUAL : FRAME_DUMMY, F("sky%d", i));
    g.omni = Child(nullptr, FRAME_SECTOR, "omni");
    Ref<uint8_t *>(scene, 0x200) = g.omni;
    if (c.sun)
        g.sun = Child(c.sunInPrimary ? Primary() : nullptr, FRAME_DUMMY, "mirasun");
    if (c.mpLight)
        g.mpLight = Child(nullptr, FRAME_LIGHT, "MP_Lightning");
    for (int i = 0; i < 4; ++i)
        if (c.sounds[i]) {
            uint8_t *s = Child(r.P(0.5) ? Primary() : nullptr, FRAME_SOUND, SOUND_NAMES[i]);
            if (r.P(0.4))
                Child(s, r.P(0.5) ? FRAME_SOUND : FRAME_LIGHT, F("%s child", SOUND_NAMES[i]));
        }
    // The lights' own mode and power; the visuals' alpha.
    for (const S_FakeFrame &f : W().frames) {
        if (AsFrame(f.bytes)->m_type == FRAME_LIGHT) {
            Ref<uint32_t>(f.bytes, 0x160) = uint32_t(r.I(0, 0x20));
            Ref<float>(f.bytes, 0x168) = float(r.I(0, 8)) * 0.5f;
        } else if (AsFrame(f.bytes)->m_type == FRAME_VISUAL) {
            Ref<float>(f.bytes, 0x1EC) = r.P(0.7) ? 1.0f : float(r.I(0, 4)) * 0.25f;
        }
    }
    // An "a" visual on some humans' models.
    for (size_t i = 0; i < W().humans.size(); ++i)
        if (r.P(0.6)) {
            uint8_t *a = Child(HumanFrame(Human(int(i))), FRAME_VISUAL, "a");
            Ref<float>(a, 0x1EC) = float(r.I(0, 4)) * 0.25f;
        }
    // The drawn dummies' boxes (the world's dummies), the render stamps.
    // (The dummies' boxes: each axis's bounds apart, a few metres to many.)
    for (const S_FakeFrame &f : W().frames)
        if (AsFrame(f.bytes)->m_type == FRAME_DUMMY) {
            // (Half of them holding all, so the spheres decide.)
            static const float sizes[] = {0.5f, 2.0f, 10.0f, 1000.0f, 0.0f};
            const bool all = r.P(0.5);
            for (int k = 0; k < 3; ++k) {
                Ref<float>(f.bytes, 0x120 + 4 * k) = all ? -1000.0f : -sizes[r.I(0, 4)];
                Ref<float>(f.bytes, 0x130 + 4 * k) = all ? 1000.0f : sizes[r.I(0, 4)];
            }
        }
    static const char *const dummies[] = {"dummy1", "child2", "dummy2", "d"};
    for (int i = 0; i < c.boxes; ++i) {
        uint8_t *box = Block(0x60);
        uint8_t *dummy = FindByName(dummies[r.I(0, 3)]);
        Ref<uint8_t *>(box, 0) = dummy;
        // (The sphere's centre off the dummy's place now and then, often near a human (the members' bodies
        // tested); its radius from none to all.)
        S_vector at = AsFrame(dummy)->GetWorldPos();
        if (!W().humans.empty() && r.P(0.6))
            at = AsFrame(HumanFrame(Human(r.I(0, int(W().humans.size()) - 1))))->GetWorldPos();
        const bool off = r.P(0.5);
        Ref<S_vector>(box, 0x40) = off ? S_vector(at.x + float(r.I(-6, 6)), at.y + float(r.I(-6, 6)),
                                                  at.z + float(r.I(-6, 6)))
                                       : at;
        static const float radii[] = {1e9f, 0.0f, 1.0f, 4.0f, 25.0f, 100.0f, 400.0f};
        Ref<float>(box, 0x4C) = radii[r.I(0, 6)];
        g.boxes.push_back(box);
    }
    if (!g.boxes.empty()) {                             // (one array)
        uint8_t *all = Block(0x60 * g.boxes.size());
        for (size_t i = 0; i < g.boxes.size(); ++i)
            std::memcpy(all + 0x60 * i, g.boxes[i], 0x60);
        for (size_t i = 0; i < g.boxes.size(); ++i)
            g.boxes[i] = all + 0x60 * i;
    }
    const int stamp = r.I(1, 50);
    Ref<int>(scene, 0x11C) = stamp;
    for (const S_FakeFrame &f : W().frames)
        Ref<int>(f.bytes, 0x11C) = r.P(0.7) ? stamp : stamp - 1;
    // The rain's volumes.
    g.water = Block(0x40);
    Ref<uint32_t>(g.water, 0) = COLLISION_FLAG_WATER | uint32_t(r.I(0, 3));
    Name(g.water, "water volume");
    g.ground = Block(0x40);
    Ref<uint32_t>(g.ground, 0) = uint32_t(r.I(0, 3)) << 24;
    Name(g.ground, "ground volume");
    // The camera's human effects (or none).
    g.humanEffects = c.humanEffects ? Block(0x100) : nullptr;
    if (g.humanEffects)
        Name(g.humanEffects, "human effects");
    if (g_side) {
        *OriginalAt<uint8_t **>(O_HUMAN_EFFECTS) = g.humanEffects;
    } else {
        static uint8_t *cell;
        cell = g.humanEffects;
        g_humanEffectsStorage = &cell;
    }
    g.activePlayer = W().humans.empty() || r.P(0.15) ? -1 : r.I(0, int(W().humans.size()) - 1);
    // The names of what the calls get (the module's parts, the particles, the camera module).
    Name(g_side ? OriginalAt<void *>(O_PARTICLES) : static_cast<void *>(&g_particlesModule), "particles module");
    if (g_side)
        Name(OriginalAt<void *>(O_CAMERA_MODULE), "C_CameraModule");
    Name(g_side ? g_origGe + 0x20 : reinterpret_cast<uint8_t *>(&g_portGe->m_decorators), "the module's decorators");
    Name(g_side ? g_origGe + 0xC4 : reinterpret_cast<uint8_t *>(&g_portGe->m_volumetrics), "the module's volumetrics");
    Name(g_side ? g_origGe + 0xE4 : reinterpret_cast<uint8_t *>(&g_portGe->m_meshPlayer), "the module's mesh player");
    Name(GeBase(), "the module");
    Name(GeBase() + (g_side ? 0x1C0 : offsetof(C_GEffectsModule, m_shadowParams)), "the module's shadow parameters");
    for (const W_Actor &x : W().actors)
        if (x.type == ACTOR_HUMAN)
            Name(g_side ? x.bytes + 0x98 : reinterpret_cast<uint8_t *>(&reinterpret_cast<C_Human *>(x.bytes)->m_body),
                 "body of " + x.name);
}
// The module's fields at the case's start (the lists empty: Reset ended the last case).
void SetStartState(const S_GeCase &c)
{
    S_Rng r(c.seed ^ 0x5A5A5A5Au);
    GeFloat("sunX") = float(r.I(-40, 40)) * 0.5f;
    GeFloat("sunY") = float(r.I(0, 80)) * 0.5f;
    GeFloat("sunZ") = float(r.I(-40, 40)) * 0.5f;
    std::memset(WaterCamera(), 0, 0xA0);
    GePtr("waterCameraFrame") = nullptr;
    GePtr("sun") = nullptr;
    GeByte("unknown220") = r.P(0.5);                     // (Reset clears it and +0x25C..)
    static const int times[] = {0, 2500, 2999, 3000, 3500, 3999, 4000, 10000};
    GeInt("time") = times[r.I(0, 7)];
    for (const char *s : {"seaSound", "underwaterSound", "ambientSound", "seaAmbientSound", "lightning"})
        GePtr(s) = nullptr;
    GeByte("started") = r.P(0.3);
    GeByte("rain") = r.P(0.3);
    static const int rates[] = {200, 0, 9, 10, 55, 1000};
    GeInt("rainRate") = rates[r.I(0, 5)];
    static const float areas[] = {8.0f, 0.0f, 1.0f, 30.0f};
    GeFloat("rainArea") = areas[r.I(0, 3)];
    for (int i = 0; i < 0x64; ++i)
        Unknown258()[i] = r.P(0.5) ? uint8_t(r.I(0, 255)) : 0;
    GeFloat("fadeR") = float(r.I(0, 4)) * 0.25f;
    GeFloat("fadeG") = float(r.I(0, 4)) * 0.25f;
    GeFloat("fadeB") = float(r.I(0, 4)) * 0.25f;
    static const float levels[] = {0.0f, -1000.0f, -1.0f, 0.5f, 1.0f, 0.25f};
    GeFloat("fadeLevel") = levels[r.I(0, 5)];
    GeFloat("fadeTarget") = r.P(0.5) ? 0.0f : 1.0f;
    GeFloat("fadeRate") = r.P(0.5) ? 1.0f : 2.0f;
    GeInt("lightningMode") = 0;
    GeFloat("lightningPower") = 0.0f;
    GeByte("lightningStop") = 0;
    GeInt("lightningTime") = -1;
    GeFloat("timeScale") = 1.0f;
    GeFloat("timeScaleTarget") = 1.0f;
    GeFloat("timeScaleRate") = 1.0f;
    S_ShadowParams params;
    std::memcpy(ShadowParams(), &params, sizeof params);
    WaterLevel() = 0.0f;
    RainTime() = r.I(0, 3) ? 0 : r.I(0, 150);
    RainTeamSteps() = r.I(1, 3);
}

// The original's FadeOutModel and FadeIn drop a record of the other list (its reference and its block kept): the port
// frees both. The records dropped from `other` since `before`: on the original's side freed and their references
// given back (silently); on the port's, its Release of each left out of its log.
std::vector<std::pair<uint8_t *, uint8_t *>> FadeRecords(bool in)
{
    std::vector<std::pair<uint8_t *, uint8_t *>> v;
    for (uint8_t *rec : FadeList(in))
        v.emplace_back(rec, At<uint8_t *>(rec, 0));
    return v;
}
void SettleDropped(bool otherIn, const std::vector<std::pair<uint8_t *, uint8_t *>> &before, size_t logFrom)
{
    std::vector<uint8_t *> after = FadeList(otherIn);
    for (const auto &x : before) {
        if (std::find(after.begin(), after.end(), x.first) != after.end())
            continue;
        if (g_side) {
            --Ref<int16_t>(x.second, 0xE4);
            O_Delete(x.first);
        } else {
            // (The port's record is gone already; its Release of the model taken out of the log.)
            const std::string line = "I3D_frame::Release(" + NameOf(Ptr(x.second)) + ")";
            for (size_t i = logFrom; i < g_log[0].size(); ++i)
                if (g_log[0][i].compare(0, line.size(), line) == 0) {
                    g_log[0].erase(g_log[0].begin() + long(i));
                    break;
                }
        }
    }
}

uint8_t *PickFrame(uint32_t pick) { return W().frames[pick % W().frames.size()].bytes; }
// A visual of the world's (one in 12 none).
uint8_t *PickVisual(uint32_t pick)
{
    if (pick % 12 == 0)
        return nullptr;
    std::vector<uint8_t *> v;
    for (const S_FakeFrame &f : W().frames)
        if (AsFrame(f.bytes)->m_type == FRAME_VISUAL)
            v.push_back(f.bytes);
    return v[(pick / 12) % v.size()];
}
uint8_t *PickLight(uint32_t pick)
{
    switch (pick % 4) {
    case 0: return nullptr;
    case 1: return GW().mpLight ? GW().mpLight : FindByName("light1");
    default: return FindByName("light1");
    }
}
int PickTime(uint32_t pick)
{
    static const int times[] = {0, 1, 16, 33, 100, 250, 500, 1000, 2000, 5000, -1, 999, 1001, 3001};
    return times[pick % 14];
}

std::string RunGeOp(const S_GeOp &op)
{
    const bool o = g_side != 0;
    uint8_t *ge = g_origGe;
    C_GEffectsModule *pe = g_portGe;
    switch (op.kind) {
    case OP_UPDATE: {
        const int t = PickTime(op.a);
        const int n = op.b % 5 == 0 ? 1 + int(op.c % 8) : 1;
        for (int i = 0; i < n; ++i) {
            if (o)
                OriginalAt<T_Int>(O_GE_UPDATE)(ge, t);
            else
                pe->Update(t);
        }
        return F("Update %d x%d", t, n);
    }
    case OP_LOAD_DATA: case OP_FREE_DATA: case OP_START: case OP_STOP: case OP_RESTART: {
        const bool server = op.a % 5 == 0;
        static const uint32_t addresses[] = {O_GE_LOAD_DATA, O_GE_FREE_DATA, O_GE_START, O_GE_STOP, O_GE_RESTART};
        if (o) {
            OriginalAt<T_Bool>(addresses[op.kind - OP_LOAD_DATA])(ge, server);
        } else {
            switch (op.kind) {
            case OP_LOAD_DATA: pe->LoadMissionData(server); break;
            case OP_FREE_DATA: pe->FreeMissionData(server); break;
            case OP_START: pe->StartMission(server); break;
            case OP_STOP: pe->StopMission(server); break;
            default: pe->RestartMission(server); break;
            }
        }
        return F("%s %d", OP_KIND_NAMES[op.kind], int(server));
    }
    case OP_SAVE_LOAD: {
        C_chunk chunk;
        uint32_t saved, loaded;
        if (o) {
            saved = OriginalAt<T_BoolRet>(O_GE_SAVE)(ge, &chunk) & 0xFF;
            loaded = OriginalAt<T_BoolRet>(O_GE_LOAD_GAME)(ge, &chunk) & 0xFF;
        } else {
            saved = pe->SaveGame(chunk);
            loaded = pe->LoadGame(chunk);
        }
        return F("SaveGame %u LoadGame %u", saved, loaded);
    }
    case OP_RAIN: {
        const bool on = op.a % 3 != 0;
        if (o)
            OriginalAt<T_Bool>(O_SET_RAIN)(ge, on);
        else
            pe->SetRain(on);
        return F("SetRain %d", int(on));
    }
    case OP_STORM: {
        const bool on = op.a % 2 != 0, immediate = op.b % 2 != 0;
        uint8_t *light = PickLight(op.c);
        if (o)
            OriginalAt<void(OT *)(void *, uint32_t, void *, uint32_t)>(O_SET_THUNDERSTORM)(ge, on, light, immediate);
        else
            pe->SetThunderstorm(on, reinterpret_cast<I3D_light *>(light), immediate);
        return F("SetThunderstorm %d ", int(on)) + NameOf(Ptr(light)) + F(" %d", int(immediate));
    }
    case OP_MP_LIGHTNING: {
        static const int times[] = {1, 50, 100, 500, 2000, 0, -5};
        const int t = times[op.a % 7];
        if (o)
            OriginalAt<T_Int>(O_START_MP_LIGHTNING)(ge, t);
        else
            pe->StartMpLightning(t);
        return F("StartMpLightning %d", t);
    }
    case OP_ALPHA: {
        static const float levels[] = {0.0f, 1.0f, 0.5f, 0.25f, 0.75f, 1.5f, -0.5f};
        const float level = levels[op.b % 7];
        const int which = int(op.a % 4);
        uint8_t *model = which == 0 ? PickVisual(op.c) : op.c % 12 == 0 ? nullptr : PickFrame(op.c / 12);
        uint32_t answer;
        static const uint32_t addresses[] = {O_SET_MODEL_ALPHA, O_SET_MODEL_TRANSPARENCY, O_SET_MODEL_LIGHT,
                                             O_CLEAR_TRANSPARENCY};
        if (o) {
            if (which == 3)
                answer = OriginalAt<T_BoolRet>(addresses[3])(ge, model) & 0xFF;
            else
                answer = OriginalAt<uint32_t(OT *)(void *, void *, float)>(addresses[which])(ge, model, level) & 0xFF;
        } else {
            I3D_frame *f = AsFrame(model);
            answer = which == 0 ? pe->SetModelAlpha(f, level) : which == 1 ? pe->SetModelTransparency(f, level)
                     : which == 2 ? pe->SetModelLightLevel(f, level) : pe->ClearModelTransparency(f);
        }
        static const char *const names[] = {"SetModelAlpha", "SetModelTransparency", "SetModelLightLevel",
                                            "ClearModelTransparency"};
        return F("%s ", names[which]) + NameOf(Ptr(model)) + F(" %08x -> %u", FW(level), answer);
    }
    case OP_HIERARCHY: {
        uint8_t *frame = PickFrame(op.c);
        const bool on = op.b % 2 != 0;
        if (op.a % 4 == 0) {
            if (o)
                OriginalAt<void(OT *)(void *, void *, uint32_t)>(O_HIDE_VISUAL)(ge, frame, on);
            else
                pe->HideVisual(AsFrame(frame), on);
            return "HideVisual " + NameOf(Ptr(frame)) + F(" %d", int(on));
        }
        static const uint32_t masks[] = {FRAME_MASK_ANY, 0x1, 0x8, 0x10, 0x1FF, 0x80, 0x100, 0x22, 0};
        const uint32_t mask = masks[op.d % 9];
        if (o)
            OriginalAt<void(OT *)(void *, void *, uint32_t, uint32_t)>(O_SET_HIERARCHY_ON)(ge, frame, on, mask);
        else
            pe->SetHierarchyOn(AsFrame(frame), on, mask);
        return "SetHierarchyOn " + NameOf(Ptr(frame)) + F(" %d %08x", int(on), mask);
    }
    case OP_FADE_MODEL: {
        const int which = int(op.a % 6);
        const int time = PickTime(op.b);
        const bool flag = op.d % 2 != 0;
        if (which >= 4) {
            // A hierarchy: the world's models or any frame.
            uint8_t *model = op.c % 3 ? FindByName(op.c % 2 ? "model1" : "model2") : PickFrame(op.c);
            const auto before = FadeRecords(which == 5);
            const size_t logFrom = g_log[0].size();
            struct S_Settle {
                bool in;
                const std::vector<std::pair<uint8_t *, uint8_t *>> &before;
                size_t from;
                ~S_Settle() { SettleDropped(in, before, from); }
            } settle{which == 5, before, logFrom};
            if (o)
                OriginalAt<void(OT *)(void *, void *, int, uint32_t)>(which == 4 ? O_FADE_IN_MODEL : O_FADE_OUT_HIERARCHY)(
                    ge, model, time, flag);
            else if (which == 4)
                pe->FadeInModel(AsFrame(model), time, flag);
            else
                pe->FadeOutHierarchy(AsFrame(model), time, flag);
            return std::string(which == 4 ? "FadeInModel " : "FadeOutHierarchy ") + NameOf(Ptr(model)) +
                   F(" %d %d", time, int(flag));
        }
        const bool in = which >= 2;
        uint8_t *model = PickVisual(op.c);
        const auto before = FadeRecords(!in);
        const size_t logFrom = g_log[0].size();
        if (o)
            OriginalAt<void(OT *)(void *, void *, int, uint32_t)>(in ? O_FADE_IN : O_FADE_OUT_MODEL)(ge, model, time, flag);
        else if (in)
            pe->FadeIn(AsFrame(model), time, flag);
        else
            pe->FadeOutModel(AsFrame(model), time, flag);
        SettleDropped(!in, before, logFrom);
        return std::string(in ? "FadeIn " : "FadeOutModel ") + NameOf(Ptr(model)) + F(" %d %d", time, int(flag));
    }
    case OP_FADE_HUMAN: {
        if (W().humans.empty())
            return "FadeHuman (no human)";
        uint8_t *human = Human(int(op.a % W().humans.size()));
        static const int times[] = {0, 1, 100, 500, 1000, 3000, 16};
        const int time = times[op.b % 7];
        const bool in = op.c % 2 != 0;
        if (o)
            OriginalAt<void(OT *)(void *, void *, int, uint32_t)>(O_FADE_HUMAN)(ge, human, time, in);
        else
            pe->FadeHuman(reinterpret_cast<C_Human *>(human), time, in);
        return "FadeHuman " + NameOf(Ptr(human)) + F(" %d %d", time, int(in));
    }
    case OP_SCREEN: {
        static const float colors[][3] = {{0.0f, 0.0f, 0.0f}, {1.0f, 1.0f, 1.0f}, {0.5f, 0.25f, 0.75f},
                                          {0.998f, 0.002f, 0.5019608f}, {1.2f, -0.1f, 0.3f}};
        const float *color = op.c % 6 == 5 ? nullptr : colors[op.c % 6];
        alignas(16) float color4[4] = {0.0f, 0.0f, 0.0f, 0.0f};
        if (color)
            std::memcpy(color4, color, 12);
        const S_vector *cv = color ? reinterpret_cast<const S_vector *>(color4) : nullptr;
        switch (op.a % 4) {
        case 0: {
            static const float levels[] = {0.0f, 1.0f, 0.5f, 0.25f, 0.998f, 0.0019608f, 0.5019608f, 1.5f};
            const float level = levels[op.b % 8];
            if (o)
                OriginalAt<void(OT *)(void *, float, const void *)>(O_SET_FADE_LEVEL)(ge, level, cv);
            else
                pe->SetFadeLevel(level, cv);
            return F("SetFadeLevel %08x color %d", FW(level), int(op.c % 6));
        }
        case 1: {
            static const int times[] = {0, 1, 500, 1000, 3000, 250};
            const int time = times[op.b % 6], direction = int(op.d % 3);
            if (o)
                OriginalAt<void(OT *)(void *, int, int, const void *)>(O_FADE)(ge, time, direction, cv);
            else
                pe->Fade(time, direction, cv);
            return F("Fade %d %d color %d", time, direction, int(op.c % 6));
        }
        default:
            if (o)
                OriginalAt<T_Void>(O_RENDER_FADE)(ge);
            else
                pe->RenderFade();
            return "RenderFade";
        }
    }
    case OP_MISC: {
        switch (op.a % 9) {
        case 0: {
            const bool on = op.b % 2 != 0;
            if (o)
                OriginalAt<T_Bool>(O_SET_WEATHER_ON)(ge, on);
            else
                pe->SetWeatherOn(on);
            return F("SetWeatherOn %d", int(on));
        }
        case 1: {
            const int material = int(op.b % 40) - 2;
            float cover;
            if (o)
                cover = OriginalAt<float(OT *)(void *, int)>(O_GET_GROUND_COVER)(ge, material);
            else
                cover = pe->GetGroundCover(material);
            return F("GetGroundCover %d -> %08x", material, FW(cover));
        }
        case 2: {
            static const float scales[] = {1.0f, 0.5f, 0.1f, 2.0f, 0.0f, 0.25f};
            static const float accelerations[] = {1.0f, -1.0f, 0.5f, 10.0f, 0.0f, -0.25f, 1000.0f};
            const float scale = scales[op.b % 6], acceleration = accelerations[op.c % 7];
            if (o)
                OriginalAt<void(OT *)(void *, float, float)>(O_SET_TIME_SCALE)(ge, scale, acceleration);
            else
                pe->SetTimeScale(scale, acceleration);
            return F("SetTimeScale %08x %08x", FW(scale), FW(acceleration));
        }
        case 3: {
            float scale;
            if (o)
                scale = OriginalAt<float(OT *)(void *)>(O_GET_TIME_SCALE)(ge);
            else
                scale = pe->GetTimeScale();
            return F("GetTimeScale -> %08x", FW(scale));
        }
        case 4:
            if (o)
                OriginalAt<T_Void>(O_RENDER_VOLUMETRICS)(ge);
            else
                pe->RenderVolumetrics();
            return "RenderVolumetrics";
        case 5: {
            const bool on = op.b % 2 != 0;
            if (o)
                OriginalAt<T_Bool>(O_SET_CLOUDS_ON)(ge, on);
            else
                pe->SetCloudsOn(on);
            return F("SetCloudsOn %d", int(on));
        }
        case 6: {
            const bool on = op.b % 2 != 0;
            if (o)
                OriginalAt<T_Bool>(O_SET_LENS_FLARE_ON)(ge, on);
            else
                pe->SetLensFlareOn(on);
            return F("SetLensFlareOn %d", int(on));
        }
        case 7: {
            alignas(16) uint8_t params[0x34];
            S_Rng r(op.b);
            for (uint8_t &x : params)
                x = uint8_t(r.Next());
            if (o)
                OriginalAt<void(OT *)(void *, const void *)>(O_SET_SHADOW_PARAMS)(ge, params);
            else
                pe->SetShadowParams(reinterpret_cast<const S_ShadowParams *>(params));
            return "SetShadowParams " + GeWords(params, 0x34 / 4);
        }
        default: {
            uint32_t p;
            if (o)
                p = OriginalAt<uint32_t(OT *)(void *)>(O_GET_SHADOW_PARAMS)(ge);
            else
                p = Ptr(pe->GetShadowParams());
            return "GetShadowParams -> " + NameOf(p);
        }
        }
    }
    case OP_CAMERA_ANIMATION: {
        static const char *const files[] = {"anim\\cam01.i3d", "", "cutscene.5ds", "a.b.c", "CAM02"};
        const char *file = files[op.b % 5];
        // (Any frame but the primary sector and its parents: linked under it, a cycle.)
        uint8_t *camera = op.a % 4 ? FindByName(op.a % 2 ? "cam1" : "cam2") : PickFrame(op.a / 4);
        for (I3D_frame *p = AsFrame(Primary()); p; p = p->m_parent)
            if (reinterpret_cast<uint8_t *>(p) == camera)
                camera = FindByName("cam1");
        if (o)
            OriginalAt<void(OT *)(void *, void *, const char *)>(O_SET_CAMERA_ANIMATION)(ge, camera, file);
        else
            pe->SetCameraAnimation(AsFrame(camera), file);
        // (The models made: named for the logs.)
        for (uint8_t *r : CameraAnimations())
            if (!g_names[g_side].count(At<uint32_t>(r, 0)) || NameOf(At<uint32_t>(r, 0)).compare(0, 9, "frame new") == 0)
                Name(At<uint8_t *>(r, 0), F("animation model %d", W().created));
        return "SetCameraAnimation " + NameOf(Ptr(camera)) + " \"" + file + "\"";
    }
    case OP_POKE: {
        switch (op.a % 12) {
        case 0: {
            static const int times[] = {0, 2499, 2999, 3000, 3001, 3500, 3999, 4000, 5000};
            GeInt("time") = times[op.b % 9];
            return F("time %d", times[op.b % 9]);
        }
        case 1: {
            static const float levels[] = {-1000.0f, -1.0f, 0.0f, 0.25f, 0.5f, 1.0f, 1.5f, 0.999f};
            static const float rates[] = {0.5f, 1.0f, 1000.0f, FLT_MAX, 3.0f};
            GeFloat("fadeLevel") = levels[op.b % 8];
            GeFloat("fadeTarget") = op.c % 3 == 0 ? 0.5f : float(op.c % 2);
            GeFloat("fadeRate") = rates[op.d % 5];
            return F("fade %d %d %d", int(op.b % 8), int(op.c % 3 == 0 ? 2 : op.c % 2), int(op.d % 5));
        }
        case 2: {
            static const float scales[] = {1.0f, 0.5f, 0.0f, 2.0f, 0.999f};
            GeFloat("timeScale") = scales[op.b % 5];
            GeFloat("timeScaleTarget") = scales[op.c % 5];
            GeFloat("timeScaleRate") = float(op.d % 4) * 0.5f;
            return F("time scale %d %d %d", int(op.b % 5), int(op.c % 5), int(op.d % 4));
        }
        case 3: {
            static const int times[] = {-1, 0, 1, 50, 200, 16};
            GeInt("lightningTime") = times[op.b % 6];
            return F("lightningTime %d", times[op.b % 6]);
        }
        case 4: {
            static const int rates[] = {0, 1, 9, 10, 200, 1000, 15};
            static const float areas[] = {0.0f, 1.0f, 8.0f, 50.0f};
            GeInt("rainRate") = rates[op.b % 7];
            GeFloat("rainArea") = areas[op.c % 4];
            return F("rain %d %d", rates[op.b % 7], int(op.c % 4));
        }
        case 5: {
            static const int times[] = {0, 99, 100, 250, 1000};
            RainTime() = times[op.b % 5];
            RainTeamSteps() = 1 + int(op.c % 3);
            return F("rain time %d steps %d", times[op.b % 5], 1 + int(op.c % 3));
        }
        case 6: {
            uint8_t *w = WaterCamera();
            const int k = int(op.b % 5);
            static const uint32_t offsets[] = {0x00, 0x01, 0x02, 0x9C, 0x9D};
            w[offsets[k]] = uint8_t(op.c % 2);
            return F("water camera byte %02x %d", offsets[k], int(op.c % 2));
        }
        case 7: {
            static const float levels[] = {0.0f, 1.0f, -1.0f, 100.0f, -100.0f};
            WaterLevel() = levels[op.b % 5];
            return F("water level %d", int(op.b % 5));
        }
        case 8:
            GeByte("started") = uint8_t(op.b % 2);
            return F("started %d", int(op.b % 2));
        case 9: {
            static const float powers[] = {0.0f, 0.5f, 1.0f, 2.0f, 0.6f};
            GeFloat("lightningPower") = powers[op.b % 5];
            GeByte("lightningStop") = uint8_t(op.c % 4 == 0);
            return F("lightning power %d stop %d", int(op.b % 5), int(op.c % 4 == 0));
        }
        case 10:
            GeFloat("fadeR") = float(op.b % 5) * 0.25f;
            GeFloat("fadeG") = float(op.c % 5) * 0.25f;
            GeFloat("fadeB") = float(op.d % 5) * 0.25f;
            return F("fade color %d %d %d", int(op.b % 5), int(op.c % 5), int(op.d % 5));
        default:
            GeByte("rain") = uint8_t(op.b % 2);
            return F("rain %d", int(op.b % 2));
        }
    }
    default: {
        switch (op.a % 7) {
        case 0: {
            // The camera moved up or down (its frame's place).
            I3D_frame *camera = AsFrame(Camera());
            const float dy = float(int(op.b % 9) - 4) * 1.5f;
            camera->m_localMatrix.m[3][1] += dy;
            std::function<void(I3D_frame *)> stale = [&](I3D_frame *x) {
                x->m_frameFlags &= ~uint32_t(FRMFLAGS_SETPOS_CLEAR);
                for (I3D_frame *ch = x->m_firstChild; ch; ch = ch->m_nextSibling)
                    stale(ch);
            };
            stale(camera);
            return F("camera moved %d", int(op.b % 9) - 4);
        }
        case 1: {
            uint8_t *camera = FindByName(op.b % 2 ? "cam1" : "cam2");
            Ref<uint8_t *>(Scene(), 0x15C) = camera;
            return "camera " + NameOf(Ptr(camera));
        }
        case 2: {
            static const int states[] = {1, 1, 5, 6, 0, 2, 3};
            const int state = states[op.b % 7];
            if (o)
                Ref<int>(g_origGame, 4) = state;
            else
                reinterpret_cast<C_game *>(g_portGameBuf)->m_state = state;
            return F("game state %d", state);
        }
        case 3: {
            const bool paused = op.b % 2 != 0;
            if (o)
                g_origGame[0x64] = paused;
            else
                reinterpret_cast<C_game *>(g_portGameBuf)->m_paused = paused;
            return F("paused %d", int(paused));
        }
        case 4: {
            static const uint32_t roles[] = {GAME_ROLE_LOCAL, GAME_ROLE_SERVER, GAME_ROLE_SERVER | GAME_ROLE_CLIENT,
                                             GAME_ROLE_CLIENT};
            SetRole(roles[op.b % 4]);
            return F("role %u", roles[op.b % 4]);
        }
        case 5:
            GW().activePlayer = W().humans.empty() || op.b % 5 == 0 ? -1 : int(op.c % W().humans.size());
            return F("active player %d", GW().activePlayer);
        default: {
            // The active player in a submarine (its vehicle's type) or out of it.
            if (GW().activePlayer < 0)
                return "submarine (no player)";
            uint8_t *human = Human(GW().activePlayer);
            uint8_t *vehicle = o ? At<uint8_t *>(human, 0x160)
                                 : reinterpret_cast<uint8_t *>(reinterpret_cast<C_Human *>(human)->m_vehicle);
            if (!vehicle)
                return "submarine (no vehicle)";
            const int type = op.b % 2 ? ACTOR_SUBMARINE : ACTOR_CAR;
            if (o)
                Ref<int>(vehicle, 0x18) = type;
            else
                reinterpret_cast<C_Actor *>(vehicle)->m_type = E_ActorType(type);
            return F("vehicle type %d", type);
        }
        }
    }
    }
}

int g_geShow;
void RunGeCase(const S_GeCase &c)
{
    g_caseStart = GetTickCount();
    ++g_geCases;
    g_holdFrees = true;
    g_current = F("case %d", g_geCases);
    const uint32_t worldSeed = U32(), fakeBase = U32(), randSeed = U32();
    std::string fileText;
    const std::string file = WaterCameraFile(c.seed, fileText);
    const std::string key = Lower(std::string("missions\\") + MISSION + "\\watercam.set");
    if (file == "none")
        g_overrides.erase(key);
    else
        g_overrides[key] = file;
    S_Result r;
    for (int side = 1; side >= 0; --side) {
        g_side = side;
        FreeWorld(side);
        BuildWorld(side, worldSeed);
        BuildGeWorld(c);
        SetStartState(c);
        // The game mostly running, not paused.
        static const int states[] = {1, 1, 1, 5, 6, 0};
        const int state = states[worldSeed % 6];
        const bool paused = (worldSeed >> 8) % 6 == 0;
        if (side) {
            Ref<int>(g_origGame, 4) = state;
            g_origGame[0x64] = paused;
        } else {
            reinterpret_cast<C_game *>(g_portGameBuf)->m_state = state;
            reinterpret_cast<C_game *>(g_portGameBuf)->m_paused = paused;
        }
        g_fakeBase = fakeBase;
        g_fakeCount = 0;
        std::srand(randSeed);
        g_log[side].clear();
        std::vector<std::string> &out = side ? r.orig : r.port;
        g_case = SIDE_NAMES[side];
        out.push_back(fileText);
        GeState(out);
        static const int trace = std::getenv("HD2_GE_TRACE") ? std::atoi(std::getenv("HD2_GE_TRACE")) : -1;
        for (size_t i = 0; i < c.ops.size(); ++i) {
            ++g_opCounts[c.ops[i].kind];
            if (trace == g_geCases)
                std::printf("trace %s op %d kind %s a %u b %u c %u d %u\n", SIDE_NAMES[side], int(i),
                            OP_KIND_NAMES[c.ops[i].kind], c.ops[i].a, c.ops[i].b, c.ops[i].c, c.ops[i].d);
            out.push_back(RunGeOp(c.ops[i]));
            for (const std::string &s : g_log[side])
                out.push_back("  call " + s);
            g_log[side].clear();
            GeState(out);
        }
        // The end: Reset (the lists emptied, the camera animations' cameras back).
        if (side)
            OriginalAt<T_Void>(O_GE_RESET)(g_origGe);
        else
            g_portGe->Reset();
        out.push_back("Reset");
        for (const std::string &s : g_log[side])
            out.push_back("  call " + s);
        g_log[side].clear();
        GeState(out);
        g_case = "";
    }
    static const int only = std::getenv("HD2_GE_ONLY") ? std::atoi(std::getenv("HD2_GE_ONLY")) : 0;
    if (g_geShow && (!only || only == g_geCases)) {
        std::printf("%s\n", g_current.c_str());
        for (const std::string &s : r.port)
            std::printf("  %s\n", s.c_str());
        if (g_geShow == 2)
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

uint32_t CallIndex(const char *prefix)
{
    for (int i = 0; i < NCALLS; ++i)
        if (std::strncmp(CALLS[i].name, prefix, std::strlen(prefix)) == 0)
            return uint32_t(i);
    std::printf("ge_diff: no call %s\n", prefix);
    std::exit(2);
}

void SetUpGe()
{
    SetUpCmd();
    SetUpGeAnswers();
    const struct {
        uint32_t at;
        const void *to;
    } redirects[] = {
        {0x007e52d8, reinterpret_cast<const void *>(&O_dbgPrintf)},
        {0x007e562e, reinterpret_cast<const void *>(&O_Atexit)},
        {0x007e53aa, reinterpret_cast<const void *>(&O_dtaOpenWrite)},
        {0x007e5398, reinterpret_cast<const void *>(&O_dtaSeek)},
        {0x007e5392, reinterpret_cast<const void *>(&O_dtaWrite)},
        {0x007e53c2, reinterpret_cast<const void *>(&O_AlignedMalloc)},
        {0x007e559c, reinterpret_cast<const void *>(&O_AlignedFree)},
    };
    for (const auto &x : redirects)
        RedirectOriginal(x.at, x.to);
    // (The original calls IsGameCamera directly on its camera module, not through the vtable.)
    RedirectOriginal(O_IS_GAME_CAMERA, Thunk(CallIndex("C_CameraModule::IsGameCamera")));
    // The original's module, built by its constructor (its C_Module part registers it among the original's modules).
    g_origGe = static_cast<uint8_t *>(_aligned_malloc(0x320, 16));
    std::memset(g_origGe, 0, 0x320);
    g_side = 1;
    OriginalAt<void *(OT *)(void *, int, const char *)>(O_GE_CTOR)(g_origGe, MODULE_GEFFECTS, "GEffects");
    // The constructors set the decorators' global (0x0089bbb0) to their module's decorators.
    ++checks;
    if (*OriginalAt<uint8_t **>(0x0089bbb0) != g_origGe + 0x20 ||
        reinterpret_cast<uint8_t *>(g_decorators) != reinterpret_cast<uint8_t *>(&g_portGe->m_decorators)) {
        ++failures;
        std::printf("FAIL the decorators' global: original %p (module + 0x20 = %p), port %p (module's %p)\n",
                    static_cast<void *>(*OriginalAt<uint8_t **>(0x0089bbb0)), static_cast<void *>(g_origGe + 0x20),
                    static_cast<void *>(g_decorators), static_cast<void *>(&g_portGe->m_decorators));
    }
    g_log[0].clear();
    g_log[1].clear();
}

}  // namespace H

int main()
{
    using namespace H;
    std::puts("ge_diff: main");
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
        std::printf("ge_diff: no original executable (HD2_ORIGINAL_EXE): nothing to compare with\n");
        return 1;
    }
    _controlfp(0x00020000u, 0x00030000u);                       // _PC_24, _MCW_PC: the game's precision
    if (const char *s = std::getenv("HD2_GE_SEED"))
        g_seed = uint32_t(std::strtoul(s, nullptr, 10)) | 1;
    if (const char *s = std::getenv("HD2_GE_SHOW"))
        g_geShow = std::atoi(s) ? std::atoi(s) : 1;
    int cases = std::getenv("HD2_GE_QUICK") ? 300 : 1500;
    if (const char *s = std::getenv("HD2_GE_CASES"))
        cases = std::atoi(s);
    new (&reinterpret_cast<C_game *>(g_portGameBuf)->m_missionName) C_str();
    SetUp();
    SetUpGe();
    SetMission(MISSION);
    CreateThread(nullptr, 0, Watchdog, nullptr, 0, nullptr);
    for (int n = 0; n < cases; ++n)
        RunGeCase(RandomGeCase());
    std::string ops;
    for (int i = 0; i < OP_KINDS; ++i)
        ops += F("%s%s %d", i ? ", " : "", OP_KIND_NAMES[i], g_opCounts[i]);
    std::printf("ge_diff: %d cases (%s), heads under water %d, rain on water %d, on ground %d, missed %d, camera frames "
                "%d, models without animation %d, %d calls logged, %d skipped (overruns), %d checks, %d failures\n",
                g_geCases, ops.c_str(), g_geCalls[A_HEAD_WATER], g_geCalls[A_RAIN_WATER], g_geCalls[A_RAIN_GROUND],
                g_geCalls[A_RAIN_MISS], g_geCalls[A_CAM_FRAME], g_geCalls[A_NO_ANIM], g_calls[0], g_overruns, checks,
                failures);
    return failures != 0;
}
