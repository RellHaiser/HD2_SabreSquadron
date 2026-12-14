// Car effects: the vehicles' particle effects and their emitter pool (game/car_effects.cpp, the original's InitCarEffects
// 0x004d5a50, SetupCarEmitter 0x004d5b10, ReuseCarEmitter 0x004d62c0, FreeCarEffectEmitters 0x004ed0c0,
// UpdateCarEffectEmitters 0x004ed130 and the pool's append 0x004ecff0) against the original executable's. cmd_diff.cpp's
// world, fakes and call logger are included (CMD_DIFF_NO_MAIN); the effects' calls go through ce_calls.s / ce_calls.inc
// (gen_cmd_calls.py ce). The emitters' visuals are fake frames of the I3D_particle_visual class (their slots logged;
// SetTexture, AddKey, RemoveKey, SetEmitting, Tick and LinkTo answered into the visual's fields: the texture's file name
// +0x1F0, the keys +0x1F4 / +0x1FC, the particles +0x220, the test's emitting flag +0x238); the textures are
// IGraph::LoadTexture's (images of the test's, named by the file; "" and "bad..." files and the case's failing call
// fail). Both sides read one effects table (the case's, at the same address: the colours' pointers compare equal).
//
// Each case makes the table (0 to 12 effects; textures shared by several effects or not, with or without an alpha file
// of 0 to 9 characters; texture rectangles shared, equal or NaN; the properties' ints and floats, NaN, infinities, -0,
// denormals and values past 2^31 among them (the truncated one)), then on each side, from an empty pool, the same
// sequence: InitCarEffects, FreeCarEffectEmitters, UpdateCarEffectEmitters (0 to 1,000 ms, negative), SetupCarEmitter
// (a pool emitter or one of the test's; any effect, past the count), ReuseCarEmitter (a pool slot with a visual; any
// effect), an emitter taken by a vehicle (linked under a world frame, its particles set), let go (stopping), poked
// (active, stopping, the particles, emitting), the table changed (the count, a texture renamed). After each step: the
// pool (each emitter's velocities but their w, visual, effect and flags) and each emitter visual's state (references,
// parent, flags, scale but its w, rotation, texture, keys, particles, emitting), the test's emitters likewise, the
// answers, every call made into the engine (SetRenderState's values, the keys AddKey copies).
//
// Not given: signalling NaNs in the table's floats (the original's FLD / FSTP quiets them; the game's table is parsed
// text). Not compared: the emitters' velocity w and the visuals' scale w (the original's stack); the pool's capacity.
// MinGW; build_ce.bat; runs ce_diff.exe ("ce_diff: N cases ..., N checks, 0 failures"). Env: HD2_CE_CASES (default
// 1,500; HD2_CE_QUICK: 300), HD2_CE_SEED, HD2_CE_SHOW (1: the port's lines; 2: both), HD2_CE_ONLY (the case shown),
// HD2_CE_TRACE (each step named as it starts).
#define HARNESS_NAME "ce_diff"
#define CMD_CALLS_INC "ce_calls.inc"
#define CMD_DIFF_NO_MAIN
#include "cmd_diff.cpp"

#include <deque>
#include <regex>
#include <functional>

#define private public
#define protected public
#include "game/car_effects.cpp"
#undef protected
#undef private

static_assert(offsetof(S_CarEmitter, visual) == 0x20, "emitter layout");
static_assert(offsetof(S_CarEmitter, effect) == 0x24, "emitter layout");
static_assert(offsetof(S_CarEmitter, active) == 0x28, "emitter layout");
static_assert(offsetof(S_CarEmitter, stopping) == 0x29, "emitter layout");
static_assert(sizeof(I3D_emitter_key) == 0x34, "key layout");

// ---- the port's side of what the effects call and the test provides ----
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

// ---- the original's effects ----
constexpr uint32_t O_INIT = 0x004d5a50, O_SETUP = 0x004d5b10, O_REUSE = 0x004d62c0, O_FREE = 0x004ed0c0,
                   O_UPDATE = 0x004ed130;
