// Pike part 1: the pikes (game/pike.cpp, the original's 0x005b88c0..0x005ba100) against the original executable's.
// cmd_diff.cpp's world, fakes and call logger are included (CMD_DIFF_NO_MAIN); the pikes' calls go through pk_calls.s /
// pk_calls.inc (gen_cmd_calls.py pk). The LS3DF math (quaternions, the inverse, the products, the scale) is LS3DF.dll's
// on both sides; a script's OnUse is logged on both sides (the port's patched, the original's redirected).
//
// Each case builds the same world on each side (cmd_diff's) and one or two pikes: frames in the primary sector (turned,
// now and then tilted and scaled; models with a mesh or dummies with their own box; the actor's initial rotation the
// frame's, as the base's Activate keeps it), frame data naming the pike (a script or
// none; now and then no data), makes the pikes on each side (the original's by its constructor 0x005b8d00 in a block
// of 0x210, the port's by its own) and runs the same random sequence of operations in the case's role: properties
// read (every state, angles, speeds, axes, sounds; cut short after the axis) and written, CopyFrom, SetFrame, starts
// (server and client sides), stops, restarts, SetState (raise, lower, others), ticks and updates (raising and
// lowering through the ends, blocked by the dynamic volumes now and then), the clients' messages, the network state,
// the saved game's calls (the file just written, made ones: short, foreign), the creator. After each operation the
// answer, every pike's state (every field, its sound request, matrices and volume), the frames and every call made
// into the game and the engine are compared; the saves' and the properties' bytes too.
// MinGW; build_pk.bat; runs pk_diff.exe ("pk_diff: N checks, 0 failures"). Env: HD2_PK_CASES (default 1,500;
// HD2_PK_QUICK: 300), HD2_PK_SEED, HD2_PK_SHOW (1: the port's lines; 2: both), HD2_PK_ONLY (the case shown),
// HD2_PK_TRACE (a case's operations as they start).
#define HARNESS_NAME "pk_diff"
#define CMD_CALLS_INC "pk_calls.inc"
#define CMD_DIFF_NO_MAIN
#include "cmd_diff.cpp"

#include <deque>
#include <functional>

#define private public
#define protected public
#include "common/chunk.h"
#include "game/pike.h"
#include "script/script.h"
#undef protected
#undef private

// ---- the port's side of what the pikes call and the test provides ----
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

