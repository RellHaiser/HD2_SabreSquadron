// TS explosion part 1: the timed scripted explosions (game/ts_explosion.cpp, the original's 0x0060ed90..0x00610010)
// against the original executable's. cmd_diff.cpp's world, fakes and call logger are included (CMD_DIFF_NO_MAIN); the
// explosions' calls go through tx_calls.s / tx_calls.inc (gen_cmd_calls.py tx). The area damage (S_Explosion::Execute)
// is logged with its fields; the particles, the sounds, the scorch decal's projector and the texture are the test's.
// The sound requests' w is a stale local in the original (masked); the port releases the decal it takes out of the
// scene (the original leaks it), so the frames' Release is not logged here (the original calls none).
//
// Each case builds the same world on each side (cmd_diff's) and one or two explosions on dummies in the primary sector,
// makes them on each side (the original's by its constructor 0x0060ee50 in a block of 0xD0, given the port's defaults
// after it: it leaves the fields unset, the port's SetFrame and ReadProperties set them before use; the port's by its
// own) and runs the same random sequence of operations in the case's role: properties read (every delay, sound,
// range, damage, particle and joining; cut short now and then) and written, CopyFrom (another explosion, another
// actor), SetFrame, the mission's start (the texture loaded, refused, or none), stop and restart, Trigger, ticks (the
// server's countdown and explosion) and updates (the clients' countdown: its sound, the particles, the explosion's
// sound, the decal), the clients' message, the network state written and read, the saved game's calls (the file just
// written, made ones: foreign, unknown entries, some missing, scorched), the creator. After each operation the answer,
// every explosion's fields, its decal and texture and every call made into the game and the engine are compared (the
// explosions' and the sound requests' fields too); the saves' and the properties' bytes too.
// MinGW; build_tx.bat; runs tx_diff.exe ("tx_diff: N checks, 0 failures"). Env: HD2_TX_CASES (default 1,500;
// HD2_TX_QUICK: 300), HD2_TX_SEED, HD2_TX_SHOW (1: the port's lines; 2: both), HD2_TX_ONLY (the case shown),
// HD2_TX_TRACE (a case's operations as they start).
#define HARNESS_NAME "tx_diff"
#define CMD_CALLS_INC "tx_calls.inc"
#define CMD_DIFF_NO_MAIN
#include "cmd_diff.cpp"

#include <deque>
#include <functional>

#define private public
#define protected public
#include "common/chunk.h"
#include "game/ts_explosion.h"
#undef protected
#undef private

// ---- the port's side of what the explosions call and the test provides ----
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
// The actors' creators (the explosions' registers itself before main: a table of the test's).
static C_ActorCreator *g_creatorTable[ACTOR_TYPE_COUNT];
C_ActorCreator **g_actorCreators = g_creatorTable;
// The base's virtuals the explosion's vtable holds but the test never reaches.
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

// ---- the explosions ----
constexpr int MAX_EXPLOSIONS = 2;
constexpr uint32_t EXPLOSION_BYTES = 0xD0;
uint8_t *g_tx[2][MAX_EXPLOSIONS];
uint8_t *g_txFrame[2][MAX_EXPLOSIONS];
int g_txCount;
C_TSExplosion *PortTx(int i) { return reinterpret_cast<C_TSExplosion *>(g_tx[0][i]); }
constexpr uint32_t O_TX_CTOR = 0x0060ee50, O_TX_DTOR = 0x0060ee90, O_TX_SETFRAME = 0x0060eea0, O_TX_START = 0x0060eef0,
                   O_TX_STOP = 0x0060ef60, O_TX_WRITE = 0x0060efd0, O_TX_READ = 0x0060f110, O_TX_COPY = 0x0060f350,
                   O_TX_RESTART = 0x0060f3c0, O_TX_SAVE = 0x0060f420, O_TX_LOAD = 0x0060f640, O_TX_MESSAGE = 0x0060f970,
                   O_TX_WRITE_STATE = 0x0060f9a0, O_TX_READ_STATE = 0x0060f9c0, O_TX_TICK = 0x0060fab0,
                   O_TX_UPDATE = 0x0060fae0, O_TX_TRIGGER = 0x0060fb10;
