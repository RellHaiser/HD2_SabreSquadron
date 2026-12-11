// Decorators parts 1 and 2: the sets, the model pools, the light map and the grid; the bends, the sway and the
// module's Update (game/decorators.cpp, the original's 0x0047ab90..0x0047ea60, Follow 0x0047eb80 and the bends
// 0x0047f150..0x0047fae0) against the original executable's. cmd_diff.cpp's world, fakes and call logger are included
// (CMD_DIFF_NO_MAIN); the module's calls go through dc_calls.s / dc_calls.inc (gen_cmd_calls.py dc). The models are
// the test's frames: the model cache's OpenInto gives each a visual (an object visual mostly) with a mesh of the
// test's (levels, vertices, a face group's material); a model's copy is cmd_diff's DuplicateModel; the ground below a
// cell is CollisionRayTest's answer (a miss, or a material's volume, its normal up or tilted); RandomFloat and
// AngleBetween2D are the original's on both sides, over the test's rand and srand; the detail option, the first person
// view are the case's. The soldiers and cars are blocks of the test's (the original's offsets, the port's members):
// a soldier's frame, velocity, vehicle and stance (GetStance answered); a car's place, speed, velocity, wheels (their
// centres, contact points, rolling directions) and tracks.
//
// Each case starts on each side with the module emptied (Free). Then the same sequence: decorations.bin and
// decorator_sl.bin loaded (made by the test: versions 0..10, the grid's size and cell, sets of materials up to 120 in
// any order, again, cut short where a set or a decorator starts or after a set's header or a decorator's name, a
// set's count past its decorators, names empty, shared or failing; the light map's size, place, cell and bytes; or
// the game's 24 missions' files, their grid made small), Start (the detail option on or off), the grid followed
// (small moves, into the next cells, across many, far off), a cell refilled directly, a model taken from a set and
// given back, SetOn, the ground cover and the slope asked, the light map sampled (inside it), Free, the fields
// poked (the grid's window, the sets' slopes and chances, a decorator's failure, the fade, a model's axes); the
// player's soldier and the cars placed (near the models; none), the grass bent around a soldier, a car or directly,
// the bends updated (all, or one; long steps until the springs die out), Update (the time on, the camera and the
// soldier moved, the tactical view or not). Compared after each step: the module's fields, the sets and decorators
// (every field; the swaying vertices by level and offset, their rest positions; the mesh's reference count), the
// pools and their models, the materials' flags and the levels' vertices (a hash), the animated list, the bends (every
// field, their cells), the light map (its fields, a hash of its bytes), every cell (its set, model, decorator, bend)
// and its model's frame (on, place, scale, rotation, z axis, light), and every call (the frames made, linked, turned,
// lit, faded; the materials set).
//
// MinGW; build_dc.bat; runs dc_diff.exe ("dc_diff: N checks, 0 failures"). Env: HD2_DC_CASES (default 1,500;
// HD2_DC_QUICK: 300), HD2_DC_SEED, HD2_DC_SHOW (1: the port's lines; 2: both), HD2_DC_ONLY (the case shown),
// HD2_DC_TRACE (each step named as it starts), HD2_DC_GAME (the game's MISSIONS folder; default
// H:\HD2_Unpacked\MISSIONS: its decorations.bin and decorator_sl.bin files are loaded too when there).
#define HARNESS_NAME "dc_diff"
#define CMD_CALLS_INC "dc_calls.inc"
#define CMD_DIFF_NO_MAIN
#include "cmd_diff.cpp"

#include <functional>

#define private public
#define protected public
#include "common/chunk.h"
#include "game/decorators.cpp"
#undef protected
#undef private

static_assert(sizeof(S_DecoratorCell) == 0x14, "cell layout");
static_assert(offsetof(S_DecoratorCell, bending) == 0x10, "cell layout");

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

// RandomFloat: the original's on both sides (its rand and srand the test's).
float RandomFloat(float max) { return OriginalAt<float(__stdcall *)(float)>(0x00475190)(max); }
// (human_movement.cpp's, not linked: the original's on both sides; ECX, EDX, the answer in ST0.)
float AngleBetween2D(const float *a, const float *b)
{
    using T = float(__attribute__((fastcall)) *)(const float *, const float *);
    return OriginalAt<T>(0x00788a10)(a, b);
}

