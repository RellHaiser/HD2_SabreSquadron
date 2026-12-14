// Birds part 1: the mission's birds (game/birds.cpp, the original's 0x00479790..0x0047ab10) against the original
// executable's. cmd_diff.cpp's world, fakes and call logger are included (CMD_DIFF_NO_MAIN); the birds' calls go
// through bd_calls.s / bd_calls.inc (gen_cmd_calls.py bd): the frames' (LinkTo, Update, FindChildFrame, SetOn), the
// scene's (EnumFrames, RemoveFrame) are logged on both sides; SetOn and LinkTo are answered as the engine's,
// EnumFrames walks the primary sector. The mission's birds and the spare models are each side's own vectors (the
// original's 0x0089bb90 / 0x0089bba0, the port's g_birds / g_spareBirdModels; UpdateBirds, CollectBirds and
// FreeBirds the original's methods of the first). rand is the test's on both sides (the CRT's import slots
// overwritten; the original's redirected to it): MSVC's sequence, in some cases with zeros (and ones) mixed in.
// RandomFloat is the original's on both sides; the LS3DF math is LS3DF.dll's on both sides.
//
// Each case builds the same world on each side (cmd_diff's: the camera, the game's far clip; the primary sector
// unturned now and then) and up to six bird models in the primary sector (named to be found or not, mixed case; their
// wings "Object03" / "Object01", one or both missing now and then; some carrying another's frame data, some position
// locked; some facing exactly up or down, 30 degrees down, or down or up with x or z a hair negative: the degenerate
// normalizations), then runs the same random sequence of operations: a bird made on a model (the model's or not; on a
// model with a bird already), Update (no time, frames, seconds, long flights), FlyAway, Launch (FlyAway, a step, then
// a step whose time the bird's velocity picks: the climb's velocity about 0 or exactly 1 long), a bird deleted,
// Watch (a gliding bird stepped with a parentless camera exactly at the far clip's or 500 m off, or about there),
// UpdateBirds, CollectBirds, FreeBirds, the camera moved (near a bird, far off), the far clip changed. After each
// operation the answer, every bird's fields, its model's and wings' frames, both lists and every call made into the
// engine are compared.
// MinGW; build_bd.bat; runs bd_diff.exe ("bd_diff: N checks, 0 failures"). Env: HD2_BD_CASES (default 1,500;
// HD2_BD_QUICK: 300), HD2_BD_SEED, HD2_BD_SHOW (1: the port's lines; 2: both), HD2_BD_ONLY (the case shown),
// HD2_BD_TRACE (a case's operations as they start).
#define HARNESS_NAME "bd_diff"
#define CMD_CALLS_INC "bd_calls.inc"
#define CMD_DIFF_NO_MAIN
#include "cmd_diff.cpp"

#include <functional>

#define private public
#define protected public
#include "game/birds.h"
#undef protected
#undef private

// ---- the port's side of what the birds call and the test provides ----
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

// The wings' turn: LS3DF's.
void __stdcall S_quat::Make(const S_vector &axis, float angle)
{
    using T = void(__stdcall *)(S_quat *, const S_vector &, float);
    static const T make = reinterpret_cast<T>(reinterpret_cast<void *>(Ls3df("?Make@S_quat@@QAGXABUS_vector@@M@Z")));
    make(this, axis, angle);
}
// The test's rand (both sides': the port's birds call it, the original's is redirected to it), MSVC's sequence; in
// some cases every n-th 0 (or now and then 1: RandomFloat 0 or tiny: the degenerate normalizations).
static uint32_t g_randState = 1;
int g_randZeros;
void __cdecl TestSrand(unsigned seed) { g_randState = seed; }
int g_testRandCalls, g_testRandZeros;
int __cdecl TestRand()
{
    ++g_testRandCalls;
    g_randState = g_randState * 214013u + 2531011u;
    const int r = int((g_randState >> 16) & 0x7FFF);
    if (g_randZeros && (g_randState >> 8) % uint32_t(g_randZeros + 1) == 0)
        return ++g_testRandZeros, ((g_randState >> 12) & 3) == 3 ? 1 : 0;
    return r;
}
// (The CRT's import slots, overwritten in SetUpBirds: every call of rand and srand in the build is the test's.)
extern "C" void *g_impRand __asm__("__imp__rand");
extern "C" void *g_impSrand __asm__("__imp__srand");
void PatchRandSlots()
{
    for (void **slot : {&g_impRand, &g_impSrand}) {
        DWORD old;
        VirtualProtect(slot, sizeof *slot, PAGE_READWRITE, &old);
        *slot = slot == &g_impRand ? reinterpret_cast<void *>(&TestRand) : reinterpret_cast<void *>(&TestSrand);
        VirtualProtect(slot, sizeof *slot, old, &old);
    }
}
// RandomFloat: the original's on both sides (its rand the test's).
float RandomFloat(float max) { return OriginalAt<float(__stdcall *)(float)>(0x00475190)(max); }
// The port's allocations zeroed, as the original's.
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
// The actors' creators (none registers here: a table of the test's).
static C_ActorCreator *g_creatorTable[ACTOR_TYPE_COUNT];
C_ActorCreator **g_actorCreators = g_creatorTable;
void C_Actor::Init() {}
void C_Actor::Done() {}
int C_Actor::GetSeatAmmoCount(int) { return 0; }
void C_Actor::GetBoxCorners(S_vector4 *) {}

