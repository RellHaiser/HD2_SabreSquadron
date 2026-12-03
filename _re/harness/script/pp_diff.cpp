// Photo place part 1: the places to photograph (game/photo_place.cpp, the original's 0x0060b610..0x0060c170) against
// the original executable's. cmd_diff.cpp's world, fakes and call logger are included (CMD_DIFF_NO_MAIN); the places'
// calls go through pp_calls.s / pp_calls.inc (gen_cmd_calls.py pp). The game's texts are real on both sides
// (game/game_texts.cpp; the original's g_texts 0x008c1368 constructed here), filled alike; a frame's material is the
// original's GetFrameMaterialId on both sides (its "matid" from the frame's user properties). The original's
// ReadProperties / LoadGame loop until the chunk's rest is exactly 0 (a failed descent or a value entered as a chunk
// never ends): the made files hold none.
//
// Each case builds the same world on each side (cmd_diff's) and one or two places on models in the primary sector
// (each with a visual part; the model's and the part's "matid" or none), makes them on each side (the original's by
// its constructor 0x0060b6d0 in a block of 0x140, the port's by its own) and runs the same random sequence of
// operations: properties read (the name's text, an unknown chunk around it or after it) and written, CopyFrom, the
// mission's start, stop and restart, TakePhoto, GetMaterialId, the saved game's calls (the file just written, made
// ones: another state, none, two, an empty one, a longer one, a foreign chunk), the creator. After each operation the
// answer, every place's fields (its name, its volume) and every call made into the game and the engine are compared;
// the saves' and the properties' bytes too.
// MinGW; build_pp.bat; runs pp_diff.exe ("pp_diff: N checks, 0 failures"). Env: HD2_PP_CASES (default 1,500;
// HD2_PP_QUICK: 300), HD2_PP_SEED, HD2_PP_SHOW (1: the port's lines; 2: both), HD2_PP_ONLY (the case shown),
// HD2_PP_TRACE (a case's operations as they start).
#define HARNESS_NAME "pp_diff"
#define CMD_CALLS_INC "pp_calls.inc"
#define CMD_DIFF_NO_MAIN
#include "cmd_diff.cpp"

#include <deque>
#include <functional>

#define private public
#define protected public
#include "common/chunk.h"
#include "game/photo_place.h"
#include "game/game_texts.h"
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

// ---- the places ----
constexpr int MAX_PLACES = 2;
constexpr uint32_t PLACE_BYTES = 0x140;
uint8_t *g_pp[2][MAX_PLACES];
uint8_t *g_ppFrame[2][MAX_PLACES];
uint8_t *g_ppPart[2][MAX_PLACES];
int g_ppCount;
C_PhotoPlace *PortPp(int i) { return reinterpret_cast<C_PhotoPlace *>(g_pp[0][i]); }
constexpr uint32_t O_PP_CTOR = 0x0060b6d0, O_PP_DTOR = 0x0060b7c0, O_PP_COPY = 0x0060b7e0, O_PP_START = 0x0060b820,
                   O_PP_STOP = 0x0060bb50, O_PP_WRITE = 0x0060bb80, O_PP_READ = 0x0060bc80, O_PP_MATERIAL = 0x0060be40,
                   O_PP_RESTART = 0x0060be80, O_PP_SAVE = 0x0060be90, O_PP_LOAD = 0x0060bf90, O_PP_TAKE = 0x0060c130;
constexpr uint32_t O_PP_CREATOR = 0x008aca2c, O_PP_CREATE = 0x0060b640, O_PP_DESTROY = 0x0060b6b0;
constexpr uint32_t O_TEXTS = 0x008c1368, O_TEXTS_CTOR = 0x006e4f80, O_TEXTS_CLEAR = 0x006e5050, O_TEXTS_ADD = 0x006e5430;
// The original's actor fields the test sets: its frame, its position; its name (a C_str: the text at its rep + 8).
constexpr uint32_t O_ACTOR_FRAME = 0x20, O_ACTOR_POSITION = 0x30, O_ACTOR_NAME = 0x80;