constexpr uint32_t O_EFFECTS = 0x0097b9ac, O_EFFECT_COUNT = 0x0097b9b0, O_POOL = 0x0089bd50;
using T_Init = uint32_t(__cdecl *)();
using T_Proc = void(__cdecl *)();
using T_Setup = uint32_t(FC *)(void *, uint32_t);
using T_Reuse = int(FC *)(int, uint32_t);
using T_Update = void(FC *)(int);

template <typename T> T &O(uint32_t at) { return *OriginalAt<T *>(at); }
template <class T> T &Ref(void *p, uint32_t off) { return *reinterpret_cast<T *>(static_cast<uint8_t *>(p) + off); }
uint32_t &EffectCount() { return g_side ? O<uint32_t>(O_EFFECT_COUNT) : g_carEffectCount; }
// The pool's emitters (the original's: data, capacity, count, growth).
std::vector<S_CarEmitter *> Pool()
{
    std::vector<S_CarEmitter *> v;
    if (g_side) {
        S_CarEmitter *data = O<S_CarEmitter *>(O_POOL);
        for (int i = 0, n = O<int>(O_POOL + 8); i < n; ++i)
            v.push_back(data + i);
    } else {
        for (S_CarEmitter &e : g_carEmitters)
            v.push_back(&e);
    }
    return v;
}

// ---- one case ----
enum {
    OP_INIT, OP_FREE, OP_UPDATE, OP_SETUP, OP_REUSE, OP_TAKE, OP_LET_GO, OP_POKE, OP_TABLE, OP_COUNT
};
const char *const OP_NAMES[] = {"Init", "Free", "Update", "Setup", "Reuse", "Take", "LetGo", "Poke", "Table"};
struct S_CeOp {
    int kind = OP_UPDATE;
    uint32_t a = 0, b = 0, c = 0, d = 0;
};
struct S_CeCase {
    std::vector<uint8_t> table;                         // (the effects, 0xF0 bytes each)
    uint32_t count = 0;
    int textureFail = -1;                               // (the LoadTexture call that fails; -1 none)
    std::vector<S_CeOp> ops;
};
int g_ceCases, g_ceOps, g_ceSetups, g_ceReuses, g_ceKeys, g_ceFreed;
int g_opCounts[OP_COUNT];

const char *const TEXTURES[] = {"smoke.bmp", "dust.tga", "spark.bmp", "water.bmp", "Smoke.bmp", "bad1.bmp", ""};
const char *const ALPHAS[] = {"", "", "a", "abc", "abcd", "smoke_a.bmp", "alpha.tga"};

// A float of the table: small steps mostly, now and then a special value (no signalling NaNs: not given).
uint32_t TableFloat(bool wide)
{
    static const uint32_t specials[] = {0x7FC00000u, 0xFFC00000u, 0x7FC12345u, 0x7F800000u, 0xFF800000u, 0x80000000u,
                                        0x00000001u, 0x007FFFFFu, 0x4F32D05Eu /* 3e9 */, 0xCF32D05Eu, 0x501502F9u /* 1e10 */,
                                        0x4F000000u /* 2^31 */, 0xCF000000u, 0x4EFFFFFFu, 0x3F7FFFFFu, 0xBF000000u};
    if (wide && P(0.15))
        return specials[I(0, 15)];
    float f = float(I(-40, 40)) * (P(0.5) ? 0.25f : 0.03125f);
    uint32_t u;
    std::memcpy(&u, &f, 4);
    return u;
}
void PutFloat(uint8_t *def, int at, uint32_t bits) { std::memcpy(def + at, &bits, 4); }