namespace H {

int __cdecl O_Atexit(void *) { return 0; }
void *__cdecl O_AlignedMalloc(size_t size, size_t align)
{
    void *p = _aligned_malloc(size ? size : 1, align);
    std::memset(p, 0, size ? size : 1);
    return p;
}
void __cdecl O_AlignedFree(void *p) { _aligned_free(p); }

uint32_t Ptr(const void *p) { return reinterpret_cast<uint32_t>(p); }
template <class T> T &Mut(void *p, uint32_t off) { return *reinterpret_cast<T *>(static_cast<uint8_t *>(p) + off); }
uint8_t *Child(uint8_t *parent, int type, const std::string &name, bool named = true)
{
    uint8_t *b = NewFrame(type, name);
    S_FakeFrame &f = W().frames.back();
    I3D_frame *x = AsFrame(b);
    x->m_name = named ? f.name.c_str() : nullptr;
    if (parent)
        LinkUnder(b, parent);
    return b;
}

// ---- the birds ----
constexpr uint32_t BIRD_BYTES = 0x70;
constexpr uint32_t O_BIRD_CTOR = 0x004797c0, O_BIRD_DTOR = 0x004799e0, O_BIRD_UPDATE = 0x0047a2e0,
                   O_BIRD_FLY_AWAY = 0x0047a2f0, O_UPDATE_BIRDS = 0x0047a700, O_COLLECT_BIRDS = 0x0047a790,
                   O_FREE_BIRDS = 0x0047aa10;
constexpr uint32_t O_BIRDS = 0x0089bb90, O_SPARE_MODELS = 0x0089bba0;
constexpr uint32_t O_GAME_FAR_CLIP = 0xC4;
using T_BirdCtor = void *(TC *)(void *, void *, int);
using T_BirdUpdate = uint32_t(TC *)(void *, int);
using T_BirdVoid = void(TC *)(void *);

constexpr int MAX_MODELS = 6, MAX_BIRDS = 8;
uint8_t *g_models[2][MAX_MODELS];
uint8_t *g_watchCamera[2];                              // (the Watch op's camera: no parent)
int g_modelCount;
std::vector<uint32_t> g_loose[2];                       // the birds the test made (not in the mission's list)
int g_birdsNamed[2];

// An original vector's items.
std::vector<uint32_t> OrigItems(uint32_t vectorAt)
{
    std::vector<uint32_t> out;
    const uint32_t *first = *OriginalAt<uint32_t **>(vectorAt + 4), *last = *OriginalAt<uint32_t **>(vectorAt + 8);
    for (const uint32_t *p = first; p && p < last; ++p)
        out.push_back(*p);
    return out;
}
void ClearOrigItems(uint32_t vectorAt)
{
    *OriginalAt<uint32_t **>(vectorAt + 4) = nullptr;
    *OriginalAt<uint32_t **>(vectorAt + 8) = nullptr;
    *OriginalAt<uint32_t **>(vectorAt + 12) = nullptr;
}
std::vector<uint32_t> MissionBirds()
{
    if (g_side)
        return OrigItems(O_BIRDS);
    std::vector<uint32_t> out;
    for (C_Bird *x : g_birds)
        out.push_back(Ptr(x));
    return out;
}
std::vector<uint32_t> SpareModels()
{
    if (g_side)
        return OrigItems(O_SPARE_MODELS);
    std::vector<uint32_t> out;
    for (I3D_frame *x : g_spareBirdModels)
        out.push_back(Ptr(x));
    return out;
}
// The mission's birds not named yet (made by CollectBirds) named in turn.
void NameNewBirds()
{
    for (uint32_t x : MissionBirds())
        if (!g_names[g_side].count(x))
            Name(reinterpret_cast<void *>(x), F("bird %d", g_birdsNamed[g_side]++));
}

void SetUpBirdAnswers()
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
    // EnumFrames: the callback on the primary sector's descendants in the type mask, depth first, listed first.
    g_extraQuiet.insert("I3D_scene::EnumFrames");
    g_answers["I3D_scene::EnumFrames"] = [](const std::vector<uint32_t> &a) {
        using T_Enum = uint32_t(__stdcall *)(I3D_frame *, void *);
        g_log[g_side].push_back(F("I3D_scene::EnumFrames(%s, types %08x)", NameOf(a[0]).c_str(), a[3]));
        std::vector<I3D_frame *> found;
        std::function<void(I3D_frame *)> walk = [&](I3D_frame *f) {
            for (I3D_frame *c = f->m_firstChild; c; c = c->m_nextSibling) {
                if (c->m_type && (a[3] & (1u << (c->m_type - 1))))
                    found.push_back(c);
                walk(c);
            }
        };
        walk(*reinterpret_cast<I3D_frame **>(W().scene + 0x1F8));
        for (I3D_frame *f : found)
            if (reinterpret_cast<T_Enum>(a[1])(f, reinterpret_cast<void *>(a[2])))
                break;
        return 0u;
    };
}

