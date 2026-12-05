// Particles part 1: the effect definitions and the particle (game/particles.cpp: tables\effects.def loaded and freed by
// the module, 0x00444140 and 0x00445980, an effect's usability, 0x004454f0; a particle's Init, StartPhase, Tick, Save
// and Load, 0x0043f520..0x00440080; RandomizeDirection, 0x0043f2d0) against the original executable's. cmd_diff.cpp's
// world, fakes and call logger are included (CMD_DIFF_NO_MAIN); the calls go through px_calls.s / px_calls.inc
// (gen_cmd_calls.py px). RandFloat is answered (logged) on both sides; the matrix math is LS3DF.dll's on both sides.
//
// Each case starts on each side with the effects freed and the particle slots filled with the case's bytes. Then the
// same sequence: tables\effects.def loaded (made by the test: effects with or without their look, name, texture,
// range, blend factors and particle kinds in any order, unknown chunks; a kind's parameters, name, frames (a loop
// frame inside them), phases (their parameters, names, the unknown pair; some left out) and flags; cut short where a
// chunk starts or inside a parameter block; the root not 1000, empty or missing; or the game's effects.def and
// effects.ver), loaded again (kept), freed; the effects asked whether usable; a particle started from an effect's
// kind (an emitter's matrix: identity, turned, moved, scaled; a start time), its next phase started, ticked (short
// and long steps), saved and loaded back (its own bytes, or made ones: fields cut short, unknown chunks, two records),
// its fields poked (spins near 0 and 2 pi, alphas near 0 and 1, a frame about to wrap, a phase about to end);
// RandomizeDirection. Compared after each step: every byte of each particle (its definition by effect and kind), the
// effects (every field of the effects, kinds and phases, the frames) after a load or a free, and every call (the
// files opened, RandFloat, dbgPrintf).
//
// Part 2 (HD2_PX_PART=2): the emitter (C_ParticleEmitter, 0x00440530..0x00443210, with the particle pool and the sort
// keys of the original's, the pool built by its constructor 0x00440450). Each case loads a made effects.def (every
// kind with frames) or the game's, then runs up to 4 emitters on both sides: started (with or without a parent: a
// frame of the world; a matrix; quads facing the camera or not), restarted (stopped first or not), ticked or drawn
// (one or all, short and long steps; the visual drawn in the last frame, the one before or never; parents moved
// between ticks), stopped, finished, emission toggled, hidden, saved and loaded back into a new emitter (its own
// records, or with a parent the scene lacks and particles of a kind out of range added), destroyed; world frames and
// the camera moved. The engine is the test's: the visual a frame (CreateVisual), the texture (LoadTexture, one in 8
// fails), the light (GetLightIntensity), the quads (LockQuads: room for them, one in 32 none), the bounds
// (SetBoundVolume, logged by value). Compared after each step: every emitter's fields, states and particles (their
// bytes, hashed past the first 3), its visual's stamp, matrix, flags and references, the quads' vertices (hashed;
// the first 2 shown), the world frames' references and every call. HD2_PX_FULL: every particle, quad and saved byte
// shown, and the states after each tick.
//
// MinGW; build_px.bat; runs px_diff.exe ("px_diff: N checks, 0 failures"). Env: HD2_PX_CASES (default 1,500;
// HD2_PX_QUICK: 300), HD2_PX_SEED, HD2_PX_SHOW (1: the port's lines; 2: both), HD2_PX_ONLY (the case shown),
// HD2_PX_TRACE (each step named as it starts), HD2_PX_GAME (the game's TABLES folder; default
// H:\HD2_Unpacked\tables: its effects.def and effects.ver are loaded too when there).
#define HARNESS_NAME "px_diff"
#define CMD_CALLS_INC "px_calls.inc"
#define CMD_DIFF_NO_MAIN
#include "cmd_diff.cpp"

#include <functional>

#define private public
#define protected public
#include "common/chunk.h"
#include "game/particles.cpp"
#undef protected
#undef private

static_assert(sizeof(S_Particle) == 0xB0, "particle layout");
static_assert(offsetof(S_Particle, m_frame) == 0x40, "particle layout");
static_assert(offsetof(S_Particle, m_color) == 0x80, "particle layout");
static_assert(offsetof(S_Particle, m_def) == 0x90, "particle layout");
static_assert(offsetof(S_Particle, m_uv) == 0x98, "particle layout");
static_assert(offsetof(S_Particle, m_defIndex) == 0xAC, "particle layout");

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
// (Cleared like the original's aligned blocks: the pools' particles past the first 1,024 alike, padding included.)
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

// The matrix math: LS3DF.dll's (the original calls it through its imports).
template <class T> T Ls3dfFn(const char *name) { return reinterpret_cast<T>(reinterpret_cast<void *>(Ls3df(name))); }
void __stdcall S_matrix::SetDir3(const S_vector &dir)
{
    static const auto f = Ls3dfFn<void(__stdcall *)(S_matrix *, const S_vector &)>("?SetDir3@S_matrix@@QAGXABUS_vector@@@Z");
    f(this, dir);
}
S_vector __stdcall S_vector::RotateByMatrix(const S_matrix &m) const
{
    static const auto f = Ls3dfFn<void *(__stdcall *)(const S_vector *, float *, const S_matrix &)>(
        "?RotateByMatrix@S_vector@@QBG?AU1@ABUS_matrix@@@Z");
    alignas(16) float r[4] = {};
    f(this, r, m);
    return S_vector(r[0], r[1], r[2]);
}
S_matrix __stdcall S_matrix::RotateByMatrix(const S_matrix &m) const
{
    static const auto f = Ls3dfFn<void *(__stdcall *)(const S_matrix *, S_matrix *, const S_matrix &)>(
        "?RotateByMatrix@S_matrix@@QBG?AU1@ABU1@@Z");
    S_matrix r;
    f(this, &r, m);
    return r;
}
void __stdcall S_matrix::SetDir(const S_vector &dir)
{
    static const auto f = Ls3dfFn<void(__stdcall *)(S_matrix *, const S_vector &)>("?SetDir@S_matrix@@QAGXABUS_vector@@@Z");
    f(this, dir);
}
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
// (module.cpp not linked: the port's module is the static one, never registered.)
C_Module::C_Module(int id, const char *name) : m_name(name), m_id(id) {}
C_Module::~C_Module() {}
S_matrix __stdcall S_matrix::operator*(const S_matrix &m) const
{
    static const auto f = Ls3dfFn<void *(__stdcall *)(const S_matrix *, S_matrix *, const S_matrix &)>("??DS_matrix@@QBG?AU0@ABU0@@Z");
    S_matrix r;
    f(this, &r, m);
    return r;
}

