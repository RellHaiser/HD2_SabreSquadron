// Fowl generator part 1: the flocks of birds (game/fowl_generator.cpp, the original's 0x005ba100..0x005bbdb0) against
// the original executable's. cmd_diff.cpp's world, fakes and call logger are included (CMD_DIFF_NO_MAIN); the
// generators' calls go through fg_calls.s / fg_calls.inc (gen_cmd_calls.py fg). The birds themselves (C_Bird,
// game/birds.cpp) are logged on both sides: their constructor fills the model and whether it is the bird's (the
// original's +0x50, +0x60; the port's own), Update answers by turns. The mission's birds and the spare bird models are each
// side's own vectors (the original's 0x0089bb90 / 0x0089bba0, the port's g_birds / g_spareBirdModels), filled alike.
// The model cache is real on both sides (game/resource_cache.cpp; the original's inline Get on its own, built here), its
// models' Open logged and answered; RandomFloat is the original's on both sides (over the test's rand); the LS3DF math
// is LS3DF.dll's on both sides.
//
// Each case builds the same world on each side (cmd_diff's: its humans in the actors module's list, the camera) and
// one or two generators on dummies in the primary sector, the mission's birds around them (some within reach, some
// models among the spare ones), makes the generators on each side (the original's by its constructor 0x005ba4d0 in a
// block of 0xD0, the port's by its own) and runs the same random sequence of operations in the case's role:
// properties read (every mode, radii, distances, counts, models; the version wrong or missing, unknown entries,
// any order) and written, CopyFrom, starts (server and client sides: the mission's birds taken over, birds made on
// the ground or at the start), stops (the birds deleted, the spare models shown again), restarts, Start itself (sent
// or not, recent or late), ticks (the players, the player's other humans and the camera near or far) and updates (the
// birds flying off, all gone), the clients' messages, a heard sound (its listener, chapter and loudness), the camera
// moved, the saved game's calls (the file just written, made ones), the creator. After each operation the answer,
// every generator's state (every field, its birds and their models), both bird lists and every call made into the
// game and the engine (the sound requests' fields too) are compared; the saves' and the properties' bytes too.
// MinGW; build_fg.bat; runs fg_diff.exe ("fg_diff: N checks, 0 failures"). Env: HD2_FG_CASES (default 1,500;
// HD2_FG_QUICK: 300), HD2_FG_SEED, HD2_FG_SHOW (1: the port's lines; 2: both), HD2_FG_ONLY (the case shown),
// HD2_FG_TRACE (a case's operations as they start).
#define HARNESS_NAME "fg_diff"
#define CMD_CALLS_INC "fg_calls.inc"
#define CMD_DIFF_NO_MAIN
#include "cmd_diff.cpp"

#include <deque>
#include <functional>

#define private public
#define protected public
#include "common/chunk.h"
#include "game/birds.h"
#include "game/fowl_generator.h"
#include "game/resource_cache.h"
#include "game/sound_module.h"
#include "game/sound_table.h"
#undef protected
#undef private

// ---- the port's side of what the generators call and the test provides ----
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
int __cdecl O_Sprintf(char *out, const char *format, ...)
{
    va_list args;
    va_start(args, format);
    const int n = std::vsprintf(out, format, args);
    va_end(args);
    return n;
}
}  // namespace H
extern "C" void dbgPrintf(const char *format, ...)
{
    va_list args;
    va_start(args, format);
    H::LogDebugText(format, args);
    va_end(args);
}

// The birds' lists (game/birds.cpp's, not built here).
std::vector<C_Bird *> g_birds;
std::vector<I3D_frame *> g_spareBirdModels;
// RandomFloat: the original's on both sides (its rand the test's).
float RandomFloat(float max) { return OriginalAt<float(__stdcall *)(float)>(0x00475190)(max); }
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
// The actors' creators (the generators' registers itself before main: a table of the test's).
static C_ActorCreator *g_creatorTable[ACTOR_TYPE_COUNT];
C_ActorCreator **g_actorCreators = g_creatorTable;
// The base's virtuals the generator's vtable holds but the test never reaches.
void C_Actor::Init() {}
void C_Actor::Done() {}
int C_Actor::GetSeatAmmoCount(int) { return 0; }
void C_Actor::GetBoxCorners(S_vector4 *) {}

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
void Stale(I3D_frame *f)
{
    std::function<void(I3D_frame *)> stale = [&](I3D_frame *x) {
        x->m_frameFlags &= ~uint32_t(FRMFLAGS_SETPOS_CLEAR);
        for (I3D_frame *c = x->m_firstChild; c; c = c->m_nextSibling)
            stale(c);
    };
    stale(f);
}

// ---- the generators ----
constexpr int MAX_GENERATORS = 2;
constexpr uint32_t GENERATOR_BYTES = 0xD0, BIRD_BYTES = 0x70;
// A bird's model and whether it is the bird's: the original's +0x50 / +0x60, the port's own (g++ packs C_Bird's vectors).
uint32_t BirdModelAt() { return g_side ? 0x50 : uint32_t(offsetof(C_Bird, m_model)); }
uint32_t BirdOwnAt() { return g_side ? 0x60 : uint32_t(offsetof(C_Bird, m_ownModel)); }
uint32_t BirdBytes() { return g_side ? BIRD_BYTES : uint32_t(sizeof(C_Bird)); }
uint8_t *g_gen[2][MAX_GENERATORS];
uint8_t *g_genFrame[2][MAX_GENERATORS];
uint8_t *g_quietFrame[2];                               // (a frame without data)
int g_genCount;
C_FowlGenerator *PortGen(int i) { return reinterpret_cast<C_FowlGenerator *>(g_gen[0][i]); }
constexpr uint32_t O_FG_CTOR = 0x005ba4d0, O_FG_DTOR = 0x005ba600, O_FG_UPDATE = 0x005bb3c0, O_FG_TICK = 0x005bb4d0,
                   O_FG_MESSAGE = 0x005bb280, O_FG_READ = 0x005bb7e0, O_FG_WRITE = 0x005b61e0, O_FG_COPY = 0x005ba660,
                   O_FG_START_MISSION = 0x005ba670, O_FG_STOP = 0x005bb290, O_FG_RESTART = 0x005ba1c0,
                   O_FG_SAVE = 0x005ba1e0, O_FG_LOAD = 0x005ba300, O_FG_START = 0x005bb140, O_FG_HEARD = 0x005ba860;
