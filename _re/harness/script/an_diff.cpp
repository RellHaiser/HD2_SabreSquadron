// Animation actor part 1: the animation actors (game/animation_actor.cpp, the original's 0x005b3100..0x005b66e0) against
// the original executable's. cmd_diff.cpp's world, fakes and call logger are included (CMD_DIFF_NO_MAIN); the actors'
// calls go through an_calls.s / an_calls.inc (gen_cmd_calls.py an). The model cache is real on both sides
// (game/resource_cache.cpp; the original's inline OpenInto on its own cache, built here): "anim_a", "anim_b", "anim_c"
// load (their frames made by the test's Open), others are missing. The frames' material is the original's
// GetFrameMaterialId on both sides, the material table the test's; the LS3DF math is LS3DF.dll's.
//
// Each case builds the same world on each side (cmd_diff's) and one or two actors: model frames under the primary sector
// (turned, now and then scaled) with their "BODYCOLB<nn>" boxes (dummies or visuals, some scaled, some with "matid"
// properties, now and then one missing between), a "particle" frame (mostly), plain parts with materials, and for the
// model files "#mchescape" (any case) the wings "right_wing" / "left_wing" (their bounds moved by the test); a collision
// frame "colframe" with collision primitives. The actors are made on each side (the original's by its constructor
// 0x005b3740 in a block of 0xF0, the port's by its own) and run the same random sequence of operations in the case's
// role: SetFrame, properties read (in any order, some missing, now and then a chunk of another id), CopyFrom, the
// mission's start, stop and restart, updates and ticks (the copy's animation run to its end, the boxes refreshed, the
// wings swept onto humans in cars, cars and others), hits, Stop, the clients' message, the network state, the saved game
// (its own bytes and others), the boxes on and off, the animation notes (by the test and by the model's ticks), the
// material of a part, the animation held, frames moved. After each operation the answer, every actor's state (every
// field, its boxes with their volumes, its wings, its copy) and every call made into the game and the engine are
// compared; the properties' and the saves' bytes too. The creator makes and destroys one.
// MinGW; build_an.bat; runs an_diff.exe ("an_diff: N checks, 0 failures"). Env: HD2_AN_CASES (default 1,500;
// HD2_AN_QUICK: 300), HD2_AN_SEED, HD2_AN_SHOW (1: the port's lines; 2: both), HD2_AN_ONLY (the case shown),
// HD2_AN_TRACE (a case's operations as they start).
#define HARNESS_NAME "an_diff"
#define CMD_CALLS_INC "an_calls.inc"
#define CMD_DIFF_NO_MAIN
#include "cmd_diff.cpp"

#include <deque>
#include <functional>

#define private public
#define protected public
#include "common/chunk.h"
#include "game/animation_actor.h"
#include "game/collision.h"
#include "game/game_texts.h"
#include "game/human.h"
#include "game/resource_cache.h"
#include "game/shots.h"
#include "game/sound_module.h"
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

