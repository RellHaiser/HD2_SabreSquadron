// The sound module (game/sound_module.cpp: C_SoundModule, S_SoundFrame, the sector acoustics and the sector hops)
// against the original executable's. cmd_diff.cpp's world, fakes and call logger are included (CMD_DIFF_NO_MAIN); the
// module's calls go through sd_calls.s / sd_calls.inc (gen_cmd_calls.py sd). Each side's module is built by its own
// constructor for every case; the sound cache (resource_cache.cpp, the original's inlined into Play) and the sound
// table's lookups (sound_table.cpp) are each side's own too. The engine is the test's: sounds whose Open keeps the file
// name (its result by words in the name), whose SetVolume keeps the volume; music streams with a playing flag, a state
// and a position; sectors joined by portals, a point's sector by its place.
//
// Each case: a sound table (chapters of groups of samples; null groups and samples in some), one to five indoor sectors
// with up to ten portals, sound frames, AI listeners' frames (on humans or other actors), the camera, the role; then a
// random sequence over every method. Places are small whole numbers: distances of exactly the near and far ranges.
// After each step: the module's fields, slots, listeners, channels, sound frames and acoustics, the table's masters and
// pools, the sounds' state, the answer and every call made.
//
// Not given (the original reads through a null pointer or garbage): AI listeners told of a sound without a human source,
// a listener's frame without an actor, an indoor sector without acoustics, a saved track shorter than 4 bytes, a channel of 0 places, music without its chapter, NaN.
// MinGW; build_sd.bat; runs sd_diff.exe ("sd_diff: N cases ..., N checks, 0 failures"). Env: HD2_SD_CASES (default
// 1,500; HD2_SD_QUICK: 300), HD2_SD_SEED, HD2_SD_SHOW (1: the port's lines; 2: both), HD2_SD_ONLY (the case shown),
// HD2_SD_TRACE (each step named as it starts).
#define HARNESS_NAME "sd_diff"
#define CMD_CALLS_INC "sd_calls.inc"
#define CMD_DIFF_NO_MAIN
#include "cmd_diff.cpp"

#include <functional>

#define private public
#define protected public
#include "game/resource_cache.h"
#include "game/sound_module.cpp"
#undef protected
#undef private

static_assert(sizeof(S_SoundRequest) == 0x40, "request layout");
static_assert(sizeof(S_HeardSound) == 0x20, "heard layout");
static_assert(offsetof(C_SoundModule::S_SoundSlot, sample) == 0x38, "slot layout");
static_assert(sizeof(C_SoundModule::S_Listener) == 12, "listener layout");
static_assert(sizeof(S_SoundFrame) == 0x14, "sound frame layout");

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
uint8_t *g_soundDriver[2];
void *__stdcall SoundDriver() { return g_soundDriver[g_side]; }
}  // namespace H
extern "C" void dbgPrintf(const char *format, ...)
{
    va_list args;
    va_start(args, format);
    H::LogDebugText(format, args);
    va_end(args);
}
extern "C" ISND_driver *ISndGetDriver() { return static_cast<ISND_driver *>(H::SoundDriver()); }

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
C_Module::C_Module(int id, const char *name) : m_name(name), m_id(id) {}
C_Module::~C_Module() {}
// (human_body.cpp's.)
I3D_sector *C_Actor::GetSector() const
{
    return m_type == ACTOR_HUMAN ? static_cast<const C_Human *>(this)->GetBodySector() : nullptr;
}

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
// The sound cache's vector erases by assigning each entry down (an AddRef and a Release per entry): these turn the
// erased entry to the end instead, so that only its own Release is logged, as the port's.
struct S_OCacheEntry {
    void *object, *name;
};
S_OCacheEntry *FC O_EntriesDown(S_OCacheEntry *from, S_OCacheEntry *end, S_OCacheEntry *to)
{
    std::rotate(to, from, end);
    return end - (from - to);
}
S_OCacheEntry *OT O_EraseEntry(void *entries, S_OCacheEntry *at)
{
    S_OCacheEntry *&last = static_cast<S_OCacheEntry **>(entries)[2];
    std::rotate(at, at + 1, last);
    --last;
    OriginalAt<void(OT *)(S_OCacheEntry *)>(0x00437740)(last);
    return at;
}

template <class T> T &Ref(const void *p, uint32_t off)
{
    return *reinterpret_cast<T *>(const_cast<uint8_t *>(static_cast<const uint8_t *>(p)) + off);
}
constexpr uint32_t O_MODULE = 0x00899838, O_TABLE = 0x00899948, O_CACHE = 0x008aed64, O_SECTOR_TIMER = 0x00899940,
                   O_WARNED = 0x0089993c;
void *OM() { return OriginalAt<void *>(O_MODULE); }
C_SoundModule *g_port;                                  // (the case's)

// A method of the original's module.
template <class R, class... A> R OCall(uint32_t at, A... args)
{
    using T = R(OT *)(void *, A...);
    return OriginalAt<T>(at)(OM(), args...);
}

// ---- one case ----
enum {
    OP_PLAY, OP_PLAY_TABLE, OP_STOP, OP_STOP_ALL, OP_UPDATE, OP_LIMIT, OP_LISTENER, OP_UNLISTEN, OP_REQUEST, OP_DUBBING,
    OP_FRAME, OP_WOBBLE, OP_MUSIC, OP_FADE, OP_OVERLAY, OP_CROSSFADE, OP_VOLUME, OP_GET, OP_EVENT, OP_SAVE, OP_LOAD,
    OP_HOPS, OP_DISTANCE, OP_POKE, OP_COUNT
};
const char *const OP_NAMES[] = {"Play", "PlayTable", "Stop", "StopAll", "Update", "Limit", "Listener", "Unlisten",
                                "Request", "Dubbing", "Frame", "Wobble", "Music", "Fade", "Overlay", "Crossfade",
                                "Volume", "Get", "Event", "Save", "Load", "Hops", "Distance", "Poke"};
const int OP_WEIGHTS[] = {30, 4, 6, 1, 22, 2, 6, 1, 5, 8, 6, 2, 5, 3, 5, 4, 4, 6, 5, 1, 3, 2, 8, 14};
static_assert(sizeof OP_WEIGHTS / sizeof *OP_WEIGHTS == OP_COUNT, "a weight per step");
struct S_SdOp {
    int kind = OP_UPDATE;
    uint32_t seed = 0;
};
struct S_SampleSpec {
    bool null = false;
    std::string file;
    int probability = 100;
    float nearRange = 0, farRange = 0, unknown10 = 0, volume = 0, unknown18 = 0;
};
struct S_GroupSpec {
    bool null = false, always = false;
    std::vector<S_SampleSpec> samples;
};
struct S_SdCase {
    std::vector<std::vector<S_GroupSpec>> chapters;
    bool nulls = false;                                 // (null groups and samples: nothing walks the whole table)
    uint32_t worldSeed = 0;
    uint32_t role = 3;
    int cacheRoom = 256;
    std::vector<S_SdOp> ops;
};
int g_sdCases, g_sdOps, g_heard, g_played, g_pooled, g_opCounts[OP_COUNT], g_sdShow;

// A step's own numbers (the same on both sides).
struct S_Rng {
    uint32_t seed, n = 0;
    uint32_t U() { return Mix(seed, n++); }
    int I(int lo, int hi) { return lo + int(U() % uint32_t(hi - lo + 1)); }
    bool P(int percent) { return int(U() % 100) < percent; }
    template <class T, size_t N> T Pick(const T (&v)[N]) { return v[U() % N]; }
};

// Files: the words in a name tell how the engine's Open answers (OpenResult).
const char *const FILES[] = {"step1", "step2.wav", "shot", "shot.wav", "Shot.WAV", "nofile", "second", "ver1", "time1.wav",
                             "mem1", "cancel1", "warn1", "warn2.wav", "", "a.wavx", "dir\\deep"};
const float RANGES[] = {0.0f, 1.0f, 2.0f, 3.0f, 5.0f, 5.0f, 7.0f, 10.0f, 10.0f, 13.0f, 15.0f, 20.0f, 60.0f, 2.5f, 0.75f, 9.1f};
const float SCALES[] = {1.0f, 1.0f, 1.0f, 1.0f, 0.5f, 2.0f, 0.1f, 1.3f, 0.0f};
const float VOLUMES[] = {1.0f, 1.0f, 0.5f, 0.8f, 0.0f, 0.3f, 1.7f, 0.01f};

