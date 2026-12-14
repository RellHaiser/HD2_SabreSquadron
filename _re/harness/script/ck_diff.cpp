// Clock part 1: the clocks (game/clock.cpp, the original's 0x005b8010..0x005b8860) against the original executable's.
// cmd_diff.cpp's world, fakes and call logger are included (CMD_DIFF_NO_MAIN); the clocks' calls go through
// ck_calls.s / ck_calls.inc (gen_cmd_calls.py ck). The LS3DF math (the hands' turns) is LS3DF.dll's on both sides; the
// frames' GetRot and SetRot are inline (the original's own functions run); EnumFrames walks the fake frames (as in
// jk_diff); the base actor's SetFrame is answered by setting the actor's frame (the original's +0x20).
//
// Each case builds the same world on each side (cmd_diff's) and one or two clocks on models in the primary sector, their
// hands laid out by the case ("hour", "min", "sec" under the frame, in other cases, nested, some missing, two seconds
// hands), makes them on each side (the original's by its constructor 0x005b8270 in a block of 0xE0, the port's by its
// own) and runs the same random sequence of operations: SetFrame (its own frame, the other's), the mission's start, stop
// and restart (the server's side and the clients'), Update (every frame time: none, short, about a second, long, past
// 2^31 ms), CopyFrom, the saved game (its file loaded into this one or the other; made ones: other times; none cut
// short: the original reads stale stack values then), the creator. After each operation every clock's fields (its
// time, its hands, their rotations at the start), every hand's rotation and every call made into the game and the
// engine are compared; the saves' bytes too.
// MinGW; build_ck.bat; runs ck_diff.exe ("ck_diff: N checks, 0 failures"). Env: HD2_CK_CASES (default 1,500;
// HD2_CK_QUICK: 300), HD2_CK_SEED, HD2_CK_SHOW (1: the port's lines; 2: both), HD2_CK_ONLY (the case shown),
// HD2_CK_TRACE (a case's operations as they start).
#define HARNESS_NAME "ck_diff"
#define CMD_CALLS_INC "ck_calls.inc"
#define CMD_DIFF_NO_MAIN
#include "cmd_diff.cpp"

#include <deque>
#include <functional>

#define private public
#define protected public
#include "common/chunk.h"
#include "game/clock.h"
#undef protected
#undef private

