// Document place part 1: the places documents are delivered to (game/document_place.cpp, the original's
// 0x0060dab0..0x0060ed90) against the original executable's. cmd_diff.cpp's world, fakes and call logger are included
// (CMD_DIFF_NO_MAIN); the places' calls go through dp_calls.s / dp_calls.inc (gen_cmd_calls.py dp). The game's texts
// are real on both sides (game/game_texts.cpp; the original's g_texts 0x008c1368 constructed here), filled alike; the
// item definitions are the test's (the original's table 0x0098b030, the port's GetItemDef here: the text ids at
// +0x14, the models logged); the humans' items are the test's (their uid at +0x10).
// A message's kind takes no bits (the original's count (int)(log(0) / log(2) + 1) is 0 after __ftol): a read of 0 bits
// answers 0 on both sides and takes no word. The port's destructor releases documents a missing StopMission left
// (the original leaks them): that Release is not logged. The original's ReadProperties / LoadGame loop until the
// chunk's rest is exactly 0 (a failed descent or a value entered as a chunk never ends): the made files hold none.
//
// Each case builds the same world on each side (cmd_diff's) and one or two places on models in the primary sector,
// makes them on each side (the original's by its constructor 0x0060db70 in a block of 0x150, the port's by its own)
// and runs the same random sequence of operations in the case's role: properties read (the name's text and the item,
// the signal's text, in any order, an unknown chunk around them) and written, CopyFrom, the mission's start, stop and
// restart, SetState (every state, others), Deliver (the humans with the item or without it), the clients' messages
// (the human found or not, the item found or not), the network state written and read, the saved game's calls (the
// file just written, made ones: foreign, none, two, an unknown chunk), the creator. After each operation the answer,
// every place's fields (its name, its volume, the documents' frame), and every call made into the game and the engine
// are compared; the saves' and the properties' bytes too.
// MinGW; build_dp.bat; runs dp_diff.exe ("dp_diff: N checks, 0 failures"). Env: HD2_DP_CASES (default 1,500;
// HD2_DP_QUICK: 300), HD2_DP_SEED, HD2_DP_SHOW (1: the port's lines; 2: both), HD2_DP_ONLY (the case shown),
// HD2_DP_TRACE (a case's operations as they start).
#define HARNESS_NAME "dp_diff"
#define CMD_CALLS_INC "dp_calls.inc"
#define CMD_DIFF_NO_MAIN
#include "cmd_diff.cpp"

#include <deque>
#include <functional>

#define private public
#define protected public
#include "common/chunk.h"
#include "game/document_place.h"
#include "game/game_texts.h"
#include "game/item_defs.h"
#include "game/items.h"
#undef protected
#undef private

// ---- the port's side of what the places call and the test provides ----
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
// The actors' creators (the places' registers itself before main: a table of the test's).
static C_ActorCreator *g_creatorTable[ACTOR_TYPE_COUNT];
C_ActorCreator **g_actorCreators = g_creatorTable;
// The base's virtuals the place's vtable holds but the test never reaches.
void C_Actor::Init() {}
void C_Actor::Done() {}
int C_Actor::GetSeatAmmoCount(int) { return 0; }
void C_Actor::GetBoxCorners(S_vector4 *) {}
// The item definitions: the test's (the port's table; the original's at 0x0098b030).
static C_ItemDef *g_portDefs[500];
C_ItemDef *GetItemDef(int typeId) { return typeId >= 0 && typeId < 500 ? g_portDefs[typeId] : nullptr; }
// (game_texts.cpp's message box for a UTF-16 file: never reached here.)
int ShowMessage(const char *, const char *, unsigned int) { return 0; }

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