// ---- the compared state ----
std::string Fl(float f) { return FloatText(f); }
std::string FrameText(uint32_t p)
{
    if (!p)
        return "none";
    const I3D_frame *f = reinterpret_cast<const I3D_frame *>(p);
    return NameOf(p) + F(" flags %08x data %s at ", f->m_frameFlags, NameOf(Ptr(f->m_data)).c_str()) +
           VectorText(Ptr(&f->m_localMatrix.m[3][0]), 3) + " rot " + VectorText(Ptr(&f->m_rot), 4) + " parent " +
           NameOf(Ptr(f->m_parent));
}
std::vector<std::string> BirdText(uint32_t bird)
{
    std::vector<std::string> out;
    const uint8_t *b = reinterpret_cast<const uint8_t *>(bird);
    const C_Bird *p = reinterpret_cast<const C_Bird *>(bird);
    const bool o = g_side != 0;
#define FIELD(T, member, off) (o ? At<T>(b, off) : T(p->member))
#define VEC(member, off, n) VectorText(o ? bird + (off) : Ptr(&p->member), n)
    out.push_back(NameOf(bird) + F(" state %d flown %d flapping %d own %d unknown %d", FIELD(int, m_state, 0x64),
                                   int(FIELD(uint8_t, m_flownAway, 0x4C)), int(FIELD(uint8_t, m_flapping, 0x4D)),
                                   int(FIELD(uint8_t, m_ownModel, 0x60)), FIELD(int, m_unknown40, 0x40)) +
                  " phase " + Fl(FIELD(float, m_wingPhase, 0x44)) + " timer " + Fl(FIELD(float, m_timer, 0x48)) +
                  " speed " + Fl(FIELD(float, m_speed, 0x5C)));
    out.push_back("  velocity " + VEC(m_velocity, 0x00, 3) + " start " + VEC(m_startPos, 0x10, 3) + " rot " +
                  VEC(m_startRot, 0x20, 4) + " pos " + VEC(m_pos, 0x30, 3));
    out.push_back("  model " + FrameText(FIELD(uint32_t, m_model ? Ptr(p->m_model) : 0u, 0x50)));
    out.push_back("  left " + FrameText(FIELD(uint32_t, m_leftWing ? Ptr(p->m_leftWing) : 0u, 0x54)));
    out.push_back("  right " + FrameText(FIELD(uint32_t, m_rightWing ? Ptr(p->m_rightWing) : 0u, 0x58)));
#undef VEC
#undef FIELD
    return out;
}
std::vector<std::string> BirdsState()
{
    std::vector<std::string> out;
    for (uint32_t x : g_loose[g_side])
        for (const std::string &s : BirdText(x))
            out.push_back("loose " + s);
    const std::vector<uint32_t> mission = MissionBirds();
    out.push_back(F("mission birds %d", int(mission.size())));
    for (uint32_t x : mission)
        for (const std::string &s : BirdText(x))
            out.push_back("  " + s);
    std::string s = "spare models";
    for (uint32_t x : SpareModels())
        s += " " + NameOf(x);
    out.push_back(s);
    // (The models themselves: the birds deleted leave them hidden at their start.)
    for (int i = 0; i < g_modelCount; ++i)
        out.push_back("model " + FrameText(Ptr(g_models[g_side][i])));
    return out;
}

// ---- one case ----
enum { OP_MAKE, OP_UPDATE, OP_FLY_AWAY, OP_DELETE, OP_UPDATE_BIRDS, OP_COLLECT, OP_FREE, OP_CAMERA, OP_FAR_CLIP, OP_LAUNCH, OP_WATCH,
       OP_KINDS };
const char *const OP_KIND_NAMES[] = {"Make", "Update", "FlyAway", "Delete", "UpdateBirds", "CollectBirds", "FreeBirds",
                                     "Camera", "FarClip", "Launch", "Watch"};
struct S_BdOp {
    int kind = 0;
    int a = 0, b = 0, c = 0, d = 0;
};
struct S_BdModel {
    float x = 0.0f, y = 0.0f, z = 0.0f;
    int name = 0;                                       // (an index into MODEL_NAMES; -1: no name)
    int type = FRAME_USER;
    bool leftWing = true, rightWing = true;
    bool foreignData = false;                           // (the frame data another's: its +0x10 read as a bird's start)
    float foreign = 0.0f;
    bool nested = false;                                // (under the previous model, not the sector)
    int facing = 0;                                     // (1, 2: its z axis straight down or up, exactly; 3: 30 deg down; 4, 5: down,
                                                        // x or z a hair negative; 6, 7: up, the same)
    bool locked = false;                                // (FRMFLAGS_POS_LOCKED: SetPosInline ignored)
};
struct S_BdCase {
    std::vector<S_BdModel> models;
    std::vector<S_BdOp> ops;
    float farClip = 1000.0f;
    int randZeros = 0;                                  // (0: the plain rand; n: every n-th 0 or 1)
    bool plainSector = false;                           // (the primary sector unturned: the models' world rows exact)
};
const char *const MODEL_NAMES[] = {"PtacekLetacek01", "ptacekletacek", "xPTACEKLETACEKx", "ptacek", "bird", "Ptacekletacek_2",
                                   "letacek"};
const int TIMES[] = {0, 16, 33, 100, 500, 1000, 2000, 5000, 15000, 30000, 1, -16, 250, 60000};
int g_bdCases, g_opCounts[OP_KINDS];

