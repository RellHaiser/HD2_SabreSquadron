// Radio part 1: the radios (game/radio.cpp, the original's 0x0060a6f0..0x0060b610) against the original executable's.
// cmd_diff.cpp's world, fakes and call logger are included (CMD_DIFF_NO_MAIN); the radios' calls go through
// ro_calls.s / ro_calls.inc (gen_cmd_calls.py ro). The game's texts are real on both sides (game/game_texts.cpp; the
// original's g_texts 0x008c1368 constructed here), filled alike; the frames' material is the original's
// GetFrameMaterialId on both sides (as in dr_diff); the humans' items and teams are the test's.
//
// Each case builds the same world on each side (cmd_diff's) and one or two radios on models in the primary sector (a
// "matid" on the frame or not, a part with its own or none), makes them on each side (the original's by its
// constructor 0x0060a7b0 in a block of 0x150, the port's by its own) and runs the same random sequence of operations in
// the case's role: properties read (the sound and the item, the side, in any order or one alone, an unknown chunk
// around them or holding one) and written, CopyFrom, the mission's start, stop and restart, SetState (every state,
// others), CanUse and Use (the humans with the item or without it, of either team), the clients' messages, the
// material of a part, the saved game's calls (the file just written, made ones: foreign, none, two, an unknown chunk),
// the creator. After each operation the answer, every radio's fields (its name, its volume) and every call made into
// the game and the engine are compared; the saves' and the properties' bytes too.
// MinGW; build_ro.bat; runs ro_diff.exe ("ro_diff: N checks, 0 failures"). Env: HD2_RO_CASES (default 1,500;
// HD2_RO_QUICK: 300), HD2_RO_SEED, HD2_RO_SHOW (1: the port's lines; 2: both), HD2_RO_ONLY (the case shown),
// HD2_RO_TRACE (a case's operations as they start).
#define HARNESS_NAME "ro_diff"
#define CMD_CALLS_INC "ro_calls.inc"
#define CMD_DIFF_NO_MAIN
#include "cmd_diff.cpp"

#include <deque>
#include <functional>

#define private public
#define protected public
#include "common/chunk.h"
#include "game/game_texts.h"
#include "game/items.h"
#include "game/radio.h"
#undef protected
#undef private

// ---- the port's side of what the radios call and the test provides ----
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
// The actors' creators (the radios' registers itself before main: a table of the test's).
static C_ActorCreator *g_creatorTable[ACTOR_TYPE_COUNT];
C_ActorCreator **g_actorCreators = g_creatorTable;
// The base's virtuals the radio's vtable holds but the test never reaches.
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

// ---- the radios ----
constexpr int MAX_RADIOS = 2;
constexpr uint32_t RADIO_BYTES = 0x150;
uint8_t *g_ro[2][MAX_RADIOS];
uint8_t *g_roFrame[2][MAX_RADIOS];
uint8_t *g_roPart[2][MAX_RADIOS];
int g_roCount;
C_Radio *PortRo(int i) { return reinterpret_cast<C_Radio *>(g_ro[0][i]); }
constexpr uint32_t O_RO_CTOR = 0x0060a7b0, O_RO_DTOR = 0x0060a8b0, O_RO_COPY = 0x0060a8d0, O_RO_START = 0x0060a930,
                   O_RO_STOP = 0x0060ac00, O_RO_WRITE = 0x0060ac30, O_RO_READ = 0x0060ae40, O_RO_MESSAGE = 0x0060b090,
                   O_RO_MATERIAL = 0x0060b170, O_RO_RESTART = 0x0060b1b0, O_RO_SAVE = 0x0060b1c0, O_RO_LOAD = 0x0060b2c0,
                   O_RO_CAN_USE = 0x0060b460, O_RO_USE = 0x0060b4c0, O_RO_SET_STATE = 0x0060b570;
constexpr uint32_t O_RO_CREATOR = 0x008aca28, O_RO_CREATE = 0x0060a720, O_RO_DESTROY = 0x0060a790;
constexpr uint32_t O_TEXTS = 0x008c1368, O_TEXTS_CTOR = 0x006e4f80, O_TEXTS_CLEAR = 0x006e5050, O_TEXTS_ADD = 0x006e5430;
// The original's actor fields the test sets: its frame, its position; its name (a C_str: the text at its rep + 8).
constexpr uint32_t O_ACTOR_FRAME = 0x20, O_ACTOR_POSITION = 0x30, O_ACTOR_NAME = 0x80;

