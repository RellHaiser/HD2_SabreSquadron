// Periodic links part 1: the actors' proximity pairs checked less often the farther apart (game/periodic_links.cpp, the
// original's 0x006e0080..0x006e0f40, its object at 0x008aee64) against the original executable's. cmd_diff.cpp's world,
// fakes and call logger are included (CMD_DIFF_NO_MAIN); the links' calls go through pl_calls.s / pl_calls.inc
// (gen_cmd_calls.py pl): C_Human::OnProximity logged on both sides, the actors module's GetActorById answered from the
// case. The port's source is included here (its object is the file's own): the mutation runner rebuilds this file in
// its place (MUT_WRAPPER pl_diff.cpp). The original's object is constructed once (its static initialiser never ran).
//
// Each case builds the same world on each side (cmd_diff's) and a few actors on frames of their own: humans, cars, MP
// zones (the two vehicle kinds), doors and radios; their frames' places and the actors' own positions (the update reads
// the frames' world places the first time, the positions after), the same or apart. Then a sequence of operations: Add
// (an actor, a rate index 0..4), Remove (an id in use, a hole, -1, past the end), SetRate, Tick (one to forty 100 ms
// ticks, the actors moved between), Clear, saved and loaded, and loads of made bytes. After each the answer, every
// entry (its actor, rate), every bucket's timer, period and links (the pair, within) and every call made into the game
// and the engine are compared. MinGW; build_pl.bat; runs pl_diff.exe ("pl_diff: N checks, 0 failures"). Env:
// HD2_PL_CASES (default 1,500; HD2_PL_QUICK: 300), HD2_PL_SEED, HD2_PL_SHOW (1: the port's lines; 2: both), HD2_PL_ONLY
// (the case shown).
#define HARNESS_NAME "pl_diff"
#define CMD_CALLS_INC "pl_calls.inc"
#define CMD_DIFF_NO_MAIN
#include "cmd_diff.cpp"

#include <functional>

#define private public
#define protected public
#include "common/chunk.h"
#include "game/periodic_links.cpp"
#undef protected
#undef private

// ---- the port's side of what the links call and the test provides ----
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
int __cdecl O_Atexit(void *) { return 0; }

constexpr uint32_t O_LINKS = 0x008aee64, O_CTOR = 0x006e0480, O_ADD = 0x006e0080, O_REMOVE = 0x006e0220,
                   O_SET_RATE = 0x006e03a0, O_TICK = 0x006e0b30, O_CLEAR = 0x006e0b90, O_SAVE = 0x006e0c60,
                   O_LOAD = 0x006e0f40;
using T_PlVoid = void(OT *)(void *);
using T_PlAdd = int(OT *)(void *, C_Actor *, int);
using T_PlInt = void(OT *)(void *, int);
using T_PlInt2 = void(OT *)(void *, int, int);
using T_PlChunk = uint32_t(OT *)(void *, void *);
void *OLinks() { return reinterpret_cast<void *>(O_LINKS); }

std::string Hex(const std::string &bytes)
{
    std::string hex;
    for (unsigned char ch : bytes)
        hex += F("%02x", ch);
    return hex;
}

// ---- one case ----
struct S_PlActor {
    int type = ACTOR_HUMAN;
    S_vector framePos, pos;                             // (the frame's world place; the actor's own position)
};
enum { OP_ADD, OP_REMOVE, OP_SET_RATE, OP_TICK, OP_MOVE, OP_CLEAR, OP_SAVE_LOAD, OP_LOAD_MADE, OP_KINDS };
struct S_PlOp {
    int kind = OP_TICK;
    int actor = 0;                                      // (Add, Move)
    int id = 0;                                         // (Remove, SetRate)
    int rate = 0;                                       // (Add, SetRate: the index)
    int ticks = 1;
    S_vector framePos, pos;                             // (Move)
    bool moveFrame = false, movePos = false;
    uint32_t made = 0;                                  // (the made loads: their bytes' seed)
};
struct S_PlCase {
    std::vector<S_PlActor> actors;
    std::vector<S_PlOp> ops;
    uint32_t role = 0;                                  // (0: the world's)
};
int g_plCases, g_plOps, g_plCalls;

