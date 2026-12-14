// Versions: the destructible objects (game/versions.cpp) against the original executable's (0x0043adb0..0x0043f1e0: the
// keepers, the masters, the collision boxes, the module). cmd_diff.cpp's world, fakes and call logger are included
// (CMD_DIFF_NO_MAIN); the module's calls go through vr_calls.s / vr_calls.inc (gen_cmd_calls.py vr): the collision
// world's AddVolume, MoveVolume and RemoveVolume (with the volume's contents), the particles' Create, the sound module's
// Play, the net game's messages and the bit stream, the engine's slots. The physics module is a fake (CreateObject and
// ApplyImpulse logged); the scripts' OnHit and OnDeath are logged (the port's patched, the original's redirected). The
// model and version model caches are each side's own (the original inlines the versions'); their models' Open is
// answered: a versions file gets the case's stages. RandomFloat is the original's on both sides, the LS3DF math
// LS3DF.dll's. The original's module is its global, built by its constructor.
//
// Each case: one to five scene models (under the scene, or under a turned, scaled dummy; scaled; with a script or not;
// their file's name with and without folders and dots, none), each with parts (visuals of several types, dummies and
// joints; the user properties a "version" with and without its numbers, in any case, or none of it; projectors and
// others under them), parts without a model or with an owner that is none; every versions file found or not (a bad
// version, a bad time, out of memory, cancelled; in the second directory), its stages one to four deep with their debris.
// Then the same random sequence on each side: StartMission, StopMission, RestartMission, DamageFrame, DamageAll, the
// keepers' Damage and SetVersion, AddKeeper, SaveGame, LoadGame (after a restart: the file saved, or a made one), the
// network state written and read, OnMessage, the role, the frames changed. Compared after each step: the answer, every
// call, the masters with their keepers, stages and collision boxes, the boxes kept, the damaged models, every frame the
// module may touch.
//
// Not given, what the original crashes on: a saved game or a network state that names a part or a model already gone; a
// state that uses up a model's last part with another to come; OnMessage using up a model's last part (a client without
// the versions file the server has); DamageFrame on a visual without an owner model that outlived its part.
// Nor properties of 1,024 characters or file names of 128 (the original's buffers).
// Not compared: the volumes' centre w and an empty box's centre (the original's stack), the "Version cache"
// words of the cache's debug texts.
// MinGW; build_vr.bat; runs vr_diff.exe ("vr_diff: N cases ..., N checks, 0 failures"). Env: HD2_VR_CASES (default
// 1,500; HD2_VR_QUICK: 300), HD2_VR_SEED, HD2_VR_SHOW (1: the port's lines; 2: both), HD2_VR_ONLY (the case shown),
// HD2_VR_TRACE (each step named as it starts).
#define HARNESS_NAME "vr_diff"
#define CMD_CALLS_INC "vr_calls.inc"
#define CMD_DIFF_NO_MAIN
#include "cmd_diff.cpp"

#include <functional>

#define private public
#define protected public
#include "common/chunk.h"
#define g_noPhysicsObject g_noPhysicsObjectOfPhysicsH   // (cmd_diff.cpp declares the port's its own way)
#include "game/physics.h"
#undef g_noPhysicsObject
#define g_noPhysicsObject ((T_PhysicsObject)(g_noPhysicsObject))
#include "game/resource_cache.h"
#include "game/versions.cpp"
#undef g_noPhysicsObject
#undef protected
#undef private

static_assert(offsetof(S_VersionCollision, volume) == 0x80, "collision layout");

