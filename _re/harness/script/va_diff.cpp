// Vertex animation part 1: the vertex animation module (C_VertexAnimModule and its players, game/vertex_anim.cpp; the
// original's 0x004736d0..0x00474f80) against the original executable's. cmd_diff.cpp's world, fakes and call logger are
// included (CMD_DIFF_NO_MAIN); the module's calls go through va_calls.s / va_calls.inc (gen_cmd_calls.py va): the
// profile's detail switch answered from the case on both sides, the engine's (the scene's FindFrame, the frames'
// GetVisualType, the meshes' GetLevel, GetVertices, UnlockVertices, the visuals' RefreshLevels) through the fake
// vtables. rand is the test's on both sides; _aligned_malloc too (blocks filled alike: a short last block's rest). The
// port's source is included here: the mutation runner rebuilds this file in its place (MUT_WRAPPER va_diff.cpp).
//
// Each case builds the same world on each side (cmd_diff's, the active camera with its FOV and aspect; now and then a
// camera as wide as tan(FOV / 2) / aspect 30 to 600) with up to six visuals of its own (object visuals mostly; their
// meshes' four levels with vertex buffers; the texture-LOD flag, the texture level, the render stamp; near the camera,
// far, exactly where the size on screen is 0.02 or one float nearer, at the eye, 1 m from it, at a square of 1.5), a
// Vertanim.def (the test's: animations of 1 to 7 frames, 0 to 3 levels, names of 20 characters now and then; cut short
// where the original survives it: not inside the frames but the last block; or missing; or the game's own) and the
// mission's Vertanim.bin (version 0, 1 or other; players on the visuals, on frames that are not object visuals (the
// rest of the record read as the next), on no frame, of animations not loaded; cut anywhere but inside the first frame
// name, at field boundaries; no '%': the original formats the animation's name; missing; or the game's own AFRICA1 one,
// the visuals then named as its frames). Then the same sequence on both sides: Init, LoadMissionData, StartMission
// (rand), Tick and Update (300 ms sorting), Stop / Restart / FreeMissionData, players added (AddPlayer, Init; no
// animation; kept out, never initialised: each side's constructor values), removed (destroyed or not), reset, their
// fields set (loop, stopped, times, frames, cull), the role and the detail switch flipped, the scene's stamp changed, a
// visual or the camera moved. After each step: the module's fields, the animations, the players, the sort time, the
// calls made and every mesh level's vertices (their bits; a NaN as one NaN: of two NaN terms the x87 keeps the larger
// payload, SSE the first). MinGW; build_va.bat; runs va_diff.exe ("va_diff: N checks, 0 failures"). Env: HD2_VA_CASES
// (default 1,500; HD2_VA_QUICK: 300), HD2_VA_SEED, HD2_VA_SHOW (1: the port's lines; 2: both; the visuals' places),
// HD2_VA_ONLY (the case shown), HD2_VA_TRACE (each step named as it starts), HD2_VA_DUMP_BIN (the case's
// Vertanim.bin written there). A hang prints the main thread's EIP and the code addresses on its stack.
#define HARNESS_NAME "va_diff"
#define CMD_CALLS_INC "va_calls.inc"
#define CMD_DIFF_NO_MAIN
#include "cmd_diff.cpp"

#include <malloc.h>

namespace H {
void *__cdecl VaAlignedMalloc(size_t size, size_t align);
}
#define private public
#define protected public
#define _aligned_malloc H::VaAlignedMalloc
#include "game/vertex_anim.cpp"
#undef _aligned_malloc
#undef protected
#undef private

static_assert(offsetof(S_VertexAnimPlayer, visual) == 0x04, "player layout");
static_assert(offsetof(S_VertexAnimPlayer, frameTime) == 0x18, "player layout");
static_assert(offsetof(S_VertexAnimPlayer, pingPong) == 0x1C, "player layout");
static_assert(offsetof(S_VertexAnimPlayer, loop) == 0x1F, "player layout");
static_assert(offsetof(S_VertexAnimPlayer, distant) == 0x20, "player layout");
static_assert(offsetof(S_VertexAnimPlayer, cull) == 0x28, "player layout");
static_assert(sizeof(S_VertexAnimPlayer) == 0x2C, "player layout");
static_assert(offsetof(S_VertexAnimation, lastFrame) == 0x14, "animation layout");
static_assert(offsetof(S_VertexAnimation, frames) == 0x20, "animation layout");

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
// The module base (its name and id, as the original's 0x0048d950; not logged: the port's global module is made before
// the logger is).
C_Module::C_Module(int id, const char *name) : m_name(name), m_id(id) {}
C_Module::~C_Module() {}