namespace H {

#define OT __attribute__((thiscall))
int __cdecl O_Atexit(void *) { return 0; }
// (The original CRT's heap never made: its aligned blocks the test's, cleared.)
void *__cdecl O_AlignedMalloc(size_t size, size_t align)
{
    void *p = _aligned_malloc(size ? size : 1, align);
    std::memset(p, 0, size ? size : 1);
    return p;
}
void __cdecl O_AlignedFree(void *p) { _aligned_free(p); }

// ---- the original's functions ----
constexpr uint32_t O_LOAD_EFFECTS = 0x00444140, O_FREE_EFFECTS = 0x00445980, O_IS_USABLE = 0x004454f0,
                   O_INIT = 0x0043f520, O_START_PHASE = 0x0043f730, O_TICK = 0x0043fb40, O_SAVE = 0x0043fdf0,
                   O_LOAD = 0x00440080, O_RANDOMIZE = 0x0043f2d0;
using T_This = void(OT *)(void *);
using T_Usable = uint32_t(OT *)(void *, void *);
using T_Init = uint32_t(OT *)(void *, const S_matrix *, void *, int, int);
using T_StartPhase = uint32_t(OT *)(void *, const S_matrix *);
using T_Tick = void(OT *)(void *, int);
using T_Chunk = void(OT *)(void *, C_chunk *);
using T_Randomize = void(__attribute__((fastcall)) *)(S_vector *, const S_vector *);

template <typename T> T &At(void *p, size_t off) { return *reinterpret_cast<T *>(static_cast<uint8_t *>(p) + off); }

uint8_t *g_origPx;                                      // (the original's C_ParticlesModule: 0x1048 bytes)
C_ParticlesModule *g_portPx = &g_particlesModule;

// An MSVC6 vector of pointers (begin at `off`, end after it).
std::vector<uint8_t *> OrigPtrs(const uint8_t *base, uint32_t off)
{
    std::vector<uint8_t *> v;
    uint8_t *const *b = *reinterpret_cast<uint8_t *const *const *>(base + off);
    uint8_t *const *e = *reinterpret_cast<uint8_t *const *const *>(base + off + 4);
    for (uint8_t *const *p = b; b && p != e; ++p)
        v.push_back(*p);
    return v;
}
template <class T> std::vector<uint8_t *> PortPtrs(const std::vector<std::unique_ptr<T>> &v)
{
    std::vector<uint8_t *> out;
    for (const auto &p : v)
        out.push_back(reinterpret_cast<uint8_t *>(p.get()));
    return out;
}
std::vector<uint8_t *> Effects() { return g_side ? OrigPtrs(g_origPx, 0x1024) : PortPtrs(g_portPx->m_effects); }
std::vector<uint8_t *> Kinds(uint8_t *effect)
{
    return g_side ? OrigPtrs(effect, 0x2C) : PortPtrs(reinterpret_cast<S_EffectDef *>(effect)->m_particles);
}
std::vector<uint8_t *> Phases(uint8_t *kind)
{
    return g_side ? OrigPtrs(kind, 0x94) : PortPtrs(reinterpret_cast<S_ParticleDef *>(kind)->m_phases);
}
// A kind's frames: the original's vector at +0x10 (16 bytes each), the port's m_frames.
std::pair<const uint8_t *, size_t> Frames(uint8_t *kind)
{
    if (g_side) {
        const uint8_t *b = At<const uint8_t *>(kind, 0x10), *e = At<const uint8_t *>(kind, 0x14);
        return {b, b ? size_t(e - b) / 16 : 0};
    }
    const auto &f = reinterpret_cast<S_ParticleDef *>(kind)->m_frames;
    return {reinterpret_cast<const uint8_t *>(f.data()), f.size()};
}

// A field of a definition: the original's offset, the port's; i int, f float, b byte, s a C_str, v a vector.
struct S_Field {
    const char *name;
    uint32_t orig;
    size_t port;
    char kind;
};
const S_Field EFFECT_FIELDS[] = {
    {"type", 0x04, offsetof(S_EffectDef, m_type), 'i'},
    {"name", 0x08, offsetof(S_EffectDef, m_name), 's'},
    {"texture", 0x0C, offsetof(S_EffectDef, m_texture), 's'},
    {"lit", 0x10, offsetof(S_EffectDef, m_lit), 'b'},
    {"blend", 0x14, offsetof(S_EffectDef, m_blendMode), 'i'},
    {"range", 0x18, offsetof(S_EffectDef, m_range), 'f'},
    {"unknown1C", 0x1C, offsetof(S_EffectDef, m_unknown1C), 'f'},
    {"src", 0x20, offsetof(S_EffectDef, m_srcBlend), 'i'},
    {"dst", 0x24, offsetof(S_EffectDef, m_dstBlend), 'i'},
};
const S_Field KIND_FIELDS[] = {
    {"type", 0x04, offsetof(S_ParticleDef, m_type), 'i'},
    {"name", 0x08, offsetof(S_ParticleDef, m_name), 's'},
    {"loop", 0x1C, offsetof(S_ParticleDef, m_loopFrame), 'i'},
    {"frameTime", 0x20, offsetof(S_ParticleDef, m_frameTime), 'i'},
    {"burstMin", 0x24, offsetof(S_ParticleDef, m_burstMin), 'i'},
    {"burstMax", 0x28, offsetof(S_ParticleDef, m_burstMax), 'i'},
    {"rate", 0x2C, offsetof(S_ParticleDef, m_rate), 'i'},
    {"unknown30", 0x30, offsetof(S_ParticleDef, m_unknown30), 'i'},
    {"fadeStart", 0x34, offsetof(S_ParticleDef, m_fadeStart), 'i'},
    {"fadeRate", 0x38, offsetof(S_ParticleDef, m_fadeRate), 'i'},
    {"repeat", 0x3C, offsetof(S_ParticleDef, m_repeat), 'i'},
    {"delay", 0x40, offsetof(S_ParticleDef, m_delay), 'i'},
    {"flags", 0x44, offsetof(S_ParticleDef, m_flags), 'i'},
    {"pos", 0x50, offsetof(S_ParticleDef, m_pos), 'v'},
    {"posVar", 0x60, offsetof(S_ParticleDef, m_posVariance), 'v'},
    {"size", 0x70, offsetof(S_ParticleDef, m_size), 'f'},
    {"sizeVar", 0x74, offsetof(S_ParticleDef, m_sizeVariance), 'f'},
    {"speed", 0x78, offsetof(S_ParticleDef, m_speed), 'f'},
    {"speedVar", 0x7C, offsetof(S_ParticleDef, m_speedVariance), 'f'},
    {"alpha", 0x80, offsetof(S_ParticleDef, m_alpha), 'f'},
    {"alphaVar", 0x84, offsetof(S_ParticleDef, m_alphaVariance), 'f'},
    {"rotation", 0x88, offsetof(S_ParticleDef, m_rotation), 'f'},
    {"rotationVar", 0x8C, offsetof(S_ParticleDef, m_rotationVariance), 'f'},
};
const S_Field PHASE_FIELDS[] = {
    {"type", 0x04, offsetof(S_ParticlePhase, m_type), 'i'},
    {"name", 0x08, offsetof(S_ParticlePhase, m_name), 's'},
    {"dir", 0x10, offsetof(S_ParticlePhase, m_dir), 'v'},
    {"dirVar", 0x20, offsetof(S_ParticlePhase, m_dirVariance), 'v'},
    {"duration", 0x30, offsetof(S_ParticlePhase, m_duration), 'i'},
    {"durationVar", 0x34, offsetof(S_ParticlePhase, m_durationVariance), 'i'},
    {"gravity", 0x38, offsetof(S_ParticlePhase, m_gravity), 'f'},
    {"rotSpeed", 0x3C, offsetof(S_ParticlePhase, m_rotSpeed), 'f'},
    {"rotSpeedVar", 0x40, offsetof(S_ParticlePhase, m_rotSpeedVariance), 'f'},
    {"endSize", 0x44, offsetof(S_ParticlePhase, m_endSize), 'f'},
    {"endSizeVar", 0x48, offsetof(S_ParticlePhase, m_endSizeVariance), 'f'},
    {"color", 0x50, offsetof(S_ParticlePhase, m_color), 'v'},
    {"colorVar", 0x60, offsetof(S_ParticlePhase, m_colorVariance), 'v'},
    {"unknown70", 0x70, offsetof(S_ParticlePhase, m_unknown70), 'f'},
    {"unknown74", 0x74, offsetof(S_ParticlePhase, m_unknown74), 'f'},
    {"endAlpha", 0x78, offsetof(S_ParticlePhase, m_endAlpha), 'f'},
    {"endAlphaVar", 0x7C, offsetof(S_ParticlePhase, m_endAlphaVariance), 'f'},
    {"accel", 0x80, offsetof(S_ParticlePhase, m_accel), 'f'},
    {"accelVar", 0x84, offsetof(S_ParticlePhase, m_accelVariance), 'f'},
};

// The module's and a particle's functions on the current side.
void CallLoadEffects()
{
    if (g_side)
        OriginalAt<T_This>(O_LOAD_EFFECTS)(g_origPx);
    else
        g_portPx->LoadEffects();
}
void CallFreeEffects()
{
    if (g_side)
        OriginalAt<T_This>(O_FREE_EFFECTS)(g_origPx);
    else
        g_portPx->FreeEffects();
}
bool CallIsUsable(uint8_t *effect)
{
    if (g_side)
        return OriginalAt<T_Usable>(O_IS_USABLE)(g_origPx, effect) & 0xFF;
    return reinterpret_cast<S_EffectDef *>(effect)->IsUsable();
}
bool CallInit(uint8_t *p, const S_matrix &m, uint8_t *kind, int time, int index)
{
    if (g_side)
        return OriginalAt<T_Init>(O_INIT)(p, &m, kind, time, index) & 0xFF;
    return reinterpret_cast<S_Particle *>(p)->Init(m, reinterpret_cast<S_ParticleDef *>(kind), time, index);
}
bool CallStartPhase(uint8_t *p, const S_matrix &m)
{
    if (g_side)
        return OriginalAt<T_StartPhase>(O_START_PHASE)(p, &m) & 0xFF;
    return reinterpret_cast<S_Particle *>(p)->StartPhase(m);
}
void CallTick(uint8_t *p, int time)
{
    if (g_side)
        OriginalAt<T_Tick>(O_TICK)(p, time);
    else
        reinterpret_cast<S_Particle *>(p)->Tick(time);
}
void CallSave(uint8_t *p, C_chunk &chunk)
{
    if (g_side)
        OriginalAt<T_Chunk>(O_SAVE)(p, &chunk);
    else
        reinterpret_cast<S_Particle *>(p)->Save(chunk);
}
void CallLoad(uint8_t *p, C_chunk &chunk)
{
    if (g_side)
        OriginalAt<T_Chunk>(O_LOAD)(p, &chunk);
    else
        reinterpret_cast<S_Particle *>(p)->Load(chunk);
}
void CallRandomize(S_vector &dir, const S_vector &variance)
{
    if (g_side)
        OriginalAt<T_Randomize>(O_RANDOMIZE)(&dir, &variance);
    else
        RandomizeDirection(dir, variance);
}

// ---- a small generator of its own (a made file's, from one word) ----
struct S_Rng {
    uint32_t s;
    explicit S_Rng(uint32_t seed) : s(seed * 2654435761u + 12345u) {}
    uint32_t Next()
    {
        s ^= s << 13;
        s ^= s >> 17;
        s ^= s << 5;
        return s;
    }
    int I(int lo, int hi) { return lo + int(Next() % uint32_t(hi - lo + 1)); }
    bool P(double p) { return (Next() & 0xFFFFFF) < uint32_t(p * 0x1000000); }
    float Q(int lo, int hi, float step) { return float(I(lo, hi)) * step; }
};

// ---- one case ----
enum {
    OP_LOAD, OP_AGAIN, OP_FREE, OP_USABLE, OP_INIT, OP_PHASE, OP_TICK, OP_SAVE, OP_LOAD_PARTICLE, OP_POKE,
    OP_RANDOMIZE, OP_COUNT
};
const char *const OP_NAMES[] = {"Load", "Again", "Free", "Usable", "Init", "Phase", "Tick", "Save", "LoadParticle",
                                "Poke", "Randomize"};
struct S_PxOp {
    int kind = OP_TICK;
    uint32_t a = 0, b = 0, c = 0, d = 0, e = 0;
};
struct S_PxCase {
    uint32_t fill = 0;                                  // (the particles' first bytes)
    int gameFile = -1;                                  // (the game's file its loads use mostly; -1 made ones)
    std::vector<S_PxOp> ops;
};
int g_pxCases, g_pxOps, g_pxLoads, g_pxInits, g_pxTicks, g_pxSaves;

// The game's effects.def and effects.ver (HD2_PX_GAME).
struct S_GameFile {
    std::string name, bytes;
};
std::vector<S_GameFile> g_gameFiles;

S_PxCase RandomPxCase()
{
    S_PxCase c;
    S_Rng r(U32());
    c.fill = r.Next();
    if (!g_gameFiles.empty() && r.P(0.3))
        c.gameFile = r.I(0, int(g_gameFiles.size()) - 1);
    c.ops.push_back({OP_LOAD, r.Next(), r.Next(), r.Next(), r.Next(), r.Next()});
    for (int n = r.I(3, 40); n > 0; --n) {
        S_PxOp op;
        const int k = r.I(0, 99);
        op.kind = k < 3 ? OP_LOAD : k < 5 ? OP_AGAIN : k < 7 ? OP_FREE : k < 10 ? OP_USABLE : k < 30 ? OP_INIT
                  : k < 40 ? OP_PHASE : k < 70 ? OP_TICK : k < 78 ? OP_SAVE : k < 84 ? OP_LOAD_PARTICLE
                  : k < 94 ? OP_POKE : OP_RANDOMIZE;
        op.a = r.Next();
        op.b = r.Next();
        op.c = r.Next();
        op.d = r.Next();
        op.e = r.Next();
        c.ops.push_back(op);
    }
    return c;
}

// ---- tables\effects.def ----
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
    template <class T> void Put(T value) { out.append(reinterpret_cast<const char *>(&value), sizeof value); }
    void Text(uint16_t id, const std::string &s)
    {
        Begin(id);
        out += s;
        out += '\0';
        End();
    }
};
const uint16_t UNKNOWN_IDS[] = {0, 1, 2, 99, 101, 0x6A, 199, 0xCD, 299, 0x12F, 1000, 0x3F2, 0x3F3, 0xFFFF};
const char *const TEXTURES[] = {"smoke.tga", "fire+.bmp", "", "spark", "SMOKE.TGA", "dust01.tga"};
bool g_emitterFiles;                                    // (part 2's files: every kind with frames)
bool g_emitterDense;                                    // (part 2's dense cases: kinds of 400 to 1,000 a second)