S_BdCase RandomBdCase()
{
    S_BdCase c;
    for (int k = I(1, MAX_MODELS); k > 0; --k) {
        S_BdModel m;
        m.x = float(I(-40, 40)) * 0.5f;
        m.y = float(I(-8, 8)) * 0.5f;
        m.z = float(I(-40, 40)) * 0.5f;
        m.name = P(0.05) ? -1 : P(0.7) ? I(0, 2) : I(0, 6);
        m.type = P(0.85) ? FRAME_USER : P(0.5) ? FRAME_MODEL : FRAME_DUMMY;
        m.leftWing = P(0.9);
        m.rightWing = P(0.9);
        m.foreignData = P(0.1);
        m.foreign = float(I(-20, 20)) * 0.25f;
        m.nested = !c.models.empty() && P(0.1);
        m.facing = P(0.4) ? 0 : I(1, 7);
        m.locked = P(0.05);
        c.models.push_back(m);
    }
    static const float clips[] = {1000.0f, 100.0f, 30.0f, 499.0f, 600.0f, 5.0f};
    c.farClip = clips[I(0, 5)];
    c.randZeros = P(0.4) ? 0 : I(1, 3);
    c.plainSector = P(0.4);
    const int count = P(0.1) ? I(30, 90) : I(4, 30);
    for (int i = 0; i < count; ++i) {
        S_BdOp op;
        const int r = I(0, 99);
        op.kind = r < 14 ? OP_MAKE : r < 42 ? OP_UPDATE : r < 50 ? OP_FLY_AWAY : r < 54 ? OP_DELETE : r < 66 ? OP_UPDATE_BIRDS
                  : r < 74 ? OP_COLLECT : r < 77 ? OP_FREE : r < 83 ? OP_CAMERA : r < 86 ? OP_FAR_CLIP : r < 94 ? OP_LAUNCH : OP_WATCH;
        op.a = I(0, 1 << 20);
        op.b = I(0, 1 << 20);
        op.c = I(0, 1 << 20);
        op.d = I(0, 1 << 20);
        c.ops.push_back(op);
    }
    return c;
}

// A bird the test made, or one of the mission's (op.a picks; none without birds).
uint32_t PickBird(int pick)
{
    std::vector<uint32_t> all = g_loose[g_side];
    for (uint32_t x : MissionBirds())
        all.push_back(x);
    return all.empty() ? 0u : all[size_t(pick) % all.size()];
}
// (Now and then 7 to 11 s: a bird flying straight up levels out about there.)
int Time(int pick)
{
    const int n = int(sizeof TIMES / sizeof *TIMES);
    return pick % (n + 3) >= n ? 7000 + (pick >> 4) % 4001 : TIMES[pick % (n + 3)];
}
// The game's far clip: the original's +0xC4, the port's member (g++ may place it elsewhere).
void SetFarClip(float clip)
{
    if (g_side)
        std::memcpy(g_origGame + O_GAME_FAR_CLIP, &clip, 4);
    else
        reinterpret_cast<C_game *>(g_portGameBuf)->m_farClip = clip;
}
// A climbing step's time (the climb's float steps as Fly's): mode 0: the velocity about 0 (|y| under 1e-4); 1: the
// climb's square exactly 1; 2: the level-out's square (x² + z² + 0.01 of the normalized velocity) exactly 1; 3: 9 to
// 15 s. The nearest found, else the estimate.
int ClimbTime(float x, float y, float z, int mode, int pick)
{
    const float g = 5.000000555810402e-07f;
    if (mode == 3)
        return 9000 + pick % 6001;
    const float h = std::sqrt(x * x + z * z);
    const float target = mode == 0 ? 0.0f : mode == 1 ? -std::sqrt(1.0f - (x * x + z * z)) : -0.1f * h / std::sqrt(0.99f);
    const int guess = int((y - target) / g);
    auto hits = [&](int t) {
        const float yy = y - float(t) * g;
        const float sq = (x * x + z * z) + yy * yy;
        if (mode == 0)
            return sq < 1e-8f;
        if (mode == 1)
            return std::fabs(sq - 1.0f) < 1e-8f;
        if (!(sq >= 1e-8f) || std::fabs(sq - 1.0f) < 1e-8f)
            return false;
        const float k = 1.0f / std::sqrt(sq);
        const float nx = k * x, ny = yy * k, nz = k * z;
        return ny < 0.0f && std::fabs((nx * nx + nz * nz) + 0.010000000707805157f - 1.0f) < 1e-8f;
    };
    const int span = mode == 0 ? 400 : 5000;
    // (From above or below first: the climb's velocity left a hair up or down.)
    if (mode == 0 && (pick & 1))
        for (int d = 1; d <= span; ++d)
            if (hits(guess + d))
                return guess + d;
    const int first = pick & 1 ? 1 : -1;
    for (int d = 0; d <= span; ++d) {
        if (guess + first * d > 0 && hits(guess + first * d))
            return guess + first * d;
        if (guess - first * d > 0 && hits(guess - first * d))
            return guess - first * d;
    }
    return guess > 0 ? guess : 1;
}
uint8_t *Camera() { return *reinterpret_cast<uint8_t **>(W().scene + 0x15C); }

