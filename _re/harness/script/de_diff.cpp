// Debris part 1: the cars' thrown-off parts (game/debris.cpp, the original's 0x005fd9f0..0x005fddc0) against the
// original executable's. cmd_diff.cpp's world, fakes and call logger are included (CMD_DIFF_NO_MAIN); the debris's
// calls go through de_calls.s / de_calls.inc (gen_cmd_calls.py de). The rigid body is logged on both sides (as in
// it_diff: the original's body gets the logger's vtable, the port's calls on its member are direct); its Setup and
// SetupWheel log their parameters' fields; the effects' fades are logged through the effects module's fake vtable;
// RandFloat answers the case's values; the base actor's SetFrame is answered by setting the actor's frame.
// The original leaves the life and the fade flags unset (the port sets them to 0): the blocks are zeroed on both
// sides.
//
// Each case builds the same world on each side (cmd_diff's) and one or two debris actors on models in the primary
// sector, makes them on each side (the original's by its constructor 0x005fdab0 in a block of 0x6A0, the port's by its
// own) and runs the same random sequence of operations: SetFrame, the mission's start, stop and restart, Setup (with
// fade-out or not) and SetupWheel (every RandFloat value), Update (no time, short, long, past the life, negative), the
// empty virtuals (the properties, the saved game, CopyFrom, Tick, the messages, GetMaterialId), the creator. After each
// operation the answer, every actor's fields (its life, its fade flags, its frame) and every call made into the game
// and the engine are compared.
// MinGW; build_de.bat; runs de_diff.exe ("de_diff: N checks, 0 failures"). Env: HD2_DE_CASES (default 1,500;
// HD2_DE_QUICK: 300), HD2_DE_SEED, HD2_DE_SHOW (1: the port's lines; 2: both), HD2_DE_ONLY (the case shown),
// HD2_DE_TRACE (a case's operations as they start).
#define HARNESS_NAME "de_diff"
#define CMD_CALLS_INC "de_calls.inc"
#define CMD_DIFF_NO_MAIN
#include "cmd_diff.cpp"

#include <deque>
#include <functional>

#define private public
#define protected public
#include "common/chunk.h"
#include "game/debris.h"
#include "game/geffects.h"
#undef protected
#undef private

// ---- the port's side of what the debris calls and the test provides ----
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
// The actors' creators (the debris's registers itself before main: a table of the test's).
static C_ActorCreator *g_creatorTable[ACTOR_TYPE_COUNT];
C_ActorCreator **g_actorCreators = g_creatorTable;
// The base's virtuals the debris's vtable holds but the test never reaches.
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
std::string V3(const float *v) { return VectorText(Ptr(v), 3); }
std::string Fl(float f) { return FloatText(f); }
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

// ---- the debris ----
constexpr int MAX_DEBRIS = 2;
constexpr uint32_t DEBRIS_BYTES = 0x6A0;
uint8_t *g_de[2][MAX_DEBRIS];
uint8_t *g_deFrame[2][MAX_DEBRIS];
int g_deCount;
C_Debris *PortDe(int i) { return reinterpret_cast<C_Debris *>(g_de[0][i]); }
constexpr uint32_t O_DE_CTOR = 0x005fdab0, O_DE_DTOR = 0x005fdb50, O_DE_SET_FRAME = 0x005fdba0, O_DE_START = 0x005fdbb0,
                   O_DE_STOP = 0x005fdbd0, O_DE_SETUP_WHEEL = 0x005fdc00, O_DE_SETUP = 0x005fdc50,
                   O_DE_UPDATE = 0x005fdd10, O_DE_RESTART = 0x005fdcb0;
// The empty virtuals: WriteProperties, ReadProperties, CopyFrom, SaveGame, LoadGame, OnMessage, Unknown20, Tick,
// GetMaterialId (each a pointer argument or none, RET 4).
constexpr uint32_t O_DE_EMPTY[] = {0x005fdb00, 0x005fdb10, 0x005fdb20, 0x005fdcc0, 0x005fdcd0,
                                   0x005fdce0, 0x005fdcf0, 0x005fdd00, 0x005fddc0};
const char *const EMPTY_NAMES[] = {"WriteProperties", "ReadProperties", "CopyFrom", "SaveGame", "LoadGame",
                                   "OnMessage", "Unknown20", "Tick", "GetMaterialId"};