namespace H {

#define OT __attribute__((thiscall))
int __cdecl O_Atexit(void *) { return 0; }
// (Both sides' _aligned_malloc: filled alike, the rest of a block a short file left unread the same on both.)
void *__cdecl VaAlignedMalloc(size_t size, size_t align)
{
    void *p = _aligned_malloc(size ? size : 1, align);
    std::memset(p, 0xCD, size ? size : 1);
    return p;
}
void __cdecl O_AlignedFree(void *p) { _aligned_free(p); }

// The test's rand (both sides': the port's module calls it, the original's is redirected to it), MSVC's sequence.
uint32_t g_randState = 1;
int g_randCalls;
void __cdecl TestSrand(unsigned seed) { g_randState = seed; }
int __cdecl TestRand()
{
    ++g_randCalls;
    g_randState = g_randState * 214013u + 2531011u;
    return int((g_randState >> 16) & 0x7FFF);
}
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

// ---- the original's module ----
constexpr uint32_t O_MODULE = 0x0089b474, O_SORT_TIME = 0x0089b4a8;
constexpr uint32_t O_INIT = 0x00474a00, O_DONE = 0x00474a20, O_TICK = 0x00474740, O_UPDATE = 0x004749a0,
                   O_LOAD = 0x00474aa0, O_FREE = 0x00474ac0, O_START = 0x00474b40, O_STOP = 0x00474c10,
                   O_RESTART = 0x00474c90, O_REMOVE = 0x004746b0, O_INSERT = 0x00474cf0, O_PLAYER_INIT = 0x00473790,
                   O_RESET = 0x004737c0, O_NEW = 0x007e566f, O_DELETE = 0x007e2120;
using T_Void = void(OT *)(void *);
using T_Int = void(OT *)(void *, int);
using T_Remove = void(OT *)(void *, void *, int);
using T_Insert = void(OT *)(void *, void *, int, void *const *);
using T_PlayerInit = void(OT *)(void *, void *, void *);
using T_New = void *(__cdecl *)(size_t);
using T_Delete = void(__cdecl *)(void *);
uint8_t *OModule() { return OriginalAt<uint8_t *>(O_MODULE); }

std::vector<S_VertexAnimation *> Animations()
{
    if (!g_side)
        return g_vertexAnimModule.m_animations;
    S_VertexAnimation **b = *reinterpret_cast<S_VertexAnimation ***>(OModule() + 0x14);
    S_VertexAnimation **e = *reinterpret_cast<S_VertexAnimation ***>(OModule() + 0x18);
    return b ? std::vector<S_VertexAnimation *>(b, e) : std::vector<S_VertexAnimation *>();
}
std::vector<S_VertexAnimPlayer *> Players()
{
    if (!g_side)
        return g_vertexAnimModule.m_players;
    S_VertexAnimPlayer **b = *reinterpret_cast<S_VertexAnimPlayer ***>(OModule() + 0x24);
    S_VertexAnimPlayer **e = *reinterpret_cast<S_VertexAnimPlayer ***>(OModule() + 0x28);
    return b ? std::vector<S_VertexAnimPlayer *>(b, e) : std::vector<S_VertexAnimPlayer *>();
}
int &Started() { return g_side ? *reinterpret_cast<int *>(OModule() + 0x0C) : g_vertexAnimModule.m_started; }
uint32_t &SortTime() { return g_side ? *OriginalAt<uint32_t *>(O_SORT_TIME) : g_vertexAnimSortTime; }

// ---- one case ----
constexpr int VA_LEVELS = 4;                            // (every mesh's: the texture level 0 to 3)
struct S_VaVisual {
    std::string name;
    int frameType = FRAME_VISUAL;
    uint32_t visualType = I3DVISUAL_OBJECT;
    uint32_t flags = 0;                                 // (+0x1D0: VISFLAGS_TEXTURE_LOD 0x10, now and then)
    int textureLevel = 0;                               // (+0x1E4)
    bool drawn = true;                                  // (its render stamp the scene's)
    // 0 near, 1 far, 2 at the size's 0.02 (3: one float nearer), 4 at the eye, 5 a metre from it (LengthOf's 0 and 1),
    // 6 at a square of exactly 1.5 (1, 0.5, 0.5 off).
    int place = 0;
    float pos[3] = {};
};
struct S_VaAnimDef {
    uint8_t name[0x14] = {};
    int last = 1, levels = 1;
    std::vector<int> counts;
    std::vector<float> data;                            // (frames, levels, vertices: 8 floats each)
};
struct S_VaPlayerDef {
    int maxLevel = 0;
    uint8_t frame[0x80] = {};
    int startFrame = 0, time = 0, frameTime = 250;
    uint8_t pingPong = 0;
    uint8_t animation[0x14] = {};
    int cull = 1;
};
enum {
    OP_INIT, OP_DONE, OP_LOAD, OP_FREE, OP_START, OP_STOP, OP_RESTART, OP_TICK, OP_UPDATE, OP_REMOVE, OP_ADD, OP_RESET,
    OP_POKE, OP_ROLE, OP_STAMP, OP_MOVE, OP_COUNT
};
const char *const OP_NAMES[] = {"Init", "Done", "LoadMissionData", "FreeMissionData", "StartMission", "StopMission",
                                "RestartMission", "Tick", "Update", "RemovePlayer", "AddPlayer", "Reset", "Poke",
                                "Role", "Stamp", "Move"};
struct S_VaOp {
    int kind = OP_TICK;
    int a = 0, b = 0, c = 0, d = 0, e = 0;
};
struct S_VaCase {
    std::vector<S_VaVisual> visuals;
    int defKind = 0;                                    // 0 the test's, 1 missing, 2 the game's
    std::string def;
    int binKind = 0;
    std::string bin;
    bool client = true, detail = true;
    uint32_t sortTime = 0;
    int stamp = 7;
    // A camera as wide as this scale (tan(FOV / 2) / aspect), now and then (0: the world's): near the eye, where
    // LengthOf's 0, 1 and the root of 1.5 decide the size on screen.
    float wide = 0.0f;
    uint32_t randSeed = 1;
    std::vector<S_VaOp> ops;
    std::vector<std::string> animNames;                 // (the def's, for the players)
};
int g_vaCases, g_vaOps, g_vaBlends, g_vaRealDef, g_vaRealBin;

void Put(std::string &s, const void *p, size_t n) { s.append(static_cast<const char *>(p), n); }
void PutInt(std::string &s, int v) { Put(s, &v, 4); }

float VertexValue()
{
    if (P(0.02)) {
        static const uint32_t bits[] = {0x7FC00000u, 0xFFC00000u, 0x7F800000u, 0xFF800000u, 0x80000000u,
                                        0x7149F2CAu, 0x00000400u, 0x7FA12345u, 0x7F7FFFFFu};
        float f;
        std::memcpy(&f, &bits[I(0, 8)], 4);
        return f;
    }
    return P(0.3) ? float(I(-8, 8)) * 0.25f : float(I(-100000, 100000)) * 0.0001f;
}
void FillName(uint8_t *out, size_t size, const std::string &name)
{
    std::memset(out, 0, size);
    std::memcpy(out, name.data(), std::min(size, name.size()));
    // (Now and then garbage after the NUL: the original reads the whole field.)
    if (name.size() + 1 < size && P(0.2))
        for (size_t i = name.size() + 1; i < size; ++i)
            out[i] = uint8_t(I(1, 255));
}

const char *const ANIM_NAMES[] = {"vlajka", "palma", "ammobox", "af1_vlajka", "x", "abcdefghijklmnopqrst", "",
                                  "Vlajka"};
std::string MakeDef(S_VaCase &c)
{
    std::string s;
    PutInt(s, P(0.9) ? 0 : I(1, 9));
    const int n = P(0.05) ? 0 : I(1, 4);
    std::vector<size_t> recordStart, lastBlock;
    for (int k = 0; k < n; ++k) {
        S_VaAnimDef a;
        const std::string name = ANIM_NAMES[I(0, 7)];
        FillName(a.name, 0x14, name);
        c.animNames.push_back(name.substr(0, 0x14));
        a.last = P(0.7) ? I(1, 3) : I(4, 6);
        a.levels = P(0.1) ? 0 : P(0.6) ? 1 : I(2, 3);
        for (int l = 0; l < a.levels; ++l)
            a.counts.push_back(I(1, 6));
        recordStart.push_back(s.size());
        Put(s, a.name, 0x14);
        PutInt(s, a.last);
        PutInt(s, a.levels);
        for (int x : a.counts)
            PutInt(s, x);
        for (int f = 0; f <= a.last; ++f)
            for (int l = 0; l < a.levels; ++l) {
                lastBlock.push_back(s.size());
                for (int v = 0; v < a.counts[size_t(l)] * 8; ++v) {
                    const float x = VertexValue();
                    Put(s, &x, 4);
                }
            }
    }
    // Cut short where the original survives it: inside a record's header or at its counts (its arrays not yet made),
    // or inside or at the last block (every block made), or trailing bytes short of a header. (Past the counts, inside
    // the frames, the original's destructor frees blocks never made: the port's Fix.)
    if (n && P(0.2)) {
        const int how = I(0, 3);
        if (how == 0) {
            const size_t at = recordStart[size_t(I(0, n - 1))];
            s.resize(at + size_t(I(0, 0x1C)));
        } else if (how == 1 && !lastBlock.empty()) {
            // (Now and then one byte of it: a read of exactly 1 is not a cut.)
            s.resize(lastBlock.back() + (P(0.3) ? 1u : size_t(I(0, int(s.size() - lastBlock.back()) - 1))));
        } else if (how == 2) {
            for (int i = I(1, 27); i > 0; --i)
                s += char(I(0, 255));
        } else {
            s.resize(recordStart.back() + 0x1C);     // (the counts' first: none read)
        }
    }
    return s;
}
std::string MakeBin(S_VaCase &c)
{
    std::string s;
    const int version = P(0.45) ? 0 : P(0.8) ? 1 : (P(0.5) ? 2 : -1);
    PutInt(s, version);
    std::vector<size_t> fields;                         // (where each field starts: a cut there reads nothing)
    for (int n = I(0, 7); n > 0; --n) {
        S_VaPlayerDef p;
        p.maxLevel = P(0.8) ? I(0, 3) : I(-1, 5);
        // The frame: a visual of the case's (mostly), the world's dummy, none.
        const int which = I(0, 9);
        std::string frame;
        bool object = false;
        if (which < 8 && !c.visuals.empty()) {
            const S_VaVisual &v = c.visuals[size_t(I(0, int(c.visuals.size()) - 1))];
            frame = v.name;
            object = v.frameType == FRAME_VISUAL && v.visualType == I3DVISUAL_OBJECT;
        } else {
            frame = which == 8 ? "dummy1" : "nothing";
        }
        FillName(p.frame, 0x80, frame);
        p.startFrame = P(0.5) ? 0 : P(0.6) ? -1 : I(-3, 3);
        // (Small when the record is read wrong: the frame name then starts in it, a NUL within reach.)
        p.time = P(0.7) || !object ? I(0, 400) : I(0, 100000);
        static const int times[] = {250, 150, 100, 33, 1000, 1};
        p.frameTime = P(0.7) ? times[I(0, 5)] : P(0.9) ? I(1, 600) : P(0.6) ? 0 : I(-100, -1);
        p.pingPong = uint8_t(P(0.5) ? 0 : 1);
        const std::string anim = P(0.85) && !c.animNames.empty() ? c.animNames[size_t(I(0, int(c.animNames.size()) - 1))]
                                                                  : std::string("missing");
        FillName(p.animation, 0x14, anim);
        p.cull = P(0.6) ? 1 : P(0.75) ? 0 : I(2, 1000);
        fields.push_back(s.size());
        PutInt(s, p.maxLevel);
        fields.push_back(s.size());
        Put(s, p.frame, 0x80);
        fields.push_back(s.size());
        PutInt(s, p.startFrame);
        fields.push_back(s.size());
        PutInt(s, p.time);
        fields.push_back(s.size());
        PutInt(s, p.frameTime);
        fields.push_back(s.size());
        Put(s, &p.pingPong, 1);
        fields.push_back(s.size());
        Put(s, p.animation, 0x14);
        if (version != 0) {
            fields.push_back(s.size());
            PutInt(s, p.cull);
        }
    }
    // Cut anywhere but inside the first frame name (read in part, the rest of the name is the stack's: the first name
    // read fills the buffer, the later ones leave what it held; a player's fields cut short stay as new made them).
    if (P(0.15)) {
        size_t at = P(0.5) && !fields.empty() ? fields[size_t(I(0, int(fields.size()) - 1))]
                                              : size_t(I(0, int(s.size())));
        if (at > 8 && at < 0x88)
            at = P(0.5) ? 8 : 0x88;
        s.resize(std::min(at, s.size()));
    }
    // No '%' anywhere (a record read wrong may take any bytes as the animation's name): the original makes the name's
    // C_str with its formatting constructor (vsnprintf, no arguments: a '%' reads the stack, or reaches its CRT's
    // floating point never set up here); the port takes the name as it is.
    for (char &ch : s)
        if (ch == '%')
            ch = '&';
    return s;
}

S_VaCase RandomVaCase()
{
    S_VaCase c;
    c.defKind = P(0.06) ? 1 : P(0.06) ? 2 : 0;
    c.binKind = c.defKind == 2 && P(0.7) ? 2 : P(0.05) ? 1 : 0;
    static const char *const realFrames[] = {"#AF1flag_01.Hexa01", "m_palma21.palma01", "m_palma4.palma02"};
    for (int n = c.binKind == 2 ? 3 : I(0, 6), k = 0; k < n; ++k) {
        S_VaVisual v;
        v.name = c.binKind == 2 ? realFrames[k] : F("va%d", k);
        v.frameType = P(0.95) ? FRAME_VISUAL : FRAME_DUMMY;
        static const uint32_t others[] = {I3DVISUAL_LMAP, I3DVISUAL_SINGLEMESH, I3DVISUAL_BILLBOARD};
        v.visualType = P(0.9) ? I3DVISUAL_OBJECT : others[I(0, 2)];
        v.flags = P(0.2) ? 0x10u : 0u;
        if (P(0.3))
            v.flags |= uint32_t(I(0, 0xFFFF)) & ~0x10u;
        v.textureLevel = P(0.6) ? 0 : I(0, 3);
        v.drawn = P(0.7);
        v.place = P(0.4) ? 0 : P(0.6) ? 1 : I(2, 6);
        for (float &x : v.pos)
            x = v.place == 0 ? float(I(-400, 400)) * 0.1f : float(I(-200000, 200000)) * 0.01f;
        c.visuals.push_back(v);
    }
    if (c.defKind == 0)
        c.def = MakeDef(c);
    else if (c.defKind == 2)
        for (const char *n : {"ammobox", "vlajka", "af1_vlajka", "m_palmax01", "m_palmaz02"})
            c.animNames.push_back(n);
    if (c.binKind == 0)
        c.bin = MakeBin(c);
    c.client = P(0.92);
    c.detail = P(0.88);
    c.sortTime = P(0.7) ? uint32_t(I(0, 299)) : P(0.5) ? uint32_t(I(300, 5000)) : 0xFFFFFF00u + uint32_t(I(0, 255));
    c.stamp = I(1, 1000);
    static const float wides[] = {30.0f, 38.0f, 60.0f, 600.0f};
    c.wide = P(0.12) ? wides[I(0, 3)] : 0.0f;
    c.randSeed = U32();
    // The sequence: Init, LoadMissionData, StartMission mostly first; then the rest.
    if (P(0.95))
        c.ops.push_back({OP_INIT});
    if (P(0.92))
        c.ops.push_back({OP_LOAD, P(0.9) ? 0 : 1});
    if (P(0.88))
        c.ops.push_back({OP_START, I(0, 1)});
    static const int deltas[] = {0, 1, 16, 33, 50, 100, 149, 150, 250, 299, 300, 301, 600, 1000};
    for (int n = I(4, 40); n > 0; --n) {
        S_VaOp op;
        const int r = I(0, 99);
        op.kind = r < 30 ? OP_TICK : r < 60 ? OP_UPDATE : r < 68 ? OP_POKE : r < 72 ? OP_ADD : r < 76 ? OP_REMOVE
                  : r < 80 ? OP_RESET : r < 83 ? OP_ROLE : r < 87 ? OP_STAMP : r < 91 ? OP_MOVE : r < 93 ? OP_START
                  : r < 95 ? OP_RESTART : r < 96 ? OP_STOP : r < 97 ? OP_FREE : r < 98 ? OP_LOAD : r < 99 ? OP_INIT
                  : OP_DONE;
        op.a = int(U32() & 0x7FFFFFFF);
        op.b = int(U32() & 0x7FFFFFFF);
        op.c = int(U32() & 0x7FFFFFFF);
        op.d = int(U32() & 0x7FFFFFFF);
        op.e = int(U32() & 0x7FFFFFFF);
        if (op.kind == OP_TICK || op.kind == OP_UPDATE)
            op.a = P(0.85) ? deltas[I(0, 13)] : P(0.8) ? I(0, 3000) : I(-500, -1);
        if (op.kind == OP_LOAD || op.kind == OP_FREE || op.kind == OP_START || op.kind == OP_STOP ||
            op.kind == OP_RESTART)
            op.a = P(0.85) ? 0 : 1;
        c.ops.push_back(op);
    }
    return c;
}

// ---- the world ----
struct S_VaBuilt {
    std::vector<uint8_t *> frames;                      // (the case's visuals)
    std::vector<uint8_t *> buffers;                     // (their meshes' levels' vertices: VA_LEVELS each)
    std::vector<size_t> sizes;
    std::vector<uint8_t *> testPlayers;                 // (made by the test: AddPlayer, a foreign one)
};
S_VaBuilt g_vaBuilt[2];
int g_vaVertices = 64;                                  // (each level's buffer; the game's data: 2,048)

S_vector EyeOf()
{
    uint8_t *camera = *reinterpret_cast<uint8_t **>(W().scene + 0x15C);
    return AsFrame(camera)->GetWorldPos();
}
float ScaleOf()
{
    uint8_t *camera = *reinterpret_cast<uint8_t **>(W().scene + 0x15C);
    const float fov = *reinterpret_cast<float *>(camera + 0x120), aspect = *reinterpret_cast<float *>(camera + 0x138);
    return static_cast<float>(std::tan(static_cast<double>(fov * 0.5f)) / aspect);
}
// The size on screen at x from the eye (along x), as the module works it out.
float SizeAt(float eyeX, float x, float scale)
{
    volatile float d = x - eyeX;
    const float distance = LengthOf(d * d);
    volatile float twice = scale * distance + scale * distance;
    return 1.7f / twice;
}
// A place along x where the size is exactly 0.02 (or the float after: the first above).
float ThresholdX(float eyeX, float scale, bool above)
{
    float x = eyeX + 1.7f / (0.02f * 2.0f * scale);
    for (int i = 0; i < 4000; ++i) {
        const float s = SizeAt(eyeX, x, scale);
        if (s == 0.02f)
            return above ? std::nextafter(x, eyeX) : x;
        x = s < 0.02f ? std::nextafter(x, eyeX) : std::nextafter(x, eyeX > x ? -1e30f : 1e30f);
    }
    return x;
}
void PlaceVisual(uint8_t *b, const S_VaVisual &v)
{
    I3D_frame *f = AsFrame(b);
    float pos[3] = {v.pos[0], v.pos[1], v.pos[2]};
    if (v.place >= 2) {
        const S_vector eye = EyeOf();
        pos[0] = v.place == 4 ? eye.x : v.place >= 5 ? eye.x + 1.0f : ThresholdX(eye.x, ScaleOf(), v.place == 3);
        pos[1] = v.place == 6 ? eye.y + 0.5f : eye.y;
        pos[2] = v.place == 6 ? eye.z + 0.5f : eye.z;
    }
    f->m_localMatrix.m[3][0] = pos[0];
    f->m_localMatrix.m[3][1] = pos[1];
    f->m_localMatrix.m[3][2] = pos[2];
    f->m_frameFlags &= ~uint32_t(FRMFLAGS_WMATRIX_VALID);
}
void BuildVa(const S_VaCase &c)
{
    S_VaBuilt &b = g_vaBuilt[g_side];
    *reinterpret_cast<int *>(W().scene + 0x11C) = c.stamp;
    for (size_t k = 0; k < c.visuals.size(); ++k) {
        const S_VaVisual &v = c.visuals[k];
        uint8_t *frame = NewFrame(v.frameType, v.name);
        AsFrame(frame)->m_name = W().frames.back().name.c_str();
        W().frames.back().visualType = v.frameType == FRAME_VISUAL ? v.visualType : 0u;
        *reinterpret_cast<uint32_t *>(frame + 0x1D0) = v.flags;
        *reinterpret_cast<int *>(frame + 0x1E4) = v.textureLevel;
        *reinterpret_cast<int *>(frame + 0x11C) = v.drawn ? c.stamp : c.stamp - 1;
        uint8_t *mesh = Block(0x40);
        *reinterpret_cast<void ***>(mesh) = EngineVtable("I3D_mesh");
        Name(mesh, "mesh " + v.name);
        *reinterpret_cast<uint8_t **>(frame + 0x1E0) = mesh;
        for (int l = 0; l < VA_LEVELS; ++l) {
            uint8_t *level = Block(0x20);
            *reinterpret_cast<void ***>(level) = EngineVtable("I3D_mesh_level");
            Name(level, F("level %s %d", v.name.c_str(), l));
            const size_t size = size_t(g_vaVertices) * 32;
            uint8_t *buffer = Block(size);
            float *x = reinterpret_cast<float *>(buffer);
            for (size_t i = 0; i < size / 4; ++i)
                x[i] = float(int((i * 7 + k * 13 + size_t(l)) % 97)) * 0.25f;
            Name(buffer, F("vertices %s %d", v.name.c_str(), l));
            *reinterpret_cast<uint8_t **>(mesh + 0x10 + 4 * l) = level;
            *reinterpret_cast<uint8_t **>(level + 0x10) = buffer;
            b.buffers.push_back(buffer);
            b.sizes.push_back(size);
        }
        b.frames.push_back(frame);
        PlaceVisual(frame, v);
    }
}
void FreeVa()
{
    S_VaBuilt &b = g_vaBuilt[g_side];
    // The module emptied (the client's role: its Free and Done act then).
    const uint32_t role = g_gameRole;
    SetRole(GAME_ROLE_CLIENT);
    g_case = "";
    if (g_side) {
        OriginalAt<T_Int>(O_FREE)(OModule(), 0);
        OriginalAt<T_Void>(O_DONE)(OModule());
    } else {
        g_vertexAnimModule.FreeMissionData(false);
        g_vertexAnimModule.Done();
    }
    Started() = 0;
    SetRole(role);
    for (uint8_t *p : b.testPlayers) {
        bool listed = false;
        for (S_VertexAnimPlayer *q : Players())
            listed = listed || reinterpret_cast<uint8_t *>(q) == p;
        if (!listed && p) {
            if (g_side)
                OriginalAt<T_Delete>(O_DELETE)(p);
            else
                delete reinterpret_cast<S_VertexAnimPlayer *>(p);
        }
    }
    b = S_VaBuilt();
}

uint8_t *g_options[2];
void SetUpVaAnswers()
{
    g_answers["C_GameProfile::GetDetailSettings"] = [](const std::vector<uint32_t> &) {
        return reinterpret_cast<uint32_t>(g_options[g_side]);
    };
    g_answers["C_PlayerOptions::IsEnabled"] = [](const std::vector<uint32_t> &a) {
        return uint32_t(a[1] == 1 && g_options[g_side][0x40] != 0);
    };
    g_answers["I3D_mesh::GetLevel"] = [](const std::vector<uint32_t> &a) {
        const int level = int(a[1]);
        return level >= 0 && level < VA_LEVELS ? *reinterpret_cast<uint32_t *>(a[0] + 0x10 + 4 * uint32_t(level)) : 0u;
    };
    g_answers["I3D_mesh_level::GetVertices"] = [](const std::vector<uint32_t> &a) {
        return *reinterpret_cast<uint32_t *>(a[0] + 0x10);
    };
}

// ---- the dumps ----
uint32_t Hash(const void *p, size_t n, uint32_t h = 2166136261u)
{
    const uint8_t *b = static_cast<const uint8_t *>(p);
    for (size_t i = 0; i < n; ++i)
        h = (h ^ b[i]) * 16777619u;
    return h;
}
// A vertex's word, a NaN as one NaN: of two NaN terms the x87 keeps the larger payload, SSE the first operand.
uint32_t VertexWord(const float *x)
{
    uint32_t u;
    std::memcpy(&u, x, 4);
    return (u & 0x7F800000u) == 0x7F800000u && (u & 0x007FFFFFu) ? 0x7FC00000u : u;
}
uint32_t VerticesHash(const float *x, size_t n)
{
    uint32_t h = 2166136261u;
    for (size_t i = 0; i < n; ++i) {
        const uint32_t u = VertexWord(&x[i]);
        h = Hash(&u, 4, h);
    }
    return h;
}
std::string BitsText(const float *x, int n)
{
    std::string s;
    for (int i = 0; i < n; ++i)
        s += F(i ? " %08x" : "%08x", VertexWord(&x[i]));
    return s;
}
std::string NameText(const uint8_t *name, size_t n)
{
    std::string s;
    for (size_t i = 0; i < n && name[i]; ++i)
        s += name[i] >= 32 && name[i] < 127 ? char(name[i]) : '?';
    return s;
}
std::string FrameName(const void *frame)
{
    if (!frame)
        return "null";
    for (const S_FakeFrame &f : W().frames)
        if (f.bytes == frame)
            return f.name;
    return "?";
}
std::string StateText()
{
    std::string s = F("started %d sort %u", Started(), SortTime());
    const std::vector<S_VertexAnimation *> anims = Animations();
    s += F(" | anims %d:", int(anims.size()));
    for (const S_VertexAnimation *a : anims) {
        s += F(" [%s last %d levels %d counts", NameText(reinterpret_cast<const uint8_t *>(a->name), 0x14).c_str(),
               a->lastFrame, a->levelCount);
        uint32_t h = 2166136261u;
        for (int l = 0; l < a->levelCount; ++l)
            s += F(" %d", a->vertexCounts[l]);
        for (int f = 0; f <= a->lastFrame; ++f)
            for (int l = 0; l < a->levelCount; ++l)
                h = Hash(a->frames[f][l], size_t(a->vertexCounts[l]) * 32, h);
        s += F(" data %08x]", h);
    }
    const std::vector<S_VertexAnimPlayer *> players = Players();
    s += F(" | players %d:", int(players.size()));
    for (const S_VertexAnimPlayer *p : players) {
        const uint8_t *b = reinterpret_cast<const uint8_t *>(p);
        int anim = -1;
        for (size_t i = 0; i < anims.size(); ++i)
            if (anims[i] == p->animation)
                anim = int(i);
        s += F(" [max %d %s start %d frame %d next %d time %d ft %d pp %u back %u stop %u loop %u distant %d anim %s "
               "cull %d]",
               p->maxLevel, FrameName(p->visual).c_str(), p->startFrame, p->frame, p->nextFrame, p->time, p->frameTime,
               unsigned(b[0x1C]), unsigned(b[0x1D]), unsigned(b[0x1E]), unsigned(b[0x1F]), p->distant,
               p->animation ? (anim >= 0 ? F("%d", anim).c_str() : "other") : "null", p->cull);
    }
    return s;
}
void VerticesText(std::vector<std::string> &out, const std::vector<std::string> &before)
{
    const S_VaBuilt &b = g_vaBuilt[g_side];
    for (size_t i = 0; i < b.buffers.size(); ++i) {
        const float *x = reinterpret_cast<const float *>(b.buffers[i]);
        const std::string line = F("  vertices %d.%d %08x: ", int(i / VA_LEVELS), int(i % VA_LEVELS),
                                   VerticesHash(x, b.sizes[i] / 4)) + BitsText(x, 12);
        // (Only a level that changed since the last step.)
        if (i >= before.size() || before[i] != line)
            out.push_back(line);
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
            std::printf("va_diff: HANG in %s (%s)\n", g_current.c_str(), g_case);
            // (Where the main thread is: its EIP and the stack's words that look like the original's or the test's
            // code: return addresses, mostly.)
            if (g_mainThread && SuspendThread(g_mainThread) != DWORD(-1)) {
                CONTEXT ctx = {};
                ctx.ContextFlags = CONTEXT_CONTROL | CONTEXT_INTEGER;
                if (GetThreadContext(g_mainThread, &ctx)) {
                    std::printf("  eip %08lx esp %08lx; code on the stack:", ctx.Eip, ctx.Esp);
                    const uint32_t *sp = reinterpret_cast<const uint32_t *>(ctx.Esp);
                    for (int i = 0; i < 4096; ++i)
                        if ((sp[i] >= 0x00401000u && sp[i] < 0x00800000u) || (sp[i] >= 0x20000000u && sp[i] < 0x21000000u))
                            std::printf(" %08x", sp[i]);
                    std::printf("\n");
                }
            }
            std::fflush(stdout);
            ExitProcess(4);
        }
    }
}