// ---- the places ----
constexpr int MAX_PLACES = 2;
constexpr uint32_t PLACE_BYTES = 0x150;
uint8_t *g_dp[2][MAX_PLACES];
uint8_t *g_dpFrame[2][MAX_PLACES];
int g_dpCount;
C_DocumentPlace *PortDp(int i) { return reinterpret_cast<C_DocumentPlace *>(g_dp[0][i]); }
constexpr uint32_t O_DP_CTOR = 0x0060db70, O_DP_DTOR = 0x0060dbf0, O_DP_COPY = 0x0060dc10, O_DP_START = 0x0060dc70,
                   O_DP_STOP = 0x0060df20, O_DP_WRITE = 0x0060df50, O_DP_READ = 0x0060e160, O_DP_MESSAGE = 0x0060e420,
                   O_DP_WRITE_STATE = 0x0060e4d0, O_DP_READ_STATE = 0x0060e510, O_DP_RESTART = 0x0060e560,
                   O_DP_SAVE = 0x0060e5b0, O_DP_LOAD = 0x0060e6b0, O_DP_DELIVER = 0x0060e9b0, O_DP_SET_STATE = 0x0060eac0;
constexpr uint32_t O_DP_CREATOR = 0x008aca34, O_DP_CREATE = 0x0060dae0, O_DP_DESTROY = 0x0060db50;
constexpr uint32_t O_TEXTS = 0x008c1368, O_TEXTS_CTOR = 0x006e4f80, O_TEXTS_CLEAR = 0x006e5050, O_TEXTS_ADD = 0x006e5430;
constexpr uint32_t O_ITEM_DEFS = 0x0098b030;
// The original's actor fields the test sets: its frame, its position; its name (a C_str: the text at its rep + 8).
constexpr uint32_t O_ACTOR_FRAME = 0x20, O_ACTOR_POSITION = 0x30, O_ACTOR_NAME = 0x80;

// The item types with definitions (their name's text; the last's text is not among the texts).
const int ITEM_TYPES[] = {0x44, 3, 120};
const int ITEM_TEXTS[] = {2000, 2001, 9999};
// The messages' words (ReadBits answers them in turn on each side).
std::deque<uint32_t> g_bits[2];
// Per side: the definitions' models, the items (by turns: none every n-th), the humans' item answers.
uint8_t *g_itemModel[2];
int g_noItemEvery = 0, g_noHumanEvery = 0;
int g_itemsMade[2];

uint8_t *NewItem(int uid)
{
    uint8_t *item = Block(0x40);
    Mut<int>(item, g_side ? 0x10 : uint32_t(offsetof(C_Item, m_uid))) = uid;
    Name(item, F("item%d uid %d", g_itemsMade[g_side]++, uid));
    return item;
}

