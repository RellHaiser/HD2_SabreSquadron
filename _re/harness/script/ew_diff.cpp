// Explosion wave part 1: an explosion spreading through the world (game/explosion_wave.cpp, the original's
// 0x006ddb50..0x006dfa60) against the original executable's. cmd_diff.cpp's world, fakes and call logger are included
// (CMD_DIFF_NO_MAIN); the wave's calls go through ew_calls.s / ew_calls.inc (gen_cmd_calls.py ew). The collision
// world's queries are answered from the case on both sides (each side's volumes, the original's vector at 0x008aee40
// filled in place) and logged by the answers; the frames' bounds (the driver's GetHierarchyBound) from the frames;
// FindChildFrame unlogged (the original asks once per known frame while it removes repeats, the port once per volume);
// the line-of-sight rays from the fake sequence (blocked or not); the actors' GetMaterialId from the case; the
// materials are the test's table on both sides (g_materials, the original's 0x0097b9b4).
//
// Each case builds the same world on each side (cmd_diff's) and a few things in the explosion's way: plain frames
// (dummies with their own boxes, visuals, joints), humans (a model with its "a" visual and the six joints the wave
// looks from), cars and other actors on their frames, parts of models with an actor; now and then a version master on
// the frame's data. Then a sequence of operations: waves made (the explosion's place, range, damage, flag and source;
// the volumes in range, repeated, a frameless one that ends the list, the one at the explosion), Step (no time, short,
// long, negative), saved and loaded (into a new wave or the same), deleted; S_Explosion::Execute and the timed events'
// Update, Save / Load and Clear. After each the answer, every wave's fields, its victims (offset, frame, distance) and
// the actors it hit, the things' reference counts and every call made into the game and the engine are compared.
// MinGW; build_ew.bat; runs ew_diff.exe ("ew_diff: N checks, 0 failures"). Env: HD2_EW_CASES (default 1,500;
// HD2_EW_QUICK: 300), HD2_EW_SEED, HD2_EW_SHOW (1: the port's lines; 2: both), HD2_EW_ONLY (the case shown).
#define HARNESS_NAME "ew_diff"
#define CMD_CALLS_INC "ew_calls.inc"
#define CMD_DIFF_NO_MAIN
#include "cmd_diff.cpp"

#include <functional>

#define private public
#define protected public
#include "common/chunk.h"
#include "game/collision.h"
#include "game/explosion_wave.h"
#include "game/shots.h"
#include "game/world.h"
#undef protected
#undef private

// ---- the port's side of what the wave calls and the test provides ----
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
// (LS3DF.dll's own, as the original imports it.)
bool __stdcall S_matrix::Inverse(const S_matrix &src)
{
    using T = uint32_t(__stdcall *)(S_matrix *, const S_matrix &);
    static const T inverse = reinterpret_cast<T>(reinterpret_cast<void *>(Ls3df("?Inverse@S_matrix@@QAG_NABU1@@Z")));
    return (inverse(this, src) & 0xFF) != 0;
}