S_SdCase RandomSdCase()
{
    S_SdCase c;
    S_Rng r{U32()};
    c.nulls = r.P(12);
    static const int chapterCounts[] = {14, 14, 14, 14, 14, 13, 3, 1, 0};
    c.chapters.resize(size_t(r.Pick(chapterCounts)));
    for (size_t k = 0; k < c.chapters.size(); ++k) {
        c.chapters[k].resize(size_t(r.P(10) ? 0 : r.P(5) ? 15 : r.I(1, 4)));
        for (S_GroupSpec &g : c.chapters[k]) {
            g.null = c.nulls && k != 12 && r.P(15);
            g.always = r.P(15);
            g.samples.resize(size_t(r.P(8) ? 0 : r.I(1, 4)));
            int total = r.P(80) ? 0 : 30;
            for (S_SampleSpec &s : g.samples) {
                s.null = c.nulls && k != 12 && r.P(20);
                s.file = r.P(50) ? FILES[r.I(0, 3)] : r.Pick(FILES);
                total += r.I(0, 60);
                s.probability = total;
                s.nearRange = r.Pick(RANGES) * 0.5f;
                s.farRange = r.Pick(RANGES);
                s.unknown10 = r.Pick(VOLUMES);
                s.volume = r.Pick(VOLUMES);
                s.unknown18 = r.Pick(VOLUMES);
            }
        }
    }
    static const uint32_t roles[] = {3, 3, 3, 3, 3, 2, 2, 1, 1, 0};
    c.role = r.Pick(roles);
    static const int rooms[] = {256, 256, 1, 2, 3};
    c.cacheRoom = r.Pick(rooms);
    c.worldSeed = r.U();
    if (r.P(60))
        c.ops.push_back({OP_EVENT, 0});                 // (StartMission)
    int all = 0;
    for (int w : OP_WEIGHTS)
        all += w;
    for (int n = r.I(5, 50); n > 0; --n) {
        int at = r.I(0, all - 1), kind = 0;
        while (at >= OP_WEIGHTS[kind])
            at -= OP_WEIGHTS[kind++];
        c.ops.push_back({kind, r.U() | 1});
    }
    return c;
}

// ---- the world ----
struct S_SdBuilt {
    std::vector<uint8_t *> sectors;                     // the primary first
    std::vector<uint8_t *> portals;
    std::vector<uint8_t *> sounds;                      // the sounds RegisterSoundFrame is given
    std::vector<uint8_t *> ears;
    std::vector<uint8_t *> streams;
    std::vector<uint8_t *> samples;                     // (every sample, null ones left out)
    uint8_t *origChapters = nullptr;
    std::vector<void *> origPools;
    uint32_t salt = 0;
    bool initialized = true, listenerNull = false, underwater = false, streamFails = false;
    int listenerSector = 0;
};
S_SdBuilt g_sd[2];
S_SdBuilt &B() { return g_sd[g_side]; }
constexpr int T_PLAYING = 0x300, T_SOURCE = 0x310;      // (a sound's: the test's)
constexpr int S_PLAYING = 0x10, S_STATE = 0x14, S_POSITION = 0x18;   // (a stream's)

// The engine's C_str: { references, length, characters }, null for "".
uint8_t *Rep(const std::string &s)
{
    if (s.empty())
        return nullptr;
    uint8_t *rep = Block(s.size() + 9);
    Ref<int>(rep, 0) = 1;
    Ref<int>(rep, 4) = int(s.size());
    std::memcpy(rep + 8, s.c_str(), s.size() + 1);
    return rep;
}
void PlaceFrame(uint8_t *b, float x, float y, float z)
{
    I3D_frame *f = AsFrame(b);
    f->m_localMatrix.m[3][0] = x;
    f->m_localMatrix.m[3][1] = y;
    f->m_localMatrix.m[3][2] = z;
    f->m_frameFlags &= ~uint32_t(FRMFLAGS_WMATRIX_VALID);
}
void PlaceFrame(uint8_t *b, S_Rng &r, float up)
{
    const float step = r.P(80) ? 1.0f : 0.37f;
    const int x = r.I(-6, 6), y = r.P(50) ? 0 : r.I(-4, 4), z = r.I(-6, 6);
    PlaceFrame(b, float(x) * step, float(y) * step + up, float(z) * step);
}
uint8_t *MakeSound(const std::string &name)
{
    uint8_t *b = NewFrame(FRAME_SOUND, name);
    AsFrame(b)->m_name = W().frames.back().name.c_str();
    return b;
}
// The sector at a place: by whole steps of 3 m, never null (the engine's GetSector falls back to the primary one).
uint32_t SectorAt(const float *p)
{
    const auto &s = B().sectors;
    const int cell = int(std::floor(p[0] / 3.0f)) * 3 + int(std::floor(p[2] / 3.0f)) * 5 + int(std::floor(p[1] / 4.0f));
    return reinterpret_cast<uint32_t>(s[Mix(B().salt, uint32_t(cell)) % s.size()]);
}
HRESULT OpenResult(const std::string &path)
{
    auto has = [&](const char *word) { return path.find(word) != std::string::npos; };
    if (has("nofile"))
        return I3DERR_NOFILE;
    if (has("second"))
        return has("sounds2") ? I3D_OK : I3DERR_NOFILE;
    if (has("ver1"))
        return I3DERR_BADFILEVERSION;
    if (has("time1"))
        return I3DERR_BADFILETIME;
    if (has("mem1"))
        return I3DERR_OUTOFMEM;
    if (has("cancel1"))
        return I3DERR_CANCELED;
    if (has("warn"))
        return 1;
    return I3D_OK;
}

void __stdcall HeardA(const S_HeardSound *s);
void __stdcall HeardB(const S_HeardSound *s);
void LogHeard(const char *who, const S_HeardSound *s)
{
    ++g_heard;
    g_log[g_side].push_back(std::string(who) + " heard " + VectorText(reinterpret_cast<uint32_t>(s), 4) + " listener " +
                            NameOf(reinterpret_cast<uint32_t>(s->listener)) + F(" intensity %.9g chapter %d source ",
                            double(s->intensity), s->chapter) + NameOf(reinterpret_cast<uint32_t>(s->source)));
}
void __stdcall HeardA(const S_HeardSound *s) { LogHeard("A", s); }
void __stdcall HeardB(const S_HeardSound *s) { LogHeard("B", s); }

