// Surface marks part 1: the footprints and blood pools near humans (game/surface_marks.cpp, the original's
// 0x0078a910..0x0078ccf0) against the original executable's. cmd_diff.cpp's world, fakes and call logger are included
// (CMD_DIFF_NO_MAIN); the marks' calls go through sm_calls.s / sm_calls.inc (gen_cmd_calls.py sm). The projectors are
// fake frames of the I3D_projector_visual class (their slots logged; SetIntensity and SetColor answered into the
// visual's fields, read back by the fading and the saves); the textures are IGraph::LoadTexture's (images of the test's,
// a failure at the case's texture); the humans are the actors module's GetHuman (the case's, by id).
//
// Each case starts on each side with the module emptied (Done, Free), the start values (on, the limits, the timers),
// the mission's time (small, past 2^24 ms, near 2^32) and the scene's render stamp. Then the same sequence: Init, Done,
// Clear, Free; footprints put down (NewMark, the projector made when the mark has none, its human (one of six mostly,
// any of the 400), kind, foot, place, angle and sector, AddFootprint); blood pools added and looked for (near the
// pools' edges); Tick (the time moved on: 0 to 3 s, past a footprint's lifetime); the humans' footprints hidden and
// shown; saves loaded back, and made save data loaded (the lists' marks with their fields in any order, unknown
// chunks, the limits, cut short only where a chunk starts after a foreign one (a field cut short reads the original's
// stack), a header cut short, empty files, a chunk never opened); the marks' visuals seen or not (their render stamps),
// their intensity changed; the limits, the role and the detail switch changed. After each step: the module's fields,
// its lists (each mark's fields, its projector's bytes: matrix, rotation, scale, flags, range, intensity, colour,
// stamp), the pool's marks, the human counters, the blood pools, the textures, the saved bytes and the file's position
// after a load, every call made into the game and the engine (not GetHuman: the original asks twice per footprint).
// Once, in SetUp: the original's start values' initialiser (0x007859c0) run and its values compared with the port's;
// FindKind of the materials -10..199 against the original's table.
// MinGW; build_sm.bat; runs sm_diff.exe ("sm_diff: N checks, 0 failures"). Env: HD2_SM_CASES (default 1,500;
// HD2_SM_QUICK: 300), HD2_SM_SEED, HD2_SM_SHOW (1: the port's lines; 2: both), HD2_SM_ONLY (the case shown),
// HD2_SM_TRACE (each step named as it starts), HD2_SM_PROBE (hex save bytes loaded on both sides, the results shown).
#define HARNESS_NAME "sm_diff"
#define CMD_CALLS_INC "sm_calls.inc"
#define CMD_DIFF_NO_MAIN
#include "cmd_diff.cpp"

#include <functional>

#define private public
#define protected public
#include "common/chunk.h"
#include "game/surface_marks.cpp"
#undef protected
#undef private

static_assert(offsetof(S_SurfaceMark, visual) == 0x08, "mark layout");
static_assert(offsetof(S_SurfaceMark, left) == 0x10, "mark layout");

// ---- the port's side of what the marks call and the test provides ----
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