// A player at the list's index (n: a test player not in the list, n ~ size).
S_VertexAnimPlayer *PickPlayer(int n, bool foreign)
{
    const std::vector<S_VertexAnimPlayer *> players = Players();
    if (foreign || players.empty()) {
        const auto &tests = g_vaBuilt[g_side].testPlayers;
        for (uint8_t *p : tests) {
            bool listed = false;
            for (S_VertexAnimPlayer *q : players)
                listed = listed || reinterpret_cast<uint8_t *>(q) == p;
            if (!listed)
                return reinterpret_cast<S_VertexAnimPlayer *>(p);
        }
        return nullptr;
    }
    return players[size_t(n) % players.size()];
}
uint8_t *NewPlayer()
{
    uint8_t *p = g_side ? static_cast<uint8_t *>(OriginalAt<T_New>(O_NEW)(sizeof(S_VertexAnimPlayer)))
                        : reinterpret_cast<uint8_t *>(new S_VertexAnimPlayer);
    // (The original's side: its constructor's values, inlined in LoadPlayers at 0x004744a6; distant and the animation
    // as O_New leaves them, 0. The port's: its own.)
    if (g_side) {
        S_VertexAnimPlayer *q = reinterpret_cast<S_VertexAnimPlayer *>(p);
        q->nextFrame = 1;
        q->frameTime = 250;
        p[0x1F] = 1;                                    // loop
        q->cull = 1;
    }
    return p;
}