float Coord(float spread) { return float(I(int(-spread * 4), int(spread * 4))) * 0.25f; }
S_vector Near(float spread) { return S_vector(Coord(spread), Coord(spread) * 0.25f, Coord(spread)); }

// Places that make the distances interesting: exactly at the reaches (5, 7.5, 10) or a hair off, at the buckets'
// edges, the same place, far away.
S_vector Place(const S_PlCase &c, float spread)
{
    if (!c.actors.empty() && P(0.5)) {
        const S_PlActor &other = c.actors[size_t(I(0, int(c.actors.size()) - 1))];
        static const float distances[] = {0.0f, 1.0f, 4.999f, 5.0f, 5.001f, 7.5f, 7.51f, 10.0f, 10.01f, 2.5f, 15.0f,
                                          25.0f, 55.0f, 105.0f, 205.0f, 405.0f, 1e5f};
        const float d = distances[I(0, 16)] + (P(0.3) ? Coord(1.0f) : 0.0f);
        const int axis = I(0, 2);
        S_vector p = P(0.5) ? other.framePos : other.pos;
        if (P(0.05))                                    // (a square of exactly 1.5)
            return S_vector(p.x + 1.0f, p.y + 0.5f, p.z + 0.5f);
        (&p.x)[axis] += P(0.5) ? d : -d;
        return p;
    }
    return Near(spread);
}

S_PlCase RandomPlCase()
{
    S_PlCase c;
    const int count = P(0.1) ? I(12, 30) : I(1, 8);
    const float spread = P(0.5) ? 8.0f : 60.0f;
    for (int n = 0; n < count; ++n) {
        S_PlActor a;
        static const int types[] = {ACTOR_HUMAN, ACTOR_HUMAN, ACTOR_HUMAN, ACTOR_HUMAN, ACTOR_CAR, ACTOR_MP_ZONE,
                                    ACTOR_DOOR, ACTOR_RADIO};
        a.type = types[I(0, 7)];
        a.framePos = Place(c, spread);
        a.pos = P(0.6) ? a.framePos : Place(c, spread);
        c.actors.push_back(a);
    }
    c.role = P(0.85) ? 0u : uint32_t(GAME_ROLE_CLIENT);
    const bool server = c.role == 0;
    // The ids as the links give them (the generator's own model): holes kept out of what the original crashes on.
    std::vector<int> entries;                           // (the actor, -1 a hole)
    bool made = false;                                  // (after a made load: no removes, the model not kept)
    for (int n = I(1, 24); n > 0; --n) {
        S_PlOp op;
        op.kind = entries.empty() && P(0.7) ? OP_ADD : I(0, OP_KINDS - 1);
        if (op.kind == OP_ADD || (op.kind == OP_TICK && P(0.3)))
            op.kind = OP_ADD;
        int holes = 0;
        for (int e : entries)
            holes += e == -1;
        op.actor = I(0, int(c.actors.size()) - 1);
        op.rate = P(0.7) ? (P(0.5) ? 0 : 3) : I(0, 4);
        op.ticks = P(0.5) ? I(1, 4) : I(1, 40);
        op.made = U32();
        if (op.kind == OP_ADD) {
            // (A vehicle beside a hole: the original reads the hole's actor and crashes.)
            const int type = c.actors[size_t(op.actor)].type;
            if ((type == ACTOR_CAR || type == ACTOR_MP_ZONE) && holes > 1)
                op.kind = OP_TICK;
            else if (server && entries.size() < 60) {
                size_t id = 0;
                while (id < entries.size() && entries[id] != -1)
                    ++id;
                if (id < entries.size())
                    entries[id] = op.actor;
                else
                    entries.push_back(op.actor);
            }
        }
        if (op.kind == OP_REMOVE && made)
            op.kind = OP_SET_RATE;
        if (op.kind == OP_REMOVE || op.kind == OP_SET_RATE) {
            op.id = entries.empty() || P(0.15) ? (P(0.5) ? -1 : I(0, 70)) : I(0, int(entries.size()) - 1);
            if (op.kind == OP_REMOVE && server && op.id >= 0 && size_t(op.id) < entries.size()) {
                entries[size_t(op.id)] = -1;
                while (!entries.empty() && entries.back() == -1)
                    entries.pop_back();
            }
        }
        if (op.kind == OP_MOVE) {
            op.moveFrame = P(0.6);
            op.movePos = !op.moveFrame || P(0.5);
            op.framePos = Place(c, spread);
            op.pos = P(0.5) ? op.framePos : Place(c, spread);
        }
        if (op.kind == OP_CLEAR)
            entries.clear();
        // (A save with holes: the original's crashes on them.)
        if (op.kind == OP_SAVE_LOAD && holes)
            op.kind = OP_TICK;
        if (op.kind == OP_LOAD_MADE)
            made = true;
        c.ops.push_back(op);
    }
    return c;
}