constexpr uint32_t O_FG_CREATOR = 0x008ac5a8, O_FG_CREATE = 0x005ba130, O_FG_DESTROY = 0x005ba1a0;
// The original's bird lists (MSVC6 vectors: first +4, last +8, end +12).
constexpr uint32_t O_MODEL_CACHE = 0x008aeda0;
constexpr uint32_t O_BIRDS = 0x0089bb90, O_SPARE_MODELS = 0x0089bba0;
// The original's actor fields the test sets: its frame, its position.
constexpr uint32_t O_ACTOR_FRAME = 0x20, O_ACTOR_POSITION = 0x30;

// The case's answers: the model opened or not, the bird updates' (false every n-th; 0 never), the ray's ground.
bool g_modelOpens = true;
int g_birdEndEvery = 0;
int g_groundEvery = 2;
int g_birdsMade[2];
int g_framesLeft[2];

// An original vector's items.
std::vector<uint32_t> OrigItems(uint32_t vectorAt)
{
    std::vector<uint32_t> out;
    const uint32_t *first = *OriginalAt<uint32_t **>(vectorAt + 4), *last = *OriginalAt<uint32_t **>(vectorAt + 8);
    for (const uint32_t *p = first; p && p < last; ++p)
        out.push_back(*p);
    return out;
}
void SetOrigItems(uint32_t vectorAt, const std::vector<uint32_t> &items)
{
    uint32_t *list = static_cast<uint32_t *>(O_New(4 * items.size() + 4));
    std::copy(items.begin(), items.end(), list);
    *OriginalAt<uint32_t **>(vectorAt + 4) = list;
    *OriginalAt<uint32_t **>(vectorAt + 8) = list + items.size();
    *OriginalAt<uint32_t **>(vectorAt + 12) = list + items.size();
}

void SetUpFowlAnswers()
{
    g_answers["I3D_frame::SetOn"] = [](const std::vector<uint32_t> &a) {
        I3D_frame *f = reinterpret_cast<I3D_frame *>(a[0]);
        f->m_frameFlags = (a[1] & 0xFF) ? (f->m_frameFlags | 1u) : (f->m_frameFlags & ~1u);
        return 0u;
    };
    g_answers["I3D_frame::LinkTo"] = [](const std::vector<uint32_t> &a) {
        I3D_frame *c = reinterpret_cast<I3D_frame *>(a[0]);
        if (c->m_parent) {
            I3D_frame **link = &c->m_parent->m_firstChild;
            while (*link && *link != c)
                link = &(*link)->m_nextSibling;
            if (*link)
                *link = c->m_nextSibling;
        }
        c->m_parent = nullptr;
        c->m_nextSibling = nullptr;
        if (I3D_frame *p = reinterpret_cast<I3D_frame *>(a[1])) {
            c->m_parent = p;
            c->m_nextSibling = p->m_firstChild;
            p->m_firstChild = c;
        }
        c->m_frameFlags &= ~uint32_t(FRMFLAGS_SETPOS_CLEAR);
        return 0u;
    };
    // The frames made: the driver's (cmd_diff's), but for the case's one refused (the first: the generator's model;
    // the fourth on: a bird's or a later model). Never the model cache's own (made right after a model's Open, the
    // calls logged before the answer): the original's inline cache does not check it.
    {
        const auto made = g_answers["I3D_driver::CreateFrame"];
        g_answers["I3D_driver::CreateFrame"] = [made](const std::vector<uint32_t> &a) {
            const std::vector<std::string> &log = g_log[g_side];
            const bool afterOpen = !log.empty() && log.back().rfind("I3D_model::Open", 0) == 0;
            if (g_framesLeft[g_side] == 0 && !afterOpen) {
                g_framesLeft[g_side] = -1;
                return 0u;
            }
            if (g_framesLeft[g_side] > 0)
                --g_framesLeft[g_side];
            return made(a);
        };
    }
    // The birds' models: "ptacek" and "bird" opened (unless the case refuses them, with a "body" frame); others not
    // found.
    g_answers["I3D_model::Open"] = [](const std::vector<uint32_t> &a) {
        const std::string file = a[1] ? reinterpret_cast<const char *>(a[1]) : "";
        if (!g_modelOpens || (file.find("ptacek") == std::string::npos && file.find("bird") == std::string::npos))
            return uint32_t(I3DERR_NOFILE);
        uint8_t *model = reinterpret_cast<uint8_t *>(a[0]);
        Child(model, FRAME_VISUAL, "body", model);
        return 0u;
    };
    g_answers["I3D_model::DuplicateModel"] = [](const std::vector<uint32_t> &a) {
        std::function<void(I3D_frame *, I3D_frame *)> copy = [&](I3D_frame *from, I3D_frame *to) {
            for (I3D_frame *c = from->m_firstChild; c; c = c->m_nextSibling) {
                uint8_t *b = NewFrame(c->m_type, c->m_name ? c->m_name : "");
                AsFrame(b)->m_name = W().frames.back().name.c_str();
                LinkUnder(b, reinterpret_cast<uint8_t *>(to));
                copy(c, AsFrame(b));
            }
        };
        copy(reinterpret_cast<I3D_frame *>(a[1]), reinterpret_cast<I3D_frame *>(a[0]));
        return 0u;
    };
    // The ground below a made bird: now and then 1.5 m down from the place.
    g_answers["CollisionRayTest"] = [](const std::vector<uint32_t> &a) {
        if (!g_groundEvery || NextFake() % uint32_t(g_groundEvery))
            return 0u;
        const S_vector &from = *reinterpret_cast<const S_vector *>(a[0]);
        if (S_vector *hit = reinterpret_cast<S_vector *>(a[2]))
            *hit = S_vector(from.x, from.y - 1.5f, from.z);
        return 1u;
    };
    // A bird: the test's layout (its model, whether it is the bird's), named in turn.
    g_answers["C_Bird::C_Bird"] = [](const std::vector<uint32_t> &a) {
        uint8_t *b = reinterpret_cast<uint8_t *>(a[0]);
        std::memset(b, 0, BirdBytes());
        Mut<uint32_t>(b, BirdModelAt()) = a[1];
        b[BirdOwnAt()] = uint8_t(a[2] & 0xFF);
        Name(b, F("made bird %d", g_birdsMade[g_side]++));
        return a[0];
    };
    // (A deleted bird's name forgotten: its block may come back as another's.)
    g_answers["C_Bird::~C_Bird"] = [](const std::vector<uint32_t> &a) {
        g_names[g_side].erase(a[0]);
        return 0u;
    };
    g_answers["C_Bird::Update"] = [](const std::vector<uint32_t> &) {
        return uint32_t(!g_birdEndEvery || NextFake() % uint32_t(g_birdEndEvery) != 0);
    };
    // The listener's index: a slot, or -1 now and then.
    g_answers["C_SoundModule::AddListener"] = [](const std::vector<uint32_t> &) {
        return NextFake() % 4 == 0 ? uint32_t(-1) : 2u;
    };
    // A sound played: its request's fields logged.
    g_answers["C_SoundModule::Play"] = [](const std::vector<uint32_t> &a) {
        const uint8_t *r = reinterpret_cast<const uint8_t *>(a[1]);
        g_log[g_side].push_back(F("  request chapter %d group %d flags %x attach %s source %s pos ", At<int>(r, 0x1C),
                                  At<int>(r, 0x20), At<uint32_t>(r, 0x10), NameOf(At<uint32_t>(r, 0x14)).c_str(),
                                  NameOf(At<uint32_t>(r, 0x18)).c_str()) +
                                VectorText(Ptr(r), 4));
        return 1u;
    };
}

