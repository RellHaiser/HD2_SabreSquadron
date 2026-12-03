// Wire cut part 1: the breakable fences (game/wire_cut.cpp, the original's 0x005e2070..0x005e2a10) against the
// original executable's. cmd_diff.cpp's world, fakes and call logger are included (CMD_DIFF_NO_MAIN); the fences' calls
// go through wc_calls.s / wc_calls.inc (gen_cmd_calls.py wc). The game's texts are real on both sides
// (game/game_texts.cpp; the original's g_texts 0x008c1368 constructed here), filled alike; the frames' material is the
// original's GetFrameMaterialId on both sides; a script's OnUse is logged on both sides (as in dr_diff); the fence's
// physics door is a fake object per side, every vtable slot its logged Hit (one virtual call; g++'s slots differ);
// the walking points are the world's (their types compared).
//
// Each case builds the same world on each side (cmd_diff's) and one or two fences on models in the primary sector (the
// frame's data with a script, without one, or none; a part with a "matid", 0, or none), makes them on each side (the
// original's by its constructor 0x005e2130 in a block of 0xB0, the port's by its own) and runs the same random sequence
// of operations in the case's role: CopyFrom, the mission's start (the points found or not), stop and restart, Cut
// (every direction, a null one, a tiny one; the broken part hidden or not; the door breaking or not), IsCut, the
// clients' messages, the network state written and read, the material of a part, the saved game's calls (the file
// just written, made ones: another direction, none, a null one, cut short, foreign, an unknown chunk), the creator.
// After each operation the answer, every fence's fields (its name, its points, its cut), the walking points' types and
// every call made into the game and the engine are compared; the saves' bytes too.
// MinGW; build_wc.bat; runs wc_diff.exe ("wc_diff: N checks, 0 failures"). Env: HD2_WC_CASES (default 1,500;
// HD2_WC_QUICK: 300), HD2_WC_SEED, HD2_WC_SHOW (1: the port's lines; 2: both), HD2_WC_ONLY (the case shown),
// HD2_WC_TRACE (a case's operations as they start).
#define HARNESS_NAME "wc_diff"
#define CMD_CALLS_INC "wc_calls.inc"
#define CMD_DIFF_NO_MAIN
#include "cmd_diff.cpp"

#include <deque>
#include <functional>

#define private public
#define protected public
#include "common/chunk.h"
#include "game/game_texts.h"
#include "game/wire_cut.h"
#include "script/script.h"
#undef protected
#undef private

// ---- the port's side of what the fences call and the test provides ----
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
// The actors' creators (the fences' registers itself before main: a table of the test's).
static C_ActorCreator *g_creatorTable[ACTOR_TYPE_COUNT];
C_ActorCreator **g_actorCreators = g_creatorTable;
// The base's virtuals the fence's vtable holds but the test never reaches.
void C_Actor::Init() {}
void C_Actor::Done() {}
int C_Actor::GetSeatAmmoCount(int) { return 0; }
void C_Actor::GetBoxCorners(S_vector4 *) {}
// (game_texts.cpp's message box for a UTF-16 file: never reached here.)
int ShowMessage(const char *, const char *, unsigned int) { return 0; }
// A frame's "matid" (the original's own function on both sides: not logged).
int GetFrameMaterialId(const I3D_frame *frame) { return OriginalAt<int(__stdcall *)(const I3D_frame *)>(0x00611090)(frame); }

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
// The fence's door: Hit logged with its direction, broken (true) mostly.
bool OT F_DoorHit(void *self, int kind, const S_vector *dir, void *extra)
{
    const bool r = NextFake() % 5 != 0;
    g_log[g_side].push_back(F("C_PhysDoor::Hit(%s, %d, %s, %s) -> %d", NameOf(reinterpret_cast<uint32_t>(self)).c_str(), kind,
                              dir ? VectorText(reinterpret_cast<uint32_t>(dir), 3).c_str() : "null",
                              NameOf(reinterpret_cast<uint32_t>(extra)).c_str(), int(r)));
    return r;
}
void *g_doorVtable[32];