namespace H {

#define OT __attribute__((thiscall))
#define FC __attribute__((fastcall))
int __cdecl O_Atexit(void *) { return 0; }
void *__cdecl O_AlignedMalloc(size_t size, size_t align)
{
    void *p = _aligned_malloc(size ? size : 1, align);
    std::memset(p, 0xCD, size ? size : 1);
    return p;
}
void __cdecl O_AlignedFree(void *p) { _aligned_free(p); }

// ---- the original's module ----
constexpr uint32_t O_NEW_MARK = 0x0078a910, O_INIT = 0x0078a950, O_DONE = 0x0078aa50, O_CLEAR = 0x0078ac30,
                   O_FREE = 0x0078ade0, O_ADD_FOOTPRINT = 0x0078ae70, O_ADD_BLOOD = 0x0078b090,
                   O_IS_BLOOD = 0x0078b160, O_TICK = 0x0078b1d0, O_VISIBLE = 0x0078b5e0, O_SAVE = 0x0078b6a0,
                   O_LOAD = 0x0078bc50, O_LIST_CTOR1 = 0x0078a720, O_LIST_CTOR2 = 0x0078a7e0,
                   O_BLOOD_CTOR = 0x0078a8a0;
constexpr uint32_t O_BLOOD = 0x0098ad18, O_FADING = 0x0098ad28, O_FOOTPRINTS = 0x0098ad38, O_POOL = 0x0098ad44,
                   O_ENABLED = 0x0098ad60, O_CHECK_TIME = 0x0098ad64, O_FADE_TIME = 0x0098ad68,
                   O_COUNTERS = 0x0098a6d8, O_MAX = 0x0084f6b4, O_LIFETIME = 0x0084f6b8, O_UNKNOWN = 0x0084f6bc,
                   O_KINDS = 0x0084f548;
using T_Proc = void(__cdecl *)();
using T_NewMark = S_SurfaceMark *(OT *)(void *, int);
using T_AddFootprint = void(FC *)(S_SurfaceMark *, const S_vector *, float, I3D_frame *);
using T_AddBlood = void(FC *)(const S_vector *);
using T_IsBlood = uint32_t(FC *)(const S_vector *);
using T_Tick = void(FC *)(int);
using T_Visible = void(FC *)(void *, uint32_t);
using T_Chunk = uint32_t(FC *)(C_chunk *);
using T_ListCtor = void(FC *)(uint32_t);

template <typename T> T &O(uint32_t at) { return *OriginalAt<T *>(at); }
uint32_t &Enabled() { return g_side ? O<uint32_t>(O_ENABLED) : g_surfaceMarksEnabled; }
int &MaxPerHuman() { return g_side ? O<int>(O_MAX) : g_maxFootprintsPerHuman; }
int &Lifetime() { return g_side ? O<int>(O_LIFETIME) : g_footprintLifetime; }
int &Unknown4() { return g_side ? O<int>(O_UNKNOWN) : g_unknown84f6bc; }
int &CheckTime() { return g_side ? O<int>(O_CHECK_TIME) : g_detailCheckTime; }
int &FadeTime() { return g_side ? O<int>(O_FADE_TIME) : g_fadeTime; }
uint32_t *Counters() { return g_side ? OriginalAt<uint32_t *>(O_COUNTERS) : g_marksPerHuman; }

// The original's std::list (allocator byte, head node, size; a node: next, prev, value).
std::vector<S_SurfaceMark *> OList(uint32_t at)
{
    std::vector<S_SurfaceMark *> v;
    uint8_t *head = O<uint8_t *>(at + 4);
    for (uint8_t *n = *reinterpret_cast<uint8_t **>(head); n != head; n = *reinterpret_cast<uint8_t **>(n))
        v.push_back(*reinterpret_cast<S_SurfaceMark **>(n + 8));
    return v;
}
std::vector<S_SurfaceMark *> Footprints()
{
    return g_side ? OList(O_FOOTPRINTS) : std::vector<S_SurfaceMark *>(g_footprints.begin(), g_footprints.end());
}
std::vector<S_SurfaceMark *> Fading()
{
    return g_side ? OList(O_FADING) : std::vector<S_SurfaceMark *>(g_fadingMarks.begin(), g_fadingMarks.end());
}
// The pool's free marks, the next one first (the original's: a singly linked list, value then next).
std::vector<S_SurfaceMark *> Pool()
{
    std::vector<S_SurfaceMark *> v;
    if (g_side) {
        for (uint8_t *n = O<uint8_t *>(O_POOL + 4); n; n = *reinterpret_cast<uint8_t **>(n + 4))
            v.push_back(*reinterpret_cast<S_SurfaceMark **>(n));
    } else {
        v.assign(g_freeMarks.rbegin(), g_freeMarks.rend());
    }
    return v;
}
std::vector<S_vector> Blood()
{
    std::vector<S_vector> v;
    if (g_side) {
        const float *p = O<const float *>(O_BLOOD);
        for (int i = 0, n = O<int>(O_BLOOD + 8); i < n; ++i)
            v.push_back(S_vector(p[4 * i], p[4 * i + 1], p[4 * i + 2]));
    } else {
        for (const S_vector4 &b : g_bloodPositions)
            v.push_back(S_vector(b.x, b.y, b.z));
    }
    return v;
}
IImage *KindImage(int k, bool left)
{
    if (g_side)
        return O<IImage *>(O_KINDS + 0x1C * uint32_t(k) + (left ? 0x14u : 0x18u));
    return left ? g_footprintKinds[k].left : g_footprintKinds[k].right;
}

// ---- one case ----
enum {
    OP_INIT, OP_DONE, OP_CLEAR, OP_FREE, OP_STEP, OP_BLOOD, OP_IS_BLOOD, OP_TICK, OP_VISIBLE, OP_SAVE_LOAD, OP_LOAD_MADE,
    OP_SEEN, OP_POKE, OP_COUNT
};
const char *const OP_NAMES[] = {"Init", "Done", "Clear", "Free", "Step", "AddBlood", "IsBloodAt", "Tick",
                                "SetHumanVisible", "SaveLoad", "LoadMade", "Seen", "Poke"};
struct S_SmOp {
    int kind = OP_TICK;
    int a = 0, b = 0, c = 0, d = 0, e = 0;
};
struct S_SmCase {
    bool client = true, detail = true;
    uint32_t enabled = 1;
    int maxPerHuman = 40, lifetime = 40, unknown4 = 500, checkTime = 0, fadeTime = 0;
    uint32_t time = 0;
    int stamp = 7;
    int textureFail = -1;                               // (the LoadTexture call that fails; -1 none)
    uint32_t randSeed = 1;
    std::vector<S_SmOp> ops;
};
int g_smCases, g_smOps, g_smSteps, g_smFaded, g_smLoads;

S_SmCase RandomSmCase()
{
    S_SmCase c;
    c.client = P(0.93);
    c.detail = P(0.85);
    c.enabled = P(0.9) ? 1u : P(0.5) ? 0u : 2u;
    c.maxPerHuman = P(0.8) ? 40 : P(0.5) ? I(0, 6) : I(-2, 100);
    c.lifetime = P(0.8) ? 40 : P(0.5) ? I(0, 6) : I(-3, 50);
    c.unknown4 = P(0.9) ? 500 : I(-1000, 1000);
    c.checkTime = P(0.7) ? 0 : I(-500, 1500);
    c.fadeTime = P(0.7) ? 0 : I(-300, 400);
    c.time = P(0.5) ? uint32_t(I(0, 100000)) : P(0.5) ? 16777216u + uint32_t(I(-50000, 50000))
                                                       : 0xFFFFFFFFu - uint32_t(I(0, 200000));
    c.stamp = P(0.3) ? I(0, 3) : I(1, 1000);
    c.textureFail = P(0.9) ? -1 : I(0, 25);
    c.randSeed = U32();
    if (P(0.95))
        c.ops.push_back({OP_INIT});
    for (int n = I(4, 60); n > 0; --n) {
        S_SmOp op;
        const int r = I(0, 99);
        op.kind = r < 30 ? OP_STEP : r < 50 ? OP_TICK : r < 56 ? OP_BLOOD : r < 62 ? OP_IS_BLOOD : r < 67 ? OP_VISIBLE
                  : r < 73 ? OP_SAVE_LOAD : r < 79 ? OP_LOAD_MADE : r < 87 ? OP_SEEN : r < 94 ? OP_POKE
                  : r < 96 ? OP_CLEAR : r < 97 ? OP_INIT : r < 98 ? OP_DONE : OP_FREE;
        op.a = int(U32() & 0x7FFFFFFF);
        op.b = int(U32() & 0x7FFFFFFF);
        op.c = int(U32() & 0x7FFFFFFF);
        op.d = int(U32() & 0x7FFFFFFF);
        op.e = int(U32() & 0x7FFFFFFF);
        if (op.kind == OP_TICK) {
            static const int deltas[] = {0, 1, 16, 33, 100, 299, 300, 301, 600, 1000, 1400, 1401, 3000, 40000};
            op.a = P(0.85) ? deltas[I(0, 13)] : P(0.8) ? I(0, 50000) : I(-500, -1);
        }
        c.ops.push_back(op);
    }
    return c;
}

// ---- the world ----
struct S_SmBuilt {
    std::map<int, uint8_t *> humans;                    // (by net id: the case's; the rest none)
    uint8_t *stranger = nullptr;                        // (a block no id names)
    int textureCalls = 0;
};
S_SmBuilt g_smBuilt[2];
const S_SmCase *g_smCase;
uint8_t *g_options[2];

std::string FrameName(const void *frame)
{
    if (!frame)
        return "null";
    for (const S_FakeFrame &f : W().frames)
        if (f.bytes == frame)
            return f.name;
    return NameOf(reinterpret_cast<uint32_t>(frame));
}
// A projector of the test's (a mark's visual; the loads' through CreateVisual).
uint8_t *MakeProjector(float intensity, int stampBack)
{
    uint8_t *b = NewFrame(FRAME_VISUAL, F("proj%d", W().created++));
    *reinterpret_cast<void ***>(b) = EngineVtable("I3D_projector_visual");
    W().frames.back().visualType = I3DVISUAL_PROJECTOR;
    AsFrame(b)->m_name = W().frames.back().name.c_str();
    *reinterpret_cast<float *>(b + 0x1E8) = intensity;
    float *color = reinterpret_cast<float *>(b + 0x1F0);
    color[0] = 0.5f;
    color[1] = 0.25f;
    color[2] = 1.0f;
    *reinterpret_cast<int *>(b + 0x11C) = *reinterpret_cast<int *>(W().scene + 0x11C) - stampBack;
    return b;
}
float PickIntensity(int x)
{
    static const float v[] = {1.0f, 1.0f, 1.0f, 1.0f, 0.95f, 0.9f, 0.5f, 0.0f, 2.0f, 0.90000004f};
    return v[x % 10];
}

void SetUpSmAnswers()
{
    g_answers["C_GameProfile::GetDetailSettings"] = [](const std::vector<uint32_t> &) {
        return reinterpret_cast<uint32_t>(g_options[g_side]);
    };
    g_answers["C_PlayerOptions::IsEnabled"] = [](const std::vector<uint32_t> &a) {
        return uint32_t(a[1] == 2 && g_options[g_side][0x40] != 0);
    };
    g_answers["GetIGraph"] = [](const std::vector<uint32_t> &) {
        static uint8_t *igraph[2];
        if (!igraph[g_side]) {
            igraph[g_side] = static_cast<uint8_t *>(std::calloc(1, 0x100));
            *reinterpret_cast<void ***>(igraph[g_side]) = EngineVtable("IGraph");
        }
        Name(igraph[g_side], "igraph");
        return reinterpret_cast<uint32_t>(igraph[g_side]);
    };
    g_extraQuiet.insert("GetIGraph");
    // The textures: each an image of the test's (named by the file), the case's failing one none.
    g_answers["IGraph::LoadTexture"] = [](const std::vector<uint32_t> &a) {
        S_SmBuilt &b = g_smBuilt[g_side];
        if (g_smCase && b.textureCalls++ == g_smCase->textureFail)
            return 0x80004005u;
        uint8_t *image = Block(0x20);
        *reinterpret_cast<void ***>(image) = EngineVtable("IImage");
        Name(image, std::string("image ") + reinterpret_cast<const char *>(a[1]));
        *reinterpret_cast<uint8_t **>(a[4]) = image;
        return 0u;
    };
    g_answers["IImage::Release"] = [](const std::vector<uint32_t> &) { return 0u; };
    g_answers["I3D_driver::CreateVisual"] = [](const std::vector<uint32_t> &a) {
        return reinterpret_cast<uint32_t>(MakeProjector(1.0f, 0));
    };
    g_answers["I3D_projector_visual::SetIntensity"] = [](const std::vector<uint32_t> &a) {
        std::memcpy(reinterpret_cast<uint8_t *>(a[0]) + 0x1E8, &a[1], 4);
        return 0u;
    };
    g_answers["I3D_projector_visual::SetColor"] = [](const std::vector<uint32_t> &a) {
        std::memcpy(reinterpret_cast<uint8_t *>(a[0]) + 0x1F0, reinterpret_cast<const void *>(a[1]), 12);
        return 0u;
    };
    // (Unlogged: the original's SetHumanVisible asks twice for each footprint, the port once; a lookup.)
    g_extraQuiet.insert("C_ActorsModule::GetHuman");
    g_answers["C_ActorsModule::GetHuman"] = [](const std::vector<uint32_t> &a) {
        const auto &humans = g_smBuilt[g_side].humans;
        const auto it = humans.find(int(a[1]));
        return it == humans.end() ? 0u : reinterpret_cast<uint32_t>(it->second);
    };
}

// ---- the dumps ----
std::string Hex(const std::string &bytes)
{
    std::string hex;
    for (unsigned char ch : bytes)
        hex += F("%02x", ch);
    return hex;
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
// A projector's bytes: the local matrix, the rotation, the scale (its w is the original's stack), the flags; the
// world matrix when valid; the intensity and the colour.
std::string ProjectorText(const S_SurfaceMark *m)
{
    if (!m->visual)
        return "no visual";
    const uint8_t *b = reinterpret_cast<const uint8_t *>(m->visual);
    const uint32_t flags = AsFrame(const_cast<uint8_t *>(b))->m_frameFlags;
    std::string s = FrameName(b) + " local " + WordsText(b + 0x80, 16) + " rot " + WordsText(b + 0xC0, 4) + " scale " +
                    WordsText(b + 0xD0, 3) + F(" flags %08x", flags);
    if (flags & FRMFLAGS_WMATRIX_VALID)
        s += " world " + WordsText(b + 0x40, 16);
    return s + " range " + WordsText(b + 0x1E4, 1) + " intensity " + WordsText(b + 0x1E8, 1) + " color " + WordsText(b + 0x1F0, 3) +
           F(" stamp %d", *reinterpret_cast<const int *>(b + 0x11C));
}
std::string MarkText(const S_SurfaceMark *m)
{
    return F("[time %u human %d kind %d left %d ", m->time, m->humanId, m->kind, int(m->left)) + ProjectorText(m) + "]";
}
std::string StateText(std::vector<std::string> &out)
{
    std::string s = F("on %u max %d life %d unk %d check %d fade %d", Enabled(), MaxPerHuman(), Lifetime(), Unknown4(),
                      CheckTime(), FadeTime());
    s += " counters";
    const uint32_t *counters = Counters();
    for (int i = 0; i < MARK_COUNTERS; ++i)
        if (counters[i])
            s += F(" %d:%u", i, counters[i]);
    s += " textures";
    for (int k = 0; k < FOOTPRINT_KINDS; ++k)
        s += " " + NameOf(reinterpret_cast<uint32_t>(KindImage(k, true))) + "/" +
             NameOf(reinterpret_cast<uint32_t>(KindImage(k, false)));
    out.push_back("  " + s);
    for (S_SurfaceMark *m : Footprints())
        out.push_back("  footprint " + MarkText(m));
    for (S_SurfaceMark *m : Fading())
        out.push_back("  fading " + MarkText(m));
    std::string pool = "  pool";
    for (S_SurfaceMark *m : Pool())
        pool += " " + FrameName(m->visual);
    out.push_back(pool);
    std::string blood = "  blood";
    for (const S_vector &v : Blood())
        blood += " (" + WordsText(&v, 3) + ")";
    out.push_back(blood);
    return s;
}

// ---- saves ----
struct S_Writer {
    std::string out;
    std::vector<size_t> open;
    std::vector<size_t> starts;                         // (where each chunk starts: the cuts)
    void Begin(uint16_t id)
    {
        starts.push_back(out.size());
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
    void Int(int v) { Raw(&v, 4); }
    void Chunk(uint16_t id, const void *p, size_t n)
    {
        Begin(id);
        Raw(p, n);
        End();
    }
};
struct S_MadeRng {                                      // (the op's own: the same bytes on both sides)
    uint32_t s;
    uint32_t Next()
    {
        s = s * 1103515245u + 12345u;
        return s >> 8;
    }
    int I(int lo, int hi) { return lo + int(Next() % uint32_t(hi - lo + 1)); }
    bool P(double p) { return (Next() & 0xFFFF) < uint32_t(p * 0x10000); }
};
float MadeFloat(S_MadeRng &r)
{
    static const float v[] = {0.0f, 0.5f, 1.0f, -1.0f, 2.5f, -3.0f, 10.0f, 0.3f, 1e10f, -0.0f};
    return r.P(0.4) ? v[r.I(0, 9)] : float(r.I(-20000, 20000)) * 0.01f;
}
// A mark's chunks: the time first (it makes the mark), then the rest in any order, now and then one left out (not the
// kind: the original's new mark has none, its pool's the last one's; nor the colour, which ends it, but rarely), an
// unknown one now and then.
void MadeMark(S_Writer &w, S_MadeRng &r)
{
    int v = r.P(0.6) ? r.I(0, 100000) : r.I(-5, 5);
    w.Chunk(1, &v, 4);
    std::vector<int> fields = {2, 3, 4, 5, 6, 7};
    for (size_t i = fields.size(); i > 1; --i)
        std::swap(fields[i - 1], fields[size_t(r.I(0, int(i) - 1))]);
    for (int f : fields) {
        if (f != 3 && r.P(0.08))
            continue;
        switch (f) {
        case 2: v = r.P(0.8) ? r.I(0, 6) : r.I(0, MARK_COUNTERS - 1); w.Chunk(2, &v, 4); break;
        case 3: v = r.I(0, FOOTPRINT_KINDS - 1); w.Chunk(3, &v, 4); break;
        case 4: v = r.P(0.4) ? 0 : r.P(0.7) ? 1 : r.I(-3, 300); w.Chunk(4, &v, 4); break;
        case 5: {
            const float pos[3] = {MadeFloat(r), MadeFloat(r), MadeFloat(r)};
            w.Chunk(5, pos, 12);
            break;
        }
        case 6: {
            float q[4] = {MadeFloat(r), MadeFloat(r), MadeFloat(r), MadeFloat(r)};
            if (r.P(0.5)) {
                q[0] = 1.0f;
                q[1] = q[2] = q[3] = 0.0f;
            }
            w.Chunk(6, q, 16);
            break;
        }
        case 7: {
            const float x = r.P(0.5) ? 1.0f : float(r.I(0, 20)) * 0.05f;
            w.Chunk(7, &x, 4);
            break;
        }
        }
        if (r.P(0.04)) {
            w.Begin(uint16_t(r.I(9, 400)));
            w.Int(r.I(0, 9));
            w.End();
        }
    }
    if (r.P(0.97)) {
        const float color[3] = {MadeFloat(r), MadeFloat(r), MadeFloat(r)};
        w.Chunk(8, color, 12);
    }
}
std::string MadeSave(uint32_t seed)
{
    S_MadeRng r{seed};
    S_Writer w;
    size_t bloodFrom = ~size_t(0), bloodTo = 0;
    w.Begin(r.P(0.97) ? CHUNK_MARKS : 0x34A);
    std::vector<int> parts = {100, 200, 300, 1, 2, 3, 4};
    for (size_t i = parts.size(); i > 1; --i)
        std::swap(parts[i - 1], parts[size_t(r.I(0, int(i) - 1))]);
    for (int p : parts) {
        if (r.P(0.1))
            continue;
        if (p == 100 || p == 200) {
            w.Begin(uint16_t(p));
            for (int n = r.P(0.2) ? 0 : r.I(1, 5); n > 0; --n)
                MadeMark(w, r);
            w.End();
        } else if (p == 300) {
            bloodFrom = w.out.size();
            w.Begin(300);
            for (int n = r.I(0, 5); n > 0; --n) {
                const float pos[3] = {MadeFloat(r), MadeFloat(r), MadeFloat(r)};
                w.Chunk(uint16_t(r.P(0.9) ? 1 : r.I(2, 9)), pos, 12);
            }
            w.End();
            bloodTo = w.out.size();
        } else {
            static const int values[] = {0, 1, 2, 40, 3, -1, 1000, 0x7FFFFFFF};
            const int v = r.P(0.6) ? values[r.I(0, 7)] : r.I(-100, 100);
            w.Chunk(uint16_t(p), &v, 4);
        }
        if (r.P(0.05)) {
            w.Begin(uint16_t(r.I(5, 99)));
            w.End();
        }
    }
    w.End();
    w.Begin(0x3000);
    w.Int(7);
    w.End();
    // Cut short now and then, where a chunk starts, after a foreign chunk put there (or a header short after it): the
    // loops then go on with the last id, the foreign one, each ascending a level. (Not after a field: its id handled
    // again reads the original's stack; nor in the blood list, which adds its stack's place whatever the id.)
    if (r.P(0.08)) {
        std::vector<size_t> starts;
        for (size_t at : w.starts)
            if (at > 0 && (at <= bloodFrom || at >= bloodTo))
                starts.push_back(at);
        if (!starts.empty()) {
            const size_t at = starts[size_t(r.I(0, int(starts.size()) - 1))];
            const std::string rest = w.out.substr(at);
            const uint16_t id = uint16_t(r.P(0.5) ? 0x77 : r.I(9, 99));
            const uint32_t size = 6;
            w.out.resize(at);
            w.Raw(&id, 2);
            w.Raw(&size, 4);
            if (r.P(0.3))
                w.out += rest.substr(0, size_t(r.I(1, 5)));
        }
    }
    return w.out;
}
// Loads a file of these bytes; the answer, the depth after, the chunk that follows.
std::string LoadBytes(const std::string &file, const std::string &bytes)
{
    g_overrides[Lower(file)] = bytes;
    C_chunk in;
    in.Open(file.c_str(), false);
    const uint32_t r = g_side ? OriginalAt<T_Chunk>(O_LOAD)(&in) & 0xFF : uint32_t(SurfaceMarks_Load(in));
    const int depth = in.m_depth;
    if (std::getenv("HD2_SM_PROBE"))
        std::printf("pos %d stack0 %d size %d\n", in.GetPosition(), in.m_stack[0], in.m_fileSize);
    uint16_t after = 0;
    const bool next = in.Descend(after);
    in.Close();
    return F("load %u depth %d next %d %04x", r, depth, int(next), unsigned(after));
}
std::string SaveBytes(std::string &bytes)
{
    const std::string file = "sm_save.sav";
    C_chunk out;
    out.Open(file.c_str(), true);
    const uint32_t r = g_side ? OriginalAt<T_Chunk>(O_SAVE)(&out) & 0xFF : uint32_t(SurfaceMarks_Save(out));
    out.Begin(0x3000);
    out.Write(int(7));
    out.Ascend();
    out.Close();
    FileText(file, bytes);
    return F("save %u ", r) + Hex(bytes);
}

// ---- the steps ----
S_SurfaceMark *PickMark(int n, int which)
{
    const std::vector<S_SurfaceMark *> list = which == 0 ? Footprints() : which == 1 ? Fading() : Pool();
    return list.empty() ? nullptr : list[size_t(n) % list.size()];
}
S_vector PickPlace(const S_SmOp &op)
{
    const std::vector<S_vector> blood = Blood();
    if (!blood.empty() && op.c % 3) {
        // Near a pool: on its edges (0.42, 0.2 off, either side, a float in or out) or inside.
        S_vector p = blood[size_t(op.d) % blood.size()];
        const int axis = op.e % 3, how = (op.e / 3) % 5;
        float &x = axis == 0 ? p.x : axis == 1 ? p.y : p.z;
        const float reach = axis == 1 ? 0.2f : 0.42f, sign = (op.e / 15) % 2 ? -1.0f : 1.0f;
        volatile float edge = x + sign * reach;
        x = how == 0 ? edge : how == 1 ? std::nextafter(float(edge), x) : how == 2 ? std::nextafter(float(edge), sign * 1e30f)
            : how == 3 ? x + sign * 0.1f : x;
        return p;
    }
    return S_vector(float(op.c % 2001 - 1000) * 0.05f, float(op.d % 201 - 100) * 0.05f, float(op.e % 2001 - 1000) * 0.05f);
}

std::string RunOp(const S_SmCase &c, const S_SmOp &op)
{
    const bool o = g_side != 0;
    std::string s = OP_NAMES[op.kind];
    S_SmBuilt &b = g_smBuilt[g_side];
    switch (op.kind) {
    case OP_INIT: o ? OriginalAt<T_Proc>(O_INIT)() : SurfaceMarks_Init(); return s;
    case OP_DONE: o ? OriginalAt<T_Proc>(O_DONE)() : SurfaceMarks_Done(); return s;
    case OP_CLEAR: o ? OriginalAt<T_Proc>(O_CLEAR)() : SurfaceMarks_Clear(); return s;
    case OP_FREE: o ? OriginalAt<T_Proc>(O_FREE)() : SurfaceMarks_Free(); return s;
    case OP_STEP: {
        ++g_smSteps;
        if (op.e % 23 == 0) {                           // (no mark: nothing done)
            const S_vector pos(1.0f, 2.0f, 3.0f);
            o ? OriginalAt<T_AddFootprint>(O_ADD_FOOTPRINT)(nullptr, &pos, 0.5f, nullptr)
              : SurfaceMarks_AddFootprint(nullptr, pos, 0.5f, nullptr);
            return s + " no mark";
        }
        S_SurfaceMark *m = o ? OriginalAt<T_NewMark>(O_NEW_MARK)(OriginalAt<void *>(O_POOL), 1) : SurfaceMarks_NewMark(1);
        if (!m->visual)
            m->visual = AsFrame(MakeProjector(PickIntensity(op.a), op.a % 7 == 0 ? 1 : op.a % 11 == 0 ? 2 : 0));
        m->humanId = op.b % 10 < 8 ? op.b % 6 : op.b % MARK_COUNTERS;
        m->kind = op.c % FOOTPRINT_KINDS;
        m->left = op.c / FOOTPRINT_KINDS % 2 != 0;
        const S_vector pos = PickPlace(op);
        static const float angles[] = {0.0f, 1.5707964f, -0.7853982f, 3.1415927f, 2.3561945f, 0.1f};
        const float angle = op.d % 3 ? angles[op.d % 6] : float(op.d % 6284 - 3142) * 0.001f;
        I3D_frame *sector = op.e % 3 ? nullptr : AsFrame(W().frames[size_t(op.e) % W().frames.size()].bytes);
        o ? OriginalAt<T_AddFootprint>(O_ADD_FOOTPRINT)(m, &pos, angle, sector)
          : SurfaceMarks_AddFootprint(m, pos, angle, sector);
        return s + F(" human %d kind %d left %d at %s angle %s sector %s", m->humanId, m->kind, int(m->left),
                     WordsText(&pos, 3).c_str(), FloatText(angle).c_str(), FrameName(sector).c_str());
    }
    case OP_BLOOD: {
        const S_vector pos = PickPlace(op);
        o ? OriginalAt<T_AddBlood>(O_ADD_BLOOD)(&pos) : SurfaceMarks_AddBlood(pos);
        return s + " " + WordsText(&pos, 3);
    }
    case OP_IS_BLOOD: {
        S_SmOp close = op;
        close.c = op.c % 5 ? 1 : 0;
        const S_vector pos = PickPlace(close);
        const uint32_t r = o ? OriginalAt<T_IsBlood>(O_IS_BLOOD)(&pos) & 0xFF : uint32_t(SurfaceMarks_IsBloodAt(pos));
        return s + " " + WordsText(&pos, 3) + F(" -> %u", r);
    }
    case OP_TICK: {
        uint32_t &time = *reinterpret_cast<uint32_t *>((o ? g_origGame : g_portGameBuf) + 0x28);
        if (op.b % 4)
            time += uint32_t(op.a);
        o ? OriginalAt<T_Tick>(O_TICK)(op.a) : SurfaceMarks_Tick(op.a);
        return s + F(" %d time %u", op.a, time);
    }
    case OP_VISIBLE: {
        const int id = op.a % 8;
        const auto it = b.humans.find(id);
        uint8_t *human = op.b % 4 == 0 ? nullptr : op.b % 4 == 1 ? b.stranger : it == b.humans.end() ? nullptr : it->second;
        const bool hide = op.c % 2 != 0;
        o ? OriginalAt<T_Visible>(O_VISIBLE)(human, hide) : SurfaceMarks_SetHumanVisible(reinterpret_cast<C_Human *>(human), hide);
        return s + " " + NameOf(reinterpret_cast<uint32_t>(human)) + F(" hide %d", int(hide));
    }
    case OP_SAVE_LOAD: {
        if (op.b % 17 == 0) {                           // (a chunk not open: both refused, the load's Clear done)
            C_chunk closed;
            const uint32_t saved = o ? OriginalAt<T_Chunk>(O_SAVE)(&closed) & 0xFF : uint32_t(SurfaceMarks_Save(closed));
            const uint32_t loaded = o ? OriginalAt<T_Chunk>(O_LOAD)(&closed) & 0xFF : uint32_t(SurfaceMarks_Load(closed));
            return s + F(" closed: save %u load %u", saved, loaded);
        }
        std::string bytes;
        s += " " + SaveBytes(bytes);
        if (op.a % 4)
            s += " " + LoadBytes("sm_load.sav", bytes);
        return s;
    }
    case OP_LOAD_MADE: {
        ++g_smLoads;
        std::string bytes = MadeSave(uint32_t(op.a));
        if (op.b % 19 == 0)                             // (empty, or a header short)
            bytes.resize(std::min(bytes.size(), size_t(op.c % 6)));
        return s + " " + Hex(bytes) + " " + LoadBytes("sm_made.sav", bytes);
    }
    case OP_SEEN: {
        // A mark's projector drawn in the last frame or not; or the scene's stamp moved on.
        int &stamp = *reinterpret_cast<int *>(W().scene + 0x11C);
        if (op.a % 4 == 0) {
            stamp += op.b % 3;
            return s + F(" scene %d", stamp);
        }
        S_SurfaceMark *m = PickMark(op.b, op.c % 5 == 0 ? 1 : 0);
        if (!m || !m->visual)
            return s + " none";
        *reinterpret_cast<int *>(reinterpret_cast<uint8_t *>(m->visual) + 0x11C) = stamp - op.d % 3;
        return s + " " + FrameName(m->visual) + F(" %d", stamp - op.d % 3);
    }
    case OP_POKE:
        switch (op.a % 6) {
        case 0: {
            S_SurfaceMark *m = PickMark(op.b, op.c % 2);
            if (!m || !m->visual)
                return s + " none";
            const float x = PickIntensity(op.d);
            std::memcpy(reinterpret_cast<uint8_t *>(m->visual) + 0x1E8, &x, 4);
            return s + " intensity " + FrameName(m->visual) + " " + FloatText(x);
        }
        case 1: MaxPerHuman() = op.b % 5 ? op.b % 8 : 40; return s + F(" max %d", MaxPerHuman());
        case 2: Lifetime() = op.b % 5 ? op.b % 8 : 40; return s + F(" lifetime %d", Lifetime());
        case 3:
            g_options[g_side][0x40] = uint8_t(!g_options[g_side][0x40]);
            return s + F(" detail %d", int(g_options[g_side][0x40]));
        case 4:
            SetRole(g_gameRole & GAME_ROLE_CLIENT ? 0u : uint32_t(GAME_ROLE_CLIENT));
            return s + F(" client %d", int((g_gameRole & GAME_ROLE_CLIENT) != 0));
        default: {
            uint32_t &time = *reinterpret_cast<uint32_t *>((o ? g_origGame : g_portGameBuf) + 0x28);
            time = op.b % 3 ? time + uint32_t(op.c % 100000) : uint32_t(op.c) * 3u;
            return s + F(" time %u", time);
        }
        }
    }
    return s;
}

// The module emptied (as the client: Done and Free act then), its timers and counters as a new mission's.
void ResetSm()
{
    const uint32_t role = g_gameRole;
    SetRole(GAME_ROLE_CLIENT);
    g_case = "";
    if (g_side) {
        OriginalAt<T_Proc>(O_DONE)();
        OriginalAt<T_Proc>(O_FREE)();
    } else {
        SurfaceMarks_Done();
        SurfaceMarks_Free();
    }
    std::memset(Counters(), 0, 4 * MARK_COUNTERS);
    SetRole(role);
}

volatile DWORD g_caseStart;
DWORD WINAPI Watchdog(void *)
{
    for (;;) {
        Sleep(1000);
        const DWORD start = g_caseStart;
        if (start && GetTickCount() - start > 60000) {
            std::printf("sm_diff: HANG in %s (%s)\n", g_current.c_str(), g_case);
            std::fflush(stdout);
            ExitProcess(4);
        }
    }
}

int g_smShow;
void RunSmCase(const S_SmCase &c)
{
    g_caseStart = GetTickCount();
    ++g_smCases;
    g_holdFrees = true;
    g_current = F("case %d", g_smCases);
    g_smCase = &c;
    const uint32_t worldSeed = U32(), fakeBase = U32();
    S_Result r;
    for (int side = 1; side >= 0; --side) {
        g_side = side;
        FreeWorld(side);
        BuildWorld(side, worldSeed);
        g_case = "";
        S_SmBuilt &b = g_smBuilt[side];
        b = S_SmBuilt();
        for (int id = 0; id < 8; ++id)
            if ((c.randSeed >> id) & 1 || id == 0) {
                b.humans[id] = Block(0x40);
                Name(b.humans[id], F("human %d", id));
            }
        b.stranger = Block(0x40);
        Name(b.stranger, "stranger");
        g_options[side] = Block(0x100);
        Name(g_options[side], "options");
        g_options[side][0x40] = uint8_t(c.detail);
        *reinterpret_cast<int *>(W().scene + 0x11C) = c.stamp;
        SetGameField(0x28, c.time);
        ResetSm();
        Enabled() = c.enabled;
        MaxPerHuman() = c.maxPerHuman;
        Lifetime() = c.lifetime;
        Unknown4() = c.unknown4;
        CheckTime() = c.checkTime;
        FadeTime() = c.fadeTime;
        SetRole(c.client ? uint32_t(GAME_ROLE_CLIENT) : 0u);
        g_fakeBase = fakeBase;
        g_fakeCount = 0;
        g_log[side].clear();
        g_opened.clear();
        std::srand(c.randSeed);
        std::vector<std::string> &out = side ? r.orig : r.port;
        g_case = SIDE_NAMES[side];
        for (const S_SmOp &op : c.ops) {
            ++g_smOps;
            static const bool trace = std::getenv("HD2_SM_TRACE") != nullptr;
            if (trace)
                std::printf("trace %s op %s\n", SIDE_NAMES[side], OP_NAMES[op.kind]);
            out.push_back(RunOp(c, op));
            for (const std::string &s : g_opened)
                out.push_back("  open " + s);
            g_opened.clear();
            for (const std::string &s : g_log[side]) {
                out.push_back("  call " + s);
                g_smFaded += side == 0 && s.compare(0, 34, "I3D_projector_visual::SetIntensity") == 0;
            }
            g_log[side].clear();
            StateText(out);
        }
        g_case = "";
        ResetSm();
        g_log[side].clear();
    }
    g_smCase = nullptr;
    static const int only = std::getenv("HD2_SM_ONLY") ? std::atoi(std::getenv("HD2_SM_ONLY")) : 0;
    if (g_smShow && (!only || only == g_smCases)) {
        std::printf("%s\n", g_current.c_str());
        for (const std::string &s : r.port)
            std::printf("  %s\n", s.c_str());
        if (g_smShow == 2)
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

// The start values (before any case): the port's against the original's data.
void CompareStartValues()
{
    std::string values[2];
    for (int side = 0; side < 2; ++side) {
        g_side = side;
        values[side] = F("on %u max %d life %d unk %d check %d fade %d", Enabled(), MaxPerHuman(), Lifetime(),
                         Unknown4(), CheckTime(), FadeTime());
    }
    ++checks;
    if (values[0] != values[1]) {
        ++failures;
        std::printf("FAIL start values: port %s, original %s\n", values[0].c_str(), values[1].c_str());
    }
}

void SetUpSm()
{
    // (The start values' static initialiser, 0x007859c0: 1, 30, 30, 500 over the data's 40s.)
    OriginalAt<T_Proc>(0x007859c0)();
    CompareStartValues();
    SetUpCmd();
    SetUpSmAnswers();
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
    };
    for (const auto &x : redirects)
        RedirectOriginal(x.at, x.to);
    // The original's static initialisers never ran: the lists' head nodes, the blood array (its growth 8), the pool
    // (its growth 16, no marks yet: the port's makes its first 16 when asked, as the original's after a Free).
    OriginalAt<T_ListCtor>(O_LIST_CTOR1)(0);
    OriginalAt<T_ListCtor>(O_LIST_CTOR2)(0);
    OriginalAt<T_Proc>(O_BLOOD_CTOR)();
    std::memset(OriginalAt<uint8_t *>(O_POOL), 0, 0x18);
    O<int>(O_POOL + 0xC) = 16;
    // The footprint kinds of the ground materials: the port's FindKind against the original's table (its search is
    // inline in the footsteps).
    for (int material = -10; material < 200; ++material) {
        int kind = -1;
        for (int k = 0; k < FOOTPRINT_KINDS && kind < 0; ++k)
            if (O<int>(O_KINDS + 0x1C * uint32_t(k)) == material)
                kind = k;
        ++checks;
        if (SurfaceMarks_FindKind(material) != kind ||
            (kind >= 0 && std::strcmp(OriginalAt<const char *>(O_KINDS + 0x1C * uint32_t(kind) + 4),
                                      g_footprintKinds[kind].prefix) != 0)) {
            ++failures;
            std::printf("FAIL FindKind(%d): port %d, the original's table %d\n", material, SurfaceMarks_FindKind(material),
                        kind);
        }
    }
}

}  // namespace H

int main()
{
    using namespace H;
    std::puts("sm_diff: main");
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
        std::printf("sm_diff: no original executable (HD2_ORIGINAL_EXE): nothing to compare with\n");
        return 1;
    }
    _controlfp(0x00020000u, 0x00030000u);                       // _PC_24, _MCW_PC: the game's precision
    if (const char *s = std::getenv("HD2_SM_SEED"))
        g_seed = uint32_t(std::strtoul(s, nullptr, 10)) | 1;
    if (const char *s = std::getenv("HD2_SM_SHOW"))
        g_smShow = std::atoi(s) ? std::atoi(s) : 1;
    int cases = std::getenv("HD2_SM_QUICK") ? 300 : 1500;
    if (const char *s = std::getenv("HD2_SM_CASES"))
        cases = std::atoi(s);
    new (&reinterpret_cast<C_game *>(g_portGameBuf)->m_missionName) C_str();
    SetUp();
    SetUpSm();
    SetMission("AFRICA1");
    CreateThread(nullptr, 0, Watchdog, nullptr, 0, nullptr);
    if (const char *probe = std::getenv("HD2_SM_PROBE")) {
        std::string bytes;
        for (const char *p = probe; p[0] && p[1]; p += 2)
            bytes += char(std::strtoul(std::string(p, 2).c_str(), nullptr, 16));
        for (int side = 1; side >= 0; --side) {
            g_side = side;
            FreeWorld(side);
            BuildWorld(side, 1);
            SetRole(GAME_ROLE_CLIENT);
            std::printf("%s %s\n", SIDE_NAMES[side], LoadBytes("probe.sav", bytes).c_str());
        }
        return 0;
    }
    for (int n = 0; n < cases; ++n)
        RunSmCase(RandomSmCase());
    std::printf("sm_diff: %d cases, %d steps, %d footprints, %d fading steps, %d made loads, %d calls logged, "
                "%d skipped (overruns), %d checks, %d failures\n",
                g_smCases, g_smOps, g_smSteps, g_smFaded, g_smLoads, g_calls[0], g_overruns, checks, failures);
    return failures != 0;
}