// ---- the actors on one side ----
struct S_PlBuilt {
    uint8_t *frame = nullptr;
    uint8_t *actor = nullptr;
};
std::vector<S_PlBuilt> g_plBuilt[2];
std::map<int, uint8_t *> g_actorById[2];
void **ActorVtable()
{
    static void **vt[2];
    if (!vt[g_side])
        vt[g_side] = GameVtable("C_Actor", VirtualSlots("C_Actor::", g_side != 0));
    return vt[g_side];
}
void PlaceFrame(uint8_t *frame, const S_vector &pos)
{
    I3D_frame *f = AsFrame(frame);
    f->m_localMatrix.m[3][0] = pos.x;
    f->m_localMatrix.m[3][1] = pos.y;
    f->m_localMatrix.m[3][2] = pos.z;
    f->m_frameFlags &= ~uint32_t(0x20);                 // (the world matrix to be made)
}
void PlaceActor(uint8_t *a, const S_vector &pos)
{
    S_vector4 &p = g_side ? *reinterpret_cast<S_vector4 *>(a + 0x30) : reinterpret_cast<C_Actor *>(a)->m_position;
    p.x = pos.x;
    p.y = pos.y;
    p.z = pos.z;
    p.w = 1.0f;
}
void BuildActors(const S_PlCase &c)
{
    std::vector<S_PlBuilt> &out = g_plBuilt[g_side];
    out.clear();
    g_actorById[g_side].clear();
    for (size_t i = 0; i < c.actors.size(); ++i) {
        const S_PlActor &t = c.actors[i];
        S_PlBuilt b;
        const std::string name = F("thing%d", int(i));
        b.frame = NewFrame(FRAME_DUMMY, name);
        AsFrame(b.frame)->m_name = W().frames.back().name.c_str();
        PlaceFrame(b.frame, t.framePos);
        b.actor = Block(ActorBytes(t.type));
        *reinterpret_cast<void ***>(b.actor) = ActorVtable();
        Name(b.actor, "actor " + name);
        const int netId = 100 + int(i);
        if (g_side) {
            *reinterpret_cast<int *>(b.actor + 0x18) = t.type;
            *reinterpret_cast<uint8_t **>(b.actor + 0x20) = b.frame;
            *reinterpret_cast<int *>(b.actor + 0x10) = netId;
        } else {
            C_Actor *p = reinterpret_cast<C_Actor *>(b.actor);
            p->m_type = E_ActorType(t.type);
            p->m_frame = AsFrame(b.frame);
            p->m_netId = netId;
        }
        PlaceActor(b.actor, t.pos);
        g_actorById[g_side][netId] = b.actor;
        out.push_back(b);
    }
}