void BuildSd(const S_SdCase &c)
{
    S_Rng r{c.worldSeed ^ 0x5D5D5D5Du};
    B() = S_SdBuilt();
    S_SdBuilt &b = B();
    b.salt = r.U();
    SetRole(c.role);
    // The sectors: the world's primary one, the indoor ones under it (or under each other).
    b.sectors.push_back(W().frames[9].bytes);
    AsFrame(b.sectors[0])->m_data = nullptr;
    for (int i = 0, n = r.I(1, 5); i < n; ++i) {
        uint8_t *s = NewFrame(FRAME_SECTOR, F("indoor%d", i));
        AsFrame(s)->m_name = W().frames.back().name.c_str();
        LinkUnder(s, b.sectors[r.P(70) ? 0 : size_t(r.I(0, int(b.sectors.size()) - 1))]);
        b.sectors.push_back(s);
    }
    std::vector<std::vector<uint8_t *>> out(b.sectors.size()), in(b.sectors.size());
    static const float radii[] = {0.5f, 1.0f, 1.0f, 1.3f, 2.0f, 2.2f, 3.0f, 3.5682482f, 4.0f, 0.0f, 0.1f};
    for (int i = 0, n = r.I(0, 10); i < n; ++i) {
        uint8_t *p = Block(0x1C0);
        *reinterpret_cast<void ***>(p) = EngineVtable("I3D_portal");
        Name(p, F("portal%d", i));
        const size_t from = size_t(r.I(0, int(b.sectors.size()) - 1)), to = size_t(r.I(0, int(b.sectors.size()) - 1));
        p[8] = r.P(55);
        Ref<float>(p, 0x190) = r.Pick(radii);
        Ref<uint8_t *>(p, 0x194) = b.sectors[from];
        Ref<uint8_t *>(p, 0x198) = b.sectors[to];
        out[from].push_back(p);
        in[to].push_back(p);
        b.portals.push_back(p);
    }
    auto list = [](const std::vector<uint8_t *> &v) {
        uint8_t **p = reinterpret_cast<uint8_t **>(Block(4 * v.size() + 4));
        std::copy(v.begin(), v.end(), p);
        return p;
    };
    for (size_t i = 0; i < b.sectors.size(); ++i) {
        Ref<uint8_t **>(b.sectors[i], 0x24C) = list(out[i]);
        Ref<int>(b.sectors[i], 0x254) = int(out[i].size());
        Ref<uint8_t **>(b.sectors[i], 0x25C) = list(in[i]);
        Ref<int>(b.sectors[i], 0x264) = int(in[i].size());
    }
    // The camera at a whole place; its matrix's w not 1 now and then.
    uint8_t *camera = Ref<uint8_t *>(W().scene, 0x15C);
    PlaceFrame(camera, r, 0.0f);
    if (r.P(10)) {
        AsFrame(camera)->GetMatrix();
        Ref<float>(camera, 0x7C) = 0.5f;
    }
    uint8_t *listener = Block(0x40);
    *reinterpret_cast<void ***>(listener) = EngineVtable("I3D_sound_listener");
    Name(listener, "sound listener");
    Ref<uint8_t *>(W().scene, 0x28C) = listener;
    // The sound frames, the AI listeners' frames (their actors: the world's, humans mostly).
    for (int i = 0; i < 3; ++i) {
        uint8_t *s = MakeSound(F("frame_sound%d", i));
        PlaceFrame(s, r, 0.0f);
        Ref<float>(s, 0x16C) = r.Pick(VOLUMES);
        b.sounds.push_back(s);
    }
    for (const W_Actor &a : W().actors)
        if (a.type == ACTOR_HUMAN)
            Name(g_side ? a.bytes + 0x98 : reinterpret_cast<uint8_t *>(&reinterpret_cast<C_Human *>(a.bytes)->m_body),
                 "body of " + a.name);
    for (int i = 0; i < 6 && !W().actors.empty(); ++i) {
        uint8_t *e = NewFrame(FRAME_JOINT, F("ear%d", i));
        AsFrame(e)->m_name = W().frames.back().name.c_str();
        PlaceFrame(e, r, r.P(75) ? -0.25f : 0.0f);
        uint8_t *data = Block(0x20);
        const uint32_t pick = r.U();
        Ref<uint8_t *>(data, 0) = r.P(75) && !W().humans.empty() ? W().actors[size_t(W().humans[pick % W().humans.size()])].bytes
                                                                 : W().actors[pick % W().actors.size()].bytes;
        AsFrame(e)->m_data = reinterpret_cast<S_FrameData *>(data);
        b.ears.push_back(e);
    }
    // The humans' body frames at whole places too (PlayDubbingWithNoise).
    for (int h : W().humans) {
        uint8_t *a = W().actors[size_t(h)].bytes;
        uint8_t *body = NewFrame(FRAME_JOINT, F("body%d", h));
        AsFrame(body)->m_name = W().frames.back().name.c_str();
        PlaceFrame(body, r, 0.0f);
        if (g_side)
            Ref<uint8_t *>(a, 0x260) = body;
        else
            reinterpret_cast<C_Human *>(a)->m_bodyFrame = AsFrame(body);
    }
    b.initialized = !r.P(8);
    b.listenerSector = r.I(0, int(b.sectors.size()) - 1);
    b.listenerNull = r.P(10);
    b.underwater = r.P(25);
    g_soundDriver[g_side] = Block(0x40);
    *reinterpret_cast<void ***>(g_soundDriver[g_side]) = EngineVtable("ISND_driver");
    Name(g_soundDriver[g_side], "sound driver");
    const uint32_t time = r.P(70) ? uint32_t(r.I(0, 200000)) : r.U();
    if (g_side)
        SetGameField(0x2C, time);
    else
        reinterpret_cast<C_game *>(g_portGameBuf)->m_time = time;
    Name(reinterpret_cast<const void *>(&HeardA), "A");
    Name(reinterpret_cast<const void *>(&HeardB), "B");

    // The table, in each side's layout.
    if (g_side) {
        uint8_t *chapters = Block(4 * c.chapters.size() + 4);
        for (size_t k = 0; k < c.chapters.size(); ++k) {
            uint8_t *chapter = Block(0x14), *groups = Block(4 * c.chapters[k].size() + 4);
            Ref<uint8_t *>(chapters, uint32_t(4 * k)) = chapter;
            Ref<uint8_t *>(chapter, 4) = groups;
            Ref<int>(chapter, 8) = Ref<int>(chapter, 0xC) = int(c.chapters[k].size());
            for (size_t g = 0; g < c.chapters[k].size(); ++g) {
                const S_GroupSpec &spec = c.chapters[k][g];
                if (spec.null)
                    continue;
                uint8_t *group = Block(0x18), *samples = Block(4 * spec.samples.size() + 4);
                Name(group, F("group %d/%d", int(k), int(g)));
                Ref<uint8_t *>(groups, uint32_t(4 * g)) = group;
                Ref<uint8_t *>(group, 4) = samples;
                Ref<int>(group, 8) = Ref<int>(group, 0xC) = int(spec.samples.size());
                group[0x14] = spec.always;
                for (size_t i = 0; i < spec.samples.size(); ++i) {
                    const S_SampleSpec &s = spec.samples[i];
                    if (s.null)
                        continue;
                    uint8_t *sample = Block(0x30);
                    Name(sample, F("sample %d/%d/%d", int(k), int(g), int(i)));
                    Ref<uint8_t *>(samples, uint32_t(4 * i)) = sample;
                    Ref<uint8_t *>(sample, 0) = Rep(s.file);
                    Ref<int>(sample, 4) = s.probability;
                    Ref<float>(sample, 8) = s.nearRange;
                    Ref<float>(sample, 0xC) = s.farRange;
                    Ref<float>(sample, 0x10) = s.unknown10;
                    Ref<float>(sample, 0x14) = s.volume;
                    Ref<float>(sample, 0x18) = s.unknown18;
                    b.samples.push_back(sample);
                }
            }
        }
        *OriginalAt<uint8_t *>(O_TABLE) = 1;
        *OriginalAt<uint8_t **>(O_TABLE + 4) = chapters;
        *OriginalAt<int *>(O_TABLE + 8) = *OriginalAt<int *>(O_TABLE + 0xC) = int(c.chapters.size());
    } else {
        g_soundTable.m_loaded = true;
        g_soundTable.m_chapters.clear();
        for (size_t k = 0; k < c.chapters.size(); ++k) {
            auto *chapter = new S_SoundChapter;
            g_soundTable.m_chapters.push_back(chapter);
            for (size_t g = 0; g < c.chapters[k].size(); ++g) {
                const S_GroupSpec &spec = c.chapters[k][g];
                S_SoundGroup *group = spec.null ? nullptr : new S_SoundGroup;
                chapter->groups.push_back(group);
                if (!group)
                    continue;
                Name(group, F("group %d/%d", int(k), int(g)));
                group->alwaysAudible = spec.always;
                for (size_t i = 0; i < spec.samples.size(); ++i) {
                    const S_SampleSpec &s = spec.samples[i];
                    S_SoundSample *sample = s.null ? nullptr : new S_SoundSample;
                    group->samples.push_back(sample);
                    if (!sample)
                        continue;
                    Name(sample, F("sample %d/%d/%d", int(k), int(g), int(i)));
                    sample->fileName = s.file.c_str();
                    sample->probability = s.probability;
                    sample->nearRange = s.nearRange;
                    sample->farRange = s.farRange;
                    sample->unknown10 = s.unknown10;
                    sample->volume = s.volume;
                    sample->unknown18 = s.unknown18;
                    b.samples.push_back(reinterpret_cast<uint8_t *>(sample));
                }
            }
        }
    }
}

// Indoor sectors without acoustics (before StartMission, after StopMission) get the test's: the original reads them
// unchecked.
void GiveAcoustics()
{
    for (size_t i = 1; i < B().sectors.size(); ++i) {
        I3D_frame *f = AsFrame(B().sectors[i]);
        if (f->m_data)
            continue;
        auto *a = reinterpret_cast<S_SectorAcoustics *>(Block(sizeof(S_SectorAcoustics)));
        *a = {reinterpret_cast<I3D_sector *>(f), 10.0f, 0.125f * float(i) + 0.1f};
        f->m_data = reinterpret_cast<S_FrameData *>(a);
    }
}

I3D_sound *&Master(uint8_t *sample)
{
    return g_side ? Ref<I3D_sound *>(sample, 0x1C) : reinterpret_cast<S_SoundSample *>(sample)->master;
}
std::vector<uint32_t> Words(const void *first, const void *last)
{
    return {static_cast<const uint32_t *>(first), static_cast<const uint32_t *>(last)};
}
std::vector<uint32_t> Pool(uint8_t *sample)
{
    if (g_side)
        return Words(Ref<void *>(sample, 0x24), Ref<void *>(sample, 0x28));
    const auto &pool = reinterpret_cast<S_SoundSample *>(sample)->pool;
    return Words(pool.data(), pool.data() + pool.size());
}

// A client offset of the module on the original's side: the server's has no music nor overlay stream (+0x48, +0x68).
constexpr uint32_t At(uint32_t client)
{
#ifdef HD2_DEDICATED
    return client > 0x68 ? client - 8 : client > 0x48 ? client - 4 : client;
#else
    return client;
#endif
}

// The module, the table and the cache at a case's end: freed, nothing logged.
void FreeSd()
{
    g_case = "";
    S_SdBuilt &b = B();
    if (g_side) {
        uint8_t *m = static_cast<uint8_t *>(OM());
        // (The containers' contents: the slots, the sound frames, the acoustics.)
        for (int i = 0; i < Ref<int>(m, 0x24); ++i)
            _aligned_free(Ref<uint8_t **>(m, 0x1C)[i]);
        for (uint32_t at : {At(0x80), At(0x90)})
            for (uint32_t p : Words(Ref<void *>(m, at), Ref<void *>(m, at + 4)))
                O_Delete(reinterpret_cast<void *>(p));
        OCall<void>(0x004335d0);
        for (uint8_t *s : b.samples)
            O_Delete(Ref<void *>(s, 0x24));
        using T_Void = void(OT *)(void *);
        OriginalAt<T_Void>(0x006d87a0)(OriginalAt<void *>(O_CACHE));
        *OriginalAt<uint32_t *>(O_CACHE + 0x38) = 0;
        *OriginalAt<int *>(O_TABLE + 8) = *OriginalAt<int *>(O_TABLE + 0xC) = 0;
    } else {
        for (auto *s : g_port->m_slots)
            delete s;
        for (S_SoundFrame *f : g_port->m_soundFrames)
            ::operator delete(f);
        for (S_SectorAcoustics *a : g_port->m_sectorAcoustics)
            delete a;
        delete g_port;
        g_port = nullptr;
        for (uint8_t *s : b.samples) {
            reinterpret_cast<S_SoundSample *>(s)->master = nullptr;
            reinterpret_cast<S_SoundSample *>(s)->pool.clear();
        }
        for (S_SoundChapter *c : g_soundTable.m_chapters)
            delete c;
        g_soundTable.m_chapters.clear();
        g_soundCache.Clear();
        g_soundCache.m_spare = nullptr;
    }
    g_log[g_side].clear();
}