// ---- the port's side of what the clocks call and the test provides ----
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
S_matrix __stdcall RotateZMatrix(float angle)
{
    static const auto f = Ls3dfFn<void *(__stdcall *)(S_matrix *, float)>("?RotateZMatrix@@YG?AUS_matrix@@M@Z");
    S_matrix r;
    f(&r, angle);
    return r;
}
S_quat __stdcall S_quat::RotateByMatrix(const S_matrix &m) const
{
    static const auto f = Ls3dfFn<void *(__stdcall *)(const S_quat *, S_quat *, const S_matrix &)>(
        "?RotateByMatrix@S_quat@@QBG?AU1@ABUS_matrix@@@Z");
    S_quat q;
    f(this, &q, m);
    return q;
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
// The actors' creators (the clocks' registers itself before main: a table of the test's).
static C_ActorCreator *g_creatorTable[ACTOR_TYPE_COUNT];
C_ActorCreator **g_actorCreators = g_creatorTable;
// The base's virtuals the clock's vtable holds but the test never reaches.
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

// ---- the clocks ----
constexpr int MAX_CLOCKS = 2;
constexpr uint32_t CLOCK_BYTES = 0xE0;
uint8_t *g_ck[2][MAX_CLOCKS];
uint8_t *g_ckFrame[2][MAX_CLOCKS];
std::vector<uint8_t *> g_ckHands[2];                    // every frame under the clocks (compared)
int g_ckCount;
C_Clock *PortCk(int i) { return reinterpret_cast<C_Clock *>(g_ck[0][i]); }
constexpr uint32_t O_CK_CTOR = 0x005b8270, O_CK_DTOR = 0x005b82b0, O_CK_COPY = 0x005b82c0, O_CK_SET_FRAME = 0x005b8240,
                   O_CK_RESTART = 0x005b80d0, O_CK_START = 0x005b82d0, O_CK_STOP = 0x005b84e0, O_CK_UPDATE = 0x005b8610,
                   O_CK_SAVE = 0x005b80f0, O_CK_LOAD = 0x005b8150;
constexpr uint32_t O_CK_CREATOR = 0x008ac5a0, O_CK_CREATE = 0x005b8040, O_CK_DESTROY = 0x005b80b0;
// The original's actor fields the test sets: its frame, its position.
constexpr uint32_t O_ACTOR_FRAME = 0x20, O_ACTOR_POSITION = 0x30;

void SetUpCkAnswers()
{
    // (The original's constructor calls the base's: the port's is not logged.)
    g_extraQuiet.insert("C_Actor::C_Actor");
    // The base's SetFrame: the actor's frame set (the original's +0x20), true.
    g_answers["C_Actor::SetFrame"] = [](const std::vector<uint32_t> &a) {
        if (g_side)
            Mut<uint32_t>(reinterpret_cast<void *>(a[0]), O_ACTOR_FRAME) = a[1];
        else
            reinterpret_cast<C_Actor *>(a[0])->m_frame = reinterpret_cast<I3D_frame *>(a[1]);
        return 1u;
    };
    // EnumFrames: the callback on the frame's descendants in the type mask, depth first, listed first.
    g_extraQuiet.insert("I3D_frame::EnumFrames");
    g_answers["I3D_frame::EnumFrames"] = [](const std::vector<uint32_t> &a) {
        using T_Enum = uint32_t(__stdcall *)(I3D_frame *, void *);
        g_log[g_side].push_back(F("I3D_frame::EnumFrames(%s, types %08x)", NameOf(a[0]).c_str(), a[3]));
        std::vector<I3D_frame *> found;
        std::function<void(I3D_frame *)> walk = [&](I3D_frame *f) {
            for (I3D_frame *c = f->m_firstChild; c; c = c->m_nextSibling) {
                if (c->m_type && (a[3] & (1u << (c->m_type - 1))))
                    found.push_back(c);
                walk(c);
            }
        };
        walk(reinterpret_cast<I3D_frame *>(a[0]));
        for (I3D_frame *f : found)
            if (reinterpret_cast<T_Enum>(a[1])(f, reinterpret_cast<void *>(a[2])))
                break;
        return 0u;
    };
}

// ---- the compared state ----
std::string HandText(const I3D_frame *f)
{
    if (!f)
        return "none";
    return F("%s flags %08x rot ", NameOf(Ptr(f)).c_str(), f->m_frameFlags) + VectorText(Ptr(&f->m_rot), 4);
}
std::vector<std::string> CkState(int i)
{
    std::vector<std::string> out;
    const uint8_t *b = g_ck[g_side][i];
    const C_Clock *p = PortCk(i);
    const bool o = g_side != 0;
    out.push_back(F("ck%d time ", i) + VectorText(o ? Ptr(b + 0xC0) : Ptr(&p->m_time), 1) + " tick " +
                  VectorText(o ? Ptr(b + 0xC4) : Ptr(&p->m_tick), 1) +
                  F(" hour %s min %s sec %s frame %s", NameOf(o ? At<uint32_t>(b, 0xC8) : Ptr(p->m_hour)).c_str(),
                    NameOf(o ? At<uint32_t>(b, 0xCC) : Ptr(p->m_minute)).c_str(),
                    NameOf(o ? At<uint32_t>(b, 0xD0) : Ptr(p->m_second)).c_str(),
                    NameOf(o ? At<uint32_t>(b, O_ACTOR_FRAME) : Ptr(p->m_frame)).c_str()));
    out.push_back("  starts " + VectorText(o ? Ptr(b + 0x90) : Ptr(&p->m_hourRot), 4) + " " +
                  VectorText(o ? Ptr(b + 0xA0) : Ptr(&p->m_minuteRot), 4) + " " +
                  VectorText(o ? Ptr(b + 0xB0) : Ptr(&p->m_secondRot), 4));
    return out;
}
std::vector<std::string> CksState()
{
    std::vector<std::string> out;
    for (int i = 0; i < g_ckCount; ++i)
        for (const std::string &s : CkState(i))
            out.push_back(s);
    for (uint8_t *f : g_ckHands[g_side])
        out.push_back(HandText(AsFrame(f)));
    return out;
}

// ---- one case ----
enum { OP_SET_FRAME, OP_START, OP_STOP, OP_RESTART, OP_UPDATE, OP_COPY, OP_SAVE_LOAD, OP_KINDS };
const char *const OP_KIND_NAMES[] = {"SetFrame", "Start", "Stop", "Restart", "Update", "CopyFrom", "SaveLoad"};
struct S_CkOp {
    int kind = 0;
    int ck = 0;
    int a = 0, b = 0, c = 0, d = 0;
};
struct S_CkClock {
    float x = 0.0f, y = 0.0f, z = 0.0f;
    int layout = 0;                                     // the hands' (see BuildClockFrame)
};
struct S_CkCase {
    std::vector<S_CkClock> clocks;
    std::vector<S_CkOp> ops;
};
int g_ckCases, g_opCounts[OP_KINDS];
constexpr int LAYOUTS = 7;
S_CkCase RandomCkCase()
{
    S_CkCase c;
    const int count = P(0.6) ? 1 : 2;
    for (int i = 0; i < count; ++i) {
        S_CkClock l;
        l.x = float(I(-20, 20)) * 0.5f + float(i) * 3.0f;
        l.y = float(I(-4, 4)) * 0.5f;
        l.z = float(I(-20, 20)) * 0.5f;
        l.layout = P(0.4) ? 0 : I(0, LAYOUTS - 1);
        c.clocks.push_back(l);
    }
    const int n = P(0.1) ? I(30, 80) : I(4, 30);
    for (int i = 0; i < n; ++i) {
        S_CkOp op;
        const int r = I(0, 99);
        op.kind = r < 5 ? OP_SET_FRAME : r < 15 ? OP_START : r < 22 ? OP_STOP : r < 28 ? OP_RESTART : r < 80 ? OP_UPDATE
                : r < 84 ? OP_COPY : OP_SAVE_LOAD;
        op.ck = I(0, count - 1);
        op.a = I(0, 1000);
        op.b = I(0, 1000);
        op.c = I(0, 1000);
        op.d = I(0, 1000);
        c.ops.push_back(op);
    }
    // Set on its frame, then started (the clients' side mostly).
    for (int i = count; i-- > 0;) {
        if (P(0.9)) {
            S_CkOp start;
            start.kind = OP_START;
            start.ck = i;
            start.c = P(0.8) ? 0 : 1;
            c.ops.insert(c.ops.begin(), start);
        }
    }
    for (int i = count; i-- > 0;) {
        S_CkOp set;
        set.kind = OP_SET_FRAME;
        set.ck = i;
        c.ops.insert(c.ops.begin(), set);
    }
    return c;
}

using T_CkInt = void(TC *)(void *, int);
using T_CkChunk = bool(TC *)(void *, void *);
using T_CkVoid = void(TC *)(void *, void *);
std::string Hex(const std::string &bytes)
{
    std::string hex;
    for (unsigned char ch : bytes)
        hex += F("%02x", ch);
    return hex;
}
const int FRAME_TIMES[] = {0, 16, 33, 100, 250, 999, 1000, 1001, 1500, 2500, 60000, 3600000, -1, -1000, 0x7FFFFFFF, 17};
constexpr int FRAME_TIME_COUNT = 16;
std::string RunCkOp(const S_CkOp &op, int index)
{
    const bool o = g_side != 0;
    const int li = op.ck < g_ckCount ? op.ck : 0;
    uint8_t *b = g_ck[g_side][li];
    C_Clock *p = PortCk(li);
    switch (op.kind) {
    case OP_SET_FRAME: {
        // Its own frame mostly; the other's now and then.
        uint8_t *frame = op.a % 6 == 5 ? g_ckFrame[g_side][(li + 1) % g_ckCount] : g_ckFrame[g_side][li];
        const bool ok = o ? OriginalAt<T_CkChunk>(O_CK_SET_FRAME)(b, frame) : p->SetFrame(AsFrame(frame));
        return F("SetFrame %d %s -> %d", li, NameOf(Ptr(frame)).c_str(), int(ok));
    }
    case OP_START:
    case OP_STOP:
    case OP_RESTART: {
        const bool server = op.c % 4 == 3;
        const uint32_t at = op.kind == OP_START ? O_CK_START : op.kind == OP_STOP ? O_CK_STOP : O_CK_RESTART;
        if (o)
            OriginalAt<T_CkInt>(at)(b, server);
        else if (op.kind == OP_START)
            p->StartMission(server);
        else if (op.kind == OP_STOP)
            p->StopMission(server);
        else
            p->RestartMission(server);
        return F("%s %d %d", OP_KIND_NAMES[op.kind], li, int(server));
    }
    case OP_UPDATE: {
        // One frame time, or a few in a row.
        std::string s = F("Update %d", li);
        const int n = op.b % 4 == 0 ? 1 + op.c % 6 : 1;
        for (int k = 0; k < n; ++k) {
            const int t = FRAME_TIMES[(op.a + 7 * k) % FRAME_TIME_COUNT];
            if (o)
                OriginalAt<T_CkInt>(O_CK_UPDATE)(b, t);
            else
                p->Update(t);
            s += F(" %d", t);
        }
        return s;
    }
    case OP_COPY: {
        const int from = (li + (op.a & 1)) % g_ckCount;
        uint8_t *src = g_ck[g_side][from];
        if (o)
            OriginalAt<T_CkVoid>(O_CK_COPY)(b, src);
        else
            p->CopyFrom(reinterpret_cast<C_Actor *>(src));
        return F("CopyFrom %d %d", li, from);
    }
    default: {
        const std::string file = F("ck_save%d.sav", index);
        C_chunk save;
        save.Open(file.c_str(), true);
        save.Begin(0x2000);
        const bool rs = o ? OriginalAt<T_CkChunk>(O_CK_SAVE)(b, &save) : p->SaveGame(save);
        save.Ascend();
        save.Close();
        std::string bytes;
        FileText(file, bytes);
        // (Loaded back now and then (into this one or the other): its file, or made ones: other times.)
        bool rl = false;
        const int load = op.c % 4;
        uint8_t *into = g_ck[g_side][(li + (op.d & 1)) % g_ckCount];
        if (load) {
            std::string name = file;
            if (load >= 2) {
                static const float times[] = {0.0f, 0.5f, 1.0f, 1.25f, 59.9995f, 3600.0f, 86400.5f, 2.0e6f, 0.0004f, 7.25f};
                const float v[2] = {times[op.a % 10], times[op.b % 10] * 0.1f};
                std::string w;
                w.append("\x00\x20\x00\x00\x00\x00", 6);
                // (Both floats always: a value cut short is a stale stack value in the original.)
                w.append(reinterpret_cast<const char *>(v), 8);
                const uint32_t size = uint32_t(w.size());
                std::memcpy(&w[2], &size, 4);
                name = F("ck_made%d.sav", index);
                g_overrides[Lower(name)] = w;
            }
            C_chunk chunk;
            chunk.Open(name.c_str(), false);
            uint16_t id;
            chunk.Descend(id);
            rl = o ? OriginalAt<T_CkChunk>(O_CK_LOAD)(into, &chunk) : reinterpret_cast<C_Clock *>(into)->LoadGame(chunk);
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
            std::printf("ck_diff: HANG in %s (%s) at %08lx (base %p), stack:", g_current.c_str(), g_case, ctx.Eip,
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
// A clock's frame and its hands, by the layout:
//   0: "hour", "min", "sec" under the frame         1: "HOUR", "Min", "SEC" (another case)
//   2: "hour", "min" under a face, "sec" under the frame
//   3: "hour", "min" (no second hand)               4: "sec" alone
//   5: no hands ("face" only)                       6: "hour", "min", "sec", and a second "sec" under a face
uint8_t *BuildClockFrame(uint8_t *sector, int i, int layout)
{
    uint8_t *frame = Child(sector, FRAME_MODEL, F("clock%d", i), nullptr);
    uint8_t *face = Child(frame, FRAME_DUMMY, F("face%d", i), frame);
    g_ckHands[g_side].push_back(face);
    struct S_Hand {
        const char *name;
        bool onFace;
    };
    static const std::vector<S_Hand> layouts[LAYOUTS] = {
        {{"hour", false}, {"min", false}, {"sec", false}},
        {{"HOUR", false}, {"Min", false}, {"SEC", false}},
        {{"hour", true}, {"min", true}, {"sec", false}},
        {{"hour", false}, {"min", false}},
        {{"sec", false}},
        {},
        {{"hour", false}, {"min", false}, {"sec", false}, {"sec", true}},
    };
    int k = 0;
    for (const S_Hand &h : layouts[layout]) {
        uint8_t *hand = Child(h.onFace ? face : frame, FRAME_VISUAL, h.name, frame);
        Name(hand, F("hand%d.%d %s", i, k++, h.name));
        g_ckHands[g_side].push_back(hand);
    }
    return frame;
}
int g_ckShow;
void RunCkCase(const S_CkCase &c)
{
    g_caseStart = GetTickCount();
    ++g_ckCases;
    g_holdFrees = true;
    g_current = F("case %d", g_ckCases);
    const uint32_t worldSeed = U32(), fakeBase = U32(), randSeed = U32();
    g_ckCount = int(c.clocks.size());
    S_Result r;
    for (int side = 1; side >= 0; --side) {
        g_side = side;
        FreeWorld(side);
        g_ckHands[side].clear();
        BuildWorld(side, worldSeed);
        uint8_t *sector = *reinterpret_cast<uint8_t **>(W().scene + 0x1F8);
        for (int i = 0; i < g_ckCount; ++i) {
            const S_CkClock &l = c.clocks[size_t(i)];
            uint8_t *frame = BuildClockFrame(sector, i, l.layout);
            AsFrame(frame)->m_localMatrix.m[3][0] = l.x;
            AsFrame(frame)->m_localMatrix.m[3][1] = l.y;
            AsFrame(frame)->m_localMatrix.m[3][2] = l.z;
            g_ckFrame[side][i] = frame;
        }
        g_fakeBase = fakeBase;
        g_fakeCount = 0;
        g_nextHandle = 1;
        std::srand(randSeed);
        g_log[side].clear();
        std::vector<std::string> &out = side ? r.orig : r.port;
        g_case = SIDE_NAMES[side];
        for (int i = 0; i < g_ckCount; ++i) {
            uint8_t *b;
            if (side) {
                b = Block(CLOCK_BYTES + 16);
                OriginalAt<T_Void>(O_CK_CTOR)(b);
            } else {
                b = Block(sizeof(C_Clock) + 16);
                new (b) C_Clock();
            }
            g_ck[side][i] = b;
            Name(b, F("clock %d", i));
            const S_CkClock &l = c.clocks[size_t(i)];
            if (side)
                Mut<S_vector4>(b, O_ACTOR_POSITION) = {l.x, l.y, l.z, 1.0f};
            else
                reinterpret_cast<C_Clock *>(b)->m_position = {l.x, l.y, l.z, 1.0f};
        }
        for (const std::string &s : g_log[side])
            out.push_back("call " + s);
        g_log[side].clear();
        for (const std::string &s : CksState())
            out.push_back(s);
        static const int trace = std::getenv("HD2_CK_TRACE") ? std::atoi(std::getenv("HD2_CK_TRACE")) : -1;
        for (size_t i = 0; i < c.ops.size(); ++i) {
            ++g_opCounts[c.ops[i].kind];
            if (trace == g_ckCases)
                std::printf("trace %s op %d kind %s a %d b %d c %d d %d\n", SIDE_NAMES[side], int(i), OP_KIND_NAMES[c.ops[i].kind],
                            c.ops[i].a, c.ops[i].b, c.ops[i].c, c.ops[i].d);
            out.push_back(RunCkOp(c.ops[i], int(i)));
            for (const std::string &s : g_log[side])
                out.push_back("  call " + s);
            g_log[side].clear();
            for (const std::string &s : CksState())
                out.push_back("  " + s);
        }
        // The end: destroyed.
        for (int i = 0; i < g_ckCount; ++i) {
            uint8_t *b = g_ck[side][i];
            if (side)
                OriginalAt<T_Void>(O_CK_DTOR)(b);
            else
                PortCk(i)->~C_Clock();
        }
        if (side) {
            void *made = OriginalAt<void *(TC *)(void *)>(O_CK_CREATE)(OriginalAt<void *>(O_CK_CREATOR));
            Name(made, "created clock");
            out.push_back(F("created type %d", At<int>(made, 0x18)) + " time " + VectorText(Ptr(static_cast<uint8_t *>(made) + 0xC0), 2));
            OriginalAt<void(TC *)(void *, void *)>(O_CK_DESTROY)(OriginalAt<void *>(O_CK_CREATOR), made);
        } else {
            C_ActorCreator *creator = g_actorCreators[ACTOR_CLOCK];
            C_Actor *made = creator->Create();
            Name(made, "created clock");
            const auto *d = static_cast<const C_Clock *>(made);
            out.push_back(F("created type %d", int(made->GetType())) + " time " + VectorText(Ptr(&d->m_time), 2));
            creator->Destroy(made);
        }
        g_case = "";
        for (const std::string &s : g_log[side])
            out.push_back("call " + s);
        g_log[side].clear();
        for (int i = 0; i < MAX_CLOCKS; ++i)
            g_ck[side][i] = nullptr;
    }
    static const int only = std::getenv("HD2_CK_ONLY") ? std::atoi(std::getenv("HD2_CK_ONLY")) : 0;
    if (g_ckShow && (!only || only == g_ckCases)) {
        std::printf("%s\n", g_current.c_str());
        for (const std::string &s : r.port)
            std::printf("  %s\n", s.c_str());
        if (g_ckShow == 2)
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

void SetUpCk()
{
    SetUpCmd();
    SetUpCkAnswers();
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
    };
    for (const auto &x : redirects)
        RedirectOriginal(x.at, x.to);
}

}  // namespace H

int main()
{
    using namespace H;
    std::puts("ck_diff: main");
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
        std::printf("ck_diff: no original executable (HD2_ORIGINAL_EXE): nothing to compare with\n");
        return 1;
    }
    _controlfp(0x00020000u, 0x00030000u);                       // _PC_24, _MCW_PC: the game's precision
    if (const char *s = std::getenv("HD2_CK_SEED"))
        g_seed = uint32_t(std::strtoul(s, nullptr, 10)) | 1;
    if (const char *s = std::getenv("HD2_CK_SHOW"))
        g_ckShow = std::atoi(s) ? std::atoi(s) : 1;
    int cases = std::getenv("HD2_CK_QUICK") ? 300 : 1500;
    if (const char *s = std::getenv("HD2_CK_CASES"))
        cases = std::atoi(s);
    new (&reinterpret_cast<C_game *>(g_portGameBuf)->m_missionName) C_str();
    SetUp();
    SetUpCk();
    SetMission("AFRICA1");
    DuplicateHandle(GetCurrentProcess(), GetCurrentThread(), GetCurrentProcess(), &g_mainThread, 0, FALSE, DUPLICATE_SAME_ACCESS);
    CreateThread(nullptr, 0, Watchdog, nullptr, 0, nullptr);
    for (int n = 0; n < cases; ++n)
        RunCkCase(RandomCkCase());
    std::string ops;
    for (int i = 0; i < OP_KINDS; ++i)
        ops += F("%s%s %d", i ? ", " : "", OP_KIND_NAMES[i], g_opCounts[i]);
    std::printf("ck_diff: %d cases (%s), %d calls logged, %d skipped (overruns), %d checks, %d failures\n", g_ckCases,
                ops.c_str(), g_calls[0], g_overruns, checks, failures);
    return failures != 0;
}
