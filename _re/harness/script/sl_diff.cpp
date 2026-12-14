// The speech slots, the material tables and the debug lines (game/speech_slots.cpp) against the original executable's
// (0x0071e1e0..0x0071fe43). cmd_diff.cpp's world, fakes and call logger are included (CMD_DIFF_NO_MAIN); the calls go
// through sl_calls.s / sl_calls.inc (gen_cmd_calls.py sl). The engine is the test's: sounds with a playing flag, a
// position and a length, mouths ('SMMR' visuals) whose SetWeight calls are logged, the files in memory.
//
// Each case: speakers (humans and plain frames) with or without a mouth, another kind of visual as the mouth, the head
// under it; lip-sync files of 1 to 12 frames, empty or missing; then a random sequence over every function, the slots'
// states, timers, sounds and frames poked between. After each step: the 16 slots (the lip data by its bytes), the resync
// count, the sounds' fields, the frames' flags and places, the files opened, the answer and every call made.
//
// Not given (the original reads before or past the lip data): a file that says 0 frames or holds fewer than it says.
// MinGW; build_sl.bat; runs sl_diff.exe ("sl_diff: N cases ..., N checks, 0 failures"). Env: HD2_SL_CASES (default
// 1,500; HD2_SL_QUICK: 300), HD2_SL_SEED, HD2_SL_SHOW (1: the port's lines; 2: both), HD2_SL_ONLY (the case shown).
#define HARNESS_NAME "sl_diff"
#define CMD_CALLS_INC "sl_calls.inc"
#define CMD_DIFF_NO_MAIN
#include "cmd_diff.cpp"

#define private public
#define protected public
#include "game/speech_slots.cpp"
#undef protected
#undef private

S_CarEffectDef *g_carEffects;
uint32_t g_carEffectCount;
S_MaterialDef *g_materials;
uint32_t g_materialCount;

// ---- the port's side of what the test provides ----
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
I3D_sector *C_Actor::GetSector() const { return nullptr; }
int ShowMessage(const char *, const char *, unsigned int) { return 0; }
C_Module::C_Module(int id, const char *name) : m_name(name), m_id(id) {}
C_Module::~C_Module() {}