void SetUpSdAnswers()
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
    g_answers["GetCameraModule"] = g_answers["C_game::GetCameraModule"];
    g_extraQuiet.insert("GetCameraModule");
    g_extraQuiet.insert("GetIGraph");
    g_answers["C_CameraModule::GetListenerSector"] = [](const std::vector<uint32_t> &) {
        return B().listenerNull ? 0u : reinterpret_cast<uint32_t>(B().sectors[size_t(B().listenerSector)]);
    };
    g_answers["C_CameraModule::GetState"] = [](const std::vector<uint32_t> &) { return uint32_t(B().underwater); };
    // A human's sector: by its name, none now and then.
    g_answers["S_HumanBody::GetSector"] = [](const std::vector<uint32_t> &a) {
        uint32_t h = B().salt;
        for (char c : NameOf(a[0]))
            h = Mix(h, uint32_t(uint8_t(c)));
        const auto &s = B().sectors;
        const size_t i = h % (s.size() + 1);
        return i == s.size() ? 0u : reinterpret_cast<uint32_t>(s[i]);
    };
    g_answers["I3D_scene::GetSector"] = [](const std::vector<uint32_t> &a) {
        return SectorAt(reinterpret_cast<const float *>(a[1]));
    };
    g_answers["I3D_portal::IsOn"] = [](const std::vector<uint32_t> &a) {
        return uint32_t(reinterpret_cast<uint8_t *>(a[0])[8]);
    };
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
    g_extraQuiet.insert("I3D_frame::EnumFrames");
    // The sounds.
    g_answers["I3D_sound::Open"] = [](const std::vector<uint32_t> &a) {
        uint8_t *s = reinterpret_cast<uint8_t *>(a[0]);
        const std::string path = reinterpret_cast<const char *>(a[1]);
        const HRESULT result = OpenResult(path);
        if (result >= 0) {
            uint8_t *source = Block(0x20);
            Ref<uint8_t *>(source, 0xC) = Rep(path);
            Ref<uint8_t *>(s, 0x140) = source;
            Ref<uint32_t>(s, 0x178) = a[2];
        }
        return uint32_t(result);
    };
    g_answers["I3D_sound::IsPlaying"] = [](const std::vector<uint32_t> &a) {
        uint8_t &playing = reinterpret_cast<uint8_t *>(a[0])[T_PLAYING];
        if (playing && NextFake() % 5 == 0)
            playing = 0;
        return uint32_t(playing);
    };
    g_answers["I3D_sound::Play"] = [](const std::vector<uint32_t> &a) {
        reinterpret_cast<uint8_t *>(a[0])[T_PLAYING] = 1;
        ++g_played;
        return 0u;
    };
    g_answers["I3D_sound::SetVolume"] = [](const std::vector<uint32_t> &a) {
        Ref<uint32_t>(reinterpret_cast<void *>(a[0]), 0x16C) = a[1];
        return 0u;
    };
    g_answers["ISND_driver::IsInitialized"] = [](const std::vector<uint32_t> &) { return uint32_t(B().initialized); };
    // The streams.
    g_answers["IGraph::CreateStream"] = [](const std::vector<uint32_t> &) {
        if (B().streamFails)
            return 0u;
        uint8_t *s = Block(0x40);
        *reinterpret_cast<void ***>(s) = EngineVtable("ISND_stream");
        Name(s, F("stream%d", int(B().streams.size())));
        B().streams.push_back(s);
        return reinterpret_cast<uint32_t>(s);
    };
    auto stream = [](const std::vector<uint32_t> &a) { return reinterpret_cast<uint8_t *>(a[0]); };
    g_answers["ISND_stream::Release"] = [](const std::vector<uint32_t> &) { return 0u; };
    g_answers["ISND_stream::IsPlaying"] = [stream](const std::vector<uint32_t> &a) { return uint32_t(stream(a)[S_PLAYING]); };
    g_answers["ISND_stream::Open"] = [](const std::vector<uint32_t> &a) {
        return uint32_t(OpenResult(reinterpret_cast<const char *>(a[1])));
    };
    g_answers["ISND_stream::Play"] = [stream](const std::vector<uint32_t> &a) {
        stream(a)[S_PLAYING] = 1;
        Ref<int>(stream(a), S_STATE) = 0;
        return 0u;
    };
    g_answers["ISND_stream::Stop"] = [stream](const std::vector<uint32_t> &a) {
        stream(a)[S_PLAYING] = 0;
        return 0u;
    };
    g_answers["ISND_stream::GetState"] = [stream](const std::vector<uint32_t> &a) { return Ref<uint32_t>(stream(a), S_STATE); };
    g_answers["ISND_stream::SetPosition"] = [stream](const std::vector<uint32_t> &a) {
        Ref<uint32_t>(stream(a), S_POSITION) = a[1];
        return 0u;
    };
    g_answers["ISND_stream::GetPosition"] = [stream](const std::vector<uint32_t> &a) {
        *reinterpret_cast<uint32_t *>(a[1]) = Ref<uint32_t>(stream(a), S_POSITION);
        return 0u;
    };
}

// ---- the dumps ----
std::string N(uint32_t p) { return NameOf(p); }
std::string N(const void *p) { return NameOf(reinterpret_cast<uint32_t>(p)); }
std::string Bits(float f)
{
    uint32_t u;
    std::memcpy(&u, &f, 4);
    return F("%.9g[%08x]", double(f), u);
}
#ifdef HD2_DEDICATED
constexpr bool HAS_STREAMS = false;
#else
constexpr bool HAS_STREAMS = true;
#endif
void StateText(std::vector<std::string> &out)
{
    const uint8_t *m = g_side ? static_cast<uint8_t *>(OM()) : nullptr;
    const C_SoundModule *p = g_port;
#define FIELD(T, off, member) (m ? Ref<T>(m, At(off)) : reinterpret_cast<const T &>(p->member))
    out.push_back("  volumes " + Bits(FIELD(float, 0x3C, m_masterVolume)) + F(" applied %d ", FIELD(uint8_t, 0x40, m_masterVolumeApplied)) +
                  Bits(FIELD(float, 0x44, m_musicVolume)) + F(" fade in %d timer %d warned %d %d", FIELD(int, 0xA0, m_fadeInTime),
                  m ? *OriginalAt<int *>(O_SECTOR_TIMER) : s_sectorUpdateTimer,
                  m ? *OriginalAt<uint8_t *>(O_WARNED) : int(s_warnedNoSample),
                  m ? *OriginalAt<uint8_t *>(O_WARNED + 1) : int(s_warnedNullSample)));
    out.push_back("  music " + N(HAS_STREAMS ? FIELD(uint32_t, 0x48, m_music) : 0u) + F(" track %d", FIELD(int, 0x4C, m_musicTrack)) + " target " +
                  Bits(FIELD(float, 0x50, m_musicFadeTarget)) + " fade " + Bits(FIELD(float, 0x54, m_musicFade)) + " speed " +
                  Bits(FIELD(float, 0x58, m_musicFadeSpeed)));
    out.push_back("  overlay " + N(HAS_STREAMS ? FIELD(uint32_t, 0x68, m_overlay) : 0u) + " target " + Bits(FIELD(float, 0x5C, m_overlayFadeTarget)) +
                  " fade " + Bits(FIELD(float, 0x60, m_overlayFade)) + " speed " + Bits(FIELD(float, 0x64, m_overlayFadeSpeed)));
    out.push_back(F("  crossfade %d track %d time %d position %d", FIELD(uint8_t, 0x6C, m_crossfadePending),
                    FIELD(int, 0x70, m_crossfadeTrack), FIELD(int, 0x74, m_crossfadeTime), FIELD(int, 0x78, m_crossfadePosition)));
    out.push_back("  listener sector " + N(FIELD(uint32_t, 0x9C, m_listenerSector)));
    for (int c = 0; c < SOUND_CHANNELS; ++c) {
        std::string s = F("  channel %d limit %d next %d:", c, FIELD(int, 0xA4 + 4 * uint32_t(c), m_channelLimit[c]),
                          FIELD(int, 0xB4 + 4 * uint32_t(c), m_channelNext[c]));
        const std::vector<uint32_t> slots = m ? Words(Ref<void *>(m, At(0xC8) + 16 * uint32_t(c)), Ref<void *>(m, At(0xCC) + 16 * uint32_t(c)))
                                              : Words(p->m_channelSlots[c].data(), p->m_channelSlots[c].data() + p->m_channelSlots[c].size());
        for (uint32_t i : slots)
            s += F(" %d", int(i));
        out.push_back(s);
    }
    auto list = [&](uint32_t off, const auto &v, int words) {
        return m ? Words(Ref<uint32_t *>(m, off), Ref<uint32_t *>(m, off) + Ref<int>(m, off + 8) * words)
                 : Words(v.data(), v.data() + v.size());
    };
    {
        const std::vector<uint32_t> v = list(0x0C, p->m_listeners, 3);
        std::string s = "  listeners";
        for (size_t i = 0; i + 2 < v.size(); i += 3)
            s += " [" + N(v[i]) + ", " + N(v[i + 1]) + ", " + N(v[i + 2]) + "]";
        out.push_back(s);
    }
    {
        std::string s = "  free";
        for (uint32_t i : list(0x2C, p->m_freeSlots, 1))
            s += F(" %d", int(i));
        out.push_back(s);
    }
    int index = 0;
    for (uint32_t at : list(0x1C, p->m_slots, 1)) {
        const auto *slot = reinterpret_cast<const C_SoundModule::S_SoundSlot *>(at);
        std::string s = F("  slot %d active %d sound ", index++, int(Ref<uint8_t>(slot, 0x10))) + N(slot->sound) + " sample " + N(slot->sample);
        // (The rest: the original's uninitialised until the slot's first use.)
        if (slot->active)
            s += " at " + Bits(slot->pos.x) + Bits(slot->pos.y) + Bits(slot->pos.z) + Bits(slot->pos.w) +
                 F(" chapter %d far ", slot->chapter) + Bits(slot->farRange) + " near " + Bits(slot->nearRange) + " volume " +
                 Bits(slot->volume) + " unknown " + Bits(slot->unknown28) + " source " + N(slot->source) + " on " + N(slot->attachTo) +
                 F(" flags %08x", slot->flags);
        out.push_back(s);
    }
    for (uint32_t at : m ? Words(Ref<void *>(m, At(0x90)), Ref<void *>(m, At(0x94)))
                         : Words(p->m_soundFrames.data(), p->m_soundFrames.data() + p->m_soundFrames.size())) {
        const auto *f = reinterpret_cast<const S_SoundFrame *>(at);
        out.push_back("  sound frame " + N(f->sound) + F(" track %d sector ", int(Ref<uint8_t>(f, 4))) + N(f->sector) + " base " +
                      Bits(f->baseVolume) + " factor " + Bits(f->sectorFactor));
    }
    for (uint32_t at : m ? Words(Ref<void *>(m, At(0x80)), Ref<void *>(m, At(0x84)))
                         : Words(p->m_sectorAcoustics.data(), p->m_sectorAcoustics.data() + p->m_sectorAcoustics.size())) {
        const auto *a = reinterpret_cast<const S_SectorAcoustics *>(at);
        out.push_back("  acoustics " + N(a->sector) + " open " + Bits(a->openArea) + " factor " + Bits(a->outdoorFactor) +
                      F(" its %d", int(AsFrame(reinterpret_cast<uint8_t *>(a->sector))->m_data == static_cast<const void *>(a))));
    }
#undef FIELD
    for (uint8_t *s : B().samples) {
        const std::vector<uint32_t> pool = Pool(s);
        if (!Master(s) && pool.empty())
            continue;
        std::string t = "  " + N(s) + " master " + N(Master(s)) + " pool";
        for (uint32_t i : pool)
            t += " " + N(i);
        out.push_back(t);
    }
    for (const S_FakeFrame &f : W().frames)
        if (AsFrame(f.bytes)->m_type == FRAME_SOUND)
            out.push_back("  " + f.name + F(" refs %d volume ", int(AsFrame(f.bytes)->m_refCount)) + Bits(Ref<float>(f.bytes, 0x16C)) +
                          " at " + VectorText(reinterpret_cast<uint32_t>(f.bytes + 0xB0), 3) +
                          F(" flags %08x", AsFrame(f.bytes)->m_frameFlags));
}