void SetUpPlAnswers()
{
    g_answers["C_ActorsModule::GetActorById"] = [](const std::vector<uint32_t> &a) {
        auto it = g_actorById[g_side].find(int(a[1]));
        return reinterpret_cast<uint32_t>(it != g_actorById[g_side].end() ? it->second : nullptr);
    };
}

// ---- the links on each side ----
std::string LinksText()
{
    std::string s = "entries";
    if (g_side) {
        const uint8_t *o = static_cast<const uint8_t *>(OLinks());
        const uint32_t *first = *reinterpret_cast<uint32_t *const *>(o + 0x14), *last = *reinterpret_cast<uint32_t *const *>(o + 0x18);
        for (const uint32_t *p = first; p && p != last; ++p) {
            if (!*p) {
                s += " hole";
                continue;
            }
            const uint32_t *e = reinterpret_cast<const uint32_t *>(*p);
            float rate;
            std::memcpy(&rate, &e[1], 4);
            s += " [" + NameOf(e[0]) + " " + FloatText(rate) + "]";
        }
        const uint32_t *bFirst = *reinterpret_cast<uint32_t *const *>(o + 0x4), *bLast = *reinterpret_cast<uint32_t *const *>(o + 0x8);
        for (const uint32_t *p = bFirst; p && p != bLast; ++p) {
            const int32_t *b = reinterpret_cast<const int32_t *>(*p);
            s += F(" | %d %d:", b[0], b[1]);
            const uint8_t *const *lFirst = reinterpret_cast<const uint8_t *const *>(b[3]);
            const uint8_t *const *lLast = reinterpret_cast<const uint8_t *const *>(b[4]);
            for (const uint8_t *const *l = lFirst; l && l != lLast; ++l)
                s += F(" %d-%d%s", (*l)[0], (*l)[1], (*l)[2] ? "*" : "");
        }
        return s;
    }
    for (const S_Entry *e : ::s_links.m_entries)
        s += e ? " [" + NameOf(reinterpret_cast<uint32_t>(e->actor)) + " " + FloatText(e->rate) + "]" : std::string(" hole");
    for (const S_Bucket *b : ::s_links.m_buckets) {
        s += F(" | %d %d:", b->timer, b->period);
        for (const S_Link *l : b->links)
            s += F(" %d-%d%s", l->first, l->second, l->within ? "*" : "");
    }
    return s;
}
// A new case: no links, the buckets' timers and periods as the constructors leave them.
void ResetLinks()
{
    if (g_side) {
        OriginalAt<T_PlVoid>(O_CLEAR)(OLinks());
        const uint8_t *o = static_cast<const uint8_t *>(OLinks());
        const uint32_t *bFirst = *reinterpret_cast<uint32_t *const *>(o + 0x4), *bLast = *reinterpret_cast<uint32_t *const *>(o + 0x8);
        int i = 0;
        for (const uint32_t *p = bFirst; p != bLast; ++p, ++i) {
            int32_t *b = reinterpret_cast<int32_t *>(*p);
            b[1] = 100 << i;
            b[0] = b[1] + 100 * i;
        }
    } else {
        ::s_links.Clear();
        int i = 0;
        for (S_Bucket *b : ::s_links.m_buckets) {
            b->period = 100 << i;
            b->timer = b->period + 100 * i;
            ++i;
        }
    }
}