// The messages' words (ReadBits answers them in turn on each side).
std::deque<uint32_t> g_bits[2];
// The humans' answers: no item every n-th (0: always one), their team by turns.
int g_noItemEvery = 0;
int g_itemsMade[2];

uint8_t *NewItem(int uid)
{
    uint8_t *item = Block(0x40);
    Mut<int>(item, g_side ? 0x10 : uint32_t(offsetof(C_Item, m_uid))) = uid;
    Name(item, F("item%d uid %d", g_itemsMade[g_side]++, uid));
    return item;
}

void SetUpRoAnswers()
{
    // (The original's constructor calls the base's: the port's is not logged.)
    g_extraQuiet.insert("C_Actor::C_Actor");
    // The frame's hierarchy box (min +0, max +0x10), by turns.
    g_answers["I3D_driver::GetHierarchyBBox"] = [](const std::vector<uint32_t> &a) {
        float *box = reinterpret_cast<float *>(a[1]);
        static const float boxes[][6] = {{-0.3f, 0.0f, -0.2f, 0.3f, 0.1f, 0.2f}, {-0.5f, -0.1f, -0.5f, 0.5f, 0.4f, 0.5f},
                                         {0.0f, 0.0f, 0.0f, 0.4f, 0.2f, 0.25f}};
        const float *b = boxes[NextFake() % 3];
        const float v[8] = {b[0], b[1], b[2], 0.0f, b[3], b[4], b[5], 0.0f};
        std::memcpy(box, v, sizeof v);
        return a[1];
    };
    // The sounds: a slot for most, -1 now and then.
    g_answers["C_SoundModule::Play"] = [](const std::vector<uint32_t> &) {
        const uint32_t r = NextFake() % 6;
        return r == 5 ? uint32_t(-1) : r;
    };
    // A human's item of a type: one (a new uid), or none now and then; its team (0 or 1) by turns.
    g_answers["C_Human::FindItem"] = [](const std::vector<uint32_t> &) {
        if (g_noItemEvery && NextFake() % uint32_t(g_noItemEvery) == 0)
            return 0u;
        return Ptr(NewItem(int(NextFake() % 70000) - 3000));
    };
    g_answers["C_Human::GetTeam"] = [](const std::vector<uint32_t> &) { return NextFake() % 2; };
    // The messages: the world's bit stream; their words in turn.
    g_answers["CreateActorMessage"] = [](const std::vector<uint32_t> &) { return Ptr(W().bitstream); };
    g_answers["C_BitStream::ReadBits"] = [](const std::vector<uint32_t> &) {
        if (g_bits[g_side].empty())
            return 0u;
        const uint32_t w = g_bits[g_side].front();
        g_bits[g_side].pop_front();
        return w;
    };
}