// ---- the compared state ----
std::string Fl(float f) { return FloatText(f); }
std::string RepText(uint32_t rep) { return rep ? std::string(reinterpret_cast<const char *>(rep + 8)) : std::string(); }
std::string FrameText(const I3D_frame *f)
{
    if (!f)
        return "none";
    return F("%s flags %08x at ", f->m_name ? f->m_name : "", f->m_frameFlags) + VectorText(Ptr(&f->m_localMatrix.m[3][0]), 3) +
           " parent " + NameOf(Ptr(f->m_parent));
}
std::string BirdText(uint32_t bird)
{
    const uint8_t *b = reinterpret_cast<const uint8_t *>(bird);
    return NameOf(bird) + (b ? F(" own %d model ", int(b[BirdOwnAt()])) + FrameText(reinterpret_cast<const I3D_frame *>(At<uint32_t>(b, BirdModelAt())))
                             : std::string());
}
std::vector<std::string> GenState(int i)
{
    std::vector<std::string> out;
    const uint8_t *b = g_gen[g_side][i];
    const C_FowlGenerator *p = PortGen(i);
    const bool o = g_side != 0;
#define FIELD(T, member, off) (o ? At<T>(b, off) : T(p->member))
    out.push_back(F("gen%d mode %d listener %d count %d check %d flown %d time %d model '%s' frame %s", i, FIELD(int, m_mode, 0xA0),
                    FIELD(int, m_listener, 0xA4), FIELD(int, m_count, 0xB0), FIELD(int, m_checkTime, 0xB8),
                    int(FIELD(uint8_t, m_flown, 0xBC)), FIELD(int, m_time, 0xC0),
                    o ? RepText(At<uint32_t>(b, 0xB4)).c_str() : (p->m_model.c_str() ? p->m_model.c_str() : ""),
                    NameOf(o ? At<uint32_t>(b, O_ACTOR_FRAME) : Ptr(p->m_frame)).c_str()) +
                  " radius " + Fl(FIELD(float, m_radius, 0xA8)) + " trigger " + Fl(FIELD(float, m_triggerDistance, 0xAC)));
#undef FIELD
    return out;
}
// A generator's own birds' vector (in the test's block: OrigItems reads the original's image).
std::vector<uint32_t> BlockItems(const uint8_t *vectorAt)
{
    std::vector<uint32_t> out;
    const uint32_t *first = At<const uint32_t *>(vectorAt, 4), *last = At<const uint32_t *>(vectorAt, 8);
    for (const uint32_t *q = first; q && q < last; ++q)
        out.push_back(*q);
    return out;
}
std::vector<std::string> GensState()
{
    std::vector<std::string> out;
    for (int i = 0; i < g_genCount; ++i) {
        const uint8_t *b = g_gen[g_side][i];
        const C_FowlGenerator *p = PortGen(i);
        std::vector<std::string> s = GenState(i);
        std::vector<uint32_t> birds;
        if (g_side)
            birds = BlockItems(b + 0x90);
        else
            for (C_Bird *x : p->m_birds)
                birds.push_back(Ptr(x));
        for (uint32_t x : birds)
            s.push_back("  " + BirdText(x));
        out.insert(out.end(), s.begin(), s.end());
    }
    std::vector<uint32_t> mission, spare;
    if (g_side) {
        mission = OrigItems(O_BIRDS);
        spare = OrigItems(O_SPARE_MODELS);
    } else {
        for (C_Bird *x : g_birds)
            mission.push_back(Ptr(x));
        for (I3D_frame *x : g_spareBirdModels)
            spare.push_back(Ptr(x));
    }
    out.push_back(F("mission birds %d", int(mission.size())));
    for (uint32_t x : mission)
        out.push_back("  " + BirdText(x));
    std::string s = "spare models";
    for (uint32_t x : spare)
        s += " " + NameOf(x);
    out.push_back(s);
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
    template <class T> void EntryOf(uint16_t id, const T &v)
    {
        Begin(id);
        Raw(&v, sizeof v);
        End();
    }
};
enum { OP_READ, OP_WRITE, OP_COPY, OP_START_MISSION, OP_STOP, OP_RESTART, OP_START, OP_TICK, OP_UPDATE, OP_MESSAGE, OP_HEARD,
       OP_CAMERA, OP_SAVE_LOAD, OP_KINDS };