namespace H {

#define OT __attribute__((thiscall))
int __cdecl O_Atexit(void *) { return 0; }
void __cdecl O_Srand(unsigned seed) { std::srand(seed); }
// (The original CRT's heap never made: its aligned blocks the test's, cleared.)
void *__cdecl O_AlignedMalloc(size_t size, size_t align)
{
    void *p = _aligned_malloc(size ? size : 1, align);
    std::memset(p, 0, size ? size : 1);
    return p;
}
void __cdecl O_AlignedFree(void *p) { _aligned_free(p); }

// ---- the original's module ----
constexpr uint32_t O_SET_ON = 0x0047b010, O_FREE = 0x0047b090, O_LOAD = 0x0047c530, O_START = 0x0047b0b0,
                   O_GROUND_COVER = 0x0047b4c0, O_MIN_SLOPE = 0x0047b480, O_SAMPLE = 0x0047d110, O_TAKE = 0x0047b500,
                   O_RETURN = 0x0047b8e0, O_FOLLOW = 0x0047eb80, O_REFILL = 0x0047e2d0;
constexpr uint32_t O_DECORATORS_PTR = 0x0089bbb0, O_ENABLED = 0x0089b749, O_SRAND = 0x007e6386;
using T_This = void(OT *)(void *);
using T_ThisBool = void(OT *)(void *, uint32_t);
using T_Float = float(OT *)(void *, uint32_t);
using T_Sample = float(OT *)(void *, float, float);
using T_Take = void *(OT *)(void *, uint32_t, int, int *, bool *, float *, bool *);
using T_Return = void(OT *)(void *, int, void *, int);
using T_Follow = void(OT *)(void *, float, float);
using T_Refill = void(OT *)(void *, int, int);

template <typename T> T &O(uint32_t at) { return *OriginalAt<T *>(at); }
template <typename T> T &At(void *p, size_t off) { return *reinterpret_cast<T *>(static_cast<uint8_t *>(p) + off); }

uint8_t *g_origDc;                                      // (the original's C_Decorators: 0xA4 bytes)
C_Decorators *g_portDc;
uint8_t *Port() { return reinterpret_cast<uint8_t *>(g_portDc); }
uint8_t *Mod() { return g_side ? g_origDc : Port(); }

// A field of the module: the original's offset, the port's.
struct S_Field {
    const char *name;
    uint32_t orig;
    size_t port;
    char kind;                                          // i int, f float, b byte, p pointer
};
constexpr size_t GRID = offsetof(C_Decorators, m_grid);
const S_Field MODULE_FIELDS[] = {
    {"on", 0x00, offsetof(C_Decorators, m_on), 'b'},
    {"sizeX", 0x04, GRID + offsetof(C_DecoratorGrid, m_sizeX), 'i'},
    {"sizeZ", 0x08, GRID + offsetof(C_DecoratorGrid, m_sizeZ), 'i'},
    {"cell", 0x0C, GRID + offsetof(C_DecoratorGrid, m_cellSize), 'f'},
    {"originX", 0x10, GRID + offsetof(C_DecoratorGrid, m_originX), 'i'},
    {"originZ", 0x14, GRID + offsetof(C_DecoratorGrid, m_originZ), 'i'},
    {"shiftX", 0x18, GRID + offsetof(C_DecoratorGrid, m_shiftX), 'i'},
    {"shiftZ", 0x1C, GRID + offsetof(C_DecoratorGrid, m_shiftZ), 'i'},
    {"subX", 0x20, GRID + offsetof(C_DecoratorGrid, m_subX), 'i'},
    {"subZ", 0x24, GRID + offsetof(C_DecoratorGrid, m_subZ), 'i'},
    {"cells", 0x28, GRID + offsetof(C_DecoratorGrid, m_cells), 'p'},
    {"time", 0x3C, GRID + offsetof(C_DecoratorGrid, m_time), 'i'},
    {"fadeAlpha", 0x40, GRID + offsetof(C_DecoratorGrid, m_fadeAlpha), 'f'},
    {"fading", 0x44, GRID + offsetof(C_DecoratorGrid, m_fading), 'b'},
    {"fadeTime", 0x48, GRID + offsetof(C_DecoratorGrid, m_fadeTime), 'i'},
    {"stance", 0x4C, GRID + offsetof(C_DecoratorGrid, m_stance), 'i'},
    {"firstPerson", 0x50, GRID + offsetof(C_DecoratorGrid, m_firstPerson), 'b'},
    {"lightX", 0x74, offsetof(C_Decorators, m_lightX), 'f'},
    {"lightZ", 0x78, offsetof(C_Decorators, m_lightZ), 'f'},
    {"unknown7C", 0x7C, offsetof(C_Decorators, m_unknown7C), 'i'},
    {"unknown80", 0x80, offsetof(C_Decorators, m_unknown80), 'i'},
    {"lightCell", 0x88, offsetof(C_Decorators, m_lightCellSize), 'f'},
    {"lightWidth", 0x8C, offsetof(C_Decorators, m_lightWidth), 'i'},
    {"lightHeight", 0x90, offsetof(C_Decorators, m_lightHeight), 'i'},
};
uint8_t *FieldAt(uint8_t *base, const S_Field &f) { return base + (g_side ? f.orig : f.port); }
int &GridInt(const char *name)
{
    for (const S_Field &f : MODULE_FIELDS)
        if (std::strcmp(f.name, name) == 0)
            return *reinterpret_cast<int *>(FieldAt(Mod(), f));
    std::printf("dc_diff: no field %s\n", name);
    std::exit(2);
}
float &GridFloat(const char *name) { return reinterpret_cast<float &>(GridInt(name)); }
uint8_t *LightMap() { return g_side ? At<uint8_t *>(g_origDc, 0x84) : g_portDc->m_light; }
S_DecoratorCell **Cells()
{
    return reinterpret_cast<S_DecoratorCell **>(At<void *>(Mod(), g_side ? 0x28 : GRID + offsetof(C_DecoratorGrid, m_cells)));
}

// An MSVC6 vector of pointers (begin at `off`, end after it), or the port's.
std::vector<uint8_t *> OrigPtrs(const uint8_t *base, uint32_t off)
{
    std::vector<uint8_t *> v;
    uint8_t *const *b = *reinterpret_cast<uint8_t *const *const *>(base + off);
    uint8_t *const *e = *reinterpret_cast<uint8_t *const *const *>(base + off + 4);
    for (uint8_t *const *p = b; b && p != e; ++p)
        v.push_back(*p);
    return v;
}
template <class T> std::vector<uint8_t *> PortPtrs(const std::vector<T *> &v)
{
    std::vector<uint8_t *> out;
    for (T *p : v)
        out.push_back(reinterpret_cast<uint8_t *>(p));
    return out;
}
std::vector<uint8_t *> Sets() { return g_side ? OrigPtrs(g_origDc, 0x98) : PortPtrs(g_portDc->m_sets); }
std::vector<uint8_t *> Pools() { return g_side ? OrigPtrs(g_origDc, 0x58) : PortPtrs(g_portDc->m_pools); }
std::vector<uint8_t *> Animated() { return g_side ? OrigPtrs(g_origDc, 0x68) : PortPtrs(g_portDc->m_animated); }
std::vector<uint8_t *> Bends() { return g_side ? OrigPtrs(g_origDc, 0x30) : PortPtrs(g_portDc->m_grid.m_bends); }
std::vector<uint8_t *> Decorators(uint8_t *set)
{
    return g_side ? OrigPtrs(set, 4) : PortPtrs(reinterpret_cast<S_DecoratorSet *>(set)->decorators);
}
float &SetFloat(uint8_t *set, int k)
{
    if (g_side)
        return At<float>(set, 0x10 + 4 * size_t(k));
    S_DecoratorSet *s = reinterpret_cast<S_DecoratorSet *>(set);
    return k ? s->groundCover : s->minSlope;
}
const S_Field DECORATOR_FIELDS[] = {
    {"chance", 0x00, offsetof(S_Decorator, chance), 'f'},
    {"height", 0x04, offsetof(S_Decorator, height), 'f'},
    {"failed", 0x10, offsetof(S_Decorator, loadFailed), 'b'},
    {"bendable", 0x11, offsetof(S_Decorator, bendable), 'B'},
    {"randomRotation", 0x12, offsetof(S_Decorator, randomRotation), 'B'},
    {"align", 0x13, offsetof(S_Decorator, alignToGround), 'B'},
    {"amplitude", 0x14, offsetof(S_Decorator, amplitude), 'f'},
    {"frequency", 0x18, offsetof(S_Decorator, frequency), 'f'},
    {"animation", 0x40, offsetof(S_Decorator, animation), 'i'},
};
uint8_t *DecoratorPool(uint8_t *d)
{
    return g_side ? At<uint8_t *>(d, 0xC) : reinterpret_cast<uint8_t *>(reinterpret_cast<S_Decorator *>(d)->pool);
}
uint8_t *DecoratorMesh(uint8_t *d)
{
    return g_side ? At<uint8_t *>(d, 0x1C) : reinterpret_cast<uint8_t *>(reinterpret_cast<S_Decorator *>(d)->mesh);
}
std::vector<uint8_t *> DecoratorVertices(uint8_t *d)
{
    if (g_side)
        return OrigPtrs(d, 0x24);
    std::vector<uint8_t *> v;
    for (float *p : reinterpret_cast<S_Decorator *>(d)->vertices)
        v.push_back(reinterpret_cast<uint8_t *>(p));
    return v;
}
// The rest positions: the original's aligned array (data +0x30, count +0x38); the port's vector.
std::vector<S_vector4> DecoratorRest(uint8_t *d)
{
    std::vector<S_vector4> v;
    if (g_side) {
        const S_vector4 *p = At<S_vector4 *>(d, 0x30);
        for (int i = 0; p && i < At<int>(d, 0x38); ++i)
            v.push_back(p[i]);
    } else {
        v = reinterpret_cast<S_Decorator *>(d)->restPositions;
    }
    return v;
}
// A C_str's text (the original's rep: refcount, length, the characters at +8).
std::string StrText(const void *str)
{
    if (g_side) {
        const uint8_t *rep = *static_cast<const uint8_t *const *>(str);
        return rep ? F("%d:", *reinterpret_cast<const int *>(rep + 4)) + reinterpret_cast<const char *>(rep + 8) : "none";
    }
    const C_str &t = *static_cast<const C_str *>(str);
    return t.m_rep ? F("%d:", int(t.Size())) + t.c_str() : "none";
}
std::string DecoratorModel(uint8_t *d)
{
    return StrText(g_side ? d + 8 : reinterpret_cast<uint8_t *>(&reinterpret_cast<S_Decorator *>(d)->model));
}
std::string PoolName(uint8_t *p)
{
    return StrText(g_side ? p : reinterpret_cast<uint8_t *>(&reinterpret_cast<S_DecoratorPool *>(p)->name));
}
std::vector<uint8_t *> PoolModels(uint8_t *p)
{
    return g_side ? OrigPtrs(p, 8) : PortPtrs(reinterpret_cast<S_DecoratorPool *>(p)->models);
}
uint8_t &Enabled() { return g_side ? O<uint8_t>(O_ENABLED) : *reinterpret_cast<uint8_t *>(&g_decoratorsEnabled); }

// The module's functions on the current side.
void CallFree()
{
    if (g_side)
        OriginalAt<T_This>(O_FREE)(g_origDc);
    else
        g_portDc->Free();
}
void CallLoad()
{
    if (g_side)
        OriginalAt<T_This>(O_LOAD)(g_origDc);
    else
        g_portDc->Load();
}
void CallStart()
{
    if (g_side)
        OriginalAt<T_This>(O_START)(g_origDc);
    else
        g_portDc->Start();
}
void CallSetOn(bool on)
{
    if (g_side)
        OriginalAt<T_ThisBool>(O_SET_ON)(g_origDc, on);
    else
        g_portDc->SetOn(on);
}
float CallGroundCover(unsigned material)
{
    return g_side ? OriginalAt<T_Float>(O_GROUND_COVER)(g_origDc, material) : g_portDc->GetGroundCover(material);
}
float CallMinSlope(unsigned material)
{
    return g_side ? OriginalAt<T_Float>(O_MIN_SLOPE)(g_origDc, material) : g_portDc->GetMinSlope(material);
}
float CallSample(float x, float z)
{
    return g_side ? OriginalAt<T_Sample>(O_SAMPLE)(g_origDc, x, z) : g_portDc->SampleLight(x, z);
}
uint8_t *CallTake(unsigned set, int seed, int *decorator, bool *randomRotation, float *height, bool *align)
{
    if (g_side)
        return static_cast<uint8_t *>(OriginalAt<T_Take>(O_TAKE)(g_origDc, set, seed, decorator, randomRotation, height, align));
    return reinterpret_cast<uint8_t *>(g_portDc->TakeModel(set, seed, decorator, randomRotation, height, align));
}
void CallReturn(int set, uint8_t *model, int decorator)
{
    if (g_side)
        OriginalAt<T_Return>(O_RETURN)(g_origDc, set, model, decorator);
    else
        g_portDc->ReturnModel(set, AsFrame(model), decorator);
}
void CallFollow(float x, float z)
{
    if (g_side)
        OriginalAt<T_Follow>(O_FOLLOW)(g_origDc + 4, x, z);
    else
        g_portDc->m_grid.Follow(x, z);
}
void CallRefill(int z, int x)
{
    if (g_side)
        OriginalAt<T_Refill>(O_REFILL)(g_origDc + 4, z, x);
    else
        g_portDc->m_grid.Refill(z, x);
}

// Part 2: the bends, the sway, the module's Update.
constexpr uint32_t O_UPDATE = 0x0047bcc0, O_UPDATE_BENDS = 0x0047f150, O_BEND_UPDATE = 0x0047f200,
                   O_BEND_HUMAN = 0x0047f4e0, O_BEND_CAR = 0x0047f730, O_BEND = 0x0047fae0, O_CARS = 0x0089bd34;
using T_Int = void(OT *)(void *, int);
using T_IntBool = bool(OT *)(void *, int);
using T_Ptr = void(OT *)(void *, void *);
using T_Bend = void(OT *)(void *, const S_vector *, float, float, float, float, float, float, uint32_t);
void CallUpdate(int time)
{
    if (g_side)
        OriginalAt<T_Int>(O_UPDATE)(g_origDc, time);
    else
        g_portDc->Update(time);
}
void CallUpdateBends(int time)
{
    if (g_side)
        OriginalAt<T_Int>(O_UPDATE_BENDS)(g_origDc + 4, time);
    else
        g_portDc->m_grid.UpdateBends(time);
}
bool CallBendUpdate(uint8_t *bend, int time)
{
    if (g_side)
        return OriginalAt<T_IntBool>(O_BEND_UPDATE)(bend, time);
    return reinterpret_cast<S_DecoratorBend *>(bend)->Update(time);
}
void CallBendHuman(uint8_t *human)
{
    if (g_side)
        OriginalAt<T_Ptr>(O_BEND_HUMAN)(g_origDc + 4, human);
    else
        g_portDc->m_grid.BendAround(reinterpret_cast<C_Human *>(human));
}
void CallBendCar(uint8_t *car)
{
    if (g_side)
        OriginalAt<T_Ptr>(O_BEND_CAR)(g_origDc + 4, car);
    else
        g_portDc->m_grid.BendAround(reinterpret_cast<C_Car *>(car));
}
void CallBend(const S_vector &pos, float dirX, float dirZ, float innerSq, float outerSq, float radius, float darken,
              bool fade)
{
    if (g_side)
        OriginalAt<T_Bend>(O_BEND)(g_origDc + 4, &pos, dirX, dirZ, innerSq, outerSq, radius, darken, fade);
    else
        g_portDc->m_grid.Bend(pos, dirX, dirZ, innerSq, outerSq, radius, darken, fade);
}

// The fake humans and cars (blocks: the original's offsets, the port's members).
constexpr size_t PORT_HUMAN_FRAME = offsetof(C_Actor, m_frame), PORT_HUMAN_VEHICLE = offsetof(C_Human, m_vehicle),
                 PORT_HUMAN_VELOCITY = offsetof(C_Human, m_velocity);
constexpr size_t PORT_VEHICLE = offsetof(C_Car, m_vehicle);
constexpr size_t PORT_ACTOR_POSITION = offsetof(C_Actor, m_position);
constexpr size_t PORT_CAR_SPEED = PORT_VEHICLE + offsetof(C_Vehicle, m_speed),
                 PORT_CAR_WHEEL_COUNT = PORT_VEHICLE + offsetof(C_Vehicle, m_wheelCount),
                 PORT_CAR_WHEELS = PORT_VEHICLE + offsetof(C_Vehicle, m_wheels),
                 PORT_CAR_VELOCITY = PORT_VEHICLE + offsetof(C_Vehicle, m_velocity),
                 PORT_CAR_TRACKS_L = PORT_VEHICLE + offsetof(C_Vehicle, m_tracksL),
                 PORT_CAR_TRACKS_R = PORT_VEHICLE + offsetof(C_Vehicle, m_tracksR);
// (A wheel's centre +0x40, contact +0x50, rolling direction +0xB0 in the original; g++ lays the port's out otherwise.)
constexpr size_t PORT_WHEEL_POS = offsetof(S_VehicleWheel, worldPos), PORT_WHEEL_CONTACT = offsetof(S_VehicleWheel, unknown050),
                 PORT_WHEEL_ROLL = offsetof(S_VehicleWheel, unknown0B0);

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
    OP_LOAD, OP_START, OP_FOLLOW, OP_REFILL, OP_TAKE, OP_SET_ON, OP_ASK, OP_SAMPLE, OP_FREE, OP_POKE, OP_DETAIL,
    OP_ACTORS, OP_BEND_HUMAN, OP_BEND_CAR, OP_BEND, OP_UPDATE_BENDS, OP_BEND_STEP, OP_UPDATE, OP_COUNT
};
const char *const OP_NAMES[] = {"Load", "Start", "Follow", "Refill", "Take", "SetOn", "Ask", "Sample", "Free", "Poke",
                                "Detail", "Actors", "BendHuman", "BendCar", "Bend", "UpdateBends", "BendStep",
                                "Update"};
struct S_DcOp {
    int kind = OP_FOLLOW;
    uint32_t a = 0, b = 0, c = 0, d = 0, e = 0;
};
struct S_DcCase {
    std::vector<uint32_t> materials;                    // (the ground's: the made sets' mostly)
    int gameFile = -1;                                  // (the game's files its loads use mostly; -1 made ones)
    int missEvery = 8;                                  // (one ray in n misses; 0 none)
    int failEvery = 0;                                  // (one model in n does not load; 0 none)
    bool detail = true;
    int firstPerson = 0;                                // 0 no, 1 yes, 2 by turns
    float groundY = 0.0f;
    std::vector<S_DcOp> ops;
};
int g_dcCases, g_dcOps, g_dcLoads, g_dcFollows, g_dcRefills, g_dcTakes;