std::string RunBdOp(const S_BdOp &op)
{
    const bool o = g_side != 0;
    switch (op.kind) {
    case OP_MAKE: {
        if (int(g_loose[g_side].size()) >= MAX_BIRDS)
            return "Make (full)";
        uint8_t *model = g_models[g_side][op.a % g_modelCount];
        const bool own = op.b & 1;
        uint32_t bird;
        if (o) {
            uint8_t *b = static_cast<uint8_t *>(O_AlignedMalloc(BIRD_BYTES, 16));
            OriginalAt<T_BirdCtor>(O_BIRD_CTOR)(b, model, own);
            bird = Ptr(b);
        } else {
            bird = Ptr(new C_Bird(AsFrame(model), own));
        }
        Name(reinterpret_cast<void *>(bird), F("bird %d", g_birdsNamed[g_side]++));
        g_loose[g_side].push_back(bird);
        return F("Make on %s own %d -> %s", NameOf(Ptr(model)).c_str(), int(own), NameOf(bird).c_str());
    }
    case OP_UPDATE: {
        const uint32_t bird = PickBird(op.a);
        if (!bird)
            return "Update (none)";
        // (Now and then a long flight: the same step many times.)
        const int t = Time(op.b), n = op.c % 4 == 0 ? 1 + op.d % 60 : 1;
        std::string s = F("Update %s %d x%d ->", NameOf(bird).c_str(), t, n);
        for (int i = 0; i < n; ++i) {
            const bool r = o ? (OriginalAt<T_BirdUpdate>(O_BIRD_UPDATE)(reinterpret_cast<void *>(bird), t) & 0xFF) != 0
                             : reinterpret_cast<C_Bird *>(bird)->Update(t);
            s += F(" %d", int(r));
        }
        return s;
    }
    case OP_FLY_AWAY: {
        const uint32_t bird = PickBird(op.a);
        if (!bird)
            return "FlyAway (none)";
        if (o)
            OriginalAt<T_BirdVoid>(O_BIRD_FLY_AWAY)(reinterpret_cast<void *>(bird));
        else
            reinterpret_cast<C_Bird *>(bird)->FlyAway();
        return "FlyAway " + NameOf(bird);
    }
    case OP_LAUNCH: {
        // FlyAway, then a step up and one about where a bird flying straight up levels out (9 to 15 s).
        const uint32_t bird = PickBird(op.a);
        if (!bird)
            return "Launch (none)";
        if (o)
            OriginalAt<T_BirdVoid>(O_BIRD_FLY_AWAY)(reinterpret_cast<void *>(bird));
        else
            reinterpret_cast<C_Bird *>(bird)->FlyAway();
        auto update = [&](int t) {
            return o ? (OriginalAt<T_BirdUpdate>(O_BIRD_UPDATE)(reinterpret_cast<void *>(bird), t) & 0xFF) != 0
                     : reinterpret_cast<C_Bird *>(bird)->Update(t);
        };
        // The first step: 6 s, or (op.b) a time that puts the bird exactly 10 m over its start when one is near (the
        // take-off's edge: Fly's float steps).
        int t1 = 6000;
        if (op.b % 3 == 0) {
            const uint8_t *b = reinterpret_cast<const uint8_t *>(bird);
            const C_Bird *p = reinterpret_cast<const C_Bird *>(bird);
            const float vy = o ? At<float>(b, 0x04) : p->m_velocity.y, y = o ? At<float>(b, 0x34) : p->m_pos.y;
            const float top = (o ? At<float>(b, 0x14) : p->m_startPos.y) + 10.0f;
            if (vy > 0.0f) {
                const int guess = int((top - y) / vy);
                for (int d = 0; d <= 2000 && t1 == 6000; ++d)
                    for (int t : {guess + d, guess - d})
                        if (t > 0 && float(t) * vy + y == top) {
                            t1 = t;
                            break;
                        }
            }
        }
        const bool r1 = update(t1);
        // The second step's time: picked from the bird's velocity now (the same on both sides) by op.c: the climb's
        // velocity about 0 or exactly 1 long, the glide's level-out exactly 1 long, or 9 to 15 s.
        const float *v = o ? reinterpret_cast<const float *>(bird) : &reinterpret_cast<C_Bird *>(bird)->m_velocity.x;
        const int mode = op.c % 8 < 4 ? 0 : op.c % 4;
        const int t2 = ClimbTime(v[0], v[1], v[2], mode, op.d);
        const bool r2 = update(t2);
        return F("Launch %s %d mode %d %d -> %d %d", NameOf(bird).c_str(), t1, mode, t2, int(r1), int(r2));
    }
    case OP_WATCH: {
        // A gliding bird (else any) watched by the test's own camera (no parent: its world place exact) exactly d m
        // off along x (the far clip's and the 500 m test's edges), then a step.
        std::vector<uint32_t> gliding;
        std::vector<uint32_t> all = g_loose[g_side];
        for (uint32_t x : MissionBirds())
            all.push_back(x);
        for (uint32_t x : all)
            if ((o ? At<int>(reinterpret_cast<const uint8_t *>(x), 0x64) : reinterpret_cast<C_Bird *>(x)->m_state) ==
                BIRD_GLIDING)
                gliding.push_back(x);
        const uint32_t bird = gliding.empty() ? PickBird(op.a) : gliding[size_t(op.a) % gliding.size()];
        if (!bird)
            return "Watch (none)";
        static const float offsets[] = {5.0f, 30.0f, 100.0f, 499.0f, 500.0f, 501.0f, 600.0f, 612.0f};
        const float d = offsets[op.b % 8];
        const float *pos = o ? reinterpret_cast<const float *>(bird + 0x30) : &reinterpret_cast<C_Bird *>(bird)->m_pos.x;
        I3D_frame *camera = AsFrame(g_watchCamera[g_side]);
        camera->m_localMatrix.m[3][0] = pos[0] + d;
        camera->m_localMatrix.m[3][1] = pos[1];
        camera->m_localMatrix.m[3][2] = pos[2];
        camera->m_frameFlags &= ~uint32_t(FRMFLAGS_SETPOS_CLEAR);
        *reinterpret_cast<uint8_t **>(W().scene + 0x15C) = g_watchCamera[g_side];
        const bool r = o ? (OriginalAt<T_BirdUpdate>(O_BIRD_UPDATE)(reinterpret_cast<void *>(bird), 16) & 0xFF) != 0
                         : reinterpret_cast<C_Bird *>(bird)->Update(16);
        return F("Watch %s %d -> %d", NameOf(bird).c_str(), op.b % 8, int(r));
    }
    case OP_DELETE: {
        std::vector<uint32_t> &loose = g_loose[g_side];
        if (loose.empty())
            return "Delete (none)";
        const size_t i = size_t(op.a) % loose.size();
        const uint32_t bird = loose[i];
        loose.erase(loose.begin() + std::ptrdiff_t(i));
        const std::string name = NameOf(bird);
        if (o) {
            OriginalAt<T_BirdVoid>(O_BIRD_DTOR)(reinterpret_cast<void *>(bird));
            O_AlignedFree(reinterpret_cast<void *>(bird));
        } else {
            delete reinterpret_cast<C_Bird *>(bird);
        }
        g_names[g_side].erase(bird);
        return "Delete " + name;
    }
    case OP_UPDATE_BIRDS: {
        const int t = Time(op.b), n = op.c % 4 == 0 ? 1 + op.d % 40 : 1;
        const std::vector<uint32_t> before = MissionBirds();
        for (int i = 0; i < n; ++i) {
            if (o)
                OriginalAt<void(TC *)(void *, int)>(O_UPDATE_BIRDS)(OriginalAt<void *>(O_BIRDS), t);
            else
                UpdateBirds(t);
        }
        // (The birds gone: their names forgotten, their blocks may come back as others'.)
        const std::vector<uint32_t> after = MissionBirds();
        for (uint32_t x : before)
            if (std::find(after.begin(), after.end(), x) == after.end())
                g_names[g_side].erase(x);
        return F("UpdateBirds %d x%d", t, n);
    }
    case OP_COLLECT:
        if (MissionBirds().size() >= 24)
            return "CollectBirds (full)";
        if (o)
            OriginalAt<T_BirdVoid>(O_COLLECT_BIRDS)(OriginalAt<void *>(O_BIRDS));
        else
            CollectBirds();
        NameNewBirds();
        return "CollectBirds";
    case OP_FREE: {
        const std::vector<uint32_t> before = MissionBirds();
        if (o)
            OriginalAt<T_BirdVoid>(O_FREE_BIRDS)(OriginalAt<void *>(O_BIRDS));
        else
            FreeBirds();
        for (uint32_t x : before)
            g_names[g_side].erase(x);
        return "FreeBirds";
    }
    case OP_CAMERA: {
        // The camera near a bird's model, at the 500 m edge, or far.
        static const float offsets[] = {0.0f, 3.0f, 499.0f, 501.0f, 1200.0f, 29.0f, 31.0f, 99.5f};
        const float d = offsets[op.b % 8];
        S_vector at(0.0f, 0.0f, 0.0f);
        if (const uint32_t bird = PickBird(op.a)) {
            const uint32_t model = o ? At<uint32_t>(reinterpret_cast<const uint8_t *>(bird), 0x50)
                                     : Ptr(reinterpret_cast<C_Bird *>(bird)->m_model);
            if (model)
                at = AsFrame(reinterpret_cast<uint8_t *>(model))->GetWorldPos();
        }
        I3D_frame *camera = AsFrame(Camera());
        const S_vector now = camera->GetWorldPos();
        camera->m_localMatrix.m[3][0] += at.x + d - now.x;
        camera->m_localMatrix.m[3][1] += at.y + float(op.c % 3) - now.y;
        camera->m_localMatrix.m[3][2] += at.z - now.z;
        std::function<void(I3D_frame *)> stale = [&](I3D_frame *x) {
            x->m_frameFlags &= ~uint32_t(FRMFLAGS_SETPOS_CLEAR);
            for (I3D_frame *ch = x->m_firstChild; ch; ch = ch->m_nextSibling)
                stale(ch);
        };
        stale(camera);
        return F("Camera %d %d", op.b % 8, op.c % 3);
    }
    default: {
        static const float clips[] = {1000.0f, 100.0f, 30.0f, 499.0f, 600.0f, 5.0f, 0.0f, 50.0f};
        const float clip = clips[op.a % 8];
        SetFarClip(clip);
        return "FarClip " + Fl(clip);
    }
    }
}