// Loads a file of these bytes (the links' chunk, then 0x3000); the answer, the depth after, the chunk that follows.
std::string LoadBytes(const std::string &file, const std::string &bytes)
{
    g_overrides[Lower(file)] = bytes;
    C_chunk in;
    in.Open(file.c_str(), false);
    uint16_t outer = 0;
    if (bytes.size() >= 6 && bytes[0] == 0x00 && bytes[1] == 0x20)
        in.Descend(outer);
    const uint32_t r = g_side ? OriginalAt<T_PlChunk>(O_LOAD)(OLinks(), &in) & 0xFF : uint32_t(PeriodicLinks_Load(in));
    const int depth = in.m_depth;
    uint16_t after = 0;
    in.Descend(after);
    in.Close();
    return F("-> %d depth %d next %04x bytes ", int(r), depth, unsigned(after)) + Hex(bytes);
}
std::string SaveLoad(int index)
{
    const std::string file = F("pl_save%d.sav", index);
    C_chunk out;
    out.Open(file.c_str(), true);
    const uint32_t r = g_side ? OriginalAt<T_PlChunk>(O_SAVE)(OLinks(), &out) & 0xFF : uint32_t(PeriodicLinks_Save(out));
    out.Begin(0x3000);
    out.Write(int(7));
    out.Ascend();
    out.Close();
    std::string bytes;
    FileText(file, bytes);
    return F("saved %d load ", int(r)) + LoadBytes(file, bytes);
}

// ---- made save data ----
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
    void Int(int v) { Raw(&v, 4); }
    void Float(float f) { Raw(&f, 4); }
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
// Entries of the case's actors (every one there: an entry without its actor crashes the original's next update), the
// buckets' timers (multiples of 100 or not, 0), periods and links between the entries, now and then a foreign chunk.
std::string MadeBytes(uint32_t seed, int actors)
{
    S_MadeRng r{seed | 1};
    S_Writer w;
    if (r.P(0.05))
        return std::string();                           // (an empty file: the first Descend fails)
    w.Begin(r.P(0.05) ? 0x17EC : 0x17EB);
    const int entries = r.I(0, std::min(actors, 6));
    std::vector<int> order;
    for (int i = 0; i < entries; ++i)
        order.push_back(r.I(0, actors - 1));
    for (size_t i = 0; i <= order.size(); ++i) {
        if (r.P(0.1)) {
            w.Begin(999);
            w.Int(1);
            w.End();
        }
        if (i == order.size())
            break;
        w.Begin(1000);
        w.Int(100 + order[i]);
        static const float rates[] = {5.0f, 20.0f, 0.0f, 25.0f, 1.0f};
        w.Float(rates[r.I(0, 4)]);
        w.End();
    }
    if (!r.P(0.1) && entries > 0) {
        w.Begin(2000);
        for (int b = 0; b < 10; ++b) {
            const int period = r.P(0.8) ? 100 << b : 100 * r.I(1, 20);
            const int timer = r.P(0.7) ? period + 100 * b : r.P(0.5) ? 100 * r.I(0, 30) : r.I(1, 999);
            w.Int(timer);
            w.Int(period);
            const int links = entries > 1 ? r.I(0, 3) : 0;
            w.Int(links);
            for (int k = 0; k < links; ++k) {
                uint8_t a = uint8_t(r.I(0, entries - 1)), bb = uint8_t(r.I(0, entries - 1));
                if (a == bb)
                    bb = uint8_t((a + 1) % entries);
                if (a > bb)
                    std::swap(a, bb);
                const uint8_t within = uint8_t(r.I(0, 1));
                w.Raw(&a, 1);
                w.Raw(&bb, 1);
                w.Raw(&within, 1);
            }
        }
        w.End();
    }
    if (r.P(0.1)) {
        // (Cut short: the chunk claims 6 bytes more than the file has, its last a foreign one; the loop's Descend fails
        // at the end. Not after an entry or the buckets: those the original handles again from stale locals.)
        w.Begin(999);
        w.Int(2);
        w.End();
        w.End();
        uint32_t size;
        std::memcpy(&size, &w.out[2], 4);
        size += 6;
        std::memcpy(&w.out[2], &size, 4);
        // (In a chunk of its own, loaded from inside it: past the failure the original ascends out of that one too.)
        S_Writer outer;
        outer.Begin(0x2000);
        outer.out += w.out;
        outer.End();
        return outer.out;
    }
    w.End();
    w.Begin(0x3000);
    w.Int(7);
    w.End();
    return w.out;
}