// ---- the steps ----
uint8_t *PickHuman(uint32_t pick)
{
    const auto &h = W().humans;
    return h.empty() ? nullptr : W().actors[size_t(h[pick % h.size()])].bytes;
}
S_vector PickPlace(S_Rng &r)
{
    const float step = r.P(80) ? 1.0f : 0.37f;
    const int x = r.I(-6, 6), y = r.P(50) ? 0 : r.I(-4, 4), z = r.I(-6, 6);
    return S_vector(float(x) * step, float(y) * step, float(z) * step);
}
const char *Hold(const std::string &s)
{
    uint8_t *p = Block(s.size() + 1);
    std::memcpy(p, s.c_str(), s.size() + 1);
    return reinterpret_cast<const char *>(p);
}
// Whether the request names a null or missing group or sample of the table: the server's Play only tells the listeners,
// which reads them unchecked (as the client's does, once Play has checked them).
bool ReadsNull(const S_SdCase &c, const S_SoundRequest &q)
{
    if (q.fileName)
        return false;
    if (q.chapter < 0 || q.chapter >= int(c.chapters.size()) || q.group < 0 || q.group >= int(c.chapters[size_t(q.chapter)].size()))
        return true;
    const S_GroupSpec &g = c.chapters[size_t(q.chapter)][size_t(q.group)];
    return g.null || (!g.samples.empty() && g.samples[0].null);
}
bool ServerReadsNull(const S_SdCase &c, const S_SoundRequest &q)
{
#ifdef HD2_DEDICATED
    return ReadsNull(c, q);
#else
    (void)c;
    (void)q;
    return false;
#endif
}
S_SoundRequest PickRequest(const S_SdCase &c, S_Rng &r, std::string &text)
{
    S_SoundRequest q;
    q.pos = PickPlace(r);
    q.posW = r.P(80) ? 0.0f : 1.0f;
    for (uint32_t bit : {0x01u, 0x02u, 0x04u, 0x08u, 0x10u, 0x20u, 0x40u, 0x80u})
        if (r.P(bit == 0x20 ? 50 : bit == 0x02 ? 6 : 15))
            q.flags |= bit;
    if (r.P(25))
        q.attachTo = AsFrame(r.P(60) && !B().ears.empty() ? B().ears[r.U() % B().ears.size()]
                                                          : W().frames[size_t(r.I(0, WORLD_FRAMES - 1))].bytes);
    const uint32_t pick = r.U();
    if (r.P(85))
        q.source = reinterpret_cast<C_Actor *>(PickHuman(pick));
    else if (r.P(50) && !W().actors.empty())
        q.source = reinterpret_cast<C_Actor *>(W().actors[pick % W().actors.size()].bytes);
    // (The listeners are told of humans' sounds alone; off the server a sound without a source may ask for it.)
    const int type = !q.source ? 0 : g_side ? Ref<int>(q.source, 0x18) : int(q.source->m_type);
    if (type != ACTOR_HUMAN && (q.source || (g_gameRole & GAME_ROLE_SERVER)))
        q.flags |= SOUND_SILENT_TO_AI;
    const int chapters = int(c.chapters.size());
    q.chapter = r.P(4) ? r.I(-2, 16) : r.P(15) ? SOUND_CHAPTER_WEAPON_SHOOTING : r.I(0, std::max(0, chapters - 1));
    const int groups = q.chapter >= 0 && q.chapter < chapters ? int(c.chapters[size_t(q.chapter)].size()) : 0;
    q.group = r.P(5) ? r.I(-1, 6) : r.I(0, std::max(0, groups - 1));
    if (r.P(25)) {
        q.fileName = Hold(r.P(70) ? FILES[r.I(0, 4)] : r.Pick(FILES));
        if (r.P(20))
            q.chapter = r.I(0, 13);
    }
    q.nearRange = r.Pick(RANGES) * 0.5f;
    q.farRange = r.Pick(RANGES);
    // (In every third case most sounds go to one channel, which fills and stops its oldest.)
    q.channel = c.worldSeed % 3 == 0 ? (r.P(15) ? SOUND_CHANNEL_NONE : int(c.worldSeed >> 4 & 3))
                : r.P(70)            ? SOUND_CHANNEL_NONE
                                     : r.I(0, 3);
    q.nearScale = r.Pick(SCALES);
    q.farScale = r.Pick(SCALES);
    q.volume = r.Pick(VOLUMES);
    text = VectorText(reinterpret_cast<uint32_t>(&q), 4) + F(" flags %02x on ", q.flags) + N(q.attachTo) + " source " + N(q.source) +
           F(" %d/%d file %s ranges %g %g channel %d scales %g %g volume %g", q.chapter, q.group, q.fileName ? q.fileName : "none",
             double(q.nearRange), double(q.farRange), q.channel, double(q.nearScale), double(q.farScale), double(q.volume));
    return q;
}
int SlotCount() { return g_side ? Ref<int>(OM(), 0x24) : int(g_port->m_slots.size()); }
C_SoundModule::S_SoundSlot *Slot(int i)
{
    return g_side ? Ref<C_SoundModule::S_SoundSlot **>(OM(), 0x1C)[i] : g_port->m_slots[size_t(i)];
}
const int TIMES[] = {0, 1, 16, 33, 100, 100, 250, 499, 500, 999, 1000, 1001, 1500, 2000, 2001, 5000, -5, 3333, 7, 10000};
const float LEVELS[] = {0.0f, 1.0f, 0.5f, 0.3f, 0.01f, 0.15f, 0.75f, 2.0f, -1.0f};