volatile DWORD g_caseStart;
DWORD WINAPI Watchdog(void *)
{
    for (;;) {
        Sleep(1000);
        const DWORD start = g_caseStart;
        if (start && GetTickCount() - start > 60000) {
            std::printf("bd_diff: HANG in %s (%s)\n", g_current.c_str(), g_case);
            std::fflush(stdout);
            ExitProcess(4);
        }
    }
}
int g_bdShow;
void RunBdCase(const S_BdCase &c)
{
    g_caseStart = GetTickCount();
    ++g_bdCases;
    g_holdFrees = true;
    g_current = F("case %d", g_bdCases);
    const uint32_t worldSeed = U32(), fakeBase = U32(), randSeed = U32();
    g_modelCount = int(c.models.size());
    S_Result r;
    for (int side = 1; side >= 0; --side) {
        g_side = side;
        FreeWorld(side);
        BuildWorld(side, worldSeed);
        g_birdsNamed[side] = 0;
        g_loose[side].clear();
        uint8_t *sector = *reinterpret_cast<uint8_t **>(W().scene + 0x1F8);
        if (c.plainSector) {
            // (Unturned, unscaled, at a whole-metre place, and every frame above it too.)
            for (I3D_frame *f = AsFrame(sector); f; f = f->m_parent) {
                const S_vector at = f->m_localMatrix(3);
                f->m_localMatrix.Identity();
                f->m_localMatrix(3) = S_vector(std::floor(at.x), std::floor(at.y), std::floor(at.z));
                f->m_rot = S_quat(1.0f, 0.0f, 0.0f, 0.0f);
                f->m_scale = S_vector(1.0f, 1.0f, 1.0f);
                f->m_frameFlags &= ~uint32_t(FRMFLAGS_SETPOS_CLEAR);
            }
        }
        for (int i = 0; i < g_modelCount; ++i) {
            const S_BdModel &m = c.models[size_t(i)];
            uint8_t *parent = m.nested ? g_models[side][i - 1] : sector;
            uint8_t *model = Child(parent, m.type, m.name < 0 ? F("unnamed %d", i) : F("%s", MODEL_NAMES[m.name]), m.name >= 0);
            Name(model, F("model %d", i));
            AsFrame(model)->m_localMatrix.m[3][0] = m.x;
            AsFrame(model)->m_localMatrix.m[3][1] = m.y;
            AsFrame(model)->m_localMatrix.m[3][2] = m.z;
            if (m.facing) {
                // (Rows exact: x (1 0 0), y and z vertical; or z 30 degrees down: FlyAway's sum then 1 long.)
                S_matrix &l = AsFrame(model)->m_localMatrix;
                const float s = m.facing == 1 ? -1.0f : 1.0f;
                for (int r = 0; r < 3; ++r)
                    for (int k = 0; k < 3; ++k)
                        l.m[r][k] = 0.0f;
                l.m[0][0] = 1.0f;
                if (m.facing >= 4) {
                    const float up = m.facing >= 6 ? 1.0f : -1.0f;
                    l.m[1][2] = -up;
                    l.m[2][1] = up;
                    l.m[2][m.facing % 2 == 0 ? 0 : 2] = -1e-6f;
                } else if (m.facing == 3) {
                    l.m[1][1] = 0.8660254f;
                    l.m[1][2] = 0.5f;
                    l.m[2][1] = -0.5f;
                    l.m[2][2] = 0.8660254f;
                } else {
                    l.m[1][2] = -s;
                    l.m[2][1] = s;
                }
                AsFrame(model)->m_rot.Make(l);
            }
            AsFrame(model)->m_frameFlags &= ~uint32_t(FRMFLAGS_SETPOS_CLEAR | FRMFLAGS_WMATRIX_VALID);
            if (m.locked)
                AsFrame(model)->m_frameFlags |= FRMFLAGS_POS_LOCKED;
            Child(model, FRAME_VISUAL, "body");
            if (m.leftWing)
                Name(Child(model, FRAME_VISUAL, "Object03"), F("left wing %d", i));
            if (m.rightWing)
                Name(Child(model, FRAME_VISUAL, "Object01"), F("right wing %d", i));
            if (m.foreignData) {
                // (Another's data: the original's start +0x10, the port's own offset, both the same vector.)
                uint8_t *data = static_cast<uint8_t *>(Block(0x80));
                const S_vector v(m.foreign, m.foreign, m.foreign);
                std::memcpy(data + offsetof(C_Bird, m_startPos), &v, sizeof v);
                std::memcpy(data + 0x10, &v, sizeof v);
                Name(data, F("foreign data %d", i));
                AsFrame(model)->m_data = reinterpret_cast<S_FrameData *>(data);
            }
            g_models[side][i] = model;
        }
        g_watchCamera[side] = Child(nullptr, FRAME_CAMERA, "watch camera");
        Name(g_watchCamera[side], "watch camera");
        AsFrame(g_watchCamera[side])->m_localMatrix.Identity();
        AsFrame(g_watchCamera[side])->m_rot = S_quat(1.0f, 0.0f, 0.0f, 0.0f);
        AsFrame(g_watchCamera[side])->m_frameFlags &= ~uint32_t(FRMFLAGS_SETPOS_CLEAR);
        SetFarClip(c.farClip);
        if (side) {
            ClearOrigItems(O_BIRDS);
            ClearOrigItems(O_SPARE_MODELS);
        } else {
            g_birds.clear();
            g_spareBirdModels.clear();
        }
        g_fakeBase = fakeBase;
        g_fakeCount = 0;
        g_nextHandle = 1;
        std::srand(randSeed);
        g_randZeros = c.randZeros;
        g_log[side].clear();
        std::vector<std::string> &out = side ? r.orig : r.port;
        g_case = SIDE_NAMES[side];
        for (const std::string &s : BirdsState())
            out.push_back(s);
        static const int trace = std::getenv("HD2_BD_TRACE") ? std::atoi(std::getenv("HD2_BD_TRACE")) : -1;
        for (size_t i = 0; i < c.ops.size(); ++i) {
            ++g_opCounts[c.ops[i].kind];
            if (trace == g_bdCases)
                std::printf("trace %s op %d kind %s a %d b %d c %d d %d\n", SIDE_NAMES[side], int(i), OP_KIND_NAMES[c.ops[i].kind],
                            c.ops[i].a, c.ops[i].b, c.ops[i].c, c.ops[i].d);
            out.push_back(RunBdOp(c.ops[i]));
            for (const std::string &s : g_log[side])
                out.push_back("  call " + s);
            g_log[side].clear();
            for (const std::string &s : BirdsState())
                out.push_back("  " + s);
        }
        // The end: the test's birds deleted, the mission's freed.
        for (uint32_t bird : g_loose[side]) {
            if (side) {
                OriginalAt<T_BirdVoid>(O_BIRD_DTOR)(reinterpret_cast<void *>(bird));
                O_AlignedFree(reinterpret_cast<void *>(bird));
            } else {
                delete reinterpret_cast<C_Bird *>(bird);
            }
        }
        g_loose[side].clear();
        if (side)
            OriginalAt<T_BirdVoid>(O_FREE_BIRDS)(OriginalAt<void *>(O_BIRDS));
        else
            FreeBirds();
        g_case = "";
        for (const std::string &s : g_log[side])
            out.push_back("call " + s);
        g_log[side].clear();
        if (side) {
            ClearOrigItems(O_BIRDS);
            ClearOrigItems(O_SPARE_MODELS);
        } else {
            g_birds.clear();
            g_spareBirdModels.clear();
        }
    }
    static const int only = std::getenv("HD2_BD_ONLY") ? std::atoi(std::getenv("HD2_BD_ONLY")) : 0;
    if (g_bdShow && (!only || only == g_bdCases)) {
        std::printf("%s\n", g_current.c_str());
        for (const std::string &s : r.port)
            std::printf("  %s\n", s.c_str());
        if (g_bdShow == 2)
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

void SetUpBirds()
{
    SetUpCmd();
    SetUpBirdAnswers();
    PatchRandSlots();
    const struct {
        uint32_t at;
        const void *to;
    } redirects[] = {
        {0x007e52d8, reinterpret_cast<const void *>(&O_dbgPrintf)},
        {0x007e562e, reinterpret_cast<const void *>(&O_Atexit)},
        {0x007e53c2, reinterpret_cast<const void *>(&O_AlignedMalloc)},
        {0x007e559c, reinterpret_cast<const void *>(&O_AlignedFree)},
    };
    for (const auto &x : redirects)
        RedirectOriginal(x.at, x.to);
}

}  // namespace H

int main()
{
    using namespace H;
    std::puts("bd_diff: main");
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
        std::printf("bd_diff: no original executable (HD2_ORIGINAL_EXE): nothing to compare with\n");
        return 1;
    }
    _controlfp(0x00020000u, 0x00030000u);                       // _PC_24, _MCW_PC: the game's precision
    if (const char *s = std::getenv("HD2_BD_SEED"))
        g_seed = uint32_t(std::strtoul(s, nullptr, 10)) | 1;
    if (const char *s = std::getenv("HD2_BD_SHOW"))
        g_bdShow = std::atoi(s) ? std::atoi(s) : 1;
    int cases = std::getenv("HD2_BD_QUICK") ? 300 : 1500;
    if (const char *s = std::getenv("HD2_BD_CASES"))
        cases = std::atoi(s);
    new (&reinterpret_cast<C_game *>(g_portGameBuf)->m_missionName) C_str();
    SetUp();
    SetUpBirds();
    SetMission("AFRICA1");
    CreateThread(nullptr, 0, Watchdog, nullptr, 0, nullptr);
    for (int n = 0; n < cases; ++n)
        RunBdCase(RandomBdCase());
    std::string ops;
    for (int i = 0; i < OP_KINDS; ++i)
        ops += F("%s%s %d", i ? ", " : "", OP_KIND_NAMES[i], g_opCounts[i]);
    std::printf("bd_diff: %d cases (%s), %d calls logged, %d skipped (overruns), %d checks, %d failures\n", g_bdCases,
                ops.c_str(), g_calls[0], g_overruns, checks, failures);
    std::printf("bd_diff: rand %d calls, %d zero or one\n", g_testRandCalls, g_testRandZeros);
    return failures != 0;
}