namespace H {

#define OT __attribute__((thiscall))
int __cdecl O_Atexit(void *) { return 0; }
void *__cdecl O_AlignedMalloc(size_t size, size_t align)
{
    void *p = _aligned_malloc(size ? size : 1, align);
    std::memset(p, 0xCD, size ? size : 1);
    return p;
}
void __cdecl O_AlignedFree(void *p) { _aligned_free(p); }
// The wave's rays: the original calls the collision world's RayTest through its thunk 0x00718830 (`this` the world),
// the port CollisionRayTest (the original's 0x00718770, logged): the thunk is sent there, the same six arguments.
void *OT O_RayTestThunk(void *, const S_vector *from, const S_vector *dir, S_vector *hit, S_vector *normal, uint32_t mask,
                        uint32_t flags)
{
    using T = void *(__stdcall *)(const S_vector *, const S_vector *, S_vector *, S_vector *, uint32_t, uint32_t);
    return OriginalAt<T>(0x00718770)(from, dir, hit, normal, mask, flags);
}

constexpr uint32_t O_EW_CTOR = 0x006de390, O_DEFAULT_CTOR = 0x006de370, O_EW_DTOR = 0x006de2b0, O_STEP = 0x006deb50,
                   O_EW_SAVE = 0x006dee10, O_EW_LOAD = 0x006df0b0, O_EW_EXECUTE = 0x006df540, O_TE_UPDATE = 0x006df760,
                   O_TE_CLEAR = 0x006df880, O_TE_SAVE = 0x006df890, O_TE_LOAD = 0x006dfa60, O_WAVES = 0x008aee54,
                   O_VOLUMES = 0x008aee40, O_MATERIALS = 0x0097b9b4;
constexpr uint32_t BOUND_AT = 0x580;                    // (a frame's bound for GetHierarchyBound: past its fields)

std::string Hex(const std::string &bytes)
{
    std::string hex;
    for (unsigned char ch : bytes)
        hex += F("%02x", ch);
    return hex;
}

// ---- one case ----
enum { KIND_PLAIN, KIND_HUMAN, KIND_CAR, KIND_ACTOR, KIND_PART, KIND_COUNT };
const char *const KIND_NAMES[] = {"plain", "human", "car", "actor", "part"};
struct S_Thing {
    int kind = KIND_PLAIN;
    int frameType = FRAME_DUMMY;
    int actorType = ACTOR_DOOR;                         // (KIND_ACTOR, KIND_PART: the actor's)
    S_vector pos;
    S_vector boxMin, boxMax;                            // local
    bool version = false;
    int material = -1;
    S_vector joints[6];                                 // (a human's: local to its model)
};
enum { OP_NEW, OP_STEP, OP_SAVE_LOAD, OP_DELETE, OP_EXECUTE, OP_TE_UPDATE, OP_TE_SAVE_LOAD, OP_TE_CLEAR, OP_LOAD_MADE,
       OP_TE_LOAD_MADE, OP_KINDS };
struct S_Blast {
    S_vector pos;
    float posW = 0.0f, range = 0.0f, damage = 0.0f;
    bool flag = false;
    int source = -1;                                    // (a thing's actor; -1 none)
    std::vector<int> volumes;                           // things (+100: a human's "a" visual; -1 a frameless volume)
    int at = -2;                                        // (the volume at the place; -2 none)
};
struct S_Op {
    int kind = OP_STEP;
    int wave = 0;
    int time = 0;
    bool same = false;                                  // (SaveLoad: into the same wave)
    uint32_t made = 0;                                  // (the made loads: their bytes' seed)
    S_Blast blast;
};
struct S_EwCase {
    std::vector<S_Thing> things;
    std::vector<S_Op> ops;
    uint32_t absorptionBits[4] = {};
    uint32_t role = 0;                                  // (0: the world's; else the role set)
    bool noCamera = false;
    int rayBlock = 1;                                   // a ray blocked when the fake sequence's next % 3 < this
};
int g_ewCases, g_ewOps, g_ewVictims, g_ewHits;

float Coord(float spread) { return float(I(int(-spread * 4), int(spread * 4))) * 0.25f; }
S_vector Near(float spread) { return S_vector(Coord(spread), Coord(spread) * 0.5f, Coord(spread)); }
float PickFloat(const std::vector<float> &v) { return v[size_t(I(0, int(v.size()) - 1))]; }

S_Blast RandomBlast(const S_EwCase &c)
{
    S_Blast b;
    if (P(0.6) && !c.things.empty()) {
        b.pos = c.things[size_t(I(0, int(c.things.size()) - 1))].pos;
        if (P(0.4)) {
            const S_vector d = Near(3.0f);
            b.pos = S_vector(b.pos.x + d.x, b.pos.y + d.y, b.pos.z + d.z);
        }
    } else {
        b.pos = Near(20.0f);
    }
    b.posW = P(0.5) ? 1.0f : Coord(10.0f);
    b.range = P(0.85) ? PickFloat({0.0f, 0.5f, 2.0f, 5.0f, 10.0f, 25.0f, 60.0f, 400.0f, 1e10f})
                      : float(I(0, 4000)) * 0.03f;
    b.damage = P(0.85) ? PickFloat({0.0f, 1.0f, 40.0f, 100.0f, 250.0f, 1000.0f, -50.0f, 3e9f, 1e12f})
                       : float(I(0, 2000)) * 0.5f;
    b.flag = P(0.5);
    std::vector<int> actors;
    for (size_t i = 0; i < c.things.size(); ++i)
        if (c.things[i].kind != KIND_PLAIN)
            actors.push_back(int(i));
    b.source = P(0.3) || actors.empty() ? -1 : actors[size_t(I(0, int(actors.size()) - 1))];
    for (int n = c.things.size() > 8 ? I(10, 30) : I(0, 8); n > 0; --n) {
        const int t = I(0, int(c.things.size()) - 1);
        int v = t;
        if (c.things[size_t(t)].kind == KIND_HUMAN && P(0.25))
            v = t + 100;
        b.volumes.push_back(v);
    }
    if (P(0.08))
        b.volumes.insert(b.volumes.begin() + I(0, int(b.volumes.size())), -1);
    // (Not a frameless one: both sides take its null frame and crash on it, AddRef.)
    if (P(0.4) && !c.things.empty()) {
        const int t = I(0, int(c.things.size()) - 1);
        b.at = c.things[size_t(t)].kind == KIND_HUMAN && P(0.3) ? t + 100 : t;
    }
    return b;
}

S_EwCase RandomEwCase()
{
    S_EwCase c;
    const int count = P(0.1) ? I(12, 16) : I(1, 7);     // (many, close together: more than 11 victims reached in a step)
    for (int n = count; n > 0; --n) {
        S_Thing t;
        t.kind = P(0.25) ? KIND_PLAIN : I(0, KIND_COUNT - 1);
        static const int types[] = {FRAME_DUMMY, FRAME_VISUAL, FRAME_JOINT, FRAME_DUMMY, FRAME_MODEL};
        t.frameType = types[I(0, 4)];
        static const int actorTypes[] = {ACTOR_DOOR, ACTOR_RADIO, ACTOR_SUPPLY_BOX, ACTOR_STATIC_WEAPON, ACTOR_CAR,
                                         ACTOR_BARREL, ACTOR_HUMAN};
        t.actorType = actorTypes[I(0, 6)];
        t.pos = Near(count > 8 ? 2.0f : P(0.5) ? 4.0f : 25.0f);
        for (int k = 0; k < 3; ++k) {
            (&t.boxMin.x)[k] = -float(I(0, 12)) * 0.25f;
            (&t.boxMax.x)[k] = float(I(0, 12)) * 0.25f;
        }
        if (P(0.05))
            std::swap(t.boxMin, t.boxMax);              // (a box turned inside out)
        if (P(0.05))
            t.boxMin = t.boxMax = S_vector(0.0f, 0.0f, 0.0f);
        t.version = P(0.3);
        t.material = P(0.2) ? -1 : I(0, 3);
        // (Now and then at the model's centre: with the explosion there, a zero direction to normalize.)
        static const S_vector exact[] = {S_vector(0.0f, 0.0f, 0.0f), S_vector(1e-5f, 0.0f, 0.0f), S_vector(0.0f, 0.0f, 1e-5f),
                                         S_vector(0.0f, 1.0f, 0.0f), S_vector(1.0f, 0.0f, 0.0f), S_vector(0.0f, 0.0f, -1.0f),
                                         S_vector(-1e-5f, 0.0f, 0.0f), S_vector(0.0f, -1e-5f, 0.0f), S_vector(0.0f, 0.0f, -1e-5f),
                                         S_vector(1.0f, 0.5f, 0.5f)};            // (a square of exactly 1.5)
        for (S_vector &j : t.joints)
            j = P(0.4) ? exact[I(0, 9)] : Near(1.0f);
        c.things.push_back(t);
    }
    static const uint32_t absorptions[] = {0, 5, 50, 100, 400, 3000000000u, 2147483648u, 7};
    for (int i = 0; i < 4; ++i)
        c.absorptionBits[i] = absorptions[I(0, 7)];
    c.role = P(0.8) ? 0u : P(0.5) ? uint32_t(GAME_ROLE_CLIENT) : 0x10u;
    c.noCamera = P(0.1);
    c.rayBlock = P(0.6) ? 1 : I(0, 3);
    if (count > 8 && P(0.5))
        c.rayBlock = 0;
    int waves = 0;
    for (int n = I(1, 14); n > 0; --n) {
        S_Op op;
        op.kind = waves == 0 && P(0.8) ? (P(0.7) ? OP_NEW : OP_EXECUTE) : I(0, OP_KINDS - 1);
        if (op.kind == OP_NEW && waves >= 3)
            op.kind = OP_STEP;
        if (op.kind == OP_NEW)
            ++waves;
        if ((op.kind == OP_STEP || op.kind == OP_SAVE_LOAD || op.kind == OP_DELETE) && waves == 0)
            op.kind = OP_EXECUTE;
        if (op.kind == OP_DELETE)
            --waves;
        op.wave = I(0, 7);
        static const int times[] = {0, 1, 5, 10, 16, 50, 100, 100, 250, 1000, -100, 100000};
        op.time = times[I(0, 11)];
        op.same = P(0.4);
        op.made = U32();
        if ((op.kind == OP_LOAD_MADE) && waves == 0)
            op.kind = OP_TE_LOAD_MADE;
        if (op.kind == OP_NEW || op.kind == OP_EXECUTE)
            op.blast = RandomBlast(c);
        c.ops.push_back(op);
    }
    return c;
}

// ---- the things on one side ----
struct S_Built {
    uint8_t *frame = nullptr;                           // the thing's own (a part's: the part)
    uint8_t *model = nullptr;                           // (a part's owner; a human's "a" visual)
    uint8_t *actor = nullptr;
    uint8_t *volume = nullptr, *visualVolume = nullptr;
};
std::vector<S_Built> g_built[2];
uint8_t *g_framelessVolume[2];
alignas(16) uint8_t g_materialTable[2][4 * sizeof(S_MaterialDef)];
std::map<uint32_t, int> g_materialOf[2];                 // by actor
std::map<int, uint8_t *> g_actorById[2];
void **ActorVtable()
{
    static void **vt[2];
    if (!vt[g_side])
        vt[g_side] = GameVtable("C_Actor", VirtualSlots("C_Actor::", g_side != 0));
    return vt[g_side];
}
void SetBound(uint8_t *frame, const S_vector &mn, const S_vector &mx)
{
    I3D_bound_volume &b = *reinterpret_cast<I3D_bound_volume *>(frame + BOUND_AT);
    b = I3D_bound_volume();
    b.bbox.min = mn;
    b.bbox.max = mx;
    if (AsFrame(frame)->m_type == FRAME_DUMMY) {
        I3D_bbox &box = *reinterpret_cast<I3D_bbox *>(frame + 0x120);
        box = b.bbox;
    }
}
uint8_t *ThingFrame(int type, const std::string &name, uint8_t *parent, const S_vector &pos)
{
    uint8_t *b = NewFrame(type, name);
    I3D_frame *f = AsFrame(b);
    f->m_name = W().frames.back().name.c_str();
    f->m_localMatrix.m[3][0] = pos.x;
    f->m_localMatrix.m[3][1] = pos.y;
    f->m_localMatrix.m[3][2] = pos.z;
    f->m_frameFlags &= ~uint32_t(0x20);                 // (the world matrix to be made)
    if (parent)
        LinkUnder(b, parent);
    SetBound(b, S_vector(-0.5f, -0.5f, -0.5f), S_vector(0.5f, 0.5f, 0.5f));
    return b;
}
S_FrameData *DataOf(uint8_t *frame)
{
    I3D_frame *f = AsFrame(frame);
    if (!f->m_data)
        f->m_data = reinterpret_cast<S_FrameData *>(Block(0x20));
    return f->m_data;
}
uint8_t *NewActor(int type, uint8_t *frame, const std::string &name, int netId, int material)
{
    uint8_t *a = Block(ActorBytes(type));
    *reinterpret_cast<void ***>(a) = ActorVtable();
    Name(a, name);
    if (g_side) {
        *reinterpret_cast<int *>(a + 0x18) = type;
        *reinterpret_cast<uint8_t **>(a + 0x20) = frame;
        *reinterpret_cast<int *>(a + 0x10) = netId;
        if (type == ACTOR_HUMAN)
            Name(a + 0x98, "body of " + name);
    } else {
        C_Actor *p = reinterpret_cast<C_Actor *>(a);
        p->m_type = E_ActorType(type);
        p->m_frame = AsFrame(frame);
        p->m_netId = netId;
        if (type == ACTOR_HUMAN)
            Name(&reinterpret_cast<C_Human *>(a)->m_body, "body of " + name);
    }
    DataOf(frame)->actor = reinterpret_cast<C_Actor *>(a);
    g_materialOf[g_side][reinterpret_cast<uint32_t>(a)] = material;
    g_actorById[g_side][netId] = a;
    return a;
}
uint8_t *NewVolume(uint8_t *frame, const std::string &name)
{
    uint8_t *v = Block(0x60);
    *reinterpret_cast<uint8_t **>(v + 4) = frame;
    Name(v, name);
    return v;
}
void BuildThings(const S_EwCase &c)
{
    std::vector<S_Built> &out = g_built[g_side];
    out.clear();
    g_materialOf[g_side].clear();
    g_actorById[g_side].clear();
    for (size_t i = 0; i < c.things.size(); ++i) {
        const S_Thing &t = c.things[i];
        S_Built b;
        const std::string name = F("thing%d", int(i));
        const int netId = 100 + int(i);
        switch (t.kind) {
        case KIND_PLAIN:
            b.frame = ThingFrame(t.frameType, name, nullptr, t.pos);
            break;
        case KIND_HUMAN: {
            b.frame = ThingFrame(FRAME_MODEL, name, nullptr, t.pos);
            b.model = ThingFrame(FRAME_VISUAL, "a", b.frame, S_vector(0.0f, 0.0f, 0.0f));
            AsFrame(b.model)->m_ownerModel = AsFrame(b.frame);
            uint8_t **joints = reinterpret_cast<uint8_t **>(Block(0x20 * 4));
            static const int indices[] = {0x18, 0x03, 0x0E, 0x0A, 0x11, 0x15};
            for (int k = 0; k < 6; ++k)
                joints[indices[k]] = ThingFrame(FRAME_JOINT, F("joint%d_%d", int(i), k), b.frame, t.joints[k]);
            *reinterpret_cast<uint8_t ***>(b.model + 0x214) = joints;
            b.actor = NewActor(ACTOR_HUMAN, b.frame, "actor " + name, netId, t.material);
            break;
        }
        case KIND_CAR:
        case KIND_ACTOR:
            b.frame = ThingFrame(t.frameType, name, nullptr, t.pos);
            b.actor = NewActor(t.kind == KIND_CAR ? ACTOR_CAR : t.actorType == ACTOR_HUMAN ? ACTOR_DOOR : t.actorType,
                               b.frame, "actor " + name, netId, t.material);
            break;
        default: {                                      // KIND_PART
            // (Its owner mostly a model; now and then not, or without an actor.)
            const int ownerType = t.material == 3 ? FRAME_VISUAL : FRAME_MODEL;
            uint8_t *owner = ThingFrame(ownerType, "owner" + name, nullptr, t.pos);
            b.frame = ThingFrame(t.frameType == FRAME_DUMMY ? FRAME_DUMMY : FRAME_VISUAL, name, owner, t.joints[0]);
            AsFrame(b.frame)->m_ownerModel = AsFrame(owner);
            if (t.frameType != FRAME_JOINT)
                b.actor = NewActor(t.actorType == ACTOR_HUMAN ? ACTOR_CAR : t.actorType, owner, "actor " + name, netId,
                                   t.material);
            else if (t.material != 2)
                DataOf(owner);                          // (data without an actor; or no data)
            break;
        }
        }
        SetBound(b.frame, t.boxMin, t.boxMax);
        if (t.version) {
            uint8_t *versions = Block(0x40);
            Name(versions, "versions of " + name);
            DataOf(b.frame)->versionMaster = reinterpret_cast<C_VersionMaster *>(versions);
        }
        b.volume = NewVolume(b.frame, "volume of " + name);
        if (b.model)
            b.visualVolume = NewVolume(b.model, "volume of a of " + name);
        out.push_back(b);
    }
    g_framelessVolume[g_side] = NewVolume(nullptr, "frameless volume");
    // The materials: the case's absorptions.
    S_MaterialDef *m = reinterpret_cast<S_MaterialDef *>(g_materialTable[g_side]);
    std::memset(m, 0, sizeof g_materialTable[0]);
    for (int k = 0; k < 4; ++k)
        m[k].absorption = c.absorptionBits[k];
    if (g_side)
        *OriginalAt<S_MaterialDef **>(O_MATERIALS) = m;
    else
        g_materials = m;
}

// ---- the answers the case gives ----
const S_Blast *g_blast;                                 // (the wave being made)
bool g_noCamera;
int g_rayBlock = 1;
uint8_t *VolumeOf(int v)
{
    if (v == -1)
        return g_framelessVolume[g_side];
    const S_Built &b = g_built[g_side][size_t(v % 100)];
    return v >= 100 ? b.visualVolume : b.volume;
}
std::string V3Text(const float *v) { return F("(%s %s %s)", FloatText(v[0]).c_str(), FloatText(v[1]).c_str(), FloatText(v[2]).c_str()); }
void SetUpEwAnswers()
{
    g_extraQuiet.insert("C_CollisionWorld::GetVolumesInRadius");
    g_extraQuiet.insert("C_CollisionWorld::GetVolumeAt");
    g_extraQuiet.insert("I3D_frame::FindChildFrame");
    // (Its flags still checked: the original asks with 1 (the human's model) or 0xFFFF only.)
    const T_Answer findChild = g_answers["I3D_frame::FindChildFrame"];
    g_answers["I3D_frame::FindChildFrame"] = [findChild](const std::vector<uint32_t> &a) {
        if (a.size() > 2 && a[2] != 1 && a[2] != 0xFFFF)
            g_log[g_side].push_back(F("FindChildFrame flags %x", a[2]));
        return findChild(a);
    };
    g_answers["C_CollisionWorld::GetVolumesInRadius"] = [](const std::vector<uint32_t> &a) {
        std::vector<S_CollisionVolume *> list;
        if (g_blast)
            for (int v : g_blast->volumes)
                list.push_back(reinterpret_cast<S_CollisionVolume *>(VolumeOf(v)));
        float radius;
        std::memcpy(&radius, &a[2], 4);
        std::string names;
        for (S_CollisionVolume *v : list)
            names += " " + NameOf(reinterpret_cast<uint32_t>(v));
        g_log[g_side].push_back(F("GetVolumesInRadius(%s, %s, %x) ->", V3Text(reinterpret_cast<const float *>(a[1])).c_str(),
                                  FloatText(radius).c_str(), a[3]) + names);
        if (g_side) {
            static S_CollisionVolume *storage[64];
            uint32_t *vec = reinterpret_cast<uint32_t *>(a[4]);
            std::copy(list.begin(), list.end(), storage);
            vec[1] = reinterpret_cast<uint32_t>(storage);
            vec[2] = reinterpret_cast<uint32_t>(storage + list.size());
            vec[3] = reinterpret_cast<uint32_t>(storage + 64);
        } else {
            *reinterpret_cast<std::vector<S_CollisionVolume *> *>(a[4]) = list;
        }
        return uint32_t(list.size());
    };
    g_answers["C_CollisionWorld::GetVolumeAt"] = [](const std::vector<uint32_t> &a) {
        uint8_t *v = g_blast && g_blast->at != -2 ? VolumeOf(g_blast->at) : nullptr;
        g_log[g_side].push_back(F("GetVolumeAt(%s, %x) -> ", V3Text(reinterpret_cast<const float *>(a[1])).c_str(), a[2]) +
                                NameOf(reinterpret_cast<uint32_t>(v)));
        return reinterpret_cast<uint32_t>(v);
    };
    g_answers["I3D_driver::GetHierarchyBound"] = [](const std::vector<uint32_t> &a) {
        std::memcpy(reinterpret_cast<void *>(a[1]), reinterpret_cast<const uint8_t *>(a[2]) + BOUND_AT, sizeof(I3D_bound_volume));
        return a[1];
    };
    // The sectors: the world's primary one or none.
    g_answers["I3D_scene::GetSector"] = [](const std::vector<uint32_t> &) {
        return NextFake() % 3 ? reinterpret_cast<uint32_t>(W().frames[9].bytes) : 0u;
    };
    g_answers["S_HumanBody::GetSector"] = [](const std::vector<uint32_t> &) {
        return NextFake() % 3 ? reinterpret_cast<uint32_t>(W().frames[9].bytes) : 0u;
    };
    g_answers["C_Actor::GetMaterialId"] = [](const std::vector<uint32_t> &a) {
        auto it = g_materialOf[g_side].find(a[0]);
        return uint32_t(it != g_materialOf[g_side].end() ? it->second : 11);
    };
    g_answers["C_ActorsModule::GetActorById"] = [](const std::vector<uint32_t> &a) {
        auto it = g_actorById[g_side].find(int(a[1]));
        return reinterpret_cast<uint32_t>(it != g_actorById[g_side].end() ? it->second : nullptr);
    };
    // The rays: free, or blocked by a volume.
    g_answers["CollisionRayTest"] = [](const std::vector<uint32_t> &) {
        static uint8_t blocker[2][0x60];
        return int(NextFake() % 3) < g_rayBlock ? reinterpret_cast<uint32_t>(blocker[g_side]) : 0u;
    };
    // No camera module, now and then.
    const T_Answer camera = g_answers["C_game::GetCameraModule"];
    g_answers["C_game::GetCameraModule"] = [camera](const std::vector<uint32_t> &a) { return g_noCamera ? 0u : camera(a); };
    // The camera's explosion mode: the place it is given.
    g_answers["C_CameraModule::SetSpecialMode"] = [](const std::vector<uint32_t> &a) {
        if (a.size() > 2 && a[2])
            g_log[g_side].push_back("  place " + VectorText(a[2], 4));
        return 0u;
    };
}

// ---- the waves on each side ----
using T_EwCtor = void *(OT *)(void *, const void *);
using T_EwVoid = void(OT *)(void *);
using T_EwStep = uint32_t(OT *)(void *, int);
using T_EwChunk = void(OT *)(void *, void *);
using T_TeUpdate = void(__fastcall *)(int, int);
std::vector<void *> g_waves[2];                         // (the case's own: the original's blocks, the port's objects)

std::string VictimsText(const S_WaveVictim *v)
{
    std::string s;
    for (; v; v = v->next)
        s += F(" [%s %s ", NameOf(reinterpret_cast<uint32_t>(v->frame)).c_str(), V3Text(&v->offset.x).c_str()) +
             FloatText(v->distance) + "]";
    return s;
}
std::string WaveText(const void *wave)
{
    if (g_side) {
        const uint8_t *b = static_cast<const uint8_t *>(wave);
        const float *f = reinterpret_cast<const float *>(b);
        std::string hits;
        const uint32_t *first = *reinterpret_cast<uint32_t *const *>(b + 0x30), *last = *reinterpret_cast<uint32_t *const *>(b + 0x34);
        for (const uint32_t *p = first; p && p != last; ++p)
            hits += " " + NameOf(*p);
        return F("pos (%s %s %s) radius %s damage %s range %s source %s flag %d sector %s hits", FloatText(f[0]).c_str(),
                 FloatText(f[1]).c_str(), FloatText(f[2]).c_str(), FloatText(f[4]).c_str(),
                 FloatText(f[5]).c_str(), FloatText(f[6]).c_str(), NameOf(*reinterpret_cast<const uint32_t *>(b + 0x1C)).c_str(),
                 int(b[0x24]), NameOf(*reinterpret_cast<const uint32_t *>(b + 0x28)).c_str()) +
               hits + " victims" + VictimsText(*reinterpret_cast<S_WaveVictim *const *>(b + 0x20));
    }
    const C_ExplosionWave *w = static_cast<const C_ExplosionWave *>(wave);
    std::string hits;
    for (C_Actor *a : w->m_hit)
        hits += " " + NameOf(reinterpret_cast<uint32_t>(a));
    return F("pos (%s %s %s) radius %s damage %s range %s source %s flag %d sector %s hits", FloatText(w->m_pos.x).c_str(),
             FloatText(w->m_pos.y).c_str(), FloatText(w->m_pos.z).c_str(),
             FloatText(w->m_radius).c_str(), FloatText(w->m_damage).c_str(), FloatText(w->m_range).c_str(),
             NameOf(reinterpret_cast<uint32_t>(w->m_source)).c_str(), int(w->m_sameSectorHumans),
             NameOf(reinterpret_cast<uint32_t>(w->m_sector)).c_str()) +
           hits + " victims" + VictimsText(w->m_victims);
}
// The timed events' waves: the original's vector at 0x008aee54 read; the port's s_waves is the file's own, so both are
// compared through what TimedEvents_Save writes (all but the actors hit).
using T_TeChunk = uint32_t(__fastcall *)(void *);
std::string TimedSaved()
{
    const std::string file = "ew_timed.sav";
    C_chunk out;
    out.Open(file.c_str(), true);
    const uint32_t r = g_side ? OriginalAt<T_TeChunk>(0x006df890)(&out) & 0xFF : uint32_t(TimedEvents_Save(out));
    out.Close();
    std::string bytes;
    FileText(file, bytes);
    return F("%d ", int(r)) + Hex(bytes);
}
void MakeExplosion(const S_Blast &b, S_Explosion &e)
{
    e.pos = b.pos;
    e.posW = b.posW;
    e.range = b.range;
    e.damage = b.damage;
    e.unknown18 = b.flag;
    e.source = b.source < 0 ? nullptr : reinterpret_cast<C_Actor *>(g_built[g_side][size_t(b.source)].actor);
}
std::string BlastText(const S_Blast &b)
{
    std::string v;
    for (int x : b.volumes)
        v += F(" %d", x);
    return F("at %s w %s range %s damage %s flag %d source %d volumes", V3Text(&b.pos.x).c_str(), FloatText(b.posW).c_str(),
             FloatText(b.range).c_str(), FloatText(b.damage).c_str(), int(b.flag), b.source) +
           v + F(" at %d", b.at);
}
void DeleteWave(void *w)
{
    if (g_side) {
        OriginalAt<T_EwVoid>(O_EW_DTOR)(w);
        _aligned_free(w);
    } else {
        delete static_cast<C_ExplosionWave *>(w);
    }
}
void *NewDefaultWave()
{
    if (g_side) {
        void *w = _aligned_malloc(0x40, 16);
        std::memset(w, 0xCD, 0x40);
        OriginalAt<T_EwVoid>(O_DEFAULT_CTOR)(w);
        return w;
    }
    return new C_ExplosionWave;
}
// The frames of each saved wave's victims, in the file's order: one entry a victim chunk, its frame's name or "" (none).
// Only the chunks the loads go into: 0x2000 > CK_WAVE 0x457, or 0x2000 > 0x1A85 > 1000 > 0x457; then 6000 > 0x17D4 >
// 0x189C, a name.
enum { IN_TOP, IN_SAVE, IN_EVENTS, IN_EVENT, IN_WAVE, IN_WAVE_VICTIM, IN_VICTIM };
void SavedVictims(const std::string &bytes, size_t from, size_t to, std::vector<std::vector<std::string>> &waves, int in)
{
    for (size_t at = from; at + 6 <= to;) {
        uint16_t id;
        uint32_t size;
        std::memcpy(&id, &bytes[at], 2);
        std::memcpy(&size, &bytes[at + 2], 4);
        if (size < 6 || at + size > to)
            return;
        int next = -1;
        if (in == IN_TOP && id == 0x2000)
            next = IN_SAVE;
        else if ((in == IN_SAVE || in == IN_EVENT) && id == 0x457)
            next = IN_WAVE;
        else if (in == IN_SAVE && id == 0x1A85)
            next = IN_EVENTS;
        else if (in == IN_EVENTS && id == 1000)
            next = IN_EVENT;
        else if (in == IN_WAVE && id == 6000)
            next = IN_WAVE_VICTIM;
        else if (in == IN_WAVE_VICTIM && at == from)
            next = IN_VICTIM;                           // (the loads take the first chunk, whatever its id)
        if (next == IN_WAVE)
            waves.emplace_back();
        if (next == IN_WAVE_VICTIM && !waves.empty())
            waves.back().emplace_back();
        if (in == IN_VICTIM && id == 0x189C && !waves.empty() && !waves.back().empty())
            waves.back().back() = std::string(bytes.c_str() + at + 6);
        if (next != -1)
            SavedVictims(bytes, at + 6, at + size, waves, next);
        at += size;
    }
}
// The original's load keeps only the last two victims of a wave: the rest it drops, their frames still referenced (a
// leak); the port releases them (its fix). Here the original's are released after its load, the releases unlogged on
// both sides during a load: the reference counts after it compared.
void ReleaseLeakedVictims(const std::string &bytes)
{
    std::vector<std::vector<std::string>> waves;
    SavedVictims(bytes, 0, bytes.size(), waves, IN_TOP);
    for (const std::vector<std::string> &names : waves)
        for (size_t i = 0; i + 2 < names.size(); ++i)
            if (!names[i].empty())
                if (uint8_t *f = FindByName(names[i].c_str()))
                    AsFrame(f)->Release();
}
// Loads a file of these bytes (a 0x2000 chunk, then 0x3000); the depth after, the chunk that follows and the bytes.
std::string LoadBytes(const std::string &file, const std::string &bytes, const std::function<void(C_chunk &)> &load)
{
    g_overrides[Lower(file)] = bytes;
    C_chunk in;
    in.Open(file.c_str(), false);
    uint16_t id = 0;
    in.Descend(id);
    g_extraQuiet.insert("I3D_frame::Release");
    load(in);
    if (g_side)
        ReleaseLeakedVictims(bytes);
    g_extraQuiet.erase("I3D_frame::Release");
    const int depth = in.m_depth;
    in.Ascend();
    uint16_t after = 0;
    in.Descend(after);
    in.Close();
    return F("depth %d next %04x bytes ", depth, unsigned(after)) + Hex(bytes);
}
// Saves into a file of its own and loads it back.
std::string SaveLoad(const std::function<void(C_chunk &)> &save, const std::function<void(C_chunk &)> &load, int index)
{
    const std::string file = F("ew_save%d.sav", index);
    C_chunk out;
    out.Open(file.c_str(), true);
    out.Begin(0x2000);
    save(out);
    out.Ascend();
    out.Begin(0x3000);
    out.Write(int(7));
    out.Ascend();
    out.Close();
    std::string bytes;
    FileText(file, bytes);
    return LoadBytes(file, bytes, load);
}

// ---- made save data: fields in any subset and order, unknown ones, empty chunks ----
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
    void Text(const std::string &s) { out.append(s.c_str(), s.size() + 1); }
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
    float Pick() { static const float v[] = {0.0f, 0.5f, 1.0f, 2.5f, -3.0f, 10.0f, 40.0f, 1e10f}; return v[I(0, 7)]; }
    void Shuffle(std::vector<int> &v)
    {
        for (size_t i = v.size(); i > 1; --i)
            std::swap(v[i - 1], v[size_t(I(0, int(i) - 1))]);
    }
};
std::string ThingName(S_MadeRng &r, int things) { return F("thing%d", r.I(0, things - 1)); }
// A victim: its place, frame and distance (the original's new victim leaves them as they were); a "weird" one (only where
// the load drops it: both sides' frees would take its null frame) has no 0x17D4 or no frame.
void MadeVictim(S_Writer &w, S_MadeRng &r, int things, bool weird)
{
    w.Begin(6000);
    if (weird && r.P(0.5)) {
        w.End();
        return;
    }
    w.Begin(0x17D4);
    std::vector<int> fields;
    for (int f = 0; f < 4; ++f)
        if (f == 3 ? r.P(0.2) : !weird || (f != 1 && r.P(0.8)))
            fields.push_back(f);
    r.Shuffle(fields);
    for (int f : fields) {
        switch (f) {
        case 0:
            w.Begin(0x1838);
            w.Float(r.Pick());
            w.Float(r.Pick());
            w.Float(r.Pick());
            break;
        case 1:
            w.Begin(0x189C);
            w.Text(ThingName(r, things));
            break;
        case 2:
            w.Begin(0x1900);
            w.Float(r.Pick());
            break;
        default:
            w.Begin(0x1999);
            w.Float(1.0f);
            break;
        }
        w.End();
    }
    w.End();
    w.End();
}
// (Into a new wave, "full": the original's default constructor (0x006de370) leaves the place, radius, damage, range,
// source and flag as they were; its save takes the source's id from what is there, a crash.)
void MadeWave(S_Writer &w, S_MadeRng &r, int things, bool full)
{
    w.Begin(0x457);
    std::vector<int> fields;
    for (int f = 0; f < 9; ++f)
        if (f == 8 ? r.P(0.2) : (full && f <= 5) || r.P(0.75))
            fields.push_back(f);
    r.Shuffle(fields);
    for (int f : fields) {
        if (f == 7) {
            const int n = r.I(0, 4);
            for (int i = 0; i < n; ++i)
                MadeVictim(w, r, things, i + 2 < n && r.P(0.4));
            continue;
        }
        static const uint16_t ids[] = {1000, 2000, 3000, 4000, 5000, 0x157C, 0x1676, 0, 0x1111};
        w.Begin(ids[f]);
        switch (f) {
        case 0:
            w.Float(r.Pick());
            w.Float(r.Pick());
            w.Float(r.Pick());
            break;
        case 1:
        case 2:
        case 3:
            w.Float(r.Pick());
            break;
        case 4: {
            const int source = r.P(0.3) ? -1 : r.P(0.2) ? 999 : 100 + r.I(0, things - 1);
            w.Raw(&source, 4);                          // (never cut short: the original's id is then a stale local)
            break;
        }
        case 5: {
            const uint8_t flag = uint8_t(r.I(0, 1));
            w.Raw(&flag, 1);
            break;
        }
        case 6:
            w.Text(r.P(0.3) ? std::string("nowhere") : ThingName(r, things));
            break;
        default:
            w.Float(2.0f);
            break;
        }
        w.End();
    }
    w.End();
}
// A save's bytes: a wave (or the timed events' waves) in 0x2000, sometimes empty; then 0x3000.
std::string MadeBytes(uint32_t seed, bool timed, int things, bool full)
{
    S_MadeRng r{seed | 1};
    S_Writer w;
    w.Begin(0x2000);
    if (!(r.P(0.1) && (timed || !full))) {
        if (timed) {
            w.Begin(0x1A85);
            for (int n = r.I(0, 3); n > 0; --n) {
                if (r.P(0.2)) {                         // (a foreign chunk next to the events)
                    w.Begin(r.P(0.5) ? 999 : 0x1A86);
                    w.Float(3.0f);
                    w.End();
                }
                w.Begin(1000);
                MadeWave(w, r, things, true);
                w.End();
            }
            w.End();
        } else {
            MadeWave(w, r, things, full);
        }
    }
    const bool empty = w.out.size() == 6;
    w.End();
    if (empty && r.P(0.4))
        return w.out;                                   // (the file's end: the load's first Descend fails)
    w.Begin(0x3000);
    const int seven = 7;
    w.Raw(&seven, 4);
    w.End();
    return w.out;
}