// LS3DF.dll's math (the original's calls go there too; a struct answer's address after `this`).
template <class T> T Ls3dfFn(const char *name) { return reinterpret_cast<T>(reinterpret_cast<void *>(Ls3df(name))); }
bool __stdcall S_matrix::Inverse(const S_matrix &src)
{
    static const auto f = Ls3dfFn<bool(__stdcall *)(S_matrix *, const S_matrix &)>("?Inverse@S_matrix@@QAG_NABU1@@Z");
    return f(this, src);
}
S_vector __stdcall S_matrix::GetScale() const
{
    static const auto f = Ls3dfFn<void *(__stdcall *)(const S_matrix *, float *)>("?GetScale@S_matrix@@QBG?AUS_vector@@XZ");
    alignas(16) float r[4] = {};
    f(this, r);
    return S_vector(r[0], r[1], r[2]);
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
// The actors' creators (the animation actors' registers itself before main: a table of the test's).
static C_ActorCreator *g_creatorTable[ACTOR_TYPE_COUNT];
C_ActorCreator **g_actorCreators = g_creatorTable;
// The base's virtuals the actor's vtable holds but the test never reaches.
void C_Actor::Init() {}
void C_Actor::Done() {}
int C_Actor::GetSeatAmmoCount(int) { return 0; }
void C_Actor::GetBoxCorners(S_vector4 *) {}
// The frames' material: the original's function on both sides (the number after "matid" anywhere in the user
// properties, by strstr: "MATID4" has none).
int GetFrameMaterialId(const I3D_frame *frame) { return OriginalAt<int(__stdcall *)(const I3D_frame *)>(0x00611090)(frame); }

namespace H {
std::string TextOf(int id) { return F("T%X", id); }
}  // namespace H
C_str C_GameTexts::Get(int id) const
{
    H::g_log[H::g_side].push_back(H::F("texts %d", id));
    return C_str(H::TextOf(id).c_str());
}

namespace H {

#define OT __attribute__((thiscall))
void *OT O_TextsGet(void *, void *ret, int id)
{
    g_log[g_side].push_back(F("texts %d", id));
    *reinterpret_cast<uint32_t *>(ret) = 0;
    OriginalAt<T_Fstr>(0x00405100)(ret, "%s", TextOf(id).c_str());
    return ret;
}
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
// A frame and its children: their world matrices (and bounds) out of date.
void Stale(I3D_frame *x)
{
    x->m_frameFlags &= ~uint32_t(FRMFLAGS_SETPOS_CLEAR);
    for (I3D_frame *c = x->m_firstChild; c; c = c->m_nextSibling)
        Stale(c);
}

// ---- the actors ----
constexpr int MAX_ACTORS = 2;
uint8_t *g_actor[2][MAX_ACTORS];
uint8_t *g_actorFrame[2][MAX_ACTORS];
int g_actorCount;
C_AnimationActor *PortActor(int i) { return reinterpret_cast<C_AnimationActor *>(g_actor[0][i]); }
constexpr uint32_t O_AN_CTOR = 0x005b3740, O_AN_DTOR = 0x005b3930, O_AN_SET_FRAME = 0x005b3710, O_AN_COPY = 0x005b3a00,
                   O_AN_RESTART = 0x005b31c0, O_AN_START = 0x005b3be0, O_AN_STOP_MISSION = 0x005b5000,
                   O_AN_COLLISIONS = 0x005b54c0, O_AN_NOTE = 0x005b4610, O_AN_STOP = 0x005b55e0, O_AN_UPDATE = 0x005b5490,
                   O_AN_TICK = 0x005b54a0, O_AN_HIT = 0x005b5eb0, O_AN_MATERIAL = 0x005b5f20, O_AN_MESSAGE = 0x005b58d0,
                   O_AN_WRITE_STATE = 0x005b6130, O_AN_READ_STATE = 0x005b6150, O_AN_SAVE = 0x005b3210,
                   O_AN_LOAD = 0x005b3450, O_AN_READ = 0x005b5af0;
constexpr uint32_t O_AN_CREATOR = 0x008ac594, O_AN_CREATE = 0x005b3130, O_AN_DESTROY = 0x005b31a0;
// The editor's property table and its static initialiser.
constexpr uint32_t O_AN_PROPERTIES = 0x008ac450, O_AN_PROPERTIES_INIT = 0x005b5910;
constexpr uint32_t O_MODEL_CACHE = 0x008aeda0, O_MATERIALS = 0x0097b9b4;

// The messages' words (ReadBits answers them in turn on each side).
std::deque<uint32_t> g_bits[2];
// The wings' sweep: the volumes met (none, static, dynamic without an actor, a human in a car, a human on foot, a human
// in another vehicle, a car, another actor, a part of a car's model, a car not dynamic, a part of a car's dummy).
constexpr int SWEEP_KINDS = 10;
uint8_t *g_sweepVolume[2][SWEEP_KINDS];
int g_sweepEvery = 3;
// The copies' animations (by model; null: none), their ends, the models' times, the models' note callbacks.
std::map<uint32_t, uint32_t> g_modelAnim[2];
std::map<uint32_t, int> g_animEnd[2], g_modelTime[2];
std::map<uint32_t, uint32_t> g_callback[2];
int g_noAnimationEvery = 5;
// The collision primitives of frames (made when first asked).
std::map<uint32_t, std::vector<uint8_t *>> g_primitives[2];
// The material table (both sides'): penetration costs about the armour's limits.
S_MaterialDef g_materialTable[16];
const char *const NOTES[] = {"$sounds\\boom.wav 5 50", "$crash.wav 2.5 30.25", "$file 3", "$file", "@12", "@", "@x7", "hello", "",
                             "$a 1.5 2.5 extra", "$ 1 2", "@-3"};
constexpr int NOTE_COUNT = int(sizeof NOTES / sizeof *NOTES);

int ModelTime(uint32_t model) { return g_modelTime[g_side].count(model) ? g_modelTime[g_side][model] : 0; }

void SetUpActorAnswers()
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
        Stale(c);
        return 0u;
    };
    // Frames by name under a frame, any type.
    g_answers["I3D_frame::FindChildFrame"] = [](const std::vector<uint32_t> &a) {
        const std::string want = a[1] ? reinterpret_cast<const char *>(a[1]) : "";
        std::function<uint32_t(I3D_frame *)> find = [&](I3D_frame *p) -> uint32_t {
            for (I3D_frame *c = p->m_firstChild; c; c = c->m_nextSibling) {
                if ((c->m_name ? c->m_name : "") == want)
                    return Ptr(c);
                if (uint32_t d = find(c))
                    return d;
            }
            return 0u;
        };
        return find(reinterpret_cast<I3D_frame *>(a[0]));
    };
    // The descendants in turn (the callback's 1: not this one's children; 2: no more).
    g_answers["I3D_frame::EnumFrames"] = [](const std::vector<uint32_t> &a) {
        using T_Proc = uint32_t(__stdcall *)(void *, void *);
        const T_Proc proc = reinterpret_cast<T_Proc>(a[1]);
        std::function<bool(I3D_frame *)> walk = [&](I3D_frame *p) -> bool {
            for (I3D_frame *c = p->m_firstChild; c; c = c->m_nextSibling) {
                const uint32_t r = proc(c, reinterpret_cast<void *>(a[2]));
                g_log[g_side].push_back(F("  enum %s -> %u", NameOf(Ptr(c)).c_str(), r));
                if (r == 2)
                    return false;
                if (r != 1 && !walk(c))
                    return false;
            }
            return true;
        };
        walk(reinterpret_cast<I3D_frame *>(a[0]));
        return 0u;
    };
    // A wing's bound made again: valid, a little further along x.
    g_answers["I3D_frame::UpdateBound"] = [](const std::vector<uint32_t> &a) {
        I3D_frame *f = reinterpret_cast<I3D_frame *>(a[0]);
        f->m_frameFlags |= FRMFLAGS_BOUND_VALID;
        f->m_bound.center.x += 0.375f;
        return 0u;
    };
    // A hierarchy's box: filled and returned (min +0, max +0x10), by turns (now and then empty: no geometry).
    g_answers["I3D_driver::GetHierarchyBBox"] = [](const std::vector<uint32_t> &a) {
        float *box = reinterpret_cast<float *>(a[1]);
        static const float boxes[][6] = {{-0.4f, 0.0f, -0.3f, 0.4f, 0.8f, 0.3f}, {-2.5f, -1.0f, -0.25f, 1.5f, 3.0f, 4.25f},
                                         {0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f}, {1.0f, 2.0f, 3.0f, 1.5f, 2.5f, 3.5f},
                                         {1.0f, 1.0f, 1.0f, -1.0f, -1.0f, -1.0f}, {1.0f, 0.0f, 0.0f, 1.0f, 2.0f, 3.0f}};
        const float *b = boxes[NextFake() % 6];
        const float v[8] = {b[0], b[1], b[2], 0.0f, b[3], b[4], b[5], 0.0f};
        std::memcpy(box, v, sizeof v);
        return a[1];
    };
    // The copies' files: "anim_a" (two boxes, a part), "anim_b" (no box; a part of material 4, absorption 1500: the
    // heavy armour's limit), "anim_c" (a box under a joint); others missing.
    g_answers["I3D_model::Open"] = [](const std::vector<uint32_t> &a) {
        const std::string file = a[1] ? reinterpret_cast<const char *>(a[1]) : "";
        uint8_t *model = reinterpret_cast<uint8_t *>(a[0]);
        if (file.find("anim_a") != std::string::npos) {
            Child(model, FRAME_DUMMY, "BODYCOLB00", model);
            Child(model, FRAME_VISUAL, "BODYCOLB01", model);
            AsFrame(Child(model, FRAME_VISUAL, "piece", model))->m_userProps = "matid5";
            return 0u;
        }
        if (file.find("anim_b") != std::string::npos) {
            AsFrame(Child(model, FRAME_DUMMY, "part", model))->m_userProps = "matid4";
            return 0u;
        }
        if (file.find("anim_c") != std::string::npos) {
            uint8_t *root = Child(model, FRAME_JOINT, "root", model);
            AsFrame(Child(root, FRAME_DUMMY, "BODYCOLB00", model))->m_userProps = "matid9";
            return 0u;
        }
        return uint32_t(I3DERR_NOFILE);
    };
    g_answers["I3D_model::DuplicateModel"] = [](const std::vector<uint32_t> &a) {
        std::function<void(I3D_frame *, I3D_frame *)> copy = [&](I3D_frame *from, I3D_frame *to) {
            for (I3D_frame *c = from->m_firstChild; c; c = c->m_nextSibling) {
                uint32_t type = 0;
                for (S_FakeFrame &f : W().frames)
                    if (f.bytes == reinterpret_cast<uint8_t *>(c))
                        type = f.visualType;
                uint8_t *b = NewFrame(c->m_type, c->m_name ? c->m_name : "");
                AsFrame(b)->m_name = W().frames.back().name.c_str();
                AsFrame(b)->m_userProps = c->m_userProps;
                W().frames.back().visualType = type;
                LinkUnder(b, reinterpret_cast<uint8_t *>(to));
                copy(c, AsFrame(b));
            }
        };
        copy(reinterpret_cast<I3D_frame *>(a[1]), reinterpret_cast<I3D_frame *>(a[0]));
        return 0u;
    };
    // A copy's animation: made when first asked (none now and then), its end by turns.
    g_answers["I3D_model::GetAnimation"] = [](const std::vector<uint32_t> &a) {
        auto it = g_modelAnim[g_side].find(a[0]);
        if (it != g_modelAnim[g_side].end())
            return it->second;
        uint32_t anim = 0;
        if (NextFake() % uint32_t(g_noAnimationEvery)) {
            uint8_t *b = Block(0x40);
            *reinterpret_cast<void ***>(b) = EngineVtable("I3D_animation_set");
            Name(b, "anim of " + NameOf(a[0]));
            static const int ends[] = {500, 1500, 900, 2000, 1, 3000};
            g_animEnd[g_side][Ptr(b)] = ends[NextFake() % 6];
            anim = Ptr(b);
        }
        g_modelAnim[g_side][a[0]] = anim;
        return anim;
    };
    g_answers["I3D_animation_set::GetEndTime"] = [](const std::vector<uint32_t> &a) { return uint32_t(g_animEnd[g_side][a[0]]); };
    g_answers["I3D_model::GetAnimTime"] = [](const std::vector<uint32_t> &a) { return uint32_t(ModelTime(a[0])); };
    // A model's tick: its time on; now and then a note to its callback (the model's or a child's).
    g_answers["I3D_frame::Tick"] = [](const std::vector<uint32_t> &a) {
        g_modelTime[g_side][a[0]] = ModelTime(a[0]) + int(a[1]);
        if (NextFake() % 3 == 0) {
            I3D_frame *m = reinterpret_cast<I3D_frame *>(a[0]);
            I3D_frame *at = m->m_firstChild && NextFake() % 2 ? m->m_firstChild : m;
            auto it = g_callback[g_side].find(Ptr(at));
            if (it != g_callback[g_side].end() && it->second) {
                using T_Note = int(__stdcall *)(void *, uint32_t, uintptr_t, uintptr_t);
                const char *note = NOTES[NextFake() % NOTE_COUNT];
                g_log[g_side].push_back(F("  note %s at %s", note, NameOf(Ptr(at)).c_str()));
                reinterpret_cast<T_Note>(it->second)(at, I3DCALLBACK_ANIM_NOTE, reinterpret_cast<uintptr_t>(note), 0);
            }
        }
        return 0u;
    };
    g_answers["I3D_frame::SetCallback"] = [](const std::vector<uint32_t> &a) {
        g_callback[g_side][a[0]] = (a[2] & I3DCALLBACK_ANIM_NOTE) ? a[1] : 0u;
        return 0u;
    };
    // The collision boxes' volumes: named by their frames while in the world.
    g_answers["C_CollisionWorld::AddVolume"] = [](const std::vector<uint32_t> &a) {
        const S_CollisionVolume *v = reinterpret_cast<const S_CollisionVolume *>(a[1]);
        Name(v, "volume of " + NameOf(Ptr(v->frame)));
        return 0u;
    };
    g_answers["C_CollisionWorld::RemoveVolume"] = [](const std::vector<uint32_t> &a) {
        g_names[g_side].erase(a[1]);
        return 0u;
    };
    // A frame's collision primitives (0..3 by its name; made when first asked; the out vector in each side's layout:
    // the original's MSVC 6 vector first +4, last +8, end +0xC, its buffer freed by its operator delete).
    g_answers["C_CollisionWorld::GetFramePrimitives"] = [](const std::vector<uint32_t> &a) {
        auto it = g_primitives[g_side].find(a[1]);
        if (it == g_primitives[g_side].end()) {
            const I3D_frame *f = reinterpret_cast<const I3D_frame *>(a[1]);
            const std::string name = f && f->m_name ? f->m_name : "";
            std::vector<uint8_t *> list(name.size() % 4);
            for (size_t i = 0; i < list.size(); ++i) {
                list[i] = Block(0x40);
                Mut<uint32_t>(list[i], 0) = 0x3000010u | uint32_t(i) << 8 | (i == 1 ? COLLISION_FLAG_DISABLED : 0u);
                Name(list[i], F("primitive %d of ", int(i)) + name);
            }
            it = g_primitives[g_side].emplace(a[1], list).first;
        }
        const std::vector<uint8_t *> &found = it->second;
        uint8_t *out = reinterpret_cast<uint8_t *>(a[2]);
        if (g_side) {
            uint8_t *buf = static_cast<uint8_t *>(O_New(4 * found.size() + 4));
            if (!found.empty())
                std::memcpy(buf, found.data(), 4 * found.size());
            *reinterpret_cast<uint8_t **>(out + 4) = buf;
            *reinterpret_cast<uint8_t **>(out + 8) = buf + 4 * found.size();
            *reinterpret_cast<uint8_t **>(out + 0xC) = buf + 4 * found.size();
        } else {
            reinterpret_cast<std::vector<void *> *>(out)->assign(found.begin(), found.end());
        }
        return uint32_t(found.size());
    };
    // The wings' sweep: by turns none or one of the test's volumes.
    g_answers["CollisionSphereTest"] = [](const std::vector<uint32_t> &) {
        const uint32_t r = NextFake() % uint32_t(SWEEP_KINDS + g_sweepEvery);
        return r < uint32_t(SWEEP_KINDS) ? Ptr(g_sweepVolume[g_side][r]) : 0u;
    };
    // The messages: the world's bit stream; their words in turn.
    g_answers["CreateActorMessage"] = [](const std::vector<uint32_t> &) { return Ptr(W().bitstream); };
    g_answers["C_BitStream::ReadBits"] = [](const std::vector<uint32_t> &) {
        if (g_bits[g_side].empty())
            return 0u;
        const uint32_t w = g_bits[g_side].front();
        g_bits[g_side].pop_front();
        return w;
    };
    // A sound (logged here, not by the logger: the request's posW is a stack word in the original's Stop and NoteProc,
    // which build it on the stack without it; its file's text, not its pointer).
    g_extraQuiet.insert("C_SoundModule::Play");
    g_answers["C_SoundModule::Play"] = [](const std::vector<uint32_t> &a) {
        const S_SoundRequest &q = *reinterpret_cast<const S_SoundRequest *>(a[1]);
        g_log[g_side].push_back("C_SoundModule::Play(" + VectorText(Ptr(&q.pos.x), 3) + F(" %08x %s %s %d %d ", q.flags, NameOf(Ptr(q.attachTo)).c_str(),
                                                                         NameOf(Ptr(q.source)).c_str(), q.chapter, q.group) +
                                (q.fileName ? q.fileName : "(none)") + " " + FloatText(q.nearRange) + " " + FloatText(q.farRange) +
                                F(" %d ", q.channel) + FloatText(q.nearScale) + " " + FloatText(q.farScale) + " " + FloatText(q.volume) + ")");
        return 0u;
    };
}