const char *const OP_KIND_NAMES[] = {"ReadProperties", "WriteProperties", "CopyFrom", "StartMission", "Stop", "Restart", "Start",
                                     "Tick", "Update", "Message", "Heard", "Camera", "SaveLoad"};
struct S_FgOp {
    int kind = 0;
    int gen = 0;
    int a = 0, b = 0, c = 0, d = 0;
};
struct S_FgGen {
    float x = 0.0f, y = 0.0f, z = 0.0f;
};
struct S_FgBird {
    float x = 0.0f, y = 0.0f, z = 0.0f;
    bool spare = false;
};
struct S_FgCase {
    std::vector<S_FgGen> gens;
    std::vector<S_FgBird> birds;
    std::vector<S_FgOp> ops;
    uint32_t role = GAME_ROLE_LOCAL;
    bool modelOpens = true;
    int birdEndEvery = 0, groundEvery = 2;
    int framesLeft = -1;                                // (the frames made before the driver refuses one)
    bool quietData = false;                             // (the quiet frame with data but no actor)
    bool fullSlots = false;                             // (the 32 player slots all taken, a human at slot 32)
    bool playerAt32 = true, humanAt31 = false;          // (slot 32's a player's; a player's human in slot 31)
};
int g_fgCases, g_opCounts[OP_KINDS];
const int FRAME_TIMES[] = {0, 16, 100, 33, 500, 1000, 2000, 999, 1001, 5000, 15000, 300};
S_FgCase RandomFgCase()
{
    S_FgCase c;
    const int gens = P(0.6) ? 1 : 2;
    for (int i = 0; i < gens; ++i) {
        S_FgGen g;
        g.x = float(I(-20, 20)) * 0.5f + float(i) * 3.0f;
        g.y = float(I(-4, 4)) * 0.5f;
        g.z = float(I(-20, 20)) * 0.5f;
        c.gens.push_back(g);
    }
    for (int k = I(0, 8); k > 0; --k) {
        const S_FgGen &g = c.gens[size_t(I(0, gens - 1))];
        S_FgBird b;
        b.x = g.x + float(I(-12, 12)) * 0.5f;
        b.y = g.y + float(I(-2, 2)) * 0.5f;
        b.z = g.z + float(I(-12, 12)) * 0.5f;
        b.spare = P(0.5);
        if (P(0.25)) {                                  // (on the generator's spot, or 1 or sqrt 1.5 m off it)
            static const float offs[3][3] = {{0.0f, 0.0f, 0.0f}, {1.0f, 0.0f, 0.0f}, {1.0f, 0.5f, 0.5f}};
            const float *o = offs[I(0, 2)];
            b.x = g.x + o[0];
            b.y = g.y + o[1];
            b.z = g.z + o[2];
        }
        c.birds.push_back(b);
    }
    static const uint32_t roles[] = {GAME_ROLE_LOCAL, GAME_ROLE_SERVER, GAME_ROLE_CLIENT, GAME_ROLE_SERVER | GAME_ROLE_CLIENT};
    c.role = roles[I(0, 3)];
    c.modelOpens = P(0.85);
    c.birdEndEvery = P(0.3) ? 0 : I(2, 6);
    c.groundEvery = I(0, 3);
    c.framesLeft = P(0.85) ? -1 : P(0.4) ? 0 : I(3, 6);
    c.quietData = P(0.5);
    c.fullSlots = P(0.25);
    c.playerAt32 = P(0.5);
    c.humanAt31 = P(0.5);
    const int count = P(0.1) ? I(30, 80) : I(4, 30);
    for (int i = 0; i < count; ++i) {
        S_FgOp op;
        const int r = I(0, 99);
        op.kind = r < 6 ? OP_READ : r < 8 ? OP_WRITE : r < 10 ? OP_COPY : r < 18 ? OP_START_MISSION : r < 23 ? OP_STOP : r < 26 ? OP_RESTART
                : r < 32 ? OP_START : r < 50 ? OP_TICK : r < 68 ? OP_UPDATE : r < 73 ? OP_MESSAGE : r < 80 ? OP_HEARD : r < 86 ? OP_CAMERA
                : OP_SAVE_LOAD;
        op.gen = I(0, gens - 1);
        op.a = I(0, 1000);
        op.b = I(0, 1000);
        op.c = I(0, 1000);
        op.d = I(0, 1000);
        c.ops.push_back(op);
    }
    // Properties read first, mostly; then started.
    for (int i = gens; i-- > 0;) {
        if (P(0.9)) {
            S_FgOp start;
            start.kind = OP_START_MISSION;
            start.gen = i;
            start.c = I(0, 3);
            c.ops.insert(c.ops.begin(), start);
        }
    }
    for (int i = gens; i-- > 0;) {
        if (P(0.85)) {
            S_FgOp read;
            read.kind = OP_READ;
            read.gen = i;
            read.a = I(0, 1000);
            read.b = I(0, 1000);
            read.c = I(0, 1000);
            read.d = I(0, 1000) % 7 == 0 ? I(0, 1000) : I(0, 1000) * 7 + 1;   // (mostly a good version)
            c.ops.insert(c.ops.begin(), read);
        }
    }
    return c;
}