std::string RunOp(const S_PlOp &op, int index)
{
    const bool o = g_side != 0;
    std::vector<S_PlBuilt> &built = g_plBuilt[g_side];
    switch (op.kind) {
    case OP_ADD: {
        C_Actor *a = reinterpret_cast<C_Actor *>(built[size_t(op.actor)].actor);
        const int r = o ? OriginalAt<T_PlAdd>(O_ADD)(OLinks(), a, op.rate) : PeriodicLinks_Add(a, op.rate);
        return F("Add %d %d -> %d", op.actor, op.rate, r);
    }
    case OP_REMOVE:
        if (o)
            OriginalAt<T_PlInt>(O_REMOVE)(OLinks(), op.id);
        else
            PeriodicLinks_Remove(op.id);
        return F("Remove %d", op.id);
    case OP_SET_RATE:
        if (o)
            OriginalAt<T_PlInt2>(O_SET_RATE)(OLinks(), op.id, op.rate);
        else
            PeriodicLinks_SetRate(op.id, op.rate);
        return F("SetRate %d %d", op.id, op.rate);
    case OP_TICK:
        for (int t = 0; t < op.ticks; ++t) {
            if (o)
                OriginalAt<T_PlVoid>(O_TICK)(OLinks());
            else
                PeriodicLinks_Tick();
        }
        return F("Tick %d", op.ticks);
    case OP_MOVE: {
        const S_PlBuilt &b = built[size_t(op.actor)];
        if (op.moveFrame)
            PlaceFrame(b.frame, op.framePos);
        if (op.movePos)
            PlaceActor(b.actor, op.pos);
        return F("Move %d frame %d pos %d", op.actor, int(op.moveFrame), int(op.movePos));
    }
    case OP_CLEAR:
        if (o)
            OriginalAt<T_PlVoid>(O_CLEAR)(OLinks());
        else
            PeriodicLinks_Clear();
        return "Clear";
    case OP_SAVE_LOAD:
        return "SaveLoad " + SaveLoad(index);
    default:
        return "LoadMade " + LoadBytes(F("pl_made%d.sav", index), MadeBytes(op.made, int(built.size())));
    }
}

// OnProximity's two flags: the original passes bucket numbers as them, the port bools; the original's OnProximity tests
// each whole dword for 0 (005a83f7, 005a8435): compared as 0 or not.
std::string ProximityFlags(const std::string &line)
{
    if (line.find("C_Human::OnProximity(") == std::string::npos)
        return line;
    const size_t close = line.rfind(')'), second = line.rfind(", ", close), first = line.rfind(", ", second - 1);
    if (close == std::string::npos || second == std::string::npos || first == std::string::npos)
        return line;
    const int a = std::atoi(line.c_str() + first + 2), b = std::atoi(line.c_str() + second + 2);
    return line.substr(0, first) + F(", %d, %d", a != 0, b != 0) + line.substr(close);
}