// The wings' victims' Hit (the original's vtable slot 0xD4, the port's 0xD8: both here), logged.
void OT B_ActorHit(void *actor, int type, float amount, const S_vector *pos, const S_vector *dir, void *attacker, int part)
{
    g_log[g_side].push_back(F("%s Hit(%d, ", NameOf(Ptr(actor)).c_str(), type) + FloatText(amount) + " " + VectorText(Ptr(pos), 3) + " " +
                            VectorText(Ptr(dir), 3) + F(", %s, %d)", NameOf(Ptr(attacker)).c_str(), part));
}
void *g_victimVtable[0x100];
void SetUpVictimVtable()
{
    g_victimVtable[0xD4 / 4] = reinterpret_cast<void *>(&B_ActorHit);
    g_victimVtable[0xD8 / 4] = reinterpret_cast<void *>(&B_ActorHit);
}
// A script's OnDeath (the port's own patched to this at the start; the original's redirected): logged.
void OT B_OnDeath(void *script) { g_log[g_side].push_back(F("C_Script::OnDeath(%s)", NameOf(Ptr(script)).c_str())); }

// ---- the compared state ----
std::string V3(const float *v) { return VectorText(Ptr(v), 3); }
std::string V4(const float *v) { return VectorText(Ptr(v), 4); }
std::string Fl(float f) { return FloatText(f); }
const float *FP(const void *p, uint32_t off) { return reinterpret_cast<const float *>(static_cast<const uint8_t *>(p) + off); }
std::string RepText(uint32_t rep) { return rep ? std::string(reinterpret_cast<const char *>(rep + 8)) : std::string(); }
std::string StrText(const C_str &s) { return s.c_str() ? std::string(s.c_str()) : std::string(); }
std::string FrameText(const I3D_frame *f)
{
    if (!f)
        return "none";
    return F("%s flags %08x refs %d at ", NameOf(Ptr(f)).c_str(), f->m_frameFlags, f->m_refCount) +
           VectorText(Ptr(&f->m_localMatrix.m[3][0]), 3) + " rot " + VectorText(Ptr(&f->m_rot), 4) + " scale " +
           V3(&f->m_scale.x) + " parent " + NameOf(Ptr(f->m_parent));
}
std::string VolumeText(const void *p, const void *matrix, const void *inv)
{
    const S_CollisionVolume &v = *static_cast<const S_CollisionVolume *>(p);
    return F("volume flags %x type %x frame %s actor %s matrix %s inv %s radius ", v.flags, v.type, NameOf(Ptr(v.frame)).c_str(),
             NameOf(Ptr(v.actor)).c_str(), v.matrix == matrix ? "own" : NameOf(Ptr(v.matrix)).c_str(),
             v.invMatrix == inv ? "own" : NameOf(Ptr(v.invMatrix)).c_str()) +
           Fl(v.radius) + " centre " + (v.bbox.min.x > v.bbox.max.x ? std::string("(unset)") : V3(&v.center.x)) + " box " +
           V3(&v.bbox.min.x) + " " + V3(&v.bbox.max.x);
}
std::vector<uint32_t> OPtrVec(const uint8_t *p, uint32_t off)
{
    std::vector<uint32_t> out;
    const uint32_t first = At<uint32_t>(p, off + 4), last = At<uint32_t>(p, off + 8);
    for (uint32_t a = first; a && a < last; a += 4)
        out.push_back(*reinterpret_cast<const uint32_t *>(a));
    return out;
}
uint32_t ModelOf(int i) { return g_side ? At<uint32_t>(g_actor[1][i], 0xB4) : Ptr(PortActor(i)->m_model); }
std::vector<std::string> ActorState(int i)
{
    std::vector<std::string> out;
    const uint8_t *b = g_actor[g_side][i];
    const C_AnimationActor *p = PortActor(i);
    const bool o = g_side != 0;
#define FIELD(T, member, off) (o ? At<T>(b, off) : T(p->member))
    out.push_back(F("actor%d animating %d stopped %d permanent %d destroy %d noInfo %d sound %d particle %d text %d held %d "
                    "refreshes %d armour %d collisionFrame %s particleFrame %s model %s",
                    i, int(FIELD(uint8_t, m_animating, 0xA0)), int(FIELD(uint8_t, m_stopped, 0xA1)),
                    int(FIELD(uint8_t, m_permanentRefresh, 0xA2) != 0), int(FIELD(uint8_t, m_destroy, 0xA3)),
                    int(FIELD(uint8_t, m_showNoInfo, 0xA4) != 0), FIELD(int, m_explosionSound, 0xA8), FIELD(int, m_particleId, 0xAC),
                    FIELD(int, m_nameTextId, 0xB0), int(FIELD(uint8_t, m_animationHeld, 0xB8)), FIELD(int, m_refreshes, 0xBC),
                    FIELD(int, m_armour, 0xD8), NameOf(o ? At<uint32_t>(b, 0x98) : Ptr(p->m_collisionFrame)).c_str(),
                    NameOf(o ? At<uint32_t>(b, 0x9C) : Ptr(p->m_particleFrame)).c_str(), NameOf(ModelOf(i)).c_str()) +
                  " hitPoints " + Fl(FIELD(float, m_hitPoints, 0xD0)) + " damage " + Fl(FIELD(float, m_damage, 0xD4)) + " anim " +
                  (o ? RepText(At<uint32_t>(b, 0x90)) : StrText(p->m_animName)) + " collision " +
                  (o ? RepText(At<uint32_t>(b, 0x94)) : StrText(p->m_collisionFrameName)) + " name " +
                  (o ? RepText(At<uint32_t>(b, 0x80)) : StrText(p->m_name)));
    // The wings: the last place (w: the radius), the frame.
    std::vector<uint32_t> wings;
    if (o)
        wings = OPtrVec(b, 0xC0);
    else
        for (const auto *w : p->m_wings)
            wings.push_back(Ptr(w));
    for (uint32_t w : wings)
        out.push_back("  wing " + V4(FP(reinterpret_cast<const void *>(w), 0)) + " " +
                      FrameText(*reinterpret_cast<const I3D_frame *const *>(w + 0x10)));
    // The boxes: their volumes and matrices.
    std::vector<uint32_t> boxes;
    if (o)
        boxes = OPtrVec(b, 0xDC);
    else
        for (const auto *c : p->m_collisions)
            boxes.push_back(Ptr(c));
    for (uint32_t c : boxes) {
        const uint8_t *x = reinterpret_cast<const uint8_t *>(c);
        out.push_back("  box " + VolumeText(x + 0x80, x + 0x40, x));
        out.push_back("    matrices " + VectorText(c + 0x40, 16) + " " + VectorText(c, 16));
    }
    // The copy: its frame, its animation's play mode, its time.
    if (const uint32_t m = ModelOf(i)) {
        const auto it = g_modelAnim[g_side].find(m);
        const uint32_t anim = it != g_modelAnim[g_side].end() ? it->second : 0;
        out.push_back("  copy " + FrameText(reinterpret_cast<const I3D_frame *>(m)) +
                      F(" time %d anim %s mode %d", ModelTime(m), NameOf(anim).c_str(), anim ? At<int>(reinterpret_cast<void *>(anim), 8) : -1));
    }
#undef FIELD
    return out;
}
std::vector<std::string> ActorsState()
{
    std::vector<std::string> out;
    for (int i = 0; i < g_actorCount; ++i)
        for (const std::string &s : ActorState(i))
            out.push_back(s);
    for (int i = 0; i < g_actorCount; ++i)
        out.push_back(F("frame%d ", i) + FrameText(AsFrame(g_actorFrame[g_side][i])));
    // (By name: the map's order is the blocks' addresses.)
    std::vector<std::string> primitives;
    for (const auto &f : g_primitives[g_side]) {
        std::string s = "primitives of " + NameOf(f.first);
        for (const uint8_t *x : f.second)
            s += F(" %08x", At<uint32_t>(x, 0));
        primitives.push_back(s);
    }
    std::sort(primitives.begin(), primitives.end());
    out.insert(out.end(), primitives.begin(), primitives.end());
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
    void Text(const char *s) { out.append(s, std::strlen(s) + 1); }
};
enum { OP_SET_FRAME, OP_READ, OP_COPY, OP_START, OP_STOP_MISSION, OP_RESTART, OP_UPDATE, OP_TICK, OP_HIT, OP_STOP, OP_MESSAGE,
       OP_NET_STATE, OP_SAVE_LOAD, OP_COLLISIONS, OP_NOTE, OP_MATERIAL, OP_HOLD, OP_MOVE, OP_KINDS };