// The walking table's distances: both sides' own, over the sectors' user data (the acoustics put back after).
std::string RunHops(S_Rng &r)
{
    const auto &sectors = B().sectors;
    std::vector<S_FrameData *> data;
    for (uint8_t *s : sectors)
        data.push_back(AsFrame(s)->m_data);
    std::string s = "Hops";
    uint32_t origTable[4] = {}, origPath[4] = {};
    std::vector<S_SectorHops *> portTable;
    std::vector<I3D_sector *> portPath;
    if (g_side) {
        using T = void(OT *)(void *, void *);
        OriginalAt<T>(0x004314e0)(origTable, W().scene);
    } else {
        BuildSectorHopTable(portTable, reinterpret_cast<I3D_scene *>(W().scene));
    }
    const std::vector<uint32_t> table = g_side ? Words(reinterpret_cast<void *>(origTable[1]), reinterpret_cast<void *>(origTable[2]))
                                               : Words(portTable.data(), portTable.data() + portTable.size());
    auto show = [&]() {
        for (uint32_t at : table) {
            const auto *h = reinterpret_cast<const S_SectorHops *>(at);
            s += F(" [%s %d:", N(h->sector).c_str(), h->index);
            for (int i = 0; i < h->index; ++i)
                s += F(" %d/%d", int(h->entries[i].hops), int(h->entries[i].unknown1));
            s += "]";
        }
    };
    show();
    // Some pairs counted again, with another longest path, from some already walked.
    for (int n = r.I(0, 6); n > 0; --n) {
        auto *h = reinterpret_cast<S_SectorHops *>(table[r.U() % table.size()]);
        if (h->index)
            h->entries[r.U() % uint32_t(h->index)].hops = r.P(60) ? 0xFF : uint8_t(r.I(0, 11));
    }
    for (int n = r.I(1, 6); n > 0; --n) {
        auto *from = reinterpret_cast<I3D_sector *>(sectors[r.U() % sectors.size()]);
        auto *to = reinterpret_cast<I3D_sector *>(sectors[r.U() % sectors.size()]);
        const uint32_t longest = uint32_t(r.I(0, 5));
        using T = uint32_t(FC *)(I3D_sector *, I3D_sector *, void *, uint32_t);
        s += F(" count %d", int(uint8_t(g_side ? OriginalAt<T>(0x004312b0)(from, to, origPath, longest)
                                               : CountSectorHops(from, to, portPath, longest))));
        const S_vector a = PickPlace(r), b = PickPlace(r);
        I3D_sector *sa = r.P(10) ? nullptr : from, *sb = r.P(10) ? nullptr : to;
        const bool gradual = r.P(50);
        float factor = -3.0f;
        using T_Distance = float(__stdcall *)(float *, const S_vector *, const S_vector *, I3D_sector *, I3D_sector *, uint32_t);
        const float d = g_side ? OriginalAt<T_Distance>(0x00431120)(&factor, &a, &b, sa, sb, gradual)
                               : SectorHopDistance(factor, a, b, sa, sb, gradual);
        s += " distance " + Bits(d) + " factor " + Bits(factor);
    }
    show();
    if (!g_side)
        for (S_SectorHops *h : portTable) {
            delete[] h->entries;
            delete h;
        }
    O_Delete(reinterpret_cast<void *>(origTable[1]));
    O_Delete(reinterpret_cast<void *>(origPath[1]));
    for (size_t i = 0; i < sectors.size(); ++i)
        AsFrame(sectors[i])->m_data = data[i];
    return s;
}

void PutChunk(std::string &out, uint16_t id, const std::string &body, int sizeOff = 0)
{
    const uint32_t size = uint32_t(body.size()) + 6 + uint32_t(sizeOff);
    out.append(reinterpret_cast<const char *>(&id), 2);
    out.append(reinterpret_cast<const char *>(&size), 4);
    out += body;
}
std::string Int(int v) { return std::string(reinterpret_cast<const char *>(&v), 4); }
// A walk over the chunks as LoadGame does it: a size of 0 or less seeks back and never ends (both sides).
bool WalkEnds(const std::string &save)
{
    const int length = int(save.size());
    const auto size = [&](int at) { int v; std::memcpy(&v, save.data() + at + 2, 4); return v; };
    if (length < 6)
        return true;
    if (size(0) <= 0)
        return false;
    for (int at = 6; at < size(0) && at + 6 <= length; at += size(at)) {
        if (size(at) <= 0 || size(at) > 0x1000000)
            return false;
    }
    return true;
}
std::string MakeSaveOnce(S_Rng &r)
{
    std::string body;
    for (int n = r.I(0, 5); n > 0; --n) {
        switch (r.I(0, 9)) {
        case 0: case 1: case 2: PutChunk(body, 0xC1C, Int(r.I(-2, 6)) + std::string(size_t(r.P(15) ? r.I(1, 5) : 0), 'x')); break;
        case 3: case 4: case 5: PutChunk(body, 5000, Int(r.P(40) ? 0 : r.I(1, 90000)).substr(0, size_t(r.P(15) ? r.I(0, 3) : 4))); break;
        case 6: PutChunk(body, 4000, std::string(size_t(r.I(0, 2)), '\1')); break;
        case 7: PutChunk(body, uint16_t(r.P(50) ? 2000 : 77), std::string(size_t(r.I(0, 8)), '\2')); break;
        default: PutChunk(body, 5000, Int(r.I(0, 9000)), r.P(20) ? r.I(1, 4) : 0); break;
        }
    }
    if (r.P(12))
        body += std::string(size_t(r.I(1, 5)), '\1');   // (a header cut off; zeros never end the loop)
    std::string out;
    if (r.P(94))
        PutChunk(out, uint16_t(r.P(93) ? 2000 : 2001), body, r.P(8) ? r.I(1, 9) : 0);
    if (r.P(30))
        PutChunk(out, 5000, Int(1234));                 // (the next module's)
    return out;
}
std::string MakeSave(S_Rng &r)
{
    for (;;) {
        std::string save = MakeSaveOnce(r);
        if (WalkEnds(save))
            return save;
    }
}

