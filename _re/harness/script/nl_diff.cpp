// Null actor part 1: the actors that do nothing (game/null_actor.cpp, the original's 0x005e2a10..0x005e2c00) against
// the original executable's. cmd_diff.cpp's world, fakes and call logger are included (CMD_DIFF_NO_MAIN); the null
// actors' calls go through nl_calls.s / nl_calls.inc (gen_cmd_calls.py nl): the base actor's (Activate, Deactivate,
// CopyFrom, SaveGame, LoadGame, SetFrame) are logged on both sides; the base's SetFrame is answered by setting the
// actor's frame.
//
// Each case builds the same world on each side (cmd_diff's) and one or two null actors on models in the primary
// sector, makes them on each side (the original's by its constructor 0x005e2b10 in a block of 0x90, the port's by its
// own) and runs the same random sequence of operations: SetFrame, the mission's start, stop and restart (each
// argument), CopyFrom (the other, itself, none), the properties written and read, the saved game written and loaded,
// the creator. After each operation the answer, every actor's fields (its type, its frame) and every call made into the
// game and the engine are compared.
// MinGW; build_nl.bat; runs nl_diff.exe ("nl_diff: N checks, 0 failures"). Env: HD2_NL_CASES (default 1,500;
// HD2_NL_QUICK: 300), HD2_NL_SEED, HD2_NL_SHOW (1: the port's lines; 2: both), HD2_NL_ONLY (the case shown),
// HD2_NL_TRACE (a case's operations as they start).
#define HARNESS_NAME "nl_diff"
#define CMD_CALLS_INC "nl_calls.inc"
#define CMD_DIFF_NO_MAIN
#include "cmd_diff.cpp"

#include <deque>
#include <functional>

#define private public
#define protected public
#include "common/chunk.h"
#include "game/null_actor.h"
#undef protected
#undef private

// ---- the port's side of what the actors call and the test provides ----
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
// The actors' creators (the null actors' registers itself before main: a table of the test's).
static C_ActorCreator *g_creatorTable[ACTOR_TYPE_COUNT];
C_ActorCreator **g_actorCreators = g_creatorTable;
// The base's virtuals the actor's vtable holds but the test never reaches.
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

// ---- the null actors ----
constexpr int MAX_ACTORS = 2;
constexpr uint32_t ACTOR_BYTES = 0x90;
uint8_t *g_nl[2][MAX_ACTORS];
uint8_t *g_nlFrame[2][MAX_ACTORS];
int g_nlCount;
C_NullActor *PortNl(int i) { return reinterpret_cast<C_NullActor *>(g_nl[0][i]); }
constexpr uint32_t O_NL_CTOR = 0x005e2b10, O_NL_DTOR = 0x005e2b50, O_NL_SET_FRAME = 0x005e2b60, O_NL_COPY = 0x005e2b70,
                   O_NL_START = 0x005e2b90, O_NL_STOP = 0x005e2ba0, O_NL_RESTART = 0x005e2ad0, O_NL_WRITE = 0x005e2bb0,
                   O_NL_READ = 0x005e2bc0, O_NL_SAVE = 0x005e2af0, O_NL_LOAD = 0x005e2b00;
constexpr uint32_t O_NL_CREATOR = 0x008ac9c0, O_NL_CREATE = 0x005e2a40, O_NL_DESTROY = 0x005e2ab0;
// The original's actor fields the test sets or compares: its type, its frame, its position.
constexpr uint32_t O_ACTOR_TYPE = 0x18, O_ACTOR_FRAME = 0x20, O_ACTOR_POSITION = 0x30;

void SetUpNlAnswers()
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
}

// ---- the compared state ----
std::vector<std::string> NlsState()
{
    std::vector<std::string> out;
    for (int i = 0; i < g_nlCount; ++i) {
        const uint8_t *b = g_nl[g_side][i];
        const C_NullActor *p = PortNl(i);
        const bool o = g_side != 0;
        out.push_back(F("nl%d type %d frame %s", i, o ? At<int>(b, O_ACTOR_TYPE) : int(p->GetType()),
                        NameOf(o ? At<uint32_t>(b, O_ACTOR_FRAME) : Ptr(p->m_frame)).c_str()));
    }
    return out;
}

// ---- one case ----
enum { OP_SET_FRAME, OP_START, OP_STOP, OP_RESTART, OP_COPY, OP_WRITE, OP_READ, OP_SAVE, OP_LOAD, OP_KINDS };
const char *const OP_KIND_NAMES[] = {"SetFrame", "Start", "Stop", "Restart", "CopyFrom", "WriteProperties",
                                     "ReadProperties", "SaveGame", "LoadGame"};