void MakeEffect(uint8_t *def, bool empty)
{
    std::memset(def, 0, 0xF0);
    if (empty)
        return;
    std::strcpy(reinterpret_cast<char *>(def), TEXTURES[I(0, 6)]);
    std::strcpy(reinterpret_cast<char *>(def + 0x20), ALPHAS[I(0, 6)]);
    // (Rectangles from a few, shared by effects of a texture; NaN now and then.)
    static const float corners[] = {0.0f, 0.25f, 0.5f, 1.0f};
    for (int k = 0; k < 4; ++k) {
        float f = corners[I(0, 3)];
        uint32_t u;
        std::memcpy(&u, &f, 4);
        if (P(0.03))
            u = 0x7FC00000u;
        PutFloat(def, 0x60 + 4 * k, u);
    }
    for (int at = 0x40; at < 0x60; at += 4)
        PutFloat(def, at, TableFloat(true));
    for (int at = 0x70; at < 0xF0; at += 4) {
        const bool isFloat = (at >= 0x80 && at < 0x90) || (at >= 0xA0 && at < 0xD0) || at == 0xD4;
        uint32_t u = isFloat ? TableFloat(true) : P(0.7) ? uint32_t(I(-3, 20)) : U32();
        PutFloat(def, at, u);
    }
}

S_CeCase RandomCeCase()
{
    S_CeCase c;
    static const uint32_t counts[] = {0, 1, 2, 3, 4, 5, 6, 8, 12};
    c.count = counts[I(0, 8)];
    const uint32_t made = c.count + 2;                  // (room past the count: the table changed)
    c.table.resize(0xF0 * made);
    for (uint32_t i = 0; i < made; ++i)
        MakeEffect(&c.table[0xF0 * i], i == 0 && P(0.7));
    // (Rectangles copied between effects of one texture now and then: several keys selected.)
    for (uint32_t i = 1; i < made; ++i)
        if (P(0.3)) {
            const uint32_t j = uint32_t(I(0, int(made) - 1));
            std::memcpy(&c.table[0xF0 * i], &c.table[0xF0 * j], 0x20);
            std::memcpy(&c.table[0xF0 * i + 0x60], &c.table[0xF0 * j + 0x60], 0x10);
        }
    c.textureFail = P(0.85) ? -1 : I(0, 40);
    if (P(0.9))
        c.ops.push_back({OP_INIT});
    for (int n = I(3, 30); n > 0; --n) {
        S_CeOp op;
        const int r = I(0, 99);
        op.kind = r < 14 ? OP_UPDATE : r < 30 ? OP_SETUP : r < 50 ? OP_REUSE : r < 62 ? OP_TAKE : r < 72 ? OP_LET_GO
                  : r < 82 ? OP_POKE : r < 88 ? OP_TABLE : r < 95 ? OP_INIT : OP_FREE;
        op.a = U32();
        op.b = U32();
        op.c = U32();
        op.d = U32();
        c.ops.push_back(op);
    }
    return c;
}

// ---- the world ----
struct S_CeBuilt {
    int textureCalls = 0;
    std::vector<uint8_t *> emitters;                    // (the test's own, for SetupCarEmitter)
    std::vector<uint8_t *> visuals;                     // (every emitter visual made)
    std::deque<std::string> texts;
};
S_CeBuilt g_ceBuilt[2];
const S_CeCase *g_ceCase;
uint8_t *g_table;                                       // (the case's table: both sides read it)

