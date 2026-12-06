// GEffects: the graphic effects module (game/geffects.cpp, the original's 0x00484f60..0x00489c60) against the original
// executable's, in two parts (HD2_GE_PART). Part 1: the mission's life cycle, Update, the lightning, the fades of
// visuals, humans and the screen, the underwater view, the rain, the time scale, the camera animations and the small
// slots. Part 2: CreateShadow, GetShadow, the shadow parameters, SwitchFaceTexture, DressUniform and ShatterGlass.
// cmd_diff.cpp's world, fakes and call logger are included (CMD_DIFF_NO_MAIN); the module's calls go through
// ge_calls.s / ge_calls.inc (gen_cmd_calls.py ge): the decorators', volumetrics', mesh player's, birds' and clouds'
// (each tested on its own), the team's, the camera module's, the particles' CreateAt, RayTestPastBorders, the item
// definitions', the physics module's, and the engine's (frames, models, shadows, meshes, levels, face groups,
// materials, textures, lights, cameras, sounds, the scene, the driver, IGraph) are logged on both sides. The model and
// shadow caches are each side's own (the original's constructed in its globals by its constructors, both given the
// data directories and cleared after each case; the original inlines their Open). The original's module is a block
// of the test's built by its constructor (0x004860b0; its vtable the original's, so its own virtual calls run its
// code); the port's is g_geffectsModule. RandomFloat is the original's on both sides; the LS3DF math is LS3DF.dll's on
// both sides.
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
// Part 2's cases build that world with the humans' frames made models, each model given a file (models\ and other
// folders, dotted names, none), its parts (object visuals of single meshes or morphs, with or without the object
// parameters, levels of face groups whose materials have face textures, other textures or none; target frames;
// frames of items held), animation stages (active or not) and now and then a shadow already (its own or another
// model's); one to three glass visuals (one level, one face group of one to three faces); item definitions (uniforms,
// a rifle, an id with none); a physics module. The model files' loads fail now and then (not found, a bad version),
// as do the shadows'. Then a random sequence of CreateShadow (each game role), GetShadow, SetShadowParams,
// SwitchFaceTexture (models, other frames, none; texture names with and without the mark), DressUniform (each item
// id, the active player or not), ShatterGlass (shard areas from 0.1 to 1e9), the world changed (the role, the active
// player, an extra shadow, a model's file). Compared after each step: part 1's state and every call, plus the
// materials, face groups, textures and animation stages.
//
// Not given (the original's weaknesses): a frame named "MP_Lightning" that is not a light (the original flickers it as
// one), a camera animation's model without any child (the original reads the null camera frame), watercam.set's
// version chunk shorter than 4 bytes (the original's version is the name's bytes), negative rain rates (both loop
// about 2^32 times), a camera animation on the primary sector or one of its parents (the camera is linked under the
// primary sector: a cycle, LS3DF recursing until the stack overflows), a model's target whose name, searched in the
// model, finds another kind of frame first (DressUniform adds the target's frames to it as to a target). Left out: the fade records the original's
// FadeOutModel and FadeIn drop from the other list without freeing them or giving back their reference (the port
// frees both): the original's freed by the test, the reference given back silently, the port's Release of it left
// out of its log.
//
// MinGW; build_ge.bat; runs ge_diff.exe for each part ("ge_diff: ... N checks, 0 failures"). Env: HD2_GE_PART (1 or
// 2; unset: 1), HD2_GE_CASES (default 1,500;
// HD2_GE_QUICK: 300), HD2_GE_SEED, HD2_GE_SHOW (1: the port's lines; 2: both), HD2_GE_ONLY (the case shown),
// HD2_GE_TRACE (a case's operations as they start).
#define HARNESS_NAME "ge_diff"
#define CMD_CALLS_INC "ge_calls.inc"
#define CMD_DIFF_NO_MAIN
#include "cmd_diff.cpp"

#include <algorithm>
#include <cfloat>
#include <deque>
#include <functional>
#include <map>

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
enum { A_UNDER_WATER, A_HEAD_WATER, A_RAIN_WATER, A_RAIN_GROUND, A_RAIN_MISS, A_CAM_FRAME, A_NO_ANIM, A_ENUMS };

// LS3DF's type bits of EnumFrames' masks.
uint32_t EnumTypeBit(int type)
{
    switch (type) {
    case FRAME_VISUAL: return 0x1;
    case FRAME_LIGHT: return 0x2;
    case FRAME_CAMERA: return 0x4;
    case FRAME_SOUND: return 0x8;
    case FRAME_SECTOR: return 0x10;
    case FRAME_DUMMY: return 0x20;
    case FRAME_TARGET: return 0x40;
    case FRAME_USER: return 0x100;
    case FRAME_MODEL: return 0x80;
    case FRAME_JOINT: return 0x400;
    case FRAME_VOLUME: return 0x200;
    case FRAME_AREA: return 0x1000;
    case FRAME_SHADOW: return 0x2000;
    default: return 0;
    }
}