// ---- the compared state ----
std::string Fl(float f) { return FloatText(f); }
// (A null rep: the empty name, as the port's.)
std::string RepText(uint32_t rep) { return rep ? std::string(reinterpret_cast<const char *>(rep + 8)) : std::string(); }
// (The centre's w is a stale local in the original: left out.)
std::string VolumeText(const S_CollisionVolume &v, const void *inv)
{
    return F("volume flags %x type %x frame %s actor %s matrix %s inv %s radius ", v.flags, v.type, NameOf(Ptr(v.frame)).c_str(),
             NameOf(Ptr(v.actor)).c_str(), NameOf(Ptr(v.matrix)).c_str(), v.invMatrix == inv ? "own" : NameOf(Ptr(v.invMatrix)).c_str()) +
           Fl(v.radius) + " centre " + VectorText(Ptr(&v.center.x), 3) + " box " + VectorText(Ptr(&v.bbox.min.x), 3) + " " +
           VectorText(Ptr(&v.bbox.max.x), 3);
}
std::vector<std::string> RoState(int i)
{
    std::vector<std::string> out;
    const uint8_t *b = g_ro[g_side][i];
    const C_Radio *p = PortRo(i);
    const bool o = g_side != 0;
#define FIELD(T, member, off) (o ? At<T>(b, off) : T(p->member))
    out.push_back(F("ro%d started %d sound %d item %d side %d state %d name '%s' frame %s", i, int(FIELD(uint8_t, m_started, 0x90)),
                    FIELD(int, m_sound, 0x94), FIELD(int, m_itemId, 0x98), FIELD(int, m_side, 0x9C), FIELD(int, m_state, 0xA0),
                    o ? RepText(At<uint32_t>(b, O_ACTOR_NAME)).c_str() : p->m_name.c_str(),
                    NameOf(o ? At<uint32_t>(b, O_ACTOR_FRAME) : Ptr(p->m_frame)).c_str()));
#undef FIELD
    const void *inv = o ? static_cast<const void *>(b + 0x110) : static_cast<const void *>(&p->m_invMatrix);
    out.push_back("  " + VolumeText(o ? *reinterpret_cast<const S_CollisionVolume *>(b + 0xB0) : p->m_volume, inv));
    out.push_back("  inv " + VectorText(Ptr(inv), 16));
    return out;
}
std::vector<std::string> RosState()
{
    std::vector<std::string> out;
    for (int i = 0; i < g_roCount; ++i)
        for (const std::string &s : RoState(i))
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
enum { OP_READ, OP_WRITE, OP_COPY, OP_START, OP_STOP, OP_RESTART, OP_SET_STATE, OP_CAN_USE, OP_USE, OP_MESSAGE, OP_MATERIAL,
       OP_SAVE_LOAD, OP_KINDS };
const char *const OP_KIND_NAMES[] = {"ReadProperties", "WriteProperties", "CopyFrom", "Start", "Stop", "Restart", "SetState",
                                     "CanUse", "Use", "Message", "Material", "SaveLoad"};
struct S_RoOp {
    int kind = 0;
    int ro = 0;
    int a = 0, b = 0, c = 0, d = 0;
};
struct S_RoRadio {
    float x = 0.0f, y = 0.0f, z = 0.0f;
    int matid = 0;                                      // the frame's: 0 none, 1 "matid 8"; its part's: 2 none too
};
struct S_RoCase {
    std::vector<S_RoRadio> radios;
    std::vector<S_RoOp> ops;
    uint32_t role = GAME_ROLE_LOCAL;
    int noItemEvery = 0;
};
int g_roCases, g_opCounts[OP_KINDS];
S_RoCase RandomRoCase()
{
    S_RoCase c;
    const int count = P(0.6) ? 1 : 2;
    for (int i = 0; i < count; ++i) {
        S_RoRadio l;
        l.x = float(I(-20, 20)) * 0.5f + float(i) * 3.0f;
        l.y = float(I(-4, 4)) * 0.5f;
        l.z = float(I(-20, 20)) * 0.5f;
        l.matid = I(0, 3);
        c.radios.push_back(l);
    }
    static const uint32_t roles[] = {GAME_ROLE_LOCAL, GAME_ROLE_SERVER, GAME_ROLE_CLIENT, GAME_ROLE_SERVER | GAME_ROLE_CLIENT};
    c.role = roles[I(0, 3)];
    c.noItemEvery = P(0.5) ? 0 : I(2, 4);
    const int n = P(0.1) ? I(30, 80) : I(4, 30);
    for (int i = 0; i < n; ++i) {
        S_RoOp op;
        const int r = I(0, 99);
        op.kind = r < 8 ? OP_READ : r < 11 ? OP_WRITE : r < 14 ? OP_COPY : r < 22 ? OP_START : r < 28 ? OP_STOP : r < 32 ? OP_RESTART
                : r < 44 ? OP_SET_STATE : r < 56 ? OP_CAN_USE : r < 68 ? OP_USE : r < 78 ? OP_MESSAGE : r < 84 ? OP_MATERIAL
                : OP_SAVE_LOAD;
        op.ro = I(0, count - 1);
        op.a = I(0, 1000);
        op.b = I(0, 1000);
        op.c = I(0, 1000);
        op.d = I(0, 1000);
        c.ops.push_back(op);
    }
    // Properties read first, mostly; then started.
    for (int i = count; i-- > 0;) {
        if (P(0.9)) {
            S_RoOp start;
            start.kind = OP_START;
            start.ro = i;
            start.c = I(0, 3);
            c.ops.insert(c.ops.begin(), start);
        }
    }
    for (int i = count; i-- > 0;) {
        if (P(0.85)) {
            S_RoOp read;
            read.kind = OP_READ;
            read.ro = i;
            read.a = I(0, 1000);
            read.b = I(0, 1000);
            read.c = I(0, 1000);
            read.d = I(0, 1000);
            c.ops.insert(c.ops.begin(), read);
        }
    }
    return c;
}

using T_RoInt = void(TC *)(void *, int);
using T_RoChunk = bool(TC *)(void *, void *);
using T_RoVoid = void(TC *)(void *, void *);
std::string Hex(const std::string &bytes)
{
    std::string hex;
    for (unsigned char ch : bytes)
        hex += F("%02x", ch);
    return hex;
}
uint8_t *AHuman(int k)
{
    const auto &humans = W().humans;
    return humans.empty() ? nullptr : W().actors[humans[size_t(k) % humans.size()]].bytes;
}
std::string RunRoOp(const S_RoOp &op, int index)
{
    const bool o = g_side != 0;
    const int li = op.ro < g_roCount ? op.ro : 0;
    uint8_t *b = g_ro[g_side][li];
    C_Radio *p = PortRo(li);
    static const int sounds[] = {-1, 0, 5, 12, -7};
    static const int items[] = {-1, 0x44, 3, 0, 120};
    static const int sides[] = {0, 1, 2, 2, 3, -1};
    switch (op.kind) {
    case OP_READ: {
        // The sound and the item, the side, in either order or one alone; now and then an unknown chunk around the
        // first (entered and not left: its contents read as chunks) or one after them holding the side. (The side's
        // chunk is entered and not left: what follows it is read inside it, so it holds 4 bytes, the original's
        // loop going on until the rest is exactly 0.)
        S_Writer w;
        w.Begin(0xAE40);
        const int sound = sounds[op.a % 5], item = items[op.b % 5], side = sides[op.c % 6];
        const int shape = op.d % 6;
        auto first = [&] {
            w.Begin(100);
            w.Raw(&sound, 4);
            w.Raw(&item, 4);
            w.End();
        };
        auto second = [&] { w.EntryOf(101, side); };
        if (shape == 4)
            w.Begin(7);
        if (shape != 2)
            first();
        if (shape == 4)
            w.End();
        if (shape == 3)
            second();
        if (shape != 1 && shape != 5)
            second();
        if (shape == 3)
            first();
        if (shape == 5) {                               // (its contents a whole chunk: read as one)
            w.Begin(9);
            w.EntryOf(101, sides[op.a % 6]);
            w.End();
        }
        w.End();
        const std::string file = F("ro_props%d.bin", index);
        g_overrides[Lower(file)] = w.out;
        C_chunk chunk;
        chunk.Open(file.c_str(), false);
        uint16_t id;
        chunk.Descend(id);
        const bool r = o ? OriginalAt<T_RoChunk>(O_RO_READ)(b, &chunk) : p->ReadProperties(chunk);
        const int depth = chunk.m_depth;
        chunk.Close();
        return F("ReadProperties %d -> %d depth %d ", li, int(r), depth) + Hex(w.out);
    }
    case OP_WRITE: {
        const std::string file = F("ro_write%d.bin", index);
        C_chunk chunk;
        chunk.Open(file.c_str(), true);
        chunk.Begin(0xAE40);
        const bool r = o ? OriginalAt<T_RoChunk>(O_RO_WRITE)(b, &chunk) : p->WriteProperties(chunk);
        chunk.Ascend();
        chunk.Close();
        std::string bytes;
        FileText(file, bytes);
        return F("WriteProperties %d -> %d ", li, int(r)) + Hex(bytes);
    }
    case OP_COPY: {
        const int from = (li + (op.a & 1)) % g_roCount;
        uint8_t *src = g_ro[g_side][from];
        if (o)
            OriginalAt<T_RoVoid>(O_RO_COPY)(b, src);
        else
            p->CopyFrom(reinterpret_cast<C_Actor *>(src));
        return F("CopyFrom %d %d", li, from);
    }
    case OP_START:
    case OP_STOP:
    case OP_RESTART: {
        const bool server = op.c & 1;
        const uint32_t at = op.kind == OP_START ? O_RO_START : op.kind == OP_STOP ? O_RO_STOP : O_RO_RESTART;
        if (o)
            OriginalAt<T_RoInt>(at)(b, server);
        else if (op.kind == OP_START)
            p->StartMission(server);
        else if (op.kind == OP_STOP)
            p->StopMission(server);
        else
            p->RestartMission(server);
        return F("%s %d %d", OP_KIND_NAMES[op.kind], li, int(server));
    }
    case OP_SET_STATE: {
        static const int states[] = {0, 1, 2, 3, 1, 2, -1, 7};
        const int state = states[op.a % 8];
        if (o)
            OriginalAt<T_RoInt>(O_RO_SET_STATE)(b, state);
        else
            p->SetState(state);
        return F("SetState %d %d", li, state);
    }
    case OP_CAN_USE:
    case OP_USE: {
        uint8_t *human = AHuman(op.a);
        if (!human)
            return "Use: no humans";
        bool r;
        if (op.kind == OP_CAN_USE)
            r = o ? OriginalAt<bool(TC *)(void *, void *)>(O_RO_CAN_USE)(b, human) : p->CanUse(reinterpret_cast<C_Human *>(human));
        else
            r = o ? OriginalAt<bool(TC *)(void *, void *)>(O_RO_USE)(b, human) : p->Use(reinterpret_cast<C_Human *>(human));
        return F("%s %d %s -> %d", OP_KIND_NAMES[op.kind], li, NameOf(Ptr(human)).c_str(), int(r));
    }
    case OP_MESSAGE: {
        g_bits[g_side].clear();
        g_bits[g_side].push_back(uint32_t(op.b % 4));
        if (o)
            OriginalAt<T_RoVoid>(O_RO_MESSAGE)(b, W().bitstream);
        else
            p->OnMessage(reinterpret_cast<C_BitStream *>(W().bitstream));
        return F("OnMessage %d %d", li, op.b % 4);
    }
    case OP_MATERIAL: {
        // Its part, its own frame, the other's frame.
        const int r = op.a % 3;
        uint8_t *frame = r == 0 ? g_roPart[g_side][li] : r == 1 ? g_roFrame[g_side][li] : g_roFrame[g_side][(li + 1) % g_roCount];
        const int m = o ? OriginalAt<int(TC *)(void *, void *)>(O_RO_MATERIAL)(b, frame) : p->GetMaterialId(AsFrame(frame));
        return F("GetMaterialId %d %s -> %d", li, NameOf(Ptr(frame)).c_str(), m);
    }
    default: {
        const std::string file = F("ro_save%d.sav", index);
        C_chunk save;
        save.Open(file.c_str(), true);
        save.Begin(0x2000);
        const bool rs = o ? OriginalAt<T_RoChunk>(O_RO_SAVE)(b, &save) : p->SaveGame(save);
        save.Ascend();
        save.Begin(0x3001);
        save.Write(int(7));
        save.Ascend();
        save.Close();
        std::string bytes;
        FileText(file, bytes);
        // (Loaded back now and then (into this one or the other): its file, or a made one: another state, none, two,
        // a foreign chunk holding the state or an empty chunk (entered and not left; the original's loop runs until
        // the rest is exactly 0, so no other contents).)
        bool rl = false;
        const int load = op.c % 4;
        uint8_t *into = g_ro[g_side][(li + (op.d & 1)) % g_roCount];
        int depth = 0;
        if (load) {
            std::string name = file;
            if (load >= 2) {
                S_Writer w;
                w.Begin(0x2000);
                static const int states[] = {0, 1, 2, 3, 1, 7};
                const int shape = op.b % 5;
                if (shape == 3) {
                    w.Begin(0x99);
                    if (op.d & 2) {
                        w.Begin(0x55);
                        w.End();
                    } else {
                        w.EntryOf(3000, states[(op.a + 1) % 6]);
                    }
                    w.End();
                }
                if (shape != 1)
                    w.EntryOf(3000, states[op.a % 6]);
                if (shape == 2)
                    w.EntryOf(3000, states[op.d % 6]);
                w.End();
                w.EntryOf(0x3001, int(7));
                name = F("ro_made%d.sav", index);
                g_overrides[Lower(name)] = w.out;
            }
            C_chunk chunk;
            chunk.Open(name.c_str(), false);
            uint16_t id;
            chunk.Descend(id);
            rl = o ? OriginalAt<T_RoChunk>(O_RO_LOAD)(into, &chunk) : reinterpret_cast<C_Radio *>(into)->LoadGame(chunk);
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
            std::printf("ro_diff: HANG in %s (%s) at %08lx (base %p), stack:", g_current.c_str(), g_case, ctx.Eip,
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
// The texts (each side's g_texts emptied, then the radio's name added, now and then left out).
void SetTexts(bool name)
{
    if (!name)
        return;
    if (g_side)
        OriginalAt<bool(TC *)(void *, int, const char *, bool)>(O_TEXTS_ADD)(OriginalAt<void *>(O_TEXTS), 0x1BF8, "Radio", false);
    else
        g_texts.Add(0x1BF8, "Radio", false);
}
void ClearTexts()
{
    if (g_side)
        OriginalAt<void(__fastcall *)(void *)>(O_TEXTS_CLEAR)(OriginalAt<void *>(O_TEXTS));
    else
        g_texts.Clear();
}
int g_roShow;
void RunRoCase(const S_RoCase &c)
{
    g_caseStart = GetTickCount();
    ++g_roCases;
    g_holdFrees = true;
    g_current = F("case %d", g_roCases);
    const uint32_t worldSeed = U32(), fakeBase = U32(), randSeed = U32();
    const bool nameText = (randSeed & 7) != 0;
    g_roCount = int(c.radios.size());
    g_noItemEvery = c.noItemEvery;
    S_Result r;
    for (int side = 1; side >= 0; --side) {
        g_side = side;
        FreeWorld(side);
        g_bits[side].clear();
        g_props[side].clear();
        BuildWorld(side, worldSeed);
        g_itemsMade[side] = 0;
        uint8_t *sector = *reinterpret_cast<uint8_t **>(W().scene + 0x1F8);
        SetTexts(nameText);
        for (int i = 0; i < g_roCount; ++i) {
            const S_RoRadio &l = c.radios[size_t(i)];
            uint8_t *frame = Child(sector, FRAME_MODEL, F("radio%d", i), nullptr);
            AsFrame(frame)->m_localMatrix.m[3][0] = l.x;
            AsFrame(frame)->m_localMatrix.m[3][1] = l.y;
            AsFrame(frame)->m_localMatrix.m[3][2] = l.z;
            AsFrame(frame)->m_userProps = Text(l.matid & 1 ? "matid 8" : "");
            uint8_t *part = Child(frame, FRAME_VISUAL, F("radio%d.part", i), frame);
            AsFrame(part)->m_userProps = Text(l.matid & 2 ? "" : "matid 5");
            g_roFrame[side][i] = frame;
            g_roPart[side][i] = part;
        }
        SetRole(c.role);
        g_fakeBase = fakeBase;
        g_fakeCount = 0;
        g_nextHandle = 1;
        std::srand(randSeed);
        g_log[side].clear();
        std::vector<std::string> &out = side ? r.orig : r.port;
        g_case = SIDE_NAMES[side];
        for (int i = 0; i < g_roCount; ++i) {
            uint8_t *b;
            if (side) {
                b = Block(RADIO_BYTES + 16);
                OriginalAt<T_Void>(O_RO_CTOR)(b);
                Mut<uint8_t *>(b, O_ACTOR_FRAME) = g_roFrame[1][i];
            } else {
                b = Block(sizeof(C_Radio) + 16);
                new (b) C_Radio();
                reinterpret_cast<C_Radio *>(b)->m_frame = AsFrame(g_roFrame[0][i]);
            }
            g_ro[side][i] = b;
            Name(b, F("radio %d", i));
            const S_RoRadio &l = c.radios[size_t(i)];
            if (side)
                Mut<S_vector4>(b, O_ACTOR_POSITION) = {l.x, l.y, l.z, 1.0f};
            else
                reinterpret_cast<C_Radio *>(b)->m_position = {l.x, l.y, l.z, 1.0f};
        }
        for (const std::string &s : g_log[side])
            out.push_back("call " + s);
        g_log[side].clear();
        for (const std::string &s : RosState())
            out.push_back(s);
        static const int trace = std::getenv("HD2_RO_TRACE") ? std::atoi(std::getenv("HD2_RO_TRACE")) : -1;
        for (size_t i = 0; i < c.ops.size(); ++i) {
            ++g_opCounts[c.ops[i].kind];
            if (trace == g_roCases)
                std::printf("trace %s op %d kind %s a %d b %d c %d d %d\n", SIDE_NAMES[side], int(i), OP_KIND_NAMES[c.ops[i].kind],
                            c.ops[i].a, c.ops[i].b, c.ops[i].c, c.ops[i].d);
            out.push_back(RunRoOp(c.ops[i], int(i)));
            for (const std::string &s : g_log[side])
                out.push_back("  call " + s);
            g_log[side].clear();
            for (const std::string &s : RosState())
                out.push_back("  " + s);
        }
        // The end: stopped and destroyed.
        for (int i = 0; i < g_roCount; ++i) {
            uint8_t *b = g_ro[side][i];
            if (side) {
                OriginalAt<T_RoInt>(O_RO_STOP)(b, 1);
                OriginalAt<T_Void>(O_RO_DTOR)(b);
            } else {
                PortRo(i)->StopMission(true);
                PortRo(i)->~C_Radio();
            }
        }
        if (side) {
            void *made = OriginalAt<void *(TC *)(void *)>(O_RO_CREATE)(OriginalAt<void *>(O_RO_CREATOR));
            Name(made, "created radio");
            out.push_back(F("created type %d sound %d item %d side %d name '%s'", At<int>(made, 0x18), At<int>(made, 0x94),
                            At<int>(made, 0x98), At<int>(made, 0x9C), RepText(At<uint32_t>(made, O_ACTOR_NAME)).c_str()));
            OriginalAt<void(TC *)(void *, void *)>(O_RO_DESTROY)(OriginalAt<void *>(O_RO_CREATOR), made);
        } else {
            C_ActorCreator *creator = g_actorCreators[ACTOR_RADIO];
            C_Actor *made = creator->Create();
            Name(made, "created radio");
            const auto *d = static_cast<const C_Radio *>(made);
            out.push_back(F("created type %d sound %d item %d side %d name '%s'", int(made->GetType()), d->m_sound, d->m_itemId,
                            d->m_side, d->m_name.c_str()));
            creator->Destroy(made);
        }
        g_case = "";
        for (const std::string &s : g_log[side])
            out.push_back("call " + s);
        g_log[side].clear();
        ClearTexts();
        for (int i = 0; i < MAX_RADIOS; ++i)
            g_ro[side][i] = nullptr;
    }
    static const int only = std::getenv("HD2_RO_ONLY") ? std::atoi(std::getenv("HD2_RO_ONLY")) : 0;
    if (g_roShow && (!only || only == g_roCases)) {
        std::printf("%s\n", g_current.c_str());
        for (const std::string &s : r.port)
            std::printf("  %s\n", s.c_str());
        if (g_roShow == 2)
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

void SetUpRo()
{
    SetUpCmd();
    SetUpRoAnswers();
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
    };
    for (const auto &x : redirects)
        RedirectOriginal(x.at, x.to);
    // The original's texts object (its static constructor never ran here).
    OriginalAt<void(__fastcall *)(void *)>(O_TEXTS_CTOR)(OriginalAt<void *>(O_TEXTS));
}

}  // namespace H

int main()
{
    using namespace H;
    std::puts("ro_diff: main");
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
        std::printf("ro_diff: no original executable (HD2_ORIGINAL_EXE): nothing to compare with\n");
        return 1;
    }
    _controlfp(0x00020000u, 0x00030000u);                       // _PC_24, _MCW_PC: the game's precision
    if (const char *s = std::getenv("HD2_RO_SEED"))
        g_seed = uint32_t(std::strtoul(s, nullptr, 10)) | 1;
    if (const char *s = std::getenv("HD2_RO_SHOW"))
        g_roShow = std::atoi(s) ? std::atoi(s) : 1;
    int cases = std::getenv("HD2_RO_QUICK") ? 300 : 1500;
    if (const char *s = std::getenv("HD2_RO_CASES"))
        cases = std::atoi(s);
    new (&reinterpret_cast<C_game *>(g_portGameBuf)->m_missionName) C_str();
    SetUp();
    SetUpRo();
    SetMission("AFRICA1");
    DuplicateHandle(GetCurrentProcess(), GetCurrentThread(), GetCurrentProcess(), &g_mainThread, 0, FALSE, DUPLICATE_SAME_ACCESS);
    CreateThread(nullptr, 0, Watchdog, nullptr, 0, nullptr);
    for (int n = 0; n < cases; ++n)
        RunRoCase(RandomRoCase());
    std::string ops;
    for (int i = 0; i < OP_KINDS; ++i)
        ops += F("%s%s %d", i ? ", " : "", OP_KIND_NAMES[i], g_opCounts[i]);
    std::printf("ro_diff: %d cases (%s), %d calls logged, %d skipped (overruns), %d checks, %d failures\n", g_roCases,
                ops.c_str(), g_calls[0], g_overruns, checks, failures);
    return failures != 0;
}