void SetUpDpAnswers()
{
    // (The original's constructor calls the base's: the port's is not logged.)
    g_extraQuiet.insert("C_Actor::C_Actor");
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
    // The frame's hierarchy box (min +0, max +0x10), by turns.
    g_answers["I3D_driver::GetHierarchyBBox"] = [](const std::vector<uint32_t> &a) {
        float *box = reinterpret_cast<float *>(a[1]);
        static const float boxes[][6] = {{-0.3f, 0.0f, -0.2f, 0.3f, 0.1f, 0.2f}, {-0.5f, -0.1f, -0.5f, 0.5f, 0.4f, 0.5f},
                                         {0.0f, 0.0f, 0.0f, 0.4f, 0.2f, 0.25f}, {1.0f, 1.0f, 1.0f, -1.0f, -1.0f, -1.0f}};
        const float *b = boxes[NextFake() % 4];
        const float v[8] = {b[0], b[1], b[2], 0.0f, b[3], b[4], b[5], 0.0f};
        std::memcpy(box, v, sizeof v);
        return a[1];
    };
    // The documents' visual, named in turn.
    g_answers["I3D_driver::CreateVisual"] = [](const std::vector<uint32_t> &) {
        uint8_t *b = NewFrame(FRAME_VISUAL, F("documents%d", W().created++));
        AsFrame(b)->m_name = W().frames.back().name.c_str();
        return Ptr(b);
    };
    // A definition's model: the side's.
    g_answers["C_ItemDef::GetModel"] = [](const std::vector<uint32_t> &) { return Ptr(g_itemModel[g_side]); };
    // A human's item of a type: one (a new uid), or none now and then.
    g_answers["C_Human::FindItem"] = [](const std::vector<uint32_t> &) {
        if (g_noItemEvery && NextFake() % uint32_t(g_noItemEvery) == 0)
            return 0u;
        return Ptr(NewItem(int(NextFake() % 70000) - 3000));
    };
    g_answers["C_Human::FindItemByUid"] = [](const std::vector<uint32_t> &a) {
        if (g_noItemEvery && NextFake() % uint32_t(g_noItemEvery) == 0)
            return 0u;
        return Ptr(NewItem(int(a[1])));
    };
    // A human by its id: the world's (by index), none now and then.
    g_answers["C_ActorsModule::GetHuman"] = [](const std::vector<uint32_t> &a) {
        const auto &humans = W().humans;
        if (humans.empty() || (g_noHumanEvery && NextFake() % uint32_t(g_noHumanEvery) == 0))
            return 0u;
        return Ptr(W().actors[humans[a[1] % humans.size()]].bytes);
    };
    // The messages: the world's bit stream; their words in turn (the kind's read: 0 on both sides, a word on).
    g_answers["CreateActorMessage"] = [](const std::vector<uint32_t> &) { return Ptr(W().bitstream); };
    g_answers["C_BitStream::ReadBits"] = [](const std::vector<uint32_t> &a) {
        if (g_bits[g_side].empty() || a[1] == 0)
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
std::string FrameText(const I3D_frame *f)
{
    if (!f)
        return "none";
    return F("%s flags %08x at ", f->m_name ? f->m_name : "", f->m_frameFlags) + VectorText(Ptr(&f->m_localMatrix.m[3][0]), 3) +
           " dir " + VectorText(Ptr(&f->m_rot), 4) + " parent " + NameOf(Ptr(f->m_parent));
}
// (The centre's w is a stale local in the original (left out), and so is the whole centre for an empty box: masked.)
std::string VolumeText(const S_CollisionVolume &v, const void *inv)
{
    return F("volume flags %x type %x frame %s actor %s matrix %s inv %s radius ", v.flags, v.type, NameOf(Ptr(v.frame)).c_str(),
             NameOf(Ptr(v.actor)).c_str(), NameOf(Ptr(v.matrix)).c_str(), v.invMatrix == inv ? "own" : NameOf(Ptr(v.invMatrix)).c_str()) +
           Fl(v.radius) + " centre " +
           (v.bbox.min.x > v.bbox.max.x ? std::string("(empty box: stale in the original)") : VectorText(Ptr(&v.center.x), 3)) + " box " + VectorText(Ptr(&v.bbox.min.x), 3) + " " +
           VectorText(Ptr(&v.bbox.max.x), 3);
}
std::vector<std::string> DpState(int i)
{
    std::vector<std::string> out;
    const uint8_t *b = g_dp[g_side][i];
    const C_DocumentPlace *p = PortDp(i);
    const bool o = g_side != 0;
#define FIELD(T, member, off) (o ? At<T>(b, off) : T(p->member))
    out.push_back(F("dp%d started %d name text %d item %d text %d added %d state %d name '%s' frame %s", i,
                    int(FIELD(uint8_t, m_started, 0x90)), FIELD(int, m_nameTextId, 0x94), FIELD(int, m_itemId, 0x98),
                    FIELD(int, m_textId, 0x9C), int(FIELD(uint8_t, m_volumeAdded, 0x140)), FIELD(int, m_state, 0x148),
                    o ? RepText(At<uint32_t>(b, O_ACTOR_NAME)).c_str() : p->m_name.c_str(),
                    NameOf(o ? At<uint32_t>(b, O_ACTOR_FRAME) : Ptr(p->m_frame)).c_str()));
#undef FIELD
    out.push_back("  documents " + FrameText(reinterpret_cast<const I3D_frame *>(o ? At<uint32_t>(b, 0x144) : Ptr(p->m_documents))));
    const void *inv = o ? static_cast<const void *>(b + 0x100) : static_cast<const void *>(&p->m_invMatrix);
    out.push_back("  " + VolumeText(o ? *reinterpret_cast<const S_CollisionVolume *>(b + 0xA0) : p->m_volume, inv));
    out.push_back("  inv " + VectorText(Ptr(inv), 16));
    return out;
}
std::vector<std::string> DpsState()
{
    std::vector<std::string> out;
    for (int i = 0; i < g_dpCount; ++i)
        for (const std::string &s : DpState(i))
            out.push_back(s);
    for (int i = 0; i < g_dpCount; ++i)
        out.push_back(F("frame%d ", i) + FrameText(AsFrame(g_dpFrame[g_side][i])));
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
enum { OP_READ, OP_WRITE, OP_COPY, OP_START, OP_STOP, OP_RESTART, OP_SET_STATE, OP_DELIVER, OP_MESSAGE, OP_NET_STATE,
       OP_SAVE_LOAD, OP_KINDS };
const char *const OP_KIND_NAMES[] = {"ReadProperties", "WriteProperties", "CopyFrom", "Start", "Stop", "Restart", "SetState",
                                     "Deliver", "Message", "NetState", "SaveLoad"};
struct S_DpOp {
    int kind = 0;
    int dp = 0;
    int a = 0, b = 0, c = 0, d = 0;
};
struct S_DpPlace {
    float x = 0.0f, y = 0.0f, z = 0.0f;
};
struct S_DpCase {
    std::vector<S_DpPlace> places;
    std::vector<S_DpOp> ops;
    uint32_t role = GAME_ROLE_LOCAL;
    int noItemEvery = 0, noHumanEvery = 0;
};
int g_dpCases, g_opCounts[OP_KINDS];
S_DpCase RandomDpCase()
{
    S_DpCase c;
    const int count = P(0.6) ? 1 : 2;
    for (int i = 0; i < count; ++i) {
        S_DpPlace l;
        l.x = float(I(-20, 20)) * 0.5f + float(i) * 3.0f;
        l.y = float(I(-4, 4)) * 0.5f;
        l.z = float(I(-20, 20)) * 0.5f;
        c.places.push_back(l);
    }
    static const uint32_t roles[] = {GAME_ROLE_LOCAL, GAME_ROLE_SERVER, GAME_ROLE_CLIENT, GAME_ROLE_SERVER | GAME_ROLE_CLIENT};
    c.role = roles[I(0, 3)];
    c.noItemEvery = P(0.5) ? 0 : I(2, 4);
    c.noHumanEvery = P(0.5) ? 0 : I(2, 4);
    const int n = P(0.1) ? I(30, 80) : I(4, 30);
    for (int i = 0; i < n; ++i) {
        S_DpOp op;
        const int r = I(0, 99);
        op.kind = r < 8 ? OP_READ : r < 11 ? OP_WRITE : r < 14 ? OP_COPY : r < 24 ? OP_START : r < 30 ? OP_STOP : r < 36 ? OP_RESTART
                : r < 56 ? OP_SET_STATE : r < 70 ? OP_DELIVER : r < 80 ? OP_MESSAGE : r < 88 ? OP_NET_STATE : OP_SAVE_LOAD;
        op.dp = I(0, count - 1);
        op.a = I(0, 1000);
        op.b = I(0, 1000);
        op.c = I(0, 1000);
        op.d = I(0, 1000);
        c.ops.push_back(op);
    }
    // Properties read first, mostly; then started.
    for (int i = count; i-- > 0;) {
        if (P(0.9)) {
            S_DpOp start;
            start.kind = OP_START;
            start.dp = i;
            start.c = I(0, 3);
            c.ops.insert(c.ops.begin(), start);
        }
    }
    for (int i = count; i-- > 0;) {
        if (P(0.85)) {
            S_DpOp read;
            read.kind = OP_READ;
            read.dp = i;
            read.a = I(0, 1000);
            read.b = I(0, 1000);
            read.c = I(0, 1000);
            read.d = I(0, 1000);
            c.ops.insert(c.ops.begin(), read);
        }
    }
    return c;
}

using T_DpInt = void(TC *)(void *, int);
using T_DpChunk = bool(TC *)(void *, void *);
using T_DpVoid = void(TC *)(void *, void *);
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
std::string RunDpOp(const S_DpOp &op, int index)
{
    const bool o = g_side != 0;
    const int li = op.dp < g_dpCount ? op.dp : 0;
    uint8_t *b = g_dp[g_side][li];
    C_DocumentPlace *p = PortDp(li);
    static const int nameTexts[] = {0x4E7, 0x1B8B, 77, 2000};
    switch (op.kind) {
    case OP_READ: {
        // The name's text and the item, the signal's text, in either order or one alone; now and then an unknown chunk
        // around one (entered and not left: its contents read as chunks) or one after them holding a chunk.
        S_Writer w;
        w.Begin(0xAE40);
        const int item = ITEM_TYPES[op.a % 3], name = nameTexts[op.b % 4], text = nameTexts[op.c % 4];
        const int shape = op.d % 6;
        auto first = [&] {
            w.Begin(100);
            w.Raw(&name, 4);
            w.Raw(&item, 4);
            w.End();
        };
        auto second = [&] { w.EntryOf(101, text); };
        if (shape == 4)
            w.Begin(7);
        if (shape != 2)
            first();
        if (shape != 1)
            second();
        if (shape == 3)
            first();
        if (shape == 4)
            w.End();
        if (shape == 5) {                               // (its contents a whole chunk: read as one)
            w.Begin(9);
            w.EntryOf(101, nameTexts[op.a % 4]);
            w.End();
        }
        w.End();
        const std::string file = F("dp_props%d.bin", index);
        g_overrides[Lower(file)] = w.out;
        C_chunk chunk;
        chunk.Open(file.c_str(), false);
        uint16_t id;
        chunk.Descend(id);
        const bool r = o ? OriginalAt<T_DpChunk>(O_DP_READ)(b, &chunk) : p->ReadProperties(chunk);
        const int depth = chunk.m_depth;
        chunk.Close();
        return F("ReadProperties %d -> %d depth %d ", li, int(r), depth) + Hex(w.out);
    }
    case OP_WRITE: {
        const std::string file = F("dp_write%d.bin", index);
        C_chunk chunk;
        chunk.Open(file.c_str(), true);
        chunk.Begin(0xAE40);
        const bool r = o ? OriginalAt<T_DpChunk>(O_DP_WRITE)(b, &chunk) : p->WriteProperties(chunk);
        chunk.Ascend();
        chunk.Close();
        std::string bytes;
        FileText(file, bytes);
        return F("WriteProperties %d -> %d ", li, int(r)) + Hex(bytes);
    }
    case OP_COPY: {
        const int from = (li + (op.a & 1)) % g_dpCount;
        uint8_t *src = g_dp[g_side][from];
        if (o)
            OriginalAt<T_DpVoid>(O_DP_COPY)(b, src);
        else
            p->CopyFrom(reinterpret_cast<C_Actor *>(src));
        return F("CopyFrom %d %d", li, from);
    }
    case OP_START:
    case OP_STOP:
    case OP_RESTART: {
        const bool server = op.c & 1;
        const uint32_t at = op.kind == OP_START ? O_DP_START : op.kind == OP_STOP ? O_DP_STOP : O_DP_RESTART;
        if (o)
            OriginalAt<T_DpInt>(at)(b, server);
        else if (op.kind == OP_START)
            p->StartMission(server);
        else if (op.kind == OP_STOP)
            p->StopMission(server);
        else
            p->RestartMission(server);
        return F("%s %d %d", OP_KIND_NAMES[op.kind], li, int(server));
    }
    case OP_SET_STATE: {
        static const int states[] = {DOCUMENTS_WAITING, DOCUMENTS_DELIVERED, DOCUMENTS_HIDDEN, DOCUMENTS_STOPPED,
                                     DOCUMENTS_WAITING, DOCUMENTS_DELIVERED, 5, -1};
        const int state = states[op.a % 8];
        if (o)
            OriginalAt<T_DpInt>(O_DP_SET_STATE)(b, state);
        else
            p->SetState(state);
        return F("SetState %d %d", li, state);
    }
    case OP_DELIVER: {
        uint8_t *human = AHuman(op.a);
        if (!human)
            return "Deliver: no humans";
        const bool r = o ? OriginalAt<bool(TC *)(void *, void *)>(O_DP_DELIVER)(b, human)
                         : p->Deliver(reinterpret_cast<C_Human *>(human));
        return F("Deliver %d %s -> %d", li, NameOf(Ptr(human)).c_str(), int(r));
    }
    case OP_MESSAGE: {
        // The human's id, the item's uid (sign-extended from 16 bits); the kind takes none.
        g_bits[g_side].clear();
        g_bits[g_side].push_back(uint32_t(op.b % 12));
        g_bits[g_side].push_back(uint32_t(op.c % 3 == 0 ? 0xFFF0 + op.d % 16 : op.d * 37));
        if (o)
            OriginalAt<T_DpVoid>(O_DP_MESSAGE)(b, W().bitstream);
        else
            p->OnMessage(reinterpret_cast<C_BitStream *>(W().bitstream));
        return F("OnMessage %d", li);
    }
    case OP_NET_STATE: {
        if (op.a & 1) {
            if (o)
                OriginalAt<T_DpVoid>(O_DP_WRITE_STATE)(b, W().bitstream);
            else
                p->WriteState(reinterpret_cast<C_BitStream *>(W().bitstream));
            return F("WriteState %d", li);
        }
        g_bits[g_side].clear();
        g_bits[g_side].push_back(uint32_t(op.b % 4));
        if (o)
            OriginalAt<T_DpVoid>(O_DP_READ_STATE)(b, W().bitstream);
        else
            p->ReadState(reinterpret_cast<C_BitStream *>(W().bitstream));
        return F("ReadState %d %d", li, op.b % 4);
    }
    default: {
        const std::string file = F("dp_save%d.sav", index);
        C_chunk save;
        save.Open(file.c_str(), true);
        save.Begin(0x2000);
        const bool rs = o ? OriginalAt<T_DpChunk>(O_DP_SAVE)(b, &save) : p->SaveGame(save);
        save.Ascend();
        save.Begin(0x3001);
        save.Write(int(7));
        save.Ascend();
        save.Close();
        std::string bytes;
        FileText(file, bytes);
        // (Loaded back now and then (into this one or the other): its file, or a made one: another state, none, two,
        // a foreign chunk (entered and not left) before the state.)
        bool rl = false;
        const int load = op.c % 4;
        uint8_t *into = g_dp[g_side][(li + (op.d & 1)) % g_dpCount];
        int depth = 0;
        if (load) {
            std::string name = file;
            if (load >= 2) {
                S_Writer w;
                w.Begin(0x2000);
                static const int states[] = {0, 1, 2, 3, 1, 7};
                const int shape = op.b % 5;
                // (A foreign chunk holding the state or an empty chunk: the original's loop runs until the rest is
                // exactly 0, so any other contents (a value entered as a chunk) never end it.)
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
                name = F("dp_made%d.sav", index);
                g_overrides[Lower(name)] = w.out;
            }
            C_chunk chunk;
            chunk.Open(name.c_str(), false);
            uint16_t id;
            chunk.Descend(id);
            rl = o ? OriginalAt<T_DpChunk>(O_DP_LOAD)(into, &chunk) : reinterpret_cast<C_DocumentPlace *>(into)->LoadGame(chunk);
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
            std::printf("dp_diff: HANG in %s (%s) at %08lx (base %p), stack:", g_current.c_str(), g_case, ctx.Eip,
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
// The texts (each side's g_texts emptied, then the names' and the items' texts added; 77 and 9999 left out).
void SetTexts()
{
    static const int ids[] = {0x4E7, 0x1B8B, 2000, 2001};
    static const char *const texts[] = {"Documents place", "Deliver the documents", "Documents", "Papers"};
    for (int k = 0; k < 4; ++k) {
        if (g_side)
            OriginalAt<bool(TC *)(void *, int, const char *, bool)>(O_TEXTS_ADD)(OriginalAt<void *>(O_TEXTS), ids[k], texts[k],
                                                                                  false);
        else
            g_texts.Add(ids[k], texts[k], false);
    }
}
void ClearTexts()
{
    if (g_side)
        OriginalAt<void(__fastcall *)(void *)>(O_TEXTS_CLEAR)(OriginalAt<void *>(O_TEXTS));
    else
        g_texts.Clear();
}
// The item definitions (each side's: the text id at +0x14), the original's table entries cleared after.
void SetItemDefs(bool on)
{
    for (int k = 0; k < 3; ++k) {
        const int type = ITEM_TYPES[k];
        uint8_t *def = nullptr;
        if (on) {
            def = Block(0x200);
            Name(def, F("def %d", type));
            if (g_side)
                Mut<int>(def, 0x14) = ITEM_TEXTS[k];
            else
                reinterpret_cast<C_ItemDef *>(def)->m_textId = ITEM_TEXTS[k];
        }
        if (g_side)
            OriginalAt<uint8_t **>(O_ITEM_DEFS)[type] = def;
        else
            g_portDefs[type] = reinterpret_cast<C_ItemDef *>(def);
    }
}
int g_dpShow;
void RunDpCase(const S_DpCase &c)
{
    g_caseStart = GetTickCount();
    ++g_dpCases;
    g_holdFrees = true;
    g_current = F("case %d", g_dpCases);
    const uint32_t worldSeed = U32(), fakeBase = U32(), randSeed = U32();
    g_dpCount = int(c.places.size());
    g_noItemEvery = c.noItemEvery;
    g_noHumanEvery = c.noHumanEvery;
    S_Result r;
    for (int side = 1; side >= 0; --side) {
        g_side = side;
        FreeWorld(side);
        g_bits[side].clear();
        BuildWorld(side, worldSeed);
        g_itemsMade[side] = 0;
        uint8_t *sector = *reinterpret_cast<uint8_t **>(W().scene + 0x1F8);
        g_itemModel[side] = Child(nullptr, FRAME_MODEL, "documents model", nullptr);
        SetTexts();
        SetItemDefs(true);
        for (int i = 0; i < g_dpCount; ++i) {
            const S_DpPlace &l = c.places[size_t(i)];
            uint8_t *frame = Child(sector, FRAME_MODEL, F("place%d", i), nullptr);
            AsFrame(frame)->m_localMatrix.m[3][0] = l.x;
            AsFrame(frame)->m_localMatrix.m[3][1] = l.y;
            AsFrame(frame)->m_localMatrix.m[3][2] = l.z;
            g_dpFrame[side][i] = frame;
        }
        SetRole(c.role);
        g_fakeBase = fakeBase;
        g_fakeCount = 0;
        g_nextHandle = 1;
        std::srand(randSeed);
        g_log[side].clear();
        std::vector<std::string> &out = side ? r.orig : r.port;
        g_case = SIDE_NAMES[side];
        for (int i = 0; i < g_dpCount; ++i) {
            uint8_t *b;
            if (side) {
                b = Block(PLACE_BYTES + 16);
                OriginalAt<T_Void>(O_DP_CTOR)(b);
                Mut<uint8_t *>(b, O_ACTOR_FRAME) = g_dpFrame[1][i];
            } else {
                b = Block(sizeof(C_DocumentPlace) + 16);
                new (b) C_DocumentPlace();
                reinterpret_cast<C_DocumentPlace *>(b)->m_frame = AsFrame(g_dpFrame[0][i]);
            }
            g_dp[side][i] = b;
            Name(b, F("place %d", i));
            const S_DpPlace &l = c.places[size_t(i)];
            if (side)
                Mut<S_vector4>(b, O_ACTOR_POSITION) = {l.x, l.y, l.z, 1.0f};
            else
                reinterpret_cast<C_DocumentPlace *>(b)->m_position = {l.x, l.y, l.z, 1.0f};
        }
        for (const std::string &s : g_log[side])
            out.push_back("call " + s);
        g_log[side].clear();
        for (const std::string &s : DpsState())
            out.push_back(s);
        static const int trace = std::getenv("HD2_DP_TRACE") ? std::atoi(std::getenv("HD2_DP_TRACE")) : -1;
        for (size_t i = 0; i < c.ops.size(); ++i) {
            ++g_opCounts[c.ops[i].kind];
            if (trace == g_dpCases)
                std::printf("trace %s op %d kind %s a %d b %d c %d d %d\n", SIDE_NAMES[side], int(i), OP_KIND_NAMES[c.ops[i].kind],
                            c.ops[i].a, c.ops[i].b, c.ops[i].c, c.ops[i].d);
            out.push_back(RunDpOp(c.ops[i], int(i)));
            for (const std::string &s : g_log[side])
                out.push_back("  call " + s);
            g_log[side].clear();
            for (const std::string &s : DpsState())
                out.push_back("  " + s);
        }
        // The end: stopped and destroyed.
        for (int i = 0; i < g_dpCount; ++i) {
            uint8_t *b = g_dp[side][i];
            if (side) {
                OriginalAt<T_DpInt>(O_DP_STOP)(b, 1);
                OriginalAt<T_Void>(O_DP_DTOR)(b);
            } else {
                PortDp(i)->StopMission(true);
                // (The port's fix releases documents a missing StopMission left; the original leaks them.)
                g_extraQuiet.insert("I3D_frame::Release");
                PortDp(i)->~C_DocumentPlace();
                g_extraQuiet.erase("I3D_frame::Release");
            }
        }
        if (side) {
            void *made = OriginalAt<void *(TC *)(void *)>(O_DP_CREATE)(OriginalAt<void *>(O_DP_CREATOR));
            Name(made, "created place");
            out.push_back(F("created type %d state %d item %d", At<int>(made, 0x18), At<int>(made, 0x148), At<int>(made, 0x98)));
            OriginalAt<void(TC *)(void *, void *)>(O_DP_DESTROY)(OriginalAt<void *>(O_DP_CREATOR), made);
        } else {
            C_ActorCreator *creator = g_actorCreators[ACTOR_DOCUMENT_PLACE];
            C_Actor *made = creator->Create();
            Name(made, "created place");
            const auto *d = static_cast<const C_DocumentPlace *>(made);
            out.push_back(F("created type %d state %d item %d", int(made->GetType()), d->m_state, d->m_itemId));
            creator->Destroy(made);
        }
        g_case = "";
        for (const std::string &s : g_log[side])
            out.push_back("call " + s);
        g_log[side].clear();
        SetItemDefs(false);
        ClearTexts();
        for (int i = 0; i < MAX_PLACES; ++i)
            g_dp[side][i] = nullptr;
    }
    static const int only = std::getenv("HD2_DP_ONLY") ? std::atoi(std::getenv("HD2_DP_ONLY")) : 0;
    if (g_dpShow && (!only || only == g_dpCases)) {
        std::printf("%s\n", g_current.c_str());
        for (const std::string &s : r.port)
            std::printf("  %s\n", s.c_str());
        if (g_dpShow == 2)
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

void SetUpDp()
{
    SetUpCmd();
    SetUpDpAnswers();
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
    std::puts("dp_diff: main");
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
        std::printf("dp_diff: no original executable (HD2_ORIGINAL_EXE): nothing to compare with\n");
        return 1;
    }
    _controlfp(0x00020000u, 0x00030000u);                       // _PC_24, _MCW_PC: the game's precision
    if (const char *s = std::getenv("HD2_DP_SEED"))
        g_seed = uint32_t(std::strtoul(s, nullptr, 10)) | 1;
    if (const char *s = std::getenv("HD2_DP_SHOW"))
        g_dpShow = std::atoi(s) ? std::atoi(s) : 1;
    int cases = std::getenv("HD2_DP_QUICK") ? 300 : 1500;
    if (const char *s = std::getenv("HD2_DP_CASES"))
        cases = std::atoi(s);
    new (&reinterpret_cast<C_game *>(g_portGameBuf)->m_missionName) C_str();
    SetUp();
    SetUpDp();
    SetMission("AFRICA1");
    DuplicateHandle(GetCurrentProcess(), GetCurrentThread(), GetCurrentProcess(), &g_mainThread, 0, FALSE, DUPLICATE_SAME_ACCESS);
    CreateThread(nullptr, 0, Watchdog, nullptr, 0, nullptr);
    for (int n = 0; n < cases; ++n)
        RunDpCase(RandomDpCase());
    std::string ops;
    for (int i = 0; i < OP_KINDS; ++i)
        ops += F("%s%s %d", i ? ", " : "", OP_KIND_NAMES[i], g_opCounts[i]);
    std::printf("dp_diff: %d cases (%s), %d calls logged, %d skipped (overruns), %d checks, %d failures\n", g_dpCases,
                ops.c_str(), g_calls[0], g_overruns, checks, failures);
    return failures != 0;
}