constexpr uint32_t O_DE_CREATOR = 0x008ac9f0, O_DE_CREATE = 0x005fda20, O_DE_DESTROY = 0x005fda90;
// The original's actor fields the test sets: its frame, its position.
constexpr uint32_t O_ACTOR_FRAME = 0x20, O_ACTOR_POSITION = 0x30;

// RandFloat's values (each side's in turn); the rigid body's vtable on the original's side (the logger's slots).
std::deque<float> g_rand[2];
void **g_bodyVtable;

void SetUpDeAnswers()
{
    // (The original's constructor calls the base's: the port's is not logged.)
    g_extraQuiet.insert("C_Actor::C_Actor");
    g_answers["C_Actor::SetFrame"] = [](const std::vector<uint32_t> &a) {
        if (g_side)
            Mut<uint32_t>(reinterpret_cast<void *>(a[0]), O_ACTOR_FRAME) = a[1];
        else
            reinterpret_cast<C_Actor *>(a[0])->m_frame = reinterpret_cast<I3D_frame *>(a[1]);
        return 1u;
    };
    g_answers["RandFloat"] = [](const std::vector<uint32_t> &) {
        float r = 0.5f;
        if (!g_rand[g_side].empty()) {
            r = g_rand[g_side].front();
            g_rand[g_side].pop_front();
        }
        uint32_t bits;
        std::memcpy(&bits, &r, 4);
        return bits;
    };
    // The rigid body: its calls logged; the original's vtable the logger's.
    g_answers["C_RigidBody::C_RigidBody"] = [](const std::vector<uint32_t> &a) {
        if (g_side)
            *reinterpret_cast<void ***>(a[0]) = g_bodyVtable;
        return 0u;
    };
    // (Logged here, not by the logger: the parameters' fields, the callback by name.)
    g_extraQuiet.insert("C_RigidBody::Setup");
    g_answers["C_RigidBody::Setup"] = [](const std::vector<uint32_t> &a) {
        const S_RigidBodyParams &q = *reinterpret_cast<const S_RigidBodyParams *>(a[1]);
        g_log[g_side].push_back(F("C_RigidBody::Setup(%s, ", NameOf(a[0]).c_str()) + V3(&q.unknown00.x) + " " +
                                V3(&q.unknown10.x) + " " + VectorText(Ptr(&q.velocity.x), 4) + " " + Fl(q.weight) + " " +
                                Fl(q.friction) +
                                F(" %s %s %d %d)", NameOf(Ptr(reinterpret_cast<const void *>(q.callback))).c_str(),
                                  NameOf(Ptr(q.context)).c_str(), int(q.moveCollision), int(q.unknown41)));
        return 0u;
    };
    g_extraQuiet.insert("C_RigidBody::SetupWheel");
    g_answers["C_RigidBody::SetupWheel"] = [](const std::vector<uint32_t> &a) {
        const S_WheelDebrisParams &q = *reinterpret_cast<const S_WheelDebrisParams *>(a[1]);
        g_log[g_side].push_back(F("C_RigidBody::SetupWheel(%s, ", NameOf(a[0]).c_str()) + VectorText(Ptr(&q.velocity.x), 4) +
                                " " + Fl(q.radius) + " " + Fl(q.width) + " " + Fl(q.weight) + " " + Fl(q.unknown1C) + " " +
                                Fl(q.unknown20) +
                                F(" %s %d)", NameOf(Ptr(reinterpret_cast<const void *>(q.callback))).c_str(),
                                  int(q.moveCollision)));
        return 0u;
    };
}

// ---- the compared state ----
std::vector<std::string> DeState(int i)
{
    std::vector<std::string> out;
    const uint8_t *b = g_de[g_side][i];
    const C_Debris *p = PortDe(i);
    const bool o = g_side != 0;
#define FIELD(T, member, off) (o ? At<T>(b, off) : T(p->member))
    out.push_back(F("de%d life %d fading %d fade out %d frame %s", i, FIELD(int, m_lifeTime, 0x690),
                    int(FIELD(uint8_t, m_fading, 0x694)), int(FIELD(uint8_t, m_fadeOut, 0x695)),
                    NameOf(o ? At<uint32_t>(b, O_ACTOR_FRAME) : Ptr(p->m_frame)).c_str()));
#undef FIELD
    return out;
}
std::vector<std::string> DesState()
{
    std::vector<std::string> out;
    for (int i = 0; i < g_deCount; ++i)
        for (const std::string &s : DeState(i))
            out.push_back(s);
    return out;
}