std::string RunOp(const S_SdCase &c, const S_SdOp &op)
{
    const bool o = g_side != 0;
    S_SdBuilt &b = B();
    S_Rng r{op.seed};
    C_SoundModule *m = g_port;
    // (The original reads the music chapter unchecked.)
    if (c.chapters.size() <= SOUND_CHAPTER_MUSIC &&
        (op.kind == OP_MUSIC || op.kind == OP_OVERLAY || op.kind == OP_CROSSFADE || op.kind == OP_LOAD))
        return "(no music chapter)";
    switch (op.kind) {
    case OP_PLAY: {
        std::string text;
        const S_SoundRequest q = PickRequest(c, r, text);
        if (ServerReadsNull(c, q))
            return "Play (null)";
        const int slot = o ? OCall<int>(0x00433fa0, &q) : m->Play(q);
        return "Play " + text + F(" -> %d", slot);
    }
    case OP_PLAY_TABLE: {
        std::string text;
        S_SoundRequest q = PickRequest(c, r, text);
        if (c.chapters.empty())
            return "PlayTable (no table)";
        q.chapter = r.I(0, int(c.chapters.size()) - 1);
        if (r.P(90))
            q.group = r.I(0, std::max(0, int(c.chapters[size_t(q.chapter)].size()) - 1));
        // A sound left in the free slot it will take (nothing in the game leaves one).
        const int count = o ? Ref<int>(OM(), 0x34) : int(m->m_freeSlots.size());
        const int *list = o ? Ref<int *>(OM(), 0x2C) : m->m_freeSlots.data();
        // (The slot used is list[list[last]]: past the list's end the original reads garbage.)
        if (count && list[count - 1] >= count)
            return "PlayTable (past the free list)";
        if (count && r.P(80)) {
            auto *slot = Slot(list[list[count - 1]]);
            if (!slot->sound)
                slot->sound = reinterpret_cast<I3D_sound *>(MakeSound(F("left%d", W().created++)));
        }
        auto *owner = r.P(95) ? reinterpret_cast<I3D_scene *>(W().scene) : nullptr;
        if (ServerReadsNull(c, q))
            return "PlayTable (null)";
        const int slot = o ? OCall<int>(0x00435240, owner, &q) : m->PlayTableSound(owner, q);
        return F("PlayTable %d/%d %d ", q.chapter, q.group, owner != nullptr) + text + F(" -> %d", slot);
    }
    case OP_STOP: {
        int index = r.P(15) ? r.I(-3, 60) : r.I(0, std::max(0, SlotCount() - 1));
        const int was = index;
        if (o)
            OCall<void>(0x00437340, &index);
        else
            m->Stop(&index);
        return F("Stop %d -> %d", was, index);
    }
    case OP_STOP_ALL: {
        const bool release = r.P(50) && !c.nulls, keep = r.P(50);
        if (o)
            OCall<void>(0x004361f0, uint32_t(release), uint32_t(keep));
        else
            m->StopAll(release, keep);
        return F("StopAll %d %d", release, keep);
    }
    case OP_UPDATE: {
        const int delta = r.Pick(TIMES);
        if (o)
            OCall<void>(0x004368d0, delta);
        else
            m->Update(delta);
        return F("Update %d", delta);
    }
    case OP_LIMIT: {
        const int channel = r.I(0, 3), limit = r.P(40) ? 1 : r.I(1, 5);
        if (o)
            OCall<void>(0x004324c0, channel, limit);
        else
            m->SetChannelLimit(channel, limit);
        return F("SetChannelLimit %d %d", channel, limit);
    }
    case OP_LISTENER: {
        if (b.ears.empty())
            return "AddListener (no actors)";
        I3D_frame *ear = AsFrame(b.ears[r.U() % b.ears.size()]);
        const T_SoundHeardProc proc = r.P(8) ? nullptr : r.P(50) ? HeardA : HeardB;
        const int i = o ? OCall<int>(0x00433ed0, ear, proc) : m->AddListener(ear, proc);
        return "AddListener " + N(ear) + F(" -> %d", i);
    }
    case OP_UNLISTEN: {
        const int i = r.I(-2, 6);
        const bool done = o ? (OCall<uint32_t>(0x00433e80, i) & 0xFF) != 0 : m->RemoveListener(i);
        return F("RemoveListener %d -> %d", i, done);
    }
    case OP_REQUEST: {
        std::string text;
        S_SoundRequest q = PickRequest(c, r, text);
        if (!q.fileName) {                              // (a group and first sample that are there)
            if (q.chapter < 0 || q.chapter >= int(c.chapters.size()) || q.group < 0 ||
                q.group >= int(c.chapters[size_t(q.chapter)].size()))
                return "NotifyListenersForRequest (no group)";
            const S_GroupSpec &g = c.chapters[size_t(q.chapter)][size_t(q.group)];
            if (g.null || (!g.samples.empty() && g.samples[0].null))
                return "NotifyListenersForRequest (null)";
        }
        const bool done = o ? (OCall<uint32_t>(0x00435dc0, &q) & 0xFF) != 0 : m->NotifyListenersForRequest(q);
        return "NotifyListenersForRequest " + text + F(" -> %d", done);
    }
    case OP_DUBBING: {
        C_Human *owner = reinterpret_cast<C_Human *>(r.P(75) ? PickHuman(r.U()) : nullptr);
        I3D_frame *frame = r.P(80) ? AsFrame(W().frames[size_t(r.I(0, WORLD_FRAMES - 1))].bytes) : nullptr;
        const int dubbing = r.P(25) ? 0 : r.I(1, 9999);
        const float nearRange = r.Pick(RANGES) * 0.5f, farRange = r.Pick(RANGES);
        const bool subtitle = r.P(50);
        if (r.P(35)) {
            const bool done = o ? (OCall<uint32_t>(0x00436470, owner, frame, dubbing, nearRange, farRange, uint32_t(subtitle)) & 0xFF) != 0
                                : m->PlayDubbing(owner, frame, dubbing, nearRange, farRange, subtitle);
            return F("PlayDubbing %d -> %d", dubbing, done);
        }
        uint32_t flags = (r.P(15) ? 1u : 0u) | (r.P(30) ? 2u : 0u) | (r.P(50) ? 0x20u : 0u);
        if (!owner)
            flags |= 1;
        const bool done = o ? (OCall<uint32_t>(0x00436520, owner, frame, dubbing, nearRange, farRange, uint32_t(subtitle), flags) & 0xFF) != 0
                            : m->PlayDubbingWithNoise(owner, frame, dubbing, nearRange, farRange, subtitle, flags);
        return F("PlayDubbingWithNoise %d ranges %g %g flags %02x -> %d", dubbing, double(nearRange), double(farRange), flags, done);
    }
    case OP_FRAME: {
        uint8_t *sound = b.sounds[r.U() % b.sounds.size()];
        if (r.P(40))
            PlaceFrame(sound, r, 0.0f);
        const bool track = r.P(60);
        auto *f = reinterpret_cast<I3D_sound *>(sound);
        const S_SoundFrame *entry = o ? OCall<S_SoundFrame *>(0x00432710, f, uint32_t(track)) : m->RegisterSoundFrame(f, track);
        return "RegisterSoundFrame " + N(sound) + F(" %d -> ", track) + (entry ? N(entry->sound) : "null");
    }
    case OP_WOBBLE: {
        const bool on = r.P(75);
        if (o)
            OCall<void>(0x00436840, uint32_t(on));
        else
            m->SetDopplerWobble(on);
        return F("SetDopplerWobble %d", on);
    }
    case OP_MUSIC: {
        const int track = r.I(-1, 4), position = r.P(50) ? 0 : r.I(1, 90000);
        if (o)
            OCall<void>(0x004370f0, track, position);
        else
            m->SetBackgroundMusic(track, position);
        return F("SetBackgroundMusic %d %d", track, position);
    }
    case OP_FADE: {
        const float level = r.Pick(LEVELS);
        const int time = r.Pick(TIMES);
        const bool overlay = r.P(40);
        if (o)
            OCall<void>(overlay ? 0x00436ed0 : 0x00436e90, level, time);
        else if (overlay)
            m->FadeOverlay(level, time);
        else
            m->FadeBackgroundMusic(level, time);
        return F("Fade %d %g %d", overlay, double(level), time);
    }
    case OP_OVERLAY: {
        const int track = r.P(25) ? -1 : r.I(-2, 4);
        if (o)
            OCall<void>(0x00436f60, track);
        else
            m->PlayMusic(track);
        return F("PlayMusic %d", track);
    }
    case OP_CROSSFADE: {
        const int track = r.I(-1, 4), time = r.P(85) ? r.Pick(TIMES) : int(r.U()), position = r.P(50) ? 0 : r.I(1, 90000);
        if (o)
            OCall<void>(0x00436f10, track, time, position);
        else
            m->CrossfadeMusic(track, time, position);
        return F("CrossfadeMusic %d %d %d", track, time, position);
    }
    case OP_VOLUME: {
        const float level = r.Pick(LEVELS);
        const bool music = r.P(50);
        const float v = o ? OCall<float>(music ? 0x00433510 : 0x00433550, level) : music ? m->SetMusicVolume(level) : m->SetMasterVolume(level);
        return F("Set%sVolume %g -> ", music ? "Music" : "Master", double(level)) + Bits(v);
    }
    case OP_GET: {
        switch (r.I(0, 5)) {
        case 0: {
            const int i = r.P(20) ? r.I(-2, 60) : r.I(0, std::max(0, SlotCount() - 1));
            return F("GetSound %d -> ", i) + N(o ? OCall<I3D_sound *>(0x004374a0, i) : m->GetSound(i));
        }
        case 1: {
            const int chapter = r.I(-1, 15), group = r.I(-1, 4);
            return F("GetGroup %d %d -> ", chapter, group) + N(o ? OCall<S_SoundGroup *>(0x004326d0, chapter, group) : m->GetGroup(chapter, group));
        }
        case 2: {
            const int id = r.I(0, 12);
            return F("GetDubbingSampleSize %d -> %d", id, o ? OCall<int>(0x004326c0, id) : m->GetDubbingSampleSize(id));
        }
        case 3: return F("GetBackgroundMusic -> %d", o ? OCall<int>(0x00433800) : m->GetBackgroundMusic());
        case 4: return F("GetBackgroundMusicPosition -> %d", o ? OCall<int>(0x00433810) : m->GetBackgroundMusicPosition());
        default: return "GetMusicVolume -> " + Bits(o ? OCall<float>(0x00433830) : m->GetMusicVolume());
        }
    }
    case OP_EVENT: {
        const int which = op.seed ? r.I(0, 4) : 2;
        const bool server = op.seed ? r.P(70) : true;
        static const uint32_t at[] = {0x004338d0, 0x004338f0, 0x00433840, 0x004338a0, 0x00433910};
        static const char *const names[] = {"LoadMissionData", "FreeMissionData", "StartMission", "StopMission", "RestartMission"};
        if (c.nulls && which != 4)
            return "(no event: nulls in the table)";
        if (o)
            OCall<void>(at[which], uint32_t(server));
        else
            switch (which) {
            case 0: m->LoadMissionData(server); break;
            case 1: m->FreeMissionData(server); break;
            case 2: m->StartMission(server); break;
            case 3: m->StopMission(server); break;
            default: m->RestartMission(server); break;
            }
        return F("%s %d", names[which], server);
    }
    case OP_SAVE: {
        const char *name = "sd_save.bin";
        bool done;
        {
            C_chunk chunk;
            chunk.Open(name, true);
            done = o ? (OCall<uint32_t>(0x00433950, &chunk) & 0xFF) != 0 : m->SaveGame(chunk);
            chunk.Close();
        }
        std::string s = F("SaveGame -> %d", done);
        for (char ch : g_overrides[name])
            s += F(" %02x", uint8_t(ch));
        return s;
    }
    case OP_LOAD: {
        const char *name = "sd_load.bin";
        std::string file = MakeSave(r);
        const int parents = r.I(0, 2);
        for (int i = 0; i < parents; ++i) {
            std::string outer;
            PutChunk(outer, 99, file);
            file = outer;
        }
        g_overrides[name] = file;
        C_chunk chunk;
        chunk.Open(name, false);
        uint16_t id = 0;
        for (int i = 0; i < parents; ++i)
            chunk.Descend(id);
        const bool done = o ? (OCall<uint32_t>(0x00433b10, &chunk) & 0xFF) != 0 : m->LoadGame(chunk);
        std::string s = F("LoadGame -> %d depth %d at %d of %d", done, chunk.m_depth, chunk.GetPosition(), int(file.size()));
        chunk.Close();
        return s;
    }
    case OP_HOPS:
        return RunHops(r);
    case OP_DISTANCE: {
        const S_vector from = PickPlace(r), to = PickPlace(r);
        auto sector = [&]() { return r.P(15) ? nullptr : reinterpret_cast<I3D_sector *>(b.sectors[r.U() % b.sectors.size()]); };
        I3D_sector *sa = sector(), *sb = sector();
        const bool portal = r.P(80);
        float factor = -3.0f;
        const float d = o ? OCall<float>(portal ? 0x00432be0 : 0x00433330, &factor, &from, &to, sa, sb, 0u)
                        : portal ? PortalDistance(factor, from, to, sa, sb) : SectorDistance(factor, from, to, sa, sb);
        return F("%sDistance ", portal ? "Portal" : "Sector") + N(sa) + " " + N(sb) + " -> " + Bits(d) + " factor " + Bits(factor);
    }
    case OP_POKE:
        switch (r.I(0, 10)) {
        case 0:
            b.underwater = r.P(50);
            return "poke water";
        case 1:
            b.listenerSector = r.I(0, int(b.sectors.size()) - 1);
            b.listenerNull = r.P(10);
            return "poke listener sector";
        case 2:
            b.initialized = r.P(70);
            return "poke driver";
        case 3: case 4: {
            if (b.streams.empty())
                return "poke (no stream)";
            uint8_t *s = b.streams[r.U() % b.streams.size()];
            if (r.P(40))
                s[S_PLAYING] = r.P(50);
            else
                Ref<int>(s, S_STATE) = r.P(80) ? 1 : 2;
            Ref<int>(s, S_POSITION) += r.I(0, 2000);
            return "poke " + N(s) + F(" %d %d", s[S_PLAYING], Ref<int>(s, S_STATE));
        }
        case 5: {
            static const uint32_t roles[] = {3, 3, 2, 1, 0};
            const uint32_t role = r.Pick(roles);
            SetRole(role);
            return F("poke role %u", role);
        }
        case 6:
            PlaceFrame(Ref<uint8_t *>(W().scene, 0x15C), r, 0.0f);
            return "poke camera";
        case 7:
            PlaceFrame(b.sounds[r.U() % b.sounds.size()], r, 0.0f);
            return "poke sound frame";
        case 8: {
            if (!b.portals.empty())
                b.portals[r.U() % b.portals.size()][8] ^= 1;
            return "poke portal";
        }
        case 9: {
            if (!SlotCount())
                return "poke (no slot)";
            auto *slot = Slot(int(r.U() % uint32_t(SlotCount())));
            if (slot->sound)
                reinterpret_cast<uint8_t *>(slot->sound)[T_PLAYING] = r.P(20);
            return "poke slot sound";
        }
        default:
            b.streamFails = r.P(40);
            return "poke stream creation";
        }
    }
    return "?";
}