// ---- the port's side of what the module calls and the test provides ----
int RW_DATA_CALL dtaOpenWrite(const char *name, int) { return H::FileOpenWrite(name); }
int RW_DATA_CALL dtaSeek(int h, int offset, int origin) { return H::FileSeek(h, offset, origin); }
int RW_DATA_CALL dtaWrite(int h, const void *data, int size) { return H::FileWrite(h, data, size); }
namespace H {
void LogDebugText(const char *format, va_list args)
{
    char text[2048];
    std::vsnprintf(text, sizeof text, format, args);
    if (!*g_case)
        return;
    const char *t = text;
    if (std::strncmp(t, "Version cache : ", 16) == 0)   // (the original's inlined Get; the port's "Cache : ...")
        t += 8;
    std::string s = t;
    if (s.compare(0, 6, "cache ") == 0)
        s[0] = 'C';
    g_log[g_side].push_back("dbgPrintf " + s);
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
S_vector __stdcall S_matrix::GetScale() const
{
    static const auto f = Ls3dfFn<void *(__stdcall *)(const S_matrix *, float *)>("?GetScale@S_matrix@@QBG?AUS_vector@@XZ");
    alignas(16) float r[4] = {};
    f(this, r);
    return S_vector(r[0], r[1], r[2]);
}
// RandomFloat: the original's on both sides (its rand the test's).
float RandomFloat(float max) { return OriginalAt<float(__stdcall *)(float)>(0x00475190)(max); }

namespace H {

#define OT __attribute__((thiscall))
#define FC __attribute__((fastcall))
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
std::string Words(const void *p, int n)
{
    std::string s;
    for (int i = 0; i < n; ++i) {
        uint32_t u = At<uint32_t>(p, uint32_t(4 * i));
        if (u == 0x80000000u)                           // (-0: as 0)
            u = 0;
        s += F(i ? " %08x" : "%08x", u);
    }
    return s;
}
std::string Hex(const std::string &bytes)
{
    std::string s;
    for (char c : bytes)
        s += F("%02x", uint8_t(c));
    return s;
}
struct S_Rng {
    uint32_t s;
    explicit S_Rng(uint32_t seed) : s(seed * 2654435761u + 12345u) { s += s == 0; }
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

// ---- the original's ----
constexpr uint32_t O_MODULE = 0x00899978, O_LOADING = 0x00899974, O_NO_PHYSICS_OBJECT = 0x00832cdc;
constexpr uint32_t O_MODEL_CACHE = 0x008aeda0, O_VERSION_CACHE = 0x008aecb0;
using T_Void = void(OT *)(void *);
using T_Bool = void(OT *)(void *, uint32_t);
using T_Object = uint32_t(OT *)(void *, void *);
uint8_t *OrigModule() { return OriginalAt<uint8_t *>(O_MODULE); }

// The module's lists on the current side (the original's MSVC 6 vectors: first +4, last +8).
template <class T> std::vector<T> OrigList(const uint8_t *v)
{
    std::vector<T> out;
    for (T *p = At<T *>(v, 4), *e = At<T *>(v, 8); p && p < e; ++p)
        out.push_back(*p);
    return out;
}
std::vector<uint8_t *> Masters()
{
    if (g_side)
        return OrigList<uint8_t *>(OrigModule() + 0x0C);
    std::vector<uint8_t *> v;
    for (C_VersionMaster *m : g_versionsModule.m_masters)
        v.push_back(reinterpret_cast<uint8_t *>(m));
    return v;
}
std::vector<uint8_t *> Keepers(uint8_t *master)
{
    if (g_side)
        return OrigList<uint8_t *>(master + 0x10);
    std::vector<uint8_t *> v;
    for (C_VersionKeeper *k : reinterpret_cast<C_VersionMaster *>(master)->m_keepers)
        v.push_back(reinterpret_cast<uint8_t *>(k));
    return v;
}
I3D_frame *KeeperFrame(uint8_t *k) { return g_side ? At<I3D_frame *>(k, 0) : reinterpret_cast<C_VersionKeeper *>(k)->m_frame; }

// ---- one case ----
enum {
    OP_START, OP_STOP, OP_RESTART, OP_DAMAGE_FRAME, OP_DAMAGE_ALL, OP_DAMAGE, OP_SET_VERSION, OP_ADD_KEEPER, OP_SAVE, OP_LOAD,
    OP_WRITE_STATE, OP_READ_STATE, OP_MESSAGE, OP_ROLE, OP_POKE, OP_PARSE, OP_COLLISION, OP_COUNT
};
const char *const OP_NAMES[] = {"Start", "Stop", "Restart", "DamageFrame", "DamageAll", "Damage", "SetVersion", "AddKeeper",
                                "Save", "Load", "WriteState", "ReadState", "Message", "Role", "Poke", "Parse", "Collision"};
const int OP_WEIGHTS[OP_COUNT] = {2, 1, 2, 14, 7, 12, 10, 3, 5, 7, 5, 6, 8, 5, 7, 3, 3};
struct S_VrOp {
    int kind = OP_START;
    uint32_t a = 0, b = 0, c = 0, d = 0;
};
struct S_VrCase {
    uint32_t sceneSeed = 0, fileSeed = 0;
    int maxEntries = 256;
    std::vector<S_VrOp> ops;
};
int g_vrCases, g_vrOps, g_vrSwaps, g_vrPieces, g_vrOpens, g_vrGone, g_opCounts[OP_COUNT];

S_VrCase RandomVrCase()
{
    S_VrCase c;
    c.sceneSeed = U32();
    c.fileSeed = U32();
    c.maxEntries = P(0.8) ? 256 : I(1, 3);
    c.ops.push_back({OP_ROLE, U32(), 0, 0, 0});
    c.ops.push_back({OP_START, 1, 0, 0, 0});
    int all = 0;
    for (int w : OP_WEIGHTS)
        all += w;
    for (int n = I(3, 30); n > 0; --n) {
        S_VrOp op;
        int r = I(0, all - 1);
        for (op.kind = 0; r >= OP_WEIGHTS[op.kind]; ++op.kind)
            r -= OP_WEIGHTS[op.kind];
        op.a = U32();
        op.b = U32();
        op.c = U32();
        op.d = U32();
        c.ops.push_back(op);
    }
    return c;
}

// ---- the scene ----
struct S_VrBuilt {
    std::vector<uint8_t *> top;                         // (the scene's own children)
    std::vector<uint8_t *> models, parts, frames;       // (frames: all the test's and the module's)
    uint8_t *physics = nullptr;
    int objects = 0;
    std::deque<std::string> texts;
    std::vector<uint32_t> bits;                         // (the bits the stream answers)
    size_t bitAt = 0;
    std::string saved;                                  // (the last file saved)
    std::vector<int> savedShape;
};
S_VrBuilt g_built[2];
S_VrBuilt &B() { return g_built[g_side]; }
const S_VrCase *g_vrCase;
const char *Text(const std::string &s)
{
    B().texts.push_back(s);
    return B().texts.back().c_str();
}
std::string FrameName(const void *frame) { return NameOf(Ptr(frame)); }

const uint32_t VISUALS[] = {I3DVISUAL_OBJECT, I3DVISUAL_LMAP, I3DVISUAL_LMAP, I3DVISUAL_SINGLEMESH, I3DVISUAL_PROJECTOR};
void SetVisual(uint8_t *b, uint32_t type)
{
    W().frames.back().visualType = type;
    *reinterpret_cast<void ***>(b) = EngineVtable(type == I3DVISUAL_LMAP ? "I3D_lmap_visual"
                                                  : type == I3DVISUAL_PROJECTOR ? "I3D_projector" : "I3D_object_visual");
}
uint8_t *MakeFrame(S_Rng &r, uint8_t *parent, int type, const std::string &name, uint8_t *owner)
{
    uint8_t *b = NewFrame(type, name);
    I3D_frame *f = AsFrame(b);
    f->m_name = W().frames.back().name.c_str();
    f->m_ownerModel = reinterpret_cast<I3D_frame *>(owner);
    f->m_frameFlags |= 1;
    if (r.P(0.3))
        f->m_scale = S_vector(r.I(1, 12) * 0.25f, r.I(1, 12) * 0.25f, r.I(1, 12) * 0.25f);
    if (r.P(0.2))
        f->m_frameFlags &= ~uint32_t(FRMFLAGS_LMATRIX_VALID);
    if (r.P(0.2))
        f->m_frameFlags &= ~uint32_t(FRMFLAGS_ROT_DIRTY);
    if (r.P(0.04))
        f->m_frameFlags |= FRMFLAGS_POS_LOCKED;
    if (type == FRAME_VISUAL) {
        SetVisual(b, VISUALS[r.I(0, 3)]);
        Ref<uint32_t>(b, 0x1D0) = r.Next();
        Ref<int>(b, 0x210) = r.I(0, 2);
        for (int k = 0; k < 3; ++k)
            for (int w = 0; w < 3; ++w)
                Ref<uint32_t>(b, uint32_t(0x218 + 0x38 * k + 4 * w)) = uint32_t(r.I(0, 99));
    }
    if (parent)
        LinkUnder(b, parent);
    B().frames.push_back(b);
    return b;
}
// User properties: a "version" mostly, its numbers here or missing, in any case, the others.
std::string MakeProps(S_Rng &r, bool stage)
{
    if (r.P(stage ? 0.1 : 0.08))
        return "";
    std::string s;
    static const char *const before[] = {"", "", "name=a ", "\r\n", "wood "};
    s += before[r.I(0, 4)];
    if (r.P(0.9)) {
        static const char *const keys[] = {"version", "version ", "Version", "VERSION ", "version=", "versions "};
        s += keys[stage ? r.I(0, 1) : r.P(0.8) ? r.I(0, 3) : r.I(4, 5)];
        if (r.P(0.9))
            s += F("%d", r.P(0.9) ? r.I(1, 60) : r.I(-5, 0));
        s += " ";
    }
    if (stage) {
        if (r.P(0.6))
            s += F("sound %d ", r.I(-1, 9));
        return s;
    }
    if (r.P(0.6))
        s += F("particle %d ", r.I(-1, 12));
    if (r.P(0.7))
        s += F("%s %d ", r.P(0.5) ? "matid" : "MatID", r.I(0, 20));
    if (r.P(0.3))
        s += r.P(0.5) ? "trans" : "Transparent";
    return s;
}
const char *const FILES[] = {"models\\crate.4ds", "models\\sub.dir\\fence.i3d", "box.4ds", "a\\b.c\\box", "window", "", "x\\",
                             ".4ds"};
constexpr int PART_NAMES = 4;
void BuildScene(uint32_t seed)
{
    S_Rng r(seed);
    S_VrBuilt &b = B();
    uint8_t *dummy = MakeFrame(r, nullptr, FRAME_DUMMY, "holder", nullptr);
    b.top.push_back(dummy);
    const int models = r.I(1, 5);
    for (int m = 0; m < models; ++m) {
        const bool under = r.P(0.4);
        uint8_t *model = MakeFrame(r, under ? dummy : nullptr, r.P(0.95) ? FRAME_MODEL : FRAME_DUMMY, F("crate%d", m), nullptr);
        if (!under)
            b.top.push_back(model);
        b.models.push_back(model);
        Ref<const char *>(model, 0x134) = r.P(0.04) ? nullptr : FILES[r.P(0.8) ? r.I(0, 4) : r.I(5, 7)];
        Ref<float>(model, 0x15C) = 0.0f;
        if (r.P(0.15))
            AsFrame(model)->m_userProps = Text(MakeProps(r, false));
        if (r.P(0.6)) {
            S_FrameData *d = reinterpret_cast<S_FrameData *>(Block(0x20));
            d->physicsObject = g_side ? *OriginalAt<S_PhysicsHandle **>(O_NO_PHYSICS_OBJECT) : (S_PhysicsHandle *)(g_noPhysicsObject);
            if (r.P(0.6)) {
                d->script = reinterpret_cast<C_Script *>(Block(0x200));
                Name(d->script, F("script of crate%d", m));
            }
            AsFrame(model)->m_data = d;
        }
        for (int p = 0, n = r.P(0.1) ? 0 : r.I(1, PART_NAMES); p < n; ++p) {
            uint8_t *owner = r.P(0.94) ? model : r.P(0.5) ? nullptr : dummy;
            const bool prefixed = r.P(0.5);
            uint8_t *part = MakeFrame(r, model, r.P(0.92) ? FRAME_VISUAL : r.P(0.5) ? FRAME_DUMMY : FRAME_JOINT,
                                      F(prefixed ? "crate%d.part%d" : "%.0dpart%d", prefixed ? m : 0, p), owner);
            if (prefixed)
                AsFrame(part)->m_nameOffset = 7;
            if (r.P(0.02))
                AsFrame(part)->m_name = nullptr;
            AsFrame(part)->m_userProps = r.P(0.03) ? nullptr : Text(MakeProps(r, false));
            b.parts.push_back(part);
            for (int k = r.P(0.5) ? 0 : r.I(1, 3); k > 0; --k) {
                const bool projector = r.P(0.6);
                uint8_t *child = MakeFrame(r, part, projector ? FRAME_VISUAL : FRAME_JOINT, F("on%d.%d.%d", m, p, k), owner);
                if (projector)
                    SetVisual(child, I3DVISUAL_PROJECTOR);
            }
        }
    }
    if (r.P(0.2)) {                                     // (a part of no model)
        uint8_t *loose = MakeFrame(r, nullptr, FRAME_VISUAL, "loose", nullptr);
        AsFrame(loose)->m_userProps = Text("version 10 matid 2");
        b.top.push_back(loose);
        b.parts.push_back(loose);
    }
}
// A versions file's contents: for some of the parts' names, the stages.
void BuildVersions(uint8_t *model, const std::string &file)
{
    uint32_t h = g_vrCase->fileSeed;
    for (char ch : file)
        h = (h ^ uint8_t(ch)) * 16777619u;
    S_Rng r(h);
    for (int p = 0; p < PART_NAMES; ++p) {
        if (r.P(0.12))
            continue;
        uint8_t *at = model;
        for (int stage = 0, n = r.I(1, 4); stage < n; ++stage) {
            uint8_t *s = MakeFrame(r, at, FRAME_VISUAL, stage ? F("stage%d.%d", p, stage) : F("part%d", p), model);
            AsFrame(s)->m_userProps = r.P(0.05) ? nullptr : Text(MakeProps(r, true));
            if (r.P(0.5)) {
                uint8_t *debris = MakeFrame(r, s, FRAME_DUMMY, F("debris%d.%d", p, stage), model);
                for (int k = r.I(0, 3); k > 0; --k)
                    MakeFrame(r, debris, r.P(0.85) ? FRAME_VISUAL : FRAME_JOINT, F("piece%d.%d.%d", p, stage, k), model);
            }
            if (r.P(0.15))
                MakeFrame(r, s, FRAME_JOINT, F("joint%d.%d", p, stage), model);
            at = s;
        }
    }
}

// ---- the fakes ----
std::string VolumeText(const uint8_t *v)
{
    const uint8_t *c = v - 0x80;
    return F("flags %08x frame %s type %08x box ", At<uint32_t>(v, 0), FrameName(At<void *>(v, 4)).c_str(), At<uint32_t>(v, 8)) +
           Words(v + 0x10, 3) + " " + Words(v + 0x20, 3) +
           (At<float>(v, 0x10) <= At<float>(v, 0x20) ? " centre " + Words(v + 0x30, 3) : std::string(" empty")) +
           F(" matrix %d %d actor %08x radius ", int(At<const uint8_t *>(v, 0x40) == c + 0x40), int(At<const uint8_t *>(v, 0x44) == c),
             At<uint32_t>(v, 0x48)) +
           Words(v + 0x4C, 5) + " inverse " + Words(c, 16) + " world " + Words(c + 0x40, 16);
}
uint32_t OT FakeCreateObject(void *, const uint8_t *desc)
{
    g_log[g_side].push_back("C_PhysicsModule::CreateObject(" + FrameName(At<void *>(desc, 0)) +
                            F(" type %d callback %08x context %08x material %d bytes %08x unknown18 %d radius %08x)",
                              At<int>(desc, 4), At<uint32_t>(desc, 8), At<uint32_t>(desc, 0xC), At<int>(desc, 0x10),
                              At<uint32_t>(desc, 0x14), At<int>(desc, 0x18), At<uint32_t>(desc, 0x28)));
    g_vrPieces += g_side;
    if (NextFake() % 4 == 0)
        return g_side ? *OriginalAt<uint32_t *>(O_NO_PHYSICS_OBJECT) : Ptr(g_noPhysicsObject);
    uint8_t *o = Block(0x20);
    Name(o, F("physics object %d", B().objects++));
    return Ptr(o);
}
void OT FakeApplyImpulse(void *, void *object, const float *impulse, const float *point, uint32_t factor)
{
    g_log[g_side].push_back("C_PhysicsModule::ApplyImpulse(" + NameOf(Ptr(object)) + " " + Words(impulse, 3) + " " + Words(point, 3) +
                            F(" %08x)", factor));
}
void OT FakeUnknownSlot(void *)
{
    std::printf("vr_diff: the physics module's other slot called (%s)\n", g_current.c_str());
    std::exit(3);
}
void OT B_OnHit(void *script) { g_log[g_side].push_back("C_Script::OnHit(" + NameOf(Ptr(script)) + ")"); }
void OT B_OnDeath(void *script) { g_log[g_side].push_back("C_Script::OnDeath(" + NameOf(Ptr(script)) + ")"); }

void Stale(I3D_frame *x)
{
    x->m_frameFlags &= ~uint32_t(FRMFLAGS_SETPOS_CLEAR);
    for (I3D_frame *c = x->m_firstChild; c; c = c->m_nextSibling)
        Stale(c);
}
void SetUpVrAnswers()
{
    // EnumFrames as LS3DF's: first to last, depth first; 2 ends it, 1 skips the frame's children.
    g_answers["I3D_scene::EnumFrames"] = [](const std::vector<uint32_t> &a) {
        using T_Proc = uint32_t(__stdcall *)(void *, void *);
        const T_Proc proc = reinterpret_cast<T_Proc>(a[1]);
        void *context = reinterpret_cast<void *>(a[2]);
        std::function<bool(I3D_frame *)> visit = [&](I3D_frame *f) {
            const uint32_t r = proc(f, context);
            if (r == 2)
                return false;
            for (I3D_frame *c = f->m_firstChild; c && r != 1; c = c->m_nextSibling)
                if (!visit(c))
                    return false;
            return true;
        };
        for (uint8_t *f : std::vector<uint8_t *>(B().top))
            if (!visit(AsFrame(f)))
                break;
        return 0u;
    };
    // (The model cache's Duplicate: the copies' game data detached.)
    g_answers["I3D_frame::EnumFrames"] = [](const std::vector<uint32_t> &) { return 0u; };
    g_answers["I3D_frame::SetOn"] = [](const std::vector<uint32_t> &a) {
        I3D_frame *f = reinterpret_cast<I3D_frame *>(a[0]);
        f->m_frameFlags = (a[1] & 0xFF) ? (f->m_frameFlags | 1u) : (f->m_frameFlags & ~1u);
        return 0u;
    };
    g_answers["I3D_frame::SetPos"] = [](const std::vector<uint32_t> &a) {
        I3D_frame *f = reinterpret_cast<I3D_frame *>(a[0]);
        f->m_localMatrix(3) = *reinterpret_cast<const S_vector *>(a[1]);
        f->m_frameFlags |= FRMFLAGS_CHANGED;
        Stale(f);
        return 0u;
    };
    g_answers["I3D_frame::Update"] = [](const std::vector<uint32_t> &a) {
        Stale(reinterpret_cast<I3D_frame *>(a[0]));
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
        Stale(c);
        return 0u;
    };
    // A copy of a visual: its lightmap records, its flags, a projector of its own now and then; the source logged.
    g_answers["I3D_frame::Duplicate"] = [](const std::vector<uint32_t> &a) {
        uint8_t *to = reinterpret_cast<uint8_t *>(a[0]);
        const uint8_t *from = reinterpret_cast<const uint8_t *>(a[1]);
        std::memcpy(to + 0x1D0, from + 0x1D0, 0x140);
        S_Rng r(NextFake());
        if (r.P(0.3)) {
            uint8_t *child = MakeFrame(r, to, FRAME_VISUAL, F("copied%d", W().created++), nullptr);
            SetVisual(child, r.P(0.7) ? I3DVISUAL_PROJECTOR : I3DVISUAL_OBJECT);
        }
        if (r.P(0.05))
            AsFrame(to)->m_frameFlags |= FRMFLAGS_POS_LOCKED;
        if (r.P(0.1))
            AsFrame(to)->m_data = nullptr;
        return 0u;
    };
    g_answers["I3D_driver::CreateVisual"] = [](const std::vector<uint32_t> &a) {
        if (NextFake() % 24 == 0)
            return 0u;
        S_Rng r(NextFake());
        uint8_t *b = MakeFrame(r, nullptr, FRAME_VISUAL, F("visual%d", W().created++), nullptr);
        SetVisual(b, a[1]);
        g_vrSwaps += g_side;
        if (r.P(0.1)) {
            S_FrameData *d = reinterpret_cast<S_FrameData *>(Block(0x20));
            AsFrame(b)->m_data = d;
        }
        return Ptr(b);
    };
    g_answers["I3D_driver::GetHierarchyBBox"] = [](const std::vector<uint32_t> &a) {
        S_Rng r(NextFake());
        float *box = reinterpret_cast<float *>(a[1]);
        for (int i = 0; i < 4; ++i) {
            box[i] = -float(r.I(0, 4000)) * 0.00317f;
            box[4 + i] = float(r.I(0, 4000)) * 0.00317f;
        }
        if (r.P(0.15)) {                                // (empty; no width)
            box[0] = 1.0f;
            box[4] = r.P(0.5) ? 1.0f : -1.0f;
        }
        return a[1];
    };
    g_answers["I3D_frame::UpdateBound"] = [](const std::vector<uint32_t> &a) {
        I3D_frame *f = reinterpret_cast<I3D_frame *>(a[0]);
        static const float radii[] = {0.0f, 0.05f, 0.1f, 0.10000001f, 0.5f, 3.0f};
        f->m_bound.radius = radii[NextFake() % 6];
        f->m_frameFlags |= FRMFLAGS_BOUND_VALID;
        return 0u;
    };
    g_answers["I3D_model::Open"] = [](const std::vector<uint32_t> &a) {
        ++g_vrOpens;
        const std::string path = reinterpret_cast<const char *>(a[1]);
        const bool versions = path.compare(0, 2, "v1") == 0 || path.compare(0, 2, "v2") == 0;
        uint32_t h = g_vrCase ? g_vrCase->fileSeed ^ 77u : 1u;
        for (char ch : path)
            h = (h ^ uint8_t(ch)) * 16777619u;
        switch (S_Rng(h).I(0, 23)) {
        case 0: case 1: case 2: case 3: return uint32_t(I3DERR_NOFILE);
        case 4: return uint32_t(I3DERR_BADFILEVERSION);
        case 5: return uint32_t(I3DERR_BADFILETIME);
        case 6: return uint32_t(I3DERR_OUTOFMEM);
        case 7: return uint32_t(I3DERR_CANCELED);
        case 8: return 0x80004005u;
        default: break;
        }
        if (versions)
            BuildVersions(reinterpret_cast<uint8_t *>(a[0]), path.substr(3));
        return S_Rng(h).P(0.1) ? 1u : 0u;
    };
    g_answers["I3D_model::DuplicateModel"] = [](const std::vector<uint32_t> &) { return 0u; };
    g_answers["GetPhysicsModule"] = [](const std::vector<uint32_t> &) { return Ptr(B().physics); };
    g_extraQuiet.insert("GetPhysicsModule");
    g_extraQuiet.insert("SetFrameData");                // (the port's: the data first, then its master; compared after)
    for (const char *name : {"C_CollisionWorld::AddVolume", "C_CollisionWorld::MoveVolume", "C_CollisionWorld::RemoveVolume"})
        g_answers[name] = [](const std::vector<uint32_t> &a) {
            g_log[g_side].push_back(" volume " + VolumeText(reinterpret_cast<const uint8_t *>(a[1])));
            return 0u;
        };
    g_answers["C_NetGame::CreateMessage"] = [](const std::vector<uint32_t> &) { return NextFake() % 3 ? Ptr(W().bitstream) : 0u; };
    g_answers["C_BitStream::ReadBits"] = [](const std::vector<uint32_t> &) {
        S_VrBuilt &b = B();
        if (b.bitAt >= b.bits.size()) {
            std::printf("vr_diff: bits read past the test's (%s, %s)\n", g_current.c_str(), g_case);
            std::exit(3);
        }
        return b.bits[b.bitAt++];
    };
}

// ---- the dumps ----
std::string DataText(const I3D_frame *f)
{
    const S_FrameData *d = f->m_data;
    if (!d)
        return "no data";
    const std::vector<uint8_t *> masters = Masters();
    int master = d->versionMaster ? -2 : -1, keeper = d->versionKeeper ? -2 : -1;
    for (size_t i = 0; i < masters.size(); ++i) {
        if (!masters[i])
            continue;
        // (A frame the module no longer has may keep a pointer to a part gone: its address means nothing.)
        const void *frame = g_side ? At<void *>(masters[i], 8) : reinterpret_cast<C_VersionMaster *>(masters[i])->m_frame;
        bool ours = frame == f;
        const std::vector<uint8_t *> keepers = Keepers(masters[i]);
        for (size_t k = 0; k < keepers.size(); ++k)
            if (keepers[k] && KeeperFrame(keepers[k]) == f) {
                ours = true;
                if (keepers[k] == reinterpret_cast<uint8_t *>(d->versionKeeper))
                    keeper = int(100 * i + k);
            }
        if (ours && masters[i] == reinterpret_cast<uint8_t *>(d->versionMaster))
            master = int(i);
    }
    const uint32_t none = g_side ? *OriginalAt<uint32_t *>(O_NO_PHYSICS_OBJECT) : Ptr(g_noPhysicsObject);
    return F("data actor %d script %s physics %d master %d keeper %d", int(d->actor != nullptr), NameOf(Ptr(d->script)).c_str(),
             int(Ptr(d->physicsObject) == none), master, keeper);
}
template <class T> std::string ListText(const std::vector<T> &v, bool frames)
{
    std::string s = "[";
    for (const T &x : v)
        s += " " + (frames ? FrameName(reinterpret_cast<const void *>(x)) : F("%d", int(uint32_t(x))));
    return s + " ]";
}
template <class T> std::vector<uint32_t> Raw(const std::vector<T> &v)
{
    std::vector<uint32_t> out;
    for (const T &x : v)
        out.push_back(uint32_t(x));
    return out;
}
void KeeperText(std::vector<std::string> &out, uint8_t *k)
{
    if (!k) {
        out.push_back("    keeper none");
        return;
    }
    std::vector<uint32_t> hits, frames, debris, sounds;
    std::string s;
    if (g_side) {
        hits = OrigList<uint32_t>(k + 0x1C - 0);
        frames = OrigList<uint32_t>(k + 0x2C);
        debris = OrigList<uint32_t>(k + 0x3C);
        sounds = OrigList<uint32_t>(k + 0x4C);
        s = F("hp %d particle %d material %d version %d loaded %d stages %d index %d transparent %d", At<int>(k, 8), At<int>(k, 0xC),
              At<int>(k, 0x10), At<int>(k, 0x14), int(k[0x18]), At<int>(k, 0x5C), At<int>(k, 0x60), int(k[0x64]));
    } else {
        const C_VersionKeeper *p = reinterpret_cast<C_VersionKeeper *>(k);
        hits = Raw(p->m_versionHitPoints);
        frames = Raw(p->m_versionFrames);
        debris = Raw(p->m_debrisFrames);
        sounds = Raw(p->m_versionSounds);
        s = F("hp %d particle %d material %d version %d loaded %d stages %d index %d transparent %d", p->m_hitPoints, p->m_particleEffect,
              p->m_materialId, p->m_version, int(p->m_versionsLoaded), p->m_numVersions, p->m_index, int(p->m_transparent));
    }
    out.push_back("    keeper " + FrameName(KeeperFrame(k)) + " " + s + " hits " + ListText(hits, false) + " frames " +
                  ListText(frames, true) + " debris " + ListText(debris, true) + " sounds " + ListText(sounds, false));
}
void StateText(std::vector<std::string> &out)
{
    const std::vector<uint8_t *> masters = Masters();
    out.push_back(F("  masters %d loading %d", int(masters.size()), int(g_side ? *OriginalAt<uint8_t *>(O_LOADING) : uint8_t(g_versionsLoading))));
    for (uint8_t *m : masters) {
        if (!m) {
            out.push_back("   master none");
            continue;
        }
        if (const I3D_frame *versions = g_side ? At<I3D_frame *>(m, 0xC) : reinterpret_cast<C_VersionMaster *>(m)->m_versionsModel)
            out.push_back(F("   versions model's refs %d", int(versions->m_refCount)));
        const uint8_t *collision;
        if (g_side) {
            collision = At<uint8_t *>(m, 0x20);
            out.push_back(F("   master refs %d removed %d %s versions %s index %d damaged %d ", At<int>(m, 0), int(m[4]),
                            FrameName(At<void *>(m, 8)).c_str(), FrameName(At<void *>(m, 0xC)).c_str(), At<int>(m, 0x24), int(m[0x28])));
        } else {
            const C_VersionMaster *p = reinterpret_cast<C_VersionMaster *>(m);
            collision = reinterpret_cast<const uint8_t *>(p->m_collision);
            out.push_back(F("   master refs %d removed %d %s versions %s index %d damaged %d ", p->m_refCount, int(p->m_removed),
                            FrameName(p->m_frame).c_str(), FrameName(p->m_versionsModel).c_str(), p->m_index, int(p->m_damaged)));
        }
        out.back() += VolumeText(collision + 0x80);
        for (uint8_t *k : Keepers(m))
            KeeperText(out, k);
    }
    std::vector<uint8_t *> kept, damaged;
    if (g_side) {
        kept = OrigList<uint8_t *>(OrigModule() + 0x1C);
        damaged = OrigList<uint8_t *>(OrigModule() + 0x2C);
    } else {
        for (S_VersionCollision *c : g_versionsModule.m_keptCollisions)
            kept.push_back(reinterpret_cast<uint8_t *>(c));
        for (I3D_frame *f : g_versionsModule.m_damagedModels)
            damaged.push_back(reinterpret_cast<uint8_t *>(f));
    }
    for (uint8_t *c : kept)
        out.push_back("   kept " + VolumeText(c + 0x80));
    for (uint8_t *f : damaged)
        out.push_back("   damaged " + FrameName(f));
    for (uint8_t *b : B().frames) {
        const I3D_frame *f = AsFrame(b);
        out.push_back("   " + FrameName(b) + F(" refs %d parent %s owner %s flags %08x ", int(f->m_refCount), FrameName(f->m_parent).c_str(),
                                              FrameName(f->m_ownerModel).c_str(), f->m_frameFlags) +
                      DataText(f) + " local " + Words(&f->m_localMatrix, 16) + " rot " + Words(&f->m_rot, 4) + " scale " + Words(&f->m_scale, 3));
        if (f->m_type == FRAME_VISUAL)
            out.back() += " visual " + Words(b + 0x1D0, 1) + F(" %d ", At<int>(b, 0x210)) + Words(b + 0x218, 3) + " " + Words(b + 0x250, 3) +
                          " " + Words(b + 0x288, 3);
    }
}

// ---- the steps ----
int PickDamage(uint32_t pick)
{
    static const int damages[] = {0, 1, 5, 10, 20, 30, 45, 60, 100, 150, 250, 1000, 1000000, -3};
    return damages[pick % 14];
}
uint8_t *PickMaster(uint32_t pick)
{
    std::vector<uint8_t *> v;
    for (uint8_t *m : Masters())
        if (m)
            v.push_back(m);
    return v.empty() ? nullptr : v[pick % v.size()];
}
uint8_t *PickKeeper(uint32_t pick)
{
    std::vector<uint8_t *> v;
    for (uint8_t *m : Masters())
        if (m)
            for (uint8_t *k : Keepers(m))
                if (k)
                    v.push_back(k);
    return v.empty() ? nullptr : v[pick % v.size()];
}
void StartStop(bool start, bool server)
{
    if (g_side)
        reinterpret_cast<T_Bool>(OriginalAt<void *>(start ? 0x0043dd40 : 0x0043dd90))(OrigModule(), server);
    else if (start)
        g_versionsModule.StartMission(server);
    else
        g_versionsModule.StopMission(server);
}
void Restart()
{
    if (g_side)
        OriginalAt<T_Bool>(0x0043eb50)(OrigModule(), 1);
    else
        g_versionsModule.RestartMission(true);
}
uint32_t Role() { return g_gameRole; }
// The masters' parts (how many each has): a saved game fits the same.
std::vector<int> Shape()
{
    std::vector<int> v;
    for (uint8_t *m : Masters())
        v.push_back(m ? int(Keepers(m).size()) : -1);
    return v;
}
bool AllThere()
{
    for (uint8_t *m : Masters()) {
        if (!m)
            return false;
        for (uint8_t *k : Keepers(m))
            if (!k)
                return false;
    }
    return true;
}
void PutChunk(std::string &out, uint16_t id, const std::string &body)
{
    const uint32_t size = uint32_t(body.size()) + 6;
    out.append(reinterpret_cast<const char *>(&id), 2);
    out.append(reinterpret_cast<const char *>(&size), 4);
    out += body;
}
// A made saved game for the masters there are: any states, unknown chunks; `whole`: no model's parts (then cut off: the
// original reads uninitialised values where a part's are missing).
std::string MadeSave(S_Rng &r, bool whole)
{
    std::string out;
    static const uint16_t ids[] = {1000, 2000, 2000, 2000, 3000, 3000, 777};
    for (uint8_t *m : Masters()) {
        uint16_t id = ids[r.I(0, 6)];
        if (whole && id == 2000)
            id = 3000;
        std::string body;
        if (id == 2000)
            for (size_t k = Keepers(m).size(); k > 0; --k) {
                const uint16_t part = ids[r.I(0, 6)];
                std::string values;
                if (part == 2000) {
                    const int v[2] = {r.I(0, 5) ? r.I(-1, 5) : r.I(-3, 300), r.I(-5, 60)};
                    values.assign(reinterpret_cast<const char *>(v), 8);
                }
                PutChunk(body, part, values);
            }
        PutChunk(out, id, body);
    }
    return out;
}

std::string RunOp(const S_VrOp &op)
{
    const bool o = g_side != 0;
    S_VrBuilt &b = B();
    std::string s = OP_NAMES[op.kind];
    switch (op.kind) {
    case OP_START: case OP_STOP:
        StartStop(op.kind == OP_START, op.a % 3 != 0);
        return s + F(" %d", int(op.a % 3 != 0));
    case OP_RESTART:
        Restart();
        return s;
    case OP_DAMAGE_FRAME: {
        uint8_t *m = PickMaster(op.a);
        if (!m)
            return s + " (no master)";
        uint8_t *frame = nullptr;
        if (op.b % 8) {
            const std::vector<uint8_t *> keepers = Keepers(m);
            std::vector<uint8_t *> there;
            for (uint8_t *k : keepers)
                if (k)
                    there.push_back(k);
            if (!there.empty())
                frame = reinterpret_cast<uint8_t *>(KeeperFrame(there[op.b / 8 % there.size()]));
        } else if (op.b / 8 % 5) {
            frame = b.frames[op.b / 40 % b.frames.size()];
            const S_FrameData *d = AsFrame(frame)->m_data;
            if (d && d->versionKeeper && DataText(AsFrame(frame)).find("keeper -2") != std::string::npos)
                frame = nullptr;                        // (it keeps a part gone)
        }
        const int damage = PickDamage(op.c);
        s += " " + FrameName(frame) + F(" %d", damage);
        using T = uint32_t(OT *)(void *, void *, int);
        const uint32_t r = o ? OriginalAt<T>(0x0043c660)(m, frame, damage) & 0xFF
                             : uint32_t(reinterpret_cast<C_VersionMaster *>(m)->DamageFrame(reinterpret_cast<I3D_frame *>(frame), damage));
        return s + F(" -> %u", r);
    }
    case OP_DAMAGE_ALL: {
        uint8_t *m = PickMaster(op.a);
        if (!m)
            return s + " (no master)";
        const int damage = PickDamage(op.b), effects = int(op.c % 3);
        using T = uint32_t(OT *)(void *, int, int);
        const uint32_t r = o ? OriginalAt<T>(0x0043c6a0)(m, damage, effects) & 0xFF
                             : uint32_t(reinterpret_cast<C_VersionMaster *>(m)->DamageAll(damage, E_VersionEffects(effects)));
        return s + F(" %d %d -> %u", damage, effects, r);
    }
    case OP_DAMAGE: {
        uint8_t *k = PickKeeper(op.a);
        if (!k)
            return s + " (no keeper)";
        const int damage = PickDamage(op.b), effects = int(op.c % 3);
        I3D_frame *out = reinterpret_cast<I3D_frame *>(W().scene);
        I3D_frame **to = op.d % 3 ? &out : nullptr;
        s += " " + FrameName(KeeperFrame(k)) + F(" %d %d", damage, effects);
        using T = uint32_t(OT *)(void *, int, I3D_frame **, int);
        const uint32_t r = o ? OriginalAt<T>(0x0043b000)(k, damage, to, effects) & 0xFF
                             : uint32_t(reinterpret_cast<C_VersionKeeper *>(k)->Damage(damage, to, E_VersionEffects(effects)));
        return s + F(" -> %u ", r) + FrameName(out);
    }
    case OP_SET_VERSION: {
        uint8_t *k = PickKeeper(op.a);
        if (!k)
            return s + " (no keeper)";
        const int version = int(op.b % 8) - 1;
        const bool effects = op.c % 2 != 0;
        s += " " + FrameName(KeeperFrame(k)) + F(" %d %d", version, int(effects));
        using T = void(OT *)(void *, int, uint32_t);
        o ? OriginalAt<T>(0x0043c040)(k, version, effects) : reinterpret_cast<C_VersionKeeper *>(k)->SetVersion(version, effects);
        return s;
    }
    case OP_ADD_KEEPER: {
        uint8_t *frame = op.a % 9 == 0 ? nullptr : op.a % 3 ? b.frames[op.b % b.frames.size()] : b.parts.empty() ? nullptr : b.parts[op.b % b.parts.size()];
        const int hits = int(op.c % 50), particle = int(op.c / 50 % 9) - 1, material = int(op.d % 9);
        const bool transparent = op.d / 9 % 2 != 0;
        s += " " + FrameName(frame) + F(" %d %d %d %d", hits, particle, material, int(transparent));
        using T = void(OT *)(void *, void *, int, int, int, uint32_t);
        o ? OriginalAt<T>(0x0043e560)(OrigModule(), frame, hits, particle, material, transparent)
          : g_versionsModule.AddKeeper(reinterpret_cast<I3D_frame *>(frame), hits, particle, material, transparent);
        return s;
    }
    case OP_SAVE: {
        C_chunk out;
        out.Open("vr_save.sav", true);
        const uint32_t r = o ? OriginalAt<T_Object>(0x0043eba0)(OrigModule(), &out) & 0xFF : uint32_t(g_versionsModule.SaveGame(out));
        const int depth = out.m_depth;
        out.Close();
        FileText("vr_save.sav", b.saved);
        b.savedShape = Shape();
        for (int &n : b.savedShape)                     // (a model gone: it has parts again after a restart)
            n = n < 0 ? 0 : n;
        return s + F(" -> %u depth %d %s", r, depth, Hex(b.saved).c_str());
    }
    case OP_LOAD: {
        if (op.a % 8)
            Restart();
        if (!AllThere())
            return s + " (parts gone)";
        std::vector<int> shape = Shape();
        // (The last file fits: as many models, and as many parts of those still there.)
        bool fits = !b.saved.empty() && shape.size() == b.savedShape.size();
        for (size_t i = 0; fits && i < shape.size(); ++i)
            fits = b.savedShape[i] == 0 || b.savedShape[i] == shape[i];
        S_Rng r(op.b);
        const bool cut = op.c % 7 == 0;
        std::string bytes = fits && op.c % 2 && !cut ? b.saved : MadeSave(r, cut);
        if (cut && !bytes.empty() && bytes.size() >= 6)
            bytes.resize(size_t(6 + op.d % (bytes.size() - 5)));
        g_overrides["vr_load.sav"] = bytes;
        C_chunk in;
        in.Open("vr_load.sav", false);
        const uint32_t answer = o ? OriginalAt<T_Object>(0x0043ee10)(OrigModule(), &in) & 0xFF : uint32_t(g_versionsModule.LoadGame(in));
        const int depth = in.m_depth, at = in.GetPosition();
        in.Close();
        return s + F(" -> %u depth %d at %d %s", answer, depth, at, Hex(bytes).c_str());
    }
    case OP_WRITE_STATE: {
        void *stream = op.a % 9 ? W().bitstream : nullptr;
        o ? OriginalAt<T_Object>(0x0043f090)(OrigModule(), stream) : (g_versionsModule.WriteState(reinterpret_cast<C_BitStream *>(stream)), 0u);
        return s;
    }
    case OP_READ_STATE: {
        void *stream = op.a % 9 ? W().bitstream : nullptr;
        S_Rng r(op.b);
        b.bits.clear();
        b.bitAt = 0;
        const std::vector<uint8_t *> masters = Masters();
        const bool apply = !(Role() & GAME_ROLE_SERVER);
        for (size_t i = 0; i < masters.size(); ++i) {
            if (r.P(0.4))
                continue;
            const std::vector<uint8_t *> keepers = masters[i] ? Keepers(masters[i]) : std::vector<uint8_t *>();
            if (r.P(0.3)) {
                if (!apply || keepers.empty() || keepers[0])
                    b.bits.push_back((uint32_t(-1 - int(i)) & 0xFFFF) | (r.P(0.5) ? 0xFFFF0000u : 0u));
                continue;
            }
            b.bits.push_back(uint32_t(i));
            if (!masters[i])
                continue;
            for (size_t k = 0; k < keepers.size(); ++k)
                if ((keepers[k] || !apply) && r.P(0.6)) {
                    b.bits.push_back(uint32_t(k));
                    b.bits.push_back(uint32_t(r.I(-1, 5)) & 0xFF);
                }
            b.bits.push_back(0xFFFF);
        }
        b.bits.push_back(uint32_t(-0x20 - int(masters.size())) & 0xFFFF);
        if (r.P(0.2))                                   // (the first number that ends it)
            b.bits.back() = uint32_t(-0x11 - int(masters.size())) & 0xFFFF;
        o ? OriginalAt<T_Object>(0x0043f120)(OrigModule(), stream) : (g_versionsModule.ReadState(reinterpret_cast<C_BitStream *>(stream)), 0u);
        return s + F(" read %d", int(b.bitAt));
    }
    case OP_MESSAGE: {
        void *stream = op.a % 9 ? W().bitstream : nullptr;
        const std::vector<uint8_t *> masters = Masters();
        const uint32_t m = op.b % 10 == 0 ? (op.b / 10 % 2 ? uint32_t(masters.size()) : 0xFFFF) : op.b % (masters.size() + 1);
        uint32_t k = op.c % 12 == 0 ? (op.c / 12 % 2 ? 0xFF : 4) : op.c % 4;
        if (m < masters.size() && masters[m]) {
            // (Not a model's last part with no versions: the original crashes when it goes.)
            const std::vector<uint8_t *> keepers = Keepers(masters[m]);
            int there = 0;
            for (uint8_t *x : keepers)
                there += x != nullptr;
            if (there == 1 && k < keepers.size() && keepers[k] &&
                !(o ? keepers[k][0x18] != 0 : reinterpret_cast<C_VersionKeeper *>(keepers[k])->m_versionsLoaded))
                k = uint32_t(keepers.size());
        }
        b.bits = {m, k, (uint32_t(int(op.d % 7) - 1)) & 0xFF};
        b.bitAt = 0;
        const uint32_t r = o ? OriginalAt<T_Object>(0x0043f1e0)(OrigModule(), stream) & 0xFF
                             : uint32_t(g_versionsModule.OnMessage(reinterpret_cast<C_BitStream *>(stream)));
        return s + F(" %u %u %u -> %u", m, k, op.d % 7, r);
    }
    case OP_ROLE: {
        static const uint32_t roles[] = {GAME_ROLE_LOCAL, GAME_ROLE_LOCAL, GAME_ROLE_SERVER, GAME_ROLE_SERVER | GAME_ROLE_CLIENT,
                                         GAME_ROLE_CLIENT, GAME_ROLE_CLIENT, GAME_ROLE_CLIENT | 4u};
        SetRole(roles[op.a % 7]);
        return s + F(" %u", Role());
    }
    case OP_POKE: {
        uint8_t *f = b.frames[op.b % b.frames.size()];
        I3D_frame *x = AsFrame(f);
        switch (op.a % 5) {
        case 0:
            if (uint8_t *k = PickKeeper(op.c))
                x = KeeperFrame(k);
            x->m_ownerModel = nullptr;
            break;
        case 1:
            x->m_data = nullptr;
            break;
        case 2:
            x->m_localMatrix.m[3][op.c % 3] += 1.25f;
            Stale(x);
            break;
        case 3:
            x->m_frameFlags &= ~uint32_t(FRMFLAGS_BOUND_VALID);
            break;
        default:
            if (g_side)
                SetGameField(0x18, op.c % 2 ? Ptr(W().scene) : 0);
            else
                reinterpret_cast<C_game *>(g_portGameBuf)->m_scene = op.c % 2 ? reinterpret_cast<I3D_scene *>(W().scene) : nullptr;
            break;
        }
        return s + F(" %u ", op.a % 5) + FrameName(x);
    }
    case OP_PARSE: {
        static const char *const texts[] = {"", "version 5", "version", "version x", "version-7 sound 3", "xversion  12", "sound 4 version 6",
                                            "versionversion 3", "version\t9", nullptr};
        static const char *const keys[] = {"version", "sound", "", nullptr};
        const char *text = texts[op.a % 10], *key = keys[op.b % 4];
        using T = int(FC *)(const char *, const char *, int);
        const int r = o ? OriginalAt<T>(0x0043e240)(text, key, 42) : ParseUserProp(text, key, 42);
        return s + F(" %u %u -> %d", op.a % 10, op.b % 4, r);
    }
    case OP_COLLISION: {                                // (a dummy's box: no model of the module's is one)
        uint8_t *frame = op.a % 8 == 0 ? nullptr : op.a % 3 ? b.top[0] : b.frames[op.b % b.frames.size()];
        S_Rng r(op.c);
        if (frame && AsFrame(frame)->m_type == FRAME_DUMMY)
            for (int i = 0; i < 8; ++i)
                Ref<float>(frame, uint32_t(0x120 + 4 * i)) = float(r.I(i / 4 * 4000 - 4000, i / 4 * 4000)) * 0.00317f;
        uint8_t *c = static_cast<uint8_t *>(_aligned_malloc(0x100, 16));
        std::memset(c, 0, 0x100);
        const bool transparent = op.d % 2 != 0;
        using T = void *(OT *)(void *, void *, uint32_t);
        if (o)
            OriginalAt<T>(0x0043ddb0)(c, frame, transparent);
        else
            new (c) S_VersionCollision(reinterpret_cast<I3D_frame *>(frame), transparent);
        s += " " + FrameName(frame) + " " + (frame ? VolumeText(c + 0x80) : FrameName(At<void *>(c, 0x84)));
        if (o)
            OriginalAt<T_Void>(0x0043e1f0)(c);
        else
            reinterpret_cast<S_VersionCollision *>(c)->~S_VersionCollision();
        _aligned_free(c);
        return s;
    }
    }
    return "?";
}

// Emptied while the world's frames live: the module, then the caches (their entries released, the spares forgotten).
void ClearVr()
{
    g_case = "";
    if (g_side) {
        OriginalAt<T_Void>(0x0043e2c0)(OrigModule());
        for (uint32_t cache : {O_MODEL_CACHE, O_VERSION_CACHE}) {
            reinterpret_cast<T_Void>((*OriginalAt<void ***>(cache))[0x10 / 4])(OriginalAt<void *>(cache));
            *OriginalAt<uint32_t *>(cache + 0x38) = 0;
        }
    } else {
        g_versionsModule.Clear();
        for (C_ModelCache *cache : {&g_modelCache, &g_versionModelCache}) {
            cache->Clear();
            cache->m_spare = nullptr;
        }
    }
    g_log[g_side].clear();
}

volatile DWORD g_caseStart;
DWORD WINAPI Watchdog(void *)
{
    for (;;) {
        Sleep(1000);
        const DWORD start = g_caseStart;
        if (start && GetTickCount() - start > 60000) {
            std::printf("vr_diff: HANG in %s (%s)\n", g_current.c_str(), g_case);
            std::fflush(stdout);
            ExitProcess(4);
        }
    }
}

void **g_physicsVtable[2];
int g_vrShow;
void RunVrCase(const S_VrCase &c)
{
    g_caseStart = GetTickCount();
    ++g_vrCases;
    g_holdFrees = true;
    g_current = F("case %d", g_vrCases);
    g_vrCase = &c;
    const uint32_t worldSeed = U32(), fakeBase = U32();
    S_Result r;
    for (int side = 1; side >= 0; --side) {
        g_side = side;
        FreeWorld(side);
        BuildWorld(side, worldSeed);
        g_built[side] = S_VrBuilt();
        B().physics = Block(0x20);
        *reinterpret_cast<void ***>(B().physics) = g_physicsVtable[side];
        g_fakeBase = fakeBase;
        g_fakeCount = 0;
        std::srand(fakeBase);
        g_worldSeed = worldSeed ^ 0x5A5A5A5Au;
        BuildScene(c.sceneSeed);
        (side ? *OriginalAt<uint32_t *>(O_VERSION_CACHE + 0x34) : g_versionModelCache.m_maxEntries) = uint32_t(c.maxEntries);
        g_log[side].clear();
        std::vector<std::string> &out = side ? r.orig : r.port;
        g_case = SIDE_NAMES[side];
        for (const S_VrOp &op : c.ops) {
            ++g_vrOps;
            g_opCounts[op.kind] += side == 0;
            static const bool trace = std::getenv("HD2_VR_TRACE") != nullptr;
            if (trace)
                std::printf("trace %s case %d op %s\n", SIDE_NAMES[side], g_vrCases, OP_NAMES[op.kind]);
            // (No scene: the original's StartMission enumerates it unchecked.)
            if (op.kind == OP_START || op.kind == OP_RESTART || op.kind == OP_LOAD) {
                if (side)
                    SetGameField(0x18, Ptr(W().scene));
                else
                    reinterpret_cast<C_game *>(g_portGameBuf)->m_scene = reinterpret_cast<I3D_scene *>(W().scene);
            }
            out.push_back(RunOp(op));
            // (Not the cached models' Release but the last: the inlined Get's entry takes a reference and the spare's is
            // released, where the port hands the spare's on; the original's vector of entries copies them down. The
            // versions model's references are compared below.)
            for (const std::string &s : g_log[side])
                if (s.compare(0, 28, "I3D_frame::Release(frame new") == 0 &&
                    s.compare(s.size() - 5, 5, " -> 0") != 0)
                    continue;
                else
                    out.push_back("  call " + s);
            g_log[side].clear();
            StateText(out);
        }
        for (uint8_t *m : Masters())
            g_vrGone += side && !m;
        ClearVr();
    }
    g_vrCase = nullptr;
    static const int only = std::getenv("HD2_VR_ONLY") ? std::atoi(std::getenv("HD2_VR_ONLY")) : 0;
    if (g_vrShow && (!only || only == g_vrCases)) {
        std::printf("%s\n", g_current.c_str());
        for (const std::string &s : r.port)
            std::printf("  %s\n", s.c_str());
        if (g_vrShow == 2)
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
    g_overrides.clear();
    FreeWorld(0);
    FreeWorld(1);
}

void PatchPort(void *at, const void *to)
{
    DWORD old;
    VirtualProtect(at, 5, PAGE_EXECUTE_READWRITE, &old);
    uint8_t *p = static_cast<uint8_t *>(at);
    const int32_t rel = static_cast<int32_t>(reinterpret_cast<uintptr_t>(to) - (reinterpret_cast<uintptr_t>(p) + 5));
    p[0] = 0xE9;
    std::memcpy(p + 1, &rel, 4);
    VirtualProtect(at, 5, old, &old);
    FlushInstructionCache(GetCurrentProcess(), at, 5);
}
void SetUpVr()
{
    SetUpCmd();
    SetUpVrAnswers();
    const struct {
        uint32_t at;
        const void *to;
    } redirects[] = {
        {0x007e52d8, reinterpret_cast<const void *>(&O_dbgPrintf)},
        {0x007e562e, reinterpret_cast<const void *>(&O_Atexit)},
        {0x007e53c2, reinterpret_cast<const void *>(&O_AlignedMalloc)},
        {0x007e559c, reinterpret_cast<const void *>(&O_AlignedFree)},
        {0x007e53aa, reinterpret_cast<const void *>(&O_dtaOpenWrite)},
        {0x007e5398, reinterpret_cast<const void *>(&O_dtaSeek)},
        {0x007e5392, reinterpret_cast<const void *>(&O_dtaWrite)},
        {0x0041dbb0, reinterpret_cast<const void *>(&B_OnHit)},
        {0x0041d920, reinterpret_cast<const void *>(&B_OnDeath)},
    };
    for (const auto &x : redirects)
        RedirectOriginal(x.at, x.to);
    // (BuildVersionKeeperProc's debug text is formatted twice, the first time without its argument: the original prints
    // whatever its stack holds. A format that comes out of the first as "%s".)
    static std::string twice = *OriginalAt<const char **>(0x0043e4ef);
    twice.replace(twice.find("%s"), 2, "%%s");
    DWORD old;
    VirtualProtect(OriginalAt<void *>(0x0043e4ef), 4, PAGE_EXECUTE_READWRITE, &old);
    *OriginalAt<const char **>(0x0043e4ef) = twice.c_str();
    void *at;
    auto onHit = &C_Script::OnHit;
    std::memcpy(&at, &onHit, sizeof at);
    PatchPort(at, reinterpret_cast<const void *>(&B_OnHit));
    auto onDeath = &C_Script::OnDeath;
    std::memcpy(&at, &onDeath, sizeof at);
    PatchPort(at, reinterpret_cast<const void *>(&B_OnDeath));
    for (int side = 0; side < 2; ++side) {
        g_physicsVtable[side] = new void *[0x40];
        for (int i = 0; i < 0x40; ++i)
            g_physicsVtable[side][i] = reinterpret_cast<void *>(&FakeUnknownSlot);
        // (The port's slots one later: g++ gives the virtual destructor two.)
        g_physicsVtable[side][(side ? 0x40 : 0x44) / 4] = reinterpret_cast<void *>(&FakeCreateObject);
        g_physicsVtable[side][(side ? 0x48 : 0x4C) / 4] = reinterpret_cast<void *>(&FakeApplyImpulse);
    }
    // The original's caches and module (their static initialisers never ran).
    if (*OriginalAt<uint32_t *>(0x0098bcc0) != 2) {
        InitializeCriticalSection(OriginalAt<CRITICAL_SECTION *>(0x0098bca8));
        *OriginalAt<uint32_t *>(0x0098bcc0) = 2;
    }
    OriginalAt<void (*)()>(0x006d5030)();
    OriginalAt<void (*)()>(0x006d5d60)();
    using T_AddDir = void(OT *)(void *, const char *);
    for (uint32_t cache : {O_MODEL_CACHE, O_VERSION_CACHE}) {
        *OriginalAt<uint32_t *>(cache + 0x34) = 256;
        uint8_t *buf = static_cast<uint8_t *>(O_New(8 * 256));
        *OriginalAt<uint8_t **>(cache + 0x18) = buf;
        *OriginalAt<uint8_t **>(cache + 0x1C) = buf;
        *OriginalAt<uint8_t **>(cache + 0x20) = buf + 8 * 256;
        const T_AddDir add = reinterpret_cast<T_AddDir>((*OriginalAt<void ***>(cache))[0x18 / 4]);
        add(OriginalAt<void *>(cache), cache == O_MODEL_CACHE ? "models\\" : "v1\\");
        if (cache == O_VERSION_CACHE)
            add(OriginalAt<void *>(cache), "v2\\");
    }
    g_modelCache.SetMaxEntries(256);
    g_modelCache.AddDir("models\\");
    g_versionModelCache.AddDir("v1\\");
    g_versionModelCache.AddDir("v2\\");
    using T_ModuleCtor = void *(OT *)(void *, int, const char *);
    OriginalAt<T_ModuleCtor>(0x0043dc10)(OrigModule(), 7, "Versions");
}

}  // namespace H

int main()
{
    using namespace H;
    std::puts("vr_diff: main");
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
        std::printf("vr_diff: no original executable (HD2_ORIGINAL_EXE): nothing to compare with\n");
        return 1;
    }
    _controlfp(0x00020000u, 0x00030000u);                       // _PC_24, _MCW_PC: the game's precision
    if (const char *s = std::getenv("HD2_VR_SEED"))
        g_seed = uint32_t(std::strtoul(s, nullptr, 10)) | 1;
    if (const char *s = std::getenv("HD2_VR_SHOW"))
        g_vrShow = std::atoi(s) ? std::atoi(s) : 1;
    int cases = std::getenv("HD2_VR_QUICK") ? 300 : 1500;
    if (const char *s = std::getenv("HD2_VR_CASES"))
        cases = std::atoi(s);
    new (&reinterpret_cast<C_game *>(g_portGameBuf)->m_missionName) C_str();
    SetUp();
    SetUpVr();
    SetMission("AFRICA1");
    CreateThread(nullptr, 0, Watchdog, nullptr, 0, nullptr);
    for (int n = 0; n < cases; ++n)
        RunVrCase(RandomVrCase());
    std::printf("vr_diff: %d cases (", g_vrCases);
    for (int k = 0; k < OP_COUNT; ++k)
        std::printf("%s%s %d", k ? ", " : "", OP_NAMES[k], g_opCounts[k]);
    std::printf("), visuals %d, pieces %d, opens %d, models gone %d, %d calls logged, %d skipped (overruns), %d checks, %d failures\n",
                g_vrSwaps, g_vrPieces, g_vrOpens, g_vrGone, g_calls[0], g_overruns, checks, failures);
    return failures != 0;
}