void SetUpGeAnswers()
{
    // EnumFrames as LS3DF's: the children first to last, depth first; 2 ends it, 1 skips the frame's children.
    g_answers["I3D_frame::EnumFrames"] = [](const std::vector<uint32_t> &a) {
        using T_Proc = uint32_t(__stdcall *)(void *, void *);
        const T_Proc proc = reinterpret_cast<T_Proc>(a[1]);
        void *context = reinterpret_cast<void *>(a[2]);
        const uint32_t flags = a[3];
        const char *mask = reinterpret_cast<const char *>(a[4]);
        ++g_geCalls[A_ENUMS];
        std::function<bool(I3D_frame *)> visit = [&](I3D_frame *f) {
            bool match = (flags & 0xFFFF) == 0xFFFF || (flags & EnumTypeBit(f->m_type));
            if (match && mask)
                match = f->m_name && Glob(mask, f->m_name + f->m_nameOffset);
            if (match) {
                const uint32_t r = proc(f, context);
                if (r == 2)
                    return false;
                if (r == 1)
                    return true;
            }
            for (I3D_frame *c = f->m_firstChild; c;) {
                I3D_frame *next = c->m_nextSibling;
                if (!visit(c))
                    return false;
                c = next;
            }
            return true;
        };
        for (I3D_frame *c = reinterpret_cast<I3D_frame *>(a[0])->m_firstChild; c;) {
            I3D_frame *next = c->m_nextSibling;
            if (!visit(c))
                break;
            c = next;
        }
        return 0u;
    };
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
    // The models the cache opens (its own, both sides'): always a child or more (the camera frame "*cam*" among them
    // now and then); one in 8 not found.
    g_answers["I3D_model::Open"] = [](const std::vector<uint32_t> &a) {
        uint8_t *model = reinterpret_cast<uint8_t *>(a[0]);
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
    case FRAME_SHADOW: s += F(" range %08x owner ", At<uint32_t>(b, 0x1FC)) + NameOf(Ptr(f->m_ownerModel)); break;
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

// The model and shadow caches (both sides' own: the original's DressUniform and CreateShadow inline theirs). Built
// once; emptied at each side's end while the world's frames live (the entries released, the spare forgotten), the
// calls not logged.
constexpr uint32_t O_MODEL_CACHE = 0x008aeda0, O_SHADOW_CACHE = 0x008aecec;
void SetUpCaches()
{
    if (*OriginalAt<uint32_t *>(0x0098bcc0) != 2) {
        InitializeCriticalSection(OriginalAt<CRITICAL_SECTION *>(0x0098bca8));
        *OriginalAt<uint32_t *>(0x0098bcc0) = 2;
    }
    OriginalAt<void (*)()>(0x006d5030)();               // (the model cache's constructor)
    OriginalAt<void (*)()>(0x006d59c0)();               // (the shadow cache's)
    using T_AddDir = void(OT *)(void *, const char *);
    for (uint32_t cache : {O_MODEL_CACHE, O_SHADOW_CACHE}) {
        *OriginalAt<uint32_t *>(cache + 0x34) = 256;
        uint8_t *buf = static_cast<uint8_t *>(O_New(8 * 256));
        *OriginalAt<uint8_t **>(cache + 0x18) = buf;
        *OriginalAt<uint8_t **>(cache + 0x1C) = buf;
        *OriginalAt<uint8_t **>(cache + 0x20) = buf + 8 * 256;
        reinterpret_cast<T_AddDir>((*OriginalAt<void ***>(cache))[0x18 / 4])(OriginalAt<void *>(cache),
                                                                            cache == O_MODEL_CACHE ? "models\\" : "shadows\\");
    }
    g_modelCache.SetMaxEntries(256);
    g_shadowCache.SetMaxEntries(256);
    g_modelCache.AddDir("models\\");
    g_shadowCache.AddDir("shadows\\");
}
void ClearCaches()
{
    const char *was = g_case;
    g_case = "";
    if (g_side) {
        OriginalAt<T_Void>(0x006d77e0)(OriginalAt<void *>(O_MODEL_CACHE));
        OriginalAt<T_Void>(0x006d6dd0)(OriginalAt<void *>(O_SHADOW_CACHE));
        *OriginalAt<uint32_t *>(O_MODEL_CACHE + 0x38) = 0;
        *OriginalAt<uint32_t *>(O_SHADOW_CACHE + 0x38) = 0;
    } else {
        g_modelCache.Clear();
        g_shadowCache.Clear();
        g_modelCache.m_spare = nullptr;
        g_shadowCache.m_spare = nullptr;
    }
    g_log[g_side].clear();
    g_case = was;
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
        ClearCaches();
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

// ==== Part 2 (HD2_GE_PART=2): the shadows, the face textures, the uniforms, the shattered glass ====
int g_gePart = 1;
constexpr uint32_t O_GET_SHADOW = 0x00489470, O_CREATE_SHADOW = 0x004894e0, O_SWITCH_FACE_TEXTURE = 0x0048a5c0,
                   O_DRESS_UNIFORM = 0x0048a780, O_SHATTER_GLASS = 0x00485ba0, O_ITEM_DEFS = 0x0098b030,
                   O_NO_PHYSICS_OBJECT = 0x00832cdc;
// The test's own words in the engine's objects (past what the code reads): a face group's indices, a level's face
// groups and vertices, a mesh's levels.
constexpr uint32_t P_GROUP_FACES = 0x40, P_LEVEL_GROUPS = 0x80, P_LEVEL_VERTICES = 0x84, P_MESH_LEVELS = 0x60;
constexpr int ITEM_TABLE = 500;
uint8_t *g_portDefs[ITEM_TABLE];
// An item definition: the bigger of the port's class and the original's, its behaviour the test's word at the end.
constexpr size_t DEF_BYTES = (sizeof(C_ItemDef) > 0x100 ? sizeof(C_ItemDef) : 0x100) + 0x40;
constexpr uint32_t DEF_BEHAVIOUR = uint32_t(DEF_BYTES) - 0x20;

struct S_Stage {
    uint32_t anim = 0, weight = 0;
    bool active = false;
    int time = 0, flags = 0;
};
struct S_Ge2World {
    std::deque<std::string> texts;
    std::vector<uint8_t *> materials, groups, textures, models, glasses;
    std::map<std::pair<uint32_t, int>, S_Stage> stages;
    uint8_t *physics = nullptr;
    int made = 0, shards = 0, objects = 0;
};
S_Ge2World g_ge2[2];
S_Ge2World &G2() { return g_ge2[g_side]; }
const char *G2Text(const std::string &s)
{
    G2().texts.push_back(s);
    return G2().texts.back().c_str();
}
int g_ge2Counts[16];
enum { C_SHADOWS, C_SHADOWS_FOUND, C_FACES, C_DRESSED, C_SHARDS, C_PHYSICS };

uint8_t *NewEngine(const char *cls, size_t size, const std::string &name)
{
    uint8_t *b = Block(size);
    *reinterpret_cast<void ***>(b) = EngineVtable(cls);
    Name(b, name);
    return b;
}
uint8_t *NewTexture(const char *file, const std::string &name)
{
    uint8_t *t = NewEngine("I3D_texture", 0x40, name);
    Ref<int>(t, 0x14) = 1;
    Ref<const char *>(t, 0x18) = file ? G2Text(file) : nullptr;
    G2().textures.push_back(t);
    return t;
}
uint8_t *NewMaterial(uint8_t *texture, bool pending, const std::string &name)
{
    uint8_t *m = NewEngine("I3D_material", 0x60, name);
    Ref<int>(m, 4) = 1;
    Ref<uint32_t>(m, 8) = pending ? I3DMATERIAL_TEXTURE_PENDING_BIT : 0u;
    Ref<uint8_t *>(m, 0xC) = texture;
    G2().materials.push_back(m);
    return m;
}
uint8_t *NewGroup(uint8_t *material, const std::string &name)
{
    uint8_t *g = NewEngine("I3D_face_group", 0x60, name);
    Ref<uint8_t *>(g, 4) = material;
    G2().groups.push_back(g);
    return g;
}
uint16_t *SetFaces(uint8_t *group, int n)
{
    uint8_t *f = Block(size_t(6 * (n > 0 ? n : 0) + 8));
    Ref<uint8_t *>(group, P_GROUP_FACES) = f;
    Ref<int>(group, 8) = n;
    return reinterpret_cast<uint16_t *>(f);
}
uint8_t *NewLevel(const std::string &name)
{
    uint8_t *l = NewEngine("I3D_mesh_level", 0xC0, name);
    Ref<uint8_t *>(l, P_LEVEL_GROUPS) = Block(4 * 16);
    return l;
}
void AddGroup(uint8_t *level, uint8_t *group, bool front)
{
    uint8_t **array = Ref<uint8_t **>(level, P_LEVEL_GROUPS);
    int &n = Ref<int>(level, 0x58);
    if (n >= 16)
        return;
    if (front) {
        for (int i = n; i > 0; --i)
            array[i] = array[i - 1];
        array[0] = group;
    } else {
        array[n] = group;
    }
    ++n;
    Ref<uint8_t *>(level, 0x5C) = array[0];
}
uint8_t *NewMesh(const std::string &name)
{
    uint8_t *m = NewEngine("I3D_mesh", 0x80, name);
    Ref<uint8_t *>(m, P_MESH_LEVELS) = Block(4 * 8);
    return m;
}

// The face textures' names (the mark "e_f0" in some, in capitals in some; a name without its extension).
const char *const FACE_FILES[] = {"mike_e_f02.bmp", "NEW_E_F01.BMP", "face_e_f03", "x.y_e_f05.dds", "body.bmp",
                                  "e_f1.bmp", "uniform_us.bmp", nullptr, "e_f0"};
// A mesh: its levels (none now and then), their face groups (a material with a texture of FACE_FILES mostly; none
// now and then), their vertices (small, some alike: triangles on a line or a point) and faces.
uint8_t *MakeMesh(S_Rng &r, const std::string &name, int levels, int groups, int faces)
{
    uint8_t *mesh = NewMesh("mesh of " + name);
    for (int l = 0; l < levels; ++l) {
        uint8_t *level = NewLevel(F("level %d of ", l) + name);
        const int vertices = r.I(3, 6);
        Ref<int>(level, 0x54) = vertices;
        float *v = reinterpret_cast<float *>(Block(size_t(0x20 * vertices + 0x20)));
        Ref<float *>(level, P_LEVEL_VERTICES) = v;
        for (int i = 0; i < vertices; ++i) {
            float *x = v + 8 * i;
            if (i > 0 && r.P(0.15)) {
                std::memcpy(x, v + 8 * r.I(0, i - 1), 0x20);
                continue;
            }
            for (int k = 0; k < 3; ++k)
                x[k] = float(r.I(-8, 8)) * (r.P(0.2) ? 0.0625f : 0.25f);
            if (r.P(0.15))                                  // (on a line with the last two)
                if (i >= 2)
                    for (int k = 0; k < 3; ++k)
                        x[k] = v[8 * (i - 1) + k] * 2.0f - v[8 * (i - 2) + k];
            for (int k = 3; k < 8; ++k)
                x[k] = float(r.I(0, 16)) * 0.0625f;
        }
        const int n = groups >= 0 ? groups : r.I(0, 4);
        for (int g = 0; g < n; ++g) {
            uint8_t *material = nullptr;
            if (!r.P(0.1)) {
                const char *file = FACE_FILES[r.I(0, 8)];
                uint8_t *texture = r.P(0.1) ? nullptr : NewTexture(file, F("texture %s of ", file ? file : "(none)") + name);
                material = NewMaterial(texture, r.P(0.2), F("material %d.%d of ", l, g) + name);
            }
            uint8_t *group = NewGroup(material, F("face group %d.%d of ", l, g) + name);
            const int count = faces >= 0 ? faces : r.I(1, 3);
            uint16_t *idx = SetFaces(group, count);
            for (int i = 0; i < 3 * count; ++i)
                idx[i] = uint16_t(r.I(0, vertices - 1));
            AddGroup(level, group, false);
        }
        Ref<uint8_t **>(mesh, P_MESH_LEVELS)[l] = level;
    }
    Ref<uint32_t>(mesh, 0x44) = uint32_t(levels);
    return mesh;
}
// A visual under `parent` owned by `owner`: skinned mostly, with the object parameters mostly, a mesh mostly.
uint8_t *MeshVisual(uint8_t *parent, uint8_t *owner, S_Rng &r, const std::string &name)
{
    uint8_t *v = Child(parent, FRAME_VISUAL, name);
    AsFrame(v)->m_ownerModel = AsFrame(owner);
    static const uint32_t types[] = {I3DVISUAL_SINGLEMESH, I3DVISUAL_SINGLEMORPH, I3DVISUAL_SINGLEMESH, I3DVISUAL_OBJECT};
    W().frames.back().visualType = types[r.I(0, 3)];
    Ref<uint32_t>(v, 0x1D0) = r.P(0.85) ? uint32_t(VISFLAGS_OBJECT_PARAMS) : 0u;
    Ref<uint8_t *>(v, 0x1E0) = r.P(0.9) ? MakeMesh(r, NameOf(Ptr(v)), r.P(0.1) ? 0 : r.I(1, 2), -1, -1) : nullptr;
    return v;
}
// A model's parts as a file gives them: a face visual "a" mostly, a hand "rw", a target, all its own.
void ModelParts(uint8_t *model, S_Rng &r)
{
    if (r.P(0.8))
        MeshVisual(model, model, r, "a");
    if (r.P(0.5)) {
        uint8_t *hand = Child(model, FRAME_DUMMY, "rw");
        AsFrame(hand)->m_ownerModel = AsFrame(model);
        if (r.P(0.5))
            MeshVisual(hand, model, r, "glove");
    }
    if (r.P(0.4)) {
        uint8_t *t = Child(model, FRAME_TARGET, r.P(0.5) ? "target1" : "aim");
        AsFrame(t)->m_ownerModel = AsFrame(model);
        const int n = r.I(0, 2);
        uint8_t **frames = reinterpret_cast<uint8_t **>(Block(4 * 4));
        for (int i = 0; i < n; ++i)
            frames[i] = W().frames[size_t(r.I(0, 20))].bytes;
        Ref<uint8_t **>(t, 0x120) = frames;
        Ref<int>(t, 0x128) = n;
    }
}
const char *const MODEL_FILES[] = {"models\\soldier.i3d", "MODELS\\Uni\\us.para.i3d", "plain", "", nullptr,
                                   "a\\b\\", ".hidden", "dir.x\\name"};
void SetModelFile(uint8_t *model, int k) { Ref<const char *>(model, 0x134) = MODEL_FILES[k] ? G2Text(MODEL_FILES[k]) : nullptr; }

// The item definitions (each side's layout), the original's table read inline, the port's through GetItemDef.
void *g_defVtable[2][0x20];
void *g_physicsVtable[2][0x20];
int OT FakeBehaviour(uint8_t *def) { return Ref<int>(def, DEF_BEHAVIOUR); }
void OT FakeUnknownSlot(void *)
{
    std::printf("ge_diff: an unknown slot of the test's item definitions or physics module [%s]\n", g_current.c_str());
    std::exit(3);
}
const int UNIFORM_IDS[] = {3, 4, 5, 6, 7};
void MakeItemDefs(S_Rng &r)
{
    static const char *const files[] = {"models\\uniforms\\us_para.i3d", "uniform", "a.b.c.i3d", "w.i3d",
                                        "MODELS\\GER_PILOT.I3D"};
    for (int id : UNIFORM_IDS) {
        uint8_t *def = nullptr;
        if (id != 7) {
            def = Block(DEF_BYTES);
            Name(def, F("item def %d", id));
            *reinterpret_cast<void ***>(def) = g_defVtable[g_side];
            Ref<int>(def, DEF_BEHAVIOUR) = id == 6 ? ITEM_BEHAVIOUR_RIFLE : ITEM_BEHAVIOUR_UNIFORM;
            const char *file = G2Text(files[r.I(0, 4)]);
            if (g_side)
                Ref<const char *>(def, 0x34) = file;
            else
                reinterpret_cast<C_ItemDef *>(def)->m_modelName = const_cast<char *>(file);
        }
        if (g_side)
            OriginalAt<uint8_t **>(O_ITEM_DEFS)[id] = def;
        else
            g_portDefs[id] = def;
    }
}
void ClearItemDefs()
{
    for (int id : UNIFORM_IDS) {
        OriginalAt<uint8_t **>(O_ITEM_DEFS)[id] = nullptr;
        g_portDefs[id] = nullptr;
    }
}

// The physics module: CreateObject (one in 4 none) and ApplyImpulse logged.
uint32_t OT FakeCreateObject(void *, const uint8_t *desc)
{
    g_log[g_side].push_back("C_PhysicsModule::CreateObject(" + NameOf(At<uint32_t>(desc, 0)) +
                            F(" type %d callback %08x context %08x material %d bytes %08x unknown18 %d radius %08x)",
                              At<int>(desc, 4), At<uint32_t>(desc, 8), At<uint32_t>(desc, 0xC), At<int>(desc, 0x10),
                              At<uint32_t>(desc, 0x14), At<int>(desc, 0x18), At<uint32_t>(desc, 0x28)));
    if (NextFake() % 4 == 0)
        return g_side ? *OriginalAt<uint32_t *>(O_NO_PHYSICS_OBJECT) : Ptr(g_noPhysicsObject);
    uint8_t *o = Block(0x20);
    Name(o, F("physics object %d", G2().objects++));
    ++g_ge2Counts[C_PHYSICS];
    return Ptr(o);
}
void OT FakeApplyImpulse(void *, void *object, const float *impulse, const float *point, float factor)
{
    g_log[g_side].push_back("C_PhysicsModule::ApplyImpulse(" + NameOf(Ptr(object)) + " " + GeWords(impulse, 3) + " " +
                            GeWords(point, 3) + F(" %08x)", FW(factor)));
}

S_Stage &StageOf(uint32_t model, uint32_t stage) { return G2().stages[{model, int(stage)}]; }

void SetUpGe2Answers()
{
    // (A frame linked under another one moves 1 m up locally, as a world place kept would move it: what a caller puts
    // back is seen.)
    g_answers["I3D_frame::LinkTo"] = [link = g_answers["I3D_frame::LinkTo"]](const std::vector<uint32_t> &a) {
        const uint32_t r = link(a);
        if (a[1])
            reinterpret_cast<I3D_frame *>(a[0])->m_localMatrix.m[3][1] += 1.0f;
        return r;
    };
    // (Now and then the team without its last human: a player dressed who is not a member.)
    g_answers["C_TeamBase::GetMemberCount"] = [](const std::vector<uint32_t> &) {
        const uint32_t n = uint32_t(W().humans.size());
        return n && NextFake() % 3 == 0 ? n - 1 : n;
    };
    for (int side = 0; side < 2; ++side)
        for (int i = 0; i < 0x20; ++i) {
            g_defVtable[side][i] = reinterpret_cast<void *>(&FakeUnknownSlot);
            g_physicsVtable[side][i] = reinterpret_cast<void *>(&FakeUnknownSlot);
        }
    // (The port's slots one later: g++ gives the virtual destructor two.)
    g_defVtable[1][0x10 / 4] = reinterpret_cast<void *>(&FakeBehaviour);
    g_defVtable[0][0x14 / 4] = reinterpret_cast<void *>(&FakeBehaviour);
    g_physicsVtable[1][0x40 / 4] = reinterpret_cast<void *>(&FakeCreateObject);
    g_physicsVtable[1][0x48 / 4] = reinterpret_cast<void *>(&FakeApplyImpulse);
    g_physicsVtable[0][0x44 / 4] = reinterpret_cast<void *>(&FakeCreateObject);
    g_physicsVtable[0][0x4C / 4] = reinterpret_cast<void *>(&FakeApplyImpulse);
    g_answers["GetItemDef"] = [](const std::vector<uint32_t> &a) {
        const int id = int(a[0]);
        return id >= 0 && id < ITEM_TABLE ? Ptr(g_portDefs[id]) : 0u;
    };
    g_extraQuiet.insert("GetItemDef");
    g_answers["GetPhysicsModule"] = [](const std::vector<uint32_t> &) { return Ptr(G2().physics); };
    g_extraQuiet.insert("GetPhysicsModule");
    g_answers["C_CameraModule::GetCameraDir"] = [](const std::vector<uint32_t> &a) {
        if (a[2])
            for (int k = 0; k < 4; ++k)
                reinterpret_cast<float *>(a[2])[k] = k == 3 ? 0.0f : FakeFloat();
        return 1u;
    };
    // The stages of the models' animations (as the world set them; a copy's as set).
    g_answers["I3D_model::GetAnimation"] = [](const std::vector<uint32_t> &a) { return StageOf(a[0], a[1]).anim; };
    g_answers["I3D_model::IsAnimActive"] = [](const std::vector<uint32_t> &a) { return uint32_t(StageOf(a[0], a[1]).active); };
    g_answers["I3D_model::GetAnimWeight"] = [](const std::vector<uint32_t> &a) { return StageOf(a[0], a[1]).weight; };
    g_answers["I3D_model::GetAnimTime"] = [](const std::vector<uint32_t> &a) { return uint32_t(StageOf(a[0], a[1]).time); };
    g_answers["I3D_model::GetAnimFlags"] = [](const std::vector<uint32_t> &a) { return uint32_t(StageOf(a[0], a[1]).flags); };
    g_answers["I3D_model::SetAnimation"] = [](const std::vector<uint32_t> &a) {
        S_Stage &s = StageOf(a[0], a[2]);
        s.anim = a[1];
        s.weight = a[3];
        s.active = true;
        return 0u;
    };
    g_answers["I3D_model::StopAnimation"] = [](const std::vector<uint32_t> &a) {
        StageOf(a[0], a[1]).active = false;
        return 0u;
    };
    g_answers["I3D_model::SetAnimWeight"] = [](const std::vector<uint32_t> &a) {
        StageOf(a[0], a[1]).weight = a[2];
        return 0u;
    };
    g_answers["I3D_model::SetAnimTime"] = [](const std::vector<uint32_t> &a) {
        StageOf(a[0], a[1]).time = int(a[2]);
        return 0u;
    };
    g_answers["I3D_model::SetAnimFlags"] = [](const std::vector<uint32_t> &a) {
        StageOf(a[0], a[1]).flags = int(a[2]);
        return 0u;
    };
    // A model the cache opens: its parts (one in 6 not found, one in 24 of a bad version).
    g_answers["I3D_model::Open"] = [](const std::vector<uint32_t> &a) {
        const uint32_t k = NextFake() % 24;
        if (k < 4)
            return uint32_t(I3DERR_NOFILE);
        if (k == 4)
            return uint32_t(I3DERR_BADFILEVERSION);
        S_Rng r(NextFake());
        ModelParts(reinterpret_cast<uint8_t *>(a[0]), r);
        return 0u;
    };
    // A shadow file the cache opens: mostly found; not found, of a bad version or time, or a code above 0.
    g_answers["I3D_shadow::Open"] = [](const std::vector<uint32_t> &) {
        static const uint32_t results[] = {0u, 0u, 0u, 0u, 0u, uint32_t(I3DERR_NOFILE), uint32_t(I3DERR_NOFILE),
                                           uint32_t(I3DERR_BADFILEVERSION), uint32_t(I3DERR_BADFILETIME), 1u};
        return results[NextFake() % 10];
    };
    // The meshes' answers.
    g_answers["I3D_mesh::GetLevel"] = [](const std::vector<uint32_t> &a) {
        uint8_t *m = reinterpret_cast<uint8_t *>(a[0]);
        return a[1] < Ref<uint32_t>(m, 0x44) && a[1] < 8 ? Ptr(Ref<uint8_t **>(m, P_MESH_LEVELS)[a[1]]) : 0u;
    };
    g_answers["I3D_mesh::SetLevel"] = [](const std::vector<uint32_t> &a) {
        uint8_t *m = reinterpret_cast<uint8_t *>(a[0]);
        if (a[2] < 8) {
            Ref<uint8_t **>(m, P_MESH_LEVELS)[a[2]] = reinterpret_cast<uint8_t *>(a[1]);
            if (Ref<uint32_t>(m, 0x44) <= a[2])
                Ref<uint32_t>(m, 0x44) = a[2] + 1;
        }
        return 0u;
    };
    g_answers["I3D_mesh_level::GetFaceGroup"] = [](const std::vector<uint32_t> &a) {
        uint8_t *l = reinterpret_cast<uint8_t *>(a[0]);
        return a[1] < uint32_t(Ref<int>(l, 0x58)) ? Ptr(Ref<uint8_t **>(l, P_LEVEL_GROUPS)[a[1]]) : 0u;
    };
    g_answers["I3D_mesh_level::GetVertices"] = [](const std::vector<uint32_t> &a) {
        return Ptr(Ref<uint8_t *>(reinterpret_cast<void *>(a[0]), P_LEVEL_VERTICES));
    };
    g_answers["I3D_mesh_level::AllocVertices"] = [](const std::vector<uint32_t> &a) {
        uint8_t *l = reinterpret_cast<uint8_t *>(a[0]);
        uint8_t *v = Block(size_t(0x20 * a[1] + 0x20));
        std::memset(v, 0xCD, size_t(0x20 * a[1] + 0x20));   // (unwritten words seen; the slack logged)
        Ref<uint8_t *>(l, P_LEVEL_VERTICES) = v;
        Ref<int>(l, 0x54) = int(a[1]);
        return Ptr(v);
    };
    g_answers["I3D_mesh_level::UnlockVertices"] = [](const std::vector<uint32_t> &a) {
        uint8_t *l = reinterpret_cast<uint8_t *>(a[0]);
        g_log[g_side].push_back(" vertices " + GeWords(Ref<uint8_t *>(l, P_LEVEL_VERTICES), 8 * Ref<int>(l, 0x54) + 8));
        return 0u;
    };
    g_answers["I3D_mesh_level::AddFaceGroup"] = [](const std::vector<uint32_t> &a) {
        uint8_t *g = reinterpret_cast<uint8_t *>(a[1]);
        const uint16_t *idx = Ref<uint16_t *>(g, P_GROUP_FACES);
        std::string s = " faces";
        for (int i = 0; idx && i < 3 * Ref<int>(g, 8) + 1; ++i)   // (one past: the slack)
            s += F(" %d", int(idx[i]));
        g_log[g_side].push_back(s);
        AddGroup(reinterpret_cast<uint8_t *>(a[0]), g, true);
        return 0u;
    };
    g_answers["I3D_face_group::Lock"] = [](const std::vector<uint32_t> &a) {
        return Ptr(Ref<uint8_t *>(reinterpret_cast<void *>(a[0]), P_GROUP_FACES));
    };
    g_answers["I3D_face_group::AllocFaces"] = [](const std::vector<uint32_t> &a) {
        uint16_t *faces = SetFaces(reinterpret_cast<uint8_t *>(a[0]), int(a[1]));
        std::memset(faces, 0xCD, size_t(6 * (int(a[1]) > 0 ? int(a[1]) : 0) + 8));   // (unwritten indices seen)
        return Ptr(faces);
    };
    g_answers["I3D_face_group::SetMaterial"] = [](const std::vector<uint32_t> &a) {
        uint8_t *g = reinterpret_cast<uint8_t *>(a[0]), *m = reinterpret_cast<uint8_t *>(a[1]);
        if (m)
            ++Ref<int>(m, 4);
        if (uint8_t *old = Ref<uint8_t *>(g, 4))
            --Ref<int>(old, 4);
        Ref<uint8_t *>(g, 4) = m;
        return 0u;
    };
    g_answers["I3D_face_group::DuplicateMaterial"] = [](const std::vector<uint32_t> &a) {
        uint8_t *g = reinterpret_cast<uint8_t *>(a[0]);
        uint8_t *old = Ref<uint8_t *>(g, 4);
        uint8_t *m = NewMaterial(old ? Ref<uint8_t *>(old, 0xC) : nullptr, false, F("material copy %d", G2().made++));
        if (old) {
            Ref<uint32_t>(m, 8) = Ref<uint32_t>(old, 8);
            --Ref<int>(old, 4);
        }
        Ref<uint8_t *>(g, 4) = m;
        return 0u;
    };
    g_answers["I3D_material::SetTexture"] = [](const std::vector<uint32_t> &a) {
        Ref<uint32_t>(reinterpret_cast<void *>(a[0]), 0xC) = a[1];
        return 0u;
    };
    g_answers["I3D_material::Release"] = [](const std::vector<uint32_t> &a) {
        return uint32_t(--Ref<int>(reinterpret_cast<void *>(a[0]), 4));
    };
    // (The texture resolved, or still pending: then read again.)
    g_answers["I3D_material::ResolveTexture"] = [](const std::vector<uint32_t> &a) {
        if (NextFake() % 2)
            Ref<uint32_t>(reinterpret_cast<void *>(a[0]), 8) &= ~I3DMATERIAL_TEXTURE_PENDING_BIT;
        return 0u;
    };
    g_answers["IGraph::LoadTexture"] = [](const std::vector<uint32_t> &a) {
        if (NextFake() % 5 == 0)
            return 0x80004005u;
        uint8_t *image = NewEngine("IImage", 0x40, std::string("image ") + reinterpret_cast<const char *>(a[1]));
        *reinterpret_cast<uint8_t **>(a[4]) = image;
        return 0u;
    };
    g_answers["I3D_driver::CreateVisual"] = [](const std::vector<uint32_t> &a) {
        uint8_t *b = NewFrame(FRAME_VISUAL, F("shard%d", G2().shards++));
        AsFrame(b)->m_name = W().frames.back().name.c_str();
        W().frames.back().visualType = a[1];
        ++g_ge2Counts[C_SHARDS];
        return Ptr(b);
    };
    g_answers["I3D_driver::CreateMesh"] = [](const std::vector<uint32_t> &) {
        return Ptr(NewMesh(F("new mesh %d", G2().made++)));
    };
    g_answers["I3D_driver::CreateMeshLevel"] = [](const std::vector<uint32_t> &) {
        return Ptr(NewLevel(F("new level %d", G2().made++)));
    };
    g_answers["I3D_driver::CreateFaceGroup"] = [](const std::vector<uint32_t> &) {
        return Ptr(NewGroup(nullptr, F("new face group %d", G2().made++)));
    };
}

// The world's part 2 additions: the humans' frames models; the models' files, parts, animation stages and shadows;
// the glass; the item definitions; the physics module.
void BuildGe2World(uint32_t seed)
{
    S_Ge2World &g = G2();
    g = S_Ge2World();
    S_Rng r(seed);
    for (size_t i = 0; i < W().humans.size(); ++i) {
        uint8_t *f = HumanFrame(Human(int(i)));
        if (AsFrame(f)->m_type != FRAME_MODEL) {
            // (A target made a model is renamed: a model's target found as another frame of its name is not given.)
            if (AsFrame(f)->m_type == FRAME_TARGET) {
                AsFrame(f)->m_name = const_cast<char *>(G2Text("tmodel"));
                AsFrame(f)->m_nameOffset = 0;
                Name(f, "frame tmodel");
            }
            *reinterpret_cast<void ***>(f) = EngineVtable("I3D_model");
            AsFrame(f)->m_type = FRAME_MODEL;
        }
    }
    for (const S_FakeFrame &f : W().frames)
        if (AsFrame(f.bytes)->m_type == FRAME_MODEL)
            g.models.push_back(f.bytes);
    for (uint8_t *m : g.models) {
        SetModelFile(m, r.I(0, 7));
        ModelParts(m, r);
        for (int stage = 0; stage < 8; ++stage) {
            if (!r.P(0.5))
                continue;
            S_Stage &s = StageOf(Ptr(m), uint32_t(stage));
            uint8_t *anim = NewEngine("I3D_animation_set", 0x100, F("anim %d of ", stage) + NameOf(Ptr(m)));
            s.anim = Ptr(anim);
            s.active = r.P(0.7);
            s.weight = FW(float(r.I(0, 4)) * 0.25f);
            s.time = r.I(0, 3000);
            s.flags = r.I(0, 7);
        }
        // A shadow already (its own, or another's: not found).
        if (r.P(0.3)) {
            uint8_t *a = FindChildGlob(AsFrame(m), "a");
            uint8_t *s = Child(a && r.P(0.5) ? a : m, FRAME_SHADOW, "._shad." + NameOf(Ptr(m)));
            AsFrame(s)->m_ownerModel = AsFrame(r.P(0.8) ? m : g.models[size_t(r.I(0, int(g.models.size()) - 1))]);
        }
    }
    // The glass: a visual with one level, one face group of 1 to 3 faces (one in 8 without the object parameters).
    for (int i = r.I(1, 3); i > 0; --i) {
        uint8_t *v = Child(r.P(0.5) ? Primary() : nullptr, FRAME_VISUAL, F("glass%d", i));
        W().frames.back().visualType = I3DVISUAL_OBJECT;
        Ref<uint32_t>(v, 0x1D0) = r.P(0.875) ? uint32_t(VISFLAGS_OBJECT_PARAMS) : 0u;
        uint8_t *mesh = MakeMesh(r, NameOf(Ptr(v)), 1, 1, r.I(1, 3));
        Ref<uint8_t *>(v, 0x1E0) = mesh;
        // (One in 3 on two axes: its vertices the origin or a step along one of them, of 1e-4 (the shards' normals
        // of length 1), 1e-7 (too short to normalize), 1 or 0.5 (areas equal to the largest allowed).)
        if (r.P(0.33)) {
            uint8_t *level = Ref<uint8_t **>(mesh, P_MESH_LEVELS)[0];
            float *vx = Ref<float *>(level, P_LEVEL_VERTICES);
            static const float steps[] = {1e-4f, 1e-7f, 1.0f, 0.5f};
            const float step = steps[r.I(0, 3)];
            const int axis0 = r.I(0, 2), axis1 = (axis0 + r.I(1, 2)) % 3;
            for (int k = 0; k < Ref<int>(level, 0x54); ++k) {
                float *x = vx + 8 * k;
                x[0] = x[1] = x[2] = 0.0f;
                const int corner = r.I(0, 2);
                if (corner)
                    x[corner == 1 ? axis0 : axis1] = r.P(0.5) ? step : -step;
            }
        }
        g.glasses.push_back(v);
    }
    MakeItemDefs(r);
    g.physics = Block(0x40);
    *reinterpret_cast<void ***>(g.physics) = g_physicsVtable[g_side];
    Name(g.physics, "physics module");
}

void Ge2State(std::vector<std::string> &out)
{
    for (uint8_t *m : G2().materials)
        out.push_back(" material " + NameOf(Ptr(m)) + F(" refs %d flags %08x texture ", Ref<int>(m, 4), Ref<uint32_t>(m, 8)) +
                      NameOf(Ref<uint32_t>(m, 0xC)));
    for (uint8_t *g : G2().groups)
        out.push_back(" face group " + NameOf(Ptr(g)) + " material " + NameOf(Ref<uint32_t>(g, 4)) +
                      F(" faces %d", Ref<int>(g, 8)));
    for (uint8_t *t : G2().textures)
        out.push_back(" texture " + NameOf(Ptr(t)) + F(" refs %d", Ref<int>(t, 0x14)));
    for (uint8_t *m : G2().models)
        for (int stage = 0; stage < 8; ++stage) {
            auto it = G2().stages.find({Ptr(m), stage});
            if (it != G2().stages.end())
                out.push_back(" stage " + NameOf(Ptr(m)) + F(" %d ", stage) + NameOf(it->second.anim) +
                              F(" active %d weight %08x time %d flags %d", int(it->second.active), it->second.weight,
                                it->second.time, it->second.flags));
        }
}

enum { OP2_CREATE_SHADOW, OP2_GET_SHADOW, OP2_SHADOW_PARAMS, OP2_FACE, OP2_DRESS, OP2_SHATTER, OP2_WORLD, OP2_KINDS };
const char *const OP2_KIND_NAMES[] = {"CreateShadow", "GetShadow", "ShadowParams", "SwitchFaceTexture", "DressUniform",
                                      "ShatterGlass", "World"};
int g_op2Counts[OP2_KINDS];

S_GeCase RandomGe2Case()
{
    S_GeCase c;
    c.seed = U32();
    c.lensflare = P(0.5);
    c.humanEffects = P(0.5);
    const int count = I(3, 16);
    for (int i = 0; i < count; ++i) {
        S_GeOp op;
        const int r = I(0, 99);
        op.kind = r < 22 ? OP2_CREATE_SHADOW : r < 32 ? OP2_GET_SHADOW : r < 40 ? OP2_SHADOW_PARAMS : r < 58 ? OP2_FACE
                  : r < 76 ? OP2_DRESS : r < 90 ? OP2_SHATTER : OP2_WORLD;
        op.a = U32();
        op.b = U32();
        op.c = U32();
        op.d = U32();
        c.ops.push_back(op);
    }
    return c;
}

uint8_t *PickModel(uint32_t pick)
{
    const std::vector<uint8_t *> &m = G2().models;
    return pick % 12 == 0 || m.empty() ? nullptr : m[(pick / 12) % m.size()];
}
std::string RunGe2Op(const S_GeOp &op)
{
    const bool o = g_side != 0;
    uint8_t *ge = g_origGe;
    C_GEffectsModule *pe = g_portGe;
    switch (op.kind) {
    case OP2_CREATE_SHADOW: {
        uint8_t *model = PickModel(op.a);
        static const uint32_t roles[] = {GAME_ROLE_LOCAL, GAME_ROLE_CLIENT, GAME_ROLE_SERVER | GAME_ROLE_CLIENT,
                                         GAME_ROLE_SERVER, GAME_ROLE_LOCAL};
        SetRole(roles[op.b % 5]);
        const uint32_t made = o ? OriginalAt<uint32_t(OT *)(void *, void *)>(O_CREATE_SHADOW)(ge, model)
                                : Ptr(pe->CreateShadow(AsFrame(model)));
        g_ge2Counts[C_SHADOWS] += made != 0;
        return F("CreateShadow role %u ", roles[op.b % 5]) + NameOf(Ptr(model)) + " -> " + NameOf(made);
    }
    case OP2_GET_SHADOW: {
        uint8_t *model = PickModel(op.a);
        const uint32_t found = o ? OriginalAt<uint32_t(OT *)(void *, void *)>(O_GET_SHADOW)(ge, model)
                                 : Ptr(pe->GetShadow(AsFrame(model)));
        g_ge2Counts[C_SHADOWS_FOUND] += found != 0;
        return "GetShadow " + NameOf(Ptr(model)) + " -> " + NameOf(found);
    }
    case OP2_SHADOW_PARAMS: {
        S_Rng r(op.a);
        S_ShadowParams p;
        p.color = {float(r.I(0, 4)) * 0.25f, float(r.I(0, 4)) * 0.25f, float(r.I(0, 4)) * 0.25f, float(r.I(0, 4)) * 0.25f};
        for (uint32_t &u : p.unknown10)
            u = r.Next();
        p.maxHeight = float(r.I(-2, 20)) * 0.5f;
        p.depth = float(r.I(0, 40)) * 0.5f;
        p.range = float(r.I(0, 300));
        p.width = 1 << r.I(3, 9);
        p.height = r.P(0.8) ? p.width : 1 << r.I(3, 9);
        if (o)
            OriginalAt<void(OT *)(void *, const void *)>(O_SET_SHADOW_PARAMS)(ge, &p);
        else
            pe->SetShadowParams(&p);
        return "SetShadowParams " + GeWords(&p, 0x34 / 4);
    }
    case OP2_FACE: {
        static const char *const textures[] = {"mike_e_f02.bmp", "NEW_E_F01.BMP", "face_e_f03", "e_f0", "x.y_e_f05.dds",
                                               "body.bmp", "e_f1.bmp", "", "a.b"};
        uint8_t *model = op.b % 4 == 0 ? (op.a % 12 ? PickFrame(op.a) : nullptr) : PickModel(op.a);
        const char *texture = textures[op.c % 9];
        const bool done = o ? (OriginalAt<uint32_t(OT *)(void *, void *, const char *)>(O_SWITCH_FACE_TEXTURE)(
                                   ge, model, texture) & 0xFF) != 0
                            : pe->SwitchFaceTexture(AsFrame(model), texture);
        g_ge2Counts[C_FACES] += done;
        return "SwitchFaceTexture " + NameOf(Ptr(model)) + " \"" + texture + F("\" -> %d", int(done));
    }
    case OP2_DRESS: {
        if (W().humans.empty())
            return "DressUniform (no human)";
        uint8_t *human = Human(int(op.a % W().humans.size()));
        static const int uniforms[] = {-1, 3, 4, 5, 6, 7, 600, -5, 3, 5};
        const int uniform = uniforms[op.b % 10];
        // (Now and then the active player: its view kept.)
        if (op.c % 3 == 0)
            GW().activePlayer = int(op.a % W().humans.size());
        const bool done = o ? (OriginalAt<uint32_t(OT *)(void *, void *, int)>(O_DRESS_UNIFORM)(ge, human, uniform) &
                               0xFF) != 0
                            : pe->DressUniform(reinterpret_cast<C_Human *>(human), uniform);
        g_ge2Counts[C_DRESSED] += done;
        return "DressUniform " + NameOf(Ptr(human)) + F(" %d -> %d", uniform, int(done));
    }
    case OP2_SHATTER: {
        uint8_t *glass = G2().glasses[op.a % G2().glasses.size()];
        static const float areas[] = {1e9f, 4.0f, 1.0f, 0.25f, 0.1f, 0.5f};
        const float area = areas[op.b % 6];
        if (o)
            OriginalAt<void(OT *)(void *, void *, float)>(O_SHATTER_GLASS)(ge, glass, area);
        else
            pe->ShatterGlass(AsFrame(glass), area);
        return "ShatterGlass " + NameOf(Ptr(glass)) + F(" %08x", FW(area));
    }
    case OP2_WORLD: {
        switch (op.a % 4) {
        case 0: {
            static const uint32_t roles[] = {GAME_ROLE_LOCAL, GAME_ROLE_SERVER, GAME_ROLE_SERVER | GAME_ROLE_CLIENT,
                                             GAME_ROLE_CLIENT};
            SetRole(roles[op.b % 4]);
            return F("role %u", roles[op.b % 4]);
        }
        case 1:
            GW().activePlayer = W().humans.empty() || op.b % 4 == 0 ? -1 : int(op.b % W().humans.size());
            return F("active player %d", GW().activePlayer);
        case 2: {
            uint8_t *model = PickModel(op.b);
            if (!model)
                return "no shadow";
            uint8_t *s = Child(model, FRAME_SHADOW, "._shad.extra");
            AsFrame(s)->m_ownerModel = AsFrame(op.c % 4 ? model : PickModel(op.d));
            return "shadow under " + NameOf(Ptr(model)) + " owned by " + NameOf(Ptr(AsFrame(s)->m_ownerModel));
        }
        default: {
            uint8_t *model = PickModel(op.b);
            if (model)
                SetModelFile(model, int(op.c % 8));
            return "file of " + NameOf(Ptr(model)) + F(" %d", int(op.c % 8));
        }
        }
    }
    default: return "?";
    }
}

void RunGe2Case(const S_GeCase &c)
{
    g_caseStart = GetTickCount();
    ++g_geCases;
    g_holdFrees = true;
    g_current = F("case %d", g_geCases);
    const uint32_t worldSeed = U32(), fakeBase = U32(), randSeed = U32();
    g_overrides.erase(Lower(std::string("missions\\") + MISSION + "\\watercam.set"));
    S_Result r;
    for (int side = 1; side >= 0; --side) {
        g_side = side;
        FreeWorld(side);
        BuildWorld(side, worldSeed);
        BuildGeWorld(c);
        BuildGe2World(c.seed ^ 0x3C3C3C3Cu);
        SetStartState(c);
        SetRole(GAME_ROLE_LOCAL);
        g_fakeBase = fakeBase;
        g_fakeCount = 0;
        std::srand(randSeed);
        g_log[side].clear();
        std::vector<std::string> &out = side ? r.orig : r.port;
        g_case = SIDE_NAMES[side];
        GeState(out);
        Ge2State(out);
        static const int trace = std::getenv("HD2_GE_TRACE") ? std::atoi(std::getenv("HD2_GE_TRACE")) : -1;
        for (size_t i = 0; i < c.ops.size(); ++i) {
            ++g_op2Counts[c.ops[i].kind];
            if (trace == g_geCases)
                std::printf("trace %s op %d kind %s a %u b %u c %u d %u\n", SIDE_NAMES[side], int(i),
                            OP2_KIND_NAMES[c.ops[i].kind], c.ops[i].a, c.ops[i].b, c.ops[i].c, c.ops[i].d);
            out.push_back(RunGe2Op(c.ops[i]));
            for (const std::string &s : g_log[side])
                out.push_back("  call " + s);
            g_log[side].clear();
            GeState(out);
            Ge2State(out);
        }
        ClearCaches();
        g_case = "";
        ClearItemDefs();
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
    SetUpCaches();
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
    if (const char *part = std::getenv("HD2_GE_PART"))
        g_gePart = std::atoi(part);
    if (g_gePart == 2) {
        SetUpGe2Answers();
        for (int n = 0; n < cases; ++n)
            RunGe2Case(RandomGe2Case());
        std::string ops;
        for (int i = 0; i < OP2_KINDS; ++i)
            ops += F("%s%s %d", i ? ", " : "", OP2_KIND_NAMES[i], g_op2Counts[i]);
        std::printf("ge_diff: part 2: %d cases (%s), shadows made %d, found %d, faces switched %d, uniforms dressed %d, "
                    "shards %d, physics objects %d, enumerations %d, %d calls logged, %d skipped (overruns), %d checks, "
                    "%d failures\n",
                    g_geCases, ops.c_str(), g_ge2Counts[C_SHADOWS], g_ge2Counts[C_SHADOWS_FOUND], g_ge2Counts[C_FACES],
                    g_ge2Counts[C_DRESSED], g_ge2Counts[C_SHARDS], g_ge2Counts[C_PHYSICS], g_geCalls[A_ENUMS],
                    g_calls[0], g_overruns, checks, failures);
        return failures != 0;
    }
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