using T_FgInt = void(TC *)(void *, int);
using T_FgChunk = bool(TC *)(void *, void *);
using T_FgVoid = void(TC *)(void *, void *);
std::string Hex(const std::string &bytes)
{
    std::string hex;
    for (unsigned char ch : bytes)
        hex += F("%02x", ch);
    return hex;
}
uint8_t *Camera() { return *reinterpret_cast<uint8_t **>(W().scene + 0x15C); }
std::string RunFgOp(const S_FgOp &op, int index)
{
    const bool o = g_side != 0;
    const int li = op.gen < g_genCount ? op.gen : 0;
    uint8_t *b = g_gen[g_side][li];
    C_FowlGenerator *p = PortGen(li);
    switch (op.kind) {
    case OP_READ: {
        // The version's entry first (now and then wrong, missing, or another entry first), then the others in any
        // order (each now and then; an unknown one now and then). (None empty but the model's: the original goes on
        // with stack values.)
        S_Writer w;
        w.Begin(0xAE40);
        const int versionKind = op.d % 7 == 0 ? op.d % 3 : 3;   // 0 none, 1 wrong, 2 another entry first, 3 good
        if (versionKind == 1)
            w.EntryOf(0, int(2));
        else if (versionKind == 2)
            w.EntryOf(2, 1.0f);
        if (versionKind == 3 || versionKind == 2)
            w.EntryOf(0, int(1));
        std::vector<int> ids;
        for (int id = 1; id <= 5; ++id)
            if ((op.a >> id) & 1 || op.b % 3 == 0)
                ids.push_back(id);
        if (op.c % 5 == 0)
            ids.push_back(9);
        for (size_t k = ids.size(); k > 1; --k)
            std::swap(ids[k - 1], ids[size_t(op.c + int(k)) % k]);
        static const float radii[] = {2.0f, 6.0f, 0.5f, 3.0f, 20.0f, 1.2f, 1.0f};
        static const float distances[] = {5.0f, 50.0f, 0.5f, 200.0f, 12.0f};
        static const int counts[] = {0, 1, 4, 9, 10, 16, 3};
        static const char *const models[] = {"ptacekletacek.i3d", "ptacek", "nothere.i3d", "a.b.c", "", "bird.dta.i3d"};
        for (int id : ids) {
            const int v = (op.b + id * 7 + op.d) % 1000;
            switch (id) {
            case 1: {
                static const int modes[] = {0, 1, 2, 0, 1, 2, 3};
                w.EntryOf(1, modes[v % 7]);
                break;
            }
            case 2:
                w.EntryOf(2, radii[v % 7]);
                break;
            case 3:
                w.EntryOf(3, distances[v % 5]);
                break;
            case 4:
                w.EntryOf(4, counts[v % 7]);
                break;
            case 5: {
                // (No long names: the original cuts them at 999 bytes, the 1000th a stale stack byte, and CreateBirds
                // copies them into a stack buffer.)
                const std::string m = models[v % 6];
                w.Begin(5);
                w.Raw(m.c_str(), m.size() + 1);
                w.End();
                break;
            }
            default:
                w.EntryOf(uint16_t(id), int(v));
                break;
            }
        }
        w.End();
        const std::string name = F("fg_props%d.bin", index);
        g_overrides[Lower(name)] = w.out;
        C_chunk chunk;
        chunk.Open(name.c_str(), false);
        uint16_t id;
        chunk.Descend(id);
        const bool r = o ? OriginalAt<T_FgChunk>(O_FG_READ)(b, &chunk) : p->ReadProperties(chunk);
        const int depth = chunk.m_depth;
        chunk.Close();
        return F("ReadProperties %d -> %d depth %d ", li, int(r), depth) + Hex(w.out);
    }
    case OP_WRITE: {
        const std::string file = F("fg_write%d.bin", index);
        C_chunk chunk;
        chunk.Open(file.c_str(), true);
        chunk.Begin(0xAE40);
        const bool r = o ? OriginalAt<T_FgChunk>(O_FG_WRITE)(b, &chunk) : p->WriteProperties(chunk);
        chunk.Ascend();
        chunk.Close();
        std::string bytes;
        FileText(file, bytes);
        return F("WriteProperties %d -> %d ", li, int(r)) + Hex(bytes);
    }
    case OP_COPY: {
        const int from = (li + (op.a & 1)) % g_genCount;
        uint8_t *src = g_gen[g_side][from];
        if (o)
            OriginalAt<T_FgVoid>(O_FG_COPY)(b, src);
        else
            p->CopyFrom(reinterpret_cast<C_Actor *>(src));
        return F("CopyFrom %d %d", li, from);
    }
    case OP_START_MISSION:
    case OP_STOP:
    case OP_RESTART: {
        const bool server = op.c & 1;
        const uint32_t at = op.kind == OP_START_MISSION ? O_FG_START_MISSION : op.kind == OP_STOP ? O_FG_STOP : O_FG_RESTART;
        if (o)
            OriginalAt<T_FgInt>(at)(b, server);
        else if (op.kind == OP_START_MISSION)
            p->StartMission(server);
        else if (op.kind == OP_STOP)
            p->StopMission(server);
        else
            p->RestartMission(server);
        return F("%s %d %d", OP_KIND_NAMES[op.kind], li, int(server));
    }
    case OP_START: {
        const bool send = op.a & 1;
        static const int times[] = {0, 500, 999, 1000, 4000};
        const int time = times[op.b % 5];
        if (o)
            OriginalAt<void(TC *)(void *, int, int)>(O_FG_START)(b, send, time);
        else
            p->Start(send, time);
        return F("Start %d %d %d", li, int(send), time);
    }
    case OP_TICK:
    case OP_UPDATE: {
        const int t = FRAME_TIMES[op.a % 12];
        const bool tick = op.kind == OP_TICK;
        if (o)
            OriginalAt<T_FgInt>(tick ? O_FG_TICK : O_FG_UPDATE)(b, t);
        else if (tick)
            p->Tick(t);
        else
            p->Update(t);
        return F("%s %d %d", tick ? "Tick" : "Update", li, t);
    }
    case OP_MESSAGE:
        if (o)
            OriginalAt<T_FgVoid>(O_FG_MESSAGE)(b, W().bitstream);
        else
            p->OnMessage(reinterpret_cast<C_BitStream *>(W().bitstream));
        return F("OnMessage %d", li);
    case OP_HEARD: {
        // The listener: the generator's frame, a frame without data, or none; a chapter; a loudness.
        alignas(16) uint8_t heard[0x20] = {};
        uint8_t *frame = op.a % 4 == 0 ? nullptr : op.a % 4 == 1 ? g_quietFrame[g_side] : g_genFrame[g_side][li];
        static const int chapters[] = {SOUND_CHAPTER_PUPPET_MOVEMENT, SOUND_CHAPTER_WEAPON_SHOOTING, SOUND_CHAPTER_ACTION, 0};
        static const float loudness[] = {1.0f, 0.8f, 0.81f, 0.2f};
        Mut<uint32_t>(heard, 0x10) = Ptr(frame);
        Mut<float>(heard, 0x14) = loudness[op.c % 4];
        Mut<int>(heard, 0x18) = chapters[op.b % 4];
        if (o)
            OriginalAt<void(__stdcall *)(const void *)>(O_FG_HEARD)(heard);
        else
            C_FowlGenerator::OnSoundHeard(reinterpret_cast<const S_HeardSound *>(heard));
        return F("OnSoundHeard %d %s %d %d", li, NameOf(Ptr(frame)).c_str(), op.b % 4, op.c % 4);
    }
    case OP_CAMERA: {
        // The camera near the generator, at the trigger distances' edges, or far.
        const S_vector at = AsFrame(g_genFrame[g_side][li])->GetWorldPos();
        static const float offsets[] = {0.3f, 4.9f, 5.1f, 30.0f, 49.0f, 300.0f, 5.0f, 50.0f};
        const float d = offsets[op.a % 8];
        I3D_frame *camera = AsFrame(Camera());
        const S_vector now = camera->GetWorldPos();
        camera->m_localMatrix.m[3][0] += at.x + d - now.x;
        camera->m_localMatrix.m[3][1] += at.y - now.y;
        camera->m_localMatrix.m[3][2] += at.z - now.z;
        Stale(camera);
        return F("Camera %d %d", li, op.a % 8);
    }
    default: {
        const std::string file = F("fg_save%d.sav", index);
        C_chunk save;
        save.Open(file.c_str(), true);
        save.Begin(0x2000);
        const bool rs = o ? OriginalAt<T_FgChunk>(O_FG_SAVE)(b, &save) : p->SaveGame(save);
        save.Ascend();
        save.Begin(0x3000);
        save.Write(int(7));
        save.Ascend();
        save.Close();
        std::string bytes;
        FileText(file, bytes);
        // (Loaded back now and then (into this one or the other): its file, or a made one: flown or not, a time, a
        // foreign entry.)
        bool rl = false;
        const int load = op.c % 4;
        uint8_t *into = g_gen[g_side][(li + (op.d & 1)) % g_genCount];
        unsigned next = 0;
        int depth = 0;
        if (load) {
            std::string name = file;
            if (load >= 2) {
                S_Writer w;
                w.Begin(0x2000);
                w.Begin(uint16_t(op.b % 5 == 0 ? 0x0099 : 0x10E1));
                const uint8_t flown = uint8_t(op.a % 3 != 0);
                static const int times[] = {0, 500, 1000, 20000, 999};
                const int cut = op.d % 7;                       // (5: no time; 6: nothing)
                if (cut != 6)
                    w.Raw(&flown, 1);
                if (flown && cut < 5)
                    w.Raw(&times[cut], 4);
                w.End();
                w.End();
                w.EntryOf(0x3000, int(7));
                name = F("fg_made%d.sav", index);
                g_overrides[Lower(name)] = w.out;
            }
            C_chunk chunk;
            chunk.Open(name.c_str(), false);
            uint16_t id;
            chunk.Descend(id);
            rl = o ? OriginalAt<T_FgChunk>(O_FG_LOAD)(into, &chunk) : reinterpret_cast<C_FowlGenerator *>(into)->LoadGame(chunk);
            depth = chunk.m_depth;
            chunk.Ascend();
            uint16_t after = 0;
            chunk.Descend(after);
            next = after;
            chunk.Close();
        }
        return F("SaveGame %d -> %d LoadGame %d into %s -> %d depth %d next %04x bytes ", li, int(rs), load,
                 NameOf(Ptr(into)).c_str(), int(rl), depth, next) +
               Hex(bytes);
    }
    }
}