struct S_NlOp {
    int kind = 0;
    int nl = 0;
    int a = 0, b = 0;
};
struct S_NlCase {
    int count = 1;
    std::vector<S_NlOp> ops;
    uint32_t role = GAME_ROLE_LOCAL;
};
int g_nlCases, g_opCounts[OP_KINDS];
S_NlCase RandomNlCase()
{
    S_NlCase c;
    c.count = P(0.6) ? 1 : 2;
    static const uint32_t roles[] = {GAME_ROLE_LOCAL, GAME_ROLE_SERVER, GAME_ROLE_CLIENT, GAME_ROLE_SERVER | GAME_ROLE_CLIENT};
    c.role = roles[I(0, 3)];
    const int n = I(2, 20);
    for (int i = 0; i < n; ++i) {
        S_NlOp op;
        op.kind = I(0, OP_KINDS - 1);
        op.nl = I(0, c.count - 1);
        op.a = I(0, 1000);
        op.b = I(0, 1000);
        c.ops.push_back(op);
    }
    return c;
}

using T_NlInt = void(TC *)(void *, int);
using T_NlVoid = void(TC *)(void *, void *);
using T_NlChunk = bool(TC *)(void *, void *);
std::string RunNlOp(const S_NlOp &op)
{
    const bool o = g_side != 0;
    const int li = op.nl < g_nlCount ? op.nl : 0;
    uint8_t *b = g_nl[g_side][li];
    C_NullActor *p = PortNl(li);
    switch (op.kind) {
    case OP_SET_FRAME: {
        uint8_t *frame = (op.a % 4) == 3 ? nullptr : g_nlFrame[g_side][(li + op.a % 2) % g_nlCount];
        const bool r = o ? OriginalAt<bool(TC *)(void *, void *)>(O_NL_SET_FRAME)(b, frame) : p->SetFrame(AsFrame(frame));
        return F("SetFrame %d %s -> %d", li, NameOf(Ptr(frame)).c_str(), int(r));
    }
    case OP_START:
    case OP_STOP:
    case OP_RESTART: {
        const bool server = op.a & 1;
        const uint32_t at = op.kind == OP_START ? O_NL_START : op.kind == OP_STOP ? O_NL_STOP : O_NL_RESTART;
        if (o)
            OriginalAt<T_NlInt>(at)(b, server);
        else if (op.kind == OP_START)
            p->StartMission(server);
        else if (op.kind == OP_STOP)
            p->StopMission(server);
        else
            p->RestartMission(server);
        return F("%s %d %d", OP_KIND_NAMES[op.kind], li, int(server));
    }
    case OP_COPY: {
        const int k = op.a % 3;
        uint8_t *src = k == 0 ? nullptr : g_nl[g_side][(li + k) % g_nlCount];
        if (o)
            OriginalAt<T_NlVoid>(O_NL_COPY)(b, src);
        else
            p->CopyFrom(reinterpret_cast<C_Actor *>(src));
        return F("CopyFrom %d %s", li, NameOf(Ptr(src)).c_str());
    }
    default: {
        // (The chunk is the test's block: the base's calls are logged, the null actor's own touch none.)
        uint8_t *chunk = Block(0x40);
        Name(chunk, "chunk");
        const uint32_t at = op.kind == OP_WRITE ? O_NL_WRITE : op.kind == OP_READ ? O_NL_READ : op.kind == OP_SAVE ? O_NL_SAVE
                          : O_NL_LOAD;
        bool r;
        if (o)
            r = OriginalAt<T_NlChunk>(at)(b, chunk);
        else {
            C_chunk &c = *reinterpret_cast<C_chunk *>(chunk);
            r = op.kind == OP_WRITE ? p->WriteProperties(c) : op.kind == OP_READ ? p->ReadProperties(c)
              : op.kind == OP_SAVE ? p->SaveGame(c) : p->LoadGame(c);
        }
        return F("%s %d -> %d", OP_KIND_NAMES[op.kind], li, int(r));
    }
    }
}