std::string RunOp(const S_VaCase &c, const S_VaOp &op)
{
    const bool o = g_side != 0;
    uint8_t *m = OModule();
    C_VertexAnimModule &p = g_vertexAnimModule;
    std::string s = OP_NAMES[op.kind];
    switch (op.kind) {
    case OP_INIT:
    case OP_DONE:
        // (Only without players, the module's or the test's: theirs would point to the freed animations.)
        if (!Players().empty() || !g_vaBuilt[g_side].testPlayers.empty())
            return s + " skipped";
        if (op.kind == OP_INIT)
            o ? OriginalAt<T_Void>(O_INIT)(m) : p.Init();
        else
            o ? OriginalAt<T_Void>(O_DONE)(m) : p.Done();
        return s;
    case OP_LOAD: o ? OriginalAt<T_Int>(O_LOAD)(m, op.a) : p.LoadMissionData(op.a != 0); return s + F(" %d", op.a);
    case OP_FREE: o ? OriginalAt<T_Int>(O_FREE)(m, op.a) : p.FreeMissionData(op.a != 0); return s + F(" %d", op.a);
    case OP_START: o ? OriginalAt<T_Int>(O_START)(m, op.a) : p.StartMission(op.a != 0); return s + F(" %d", op.a);
    case OP_STOP: o ? OriginalAt<T_Int>(O_STOP)(m, op.a) : p.StopMission(op.a != 0); return s + F(" %d", op.a);
    case OP_RESTART:
        o ? OriginalAt<T_Int>(O_RESTART)(m, op.a) : p.RestartMission(op.a != 0);
        return s + F(" %d", op.a);
    case OP_TICK: o ? OriginalAt<T_Int>(O_TICK)(m, op.a) : p.Tick(op.a); return s + F(" %d", op.a);
    case OP_UPDATE: o ? OriginalAt<T_Int>(O_UPDATE)(m, op.a) : p.Update(op.a); return s + F(" %d", op.a);
    case OP_REMOVE: {
        S_VertexAnimPlayer *player = PickPlayer(op.a, op.b % 5 == 0);
        const bool destroy = op.c % 3 != 0;
        if (!player)
            return s + " none";
        // (The test keeps the players the module does not own: one taken out of the list and not destroyed is the
        // test's from now on, freed at the case's end.)
        auto &tests = g_vaBuilt[g_side].testPlayers;
        bool listed = false;
        for (S_VertexAnimPlayer *q : Players())
            listed = listed || q == player;
        if (listed && !destroy)
            tests.push_back(reinterpret_cast<uint8_t *>(player));
        const std::string name = F(" %s destroy %d", FrameName(player->visual).c_str(), int(destroy));
        o ? OriginalAt<T_Remove>(O_REMOVE)(m, player, destroy) : p.RemovePlayer(player, destroy);
        return s + name;
    }
    case OP_ADD: {
        const std::vector<S_VertexAnimation *> anims = Animations();
        const auto &frames = g_vaBuilt[g_side].frames;
        if (anims.empty() || frames.empty())
            return s + " none";
        S_VertexAnimation *anim = anims[size_t(op.a) % anims.size()];
        if (anim->lastFrame < 1)
            return s + " none";
        const size_t k = size_t(op.b) % frames.size();
        if (c.visuals[k].frameType != FRAME_VISUAL || c.visuals[k].visualType != I3DVISUAL_OBJECT)
            return s + " none";
        uint8_t *player = NewPlayer();
        S_VertexAnimPlayer *q = reinterpret_cast<S_VertexAnimPlayer *>(player);
        q->maxLevel = op.c % 5 - 1;
        q->frameTime = op.d % 4 == 0 ? 100 : 250;
        q->pingPong = op.d % 3 == 0;
        q->loop = op.e % 4 != 0;
        q->cull = op.e % 3 == 0 ? 0 : 1;
        // (Now and then no animation: Update and Reset do nothing; or, kept out, never Init: Reset without a visual.)
        if (op.e % 11 == 0)
            anim = nullptr;
        const bool bare = op.e % 13 == 0;
        if (!bare && o)
            OriginalAt<T_PlayerInit>(O_PLAYER_INIT)(player, frames[k], anim);
        else if (!bare)
            q->Init(AsFrame(frames[k]), anim);
        // (Added to the list now and then not: a foreign player for RemovePlayer and Reset.)
        if (op.c % 7 == 0 || bare) {
            g_vaBuilt[g_side].testPlayers.push_back(player);
            return s + F(" %d on %s (kept out)", int(size_t(op.a) % anims.size()), c.visuals[k].name.c_str());
        }
        if (o) {
            void *const value = player;
            OriginalAt<T_Insert>(O_INSERT)(m + 0x20, *reinterpret_cast<void **>(m + 0x28), 1, &value);
        } else {
            p.AddPlayer(q);
        }
        return s + F(" %d on %s", int(size_t(op.a) % anims.size()), c.visuals[k].name.c_str());
    }
    case OP_RESET: {
        S_VertexAnimPlayer *player = PickPlayer(op.a, op.b % 5 == 0);
        if (!player)
            return s + " none";
        o ? OriginalAt<T_Void>(O_RESET)(player) : player->Reset();
        return s + " " + FrameName(player->visual);
    }
    case OP_POKE: {
        S_VertexAnimPlayer *player = PickPlayer(op.a, false);
        if (!player || !player->animation)
            return s + " none";
        uint8_t *b = reinterpret_cast<uint8_t *>(player);
        const int last = player->animation->lastFrame;
        switch (op.b % 8) {
        case 0: b[0x1F] = uint8_t(op.c % 2); break;                     // loop
        case 1: b[0x1E] = uint8_t(op.c % 2); break;                     // stopped
        case 2: player->cull = op.c % 3; break;
        case 3: player->maxLevel = op.c % 5 - 1; break;
        case 4: {                                                       // the time, the frame's
            static const int times[] = {0, 1, 99, 100, 249, 250, 251, 16777217, 33554431, 0x7FFFFF00, -5};
            player->time = times[op.c % 11];
            if (op.d % 3 == 0)
                player->frameTime = times[op.d % 11];
            break;
        }
        default: {                                                      // frames a play can reach
            const bool pingPong = b[0x1C] != 0;
            int f = op.c % (last + 1);
            if (!pingPong) {
                b[0x1D] = 0;
                player->frame = f;
                player->nextFrame = f + 1 > last ? 0 : f + 1;
            } else if (op.d % 2 && f >= 1) {
                b[0x1D] = 1;
                player->frame = f;
                player->nextFrame = f - 1;
            } else {
                if (f >= last)
                    f = last - 1;
                b[0x1D] = 0;
                player->frame = f;
                player->nextFrame = f + 1;
            }
            break;
        }
        }
        return s + F(" %d %d", op.b % 8, op.c % 11);
    }
    case OP_ROLE:
        if (op.a % 2)
            SetRole(g_gameRole & GAME_ROLE_CLIENT ? 0u : uint32_t(GAME_ROLE_CLIENT));
        else
            g_options[g_side][0x40] = uint8_t(!g_options[g_side][0x40]);
        return s + F(" client %d detail %d", int((g_gameRole & GAME_ROLE_CLIENT) != 0), int(g_options[g_side][0x40]));
    case OP_STAMP: {
        int &stamp = *reinterpret_cast<int *>(W().scene + 0x11C);
        const auto &frames = g_vaBuilt[g_side].frames;
        if (op.a % 2 || frames.empty())
            ++stamp;
        else
            *reinterpret_cast<int *>(frames[size_t(op.b) % frames.size()] + 0x11C) = stamp;
        return s;
    }
    case OP_MOVE: {
        const auto &frames = g_vaBuilt[g_side].frames;
        uint8_t *camera = *reinterpret_cast<uint8_t **>(W().scene + 0x15C);
        uint8_t *f = op.a % 3 == 0 || frames.empty() ? camera : frames[size_t(op.b) % frames.size()];
        S_matrix &lm = AsFrame(f)->m_localMatrix;
        lm.m[3][0] += float(op.c % 4001 - 2000) * 0.1f;
        lm.m[3][2] += float(op.d % 4001 - 2000) * 0.1f;
        AsFrame(f)->m_frameFlags &= ~uint32_t(FRMFLAGS_WMATRIX_VALID);
        return s + " " + FrameName(f);
    }
    }
    return s;
}