void SetUpPpAnswers()
{
    // (The original's constructor calls the base's: the port's is not logged.)
    g_extraQuiet.insert("C_Actor::C_Actor");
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
           (v.bbox.min.x > v.bbox.max.x ? std::string("(empty box: stale in the original)") : VectorText(Ptr(&v.center.x), 3)) +
           " box " + VectorText(Ptr(&v.bbox.min.x), 3) + " " + VectorText(Ptr(&v.bbox.max.x), 3);
}
std::vector<std::string> PpState(int i)
{
    std::vector<std::string> out;
    const uint8_t *b = g_pp[g_side][i];
    const C_PhotoPlace *p = PortPp(i);
    const bool o = g_side != 0;
#define FIELD(T, member, off) (o ? At<T>(b, off) : T(p->member))
    out.push_back(F("pp%d started %d photographed %d text %d name '%s' frame %s", i, int(FIELD(uint8_t, m_started, 0x90)),
                    int(FIELD(uint8_t, m_photographed, 0x91)), FIELD(int, m_textId, 0x94),
                    o ? RepText(At<uint32_t>(b, O_ACTOR_NAME)).c_str() : p->m_name.c_str(),
                    NameOf(o ? At<uint32_t>(b, O_ACTOR_FRAME) : Ptr(p->m_frame)).c_str()));
#undef FIELD
    // (GetState: the photographed byte, as the scripts read it.)
    if (!o)
        out.push_back(F("  state %d", p->GetState()));
    else
        out.push_back(F("  state %d", int(At<uint8_t>(b, 0x91))));
    const void *inv = o ? static_cast<const void *>(b + 0x100) : static_cast<const void *>(&p->m_invMatrix);
    out.push_back("  " + VolumeText(o ? *reinterpret_cast<const S_CollisionVolume *>(b + 0xA0) : p->m_volume, inv));
    out.push_back("  inv " + VectorText(Ptr(inv), 16));
    return out;
}
std::vector<std::string> PpsState()
{
    std::vector<std::string> out;
    for (int i = 0; i < g_ppCount; ++i)
        for (const std::string &s : PpState(i))
            out.push_back(s);
    for (int i = 0; i < g_ppCount; ++i)
        out.push_back(F("frame%d ", i) + FrameText(AsFrame(g_ppFrame[g_side][i])));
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
enum { OP_READ, OP_WRITE, OP_COPY, OP_START, OP_STOP, OP_RESTART, OP_TAKE, OP_MATERIAL, OP_SAVE_LOAD, OP_KINDS };
const char *const OP_KIND_NAMES[] = {"ReadProperties", "WriteProperties", "CopyFrom", "Start", "Stop", "Restart",
                                     "TakePhoto", "GetMaterialId", "SaveLoad"};
struct S_PpOp {
    int kind = 0;
    int pp = 0;
    int a = 0, b = 0, c = 0, d = 0;
};
struct S_PpPlace {
    float x = 0.0f, y = 0.0f, z = 0.0f;
    int frameMatid = 0, partMatid = 0;                  // "matid 4" / "matid 9", none, "matid 0"
};
struct S_PpCase {
    std::vector<S_PpPlace> places;
    std::vector<S_PpOp> ops;
    uint32_t role = GAME_ROLE_LOCAL;
};
int g_ppCases, g_opCounts[OP_KINDS];
S_PpCase RandomPpCase()
{
    S_PpCase c;
    const int count = P(0.6) ? 1 : 2;
    for (int i = 0; i < count; ++i) {
        S_PpPlace l;
        l.x = float(I(-20, 20)) * 0.5f + float(i) * 3.0f;
        l.y = float(I(-4, 4)) * 0.5f;
        l.z = float(I(-20, 20)) * 0.5f;
        l.frameMatid = I(0, 2);
        l.partMatid = I(0, 2);
        c.places.push_back(l);
    }
    static const uint32_t roles[] = {GAME_ROLE_LOCAL, GAME_ROLE_SERVER, GAME_ROLE_CLIENT, GAME_ROLE_SERVER | GAME_ROLE_CLIENT};
    c.role = roles[I(0, 3)];
    const int n = P(0.1) ? I(30, 80) : I(4, 30);
    for (int i = 0; i < n; ++i) {
        S_PpOp op;
        const int r = I(0, 99);
        op.kind = r < 10 ? OP_READ : r < 15 ? OP_WRITE : r < 20 ? OP_COPY : r < 32 ? OP_START : r < 40 ? OP_STOP
                : r < 48 ? OP_RESTART : r < 62 ? OP_TAKE : r < 74 ? OP_MATERIAL : OP_SAVE_LOAD;
        op.pp = I(0, count - 1);
        op.a = I(0, 1000);
        op.b = I(0, 1000);
        op.c = I(0, 1000);
        op.d = I(0, 1000);
        c.ops.push_back(op);
    }
    // Properties read first, mostly; then started.
    for (int i = count; i-- > 0;) {
        if (P(0.9)) {
            S_PpOp start;
            start.kind = OP_START;
            start.pp = i;
            start.c = I(0, 3);
            c.ops.insert(c.ops.begin(), start);
        }
    }
    for (int i = count; i-- > 0;) {
        if (P(0.85)) {
            S_PpOp read;
            read.kind = OP_READ;
            read.pp = i;
            read.a = I(0, 1000);
            read.b = I(0, 1000);
            read.c = I(0, 1000);
            read.d = I(0, 1000);
            c.ops.insert(c.ops.begin(), read);
        }
    }
    return c;
}

using T_PpInt = void(TC *)(void *, int);
using T_PpChunk = bool(TC *)(void *, void *);
using T_PpVoid = void(TC *)(void *, void *);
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
std::string RunPpOp(const S_PpOp &op, int index)
{
    const bool o = g_side != 0;
    const int li = op.pp < g_ppCount ? op.pp : 0;
    uint8_t *b = g_pp[g_side][li];
    C_PhotoPlace *p = PortPp(li);
    static const int nameTexts[] = {0x5E1, 0x5E2, 77, -1};
    switch (op.kind) {
    case OP_READ: {
        // The name's text; now and then two, a longer one, an unknown chunk around it (entered and not left: its
        // contents read as chunks) or one after it holding a chunk.
        S_Writer w;
        w.Begin(0xAE40);
        const int name = nameTexts[op.b % 4];
        const int shape = op.d % 6;
        if (shape == 3)
            w.Begin(7);
        if (shape != 2) {
            w.Begin(100);
            w.Raw(&name, 4);
            if (shape == 1)
                w.Raw(&op.c, 4);                        // (a longer entry: the rest skipped)
            w.End();
        }
        if (shape == 3)
            w.End();
        if (shape == 4)
            w.EntryOf(100, nameTexts[op.c % 4]);
        if (shape == 5) {                               // (its contents a whole chunk: read as one)
            w.Begin(9);
            w.EntryOf(100, nameTexts[op.a % 4]);
            w.End();
        }
        w.End();
        const std::string file = F("pp_props%d.bin", index);
        g_overrides[Lower(file)] = w.out;
        C_chunk chunk;
        chunk.Open(file.c_str(), false);
        uint16_t id;
        chunk.Descend(id);
        const bool r = o ? OriginalAt<T_PpChunk>(O_PP_READ)(b, &chunk) : p->ReadProperties(chunk);
        const int depth = chunk.m_depth;
        chunk.Close();
        return F("ReadProperties %d -> %d depth %d ", li, int(r), depth) + Hex(w.out);
    }
    case OP_WRITE: {
        const std::string file = F("pp_write%d.bin", index);
        C_chunk chunk;
        chunk.Open(file.c_str(), true);
        chunk.Begin(0xAE40);
        const bool r = o ? OriginalAt<T_PpChunk>(O_PP_WRITE)(b, &chunk) : p->WriteProperties(chunk);
        chunk.Ascend();
        chunk.Close();
        std::string bytes;
        FileText(file, bytes);
        return F("WriteProperties %d -> %d ", li, int(r)) + Hex(bytes);
    }
    case OP_COPY: {
        const int from = (li + (op.a & 1)) % g_ppCount;
        uint8_t *src = g_pp[g_side][from];
        if (o)
            OriginalAt<T_PpVoid>(O_PP_COPY)(b, src);
        else
            p->CopyFrom(reinterpret_cast<C_Actor *>(src));
        return F("CopyFrom %d %d", li, from);
    }
    case OP_START:
    case OP_STOP:
    case OP_RESTART: {
        const bool server = op.c & 1;
        const uint32_t at = op.kind == OP_START ? O_PP_START : op.kind == OP_STOP ? O_PP_STOP : O_PP_RESTART;
        if (o)
            OriginalAt<T_PpInt>(at)(b, server);
        else if (op.kind == OP_START)
            p->StartMission(server);
        else if (op.kind == OP_STOP)
            p->StopMission(server);
        else
            p->RestartMission(server);
        return F("%s %d %d", OP_KIND_NAMES[op.kind], li, int(server));
    }
    case OP_TAKE: {
        uint8_t *human = (op.a & 3) ? AHuman(op.b) : nullptr;
        if (o)
            OriginalAt<T_PpVoid>(O_PP_TAKE)(b, human);
        else
            p->TakePhoto(reinterpret_cast<C_Human *>(human));
        return F("TakePhoto %d %s", li, NameOf(Ptr(human)).c_str());
    }
    case OP_MATERIAL: {
        // Its part, its own frame, the other's part, the other's frame, none.
        const int r = op.a % 5;
        const int other = (li + 1) % g_ppCount;
        uint8_t *frame = r == 0 ? g_ppPart[g_side][li] : r == 1 ? g_ppFrame[g_side][li] : r == 2 ? g_ppPart[g_side][other]
                       : r == 3 ? g_ppFrame[g_side][other] : nullptr;
        const int m = o ? OriginalAt<int(TC *)(void *, void *)>(O_PP_MATERIAL)(b, frame) : p->GetMaterialId(AsFrame(frame));
        return F("GetMaterialId %d %s -> %d", li, NameOf(Ptr(frame)).c_str(), m);
    }
    default: {
        const std::string file = F("pp_save%d.sav", index);
        C_chunk save;
        save.Open(file.c_str(), true);
        save.Begin(0x2000);
        const bool rs = o ? OriginalAt<T_PpChunk>(O_PP_SAVE)(b, &save) : p->SaveGame(save);
        save.Ascend();
        save.Begin(0x3001);
        save.Write(int(7));
        save.Ascend();
        save.Close();
        std::string bytes;
        FileText(file, bytes);
        // (Loaded back now and then (into this one or the other): its file, or a made one: another state, none, two,
        // an empty entry, a longer one, a foreign chunk (entered and not left) holding the state or empty, or after
        // the state holding an empty chunk. The original's loop runs until the rest is exactly 0, so any other
        // contents (a value entered as a chunk) never end it.)
        bool rl = false;
        const int load = op.c % 4;
        uint8_t *into = g_pp[g_side][(li + (op.d & 1)) % g_ppCount];
        int depth = 0;
        if (load) {
            std::string name = file;
            if (load >= 2) {
                S_Writer w;
                w.Begin(0x2000);
                static const uint8_t states[] = {0, 1, 2, 0xFF, 1, 0};
                const int shape = op.b % 7;
                if (shape == 3) {
                    w.Begin(0x99);
                    if (op.d & 2)
                        w.EntryOf(3000, states[(op.a + 1) % 6]);
                    w.End();
                }
                if (shape == 4) {
                    w.Begin(3000);                      // (empty: the read fails)
                    w.End();
                }
                if (shape == 5)
                    w.EntryOf(3000, int(0x100 * (op.a % 3) + (op.d & 1)));   // (longer: its first byte read)
                if (shape != 1 && shape != 4 && shape != 5)
                    w.EntryOf(3000, states[op.a % 6]);
                if (shape == 2)
                    w.EntryOf(3000, states[op.d % 6]);
                if (shape == 6) {                       // (a foreign chunk after it, holding an empty chunk)
                    w.Begin(0x77);
                    w.Begin(0x55);
                    w.End();
                    w.End();
                }
                w.End();
                w.EntryOf(0x3001, int(7));
                name = F("pp_made%d.sav", index);
                g_overrides[Lower(name)] = w.out;
            }
            C_chunk chunk;
            chunk.Open(name.c_str(), false);
            uint16_t id;
            chunk.Descend(id);
            rl = o ? OriginalAt<T_PpChunk>(O_PP_LOAD)(into, &chunk) : reinterpret_cast<C_PhotoPlace *>(into)->LoadGame(chunk);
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
            std::printf("pp_diff: HANG in %s (%s) at %08lx (base %p), stack:", g_current.c_str(), g_case, ctx.Eip,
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
// The texts (each side's g_texts emptied, then the names' added; 77 and -1 left out; -1's own now and then).
void SetTexts(bool none)
{
    static const int ids[] = {0x5E1, 0x5E2, -1};
    static const char *const texts[] = {"Photograph the bridge", "Photograph the guns", "No name"};
    for (int k = 0; k < (none ? 3 : 2); ++k) {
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
int g_ppShow;
void RunPpCase(const S_PpCase &c)
{
    g_caseStart = GetTickCount();
    ++g_ppCases;
    g_holdFrees = true;
    g_current = F("case %d", g_ppCases);
    const uint32_t worldSeed = U32(), fakeBase = U32(), randSeed = U32();
    const bool noneText = (randSeed & 3) == 0;
    g_ppCount = int(c.places.size());
    S_Result r;
    for (int side = 1; side >= 0; --side) {
        g_side = side;
        FreeWorld(side);
        g_props[side].clear();
        BuildWorld(side, worldSeed);
        uint8_t *sector = *reinterpret_cast<uint8_t **>(W().scene + 0x1F8);
        SetTexts(noneText);
        for (int i = 0; i < g_ppCount; ++i) {
            const S_PpPlace &l = c.places[size_t(i)];
            uint8_t *frame = Child(sector, FRAME_MODEL, F("place%d", i), nullptr);
            AsFrame(frame)->m_localMatrix.m[3][0] = l.x;
            AsFrame(frame)->m_localMatrix.m[3][1] = l.y;
            AsFrame(frame)->m_localMatrix.m[3][2] = l.z;
            AsFrame(frame)->m_userProps = Text(l.frameMatid == 0 ? "matid 4" : l.frameMatid == 1 ? "" : "matid 0");
            uint8_t *part = Child(frame, FRAME_VISUAL, F("place%d.part", i), frame);
            AsFrame(part)->m_userProps = Text(l.partMatid == 0 ? "matid 9" : l.partMatid == 1 ? "" : "matid 0");
            g_ppFrame[side][i] = frame;
            g_ppPart[side][i] = part;
        }
        SetRole(c.role);
        g_fakeBase = fakeBase;
        g_fakeCount = 0;
        g_nextHandle = 1;
        std::srand(randSeed);
        g_log[side].clear();
        std::vector<std::string> &out = side ? r.orig : r.port;
        g_case = SIDE_NAMES[side];
        for (int i = 0; i < g_ppCount; ++i) {
            uint8_t *b;
            if (side) {
                b = Block(PLACE_BYTES + 16);
                OriginalAt<T_Void>(O_PP_CTOR)(b);
                Mut<uint8_t *>(b, O_ACTOR_FRAME) = g_ppFrame[1][i];
            } else {
                b = Block(sizeof(C_PhotoPlace) + 16);
                new (b) C_PhotoPlace();
                reinterpret_cast<C_PhotoPlace *>(b)->m_frame = AsFrame(g_ppFrame[0][i]);
            }
            g_pp[side][i] = b;
            Name(b, F("place %d", i));
            const S_PpPlace &l = c.places[size_t(i)];
            if (side)
                Mut<S_vector4>(b, O_ACTOR_POSITION) = {l.x, l.y, l.z, 1.0f};
            else
                reinterpret_cast<C_PhotoPlace *>(b)->m_position = {l.x, l.y, l.z, 1.0f};
        }
        for (const std::string &s : g_log[side])
            out.push_back("call " + s);
        g_log[side].clear();
        for (const std::string &s : PpsState())
            out.push_back(s);
        static const int trace = std::getenv("HD2_PP_TRACE") ? std::atoi(std::getenv("HD2_PP_TRACE")) : -1;
        for (size_t i = 0; i < c.ops.size(); ++i) {
            ++g_opCounts[c.ops[i].kind];
            if (trace == g_ppCases)
                std::printf("trace %s op %d kind %s a %d b %d c %d d %d\n", SIDE_NAMES[side], int(i), OP_KIND_NAMES[c.ops[i].kind],
                            c.ops[i].a, c.ops[i].b, c.ops[i].c, c.ops[i].d);
            out.push_back(RunPpOp(c.ops[i], int(i)));
            for (const std::string &s : g_log[side])
                out.push_back("  call " + s);
            g_log[side].clear();
            for (const std::string &s : PpsState())
                out.push_back("  " + s);
        }
        // The end: stopped and destroyed.
        for (int i = 0; i < g_ppCount; ++i) {
            uint8_t *b = g_pp[side][i];
            if (side) {
                OriginalAt<T_PpInt>(O_PP_STOP)(b, 1);
                OriginalAt<T_Void>(O_PP_DTOR)(b);
            } else {
                PortPp(i)->StopMission(true);
                PortPp(i)->~C_PhotoPlace();
            }
        }
        if (side) {
            void *made = OriginalAt<void *(TC *)(void *)>(O_PP_CREATE)(OriginalAt<void *>(O_PP_CREATOR));
            Name(made, "created place");
            out.push_back(F("created type %d text %d photographed %d name '%s'", At<int>(made, 0x18), At<int>(made, 0x94),
                            int(At<uint8_t>(made, 0x91)), RepText(At<uint32_t>(made, O_ACTOR_NAME)).c_str()));
            OriginalAt<void(TC *)(void *, void *)>(O_PP_DESTROY)(OriginalAt<void *>(O_PP_CREATOR), made);
        } else {
            C_ActorCreator *creator = g_actorCreators[ACTOR_PHOTO_PLACE];
            C_Actor *made = creator->Create();
            Name(made, "created place");
            const auto *d = static_cast<const C_PhotoPlace *>(made);
            out.push_back(F("created type %d text %d photographed %d name '%s'", int(made->GetType()), d->m_textId,
                            int(d->m_photographed), d->m_name.c_str()));
            out.push_back(F("creator name %s", creator->GetName()));
            creator->Destroy(made);
        }
        if (side)
            out.push_back("creator name Photo place");          // (the original's GetName 0x0060b6a0: a constant)
        g_case = "";
        for (const std::string &s : g_log[side])
            out.push_back("call " + s);
        g_log[side].clear();
        ClearTexts();
        for (int i = 0; i < MAX_PLACES; ++i)
            g_pp[side][i] = nullptr;
    }
    static const int only = std::getenv("HD2_PP_ONLY") ? std::atoi(std::getenv("HD2_PP_ONLY")) : 0;
    if (g_ppShow && (!only || only == g_ppCases)) {
        std::printf("%s\n", g_current.c_str());
        for (const std::string &s : r.port)
            std::printf("  %s\n", s.c_str());
        if (g_ppShow == 2)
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

void SetUpPp()
{
    SetUpCmd();
    SetUpPpAnswers();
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
    std::puts("pp_diff: main");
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
        std::printf("pp_diff: no original executable (HD2_ORIGINAL_EXE): nothing to compare with\n");
        return 1;
    }
    _controlfp(0x00020000u, 0x00030000u);                       // _PC_24, _MCW_PC: the game's precision
    if (const char *s = std::getenv("HD2_PP_SEED"))
        g_seed = uint32_t(std::strtoul(s, nullptr, 10)) | 1;
    if (const char *s = std::getenv("HD2_PP_SHOW"))
        g_ppShow = std::atoi(s) ? std::atoi(s) : 1;
    int cases = std::getenv("HD2_PP_QUICK") ? 300 : 1500;
    if (const char *s = std::getenv("HD2_PP_CASES"))
        cases = std::atoi(s);
    new (&reinterpret_cast<C_game *>(g_portGameBuf)->m_missionName) C_str();
    SetUp();
    SetUpPp();
    SetMission("AFRICA1");
    DuplicateHandle(GetCurrentProcess(), GetCurrentThread(), GetCurrentProcess(), &g_mainThread, 0, FALSE, DUPLICATE_SAME_ACCESS);
    CreateThread(nullptr, 0, Watchdog, nullptr, 0, nullptr);
    for (int n = 0; n < cases; ++n)
        RunPpCase(RandomPpCase());
    std::string ops;
    for (int i = 0; i < OP_KINDS; ++i)
        ops += F("%s%s %d", i ? ", " : "", OP_KIND_NAMES[i], g_opCounts[i]);
    std::printf("pp_diff: %d cases (%s), %d calls logged, %d skipped (overruns), %d checks, %d failures\n", g_ppCases,
                ops.c_str(), g_calls[0], g_overruns, checks, failures);
    return failures != 0;
}