// A float of the file: small steps mostly, now and then another kind.
float FileFloat(S_Rng &r, int reach, float step)
{
    if (r.P(0.9))
        return r.Q(-reach, reach, step);
    switch (r.I(0, 5)) {
    case 0: return 0.0f;
    case 1: return -0.0f;
    case 2: return 1e-9f;
    case 3: return r.Q(-4000, 4000, 1.0f);
    case 4: return 1.0f;
    default: return r.Q(-reach, reach, step) * 1e-4f;
    }
}
S_vector FileVector(S_Rng &r, int reach, float step)
{
    if (r.P(0.2))
        return S_vector(0.0f, 0.0f, 0.0f);
    const float x = FileFloat(r, reach, step);
    const float y = FileFloat(r, reach, step);
    const float z = FileFloat(r, reach, step);
    return S_vector(x, y, z);
}
void PutVector(S_Writer &w, const S_vector &v)
{
    w.Put(v.x);
    w.Put(v.y);
    w.Put(v.z);
}
// A time of the file (ms): short mostly; long, 0, negative or past an int's float now and then.
int FileTime(S_Rng &r, int most)
{
    if (r.P(0.85))
        return r.I(0, most);
    switch (r.I(0, 4)) {
    case 0: return 0;
    case 1: return -r.I(1, 500);
    case 2: return r.I(0, 100000);
    case 3: return 0x7FFFFF00 + r.I(0, 255);
    default: return 1;
    }
}
// A block of parameters cut short now and then (inside its chunk: the next bytes read).
void MakePhase(S_Writer &w, S_Rng &r)
{
    w.Begin(0xCB);
    int parts[] = {0, 1, 2, 3};
    for (int i = 3; i > 0; --i)
        std::swap(parts[i], parts[r.I(0, i)]);
    for (int part : parts) {
        switch (part) {
        case 0:
            if (r.P(0.9)) {
                w.Begin(300);
                const size_t start = w.out.size();
                PutVector(w, r.P(0.3) ? S_vector(0.0f, 0.0f, 0.0f) : FileVector(r, 8, 0.25f));
                PutVector(w, r.P(0.5) ? S_vector(0.0f, 0.0f, 0.0f) : FileVector(r, 4, 0.125f));
                w.Put(r.P(0.05) ? FileTime(r, 0) : r.I(1, 4000));
                w.Put(r.P(0.5) ? 0 : FileTime(r, 2000));
                w.Put(FileFloat(r, 16, 0.25f));
                w.Put(FileFloat(r, 16, 0.25f));
                w.Put(FileFloat(r, 8, 0.25f));
                w.Put(FileFloat(r, 16, 0.25f));
                w.Put(FileFloat(r, 8, 0.25f));
                PutVector(w, FileVector(r, 8, 0.125f));
                PutVector(w, FileVector(r, 4, 0.125f));
                w.Put(FileFloat(r, 8, 0.125f));
                w.Put(FileFloat(r, 4, 0.125f));
                w.Put(FileFloat(r, 16, 0.25f));
                w.Put(FileFloat(r, 8, 0.25f));
                if (r.P(0.08))
                    w.out.resize(start + 4 * size_t(r.I(0, 22)));
                w.End();
            }
            break;
        case 1:
            if (r.P(0.6))
                w.Text(0x12D, r.P(0.2) ? std::string() : F("phase%d", r.I(0, 99)));
            break;
        case 2:
            if (r.P(0.4)) {
                w.Begin(0x12E);
                w.Put(FileFloat(r, 8, 0.25f));
                w.Put(FileFloat(r, 8, 0.25f));
                w.End();
            }
            break;
        default:
            break;
        }
    }
    w.End();
}
void MakeKind(S_Writer &w, S_Rng &r)
{
    w.Begin(0x67);
    int parts[] = {0, 1, 2, 3, 4, 5};
    for (int i = 5; i > 0; --i)
        std::swap(parts[i], parts[r.I(0, i)]);
    for (int part : parts) {
        switch (part) {
        case 0:
            if (r.P(0.9)) {
                w.Begin(200);
                const size_t start = w.out.size();
                w.Put(r.I(0, 6));
                w.Put(r.I(0, 6));
                // (An emitter's file: now and then a dense kind, 1 or 2 ms between particles, the emitters' 500 reached.)
                w.Put(g_emitterDense && r.P(0.3) ? r.I(400, 1000) : r.P(0.3) ? 0 : r.I(1, 60));
                w.Put(int(r.Next() % 100));
                w.Put(FileTime(r, 3000));
                w.Put(r.I(0, 30));
                w.Put(r.P(0.2) ? -1 : r.I(0, 3));
                w.Put(FileTime(r, 2000));
                PutVector(w, FileVector(r, 8, 0.25f));
                PutVector(w, FileVector(r, 4, 0.125f));
                w.Put(FileFloat(r, 16, 0.125f));
                w.Put(FileFloat(r, 8, 0.125f));
                w.Put(FileFloat(r, 40, 0.25f));
                w.Put(FileFloat(r, 16, 0.25f));
                w.Put(FileFloat(r, 8, 0.125f));
                w.Put(FileFloat(r, 4, 0.125f));
                w.Put(FileFloat(r, 25, 0.25f));
                w.Put(FileFloat(r, 25, 0.25f));
                if (r.P(0.08))
                    w.out.resize(start + 4 * size_t(r.I(0, 24)));
                w.End();
            }
            break;
        case 1:
            if (r.P(0.6))
                w.Text(0xC9, r.P(0.2) ? std::string() : F("kind%d", r.I(0, 99)));
            break;
        case 2:
            if (g_emitterFiles || r.P(0.85)) {
                // (The loop frame inside the frames: the original reads past them otherwise. An emitter's file always
                // has frames: the quads read the particle's frame of them.)
                const int count = g_emitterFiles ? r.I(1, 8) : r.P(0.1) ? 0 : r.I(1, 8);
                const int written = !g_emitterFiles && r.P(0.1) ? count + r.I(1, 2) : count;
                w.Begin(0xCA);
                w.Put(count ? r.I(0, count - 1) : 0);
                w.Put(r.P(0.1) ? r.I(-5, 0) : r.I(1, 400));
                w.Put(!g_emitterFiles && r.P(0.05) ? -r.I(1, 3) : count);
                for (int i = 0; i < written; ++i) {
                    w.Put(r.Q(0, 16, 0.0625f));
                    w.Put(r.Q(0, 16, 0.0625f));
                    w.Put(r.Q(0, 16, 0.0625f));
                    w.Put(r.Q(0, 16, 0.0625f));
                }
                w.End();
            }
            break;
        case 3:
            for (int n = r.P(0.15) ? 0 : r.I(1, 3); n > 0; --n)
                MakePhase(w, r);
            break;
        case 4:
            if (r.P(0.5)) {
                w.Begin(0xCC);
                w.Put(uint32_t(r.P(0.5) ? 1 : r.P(0.5) ? 0 : r.Next()));
                w.End();
            }
            break;
        default:
            break;
        }
    }
    w.End();
}
void MakeEffect(S_Writer &w, S_Rng &r)
{
    w.Begin(0x3F2);
    std::vector<int> parts = {0, 1, 2, 4, 5, 6};
    for (int n = r.P(0.1) ? 0 : r.I(1, 3); n > 0; --n)
        parts.push_back(3);
    for (size_t i = parts.size() - 1; i > 0; --i)
        std::swap(parts[i], parts[size_t(r.I(0, int(i)))]);
    for (int part : parts) {
        switch (part) {
        case 0:
            if (r.P(0.8)) {
                w.Begin(100);
                w.Put(uint8_t(r.P(0.5) ? 0 : r.P(0.8) ? 1 : r.I(2, 255)));
                w.Put(r.P(0.9) ? r.I(0, 3) : int(r.Next()));
                if (r.P(0.08))
                    w.out.resize(w.out.size() - size_t(r.I(1, 4)));
                w.End();
            }
            break;
        case 1:
            if (r.P(0.8))
                w.Text(0x65, r.P(0.1) ? std::string() : F("effect%d", r.I(0, 999)));
            break;
        case 2:
            if (r.P(0.9))
                w.Text(0x66, TEXTURES[r.I(0, 5)]);
            break;
        case 3:
            MakeKind(w, r);
            break;
        case 4:
            if (r.P(0.5)) {
                w.Begin(0x68);
                w.Put(FileFloat(r, 200, 0.5f));
                w.Put(FileFloat(r, 200, 0.5f));
                w.End();
            }
            break;
        case 5:
            if (r.P(0.4)) {
                w.Begin(0x69);
                w.Put(r.I(1, 13));
                w.Put(r.I(1, 13));
                w.End();
            }
            break;
        default:
            break;
        }
    }
    w.End();
}
std::string MadeFile(uint32_t seed)
{
    S_Rng r(seed);
    S_Writer w;
    if (r.P(0.02))
        return std::string();
    w.Begin(r.P(0.97) ? 1000 : uint16_t(r.I(0, 2000)));
    for (int n = r.P(0.05) ? 0 : r.I(1, 10); n > 0; --n)
        MakeEffect(w, r);
    w.End();
    // (Not cut short past its header, nor with unknown chunks: the original's loops never end on a short file, and
    // it does not ascend from an unknown chunk (its bytes read as chunks). A header cut short.)
    if (r.P(0.02))
        w.out.resize(size_t(r.I(0, 5)));
    return w.out;
}

// ---- the particles ----
constexpr int SLOTS = 8;
uint8_t *g_slots[2];                                    // (each side's particles, 0xB0 bytes each)
uint8_t *Slot(int i) { return g_slots[g_side] + 0xB0 * size_t(i); }
struct S_SlotDef {
    int effect = -1, kind = -1;                         // (-1: none, or freed since)
};
S_SlotDef g_slotDefs[2][SLOTS];
const S_PxCase *g_pxCase;
const char *const MISSION = "PXTEST";