// The game's decorations.bin and decorator_sl.bin files (HD2_DC_GAME).
struct S_GameFile {
    std::string name, decorations, light;
    std::vector<uint32_t> materials;
};
std::vector<S_GameFile> g_gameFiles;

S_DcCase RandomDcCase()
{
    S_DcCase c;
    S_Rng r(U32());
    if (!g_gameFiles.empty() && r.P(0.2))
        c.gameFile = r.I(0, int(g_gameFiles.size()) - 1);
    if (c.gameFile >= 0 && r.P(0.8)) {
        c.materials = g_gameFiles[size_t(c.gameFile)].materials;
    } else {
        for (int n = r.I(1, 5); n > 0; --n)
            c.materials.push_back(uint32_t(r.P(0.7) ? r.I(0, 8) : r.I(0, 120)));
    }
    if (r.P(0.2))
        c.materials.push_back(uint32_t(r.I(0, 255)));
    c.missEvery = r.P(0.6) ? r.I(3, 12) : r.P(0.5) ? 0 : 2;
    c.failEvery = r.P(0.6) ? 0 : r.I(2, 8);
    c.detail = r.P(0.85);
    c.firstPerson = r.I(0, 2);
    c.groundY = r.P(0.7) ? r.Q(-20, 20, 0.25f) : r.Q(-400, 400, 0.125f);
    c.ops.push_back({OP_LOAD, r.Next(), r.Next(), r.Next(), r.Next(), r.Next()});
    if (r.P(0.9))
        c.ops.push_back({OP_START, r.Next(), r.Next(), r.Next(), r.Next(), r.Next()});
    // (Part 2's: the soldiers and cars placed after Start mostly, then bends and updates.)
    if (r.P(0.7))
        c.ops.push_back({OP_ACTORS, r.Next(), r.Next(), r.Next(), r.Next(), r.Next()});
    for (int n = r.I(3, 36); n > 0; --n) {
        S_DcOp op;
        const int k = r.I(0, 159);
        op.kind = k < 3 ? OP_LOAD : k < 7 ? OP_START : k < 40 ? OP_FOLLOW : k < 48 ? OP_REFILL : k < 56 ? OP_TAKE
                  : k < 60 ? OP_SET_ON : k < 64 ? OP_ASK : k < 68 ? OP_SAMPLE : k < 70 ? OP_FREE : k < 80 ? OP_POKE
                  : k < 83 ? OP_DETAIL : k < 90 ? OP_ACTORS : k < 102 ? OP_BEND_HUMAN : k < 110 ? OP_BEND_CAR
                  : k < 122 ? OP_BEND : k < 136 ? OP_UPDATE_BENDS : k < 142 ? OP_BEND_STEP : OP_UPDATE;
        op.a = r.Next();
        op.b = r.Next();
        op.c = r.Next();
        op.d = r.Next();
        op.e = r.Next();
        c.ops.push_back(op);
    }
    return c;
}

// ---- decorations.bin and decorator_sl.bin ----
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
    void Text(uint16_t id, const std::string &s)
    {
        Begin(id);
        out += s;
        out += '\0';
        End();
    }
};
const char *const MODEL_NAMES[] = {"w_grass1", "W_Grass1", "w_flower", "w_kamen", "badmodel", "", "w_grass2",
                                   "decor\\w_mdtank", "w_ANIM", "w_anim2"};

// A set's chunk (`version` the file's); `cuts`: where a cut may go.
void MakeSet(S_Writer &w, S_Rng &r, int version, std::vector<size_t> &cuts, bool last)
{
    cuts.push_back(w.out.size());
    w.Begin(uint16_t(r.P(0.9) ? 0 : r.I(1, 5)));
    cuts.push_back(w.out.size());                                   // (its count cut short)
    const int decorators = r.P(0.85) ? r.I(0, 4) : r.I(0, 8);
    // (A count past the decorators only in the last set: in another the next set's bytes are read as a decorator's
    // chunk, its name unterminated in the original's buffer.)
    const int count = r.P(0.9) ? decorators : r.I(-1, last ? decorators + 2 : decorators);
    w.Put(count);
    if (version > 2)
        w.Put(r.P(0.6) ? 0.95f : r.P(0.5) ? 0.0f : r.Q(-4, 12, 0.125f));
    if (version > 8)
        w.Put(r.P(0.6) ? 0.5f : r.Q(-4, 12, 0.125f));
    float chance = 0.0f;
    for (int i = 0; i < decorators; ++i) {
        cuts.push_back(w.out.size());
        w.Text(uint16_t(r.P(0.9) ? 0 : r.I(1, 9)), MODEL_NAMES[r.I(0, 9)]);
        cuts.push_back(w.out.size());                               // (a decorator with its defaults)
        chance += r.P(0.8) ? r.Q(0, 60, 1.0f) : r.Q(-10, 120, 0.5f);
        w.Put(r.P(0.9) ? chance : r.Q(-10, 140, 0.5f));
        w.Put(uint8_t(r.P(0.8) ? r.I(0, 1) : r.I(2, 255)));
        if (version > 3)
            w.Put(r.P(0.7) ? 0.0f : r.Q(-8, 8, 0.25f));
        if (version > 4)
            w.Put(uint8_t(r.P(0.9) ? r.I(0, 1) : r.I(2, 255)));
        if (version > 5) {
            w.Put(r.P(0.6) ? 0 : r.P(0.9) ? r.I(1, 2) : r.I(-1, 5));
            w.Put(r.P(0.5) ? 0.2f : r.Q(-8, 8, 0.05f));
        }
        if (version > 6)
            w.Put(r.P(0.5) ? 1.0f : r.Q(-8, 8, 0.05f));
        if (version > 7)
            w.Put(uint8_t(r.P(0.8) ? r.I(0, 1) : r.I(2, 255)));
    }
    w.End();
}
std::string MadeDecorations(uint32_t seed, const S_DcCase &c)
{
    S_Rng r(seed);
    if (c.gameFile >= 0 && r.P(0.8))
        return g_gameFiles[size_t(c.gameFile)].decorations;
    S_Writer w;
    std::vector<size_t> cuts;
    const int version = r.P(0.6) ? 9 : r.I(0, 10);
    w.Begin(uint16_t(version));
    w.Put(r.P(0.8) ? r.I(1, 12) : r.I(-2, 16));
    w.Put(r.P(0.5) ? 0.5f : r.P(0.5) ? r.Q(1, 40, 0.125f) : r.Q(-4, 8, 0.25f));
    for (int n = r.I(0, 5); n > 0; --n) {
        cuts.push_back(w.out.size());
        const uint32_t material = r.P(0.8) && !c.materials.empty() ? c.materials[size_t(r.I(0, int(c.materials.size()) - 1))]
                                                                   : uint32_t(r.I(0, 120));
        w.Put(material);
        MakeSet(w, r, version, cuts, n == 1);
    }
    w.End();
    std::string bytes = w.out;
    // Cut short where a set or a decorator starts or after a decorator's name, perhaps with a few bytes more.
    if (r.P(0.08) && !cuts.empty()) {
        const size_t at = cuts[size_t(r.I(0, int(cuts.size()) - 1))];
        bytes.resize(at + size_t(r.P(0.5) ? 0 : r.I(1, 5)));
    }
    if (r.P(0.02))
        bytes.resize(size_t(r.I(0, 5)));
    return bytes;
}
// The light map: its size, cell and place, the bytes (always whole: a short map's tail is the heap's in the original).
std::string MadeLight(uint32_t seed, const S_DcCase &c)
{
    S_Rng r(seed);
    if (c.gameFile >= 0 && r.P(0.8))
        return g_gameFiles[size_t(c.gameFile)].light;
    S_Writer w;
    w.Begin(uint16_t(r.P(0.9) ? 1 : r.I(0, 5)));
    // (Mostly a big one about the origin: the grid's window inside it.)
    const bool big = r.P(0.6);
    const int width = big ? r.I(32, 96) : r.I(1, 24), height = big ? r.I(32, 96) : r.I(1, 24);
    const float cell = big ? r.Q(4, 16, 0.25f) : r.P(0.5) ? 1.0f : r.Q(1, 40, 0.125f);
    w.Put(width);
    w.Put(height);
    w.Put(cell);
    if (big) {
        w.Put(-float(width) * cell * 0.5f + r.Q(-8, 8, 0.5f));
        w.Put(-float(height) * cell * 0.5f + r.Q(-8, 8, 0.5f));
    } else {
        w.Put(r.P(0.5) ? r.Q(-40, 0, 0.5f) : r.Q(-400, 400, 0.25f));
        w.Put(r.P(0.5) ? r.Q(-40, 0, 0.5f) : r.Q(-400, 400, 0.25f));
    }
    w.Put(r.I(-5, 5));
    w.Put(r.I(-5, 5));
    for (int i = 0; i < width * height; ++i)
        w.Put(uint8_t(r.P(0.2) ? (r.P(0.5) ? 0 : 255) : r.I(0, 255)));
    w.End();
    return w.out;
}

// ---- the world ----
struct S_Level {
    uint8_t *level, *group, *material, *vertices;
    int count;
    std::string name;
};
struct S_DcBuilt {
    std::map<uint8_t *, std::vector<S_Level>> meshes;   // (a mesh's levels)
    int models = 0, firstPersonCalls = 0;
    bool detail = true;
    bool started = false;                               // (Start ran since the last Free)
    bool followed = false;                              // (Follow ran since the last Start)
    // Part 2: the player's soldier (null: none), the cars, the humans' stances, the tactical view.
    uint8_t *player = nullptr;
    std::vector<uint8_t *> cars;
    std::map<uint8_t *, int> stances;
    uint8_t *humanEffects = nullptr;
    bool tactical = false;
    uint32_t gameTime = 0;
};
S_DcBuilt g_dcBuilt[2];
const S_DcCase *g_dcCase;
const char *const MISSION = "DCTEST";