uint32_t Ptr(const void *p) { return reinterpret_cast<uint32_t>(p); }
template <class T> T &Mut(void *p, uint32_t off) { return *reinterpret_cast<T *>(static_cast<uint8_t *>(p) + off); }
std::deque<std::string> g_props[2];
const char *Text(const std::string &s)
{
    g_props[g_side].push_back(s);
    return g_props[g_side].back().c_str();
}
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

// ---- the fences ----
constexpr int MAX_FENCES = 2;
constexpr uint32_t FENCE_BYTES = 0xB0;
constexpr int POINTS_SHOWN = CHECKPOINT_NAME_COUNT;      // the walking points whose types are compared
uint8_t *g_wc[2][MAX_FENCES];
uint8_t *g_wcFrame[2][MAX_FENCES];
uint8_t *g_wcPart[2][MAX_FENCES];
uint8_t *g_wcDoor[2][MAX_FENCES];
int g_wcCount;
C_WireCut *PortWc(int i) { return reinterpret_cast<C_WireCut *>(g_wc[0][i]); }
constexpr uint32_t O_WC_CTOR = 0x005e2130, O_WC_DTOR = 0x005e2240, O_WC_COPY = 0x005e2200, O_WC_RESTART = 0x005e2210,
                   O_WC_START = 0x005e2260, O_WC_STOP = 0x005e23e0, O_WC_IS_CUT = 0x005e24c0, O_WC_CUT = 0x005e2510,
                   O_WC_MESSAGE = 0x005e25f0, O_WC_SAVE = 0x005e2630, O_WC_LOAD = 0x005e2730, O_WC_MATERIAL = 0x005e2910,
                   O_WC_WRITE_STATE = 0x005e2930, O_WC_READ_STATE = 0x005e29a0;
constexpr uint32_t O_WC_CREATOR = 0x008ac9bc, O_WC_CREATE = 0x005e20a0, O_WC_DESTROY = 0x005e2110;
constexpr uint32_t O_TEXTS = 0x008c1368, O_TEXTS_CTOR = 0x006e4f80, O_TEXTS_CLEAR = 0x006e5050, O_TEXTS_ADD = 0x006e5430;
// The original's actor fields the test sets: its frame, its position; its name (a C_str: the text at its rep + 8).
constexpr uint32_t O_ACTOR_FRAME = 0x20, O_ACTOR_POSITION = 0x30, O_ACTOR_NAME = 0x80;

// The messages' words (ReadBits answers them in turn on each side); the directions read, by turns.
std::deque<uint32_t> g_bits[2];
const float DIRS[][3] = {{1.0f, 0.0f, 0.0f}, {0.0f, 0.0f, -1.0f}, {0.6f, 0.0f, 0.8f}, {0.0f, 0.0f, 0.0f},
                         {1e-9f, 0.0f, 0.0f}, {-0.28f, 0.5f, 0.96f}, {0.0f, 1e-8f, 0.0f}, {-0.8f, 0.0f, -0.6f}};
constexpr int DIR_COUNT = 8;

void SetUpWcAnswers()
{
    // (The original's constructor calls the base's: the port's is not logged.)
    g_extraQuiet.insert("C_Actor::C_Actor");
    // The walking points: the nearest one (one of the first four, or none).
    g_answers["C_CheckpointNetwork::FindNearestPoint"] = [](const std::vector<uint32_t> &) {
        return NextFake() % 5 ? NextFake() % 4 : uint32_t(CHECKPOINT_NONE);
    };
    g_answers["C_CheckpointNetwork::JoinPoints"] = [](const std::vector<uint32_t> &) { return NextFake() % 3 != 0 ? 1u : 0u; };
    // The messages: the world's bit stream; their words in turn; a direction read: one of the test's, by turns.
    g_answers["CreateTempActorMessage"] = [](const std::vector<uint32_t> &) { return Ptr(W().bitstream); };
    g_answers["C_BitStream::ReadBits"] = [](const std::vector<uint32_t> &) {
        if (g_bits[g_side].empty())
            return 0u;
        const uint32_t w = g_bits[g_side].front();
        g_bits[g_side].pop_front();
        return w;
    };
    g_answers["C_NetMessage::ReadDirection"] = [](const std::vector<uint32_t> &a) {
        const float *d = DIRS[NextFake() % DIR_COUNT];
        std::memcpy(reinterpret_cast<void *>(a[1]), d, 12);
        return 0u;
    };
}