constexpr uint32_t O_TX_CREATOR = 0x008aca38, O_TX_CREATE = 0x0060edc0, O_TX_DESTROY = 0x0060ee30;
// The original's actor fields the test sets: its frame, its position.
constexpr uint32_t O_ACTOR_FRAME = 0x20, O_ACTOR_POSITION = 0x30;

// The messages' words (ReadBits answers them in turn on each side).
std::deque<uint32_t> g_bits[2];
uint8_t *g_igraph[2];
// The case's: the texture loaded (0), refused (1) or none (2); the decal's sector found or not (every n-th none).
int g_texture = 0;
int g_noSectorEvery = 0;

void SetUpTxAnswers()
{
    // (The original's constructor calls the base's: the port's is not logged.)
    g_extraQuiet.insert("C_Actor::C_Actor");
    // (The port releases the decal it takes out of the scene; the original leaks it and releases no frame here.)
    g_extraQuiet.insert("I3D_frame::Release");
    g_answers["I3D_frame::SetOn"] = [](const std::vector<uint32_t> &a) {
        I3D_frame *f = reinterpret_cast<I3D_frame *>(a[0]);
        f->m_frameFlags = (a[1] & 0xFF) ? (f->m_frameFlags | 1u) : (f->m_frameFlags & ~1u);
        return 0u;
    };
    g_answers["I3D_frame::SetPos"] = [](const std::vector<uint32_t> &a) {
        I3D_frame *f = reinterpret_cast<I3D_frame *>(a[0]);
        const S_vector &pos = *reinterpret_cast<const S_vector *>(a[1]);
        f->m_localMatrix.m[3][0] = pos.x;
        f->m_localMatrix.m[3][1] = pos.y;
        f->m_localMatrix.m[3][2] = pos.z;
        f->m_frameFlags &= ~uint32_t(FRMFLAGS_SETPOS_CLEAR);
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
    // The decal: a projector visual, named in turn.
    g_answers["I3D_driver::CreateVisual"] = [](const std::vector<uint32_t> &) {
        uint8_t *b = NewFrame(FRAME_VISUAL, F("scorch%d", W().created++));
        *reinterpret_cast<void ***>(b) = EngineVtable("I3D_projector_visual");
        AsFrame(b)->m_name = W().frames.back().name.c_str();
        return Ptr(b);
    };
    // The decal's sector: the primary one, or none now and then.
    g_answers["I3D_scene::GetSector"] = [](const std::vector<uint32_t> &) {
        if (g_noSectorEvery && NextFake() % uint32_t(g_noSectorEvery) == 0)
            return 0u;
        return Ptr(*reinterpret_cast<uint8_t **>(W().scene + 0x1F8));
    };
    // The texture: loaded, refused or none (the case's).
    g_answers["GetIGraph"] = [](const std::vector<uint32_t> &) { return Ptr(g_igraph[g_side]); };
    g_extraQuiet.insert("GetIGraph");
    g_answers["IGraph::LoadTexture"] = [](const std::vector<uint32_t> &a) {
        if (g_texture == 1)
            return 1u;
        uint8_t *image = nullptr;
        if (g_texture == 0) {
            image = Block(0x40);
            *reinterpret_cast<void ***>(image) = EngineVtable("IImage");
            Name(image, F("image%d", W().created++));
        }
        if (a[4])
            *reinterpret_cast<uint8_t **>(a[4]) = image;
        return 0u;
    };
    // The sounds: a slot for most, -1 now and then.
    g_answers["C_SoundModule::Play"] = [](const std::vector<uint32_t> &) {
        const uint32_t r = NextFake() % 6;
        return r == 5 ? uint32_t(-1) : r;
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
}

// A sound request's w (the first braces' fourth word): a stale local in the original.
std::string MaskPlayW(const std::string &line)
{
    const size_t call = line.find("C_SoundModule::Play(");
    if (call == std::string::npos)
        return line;
    const size_t open = line.find('{', call);
    if (open == std::string::npos)
        return line;
    size_t at = open + 1;
    for (int word = 0; word < 3 && at != std::string::npos; ++word)
        at = line.find(' ', at) + 1;
    const size_t end = line.find_first_of(" }", at);
    return at == 0 || end == std::string::npos ? line : line.substr(0, at) + "-" + line.substr(end);
}

// ---- the compared state ----
std::string Fl(float f) { return FloatText(f); }
std::string FrameText(const I3D_frame *f)
{
    if (!f)
        return "none";
    return F("%s flags %08x at ", f->m_name ? f->m_name : "", f->m_frameFlags) + VectorText(Ptr(&f->m_localMatrix.m[3][0]), 3) +
           " parent " + NameOf(Ptr(f->m_parent));
}
std::vector<std::string> TxState(int i)
{
    std::vector<std::string> out;
    const uint8_t *b = g_tx[g_side][i];
    const C_TSExplosion *p = PortTx(i);
    const bool o = g_side != 0;
#define FIELD(T, member, off) (o ? At<T>(b, off) : T(p->member))
    out.push_back(F("tx%d flags %x countdown %d delay %d client %d server %d sound %d particles %d %d join %d texture %s frame %s", i,
                    FIELD(uint32_t, m_flags, 0x90), FIELD(int, m_countdownSound, 0x94), FIELD(int, m_delay, 0x98),
                    FIELD(int, m_clientTime, 0x9C), FIELD(int, m_serverTime, 0xA0), FIELD(int, m_explosionSound, 0xA4),
                    FIELD(int, m_particle, 0xB0), FIELD(int, m_particle2, 0xB4), FIELD(int, m_joinParticles, 0xB8),
                    NameOf(o ? At<uint32_t>(b, 0xC0) : Ptr(p->m_texture)).c_str(),
                    NameOf(o ? At<uint32_t>(b, O_ACTOR_FRAME) : Ptr(p->m_frame)).c_str()) +
                  " range " + Fl(FIELD(float, m_range, 0xA8)) + " damage " + Fl(FIELD(float, m_damage, 0xAC)));
    const I3D_frame *scorch = reinterpret_cast<const I3D_frame *>(o ? At<uint32_t>(b, 0xBC) : Ptr(p->m_scorch));
    out.push_back("  scorch " + FrameText(scorch) +
                  (scorch ? " scale " + VectorText(Ptr(&scorch->m_scale), 3) + " rot " + VectorText(Ptr(&scorch->m_rot), 4) : ""));
#undef FIELD
    return out;
}
std::vector<std::string> TxsState()
{
    std::vector<std::string> out;
    for (int i = 0; i < g_txCount; ++i)
        for (const std::string &s : TxState(i))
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
enum { OP_READ, OP_WRITE, OP_COPY, OP_SETFRAME, OP_START, OP_STOP, OP_RESTART, OP_TRIGGER, OP_TICK, OP_UPDATE, OP_MESSAGE,
       OP_NET_STATE, OP_SAVE_LOAD, OP_KINDS };
const char *const OP_KIND_NAMES[] = {"ReadProperties", "WriteProperties", "CopyFrom", "SetFrame", "Start", "Stop", "Restart",
                                     "Trigger", "Tick", "Update", "Message", "NetState", "SaveLoad"};
struct S_TxOp {
    int kind = 0;
    int tx = 0;
    int a = 0, b = 0, c = 0, d = 0;
};
struct S_TxPlace {
    float x = 0.0f, y = 0.0f, z = 0.0f;
};
struct S_TxCase {
    std::vector<S_TxPlace> places;
    std::vector<S_TxOp> ops;
    uint32_t role = GAME_ROLE_LOCAL;
    int texture = 0;
    int noSectorEvery = 0;
};
int g_txCases, g_opCounts[OP_KINDS];
const int FRAME_TIMES[] = {0, 16, 100, 33, 500, 1000, 2000, 999, 1001, 3000, 15000, 300};
S_TxCase RandomTxCase()
{
    S_TxCase c;
    const int count = P(0.6) ? 1 : 2;
    for (int i = 0; i < count; ++i) {
        S_TxPlace l;
        l.x = float(I(-20, 20)) * 0.5f + float(i) * 3.0f;
        l.y = float(I(-4, 4)) * 0.5f;
        l.z = float(I(-20, 20)) * 0.5f;
        c.places.push_back(l);
    }
    static const uint32_t roles[] = {GAME_ROLE_LOCAL, GAME_ROLE_SERVER, GAME_ROLE_CLIENT, GAME_ROLE_SERVER | GAME_ROLE_CLIENT};
    c.role = roles[I(0, 3)];
    c.texture = P(0.7) ? 0 : I(1, 2);
    c.noSectorEvery = P(0.7) ? 0 : I(2, 4);
    const int n = P(0.1) ? I(30, 80) : I(4, 30);
    for (int i = 0; i < n; ++i) {
        S_TxOp op;
        const int r = I(0, 99);
        op.kind = r < 6 ? OP_READ : r < 8 ? OP_WRITE : r < 11 ? OP_COPY : r < 13 ? OP_SETFRAME : r < 19 ? OP_START : r < 23 ? OP_STOP
                : r < 26 ? OP_RESTART : r < 34 ? OP_TRIGGER : r < 52 ? OP_TICK : r < 70 ? OP_UPDATE : r < 78 ? OP_MESSAGE
                : r < 86 ? OP_NET_STATE : OP_SAVE_LOAD;
        op.tx = I(0, count - 1);
        op.a = I(0, 1000);
        op.b = I(0, 1000);
        op.c = I(0, 1000);
        op.d = I(0, 1000);
        c.ops.push_back(op);
    }
    // SetFrame (the defaults), properties read, then started, mostly.
    for (int i = count; i-- > 0;) {
        if (P(0.9)) {
            S_TxOp start;
            start.kind = OP_START;
            start.tx = i;
            start.c = I(0, 3);
            c.ops.insert(c.ops.begin(), start);
        }
    }
    for (int i = count; i-- > 0;) {
        if (P(0.85)) {
            S_TxOp read;
            read.kind = OP_READ;
            read.tx = i;
            read.a = I(0, 1000);
            read.b = I(0, 1000);
            read.c = I(0, 1000);
            read.d = I(0, 1000) % 6 ? I(0, 1000) * 6 + 1 : I(0, 1000);   // (mostly whole)
            c.ops.insert(c.ops.begin(), read);
        }
    }
    for (int i = count; i-- > 0;) {
        S_TxOp set;
        set.kind = OP_SETFRAME;
        set.tx = i;
        set.a = 2;                                      // (its own)
        c.ops.insert(c.ops.begin(), set);
    }
    return c;
}

using T_TxInt = void(TC *)(void *, int);
using T_TxChunk = bool(TC *)(void *, void *);
using T_TxVoid = void(TC *)(void *, void *);
std::string Hex(const std::string &bytes)
{
    std::string hex;
    for (unsigned char ch : bytes)
        hex += F("%02x", ch);
    return hex;
}
std::string RunTxOp(const S_TxOp &op, int index)
{
    const bool o = g_side != 0;
    const int li = op.tx < g_txCount ? op.tx : 0;
    uint8_t *b = g_tx[g_side][li];
    C_TSExplosion *p = PortTx(li);
    switch (op.kind) {
    case OP_READ: {
        // Raw: the version byte, the countdown's sound, the delay, the explosion's sound, the range, the damage, the two
        // particles, the joining; now and then cut short (whole fields).
        S_Writer w;
        w.Begin(0xAE40);
        static const int sounds[] = {-1, 0, 3, 12, -1, 7};
        static const int delays[] = {-1, 0, 100, 500, 1000, 3000, 999, 1001};
        static const float ranges[] = {0.0f, 5.0f, 12.5f, 30.0f};
        static const float damages[] = {0.0f, 1.0f, 0.5f, 3.0f};
        static const int particles[] = {-1, 0, 4, 11, -1};
        const uint8_t version = uint8_t(op.a % 7 == 0 ? 2 : 1);
        const int countdown = sounds[op.a % 6], delay = delays[op.b % 8], explosion = sounds[op.c % 6];
        const float range = ranges[op.a % 4], damage = damages[op.b % 4];
        const int particle = particles[op.c % 5], particle2 = particles[op.d % 5], join = (op.a / 3) % 2;
        w.Raw(&version, 1);
        w.Raw(&countdown, 4);
        w.Raw(&delay, 4);
        w.Raw(&explosion, 4);
        w.Raw(&range, 4);
        w.Raw(&damage, 4);
        w.Raw(&particle, 4);
        w.Raw(&particle2, 4);
        w.Raw(&join, 4);
        if (op.d % 6 == 0)
            w.out.resize(w.out.size() - size_t(4 * ((op.d / 6) % 9)));
        w.End();
        const std::string name = F("tx_props%d.bin", index);
        g_overrides[Lower(name)] = w.out;
        C_chunk chunk;
        chunk.Open(name.c_str(), false);
        uint16_t id;
        chunk.Descend(id);
        const bool r = o ? OriginalAt<T_TxChunk>(O_TX_READ)(b, &chunk) : p->ReadProperties(chunk);
        const int depth = chunk.m_depth;
        chunk.Close();
        return F("ReadProperties %d -> %d depth %d ", li, int(r), depth) + Hex(w.out);
    }
    case OP_WRITE: {
        const std::string file = F("tx_write%d.bin", index);
        C_chunk chunk;
        chunk.Open(file.c_str(), true);
        chunk.Begin(0xAE40);
        const bool r = o ? OriginalAt<T_TxChunk>(O_TX_WRITE)(b, &chunk) : p->WriteProperties(chunk);
        chunk.Ascend();
        chunk.Begin(0x5555);
        chunk.Write(int(1));
        chunk.Ascend();
        chunk.Close();
        std::string bytes;
        FileText(file, bytes);
        return F("WriteProperties %d -> %d ", li, int(r)) + Hex(bytes);
    }
    case OP_COPY: {
        // Another explosion (or itself), or another actor of the world.
        uint8_t *src;
        std::string from;
        if (op.a % 4 == 0 && !W().actors.empty()) {
            src = W().actors[size_t(op.b) % W().actors.size()].bytes;
            from = NameOf(Ptr(src));
        } else {
            const int k = (li + (op.a & 1)) % g_txCount;
            src = g_tx[g_side][k];
            from = F("tx%d", k);
        }
        if (o)
            OriginalAt<T_TxVoid>(O_TX_COPY)(b, src);
        else
            p->CopyFrom(reinterpret_cast<C_Actor *>(src));
        return F("CopyFrom %d ", li) + from;
    }
    case OP_SETFRAME: {
        // None, its own, or the other's (now and then).
        uint8_t *frame = op.a % 4 == 0 ? nullptr : op.a % 4 == 1 ? g_txFrame[g_side][(li + 1) % g_txCount] : g_txFrame[g_side][li];
        const bool r = o ? OriginalAt<bool(TC *)(void *, void *)>(O_TX_SETFRAME)(b, frame) : p->SetFrame(AsFrame(frame));
        return F("SetFrame %d %s -> %d", li, NameOf(Ptr(frame)).c_str(), int(r));
    }
    case OP_START:
    case OP_STOP:
    case OP_RESTART: {
        const bool server = op.c & 1;
        const uint32_t at = op.kind == OP_START ? O_TX_START : op.kind == OP_STOP ? O_TX_STOP : O_TX_RESTART;
        if (o)
            OriginalAt<T_TxInt>(at)(b, server);
        else if (op.kind == OP_START)
            p->StartMission(server);
        else if (op.kind == OP_STOP)
            p->StopMission(server);
        else
            p->RestartMission(server);
        return F("%s %d %d", OP_KIND_NAMES[op.kind], li, int(server));
    }
    case OP_TRIGGER:
        if (o)
            OriginalAt<T_TxInt>(O_TX_TRIGGER)(b, 1);
        else
            p->Trigger(1);
        return F("Trigger %d", li);
    case OP_TICK:
    case OP_UPDATE: {
        const int t = FRAME_TIMES[op.a % 12];
        const bool tick = op.kind == OP_TICK;
        if (o)
            OriginalAt<T_TxInt>(tick ? O_TX_TICK : O_TX_UPDATE)(b, t);
        else if (tick)
            p->Tick(t);
        else
            p->Update(t);
        return F("%s %d %d", tick ? "Tick" : "Update", li, t);
    }
    case OP_MESSAGE:
        if (o)
            OriginalAt<T_TxVoid>(O_TX_MESSAGE)(b, W().bitstream);
        else
            p->OnMessage(reinterpret_cast<C_BitStream *>(W().bitstream));
        return F("OnMessage %d", li);
    case OP_NET_STATE: {
        if (op.a & 1) {
            if (o)
                OriginalAt<T_TxVoid>(O_TX_WRITE_STATE)(b, W().bitstream);
            else
                p->WriteState(reinterpret_cast<C_BitStream *>(W().bitstream));
            return F("WriteState %d", li);
        }
        g_bits[g_side].clear();
        g_bits[g_side].push_back(uint32_t(op.b % 3 == 0 ? 0 : 1));
        if (o)
            OriginalAt<T_TxVoid>(O_TX_READ_STATE)(b, W().bitstream);
        else
            p->ReadState(reinterpret_cast<C_BitStream *>(W().bitstream));
        return F("ReadState %d %d", li, op.b % 3 == 0 ? 0 : 1);
    }
    default: {
        const std::string file = F("tx_save%d.sav", index);
        C_chunk save;
        save.Open(file.c_str(), true);
        save.Begin(0x2000);
        const bool rs = o ? OriginalAt<T_TxChunk>(O_TX_SAVE)(b, &save) : p->SaveGame(save);
        save.Ascend();
        save.Begin(0x3000);
        save.Write(int(7));
        save.Ascend();
        save.Close();
        std::string bytes;
        FileText(file, bytes);
        // (Loaded back now and then (into this one or the other): its file, or a made one: foreign, entries missing,
        // unknown ones, other states.)
        bool rl = false;
        const int load = op.c % 4;
        uint8_t *into = g_tx[g_side][(li + (op.d & 1)) % g_txCount];
        unsigned next = 0;
        int depth = 0;
        if (load) {
            std::string name = file;
            if (load >= 2) {
                S_Writer w;
                w.Begin(0x2000);
                const bool empty = op.b % 7 == 3;               // (nothing to descend into)
                w.Begin(uint16_t(op.b % 7 == 0 ? 0x0099 : 0xBE));
                static const uint32_t flags[] = {0, 1, 2, 4, 8, 0xA, 0x5, 0xF};
                static const int times[] = {0, 100, 999, 1000, 4000};
                const int order = op.a % 4;
                for (int k = 0; k < 4; ++k) {
                    const int entry = (k + order) % 4;
                    if ((op.d >> (entry + 1)) & 1)
                        continue;                       // (missing now and then)
                    if (entry == 0)
                        w.EntryOf(0, flags[op.b % 8]);
                    else if (entry == 1)
                        w.EntryOf(1, times[op.c % 5]);
                    else if (entry == 2)
                        w.EntryOf(2, times[op.a % 5]);
                    else if (op.c % 3 == 0)
                        w.EntryOf(7, int(5));            // (an unknown one)
                }
                w.End();
                if (empty)
                    w.out.resize(6);
                w.End();
                if (!empty)                                     // (an empty one at the file's end: no header to read)
                    w.EntryOf(0x3000, int(7));
                name = F("tx_made%d.sav", index);
                g_overrides[Lower(name)] = w.out;
            }
            C_chunk chunk;
            chunk.Open(name.c_str(), false);
            uint16_t id;
            chunk.Descend(id);
            rl = o ? OriginalAt<T_TxChunk>(O_TX_LOAD)(into, &chunk) : reinterpret_cast<C_TSExplosion *>(into)->LoadGame(chunk);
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

volatile DWORD g_caseStart;
DWORD WINAPI Watchdog(void *)
{
    for (;;) {
        Sleep(1000);
        const DWORD start = g_caseStart;
        if (start && GetTickCount() - start > 60000) {
            std::printf("tx_diff: HANG in %s (%s)\n", g_current.c_str(), g_case);
            std::fflush(stdout);
            ExitProcess(4);
        }
    }
}
int g_txShow;
void RunTxCase(const S_TxCase &c)
{
    g_caseStart = GetTickCount();
    ++g_txCases;
    g_holdFrees = true;
    g_current = F("case %d", g_txCases);
    const uint32_t worldSeed = U32(), fakeBase = U32(), randSeed = U32();
    g_txCount = int(c.places.size());
    g_texture = c.texture;
    g_noSectorEvery = c.noSectorEvery;
    S_Result r;
    for (int side = 1; side >= 0; --side) {
        g_side = side;
        FreeWorld(side);
        g_bits[side].clear();
        BuildWorld(side, worldSeed);
        g_igraph[side] = Block(0x100);
        *reinterpret_cast<void ***>(g_igraph[side]) = EngineVtable("IGraph");
        Name(g_igraph[side], "igraph");
        uint8_t *sector = *reinterpret_cast<uint8_t **>(W().scene + 0x1F8);
        for (int i = 0; i < g_txCount; ++i) {
            const S_TxPlace &l = c.places[size_t(i)];
            uint8_t *frame = Child(sector, FRAME_DUMMY, F("tsx%d", i), nullptr);
            AsFrame(frame)->m_localMatrix.m[3][0] = l.x;
            AsFrame(frame)->m_localMatrix.m[3][1] = l.y;
            AsFrame(frame)->m_localMatrix.m[3][2] = l.z;
            g_txFrame[side][i] = frame;
        }
        SetRole(c.role);
        g_fakeBase = fakeBase;
        g_fakeCount = 0;
        g_nextHandle = 1;
        std::srand(randSeed);
        g_log[side].clear();
        std::vector<std::string> &out = side ? r.orig : r.port;
        g_case = SIDE_NAMES[side];
        for (int i = 0; i < g_txCount; ++i) {
            uint8_t *b;
            if (side) {
                b = Block(EXPLOSION_BYTES + 16);
                OriginalAt<T_Void>(O_TX_CTOR)(b);
                // (The original's constructor leaves the fields unset: the port's defaults.)
                static const C_TSExplosion fresh;
                Mut<uint32_t>(b, 0x90) = fresh.m_flags;
                Mut<int>(b, 0x94) = fresh.m_countdownSound;
                Mut<int>(b, 0x98) = fresh.m_delay;
                Mut<int>(b, 0x9C) = fresh.m_clientTime;
                Mut<int>(b, 0xA0) = fresh.m_serverTime;
                Mut<int>(b, 0xA4) = fresh.m_explosionSound;
                Mut<float>(b, 0xA8) = fresh.m_range;
                Mut<float>(b, 0xAC) = fresh.m_damage;
                Mut<int>(b, 0xB0) = fresh.m_particle;
                Mut<int>(b, 0xB4) = fresh.m_particle2;
                Mut<int>(b, 0xB8) = fresh.m_joinParticles;
                Mut<uint32_t>(b, 0xBC) = 0;
                Mut<uint32_t>(b, 0xC0) = 0;
                Mut<uint8_t *>(b, O_ACTOR_FRAME) = g_txFrame[1][i];
            } else {
                b = Block(sizeof(C_TSExplosion) + 16);
                new (b) C_TSExplosion();
                reinterpret_cast<C_TSExplosion *>(b)->m_frame = AsFrame(g_txFrame[0][i]);
            }
            g_tx[side][i] = b;
            Name(b, F("explosion %d", i));
            const S_TxPlace &l = c.places[size_t(i)];
            if (side)
                Mut<S_vector4>(b, O_ACTOR_POSITION) = {l.x, l.y, l.z, 1.0f};
            else
                reinterpret_cast<C_TSExplosion *>(b)->m_position = {l.x, l.y, l.z, 1.0f};
        }
        for (const std::string &s : g_log[side])
            out.push_back("call " + s);
        g_log[side].clear();
        for (const std::string &s : TxsState())
            out.push_back(s);
        static const int trace = std::getenv("HD2_TX_TRACE") ? std::atoi(std::getenv("HD2_TX_TRACE")) : -1;
        for (size_t i = 0; i < c.ops.size(); ++i) {
            ++g_opCounts[c.ops[i].kind];
            if (trace == g_txCases)
                std::printf("trace %s op %d kind %s a %d b %d c %d d %d\n", SIDE_NAMES[side], int(i), OP_KIND_NAMES[c.ops[i].kind],
                            c.ops[i].a, c.ops[i].b, c.ops[i].c, c.ops[i].d);
            out.push_back(RunTxOp(c.ops[i], int(i)));
            for (const std::string &s : g_log[side])
                out.push_back("  call " + MaskPlayW(s));
            g_log[side].clear();
            for (const std::string &s : TxsState())
                out.push_back("  " + s);
        }
        // The end: stopped and destroyed.
        for (int i = 0; i < g_txCount; ++i) {
            uint8_t *b = g_tx[side][i];
            if (side) {
                OriginalAt<T_TxInt>(O_TX_STOP)(b, 1);
                OriginalAt<T_Void>(O_TX_DTOR)(b);
            } else {
                PortTx(i)->StopMission(true);
                PortTx(i)->~C_TSExplosion();
            }
        }
        if (side) {
            void *made = OriginalAt<void *(TC *)(void *)>(O_TX_CREATE)(OriginalAt<void *>(O_TX_CREATOR));
            Name(made, "created explosion");
            out.push_back(F("created type %d", At<int>(made, 0x18)));
            OriginalAt<void(TC *)(void *, void *)>(O_TX_DESTROY)(OriginalAt<void *>(O_TX_CREATOR), made);
        } else {
            C_ActorCreator *creator = g_actorCreators[ACTOR_TS_EXPLOSION];
            C_Actor *made = creator->Create();
            Name(made, "created explosion");
            out.push_back(F("created type %d", int(made->GetType())));
            creator->Destroy(made);
        }
        g_case = "";
        for (const std::string &s : g_log[side])
            out.push_back("call " + MaskPlayW(s));
        g_log[side].clear();
        for (int i = 0; i < MAX_EXPLOSIONS; ++i)
            g_tx[side][i] = nullptr;
    }
    static const int only = std::getenv("HD2_TX_ONLY") ? std::atoi(std::getenv("HD2_TX_ONLY")) : 0;
    if (g_txShow && (!only || only == g_txCases)) {
        std::printf("%s\n", g_current.c_str());
        for (const std::string &s : r.port)
            std::printf("  %s\n", s.c_str());
        if (g_txShow == 2)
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

void SetUpTx()
{
    SetUpCmd();
    SetUpTxAnswers();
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
}

}  // namespace H

int main()
{
    using namespace H;
    std::puts("tx_diff: main");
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
        std::printf("tx_diff: no original executable (HD2_ORIGINAL_EXE): nothing to compare with\n");
        return 1;
    }
    _controlfp(0x00020000u, 0x00030000u);                       // _PC_24, _MCW_PC: the game's precision
    if (const char *s = std::getenv("HD2_TX_SEED"))
        g_seed = uint32_t(std::strtoul(s, nullptr, 10)) | 1;
    if (const char *s = std::getenv("HD2_TX_SHOW"))
        g_txShow = std::atoi(s) ? std::atoi(s) : 1;
    int cases = std::getenv("HD2_TX_QUICK") ? 300 : 1500;
    if (const char *s = std::getenv("HD2_TX_CASES"))
        cases = std::atoi(s);
    new (&reinterpret_cast<C_game *>(g_portGameBuf)->m_missionName) C_str();
    SetUp();
    SetUpTx();
    SetMission("AFRICA1");
    CreateThread(nullptr, 0, Watchdog, nullptr, 0, nullptr);
    for (int n = 0; n < cases; ++n)
        RunTxCase(RandomTxCase());
    std::string ops;
    for (int i = 0; i < OP_KINDS; ++i)
        ops += F("%s%s %d", i ? ", " : "", OP_KIND_NAMES[i], g_opCounts[i]);
    std::printf("tx_diff: %d cases (%s), %d calls logged, %d skipped (overruns), %d checks, %d failures\n", g_txCases,
                ops.c_str(), g_calls[0], g_overruns, checks, failures);
    return failures != 0;
}