const char *const OP_KIND_NAMES[] = {"SetFrame", "ReadProperties", "CopyFrom", "Start", "StopMission", "Restart", "Update", "Tick",
                                     "Hit", "Stop", "Message", "NetState", "SaveLoad", "Collisions", "Note", "Material", "Hold",
                                     "Move"};
struct S_AnOp {
    int kind = 0;
    int actor = 0;
    int a = 0, b = 0, c = 0, d = 0;
    int permanent = -1;                                 // (properties: the permanent refresh's byte, always there)
};
struct S_AnActor {
    float x = 0.0f, y = 0.0f, z = 0.0f, heading = 0.0f;
    int scale = 0;                                      // (0 none; 1..3 scaled along an axis or all)
    int boxes = 0;                                      // BODYCOLB00.. (a gap after the first now and then)
    bool gap = false;
    uint32_t visualBoxes = 0, scaledBoxes = 0;
    int dummyBoxes[4] = {};                             // (0 the world's; 1 zero; 2 a unit diagonal; 3 tiny)
    int props[6] = {};                                  // the boxes' and the parts' user properties (PROPS)
    bool particle = true;
    int file = 0;                                       // (FILES)
    uint32_t wings = 0;                                 // 1 the right, 2 the left
    bool data = true, script = true;
    bool dummyFrame = false;
};
const char *const PROPS[] = {nullptr, "matid3", "matid6", "MATID4", "matid", "matid12 x", "other", "matid10", "matid2", "matid13", "matidx", "matid4"};
constexpr int PROP_COUNT = int(sizeof PROPS / sizeof *PROPS);
const char *const FILES[] = {"bunker", "#mchescape", "#MchEscape", nullptr, "#mchescape2"};
struct S_AnCase {
    std::vector<S_AnActor> actors;
    std::vector<S_AnOp> ops;
    uint32_t role = GAME_ROLE_LOCAL;
    int sweepEvery = 3;
    int noAnimationEvery = 5;
    bool wings = false;
};
int g_anCases, g_opCounts[OP_KINDS];
const int FRAME_TIMES[] = {0, 16, 100, 350, 1000, 2000, 3000, 5001, 1, 250, 499, 10000};
S_AnCase RandomAnCase()
{
    S_AnCase c;
    const int actors = P(0.75) ? 1 : 2;
    c.wings = P(0.3);
    for (int i = 0; i < actors; ++i) {
        S_AnActor l;
        l.x = float(I(-20, 20)) * 0.5f;
        l.y = float(I(-4, 4)) * 0.5f;
        l.z = float(I(-20, 20)) * 0.5f;
        l.heading = float(I(0, 628)) * 0.01f;
        l.scale = P(0.25) ? I(1, 3) : 0;
        l.boxes = P(0.15) ? 0 : I(1, 4);
        l.gap = P(0.15);
        l.visualBoxes = uint32_t(I(0, 15));
        l.scaledBoxes = P(0.3) ? uint32_t(I(0, 15)) : 0;
        for (int &k : l.dummyBoxes)
            k = P(0.6) ? 0 : I(1, 3);
        for (int &pr : l.props)
            pr = P(0.4) ? 0 : I(1, PROP_COUNT - 1);
        l.particle = P(0.85);
        l.file = P(0.4) ? 0 : I(1, 4);
        l.wings = uint32_t(I(0, 3));
        l.data = P(0.9);
        l.script = P(0.8);
        l.dummyFrame = P(0.05);
        if (c.wings && i == 0) {
            l.file = 1;
            l.wings = 3;
            l.dummyFrame = false;
        }
        c.actors.push_back(l);
    }
    static const uint32_t roles[] = {GAME_ROLE_LOCAL, GAME_ROLE_SERVER, GAME_ROLE_CLIENT, GAME_ROLE_SERVER | GAME_ROLE_CLIENT};
    c.role = roles[I(0, 3)];
    c.sweepEvery = I(1, 9);
    c.noAnimationEvery = I(2, 8);
    const int count = P(0.1) ? I(40, 120) : I(4, 40);
    for (int i = 0; i < count; ++i) {
        S_AnOp op;
        const int r = I(0, 99);
        op.kind = r < 2 ? OP_SET_FRAME : r < 5 ? OP_READ : r < 7 ? OP_COPY : r < 11 ? OP_START : r < 13 ? OP_STOP_MISSION
                : r < 15 ? OP_RESTART : r < 35 ? OP_UPDATE : r < 45 ? OP_TICK : r < 56 ? OP_HIT : r < 61 ? OP_STOP
                : r < 65 ? OP_MESSAGE : r < 70 ? OP_NET_STATE : r < 77 ? OP_SAVE_LOAD : r < 80 ? OP_COLLISIONS
                : r < 84 ? OP_NOTE : r < 86 ? OP_MATERIAL : r < 88 ? OP_HOLD : OP_MOVE;
        op.actor = I(0, actors - 1);
        op.a = I(0, 1000);
        op.b = I(0, 1000);
        op.c = I(0, 1000);
        op.d = I(0, 1000);
        if (c.wings && (op.kind == OP_UPDATE || op.kind == OP_TICK) && P(0.6)) {
            S_AnOp move;
            move.kind = OP_MOVE;
            move.a = 2 + I(0, 1);
            move.b = I(0, 1000);
            move.c = I(0, 1000);
            move.d = I(0, 1000);
            c.ops.push_back(move);
        }
        c.ops.push_back(op);
    }
    // The properties, a start: first, mostly.
    for (int i = actors; i-- > 0;) {
        S_AnOp start;
        start.kind = OP_START;
        start.actor = i;
        start.c = I(0, 3);
        if (P(0.9))
            c.ops.insert(c.ops.begin(), start);
        S_AnOp read;
        read.kind = OP_READ;
        read.actor = i;
        read.a = I(0, 1000);
        read.b = I(0, 1000);
        read.c = I(0, 1000);
        read.d = I(0, 1000) & ~1;
        if (c.wings && i == 0)
            read.permanent = 1;
        if (P(0.9))
            c.ops.insert(c.ops.begin(), read);
    }
    return c;
}