volatile DWORD g_caseStart;
DWORD WINAPI Watchdog(void *)
{
    for (;;) {
        Sleep(1000);
        const DWORD start = g_caseStart;
        if (start && GetTickCount() - start > 60000) {
            std::printf("sd_diff: HANG in %s (%s)\n", g_current.c_str(), g_case);
            std::fflush(stdout);
            ExitProcess(4);
        }
    }
}

void RunSdCase(const S_SdCase &c)
{
    g_caseStart = GetTickCount();
    ++g_sdCases;
    g_holdFrees = true;
    g_current = F("case %d", g_sdCases);
    const uint32_t fakeBase = U32(), randSeed = U32();
    S_Result r;
    for (int side = 1; side >= 0; --side) {
        g_side = side;
        FreeWorld(side);
        BuildWorld(side, c.worldSeed);
        g_case = "";
        BuildSd(c);
        if (side) {
            std::memset(OM(), 0, At(0x104));                 // (a static object)
            OCall<void>(0x004336d0, int(MODULE_SOUND), "Sound");
            *OriginalAt<int *>(O_SECTOR_TIMER) = 0;
            *OriginalAt<uint16_t *>(O_WARNED) = 0;
            *OriginalAt<int *>(O_CACHE + 0x34) = c.cacheRoom;
        } else {
            g_port = new C_SoundModule(MODULE_SOUND, "Sound");
            s_sectorUpdateTimer = 0;
            s_warnedNoSample = s_warnedNullSample = false;
            g_soundCache.SetMaxEntries(uint32_t(c.cacheRoom));
        }
        g_fakeBase = fakeBase;
        g_fakeCount = 0;
        std::srand(randSeed);
        g_log[side].clear();
        std::vector<std::string> &out = side ? r.orig : r.port;
        g_case = SIDE_NAMES[side];
        GiveAcoustics();
        StateText(out);
        for (const S_SdOp &op : c.ops) {
            ++g_sdOps;
            g_opCounts[op.kind] += side == 0;
            static const bool trace = std::getenv("HD2_SD_TRACE") != nullptr;
            if (trace)
                std::printf("trace %s op %s\n", SIDE_NAMES[side], OP_NAMES[op.kind]);
            out.push_back(RunOp(c, op));
            for (const std::string &s : g_log[side])
                out.push_back("  call " + s);
            g_log[side].clear();
            StateText(out);
            GiveAcoustics();
        }
        if (!side)
            for (uint8_t *s : B().samples)
                g_pooled += int(Pool(s).size());
        FreeSd();
    }
    static const int only = std::getenv("HD2_SD_ONLY") ? std::atoi(std::getenv("HD2_SD_ONLY")) : 0;
    if (g_sdShow && (!only || only == g_sdCases)) {
        std::printf("%s\n", g_current.c_str());
        for (const std::string &s : r.port)
            std::printf("  %s\n", s.c_str());
        if (g_sdShow == 2)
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

void SetUpSd()
{
    SetUpCmd();
    SetUpSdAnswers();
    const struct {
        uint32_t at;
        const void *to;
    } redirects[] = {
        {0x007e5398, reinterpret_cast<const void *>(&O_dtaSeek)},
        {0x007e5392, reinterpret_cast<const void *>(&O_dtaWrite)},
        {0x007e539e, reinterpret_cast<const void *>(&O_dtaRead)},
        {0x007e52d8, reinterpret_cast<const void *>(&O_dbgPrintf)},
        {0x007e531a, reinterpret_cast<const void *>(&SoundDriver)},
        {0x007e562e, reinterpret_cast<const void *>(&O_Atexit)},
        {0x007e53c2, reinterpret_cast<const void *>(&O_AlignedMalloc)},
        {0x007e559c, reinterpret_cast<const void *>(&O_AlignedFree)},
        {0x0044a8a0, reinterpret_cast<const void *>(&O_EntriesDown)},
        {0x004378a0, reinterpret_cast<const void *>(&O_EraseEntry)},
    };
    for (const auto &x : redirects)
        RedirectOriginal(x.at, x.to);
    if (*OriginalAt<uint32_t *>(0x0098bcc0) != 2) {     // (the original's library lock, for its maps)
        InitializeCriticalSection(OriginalAt<CRITICAL_SECTION *>(0x0098bca8));
        *OriginalAt<uint32_t *>(0x0098bcc0) = 2;
    }
    // The sound caches: two directories.
    OriginalAt<void (*)()>(0x006d5370)();
    uint8_t *buf = static_cast<uint8_t *>(O_New(8 * 256));
    *OriginalAt<uint8_t **>(O_CACHE + 0x18) = buf;
    *OriginalAt<uint8_t **>(O_CACHE + 0x1C) = buf;
    *OriginalAt<uint8_t **>(O_CACHE + 0x20) = buf + 8 * 256;
    using T_AddDir = void(OT *)(void *, const char *);
    for (const char *dir : {"sounds\\", "sounds2"}) {
        reinterpret_cast<T_AddDir>((*OriginalAt<void ***>(O_CACHE))[0x18 / 4])(OriginalAt<void *>(O_CACHE), dir);
        g_soundCache.AddDir(dir);
    }
    // The sound tables: the original's by its constructor; a few dubbings' lengths (its map's nodes: left +0, parent +4,
    // right +8, the id +0xC, the length +0x10).
    using T_Table = void *(OT *)(void *);
    OriginalAt<T_Table>(0x004394d0)(OriginalAt<void *>(O_TABLE));
    static const int lengths[][2] = {{1, 1500}, {3, 99}, {4, 100}, {7, 101}, {9, -5}, {10, 60000}};
    for (const auto &x : lengths) {
        g_soundTable.m_dubbingLengths[x[0]] = x[1];
        using T_Size = int(OT *)(void *, int);
        OriginalAt<T_Size>(0x00439a10)(OriginalAt<void *>(O_TABLE), x[0]);
        uint8_t *node = Ref<uint8_t *>(*OriginalAt<uint8_t **>(O_TABLE + 0x18), 4);
        while (Ref<int>(node, 0xC) != x[0])
            node = Ref<uint8_t *>(node, x[0] < Ref<int>(node, 0xC) ? 0 : 8);
        Ref<int>(node, 0x10) = x[1];
    }
}

}  // namespace H

int main()
{
    using namespace H;
    std::puts("sd_diff: main");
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
        std::printf("sd_diff: no original executable (HD2_ORIGINAL_EXE): nothing to compare with\n");
        return 1;
    }
    _controlfp(0x00020000u, 0x00030000u);                       // _PC_24, _MCW_PC: the game's precision
    if (const char *s = std::getenv("HD2_SD_SEED"))
        g_seed = uint32_t(std::strtoul(s, nullptr, 10)) | 1;
    if (const char *s = std::getenv("HD2_SD_SHOW"))
        g_sdShow = std::atoi(s) ? std::atoi(s) : 1;
    int cases = std::getenv("HD2_SD_QUICK") ? 300 : 1500;
    if (const char *s = std::getenv("HD2_SD_CASES"))
        cases = std::atoi(s);
    new (&reinterpret_cast<C_game *>(g_portGameBuf)->m_missionName) C_str();
    SetUp();
    SetUpSd();
    SetMission("AFRICA1");
    CreateThread(nullptr, 0, Watchdog, nullptr, 0, nullptr);
    for (int n = 0; n < cases; ++n)
        RunSdCase(RandomSdCase());
    std::printf("sd_diff: %d cases (", g_sdCases);
    for (int k = 0; k < OP_COUNT; ++k)
        std::printf("%s%s %d", k ? ", " : "", OP_NAMES[k], g_opCounts[k]);
    std::printf("), heard %d, played %d, pooled %d, %d calls logged, %d skipped (overruns), %d checks, %d failures\n",
                g_heard / 2, g_played / 2, g_pooled, g_calls[0], g_overruns, checks, failures);
    return failures != 0;
}