volatile DWORD g_caseStart;
DWORD WINAPI Watchdog(void *)
{
    for (;;) {
        Sleep(1000);
        const DWORD start = g_caseStart;
        if (start && GetTickCount() - start > 60000) {
            std::printf("pl_diff: HANG in %s (%s)\n", g_current.c_str(), g_case);
            std::fflush(stdout);
            ExitProcess(4);
        }
    }
}
int g_plShow;
void RunPlCase(const S_PlCase &c)
{
    g_caseStart = GetTickCount();
    ++g_plCases;
    g_holdFrees = true;
    g_current = F("case %d", g_plCases);
    const uint32_t worldSeed = U32(), fakeBase = U32();
    S_Result r;
    for (int side = 1; side >= 0; --side) {
        g_side = side;
        FreeWorld(side);
        BuildWorld(side, worldSeed);
        BuildActors(c);
        if (c.role)
            SetRole(c.role);
        g_case = "";
        ResetLinks();
        g_fakeBase = fakeBase;
        g_fakeCount = 0;
        g_log[side].clear();
        std::vector<std::string> &out = side ? r.orig : r.port;
        g_case = SIDE_NAMES[side];
        std::string actors;
        for (const S_PlActor &a : c.actors)
            actors += F(" %d", a.type);
        out.push_back("actors" + actors);
        for (size_t k = 0; k < c.ops.size(); ++k) {
            ++g_plOps;
            out.push_back(RunOp(c.ops[k], int(k)));
            for (const std::string &s : g_log[side])
                out.push_back("  call " + ProximityFlags(s));
            g_log[side].clear();
            out.push_back("  " + LinksText());
        }
        g_case = "";
        ResetLinks();
        g_log[side].clear();
    }
    for (const std::string &s : r.port)
        if (s.find("OnProximity") != std::string::npos)
            ++g_plCalls;
    static const int only = std::getenv("HD2_PL_ONLY") ? std::atoi(std::getenv("HD2_PL_ONLY")) : 0;
    if (g_plShow && (!only || only == g_plCases)) {
        std::printf("%s\n", g_current.c_str());
        for (const std::string &s : r.port)
            std::printf("  %s\n", s.c_str());
        if (g_plShow == 2)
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

void SetUpPl()
{
    SetUpCmd();
    SetUpPlAnswers();
    const struct {
        uint32_t at;
        const void *to;
    } redirects[] = {
        {0x007e52d8, reinterpret_cast<const void *>(&O_dbgPrintf)},
        {0x007e562e, reinterpret_cast<const void *>(&O_Atexit)},
        {0x007e53aa, reinterpret_cast<const void *>(&O_dtaOpenWrite)},
        {0x007e5398, reinterpret_cast<const void *>(&O_dtaSeek)},
        {0x007e5392, reinterpret_cast<const void *>(&O_dtaWrite)},
    };
    for (const auto &x : redirects)
        RedirectOriginal(x.at, x.to);
    // (The original's static initialiser never ran: its object made here.)
    OriginalAt<T_PlVoid>(O_CTOR)(OLinks());
    // The constructors' buckets compared once (each case then starts from the same).
    S_Result r;
    for (int side = 1; side >= 0; --side) {
        g_side = side;
        (side ? r.orig : r.port).push_back(LinksText());
    }
    Compare("the constructors' buckets", r);
}

}  // namespace H

int main()
{
    using namespace H;
    std::puts("pl_diff: main");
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
        std::printf("pl_diff: no original executable (HD2_ORIGINAL_EXE): nothing to compare with\n");
        return 1;
    }
    _controlfp(0x00020000u, 0x00030000u);                       // _PC_24, _MCW_PC: the game's precision
    if (const char *s = std::getenv("HD2_PL_SEED"))
        g_seed = uint32_t(std::strtoul(s, nullptr, 10)) | 1;
    if (const char *s = std::getenv("HD2_PL_SHOW"))
        g_plShow = std::atoi(s) ? std::atoi(s) : 1;
    int cases = std::getenv("HD2_PL_QUICK") ? 300 : 1500;
    if (const char *s = std::getenv("HD2_PL_CASES"))
        cases = std::atoi(s);
    new (&reinterpret_cast<C_game *>(g_portGameBuf)->m_missionName) C_str();
    SetUp();
    SetUpPl();
    SetMission("AFRICA1");
    CreateThread(nullptr, 0, Watchdog, nullptr, 0, nullptr);
    for (int n = 0; n < cases; ++n)
        RunPlCase(RandomPlCase());
    std::printf("pl_diff: %d cases, %d operations, %d proximity calls, %d calls logged, %d skipped (overruns), %d checks, %d failures\n",
                g_plCases, g_plOps, g_plCalls, g_calls[0], g_overruns, checks, failures);
    return failures != 0;
}