namespace H {

#define FC __attribute__((fastcall))
template <class T> T &Ref(const void *p, uint32_t off)
{
    return *reinterpret_cast<T *>(const_cast<uint8_t *>(static_cast<const uint8_t *>(p)) + off);
}
constexpr uint32_t O_SLOTS = 0x008cb8e0, O_RESYNC = 0x008cbd20, O_LINE_COUNT = 0x0097b9a8, O_LINE_NEXT = 0x00844230,
                   O_EFFECTS = 0x0097b9ac, O_EFFECT_COUNT = 0x0097b9b0, O_MATERIALS = 0x0097b9b4,
                   O_MATERIAL_COUNT = 0x0097b9b8;
S_SpeechSlot *Slots() { return g_side ? OriginalAt<S_SpeechSlot *>(O_SLOTS) : g_slots; }
int &Resync() { return g_side ? *OriginalAt<int *>(O_RESYNC) : g_resyncCount; }
template <class R, class... A> R OFast(uint32_t at, A... args) { return OriginalAt<R(FC *)(A...)>(at)(args...); }

enum {
    OP_FIND, OP_ATTACH_HUMAN, OP_ATTACH_FRAME, OP_PLAY, OP_SPEAK, OP_UPDATE, OP_STOP, OP_STOP_FRAME, OP_RESET, OP_FREE,
    OP_CLEAR, OP_RELEASE_HUMAN, OP_SPEAKING, OP_REFRESH, OP_PAUSE, OP_LINE, OP_MATERIALS, OP_POKE, OP_COUNT
};
const char *const OP_NAMES[] = {"Find", "AttachHuman", "AttachFrame", "Play", "Speak", "Update", "Stop", "StopFrame",
                                "Reset", "Free", "Clear", "ReleaseHuman", "Speaking", "Refresh", "Pause", "Line",
                                "Materials", "Poke"};
const int OP_WEIGHTS[] = {3, 6, 6, 8, 16, 34, 3, 4, 1, 1, 1, 3, 4, 4, 7, 3, 2, 22};
static_assert(sizeof OP_WEIGHTS / sizeof *OP_WEIGHTS == OP_COUNT, "a weight per step");
struct S_SlOp {
    int kind;
    uint32_t seed;
};
struct S_SlCase {
    uint32_t worldSeed = 0;
    std::vector<S_SlOp> ops;
};
int g_slCases, g_slOps, g_weights, g_opCounts[OP_COUNT], g_slShow;

// A step's own numbers (the same on both sides).
struct S_Rng {
    uint32_t seed, n = 0;
    uint32_t U() { return Mix(seed, n++); }
    int I(int lo, int hi) { return lo + int(U() % uint32_t(hi - lo + 1)); }
    bool P(int percent) { return int(U() % 100) < percent; }
    template <class T, size_t N> T Pick(const T (&v)[N]) { return v[U() % N]; }
};

S_SlCase RandomSlCase()
{
    S_SlCase c;
    S_Rng r{U32()};
    c.worldSeed = r.U();
    int all = 0;
    for (int w : OP_WEIGHTS)
        all += w;
    for (int n = r.I(5, 60); n > 0; --n) {
        int at = r.I(0, all - 1), kind = 0;
        while (at >= OP_WEIGHTS[kind])
            at -= OP_WEIGHTS[kind++];
        c.ops.push_back({kind, r.U() | 1});
    }
    return c;
}

// ---- the world ----
constexpr int F_MOUTH = 0x5F0, F_HEAD = 0x5F4;          // (a frame's children "a" and "f": the test's)
constexpr int T_PLAYING = 0x300, T_POSITION = 0x304, T_LENGTH = 0x308;   // (a sound's: the test's)
constexpr int DUBBINGS = 14;                            // (1 .. 14; 0 and 15 have no file)
std::vector<uint8_t *> g_speakers[2], g_extras[2];      // the speakers' frames, the humans' +0x2B8 / +0x2BC frames

uint8_t *HumanAt(uint32_t pick)
{
    const auto &h = W().humans;
    return h.empty() ? nullptr : W().actors[size_t(h[pick % h.size()])].bytes;
}
uint8_t *&HumanFrame(uint8_t *human)
{
    return g_side ? Ref<uint8_t *>(human, 0x20) : reinterpret_cast<uint8_t *&>(reinterpret_cast<C_Human *>(human)->m_frame);
}

void BuildSl(const S_SlCase &c)
{
    S_Rng r{c.worldSeed ^ 0x51515151u};
    auto &speakers = g_speakers[g_side];
    auto &extras = g_extras[g_side];
    speakers.clear();
    extras.clear();
    for (int i = 0; i < 6; ++i) {
        uint8_t *f = NewFrame(FRAME_MODEL, F("speaker%d", i));
        if (r.P(85)) {
            uint8_t *mouth = NewFrame(FRAME_VISUAL, F("mouth%d", i));
            W().frames.back().visualType = r.P(88) ? uint32_t(I3DVISUAL_SINGLEMORPH) : 0x4A424F56u;
            Ref<void **>(mouth, 0x120) = EngineVtable("I3D_morph");
            Name(mouth + 0x120, F("morph%d", i));
            Ref<uint8_t *>(f, F_MOUTH) = mouth;
            if (r.P(60))
                Ref<uint8_t *>(mouth, F_HEAD) = NewFrame(FRAME_JOINT, F("head%d", i));
        }
        speakers.push_back(f);
    }
    for (int i = 0; i < 4; ++i)
        extras.push_back(NewFrame(FRAME_JOINT, F("extra%d", i)));
    for (int h : W().humans) {
        uint8_t *a = W().actors[size_t(h)].bytes;
        HumanFrame(a) = r.P(93) ? speakers[r.U() % speakers.size()] : nullptr;
        uint8_t *x = r.P(60) ? extras[r.U() % extras.size()] : nullptr, *y = r.P(60) ? extras[r.U() % extras.size()] : nullptr;
        if (g_side) {
            Ref<uint8_t *>(a, 0x2B8) = x;
            Ref<uint8_t *>(a, 0x2BC) = y;
        } else {
            reinterpret_cast<uint8_t *&>(reinterpret_cast<C_Human *>(a)->m_unknown2b8) = x;
            reinterpret_cast<uint8_t *&>(reinterpret_cast<C_Human *>(a)->m_unknown2bc) = y;
        }
    }
    uint8_t *messages = Block(0x40);
    Name(messages, "quick messages");
    if (g_side)
        SetGameField(0x60, reinterpret_cast<uint32_t>(messages));
    else
        reinterpret_cast<C_game *>(g_portGameBuf)->m_quickMessages = reinterpret_cast<C_QuickMessages *>(messages);

    // The lip-sync files: the count, 4 bytes, 8 for each frame (the count includes the header's 8 bytes' worth: the last
    // frame read is count - 2 past it; whole either way). Now and then empty or missing.
    for (int d = 1; d <= DUBBINGS; ++d) {
        std::string &file = g_overrides[F("tables\\dabing\\%08d.dat", d)];
        file.clear();
        if (r.P(8))
            continue;
        const uint32_t count = r.P(12) ? 1u : uint32_t(r.I(2, 12));
        file.append(reinterpret_cast<const char *>(&count), 4);
        static const uint8_t ends[] = {0, 255, 128, 1};
        for (uint32_t i = 0; i < 4 + count * 8; ++i)
            file += char(r.P(15) ? r.Pick(ends) : uint8_t(r.U()));
    }
    // The tables.
    for (const char *name : {"tables\\hdmaterials.def", "tables\\effects_car.def"}) {
        g_overrides[name].clear();
        static const int sizes[] = {0x100, 0x200, 0xFF, 0xF0, 0x1E0, 0xEF, 0xF1, 0x2D0, 0x500, 1, 0};
        for (int n = r.Pick(sizes); n > 0; --n)
            g_overrides[name] += char(r.U());
    }
    std::memset(Slots(), 0, sizeof g_slots);
    Resync() = 0;
    static const int lines[] = {0, 0, 0, 14999, 14998, 15000};
    const int count = r.Pick(lines);
    if (g_side) {
        static S_DebugVertex *const first = *OriginalAt<S_DebugVertex **>(O_LINE_NEXT);
        *OriginalAt<S_DebugVertex **>(O_LINE_NEXT) = first;
        std::memset(first, 0, 64 * sizeof *first);
        *OriginalAt<int *>(O_LINE_COUNT) = count;
        for (uint32_t at : {O_EFFECTS, O_EFFECT_COUNT, O_MATERIALS, O_MATERIAL_COUNT})
            *OriginalAt<uint32_t *>(at) = 0;
    } else {
        g_debugNext = g_debugVertices;
        std::memset(g_debugVertices, 0, 64 * sizeof *g_debugVertices);
        g_debugLineCount = count;
        g_carEffects = nullptr;
        g_materials = nullptr;
        g_carEffectCount = g_materialCount = 0;
    }
}

void FreeSl()
{
    g_case = "";
    const auto release = [](void *p) {
        if (p && g_side)
            O_Delete(p);
        else
            ::operator delete(p);
    };
    for (int i = 0; i < SPEECH_SLOTS; ++i)
        release(Slots()[i].lipData);
    std::memset(Slots(), 0, sizeof g_slots);
    release(g_side ? *OriginalAt<void **>(O_EFFECTS) : static_cast<void *>(g_carEffects));
    release(g_side ? *OriginalAt<void **>(O_MATERIALS) : static_cast<void *>(g_materials));
    g_log[g_side].clear();
}

void SetUpSlAnswers()
{
    auto sound = [](const std::vector<uint32_t> &a) { return reinterpret_cast<uint8_t *>(a[0]); };
    g_answers["I3D_frame::FindChildFrame"] = [sound](const std::vector<uint32_t> &a) {
        const std::string name = reinterpret_cast<const char *>(a[1]);
        return name == "a" ? Ref<uint32_t>(sound(a), F_MOUTH) : name == "f" ? Ref<uint32_t>(sound(a), F_HEAD) : 0u;
    };
    g_answers["I3D_morph::SetWeight"] = [](const std::vector<uint32_t> &) {
        ++g_weights;
        return 0u;
    };
    // The samples: most open, one answers a warning (not 0: refused), some are missing.
    g_answers["I3D_sound::Open"] = [sound](const std::vector<uint32_t> &a) {
        const int d = std::atoi(std::strrchr(reinterpret_cast<const char *>(a[1]), '\\') + 1);
        if (d % 5 == 0)
            return uint32_t(I3DERR_NOFILE);
        if (d % 7 == 0)
            return 1u;
        static const int lengths[] = {100, 299, 300, 301, 340, 1000, 60};
        Ref<int>(sound(a), T_LENGTH) = lengths[d % 7];
        return 0u;
    };
    g_answers["I3D_sound::IsPlaying"] = [sound](const std::vector<uint32_t> &a) { return uint32_t(sound(a)[T_PLAYING]); };
    g_answers["I3D_sound::GetPosition"] = [sound](const std::vector<uint32_t> &a) { return Ref<uint32_t>(sound(a), T_POSITION); };
    g_answers["I3D_sound::GetLength"] = [sound](const std::vector<uint32_t> &a) { return Ref<uint32_t>(sound(a), T_LENGTH); };
    g_answers["I3D_sound::Play"] = [sound](const std::vector<uint32_t> &a) {
        sound(a)[T_PLAYING] = 1;
        Ref<uint32_t>(sound(a), T_POSITION) = a[1];
        return 0u;
    };
}

// ---- the dumps ----
std::string N(const void *p) { return NameOf(reinterpret_cast<uint32_t>(p)); }
std::string Bits(float f)
{
    uint32_t u;
    std::memcpy(&u, &f, 4);
    return F("%.9g[%08x]", double(f), u);
}
std::string Bytes(const void *p, size_t n)
{
    if (!p)
        return "null";
    uint32_t h = 1;
    for (size_t i = 0; i < n; ++i)
        h = Mix(h, static_cast<const uint8_t *>(p)[i]);
    return F("%u bytes %08x", unsigned(n), h);
}
void StateText(std::vector<std::string> &out)
{
    out.push_back(F("  resync %d", Resync()));
    static const S_SpeechSlot zero = {};
    for (int i = 0; i < SPEECH_SLOTS; ++i) {
        const S_SpeechSlot &s = Slots()[i];
        if (!std::memcmp(&s, &zero, sizeof s))
            continue;
        out.push_back(F("  slot %d state %d time %u timer %u unknown %u lip ", i, s.state, s.time, s.timer, s.unknown10) +
                      Bytes(s.lipData, s.lipData ? (s.lipData[0] + 1) * 8 : 0) + " sound " + N(s.sound) + " frame " + N(s.frame) +
                      " morph " + N(s.morph) + " extras " + N(s.extraFrameA) + " " + N(s.extraFrameB) + " pose " + Bits(s.poseB) +
                      Bits(s.poseA) + Bits(s.poseC) + Bits(s.poseE) + Bits(s.poseD) + Bits(s.poseF) + " fade " + Bits(s.fadeIn));
    }
    for (const S_FakeFrame &f : W().frames)
        if (AsFrame(f.bytes)->m_type == FRAME_SOUND && f.name.compare(0, 3, "new") == 0)
            out.push_back("  " + f.name + F(" refs %d at ", int(AsFrame(f.bytes)->m_refCount)) +
                          VectorText(reinterpret_cast<uint32_t>(f.bytes + 0xB0), 3) +
                          F(" flags %08x +128 %x", AsFrame(f.bytes)->m_frameFlags, Ref<uint32_t>(f.bytes, 0x128)));
    for (uint8_t *f : g_extras[g_side])
        out.push_back("  " + N(f) + " at " + VectorText(reinterpret_cast<uint32_t>(f + 0xB0), 3) +
                      F(" flags %08x", AsFrame(f)->m_frameFlags));
    const S_DebugVertex *first = g_side ? OriginalAt<S_DebugVertex *>(0) : g_debugVertices;
    const S_DebugVertex *next = g_side ? *OriginalAt<S_DebugVertex **>(O_LINE_NEXT) : g_debugNext;
    static const S_DebugVertex *const originalFirst = next;   // (the first call: the original's, at its start)
    if (g_side)
        first = originalFirst;
    out.push_back(F("  lines %d vertices %d ", g_side ? *OriginalAt<int *>(O_LINE_COUNT) : g_debugLineCount, int(next - first)) +
                  Bytes(first, size_t(next - first) * sizeof *first));
}

// ---- the steps ----
int PickIndex(S_Rng &r)
{
    static const int odd[] = {-1, 16, 17, 0, 15, 14};
    return r.P(15) ? r.Pick(odd) : r.I(12, 15);
}
const float RANGES[] = {0.0f, 1.0f, 2.5f, 10.0f, 35.0f, 60.0f};
const int TIMES[] = {0, 1, 7, 16, 20, 33, 50, 100, 124, 125, 126, 199, 200, 201, 500, -5};

std::string Play(S_Rng &r, int index)
{
    const int dubbing = r.P(4) ? r.I(-3, 1000000000) : r.I(0, DUBBINGS + 1);
    const float nearRange = r.Pick(RANGES), farRange = r.Pick(RANGES);
    const bool subtitle = r.P(50), active = r.P(40);
    if (g_side)
        OFast<void>(0x0071ec30, index, dubbing, nearRange, farRange, subtitle, active);
    else
        PlaySpeechSlot(index, dubbing, nearRange, farRange, subtitle, active);
    return F("Play %d dubbing %d", index, dubbing);
}

std::string RunOp(const S_SlOp &op)
{
    const bool o = g_side != 0;
    S_Rng r{op.seed};
    switch (op.kind) {
    case OP_FIND:
        return F("Find -> %d", o ? OriginalAt<int (*)()>(0x0071e2c0)() : FindFreeSpeechSlot());
    case OP_ATTACH_HUMAN: case OP_ATTACH_FRAME: case OP_SPEAK: {
        int index = op.kind != OP_SPEAK ? PickIndex(r) : o ? OriginalAt<int (*)()>(0x0071e2c0)() : FindFreeSpeechSlot();
        std::string text;
        if (op.kind == OP_ATTACH_HUMAN || (op.kind == OP_SPEAK && r.P(50))) {
            uint8_t *human = HumanAt(r.U());
            if (human && !HumanFrame(human))
                return "Attach (a human without a frame)";
            if (r.P(5))
                human = nullptr;
            o ? OFast<void>(0x0071e300, index, human) : AttachSpeechSlot(index, reinterpret_cast<C_Human *>(human));
            text = F("AttachHuman %d ", index) + N(human);
        } else {
            uint8_t *frame = r.P(5) ? nullptr : g_speakers[g_side][r.U() % 6];
            o ? OFast<void>(0x0071e860, index, frame) : AttachSpeechSlot(index, AsFrame(frame));
            text = F("AttachFrame %d ", index) + N(frame);
        }
        return op.kind == OP_SPEAK ? text + " " + Play(r, index) : text;
    }
    case OP_PLAY:
        return Play(r, PickIndex(r));
    case OP_UPDATE: {
        // (The sounds go on.)
        const int time = r.Pick(TIMES), step = r.P(80) ? time : r.I(0, 400);
        for (int i = 0; i < SPEECH_SLOTS; ++i) {
            uint8_t *s = reinterpret_cast<uint8_t *>(Slots()[i].sound);
            if (!s || !s[T_PLAYING])
                continue;
            int &at = Ref<int>(s, T_POSITION);
            at += step;
            if (at >= Ref<int>(s, T_LENGTH)) {
                at = 0;
                s[T_PLAYING] = r.P(50);
            }
        }
        o ? OFast<void>(0x0071f1d0, time) : UpdateSpeechSlots(time);
        return F("Update %d (sounds %d)", time, step);
    }
    case OP_STOP: {
        const int index = PickIndex(r);
        o ? OFast<void>(0x0071f0c0, index) : StopSpeechSlot(index);
        return F("Stop %d", index);
    }
    case OP_STOP_FRAME: {
        uint8_t *frame = r.P(5) ? nullptr : g_speakers[g_side][r.U() % 6];
        o ? OFast<void>(0x0071e830, frame) : StopFrameSpeech(AsFrame(frame));
        return "StopFrame " + N(frame);
    }
    case OP_RESET:
        o ? OriginalAt<void (*)()>(0x0071e680)() : ResetSpeechSlots();
        return "Reset";
    case OP_FREE:
        o ? OriginalAt<void (*)()>(0x0071e230)() : FreeSpeechSlots();
        return "Free";
    case OP_CLEAR:
        o ? OriginalAt<void (*)()>(0x0071e1e0)() : ClearSpeechSlots();
        return "Clear";
    case OP_RELEASE_HUMAN: case OP_SPEAKING: {
        uint8_t *human = HumanAt(r.U());
        if (!human)
            return "(no human)";
        const auto *p = reinterpret_cast<const C_Human *>(human);
        if (op.kind == OP_SPEAKING)
            return "Speaking " + N(human) + F(" -> %d", o ? int(OFast<uint8_t>(0x0071f090, human)) : int(IsHumanSpeaking(p)));
        o ? OFast<void>(0x0071ea20, human) : ReleaseHumanSpeech(p);
        return "ReleaseHuman " + N(human);
    }
    case OP_REFRESH:
        o ? OriginalAt<void (*)()>(0x0071f100)() : RefreshSpeechSlotFrames();
        return "Refresh";
    case OP_PAUSE: {
        const bool paused = r.P(50);
        o ? OFast<void>(0x0071fa10, int(paused)) : PauseSpeechSlots(paused);
        return F("Pause %d", paused);
    }
    case OP_LINE: {
        float from[4], to[4];
        for (float *v : {from, to})
            for (int i = 0; i < 4; ++i)
                v[i] = float(r.I(-100, 100)) * 0.3f;
        const uint32_t color = r.U(), color2 = r.P(50) ? 0 : r.U();
        o ? OFast<void>(0x0071fad0, from, to, color, color2) : DrawDebugLine(from, to, color, color2);
        return "Line";
    }
    case OP_MATERIALS: {
        static const char *const names[] = {"tables\\hdmaterials.def", "tables\\effects_car.def"};
        std::string kept[2];
        const bool gone[] = {r.P(20), r.P(20)};
        for (int i = 0; i < 2; ++i) {
            kept[i] = g_overrides[names[i]];
            g_cache[names[i]] = std::string("\x01missing", 8);
            if (gone[i])
                g_overrides.erase(names[i]);
        }
        const size_t effects = kept[1].size(), materials = kept[0].size();
        const bool ok = o ? OriginalAt<uint8_t (*)()>(0x0071fd80)() != 0 : LoadMaterialTables();
        for (int i = 0; i < 2; ++i)
            g_overrides[names[i]] = kept[i];
        const void *m = o ? *OriginalAt<void **>(O_MATERIALS) : g_materials, *e = o ? *OriginalAt<void **>(O_EFFECTS) : g_carEffects;
        return F("Materials -> %d counts %u %u ", ok, o ? *OriginalAt<uint32_t *>(O_MATERIAL_COUNT) : g_materialCount,
                 o ? *OriginalAt<uint32_t *>(O_EFFECT_COUNT) : g_carEffectCount) + Bytes(m, materials) + " " + Bytes(e, effects);
    }
    case OP_POKE: {
        S_SpeechSlot &slot = Slots()[r.P(90) ? r.I(12, 15) : r.I(0, 15)];
        uint8_t *sound = reinterpret_cast<uint8_t *>(slot.sound);
        switch (r.I(0, 8)) {
        case 7:
            Resync() = r.I(0, 3);
            return F("poke resync %d", Resync());
        case 8: {
            if (r.P(70))
                return "poke nothing";
            for (int i = 0; i < SPEECH_SLOTS; ++i)
                if (Slots()[i].state == STATE_FREE)
                    Slots()[i].state = STATE_ATTACHED;
            return "poke all in use";
        }
        case 0:
            slot.state = r.I(0, 6);
            return F("poke state %d", slot.state);
        case 1:
            slot.timer = uint32_t(r.Pick(TIMES));
            return "poke timer";
        case 2:
            if (sound)
                sound[T_PLAYING] = r.P(50);
            return "poke playing";
        case 3: case 4:
            if (!sound)
                return "poke (no sound)";
            Ref<int>(sound, T_POSITION) = r.P(50) ? r.I(0, 350) : int(slot.time) + r.I(-1, 1);
            slot.time = r.P(50) ? uint32_t(Ref<int>(sound, T_LENGTH) - 300 + r.I(-1, 1)) : slot.time;
            return F("poke position %d time %u", Ref<int>(sound, T_POSITION), slot.time);
        case 5: {
            uint8_t *f = sound && r.P(40) ? sound : g_extras[g_side][r.U() % 4];
            AsFrame(f)->m_frameFlags ^= r.P(50) ? 1u : 0x80u;
            return "poke flags of " + N(f);
        }
        default:
            slot.fadeIn = float(r.I(0, 8)) * 0.125f;
            return "poke fade";
        }
    }
    }
    return "?";
}

void RunSlCase(const S_SlCase &c)
{
    ++g_slCases;
    g_holdFrees = true;
    g_current = F("case %d", g_slCases);
    const uint32_t fakeBase = U32(), randSeed = U32();
    S_Result r;
    for (int side = 1; side >= 0; --side) {
        g_side = side;
        FreeWorld(side);
        BuildWorld(side, c.worldSeed);
        g_case = "";
        BuildSl(c);
        g_fakeBase = fakeBase;
        g_fakeCount = 0;
        std::srand(randSeed);
        g_log[side].clear();
        g_opened.clear();
        std::vector<std::string> &out = side ? r.orig : r.port;
        g_case = SIDE_NAMES[side];
        StateText(out);
        for (const S_SlOp &op : c.ops) {
            ++g_slOps;
            g_opCounts[op.kind] += side == 0;
            out.push_back(RunOp(op));
            for (const std::string &s : g_opened)
                out.push_back("  file " + s);
            g_opened.clear();
            for (const std::string &s : g_log[side])
                out.push_back("  call " + s);
            g_log[side].clear();
            StateText(out);
        }
        FreeSl();
    }
    static const int only = std::getenv("HD2_SL_ONLY") ? std::atoi(std::getenv("HD2_SL_ONLY")) : 0;
    if (g_slShow && (!only || only == g_slCases)) {
        std::printf("%s\n", g_current.c_str());
        for (const std::string &s : r.port)
            std::printf("  %s\n", s.c_str());
        if (g_slShow == 2)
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

void SetUpSl()
{
    SetUpCmd();
    SetUpSlAnswers();
    RedirectOriginal(0x007e5398, reinterpret_cast<const void *>(&O_dtaSeek));
    RedirectOriginal(0x007e539e, reinterpret_cast<const void *>(&O_dtaRead));
    RedirectOriginal(0x007e52d8, reinterpret_cast<const void *>(&O_dbgPrintf));
    for (const char *name : {"tables\\dabing\\00000000.dat", "tables\\dabing\\00000015.dat"})
        g_cache[name] = std::string("\x01missing", 8);
}

}  // namespace H

int main()
{
    using namespace H;
    std::puts("sl_diff: main");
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
        std::printf("sl_diff: no original executable (HD2_ORIGINAL_EXE): nothing to compare with\n");
        return 1;
    }
    _controlfp(0x00020000u, 0x00030000u);                       // _PC_24, _MCW_PC: the game's precision
    if (const char *s = std::getenv("HD2_SL_SEED"))
        g_seed = uint32_t(std::strtoul(s, nullptr, 10)) | 1;
    if (const char *s = std::getenv("HD2_SL_SHOW"))
        g_slShow = std::atoi(s) ? std::atoi(s) : 1;
    int cases = std::getenv("HD2_SL_QUICK") ? 300 : 1500;
    if (const char *s = std::getenv("HD2_SL_CASES"))
        cases = std::atoi(s);
    new (&reinterpret_cast<C_game *>(g_portGameBuf)->m_missionName) C_str();
    SetUp();
    SetUpSl();
    SetMission("AFRICA1");
    for (int n = 0; n < cases; ++n)
        RunSlCase(RandomSlCase());
    std::printf("sl_diff: %d cases (", g_slCases);
    for (int k = 0; k < OP_COUNT; ++k)
        std::printf("%s%s %d", k ? ", " : "", OP_NAMES[k], g_opCounts[k]);
    std::printf("), %d weights set, %d calls logged, %d skipped (overruns), %d checks, %d failures\n", g_weights / 2, g_calls[0],
                g_overruns, checks, failures);
    return failures != 0;
}