std::string FrameName(const void *frame)
{
    if (!frame)
        return "null";
    for (const S_FakeFrame &f : W().frames)
        if (f.bytes == frame)
            return f.name;
    return NameOf(reinterpret_cast<uint32_t>(frame));
}
const char *Text(const std::string &s)
{
    g_ceBuilt[g_side].texts.push_back(s);
    return g_ceBuilt[g_side].texts.back().c_str();
}
constexpr int V_TEXTURE = 0x1F0, V_KEYS = 0x1F4, V_KEY_COUNT = 0x1FC, V_PARTICLES = 0x220, V_EMITTING = 0x238;
constexpr int MAX_KEYS = 64;
// An emitter visual (CreateVisual's; the test's emitters'): no texture named yet, no keys.
uint8_t *MakeVisual()
{
    uint8_t *b = NewFrame(FRAME_VISUAL, F("emitter%d", W().created++));
    *reinterpret_cast<void ***>(b) = EngineVtable("I3D_particle_visual");
    W().frames.back().visualType = I3DVISUAL_EMITTER;
    AsFrame(b)->m_name = W().frames.back().name.c_str();
    uint8_t *none = Block(0x20);
    Name(none, "no texture");
    *reinterpret_cast<uint8_t **>(b + V_TEXTURE) = none;
    *reinterpret_cast<uint8_t **>(b + V_KEYS) = Block(0x3C * MAX_KEYS);
    g_ceBuilt[g_side].visuals.push_back(b);
    return b;
}
void LinkFrame(I3D_frame *c, I3D_frame *p)
{
    if (c->m_parent) {
        I3D_frame **link = &c->m_parent->m_firstChild;
        while (*link && *link != c)
            link = &(*link)->m_nextSibling;
        if (*link)
            *link = c->m_nextSibling;
    }
    c->m_parent = nullptr;
    c->m_nextSibling = nullptr;
    if (p) {
        c->m_parent = p;
        c->m_nextSibling = p->m_firstChild;
        p->m_firstChild = c;
    }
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

void SetUpCeAnswers()
{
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
    // The textures: each an image of the test's (its file name at +0x18, as the visual's texture keeps it); "" and
    // "bad..." files and the case's failing call fail.
    g_answers["IGraph::LoadTexture"] = [](const std::vector<uint32_t> &a) {
        S_CeBuilt &b = g_ceBuilt[g_side];
        const char *file = reinterpret_cast<const char *>(a[1]);
        if ((g_ceCase && b.textureCalls++ == g_ceCase->textureFail) || !*file || std::strncmp(file, "bad", 3) == 0)
            return 0x80004005u;
        uint8_t *image = Block(0x20);
        *reinterpret_cast<void ***>(image) = EngineVtable("IImage");
        Name(image, std::string("image ") + file);
        *reinterpret_cast<const char **>(image + 0x18) = Text(file);
        *reinterpret_cast<uint8_t **>(a[4]) = image;
        return 0u;
    };
    g_answers["IImage::Release"] = [](const std::vector<uint32_t> &) { return 0u; };
    g_answers["I3D_driver::CreateVisual"] = [](const std::vector<uint32_t> &) {
        return reinterpret_cast<uint32_t>(MakeVisual());
    };
    g_answers["I3D_frame::LinkTo"] = [](const std::vector<uint32_t> &a) {
        LinkFrame(reinterpret_cast<I3D_frame *>(a[0]), reinterpret_cast<I3D_frame *>(a[1]));
        return 0u;
    };
    g_answers["I3D_particle_visual::SetTexture"] = [](const std::vector<uint32_t> &a) {
        Ref<uint32_t>(reinterpret_cast<void *>(a[0]), V_TEXTURE) = a[1];
        return 0u;
    };
    g_answers["I3D_particle_visual::SetEmitting"] = [](const std::vector<uint32_t> &a) {
        Ref<uint8_t>(reinterpret_cast<void *>(a[0]), V_EMITTING) = uint8_t(a[1]);
        return 0u;
    };
    // Tick: an emitting visual makes particles (up to 50), another one loses them.
    g_answers["I3D_frame::Tick"] = [](const std::vector<uint32_t> &a) {
        uint8_t *v = reinterpret_cast<uint8_t *>(a[0]);
        int &n = Ref<int>(v, V_PARTICLES);
        const int delta = int(a[1]);
        if (Ref<uint8_t>(v, V_EMITTING))
            n = std::min(50, n + 1 + (delta > 0 ? delta / 40 : 0));
        else
            n = std::max(0, n - (delta > 0 ? 1 + delta / 30 : 0));
        return 0u;
    };
    // The keys (0x3C bytes each: the key's 0x34 copied, the rest the test's 0xEE).
    g_answers["I3D_particle_visual::AddKey"] = [](const std::vector<uint32_t> &a) {
        uint8_t *v = reinterpret_cast<uint8_t *>(a[0]);
        uint8_t *keys = Ref<uint8_t *>(v, V_KEYS);
        int &n = Ref<int>(v, V_KEY_COUNT);
        g_log[g_side].push_back(" key " + WordsText(reinterpret_cast<const void *>(a[1]), 0x34 / 4));
        if (n >= MAX_KEYS)
            return 0u;
        const int at = int(a[2]) < 0 || int(a[2]) > n ? n : int(a[2]);
        std::memmove(keys + 0x3C * (at + 1), keys + 0x3C * at, size_t(0x3C * (n - at)));
        std::memcpy(keys + 0x3C * at, reinterpret_cast<const void *>(a[1]), 0x34);
        std::memset(keys + 0x3C * at + 0x34, 0xEE, 8);
        ++n;
        ++g_ceKeys;
        return 0u;
    };
    g_answers["I3D_particle_visual::RemoveKey"] = [](const std::vector<uint32_t> &a) {
        uint8_t *v = reinterpret_cast<uint8_t *>(a[0]);
        uint8_t *keys = Ref<uint8_t *>(v, V_KEYS);
        int &n = Ref<int>(v, V_KEY_COUNT);
        const int at = int(a[1]);
        if (at < 0 || at >= n)
            return 0u;
        std::memmove(keys + 0x3C * at, keys + 0x3C * (at + 1), size_t(0x3C * (n - at - 1)));
        --n;
        return 0u;
    };
}

// ---- the dumps ----
std::string VisualText(const uint8_t *b)
{
    if (!b)
        return "no visual";
    const I3D_frame *f = AsFrame(const_cast<uint8_t *>(b));
    std::string s = FrameName(b) + F(" refs %d parent ", int(f->m_refCount)) + FrameName(f->m_parent) +
                    F(" flags %08x", f->m_frameFlags) + " scale " + WordsText(b + 0xD0, 3) + " rot " +
                    WordsText(b + 0xC0, 4);
    const uint8_t *texture = *reinterpret_cast<uint8_t *const *>(b + V_TEXTURE);
    s += " texture " + NameOf(reinterpret_cast<uint32_t>(texture));
    const uint8_t *keys = *reinterpret_cast<uint8_t *const *>(b + V_KEYS);
    const int n = *reinterpret_cast<const int *>(b + V_KEY_COUNT);
    s += F(" keys %d", n);
    for (int k = 0; k < n && k < MAX_KEYS; ++k)
        s += " [" + WordsText(keys + 0x3C * k, 4) + "]";
    return s + F(" particles %d emitting %d", *reinterpret_cast<const int *>(b + V_PARTICLES), int(b[V_EMITTING]));
}
std::string EmitterText(const S_CarEmitter *e)
{
    return F("effect %d active %d stopping %d velocity ", e->effect, int(reinterpret_cast<const uint8_t *>(e)[0x28]),
             int(reinterpret_cast<const uint8_t *>(e)[0x29])) +
           WordsText(&e->velocity, 3) + " velocity2 " + WordsText(&e->velocity2, 3) + " visual " +
           VisualText(reinterpret_cast<const uint8_t *>(e->visual));
}
void StateText(std::vector<std::string> &out)
{
    const std::vector<S_CarEmitter *> pool = Pool();
    out.push_back(F("  count %u pool %d", EffectCount(), int(pool.size())));
    for (size_t i = 0; i < pool.size(); ++i)
        out.push_back(F("  pool %d ", int(i)) + EmitterText(pool[i]));
    for (size_t i = 0; i < g_ceBuilt[g_side].emitters.size(); ++i)
        out.push_back(F("  test emitter %d ", int(i)) +
                      EmitterText(reinterpret_cast<const S_CarEmitter *>(g_ceBuilt[g_side].emitters[i])));
}

// ---- the steps ----
// A pool slot with a visual (-1: none).
int PickSlot(uint32_t pick)
{
    const std::vector<S_CarEmitter *> pool = Pool();
    std::vector<int> with;
    for (size_t i = 0; i < pool.size(); ++i)
        if (pool[i]->visual)
            with.push_back(int(i));
    return with.empty() ? -1 : with[pick % with.size()];
}
uint32_t PickEffect(uint32_t pick)
{
    const uint32_t n = EffectCount();
    switch (pick % 16) {
    case 0: return n;
    case 1: return n + 1;
    case 2: return 0xFFFFFFFFu;
    case 3: return 0;
    default: return n ? (pick / 16) % n : 0;
    }
}

std::string RunOp(const S_CeCase &c, const S_CeOp &op)
{
    const bool o = g_side != 0;
    S_CeBuilt &b = g_ceBuilt[g_side];
    switch (op.kind) {
    case OP_INIT: {
        const bool r = o ? (OriginalAt<T_Init>(O_INIT)() & 0xFF) != 0 : InitCarEffects();
        return F("Init -> %d", int(r));
    }
    case OP_FREE:
        if (o)
            OriginalAt<T_Proc>(O_FREE)();
        else
            FreeCarEffectEmitters();
        return "Free";
    case OP_UPDATE: {
        static const int deltas[] = {0, 1, 16, 33, 40, 100, 300, 1000, -5, 29, 30, 31};
        const int delta = deltas[op.a % 12];
        if (o)
            OriginalAt<T_Update>(O_UPDATE)(delta);
        else
            UpdateCarEffectEmitters(delta);
        return F("Update %d", delta);
    }
    case OP_SETUP: {
        // A pool emitter (one with a visual), or one of the test's (new now and then).
        S_CarEmitter *e = nullptr;
        std::string which;
        const int slot = PickSlot(op.b);
        if (op.a % 3 == 0 && slot >= 0) {
            e = Pool()[size_t(slot)];
            which = F("pool %d", slot);
        } else {
            if (b.emitters.empty() || op.a % 4 == 1) {
                uint8_t *t = Block(0x30);
                std::memset(t, op.d & 1 ? 0 : 0xCD, 0x30);
                reinterpret_cast<S_CarEmitter *>(t)->visual = reinterpret_cast<I3D_particle_visual *>(MakeVisual());
                b.emitters.push_back(t);
            }
            const size_t k = (op.a / 4) % b.emitters.size();
            e = reinterpret_cast<S_CarEmitter *>(b.emitters[k]);
            which = F("test %d", int(k));
        }
        const uint32_t effect = PickEffect(op.c);
        const bool r = o ? (OriginalAt<T_Setup>(O_SETUP)(e, effect) & 0xFF) != 0 : SetupCarEmitter(e, effect);
        g_ceSetups += r && !o;
        return "Setup " + which + F(" effect %u -> %d", effect, int(r));
    }
    case OP_REUSE: {
        const int slot = PickSlot(op.a);
        if (slot < 0)
            return "Reuse (no slot)";
        const uint32_t effect = PickEffect(op.b);
        const int r = o ? OriginalAt<T_Reuse>(O_REUSE)(slot, effect) : ReuseCarEmitter(slot, effect);
        g_ceReuses += r >= 0 && !o;
        return F("Reuse %d effect %u -> %d", slot, effect, r);
    }
    case OP_TAKE: {
        // A vehicle's: the emitter linked under one of the world's frames, some particles.
        const int slot = PickSlot(op.a);
        if (slot < 0)
            return "Take (no slot)";
        S_CarEmitter *e = Pool()[size_t(slot)];
        uint8_t *v = reinterpret_cast<uint8_t *>(e->visual);
        const std::vector<S_FakeFrame> &frames = W().frames;
        I3D_frame *parent = op.b % 5 == 0 ? nullptr : AsFrame(frames[op.b % frames.size()].bytes);
        if (parent != AsFrame(v))
            LinkFrame(AsFrame(v), parent);
        Ref<int>(v, V_PARTICLES) = int(op.c % 4 == 0 ? 0 : op.c % 30);
        return F("Take %d under ", slot) + FrameName(parent);
    }
    case OP_LET_GO: {
        const int slot = PickSlot(op.a);
        if (slot < 0)
            return "LetGo (no slot)";
        uint8_t *e = reinterpret_cast<uint8_t *>(Pool()[size_t(slot)]);
        e[0x29] = 1;
        if (op.b % 3)
            e[0x28] = 1;
        return F("LetGo %d", slot);
    }
    case OP_POKE: {
        const int slot = PickSlot(op.a);
        if (slot < 0)
            return "Poke (no slot)";
        uint8_t *e = reinterpret_cast<uint8_t *>(Pool()[size_t(slot)]);
        uint8_t *v = reinterpret_cast<uint8_t *>(reinterpret_cast<S_CarEmitter *>(e)->visual);
        switch (op.b % 4) {
        case 0: e[0x28] = uint8_t(op.c & 1); break;
        case 1: e[0x29] = uint8_t(op.c & 1); break;
        case 2: Ref<int>(v, V_PARTICLES) = int(op.c % 6) - 1; break;
        default: v[V_EMITTING] = uint8_t(op.c & 1); break;
        }
        return F("Poke %d %u %u", slot, op.b % 4, op.c & 0xFF);
    }
    case OP_TABLE: {
        // The count (within the table made), or an effect's texture renamed.
        if (op.a % 2 == 0) {
            const uint32_t made = uint32_t(c.table.size() / 0xF0);
            EffectCount() = op.b % (made + 1);
            return F("Table count %u", EffectCount());
        }
        const uint32_t made = uint32_t(c.table.size() / 0xF0);
        const uint32_t i = op.b % made;
        std::strcpy(reinterpret_cast<char *>(g_table + 0xF0 * i), TEXTURES[op.c % 7]);
        return F("Table texture %u ", i) + TEXTURES[op.c % 7];
    }
    }
    return "?";
}

void ResetCe()
{
    g_case = "";
    if (g_side)
        OriginalAt<T_Proc>(O_FREE)();
    else
        FreeCarEffectEmitters();
}

volatile DWORD g_caseStart;
DWORD WINAPI Watchdog(void *)
{
    for (;;) {
        Sleep(1000);
        const DWORD start = g_caseStart;
        if (start && GetTickCount() - start > 60000) {
            std::printf("ce_diff: HANG in %s (%s)\n", g_current.c_str(), g_case);
            std::fflush(stdout);
            ExitProcess(4);
        }
    }
}

// A logged call as compared: properties 0x15 and 0x16 (the velocities in world space) by their low byte, all the engine
// reads (the original sets the byte of a stack word still holding the last float's bits).
std::string CallText(const std::string &s)
{
    static const std::regex flag(R"(^(I3D_particle_visual::SetRenderState\(.*, 2[12], )(-?\d+)\)$)");
    std::smatch m;
    if (std::regex_match(s, m, flag))
        return m[1].str() + F("%u (low byte)", uint32_t(std::stoll(m[2].str())) & 0xFF) + ")";
    return s;
}

int g_ceShow;
void RunCeCase(const S_CeCase &c)
{
    g_caseStart = GetTickCount();
    ++g_ceCases;
    g_holdFrees = true;
    g_current = F("case %d", g_ceCases);
    g_ceCase = &c;
    const uint32_t worldSeed = U32(), fakeBase = U32();
    g_table = static_cast<uint8_t *>(std::calloc(1, c.table.size() + 0x10));
    S_Result r;
    for (int side = 1; side >= 0; --side) {
        g_side = side;
        FreeWorld(side);
        BuildWorld(side, worldSeed);
        g_case = "";
        g_ceBuilt[side] = S_CeBuilt();
        std::memcpy(g_table, c.table.data(), c.table.size());
        if (side)
            O<uint8_t *>(O_EFFECTS) = g_table;
        else
            g_carEffects = reinterpret_cast<S_CarEffectDef *>(g_table);
        EffectCount() = c.count;
        ResetCe();
        g_fakeBase = fakeBase;
        g_fakeCount = 0;
        g_log[side].clear();
        std::vector<std::string> &out = side ? r.orig : r.port;
        g_case = SIDE_NAMES[side];
        StateText(out);
        for (const S_CeOp &op : c.ops) {
            ++g_ceOps;
            g_opCounts[op.kind] += side == 0;
            static const bool trace = std::getenv("HD2_CE_TRACE") != nullptr;
            if (trace)
                std::printf("trace %s op %s\n", SIDE_NAMES[side], OP_NAMES[op.kind]);
            out.push_back(RunOp(c, op));
            for (const std::string &s : g_log[side])
                out.push_back("  call " + CallText(s));
            g_log[side].clear();
            StateText(out);
        }
        g_case = "";
        g_ceFreed += side == 0 && !Pool().empty();
        ResetCe();
        g_log[side].clear();
    }
    g_ceCase = nullptr;
    static const int only = std::getenv("HD2_CE_ONLY") ? std::atoi(std::getenv("HD2_CE_ONLY")) : 0;
    if (g_ceShow && (!only || only == g_ceCases)) {
        std::printf("%s\n", g_current.c_str());
        for (const std::string &s : r.port)
            std::printf("  %s\n", s.c_str());
        if (g_ceShow == 2)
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
    O<uint8_t *>(O_EFFECTS) = nullptr;
    g_carEffects = nullptr;
    std::free(g_table);
    g_table = nullptr;
    FreeWorld(0);
    FreeWorld(1);
}

void SetUpCe()
{
    SetUpCmd();
    SetUpCeAnswers();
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
    // (The pool's static initialiser never ran: empty, its growth 2.)
    std::memset(OriginalAt<uint8_t *>(O_POOL), 0, 0x10);
    O<int>(O_POOL + 0xC) = 2;
}

}  // namespace H

int main()
{
    using namespace H;
    std::puts("ce_diff: main");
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
        std::printf("ce_diff: no original executable (HD2_ORIGINAL_EXE): nothing to compare with\n");
        return 1;
    }
    _controlfp(0x00020000u, 0x00030000u);                       // _PC_24, _MCW_PC: the game's precision
    if (const char *s = std::getenv("HD2_CE_SEED"))
        g_seed = uint32_t(std::strtoul(s, nullptr, 10)) | 1;
    if (const char *s = std::getenv("HD2_CE_SHOW"))
        g_ceShow = std::atoi(s) ? std::atoi(s) : 1;
    int cases = std::getenv("HD2_CE_QUICK") ? 300 : 1500;
    if (const char *s = std::getenv("HD2_CE_CASES"))
        cases = std::atoi(s);
    new (&reinterpret_cast<C_game *>(g_portGameBuf)->m_missionName) C_str();
    SetUp();
    SetUpCe();
    SetMission("AFRICA1");
    CreateThread(nullptr, 0, Watchdog, nullptr, 0, nullptr);
    for (int n = 0; n < cases; ++n)
        RunCeCase(RandomCeCase());
    std::printf("ce_diff: %d cases (", g_ceCases);
    for (int k = 0; k < OP_COUNT; ++k)
        std::printf("%s%s %d", k ? ", " : "", OP_NAMES[k], g_opCounts[k]);
    std::printf("), setups %d, reuses %d, keys %d, pools left %d, %d calls logged, %d skipped (overruns), %d checks, "
                "%d failures\n",
                g_ceSetups, g_ceReuses, g_ceKeys, g_ceFreed, g_calls[0], g_overruns, checks, failures);
    return failures != 0;
}
