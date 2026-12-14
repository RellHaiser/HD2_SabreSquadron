// Item actor part 1: the items lying in the world (game/item_actor.cpp, the original's 0x005b6710..0x005b7fd9) against
// the original executable's. cmd_diff.cpp's world, fakes and call logger are included (CMD_DIFF_NO_MAIN); the actors'
// calls go through it_calls.s / it_calls.inc (gen_cmd_calls.py it). The rigid body is logged on both sides (its own test
// is rb_diff.cpp): its constructor gives the original's body a vtable of the logger's (the original calls it through
// its vtable, the port directly); its saved game writes a word of the test's and its load reads it back. The items and
// their definitions are the test's objects (each side's vtable: the weight, the size, the behaviour answered by the
// test); the network messages' readers answer the test's values; the LS3DF math is LS3DF.dll's.
//
// Each case builds the same world on each side (cmd_diff's) and one or two actors: an item's model frame under the
// primary sector (turned, now and then scaled), its item (weights, sizes, behaviours: pick-ups, mission explosives,
// others; categories with and without a hit sound; or none), target frames to teleport onto (one under a turned
// parent), the respawning items' list (the item's placement in it or not). The actors are made on each side (the
// original's by its constructor 0x005b67d0 in a block of 0x6C0, the port's by its own) and run the game's start
// (SetFrame, StartMission, SetupItem with a velocity) then a random sequence of operations in the case's role (with
// co-operative games): SetFrame again, the mission's start and stop, SetupItem again, updates and ticks (the life's end,
// the fade-out, the respawn), hits (bullets and others, before and after 300 ms), the body's contacts and rests, the
// clients' messages (removal, placement, push, teleport, unknown kinds), TeleportTo, saves loaded back and saves of the
// test's, the respawn time set, the frame moved, the empty virtuals; at the end ReleaseItem now and then. After each
// operation the answer, every actor's state (every field set so far, its frame, its name) and every call made into the
// game and the engine are compared; the saves' bytes too. The creator makes and destroys one.
// MinGW; build_it.bat; runs it_diff.exe ("it_diff: N checks, 0 failures"). Env: HD2_IT_CASES (default 1,500;
// HD2_IT_QUICK: 300), HD2_IT_SEED, HD2_IT_SHOW (1: the port's lines; 2: both), HD2_IT_ONLY (the case shown),
// HD2_IT_TRACE (a case's operations as they start).
#define HARNESS_NAME "it_diff"
#define CMD_CALLS_INC "it_calls.inc"
#define CMD_DIFF_NO_MAIN
#include "cmd_diff.cpp"

#include <deque>
#include <functional>