int g_nlShow;
void RunNlCase(const S_NlCase &c)
{
    ++g_nlCases;
    g_holdFrees = true;
    g_current = F("case %d", g_nlCases);
    const uint32_t worldSeed = U32(), fakeBase = U32(), randSeed = U32();
    g_nlCount = c.count;
    S_Result r;
    for (int side = 1; side >= 0; --side) {
        g_side = side;
        FreeWorld(side);
        BuildWorld(side, worldSeed);
        uint8_t *sector = *reinterpret_cast<uint8_t **>(W().scene + 0x1F8);
        for (int i = 0; i < g_nlCount; ++i)
            g_nlFrame[side][i] = Child(sector, FRAME_DUMMY, F("null%d", i), nullptr);
        SetRole(c.role);
        g_fakeBase = fakeBase;
        g_fakeCount = 0;
        g_nextHandle = 1;
        std::srand(randSeed);
        g_log[side].clear();
        std::vector<std::string> &out = side ? r.orig : r.port;
        g_case = SIDE_NAMES[side];
        for (int i = 0; i < g_nlCount; ++i) {
            uint8_t *b;
            if (side) {
                b = Block(ACTOR_BYTES + 16);
                OriginalAt<T_Void>(O_NL_CTOR)(b);
                Mut<uint8_t *>(b, O_ACTOR_FRAME) = g_nlFrame[1][i];
                Mut<S_vector4>(b, O_ACTOR_POSITION) = {float(i), 0.0f, 1.0f, 1.0f};
            } else {
                b = Block(sizeof(C_NullActor) + 16);
                new (b) C_NullActor();
                reinterpret_cast<C_NullActor *>(b)->m_frame = AsFrame(g_nlFrame[0][i]);
                reinterpret_cast<C_NullActor *>(b)->m_position = {float(i), 0.0f, 1.0f, 1.0f};
            }
            g_nl[side][i] = b;
            Name(b, F("null actor %d", i));
        }
        for (const std::string &s : g_log[side])
            out.push_back("call " + s);
        g_log[side].clear();
        for (const std::string &s : NlsState())
            out.push_back(s);
        static const int trace = std::getenv("HD2_NL_TRACE") ? std::atoi(std::getenv("HD2_NL_TRACE")) : -1;
        for (size_t i = 0; i < c.ops.size(); ++i) {
            ++g_opCounts[c.ops[i].kind];
            if (trace == g_nlCases)
                std::printf("trace %s op %d kind %s a %d b %d\n", SIDE_NAMES[side], int(i), OP_KIND_NAMES[c.ops[i].kind],
                            c.ops[i].a, c.ops[i].b);
            out.push_back(RunNlOp(c.ops[i]));
            for (const std::string &s : g_log[side])
                out.push_back("  call " + s);
            g_log[side].clear();
            for (const std::string &s : NlsState())
                out.push_back("  " + s);
        }
        // The end: destroyed.
        for (int i = 0; i < g_nlCount; ++i) {
            if (side)
                OriginalAt<T_Void>(O_NL_DTOR)(g_nl[side][i]);
            else
                PortNl(i)->~C_NullActor();
        }
        for (const std::string &s : g_log[side])
            out.push_back("end call " + s);
        g_log[side].clear();
        if (side) {
            void *made = OriginalAt<void *(TC *)(void *)>(O_NL_CREATE)(OriginalAt<void *>(O_NL_CREATOR));
            Name(made, "created actor");
            out.push_back(F("created type %d", At<int>(made, O_ACTOR_TYPE)));
            OriginalAt<void(TC *)(void *, void *)>(O_NL_DESTROY)(OriginalAt<void *>(O_NL_CREATOR), made);
            OriginalAt<void(TC *)(void *, void *)>(O_NL_DESTROY)(OriginalAt<void *>(O_NL_CREATOR), nullptr);
            out.push_back("creator name NullActor");    // (the original's GetName 0x005e2aa0: a constant)
        } else {
            C_ActorCreator *creator = g_actorCreators[ACTOR_NULL];
            C_Actor *made = creator->Create();
            Name(made, "created actor");
            out.push_back(F("created type %d", int(made->GetType())));
            creator->Destroy(made);
            creator->Destroy(nullptr);
            out.push_back(F("creator name %s", creator->GetName()));
        }
        for (const std::string &s : g_log[side])
            out.push_back("call " + s);
        g_log[side].clear();
        g_case = "";
        for (int i = 0; i < MAX_ACTORS; ++i)
            g_nl[side][i] = nullptr;
    }
    static const int only = std::getenv("HD2_NL_ONLY") ? std::atoi(std::getenv("HD2_NL_ONLY")) : 0;
    if (g_nlShow && (!only || only == g_nlCases)) {
        std::printf("%s\n", g_current.c_str());
        for (const std::string &s : r.port)
            std::printf("  %s\n", s.c_str());
        if (g_nlShow == 2)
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

void SetUpNl()
{
    SetUpCmd();
    SetUpNlAnswers();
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
    std::puts("nl_diff: main");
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
        std::printf("nl_diff: no original executable (HD2_ORIGINAL_EXE): nothing to compare with\n");
        return 1;
    }
    _controlfp(0x00020000u, 0x00030000u);                       // _PC_24, _MCW_PC: the game's precision
    if (const char *s = std::getenv("HD2_NL_SEED"))
        g_seed = uint32_t(std::strtoul(s, nullptr, 10)) | 1;
    if (const char *s = std::getenv("HD2_NL_SHOW"))
        g_nlShow = std::atoi(s) ? std::atoi(s) : 1;
    int cases = std::getenv("HD2_NL_QUICK") ? 300 : 1500;
    if (const char *s = std::getenv("HD2_NL_CASES"))
        cases = std::atoi(s);
    new (&reinterpret_cast<C_game *>(g_portGameBuf)->m_missionName) C_str();
    SetUp();
    SetUpNl();
    SetMission("AFRICA1");
    for (int n = 0; n < cases; ++n)
        RunNlCase(RandomNlCase());
    std::string ops;
    for (int i = 0; i < OP_KINDS; ++i)
        ops += F("%s%s %d", i ? ", " : "", OP_KIND_NAMES[i], g_opCounts[i]);
    std::printf("nl_diff: %d cases (%s), %d calls logged, %d skipped (overruns), %d checks, %d failures\n", g_nlCases,
                ops.c_str(), g_calls[0], g_overruns, checks, failures);
    return failures != 0;
}