std::string RunOp(const S_Op &op, int index)
{
    const bool o = g_side != 0;
    std::vector<void *> &waves = g_waves[g_side];
    switch (op.kind) {
    case OP_NEW: {
        S_Explosion e;
        MakeExplosion(op.blast, e);
        g_blast = &op.blast;
        void *w;
        if (o) {
            w = _aligned_malloc(0x40, 16);
            std::memset(w, 0xCD, 0x40);
            OriginalAt<T_EwCtor>(O_EW_CTOR)(w, &e);
        } else {
            w = new C_ExplosionWave(e);
        }
        g_blast = nullptr;
        waves.push_back(w);
        return "New " + BlastText(op.blast);
    }
    case OP_STEP: {
        if (waves.empty())
            return "Step (none)";
        void *w = waves[size_t(op.wave) % waves.size()];
        const bool r = o ? (OriginalAt<T_EwStep>(O_STEP)(w, op.time) & 0xFF) != 0 : static_cast<C_ExplosionWave *>(w)->Step(op.time);
        return F("Step %d %d -> %d", int(size_t(op.wave) % waves.size()), op.time, int(r));
    }
    case OP_SAVE_LOAD: {
        if (waves.empty())
            return "SaveLoad (none)";
        const size_t i = size_t(op.wave) % waves.size();
        void *w = waves[i];
        void *into = op.same ? w : NewDefaultWave();
        const std::string r = SaveLoad(
            [&](C_chunk &c) {
                if (o)
                    OriginalAt<T_EwChunk>(O_EW_SAVE)(w, &c);
                else
                    static_cast<C_ExplosionWave *>(w)->Save(c);
            },
            [&](C_chunk &c) {
                if (o)
                    OriginalAt<T_EwChunk>(O_EW_LOAD)(into, &c);
                else
                    static_cast<C_ExplosionWave *>(into)->Load(c);
            },
            index);
        if (!op.same) {
            DeleteWave(w);
            waves[i] = into;
        }
        return F("SaveLoad %d same %d ", int(i), int(op.same)) + r;
    }
    case OP_DELETE: {
        if (waves.empty())
            return "Delete (none)";
        const size_t i = size_t(op.wave) % waves.size();
        DeleteWave(waves[i]);
        waves.erase(waves.begin() + long(i));
        return F("Delete %d", int(i));
    }
    case OP_EXECUTE: {
        S_Explosion e;
        MakeExplosion(op.blast, e);
        g_blast = &op.blast;
        if (o)
            OriginalAt<T_EwVoid>(O_EW_EXECUTE)(&e);
        else
            e.Execute();
        g_blast = nullptr;
        return "Execute " + BlastText(op.blast);
    }
    case OP_TE_UPDATE:
        if (o)
            OriginalAt<T_TeUpdate>(O_TE_UPDATE)(op.time, 0);
        else
            TimedEvents_Update(op.time, false);
        return F("TimedUpdate %d", op.time);
    case OP_TE_SAVE_LOAD: {
        uint32_t rs = 0, rl = 0;
        const std::string r = SaveLoad(
            [&](C_chunk &c) { rs = o ? OriginalAt<T_TeChunk>(O_TE_SAVE)(&c) & 0xFF : uint32_t(TimedEvents_Save(c)); },
            [&](C_chunk &c) { rl = o ? OriginalAt<T_TeChunk>(O_TE_LOAD)(&c) & 0xFF : uint32_t(TimedEvents_Load(c)); },
            index);
        return F("TimedSaveLoad -> %d %d ", int(rs), int(rl)) + r;
    }
    case OP_LOAD_MADE: {
        if (waves.empty())
            return "LoadMade (none)";
        const size_t i = size_t(op.wave) % waves.size();
        void *w = waves[i];
        void *into = op.same ? w : NewDefaultWave();
        const std::string r = LoadBytes(F("ew_made%d.sav", index), MadeBytes(op.made, false, int(g_built[g_side].size()), !op.same),
                                        [&](C_chunk &c) {
                                            if (o)
                                                OriginalAt<T_EwChunk>(O_EW_LOAD)(into, &c);
                                            else
                                                static_cast<C_ExplosionWave *>(into)->Load(c);
                                        });
        if (!op.same) {
            DeleteWave(w);
            waves[i] = into;
        }
        return F("LoadMade %d same %d ", int(i), int(op.same)) + r;
    }
    case OP_TE_LOAD_MADE: {
        uint32_t rl = 0;
        const std::string r = LoadBytes(F("ew_made%d.sav", index), MadeBytes(op.made, true, int(g_built[g_side].size()), true),
                                        [&](C_chunk &c) {
                                            rl = o ? OriginalAt<T_TeChunk>(O_TE_LOAD)(&c) & 0xFF : uint32_t(TimedEvents_Load(c));
                                        });
        return F("TimedLoadMade -> %d ", int(rl)) + r;
    }
    default:
        if (o)
            OriginalAt<T_EwVoid>(O_TE_CLEAR)(nullptr);
        else
            TimedEvents_Clear();
        return "TimedClear";
    }
}