// LS3DF.dll's math (the original's calls go there too; a struct answer's address after `this`).
template <class T> T Ls3dfFn(const char *name) { return reinterpret_cast<T>(reinterpret_cast<void *>(Ls3df(name))); }
bool __stdcall S_matrix::Inverse(const S_matrix &src)
{
    static const auto f = Ls3dfFn<bool(__stdcall *)(S_matrix *, const S_matrix &)>("?Inverse@S_matrix@@QAG_NABU1@@Z");
    return f(this, src);
}
S_vector &__stdcall S_vector::operator*=(const S_matrix &m)
{
    static const auto f = Ls3dfFn<void *(__stdcall *)(S_vector *, const S_matrix &)>("??XS_vector@@QAGAAU0@ABUS_matrix@@@Z");
    f(this, m);
    return *this;
}
S_vector __stdcall S_matrix::GetScale() const
{
    static const auto f = Ls3dfFn<void *(__stdcall *)(const S_matrix *, float *)>("?GetScale@S_matrix@@QBG?AUS_vector@@XZ");
    alignas(16) float r[4] = {};
    f(this, r);
    return S_vector(r[0], r[1], r[2]);
}
void __stdcall S_quat::Make(const S_vector &axis, float angle)
{
    static const auto f = Ls3dfFn<void(__stdcall *)(S_quat *, const S_vector &, float)>("?Make@S_quat@@QAGXABUS_vector@@M@Z");
    f(this, axis, angle);
}
// The port's allocations zeroed, as the original's (its _aligned_malloc redirected to a zeroing one).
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
// The actors' creators (the pikes' registers itself before main: a table of the test's).
static C_ActorCreator *g_creatorTable[ACTOR_TYPE_COUNT];
C_ActorCreator **g_actorCreators = g_creatorTable;
// The base's virtuals the pike's vtable holds but the test never reaches.
void C_Actor::Init() {}
void C_Actor::Done() {}
int C_Actor::GetSeatAmmoCount(int) { return 0; }
void C_Actor::GetBoxCorners(S_vector4 *) {}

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
// A script's OnUse (the port's own patched to this at the start; the original's redirected): logged.
void OT B_OnUse(void *script, int action)
{
    g_log[g_side].push_back(F("C_Script::OnUse(%s, %d)", NameOf(reinterpret_cast<uint32_t>(script)).c_str(), action));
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

uint32_t Ptr(const void *p) { return reinterpret_cast<uint32_t>(p); }
template <class T> T &Mut(void *p, uint32_t off) { return *reinterpret_cast<T *>(static_cast<uint8_t *>(p) + off); }
uint8_t *Child(uint8_t *parent, int type, const std::string &name, uint8_t *owner)
{
    uint8_t *b = NewFrame(type, name);
    S_FakeFrame &f = W().frames.back();
    I3D_frame *x = AsFrame(b);
    x->m_name = f.name.c_str();
    x->m_ownerModel = reinterpret_cast<I3D_frame *>(owner);
    x->m_frameFlags |= 1;
    if (parent)
        LinkUnder(b, parent);
    return b;
}

// ---- the pikes ----
constexpr int MAX_PIKES = 2;
constexpr uint32_t PIKE_BYTES = 0x210;
uint8_t *g_pike[2][MAX_PIKES];
uint8_t *g_pikeFrame[2][MAX_PIKES];
int g_pikeCount;
C_Pike *PortPike(int i) { return reinterpret_cast<C_Pike *>(g_pike[0][i]); }
constexpr uint32_t O_PK_CTOR = 0x005b8d00, O_PK_DTOR = 0x005b8df0, O_PK_SETFRAME = 0x005b8e00, O_PK_COPY = 0x005b8e20,
                   O_PK_SET_STATE = 0x005b8ea0, O_PK_TICK = 0x005b9340, O_PK_UPDATE = 0x005b9470, O_PK_START = 0x005b9670,
                   O_PK_STOP = 0x005b9bc0, O_PK_READ = 0x005b9c80, O_PK_WRITE = 0x005b61e0, O_PK_MESSAGE = 0x005b9ec0,
                   O_PK_WRITE_STATE = 0x005ba000, O_PK_READ_STATE = 0x005ba070, O_PK_RESTART = 0x005b8990,
                   O_PK_SAVE = 0x005b89b0, O_PK_LOAD = 0x005b8b00;
constexpr uint32_t O_PK_CREATOR = 0x008ac5a4, O_PK_CREATE = 0x005b88f0, O_PK_DESTROY = 0x005b8960;
// The original's actor fields the test sets: its frame, its position.
constexpr uint32_t O_ACTOR_FRAME = 0x20, O_ACTOR_POSITION = 0x30;

// The messages' words (ReadBits answers them in turn on each side); whether the dynamic volumes block (per ray, by turns).
std::deque<uint32_t> g_bits[2];
int g_blockEvery = 0;
// The hierarchy boxes' set (the case's: now and then an empty one among them).
int g_boxSet = 0;

void SetUpPikeAnswers()
{
    // (The original's constructor calls the base's: the port's is not logged.)
    g_extraQuiet.insert("C_Actor::C_Actor");
    // A hierarchy's box: filled and returned (min +0, max +0x10), by turns.
    g_answers["I3D_driver::GetHierarchyBBox"] = [](const std::vector<uint32_t> &a) {
        float *box = reinterpret_cast<float *>(a[1]);
        static const float boxes[][6] = {{-0.1f, 0.0f, -0.1f, 0.1f, 2.0f, 0.1f}, {-0.05f, 0.0f, -0.2f, 0.05f, 3.5f, 0.2f},
                                         {0.0f, -0.1f, -0.08f, 0.3f, 1.9f, 0.08f}, {0.1f, 0.0f, -0.1f, 0.1f, 2.0f, 0.1f},
                                         {1.0f, 1.0f, 1.0f, -1.0f, -1.0f, -1.0f}};
        const float *b = boxes[NextFake() % (g_boxSet ? 5 : 4)];
        const float v[8] = {b[0], b[1], b[2], 0.0f, b[3], b[4], b[5], 0.0f};
        std::memcpy(box, v, sizeof v);
        return a[1];
    };
    // The dynamic volumes: a ray blocked now and then (the case's rate; 0 never).
    g_answers["C_CollisionWorld::RayTestDynamic"] = [](const std::vector<uint32_t> &a) {
        if (!g_blockEvery || NextFake() % uint32_t(g_blockEvery))
            return 0u;
        if (S_vector *hit = reinterpret_cast<S_vector *>(a[3]))
            *hit = *reinterpret_cast<const S_vector *>(a[1]);
        return Ptr(W().actors.empty() ? nullptr : W().actors[0].bytes);
    };
    // The sounds: a slot for most, -1 now and then.
    g_answers["C_SoundModule::Play"] = [](const std::vector<uint32_t> &) {
        const uint32_t r = NextFake() % 6;
        return r == 5 ? uint32_t(-1) : r;
    };
    // The messages: the world's bit stream; their words in turn.
    g_answers["CreateActorMessage"] = [](const std::vector<uint32_t> &) { return Ptr(W().bitstream); };
    g_answers["C_BitStream::ReadBits"] = [](const std::vector<uint32_t> &) {
        if (g_bits[g_side].empty())
            return 0u;
        const uint32_t w = g_bits[g_side].front();
        g_bits[g_side].pop_front();
        return w;
    };
    // A frame's bound: the pike's centre (0, 1, 0 in the frame) turned by the frame's rotation (q v q*), radius 1.1,
    // made valid.
    g_answers["I3D_frame::UpdateBound"] = [](const std::vector<uint32_t> &a) {
        I3D_frame *f = reinterpret_cast<I3D_frame *>(a[0]);
        const float s = f->m_rot.s, qx = f->m_rot.v.x, qy = f->m_rot.v.y, qz = f->m_rot.v.z;
        const float vx = 0.0f, vy = 1.0f, vz = 0.0f;
        const float tx = 2.0f * (qy * vz - qz * vy), ty = 2.0f * (qz * vx - qx * vz), tz = 2.0f * (qx * vy - qy * vx);
        f->m_bound.center = S_vector(vx + s * tx + (qy * tz - qz * ty), vy + s * ty + (qz * tx - qx * tz), vz + s * tz + (qx * ty - qy * tx));
        f->m_bound.radius = 1.1f;
        f->m_frameFlags |= FRMFLAGS_BOUND_VALID;
        return 0u;
    };
}

// ---- the compared state ----
std::string V3(const float *v) { return VectorText(Ptr(v), 3); }
std::string V4(const float *v) { return VectorText(Ptr(v), 4); }
std::string Fl(float f) { return FloatText(f); }
const float *FP(const void *p, uint32_t off) { return reinterpret_cast<const float *>(static_cast<const uint8_t *>(p) + off); }
std::string FrameText(const I3D_frame *f)
{
    if (!f)
        return "none";
    return F("%s flags %08x at ", f->m_name ? f->m_name : "", f->m_frameFlags) + VectorText(Ptr(&f->m_localMatrix.m[3][0]), 3) +
           " rot " + VectorText(Ptr(&f->m_rot), 4) + " parent " + NameOf(Ptr(f->m_parent));
}
// The volume (S_CollisionVolume: the same layout on both sides; its matrices the pike's own). The centre's w is a stale
// local in the original (left out), and so is the whole centre for an empty hierarchy box (the port's 0: masked).
std::string VolumeText(const S_CollisionVolume &v, const void *matrix, const void *inv)
{
    return F("volume flags %x type %x frame %s actor %s matrix %s inv %s radius ", v.flags, v.type, NameOf(Ptr(v.frame)).c_str(),
             NameOf(Ptr(v.actor)).c_str(), v.matrix == matrix ? "own" : NameOf(Ptr(v.matrix)).c_str(),
             v.invMatrix == inv ? "own" : NameOf(Ptr(v.invMatrix)).c_str()) +
           Fl(v.radius) + " centre " + (v.bbox.min.x > v.bbox.max.x ? std::string("(empty box: stale in the original)") : V3(&v.center.x)) +
           " box " + V3(&v.bbox.min.x) + " " + V3(&v.bbox.max.x);
}
// (The original's offsets from the port's header; the port's fields by name.)
std::vector<std::string> PikeState(int i)
{
    std::vector<std::string> out;
    const uint8_t *b = g_pike[g_side][i];
    const C_Pike *p = PortPike(i);
    const bool o = g_side != 0;
#define FIELD(T, member, off) (o ? At<T>(b, off) : T(p->member))
    out.push_back(F("pike%d started %d loop %d state %d blocked %d sounds %d %d %d frame %s", i, int(FIELD(uint8_t, m_started, 0x130)),
                    FIELD(int, m_loopSound, 0x180), FIELD(int, m_state, 0x184), FIELD(int, m_blockedTime, 0x188),
                    FIELD(int, m_lowSound, 0x194), FIELD(int, m_highSound, 0x198), FIELD(int, m_moveSound, 0x19C),
                    NameOf(o ? At<uint32_t>(b, O_ACTOR_FRAME) : Ptr(p->m_frame)).c_str()) +
                  " max " + Fl(FIELD(float, m_maxAngle, 0x18C)) + " speed " + Fl(FIELD(float, m_speed, 0x190)) + " angle " +
                  Fl(FIELD(float, m_angle, 0x1A0)));
    // (The axis's w is a stale local in the original: left out.)
    out.push_back("  axis " + V3(o ? FP(b, 0x90) : &p->m_axis.x) + " startRot " +
                  V4(o ? FP(b, 0xA0) : reinterpret_cast<const float *>(&p->m_startRot)) + " initialRot " +
                  V4(o ? FP(b, 0x60) : reinterpret_cast<const float *>(&p->m_initialRot)));
    const uint32_t sound = o ? Ptr(b + 0x140) : Ptr(&p->m_sound);
    out.push_back(F("  sound chapter %d group %d flags %x attach %s source %s pos ", At<int>(reinterpret_cast<const void *>(sound), 0x1C),
                    At<int>(reinterpret_cast<const void *>(sound), 0x20), At<uint32_t>(reinterpret_cast<const void *>(sound), 0x10),
                    NameOf(At<uint32_t>(reinterpret_cast<const void *>(sound), 0x14)).c_str(),
                    NameOf(At<uint32_t>(reinterpret_cast<const void *>(sound), 0x18)).c_str()) +
                  V4(reinterpret_cast<const float *>(sound)));
    out.push_back("  matrix " + VectorText(o ? Ptr(b + 0xF0) : Ptr(&p->m_matrix), 16));
    out.push_back("  inv " + VectorText(o ? Ptr(b + 0xB0) : Ptr(&p->m_invMatrix), 16));
    out.push_back("  " + VolumeText(o ? *reinterpret_cast<const S_CollisionVolume *>(b + 0x1B0) : p->m_volume,
                                    o ? static_cast<const void *>(b + 0xF0) : static_cast<const void *>(&p->m_matrix),
                                    o ? static_cast<const void *>(b + 0xB0) : static_cast<const void *>(&p->m_invMatrix)));
#undef FIELD
    return out;
}
std::vector<std::string> PikesState()
{
    std::vector<std::string> out;
    for (int i = 0; i < g_pikeCount; ++i)
        for (const std::string &s : PikeState(i))
            out.push_back(s);
    for (int i = 0; i < g_pikeCount; ++i) {
        const I3D_frame *f = AsFrame(g_pikeFrame[g_side][i]);
        out.push_back(F("frame%d ", i) + FrameText(f));
        for (const I3D_frame *c = f->m_firstChild; c; c = c->m_nextSibling)
            out.push_back("  " + FrameText(c));
    }
    return out;
}

// ---- one case ----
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
    void Raw(const void *p, size_t n) { out.append(static_cast<const char *>(p), n); }
    template <class T> void EntryOf(uint16_t id, const T &v)
    {
        Begin(id);
        Raw(&v, sizeof v);
        End();
    }
};
enum { OP_READ, OP_WRITE, OP_COPY, OP_SETFRAME, OP_START, OP_STOP, OP_RESTART, OP_SET_STATE, OP_TICK, OP_UPDATE, OP_MESSAGE,
       OP_NET_STATE, OP_SAVE_LOAD, OP_KINDS };