// ---- the compared state ----
// (A null rep: the empty name, as the port's.)
std::string RepText(uint32_t rep) { return rep ? std::string(reinterpret_cast<const char *>(rep + 8)) : std::string(); }
std::vector<std::string> WcState(int i)
{
    std::vector<std::string> out;
    const uint8_t *b = g_wc[g_side][i];
    const C_WireCut *p = PortWc(i);
    const bool o = g_side != 0;
    out.push_back(F("wc%d door %s points %d %d cut ", i, NameOf(o ? At<uint32_t>(b, 0x90) : Ptr(p->m_door)).c_str(),
                    o ? int(At<uint16_t>(b, 0x94)) : int(p->m_points[0]), o ? int(At<uint16_t>(b, 0x96)) : int(p->m_points[1])) +
                  VectorText(o ? Ptr(b + 0xA0) : Ptr(&p->m_cutDir), 3) +
                  F(" name '%s' frame %s", o ? RepText(At<uint32_t>(b, O_ACTOR_NAME)).c_str() : p->m_name.c_str(),
                    NameOf(o ? At<uint32_t>(b, O_ACTOR_FRAME) : Ptr(p->m_frame)).c_str()));
    return out;
}
std::vector<std::string> WcsState()
{
    std::vector<std::string> out;
    for (int i = 0; i < g_wcCount; ++i)
        for (const std::string &s : WcState(i))
            out.push_back(s);
    std::string types = "point types";
    for (int k = 0; k < POINTS_SHOWN; ++k)
        types += F(" %d", int(W().points[0][0x24 * k + 0x16]));
    out.push_back(types);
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
};
enum { OP_COPY, OP_START, OP_STOP, OP_RESTART, OP_CUT, OP_IS_CUT, OP_MESSAGE, OP_NET_STATE, OP_MATERIAL, OP_SAVE_LOAD,
       OP_KINDS };
const char *const OP_KIND_NAMES[] = {"CopyFrom", "Start", "Stop", "Restart", "Cut", "IsCut", "Message", "NetState", "Material",
                                     "SaveLoad"};
struct S_WcOp {
    int kind = 0;
    int wc = 0;
    int a = 0, b = 0, c = 0, d = 0;
};
struct S_WcFence {
    float x = 0.0f, y = 0.0f, z = 0.0f;
    int data = 0;                                       // 0: a script, 1: data without one, 2: none
    int partMatid = 0;                                  // the part's: "matid 9", none, "matid 0"
};
struct S_WcCase {
    std::vector<S_WcFence> fences;
    std::vector<S_WcOp> ops;
    uint32_t role = GAME_ROLE_LOCAL;
};
int g_wcCases, g_opCounts[OP_KINDS];
S_WcCase RandomWcCase()
{
    S_WcCase c;
    const int count = P(0.6) ? 1 : 2;
    for (int i = 0; i < count; ++i) {
        S_WcFence l;
        l.x = float(I(-20, 20)) * 0.5f + float(i) * 3.0f;
        l.y = float(I(-4, 4)) * 0.5f;
        l.z = float(I(-20, 20)) * 0.5f;
        l.data = P(0.6) ? 0 : I(1, 2);
        l.partMatid = I(0, 2);
        c.fences.push_back(l);
    }
    static const uint32_t roles[] = {GAME_ROLE_LOCAL, GAME_ROLE_SERVER, GAME_ROLE_CLIENT, GAME_ROLE_SERVER | GAME_ROLE_CLIENT};
    c.role = roles[I(0, 3)];
    const int n = P(0.1) ? I(30, 80) : I(4, 30);
    for (int i = 0; i < n; ++i) {
        S_WcOp op;
        const int r = I(0, 99);
        op.kind = r < 5 ? OP_COPY : r < 17 ? OP_START : r < 27 ? OP_STOP : r < 31 ? OP_RESTART : r < 51 ? OP_CUT : r < 57 ? OP_IS_CUT
                : r < 67 ? OP_MESSAGE : r < 77 ? OP_NET_STATE : r < 83 ? OP_MATERIAL : OP_SAVE_LOAD;
        op.wc = I(0, count - 1);
        op.a = I(0, 1000);
        op.b = I(0, 1000);
        op.c = I(0, 1000);
        op.d = I(0, 1000);
        c.ops.push_back(op);
    }
    // Started first, mostly (on the server's side mostly).
    for (int i = count; i-- > 0;) {
        if (P(0.9)) {
            S_WcOp start;
            start.kind = OP_START;
            start.wc = i;
            start.c = P(0.8) ? 1 : 0;
            c.ops.insert(c.ops.begin(), start);
        }
    }
    return c;
}