// ---- one case ----
enum { OP_SET_FRAME, OP_START, OP_STOP, OP_RESTART, OP_SETUP, OP_SETUP_WHEEL, OP_UPDATE, OP_EMPTY, OP_KINDS };
const char *const OP_KIND_NAMES[] = {"SetFrame", "Start", "Stop", "Restart", "Setup", "SetupWheel", "Update", "Empty"};
struct S_DeOp {
    int kind = 0;
    int de = 0;
    int a = 0, b = 0, c = 0, d = 0;
};
struct S_DePlace {
    float x = 0.0f, y = 0.0f, z = 0.0f;
};
struct S_DeCase {
    std::vector<S_DePlace> places;
    std::vector<S_DeOp> ops;
    uint32_t role = GAME_ROLE_LOCAL;
};
int g_deCases, g_opCounts[OP_KINDS];
S_DeCase RandomDeCase()
{
    S_DeCase c;
    const int count = P(0.6) ? 1 : 2;
    for (int i = 0; i < count; ++i) {
        S_DePlace l;
        l.x = float(I(-20, 20)) * 0.5f + float(i) * 3.0f;
        l.y = float(I(-4, 4)) * 0.5f;
        l.z = float(I(-20, 20)) * 0.5f;
        c.places.push_back(l);
    }
    static const uint32_t roles[] = {GAME_ROLE_LOCAL, GAME_ROLE_SERVER, GAME_ROLE_CLIENT, GAME_ROLE_SERVER | GAME_ROLE_CLIENT};
    c.role = roles[I(0, 3)];
    const int n = P(0.1) ? I(30, 80) : I(4, 30);
    for (int i = 0; i < n; ++i) {
        S_DeOp op;
        const int r = I(0, 99);
        op.kind = r < 5 ? OP_SET_FRAME : r < 12 ? OP_START : r < 17 ? OP_STOP : r < 20 ? OP_RESTART : r < 30 ? OP_SETUP
                : r < 36 ? OP_SETUP_WHEEL : r < 85 ? OP_UPDATE : OP_EMPTY;
        op.de = I(0, count - 1);
        op.a = I(0, 1000);
        op.b = I(0, 1000);
        op.c = I(0, 1000);
        op.d = I(0, 1000);
        c.ops.push_back(op);
    }
    // Set up first, mostly (as CreateDebris: started, then set up).
    for (int i = count; i-- > 0;) {
        if (P(0.85)) {
            S_DeOp setup;
            setup.kind = P(0.8) ? OP_SETUP : OP_SETUP_WHEEL;
            setup.de = i;
            setup.a = I(0, 1000);
            setup.b = I(0, 1000);
            setup.c = I(0, 1000);
            c.ops.insert(c.ops.begin(), setup);
        }
        if (P(0.9)) {
            S_DeOp start;
            start.kind = OP_START;
            start.de = i;
            start.c = I(0, 3);
            c.ops.insert(c.ops.begin(), start);
        }
    }
    return c;
}