void ClearModelCache()
{
    if (g_side)
        OriginalAt<T_Void>(0x006d77e0)(OriginalAt<void *>(O_MODEL_CACHE));
    else
        g_modelCache.Clear();
}

// The actors module's list made with its 32 player slots all taken (the world's actors over again; the last now and
// then a human of the player's) and a human at slot 32 (the player's or not), the rest after it.
void SetHumanRole(uint8_t *human, int role)
{
    if (g_side)
        Mut<int>(human, 0x19C) = role;
    else
        reinterpret_cast<C_Human *>(human)->m_role = E_HumanRole(role);
}
void FillPlayerSlots(bool playerAt32, bool humanAt31)
{
    if (W().humans.empty())
        return;
    // (Slot 32's human not among the slots before it: its distance alone sets the generator off.)
    uint8_t *const last = W().actors[W().humans.back()].bytes;
    std::vector<uint8_t *> taken, list;
    for (uint8_t *x : W().list)
        if (x && x != last)
            taken.push_back(x);
    if (taken.empty())
        return;
    for (size_t i = 0; i < 32; ++i)
        list.push_back(taken[i % taken.size()]);
    uint8_t *human = last;
    SetHumanRole(human, playerAt32 ? HUMAN_ROLE_PLAYER : HUMAN_ROLE_PLAYER + 1);
    list.push_back(human);
    if (humanAt31 && W().humans.size() > 1 && W().humans.front() != W().humans.back()) {
        list[31] = W().actors[W().humans.front()].bytes;
        SetHumanRole(list[31], HUMAN_ROLE_PLAYER);
    }
    list.insert(list.end(), W().list.begin() + std::min<size_t>(32, W().list.size()), W().list.end());
    W().list = list;
    if (g_side) {
        uint8_t **items = reinterpret_cast<uint8_t **>(Block(4 * (list.size() + 1)));
        std::copy(list.begin(), list.end(), items);
        *OriginalAt<uint8_t ***>(O_ACTORS_MODULE + 0x0C + 4) = items;
        *OriginalAt<uint8_t ***>(O_ACTORS_MODULE + 0x0C + 8) = items + list.size();
        *OriginalAt<uint8_t ***>(O_ACTORS_MODULE + 0x0C + 12) = items + list.size();
    } else {
        g_actorsModule.m_actors.clear();
        for (uint8_t *x : list)
            g_actorsModule.m_actors.push_back(reinterpret_cast<C_Actor *>(x));
    }
}