using T_AnInt = void(TC *)(void *, int);
using T_AnChunk = bool(TC *)(void *, void *);
using T_AnVoid = void(TC *)(void *, void *);
std::string Hex(const std::string &bytes)
{
    std::string hex;
    for (unsigned char ch : bytes)
        hex += F("%02x", ch);
    return hex;
}
// The properties' chunks: the eight in an order of the op's, some left out, now and then a chunk of another id.
std::string PropertyBytes(const S_AnOp &op)
{
    static const char *const anims[] = {"anim_a.i3d", "anim_b", "anim_c.x.i3d", "missing.i3d", "", "anim_a", "ANIM_B.I3D", "anim_c"};
    static const char *const collisions[] = {"colframe", "", "missing", "BODYCOLB00", "colframe", "c"};
    static const float hitPoints[] = {-5.0f, -1.0f, 0.0f, 50.0f, 100.0f, 1000.0f, 10.5f, -0.5f, 0.5f, 1.0f, -1.25f};
    static const int ids[] = {-1, 0, 7, 12, -1, 3};
    S_Writer w;
    w.Begin(0xAE40);
    int order[8] = {0, 1, 2, 3, 4, 5, 6, 7};
    for (int k = 7; k > 0; --k)
        std::swap(order[k], order[(op.a + k * 7) % (k + 1)]);
    const bool other = op.d % 23 == 0;
    // (Now and then none at all.)
    for (int n = 0; n < 8 && op.d % 31 != 1; ++n) {
        const int id = order[n];
        if ((op.b >> n) % 5 == 0 && n > 1 && !(id == 2 && op.permanent >= 0))
            continue;
        w.Begin(uint16_t(id));
        switch (id) {
        case 0: w.Text(anims[(op.c + n) % 8]); break;
        case 1: w.Raw(&hitPoints[(op.d + n) % 11], 4); break;
        case 2:
            if (op.permanent >= 0) {
                const uint8_t on = uint8_t(op.permanent);
                w.Raw(&on, 1);
            } else if (op.c % 7) {
                const uint8_t on = uint8_t(op.c % 3);
                w.Raw(&on, 1);
            }
            break;
        case 3: w.Raw(&ids[(op.a + n) % 6], 4); break;
        case 4: w.Raw(&ids[(op.b + n) % 6], 4); break;
        case 5: w.Text(collisions[(op.d / 3 + n) % 6]); break;
        case 6: {
            const int text = op.c % 4 == 0 ? -1 : 0x1C00 + op.c % 5;
            w.Raw(&text, 4);
            break;
        }
        default: {
            // (Now and then empty.)
            const uint8_t on = uint8_t(op.a % 2);
            if (op.a % 5 != 4)
                w.Raw(&on, 1);
            break;
        }
        }
        w.End();
        if (other && n == 3) {
            // (Entered and not left: the chunks after it are read inside it, as its contents.)
            w.Begin(uint16_t(9 + op.a % 3));
            w.Begin(1);
            const float h = 75.0f;
            w.Raw(&h, 4);
            w.End();
            w.End();
        }
    }
    w.End();
    return w.out;
}
std::vector<bool> g_started[2];
bool ActorStopped(int i) { return g_side ? g_actor[1][i][0xA1] != 0 : PortActor(i)->m_stopped; }
std::string RunAnOp(const S_AnOp &op, int index)
{
    const bool o = g_side != 0;
    const int li = op.actor < g_actorCount ? op.actor : 0;
    uint8_t *b = g_actor[g_side][li];
    C_AnimationActor *p = PortActor(li);
    switch (op.kind) {
    case OP_SET_FRAME: {
        // The actor's own frame, or another (a dummy: not a model).
        uint8_t *frame = op.a % 8 == 1 ? nullptr : op.a % 4 ? g_actorFrame[g_side][li] : FindByName("dummy1");
        const bool r = o ? OriginalAt<bool(TC *)(void *, void *)>(O_AN_SET_FRAME)(b, frame) : p->SetFrame(AsFrame(frame));
        return F("SetFrame %d %s -> %d", li, NameOf(Ptr(frame)).c_str(), int(r));
    }
    case OP_READ: {
        const std::string bytes = PropertyBytes(op);
        const std::string name = F("an_props%d.bin", index);
        g_overrides[Lower(name)] = bytes;
        C_chunk chunk;
        chunk.Open(name.c_str(), false);
        uint16_t id;
        chunk.Descend(id);
        const bool r = o ? OriginalAt<T_AnChunk>(O_AN_READ)(b, &chunk) : p->ReadProperties(chunk);
        const int depth = chunk.m_depth;
        chunk.Close();
        return F("ReadProperties %d -> %d depth %d ", li, int(r), depth) + Hex(bytes);
    }
    case OP_COPY: {
        const int from = (li + (op.a & 1)) % g_actorCount;
        uint8_t *src = g_actor[g_side][from];
        if (o)
            OriginalAt<T_AnVoid>(O_AN_COPY)(b, src);
        else
            p->CopyFrom(reinterpret_cast<C_Actor *>(src));
        return F("CopyFrom %d %d", li, from);
    }
    case OP_START: {
        const bool server = op.c & 1;
        if (o)
            OriginalAt<T_AnInt>(O_AN_START)(b, server);
        else
            p->StartMission(server);
        g_started[g_side][size_t(li)] = true;
        return F("StartMission %d %d", li, int(server));
    }
    case OP_STOP_MISSION: {
        const bool server = op.c & 1;
        if (o)
            OriginalAt<T_AnInt>(O_AN_STOP_MISSION)(b, server);
        else
            p->StopMission(server);
        return F("StopMission %d %d", li, int(server));
    }
    case OP_RESTART:
        if (o)
            OriginalAt<T_AnInt>(O_AN_RESTART)(b, op.c & 1);
        else
            p->RestartMission(op.c & 1);
        return F("RestartMission %d", li);
    case OP_UPDATE:
    case OP_TICK: {
        const int t = FRAME_TIMES[op.a % 12];
        const bool tick = op.kind == OP_TICK;
        if (o)
            OriginalAt<T_AnInt>(tick ? O_AN_TICK : O_AN_UPDATE)(b, t);
        else if (tick)
            p->Tick(t);
        else
            p->Update(t);
        return F("%s %d %d", tick ? "Tick" : "Update", li, t);
    }
    case OP_HIT: {
        static const float amounts[] = {0.0f, 10.0f, 50.0f, 99.5f, 100.0f, 150.0f, 1e6f, -20.0f, std::nanf(""), 1.0f};
        const float amount = amounts[op.a % 10];
        const S_vector pos(1.0f, 2.0f, 3.0f), dir(0.0f, 0.0f, 1.0f);
        uint8_t *attacker = op.b % 3 ? nullptr : g_actor[g_side][(li + 1) % g_actorCount];
        if (o)
            OriginalAt<void(TC *)(void *, int, float, const S_vector *, const S_vector *, void *, int)>(O_AN_HIT)(
                b, op.c % 5, amount, &pos, &dir, attacker, op.d % 3);
        else
            p->Hit(E_HitType(op.c % 5), amount, pos, dir, reinterpret_cast<C_Actor *>(attacker), op.d % 3);
        return F("Hit %d ", li) + Fl(amount);
    }
    case OP_STOP: {
        const bool immediately = op.a % 3 == 0;
        if (o)
            OriginalAt<T_AnInt>(O_AN_STOP)(b, immediately);
        else
            p->Stop(immediately);
        return F("Stop %d %d", li, int(immediately));
    }
    case OP_MESSAGE: {
        g_bits[g_side].clear();
        g_bits[g_side].push_back(uint32_t(op.a & 1));
        if (o)
            OriginalAt<T_AnVoid>(O_AN_MESSAGE)(b, W().bitstream);
        else
            p->OnMessage(reinterpret_cast<C_BitStream *>(W().bitstream));
        return F("OnMessage %d %d", li, op.a & 1);
    }
    case OP_NET_STATE: {
        if (op.a & 1) {
            if (o)
                OriginalAt<T_AnVoid>(O_AN_WRITE_STATE)(b, W().bitstream);
            else
                p->WriteState(reinterpret_cast<C_BitStream *>(W().bitstream));
            return F("WriteState %d", li);
        }
        // (Not destroyed without the copy: Finish runs it, the original's through null.)
        uint32_t bit = uint32_t(op.b & 1);
        if (bit && !ModelOf(li))
            bit = 0;
        g_bits[g_side].clear();
        g_bits[g_side].push_back(bit);
        if (o)
            OriginalAt<T_AnVoid>(O_AN_READ_STATE)(b, W().bitstream);
        else
            p->ReadState(reinterpret_cast<C_BitStream *>(W().bitstream));
        return F("ReadState %d %u", li, bit);
    }
    case OP_COLLISIONS: {
        const bool on = op.a % 3 != 0;
        if (o)
            OriginalAt<T_AnInt>(O_AN_COLLISIONS)(b, on);
        else
            p->SetCollisionsOn(on);
        return F("SetCollisionsOn %d %d", li, int(on));
    }
    case OP_NOTE: {
        // At the actor's frame or the copy; the messages with and without the note's bit; now and then no text.
        static const uint32_t messages[] = {I3DCALLBACK_ANIM_NOTE, 0, I3DCALLBACK_ANIM_NOTE | 1, 0x2000, I3DCALLBACK_ANIM_NOTE};
        const uint32_t message = messages[op.a % 5];
        const char *note = op.b % 13 == 0 ? nullptr : NOTES[op.c % NOTE_COUNT];
        uint8_t *frame = op.d % 2 && ModelOf(li) ? reinterpret_cast<uint8_t *>(ModelOf(li)) : g_actorFrame[g_side][li];
        using T_Note = int(__stdcall *)(void *, uint32_t, uintptr_t, uintptr_t);
        const int r = o ? OriginalAt<T_Note>(O_AN_NOTE)(frame, message, reinterpret_cast<uintptr_t>(note), 7)
                        : C_AnimationActor::NoteProc(AsFrame(frame), message, reinterpret_cast<uintptr_t>(note), 7);
        return F("NoteProc %s %x %s -> %d", NameOf(Ptr(frame)).c_str(), message, note ? note : "(null)", r);
    }
    case OP_MATERIAL: {
        // A part of the frame (a box, the particle, a wing, a part) or the copy's, or the frame itself.
        std::vector<I3D_frame *> parts;
        std::function<void(I3D_frame *)> all = [&](I3D_frame *f) {
            parts.push_back(f);
            for (I3D_frame *c = f->m_firstChild; c; c = c->m_nextSibling)
                all(c);
        };
        all(AsFrame(g_actorFrame[g_side][li]));
        if (const uint32_t m = ModelOf(li))
            all(reinterpret_cast<I3D_frame *>(m));
        I3D_frame *part = parts[size_t(op.a) % parts.size()];
        const int r = o ? OriginalAt<int(TC *)(void *, void *)>(O_AN_MATERIAL)(b, part) : p->GetMaterialId(part);
        return F("GetMaterialId %d %s -> %d", li, NameOf(Ptr(part)).c_str(), r);
    }
    case OP_HOLD:
        // (The original's script inlines it: the byte.)
        if (o)
            b[0xB8] = 1;
        else
            p->HoldAnimation();
        return F("HoldAnimation %d", li);
    case OP_MOVE: {
        // The frame, one of its boxes or the copy's, or a wing's bound (now and then made again by UpdateBound).
        const int what = op.a % 4;
        const float dx = float(op.b % 9 - 4) * 0.125f, dy = float(op.c % 5 - 2) * 0.25f, dz = float(op.d % 7 - 3) * 0.5f;
        I3D_frame *f = nullptr;
        if (what == 0)
            f = AsFrame(g_actorFrame[g_side][li]);
        else if (what == 1) {
            const uint32_t m = ModelOf(li);
            I3D_frame *root = m && op.b % 2 ? reinterpret_cast<I3D_frame *>(m) : AsFrame(g_actorFrame[g_side][li]);
            f = AsFrame(FindChild(root, F("BODYCOLB%02d", op.c % 3).c_str()));
        } else {
            f = AsFrame(FindChild(AsFrame(g_actorFrame[g_side][li]), what == 2 ? "right_wing" : "left_wing"));
            if (f) {
                f->m_bound.center.x += dx;
                f->m_bound.center.y += dy;
                f->m_bound.center.z += dz;
                if (op.d % 3 == 0)
                    f->m_frameFlags &= ~uint32_t(FRMFLAGS_BOUND_VALID);
                return F("Move %d bound of %s", li, NameOf(Ptr(f)).c_str());
            }
        }
        if (!f)
            return F("Move %d (none)", li);
        f->m_localMatrix.m[3][0] += dx;
        f->m_localMatrix.m[3][1] += dy;
        f->m_localMatrix.m[3][2] += dz;
        Stale(f);
        return F("Move %d %s", li, NameOf(Ptr(f)).c_str());
    }
    default: {
        const std::string file = F("an_save%d.sav", index);
        C_chunk save;
        save.Open(file.c_str(), true);
        save.Begin(0x2000);
        const bool rs = o ? OriginalAt<T_AnChunk>(O_AN_SAVE)(b, &save) : p->SaveGame(save);
        save.Ascend();
        save.Close();
        std::string bytes;
        FileText(file, bytes);
        // Loaded back now and then (into this one or the other), or a save of the test's: its first chunk of another
        // kind (not destroyed without the copy: Finish runs it, the original's through null).
        const int load = op.c % 4;
        const int ii = (li + (op.d & 1)) % g_actorCount;
        uint8_t *into = g_actor[g_side][ii];
        std::string loaded = bytes;
        if (load == 3) {
            S_Writer w;
            w.Begin(0x2000);
            static const uint16_t ids[] = {1000, 2000, 3000, 4000, 4000, 5000};
            const uint16_t id = ids[op.a % 6];
            w.Begin(id);
            if (id == 3000) {
                const int time = FRAME_TIMES[op.b % 12];
                w.Raw(&time, 4);
            } else if (id == 4000 && op.a % 6 == 3) {
                const uint8_t held = 1;
                w.Raw(&held, 1);
            }
            w.End();
            w.Begin(4000);
            const uint8_t held = 1;
            w.Raw(&held, 1);
            w.End();
            w.End();
            loaded = w.out;
        }
        const uint16_t first = loaded.size() >= 8 ? *reinterpret_cast<const uint16_t *>(&loaded[6]) : 0;
        bool rl = false;
        int depth = -1;
        if (load && !(first == 2000 && !ModelOf(ii))) {
            const std::string name = F("an_load%d.sav", index);
            g_overrides[Lower(name)] = loaded;
            C_chunk chunk;
            chunk.Open(name.c_str(), false);
            uint16_t id;
            chunk.Descend(id);
            rl = o ? OriginalAt<T_AnChunk>(O_AN_LOAD)(into, &chunk) : reinterpret_cast<C_AnimationActor *>(into)->LoadGame(chunk);
            depth = chunk.m_depth;
            chunk.Close();
        }
        return F("SaveGame %d -> %d LoadGame %d into %d -> %d depth %d bytes ", li, int(rs), load, ii, int(rl), depth) + Hex(bytes) +
               (load == 3 ? " loaded " + Hex(loaded) : std::string());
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

volatile DWORD g_caseStart;
DWORD WINAPI Watchdog(void *)
{
    for (;;) {
        Sleep(1000);
        const DWORD start = g_caseStart;
        if (start && GetTickCount() - start > 60000) {
            std::printf("an_diff: HANG in %s (%s)\n", g_current.c_str(), g_case);
            std::fflush(stdout);
            ExitProcess(4);
        }
    }
}
// A fake actor of a type (the wings' victims): its Hit logged, a human's vehicle (the original's +0x160, the port's member).
uint8_t *Victim(int type, const std::string &name, uint8_t *vehicle)
{
    uint8_t *v = Block(sizeof(C_Human) + 0x400);
    *reinterpret_cast<void **>(v) = g_victimVtable;
    Mut<int>(v, 0x18) = type;
    Mut<uint8_t *>(v, 0x160) = vehicle;
    if (!g_side) {
        reinterpret_cast<C_Actor *>(v)->m_type = E_ActorType(type);
        reinterpret_cast<C_Human *>(v)->m_vehicle = reinterpret_cast<C_Actor *>(vehicle);
    }
    Name(v, name);
    return v;
}
// A frame for a volume the wings meet: its data's actor (or none; or its model's).
uint8_t *VictimFrame(const std::string &name, uint8_t *actor, uint8_t *owner)
{
    uint8_t *f = NewFrame(FRAME_VISUAL, name);
    AsFrame(f)->m_name = W().frames.back().name.c_str();
    AsFrame(f)->m_ownerModel = AsFrame(owner);
    if (actor) {
        S_FrameData *data = reinterpret_cast<S_FrameData *>(Block(0x20));
        data->actor = reinterpret_cast<C_Actor *>(actor);
        AsFrame(f)->m_data = data;
    }
    return f;
}
void BuildVictims()
{
    uint8_t *car = Victim(ACTOR_CAR, "car", nullptr);
    uint8_t *boat = Victim(ACTOR_DOOR, "door", nullptr);
    uint8_t *inCar = Victim(ACTOR_HUMAN, "human in the car", car);
    uint8_t *onFoot = Victim(ACTOR_HUMAN, "human on foot", nullptr);
    uint8_t *inOther = Victim(ACTOR_HUMAN, "human in the door", boat);
    uint8_t *other = Victim(ACTOR_DOOR, "other actor", nullptr);
    uint8_t *carModel = VictimFrame("car model", car, nullptr);
    AsFrame(carModel)->m_type = FRAME_MODEL;
    uint8_t *carDummy = VictimFrame("car dummy", car, nullptr);
    AsFrame(carDummy)->m_type = FRAME_DUMMY;
    uint8_t *frames[SWEEP_KINDS] = {VictimFrame("ground", nullptr, nullptr), VictimFrame("dynamic", nullptr, nullptr),
                                    VictimFrame("v in car", inCar, nullptr), VictimFrame("v on foot", onFoot, nullptr),
                                    VictimFrame("v in door", inOther, nullptr), VictimFrame("v car", car, nullptr),
                                    VictimFrame("v other", other, nullptr), VictimFrame("v car part", nullptr, carModel),
                                    VictimFrame("v static car", car, nullptr), VictimFrame("v dummy part", nullptr, carDummy)};
    for (int k = 0; k < SWEEP_KINDS; ++k) {
        uint8_t *v = Block(0x60);
        Mut<uint8_t *>(v, offsetof(S_CollisionVolume, frame)) = frames[k];
        Mut<uint32_t>(v, offsetof(S_CollisionVolume, flags)) = k == 0 || k == 8 ? 0x10u : COLLISION_FLAG_DYNAMIC | 0x10u;
        Name(v, "volume " + NameOf(Ptr(frames[k])));
        g_sweepVolume[g_side][k] = v;
    }
}
// The actors' frames: the model frame under the sector and its parts.
uint8_t *BuildActorFrame(int i, const S_AnActor &l, uint8_t *sector)
{
    uint8_t *frame = Child(sector, l.dummyFrame ? FRAME_DUMMY : FRAME_MODEL, F("anim%d", i), nullptr);
    S_matrix &m = AsFrame(frame)->m_localMatrix;
    m.Identity();
    const float ch = std::cos(l.heading), sh = std::sin(l.heading);
    m.m[0][0] = ch;
    m.m[0][2] = -sh;
    m.m[2][0] = sh;
    m.m[2][2] = ch;
    m.m[3][0] = l.x;
    m.m[3][1] = l.y;
    m.m[3][2] = l.z;
    static const float scales[4][3] = {{1.0f, 1.0f, 1.0f}, {1.25f, 1.0f, 1.0f}, {1.0f, 0.8f, 1.0f}, {2.0f, 2.0f, 2.0f}};
    auto scale = [](I3D_frame *f, const float *sc) {
        for (int k = 0; k < 3; ++k) {
            f->m_localMatrix.m[0][k] *= sc[0];
            f->m_localMatrix.m[1][k] *= sc[1];
            f->m_localMatrix.m[2][k] *= sc[2];
        }
        f->m_scale = S_vector(sc[0], sc[1], sc[2]);
        f->m_frameFlags &= ~uint32_t(FRMFLAGS_ROT_DIRTY);
    };
    if (l.scale)
        scale(AsFrame(frame), scales[l.scale]);
    if (!l.dummyFrame)
        Mut<const char *>(frame, 0x134) = FILES[l.file];   // (both sides copy it before lower-casing)
    for (int k = 0; k < l.boxes; ++k) {
        const int n = l.gap && k > 0 ? k + 1 : k;
        uint8_t *box = Child(frame, (l.visualBoxes >> k & 1) ? FRAME_VISUAL : FRAME_DUMMY, F("BODYCOLB%02d", n), frame);
        AsFrame(box)->m_userProps = PROPS[l.props[k]];
        if (AsFrame(box)->m_type == FRAME_DUMMY && l.dummyBoxes[k]) {
            static const float kinds[3][6] = {{0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f}, {0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f},
                                              {0.0f, 0.0f, 0.0f, 5e-5f, 0.0f, 0.0f}};
            I3D_bbox &b = *reinterpret_cast<I3D_bbox *>(box + 0x120);
            const float *x = kinds[l.dummyBoxes[k] - 1];
            b.min = S_vector(x[0], x[1], x[2]);
            b.max = S_vector(x[3], x[4], x[5]);
        }
        if (l.scaledBoxes >> k & 1)
            scale(AsFrame(box), scales[1 + k % 3]);
    }
    if (l.particle)
        Child(frame, FRAME_DUMMY, "particle", frame);
    AsFrame(Child(frame, FRAME_VISUAL, "part1", frame))->m_userProps = PROPS[l.props[4]];
    AsFrame(Child(frame, FRAME_VISUAL, "part2", frame))->m_userProps = PROPS[l.props[5]];
    for (int k = 0; k < 2; ++k)
        if (l.wings >> k & 1) {
            I3D_frame *wing = AsFrame(Child(frame, FRAME_VISUAL, k ? "left_wing" : "right_wing", frame));
            wing->m_bound.center = S_vector(k ? -3.0f : 3.0f, 0.5f, 0.25f);
            wing->m_bound.radius = 1.5f;
            wing->m_frameFlags |= FRMFLAGS_BOUND_VALID;
        }
    if (l.data) {
        S_FrameData *data = reinterpret_cast<S_FrameData *>(Block(0x20));
        if (l.script) {
            uint8_t *script = Block(0x40);
            Name(script, F("script%d", i));
            data->script = reinterpret_cast<C_Script *>(script);
        }
        AsFrame(frame)->m_data = data;
    }
    return frame;
}
int g_anShow;
void RunAnCase(const S_AnCase &c)
{
    g_caseStart = GetTickCount();
    ++g_anCases;
    g_holdFrees = true;
    g_current = F("case %d", g_anCases);
    const uint32_t worldSeed = U32(), fakeBase = U32(), randSeed = U32();
    g_actorCount = int(c.actors.size());
    g_sweepEvery = c.sweepEvery;
    g_noAnimationEvery = c.noAnimationEvery;
    S_Result r;
    for (int side = 1; side >= 0; --side) {
        g_side = side;
        FreeWorld(side);
        g_bits[side].clear();
        g_modelAnim[side].clear();
        g_animEnd[side].clear();
        g_modelTime[side].clear();
        g_callback[side].clear();
        g_primitives[side].clear();
        g_started[side].assign(MAX_ACTORS, false);
        BuildWorld(side, worldSeed);
        Name(side ? reinterpret_cast<void *>(O_AN_NOTE) : reinterpret_cast<void *>(&C_AnimationActor::NoteProc), "NoteProc");
        Name(side ? reinterpret_cast<void *>(0x005b45b0) : reinterpret_cast<void *>(&C_AnimationActor::ArmourProc), "ArmourProc");
        uint8_t *sector = *reinterpret_cast<uint8_t **>(W().scene + 0x1F8);
        BuildVictims();
        Child(sector, FRAME_DUMMY, "colframe", nullptr);
        for (int i = 0; i < g_actorCount; ++i)
            g_actorFrame[side][i] = BuildActorFrame(i, c.actors[size_t(i)], sector);
        SetRole(c.role);
        g_fakeBase = fakeBase;
        g_fakeCount = 0;
        g_nextHandle = 1;
        std::srand(randSeed);
        g_log[side].clear();
        std::vector<std::string> &out = side ? r.orig : r.port;
        g_case = SIDE_NAMES[side];
        for (int i = 0; i < g_actorCount; ++i) {
            uint8_t *b;
            if (side) {
                b = Block(0xF0 + 16);
                OriginalAt<T_Void>(O_AN_CTOR)(b);
                Mut<uint8_t *>(b, 0x20) = g_actorFrame[1][i];
            } else {
                b = Block(sizeof(C_AnimationActor) + 16);
                new (b) C_AnimationActor();
                reinterpret_cast<C_AnimationActor *>(b)->m_frame = AsFrame(g_actorFrame[0][i]);
            }
            g_actor[side][i] = b;
            Name(b, F("actor %d", i));
        }
        for (const std::string &s : g_log[side])
            out.push_back("call " + s);
        g_log[side].clear();
        for (const std::string &s : ActorsState())
            out.push_back(s);
        static const int trace = std::getenv("HD2_AN_TRACE") ? std::atoi(std::getenv("HD2_AN_TRACE")) : -1;
        for (size_t i = 0; i < c.ops.size(); ++i) {
            ++g_opCounts[c.ops[i].kind];
            if (trace == g_anCases)
                std::printf("trace %s op %d kind %s a %d b %d c %d d %d\n", SIDE_NAMES[side], int(i), OP_KIND_NAMES[c.ops[i].kind],
                            c.ops[i].a, c.ops[i].b, c.ops[i].c, c.ops[i].d);
            out.push_back(RunAnOp(c.ops[i], int(i)));
            for (const std::string &s : g_log[side])
                out.push_back("  call " + s);
            g_log[side].clear();
            for (const std::string &s : ActorsState())
                out.push_back("  " + s);
        }
        // The end: stopped (the client's side: the wings let go) and destroyed.
        for (int i = 0; i < g_actorCount; ++i) {
            uint8_t *b = g_actor[side][i];
            if (side) {
                OriginalAt<T_AnInt>(O_AN_STOP_MISSION)(b, 0);
                OriginalAt<T_Void>(O_AN_DTOR)(b);
            } else {
                PortActor(i)->StopMission(false);
                PortActor(i)->~C_AnimationActor();
            }
        }
        if (side) {
            void *made = OriginalAt<void *(TC *)(void *)>(O_AN_CREATE)(OriginalAt<void *>(O_AN_CREATOR));
            Name(made, "created actor");
            out.push_back(F("created armour %d sound %d", At<int>(made, 0xD8), At<int>(made, 0xA8)));
            OriginalAt<void(TC *)(void *, void *)>(O_AN_DESTROY)(OriginalAt<void *>(O_AN_CREATOR), made);
            for (int k = 0; k < 8; ++k) {
                const uint8_t *e = OriginalAt<const uint8_t *>(O_AN_PROPERTIES + 0x24 * k);
                const int kind = At<uint16_t>(e, 0);
                auto value = [&](int at) {
                    return kind == 4 ? float(At<int>(e, at)) : kind == 5 ? At<float>(e, at) : 0.0f;
                };
                out.push_back(F("property %d %d %s %s %s %s", kind, At<uint16_t>(e, 2), At<const char *>(e, 4),
                                Fl(value(0x10)).c_str(), Fl(value(0x14)).c_str(), Fl(value(0x18)).c_str()));
            }
        } else {
            C_ActorCreator *creator = g_actorCreators[ACTOR_ANIMATION];
            C_Actor *made = creator->Create();
            Name(made, "created actor");
            out.push_back(F("created armour %d sound %d", static_cast<C_AnimationActor *>(made)->m_armour,
                            static_cast<C_AnimationActor *>(made)->m_explosionSound));
            creator->Destroy(made);
            for (const S_AnimationActorProperty &e : g_animationActorProperties)
                out.push_back(F("property %d %d %s %s %s %s", e.kind, e.chunk, e.name, Fl(e.min).c_str(), Fl(e.max).c_str(),
                                Fl(e.initial).c_str()));
        }
        ClearModelCache();
        g_case = "";
        for (const std::string &s : g_log[side])
            out.push_back("call " + s);
        for (int i = 0; i < MAX_ACTORS; ++i)
            g_actor[side][i] = nullptr;
    }
    static const int only = std::getenv("HD2_AN_ONLY") ? std::atoi(std::getenv("HD2_AN_ONLY")) : 0;
    if (g_anShow && (!only || only == g_anCases)) {
        std::printf("%s\n", g_current.c_str());
        for (const std::string &s : r.port)
            std::printf("  %s\n", s.c_str());
        if (g_anShow == 2)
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

void PatchPort(void *at, const void *to)
{
    DWORD old;
    VirtualProtect(at, 5, PAGE_EXECUTE_READWRITE, &old);
    uint8_t *p = static_cast<uint8_t *>(at);
    const int32_t rel = static_cast<int32_t>(reinterpret_cast<uintptr_t>(to) - (reinterpret_cast<uintptr_t>(p) + 5));
    p[0] = 0xE9;
    std::memcpy(p + 1, &rel, 4);
    VirtualProtect(at, 5, old, &old);
    FlushInstructionCache(GetCurrentProcess(), at, 5);
}

using T_AddDir = void(TC *)(void *, const char *);
void SetUpActors()
{
    SetUpCmd();
    SetUpActorAnswers();
    SetUpVictimVtable();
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
        {0x006e5380, reinterpret_cast<const void *>(&O_TextsGet)},
        {0x0041d920, reinterpret_cast<const void *>(&B_OnDeath)},
    };
    for (const auto &x : redirects)
        RedirectOriginal(x.at, x.to);
    {
        auto onDeath = &C_Script::OnDeath;
        void *at;
        std::memcpy(&at, &onDeath, sizeof at);
        PatchPort(at, reinterpret_cast<const void *>(&B_OnDeath));
    }
    // The original's CRT's float conversions (NoteProc's sscanf %f).
    OriginalAt<void(__cdecl *)()>(0x007e599c)();
    OriginalAt<void(__cdecl *)()>(O_AN_PROPERTIES_INIT)();
    // The material table: absorptions about the limits (505, 1500); the penetration costs others.
    static const uint32_t costs[16] = {0, 100, 505, 506, 1500, 1501, 3000, 50, 0, 600, 2000, 20, 505, 1501, 0, 0};
    for (int k = 0; k < 16; ++k) {
        g_materialTable[k].absorption = costs[k];
        g_materialTable[k].penetrationCost = costs[15 - k];
    }
    g_materials = g_materialTable;
    *OriginalAt<S_MaterialDef **>(O_MATERIALS) = g_materialTable;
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
    std::puts("an_diff: main");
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
        std::printf("an_diff: no original executable (HD2_ORIGINAL_EXE): nothing to compare with\n");
        return 1;
    }
    _controlfp(0x00020000u, 0x00030000u);                       // _PC_24, _MCW_PC: the game's precision
    if (const char *s = std::getenv("HD2_AN_SEED"))
        g_seed = uint32_t(std::strtoul(s, nullptr, 10)) | 1;
    if (const char *s = std::getenv("HD2_AN_SHOW"))
        g_anShow = std::atoi(s) ? std::atoi(s) : 1;
    int cases = std::getenv("HD2_AN_QUICK") ? 300 : 1500;
    if (const char *s = std::getenv("HD2_AN_CASES"))
        cases = std::atoi(s);
    new (&reinterpret_cast<C_game *>(g_portGameBuf)->m_missionName) C_str();
    SetUp();
    SetUpActors();
    SetMission("AFRICA1");
    CreateThread(nullptr, 0, Watchdog, nullptr, 0, nullptr);
    for (int n = 0; n < cases; ++n)
        RunAnCase(RandomAnCase());
    std::string ops;
    for (int i = 0; i < OP_KINDS; ++i)
        ops += F("%s%s %d", i ? ", " : "", OP_KIND_NAMES[i], g_opCounts[i]);
    std::printf("an_diff: %d cases (%s), %d calls logged, %d skipped (overruns), %d checks, %d failures\n", g_anCases,
                ops.c_str(), g_calls[0], g_overruns, checks, failures);
    return failures != 0;
}