using T_WcInt = void(TC *)(void *, int);
using T_WcChunk = bool(TC *)(void *, void *);
using T_WcVoid = void(TC *)(void *, void *);
std::string Hex(const std::string &bytes)
{
    std::string hex;
    for (unsigned char ch : bytes)
        hex += F("%02x", ch);
    return hex;
}
std::string RunWcOp(const S_WcOp &op, int index)
{
    const bool o = g_side != 0;
    const int li = op.wc < g_wcCount ? op.wc : 0;
    uint8_t *b = g_wc[g_side][li];
    C_WireCut *p = PortWc(li);
    switch (op.kind) {
    case OP_COPY: {
        const int from = (li + (op.a & 1)) % g_wcCount;
        uint8_t *src = g_wc[g_side][from];
        if (o)
            OriginalAt<T_WcVoid>(O_WC_COPY)(b, src);
        else
            p->CopyFrom(reinterpret_cast<C_Actor *>(src));
        return F("CopyFrom %d %d", li, from);
    }
    case OP_START:
    case OP_STOP:
    case OP_RESTART: {
        const bool server = op.c & 1;
        const uint32_t at = op.kind == OP_START ? O_WC_START : op.kind == OP_STOP ? O_WC_STOP : O_WC_RESTART;
        if (o)
            OriginalAt<T_WcInt>(at)(b, server);
        else if (op.kind == OP_START)
            p->StartMission(server);
        else if (op.kind == OP_STOP)
            p->StopMission(server);
        else
            p->RestartMission(server);
        return F("%s %d %d", OP_KIND_NAMES[op.kind], li, int(server));
    }
    case OP_CUT: {
        alignas(16) float d[4] = {};
        std::memcpy(d, DIRS[op.a % DIR_COUNT], 12);
        const bool hide = op.b & 1;
        const bool r = o ? OriginalAt<bool(TC *)(void *, const float *, bool)>(O_WC_CUT)(b, d, hide)
                         : p->Cut(*reinterpret_cast<const S_vector *>(d), hide);
        return F("Cut %d %s %d -> %d", li, VectorText(Ptr(d), 3).c_str(), int(hide), int(r));
    }
    case OP_IS_CUT: {
        const bool r = o ? OriginalAt<bool(TC *)(void *)>(O_WC_IS_CUT)(b) : p->IsCut();
        return F("IsCut %d -> %d", li, int(r));
    }
    case OP_MESSAGE:
        if (o)
            OriginalAt<T_WcVoid>(O_WC_MESSAGE)(b, W().bitstream);
        else
            p->OnMessage(reinterpret_cast<C_BitStream *>(W().bitstream));
        return F("OnMessage %d", li);
    case OP_NET_STATE: {
        if (op.a & 1) {
            if (o)
                OriginalAt<T_WcVoid>(O_WC_WRITE_STATE)(b, W().bitstream);
            else
                p->WriteState(reinterpret_cast<C_BitStream *>(W().bitstream));
            return F("WriteState %d", li);
        }
        g_bits[g_side].clear();
        g_bits[g_side].push_back(uint32_t(op.b % 2));
        if (o)
            OriginalAt<T_WcVoid>(O_WC_READ_STATE)(b, W().bitstream);
        else
            p->ReadState(reinterpret_cast<C_BitStream *>(W().bitstream));
        return F("ReadState %d %d", li, op.b % 2);
    }
    case OP_MATERIAL: {
        // Its part, its own frame, the other's part.
        const int r = op.a % 3;
        uint8_t *frame = r == 0 ? g_wcPart[g_side][li] : r == 1 ? g_wcFrame[g_side][li] : g_wcPart[g_side][(li + 1) % g_wcCount];
        const int m = o ? OriginalAt<int(TC *)(void *, void *)>(O_WC_MATERIAL)(b, frame) : p->GetMaterialId(AsFrame(frame));
        return F("GetMaterialId %d %s -> %d", li, NameOf(Ptr(frame)).c_str(), m);
    }
    default: {
        const std::string file = F("wc_save%d.sav", index);
        C_chunk save;
        save.Open(file.c_str(), true);
        save.Begin(0x2000);
        const bool rs = o ? OriginalAt<T_WcChunk>(O_WC_SAVE)(b, &save) : p->SaveGame(save);
        save.Ascend();
        save.Begin(0x3001);
        save.Write(int(7));
        save.Ascend();
        save.Close();
        std::string bytes;
        FileText(file, bytes);
        // (Loaded back now and then (into this one or the other): its file, or a made one: another direction, none, a
        // null one, cut short (8 bytes: the direction's z kept), a foreign chunk holding the cut or an empty chunk
        // (entered and not left; the original's loop runs until the rest is exactly 0, so no other contents).)
        bool rl = false;
        const int load = op.c % 4;
        uint8_t *into = g_wc[g_side][(li + (op.d & 1)) % g_wcCount];
        int depth = 0;
        if (load) {
            std::string name = file;
            if (load >= 2) {
                S_Writer w;
                w.Begin(0x2000);
                const float *d = DIRS[op.a % DIR_COUNT];
                const int shape = op.b % 5;
                if (shape == 3) {
                    w.Begin(0x99);
                    if (op.d & 2) {
                        w.Begin(0x55);
                        w.End();
                    } else {
                        w.Begin(1000);
                        w.Raw(DIRS[(op.a + 1) % DIR_COUNT], 12);
                        w.End();
                    }
                    w.End();
                }
                if (shape != 1) {
                    w.Begin(1000);
                    w.Raw(d, shape == 2 ? 8 : 12);
                    w.End();
                }
                w.End();
                name = F("wc_made%d.sav", index);
                g_overrides[Lower(name)] = w.out;
            }
            C_chunk chunk;
            chunk.Open(name.c_str(), false);
            uint16_t id;
            chunk.Descend(id);
            rl = o ? OriginalAt<T_WcChunk>(O_WC_LOAD)(into, &chunk) : reinterpret_cast<C_WireCut *>(into)->LoadGame(chunk);
            depth = chunk.m_depth;
            chunk.Close();
        }
        return F("SaveGame %d -> %d LoadGame %d into %s -> %d depth %d bytes ", li, int(rs), load, NameOf(Ptr(into)).c_str(),
                 int(rl), depth) +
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
            std::printf("wc_diff: HANG in %s (%s) at %08lx (base %p), stack:", g_current.c_str(), g_case, ctx.Eip,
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
// The texts (each side's g_texts emptied, then the fence's name added, now and then left out).
void SetTexts(bool name)
{
    if (!name)
        return;
    if (g_side)
        OriginalAt<bool(TC *)(void *, int, const char *, bool)>(O_TEXTS_ADD)(OriginalAt<void *>(O_TEXTS), 0x1BF6, "Fence", false);
    else
        g_texts.Add(0x1BF6, "Fence", false);
}
void ClearTexts()
{
    if (g_side)
        OriginalAt<void(__fastcall *)(void *)>(O_TEXTS_CLEAR)(OriginalAt<void *>(O_TEXTS));
    else
        g_texts.Clear();
}
int g_wcShow;
void RunWcCase(const S_WcCase &c)
{
    g_caseStart = GetTickCount();
    ++g_wcCases;
    g_holdFrees = true;
    g_current = F("case %d", g_wcCases);
    const uint32_t worldSeed = U32(), fakeBase = U32(), randSeed = U32();
    const bool nameText = (randSeed & 7) != 0;
    g_wcCount = int(c.fences.size());
    S_Result r;
    for (int side = 1; side >= 0; --side) {
        g_side = side;
        FreeWorld(side);
        g_bits[side].clear();
        g_props[side].clear();
        BuildWorld(side, worldSeed);
        uint8_t *sector = *reinterpret_cast<uint8_t **>(W().scene + 0x1F8);
        SetTexts(nameText);
        uint8_t *script = Block(0x400);
        Name(script, "script");
        for (int i = 0; i < g_wcCount; ++i) {
            const S_WcFence &l = c.fences[size_t(i)];
            uint8_t *frame = Child(sector, FRAME_MODEL, F("fence%d", i), nullptr);
            AsFrame(frame)->m_localMatrix.m[3][0] = l.x;
            AsFrame(frame)->m_localMatrix.m[3][1] = l.y;
            AsFrame(frame)->m_localMatrix.m[3][2] = l.z;
            AsFrame(frame)->m_userProps = Text("");
            uint8_t *part = Child(frame, FRAME_VISUAL, F("fence%d.wire", i), frame);
            AsFrame(part)->m_userProps = Text(l.partMatid == 0 ? "matid 9" : l.partMatid == 1 ? "" : "matid 0");
            g_wcFrame[side][i] = frame;
            g_wcPart[side][i] = part;
            uint8_t *door = Block(0x240);
            *reinterpret_cast<void ***>(door) = g_doorVtable;
            Name(door, F("door%d", i));
            g_wcDoor[side][i] = door;
        }
        SetRole(c.role);
        g_fakeBase = fakeBase;
        g_fakeCount = 0;
        g_nextHandle = 1;
        std::srand(randSeed);
        g_log[side].clear();
        std::vector<std::string> &out = side ? r.orig : r.port;
        g_case = SIDE_NAMES[side];
        for (int i = 0; i < g_wcCount; ++i) {
            uint8_t *b;
            if (side) {
                b = Block(FENCE_BYTES + 16);
                OriginalAt<T_Void>(O_WC_CTOR)(b);
                Mut<uint8_t *>(b, O_ACTOR_FRAME) = g_wcFrame[1][i];
                Mut<uint8_t *>(b, 0x90) = g_wcDoor[1][i];
            } else {
                b = Block(sizeof(C_WireCut) + 16);
                new (b) C_WireCut();
                reinterpret_cast<C_WireCut *>(b)->m_frame = AsFrame(g_wcFrame[0][i]);
                reinterpret_cast<C_WireCut *>(b)->SetDoor(reinterpret_cast<C_PhysDoor *>(g_wcDoor[0][i]));
            }
            g_wc[side][i] = b;
            Name(b, F("fence %d", i));
            const S_WcFence &l = c.fences[size_t(i)];
            if (side)
                Mut<S_vector4>(b, O_ACTOR_POSITION) = {l.x, l.y, l.z, 1.0f};
            else
                reinterpret_cast<C_WireCut *>(b)->m_position = {l.x, l.y, l.z, 1.0f};
            // The frame's data: the fence and a script, the fence alone, or none.
            if (l.data < 2) {
                S_FrameData *data = reinterpret_cast<S_FrameData *>(Block(0x20));
                data->actor = reinterpret_cast<C_Actor *>(b);
                data->script = l.data == 0 ? reinterpret_cast<C_Script *>(script) : nullptr;
                AsFrame(g_wcFrame[side][i])->m_data = data;
            }
        }
        for (const std::string &s : g_log[side])
            out.push_back("call " + s);
        g_log[side].clear();
        for (const std::string &s : WcsState())
            out.push_back(s);
        static const int trace = std::getenv("HD2_WC_TRACE") ? std::atoi(std::getenv("HD2_WC_TRACE")) : -1;
        for (size_t i = 0; i < c.ops.size(); ++i) {
            ++g_opCounts[c.ops[i].kind];
            if (trace == g_wcCases)
                std::printf("trace %s op %d kind %s a %d b %d c %d d %d\n", SIDE_NAMES[side], int(i), OP_KIND_NAMES[c.ops[i].kind],
                            c.ops[i].a, c.ops[i].b, c.ops[i].c, c.ops[i].d);
            out.push_back(RunWcOp(c.ops[i], int(i)));
            for (const std::string &s : g_log[side])
                out.push_back("  call " + s);
            g_log[side].clear();
            for (const std::string &s : WcsState())
                out.push_back("  " + s);
        }
        // The end: destroyed.
        for (int i = 0; i < g_wcCount; ++i) {
            uint8_t *b = g_wc[side][i];
            if (side)
                OriginalAt<T_Void>(O_WC_DTOR)(b);
            else
                PortWc(i)->~C_WireCut();
        }
        if (side) {
            void *made = OriginalAt<void *(TC *)(void *)>(O_WC_CREATE)(OriginalAt<void *>(O_WC_CREATOR));
            Name(made, "created fence");
            out.push_back(F("created type %d points %d %d door %s name '%s'", At<int>(made, 0x18), int(At<uint16_t>(made, 0x94)),
                            int(At<uint16_t>(made, 0x96)), NameOf(At<uint32_t>(made, 0x90)).c_str(),
                            RepText(At<uint32_t>(made, O_ACTOR_NAME)).c_str()) +
                          " cut " + VectorText(Ptr(static_cast<uint8_t *>(made) + 0xA0), 3));
            OriginalAt<void(TC *)(void *, void *)>(O_WC_DESTROY)(OriginalAt<void *>(O_WC_CREATOR), made);
        } else {
            C_ActorCreator *creator = g_actorCreators[ACTOR_WIRE_CUT];
            C_Actor *made = creator->Create();
            Name(made, "created fence");
            const auto *d = static_cast<const C_WireCut *>(made);
            out.push_back(F("created type %d points %d %d door %s name '%s'", int(made->GetType()), int(d->m_points[0]),
                            int(d->m_points[1]), NameOf(Ptr(d->m_door)).c_str(), d->m_name.c_str()) +
                          " cut " + VectorText(Ptr(&d->m_cutDir), 3));
            creator->Destroy(made);
        }
        g_case = "";
        for (const std::string &s : g_log[side])
            out.push_back("call " + s);
        g_log[side].clear();
        ClearTexts();
        for (int i = 0; i < MAX_FENCES; ++i)
            g_wc[side][i] = nullptr;
    }
    static const int only = std::getenv("HD2_WC_ONLY") ? std::atoi(std::getenv("HD2_WC_ONLY")) : 0;
    if (g_wcShow && (!only || only == g_wcCases)) {
        std::printf("%s\n", g_current.c_str());
        for (const std::string &s : r.port)
            std::printf("  %s\n", s.c_str());
        if (g_wcShow == 2)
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

void SetUpWc()
{
    SetUpCmd();
    SetUpWcAnswers();
    for (void *&slot : g_doorVtable)
        slot = reinterpret_cast<void *>(&F_DoorHit);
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
    std::puts("wc_diff: main");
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
        std::printf("wc_diff: no original executable (HD2_ORIGINAL_EXE): nothing to compare with\n");
        return 1;
    }
    _controlfp(0x00020000u, 0x00030000u);                       // _PC_24, _MCW_PC: the game's precision
    if (const char *s = std::getenv("HD2_WC_SEED"))
        g_seed = uint32_t(std::strtoul(s, nullptr, 10)) | 1;
    if (const char *s = std::getenv("HD2_WC_SHOW"))
        g_wcShow = std::atoi(s) ? std::atoi(s) : 1;
    int cases = std::getenv("HD2_WC_QUICK") ? 300 : 1500;
    if (const char *s = std::getenv("HD2_WC_CASES"))
        cases = std::atoi(s);
    new (&reinterpret_cast<C_game *>(g_portGameBuf)->m_missionName) C_str();
    SetUp();
    SetUpWc();
    SetMission("AFRICA1");
    DuplicateHandle(GetCurrentProcess(), GetCurrentThread(), GetCurrentProcess(), &g_mainThread, 0, FALSE, DUPLICATE_SAME_ACCESS);
    CreateThread(nullptr, 0, Watchdog, nullptr, 0, nullptr);
    for (int n = 0; n < cases; ++n)
        RunWcCase(RandomWcCase());
    std::string ops;
    for (int i = 0; i < OP_KINDS; ++i)
        ops += F("%s%s %d", i ? ", " : "", OP_KIND_NAMES[i], g_opCounts[i]);
    std::printf("wc_diff: %d cases (%s), %d calls logged, %d skipped (overruns), %d checks, %d failures\n", g_wcCases,
                ops.c_str(), g_calls[0], g_overruns, checks, failures);
    return failures != 0;
}