using T_DeInt = void(TC *)(void *, int);
using T_DeVoid = void(TC *)(void *, void *);
std::string RunDeOp(const S_DeOp &op, int index)
{
    const bool o = g_side != 0;
    const int li = op.de < g_deCount ? op.de : 0;
    uint8_t *b = g_de[g_side][li];
    C_Debris *p = PortDe(li);
    static const float rands[] = {0.0f, 0.5f, 0.99999994f, 1.0f, 0.25f, 0.123f};
    switch (op.kind) {
    case OP_SET_FRAME: {
        uint8_t *frame = (op.a % 4) == 3 ? nullptr : g_deFrame[g_side][(li + op.a % 2) % g_deCount];
        const bool r = o ? OriginalAt<bool(TC *)(void *, void *)>(O_DE_SET_FRAME)(b, frame) : p->SetFrame(AsFrame(frame));
        return F("SetFrame %d %s -> %d", li, NameOf(Ptr(frame)).c_str(), int(r));
    }
    case OP_START:
    case OP_STOP:
    case OP_RESTART: {
        const bool server = op.c & 1;
        const uint32_t at = op.kind == OP_START ? O_DE_START : op.kind == OP_STOP ? O_DE_STOP : O_DE_RESTART;
        if (o)
            OriginalAt<T_DeInt>(at)(b, server);
        else if (op.kind == OP_START)
            p->StartMission(server);
        else if (op.kind == OP_STOP)
            p->StopMission(server);
        else
            p->RestartMission(server);
        return F("%s %d %d", OP_KIND_NAMES[op.kind], li, int(server));
    }
    case OP_SETUP: {
        g_rand[g_side].clear();
        g_rand[g_side].push_back(rands[op.a % 6]);
        S_RigidBodyParams q;
        q.unknown00 = {0.0f, 1.0f, 0.0f, 0.0f};
        q.unknown10 = {float(op.b % 7), 10.0f, -float(op.c % 5), 1.0f};
        q.velocity = {float(op.b % 11) - 5.0f, float(op.c % 3), 0.25f * float(op.a % 9), 0.0f};
        q.weight = 2.0f + float(op.c % 50);
        q.friction = 0.1f * float(op.b % 10);
        q.callback = reinterpret_cast<T_RigidBodyCallback>(op.a % 3 ? nullptr : g_deFrame[g_side][0]);
        q.context = op.b % 3 ? nullptr : g_de[g_side][li];
        q.moveCollision = op.c & 1;
        q.unknown41 = (op.c >> 1) & 1;
        const bool fadeOut = (op.d % 4) != 0;
        if (o)
            OriginalAt<void(TC *)(void *, const void *, int)>(O_DE_SETUP)(b, &q, fadeOut ? 1 : 0);
        else
            p->Setup(q, fadeOut);
        return F("Setup %d %s %d", li, Fl(rands[op.a % 6]).c_str(), int(fadeOut));
    }
    case OP_SETUP_WHEEL: {
        g_rand[g_side].clear();
        g_rand[g_side].push_back(rands[op.a % 6]);
        S_WheelDebrisParams q;
        q.velocity = {float(op.b % 11) - 5.0f, float(op.c % 3), 0.5f * float(op.a % 7), 0.0f};
        q.radius = 0.3f + 0.01f * float(op.b % 20);
        q.width = 0.2f;
        q.weight = 15.0f + float(op.c % 10);
        q.unknown1C = 0.8f;
        q.unknown20 = 0.05f * float(op.a % 4);
        q.callback = nullptr;
        q.moveCollision = op.c & 1;
        if (o)
            OriginalAt<T_DeVoid>(O_DE_SETUP_WHEEL)(b, &q);
        else
            p->SetupWheel(q);
        return F("SetupWheel %d %s", li, Fl(rands[op.a % 6]).c_str());
    }
    case OP_UPDATE: {
        static const int times[] = {0, 16, 33, 100, 1000, 5000, 20000, 30000, 39500, 499, 500, 501, -1, -40000, 0x7FFFFFFF};
        // (Now and then to the life's last 600 ms, where the fade starts: the life read on the side's own actor.)
        const int life = o ? At<int>(b, 0x690) : p->m_lifeTime;
        const int k = op.a % 5;
        const int t = k == 0 ? times[op.b % 15] : k == 1 ? op.b * 37 : k == 2 ? op.c : k == 3 ? 9000 + op.d * 11
                    : life - op.b % 600;
        if (o)
            OriginalAt<T_DeInt>(O_DE_UPDATE)(b, t);
        else
            p->Update(t);
        return F("Update %d %d", li, t);
    }
    default: {
        const int k = op.a % 9;
        void *arg = reinterpret_cast<void *>(uintptr_t(0x1000 + op.b));
        int r;
        if (o) {
            r = OriginalAt<int(TC *)(void *, void *)>(O_DE_EMPTY[k])(b, arg);
            if (k == 0 || k == 1 || k == 3 || k == 4)
                r &= 0xFF;
            else if (k != 8)
                r = 0;
        } else {
            switch (k) {
            case 0: r = p->WriteProperties(*static_cast<C_chunk *>(arg)); break;
            case 1: r = p->ReadProperties(*static_cast<C_chunk *>(arg)); break;
            case 2: p->CopyFrom(static_cast<C_Actor *>(arg)); r = 0; break;
            case 3: r = p->SaveGame(*static_cast<C_chunk *>(arg)); break;
            case 4: r = p->LoadGame(*static_cast<C_chunk *>(arg)); break;
            case 5: p->OnMessage(static_cast<C_BitStream *>(arg)); r = 0; break;
            case 6: p->Unknown20(static_cast<C_BitStream *>(arg)); r = 0; break;
            case 7: p->Tick(op.b); r = 0; break;
            default: r = p->GetMaterialId(static_cast<I3D_frame *>(arg)); break;
            }
        }
        (void)index;
        return F("%s %d -> %d", EMPTY_NAMES[k], li, r);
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
            std::printf("de_diff: HANG in %s (%s) at %08lx (base %p), stack:", g_current.c_str(), g_case, ctx.Eip,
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
int g_deShow;
void RunDeCase(const S_DeCase &c)
{
    g_caseStart = GetTickCount();
    ++g_deCases;
    g_holdFrees = true;
    g_current = F("case %d", g_deCases);
    const uint32_t worldSeed = U32(), fakeBase = U32(), randSeed = U32();
    g_deCount = int(c.places.size());
    S_Result r;
    for (int side = 1; side >= 0; --side) {
        g_side = side;
        FreeWorld(side);
        g_rand[side].clear();
        BuildWorld(side, worldSeed);
        uint8_t *sector = *reinterpret_cast<uint8_t **>(W().scene + 0x1F8);
        for (int i = 0; i < g_deCount; ++i) {
            const S_DePlace &l = c.places[size_t(i)];
            uint8_t *frame = Child(sector, FRAME_MODEL, F("debris%d", i), nullptr);
            AsFrame(frame)->m_localMatrix.m[3][0] = l.x;
            AsFrame(frame)->m_localMatrix.m[3][1] = l.y;
            AsFrame(frame)->m_localMatrix.m[3][2] = l.z;
            g_deFrame[side][i] = frame;
        }
        SetRole(c.role);
        g_fakeBase = fakeBase;
        g_fakeCount = 0;
        g_nextHandle = 1;
        std::srand(randSeed);
        g_log[side].clear();
        std::vector<std::string> &out = side ? r.orig : r.port;
        g_case = SIDE_NAMES[side];
        for (int i = 0; i < g_deCount; ++i) {
            uint8_t *b;
            if (side) {
                b = Block(DEBRIS_BYTES + 16);
                OriginalAt<T_Void>(O_DE_CTOR)(b);
                Mut<uint8_t *>(b, O_ACTOR_FRAME) = g_deFrame[1][i];
            } else {
                b = Block(sizeof(C_Debris) + 16);
                new (b) C_Debris();
                reinterpret_cast<C_Debris *>(b)->m_frame = AsFrame(g_deFrame[0][i]);
            }
            g_de[side][i] = b;
            Name(b, F("debris %d", i));
            // (The port's body by its address: g++ may lay the actor out otherwise.)
            Name(side ? b + 0x90 : reinterpret_cast<uint8_t *>(&reinterpret_cast<C_Debris *>(b)->m_body), F("body %d", i));
            const S_DePlace &l = c.places[size_t(i)];
            if (side)
                Mut<S_vector4>(b, O_ACTOR_POSITION) = {l.x, l.y, l.z, 1.0f};
            else
                reinterpret_cast<C_Debris *>(b)->m_position = {l.x, l.y, l.z, 1.0f};
        }
        for (const std::string &s : g_log[side])
            out.push_back("call " + s);
        g_log[side].clear();
        for (const std::string &s : DesState())
            out.push_back(s);
        static const int trace = std::getenv("HD2_DE_TRACE") ? std::atoi(std::getenv("HD2_DE_TRACE")) : -1;
        for (size_t i = 0; i < c.ops.size(); ++i) {
            ++g_opCounts[c.ops[i].kind];
            if (trace == g_deCases)
                std::printf("trace %s op %d kind %s a %d b %d c %d d %d\n", SIDE_NAMES[side], int(i), OP_KIND_NAMES[c.ops[i].kind],
                            c.ops[i].a, c.ops[i].b, c.ops[i].c, c.ops[i].d);
            out.push_back(RunDeOp(c.ops[i], int(i)));
            for (const std::string &s : g_log[side])
                out.push_back("  call " + s);
            g_log[side].clear();
            for (const std::string &s : DesState())
                out.push_back("  " + s);
        }
        // The end: stopped and destroyed.
        for (int i = 0; i < g_deCount; ++i) {
            uint8_t *b = g_de[side][i];
            if (side) {
                OriginalAt<T_DeInt>(O_DE_STOP)(b, 1);
                OriginalAt<T_Void>(O_DE_DTOR)(b);
            } else {
                PortDe(i)->StopMission(true);
                PortDe(i)->~C_Debris();
            }
        }
        for (const std::string &s : g_log[side])
            out.push_back("end call " + s);
        g_log[side].clear();
        if (side) {
            void *made = OriginalAt<void *(TC *)(void *)>(O_DE_CREATE)(OriginalAt<void *>(O_DE_CREATOR));
            Name(made, "created debris");
            out.push_back(F("created type %d", At<int>(made, 0x18)));
            OriginalAt<void(TC *)(void *, void *)>(O_DE_DESTROY)(OriginalAt<void *>(O_DE_CREATOR), made);
            out.push_back("creator name Debris");       // (the original's GetName 0x005fda80: a constant)
        } else {
            C_ActorCreator *creator = g_actorCreators[ACTOR_DEBRIS];
            C_Actor *made = creator->Create();
            Name(made, "created debris");
            out.push_back(F("created type %d", int(made->GetType())));
            creator->Destroy(made);
            out.push_back(F("creator name %s", creator->GetName()));
        }
        for (const std::string &s : g_log[side])
            out.push_back("call " + s);
        g_log[side].clear();
        g_case = "";
        for (int i = 0; i < MAX_DEBRIS; ++i)
            g_de[side][i] = nullptr;
    }
    static const int only = std::getenv("HD2_DE_ONLY") ? std::atoi(std::getenv("HD2_DE_ONLY")) : 0;
    if (g_deShow && (!only || only == g_deCases)) {
        std::printf("%s\n", g_current.c_str());
        for (const std::string &s : r.port)
            std::printf("  %s\n", s.c_str());
        if (g_deShow == 2)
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

void SetUpDe()
{
    SetUpCmd();
    // The calls through vtables the test adds: the effects' fades.
    g_virtuals.push_back({"C_GEffectsModule::ClearModelTransparency", 0x60, PortSlot(&C_GEffectsModule::ClearModelTransparency), "p", 'b'});
    g_virtuals.push_back({"C_GEffectsModule::FadeOutModel", 0x64, PortSlot(&C_GEffectsModule::FadeOutModel), "pib", 'v'});
    SetUpDeAnswers();
    // The rigid body's vtable on the original's side: its virtual calls' slots.
    std::vector<std::pair<int, uint32_t>> bodySlots;
    for (int i = 0; i < NCALLS; ++i)
        if (CALLS[i].vt >= 0 && std::strncmp(CALLS[i].name, "C_RigidBody::", 13) == 0)
            bodySlots.push_back({CALLS[i].vt, uint32_t(i)});
    g_bodyVtable = GameVtable("C_RigidBody", bodySlots);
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
    std::puts("de_diff: main");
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
        std::printf("de_diff: no original executable (HD2_ORIGINAL_EXE): nothing to compare with\n");
        return 1;
    }
    _controlfp(0x00020000u, 0x00030000u);                       // _PC_24, _MCW_PC: the game's precision
    if (const char *s = std::getenv("HD2_DE_SEED"))
        g_seed = uint32_t(std::strtoul(s, nullptr, 10)) | 1;
    if (const char *s = std::getenv("HD2_DE_SHOW"))
        g_deShow = std::atoi(s) ? std::atoi(s) : 1;
    int cases = std::getenv("HD2_DE_QUICK") ? 300 : 1500;
    if (const char *s = std::getenv("HD2_DE_CASES"))
        cases = std::atoi(s);
    new (&reinterpret_cast<C_game *>(g_portGameBuf)->m_missionName) C_str();
    SetUp();
    SetUpDe();
    SetMission("AFRICA1");
    DuplicateHandle(GetCurrentProcess(), GetCurrentThread(), GetCurrentProcess(), &g_mainThread, 0, FALSE, DUPLICATE_SAME_ACCESS);
    CreateThread(nullptr, 0, Watchdog, nullptr, 0, nullptr);
    for (int n = 0; n < cases; ++n)
        RunDeCase(RandomDeCase());
    std::string ops;
    for (int i = 0; i < OP_KINDS; ++i)
        ops += F("%s%s %d", i ? ", " : "", OP_KIND_NAMES[i], g_opCounts[i]);
    std::printf("de_diff: %d cases (%s), %d calls logged, %d skipped (overruns), %d checks, %d failures\n", g_deCases,
                ops.c_str(), g_calls[0], g_overruns, checks, failures);
    return failures != 0;
}