uint32_t Word(float f)
{
    uint32_t u;
    std::memcpy(&u, &f, 4);
    return u;
}
uint32_t Hash(const void *p, size_t n, uint32_t h = 2166136261u)
{
    for (size_t i = 0; i < n; ++i)
        h = (h ^ static_cast<const uint8_t *>(p)[i]) * 16777619u;
    return h;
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
std::string HexText(const std::string &bytes)
{
    std::string s;
    for (unsigned char ch : bytes)
        s += F("%02x", ch);
    return s;
}

// RandFloat (logged): steps of 1/65536 mostly, 0, a half or the largest below 1 now and then.
void SetUpPxAnswers()
{
    g_answers["RandFloat"] = [](const std::vector<uint32_t> &) {
        const uint32_t n = NextFake();
        float f;
        switch (n % 16) {
        case 0: f = 0.0f; break;
        case 1: f = 0.5f; break;
        case 2: f = 0.99999994f; break;
        default: f = float((n >> 8) % 65536) / 65536.0f;
        }
        return Word(f);
    };
}

// ---- the dumps ----
std::string StrText(const void *str)
{
    const uint8_t *rep = *static_cast<const uint8_t *const *>(str);
    return rep ? F("%d:\"", *reinterpret_cast<const int *>(rep + 4)) + reinterpret_cast<const char *>(rep + 8) + "\""
               : "none";
}
std::string FieldsText(uint8_t *base, const S_Field *fields, size_t n)
{
    std::string s;
    for (size_t i = 0; i < n; ++i) {
        const S_Field &f = fields[i];
        const uint8_t *at = base + (g_side ? f.orig : f.port);
        s += std::string(" ") + f.name + " ";
        switch (f.kind) {
        case 's': s += StrText(at); break;
        case 'b': s += F("%d", *at); break;
        case 'v': s += WordsText(at, 3); break;
        default: s += WordsText(at, 1);
        }
    }
    return s;
}
void EffectsText(std::vector<std::string> &out)
{
    const std::vector<uint8_t *> effects = Effects();
    out.push_back(F("effects %d", int(effects.size())));
    for (size_t e = 0; e < effects.size(); ++e) {
        out.push_back(F(" effect %d:", int(e)) + FieldsText(effects[e], EFFECT_FIELDS, std::size(EFFECT_FIELDS)));
        const std::vector<uint8_t *> kinds = Kinds(effects[e]);
        for (size_t k = 0; k < kinds.size(); ++k) {
            const auto frames = Frames(kinds[k]);
            const std::vector<uint8_t *> phases = Phases(kinds[k]);
            out.push_back(F("  kind %d:", int(k)) + FieldsText(kinds[k], KIND_FIELDS, std::size(KIND_FIELDS)) +
                          F(" frames %d %s phases %d", int(frames.second),
                            frames.first ? WordsText(frames.first, int(frames.second) * 4).c_str() : "",
                            int(phases.size())));
            for (size_t p = 0; p < phases.size(); ++p)
                out.push_back(F("   phase %d:", int(p)) + FieldsText(phases[p], PHASE_FIELDS, std::size(PHASE_FIELDS)));
        }
    }
}
// A particle's bytes (its definition by effect and kind).
std::string DefName(uint8_t *def)
{
    if (!def)
        return "none";
    const std::vector<uint8_t *> effects = Effects();
    for (size_t e = 0; e < effects.size(); ++e) {
        const std::vector<uint8_t *> kinds = Kinds(effects[e]);
        for (size_t k = 0; k < kinds.size(); ++k)
            if (kinds[k] == def)
                return F("%d/%d", int(e), int(k));
    }
    return "other";
}
std::string ParticleText(int i)
{
    uint8_t *p = Slot(i);
    const S_SlotDef &d = g_slotDefs[g_side][i];
    std::string s = F("p%d", i);
    if (d.effect < 0) {
        // (Its definition freed: its word left out.)
        s += " def -";
    } else {
        s += " def " + DefName(At<uint8_t *>(p, 0x90));
    }
    // (Not the color's w, +0x8C: the original copies the phase's S_vector4, its w a word its constructor never set.)
    return s + " " + WordsText(p, 0x8C / 4) + " | " + WordsText(p + 0x94, (0xB0 - 0x94) / 4);
}
void StateText(std::vector<std::string> &out)
{
    for (int i = 0; i < SLOTS; ++i)
        out.push_back(ParticleText(i));
}

// ---- the steps ----
float PickFloat(uint32_t x, float lo, float hi) { return lo + (hi - lo) * float(x % 10001) / 10000.0f; }

// An emitter's matrix: identity, turned, moved, scaled.
S_matrix EmitterMatrix(S_Rng &r, std::string &s)
{
    S_matrix m;
    m.Identity();
    if (r.P(0.2)) {
        s += " identity";
        return m;
    }
    if (r.P(0.8)) {
        S_quat q;
        q.s = r.Q(-16, 16, 0.0625f);
        q.v = S_vector(r.Q(-16, 16, 0.0625f), r.Q(-16, 16, 0.0625f), r.Q(-16, 16, 0.0625f));
        if (q.s == 0.0f && q.v.Square() == 0.0f)
            q.s = 1.0f;
        q.Normalize();
        m.SetRot3(q);
    }
    if (r.P(0.15)) {
        const float k = r.Q(1, 16, 0.25f);
        for (int row = 0; row < 3; ++row)
            for (int col = 0; col < 3; ++col)
                m.m[row][col] *= k;
    }
    if (r.P(0.8))
        m(3) = S_vector(r.Q(-400, 400, 0.25f), r.Q(-40, 40, 0.25f), r.Q(-400, 400, 0.25f));
    s += " matrix " + WordsText(&m, 16);
    return m;
}
int StepTime(S_Rng &r)
{
    if (r.P(0.75))
        return r.I(0, 120);
    if (r.P(0.6))
        return r.I(100, 3000);
    return r.P(0.5) ? r.I(3000, 60000) : 0;
}
// A slot with a definition (the n-th from `start`), or -1.
int BoundSlot(uint32_t start)
{
    for (int k = 0; k < SLOTS; ++k) {
        const int i = int((start + uint32_t(k)) % SLOTS);
        if (g_slotDefs[g_side][i].effect >= 0)
            return i;
    }
    return -1;
}
uint8_t *SlotDef(int i)
{
    const S_SlotDef &d = g_slotDefs[g_side][i];
    return Kinds(Effects()[size_t(d.effect)])[size_t(d.kind)];
}
void Unbind()
{
    for (S_SlotDef &d : g_slotDefs[g_side])
        d = S_SlotDef();
}

// A particle saved (Save in a record of the emitter's: its kind first).
std::string SaveParticle(int i, int index, const std::string &file)
{
    C_chunk save;
    save.Open(file.c_str(), true);
    save.Begin(0x2AFB);
    save.Write(index);
    CallSave(Slot(i), save);
    save.Ascend();
    save.Begin(0x3000);
    save.Write(int(7));
    save.Ascend();
    save.Close();
    std::string bytes;
    FileText(file, bytes);
    return bytes;
}
// A made record: the fields (some cut short), two records; the frame inside the kind's frames. (No unknown chunks:
// the original does not ascend from one, its bytes read as chunks.)
std::string MadeParticle(S_Rng &r, int frames, int loop, int phases)
{
    S_Writer w;
    w.Begin(0x2AFB);
    w.Put(int(0));
    for (int n = r.P(0.1) ? 2 : 1; n > 0; --n) {
        w.Begin(0x2B66);
        const size_t start = w.out.size();
        for (int k = 0; k < 16; ++k)
            w.Put(k % 5 == 0 ? r.Q(-8, 8, 0.5f) : r.Q(-64, 64, 0.125f));
        for (int k = 0; k < 4; ++k)
            w.Put(r.Q(0, 16, 0.0625f));
        PutVector(w, S_vector(r.Q(0, 16, 0.0625f), r.Q(0, 16, 0.0625f), r.Q(0, 16, 0.0625f)));
        // (Without frames not animated; a count past the loop frame, else the frame runs past the kind's.)
        const int count = frames == 0 ? 0 : r.P(0.9) || loop + 1 >= frames ? frames : r.I(loop + 1, frames);
        w.Put(count ? r.I(0, count - 1) : 0);
        w.Put(count);
        w.Put(count == 0 || r.P(0.3) ? -1 : r.I(0, 400));
        w.Put(r.I(-5, 3000));
        w.Put(r.P(0.9) ? r.I(0, phases) : r.I(-1, phases + 2));
        w.Put(uint32_t(r.P(0.5) ? 0 : r.P(0.8) ? 1 : r.Next() & 0xFF));
        for (int k = 0; k < 10; ++k)
            w.Put(r.P(0.2) ? 0.0f : r.Q(-64, 64, 0.0625f));
        // (Cut short past the frame and its count (the next bytes read: a frame there would run past the kind's).)
        if (r.P(0.15))
            w.out.resize(start + 4 * size_t(r.I(28, 41)));
        w.End();
    }
    w.End();
    w.Begin(0x3000);
    w.Put(int(7));
    w.End();
    return w.out;
}

std::string RunOp(const S_PxCase &c, const S_PxOp &op)
{
    std::string s = OP_NAMES[op.kind];
    switch (op.kind) {
    case OP_LOAD: {
        // A new file (made, the game's, missing): freed first, then loaded.
        ++g_pxLoads;
        const std::string key = Lower("tables\\effects.def");
        if (op.b % 40 == 0) {
            g_overrides.erase(key);
            g_cache[key] = std::string("\x01missing", 8);
            s += " (no file)";
        } else {
            const bool game = c.gameFile >= 0 ? op.c % 5 != 0 : !g_gameFiles.empty() && op.c % 12 == 0;
            const std::string bytes =
                game ? g_gameFiles[size_t(c.gameFile >= 0 ? c.gameFile : int(op.d % g_gameFiles.size()))].bytes
                     : MadeFile(op.a);
            g_overrides[key] = bytes;
            s += F(" %u bytes hash %08x", unsigned(bytes.size()), Hash(bytes.data(), bytes.size()));
        }
        CallFreeEffects();
        Unbind();
        CallLoadEffects();
        return s;
    }
    case OP_AGAIN:
        CallLoadEffects();
        return s;
    case OP_FREE:
        CallFreeEffects();
        Unbind();
        return s;
    case OP_USABLE: {
        const std::vector<uint8_t *> effects = Effects();
        s += F(" %d:", int(effects.size()));
        for (uint8_t *e : effects)
            s += CallIsUsable(e) ? "1" : "0";
        return s;
    }
    case OP_INIT: {
        const std::vector<uint8_t *> effects = Effects();
        if (effects.empty())
            return s + " (no effects)";
        S_Rng r(op.a);
        const int i = int(op.b % SLOTS);
        const int e = int(op.c % effects.size());
        const std::vector<uint8_t *> kinds = Kinds(effects[size_t(e)]);
        if (kinds.empty())
            return s + F(" effect %d (no kinds)", e);
        const int k = int(op.d % kinds.size());
        const S_matrix m = EmitterMatrix(r, s);
        const int time = r.P(0.6) ? 0 : StepTime(r);
        const int index = r.P(0.9) ? k : r.I(-1, 9);
        g_slotDefs[g_side][i] = {e, k};
        ++g_pxInits;
        const bool ok = CallInit(Slot(i), m, kinds[size_t(k)], time, index);
        // (Failed: freed by the emitter, never ticked; its fields left unset.)
        if (!ok)
            g_slotDefs[g_side][i] = S_SlotDef();
        return s + F(" p%d effect %d kind %d time %d index %d: %d", i, e, k, time, index, int(ok));
    }
    case OP_PHASE: {
        // The next phase (as the emitter's tick does), or the same one again.
        const int i = BoundSlot(op.b);
        if (i < 0)
            return s + " (no particles)";
        S_Rng r(op.a);
        uint8_t *p = Slot(i);
        const bool next = r.P(0.8);
        if (next)
            ++At<int>(p, 0x94);
        const S_matrix m = EmitterMatrix(r, s);
        const bool ok = CallStartPhase(p, m);
        // (Failed: the particle is dead, removed by the emitter.)
        if (!ok)
            g_slotDefs[g_side][i] = S_SlotDef();
        return s + F(" p%d next %d: %d", i, int(next), int(ok));
    }
    case OP_TICK: {
        S_Rng r(op.a);
        const int all = r.P(0.3);
        std::string ticked;
        for (int k = 0; k < SLOTS; ++k) {
            const int i = all ? k : BoundSlot(op.b);
            if (i < 0 || g_slotDefs[g_side][i].effect < 0)
                continue;
            for (int n = r.P(0.7) ? 1 : r.I(2, 30); n > 0; --n) {
                const int time = StepTime(r);
                ++g_pxTicks;
                CallTick(Slot(i), time);
                ticked += F(" p%d %d", i, time);
            }
            if (!all)
                break;
        }
        return s + (ticked.empty() ? " (no particles)" : ticked);
    }
    case OP_SAVE: {
        const int i = BoundSlot(op.b);
        if (i < 0)
            return s + " (no particles)";
        ++g_pxSaves;
        const std::string bytes = SaveParticle(i, int(op.c % 7), "px_save.sav");
        s += F(" p%d ", i) + HexText(bytes);
        // (Loaded back now and then: into itself or a slot of the same kind.)
        if (op.d % 3 == 0) {
            int into = i;
            for (int k = 1; k < SLOTS; ++k) {
                const int j = (i + k) % SLOTS;
                if (op.e % 2 && g_slotDefs[g_side][j].effect == g_slotDefs[g_side][i].effect &&
                    g_slotDefs[g_side][j].kind == g_slotDefs[g_side][i].kind) {
                    into = j;
                    break;
                }
            }
            C_chunk chunk;
            chunk.Open("px_save.sav", false);
            uint16_t id = 0;
            chunk.Descend(id);
            int index = -1;
            chunk.Read(index);
            CallLoad(Slot(into), chunk);
            const int depth = chunk.m_depth;
            chunk.Ascend();
            uint16_t after = 0;
            chunk.Descend(after);
            chunk.Close();
            s += F(" loaded into p%d index %d depth %d next %04x", into, index, depth, after);
        }
        return s;
    }
    case OP_LOAD_PARTICLE: {
        const int i = BoundSlot(op.b);
        if (i < 0)
            return s + " (no particles)";
        S_Rng r(op.a);
        uint8_t *def = SlotDef(i);
        const int loop = At<int>(def, g_side ? 0x1C : offsetof(S_ParticleDef, m_loopFrame));
        const std::string bytes = MadeParticle(r, int(Frames(def).second), loop, int(Phases(def).size()));
        g_overrides[Lower("px_made.sav")] = bytes;
        C_chunk chunk;
        chunk.Open("px_made.sav", false);
        uint16_t id = 0;
        chunk.Descend(id);
        int index = -1;
        chunk.Read(index);
        CallLoad(Slot(i), chunk);
        const int depth = chunk.m_depth;
        chunk.Ascend();
        uint16_t after = 0;
        chunk.Descend(after);
        chunk.Close();
        return s + F(" p%d depth %d next %04x ", i, depth, after) + HexText(bytes);
    }
    case OP_POKE: {
        // A field near a boundary (the same bytes on both sides).
        const int i = BoundSlot(op.b);
        if (i < 0)
            return s + " (no particles)";
        S_Rng r(op.a);
        uint8_t *p = Slot(i);
        const int frames = int(Frames(SlotDef(i)).second);
        const int phases = int(Phases(SlotDef(i)).size());
        const float twoPi = 6.2831855f;
        switch (r.I(0, 9)) {
        case 0: {
            const float v[] = {twoPi, std::nextafter(twoPi, 0.0f), std::nextafter(twoPi, 7.0f), 0.0f, -0.0f,
                               -1e-6f, 6.2f, -6.2f};
            At<float>(p, 0x54) = v[r.I(0, 7)];
            s += F(" rotation %08x", At<uint32_t>(p, 0x54));
            break;
        }
        case 1: {
            const float v[] = {0.0f, 0.001f, -0.001f, 0.1f, -0.1f, 0.006283f};
            At<float>(p, 0x58) = v[r.I(0, 5)];
            s += F(" rotSpeed %08x", At<uint32_t>(p, 0x58));
            break;
        }
        case 2: {
            const float v[] = {0.0f, 1.0f, 0.999f, 0.001f, 0.5f};
            const float sp[] = {0.0f, 0.001f, -0.001f, 0.01f, -0.01f};
            At<float>(p, 0x60) = v[r.I(0, 4)];
            At<float>(p, 0x64) = sp[r.I(0, 4)];
            s += F(" alpha %08x %08x", At<uint32_t>(p, 0x60), At<uint32_t>(p, 0x64));
            break;
        }
        case 3:
            if (frames >= 1) {
                At<int>(p, 0x44) = frames;
                At<int>(p, 0x40) = r.I(0, frames - 1);
                At<int>(p, 0x48) = r.P(0.2) ? -1 : r.I(0, 400);
                s += F(" frame %d of %d timer %d", At<int>(p, 0x40), frames, At<int>(p, 0x48));
            }
            break;
        case 4:
            At<int>(p, 0x5C) = r.I(-3, 30);
            s += F(" lifetime %d", At<int>(p, 0x5C));
            break;
        case 5:
            At<float>(p, 0x70) = r.P(0.5) ? 0.0f : r.Q(-8, 8, 0.0005f);
            At<float>(p, 0x6C) = r.P(0.5) ? 0.0f : r.Q(-8, 8, 0.001f);
            s += F(" gravity %08x accel %08x", At<uint32_t>(p, 0x70), At<uint32_t>(p, 0x6C));
            break;
        case 6:
            At<float>(p, 0x50) = r.P(0.5) ? 0.0f : r.Q(-8, 8, 0.0005f);
            s += F(" sizeSpeed %08x", At<uint32_t>(p, 0x50));
            break;
        case 7:
            At<int>(p, 0x94) = r.I(0, phases);
            s += F(" phase %d", At<int>(p, 0x94));
            break;
        case 8:
            At<uint32_t>(p, 0xA8) ^= 1;
            s += F(" flags %u", At<uint32_t>(p, 0xA8));
            break;
        default: {
            // The direction: a unit one, zero, straight down.
            S_vector d = r.P(0.3) ? S_vector(0.0f, 0.0f, 0.0f)
                         : r.P(0.5)     ? S_vector(0.0f, -1.0f, 0.0f)
                                        : S_vector(r.Q(-8, 8, 0.25f), r.Q(-8, 8, 0.25f), r.Q(-8, 8, 0.25f));
            std::memcpy(p + 0x20, &d, 12);
            s += " dir " + WordsText(&d, 3);
        }
        }
        return s;
    }
    default: {
        S_Rng r(op.a);
        S_vector dir(r.Q(-8, 8, 0.25f), r.Q(-8, 8, 0.25f), r.Q(-8, 8, 0.25f));
        if (r.P(0.7) && dir.Square() > 0.0f)
            dir.Normalize();
        const S_vector variance = r.P(0.2) ? S_vector(0.0f, 0.0f, 0.0f)
                                           : S_vector(r.Q(-8, 8, 0.125f), r.Q(-8, 8, 0.125f), r.Q(-8, 8, 0.125f));
        s += " " + WordsText(&dir, 3) + " by " + WordsText(&variance, 3);
        CallRandomize(dir, variance);
        return s + ": " + WordsText(&dir, 3);
    }
    }
}

void ResetPx()
{
    g_case = "";
    CallFreeEffects();
    Unbind();
}

volatile DWORD g_caseStart;
DWORD WINAPI Watchdog(void *)
{
    for (;;) {
        Sleep(1000);
        const DWORD start = g_caseStart;
        if (start && GetTickCount() - start > 60000) {
            std::printf("px_diff: HANG in %s (%s)\n", g_current.c_str(), g_case);
            std::fflush(stdout);
            ExitProcess(4);
        }
    }
}

int g_pxShow;
void RunPxCase(const S_PxCase &c)
{
    g_caseStart = GetTickCount();
    ++g_pxCases;
    g_holdFrees = true;
    g_current = F("case %d", g_pxCases);
    g_pxCase = &c;
    const uint32_t worldSeed = U32(), fakeBase = U32();
    S_Result r;
    for (int side = 1; side >= 0; --side) {
        g_side = side;
        FreeWorld(side);
        BuildWorld(side, worldSeed);
        g_case = "";
        SetRole(GAME_ROLE_CLIENT);
        if (side) {
            g_origPx = Block(0x1048);
            Name(g_origPx, "particles");
        }
        ResetPx();
        // (The particles' bytes: the case's, alike on both sides.)
        S_Rng fill(c.fill);
        for (size_t k = 0; k < 0xB0 * SLOTS / 4; ++k)
            reinterpret_cast<uint32_t *>(g_slots[side])[k] = fill.P(0.5) ? 0 : fill.Next();
        g_fakeBase = fakeBase;
        g_fakeCount = 0;
        g_log[side].clear();
        g_opened.clear();
        std::vector<std::string> &out = side ? r.orig : r.port;
        g_case = SIDE_NAMES[side];
        for (const S_PxOp &op : c.ops) {
            ++g_pxOps;
            static const bool trace = std::getenv("HD2_PX_TRACE") != nullptr;
            if (trace)
                std::printf("trace %s op %s\n", SIDE_NAMES[side], OP_NAMES[op.kind]);
            out.push_back(RunOp(c, op));
            for (const std::string &s : g_opened)
                out.push_back("  open " + Lower(s));
            g_opened.clear();
            for (const std::string &s : g_log[side])
                out.push_back("  call " + s);
            g_log[side].clear();
            if (op.kind == OP_LOAD || op.kind == OP_AGAIN || op.kind == OP_FREE)
                EffectsText(out);
            StateText(out);
        }
        g_case = "";
        ResetPx();
        g_log[side].clear();
    }
    g_pxCase = nullptr;
    static const int only = std::getenv("HD2_PX_ONLY") ? std::atoi(std::getenv("HD2_PX_ONLY")) : 0;
    if (g_pxShow && (!only || only == g_pxCases)) {
        std::printf("%s\n", g_current.c_str());
        for (const std::string &s : r.port)
            std::printf("  %s\n", s.c_str());
        if (g_pxShow == 2)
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

// The game's effects.def and effects.ver under HD2_PX_GAME.
std::string ReadAll(const std::string &path)
{
    std::string bytes;
    FILE *f = std::fopen(path.c_str(), "rb");
    if (!f)
        return bytes;
    char buf[4096];
    size_t n;
    while ((n = std::fread(buf, 1, sizeof buf, f)) > 0)
        bytes.append(buf, n);
    std::fclose(f);
    return bytes;
}
void LoadGameFiles()
{
    const char *env = std::getenv("HD2_PX_GAME");
    const std::string root = env ? env : "H:\\HD2_Unpacked\\tables";
    for (const char *name : {"effects.def", "effects.ver", "effects_car.def", "effects_car.ver"}) {
        S_GameFile g;
        g.name = name;
        g.bytes = ReadAll(root + "\\" + name);
        if (!g.bytes.empty())
            g_gameFiles.push_back(g);
    }
}

void SetUpPx()
{
    SetUpCmd();
    SetUpPxAnswers();
    const struct {
        uint32_t at;
        const void *to;
    } redirects[] = {
        {0x007e52d8, reinterpret_cast<const void *>(&O_dbgPrintf)},
        {0x007e562e, reinterpret_cast<const void *>(&O_Atexit)},
        {0x007e53aa, reinterpret_cast<const void *>(&O_dtaOpenWrite)},
        {0x007e5398, reinterpret_cast<const void *>(&O_dtaSeek)},
        {0x007e5392, reinterpret_cast<const void *>(&O_dtaWrite)},
        {0x007e53c2, reinterpret_cast<const void *>(&O_AlignedMalloc)},
        {0x007e559c, reinterpret_cast<const void *>(&O_AlignedFree)},
    };
    for (const auto &x : redirects)
        RedirectOriginal(x.at, x.to);
    for (uint8_t *&slots : g_slots)
        slots = static_cast<uint8_t *>(_aligned_malloc(0xB0 * SLOTS, 16));
    LoadGameFiles();
}

// ======== part 2: the emitter ========
constexpr uint32_t O_EM_CTOR = 0x00440530, O_EM_CTOR_LOAD = 0x004405e0, O_EM_DTOR = 0x004406a0,
                   O_EM_INIT = 0x00440800, O_EM_RESTART = 0x00440b20, O_EM_STOP = 0x00440d80,
                   O_EM_TICK = 0x004427a0, O_EM_DRAW = 0x00442860, O_EM_FINISH = 0x00443210,
                   O_EM_SAVE = 0x004428e0, O_EM_LOAD = 0x00442c80, O_POOL_CTOR = 0x00440450, O_POOL = 0x008999d4,
                   O_SORT_KEYS = 0x008999ec;
using T_EmCtorLoad = void(OT *)(void *, void *, void *);
using T_EmInit = void(OT *)(void *, void *, void *, const S_matrix *, void *, uint32_t);
using T_EmRestart = void(OT *)(void *, void *, void *, const S_matrix *, uint32_t);
using T_EmTick = uint32_t(OT *)(void *, int);
using T_Plain = void(__cdecl *)();

constexpr int EMITTERS = 4;
struct S_EmSlot {
    uint8_t *em = nullptr;
    int effect = -1;
};
S_EmSlot g_em[2][EMITTERS];
int g_worldFrames;                                      // (the world's frames: the parents)
struct S_Quads {
    const uint8_t *v;
    int count;
};
std::vector<S_Quads> g_quads[2];                        // (the vertices LockQuads gave in the step)
int g_emCases, g_emOps, g_emCreates, g_emTicks, g_emSaves, g_emLoads, g_emQuads;
int g_emMostParticles;
bool g_emFull;                                          // (HD2_PX_FULL: every particle and quad shown)

C_ParticleEmitter *PE(uint8_t *em) { return reinterpret_cast<C_ParticleEmitter *>(em); }
I3D_scene *Scene() { return reinterpret_cast<I3D_scene *>(W().scene); }

// The emitter's functions on the current side.
uint8_t *EmNew(uint8_t *effect)
{
    if (g_side) {
        uint8_t *b = Block(0xE0);
        if (effect)
            OriginalAt<T_EmCtorLoad>(O_EM_CTOR_LOAD)(b, effect, W().scene);
        else
            OriginalAt<T_This>(O_EM_CTOR)(b);
        return b;
    }
    C_ParticleEmitter *e = effect ? new C_ParticleEmitter(reinterpret_cast<S_EffectDef *>(effect), Scene())
                                  : new C_ParticleEmitter();
    return reinterpret_cast<uint8_t *>(e);
}
void EmDelete(uint8_t *em)
{
    if (g_side)
        OriginalAt<T_This>(O_EM_DTOR)(em);
    else
        delete PE(em);
}
void EmInit(uint8_t *em, uint8_t *parent, const S_matrix &m, uint8_t *effect, bool face)
{
    if (g_side)
        OriginalAt<T_EmInit>(O_EM_INIT)(em, W().scene, parent, &m, effect, face);
    else
        PE(em)->Init(Scene(), reinterpret_cast<I3D_frame *>(parent), m, reinterpret_cast<S_EffectDef *>(effect), face);
}
void EmRestart(uint8_t *em, uint8_t *parent, const S_matrix &m, bool face)
{
    if (g_side)
        OriginalAt<T_EmRestart>(O_EM_RESTART)(em, W().scene, parent, &m, face);
    else
        PE(em)->Restart(Scene(), reinterpret_cast<I3D_frame *>(parent), m, face);
}
void EmStop(uint8_t *em)
{
    if (g_side)
        OriginalAt<T_This>(O_EM_STOP)(em);
    else
        PE(em)->Stop();
}
void EmFinish(uint8_t *em)
{
    if (g_side)
        OriginalAt<T_This>(O_EM_FINISH)(em);
    else
        PE(em)->Finish();
}
bool EmTick(uint8_t *em, int time)
{
    if (g_side)
        return OriginalAt<T_EmTick>(O_EM_TICK)(em, time) & 0xFF;
    return PE(em)->Tick(time);
}
void EmDraw(uint8_t *em, int time)
{
    if (g_side)
        OriginalAt<T_Tick>(O_EM_DRAW)(em, time);
    else
        PE(em)->Draw(time);
}
void EmSave(uint8_t *em, C_chunk &chunk)
{
    if (g_side)
        OriginalAt<T_Chunk>(O_EM_SAVE)(em, &chunk);
    else
        PE(em)->Save(chunk);
}
void EmLoad(uint8_t *em, C_chunk &chunk)
{
    if (g_side)
        OriginalAt<T_Chunk>(O_EM_LOAD)(em, &chunk);
    else
        PE(em)->Load(chunk);
}
uint32_t &EmFlags(uint8_t *em) { return g_side ? At<uint32_t>(em, 0x9C) : PE(em)->m_flags; }
uint8_t *EmVisual(uint8_t *em) { return g_side ? At<uint8_t *>(em, 4) : reinterpret_cast<uint8_t *>(PE(em)->m_visual); }
std::vector<uint8_t *> EmParticles(uint8_t *em)
{
    if (g_side)
        return OrigPtrs(em, 0xB4);
    std::vector<uint8_t *> v;
    for (S_Particle *p : PE(em)->m_particles)
        v.push_back(reinterpret_cast<uint8_t *>(p));
    return v;
}

// The pools' free particles cleared (both sides' alike whatever the cases before left in them).
void ClearPools()
{
    for (uint8_t *node = At<uint8_t *>(reinterpret_cast<void *>(O_POOL), 4); node; node = At<uint8_t *>(node, 4))
        std::memset(At<uint8_t *>(node, 0), 0, 0xB0);
    for (S_Particle *p : g_particlePool.m_free)
        std::memset(static_cast<void *>(p), 0, 0xB0);
}

// The engine of the emitter: its visual (a frame of the test's), the texture, the light, the quads, the bounds.
void SetUpEmAnswers()
{
    g_answers["I3D_driver::CreateVisual"] = [](const std::vector<uint32_t> &a) {
        uint8_t *b = NewFrame(FRAME_VISUAL, F("emv%d", W().created++));
        *reinterpret_cast<void ***>(b) = EngineVtable("I3D_particle_visual");
        W().frames.back().visualType = a[1];
        AsFrame(b)->m_name = W().frames.back().name.c_str();
        At<uint32_t>(b, 0x1E0) = 0;                     // (no mesh: +0x1E1 is the emitter's byte)
        return reinterpret_cast<uint32_t>(b);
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
    // The textures: an image named by the file; one in 8 fails.
    g_answers["IGraph::LoadTexture"] = [](const std::vector<uint32_t> &a) {
        if (NextFake() % 8 == 0)
            return 0x80004005u;
        uint8_t *image = Block(0x20);
        *reinterpret_cast<void ***>(image) = EngineVtable("IImage");
        Name(image, std::string("image ") + (a[1] ? reinterpret_cast<const char *>(a[1]) : "null"));
        *reinterpret_cast<uint8_t **>(a[4]) = image;
        return 0u;
    };
    g_answers["IImage::Release"] = [](const std::vector<uint32_t> &) { return 0u; };
    g_answers["C_game::GetLightIntensity(S_vector const&, I3D_sector*, bool)"] = [](const std::vector<uint32_t> &) {
        static const float v[] = {1.0f, 0.5f, 0.0f, 2.0f, 0.25f, 1.5f, 0.75f, 0.33333334f};
        return Word(v[NextFake() % 8]);
    };
    g_answers["I3D_scene::GetSector"] = [](const std::vector<uint32_t> &) {
        return reinterpret_cast<uint32_t>(W().frames[9].bytes);
    };
    // The quads: room for them (now and then none), their vertices shown after the step.
    g_answers["I3D_particle_visual::LockQuads"] = [](const std::vector<uint32_t> &a) {
        const int count = int(a[1]);
        if (count <= 0 || NextFake() % 32 == 0)
            return 0u;
        uint8_t *v = Block(size_t(count) * 4 * sizeof(I3D_particle_vertex));   // (4 vertices a quad)
        Name(v, "quads");
        g_quads[g_side].push_back({v, count});
        return reinterpret_cast<uint32_t>(v);
    };
    // The bounds (by address: their contents logged; not the corners' w, the original's stack; nor the center of an
    // empty box (min x above max x: negative sizes): the original leaves it as its stack had it).
    g_extraQuiet.insert("I3D_visual::SetBoundVolume");
    g_answers["I3D_visual::SetBoundVolume"] = [](const std::vector<uint32_t> &a) {
        const uint8_t *b = reinterpret_cast<const uint8_t *>(a[1]);
        float minX, maxX;
        std::memcpy(&minX, b, 4);
        std::memcpy(&maxX, b + 0x10, 4);
        const bool empty = !(minX <= maxX);
        g_log[g_side].push_back("I3D_visual::SetBoundVolume(" + NameOf(a[0]) + ") min " + WordsText(b, 3) + " max " +
                                WordsText(b + 0x10, 3) + " center " + (empty ? "-" : WordsText(b + 0x20, 3)) +
                                " radius " + WordsText(b + 0x2C, 1));
        return 0u;
    };
}

// ---- the dumps ----
std::string EffectName(uint8_t *effect)
{
    if (!effect)
        return "none";
    const std::vector<uint8_t *> effects = Effects();
    for (size_t e = 0; e < effects.size(); ++e)
        if (effects[e] == effect)
            return F("%d", int(e));
    return "other";
}
std::string ParticleBytes(uint8_t *p)
{
    // (Not the color's w, +0x8C: the original copies the phase's S_vector4, its w a word its constructor never set.)
    return "def " + DefName(At<uint8_t *>(p, 0x90)) + " " + WordsText(p, 0x8C / 4) + " | " +
           WordsText(p + 0x94, (0xB0 - 0x94) / 4);
}
void EmitterText(int i, std::vector<std::string> &out)
{
    uint8_t *em = g_em[g_side][i].em;
    if (!em) {
        out.push_back(F("e%d none", i));
        return;
    }
    auto name = [](const void *p) { return NameOf(reinterpret_cast<uint32_t>(p)); };
    std::string s = F("e%d effect %d", i, g_em[g_side][i].effect);
    const uint8_t *states;
    int nStates;
    if (g_side) {
        s += " scene " + name(At<void *>(em, 0)) + " visual " + name(At<void *>(em, 4)) + " m " +
             WordsText(em + 0x10, 16) + " local " + WordsText(em + 0x50, 16) + " parent " + name(At<void *>(em, 0x90)) +
             F(" u94 %d range %s flags %x bright %s empty %d depth %s", At<int>(em, 0x94),
               WordsText(em + 0x98, 1).c_str(), At<uint32_t>(em, 0x9C), WordsText(em + 0xA0, 1).c_str(),
               int(At<uint8_t>(em, 0xA4)), WordsText(em + 0xA8, 1).c_str()) +
             " def " + EffectName(At<uint8_t *>(em, 0xAC)) + F(" face %d", int(At<uint8_t>(em, 0xD0)));
        states = At<const uint8_t *>(em, 0xC4);
        nStates = states ? int((At<const uint8_t *>(em, 0xC8) - states) / 0x18) : 0;
    } else {
        C_ParticleEmitter *p = PE(em);
        s += " scene " + name(p->m_scene) + " visual " + name(p->m_visual) + " m " + WordsText(&p->m_matrix, 16) +
             " local " + WordsText(&p->m_localMatrix, 16) + " parent " + name(p->m_parent) +
             F(" u94 %d range %s flags %x bright %s empty %d depth %s", p->m_unknown94,
               WordsText(&p->m_rangeSq, 1).c_str(), p->m_flags, WordsText(&p->m_brightness, 1).c_str(),
               int(p->m_empty), WordsText(&p->m_depth, 1).c_str()) +
             " def " + EffectName(reinterpret_cast<uint8_t *>(p->m_def)) + F(" face %d", int(p->m_faceCamera));
        states = reinterpret_cast<const uint8_t *>(p->m_states.data());
        nStates = int(p->m_states.size());
    }
    out.push_back(s);
    out.push_back(F(" states %d %s", nStates, nStates ? WordsText(states, nStates * 6).c_str() : ""));
    uint8_t *v = EmVisual(em);
    out.push_back(" visual stamp " + WordsText(v + 0x11C, 1) + " world " + WordsText(v + 0x40, 16) +
                  F(" flags %08x vflags %08x b1e1 %d refs %d", At<uint32_t>(v, 0xE0), At<uint32_t>(v, 0x1D0),
                    int(At<uint8_t>(v, 0x1E1)), int(At<int16_t>(v, 0xE4))));
    const std::vector<uint8_t *> particles = EmParticles(em);
    g_emMostParticles = std::max(g_emMostParticles, int(particles.size()));
    uint32_t h = 2166136261u;
    std::vector<std::string> shown;
    for (size_t k = 0; k < particles.size(); ++k) {
        const std::string t = ParticleBytes(particles[k]);
        h = Hash(t.data(), t.size(), h);
        if (k < 3 || g_emFull)
            shown.push_back(F("  p%d ", int(k)) + t);
    }
    out.push_back(F(" particles %d hash %08x", int(particles.size()), h));
    for (std::string &t : shown)
        out.push_back(t);
}
void EmStateText(std::vector<std::string> &out)
{
    for (int i = 0; i < EMITTERS; ++i)
        EmitterText(i, out);
    for (const S_Quads &q : g_quads[g_side]) {
        ++g_emQuads;
        const size_t n = size_t(q.count) * 4 * sizeof(I3D_particle_vertex);
        out.push_back(F(" quads %d hash %08x ", q.count, Hash(q.v, n)) +
                      WordsText(q.v, std::min(q.count, g_emFull ? q.count : 2) * 4 * 6));
    }
    g_quads[g_side].clear();
    // The frames' references (the parents' AddRef and Release).
    std::string refs = " refs";
    for (int f = 0; f < g_worldFrames; ++f)
        refs += F(" %d", int(At<int16_t>(W().frames[size_t(f)].bytes, 0xE4)));
    out.push_back(refs);
}

// ---- the steps ----
enum {
    EM_LOAD, EM_CREATE, EM_RESTART, EM_TICK, EM_DRAW, EM_STOP, EM_FINISH, EM_TOGGLE, EM_HIDE, EM_SAVE, EM_DESTROY,
    EM_MOVE, EM_CAMERA, EM_END, EM_COUNT
};
const char *const EM_NAMES[] = {"Load", "Create", "Restart", "Tick", "Draw", "Stop", "Finish", "Toggle", "Hide",
                                "Save", "Destroy", "Move", "Camera", "End"};

S_PxCase RandomEmCase()
{
    S_PxCase c;
    S_Rng r(U32());
    if (!g_gameFiles.empty() && r.P(0.3))
        c.gameFile = r.I(0, int(g_gameFiles.size()) - 1);
    c.fill = r.P(0.1);                                  // (a dense case)
    c.ops.push_back({EM_LOAD, r.Next(), r.Next(), r.Next(), r.Next(), r.Next()});
    for (int n = r.I(4, 40); n > 0; --n) {
        S_PxOp op;
        const int k = r.I(0, 99);
        op.kind = k < 18 ? EM_CREATE : k < 24 ? EM_RESTART : k < 58 ? EM_TICK : k < 63 ? EM_DRAW : k < 67 ? EM_STOP
                  : k < 72 ? EM_FINISH : k < 76 ? EM_TOGGLE : k < 79 ? EM_HIDE : k < 87 ? EM_SAVE
                  : k < 91 ? EM_DESTROY : k < 96 ? EM_MOVE : EM_CAMERA;
        op.a = r.Next();
        op.b = r.Next();
        op.c = r.Next();
        op.d = r.Next();
        op.e = r.Next();
        c.ops.push_back(op);
    }
    c.ops.push_back({EM_END, 0, 0, 0, 0, 0});
    return c;
}

// A live emitter (the n-th from `start`), or -1; a free slot likewise.
int LiveEm(uint32_t start)
{
    for (int k = 0; k < EMITTERS; ++k) {
        const int i = int((start + uint32_t(k)) % EMITTERS);
        if (g_em[g_side][i].em)
            return i;
    }
    return -1;
}
int FreeEm(uint32_t start)
{
    for (int k = 0; k < EMITTERS; ++k) {
        const int i = int((start + uint32_t(k)) % EMITTERS);
        if (!g_em[g_side][i].em)
            return i;
    }
    return -1;
}
uint8_t *PickParent(S_Rng &r, std::string &s)
{
    uint8_t *parent = r.P(0.4) ? nullptr : W().frames[size_t(r.I(0, g_worldFrames - 1))].bytes;
    s += " parent " + NameOf(reinterpret_cast<uint32_t>(parent));
    return parent;
}
// The camera's view: the inverse of its world matrix.
void UpdateView()
{
    uint8_t *camera = At<uint8_t *>(W().scene, 0x15C);
    S_matrix view;
    view.Inverse(AsFrame(camera)->GetMatrix());
    At<S_matrix>(camera, 0x150) = view;
}
// The world's matrices out of date (a frame moved: its children's too).
void InvalidateWorld()
{
    for (int f = 0; f < g_worldFrames; ++f)
        AsFrame(W().frames[size_t(f)].bytes)->m_frameFlags &= ~uint32_t(FRMFLAGS_WMATRIX_VALID);
}
int EmStepTime(S_Rng &r)
{
    if (g_emitterDense)                                 // (short steps only: the particles stay some hundreds)
        return r.P(0.8) ? r.I(0, 20) : r.I(20, 200);
    if (r.P(0.7))
        return r.I(0, 100);
    if (r.P(0.7))
        return r.I(100, 2000);
    return r.P(0.8) ? r.I(2000, 20000) : 0;
}
// One tick (or draw) of an emitter: the scene's frame stamped, the visual drawn in the last one or not.
std::string TickOne(S_Rng &r, int i, bool draw)
{
    uint8_t *em = g_em[g_side][i].em;
    int &sceneStamp = At<int>(W().scene, 0x11C);
    ++sceneStamp;
    int &stamp = At<int>(EmVisual(em), 0x11C);
    const int seen = r.I(0, 9);
    if (seen < 7)
        stamp = sceneStamp;
    else if (seen < 9)
        stamp = sceneStamp - 1;
    else
        stamp = -1;
    const int time = EmStepTime(r);
    if (draw) {
        EmDraw(em, time);
        return F(" e%d draw %d seen %d", i, time, seen);
    }
    ++g_emTicks;
    const bool alive = EmTick(em, time);
    std::string s = F(" e%d %d seen %d: %d", i, time, seen, int(alive));
    // (HD2_PX_FULL: the emission states after each tick.)
    if (g_emFull) {
        const uint8_t *states = g_side ? At<const uint8_t *>(em, 0xC4) : reinterpret_cast<const uint8_t *>(PE(em)->m_states.data());
        const int n = g_side ? (states ? int((At<const uint8_t *>(em, 0xC8) - states) / 0x18) : 0) : int(PE(em)->m_states.size());
        s += " [" + (n ? WordsText(states, n * 6) : std::string()) + "]";
    }
    return s;
}

std::string RunEmOp(const S_PxCase &c, const S_PxOp &op)
{
    std::string s = EM_NAMES[op.kind];
    S_Rng r(op.a);
    switch (op.kind) {
    case EM_LOAD: {
        const std::string key = Lower("tables\\effects.def");
        const bool game = c.gameFile >= 0 && op.c % 5 != 0;
        g_emitterFiles = true;
        g_emitterDense = c.fill != 0 && !game;
        const std::string bytes = game ? g_gameFiles[size_t(c.gameFile)].bytes : MadeFile(op.b);
        g_emitterFiles = false;
        g_overrides[key] = bytes;
        CallLoadEffects();
        return s + F(" %u bytes hash %08x: %d effects", unsigned(bytes.size()), Hash(bytes.data(), bytes.size()),
                     int(Effects().size()));
    }
    case EM_CREATE: {
        const std::vector<uint8_t *> effects = Effects();
        if (effects.empty())
            return s + " (no effects)";
        const int i = FreeEm(op.b);
        if (i < 0)
            return s + " (no room)";
        const int e = int(op.c % effects.size());
        s += F(" e%d effect %d", i, e);
        uint8_t *parent = PickParent(r, s);
        const S_matrix m = EmitterMatrix(r, s);
        const bool face = r.P(0.6);
        s += F(" face %d", int(face));
        ++g_emCreates;
        uint8_t *em = EmNew(nullptr);
        g_em[g_side][i] = {em, e};
        EmInit(em, parent, m, effects[size_t(e)], face);
        return s;
    }
    case EM_RESTART: {
        const int i = LiveEm(op.b);
        if (i < 0)
            return s + " (none)";
        uint8_t *em = g_em[g_side][i].em;
        s += F(" e%d", i);
        if (r.P(0.6)) {
            s += " stopped";
            EmStop(em);
        }
        uint8_t *parent = PickParent(r, s);
        const S_matrix m = EmitterMatrix(r, s);
        const bool face = r.P(0.6);
        s += F(" face %d", int(face));
        EmRestart(em, parent, m, face);
        return s;
    }
    case EM_TICK:
    case EM_DRAW: {
        const bool all = r.P(0.5);
        const int rounds = r.P(0.6) ? 1 : r.I(2, 12);
        std::string done;
        for (int n = 0; n < rounds; ++n) {
            for (int k = 0; k < EMITTERS; ++k) {
                const int i = all ? k : LiveEm(op.b);
                if (i >= 0 && g_em[g_side][i].em)
                    done += TickOne(r, i, op.kind == EM_DRAW);
                if (!all)
                    break;
            }
            // (Now and then a parent moves between the ticks.)
            if (r.P(0.2)) {
                I3D_frame *f = AsFrame(W().frames[size_t(r.I(0, g_worldFrames - 1))].bytes);
                f->m_localMatrix.m[3][r.I(0, 2)] += r.Q(-40, 40, 0.25f);
                InvalidateWorld();
                done += " moved";
            }
        }
        return s + (done.empty() ? " (none)" : done);
    }
    case EM_STOP:
    case EM_FINISH:
    case EM_TOGGLE:
    case EM_HIDE:
    case EM_DESTROY: {
        const int i = LiveEm(op.b);
        if (i < 0)
            return s + " (none)";
        uint8_t *em = g_em[g_side][i].em;
        switch (op.kind) {
        case EM_STOP: EmStop(em); break;
        case EM_FINISH: EmFinish(em); break;
        case EM_TOGGLE: EmFlags(em) ^= EMITTER_EMITTING; break;   // (ToggleEmission: inline in the original)
        case EM_HIDE: EmFlags(em) ^= EMITTER_HIDDEN; break;
        default:
            EmDelete(em);
            g_em[g_side][i] = S_EmSlot();
            break;
        }
        return s + F(" e%d", i);
    }
    case EM_SAVE: {
        const int i = LiveEm(op.b);
        if (i < 0)
            return s + " (none)";
        ++g_emSaves;
        C_chunk save;
        save.Open("em_save.sav", true);
        save.Begin(10000);
        EmSave(g_em[g_side][i].em, save);
        save.Ascend();
        save.Begin(0x3000);
        save.Write(int(7));
        save.Ascend();
        save.Close();
        std::string bytes;
        FileText("em_save.sav", bytes);
        s += F(" e%d %u bytes hash %08x ", i, unsigned(bytes.size()), Hash(bytes.data(), bytes.size())) +
             HexText(bytes.substr(0, g_emFull ? bytes.size() : 0x120));
        // (Loaded back mostly: into a new emitter of the effect, in its slot or another.)
        if (op.c % 4 != 0) {
            ++g_emLoads;
            int into = op.d % 2 ? i : FreeEm(op.e);
            if (into < 0)
                into = i;
            const int effect = g_em[g_side][i].effect;
            uint8_t *def = g_side ? At<uint8_t *>(g_em[g_side][i].em, 0xAC)
                                  : reinterpret_cast<uint8_t *>(PE(g_em[g_side][i].em)->m_def);
            if (g_em[g_side][into].em) {
                EmDelete(g_em[g_side][into].em);
                g_em[g_side][into] = S_EmSlot();
            }
            uint8_t *em = EmNew(def);
            g_em[g_side][into] = {em, effect};
            // (Now and then records of the test's added: a parent the scene does not have, particles of a kind out
            // of range.)
            const char *file = "em_save.sav";
            uint32_t size = 0;
            if (op.e % 4 == 0 && bytes.size() >= 6 && (std::memcpy(&size, &bytes[2], 4), size <= bytes.size())) {
                S_Writer w;
                w.Begin(10000);
                w.out += bytes.substr(6, size - 6);
                if (op.e % 8 == 0) {
                    const std::string name = "no such frame";
                    w.Begin(0x2AF9);
                    w.Put(uint16_t(name.size() + 1));
                    w.out += name;
                    w.out += '\0';
                    w.End();
                }
                const int kinds = int(Kinds(def).size());
                w.Begin(0x2AFB);
                w.Put(op.e % 3 == 0 ? -1 - int(op.d % 3) : kinds + int(op.d % 3));
                w.Put(int(op.b));
                w.End();
                w.End();
                w.out += bytes.substr(size);
                g_overrides[Lower("em_made.sav")] = w.out;
                file = "em_made.sav";
                s += " (made records)";
            }
            C_chunk chunk;
            chunk.Open(file, false);
            uint16_t id = 0;
            chunk.Descend(id);
            EmLoad(em, chunk);
            const int depth = chunk.m_depth;
            chunk.Ascend();
            uint16_t after = 0;
            chunk.Descend(after);
            chunk.Close();
            s += F(" loaded into e%d depth %d next %04x", into, depth, after);
        }
        return s;
    }
    case EM_MOVE: {
        const int f = r.I(0, g_worldFrames - 1);
        I3D_frame *frame = AsFrame(W().frames[size_t(f)].bytes);
        const int axis = r.I(0, 2);
        const float by = r.Q(-80, 80, 0.25f);
        frame->m_localMatrix.m[3][axis] += by;
        InvalidateWorld();
        return s + F(" frame %d axis %d by ", f, axis) + WordsText(&by, 1);
    }
    case EM_CAMERA: {
        I3D_frame *camera = AsFrame(At<uint8_t *>(W().scene, 0x15C));
        const S_matrix m = EmitterMatrix(r, s);
        camera->m_localMatrix = m;
        InvalidateWorld();
        UpdateView();
        return s;
    }
    case EM_END:
    default: {
        for (int i = 0; i < EMITTERS; ++i)
            if (g_em[g_side][i].em) {
                EmDelete(g_em[g_side][i].em);
                g_em[g_side][i] = S_EmSlot();
            }
        return s;
    }
    }
}

void RunEmCase(const S_PxCase &c)
{
    g_caseStart = GetTickCount();
    ++g_emCases;
    g_holdFrees = true;
    g_current = F("emitter case %d", g_emCases);
    g_emitterDense = false;
    g_pxCase = &c;
    const uint32_t worldSeed = U32(), fakeBase = U32();
    S_Result r;
    for (int side = 1; side >= 0; --side) {
        g_side = side;
        FreeWorld(side);
        BuildWorld(side, worldSeed);
        g_worldFrames = int(W().frames.size());
        g_case = "";
        SetRole(GAME_ROLE_CLIENT);
        if (side) {
            g_origPx = Block(0x1048);
            Name(g_origPx, "particles");
        }
        ResetPx();
        ClearPools();
        UpdateView();
        g_fakeBase = fakeBase;
        g_fakeCount = 0;
        g_log[side].clear();
        g_quads[side].clear();
        g_opened.clear();
        std::vector<std::string> &out = side ? r.orig : r.port;
        g_case = SIDE_NAMES[side];
        for (const S_PxOp &op : c.ops) {
            ++g_emOps;
            static const bool trace = std::getenv("HD2_PX_TRACE") != nullptr;
            if (trace)
                std::printf("trace %s op %s\n", SIDE_NAMES[side], EM_NAMES[op.kind]);
            out.push_back(RunEmOp(c, op));
            for (const std::string &s : g_opened)
                out.push_back("  open " + Lower(s));
            g_opened.clear();
            for (const std::string &s : g_log[side])
                out.push_back("  call " + s);
            g_log[side].clear();
            EmStateText(out);
        }
        g_case = "";
        ResetPx();
        g_log[side].clear();
    }
    g_pxCase = nullptr;
    static const int only = std::getenv("HD2_PX_ONLY") ? std::atoi(std::getenv("HD2_PX_ONLY")) : 0;
    if (g_pxShow && (!only || only == g_emCases)) {
        std::printf("%s\n", g_current.c_str());
        for (const std::string &s : r.port)
            std::printf("  %s\n", s.c_str());
        if (g_pxShow == 2)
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

}  // namespace H

int main()
{
    using namespace H;
    std::puts("px_diff: main");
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
        std::printf("px_diff: no original executable (HD2_ORIGINAL_EXE): nothing to compare with\n");
        return 1;
    }
    _controlfp(0x00020000u, 0x00030000u);                       // _PC_24, _MCW_PC: the game's precision
    if (const char *s = std::getenv("HD2_PX_SEED"))
        g_seed = uint32_t(std::strtoul(s, nullptr, 10)) | 1;
    if (const char *s = std::getenv("HD2_PX_SHOW"))
        g_pxShow = std::atoi(s) ? std::atoi(s) : 1;
    int cases = std::getenv("HD2_PX_QUICK") ? 300 : 1500;
    if (const char *s = std::getenv("HD2_PX_CASES"))
        cases = std::atoi(s);
    new (&reinterpret_cast<C_game *>(g_portGameBuf)->m_missionName) C_str();
    SetUp();
    SetUpPx();
    SetMission(MISSION);
    CreateThread(nullptr, 0, Watchdog, nullptr, 0, nullptr);
    // Part 2 (HD2_PX_PART=2): the emitter.
    const char *part = std::getenv("HD2_PX_PART");
    if (part && std::atoi(part) == 2) {
        g_emFull = std::getenv("HD2_PX_FULL") != nullptr;
        SetUpEmAnswers();
        OriginalAt<T_Plain>(O_POOL_CTOR)();             // (g_particlePool: its static constructor never ran)
        std::memset(reinterpret_cast<void *>(O_SORT_KEYS), 0, 12);   // (the sort keys': data, room, count)
        for (int n = 0; n < cases; ++n)
            RunEmCase(RandomEmCase());
        std::printf("px_diff: emitters: %d cases, %d steps, %d emitters started, %d ticks, %d quad lists, %d saves "
                    "(%d loaded), %d particles at most, %d calls logged, %d skipped (overruns), %d checks, %d failures\n",
                    g_emCases, g_emOps, g_emCreates, g_emTicks, g_emQuads, g_emSaves, g_emLoads, g_emMostParticles,
                    g_calls[0], g_overruns, checks, failures);
        return failures != 0;
    }
    for (int n = 0; n < cases; ++n)
        RunPxCase(RandomPxCase());
    std::printf("px_diff: %d cases, %d steps, %d loads (%d game files), %d inits, %d ticks, %d saves, %d calls logged, "
                "%d skipped (overruns), %d checks, %d failures\n",
                g_pxCases, g_pxOps, g_pxLoads, int(g_gameFiles.size()), g_pxInits, g_pxTicks, g_pxSaves, g_calls[0],
                g_overruns, checks, failures);
    return failures != 0;
}