int g_vaShow;
void RunVaCase(const S_VaCase &c)
{
    g_caseStart = GetTickCount();
    ++g_vaCases;
    g_holdFrees = true;
    g_current = F("case %d", g_vaCases);
    const uint32_t worldSeed = U32(), fakeBase = U32();
    g_vaVertices = c.defKind == 2 ? 2048 : 64;
    // The files: the case's (in memory), none, or the game's own on disk.
    const std::string defKey = Lower("Tables\\Vertanim.def"), binKey = Lower("Missions\\AFRICA1\\Vertanim.bin");
    g_overrides.erase(defKey);
    g_overrides.erase(binKey);
    g_cache.erase(defKey);
    g_cache.erase(binKey);
    if (c.defKind == 0)
        g_overrides[defKey] = c.def;
    else if (c.defKind == 1)
        g_cache[defKey] = std::string("\x01missing", 8);
    if (c.binKind == 0)
        g_overrides[binKey] = c.bin;
    else if (c.binKind == 1)
        g_cache[binKey] = std::string("\x01missing", 8);
    if (const char *dump = std::getenv("HD2_VA_DUMP_BIN")) {
        FILE *f = std::fopen(dump, "wb");
        std::fwrite(c.bin.data(), 1, c.bin.size(), f);
        std::fclose(f);
    }
    g_vaRealDef += c.defKind == 2;
    g_vaRealBin += c.binKind == 2;
    S_Result r;
    for (int side = 1; side >= 0; --side) {
        g_side = side;
        FreeWorld(side);
        BuildWorld(side, worldSeed);
        g_case = "";
        if (c.wide != 0.0f) {
            uint8_t *camera = *reinterpret_cast<uint8_t **>(W().scene + 0x15C);
            const float aspect = *reinterpret_cast<float *>(camera + 0x138);
            *reinterpret_cast<float *>(camera + 0x120) = 2.0f * std::atan(c.wide * aspect);
        }
        BuildVa(c);
        g_options[side] = Block(0x100);
        Name(g_options[side], "options");
        g_options[side][0x40] = uint8_t(c.detail);
        SetRole(c.client ? uint32_t(GAME_ROLE_CLIENT) : 0u);
        SortTime() = c.sortTime;
        Started() = 0;
        g_fakeBase = fakeBase;
        g_fakeCount = 0;
        g_log[side].clear();
        g_opened.clear();
        std::srand(c.randSeed);
        std::vector<std::string> &out = side ? r.orig : r.port;
        std::vector<std::string> before;
        // (The visuals' places and sizes on screen, as the test works them out: shown with HD2_VA_SHOW.)
        if (g_vaShow) {
            const S_vector eye = EyeOf();
            const float scale = ScaleOf();
            for (size_t k = 0; k < c.visuals.size(); ++k) {
                const S_vector pos = AsFrame(g_vaBuilt[side].frames[k])->GetWorldPos();
                const S_vector d = pos - eye;
                const float distance = LengthOf(d.z * d.z + d.y * d.y + d.x * d.x);
                out.push_back(F("visual %s place %d distance %s size %s scale %s", c.visuals[k].name.c_str(),
                                c.visuals[k].place, FloatText(distance).c_str(),
                                FloatText(1.7f / (scale * distance + scale * distance)).c_str(),
                                FloatText(scale).c_str()));
            }
        }
        g_case = SIDE_NAMES[side];
        VerticesText(before, {});
        for (const S_VaOp &op : c.ops) {
            ++g_vaOps;
            static const bool trace = std::getenv("HD2_VA_TRACE") != nullptr;
            if (trace)
                std::printf("trace %s op %s\n", SIDE_NAMES[side], OP_NAMES[op.kind]);
            out.push_back(RunOp(c, op));
            for (const std::string &s : g_opened)
                out.push_back("  open " + s);
            g_opened.clear();
            for (const std::string &s : g_log[side]) {
                out.push_back("  call " + s);
                g_vaBlends += side == 0 && s.compare(0, 30, "I3D_mesh_level::UnlockVertices") == 0;
            }
            g_log[side].clear();
            out.push_back("  " + StateText());
            std::vector<std::string> now;
            VerticesText(now, {});
            std::vector<std::string> changed;
            VerticesText(changed, before);
            for (const std::string &s : changed)
                out.push_back(s);
            before = now;
        }
        g_case = "";
        FreeVa();
        g_log[side].clear();
    }
    static const int only = std::getenv("HD2_VA_ONLY") ? std::atoi(std::getenv("HD2_VA_ONLY")) : 0;
    if (g_vaShow && (!only || only == g_vaCases)) {
        std::printf("%s\n", g_current.c_str());
        for (const std::string &s : r.port)
            std::printf("  %s\n", s.c_str());
        if (g_vaShow == 2)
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

void SetUpVa()
{
    SetUpCmd();
    SetUpVaAnswers();
    PatchRandSlots();
    const struct {
        uint32_t at;
        const void *to;
    } redirects[] = {
        {0x007e52d8, reinterpret_cast<const void *>(&O_dbgPrintf)},
        {0x007e562e, reinterpret_cast<const void *>(&O_Atexit)},
        {0x007e53c2, reinterpret_cast<const void *>(&VaAlignedMalloc)},
        {0x007e559c, reinterpret_cast<const void *>(&O_AlignedFree)},
        {0x007e6393, reinterpret_cast<const void *>(&TestRand)},
    };
    for (const auto &x : redirects)
        RedirectOriginal(x.at, x.to);
    // The original's module (its static initialiser never ran): its fields zeroed, its vtable (RestartMission calls
    // StartMission through it).
    uint8_t *m = OModule();
    std::memset(m, 0, 0x30);
    *reinterpret_cast<void **>(m) = OriginalAt<void *>(0x00810060);
}

}  // namespace H

int main()
{
    using namespace H;
    std::puts("va_diff: main");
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
        std::printf("va_diff: no original executable (HD2_ORIGINAL_EXE): nothing to compare with\n");
        return 1;
    }
    _controlfp(0x00020000u, 0x00030000u);                       // _PC_24, _MCW_PC: the game's precision
    if (const char *s = std::getenv("HD2_VA_SEED"))
        g_seed = uint32_t(std::strtoul(s, nullptr, 10)) | 1;
    if (const char *s = std::getenv("HD2_VA_SHOW"))
        g_vaShow = std::atoi(s) ? std::atoi(s) : 1;
    int cases = std::getenv("HD2_VA_QUICK") ? 300 : 1500;
    if (const char *s = std::getenv("HD2_VA_CASES"))
        cases = std::atoi(s);
    new (&reinterpret_cast<C_game *>(g_portGameBuf)->m_missionName) C_str();
    SetUp();
    SetUpVa();
    SetMission("AFRICA1");
    DuplicateHandle(GetCurrentProcess(), GetCurrentThread(), GetCurrentProcess(), &g_mainThread, 0, FALSE,
                    DUPLICATE_SAME_ACCESS);
    CreateThread(nullptr, 0, Watchdog, nullptr, 0, nullptr);
    for (int n = 0; n < cases; ++n)
        RunVaCase(RandomVaCase());
    std::printf("va_diff: %d cases, %d steps, %d blends, %d rand calls, the game's def %d / bin %d, %d calls logged, "
                "%d skipped (overruns), %d checks, %d failures\n",
                g_vaCases, g_vaOps, g_vaBlends, g_randCalls, g_vaRealDef, g_vaRealBin, g_calls[0], g_overruns, checks,
                failures);
    return failures != 0;
}