const char *const OP_KIND_NAMES[] = {"ReadProperties", "WriteProperties", "CopyFrom", "SetFrame", "Start", "Stop", "Restart",
                                     "SetState", "Tick", "Update", "Message", "NetState", "SaveLoad"};
struct S_PkOp {
    int kind = 0;
    int pike = 0;
    int a = 0, b = 0, c = 0, d = 0;
};
struct S_PkPike {
    float x = 0.0f, y = 0.0f, z = 0.0f, heading = 0.0f;
    float scale[3] = {1.0f, 1.0f, 1.0f};
    float tilt = 0.0f;                                  // (about x, after the heading)
    bool dummy = false, data = true, script = false;
    int dummyBox = 0;
};
// A pike frame's rotation: the heading about y, then the tilt about x (rows: x, y, z axes).
S_matrix TurnOf(const S_PkPike &l)
{
    S_matrix m;
    m.Identity();
    const float ch = std::cos(l.heading), sh = std::sin(l.heading), ct = std::cos(l.tilt), st = std::sin(l.tilt);
    // (The y-rotation's rows, each turned about x: (x, y, z) -> (x, y ct + z st, -y st + z ct).)
    const float rows[3][3] = {{ch, 0.0f, -sh}, {0.0f, 1.0f, 0.0f}, {sh, 0.0f, ch}};
    for (int r = 0; r < 3; ++r) {
        m.m[r][0] = rows[r][0];
        m.m[r][1] = rows[r][1] * ct + rows[r][2] * st;
        m.m[r][2] = -rows[r][1] * st + rows[r][2] * ct;
    }
    return m;
}
struct S_PkCase {
    std::vector<S_PkPike> pikes;
    std::vector<S_PkOp> ops;
    uint32_t role = GAME_ROLE_LOCAL;
    int blockEvery = 0;
    int boxSet = 0;
};
int g_pkCases, g_opCounts[OP_KINDS];
const int FRAME_TIMES[] = {0, 16, 100, 33, 500, 1000, 2000, 199, 200, 201, 15000, 300};
S_PkCase RandomPkCase()
{
    S_PkCase c;
    const int pikes = P(0.6) ? 1 : 2;
    for (int i = 0; i < pikes; ++i) {
        S_PkPike l;
        l.x = float(I(-20, 20)) * 0.5f + float(i);
        l.y = float(I(-4, 4)) * 0.5f;
        l.z = float(I(-20, 20)) * 0.5f;
        l.heading = float(I(0, 628)) * 0.01f;
        if (P(0.25)) {
            static const float scales[] = {1.0f, 2.0f, 0.5f, 1.5f};
            for (float &s : l.scale)
                s = scales[I(0, 3)];
        }
        l.dummy = P(0.3);
        l.dummyBox = I(0, 2);
        l.tilt = P(0.3) ? float(I(-60, 60)) * 0.01f : 0.0f;
        l.data = P(0.9);
        l.script = P(0.5);
        c.pikes.push_back(l);
    }
    static const uint32_t roles[] = {GAME_ROLE_LOCAL, GAME_ROLE_SERVER, GAME_ROLE_CLIENT, GAME_ROLE_SERVER | GAME_ROLE_CLIENT};
    c.role = roles[I(0, 3)];
    c.blockEvery = P(0.5) ? 0 : I(2, 30);
    c.boxSet = P(0.2) ? 1 : 0;
    const int count = P(0.1) ? I(40, 120) : I(4, 40);
    for (int i = 0; i < count; ++i) {
        S_PkOp op;
        const int r = I(0, 99);
        op.kind = r < 5 ? OP_READ : r < 7 ? OP_WRITE : r < 9 ? OP_COPY : r < 11 ? OP_SETFRAME : r < 16 ? OP_START : r < 18 ? OP_STOP
                : r < 20 ? OP_RESTART : r < 34 ? OP_SET_STATE : r < 52 ? OP_TICK : r < 74 ? OP_UPDATE : r < 84 ? OP_MESSAGE
                : r < 90 ? OP_NET_STATE : OP_SAVE_LOAD;
        op.pike = I(0, pikes - 1);
        op.a = I(0, 1000);
        op.b = I(0, 1000);
        op.c = I(0, 1000);
        op.d = I(0, 1000);
        c.ops.push_back(op);
    }
    // Properties read first, mostly; then started.
    for (int i = pikes; i-- > 0;) {
        if (P(0.9)) {
            S_PkOp start;
            start.kind = OP_START;
            start.pike = i;
            start.c = I(0, 3);
            c.ops.insert(c.ops.begin(), start);
        }
    }
    for (int i = pikes; i-- > 0;) {
        if (P(0.85)) {
            S_PkOp read;
            read.kind = OP_READ;
            read.pike = i;
            read.a = I(0, 1000);
            read.b = I(0, 1000);
            read.c = I(0, 1000);
            read.d = I(0, 1000);
            c.ops.insert(c.ops.begin(), read);
        }
    }
    return c;
}