#define private public
#define protected public
#include "common/chunk.h"
#include "game/actors_module.h"
#include "game/game_texts.h"
#include "game/item_actor.h"
#include "game/item_defs.h"
#include "game/items.h"
#include "game/items_module.h"
#include "game/rigid_body.h"
#include "game/sound_module.h"
#include "net/bitstream.h"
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
void __stdcall S_quat::Make(const S_vector &axis, float angle)
{
    static const auto f = Ls3dfFn<void(__stdcall *)(S_quat *, const S_vector &, float)>("?Make@S_quat@@QAGXABUS_vector@@M@Z");
    f(this, axis, angle);
}
void __stdcall S_quat::Inverse(S_vector &axis, float &angle) const
{
    static const auto f = Ls3dfFn<void(__stdcall *)(const S_quat *, S_vector &, float &)>("?Inverse@S_quat@@QBGXAAUS_vector@@AAM@Z");
    f(this, axis, angle);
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
// The actors' creators (the item actors' registers itself before main: a table of the test's).
static C_ActorCreator *g_creatorTable[ACTOR_TYPE_COUNT];
C_ActorCreator **g_actorCreators = g_creatorTable;
// The base's virtuals the actor's vtable holds but the test never reaches.
void C_Actor::Init() {}
void C_Actor::Done() {}
int C_Actor::GetSeatAmmoCount(int) { return 0; }
void C_Actor::GetBoxCorners(S_vector4 *) {}
// A position with the sender's quantisations: inline in the original's messages (GetSender(-1), then the quantised
// write or read with mask 7; the read through a 4-float temporary), its calls logged alike.
void C_NetMessage::WritePosition(const S_vector &pos)
{
    S_NetPlayer *sender = GetSender(-1);
    WriteQuantized(&pos.x, sender, 7);
}
void C_NetMessage::ReadPosition(S_vector &pos)
{
    S_NetPlayer *sender = GetSender(-1);
    float values[4] = {};
    ReadQuantized(values, sender, 7);
    pos = S_vector(values[0], values[1], values[2]);
}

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
// A frame and its children: their world matrices out of date.
void Stale(I3D_frame *x)
{
    x->m_frameFlags &= ~uint32_t(FRMFLAGS_SETPOS_CLEAR);
    for (I3D_frame *c = x->m_firstChild; c; c = c->m_nextSibling)
        Stale(c);
}
std::string V3(const float *v) { return VectorText(Ptr(v), 3); }
std::string V4(const float *v) { return VectorText(Ptr(v), 4); }
std::string Fl(float f) { return FloatText(f); }
std::string RepText(uint32_t rep) { return rep ? std::string(reinterpret_cast<const char *>(rep + 8)) : std::string(); }
std::string StrText(const C_str &s) { return s.c_str() ? std::string(s.c_str()) : std::string(); }

// ---- the actors ----
constexpr int MAX_ACTORS = 2;
uint8_t *g_actor[2][MAX_ACTORS];
uint8_t *g_actorFrame[2][MAX_ACTORS];
uint8_t *g_actorItem[2][MAX_ACTORS];
int g_actorCount;
C_ItemActor *PortActor(int i) { return reinterpret_cast<C_ItemActor *>(g_actor[0][i]); }
constexpr uint32_t O_IT_CTOR = 0x005b67d0, O_IT_DTOR = 0x005b6880, O_IT_SET_FRAME = 0x005b68d0, O_IT_START = 0x005b6900,
                   O_IT_STOP_MISSION = 0x005b6920, O_IT_RELEASE = 0x005b6980, O_IT_SETUP = 0x005b69b0,
                   O_IT_SAVE = 0x005b6b80, O_IT_LOAD = 0x005b6e20, O_IT_MESSAGE = 0x005b7110, O_IT_TICK = 0x005b7320,
                   O_IT_UPDATE = 0x005b7480, O_IT_HIT = 0x005b74d0, O_IT_CONTACT = 0x005b7630, O_IT_TELEPORT = 0x005b7920,
                   O_IT_MATERIAL = 0x005b74c0, O_IT_UNKNOWN20 = 0x005b7300, O_IT_WRITE_STATE = 0x005b70f0,
                   O_IT_READ_STATE = 0x005b7100, O_IT_WRITE_PROPS = 0x005b6830, O_IT_READ_PROPS = 0x005b6840,
                   O_IT_COPY = 0x005b6850, O_IT_RESTART = 0x005b6b70;
constexpr uint32_t O_IT_CREATOR = 0x008ac59c, O_IT_CREATE = 0x005b6740, O_IT_DESTROY = 0x005b67b0, O_IT_NAME = 0x005b67a0;
// The respawning items' list (the original's: data +0x5C, count +0x64 of g_temporaryActors 0x0089b5d0).
constexpr uint32_t O_RESPAWN_DATA = 0x0089b62c, O_RESPAWN_COUNT = 0x0089b634;
using T_ItVoid = void(TC *)(void *);
using T_ItInt = void(TC *)(void *, int);
using T_ItPtr = void(TC *)(void *, void *);
using T_ItChunk = bool(TC *)(void *, C_chunk *);

// The messages' words, quantized vectors, directions, axes and angles, strings (each side's in turn).
std::deque<uint32_t> g_bits[2];
std::deque<S_vector4> g_quantized[2];
std::deque<S_vector> g_dirs[2];
std::deque<S_vector4> g_axes[2];
std::deque<std::string> g_strings[2];
// The case's answers: co-operative game, RandFloat's values.
bool g_coop;
std::deque<float> g_rand[2];
// The rigid body's vtable on the original's side (the logger's slots); the bodies' saved words.
void **g_bodyVtable;
int g_bodySaves;
// The items: their weights, sizes, behaviours (by the item's or the definition's block).
struct S_ItemSpec {
    float weight = 1.0f;
    int size = 1;
    int behaviour = ITEM_BEHAVIOUR_RIFLE;
    int textId = 0x1C00;
    int category = 5;
};
std::map<uint32_t, S_ItemSpec> g_itemSpec[2];

template <class T> T Pop(std::deque<T> &q, const T &none)
{
    if (q.empty())
        return none;
    const T v = q.front();
    q.pop_front();
    return v;
}

void SetUpItemAnswers()
{
    // The rigid body: its calls logged; the original's vtable the logger's; its save a word of the test's.
    g_answers["C_RigidBody::C_RigidBody"] = [](const std::vector<uint32_t> &a) {
        if (g_side)
            *reinterpret_cast<void ***>(a[0]) = g_bodyVtable;
        return 0u;
    };
    g_answers["C_RigidBody::SaveGame"] = [](const std::vector<uint32_t> &a) {
        C_chunk *chunk = reinterpret_cast<C_chunk *>(a[1]);
        const int word = 0x5000 + g_bodySaves++;
        chunk->Write(&word, 4);
        return 1u;
    };
    g_answers["C_RigidBody::LoadGame"] = [](const std::vector<uint32_t> &a) {
        C_chunk *chunk = reinterpret_cast<C_chunk *>(a[1]);
        int word = -1;
        if (chunk->RemainingSize() >= 4)
            chunk->Read(&word, 4);
        g_log[g_side].push_back(F("  body loads %x", word));
        return 1u;
    };
    // (Logged here, not by the logger: the parameters' fields, the callback by name.)
    g_extraQuiet.insert("C_RigidBody::Setup");
    g_answers["C_RigidBody::Setup"] = [](const std::vector<uint32_t> &a) {
        const S_RigidBodyParams &q = *reinterpret_cast<const S_RigidBodyParams *>(a[1]);
        // (Not the vectors' w: stack words in the original's.)
        g_log[g_side].push_back(F("C_RigidBody::Setup(%s, ", NameOf(a[0]).c_str()) + V3(&q.unknown00.x) + " " +
                                V3(&q.unknown10.x) + " " + V3(&q.velocity.x) + " " + Fl(q.weight) + " " + Fl(q.friction) +
                                F(" %s %s %d %d)", NameOf(Ptr(reinterpret_cast<const void *>(q.callback))).c_str(),
                                  NameOf(Ptr(q.context)).c_str(), int(q.moveCollision), int(q.unknown41)));
        return 0u;
    };
    // The items: the test's answers.
    auto spec = [](uint32_t p) -> const S_ItemSpec & {
        static const S_ItemSpec none;
        const auto it = g_itemSpec[g_side].find(p);
        return it != g_itemSpec[g_side].end() ? it->second : none;
    };
    g_answers["C_Item::GetWeight"] = [spec](const std::vector<uint32_t> &a) {
        const float w = spec(a[0]).weight;
        uint32_t bits;
        std::memcpy(&bits, &w, 4);
        return bits;
    };
    g_answers["C_Item::GetSize"] = [spec](const std::vector<uint32_t> &a) { return uint32_t(spec(a[0]).size); };
    g_answers["C_ItemDef::GetBehaviour"] = [spec](const std::vector<uint32_t> &a) { return uint32_t(spec(a[0]).behaviour); };
    g_answers["C_Item::GetFrame"] = [](const std::vector<uint32_t> &a) {
        for (int i = 0; i < g_actorCount; ++i)
            if (Ptr(g_actorItem[g_side][i]) == a[0])
                return Ptr(g_actorFrame[g_side][i]);
        return 0u;
    };
    g_answers["C_GameProfile::IsCooperativeGame"] = [](const std::vector<uint32_t> &) { return uint32_t(g_coop); };
    g_answers["RandFloat"] = [](const std::vector<uint32_t> &) {
        const float r = Pop(g_rand[g_side], 0.5f);
        uint32_t bits;
        std::memcpy(&bits, &r, 4);
        return bits;
    };
    // The scene: the primary sector for any place.
    g_answers["I3D_scene::GetSector"] = [](const std::vector<uint32_t> &) {
        return *reinterpret_cast<uint32_t *>(W().scene + 0x1F8);
    };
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
    // The messages: the world's bit stream; the readers' values in turn.
    g_answers["CreateTempActorMessage"] = [](const std::vector<uint32_t> &) { return Ptr(W().bitstream); };
    g_answers["C_BitStream::ReadBits"] = [](const std::vector<uint32_t> &) { return Pop(g_bits[g_side], 0u); };
    g_answers["C_NetMessage::WriteQuantized"] = [](const std::vector<uint32_t> &a) {
        g_log[g_side].push_back("  quantized " + VectorText(a[1], 3));
        return 1u;
    };
    g_answers["C_NetMessage::ReadQuantized"] = [](const std::vector<uint32_t> &a) {
        const S_vector4 v = Pop(g_quantized[g_side], S_vector4{0.0f, 0.0f, 0.0f, 0.0f});
        std::memcpy(reinterpret_cast<void *>(a[1]), &v, 16);
        return 0u;
    };
    g_answers["C_NetMessage::ReadDirection3D"] = [](const std::vector<uint32_t> &a) {
        *reinterpret_cast<S_vector *>(a[1]) = Pop(g_dirs[g_side], S_vector(0.0f, 0.0f, 1.0f));
        return 0u;
    };
    g_answers["C_NetMessage::ReadAxisAngle"] = [](const std::vector<uint32_t> &a) {
        const S_vector4 v = Pop(g_axes[g_side], S_vector4{0.0f, 1.0f, 0.0f, 0.0f});
        *reinterpret_cast<S_vector *>(a[1]) = S_vector(v.x, v.y, v.z);
        *reinterpret_cast<float *>(a[2]) = v.w;
        return 0u;
    };
    // (Logged here: the text read, not the buffer's leftovers before it.)
    g_extraQuiet.insert("C_BitStream::ReadString");
    g_answers["C_BitStream::ReadString"] = [](const std::vector<uint32_t> &a) {
        const std::string s = Pop(g_strings[g_side], std::string());
        char *out = reinterpret_cast<char *>(a[1]);
        std::strncpy(out, s.c_str(), size_t(a[2]));
        out[a[2]] = '\0';
        g_log[g_side].push_back(F("C_BitStream::ReadString(%s, %d) \"%s\"", NameOf(a[0]).c_str(), int(a[2]), out));
        return 0u;
    };
    // A sound: logged here (posW too: the item's frame's world w).
    g_extraQuiet.insert("C_SoundModule::Play");
    g_answers["C_SoundModule::Play"] = [](const std::vector<uint32_t> &a) {
        const S_SoundRequest &q = *reinterpret_cast<const S_SoundRequest *>(a[1]);
        g_log[g_side].push_back("C_SoundModule::Play(" + VectorText(Ptr(&q.pos.x), 4) + F(" %08x %s %s %d %d ", q.flags, NameOf(Ptr(q.attachTo)).c_str(),
                                                                         NameOf(Ptr(q.source)).c_str(), q.chapter, q.group) +
                                (q.fileName ? q.fileName : "(none)") + " " + FloatText(q.nearRange) + " " + FloatText(q.farRange) +
                                F(" %d ", q.channel) + FloatText(q.nearScale) + " " + FloatText(q.farScale) + " " + FloatText(q.volume) + ")");
        return 0u;
    };
}

std::vector<S_ItemPlacement> g_placements[2];
// A frame's slot 0x18 (SetPosRot, i3d.h calls it by its offset: not among the logged slots), logged, as the inline
// SetPos and SetRot (cr_diff.cpp's).
void __stdcall FakeSetPosRot(I3D_frame *f, const S_vector &pos, const S_quat &rot)
{
    g_log[g_side].push_back("I3D_frame::SetPosRot(" + NameOf(Ptr(f)) + ", " + V3(&pos.x) + ", " +
                            VectorText(Ptr(&rot), 4) + ")");
    f->SetPosInline(pos);
    f->SetRot(rot);
}

// ---- the compared state ----
std::string FrameText(const I3D_frame *f)
{
    if (!f)
        return "none";
    return F("%s flags %08x refs %d at ", NameOf(Ptr(f)).c_str(), f->m_frameFlags, f->m_refCount) +
           VectorText(Ptr(&f->m_localMatrix.m[3][0]), 3) + " rot " + VectorText(Ptr(&f->m_rot), 4) + " scale " +
           V3(&f->m_scale.x) + " parent " + NameOf(Ptr(f->m_parent));
}
// Which fields each actor has had set (the original's constructor leaves the counters and the flag unset).
struct S_Set {
    bool life = false, sound = false, fading = false, respawn = false, age = false;
    bool item = false;                                  // (an item now: Hit reads it unchecked, on both sides)
};
S_Set g_set[MAX_ACTORS];
std::vector<std::string> ActorState(int i)
{
    std::vector<std::string> out;
    const uint8_t *b = g_actor[g_side][i];
    const C_ItemActor *p = PortActor(i);
    const bool o = g_side != 0;
    const S_Set &s = g_set[i];
#define FIELD(T, member, off) (o ? At<T>(b, off) : T(p->member))
    auto masked = [](bool set, int v) { return set ? F("%d", v) : std::string("(unset)"); };
    out.push_back(F("actor%d item %s frame %s life %s sound %s fading %s respawn %s age %s name ", i,
                    NameOf(o ? At<uint32_t>(b, 0x90) : Ptr(p->m_item)).c_str(),
                    NameOf(o ? At<uint32_t>(b, 0x20) : Ptr(p->m_frame)).c_str(),
                    masked(s.life, FIELD(int, m_lifeTime, 0x6A0)).c_str(), masked(s.sound, FIELD(int, m_soundTimer, 0x6A4)).c_str(),
                    masked(s.fading, int(FIELD(uint8_t, m_fading, 0x6A8))).c_str(),
                    masked(s.respawn, FIELD(int, m_respawnTimer, 0x6AC)).c_str(), masked(s.age, FIELD(int, m_age, 0x6B0)).c_str()) +
                  (o ? RepText(At<uint32_t>(b, 0x80)) : StrText(p->m_name)));
    out.push_back(F("actor%d position ", i) + VectorText(o ? Ptr(b + 0x30) : Ptr(&p->m_position), 4) + " direction " +
                  VectorText(o ? Ptr(b + 0x40) : Ptr(&p->m_direction), 4));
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
    return out;
}

// ---- one case ----
std::string Hex(const std::string &bytes)
{
    std::string hex;
    for (unsigned char ch : bytes)
        hex += F("%02x", ch);
    return hex;
}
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
enum { OP_SET_FRAME, OP_START, OP_STOP_MISSION, OP_SETUP, OP_UPDATE, OP_TICK, OP_HIT, OP_CONTACT, OP_MESSAGE, OP_TELEPORT,
       OP_SAVE_LOAD, OP_RESPAWN_TIME, OP_MOVE, OP_EMPTY, OP_KINDS };
const char *const OP_KIND_NAMES[] = {"SetFrame", "Start", "StopMission", "SetupItem", "Update", "Tick", "Hit", "Contact",
                                     "Message", "Teleport", "SaveLoad", "RespawnTime", "Move", "Empty"};
struct S_ItOp {
    int kind = 0;
    int actor = 0;
    int a = 0, b = 0, c = 0, d = 0;
};
struct S_ItActor {
    float x = 0.0f, y = 0.0f, z = 0.0f, heading = 0.0f;
    int scale = 0;                                      // (0 none; 1..3 scaled, 4..5 flat along z)
    S_ItemSpec spec;
    bool respawnEntry = false;                          // the item's placement in the respawning items' list
    int velocity = 0;                                   // (VELOCITIES)
    bool release = false;                               // ReleaseItem at the end
};
const S_vector VELOCITIES[] = {S_vector(0.0f, 0.0f, 0.0f), S_vector(1.5f, 2.0f, -0.5f), S_vector(0.0f, -9.0f, 0.0f),
                               S_vector(3.0f, 0.0f, 4.0f)};
struct S_ItCase {
    std::vector<S_ItActor> actors;
    std::vector<S_ItOp> ops;
    uint32_t role = GAME_ROLE_LOCAL;
    bool coop = false;
    std::vector<float> rand;
};
int g_itCases, g_opCounts[OP_KINDS];
const int FRAME_TIMES[] = {0, 16, 100, 350, 1000, 2000, 3000, 5001, 1, 250, 499, 10000, 15000, 29000, 31000, 40000,
                          300, 1950, 1999};
constexpr int N_FRAME_TIMES = int(sizeof FRAME_TIMES / sizeof FRAME_TIMES[0]);
S_ItCase RandomItCase()
{
    S_ItCase c;
    const int actors = P(0.75) ? 1 : 2;
    static const int behaviours[] = {ITEM_BEHAVIOUR_RIFLE, ITEM_BEHAVIOUR_RESPAWNING, ITEM_BEHAVIOUR_MISSION_EXPLOSIVE,
                                     ITEM_BEHAVIOUR_MINE, ITEM_BEHAVIOUR_THROWN, ITEM_BEHAVIOUR_MELEE};
    static const float weights[] = {1.0f, 0.25f, 4.5f, 12.0f, 0.0f};
    static const int sizes[] = {0, 1, 2, 3, -1};
    static const int categories[] = {5, 6, 0, -1, 12, 1};
    for (int i = 0; i < actors; ++i) {
        S_ItActor l;
        l.x = float(I(-20, 20)) * 0.5f;
        l.y = float(I(-4, 4)) * 0.5f;
        l.z = float(I(-20, 20)) * 0.5f;
        l.heading = float(I(0, 628)) * 0.01f;
        l.scale = P(0.2) ? I(1, 5) : 0;
        l.spec.weight = weights[I(0, 4)];
        l.spec.size = sizes[I(0, 4)];
        l.spec.behaviour = behaviours[P(0.5) ? 0 : I(1, 5)];
        l.spec.textId = 0x1C00 + I(0, 20);
        l.spec.category = categories[I(0, 5)];
        l.respawnEntry = P(0.5);
        l.velocity = I(0, 3);
        l.release = P(0.1);
        c.actors.push_back(l);
    }
    static const uint32_t roles[] = {GAME_ROLE_LOCAL, GAME_ROLE_SERVER, GAME_ROLE_CLIENT, GAME_ROLE_SERVER | GAME_ROLE_CLIENT};
    c.role = roles[I(0, 3)];
    c.coop = P(0.25);
    static const float rands[] = {0.0f, 0.5f, 0.999f, 0.25f, 1.0f};
    for (int k = 0; k < 4; ++k)
        c.rand.push_back(rands[I(0, 4)]);
    const int count = P(0.1) ? I(40, 120) : I(4, 40);
    for (int i = 0; i < count; ++i) {
        S_ItOp op;
        const int r = I(0, 99);
        op.kind = r < 2 ? OP_SET_FRAME : r < 5 ? OP_START : r < 7 ? OP_STOP_MISSION : r < 10 ? OP_SETUP : r < 25 ? OP_UPDATE
                : r < 45 ? OP_TICK : r < 57 ? OP_HIT : r < 65 ? OP_CONTACT : r < 75 ? OP_MESSAGE : r < 79 ? OP_TELEPORT
                : r < 87 ? OP_SAVE_LOAD : r < 90 ? OP_RESPAWN_TIME : r < 95 ? OP_MOVE : OP_EMPTY;
        op.actor = I(0, actors - 1);
        op.a = I(0, 1000);
        op.b = I(0, 1000);
        op.c = I(0, 1000);
        op.d = I(0, 1000);
        c.ops.push_back(op);
    }
    return c;
}

// The test's saves: the state's chunk (its fields from the op's), the body's, an unknown chunk (entered and not left:
// its contents read as the item's), none at all.
std::string CraftedSave(const S_ItOp &op)
{
    S_Writer w;
    w.Begin(0x2000);
    const int kind = op.a % 5;
    auto state = [&]() {
        w.Begin(1);
        // (One below, at or one above a frame time: a life left of exactly 0, 1 or 2 after it.)
        const int life = FRAME_TIMES[op.b % N_FRAME_TIMES] + (op.b / N_FRAME_TIMES) % 3 - 1;
        w.Raw(&life, 4);
        const int fading = op.c % 3;
        w.Raw(&fading, 4);
        const float pos[3] = {float(op.d % 9) - 4.0f, 0.5f, float(op.c % 7) * 0.5f};
        w.Raw(pos, 12);
        static const float rots[][4] = {{1.0f, 0.0f, 0.0f, 0.0f}, {0.0f, 0.0f, 1.0f, 0.0f}, {0.6f, 0.0f, 0.8f, 0.0f},
                                        {2.0f, 0.0f, 0.0f, 0.0f}, {0.5f, 0.5f, 0.5f, 0.5f}, {1.0f, 1.0f, 0.0f, 0.0f}};
        w.Raw(rots[op.d % 6], 16);
        w.End();
    };
    auto body = [&]() {
        w.Begin(3);
        const int word = 0x7000 + op.b % 100;
        w.Raw(&word, 4);
        w.End();
    };
    switch (kind) {
    case 0: state(); break;
    case 1: body(); break;
    case 2: body(); state(); break;
    case 3:
        w.Begin(uint16_t(5 + op.b % 3));
        state();
        w.End();
        break;
    default: break;
    }
    w.End();
    return w.out;
}

std::vector<bool> g_started[2];
std::string RunItOp(const S_ItOp &op, int index)
{
    const bool o = g_side != 0;
    const int li = op.actor < g_actorCount ? op.actor : 0;
    uint8_t *b = g_actor[g_side][li];
    C_ItemActor *p = PortActor(li);
    S_Set &set = g_set[li];
    switch (op.kind) {
    case OP_SET_FRAME: {
        // The actor's own frame again.
        uint8_t *frame = g_actorFrame[g_side][li];
        const bool r = o ? OriginalAt<bool(TC *)(void *, void *)>(O_IT_SET_FRAME)(b, frame) : p->SetFrame(AsFrame(frame));
        set.item = false;                               // (it lets the item go)
        return F("SetFrame %d -> %d", li, int(r));
    }
    case OP_START: {
        const bool server = op.c & 1;
        if (o)
            OriginalAt<T_ItInt>(O_IT_START)(b, server);
        else
            p->StartMission(server);
        set.fading = true;
        return F("StartMission %d %d", li, int(server));
    }
    case OP_STOP_MISSION: {
        // (Not the end: the frame and the item go, so the case's last.)
        return F("StopMission %d (later)", li);
    }
    case OP_SETUP: {
        uint8_t *item = op.a % 9 == 0 ? nullptr : g_actorItem[g_side][li];
        const S_vector &v = VELOCITIES[op.b % 4];
        if (o)
            OriginalAt<void(TC *)(void *, void *, const S_vector *)>(O_IT_SETUP)(b, item, &v);
        else
            p->SetupItem(reinterpret_cast<C_Item *>(item), v);
        if (item)
            set.life = set.sound = set.respawn = set.age = true;
        set.item = item != nullptr;
        return F("SetupItem %d %s", li, NameOf(Ptr(item)).c_str());
    }
    case OP_UPDATE:
    case OP_TICK: {
        const int t = FRAME_TIMES[op.a % N_FRAME_TIMES];
        const bool tick = op.kind == OP_TICK;
        if (o)
            OriginalAt<T_ItInt>(tick ? O_IT_TICK : O_IT_UPDATE)(b, t);
        else if (tick)
            p->Tick(t);
        else
            p->Update(t);
        return F("%s %d %d", tick ? "Tick" : "Update", li, t);
    }
    case OP_HIT: {
        // (Not without an item: both sides read its definition through null once 300 ms have passed.)
        if (!set.item)
            return F("Hit %d (no item)", li);
        static const float amounts[] = {0.0f, 10.0f, 50.0f, 99.5f, 1.0f, -20.0f, 1e4f};
        static const S_vector dirs[] = {S_vector(0.0f, 0.0f, 1.0f), S_vector(0.6f, 0.0f, 0.8f), S_vector(3.0f, -4.0f, 0.0f),
                                        S_vector(0.0f, 0.0f, 0.0f), S_vector(1e-5f, 0.0f, 0.0f), S_vector(-2.0f, 1.0f, 2.0f)};
        const float amount = amounts[op.a % 7];
        const S_vector pos(float(op.b % 5) - 2.0f, 1.0f, float(op.c % 3)), dir = dirs[op.d % 6];
        const int type = op.c % 4;
        if (o)
            OriginalAt<void(TC *)(void *, int, float, const S_vector *, const S_vector *, void *, int)>(O_IT_HIT)(
                b, type, amount, &pos, &dir, nullptr, op.d % 3);
        else
            p->Hit(E_HitType(type), amount, pos, dir, nullptr, op.d % 3);
        return F("Hit %d %d ", li, type) + Fl(amount);
    }
    case OP_CONTACT: {
        // A contact with a volume (dynamic or not, a human's types or others), or the body's rest; the context the actor
        // or none (a contact only).
        static const uint32_t flags[] = {COLLISION_FLAG_DYNAMIC, 0, COLLISION_FLAG_DYNAMIC | 0x10, 0x10};
        static const uint32_t types[] = {0x100, 0x10000, 0x200, 0, 0x10100, 0x1};
        uint8_t *volume = Block(0x60);
        Mut<uint32_t>(volume, offsetof(S_CollisionVolume, flags)) = flags[op.a % 4];
        Mut<uint32_t>(volume, offsetof(S_CollisionVolume, type)) = types[op.b % 6];
        Name(volume, "contact volume");
        uint8_t *contact = Block(0x30);
        Mut<uint8_t *>(contact, 0) = volume;
        static const int events[] = {RIGID_BODY_EVENT_CONTACT, RIGID_BODY_EVENT_REST, 2, RIGID_BODY_EVENT_CONTACT};
        const int event = events[op.c % 4];
        void *context = event == RIGID_BODY_EVENT_CONTACT && op.d % 5 == 0 ? nullptr : b;
        using T_Contact = int(__fastcall *)(int, int, void *, const void *);
        const int r = o ? OriginalAt<T_Contact>(O_IT_CONTACT)(event, 0, context, contact)
                        : C_ItemActor::OnContact(event, 0, context, reinterpret_cast<const S_RigidBodyContact *>(contact));
        return F("OnContact %d %d %s -> %d", li, event, NameOf(Ptr(context)).c_str(), r);
    }
    case OP_MESSAGE: {
        // The kinds (and three unknown), their values.
        const uint32_t kind = uint32_t(op.a % 6 == 5 ? 4 + op.b % 4 : op.a % 4);
        g_bits[g_side].clear();
        g_quantized[g_side].clear();
        g_dirs[g_side].clear();
        g_axes[g_side].clear();
        g_strings[g_side].clear();
        g_bits[g_side].push_back(kind);
        g_quantized[g_side].push_back(S_vector4{float(op.b % 9) - 4.0f, 0.25f * float(op.c % 5), float(op.d % 7) - 3.0f, 0.0f});
        static const S_vector dirs[] = {S_vector(1, 0, 0), S_vector(0, 1, 0), S_vector(0, 0, -1), S_vector(0.6f, 0, 0.8f)};
        g_dirs[g_side].push_back(dirs[op.c % 4]);
        static const S_vector4 axes[] = {{0.0f, 1.0f, 0.0f, 0.5f}, {1.0f, 0.0f, 0.0f, 3.1f}, {0.0f, 0.0f, 1.0f, 0.0f},
                                         {0.6f, 0.0f, 0.8f, -1.25f}};
        g_axes[g_side].push_back(axes[op.d % 4]);
        static const float lengths[] = {0.0f, 1.0f, 2.5f, 100.0f};
        float length = lengths[op.d % 4];
        uint32_t bits;
        std::memcpy(&bits, &length, 4);
        g_bits[g_side].push_back(bits);
        static const char *const names[] = {"target1", "target2", "missing", "", "sector"};
        g_strings[g_side].push_back(names[op.b % 5]);
        if (o)
            OriginalAt<T_ItPtr>(O_IT_MESSAGE)(b, W().bitstream);
        else
            p->OnMessage(reinterpret_cast<C_BitStream *>(W().bitstream));
        return F("OnMessage %d %u", li, kind);
    }
    case OP_TELEPORT: {
        uint8_t *target = FindByName(op.a % 3 == 0 ? "target2" : "target1");
        if (o)
            OriginalAt<T_ItPtr>(O_IT_TELEPORT)(b, target);
        else
            p->TeleportTo(AsFrame(target));
        return F("TeleportTo %d %s", li, NameOf(Ptr(target)).c_str());
    }
    case OP_RESPAWN_TIME: {
        // (Inline in the original's DropItem: the field.)
        static const int times[] = {15000, 1, 0, 300, -5};
        const int t = times[op.a % 5];
        if (o)
            Mut<int>(b, 0x6AC) = t;
        else
            p->SetRespawnTime(t);
        set.respawn = true;
        return F("SetRespawnTime %d %d", li, t);
    }
    case OP_MOVE: {
        I3D_frame *f = AsFrame(g_actorFrame[g_side][li]);
        f->m_localMatrix.m[3][0] += float(op.b % 9 - 4) * 0.125f;
        f->m_localMatrix.m[3][1] += float(op.c % 5 - 2) * 0.25f;
        Stale(f);
        return F("Move %d", li);
    }
    case OP_EMPTY: {
        // The virtuals that do nothing (or answer at once).
        const int which = op.a % 8;
        C_chunk chunk;
        switch (which) {
        case 0: {
            const int r = o ? OriginalAt<int(TC *)(void *, void *)>(O_IT_MATERIAL)(b, nullptr) : p->GetMaterialId(nullptr);
            return F("GetMaterialId %d -> %d", li, r);
        }
        case 1: {
            const bool r = o ? OriginalAt<T_ItChunk>(O_IT_WRITE_PROPS)(b, &chunk) : p->WriteProperties(chunk);
            return F("WriteProperties %d -> %d", li, int(r));
        }
        case 2: {
            const bool r = o ? OriginalAt<T_ItChunk>(O_IT_READ_PROPS)(b, &chunk) : p->ReadProperties(chunk);
            return F("ReadProperties %d -> %d", li, int(r));
        }
        case 3:
            if (o)
                OriginalAt<T_ItPtr>(O_IT_COPY)(b, g_actor[1][0]);
            else
                p->CopyFrom(PortActor(0));
            return F("CopyFrom %d", li);
        case 4:
            if (o)
                OriginalAt<T_ItInt>(O_IT_RESTART)(b, op.b & 1);
            else
                p->RestartMission(op.b & 1);
            return F("RestartMission %d", li);
        case 5:
            if (o)
                OriginalAt<T_ItPtr>(O_IT_WRITE_STATE)(b, W().bitstream);
            else
                p->WriteState(reinterpret_cast<C_BitStream *>(W().bitstream));
            return F("WriteState %d", li);
        case 6:
            if (o)
                OriginalAt<T_ItPtr>(O_IT_READ_STATE)(b, W().bitstream);
            else
                p->ReadState(reinterpret_cast<C_BitStream *>(W().bitstream));
            return F("ReadState %d", li);
        default:
            if (o)
                OriginalAt<T_ItPtr>(O_IT_UNKNOWN20)(b, W().bitstream);
            else
                p->Unknown20(reinterpret_cast<C_BitStream *>(W().bitstream));
            return F("Unknown20 %d", li);
        }
    }
    default: {
        const std::string file = F("it_save%d.sav", index);
        C_chunk save;
        save.Open(file.c_str(), true);
        save.Begin(0x2000);
        const bool rs = o ? OriginalAt<T_ItChunk>(O_IT_SAVE)(b, &save) : p->SaveGame(save);
        save.Ascend();
        save.Close();
        std::string bytes;
        FileText(file, bytes);
        // Loaded back now and then (into this one or the other), or a save of the test's.
        const int load = op.c % 4;
        const int ii = (li + (op.d & 1)) % g_actorCount;
        uint8_t *into = g_actor[g_side][ii];
        const std::string loaded = load == 3 ? CraftedSave(op) : bytes;
        bool rl = false;
        int depth = -1;
        if (load) {
            const std::string name = F("it_load%d.sav", index);
            g_overrides[Lower(name)] = loaded;
            C_chunk chunk;
            chunk.Open(name.c_str(), false);
            uint16_t id;
            chunk.Descend(id);
            rl = o ? OriginalAt<T_ItChunk>(O_IT_LOAD)(into, &chunk) : reinterpret_cast<C_ItemActor *>(into)->LoadGame(chunk);
            depth = chunk.m_depth;
            chunk.Close();
            g_set[ii].respawn = true;
            if (loaded.find(std::string("\x01\x00", 2), 6) != std::string::npos)
                g_set[ii].life = g_set[ii].fading = true;
        }
        return F("SaveGame %d -> %d LoadGame %d into %d -> %d depth %d bytes ", li, int(rs), load, ii, int(rl), depth) + Hex(bytes) +
               (load == 3 ? " loaded " + Hex(loaded) : std::string());
    }
    }
}

volatile DWORD g_caseStart;
DWORD WINAPI Watchdog(void *)
{
    for (;;) {
        Sleep(1000);
        const DWORD start = g_caseStart;
        if (start && GetTickCount() - start > 60000) {
            std::printf("it_diff: HANG in %s (%s)\n", g_current.c_str(), g_case);
            std::fflush(stdout);
            ExitProcess(4);
        }
    }
}
// An item's model frame under the sector.
uint8_t *BuildActorFrame(int i, const S_ItActor &l, uint8_t *sector)
{
    uint8_t *frame = Child(sector, FRAME_MODEL, F("item%d model", i), nullptr);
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
    static const float scales[6][3] = {{1.0f, 1.0f, 1.0f}, {1.25f, 1.0f, 1.0f}, {1.0f, 0.8f, 1.0f}, {2.0f, 2.0f, 2.0f},
                                       {1.0f, 1.0f, 1e-5f}, {1.0f, 1.0f, 0.0f}};
    if (l.scale) {
        const float *sc = scales[l.scale];
        for (int k = 0; k < 3; ++k) {
            m.m[0][k] *= sc[0];
            m.m[1][k] *= sc[1];
            m.m[2][k] *= sc[2];
        }
        AsFrame(frame)->m_scale = S_vector(sc[0], sc[1], sc[2]);
        AsFrame(frame)->m_frameFlags &= ~uint32_t(FRMFLAGS_ROT_DIRTY);
    }
    return frame;
}
// An item and its definition: each side's vtable (the test's answers), the fields both read inline.
std::map<std::string, void **> g_itemVtables[2];
uint8_t *BuildItem(int i, const S_ItActor &l)
{
    auto vtable = [](const char *cls) {
        auto &cache = g_itemVtables[g_side];
        if (!cache.count(cls))
            cache[cls] = GameVtable(cls, VirtualSlots((std::string(cls) + "::").c_str(), g_side != 0));
        return cache[cls];
    };
    uint8_t *def = Block(0x100);
    *reinterpret_cast<void ***>(def) = vtable("C_ItemDef");
    Mut<int>(def, 0x14) = l.spec.textId;
    Mut<int>(def, 0x38) = l.spec.category;
    Name(def, F("def %d", i));
    uint8_t *item = Block(0x40);
    *reinterpret_cast<void ***>(item) = vtable("C_Item");
    Mut<uint8_t *>(item, 0x04) = def;
    Name(item, F("item %d", i));
    g_itemSpec[g_side][Ptr(item)] = l.spec;
    g_itemSpec[g_side][Ptr(def)] = l.spec;
    return item;
}
// The respawning items' list (each side's): the items' placements, some of them.
void SetRespawnList(const S_ItCase &c)
{
    std::vector<S_ItemPlacement> &list = g_placements[g_side];
    list.clear();
    S_ItemPlacement other = {};
    other.item = nullptr;
    other.rot = S_quat(1.0f, 0.0f, 0.0f, 0.0f);
    list.push_back(other);
    for (int i = 0; i < g_actorCount; ++i)
        if (c.actors[size_t(i)].respawnEntry) {
            S_ItemPlacement e = {};
            e.item = reinterpret_cast<C_Item *>(g_actorItem[g_side][i]);
            e.pos = S_vector4{float(i) * 2.0f - 1.0f, 0.25f, 3.0f + float(i), 0.0f};
            e.rot = i ? S_quat(0.6f, 0.0f, 0.8f, 0.0f) : S_quat(1.0f, 0.0f, 0.0f, 0.0f);
            list.push_back(e);
        }
    if (g_side) {
        *OriginalAt<S_ItemPlacement **>(O_RESPAWN_DATA) = list.data();
        *OriginalAt<int *>(O_RESPAWN_COUNT) = int(list.size());
    } else {
        g_temporaryActors.m_respawnItems = list;
    }
}
int g_itShow;
void RunItCase(const S_ItCase &c)
{
    g_caseStart = GetTickCount();
    ++g_itCases;
    g_holdFrees = true;
    g_current = F("case %d", g_itCases);
    const uint32_t worldSeed = U32(), fakeBase = U32(), randSeed = U32();
    g_actorCount = int(c.actors.size());
    g_coop = c.coop;
    S_Result r;
    for (int side = 1; side >= 0; --side) {
        g_side = side;
        FreeWorld(side);
        g_bits[side].clear();
        g_itemSpec[side].clear();
        g_rand[side].assign(c.rand.begin(), c.rand.end());
        g_bodySaves = 0;
        for (S_Set &s : g_set)
            s = S_Set();
        BuildWorld(side, worldSeed);
        Name(side ? reinterpret_cast<void *>(O_IT_CONTACT) : reinterpret_cast<void *>(&C_ItemActor::OnContact), "OnContact");
        uint8_t *sector = *reinterpret_cast<uint8_t **>(W().scene + 0x1F8);
        uint8_t *parent = Child(sector, FRAME_DUMMY, "turned parent", nullptr);
        {
            S_matrix &m = AsFrame(parent)->m_localMatrix;
            m.Identity();
            m.m[0][0] = 0.0f;
            m.m[0][2] = -1.0f;
            m.m[2][0] = 1.0f;
            m.m[2][2] = 0.0f;
            m.m[3][0] = 5.0f;
            m.m[3][1] = 1.0f;
        }
        uint8_t *t1 = Child(sector, FRAME_DUMMY, "target1", nullptr);
        AsFrame(t1)->m_localMatrix.Identity();
        AsFrame(t1)->m_localMatrix.m[3][0] = -3.0f;
        AsFrame(t1)->m_localMatrix.m[3][2] = 2.5f;
        uint8_t *t2 = Child(parent, FRAME_DUMMY, "target2", nullptr);
        AsFrame(t2)->m_localMatrix.Identity();
        AsFrame(t2)->m_localMatrix.m[3][2] = 1.5f;
        for (int i = 0; i < g_actorCount; ++i) {
            g_actorFrame[side][i] = BuildActorFrame(i, c.actors[size_t(i)], sector);
            g_actorItem[side][i] = BuildItem(i, c.actors[size_t(i)]);
        }
        SetRole(c.role);
        g_fakeBase = fakeBase;
        g_fakeCount = 0;
        g_nextHandle = 1;
        std::srand(randSeed);
        SetRespawnList(c);
        g_log[side].clear();
        std::vector<std::string> &out = side ? r.orig : r.port;
        g_case = SIDE_NAMES[side];
        for (int i = 0; i < g_actorCount; ++i) {
            uint8_t *b;
            if (side) {
                b = Block(0x6C0);
                OriginalAt<T_Void>(O_IT_CTOR)(b);
                Mut<uint8_t *>(b, 0x20) = g_actorFrame[1][i];
                Mut<int>(b, 0x10) = 40 + i;
            } else {
                b = Block(sizeof(C_ItemActor));
                new (b) C_ItemActor();
                reinterpret_cast<C_ItemActor *>(b)->m_frame = AsFrame(g_actorFrame[0][i]);
                reinterpret_cast<C_ItemActor *>(b)->m_netId = 40 + i;
            }
            g_actor[side][i] = b;
            Name(b, F("actor %d", i));
            Name(side ? b + 0xA0 : reinterpret_cast<uint8_t *>(&reinterpret_cast<C_ItemActor *>(b)->m_body), F("body %d", i));
        }
        for (const std::string &s : g_log[side])
            out.push_back("call " + s);
        g_log[side].clear();
        for (const std::string &s : ActorsState())
            out.push_back(s);
        // The game's start: SetFrame, StartMission, SetupItem (the item, a velocity).
        std::vector<S_ItOp> ops;
        for (int i = 0; i < g_actorCount; ++i) {
            S_ItOp op;
            op.actor = i;
            op.kind = OP_SET_FRAME;
            ops.push_back(op);
            op.kind = OP_START;
            op.c = c.role == GAME_ROLE_CLIENT ? 0 : 1;
            ops.push_back(op);
            op.kind = OP_SETUP;
            op.a = 1;                                   // (always its item: the original leaves lifeTime unset)
            op.b = c.actors[size_t(i)].velocity;
            ops.push_back(op);
        }
        ops.insert(ops.end(), c.ops.begin(), c.ops.end());
        static const int trace = std::getenv("HD2_IT_TRACE") ? std::atoi(std::getenv("HD2_IT_TRACE")) : -1;
        for (size_t i = 0; i < ops.size(); ++i) {
            ++g_opCounts[ops[i].kind];
            if (trace == g_itCases)
                std::printf("trace %s op %d kind %s a %d b %d c %d d %d\n", SIDE_NAMES[side], int(i), OP_KIND_NAMES[ops[i].kind],
                            ops[i].a, ops[i].b, ops[i].c, ops[i].d);
            out.push_back(RunItOp(ops[i], int(i)));
            for (const std::string &s : g_log[side])
                out.push_back("  call " + s);
            g_log[side].clear();
            for (const std::string &s : ActorsState())
                out.push_back("  " + s);
        }
        // The end: the item given up now and then, stopped (the frame and the item let go) and destroyed.
        for (int i = 0; i < g_actorCount; ++i) {
            uint8_t *b = g_actor[side][i];
            if (c.actors[size_t(i)].release) {
                if (side)
                    OriginalAt<T_ItVoid>(O_IT_RELEASE)(b);
                else
                    PortActor(i)->ReleaseItem();
                out.push_back(F("ReleaseItem %d", i));
            }
            if (side)
                OriginalAt<T_ItInt>(O_IT_STOP_MISSION)(b, i & 1);
            else
                PortActor(i)->StopMission(i & 1);
            for (const std::string &s : ActorState(i))      // (the item and the frame let go)
                out.push_back("  stopped " + s);
            if (side)
                OriginalAt<T_ItVoid>(O_IT_DTOR)(b);
            else
                PortActor(i)->~C_ItemActor();
            for (const std::string &s : g_log[side])
                out.push_back("  call " + s);
            g_log[side].clear();
        }
        if (side) {
            void *made = OriginalAt<void *(TC *)(void *)>(O_IT_CREATE)(OriginalAt<void *>(O_IT_CREATOR));
            Name(made, "created actor");
            out.push_back(F("created item %s type %d name %s", NameOf(At<uint32_t>(made, 0x90)).c_str(), At<int>(made, 0x18),
                            OriginalAt<const char *(TC *)(void *)>(O_IT_NAME)(OriginalAt<void *>(O_IT_CREATOR))));
            OriginalAt<void(TC *)(void *, void *)>(O_IT_DESTROY)(OriginalAt<void *>(O_IT_CREATOR), made);
        } else {
            C_ActorCreator *creator = g_actorCreators[ACTOR_ITEM];
            C_Actor *made = creator->Create();
            Name(made, "created actor");
            out.push_back(F("created item %s type %d name %s", NameOf(Ptr(static_cast<C_ItemActor *>(made)->m_item)).c_str(),
                            int(made->m_type), creator->GetName()));
            creator->Destroy(made);
        }
        g_case = "";
        for (const std::string &s : g_log[side])
            out.push_back("call " + s);
        for (int i = 0; i < MAX_ACTORS; ++i)
            g_actor[side][i] = nullptr;
        if (side) {
            *OriginalAt<S_ItemPlacement **>(O_RESPAWN_DATA) = nullptr;
            *OriginalAt<int *>(O_RESPAWN_COUNT) = 0;
        } else {
            g_temporaryActors.m_respawnItems.clear();
        }
    }
    static const int only = std::getenv("HD2_IT_ONLY") ? std::atoi(std::getenv("HD2_IT_ONLY")) : 0;
    if (g_itShow && (!only || only == g_itCases)) {
        std::printf("%s\n", g_current.c_str());
        for (const std::string &s : r.port)
            std::printf("  %s\n", s.c_str());
        if (g_itShow == 2)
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

void SetUpItems()
{
    SetUpCmd();
    // The calls through vtables the test adds: the effects' fades, the items', the definitions'.
    g_virtuals.push_back({"C_GEffectsModule::ClearModelTransparency", 0x60, PortSlot(&C_GEffectsModule::ClearModelTransparency), "p", 'b'});
    g_virtuals.push_back({"C_GEffectsModule::FadeOutModel", 0x64, PortSlot(&C_GEffectsModule::FadeOutModel), "pib", 'v'});
    g_virtuals.push_back({"C_Item::GetWeight", 0x2C, PortSlot(&C_Item::GetWeight), "", 'f'});
    g_virtuals.push_back({"C_Item::GetSize", 0x30, PortSlot(&C_Item::GetSize), "", 'i'});
    g_virtuals.push_back({"C_ItemDef::GetBehaviour", 0x10, PortSlot(&C_ItemDef::GetBehaviour), "", 'i'});
    SetUpItemAnswers();
    // The rigid body's vtable on the original's side: its virtual calls' slots.
    std::vector<std::pair<int, uint32_t>> bodySlots;
    for (int i = 0; i < NCALLS; ++i)
        if (CALLS[i].vt >= 0 && std::strncmp(CALLS[i].name, "C_RigidBody::", 13) == 0)
            bodySlots.push_back({CALLS[i].vt, uint32_t(i)});
    g_bodyVtable = GameVtable("C_RigidBody", bodySlots);
    for (const char *cls : {"I3D_frame", "I3D_object_visual", "I3D_particle_visual", "I3D_projector_visual", "I3D_light",
                            "I3D_camera", "I3D_sound", "I3D_sector", "I3D_dummy", "I3D_target", "I3D_model", "I3D_joint"})
        EngineVtable(cls)[0x18 / 4] = reinterpret_cast<void *>(&FakeSetPosRot);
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
    };
    for (const auto &x : redirects)
        RedirectOriginal(x.at, x.to);
    static_assert(offsetof(C_ItemDef, m_textId) == 0x14 && offsetof(C_ItemDef, m_category) == 0x38, "the definition's fields");
    static_assert(offsetof(C_Item, m_def) == 0x04, "the item's definition");
}

}  // namespace H

int main()
{
    using namespace H;
    std::puts("it_diff: main");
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
        std::printf("it_diff: no original executable (HD2_ORIGINAL_EXE): nothing to compare with\n");
        return 1;
    }
    _controlfp(0x00020000u, 0x00030000u);                       // _PC_24, _MCW_PC: the game's precision
    if (const char *s = std::getenv("HD2_IT_SEED"))
        g_seed = uint32_t(std::strtoul(s, nullptr, 10)) | 1;
    if (const char *s = std::getenv("HD2_IT_SHOW"))
        g_itShow = std::atoi(s) ? std::atoi(s) : 1;
    int cases = std::getenv("HD2_IT_QUICK") ? 300 : 1500;
    if (const char *s = std::getenv("HD2_IT_CASES"))
        cases = std::atoi(s);
    new (&reinterpret_cast<C_game *>(g_portGameBuf)->m_missionName) C_str();
    SetUp();
    SetUpItems();
    SetMission("AFRICA1");
    CreateThread(nullptr, 0, Watchdog, nullptr, 0, nullptr);
    for (int n = 0; n < cases; ++n)
        RunItCase(RandomItCase());
    std::string ops;
    for (int i = 0; i < OP_KINDS; ++i)
        ops += F("%s%s %d", i ? ", " : "", OP_KIND_NAMES[i], g_opCounts[i]);
    std::printf("it_diff: %d cases (%s), %d calls logged, %d skipped (overruns), %d checks, %d failures\n", g_itCases,
                ops.c_str(), g_calls[0], g_overruns, checks, failures);
    return failures != 0;
}
