// Switch part 1: the switches (game/switch_actor.cpp, the original's 0x006131d0..0x006140c0) against the original
// executable's. cmd_diff.cpp's world, fakes and call logger are included (CMD_DIFF_NO_MAIN); the switches' calls go
// through sx_calls.s / sx_calls.inc (gen_cmd_calls.py sx). The game's texts are real on both sides (game/game_texts.cpp;
// the original's g_texts 0x008c1368 constructed here), filled alike. A script's OnUse is logged on both sides (the
// port's own patched to the logger, the original's redirected), as in dr_diff. The base actor's SetFrame is answered
// by setting the actor's frame (the original's +0x20).
//
// Each case builds the same world on each side (cmd_diff's) and one or two switches on models in the primary sector,
// their state frames laid out by the case ("1", "2", "3", "4" in some order, some under a holder frame, some missing;
// the frame's data with a script, without one, or none), makes them on each side (the original's by its constructor
// 0x00613450 in a block of 0x150, the port's by its own) and runs the same random sequence of operations in the case's
// role: SetFrame (its own frame, the other's, none), properties read (the state and the sound, in any order or one
// alone, an unknown chunk around them or holding a chunk) and written, CopyFrom (the other, none), Toggle, SetState
// (every state, others), the mission's start, stop and restart, the network state written and read, the raw state
// (Unknown24 / Unknown28), the saved game (its own file, made ones: other states, none, cut short), the creator.
// After each operation the answer, every switch's fields (its name, its volume, the state frames), and every call made
// into the game and the engine are compared; the saves' and the properties' bytes too.
// MinGW; build_sx.bat; runs sx_diff.exe ("sx_diff: N checks, 0 failures"). Env: HD2_SX_CASES (default 1,500;
// HD2_SX_QUICK: 300), HD2_SX_SEED, HD2_SX_SHOW (1: the port's lines; 2: both), HD2_SX_ONLY (the case shown),
// HD2_SX_TRACE (a case's operations as they start).
#define HARNESS_NAME "sx_diff"
#define CMD_CALLS_INC "sx_calls.inc"
#define CMD_DIFF_NO_MAIN
#include "cmd_diff.cpp"

#include <deque>
#include <functional>

#define private public
#define protected public
#include "common/chunk.h"
#include "game/game_texts.h"
#include "game/switch_actor.h"
#include "script/script.h"
#undef protected
#undef private