using T_PkInt = void(TC *)(void *, int);
using T_PkChunk = bool(TC *)(void *, void *);
using T_PkVoid = void(TC *)(void *, void *);
std::string Hex(const std::string &bytes)
{
    std::string hex;
    for (unsigned char ch : bytes)
        hex += F("%02x", ch);
    return hex;
}
std::string RunPkOp(const S_PkOp &op, int index)
{
    const bool o = g_side != 0;
    const int li = op.pike < g_pikeCount ? op.pike : 0;
    uint8_t *b = g_pike[g_side][li];
    C_Pike *p = PortPike(li);
    switch (op.kind) {
    case OP_READ: {
        // The fields raw: the state, the largest angle, the speed, the axis, the three sounds; now and then cut short
        // after the axis (before it the original goes on with stack values).
        S_Writer w;
        w.Begin(0xAE40);
        static const int states[] = {PIKE_DOWN, PIKE_UP, PIKE_DOWN, PIKE_UP, PIKE_RAISING, PIKE_LOWERING, 5};
        static const float angles[] = {1.5707964f, 1.0f, 0.3f, 3.0f, 0.05f};
        static const float speeds[] = {1.5707964f, 3.0f, 0.5f, 10.0f, 0.0f};
        static const float axes[][3] = {{1.0f, 0.0f, 0.0f}, {0.0f, 0.0f, 1.0f}, {0.0f, 1.0f, 0.0f}, {-1.0f, 0.0f, 0.0f},
                                        {0.7071068f, 0.0f, 0.7071068f}, {0.5f, 0.0f, 0.0f}};
        const int state = states[op.a % 7];
        const float angle = angles[op.b % 5], speed = speeds[op.c % 5];
        const float *axis = axes[op.d % 6];
        const int sounds[3] = {(op.a / 7) % 4 == 0 ? -1 : 10 + op.a % 7, (op.b / 5) % 4 == 0 ? -1 : 20 + op.b % 5,
                               (op.c / 5) % 3 == 0 ? -1 : 30 + op.c % 5};
        w.Raw(&state, 4);
        w.Raw(&angle, 4);
        w.Raw(&speed, 4);
        w.Raw(axis, 12);
        w.Raw(sounds, 12);
        if ((op.d / 6) % 6 == 0)
            w.out.resize(w.out.size() - size_t(4 * ((op.d / 36) % 4)));
        w.End();
        const std::string name = F("pk_props%d.bin", index);
        g_overrides[Lower(name)] = w.out;
        C_chunk chunk;
        chunk.Open(name.c_str(), false);
        uint16_t id;
        chunk.Descend(id);
        const bool r = o ? OriginalAt<T_PkChunk>(O_PK_READ)(b, &chunk) : p->ReadProperties(chunk);
        const int depth = chunk.m_depth;
        chunk.Close();
        return F("ReadProperties %d -> %d depth %d ", li, int(r), depth) + Hex(w.out);
    }
    case OP_WRITE: {
        const std::string file = F("pk_write%d.bin", index);
        C_chunk chunk;
        chunk.Open(file.c_str(), true);
        chunk.Begin(0xAE40);
        const bool r = o ? OriginalAt<T_PkChunk>(O_PK_WRITE)(b, &chunk) : p->WriteProperties(chunk);
        chunk.Ascend();
        chunk.Begin(0x5555);
        chunk.Write(int(1));
        chunk.Ascend();
        chunk.Close();
        std::string bytes;
        FileText(file, bytes);
        return F("WriteProperties %d -> %d ", li, int(r)) + Hex(bytes);
    }
    case OP_COPY: {
        const int from = (li + (op.a & 1)) % g_pikeCount;
        uint8_t *src = g_pike[g_side][from];
        if (o)
            OriginalAt<T_PkVoid>(O_PK_COPY)(b, src);
        else
            p->CopyFrom(reinterpret_cast<C_Actor *>(src));
        return F("CopyFrom %d %d", li, from);
    }
    case OP_SETFRAME: {
        // None (refused), its own, or the other's (now and then).
        uint8_t *frame = op.a % 4 == 0 ? nullptr : op.a % 4 == 1 ? g_pikeFrame[g_side][(li + 1) % g_pikeCount] : g_pikeFrame[g_side][li];
        const bool r = o ? OriginalAt<bool(TC *)(void *, void *)>(O_PK_SETFRAME)(b, frame) : p->SetFrame(AsFrame(frame));
        return F("SetFrame %d %s -> %d", li, NameOf(Ptr(frame)).c_str(), int(r));
    }
    case OP_START: {
        const bool server = op.c & 1;
        if (o)
            OriginalAt<T_PkInt>(O_PK_START)(b, server);
        else
            p->StartMission(server);
        return F("StartMission %d %d", li, int(server));
    }
    case OP_STOP: {
        const bool server = op.c & 1;
        if (o)
            OriginalAt<T_PkInt>(O_PK_STOP)(b, server);
        else
            p->StopMission(server);
        return F("StopMission %d %d", li, int(server));
    }
    case OP_RESTART:
        if (o)
            OriginalAt<T_PkInt>(O_PK_RESTART)(b, op.c & 1);
        else
            p->RestartMission(op.c & 1);
        return F("RestartMission %d", li);
    case OP_SET_STATE: {
        static const int states[] = {PIKE_RAISING, PIKE_LOWERING, PIKE_RAISING, PIKE_LOWERING, PIKE_DOWN, PIKE_UP, 7};
        const int state = states[op.a % 7];
        if (o)
            OriginalAt<T_PkInt>(O_PK_SET_STATE)(b, state);
        else
            p->SetState(state);
        return F("SetState %d %d", li, state);
    }
    case OP_TICK:
    case OP_UPDATE: {
        const int t = FRAME_TIMES[op.a % 12];
        const bool tick = op.kind == OP_TICK;
        if (o)
            OriginalAt<T_PkInt>(tick ? O_PK_TICK : O_PK_UPDATE)(b, t);
        else if (tick)
            p->Tick(t);
        else
            p->Update(t);
        return F("%s %d %d", tick ? "Tick" : "Update", li, t);
    }
    case OP_MESSAGE: {
        const uint32_t kind = uint32_t(op.a % 4);
        g_bits[g_side].clear();
        g_bits[g_side].push_back(kind);
        if (o)
            OriginalAt<T_PkVoid>(O_PK_MESSAGE)(b, W().bitstream);
        else
            p->OnMessage(reinterpret_cast<C_BitStream *>(W().bitstream));
        return F("OnMessage %d %u", li, kind);
    }
    case OP_NET_STATE: {
        if (op.a & 1) {
            if (o)
                OriginalAt<T_PkVoid>(O_PK_WRITE_STATE)(b, W().bitstream);
            else
                p->WriteState(reinterpret_cast<C_BitStream *>(W().bitstream));
            return F("WriteState %d", li);
        }
        g_bits[g_side].clear();
        g_bits[g_side].push_back(uint32_t(op.b % 4));
        if (o)
            OriginalAt<T_PkVoid>(O_PK_READ_STATE)(b, W().bitstream);
        else
            p->ReadState(reinterpret_cast<C_BitStream *>(W().bitstream));
        return F("ReadState %d %d", li, op.b % 4);
    }
    default: {
        const std::string file = F("pk_save%d.sav", index);
        C_chunk save;
        save.Open(file.c_str(), true);
        save.Begin(0x2000);
        const bool rs = o ? OriginalAt<T_PkChunk>(O_PK_SAVE)(b, &save) : p->SaveGame(save);
        save.Ascend();
        save.Begin(0x3000);
        save.Write(int(7));
        save.Ascend();
        save.Close();
        std::string bytes;
        FileText(file, bytes);
        // (Loaded back now and then (into this one or the other): its file, or a made one: other states, a foreign
        // entry, one too short for the state, only the state.)
        bool rl = false;
        const int load = op.c % 4;
        uint8_t *into = g_pike[g_side][(li + (op.d & 1)) % g_pikeCount];
        unsigned next = 0;
        int depth = 0;
        if (load) {
            std::string name = file;
            if (load >= 2) {
                S_Writer w;
                w.Begin(0x2000);
                const int shape = op.b % 5;
                w.Begin(uint16_t(shape == 1 ? 0x0099 : 1234));
                static const int states[] = {PIKE_DOWN, PIKE_UP, PIKE_RAISING, PIKE_LOWERING};
                const int state = states[op.a % 4], blocked = op.a % 3 == 0 ? 0 : 100 * (op.a % 5);
                static const float angles[] = {0.0f, 0.5f, 1.5707964f, 2.0f, -0.2f};
                const float angle = angles[op.d % 5];
                if (shape != 2) {
                    w.Raw(&state, 4);
                    if (shape != 3) {
                        w.Raw(&blocked, 4);
                        w.Raw(&angle, 4);
                    }
                }
                w.End();
                w.End();
                w.EntryOf(0x3000, int(7));
                name = F("pk_made%d.sav", index);
                g_overrides[Lower(name)] = w.out;
            }
            C_chunk chunk;
            chunk.Open(name.c_str(), false);
            uint16_t id;
            chunk.Descend(id);
            rl = o ? OriginalAt<T_PkChunk>(O_PK_LOAD)(into, &chunk) : reinterpret_cast<C_Pike *>(into)->LoadGame(chunk);
            depth = chunk.m_depth;
            chunk.Ascend();
            uint16_t after = 0;
            chunk.Descend(after);
            next = after;
            chunk.Close();
        }
        return F("SaveGame %d -> %d LoadGame %d into %s -> %d depth %d next %04x bytes ", li, int(rs), load,
                 NameOf(Ptr(into)).c_str(), int(rl), depth, next) +
               Hex(bytes);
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
            std::printf("pk_diff: HANG in %s (%s)\n", g_current.c_str(), g_case);
            std::fflush(stdout);
            ExitProcess(4);
        }
    }
}
int g_pkShow;
void RunPkCase(const S_PkCase &c)
{
    g_caseStart = GetTickCount();
    ++g_pkCases;
    g_holdFrees = true;
    g_current = F("case %d", g_pkCases);
    const uint32_t worldSeed = U32(), fakeBase = U32(), randSeed = U32();
    g_pikeCount = int(c.pikes.size());
    g_blockEvery = c.blockEvery;
    g_boxSet = c.boxSet;
    S_Result r;
    for (int side = 1; side >= 0; --side) {
        g_side = side;
        FreeWorld(side);
        g_bits[side].clear();
        BuildWorld(side, worldSeed);
        uint8_t *sector = *reinterpret_cast<uint8_t **>(W().scene + 0x1F8);
        uint8_t *script = Block(0x400);
        Name(script, "script");
        for (int i = 0; i < g_pikeCount; ++i) {
            const S_PkPike &lc = c.pikes[size_t(i)];
            uint8_t *frame = Child(sector, lc.dummy ? FRAME_DUMMY : FRAME_MODEL, F("pike%d", i), nullptr);
            S_matrix m = TurnOf(lc);
            for (int r = 0; r < 3; ++r)
                for (int k = 0; k < 3; ++k)
                    m.m[r][k] *= lc.scale[r];
            m.m[3][0] = lc.x;
            m.m[3][1] = lc.y;
            m.m[3][2] = lc.z;
            AsFrame(frame)->SetLocalMatrix(m);
            if (lc.dummy) {
                // (A dummy's own box: min +0x120, max +0x130.)
                static const float boxes[3][6] = {{-0.1f, 0.0f, -0.15f, 0.1f, 2.5f, 0.15f},
                                                  {-0.1f, -0.2f, -0.05f, 0.3f, 2.0f, 0.25f},
                                                  {0.0f, 0.5f, -0.3f, 0.2f, 3.0f, 0.0f}};
                const float *bx = boxes[lc.dummyBox];
                Mut<S_vector>(frame, 0x120) = S_vector(bx[0], bx[1], bx[2]);
                Mut<S_vector>(frame, 0x130) = S_vector(bx[3], bx[4], bx[5]);
            } else {
                uint8_t *mesh = Child(frame, FRAME_VISUAL, "pike mesh", frame);
                AsFrame(mesh)->m_localMatrix.m[3][1] = 1.0f;
            }
            g_pikeFrame[side][i] = frame;
        }
        SetRole(c.role);
        g_fakeBase = fakeBase;
        g_fakeCount = 0;
        g_nextHandle = 1;
        std::srand(randSeed);
        g_log[side].clear();
        std::vector<std::string> &out = side ? r.orig : r.port;
        g_case = SIDE_NAMES[side];
        for (int i = 0; i < g_pikeCount; ++i) {
            uint8_t *b;
            if (side) {
                b = Block(PIKE_BYTES + 16);
                OriginalAt<T_Void>(O_PK_CTOR)(b);
                // (The original's constructor leaves the loop's slot, the three sounds and the starting rotation unset,
                // the port's -1 and none: ReadProperties and StartMission set them before they are used.)
                {
                    static const C_Pike fresh;
                    Mut<int>(b, 0x180) = fresh.m_loopSound;
                    Mut<int>(b, 0x194) = fresh.m_lowSound;
                    Mut<int>(b, 0x198) = fresh.m_highSound;
                    Mut<int>(b, 0x19C) = fresh.m_moveSound;
                    Mut<S_quat>(b, 0xA0) = fresh.m_startRot;
                }
                Mut<uint8_t *>(b, O_ACTOR_FRAME) = g_pikeFrame[1][i];
            } else {
                b = Block(sizeof(C_Pike) + 16);
                new (b) C_Pike();
                reinterpret_cast<C_Pike *>(b)->m_frame = AsFrame(g_pikeFrame[0][i]);
            }
            g_pike[side][i] = b;
            Name(b, F("pike %d", i));
            const S_vector at(c.pikes[size_t(i)].x, c.pikes[size_t(i)].y, c.pikes[size_t(i)].z);
            if (side)
                Mut<S_vector4>(b, O_ACTOR_POSITION) = {at.x, at.y, at.z, 1.0f};
            else
                reinterpret_cast<C_Pike *>(b)->m_position = {at.x, at.y, at.z, 1.0f};
            // The rotation the base's Activate keeps the first time (the test's Activate is logged only): the frame's.
            {
                const S_matrix turn = TurnOf(c.pikes[size_t(i)]);
                S_quat q;
                q.Make(turn);
                if (side)
                    Mut<S_quat>(b, 0x60) = q;
                else
                    reinterpret_cast<C_Pike *>(b)->m_initialRot = q;
            }
            // The frame's data: the pike, a script or none; now and then no data.
            if (c.pikes[size_t(i)].data) {
                S_FrameData *data = reinterpret_cast<S_FrameData *>(Block(0x20));
                data->actor = reinterpret_cast<C_Actor *>(b);
                data->script = c.pikes[size_t(i)].script ? reinterpret_cast<C_Script *>(script) : nullptr;
                AsFrame(g_pikeFrame[side][i])->m_data = data;
            }
        }
        for (const std::string &s : g_log[side])
            out.push_back("call " + s);
        g_log[side].clear();
        for (const std::string &s : PikesState())
            out.push_back(s);
        static const int trace = std::getenv("HD2_PK_TRACE") ? std::atoi(std::getenv("HD2_PK_TRACE")) : -1;
        for (size_t i = 0; i < c.ops.size(); ++i) {
            ++g_opCounts[c.ops[i].kind];
            if (trace == g_pkCases)
                std::printf("trace %s op %d kind %s a %d b %d c %d d %d\n", SIDE_NAMES[side], int(i), OP_KIND_NAMES[c.ops[i].kind],
                            c.ops[i].a, c.ops[i].b, c.ops[i].c, c.ops[i].d);
            out.push_back(RunPkOp(c.ops[i], int(i)));
            for (const std::string &s : g_log[side])
                out.push_back("  call " + s);
            g_log[side].clear();
            for (const std::string &s : PikesState())
                out.push_back("  " + s);
        }
        // The end: stopped and destroyed.
        for (int i = 0; i < g_pikeCount; ++i) {
            uint8_t *b = g_pike[side][i];
            if (side) {
                OriginalAt<T_PkInt>(O_PK_STOP)(b, 1);
                OriginalAt<T_Void>(O_PK_DTOR)(b);
            } else {
                PortPike(i)->StopMission(true);
                PortPike(i)->~C_Pike();
            }
        }
        if (side) {
            void *made = OriginalAt<void *(TC *)(void *)>(O_PK_CREATE)(OriginalAt<void *>(O_PK_CREATOR));
            Name(made, "created pike");
            out.push_back(F("created type %d", At<int>(made, 0x18)));
            OriginalAt<void(TC *)(void *, void *)>(O_PK_DESTROY)(OriginalAt<void *>(O_PK_CREATOR), made);
        } else {
            C_ActorCreator *creator = g_actorCreators[ACTOR_PIKE];
            C_Actor *made = creator->Create();
            Name(made, "created pike");
            out.push_back(F("created type %d", int(made->GetType())));
            creator->Destroy(made);
        }
        g_case = "";
        for (const std::string &s : g_log[side])
            out.push_back("call " + s);
        for (int i = 0; i < MAX_PIKES; ++i)
            g_pike[side][i] = nullptr;
    }
    static const int only = std::getenv("HD2_PK_ONLY") ? std::atoi(std::getenv("HD2_PK_ONLY")) : 0;
    if (g_pkShow && (!only || only == g_pkCases)) {
        std::printf("%s\n", g_current.c_str());
        for (const std::string &s : r.port)
            std::printf("  %s\n", s.c_str());
        if (g_pkShow == 2)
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

void SetUpPike()
{
    SetUpCmd();
    SetUpPikeAnswers();
    const struct {
        uint32_t at;
        const void *to;
    } redirects[] = {
        {0x007e52d8, reinterpret_cast<const void *>(&O_dbgPrintf)},
        {0x007e53aa, reinterpret_cast<const void *>(&O_dtaOpenWrite)},
        {0x007e5398, reinterpret_cast<const void *>(&O_dtaSeek)},
        {0x007e5392, reinterpret_cast<const void *>(&O_dtaWrite)},
        {0x007e562e, reinterpret_cast<const void *>(&O_Atexit)},
        {0x007e53c2, reinterpret_cast<const void *>(&O_AlignedMalloc)},
        {0x007e559c, reinterpret_cast<const void *>(&O_AlignedFree)},
        {0x0041d960, reinterpret_cast<const void *>(&B_OnUse)},
    };
    for (const auto &x : redirects)
        RedirectOriginal(x.at, x.to);
    {
        auto onUse = &C_Script::OnUse;
        void *at;
        std::memcpy(&at, &onUse, sizeof at);
        PatchPort(at, reinterpret_cast<const void *>(&B_OnUse));
    }
}

}  // namespace H

int main()
{
    using namespace H;
    std::puts("pk_diff: main");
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
        std::printf("pk_diff: no original executable (HD2_ORIGINAL_EXE): nothing to compare with\n");
        return 1;
    }
    _controlfp(0x00020000u, 0x00030000u);                       // _PC_24, _MCW_PC: the game's precision
    if (const char *s = std::getenv("HD2_PK_SEED"))
        g_seed = uint32_t(std::strtoul(s, nullptr, 10)) | 1;
    if (const char *s = std::getenv("HD2_PK_SHOW"))
        g_pkShow = std::atoi(s) ? std::atoi(s) : 1;
    int cases = std::getenv("HD2_PK_QUICK") ? 300 : 1500;
    if (const char *s = std::getenv("HD2_PK_CASES"))
        cases = std::atoi(s);
    new (&reinterpret_cast<C_game *>(g_portGameBuf)->m_missionName) C_str();
    SetUp();
    SetUpPike();
    SetMission("AFRICA1");
    CreateThread(nullptr, 0, Watchdog, nullptr, 0, nullptr);
    for (int n = 0; n < cases; ++n)
        RunPkCase(RandomPkCase());
    std::string ops;
    for (int i = 0; i < OP_KINDS; ++i)
        ops += F("%s%s %d", i ? ", " : "", OP_KIND_NAMES[i], g_opCounts[i]);
    std::printf("pk_diff: %d cases (%s), %d calls logged, %d skipped (overruns), %d checks, %d failures\n", g_pkCases,
                ops.c_str(), g_calls[0], g_overruns, checks, failures);
    return failures != 0;
}