volatile DWORD g_caseStart;
DWORD WINAPI Watchdog(void *)
{
    for (;;) {
        Sleep(1000);
        const DWORD start = g_caseStart;
        if (start && GetTickCount() - start > 60000) {
            std::printf("fg_diff: HANG in %s (%s)\n", g_current.c_str(), g_case);
            std::fflush(stdout);
            ExitProcess(4);
        }
    }
}
int g_fgShow;
void RunFgCase(const S_FgCase &c)
{
    g_caseStart = GetTickCount();
    ++g_fgCases;
    g_holdFrees = true;
    g_current = F("case %d", g_fgCases);
    const uint32_t worldSeed = U32(), fakeBase = U32(), randSeed = U32();
    g_genCount = int(c.gens.size());
    g_modelOpens = c.modelOpens;
    g_birdEndEvery = c.birdEndEvery;
    g_groundEvery = c.groundEvery;
    S_Result r;
    for (int side = 1; side >= 0; --side) {
        g_side = side;
        FreeWorld(side);
        BuildWorld(side, worldSeed);
        g_birdsMade[side] = 0;
        g_framesLeft[side] = c.framesLeft;
        uint8_t *sector = *reinterpret_cast<uint8_t **>(W().scene + 0x1F8);
        for (int i = 0; i < g_genCount; ++i) {
            const S_FgGen &g = c.gens[size_t(i)];
            uint8_t *frame = Child(sector, FRAME_DUMMY, F("fowl%d", i), nullptr);
            AsFrame(frame)->m_localMatrix.m[3][0] = g.x;
            AsFrame(frame)->m_localMatrix.m[3][1] = g.y;
            AsFrame(frame)->m_localMatrix.m[3][2] = g.z;
            g_genFrame[side][i] = frame;
        }
        g_quietFrame[side] = Child(sector, FRAME_DUMMY, "quiet", nullptr);
        if (c.quietData)
            AsFrame(g_quietFrame[side])->m_data = reinterpret_cast<S_FrameData *>(Block(0x20));
        // The mission's birds (their models under the sector, some among the spare ones).
        std::vector<uint32_t> birds, spare;
        for (size_t k = 0; k < c.birds.size(); ++k) {
            const S_FgBird &x = c.birds[k];
            uint8_t *model = Child(sector, FRAME_MODEL, F("bird model %d", int(k)), nullptr);
            AsFrame(model)->m_localMatrix.m[3][0] = x.x;
            AsFrame(model)->m_localMatrix.m[3][1] = x.y;
            AsFrame(model)->m_localMatrix.m[3][2] = x.z;
            uint8_t *bird = static_cast<uint8_t *>(_aligned_malloc(BirdBytes(), 16));
            std::memset(bird, 0, BirdBytes());
            Mut<uint8_t *>(bird, BirdModelAt()) = model;
            Name(bird, F("mission bird %d", int(k)));
            birds.push_back(Ptr(bird));
            if (x.spare)
                spare.push_back(Ptr(model));
        }
        if (side) {
            SetOrigItems(O_BIRDS, birds);
            SetOrigItems(O_SPARE_MODELS, spare);
        } else {
            g_birds.clear();
            for (uint32_t x : birds)
                g_birds.push_back(reinterpret_cast<C_Bird *>(x));
            g_spareBirdModels.clear();
            for (uint32_t x : spare)
                g_spareBirdModels.push_back(reinterpret_cast<I3D_frame *>(x));
        }
        if (c.fullSlots)
            FillPlayerSlots(c.playerAt32, c.humanAt31);
        SetRole(c.role);
        g_fakeBase = fakeBase;
        g_fakeCount = 0;
        g_nextHandle = 1;
        std::srand(randSeed);
        g_log[side].clear();
        std::vector<std::string> &out = side ? r.orig : r.port;
        g_case = SIDE_NAMES[side];
        for (int i = 0; i < g_genCount; ++i) {
            uint8_t *b;
            if (side) {
                b = Block(GENERATOR_BYTES + 16);
                OriginalAt<T_Void>(O_FG_CTOR)(b);
                Mut<uint8_t *>(b, O_ACTOR_FRAME) = g_genFrame[1][i];
            } else {
                b = Block(sizeof(C_FowlGenerator) + 16);
                new (b) C_FowlGenerator();
                reinterpret_cast<C_FowlGenerator *>(b)->m_frame = AsFrame(g_genFrame[0][i]);
            }
            g_gen[side][i] = b;
            Name(b, F("generator %d", i));
            const S_FgGen &g = c.gens[size_t(i)];
            if (side)
                Mut<S_vector4>(b, O_ACTOR_POSITION) = {g.x, g.y, g.z, 1.0f};
            else
                reinterpret_cast<C_FowlGenerator *>(b)->m_position = {g.x, g.y, g.z, 1.0f};
            // The frame's data: the generator (the heard sounds find it there).
            S_FrameData *data = reinterpret_cast<S_FrameData *>(Block(0x20));
            data->actor = reinterpret_cast<C_Actor *>(b);
            AsFrame(g_genFrame[side][i])->m_data = data;
        }
        g_log[side].clear();
        for (const std::string &s : GensState())
            out.push_back(s);
        static const int trace = std::getenv("HD2_FG_TRACE") ? std::atoi(std::getenv("HD2_FG_TRACE")) : -1;
        for (size_t i = 0; i < c.ops.size(); ++i) {
            ++g_opCounts[c.ops[i].kind];
            if (trace == g_fgCases)
                std::printf("trace %s op %d kind %s a %d b %d c %d d %d\n", SIDE_NAMES[side], int(i), OP_KIND_NAMES[c.ops[i].kind],
                            c.ops[i].a, c.ops[i].b, c.ops[i].c, c.ops[i].d);
            out.push_back(RunFgOp(c.ops[i], int(i)));
            for (const std::string &s : g_log[side])
                out.push_back("  call " + s);
            g_log[side].clear();
            for (const std::string &s : GensState())
                out.push_back("  " + s);
            if (trace == g_fgCases)
                for (size_t k = out.size(); k-- > 0;) {
                    if (out[k].rfind("  ", 0) != 0) {
                        for (; k < out.size(); ++k)
                            std::printf("    %s\n", out[k].c_str());
                        break;
                    }
                }
        }
        // The end: stopped and destroyed.
        for (int i = 0; i < g_genCount; ++i) {
            uint8_t *b = g_gen[side][i];
            if (side) {
                OriginalAt<T_FgInt>(O_FG_STOP)(b, 1);
                OriginalAt<T_Void>(O_FG_DTOR)(b);
            } else {
                PortGen(i)->StopMission(true);
                PortGen(i)->~C_FowlGenerator();
            }
        }
        if (side) {
            void *made = OriginalAt<void *(TC *)(void *)>(O_FG_CREATE)(OriginalAt<void *>(O_FG_CREATOR));
            Name(made, "created generator");
            out.push_back(F("created type %d", At<int>(made, 0x18)));
            OriginalAt<void(TC *)(void *, void *)>(O_FG_DESTROY)(OriginalAt<void *>(O_FG_CREATOR), made);
        } else {
            C_ActorCreator *creator = g_actorCreators[ACTOR_FOWL_GENERATOR];
            C_Actor *made = creator->Create();
            Name(made, "created generator");
            out.push_back(F("created type %d", int(made->GetType())));
            creator->Destroy(made);
        }
        // (The model cache emptied: its models are this world's frames.)
        ClearModelCache();
        g_case = "";
        for (const std::string &s : g_log[side])
            out.push_back("call " + s);
        g_log[side].clear();
        // (The lists emptied; the mission birds left over are not freed.)
        if (side) {
            SetOrigItems(O_BIRDS, {});
            SetOrigItems(O_SPARE_MODELS, {});
        } else {
            g_birds.clear();
            g_spareBirdModels.clear();
        }
        for (int i = 0; i < MAX_GENERATORS; ++i)
            g_gen[side][i] = nullptr;
    }
    static const int only = std::getenv("HD2_FG_ONLY") ? std::atoi(std::getenv("HD2_FG_ONLY")) : 0;
    if (g_fgShow && (!only || only == g_fgCases)) {
        std::printf("%s\n", g_current.c_str());
        for (const std::string &s : r.port)
            std::printf("  %s\n", s.c_str());
        if (g_fgShow == 2)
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

using T_AddDir = void(TC *)(void *, const char *);
void SetUpFowl()
{
    SetUpCmd();
    SetUpFowlAnswers();
    const struct {
        uint32_t at;
        const void *to;
    } redirects[] = {
        {0x007e52d8, reinterpret_cast<const void *>(&O_dbgPrintf)},
        {0x007e6334, reinterpret_cast<const void *>(&O_Sprintf)},
        {0x007e53aa, reinterpret_cast<const void *>(&O_dtaOpenWrite)},
        {0x007e5398, reinterpret_cast<const void *>(&O_dtaSeek)},
        {0x007e5392, reinterpret_cast<const void *>(&O_dtaWrite)},
        {0x007e562e, reinterpret_cast<const void *>(&O_Atexit)},
        {0x007e53c2, reinterpret_cast<const void *>(&O_AlignedMalloc)},
        {0x007e559c, reinterpret_cast<const void *>(&O_AlignedFree)},
    };
    for (const auto &x : redirects)
        RedirectOriginal(x.at, x.to);
    // The model cache (both sides' real; the original's built here).
    if (*OriginalAt<uint32_t *>(0x0098bcc0) != 2) {
        InitializeCriticalSection(OriginalAt<CRITICAL_SECTION *>(0x0098bca8));
        *OriginalAt<uint32_t *>(0x0098bcc0) = 2;
    }
    OriginalAt<void (*)()>(0x006d5030)();
    *OriginalAt<uint32_t *>(O_MODEL_CACHE + 0x34) = 256;
    uint8_t *buf = static_cast<uint8_t *>(O_New(8 * 256));
    *OriginalAt<uint8_t **>(O_MODEL_CACHE + 0x18) = buf;
    *OriginalAt<uint8_t **>(O_MODEL_CACHE + 0x1C) = buf;
    *OriginalAt<uint8_t **>(O_MODEL_CACHE + 0x20) = buf + 8 * 256;
    reinterpret_cast<T_AddDir>((*OriginalAt<void ***>(O_MODEL_CACHE))[0x18 / 4])(OriginalAt<void *>(O_MODEL_CACHE), "models\\");
    g_modelCache.AddDir("models\\");
}

}  // namespace H

int main()
{
    using namespace H;
    std::puts("fg_diff: main");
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
        std::printf("fg_diff: no original executable (HD2_ORIGINAL_EXE): nothing to compare with\n");
        return 1;
    }
    _controlfp(0x00020000u, 0x00030000u);                       // _PC_24, _MCW_PC: the game's precision
    if (const char *s = std::getenv("HD2_FG_SEED"))
        g_seed = uint32_t(std::strtoul(s, nullptr, 10)) | 1;
    if (const char *s = std::getenv("HD2_FG_SHOW"))
        g_fgShow = std::atoi(s) ? std::atoi(s) : 1;
    int cases = std::getenv("HD2_FG_QUICK") ? 300 : 1500;
    if (const char *s = std::getenv("HD2_FG_CASES"))
        cases = std::atoi(s);
    new (&reinterpret_cast<C_game *>(g_portGameBuf)->m_missionName) C_str();
    SetUp();
    SetUpFowl();
    SetMission("AFRICA1");
    CreateThread(nullptr, 0, Watchdog, nullptr, 0, nullptr);
    for (int n = 0; n < cases; ++n)
        RunFgCase(RandomFgCase());
    std::string ops;
    for (int i = 0; i < OP_KINDS; ++i)
        ops += F("%s%s %d", i ? ", " : "", OP_KIND_NAMES[i], g_opCounts[i]);
    std::printf("fg_diff: %d cases (%s), %d calls logged, %d skipped (overruns), %d checks, %d failures\n", g_fgCases,
                ops.c_str(), g_calls[0], g_overruns, checks, failures);
    return failures != 0;
}