// ---- the port's side of what the switches call and the test provides ----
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
S_vector __stdcall S_matrix::GetScale() const
{
    static const auto f = Ls3dfFn<void *(__stdcall *)(const S_matrix *, float *)>("?GetScale@S_matrix@@QBG?AUS_vector@@XZ");
    alignas(16) float r[4] = {};
    f(this, r);
    return S_vector(r[0], r[1], r[2]);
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
// The actors' creators (the switches' registers itself before main: a table of the test's).
static C_ActorCreator *g_creatorTable[ACTOR_TYPE_COUNT];
C_ActorCreator **g_actorCreators = g_creatorTable;
// The base's virtuals the switch's vtable holds but the test never reaches.
void C_Actor::Init() {}
void C_Actor::Done() {}
int C_Actor::GetSeatAmmoCount(int) { return 0; }
void C_Actor::GetBoxCorners(S_vector4 *) {}
// (game_texts.cpp's message box for a UTF-16 file: never reached here.)
int ShowMessage(const char *, const char *, unsigned int) { return 0; }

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

// ---- the switches ----
constexpr int MAX_SWITCHES = 2;
constexpr uint32_t SWITCH_BYTES = 0x150;
uint8_t *g_sx[2][MAX_SWITCHES];
uint8_t *g_sxFrame[2][MAX_SWITCHES];
std::vector<uint8_t *> g_sxFrames[2];                    // every frame of the switches' (compared)
int g_sxCount;
C_Switch *PortSx(int i) { return reinterpret_cast<C_Switch *>(g_sx[0][i]); }
constexpr uint32_t O_SX_CTOR = 0x00613450, O_SX_DTOR = 0x00613540, O_SX_RESTART = 0x00613290, O_SX_SAVE = 0x006132b0,
                   O_SX_LOAD = 0x006132f0, O_SX_RAW_WRITE = 0x006133a0, O_SX_RAW_READ = 0x006133d0,
                   O_SX_SET_FRAME = 0x00613550, O_SX_TOGGLE = 0x00613640, O_SX_WRITE_STATE = 0x00613680,
                   O_SX_READ_STATE = 0x006136a0, O_SX_COPY = 0x006136c0, O_SX_SET_STATE = 0x006136f0,
                   O_SX_START = 0x00613920, O_SX_STOP = 0x00613bd0, O_SX_WRITE = 0x00613c10, O_SX_READ = 0x00613e10;
constexpr uint32_t O_SX_CREATOR = 0x008aca68, O_SX_CREATE = 0x00613200, O_SX_DESTROY = 0x00613270;
constexpr uint32_t O_TEXTS = 0x008c1368, O_TEXTS_CTOR = 0x006e4f80, O_TEXTS_CLEAR = 0x006e5050, O_TEXTS_ADD = 0x006e5430;
// The original's actor fields the test sets: its frame, its position; its name (a C_str: the text at its rep + 8).
constexpr uint32_t O_ACTOR_FRAME = 0x20, O_ACTOR_POSITION = 0x30, O_ACTOR_NAME = 0x80;

// The messages' words (ReadBits answers them in turn on each side).
std::deque<uint32_t> g_bits[2];

void SetUpSxAnswers()
{
    // (The original's constructor calls the base's: the port's is not logged.)
    g_extraQuiet.insert("C_Actor::C_Actor");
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
    // The frame's hierarchy box (min +0, max +0x10), by turns.
    g_answers["I3D_driver::GetHierarchyBBox"] = [](const std::vector<uint32_t> &a) {
        float *box = reinterpret_cast<float *>(a[1]);
        static const float boxes[][6] = {{-0.3f, 0.0f, -0.2f, 0.3f, 0.1f, 0.2f}, {-0.5f, -0.1f, -0.5f, 0.5f, 0.4f, 0.5f},
                                         {0.0f, 0.0f, 0.0f, 0.4f, 0.2f, 0.25f}};
        const float *b = boxes[NextFake() % 3];
        const float v[8] = {b[0], b[1], b[2], 0.0f, b[3], b[4], b[5], 0.0f};
        std::memcpy(box, v, sizeof v);
        return a[1];
    };
    // The base's SetFrame: the actor's frame set (the original's +0x20), true.
    g_answers["C_Actor::SetFrame"] = [](const std::vector<uint32_t> &a) {
        if (g_side)
            Mut<uint32_t>(reinterpret_cast<void *>(a[0]), O_ACTOR_FRAME) = a[1];
        else
            reinterpret_cast<C_Actor *>(a[0])->m_frame = reinterpret_cast<I3D_frame *>(a[1]);
        return 1u;
    };
    // The sounds: a slot for most, -1 now and then.
    g_answers["C_SoundModule::Play"] = [](const std::vector<uint32_t> &) {
        const uint32_t r = NextFake() % 6;
        return r == 5 ? uint32_t(-1) : r;
    };
    // The network state: its words in turn.
    g_answers["C_BitStream::ReadBits"] = [](const std::vector<uint32_t> &) {
        if (g_bits[g_side].empty())
            return 0u;
        const uint32_t w = g_bits[g_side].front();
        g_bits[g_side].pop_front();
        return w;
    };
}

// ---- the compared state ----
std::string Fl(float f) { return FloatText(f); }
// (A null rep: the empty name, as the port's.)
std::string RepText(uint32_t rep) { return rep ? std::string(reinterpret_cast<const char *>(rep + 8)) : std::string(); }
std::string FrameText(const I3D_frame *f)
{
    if (!f)
        return "none";
    return F("%s flags %08x at ", f->m_name ? f->m_name : "", f->m_frameFlags) + VectorText(Ptr(&f->m_localMatrix.m[3][0]), 3) +
           " parent " + NameOf(Ptr(f->m_parent));
}
// (The centre's w is a stale local in the original: left out.)
std::string VolumeText(const S_CollisionVolume &v, const void *inv)
{
    return F("volume flags %x type %x frame %s actor %s matrix %s inv %s radius ", v.flags, v.type, NameOf(Ptr(v.frame)).c_str(),
             NameOf(Ptr(v.actor)).c_str(), NameOf(Ptr(v.matrix)).c_str(), v.invMatrix == inv ? "own" : NameOf(Ptr(v.invMatrix)).c_str()) +
           Fl(v.radius) + " centre " + VectorText(Ptr(&v.center.x), 3) + " box " + VectorText(Ptr(&v.bbox.min.x), 3) + " " +
           VectorText(Ptr(&v.bbox.max.x), 3);
}
std::vector<std::string> SxState(int i)
{
    std::vector<std::string> out;
    const uint8_t *b = g_sx[g_side][i];
    const C_Switch *p = PortSx(i);
    const bool o = g_side != 0;
#define FIELD(T, member, off) (o ? At<T>(b, off) : T(p->member))
    out.push_back(F("sx%d initial %d state %d sound %d count %d quiet %d name '%s' frame %s", i, FIELD(int, m_initialState, 0xD0),
                    FIELD(int, m_state, 0xD4), FIELD(int, m_sound, 0xD8), FIELD(int, m_stateCount, 0xDC),
                    int(FIELD(uint8_t, m_quiet, 0xE0)), o ? RepText(At<uint32_t>(b, O_ACTOR_NAME)).c_str() : p->m_name.c_str(),
                    NameOf(o ? At<uint32_t>(b, O_ACTOR_FRAME) : Ptr(p->m_frame)).c_str()));
#undef FIELD
    const void *inv = o ? static_cast<const void *>(b + 0x90) : static_cast<const void *>(&p->m_invMatrix);
    out.push_back("  " + VolumeText(o ? *reinterpret_cast<const S_CollisionVolume *>(b + 0xF0) : p->m_volume, inv));
    out.push_back("  inv " + VectorText(Ptr(inv), 16));
    return out;
}
std::vector<std::string> SxsState()
{
    std::vector<std::string> out;
    for (int i = 0; i < g_sxCount; ++i)
        for (const std::string &s : SxState(i))
            out.push_back(s);
    for (uint8_t *f : g_sxFrames[g_side])
        out.push_back(NameOf(Ptr(f)) + " " + FrameText(AsFrame(f)));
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
enum { OP_READ, OP_WRITE, OP_COPY, OP_SET_FRAME, OP_TOGGLE, OP_SET_STATE, OP_START, OP_STOP, OP_RESTART, OP_NET_STATE,
       OP_RAW, OP_SAVE_LOAD, OP_KINDS };
const char *const OP_KIND_NAMES[] = {"ReadProperties", "WriteProperties", "CopyFrom", "SetFrame", "Toggle", "SetState", "Start",
                                     "Stop", "Restart", "NetState", "Raw", "SaveLoad"};
struct S_SxOp {
    int kind = 0;
    int sx = 0;
    int a = 0, b = 0, c = 0, d = 0;
};
struct S_SxSwitch {
    float x = 0.0f, y = 0.0f, z = 0.0f;
    int layout = 0;                                     // the state frames' (see BuildSwitchFrame)
    int data = 0;                                       // 0: a script, 1: data without one, 2: none
};
struct S_SxCase {
    std::vector<S_SxSwitch> switches;
    std::vector<S_SxOp> ops;
    uint32_t role = GAME_ROLE_LOCAL;
};
int g_sxCases, g_opCounts[OP_KINDS];
constexpr int LAYOUTS = 7;
S_SxCase RandomSxCase()
{
    S_SxCase c;
    const int count = P(0.6) ? 1 : 2;
    for (int i = 0; i < count; ++i) {
        S_SxSwitch l;
        l.x = float(I(-20, 20)) * 0.5f + float(i) * 3.0f;
        l.y = float(I(-4, 4)) * 0.5f;
        l.z = float(I(-20, 20)) * 0.5f;
        l.layout = P(0.4) ? 0 : I(0, LAYOUTS - 1);
        l.data = P(0.6) ? 0 : I(1, 2);
        c.switches.push_back(l);
    }
    static const uint32_t roles[] = {GAME_ROLE_LOCAL, GAME_ROLE_SERVER, GAME_ROLE_CLIENT, GAME_ROLE_SERVER | GAME_ROLE_CLIENT};
    c.role = roles[I(0, 3)];
    const int n = P(0.1) ? I(30, 80) : I(4, 30);
    for (int i = 0; i < n; ++i) {
        S_SxOp op;
        const int r = I(0, 99);
        op.kind = r < 8 ? OP_READ : r < 11 ? OP_WRITE : r < 14 ? OP_COPY : r < 20 ? OP_SET_FRAME : r < 38 ? OP_TOGGLE
                : r < 54 ? OP_SET_STATE : r < 62 ? OP_START : r < 68 ? OP_STOP : r < 74 ? OP_RESTART : r < 82 ? OP_NET_STATE
                : r < 88 ? OP_RAW : OP_SAVE_LOAD;
        op.sx = I(0, count - 1);
        op.a = I(0, 1000);
        op.b = I(0, 1000);
        op.c = I(0, 1000);
        op.d = I(0, 1000);
        c.ops.push_back(op);
    }
    // Set on its frame, properties read, then started, mostly.
    for (int i = count; i-- > 0;) {
        if (P(0.9)) {
            S_SxOp start;
            start.kind = OP_START;
            start.sx = i;
            start.c = I(0, 3);
            c.ops.insert(c.ops.begin(), start);
        }
    }
    for (int i = count; i-- > 0;) {
        if (P(0.85)) {
            S_SxOp read;
            read.kind = OP_READ;
            read.sx = i;
            read.a = I(0, 1000);
            read.b = I(0, 1000);
            read.c = I(0, 1000);
            read.d = I(0, 1000);
            c.ops.insert(c.ops.begin(), read);
        }
    }
    for (int i = count; i-- > 0;) {
        if (P(0.9)) {
            S_SxOp set;
            set.kind = OP_SET_FRAME;
            set.sx = i;
            c.ops.insert(c.ops.begin(), set);
        }
    }
    return c;
}

using T_SxInt = void(TC *)(void *, int);
using T_SxChunk = bool(TC *)(void *, void *);
using T_SxVoid = void(TC *)(void *, void *);
std::string Hex(const std::string &bytes)
{
    std::string hex;
    for (unsigned char ch : bytes)
        hex += F("%02x", ch);
    return hex;
}
std::string RunSxOp(const S_SxOp &op, int index)
{
    const bool o = g_side != 0;
    const int li = op.sx < g_sxCount ? op.sx : 0;
    uint8_t *b = g_sx[g_side][li];
    C_Switch *p = PortSx(li);
    static const int states[] = {0, 1, 2, 3, 4, -1, 2, 3, 255, 1};
    static const int sounds[] = {-1, 0, 5, 12, -7};
    switch (op.kind) {
    case OP_READ: {
        // The state and the sound, in either order or one alone; now and then an unknown chunk around one (entered
        // and not left: its contents read as chunks) or one after them holding a chunk, or the state twice.
        S_Writer w;
        w.Begin(0xAE40);
        const int state = states[op.a % 10], sound = sounds[op.b % 5];
        const int shape = op.d % 7;
        auto first = [&] { w.EntryOf(0, state); };
        auto second = [&] { w.EntryOf(1, sound); };
        if (shape == 4)
            w.Begin(7);
        if (shape == 6)
            second();
        if (shape != 2)
            first();
        if (shape != 1 && shape != 6)
            second();
        if (shape == 3)
            w.EntryOf(0, states[op.c % 10]);
        if (shape == 4)
            w.End();
        if (shape == 5) {                               // (its contents a whole chunk: read as one)
            w.Begin(9);
            w.EntryOf(1, sounds[op.c % 5]);
            w.End();
        }
        w.End();
        const std::string file = F("sx_props%d.bin", index);
        g_overrides[Lower(file)] = w.out;
        C_chunk chunk;
        chunk.Open(file.c_str(), false);
        uint16_t id;
        chunk.Descend(id);
        const bool r = o ? OriginalAt<T_SxChunk>(O_SX_READ)(b, &chunk) : p->ReadProperties(chunk);
        const int depth = chunk.m_depth;
        chunk.Close();
        return F("ReadProperties %d -> %d depth %d ", li, int(r), depth) + Hex(w.out);
    }
    case OP_WRITE: {
        const std::string file = F("sx_write%d.bin", index);
        C_chunk chunk;
        chunk.Open(file.c_str(), true);
        chunk.Begin(0xAE40);
        const bool r = o ? OriginalAt<T_SxChunk>(O_SX_WRITE)(b, &chunk) : p->WriteProperties(chunk);
        chunk.Ascend();
        chunk.Close();
        std::string bytes;
        FileText(file, bytes);
        return F("WriteProperties %d -> %d ", li, int(r)) + Hex(bytes);
    }
    case OP_COPY: {
        // The other switch (or itself), or none now and then.
        const int from = (li + (op.a & 1)) % g_sxCount;
        uint8_t *src = op.b % 5 == 0 ? nullptr : g_sx[g_side][from];
        if (o)
            OriginalAt<T_SxVoid>(O_SX_COPY)(b, src);
        else
            p->CopyFrom(reinterpret_cast<C_Actor *>(src));
        return F("CopyFrom %d %s", li, NameOf(Ptr(src)).c_str());
    }
    case OP_SET_FRAME: {
        // Its own frame mostly; the other's, none now and then.
        const int r = op.a % 8;
        uint8_t *frame = r == 7 ? nullptr : r == 6 ? g_sxFrame[g_side][(li + 1) % g_sxCount] : g_sxFrame[g_side][li];
        const bool ok = o ? OriginalAt<T_SxChunk>(O_SX_SET_FRAME)(b, frame) : p->SetFrame(AsFrame(frame));
        return F("SetFrame %d %s -> %d", li, NameOf(Ptr(frame)).c_str(), int(ok));
    }
    case OP_TOGGLE:
        if (o)
            OriginalAt<void(__fastcall *)(void *)>(O_SX_TOGGLE)(b);
        else
            p->Toggle();
        return F("Toggle %d", li);
    case OP_SET_STATE: {
        const int state = states[op.a % 10];
        if (o)
            OriginalAt<T_SxInt>(O_SX_SET_STATE)(b, state);
        else
            p->SetState(state);
        return F("SetState %d %d", li, state);
    }
    case OP_START:
    case OP_STOP:
    case OP_RESTART: {
        const bool server = op.c & 1;
        const uint32_t at = op.kind == OP_START ? O_SX_START : op.kind == OP_STOP ? O_SX_STOP : O_SX_RESTART;
        if (o)
            OriginalAt<T_SxInt>(at)(b, server);
        else if (op.kind == OP_START)
            p->StartMission(server);
        else if (op.kind == OP_STOP)
            p->StopMission(server);
        else
            p->RestartMission(server);
        return F("%s %d %d", OP_KIND_NAMES[op.kind], li, int(server));
    }
    case OP_NET_STATE: {
        if (op.a & 1) {
            if (o)
                OriginalAt<T_SxVoid>(O_SX_WRITE_STATE)(b, W().bitstream);
            else
                p->WriteState(reinterpret_cast<C_BitStream *>(W().bitstream));
            return F("WriteState %d", li);
        }
        static const uint32_t words[] = {0, 1, 2, 3, 4, 255, 2, 3};
        g_bits[g_side].clear();
        g_bits[g_side].push_back(words[op.b % 8]);
        if (o)
            OriginalAt<T_SxVoid>(O_SX_READ_STATE)(b, W().bitstream);
        else
            p->ReadState(reinterpret_cast<C_BitStream *>(W().bitstream));
        return F("ReadState %d %u", li, words[op.b % 8]);
    }
    case OP_RAW: {
        // The raw state written (Unknown24), read back into this one or the other (Unknown28): its file or a made
        // one (another state, cut short).
        const std::string file = F("sx_raw%d.bin", index);
        C_chunk save;
        save.Open(file.c_str(), true);
        save.Begin(0x2000);
        const bool rs = o ? OriginalAt<T_SxChunk>(O_SX_RAW_WRITE)(b, &save) : p->Unknown24(save);
        save.Ascend();
        save.Close();
        std::string bytes;
        FileText(file, bytes);
        const int load = op.c % 3;
        uint8_t *into = g_sx[g_side][(li + (op.d & 1)) % g_sxCount];
        bool rl = false;
        if (load) {
            std::string name = file;
            if (load == 2) {
                S_Writer w;
                w.Begin(0x2000);
                const int state = states[op.a % 10];
                w.Raw(&state, op.b % 4 == 0 ? 2 : 4);
                w.End();
                name = F("sx_rawmade%d.bin", index);
                g_overrides[Lower(name)] = w.out;
            }
            C_chunk chunk;
            chunk.Open(name.c_str(), false);
            uint16_t id;
            chunk.Descend(id);
            rl = o ? OriginalAt<T_SxChunk>(O_SX_RAW_READ)(into, &chunk) : reinterpret_cast<C_Switch *>(into)->Unknown28(chunk);
            chunk.Close();
        }
        return F("Unknown24 %d -> %d Unknown28 %d into %s -> %d bytes ", li, int(rs), load, NameOf(Ptr(into)).c_str(), int(rl)) +
               Hex(bytes);
    }
    default: {
        const std::string file = F("sx_save%d.sav", index);
        C_chunk save;
        save.Open(file.c_str(), true);
        save.Begin(0x2000);
        const bool rs = o ? OriginalAt<T_SxChunk>(O_SX_SAVE)(b, &save) : p->SaveGame(save);
        save.Ascend();
        save.Begin(0x3001);
        save.Write(int(7));
        save.Ascend();
        save.Close();
        std::string bytes;
        FileText(file, bytes);
        // (Loaded back now and then (into this one or the other): its file, or a made one: another state, none, cut
        // short.)
        bool rl = false;
        const int load = op.c % 4;
        uint8_t *into = g_sx[g_side][(li + (op.d & 1)) % g_sxCount];
        if (load) {
            std::string name = file;
            if (load >= 2) {
                S_Writer w;
                w.Begin(0x2000);
                const int state = states[op.a % 10];
                const int shape = op.b % 3;
                if (shape != 1)
                    w.Raw(&state, shape == 2 ? 3 : 4);
                w.End();
                w.EntryOf(0x3001, int(7));
                name = F("sx_made%d.sav", index);
                g_overrides[Lower(name)] = w.out;
            }
            C_chunk chunk;
            chunk.Open(name.c_str(), false);
            uint16_t id;
            chunk.Descend(id);
            rl = o ? OriginalAt<T_SxChunk>(O_SX_LOAD)(into, &chunk) : reinterpret_cast<C_Switch *>(into)->LoadGame(chunk);
            chunk.Close();
        }
        return F("SaveGame %d -> %d LoadGame %d into %s -> %d bytes ", li, int(rs), load, NameOf(Ptr(into)).c_str(), int(rl)) +
               Hex(bytes);
    }
    }
}

volatile DWORD g_caseStart;
HANDLE g_mainThread;
DWORD WINAPI Watchdog(void *)
{
    for (;;) {
        Sleep(1000);
        const DWORD start = g_caseStart;
        if (start && GetTickCount() - start > 60000) {
            SuspendThread(g_mainThread);
            CONTEXT ctx = {};
            ctx.ContextFlags = CONTEXT_FULL;
            GetThreadContext(g_mainThread, &ctx);
            std::printf("sx_diff: HANG in %s (%s) at %08lx (base %p), stack:", g_current.c_str(), g_case, ctx.Eip,
                        static_cast<void *>(GetModuleHandleA(nullptr)));
            const auto *sp = reinterpret_cast<const uint32_t *>(static_cast<uintptr_t>(ctx.Esp));
            for (int i = 0; i < 48; ++i)
                std::printf(" %08x", sp[i]);
            std::printf("\n");
            std::fflush(stdout);
            ExitProcess(4);
        }
    }
}
// The texts (each side's g_texts emptied, then the switch's name added, now and then left out).
void SetTexts(bool name)
{
    if (!name)
        return;
    if (g_side)
        OriginalAt<bool(TC *)(void *, int, const char *, bool)>(O_TEXTS_ADD)(OriginalAt<void *>(O_TEXTS), 0x1BF3, "Switch", false);
    else
        g_texts.Add(0x1BF3, "Switch", false);
}
void ClearTexts()
{
    if (g_side)
        OriginalAt<void(__fastcall *)(void *)>(O_TEXTS_CLEAR)(OriginalAt<void *>(O_TEXTS));
    else
        g_texts.Clear();
}
// A switch's frame and its state frames, by the layout:
//   0: "1", "2", "3" under the frame             1: "1", "2" under a holder, "3" under the frame
//   2: "1" alone                                  3: no state frames ("lever" only)
//   4: "1", "2", "3", "4"                         5: "1", "3" (no "2")
//   6: "2", "3" (no "1")
uint8_t *BuildSwitchFrame(uint8_t *sector, int i, int layout)
{
    uint8_t *frame = Child(sector, FRAME_MODEL, F("switch%d", i), nullptr);
    g_sxFrames[g_side].push_back(frame);
    uint8_t *holder = Child(frame, FRAME_DUMMY, F("lever%d", i), frame);
    AsFrame(holder)->m_localMatrix.m[3][1] = 0.25f;
    g_sxFrames[g_side].push_back(holder);
    static const char *const names[LAYOUTS] = {"123", "123", "1", "", "1234", "13", "23"};
    const std::string order = names[layout];
    for (size_t k = 0; k < order.size(); ++k) {
        uint8_t *parent = layout == 1 && order[k] != '3' ? holder : frame;
        uint8_t *s = Child(parent, FRAME_VISUAL, std::string(1, order[k]), frame);
        Name(s, F("state%d.%c", i, order[k]));
        AsFrame(s)->m_localMatrix.m[3][0] = 0.1f * float(k + 1);
        AsFrame(s)->m_localMatrix.m[3][2] = -0.05f * float(k);
        g_sxFrames[g_side].push_back(s);
    }
    return frame;
}
int g_sxShow;
void RunSxCase(const S_SxCase &c)
{
    g_caseStart = GetTickCount();
    ++g_sxCases;
    g_holdFrees = true;
    g_current = F("case %d", g_sxCases);
    const uint32_t worldSeed = U32(), fakeBase = U32(), randSeed = U32();
    const bool nameText = (randSeed & 7) != 0;
    g_sxCount = int(c.switches.size());
    S_Result r;
    for (int side = 1; side >= 0; --side) {
        g_side = side;
        FreeWorld(side);
        g_bits[side].clear();
        g_sxFrames[side].clear();
        BuildWorld(side, worldSeed);
        uint8_t *sector = *reinterpret_cast<uint8_t **>(W().scene + 0x1F8);
        SetTexts(nameText);
        uint8_t *script = Block(0x400);
        Name(script, "script");
        for (int i = 0; i < g_sxCount; ++i) {
            const S_SxSwitch &l = c.switches[size_t(i)];
            uint8_t *frame = BuildSwitchFrame(sector, i, l.layout);
            AsFrame(frame)->m_localMatrix.m[3][0] = l.x;
            AsFrame(frame)->m_localMatrix.m[3][1] = l.y;
            AsFrame(frame)->m_localMatrix.m[3][2] = l.z;
            g_sxFrame[side][i] = frame;
        }
        SetRole(c.role);
        g_fakeBase = fakeBase;
        g_fakeCount = 0;
        g_nextHandle = 1;
        std::srand(randSeed);
        g_log[side].clear();
        std::vector<std::string> &out = side ? r.orig : r.port;
        g_case = SIDE_NAMES[side];
        for (int i = 0; i < g_sxCount; ++i) {
            uint8_t *b;
            if (side) {
                b = Block(SWITCH_BYTES + 16);
                OriginalAt<T_Void>(O_SX_CTOR)(b);
            } else {
                b = Block(sizeof(C_Switch) + 16);
                new (b) C_Switch();
            }
            g_sx[side][i] = b;
            Name(b, F("switch %d", i));
            const S_SxSwitch &l = c.switches[size_t(i)];
            if (side)
                Mut<S_vector4>(b, O_ACTOR_POSITION) = {l.x, l.y, l.z, 1.0f};
            else
                reinterpret_cast<C_Switch *>(b)->m_position = {l.x, l.y, l.z, 1.0f};
            // The frame's data: the switch and a script, the switch alone, or none.
            if (l.data < 2) {
                S_FrameData *data = reinterpret_cast<S_FrameData *>(Block(0x20));
                data->actor = reinterpret_cast<C_Actor *>(b);
                data->script = l.data == 0 ? reinterpret_cast<C_Script *>(script) : nullptr;
                AsFrame(g_sxFrame[side][i])->m_data = data;
            }
        }
        for (const std::string &s : g_log[side])
            out.push_back("call " + s);
        g_log[side].clear();
        for (const std::string &s : SxsState())
            out.push_back(s);
        static const int trace = std::getenv("HD2_SX_TRACE") ? std::atoi(std::getenv("HD2_SX_TRACE")) : -1;
        for (size_t i = 0; i < c.ops.size(); ++i) {
            ++g_opCounts[c.ops[i].kind];
            if (trace == g_sxCases)
                std::printf("trace %s op %d kind %s a %d b %d c %d d %d\n", SIDE_NAMES[side], int(i), OP_KIND_NAMES[c.ops[i].kind],
                            c.ops[i].a, c.ops[i].b, c.ops[i].c, c.ops[i].d);
            out.push_back(RunSxOp(c.ops[i], int(i)));
            for (const std::string &s : g_log[side])
                out.push_back("  call " + s);
            g_log[side].clear();
            for (const std::string &s : SxsState())
                out.push_back("  " + s);
        }
        // The end: destroyed.
        for (int i = 0; i < g_sxCount; ++i) {
            uint8_t *b = g_sx[side][i];
            if (side)
                OriginalAt<T_Void>(O_SX_DTOR)(b);
            else
                PortSx(i)->~C_Switch();
        }
        if (side) {
            void *made = OriginalAt<void *(TC *)(void *)>(O_SX_CREATE)(OriginalAt<void *>(O_SX_CREATOR));
            Name(made, "created switch");
            out.push_back(F("created type %d state %d sound %d name '%s'", At<int>(made, 0x18), At<int>(made, 0xD4),
                            At<int>(made, 0xD8), RepText(At<uint32_t>(made, O_ACTOR_NAME)).c_str()));
            OriginalAt<void(TC *)(void *, void *)>(O_SX_DESTROY)(OriginalAt<void *>(O_SX_CREATOR), made);
        } else {
            C_ActorCreator *creator = g_actorCreators[ACTOR_SWITCH];
            C_Actor *made = creator->Create();
            Name(made, "created switch");
            const auto *d = static_cast<const C_Switch *>(made);
            out.push_back(F("created type %d state %d sound %d name '%s'", int(made->GetType()), d->m_state, d->m_sound,
                            d->m_name.c_str()));
            creator->Destroy(made);
        }
        g_case = "";
        for (const std::string &s : g_log[side])
            out.push_back("call " + s);
        g_log[side].clear();
        ClearTexts();
        for (int i = 0; i < MAX_SWITCHES; ++i)
            g_sx[side][i] = nullptr;
    }
    static const int only = std::getenv("HD2_SX_ONLY") ? std::atoi(std::getenv("HD2_SX_ONLY")) : 0;
    if (g_sxShow && (!only || only == g_sxCases)) {
        std::printf("%s\n", g_current.c_str());
        for (const std::string &s : r.port)
            std::printf("  %s\n", s.c_str());
        if (g_sxShow == 2)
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

void SetUpSx()
{
    SetUpCmd();
    SetUpSxAnswers();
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
    // The original's texts object (its static constructor never ran here).
    OriginalAt<void(__fastcall *)(void *)>(O_TEXTS_CTOR)(OriginalAt<void *>(O_TEXTS));
}

}  // namespace H

int main()
{
    using namespace H;
    std::puts("sx_diff: main");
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
        std::printf("sx_diff: no original executable (HD2_ORIGINAL_EXE): nothing to compare with\n");
        return 1;
    }
    _controlfp(0x00020000u, 0x00030000u);                       // _PC_24, _MCW_PC: the game's precision
    if (const char *s = std::getenv("HD2_SX_SEED"))
        g_seed = uint32_t(std::strtoul(s, nullptr, 10)) | 1;
    if (const char *s = std::getenv("HD2_SX_SHOW"))
        g_sxShow = std::atoi(s) ? std::atoi(s) : 1;
    int cases = std::getenv("HD2_SX_QUICK") ? 300 : 1500;
    if (const char *s = std::getenv("HD2_SX_CASES"))
        cases = std::atoi(s);
    new (&reinterpret_cast<C_game *>(g_portGameBuf)->m_missionName) C_str();
    SetUp();
    SetUpSx();
    SetMission("AFRICA1");
    DuplicateHandle(GetCurrentProcess(), GetCurrentThread(), GetCurrentProcess(), &g_mainThread, 0, FALSE, DUPLICATE_SAME_ACCESS);
    CreateThread(nullptr, 0, Watchdog, nullptr, 0, nullptr);
    for (int n = 0; n < cases; ++n)
        RunSxCase(RandomSxCase());
    std::string ops;
    for (int i = 0; i < OP_KINDS; ++i)
        ops += F("%s%s %d", i ? ", " : "", OP_KIND_NAMES[i], g_opCounts[i]);
    std::printf("sx_diff: %d cases (%s), %d calls logged, %d skipped (overruns), %d checks, %d failures\n", g_sxCases,
                ops.c_str(), g_calls[0], g_overruns, checks, failures);
    return failures != 0;
}