std::string FrameName(const void *frame)
{
    if (!frame)
        return "null";
    for (const S_FakeFrame &f : W().frames)
        if (f.bytes == frame)
            return f.name;
    return NameOf(reinterpret_cast<uint32_t>(frame));
}
// A vertex pointer as its level's name and offset.
std::string VertexName(const void *p)
{
    for (auto &m : g_dcBuilt[g_side].meshes)
        for (const S_Level &l : m.second) {
            const uint8_t *b = l.vertices;
            if (p >= b && p < b + 0x20 * size_t(l.count))
                return F("%s+%x", l.name.c_str(), unsigned(static_cast<const uint8_t *>(p) - b));
        }
    return NameOf(reinterpret_cast<uint32_t>(p));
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

// A loaded model's visual: an object visual mostly, its mesh's levels (vertices in the bound, some on the line the
// swaying vertices are picked by), each level's first face group's material.
void BuildModel(uint8_t *model, const std::string &name)
{
    S_DcBuilt &b = g_dcBuilt[g_side];
    const int n = b.models++;
    uint8_t *visual = NewFrame(FRAME_VISUAL, F("vis%d", n));
    AsFrame(visual)->m_name = W().frames.back().name.c_str();
    const uint32_t h = Hash(name.data(), name.size()) ^ uint32_t(n) * 0x9E3779B9u;
    W().frames.back().visualType = h % 6 ? uint32_t(I3DVISUAL_OBJECT) : uint32_t(I3DVISUAL_LMAP);
    LinkUnder(visual, model);
    uint8_t *mesh = Block(0x80);
    *reinterpret_cast<void ***>(mesh) = EngineVtable("I3D_mesh");
    Name(mesh, F("mesh%d", n));
    At<uint8_t *>(visual, 0x1E0) = mesh;
    At<int>(mesh, 0x40) = 1;
    // The bound (+0x1A0: min, +0x1B0: max), valid mostly.
    S_vector4 &lo = At<S_vector4>(visual, 0x1A0), &hi = At<S_vector4>(visual, 0x1B0);
    const uint32_t s = h * 2654435761u;
    lo = S_vector4{-float(s % 3) * 0.25f - 0.25f, 0.0f, -float((s >> 4) % 3) * 0.25f - 0.25f, 0.0f};
    hi = S_vector4{float((s >> 8) % 3) * 0.25f, float((s >> 12) % 4) * 0.25f + 0.25f, float((s >> 16) % 3) * 0.25f, 0.0f};
    if ((s >> 20) % 8 == 0) {                           // (a diagonal of 0: every vertex sways)
        lo.x = hi.x;
        lo.z = hi.z;
    }
    if ((s >> 24) % 6)
        At<uint32_t>(visual, 0x1D0) |= VISFLAGS_BOUND_VALID;
    const int levels = int(NextFake() % 3) + 1;
    At<uint32_t>(mesh, 0x44) = uint32_t(levels);
    std::vector<S_Level> &list = b.meshes[mesh];
    for (int l = 0; l < levels; ++l) {
        S_Level lv;
        lv.name = F("level%d.%d", n, l);
        lv.level = Block(0x80);
        *reinterpret_cast<void ***>(lv.level) = EngineVtable("I3D_mesh_level");
        Name(lv.level, lv.name);
        lv.count = int(NextFake() % 9);
        At<int>(lv.level, 0x54) = lv.count;
        lv.vertices = Block(0x20 * size_t(lv.count) + 0x20);
        Name(lv.vertices, lv.name + " vertices");
        for (int v = 0; v < lv.count; ++v) {
            float *p = reinterpret_cast<float *>(lv.vertices + 0x20 * v);
            const uint32_t k = NextFake() % 5;
            const float t = float(NextFake() % 9) * 0.125f;
            // On the line through the top corner along the xz diagonal (or near it), or anywhere in the box.
            p[0] = hi.x + (lo.x - hi.x) * t;
            p[1] = hi.y;
            p[2] = hi.z + (lo.z - hi.z) * t;
            if (k == 1) {
                p[1] -= float(NextFake() % 4) * 0.05f;
            } else if (k >= 2) {
                p[0] = lo.x + (hi.x - lo.x) * float(NextFake() % 9) * 0.125f;
                p[1] = lo.y + (hi.y - lo.y) * float(NextFake() % 9) * 0.125f;
                p[2] = lo.z + (hi.z - lo.z) * float(NextFake() % 9) * 0.125f;
            }
            p[3] = float(NextFake() % 7);
            for (int w = 4; w < 8; ++w)
                p[w] = float(NextFake() % 100) * 0.01f;
        }
        lv.group = Block(0x20);
        *reinterpret_cast<void ***>(lv.group) = EngineVtable("I3D_face_group");
        Name(lv.group, lv.name + " group");
        lv.material = Block(0x40);
        *reinterpret_cast<void ***>(lv.material) = EngineVtable("I3D_material");
        Name(lv.material, lv.name + " material");
        At<uint32_t>(lv.material, 8) = NextFake() & 0xFFFF;
        At<uint8_t *>(lv.group, 4) = lv.material;
        list.push_back(lv);
    }
}

void SetUpDcAnswers()
{
    // The model cache: a model's visual made, or not found (the case's every n-th, and every "bad" name).
    g_answers["C_ResourceCache<I3D_model>::OpenInto"] = [](const std::vector<uint32_t> &a) {
        const char *name = reinterpret_cast<const char *>(a[2]);
        const std::string n = name ? name : "";
        if (n.find("bad") != std::string::npos ||
            (g_dcCase && g_dcCase->failEvery && NextFake() % uint32_t(g_dcCase->failEvery) == 0))
            return uint32_t(I3DERR_NOFILE);
        BuildModel(reinterpret_cast<uint8_t *>(a[1]), n);
        return uint32_t(I3D_OK);
    };
    g_answers["I3D_mesh::GetLevel"] = [](const std::vector<uint32_t> &a) {
        auto &m = g_dcBuilt[g_side].meshes;
        auto it = m.find(reinterpret_cast<uint8_t *>(a[0]));
        return it != m.end() && a[1] < it->second.size() ? reinterpret_cast<uint32_t>(it->second[a[1]].level) : 0u;
    };
    auto level = [](uint32_t p) -> const S_Level * {
        for (auto &m : g_dcBuilt[g_side].meshes)
            for (const S_Level &l : m.second)
                if (reinterpret_cast<uint32_t>(l.level) == p)
                    return &l;
        return nullptr;
    };
    g_answers["I3D_mesh_level::GetFaceGroup"] = [level](const std::vector<uint32_t> &a) {
        const S_Level *l = level(a[0]);
        return l && a[1] == 0 ? reinterpret_cast<uint32_t>(l->group) : 0u;
    };
    g_answers["I3D_mesh_level::GetVertices"] = [level](const std::vector<uint32_t> &a) {
        const S_Level *l = level(a[0]);
        return l ? reinterpret_cast<uint32_t>(l->vertices) : 0u;
    };
    // The ground below a cell: a miss now and then; else a volume of a material of the case's (or another), the hit
    // at about the case's height, its normal up mostly, or tilted (about the sets' slopes).
    g_answers["CollisionRayTest"] = [](const std::vector<uint32_t> &a) {
        if (!g_dcCase)
            return 0u;
        const S_DcCase &c = *g_dcCase;
        if (c.missEvery && NextFake() % uint32_t(c.missEvery) == 0)
            return 0u;
        const S_vector &from = *reinterpret_cast<const S_vector *>(a[0]);
        const uint32_t k = NextFake();
        const float y = c.groundY + float(k % 7) * 0.125f;
        if (S_vector *hit = reinterpret_cast<S_vector *>(a[2]))
            *hit = S_vector(from.x, y, from.z);
        if (S_vector *n = reinterpret_cast<S_vector *>(a[3])) {
            static const S_vector normals[] = {S_vector(0.0f, 1.0f, 0.0f), S_vector(0.0f, 1.0f, 0.0f),
                                               S_vector(0.0f, 1.0f, 0.0f), S_vector(0.31224990f, 0.95f, 0.0f),
                                               S_vector(0.0f, 0.96f, 0.28f), S_vector(0.6f, 0.8f, 0.0f),
                                               S_vector(0.0f, 0.5f, 0.8660254f), S_vector(0.0f, 0.0f, 1.0f),
                                               S_vector(0.1f, 0.9899495f, 0.1f)};
            *n = normals[(k >> 4) % 9];
        }
        uint8_t *volume = Block(sizeof(S_CollisionVolume) + 0x40);
        const uint32_t m = (k >> 8) % 8 == 0 || c.materials.empty() ? (k >> 12) % 256
                                                                     : c.materials[(k >> 12) % c.materials.size()];
        At<uint32_t>(volume, 0) = m << 24 | (k >> 20 & 0xF);
        Name(volume, F("volume material %u", m));
        return reinterpret_cast<uint32_t>(volume);
    };
    g_answers["C_GameProfile::GetDetailSettings"] = [](const std::vector<uint32_t> &) {
        static uint8_t *settings[2];
        if (!settings[g_side])
            settings[g_side] = static_cast<uint8_t *>(std::calloc(1, 0x40));
        Name(settings[g_side], "detail settings");
        return reinterpret_cast<uint32_t>(settings[g_side]);
    };
    g_answers["C_PlayerOptions::IsEnabled"] = [](const std::vector<uint32_t> &) {
        return uint32_t(g_dcBuilt[g_side].detail);
    };
    g_answers["C_game::IsFirstPersonView"] = [](const std::vector<uint32_t> &) {
        const int k = g_dcCase ? g_dcCase->firstPerson : 0;
        return uint32_t(k == 2 ? (g_dcBuilt[g_side].firstPersonCalls++ & 1) : k);
    };
    // The player's soldier (the case's, or none), its stance; the camera's human effects, tactical or not.
    g_answers["C_Team::GetActivePlayer"] = [](const std::vector<uint32_t> &) {
        return reinterpret_cast<uint32_t>(g_dcBuilt[g_side].player);
    };
    g_answers["C_Human::GetStance"] = [](const std::vector<uint32_t> &a) {
        const auto &m = g_dcBuilt[g_side].stances;
        const auto it = m.find(reinterpret_cast<uint8_t *>(a[0]));
        return uint32_t(it == m.end() ? 0 : it->second);
    };
    g_answers["GetCameraModule"] = [](const std::vector<uint32_t> &) {
        return reinterpret_cast<uint32_t>(W().cameraModule);
    };
    g_answers["C_CameraModule::GetHumanEffects"] = [](const std::vector<uint32_t> &) {
        S_DcBuilt &b = g_dcBuilt[g_side];
        if (!b.humanEffects) {
            b.humanEffects = Block(0x40);
            Name(b.humanEffects, "human effects");
        }
        return reinterpret_cast<uint32_t>(b.humanEffects);
    };
    g_answers["C_CameraHumanEffects::IsTactical"] = [](const std::vector<uint32_t> &) {
        return uint32_t(g_dcBuilt[g_side].tactical);
    };
}

// ---- the dumps ----
std::string FieldText(uint8_t *base, const S_Field &f)
{
    const uint8_t *p = FieldAt(base, f);
    switch (f.kind) {
    case 'b': return F("%s %d", f.name, int(*p));
    case 'B': return F("%s %d", f.name, int(*p != 0));       // (a file's byte: the original keeps it, the port a bool)
    case 'i': return F("%s %d", f.name, *reinterpret_cast<const int *>(p));
    case 'f': return F("%s %08x", f.name, *reinterpret_cast<const uint32_t *>(p));
    default: return F("%s %s", f.name, *reinterpret_cast<void *const *>(p) ? "set" : "null");
    }
}
// A decorator's place: "set i dec j" (or its pointer's name).
std::string DecoratorName(uint8_t *d)
{
    const std::vector<uint8_t *> sets = Sets();
    for (size_t i = 0; i < sets.size(); ++i)
        if (sets[i]) {
            const std::vector<uint8_t *> ds = Decorators(sets[i]);
            for (size_t j = 0; j < ds.size(); ++j)
                if (ds[j] == d)
                    return F("set %d dec %d", int(i), int(j));
        }
    return NameOf(reinterpret_cast<uint32_t>(d));
}
std::string PoolIndex(uint8_t *p)
{
    if (!p)
        return "null";
    const std::vector<uint8_t *> pools = Pools();
    for (size_t i = 0; i < pools.size(); ++i)
        if (pools[i] == p)
            return F("pool%d", int(i));
    return NameOf(reinterpret_cast<uint32_t>(p));
}
std::string ModelText(uint8_t *model)
{
    if (!model)
        return "null";
    I3D_frame *f = AsFrame(model);
    std::string s = FrameName(model) + F(" on %d flags %08x pos ", int(f->m_frameFlags & 1), f->m_frameFlags) +
                    WordsText(&f->m_localMatrix.m[3][0], 3) + " scale " + WordsText(&f->m_scale, 3) + " rot " +
                    WordsText(&f->m_rot, 4) + " z " + WordsText(&f->m_localMatrix.m[2][0], 3) +
                    F(" data %08x parent %s", uint32_t(reinterpret_cast<uintptr_t>(f->m_data)),
                      FrameName(f->m_parent).c_str());
    if (I3D_frame *v = f->m_firstChild)
        s += " child " + FrameName(v);
    return s;
}
void StateText(std::vector<std::string> &out)
{
    std::string m = "  dc";
    for (const S_Field &f : MODULE_FIELDS)
        m += " " + FieldText(Mod(), f);
    m += F(" enabled %d", int(Enabled()));
    out.push_back(m);
    // The models' materials' flags (TakeModel sets the trace flag), by level name.
    std::vector<std::string> materials;
    for (const auto &mesh : g_dcBuilt[g_side].meshes)
        for (const S_Level &lv : mesh.second)
            materials.push_back(F(" %s %08x %08x", lv.name.c_str(), At<uint32_t>(lv.material, 8),
                                  Hash(lv.vertices, 0x20 * size_t(lv.count))));
    std::sort(materials.begin(), materials.end());
    std::string ms = "  materials";
    for (const std::string &s : materials)
        ms += s;
    out.push_back(ms);
    if (const uint8_t *map = LightMap()) {
        const int w = GridInt("lightWidth"), h = GridInt("lightHeight");
        out.push_back(F("  light map hash %08x", Hash(map, size_t(std::max(0, w * h)))));
    }
    const std::vector<uint8_t *> sets = Sets();
    for (size_t i = 0; i < sets.size(); ++i) {
        uint8_t *set = sets[i];
        if (!set)
            continue;
        out.push_back(F("  set %d slope %08x cover %08x", int(i), Word(SetFloat(set, 0)), Word(SetFloat(set, 1))));
        for (uint8_t *d : Decorators(set)) {
            std::string t = "    dec " + DecoratorModel(d) + " " + PoolIndex(DecoratorPool(d));
            for (const S_Field &f : DECORATOR_FIELDS)
                t += " " + FieldText(d, f);
            t += " mesh " + NameOf(reinterpret_cast<uint32_t>(DecoratorMesh(d)));
            if (uint8_t *mesh = DecoratorMesh(d))
                t += F(" refs %d", At<int>(mesh, 0x40));
            out.push_back(t);
            const std::vector<uint8_t *> vs = DecoratorVertices(d);
            const std::vector<S_vector4> rest = DecoratorRest(d);
            if (!vs.empty() || !rest.empty()) {
                std::string v = F("      sway %d:", int(vs.size()));
                for (uint8_t *p : vs)
                    v += " " + VertexName(p);
                v += F(" rest %d:", int(rest.size()));
                for (const S_vector4 &r : rest)
                    v += " " + WordsText(&r, 4);
                out.push_back(v);
            }
        }
    }
    const std::vector<uint8_t *> pools = Pools();
    for (size_t i = 0; i < pools.size(); ++i) {
        std::string t = F("  pool%d ", int(i)) + PoolName(pools[i]) + ":";
        for (uint8_t *model : PoolModels(pools[i]))
            t += " " + ModelText(model) + ";";
        out.push_back(t);
    }
    std::string an = "  animated";
    for (uint8_t *d : Animated())
        an += " " + DecoratorName(d);
    out.push_back(an + F(" bends %d", int(Bends().size())));
    // The bends, in order: the model, every field, the cell (row and column).
    S_DecoratorCell **grid = Cells();
    const int rows = GridInt("sizeX"), cols = GridInt("sizeZ");
    for (uint8_t *bend : Bends()) {
        std::string t = "  bend " + FrameName(At<uint8_t *>(bend, 0)) + " " + WordsText(bend + 4, 7);
        const S_DecoratorCell *cell = At<S_DecoratorCell *>(bend, 0x20);
        std::string where = NameOf(reinterpret_cast<uint32_t>(cell));
        if (grid && cell)
            for (int z = 0; z < rows; ++z)
                if (cell >= grid[z] && cell < grid[z] + cols)
                    where = F("cell %d %d", z, int(cell - grid[z]));
        out.push_back(t + " " + where);
    }
    // The cells, a row a line (a hash past 8 cells a row).
    S_DecoratorCell **cells = Cells();
    if (!cells)
        return;
    const int sx = GridInt("sizeX"), sz = GridInt("sizeZ");
    const std::vector<uint8_t *> bends = Bends();
    for (int z = 0; z < sx; ++z) {
        std::string row;
        for (int x = 0; x < sz; ++x) {
            const S_DecoratorCell &cell = cells[z][x];
            std::string bendName = "-";
            if (cell.bend) {
                const auto it = std::find(bends.begin(), bends.end(), reinterpret_cast<uint8_t *>(cell.bend));
                bendName = it == bends.end() ? NameOf(reinterpret_cast<uint32_t>(cell.bend)) : F("bend%d", int(it - bends.begin()));
            }
            row += F(" [%d %d %s %d] ", cell.set, cell.decorator, bendName.c_str(), int(cell.bending)) +
                   ModelText(reinterpret_cast<uint8_t *>(cell.model));
        }
        out.push_back(sz > 8 ? F("  row %d hash %08x", z, Hash(row.data(), row.size())) : F("  row %d", z) + row);
    }
}

// ---- the steps ----
float PickFloat(uint32_t x, float lo, float hi)
{
    return lo + (hi - lo) * float(x % 1001) * 0.001f;
}
// The viewer's last place (followed by small moves mostly).
S_vector g_viewer[2];

// (With a light map: the cells' places inside it only. Off it SampleLight reads past the map, the heap's bytes:
// the game's maps cover their ground.) A place SampleLight reads within the map.
bool InsideLight(float x, float z)
{
    if (!LightMap())
        return true;
    const int w = GridInt("lightWidth"), h = GridInt("lightHeight");
    const float cell = GridFloat("lightCell");
    if (w < 2 || h < 2 || !(cell > 0.0f))
        return false;
    const float u = x - GridFloat("lightX"), v = z - GridFloat("lightZ");
    const float inv = 1.0f / cell;
    if (!(u >= 0.0f) || !(v >= 0.0f) || !(inv * u < 1e9f) || !(inv * v < 1e9f))
        return false;
    const int column = static_cast<int>(inv * u), row = static_cast<int>(inv * v);
    return column + 1 < w && row + 1 < h;
}
// The window of cells centred on cell (cx, cz): its corners (a cell's jitter, 0.375 at most, inside a half).
bool WindowInside(int cx, int cz)
{
    if (!LightMap())
        return true;
    const int sx = GridInt("sizeX"), sz = GridInt("sizeZ");
    const float cell = GridFloat("cell");
    const float x0 = (float(cx - sx / 2) - 0.5f) * cell, x1 = (float(cx - sx / 2 + sx - 1) + 0.5f) * cell;
    const float z0 = (float(cz - sz / 2) - 0.5f) * cell, z1 = (float(cz - sz / 2 + sz - 1) + 0.5f) * cell;
    return InsideLight(x0, z0) && InsideLight(x0, z1) && InsideLight(x1, z0) && InsideLight(x1, z1);
}
// The grid's cell of a place (Follow's: truncated, one less below 0).
int CellOf(float v)
{
    const float inv = 1.0f / GridFloat("cell");
    int c = static_cast<int>(v * inv);
    if (v < 0.0f)
        --c;
    return c;
}

// ---- part 2: the soldiers and cars ----
// A place near one of the cells' models mostly (else the viewer's), a little above or below.
S_vector NearModel(S_Rng &r, I3D_frame **picked = nullptr)
{
    std::vector<uint8_t *> models;
    if (S_DecoratorCell **cells = Cells()) {
        const int sx = GridInt("sizeX"), sz = GridInt("sizeZ");
        for (int z = 0; z < sx; ++z)
            for (int x = 0; x < sz; ++x)
                if (cells[z][x].model)
                    models.push_back(reinterpret_cast<uint8_t *>(cells[z][x].model));
    }
    S_vector p = g_viewer[g_side];
    if (!models.empty() && r.P(0.85)) {
        I3D_frame *f = AsFrame(models[size_t(r.I(0, int(models.size()) - 1))]);
        p = S_vector(f->m_localMatrix.m[3][0], f->m_localMatrix.m[3][1], f->m_localMatrix.m[3][2]);
        if (picked)
            *picked = f;
    }
    const int k = r.I(0, 9);
    if (k < 2)                                          // (on it)
        return p;
    const float step = k < 7 ? 0.03125f : 0.25f;        // (within half a metre mostly)
    p.x += r.Q(-16, 16, step);
    p.y += r.Q(-8, 8, 0.0625f);
    p.z += r.Q(-16, 16, step);
    return p;
}
// A frame's place (its world matrix made again from the local one).
void PlaceFrame(uint8_t *frame, const S_vector &p)
{
    I3D_frame *f = AsFrame(frame);
    f->m_localMatrix.m[3][0] = p.x;
    f->m_localMatrix.m[3][1] = p.y;
    f->m_localMatrix.m[3][2] = p.z;
    f->m_frameFlags &= ~uint32_t(FRMFLAGS_WMATRIX_VALID);
}
void PutVector4(uint8_t *base, size_t off, const S_vector4 &v) { std::memcpy(base + off, &v, sizeof v); }
// A velocity: along the ground mostly, still, or nearly.
S_vector4 RandomVelocity(S_Rng &r)
{
    S_vector4 v = {0.0f, 0.0f, 0.0f, 0.0f};
    const int k = r.I(0, 9);
    if (k < 6) {
        v.x = r.Q(-40, 40, 0.125f);
        v.z = r.Q(-40, 40, 0.125f);
        v.y = r.P(0.3) ? r.Q(-8, 8, 0.25f) : 0.0f;
    } else if (k < 8) {                                 // (about the square's 1e-8)
        static const float tiny[] = {1e-4f, 9.9e-5f, 1.01e-4f, 5e-5f, 0.0f};
        v.x = tiny[r.I(0, 4)];
        v.z = r.P(0.5) ? tiny[r.I(0, 4)] : 0.0f;
    } else if (k == 8) {
        v.y = r.Q(-8, 8, 0.25f);
    }
    return v;
}
// A soldier: its frame near the models, a velocity, a stance (0 standing, 2 crouching, 1 else), in a vehicle or not.
uint8_t *NewHuman(S_Rng &r, const std::string &name)
{
    S_DcBuilt &b = g_dcBuilt[g_side];
    uint8_t *h = Block(g_side ? 0x400 : sizeof(C_Human) + 16);
    Name(h, name);
    uint8_t *frame = NewFrame(FRAME_MODEL, name + " frame");
    AsFrame(frame)->m_name = W().frames.back().name.c_str();
    PlaceFrame(frame, NearModel(r));
    At<uint8_t *>(h, g_side ? 0x20 : PORT_HUMAN_FRAME) = frame;
    PutVector4(h, g_side ? 0x1B0 : PORT_HUMAN_VELOCITY, RandomVelocity(r));
    if (r.P(0.15)) {
        uint8_t *vehicle = Block(0x40);
        Name(vehicle, name + " vehicle");
        At<uint8_t *>(h, g_side ? 0x160 : PORT_HUMAN_VEHICLE) = vehicle;
    }
    b.stances[h] = r.P(0.9) ? r.I(0, 2) : r.I(-1, 4);
    return h;
}
// A vector of `n` items of `size` bytes: the original's (MSVC6: an allocator byte, then begin, end, capacity) or the
// port's (g++: begin, end, capacity).
void FakeVector(uint8_t *at, int n, size_t size)
{
    uint8_t *items = Block(size * size_t(n) + 4);
    uint8_t **v = reinterpret_cast<uint8_t **>(g_side ? at + 4 : at);
    v[0] = items;
    v[1] = v[2] = items + size * size_t(n);
}
// A car: its speed, its wheels about the models (two an axle; their centres, contact points and rolling directions),
// its velocity, tracks or none.
#ifdef HD2_DEDICATED   // (the server's C_Car is 0x20 shorter from before its wheel count on)
constexpr size_t CAR_SHORTER = 0x20;
#else
constexpr size_t CAR_SHORTER = 0;
#endif
uint8_t *NewCar(S_Rng &r, int n)
{
    const bool o = g_side != 0;
    uint8_t *car = Block(o ? 0x1000 : sizeof(C_Car) + 16);
    Name(car, F("car%d", n));
    static const float speeds[] = {0.1f, 0.099999994f, 0.0f, -1.0f};
    const float speed = r.P(0.85) ? r.Q(1, 200, 0.125f) : speeds[r.I(0, 3)];
    At<float>(car, o ? 0x958 - CAR_SHORTER : PORT_CAR_SPEED) = speed;
    const int wheels = 2 * (r.P(0.1) ? 0 : r.I(1, 4));
    At<int>(car, o ? 0x850 - CAR_SHORTER : PORT_CAR_WHEEL_COUNT) = wheels;
    uint8_t **list = reinterpret_cast<uint8_t **>(Block(4 * size_t(wheels + 1)));
    // (The first wheel near a model: the others an axle's width and 1.5 m an axle away.)
    const float width = r.P(0.3) ? 1.0f : r.Q(4, 16, 0.125f);
    S_vector centre = NearModel(r);
    centre.x += width * 0.5f;
    for (int i = 0; i < wheels; ++i) {
        uint8_t *wheel = Block(std::max<size_t>(sizeof(S_VehicleWheel), 0x100));
        Name(wheel, F("car%d wheel%d", n, i));
        const float x = centre.x + (i % 2 ? width * 0.5f : -width * 0.5f), z = centre.z + float(i / 2) * 1.5f;
        const S_vector4 pos = {x, centre.y, z, 0.0f};
        PutVector4(wheel, o ? 0x40 : PORT_WHEEL_POS, pos);
        S_vector4 contact = pos;
        const int k = r.I(0, 9);
        if (k < 3) {                                    // (below the centre, a little behind or ahead)
            contact.y -= r.Q(1, 8, 0.0625f);
            contact.z += r.Q(-4, 4, 0.0625f);
        }
        else if (k >= 3 && k <= 5) {                    // (the axle's other wheel's centre, or a hair off it)
            contact.x = centre.x + (i % 2 ? -width * 0.5f : width * 0.5f);
            if (k == 4)
                contact.x += r.P(0.5) ? 1e-5f : -1e-5f;
            else if (k == 5)
                (r.P(0.5) ? contact.z : contact.y) += r.P(0.5) ? 1e-5f : -1e-5f;
        }
        PutVector4(wheel, o ? 0x50 : PORT_WHEEL_CONTACT, contact);
        S_vector roll = r.P(0.7) ? S_vector(0.0f, 0.0f, 1.0f) : S_vector(r.Q(-4, 4, 0.25f), 0.0f, r.Q(-4, 4, 0.25f));
        std::memcpy(wheel + (o ? 0xB0 : PORT_WHEEL_ROLL), &roll, sizeof roll);
        list[i] = wheel;
    }
    At<uint8_t **>(car, o ? 0xFF4 - CAR_SHORTER : PORT_CAR_WHEELS) = list;
    // Its place: about the wheels mostly; else at the grid's reach from its centre (Follow bends the cars within it).
    S_vector4 place = {centre.x, centre.y, centre.z, 1.0f};
    const int where = r.I(0, 9);
    if (where >= 6) {
        const float cell = GridFloat("cell");
        const float reach = static_cast<float>(GridInt("sizeX")) * cell * 0.5f;
        place.x = cell * static_cast<float>(GridInt("shiftX") + GridInt("originX"));
        place.z = static_cast<float>(GridInt("shiftZ") + GridInt("originZ")) * cell;
        const float k = where == 6 ? 1.0f : where == 7 ? 0.9f : where == 8 ? 1.1f : -1.0f;
        (r.P(0.5) ? place.x : place.z) += reach * k;
    }
    PutVector4(car, o ? 0x30 : PORT_ACTOR_POSITION, place);
    PutVector4(car, o ? 0x4A0 : PORT_CAR_VELOCITY, RandomVelocity(r));
    const int tracks = r.P(0.7) ? 0 : r.I(1, 3);
    const size_t trackSize = o ? 0x14 : sizeof(S_VehicleTrack);
    if (tracks & 1)
        FakeVector(car + (o ? 0x5FC : PORT_CAR_TRACKS_L), r.I(1, 4), trackSize);
    if (tracks & 2)
        FakeVector(car + (o ? 0x60C : PORT_CAR_TRACKS_R), r.I(1, 4), trackSize);
    return car;
}
// The cars' list: the original's vector, the port's g_cars.
void SetCars(const std::vector<uint8_t *> &cars)
{
    if (g_side) {
        uint32_t *v = OriginalAt<uint32_t *>(O_CARS);
        if (cars.empty()) {
            v[1] = v[2] = v[3] = 0;
            return;
        }
        uint8_t **list = reinterpret_cast<uint8_t **>(Block(4 * (cars.size() + 1)));
        std::copy(cars.begin(), cars.end(), list);
        v[1] = reinterpret_cast<uint32_t>(list);
        v[2] = v[3] = reinterpret_cast<uint32_t>(list + cars.size());
    } else {
        g_cars.clear();
        for (uint8_t *car : cars)
            g_cars.push_back(reinterpret_cast<C_Car *>(car));
    }
}

// The viewer moved for a Follow (small moves mostly); false (and why in `s`) when Follow is not given: no cells, a
// negative cell, the window off the light map.
bool MoveViewer(const S_DcOp &op, std::string &s)
{
    // (No cells: only a grid under a cell, Follow's first test returning.)
    if (!Cells() && GridInt("sizeX") >= 1) {
        s += " (no cells)";
        return false;
    }
    const float cell = GridFloat("cell");
    // (A negative cell: the parts of a cell gone through are negative, the refills' indices past the grid, on both
    // sides. The game's are positive.)
    if (cell < 0.0f) {
        s += " (a negative cell)";
        return false;
    }
    S_vector &v = g_viewer[g_side];
    const uint32_t k = op.a % 20;
    const float step = std::fabs(cell) > 1e-3f ? cell : 0.5f;
    if (k < 10) {                                   // (within the cell, or into the next)
        v.x += PickFloat(op.b, -1.5f, 1.5f) * step;
        v.z += PickFloat(op.c, -1.5f, 1.5f) * step;
    } else if (k < 15) {                            // (several cells)
        v.x += float(int(op.b % 9) - 4) * step + PickFloat(op.c, 0.0f, 1.0f) * step;
        v.z += float(int(op.d % 9) - 4) * step;
    } else if (k < 17) {                            // (exactly on a cell's edge)
        v.x = float(int(op.b % 41) - 20) * step;
        v.z = float(int(op.c % 41) - 20) * step;
    } else if (k < 19) {                            // (far off)
        v.x = PickFloat(op.b, -2000.0f, 2000.0f);
        v.z = PickFloat(op.c, -2000.0f, 2000.0f);
    } else {                                        // (back to the start)
        v.x = 0.0f;
        v.z = 0.0f;
    }
    if (LightMap()) {
        // (Moved to the map's middle when the window would leave it; not followed when it still would.)
        if (!WindowInside(CellOf(v.x), CellOf(v.z))) {
            const float lc = GridFloat("lightCell");
            v.x = GridFloat("lightX") + float(GridInt("lightWidth") - 1) * lc * PickFloat(op.e, 0.4f, 0.6f);
            v.z = GridFloat("lightZ") + float(GridInt("lightHeight") - 1) * lc * PickFloat(op.e >> 10, 0.4f, 0.6f);
            s += " (moved onto the light map)";
        }
        const int cx = CellOf(v.x), cz = CellOf(v.z);
        const int ox = GridInt("originX") + GridInt("shiftX"), oz = GridInt("originZ") + GridInt("shiftZ");
        const bool jump = std::abs(cx - ox) >= GridInt("sizeX") / 2 || std::abs(cz - oz) >= GridInt("sizeZ") / 2;
        if (!WindowInside(cx, cz) || (!jump && !WindowInside(ox, oz))) {
            s += " (off the light map)";
            return false;
        }
    }
    return true;
}

// A time step: the frames' mostly, a long pause now and then.
int TimeStep(S_Rng &r)
{
    return r.P(0.7) ? r.I(0, 100) : r.P(0.7) ? r.I(100, 2000) : r.I(2000, 20000);
}
// Bend reaches the cells (with none, only a grid under a cell); a cell of 1/16 m at least (the reach's loops).
bool CanBend(std::string &s)
{
    if (!Cells() && GridInt("sizeX") >= 1) {
        s += " (no cells)";
        return false;
    }
    const float cell = GridFloat("cell");
    if (cell > 0.0f && cell < 0.0625f) {
        s += " (a tiny cell)";
        return false;
    }
    return true;
}

// A model's z axis set (local and world: a unit one, a zero or tiny one), or its local matrix made stale.
std::string PokeAxis(I3D_frame *f, S_Rng &r)
{
    f->GetMatrix();                                     // (its world matrix made first)
    if (r.P(0.25)) {
        f->m_frameFlags &= ~uint32_t(FRMFLAGS_LMATRIX_VALID);
        return " " + FrameName(f) + " stale";
    }
    static const S_vector axes[] = {S_vector(0.0f, 0.0f, 1.0f), S_vector(0.0f, 0.0f, -1.0f),
                                    S_vector(1.0f, 0.0f, 0.0f), S_vector(0.0f, 0.0f, 0.0f),
                                    S_vector(1e-5f, 0.0f, 0.0f), S_vector(0.0f, 0.0f, -1e-5f),
                                    S_vector(0.0f, -1e-5f, 0.0f), S_vector(-1e-5f, 0.0f, 1e-5f),
                                    S_vector(-1e-5f, 0.0f, 0.0f), S_vector(0.0f, 0.0f, 1e-5f)};
    const S_vector a = axes[r.I(0, 9)];
    for (int i = 0; i < 3; ++i) {
        f->m_localMatrix.m[2][i] = (&a.x)[i];
        f->m_worldMatrix.m[2][i] = (&a.x)[i];
    }
    return " " + FrameName(f) + " axis " + WordsText(&a, 3);
}

std::string RunOp(const S_DcCase &c, const S_DcOp &op)
{
    S_DcBuilt &b = g_dcBuilt[g_side];
    std::string s = OP_NAMES[op.kind];
    switch (op.kind) {
    case OP_LOAD: {
        ++g_dcLoads;
        const std::string key = Lower(std::string("missions\\") + MISSION + "\\decorations.bin");
        const std::string lightKey = Lower(std::string("missions\\") + MISSION + "\\decorator_sl.bin");
        // (After Start, freed first and started again after, as the game does (C_GEffectsModule's reload): a set
        // replaced under the animated list leaves it dangling, on both sides.)
        const bool restart = b.started;
        if (restart) {
            CallFree();
            b.started = false;
            s += " (freed first)";
        }
        if (op.b % 40 == 0) {
            g_overrides.erase(key);
            s += " (no decorations)";
        } else {
            const std::string bytes = MadeDecorations(op.a, c);
            g_overrides[key] = bytes;
            s += F(" %u bytes hash %08x", unsigned(bytes.size()), Hash(bytes.data(), bytes.size()));
        }
        if (op.c % 6 == 0) {
            g_overrides.erase(lightKey);
            s += " (no light map)";
        } else {
            const std::string bytes = MadeLight(op.d, c);
            g_overrides[lightKey] = bytes;
            s += F(" light %u bytes hash %08x", unsigned(bytes.size()), Hash(bytes.data(), bytes.size()));
        }
        CallLoad();
        if (restart && GridInt("sizeX") <= 14) {
            CallStart();
            b.started = true;
            b.followed = false;
            s += " (started again)";
        }
        return s;
    }
    case OP_START: {
        if (Cells())
            return s + " (cells kept)";
        // (The game's grids made small: 40 to 87 cells a side is 1,600 to 7,500 refills a move.)
        int &sx = GridInt("sizeX"), &sz = GridInt("sizeZ");
        if (sx > 14 || op.a % 10 == 0) {
            sx = sz = int(op.b % 15) - 1;
            s += F(" (size %d)", sx);
        }
        b.detail = op.c % 6 != 0;
        CallStart();
        b.started = true;
        b.followed = false;
        return s + F(" detail %d", int(b.detail));
    }
    case OP_FOLLOW: {
        ++g_dcFollows;
        if (!MoveViewer(op, s))
            return s;
        const S_vector &v = g_viewer[g_side];
        CallFollow(v.x, v.z);
        b.followed = true;
        return s + F(" %08x %08x", Word(v.x), Word(v.z));
    }
    case OP_REFILL: {
        ++g_dcRefills;
        const int sx = GridInt("sizeX"), sz = GridInt("sizeZ");
        if (!Cells() || sx < 1)
            return s + " (no cells)";
        if (GridFloat("cell") < 0.0f)
            return s + " (a negative cell)";
        // (After a Follow: the first after Start is a far one, its RefillAll setting the window's shift (Init keeps
        // the last grid's, maybe past this one's size).)
        if (!b.followed)
            return s + " (not followed)";
        const int z = int(op.a % uint32_t(sx)), x = int(op.b % uint32_t(sz));
        if (!WindowInside(GridInt("originX") + GridInt("shiftX"), GridInt("originZ") + GridInt("shiftZ")))
            return s + " (off the light map)";
        CallRefill(z, x);
        return s + F(" %d %d", z, x);
    }
    case OP_TAKE: {
        ++g_dcTakes;
        // (After Start only: before it the decorators have no pool, on both sides.)
        if (!b.started)
            return s + " (not started)";
        const std::vector<uint8_t *> sets = Sets();
        std::vector<unsigned> live;
        for (size_t i = 0; i < sets.size(); ++i)
            if (sets[i])
                live.push_back(unsigned(i));
        const unsigned set = op.a % 5 == 0 ? op.a % 300u
                             : !live.empty() ? live[op.a % live.size()] : sets.empty() ? 0u : unsigned(op.a % sets.size());
        int decorator = -7;
        bool rr = false, align = true;
        float height = -3.0f;
        uint8_t *model = CallTake(set, int(op.b), &decorator, &rr, &height, &align);
        // (The flags compared as bools: the original passes on the file's bytes.)
        s += F(" %u: %s decorator %d rotation %d height %08x align %d", set, FrameName(model).c_str(), decorator,
               int(*reinterpret_cast<uint8_t *>(&rr) != 0), Word(height), int(*reinterpret_cast<uint8_t *>(&align) != 0));
        if (model && op.c % 3 != 0) {
            CallReturn(int(set), model, decorator);
            s += " returned";
        }
        return s;
    }
    case OP_SET_ON: {
        if (op.b % 4 == 0)
            Enabled() = uint8_t(op.c & 1);
        CallSetOn(op.a & 1);
        return s + F(" %d enabled %d", int(op.a & 1), int(Enabled()));
    }
    case OP_ASK: {
        const unsigned material = op.a % 4 == 0 ? op.a : op.a % 130;
        const float cover = CallGroundCover(material);
        const float slope = CallMinSlope(material);
        return s + F(" %u cover %08x slope %08x", material, Word(cover), Word(slope));
    }
    case OP_SAMPLE: {
        // (Inside the map: past its last row or column the original reads the heap.)
        float x = PickFloat(op.a, -50.0f, 50.0f), z = PickFloat(op.b, -50.0f, 50.0f);
        if (LightMap()) {
            const int w = GridInt("lightWidth"), h = GridInt("lightHeight");
            const float cell = GridFloat("lightCell");
            if (w < 2 || h < 2 || !(cell > 0.0f))
                return s + " (map too small)";
            const float x0 = GridFloat("lightX"), z0 = GridFloat("lightZ");
            x = x0 + PickFloat(op.d, 0.0f, float(w - 1)) * cell;
            z = z0 + PickFloat(op.e, 0.0f, float(h - 1)) * cell;
            if (op.c % 7 == 0) {                        // (a cell's corner exactly)
                x = x0 + float(op.d % uint32_t(w - 1)) * cell;
                z = z0 + float(op.e % uint32_t(h - 1)) * cell;
            }
            // (Past the last full cell, by rounding or at its far edge: not given.)
            const float inv = 1.0f / cell;
            const int col = static_cast<int>(inv * (x - x0));
            const int row = static_cast<int>(inv * (z - z0));
            if (x - x0 < 0.0f || z - z0 < 0.0f || col < 0 || row < 0 || col >= w - 1 || row >= h - 1)
                return s + " (off the map)";
        }
        const float v = CallSample(x, z);
        return s + F(" %08x %08x: %08x", Word(x), Word(z), Word(v));
    }
    case OP_FREE:
        CallFree();
        b.started = false;
        return s;
    case OP_DETAIL:
        b.detail = op.a & 1;
        return s + F(" %d", int(b.detail));
    case OP_ACTORS: {
        // The player's soldier (or none), the cars (or none), the tactical view.
        S_Rng r(op.a);
        b.player = r.P(0.3) ? nullptr : NewHuman(r, "player");
        b.tactical = r.P(0.15);
        b.cars.clear();
        const int cars = r.P(0.5) ? 0 : r.I(1, 3);
        for (int i = 0; i < cars; ++i)
            b.cars.push_back(NewCar(r, i));
        SetCars(b.cars);
        if (b.player)
            s += F(" player stance %d", b.stances[b.player]);
        return s + F(" cars %d tactical %d", cars, int(b.tactical));
    }
    case OP_BEND_HUMAN: {
        if (!CanBend(s))
            return s;
        S_Rng r(op.a);
        uint8_t *human = b.player && r.P(0.6) ? b.player : NewHuman(r, F("human%u", op.b % 100));
        CallBendHuman(human);
        return s + " " + NameOf(reinterpret_cast<uint32_t>(human)) + F(" stance %d", b.stances[human]);
    }
    case OP_BEND_CAR: {
        if (!CanBend(s))
            return s;
        S_Rng r(op.a);
        uint8_t *car = !b.cars.empty() && r.P(0.6) ? b.cars[size_t(r.I(0, int(b.cars.size()) - 1))]
                                                   : NewCar(r, 10 + int(op.b % 100));
        CallBendCar(car);
        return s + " " + NameOf(reinterpret_cast<uint32_t>(car));
    }
    case OP_BEND: {
        // Directly: a place near the models, a direction (still or nearly too), the game's rings mostly.
        if (!CanBend(s))
            return s;
        S_Rng r(op.a);
        I3D_frame *nearest = nullptr;
        const S_vector pos = NearModel(r, &nearest);
        if (nearest && r.P(0.3))                        // (its axes unit, zero or tiny)
            s += PokeAxis(nearest, r);
        const S_vector4 dir = RandomVelocity(r);
        static const float inner[] = {0.0625f, 0.09f, 0.25f, 0.5625f, 5.76f};
        static const float outer[] = {0.16f, 0.25f, 0.36f, 1.0f, 6.25f};
        const float innerSq = r.P(0.9) ? inner[r.I(0, 4)] : r.Q(0, 40, 0.125f);
        const float outerSq = r.P(0.9) ? outer[r.I(0, 4)] : r.Q(0, 40, 0.125f);
        const float radius = r.P(0.8) ? (r.P(0.5) ? 3.0f : 0.8f) : r.Q(0, 24, 0.125f);
        const float darken = r.P(0.7) ? 0.75f : r.Q(0, 12, 0.125f);
        const bool fade = r.P(0.4);
        CallBend(pos, dir.x, dir.z, innerSq, outerSq, radius, darken, fade);
        return s + F(" at %s dir %08x %08x rings %08x %08x radius %08x darken %08x fade %d",
                     WordsText(&pos, 3).c_str(), Word(dir.x), Word(dir.z), Word(innerSq), Word(outerSq), Word(radius),
                     Word(darken), int(fade));
    }
    case OP_UPDATE_BENDS: {
        // (Sometimes many long steps: the springs swung out, under a degree.)
        S_Rng r(op.a);
        const int repeat = r.P(0.15) ? r.I(10, 40) : 1;
        const int time = repeat > 1 && r.P(0.5) ? r.I(2000, 20000) : TimeStep(r);
        for (int n = 0; n < repeat; ++n)
            CallUpdateBends(time);
        return s + F(" %d x%d", time, repeat);
    }
    case OP_BEND_STEP: {
        // One bend's Update directly (one done stays in the list).
        const std::vector<uint8_t *> bends = Bends();
        if (bends.empty())
            return s + " (no bends)";
        S_Rng r(op.a);
        const size_t i = op.b % bends.size();
        if (r.P(0.4))
            s += PokeAxis(At<I3D_frame *>(bends[i], 0), r);
        const int time = TimeStep(r);
        const bool going = CallBendUpdate(bends[i], time);
        return s + F(" bend%d %d: %d", int(i), time, int(going));
    }
    case OP_UPDATE: {
        // The game's time on; the camera and the player's soldier moved as for a Follow. (Not updated when Update
        // would follow where a Follow is not given.)
        S_Rng r(op.a);
        const int delta = TimeStep(r);
        b.gameTime = r.P(0.05) ? r.Next() : b.gameTime + uint32_t(r.I(0, 3000));
        if (g_side)
            SetGameField(0x2C, b.gameTime);
        else
            reinterpret_cast<C_game *>(g_portGameBuf)->m_time = b.gameTime;
        bool on = *FieldAt(Mod(), MODULE_FIELDS[0]) != 0;
        if (!Enabled() && b.detail)
            on = true;
        else if (Enabled() && !b.detail)
            on = false;
        std::string why;
        const bool moved = MoveViewer(op, why);
        if (on && !Sets().empty() && !moved)
            return s + why + " (not updated)";
        const S_vector &v = g_viewer[g_side];
        PlaceFrame(At<uint8_t *>(W().scene, 0x15C), S_vector(v.x, PickFloat(op.e, -20.0f, 20.0f), v.z));
        if (b.player)
            PlaceFrame(At<uint8_t *>(b.player, g_side ? 0x20 : PORT_HUMAN_FRAME), S_vector(v.x, 0.0f, v.z));
        CallUpdate(delta);
        b.followed = b.followed || (on && !Sets().empty());
        return s + why + F(" %d time %u at %08x %08x", delta, b.gameTime, Word(v.x), Word(v.z));
    }
    case OP_POKE: {
        S_Rng r(op.a);
        const int what = r.I(0, 14);
        if (what < 3) {                                 // the grid's window
            static const char *const names[] = {"originX", "originZ", "shiftX", "shiftZ", "subX", "subZ"};
            const char *name = names[r.I(0, 5)];
            const int sx = GridInt("sizeX");
            const int v = std::strncmp(name, "origin", 6) == 0 ? r.I(-50, 50) : sx > 0 ? r.I(0, sx - 1) : 0;
            GridInt(name) = v;
            return s + F(" %s %d", name, v);
        }
        if (what < 8) {                                 // a set's
            std::vector<uint8_t *> live;
            for (uint8_t *x : Sets())
                if (x)
                    live.push_back(x);
            if (live.empty())
                return s + " none";
            uint8_t *set = live[size_t(r.I(0, int(live.size()) - 1))];
            if (what < 5) {
                static const float slopes[] = {0.95f, 0.96f, 0.0f, 1.0f, 0.8f, 0.94999999f, -1.0f, 1000.0f};
                const float v = slopes[r.I(0, 7)];
                SetFloat(set, what - 3) = v;
                return s + F(" set %d %08x", what - 3, Word(v));
            }
            const std::vector<uint8_t *> ds = Decorators(set);
            if (ds.empty())
                return s + " no decorators";
            uint8_t *d = ds[size_t(r.I(0, int(ds.size()) - 1))];
            if (what < 7) {
                const float v = r.P(0.5) ? r.Q(0, 100, 1.0f) : r.Q(-10, 120, 0.5f);
                std::memcpy(FieldAt(d, DECORATOR_FIELDS[0]), &v, 4);
                return s + F(" chance %08x", Word(v));
            }
            uint8_t &failed = *FieldAt(d, DECORATOR_FIELDS[2]);
            failed = uint8_t(!failed);
            return s + F(" failed %d", int(failed));
        }
        if (what >= 13) {                               // a cell's model's z axis, or its local matrix stale
            std::vector<I3D_frame *> models;
            if (S_DecoratorCell **cells = Cells())
                for (int z = 0; z < GridInt("sizeX"); ++z)
                    for (int x = 0; x < GridInt("sizeZ"); ++x)
                        if (cells[z][x].model)
                            models.push_back(cells[z][x].model);
            // (A bent one mostly: the bends' Update reads the local axis.)
            std::vector<I3D_frame *> bent;
            for (uint8_t *bend : Bends())
                bent.push_back(At<I3D_frame *>(bend, 0));
            if (!bent.empty() && r.P(0.7))
                models = bent;
            if (models.empty())
                return s + " no models";
            return s + PokeAxis(models[size_t(r.I(0, int(models.size()) - 1))], r);
        }
        if (what >= 10) {                               // the fade: its time, alpha, stance, view, the update's time
            const int k = r.I(0, 5);
            if (k == 0) {
                GridInt("time") = r.P(0.8) ? r.I(0, 100) : r.I(-50, 3000);
                return s + F(" time %d", GridInt("time"));
            }
            if (k == 1) {
                GridInt("fadeTime") = r.P(0.3) ? GridInt("time") : r.P(0.5) ? 1000 : r.I(-10, 1100);
                reinterpret_cast<uint8_t &>(GridInt("fading")) = 1;
                return s + F(" fading %d", GridInt("fadeTime"));
            }
            if (k == 2) {
                static const float alphas[] = {0.05f, 1.0f, 0.5f, 1.05f, 0.0f};
                GridFloat("fadeAlpha") = alphas[r.I(0, 4)];
                return s + F(" fadeAlpha %08x", Word(GridFloat("fadeAlpha")));
            }
            if (k == 3) {
                GridInt("stance") = r.I(0, 2);
                return s + F(" stance %d", GridInt("stance"));
            }
            uint8_t &view = reinterpret_cast<uint8_t &>(GridInt("firstPerson"));
            view = uint8_t(!view);
            return s + F(" firstPerson %d", int(view));
        }
        // The grid's cell size (before Start: a negative or 0 one too).
        if (Cells() && r.P(0.5))
            return s + " (cells kept)";
        const float v = r.P(0.5) ? r.Q(1, 8, 0.25f) : r.Q(-4, 8, 0.125f);
        GridFloat("cell") = v;
        return s + F(" cell %08x", Word(v));
    }
    }
    return s;
}

// The module emptied.
void ResetDc()
{
    g_case = "";
    CallFree();
    g_dcBuilt[g_side].player = nullptr;
    g_dcBuilt[g_side].cars.clear();
    SetCars({});
}

volatile DWORD g_caseStart;
DWORD WINAPI Watchdog(void *)
{
    for (;;) {
        Sleep(1000);
        const DWORD start = g_caseStart;
        if (start && GetTickCount() - start > 60000) {
            std::printf("dc_diff: HANG in %s (%s)\n", g_current.c_str(), g_case);
            std::fflush(stdout);
            ExitProcess(4);
        }
    }
}

int g_dcShow;
void RunDcCase(const S_DcCase &c)
{
    g_caseStart = GetTickCount();
    ++g_dcCases;
    g_holdFrees = true;
    g_current = F("case %d", g_dcCases);
    g_dcCase = &c;
    const uint32_t worldSeed = U32(), fakeBase = U32(), randSeed = U32();
    S_Result r;
    for (int side = 1; side >= 0; --side) {
        g_side = side;
        std::srand(randSeed);                           // (rand: the test's, on both sides)
        FreeWorld(side);
        BuildWorld(side, worldSeed);
        g_case = "";
        g_dcBuilt[side] = S_DcBuilt();
        g_dcBuilt[side].detail = c.detail;
        g_viewer[side] = S_vector(0.0f, 0.0f, 0.0f);
        // The scene's primary sector (the models linked there).
        uint8_t *sector = NewFrame(FRAME_SECTOR, "primary");
        AsFrame(sector)->m_name = W().frames.back().name.c_str();
        At<uint8_t *>(W().scene, 0x1D8) = sector;
        At<uint8_t *>(W().scene, 0x1F8) = sector;
        SetRole(GAME_ROLE_CLIENT);
        if (side) {
            g_origDc = Block(0xA4);
            Name(g_origDc, "decorators");
            // (The GEffects module's constructor's: 0x004862b0, 0x00486300.)
            At<int>(g_origDc, 0x04) = 60;
            At<int>(g_origDc, 0x08) = 60;
            At<float>(g_origDc, 0x0C) = 0.5f;
            At<int>(g_origDc, 0x10) = -1;
            At<int>(g_origDc, 0x14) = -1;
            At<float>(g_origDc, 0x40) = 0.05f;
            O<uint8_t *>(O_DECORATORS_PTR) = g_origDc;
        } else {
            g_portDc = new C_Decorators();
            Name(g_portDc, "decorators");
            g_decorators = g_portDc;
        }
        Enabled() = 1;
        ResetDc();
        g_fakeBase = fakeBase;
        g_fakeCount = 0;
        g_log[side].clear();
        g_opened.clear();
        std::vector<std::string> &out = side ? r.orig : r.port;
        g_case = SIDE_NAMES[side];
        for (const S_DcOp &op : c.ops) {
            ++g_dcOps;
            static const bool trace = std::getenv("HD2_DC_TRACE") != nullptr;
            if (trace)
                std::printf("trace %s op %s\n", SIDE_NAMES[side], OP_NAMES[op.kind]);
            out.push_back(RunOp(c, op));
            if (trace) {
                std::vector<std::string> state;
                StateText(state);
                std::printf("  %s\n%s\n", out.back().c_str(), state.front().c_str());
            }
            for (const std::string &s : g_opened)
                out.push_back("  open " + Lower(s));
            g_opened.clear();
            for (const std::string &s : g_log[side])
                out.push_back("  call " + s);
            g_log[side].clear();
            StateText(out);
        }
        g_case = "";
        ResetDc();
        g_log[side].clear();
        if (!side) {
            delete g_portDc;
            g_portDc = nullptr;
            g_decorators = nullptr;
        } else {
            O<uint8_t *>(O_DECORATORS_PTR) = nullptr;
        }
    }
    g_dcCase = nullptr;
    static const int only = std::getenv("HD2_DC_ONLY") ? std::atoi(std::getenv("HD2_DC_ONLY")) : 0;
    if (g_dcShow && (!only || only == g_dcCases)) {
        std::printf("%s\n", g_current.c_str());
        for (const std::string &s : r.port)
            std::printf("  %s\n", s.c_str());
        if (g_dcShow == 2)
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

// The game's files: each mission's decorations.bin and decorator_sl.bin under HD2_DC_GAME, its sets' materials.
std::string ReadAll(const std::string &path)
{
    std::string bytes;
    FILE *f = std::fopen(path.c_str(), "rb");
    if (!f)
        return bytes;
    char buf[4096];
    size_t n;
    while ((n = std::fread(buf, 1, sizeof buf, f)) > 0)
        bytes.append(buf, n);
    std::fclose(f);
    return bytes;
}
void LoadGameFiles()
{
    const char *env = std::getenv("HD2_DC_GAME");
    const std::string root = env ? env : "H:\\HD2_Unpacked\\MISSIONS";
    WIN32_FIND_DATAA fd;
    HANDLE h = FindFirstFileA((root + "\\*").c_str(), &fd);
    if (h == INVALID_HANDLE_VALUE)
        return;
    do {
        if (!(fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) || fd.cFileName[0] == '.')
            continue;
        S_GameFile g;
        g.name = fd.cFileName;
        g.decorations = ReadAll(root + "\\" + fd.cFileName + "\\decorations.bin");
        g.light = ReadAll(root + "\\" + fd.cFileName + "\\decorator_sl.bin");
        if (g.decorations.size() < 14)
            continue;
        // The materials: a set's index, then its chunk (from after the grid's size and cell).
        size_t at = 14;
        while (at + 10 <= g.decorations.size()) {
            uint32_t material, size;
            std::memcpy(&material, &g.decorations[at], 4);
            std::memcpy(&size, &g.decorations[at + 6], 4);
            g.materials.push_back(material);
            if (size < 6)
                break;
            at += 4 + size;
        }
        g_gameFiles.push_back(g);
    } while (FindNextFileA(h, &fd));
    FindClose(h);
}

void SetUpDc()
{
    SetUpCmd();
    SetUpDcAnswers();
    const struct {
        uint32_t at;
        const void *to;
    } redirects[] = {
        {0x007e52d8, reinterpret_cast<const void *>(&O_dbgPrintf)},
        {0x007e562e, reinterpret_cast<const void *>(&O_Atexit)},
        {0x007e5398, reinterpret_cast<const void *>(&O_dtaSeek)},
        {O_SRAND, reinterpret_cast<const void *>(&O_Srand)},
        {0x007e53c2, reinterpret_cast<const void *>(&O_AlignedMalloc)},
        {0x007e559c, reinterpret_cast<const void *>(&O_AlignedFree)},
    };
    for (const auto &x : redirects)
        RedirectOriginal(x.at, x.to);
    LoadGameFiles();
}

}  // namespace H

int main()
{
    using namespace H;
    std::puts("dc_diff: main");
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
        std::printf("dc_diff: no original executable (HD2_ORIGINAL_EXE): nothing to compare with\n");
        return 1;
    }
    _controlfp(0x00020000u, 0x00030000u);                       // _PC_24, _MCW_PC: the game's precision
    if (const char *s = std::getenv("HD2_DC_SEED"))
        g_seed = uint32_t(std::strtoul(s, nullptr, 10)) | 1;
    if (const char *s = std::getenv("HD2_DC_SHOW"))
        g_dcShow = std::atoi(s) ? std::atoi(s) : 1;
    int cases = std::getenv("HD2_DC_QUICK") ? 300 : 1500;
    if (const char *s = std::getenv("HD2_DC_CASES"))
        cases = std::atoi(s);
    new (&reinterpret_cast<C_game *>(g_portGameBuf)->m_missionName) C_str();
    SetUp();
    SetUpDc();
    SetMission(MISSION);
    CreateThread(nullptr, 0, Watchdog, nullptr, 0, nullptr);
    for (int n = 0; n < cases; ++n)
        RunDcCase(RandomDcCase());
    std::printf("dc_diff: %d cases, %d steps, %d loads (%d game files), %d follows, %d refills, %d takes, %d calls "
                "logged, %d skipped (overruns), %d checks, %d failures\n",
                g_dcCases, g_dcOps, g_dcLoads, int(g_gameFiles.size()), g_dcFollows, g_dcRefills, g_dcTakes,
                g_calls[0], g_overruns, checks, failures);
    return failures != 0;
}