volatile DWORD g_caseStart;
DWORD WINAPI Watchdog(void *)
{
    for (;;) {
        Sleep(1000);
        const DWORD start = g_caseStart;
        if (start && GetTickCount() - start > 60000) {
            std::printf("ew_diff: HANG in %s (%s)\n", g_current.c_str(), g_case);
            std::fflush(stdout);
            ExitProcess(4);
        }
    }
}
int g_ewShow;
void RunEwCase(const S_EwCase &c)
{
    g_caseStart = GetTickCount();
    ++g_ewCases;
    g_holdFrees = true;
    g_current = F("case %d", g_ewCases);
    const uint32_t worldSeed = U32(), fakeBase = U32();
    S_Result r;
    for (int side = 1; side >= 0; --side) {
        g_side = side;
        FreeWorld(side);
        BuildWorld(side, worldSeed);
        if (side) {
            // (The camera's slot +0x44: the overload with the explosion's place, the one the port calls.)
            static const uint32_t index = [] {
                for (int i = 0; i < NCALLS; ++i)
                    if (std::strncmp(CALLS[i].name, "C_CameraModule::SetSpecialMode(int, S_vector4", 45) == 0)
                        return uint32_t(i);
                std::printf("ew_diff: no SetSpecialMode with a vector in the calls\n");
                std::exit(2);
            }();
            g_gameVtables[1]["C_CameraModule"][0x44 / 4] = Thunk(index);
        }
        BuildThings(c);
        if (c.role)
            SetRole(c.role);
        g_noCamera = c.noCamera;
        g_rayBlock = c.rayBlock;
        g_fakeBase = fakeBase;
        g_fakeCount = 0;
        g_log[side].clear();
        std::vector<std::string> &out = side ? r.orig : r.port;
        g_case = SIDE_NAMES[side];
        g_waves[side].clear();
        std::string things;
        for (size_t i = 0; i < c.things.size(); ++i)
            things += F(" %s/%d/%d", KIND_NAMES[c.things[i].kind], c.things[i].frameType, c.things[i].material);
        out.push_back("things" + things);
        for (size_t k = 0; k < c.ops.size(); ++k) {
            ++g_ewOps;
            out.push_back(RunOp(c.ops[k], int(k)));
            for (const std::string &s : g_log[side])
                out.push_back("  call " + s);
            g_log[side].clear();
            for (size_t i = 0; i < g_waves[side].size(); ++i)
                out.push_back(F("  wave %d ", int(i)) + WaveText(g_waves[side][i]));
            g_case = "";                                // (the saves' calls not logged)
            out.push_back("  timed " + TimedSaved());
            g_case = SIDE_NAMES[side];
            g_log[side].clear();
            std::string refs;
            for (const S_Built &b : g_built[side])
                refs += F(" %d", int(AsFrame(b.frame)->m_refCount)) +
                        (b.model ? F("/%d", int(AsFrame(b.model)->m_refCount)) : std::string());
            out.push_back("  refs" + refs);
        }
        // (The waves go before the world.)
        for (void *w : g_waves[side])
            DeleteWave(w);
        g_waves[side].clear();
        if (side)
            OriginalAt<T_EwVoid>(O_TE_CLEAR)(nullptr);
        else
            TimedEvents_Clear();
        g_log[side].clear();
        g_case = "";
    }
    for (const std::string &s : r.port)
        if (s.find("Hit(") != std::string::npos)
            ++g_ewHits;
    static const int only = std::getenv("HD2_EW_ONLY") ? std::atoi(std::getenv("HD2_EW_ONLY")) : 0;
    if (g_ewShow && (!only || only == g_ewCases)) {
        std::printf("%s\n", g_current.c_str());
        for (const std::string &s : r.port)
            std::printf("  %s\n", s.c_str());
        if (g_ewShow == 2)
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

void SetUpEw()
{
    SetUpCmd();
    g_virtuals.push_back({"C_Actor::GetMaterialId", 0xD8, PortSlot(&C_Actor::GetMaterialId), "p", 'i'});
    SetUpEwAnswers();
    const struct {
        uint32_t at;
        const void *to;
    } redirects[] = {
        {0x007e52d8, reinterpret_cast<const void *>(&O_dbgPrintf)},
        {0x007e562e, reinterpret_cast<const void *>(&O_Atexit)},
        {0x007e53c2, reinterpret_cast<const void *>(&O_AlignedMalloc)},
        {0x007e559c, reinterpret_cast<const void *>(&O_AlignedFree)},
        {0x007e53aa, reinterpret_cast<const void *>(&O_dtaOpenWrite)},
        {0x007e5398, reinterpret_cast<const void *>(&O_dtaSeek)},
        {0x007e5392, reinterpret_cast<const void *>(&O_dtaWrite)},
        {0x00718830, reinterpret_cast<const void *>(&O_RayTestThunk)},
    };
    for (const auto &x : redirects)
        RedirectOriginal(x.at, x.to);
}

}  // namespace H

int main()
{
    using namespace H;
    std::puts("ew_diff: main");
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
        std::printf("ew_diff: no original executable (HD2_ORIGINAL_EXE): nothing to compare with\n");
        return 1;
    }
    _controlfp(0x00020000u, 0x00030000u);                       // _PC_24, _MCW_PC: the game's precision
    if (const char *s = std::getenv("HD2_EW_SEED"))
        g_seed = uint32_t(std::strtoul(s, nullptr, 10)) | 1;
    if (const char *s = std::getenv("HD2_EW_SHOW"))
        g_ewShow = std::atoi(s) ? std::atoi(s) : 1;
    int cases = std::getenv("HD2_EW_QUICK") ? 300 : 1500;
    if (const char *s = std::getenv("HD2_EW_CASES"))
        cases = std::atoi(s);
    new (&reinterpret_cast<C_game *>(g_portGameBuf)->m_missionName) C_str();
    SetUp();
    SetUpEw();
    SetMission("AFRICA1");
    CreateThread(nullptr, 0, Watchdog, nullptr, 0, nullptr);
    for (int n = 0; n < cases; ++n)
        RunEwCase(RandomEwCase());
    std::printf("ew_diff: %d cases, %d operations, %d hits, %d calls logged, %d skipped (overruns), %d checks, %d failures\n",
                g_ewCases, g_ewOps, g_ewHits, g_calls[0], g_overruns, checks, failures);
    return failures != 0;
}
