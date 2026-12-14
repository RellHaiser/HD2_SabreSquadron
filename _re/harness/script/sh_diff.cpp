// Shots part 1: the shots and the shot manager (game/shots.cpp, the original's 0x00448270..0x004559c0) against the original
// executable's. cmd_diff.cpp's world, fakes and call logger are included (CMD_DIFF_NO_MAIN); the shots' calls go through
// sh_calls.s / sh_calls.inc (gen_cmd_calls.py sh). Written for the server's copy too: ds_translate.py runs it against
// the dedicated server's executable (-DHD2_DEDICATED), where most of the manager's effects are empty and the shots make
// no visuals. (Its file name is not written here: ds_translate.py leaves a file that names it untranslated.)
//
// The managers are the real ones on each side: the original's at its global (0x0089aac0, made again by its constructor
// 0x0044d920 for each case after its destructor 0x0044dc30), the port's g_shotManager (made again alike); the hit zones
// (0x0089aa50 / g_hitZones) are made by their constructors and get a model now and then (the world's frames: its zones
// answered by the scene's ray test). The weapons are the test's items in each side's layout (firearms, the signal pistol,
// projectile weapons, grenades), their definitions the test's (the original's table at 0x0098b030); the materials table
// is the test's (each side's g_materials: absorption, penetration cost, sounds, effects, decals). The collision world's
// segment query answers hits along the segment on the case's volumes (static ones with a material, dynamic ones of the
// world's actors, doors' and physics objects' without an actor), in each side's vector layout; the scene's ray test hits
// a frame of the tree by the fake sequence. The rigid bodies of thrown items are logged (the original's own code at its
// addresses on its side); their contact callback is called by the test.
//
// Each case runs a random sequence in the case's role: bullets fired (FireBullet / FireBulletFrom: shooters in vehicles
// or not, the local player or not, tracers, fake shots, flares), projectiles fired, items thrown, the manager's Tick and
// Update, the mission's start, stop and restart, saves and loads, explosions (Explode, PlayExplosion, the explosion
// message both ways), hit sounds, bullet hits and effects, the near-miss sound, blood, melee attacks, contacts of thrown
// items. After each operation every shot's fields (each side's offsets), the manager's counts and fields, and every
// call into the game and the engine are compared.
// MinGW; build_sh.bat; runs sh_diff.exe ("sh_diff: N checks, 0 failures"). Env: HD2_SH_CASES (default 1,500;
// HD2_SH_QUICK: 300), HD2_SH_SEED, HD2_SH_SHOW (1: the port's lines; 2: both), HD2_SH_ONLY (the case shown),
// HD2_SH_TRACE (a case's operations as they start).
#define HARNESS_NAME "sh_diff"
#define CMD_CALLS_INC "sh_calls.inc"
#define CMD_DIFF_NO_MAIN
#include "cmd_diff.cpp"

#include <deque>
#include <functional>

#define private public
#define protected public
#include "common/chunk.h"
#include "game/car.h"
#include "game/collision.h"
#include "game/human.h"
#include "game/item_defs.h"
#include "game/items.h"
#include "game/module.h"
#define g_noPhysicsObject g_noPhysicsObjectOfPhysicsH   // (cmd_diff.cpp declares the port's its own way)
#include "game/physics.h"
#undef g_noPhysicsObject
#include "game/shots.h"
#include "net/bitstream.h"
#undef protected
#undef private

// ---- the port's side of what the shots call and the test provides ----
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
static C_ActorCreator *g_creatorTable[ACTOR_TYPE_COUNT];
C_ActorCreator **g_actorCreators = g_creatorTable;

// The module base (game/module.cpp's: the table is the test's).
C_Module *g_modules[MODULE_COUNT];
C_Module::C_Module(int id, const char *name) : m_name(name), m_id(id) { g_modules[id] = this; }
C_Module::~C_Module() { g_modules[m_id] = nullptr; }

// The item definitions: the test's (each side's own table).
namespace H {
constexpr int ITEM_TABLE = 500;
uint8_t *g_portDefs[ITEM_TABLE];
}  // namespace H
C_ItemDef *GetItemDef(int typeId)
{
    return typeId >= 0 && typeId < H::ITEM_TABLE ? reinterpret_cast<C_ItemDef *>(H::g_portDefs[typeId]) : nullptr;
}

// The original inlines these (in FireBullet, OnMessage, SendExplosionMessage): the port's bodies, their calls logged.
I3D_frame *C_WeaponItem::GetBlastDummy()
{
    if (!m_blastDummy)
        m_blastDummy = GetFrame(0)->FindChildFrame("blsdum", FRAME_MASK_DUMMY);
    return m_blastDummy;
}
I3D_frame *C_WeaponItem::GetCartridgeDummy()
{
    if (!m_cartridgeDummy)
        m_cartridgeDummy = GetFrame(0)->FindChildFrame("cardum", FRAME_MASK_DUMMY);
    return m_cartridgeDummy;
}
void C_NetMessage::WritePosition(const S_vector &pos) { WriteQuantized(&pos.x, GetSender(-1), 7); }
void C_NetMessage::ReadPosition(S_vector &pos)
{
    float v[3];
    ReadQuantized(v, GetSender(-1), 7);
    pos = S_vector(v[0], v[1], v[2]);
}
// LS3DF.dll's math (the original's calls go there too; a struct answer's address after `this`).
template <class T> T Ls3dfFn(const char *name) { return reinterpret_cast<T>(reinterpret_cast<void *>(Ls3df(name))); }
S_vector __stdcall S_matrix::GetScale() const
{
    static const auto f = Ls3dfFn<void *(__stdcall *)(const S_matrix *, float *)>("?GetScale@S_matrix@@QBG?AUS_vector@@XZ");
    alignas(16) float r[4] = {};
    f(this, r);
    return S_vector(r[0], r[1], r[2]);
}

namespace H {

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
std::string Fl(float f) { return FloatText(f); }
std::string V3(const void *p) { return VectorText(Ptr(p), 3); }

// ---- the materials: the test's table on each side (g_materials / the original's 0x0097b9b4) ----
constexpr int MATERIALS = 100;
constexpr int HIT_EFFECT_MATERIALS[] = {31, 41, 62, 70};
constexpr uint32_t O_MATERIALS = 0x0097b9b4, O_MATERIAL_COUNT = 0x0097b9b8;
S_MaterialDef *g_matTable[2];
void MakeMaterials(uint32_t seed)
{
    uint32_t s = seed;
    auto next = [&](int n) {
        s = s * 1664525u + 1013904223u;
        return int((s >> 8) % uint32_t(n));
    };
    // (256 entries, MATERIALS of them counted, and a zeroed one before the table: a volume's 8-bit material is read
    // unchecked on both sides, 0xFF as -1, MATERIAL_NONE, by the projectiles' penetration cost.)
    if (!g_matTable[g_side])
        g_matTable[g_side] = static_cast<S_MaterialDef *>(std::calloc(257, sizeof(S_MaterialDef))) + 1;
    S_MaterialDef *t = g_matTable[g_side];
    std::memset(static_cast<void *>(t - 1), 0, 257 * sizeof(S_MaterialDef));
    static const uint32_t absorptions[] = {0, 5, 20, 50, 100, 400};
    static const uint32_t costs[] = {0, 10, 30, 80, 200, MATERIAL_IMPENETRABLE};
    for (int i = 0; i < MATERIALS; ++i) {
        t[i].absorption = absorptions[next(6)];
        t[i].penetrationCost = costs[next(6)];
        t[i].hitSound = next(4) ? next(20) : -1;
        t[i].hitSoundAlternate = next(4) ? next(20) : -1;
        t[i].hitEffect = next(3) ? next(30) : 0;
        t[i].explosionEffect = next(30);
        t[i].decal = next(4) ? next(9) : -1;
        t[i].explosionDecal = next(7);
        t[i].footstepSound = next(10);
    }
    if (g_side) {
        *OriginalAt<S_MaterialDef **>(O_MATERIALS) = t;
        *OriginalAt<uint32_t *>(O_MATERIAL_COUNT) = MATERIALS;
    } else {
        g_materials = t;
        g_materialCount = MATERIALS;
    }
}

// ---- the weapons: items, definitions and components in each side's layout ----
constexpr int ITEM_SIGNAL_PISTOL = 261;
enum { W_FIREARM, W_PISTOL, W_PROJECTILE, W_GRENADE, W_IMPACT, W_KINDS };
struct S_Weapon {
    uint8_t *item, *def, *comp;
    int kind, typeId;
};
std::vector<S_Weapon> g_weapons[2];
void **g_itemVtable[2], **g_compVtable[2];
void MakeWeapons(uint32_t seed)
{
    uint32_t s = seed;
    auto next = [&](int n) {
        s = s * 1664525u + 1013904223u;
        return int((s >> 8) % uint32_t(n));
    };
    static const int typeIds[W_KINDS] = {40, ITEM_SIGNAL_PISTOL, 52, 70, 71};
    for (int kind = 0; kind < W_KINDS; ++kind) {
        S_Weapon w;
        w.kind = kind;
        w.typeId = typeIds[kind];
        w.item = Block(std::max(sizeof(C_WeaponItem), size_t(0xB0)) + 0x40);
        w.def = Block(std::max(sizeof(C_ItemDef), size_t(0x100)) + 0x40);
        w.comp = Block(std::max(sizeof(C_ProjectileWeaponComp), size_t(0x80)) + 0x40);
        Name(w.item, F("weapon %d", kind));
        Name(w.def, F("weapon def %d", kind));
        Name(w.comp, F("weapon comp %d", kind));
        *reinterpret_cast<void ***>(w.item) = g_itemVtable[g_side];
        *reinterpret_cast<void ***>(w.comp) = g_compVtable[g_side];
        static const float damages[] = {0.0f, 35.0f, 80.5f, 250.0f, 1000.0f};
        static const float velocities[] = {0.0f, 50.0f, 300.0f, 750.0f, 900.5f};
        static const float ranges[] = {0.0f, 25.0f, 100.0f, 400.0f};
        static const float falloffs[] = {0.0f, 0.05f, 0.5f, 2.0f};
        static const int fuses[] = {0, 0, 1500, 3000, 4000};
        const float damage = damages[next(5)], velocity = velocities[next(5)], range = ranges[next(4)],
                    falloff = falloffs[next(4)], radius = float(next(10));
        const int fuse = kind == W_IMPACT ? 0 : fuses[next(5)], effect = next(30), sound = next(20), uid = 1000 + kind;
        const int shellSound = next(3) ? next(10) : -1;
        // (The category: a thrown item's bounce sound group, none when 0.)
        const int category = next(4) ? 1 + next(9) : 0;
        const bool projectile = kind >= W_PROJECTILE;
        if (g_side) {
            Mut<uint8_t *>(w.item, 4) = w.def;
            Mut<int>(w.item, 0x0C) = w.typeId;
            Mut<int>(w.item, 0x10) = uid;
            Mut<float>(w.item, 0x50) = 10.0f;
            Mut<int>(w.def, 0x14) = 0x300 + kind;
            Mut<int>(w.def, 0x38) = category;
            Mut<int>(w.def, 0x3C) = shellSound;
            Mut<uint8_t *>(w.def, 0x48) = w.comp;
            OriginalAt<uint8_t **>(0x0098b030)[w.typeId] = w.def;
        } else {
            C_WeaponItem *i = reinterpret_cast<C_WeaponItem *>(w.item);
            C_ItemDef *d = reinterpret_cast<C_ItemDef *>(w.def);
            i->m_def = d;
            i->m_typeId = w.typeId;
            i->m_uid = uid;
            i->m_rounds = 10.0f;
            d->m_textId = 0x300 + kind;
            d->m_category = category;
            d->m_shellSound = shellSound;
            d->m_component = reinterpret_cast<C_ItemComponent *>(w.comp);
            g_portDefs[w.typeId] = w.def;
        }
        // (The components: the same layout on both sides, the headers' offsets.)
        Mut<int>(w.comp, 0x08) = projectile ? ICK_PROJECTILE_WEAPON : ICK_FIREARM;
        Mut<float>(w.comp, 0x10) = damage;
        Mut<int>(w.comp, 0x14) = sound;
        Mut<int>(w.comp, 0x1C) = effect;
        if (projectile) {
            Mut<int>(w.comp, 0x2C) = next(3);
            Mut<float>(w.comp, 0x38) = velocity;
            Mut<float>(w.comp, 0x3C) = range;
            Mut<float>(w.comp, 0x40) = falloff;
            Mut<int>(w.comp, 0x4C) = fuse;
            Mut<int>(w.comp, 0x54) = next(30);
            Mut<int>(w.comp, 0x58) = next(20);
            Mut<float>(w.comp, 0x5C) = damage * 2.0f;
            Mut<float>(w.comp, 0x60) = radius;
        } else {
            Mut<int>(w.comp, 0x28) = next(3);
            Mut<float>(w.comp, 0x34) = velocity;
            Mut<float>(w.comp, 0x38) = range;
            Mut<float>(w.comp, 0x3C) = falloff;
        }
        g_weapons[g_side].push_back(w);
    }
}
void ClearWeapons()
{
    for (int side = 0; side < 2; ++side)
        for (const S_Weapon &w : g_weapons[side]) {
            if (side)
                OriginalAt<uint8_t **>(0x0098b030)[w.typeId] = nullptr;
            else
                g_portDefs[w.typeId] = nullptr;
        }
    g_weapons[0].clear();
    g_weapons[1].clear();
}

uint8_t *g_mesh[2];
void **g_containerVtable[2];

// The humans' containers (the original's +0x74; the hit zones read the head's item); each slot empty.
void MakeContainers()
{
    for (const W_Actor &x : W().actors) {
        if (x.type != ACTOR_HUMAN)
            continue;
        auto **containers = reinterpret_cast<uint8_t **>(Block(ITEM_CONTAINER_COUNT * sizeof(uint8_t *)));
        for (int i = 0; i < ITEM_CONTAINER_COUNT; ++i) {
            containers[i] = Block(0x40);
            *reinterpret_cast<void ***>(containers[i]) = g_containerVtable[g_side];
            Name(containers[i], F("container %d of ", i) + x.name);
        }
        if (g_side)
            *reinterpret_cast<uint8_t ***>(x.bytes + 0x74) = containers;
        else
            reinterpret_cast<C_Actor *>(x.bytes)->m_containers = reinterpret_cast<C_ItemContainer **>(containers);
    }
}                                         // a human's mesh "a" (per case)
uint8_t *WorldFrame(int n) { return W().frames[size_t(n) % W().frames.size()].bytes; }

// ---- the collision volumes the segment queries hit ----
std::vector<S_CollisionVolume *> g_volumes[2];
std::vector<uint8_t *> ActorsOf(int type)
{
    std::vector<uint8_t *> out;
    for (const auto &a : W().actors)
        if (type < 0 || a.type == type)
            out.push_back(a.bytes);
    return out;
}
uint8_t *ActorOf(int type, int n)
{
    const std::vector<uint8_t *> found = ActorsOf(type);
    return found.empty() ? nullptr : found[size_t(n) % found.size()];
}
I3D_frame *ActorFrame(const uint8_t *a)
{
    return g_side ? *reinterpret_cast<I3D_frame *const *>(a + 0x20) : reinterpret_cast<const C_Actor *>(a)->m_frame;
}
void MakeVolumes()
{
    g_volumes[g_side].clear();
    S_World &w = W();
    const int frames = int(w.frames.size());
    for (int i = 0; i < 12; ++i) {
        auto *v = reinterpret_cast<S_CollisionVolume *>(Block(sizeof(S_CollisionVolume) + 0x10));
        new (v) S_CollisionVolume();
        Name(v, F("volume %d", i));
        const int kind = WI(0, 5);
        static const int materials[] = {1, 2, 3, 4, 5, MATERIAL_STOP, MATERIAL_PASS, 12, 0xFF, 7, 31, 41, 62, 70};
        const int material = materials[WI(0, 13)];
        v->flags = uint32_t(material & 0xFF) << 24;
        v->frame = AsFrame(w.frames[size_t(WI(0, frames - 1))].bytes);
        if (kind <= 1) {
            // Level geometry; now and then a visible mesh tested precisely.
            if (WI(0, 2) == 0)
                v->flags |= 0x40;
        } else {
            v->flags |= COLLISION_FLAG_DYNAMIC;
            const int n = WI(0, 1000);
            if (kind > 2) {
                uint8_t *actor = ActorOf(-1, n);
                v->actor = reinterpret_cast<C_Actor *>(actor);
                if (actor)
                    v->frame = ActorFrame(actor);
            }
        }
        g_volumes[g_side].push_back(v);
    }
}

// ---- the shots' state (each side's offsets) ----
constexpr uint32_t O_MANAGER = 0x0089aac0, O_HIT_ZONES = 0x0089aa50;
uint8_t *OrigManager() { return OriginalAt<uint8_t *>(O_MANAGER); }
// The original manager's layout. The server's (DS 0x0046a040, 0xA4 bytes) keeps only the bullet pool (+0xC), the sound
// request (+0x30), the shots (+0x70), the client bullets (+0x80), the client tick (+0x90) and the limits (+0x98): no
// textures, effects or shells.
#ifdef HD2_DEDICATED
constexpr uint32_t MGR_SIZE = 0xA4, MGR_SOUND = 0x30, MGR_SHOTS = 0x70, MGR_CLIENT = 0x80;
#else
constexpr uint32_t MGR_SIZE = 0x154, MGR_SOUND = 0xD0, MGR_SHOTS = 0x110, MGR_CLIENT = 0x120;
#endif
std::vector<uint8_t *> OrigVector(uint32_t at)
{
    std::vector<uint8_t *> out;
    uint8_t **first = Mut<uint8_t **>(OrigManager(), at + 4), **last = Mut<uint8_t **>(OrigManager(), at + 8);
    for (uint8_t **p = first; p && p < last; ++p)
        out.push_back(*p);
    return out;
}
std::string ShotText(const uint8_t *b, bool client = false)
{
    const bool o = g_side != 0;
    const C_Shot *s = reinterpret_cast<const C_Shot *>(b);
    const int type = o ? At<int>(b, 0x5C) : int(s->m_type);
    std::string t = F("shot type %d", type);
    t += " vel " + (o ? V3(b + 0x10) : V3(&s->m_velocity)) + " pos " + (o ? V3(b + 0x20) : V3(&s->m_pos)) + " prev " +
         (o ? V3(b + 0x30) : V3(&s->m_prevPos)) + " step " + (o ? V3(b + 0x40) : V3(&s->m_step));
    t += F(" interp %d trace ", o ? At<int>(b, 0x50) : s->m_interpolation) + Fl(o ? At<float>(b, 0x54) : s->m_traceDistance) +
         " damage " + Fl(o ? At<float>(b, 0x58) : s->m_damage);
    t += F(" shooter %s weapon %s visual %s fake %d rico %d near %d", NameOf(o ? At<uint32_t>(b, 0x60) : Ptr(s->m_shooter)).c_str(),
           NameOf(o ? At<uint32_t>(b, 0x64) : Ptr(s->m_weapon)).c_str(), NameOf(o ? At<uint32_t>(b, 0x68) : Ptr(s->m_visual)).c_str(),
           int(o ? b[0x6C] : s->m_fake), int(o ? b[0x6D] : s->m_ricocheted), int(o ? b[0x6E] : s->m_nearMissPlayed));
    if (type == SHOT_BULLET) {
        const C_BulletShot *x = static_cast<const C_BulletShot *>(s);
        t += " dist " + Fl(o ? At<float>(b, 0x70) : x->m_distance) +
             F(" u74 %d finished %d", o ? At<int>(b, 0x74) : x->m_unknown74, int(o ? b[0x78] : x->m_finished));
        // (The client bullets' end: InitClient's; never set for the others, which the original's pool leaves as its heap
        // had them and the port's constructor sets.)
        if (client)
            t += F(" tmat %d", o ? At<int>(b, 0x80) : x->m_targetMaterial) + " target " + (o ? V3(b + 0x90) : V3(&x->m_target)) +
                 " tnormal " + (o ? V3(b + 0xA0) : V3(&x->m_targetNormal));
        t += F(" flare %d sparks %d burned %d", int(o ? b[0xB0] : x->m_flare), o ? At<int>(b, 0xB4) : x->m_flareSparks,
               int(o ? b[0xB8] : x->m_burnedOut));
    } else if (type == SHOT_PROJECTILE) {
        const C_ProjectileShot *x = static_cast<const C_ProjectileShot *>(s);
        t += F(" trail %d dist ", o ? At<int>(b, 0x70) : x->m_trail) + Fl(o ? At<float>(b, 0x74) : x->m_distance) +
             F(" exploded %d u7c %d flight %d remove %d follows %d fly %s allow %d", int(o ? b[0x78] : x->m_exploded),
               o ? At<int>(b, 0x7C) : x->m_unknown7C, o ? At<int>(b, 0x80) : x->m_flightTime,
               o ? At<int>(b, 0x84) : x->m_removeDelay, int(o ? b[0x88] : x->m_cameraFollows),
               NameOf(o ? At<uint32_t>(b, 0x8C) : Ptr(x->m_flySound)).c_str(), int(o ? b[0x90] : x->m_allowCameraFollow));
    } else if (type == SHOT_THROWN) {
        const C_ThrownShot *x = static_cast<const C_ThrownShot *>(s);
        t += F(" time %d fuse %d state %d normal ", o ? At<int>(b, 0x670) : x->m_time, o ? At<int>(b, 0x674) : x->m_fuseTime,
               o ? At<int>(b, 0x678) : x->m_state) +
             (o ? V3(b + 0x680) : V3(&x->m_normal)) +
             F(" material %d bounce %d timer %d", o ? At<int>(b, 0x690) : x->m_material, o ? At<int>(b, 0x694) : x->m_bounceSound,
               o ? At<int>(b, 0x698) : x->m_bounceSoundTimer);
    }
    return t;
}
std::vector<uint8_t *> Shots()
{
    if (g_side)
        return OrigVector(MGR_SHOTS);
    std::vector<uint8_t *> out;
    for (C_Shot *s : g_shotManager.m_shots)
        out.push_back(reinterpret_cast<uint8_t *>(s));
    return out;
}
std::vector<uint8_t *> ClientBullets()
{
    if (g_side)
        return OrigVector(MGR_CLIENT);
    std::vector<uint8_t *> out;
    for (C_BulletShot *s : g_shotManager.m_clientBullets)
        out.push_back(reinterpret_cast<uint8_t *>(s));
    return out;
}
std::vector<std::string> ManagerState()
{
    std::vector<std::string> out;
    const bool o = g_side != 0;
    uint8_t *m = OrigManager();
    C_ShotManager &p = g_shotManager;
#ifdef HD2_DEDICATED
    // (The server's manager has no effects or models: the port's must stay empty. Its tick and limits are its own
    // offsets.)
    auto count = [&](uint32_t, size_t port) { return o ? 0 : int(port); };
    auto field = [&](uint32_t at, int port) {
        const uint32_t server = at == 0x140 ? 0x90 : at >= 0x148 ? at - 0xB0 : 0;
        return !o ? port : server ? At<int>(m, server) : 0;
    };
#else
    auto count = [&](uint32_t at, size_t port) { return o ? int(OrigVector(at).size()) : int(port); };
    auto field = [&](uint32_t at, int port) { return o ? At<int>(m, at) : port; };
#endif
    out.push_back(F("manager decals %d drops %d pools %d lights %d shells %d clientTick %d max %d %d %d",
                    count(0x7C, p.m_decals.size()), count(0x8C, p.m_bloodDrops.size()), count(0x9C, p.m_bloodPools.size()),
                    count(0xAC, p.m_muzzleLights.size()), count(0x130, p.m_shells.size()), field(0x140, p.m_clientTickTime),
                    field(0x148, p.m_maxDecals), field(0x14C, p.m_maxBloodDrops), field(0x150, p.m_maxBloodPools)));
    out.push_back(F("  models odds %s trace %s shell %s fpv %s", NameOf(field(0xBC, int(Ptr(p.m_weaponOdds)))).c_str(),
                    NameOf(field(0xC0, int(Ptr(p.m_traceModel)))).c_str(), NameOf(field(0xC8, int(Ptr(p.m_shell3rd)))).c_str(),
                    NameOf(field(0xCC, int(Ptr(p.m_shellFpv)))).c_str()));
    const uint8_t *r = o ? m + MGR_SOUND : reinterpret_cast<const uint8_t *>(&p.m_sound);
    out.push_back("  sound pos " + V3(r) + F(" flags %08x attach %s source %s chapter %d group %d", At<uint32_t>(r, 0x10),
                                              NameOf(At<uint32_t>(r, 0x14)).c_str(), NameOf(At<uint32_t>(r, 0x18)).c_str(),
                                              At<int>(r, 0x1C), At<int>(r, 0x20)));
    for (uint8_t *s : Shots())
        out.push_back("  " + ShotText(s));
    for (uint8_t *s : ClientBullets())
        out.push_back("  client " + ShotText(s, true));
    const uint8_t *z = o ? OriginalAt<uint8_t *>(O_HIT_ZONES) : reinterpret_cast<const uint8_t *>(&g_hitZones);
    out.push_back(F("  zones model %s", NameOf(At<uint32_t>(z, 0)).c_str()));
    return out;
}

// ---- the answers ----
std::deque<uint32_t> g_bits[2];
int g_queryHits;                                        // (the case's: how many hits a query answers at most)
void **g_bodyVtable;                                    // (the original's rigid bodies: the logger's slots)
uint8_t *g_physicsModule[2];                            // (each side's: its ApplyImpulse logged)
uint8_t *g_activePlayer[2];                             // (the case's: the player team's active player)
void SetUpShotAnswers()
{
    // The thrown items' rigid bodies: their calls logged; the original's vtable the logger's.
    g_answers["C_RigidBody::C_RigidBody"] = [](const std::vector<uint32_t> &a) {
        if (g_side)
            *reinterpret_cast<void ***>(a[0]) = g_bodyVtable;
        return 0u;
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
    // The segment query: hits along the segment on the case's volumes (each side's vector layout), by the fake sequence.
    g_answers["C_CollisionWorld::QuerySegment"] = [](const std::vector<uint32_t> &a) {
        uint8_t *q = reinterpret_cast<uint8_t *>(a[1]);
        const S_vector from = *reinterpret_cast<const S_vector *>(q), dir = *reinterpret_cast<const S_vector *>(q + 0x10);
        const uint32_t r = NextFake();
        const int n = g_queryHits ? int(r % uint32_t(g_queryHits + 1)) : 0;
        std::vector<S_CollisionHit> hits;
        for (int i = 0; i < n; ++i) {
            const uint32_t x = NextFake();
            S_CollisionHit h{};
            h.distance = float(x % 1000) * 0.001f;
            h.pos = from + dir * h.distance;
            static const S_vector normals[] = {{0, 1, 0}, {1, 0, 0}, {0, 0, -1}, {0.6f, 0.8f, 0}};
            if ((x >> 12) % 5 == 4) {
                h.normal = -dir;
                h.normal.Normalize();
            } else {
                h.normal = normals[(x >> 12) % 5];
            }
            h.volume = g_volumes[g_side][(x >> 16) % g_volumes[g_side].size()];
            hits.push_back(h);
        }
        if (g_side) {
            auto *block = static_cast<S_CollisionHit *>(O_AlignedMalloc(sizeof(S_CollisionHit) * (hits.size() + 1), 16));
            std::copy(hits.begin(), hits.end(), block);
            Mut<S_CollisionHit *>(q, 0x34) = block;
            Mut<S_CollisionHit *>(q, 0x38) = block + hits.size();
            Mut<S_CollisionHit *>(q, 0x3C) = block + hits.size();
        } else {
            reinterpret_cast<S_CollisionQuery *>(q)->hits = hits;
        }
        return uint32_t(n);
    };
    // A human's skinned mesh "a" (the hit zones follow its joints, +0x214: world frames); other children as the
    // world has them.
    {
        auto find = g_answers["I3D_frame::FindChildFrame"];
        g_answers["I3D_frame::FindChildFrame"] = [find](const std::vector<uint32_t> &a) {
            const char *name = reinterpret_cast<const char *>(a[1]);
            if (std::strcmp(name, "a") != 0) {
                // (The hit zones' model "humanzones": its zones c, f, l, ... world frames.)
                static const char zones[] = "cflmhistop";
                const uint32_t found = find(a);
                if (!found && name[0] && !name[1] && std::strchr(zones, name[0]))
                    return Ptr(WorldFrame(30 + int(std::strchr(zones, name[0]) - zones)));
                return found;
            }
            uint8_t *&mesh = g_mesh[g_side];
            if (!mesh) {
                mesh = NewFrame(FRAME_VISUAL, "a");
                AsFrame(mesh)->m_name = W().frames.back().name.c_str();
                W().frames.back().visualType = I3DVISUAL_SINGLEMESH;
                auto **joints = reinterpret_cast<uint8_t **>(Block(64 * sizeof(uint8_t *)));
                for (int i = 0; i < 64; ++i)
                    joints[i] = WorldFrame(i);
                *reinterpret_cast<uint8_t ***>(mesh + 0x214) = joints;
            }
            return Ptr(mesh);
        };
    }
    // No headgear (the helmet's hit is not modelled).
    g_answers["C_ItemContainer::GetItem"] = [](const std::vector<uint32_t> &) { return 0u; };
    // The scene's ray test: the frame itself or one of its children, by the fake sequence, none one time in three; the
    // distance and the normal by the sequence too.
    g_answers["I3D_scene::IntersectFrame"] = [](const std::vector<uint32_t> &a) {
        std::vector<I3D_frame *> all;
        std::function<void(I3D_frame *)> visit = [&](I3D_frame *f) {
            all.push_back(f);
            for (I3D_frame *c = f->m_firstChild; c; c = c->m_nextSibling)
                visit(c);
        };
        if (a[3])
            visit(reinterpret_cast<I3D_frame *>(a[3]));
        const uint32_t r = NextFake();
        if (all.empty() || r % 3 == 0)
            return 0u;
        if (a[4]) {
            I3D_collision_info *info = reinterpret_cast<I3D_collision_info *>(a[4]);
            info->distance = float((r >> 4) % 200) * 0.25f;
            static const S_vector normals[] = {{0, 1, 0}, {-1, 0, 0}, {0, 0, 1}};
            info->normal = normals[(r >> 12) % 3];
        }
        return Ptr(all[(r / 3) % all.size()]);
    };
    // The shot manager's messages: the world's bit stream; their words in turn.
    g_answers["C_NetGame::CreateMessage"] = [](const std::vector<uint32_t> &) { return Ptr(W().bitstream); };
    g_answers["C_BitStream::ReadBits"] = [](const std::vector<uint32_t> &) {
        if (g_bits[g_side].empty())
            return 0u;
        const uint32_t w = g_bits[g_side].front();
        g_bits[g_side].pop_front();
        return w;
    };
    g_answers["I3D_frame::SetOn"] = [](const std::vector<uint32_t> &a) {
        I3D_frame *f = reinterpret_cast<I3D_frame *>(a[0]);
        f->m_frameFlags = (a[1] & 0xFF) ? (f->m_frameFlags | 1u) : (f->m_frameFlags & ~1u);
        return 0u;
    };
    // The components' muzzle velocity: their field (a firearm's +0x34, a projectile weapon's +0x38).
    g_answers["C_WeaponComp::GetMuzzleVelocity"] = [](const std::vector<uint32_t> &a) {
        const uint8_t *c = reinterpret_cast<const uint8_t *>(a[0]);
        return At<uint32_t>(c, At<int>(c, 0x08) == ICK_PROJECTILE_WEAPON ? 0x38 : 0x34);
    };
    // The player team's active player: the case's (a human or none), answered unlogged (the original asks three times
    // where the port asks once).
    g_extraQuiet.insert("C_Team::GetActivePlayer");
    g_answers["C_Team::GetActivePlayer"] = [](const std::vector<uint32_t> &) { return Ptr(g_activePlayer[g_side]); };
    // A position's sector: the primary one (the muzzle lights' and the blood's callers use it unchecked).
    g_answers["I3D_scene::GetSector"] = [](const std::vector<uint32_t> &) { return At<uint32_t>(W().scene, 0x1F8); };
    g_answers["GetPhysicsModule"] = [](const std::vector<uint32_t> &) { return Ptr(g_physicsModule[g_side]); };
    // The muzzle velocity is a field the original reads inline in places: answered unlogged.
    g_extraQuiet.insert("C_WeaponComp::GetMuzzleVelocity");
    // The explosion message's position (ReadQuantized fills the three floats).
    g_answers["C_NetMessage::ReadQuantized"] = [](const std::vector<uint32_t> &a) {
        float *v = reinterpret_cast<float *>(a[1]);
        v[0] = 1.5f;
        v[1] = -2.25f;
        v[2] = 40.0f;
        return 0u;
    };
    // The detail settings (decals on or off: IsEnabled's answer by the fake sequence).
    g_answers["C_GameProfile::GetDetailSettings"] = [](const std::vector<uint32_t> &) {
        static uint8_t *settings[2];
        if (!settings[g_side])
            settings[g_side] = static_cast<uint8_t *>(std::calloc(1, 0x100));
        Name(settings[g_side], "detail settings");
        return Ptr(settings[g_side]);
    };
    // The camera module (the world's: SetSpecialMode logged; a projectile's camera follows it).
    g_answers["GetCameraModule"] = [](const std::vector<uint32_t> &) { return Ptr(W().cameraModule); };
    g_extraQuiet.insert("GetCameraModule");
    // The camera: its position and direction by the fake sequence (the hit effects' "in front" test).
    g_answers["C_CameraModule::GetCameraPos"] = [](const std::vector<uint32_t> &a) {
        float *pos = reinterpret_cast<float *>(a[2]);
        static const float values[] = {0.0f, 2.0f, -3.0f, 10.0f, 100.0f};
        pos[0] = values[NextFake() % 5];
        pos[1] = values[NextFake() % 5];
        pos[2] = values[NextFake() % 5];
        pos[3] = 1.0f;
        return 1u;
    };
    g_answers["C_CameraModule::GetCameraDir"] = [](const std::vector<uint32_t> &a) {
        float *dir = reinterpret_cast<float *>(a[2]);
        static const float dirs[][4] = {{0.0f, 0.0f, 1.0f, 0.0f}, {0.6f, 0.0f, 0.8f, 0.0f}, {0.0f, -0.6f, 0.8f, 0.5f},
                                        {-1.0f, 0.0f, 0.0f, 0.0f}, {0.0f, 1.0f, 0.0f, 1.0f}};
        std::memcpy(dir, dirs[NextFake() % 5], 16);
        return 1u;
    };
    // (Now and then one of the materials a projectile passing through shows a hit effect for: 31..34, 41, 43, 62,
    // 70, HasProjectileHitEffect.)
    g_answers["C_Actor::GetMaterialId"] = [](const std::vector<uint32_t> &) {
        const uint32_t r = NextFake();
        return r % 5 == 0 ? uint32_t(HIT_EFFECT_MATERIALS[r / 5 % 4]) : r % 30;
    };
    g_answers["C_Car::GetHitMaterial"] = [](const std::vector<uint32_t> &) {
        const uint32_t r = NextFake();
        return r % 4 == 0 ? uint32_t(MATERIAL_NONE) : r % 5 == 1 ? uint32_t(HIT_EFFECT_MATERIALS[r / 5 % 4]) : r % 30;
    };
    // The shots' visuals (tracers, projectile models): new visual frames, named in turn.
    g_answers["I3D_driver::CreateVisual"] = [](const std::vector<uint32_t> &a) {
        uint8_t *b = NewFrame(FRAME_VISUAL, F("visual%d", W().created++));
        AsFrame(b)->m_name = W().frames.back().name.c_str();
        // (Each kind's engine class: its own slots.)
        const char *cls = a[1] == I3DVISUAL_PROJECTOR ? "I3D_projector_visual"
                        : a[1] == I3DVISUAL_BILLBOARD ? "I3D_billboard_visual"
                        : a[1] == I3DVISUAL_LENSFLARE ? "I3D_lensflare_visual" : "I3D_object_visual";
        *reinterpret_cast<void ***>(b) = EngineVtable(cls);
        W().frames.back().visualType = a[1];
        return Ptr(b);
    };
    // A weapon's frame: a world frame of its kind's.
    g_answers["C_Item::GetFrame"] = [](const std::vector<uint32_t> &a) {
        for (const S_Weapon &w : g_weapons[g_side])
            if (Ptr(w.item) == a[0])
                return Ptr(WorldFrame(20 + w.kind));
        return 0u;
    };
    // The textures (the manager's decals and splats): each an image of the test's.
    g_answers["GetIGraph"] = [](const std::vector<uint32_t> &) {
        static uint8_t *igraph[2];
        if (!igraph[g_side]) {
            igraph[g_side] = static_cast<uint8_t *>(std::calloc(1, 0x100));
            *reinterpret_cast<void ***>(igraph[g_side]) = EngineVtable("IGraph");
        }
        Name(igraph[g_side], "igraph");
        return Ptr(igraph[g_side]);
    };
    g_extraQuiet.insert("GetIGraph");
    g_answers["IGraph::LoadTexture"] = [](const std::vector<uint32_t> &a) {
        const char *file = reinterpret_cast<const char *>(a[1]);
        uint8_t *image = Block(0x20);
        *reinterpret_cast<void ***>(image) = EngineVtable("IImage");
        Name(image, std::string("image ") + file);
        *reinterpret_cast<uint8_t **>(a[4]) = image;
        return 0u;
    };
}

// ---- the operations ----
enum { OP_BULLET, OP_PROJECTILE, OP_THROW, OP_TICK, OP_UPDATE, OP_MISSION, OP_SAVE_LOAD, OP_EXPLODE, OP_PLAY_EXPLOSION,
       OP_HIT_SOUND, OP_BULLET_HIT, OP_HIT_EFFECT, OP_NEAR_MISS, OP_BLOOD, OP_MELEE, OP_MESSAGE, OP_CONTACT, OP_KINDS };
const char *const OP_KIND_NAMES[] = {"Bullet", "Projectile", "Throw", "Tick", "Update", "Mission", "SaveLoad", "Explode",
                                     "PlayExplosion", "HitSound", "BulletHit", "HitEffect", "NearMiss", "Blood", "Melee",
                                     "Message", "Contact"};
struct S_ShOp {
    int kind = 0;
    int a = 0, b = 0, c = 0, d = 0, e = 0;
};
struct S_ShCase {
    std::vector<S_ShOp> ops;
    uint32_t role = GAME_ROLE_LOCAL;
    uint32_t seed = 0;
    int queryHits = 0;
    bool zones = false;
    int player = 0;                                     // (0: none; else the human of this number)
};
int g_shCases, g_opCounts[OP_KINDS];
S_ShCase RandomShCase()
{
    S_ShCase c;
    static const uint32_t roles[] = {GAME_ROLE_LOCAL, GAME_ROLE_SERVER, GAME_ROLE_CLIENT, GAME_ROLE_SERVER | GAME_ROLE_CLIENT};
    c.role = roles[I(0, 3)];
    c.seed = U32();
    c.queryHits = I(0, 4);
    c.zones = P(0.5);
    c.player = P(0.2) ? 0 : I(1, 1000);
    const int count = P(0.1) ? I(40, 100) : I(4, 30);
    for (int i = 0; i < count; ++i) {
        S_ShOp op;
        const int r = I(0, 99);
        op.kind = r < 18 ? OP_BULLET : r < 25 ? OP_PROJECTILE : r < 30 ? OP_THROW : r < 48 ? OP_TICK : r < 58 ? OP_UPDATE
                : r < 62 ? OP_MISSION : r < 65 ? OP_SAVE_LOAD : r < 68 ? OP_EXPLODE : r < 71 ? OP_PLAY_EXPLOSION
                : r < 74 ? OP_HIT_SOUND : r < 77 ? OP_BULLET_HIT : r < 80 ? OP_HIT_EFFECT : r < 83 ? OP_NEAR_MISS
                : r < 87 ? OP_BLOOD : r < 92 ? OP_MELEE : r < 96 ? OP_MESSAGE : OP_CONTACT;
        op.a = I(0, 1000);
        op.b = I(0, 1000);
        op.c = I(0, 1000);
        op.d = I(0, 1000);
        op.e = I(0, 1000);
        c.ops.push_back(op);
    }
    return c;
}

S_vector Pos(int a, int b) { return S_vector(float(a % 41 - 20) * 0.5f, float(b % 9) * 0.25f, float((a + b) % 37 - 18) * 0.5f); }
S_vector Dir(int a)
{
    static const S_vector dirs[] = {{0, 0, 1}, {1, 0, 0}, {0.6f, 0, 0.8f}, {0, -1, 0}, {0, 0.6f, 0.8f}, {-0.48f, 0.6f, -0.64f},
                                    {0, 0, 0}, {0.3f, 0.1f, 0.2f}};
    return dirs[a % 8];
}
uint8_t *Weapon(int kind) { return g_weapons[g_side][size_t(kind)].item; }

using T_Mgr0 = void(TC *)(void *);
using T_MgrInt = void(TC *)(void *, int);
constexpr uint32_t O_CTOR = 0x0044d920, O_DTOR = 0x0044dc30, O_TICK = 0x00451ec0, O_UPDATE = 0x00451fb0,
                   O_START = 0x0044dde0, O_STOP = 0x0044e110, O_MESSAGE = 0x00452bd0, O_RESTART = 0x00452280,
                   O_SAVE = 0x004524c0, O_LOAD = 0x004527e0, O_FIRE_BULLET = 0x00451100, O_FIRE_FROM = 0x00450d30,
                   O_FIRE_PROJECTILE = 0x00451670, O_THROW = 0x00450400, O_EXPLODE = 0x00451990,
                   O_PLAY_EXPLOSION = 0x00451a80, O_HIT_SOUND = 0x00451b00, O_BULLET_HIT = 0x00451bc0,
                   O_HIT_EFFECT = 0x00451c00, O_NEAR_MISS = 0x00451e40, O_BLOOD_POOL = 0x0044f2b0, O_SPRAY = 0x0044f4d0,
                   O_SPRAY_RANDOM = 0x0044f4f0, O_SPLAT = 0x0044f740, O_MELEE = 0x00451230, O_SEND_EXPLOSION = 0x00451900,
                   O_CONTACT = 0x0044d570, O_ZONES_CTOR = 0x00455370, O_POOL_NODE = 0x00453460;

std::string RunShOp(const S_ShOp &op, int index)
{
    const bool o = g_side != 0;
    uint8_t *m = o ? OrigManager() : reinterpret_cast<uint8_t *>(&g_shotManager);
    C_ShotManager &p = g_shotManager;
    const S_vector pos = Pos(op.a, op.b), dir = Dir(op.c);
    switch (op.kind) {
    case OP_BULLET: {
        uint8_t *shooter = ActorOf(ACTOR_HUMAN, op.a);
        if (!shooter)
            return "Bullet (no human)";
        const int kind = op.b % 5 == 0 ? W_PISTOL : W_FIREARM;
        uint8_t *weapon = Weapon(kind);
        const S_vector d = dir * (op.e % 3 ? 1.0f : 0.5f);
        const bool tracer = op.d & 1;
        const uint32_t flags = op.d % 7 == 0 ? 0x100u | uint32_t(op.e & 1) : (op.d & 4 ? 1u : 0u);
        const int shell = op.e % 4 ? op.e % 10 : -1;
        if (op.d & 2) {
            if (o)
                OriginalAt<void(TC *)(void *, void *, void *, const S_vector *, const S_vector *, bool, uint32_t, int)>(O_FIRE_BULLET)(
                    m, shooter, weapon, &pos, &d, tracer, flags, shell);
            else
                p.FireBullet(reinterpret_cast<C_Actor *>(shooter), reinterpret_cast<C_Item *>(weapon), pos, d, tracer, flags, shell);
            return F("FireBullet %s %d %d %x %d ", NameOf(Ptr(shooter)).c_str(), kind, int(tracer), flags, shell) + V3(&pos) + " " +
                   V3(&d);
        }
        uint8_t *muzzle = op.e % 3 ? WorldFrame(op.e) : nullptr, *eject = op.e % 5 ? WorldFrame(op.e / 5) : nullptr;
        if (o)
            OriginalAt<void(TC *)(void *, void *, void *, const S_vector *, const S_vector *, void *, void *, bool, uint32_t, int)>(
                O_FIRE_FROM)(m, shooter, weapon, &pos, &d, muzzle, eject, tracer, flags, shell);
        else
            p.FireBulletFrom(reinterpret_cast<C_Human *>(shooter), reinterpret_cast<C_WeaponItem *>(weapon), pos, d,
                             AsFrame(muzzle), AsFrame(eject), tracer, flags, shell);
        return F("FireBulletFrom %s %d %s %s %d %x %d ", NameOf(Ptr(shooter)).c_str(), kind, NameOf(Ptr(muzzle)).c_str(),
                 NameOf(Ptr(eject)).c_str(), int(tracer), flags, shell) +
               V3(&pos) + " " + V3(&d);
    }
    case OP_PROJECTILE: {
        uint8_t *shooter = op.a % 4 ? ActorOf(ACTOR_HUMAN, op.a) : ActorOf(-1, op.a);
        if (!shooter)
            return "Projectile (no actor)";
        uint8_t *weapon = Weapon(W_PROJECTILE), *model = op.b % 3 ? WorldFrame(op.b) : nullptr;
        const int trail = op.c % 3 ? op.c % 20 : -1;
        const bool fly = op.d & 1, follow = op.d & 2;
        const uint32_t flags = op.d & 4 ? 1u : 0u;
        if (o)
            OriginalAt<void(TC *)(void *, void *, void *, const S_vector *, const S_vector *, void *, int, bool, bool, uint32_t)>(
                O_FIRE_PROJECTILE)(m, shooter, weapon, &pos, &dir, model, trail, fly, follow, flags);
        else
            p.FireProjectile(reinterpret_cast<C_Actor *>(shooter), reinterpret_cast<C_Item *>(weapon), pos, dir, AsFrame(model),
                             trail, fly, follow, flags);
        return F("FireProjectile %s %s %d %d %d %x ", NameOf(Ptr(shooter)).c_str(), NameOf(Ptr(model)).c_str(), trail, int(fly),
                 int(follow), flags) +
               V3(&pos) + " " + V3(&dir);
    }
    case OP_THROW: {
        uint8_t *thrower = ActorOf(ACTOR_HUMAN, op.a);
        if (!thrower)
            return "Throw (no human)";
        uint8_t *item = Weapon(op.b & 1 ? W_GRENADE : W_IMPACT);
        const bool fake = op.d % 5 == 0;
        if (o)
            OriginalAt<void(TC *)(void *, void *, void *, const S_vector *, const S_vector *, bool)>(O_THROW)(m, thrower, item, &pos,
                                                                                                               &dir, fake);
        else
            p.ThrowItem(reinterpret_cast<C_Actor *>(thrower), reinterpret_cast<C_Item *>(item), pos, dir, fake);
        return F("ThrowItem %s %s %d ", NameOf(Ptr(thrower)).c_str(), NameOf(Ptr(item)).c_str(), int(fake)) + V3(&pos) + " " + V3(&dir);
    }
    case OP_TICK: {
        static const int times[] = {100, 100, 100, 50, 0, 200, 1};
        const int t = times[op.a % 7];
        if (o)
            OriginalAt<T_MgrInt>(O_TICK)(m, t);
        else
            p.Tick(t);
        return F("Tick %d", t);
    }
    case OP_UPDATE: {
        static const int times[] = {16, 33, 100, 101, 0, 250};
        const int t = times[op.a % 6];
        if (o)
            OriginalAt<T_MgrInt>(O_UPDATE)(m, t);
        else
            p.Update(t);
        return F("Update %d", t);
    }
    case OP_MISSION: {
        const bool server = op.b & 1;
        const int what = op.a % 3;
        const uint32_t at = what == 0 ? O_START : what == 1 ? O_STOP : O_RESTART;
        if (o) {
            OriginalAt<T_MgrInt>(at)(m, server);
            // The port's fix: the client bullets recycled into the pool (the original keeps them, their shooters perhaps
            // deleted, into the next mission). Done to the original's here: each Recycled (slot 0x10) and put as its
            // tick puts one (0x00451f22: a node from 0x00453460, pushed on the list at +0xC); StopMission's then cleared
            // with the pool (left unused here).
            if (what != 0) {
                uint8_t *mgr = static_cast<uint8_t *>(m);
                uint8_t **&first = *reinterpret_cast<uint8_t ***>(mgr + MGR_CLIENT + 4);
                uint8_t **&last = *reinterpret_cast<uint8_t ***>(mgr + MGR_CLIENT + 8);
                for (uint8_t **b = first; b && b != last; ++b) {
                    (*reinterpret_cast<void(TC ***)(void *)>(*b))[4](*b);
                    if (what == 1)
                        continue;
                    uint8_t *pool = mgr + 0xC;
                    auto *node = OriginalAt<uint32_t *(TC *)(void *)>(O_POOL_NODE)(pool);
                    node[0] = Ptr(*b);
                    node[1] = *reinterpret_cast<uint32_t *>(pool + 4);
                    *reinterpret_cast<uint32_t **>(pool + 4) = node;
                    ++*reinterpret_cast<int *>(pool + 0x10);
                }
                last = first;
            }
        } else if (what == 0)
            p.StartMission(server);
        else if (what == 1)
            p.StopMission(server);
        else
            p.RestartMission(server);
        return F("%s %d", what == 0 ? "StartMission" : what == 1 ? "StopMission" : "RestartMission", int(server));
    }
    case OP_SAVE_LOAD: {
        const std::string file = F("sh_save%d.sav", index);
        C_chunk save;
        save.Open(file.c_str(), true);
        save.Begin(0x2000);
        const bool rs = o ? OriginalAt<bool(TC *)(void *, void *)>(O_SAVE)(m, &save) : p.SaveGame(save);
        save.Ascend();
        save.Close();
        std::string bytes;
        FileText(file, bytes);
        std::string hex;
        for (unsigned char ch : bytes)
            hex += F("%02x", ch);
        C_chunk chunk;
        chunk.Open(file.c_str(), false);
        uint16_t id;
        chunk.Descend(id);
        const bool rl = o ? OriginalAt<bool(TC *)(void *, void *)>(O_LOAD)(m, &chunk) : p.LoadGame(chunk);
        chunk.Close();
        return F("SaveGame -> %d LoadGame -> %d bytes ", int(rs), int(rl)) + hex;
    }
    case OP_EXPLODE: {
        uint8_t *source = op.a % 3 ? ActorOf(-1, op.a) : nullptr;
        static const float ranges[] = {0.0f, 5.0f, 12.5f, -1.0f};
        static const float damages[] = {100.0f, 0.0f, 33.5f, 500.0f};
        const float range = ranges[op.b % 4], damage = damages[op.c % 4];
        const int sound = op.d % 30;
        if (o)
            OriginalAt<void(TC *)(void *, void *, const S_vector *, float, float, int)>(O_EXPLODE)(m, source, &pos, range, damage, sound);
        else
            p.Explode(reinterpret_cast<C_Actor *>(source), pos, range, damage, sound);
        return F("Explode %s ", NameOf(Ptr(source)).c_str()) + Fl(range) + " " + Fl(damage) + F(" %d ", sound) + V3(&pos);
    }
    case OP_PLAY_EXPLOSION: {
        const int effect = op.a % 50, material = op.b % 5 ? op.b % MATERIALS : -1, sound = op.c % 30;
        if (op.d & 1) {
            if (o)
                OriginalAt<void(__stdcall *)(const S_vector *, int)>(O_SEND_EXPLOSION)(&pos, material);
            else
                SendExplosionMessage(pos, material);
            return F("SendExplosionMessage %d ", material) + V3(&pos);
        }
        if (o)
            OriginalAt<void(TC *)(void *, const S_vector *, const S_vector *, int, int, int)>(O_PLAY_EXPLOSION)(m, &pos, &dir, effect,
                                                                                                               material, sound);
        else
            p.PlayExplosion(pos, dir, effect, material, sound);
        return F("PlayExplosion %d %d %d ", effect, material, sound) + V3(&pos) + " " + V3(&dir);
    }
    case OP_HIT_SOUND: {
        uint8_t *source = op.a % 3 ? ActorOf(-1, op.a) : nullptr;
        const int material = op.b % 6 ? op.b % MATERIALS : (op.b & 1 ? -1 : 200);
        const bool alternate = op.c & 1, silent = op.c & 2;
        if (o)
            OriginalAt<void(TC *)(void *, void *, int, const S_vector *, bool, bool)>(O_HIT_SOUND)(m, source, material, &pos, alternate,
                                                                                                silent);
        else
            p.PlayHitSound(reinterpret_cast<C_Actor *>(source), material, pos, alternate, silent);
        return F("PlayHitSound %s %d %d %d ", NameOf(Ptr(source)).c_str(), material, int(alternate), int(silent)) + V3(&pos);
    }
    case OP_BULLET_HIT: {
        uint8_t *shooter = op.a % 3 ? ActorOf(ACTOR_HUMAN, op.a) : nullptr, *frame = op.d % 3 ? WorldFrame(op.d) : nullptr;
        const int material = op.b % 6 ? op.b % MATERIALS : -1;
        if (o)
            OriginalAt<void(TC *)(void *, void *, void *, int, const S_vector *, const S_vector *)>(O_BULLET_HIT)(m, shooter, frame,
                                                                                                                material, &pos, &dir);
        else
            p.OnBulletHit(reinterpret_cast<C_Actor *>(shooter), AsFrame(frame), material, pos, dir);
        return F("OnBulletHit %s %s %d ", NameOf(Ptr(shooter)).c_str(), NameOf(Ptr(frame)).c_str(), material) + V3(&pos) + " " +
               V3(&dir);
    }
    case OP_HIT_EFFECT: {
        // (A material of the table: the callers pass none other, and both read the table at the index unchecked.)
        const int material = op.b % MATERIALS;
        if (o)
            OriginalAt<void(TC *)(void *, int, const S_vector *, const S_vector *)>(O_HIT_EFFECT)(m, material, &pos, &dir);
        else
            p.PlayHitEffect(material, pos, dir);
        return F("PlayHitEffect %d ", material) + V3(&pos) + " " + V3(&dir);
    }
    case OP_NEAR_MISS:
        if (o)
            OriginalAt<void(TC *)(void *, const S_vector *)>(O_NEAR_MISS)(m, &pos);
        else
            p.PlayNearMissSound(pos);
        return "PlayNearMissSound " + V3(&pos);
    case OP_BLOOD: {
#ifdef HD2_DEDICATED
        const int what = op.a % 2;                          // (the server has no AddBloodSplat or AddBloodPool)
#else
        const int what = op.a % 4;
#endif
        static const uint32_t at[] = {O_SPRAY_RANDOM, O_SPRAY, O_SPLAT, O_BLOOD_POOL};
        static const char *const names[] = {"SprayBloodRandom", "SprayBlood", "AddBloodSplat", "AddBloodPool"};
        const float size = float(op.b % 5) * 0.5f;
        if (o) {
            if (what == 3)
                OriginalAt<void(TC *)(void *, const S_vector *, const S_vector *, float)>(at[what])(m, &pos, &dir, size);
            else
                OriginalAt<void(TC *)(void *, const S_vector *, const S_vector *)>(at[what])(m, &pos, &dir);
        } else if (what == 0)
            p.SprayBloodRandom(pos, dir);
        else if (what == 1)
            p.SprayBlood(pos, dir);
        else if (what == 2)
            p.AddBloodSplat(pos, dir);
        else
            p.AddBloodPool(pos, dir, size);
        return std::string(names[what]) + " " + V3(&pos) + " " + V3(&dir) + (what == 3 ? " " + Fl(size) : std::string());
    }
    case OP_MELEE: {
        uint8_t *attacker = ActorOf(ACTOR_HUMAN, op.a);
        if (!attacker)
            return "Melee (no human)";
        uint8_t *weapon = Weapon(op.b % 2 ? W_FIREARM : W_PROJECTILE);
        const bool backstab = op.c & 1;
        if (o)
            OriginalAt<void(__stdcall *)(void *, void *, bool, const S_vector *, const S_vector *)>(O_MELEE)(attacker, weapon, backstab,
                                                                                                          &pos, &dir);
        else
            MeleeAttack(reinterpret_cast<C_Actor *>(attacker), reinterpret_cast<C_Item *>(weapon), backstab, pos, dir);
        return F("MeleeAttack %s %s %d ", NameOf(Ptr(attacker)).c_str(), NameOf(Ptr(weapon)).c_str(), int(backstab)) + V3(&pos) + " " +
               V3(&dir);
    }
    case OP_MESSAGE: {
        g_bits[g_side].clear();
        g_bits[g_side].push_back(uint32_t(op.a % 3 == 0 ? 1 : 0));
        g_bits[g_side].push_back(uint32_t(op.b % MATERIALS));
        const bool r = o ? OriginalAt<bool(TC *)(void *, void *)>(O_MESSAGE)(m, W().bitstream)
                         : p.OnMessage(reinterpret_cast<C_BitStream *>(W().bitstream));
        return F("OnMessage %d %d -> %d", op.a % 3 == 0 ? 1 : 0, op.b % MATERIALS, int(r));
    }
    default: {
        // A thrown shot's contact (the rigid body's callback): what it touched, where, the normal.
        uint8_t *shot = nullptr;
        for (uint8_t *s : Shots())
            if ((o ? At<int>(s, 0x5C) : int(reinterpret_cast<C_Shot *>(s)->m_type)) == SHOT_THROWN)
                shot = s;
        if (!shot)
            return "Contact (no thrown shot)";
        S_CollisionVolume *v = g_volumes[g_side][size_t(op.b) % g_volumes[g_side].size()];
        S_RigidBodyContact contact{};
        contact.volume = v;
        contact.pos = pos;
        contact.normal = Dir(op.d);
        const int event = op.c % 3;
        const int r = o ? OriginalAt<int(__attribute__((fastcall)) *)(int, int, void *, const void *)>(O_CONTACT)(event, 0, shot, &contact)
                        : C_ThrownShot::OnContact(event, 0, shot, &contact);
        return F("OnContact %d %s -> %d ", event, NameOf(Ptr(v)).c_str(), r) + V3(&pos);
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
            std::printf("sh_diff: HANG in %s (%s)\n", g_current.c_str(), g_case);
            std::fflush(stdout);
            ExitProcess(4);
        }
    }
}

// The managers made again (the original's by its constructor after its destructor, the port's alike); the hit zones too.
void RemakeManager(bool zones)
{
    if (g_side) {
        uint8_t *m = OrigManager();
        static bool made;
        if (made)
            OriginalAt<T_Mgr0>(O_DTOR)(m);
        made = true;
        std::memset(m, 0, MGR_SIZE);
        OriginalAt<void *(TC *)(void *, int, const char *)>(O_CTOR)(m, MODULE_SHOTS, "ShotMgr");
        OriginalAt<T_Mgr0>(O_ZONES_CTOR)(OriginalAt<uint8_t *>(O_HIT_ZONES));
    } else {
        g_shotManager.~C_ShotManager();
        new (&g_shotManager) C_ShotManager(MODULE_SHOTS, "ShotMgr");
        new (&g_hitZones) C_HitZones();
    }
    Name(g_side ? static_cast<void *>(OrigManager()) : static_cast<void *>(&g_shotManager), "shot manager");
    // The hit zones' model: a frame of the world and its zones the world's frames.
    uint8_t *z = g_side ? OriginalAt<uint8_t *>(O_HIT_ZONES) : reinterpret_cast<uint8_t *>(&g_hitZones);
    Mut<uint8_t *>(z, 0) = zones ? WorldFrame(1) : nullptr;
    for (int i = 0; i < 10; ++i)
        Mut<uint8_t *>(z, 4 + 4 * i) = zones ? WorldFrame(3 + i) : nullptr;
}

// The logger's sound requests and explosions show their position's w: a stale stack word in the original's (the caller's
// vector copied whole), 0 in the port's. Left out.
std::string WithoutW(const std::string &line)
{
    // (C_Actor::Hit's last word: the part hit, a frame, for the actors other than humans.)
    if (line.rfind("C_Actor::Hit(", 0) == 0) {
        const size_t comma = line.rfind(", ");
        const size_t close = line.find(')', comma);
        if (comma != std::string::npos && close != std::string::npos) {
            const long long v = std::atoll(line.substr(comma + 2, close - comma - 2).c_str());
            const uint32_t w = uint32_t(v);
            return line.substr(0, comma + 2) + (w > 0x10000 ? NameOf(w) : line.substr(comma + 2, close - comma - 2)) +
                   line.substr(close);
        }
    }
    if (line.rfind("C_SoundModule::Play(", 0) != 0 && line.rfind("S_Explosion::Execute(", 0) != 0)
        return line;
    const size_t open = line.find('{');
    if (open == std::string::npos)
        return line;
    size_t at = open + 1;
    for (int i = 0; i < 3 && at != std::string::npos; ++i)
        at = line.find(' ', at) + 1;
    const size_t end = line.find_first_of(" }", at);
    if (at == 0 || end == std::string::npos)
        return line;
    return line.substr(0, at) + "w" + line.substr(end);
}

int g_shShow;
void RunShCase(const S_ShCase &c)
{
    g_caseStart = GetTickCount();
    ++g_shCases;
    g_holdFrees = true;
    g_current = F("case %d", g_shCases);
    const uint32_t worldSeed = U32(), fakeBase = U32(), randSeed = U32();
    g_queryHits = c.queryHits;
    S_Result r;
    for (int side = 1; side >= 0; --side) {
        g_side = side;
        FreeWorld(side);
        g_bits[side].clear();
        BuildWorld(side, worldSeed);
        MakeMaterials(c.seed);
        MakeWeapons(c.seed);
        MakeVolumes();
        MakeContainers();
        g_activePlayer[side] = c.player ? ActorOf(ACTOR_HUMAN, c.player) : nullptr;
        g_mesh[side] = nullptr;
        SetRole(c.role);
        g_fakeBase = fakeBase;
        g_fakeCount = 0;
        g_nextHandle = 1;
        std::srand(randSeed);
        g_log[side].clear();
        std::vector<std::string> &out = side ? r.orig : r.port;
        g_case = SIDE_NAMES[side];
        RemakeManager(c.zones);
        // The client's mission started (the effects' limits: without them the original takes the front of an empty
        // list, as the port does).
        if (side)
            OriginalAt<T_MgrInt>(O_START)(OrigManager(), 0);
        else
            g_shotManager.StartMission(false);
        for (const std::string &s : g_log[side])
            out.push_back("made: call " + s);
        g_log[side].clear();
        for (const std::string &s : ManagerState())
            out.push_back(s);
        static const int trace = std::getenv("HD2_SH_TRACE") ? std::atoi(std::getenv("HD2_SH_TRACE")) : -1;
        for (size_t i = 0; i < c.ops.size(); ++i) {
            ++g_opCounts[c.ops[i].kind];
            if (trace == g_shCases)
                std::printf("trace %s op %d kind %s a %d b %d c %d d %d e %d\n", SIDE_NAMES[side], int(i),
                            OP_KIND_NAMES[c.ops[i].kind], c.ops[i].a, c.ops[i].b, c.ops[i].c, c.ops[i].d, c.ops[i].e);
            out.push_back(RunShOp(c.ops[i], int(i)));
            for (const std::string &s : g_log[side])
                out.push_back("  call " + WithoutW(s));
            g_log[side].clear();
            for (const std::string &s : ManagerState())
                out.push_back("  " + s);
        }
        g_case = "";
    }
    ClearWeapons();
    static const int only = std::getenv("HD2_SH_ONLY") ? std::atoi(std::getenv("HD2_SH_ONLY")) : 0;
    if (g_shShow && (!only || only == g_shCases)) {
        std::printf("%s\n", g_current.c_str());
        for (const std::string &s : r.port)
            std::printf("  %s\n", s.c_str());
        if (g_shShow == 2)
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
}

void SetUpShots()
{
    SetUpCmd();
    SetUpShotAnswers();
    // The virtual calls the shots make on the test's objects (before the world's vtables are made).
    g_virtuals.push_back({"C_Actor::GetMaterialId", 0xD8, PortSlot(&C_Actor::GetMaterialId), "p", 'i'});
    g_virtuals.push_back({"C_WeaponComp::GetMuzzleVelocity", 0x14, PortSlot(&C_WeaponComp::GetMuzzleVelocity), "", 'f'});
    g_virtuals.push_back({"C_PhysicsModuleBase::ApplyImpulse", 0x48, PortSlot(&C_PhysicsModuleBase::ApplyImpulse), "pvvf", 'v'});
    g_virtuals.push_back({"C_ItemContainer::GetItem", 0x40, PortSlot(&C_ItemContainer::GetItem), "", 'p'});
    for (int side = 0; side < 2; ++side) {
        g_side = side;
        g_itemVtable[side] = GameVtable("C_WeaponItem", VirtualSlots("C_WeaponItem::", side != 0));
        g_compVtable[side] = GameVtable("C_WeaponComp", VirtualSlots("C_WeaponComp::", side != 0));
        g_containerVtable[side] = GameVtable("C_ItemContainer", VirtualSlots("C_ItemContainer::", side != 0));
        g_physicsModule[side] = static_cast<uint8_t *>(std::calloc(0x80, 1));
        *reinterpret_cast<void ***>(g_physicsModule[side]) =
            GameVtable("C_PhysicsModuleBase", VirtualSlots("C_PhysicsModuleBase::", side != 0));
        Name(g_physicsModule[side], "physics module");
    }
    // The rigid body's vtable on the original's side: its virtual calls' slots.
    std::vector<std::pair<int, uint32_t>> bodySlots;
    for (int i = 0; i < NCALLS; ++i)
        if (CALLS[i].vt >= 0 && std::strncmp(CALLS[i].name, "C_RigidBody::", 13) == 0)
            bodySlots.push_back({CALLS[i].vt, uint32_t(i)});
    g_bodyVtable = GameVtable("C_RigidBody", bodySlots);
    // The callbacks by name (the contact callback each side passes to its bodies).
    for (int side = 0; side < 2; ++side) {
        g_side = side;
        Name(side ? OriginalAt<void *>(O_CONTACT) : reinterpret_cast<void *>(&C_ThrownShot::OnContact), "OnContact");
    }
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
}

}  // namespace H

int main()
{
    using namespace H;
    std::puts("sh_diff: main");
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
        std::printf("sh_diff: no original executable (HD2_ORIGINAL_EXE): nothing to compare with\n");
        return 1;
    }
    _controlfp(0x00020000u, 0x00030000u);                       // _PC_24, _MCW_PC: the game's precision
    if (const char *s = std::getenv("HD2_SH_SEED"))
        g_seed = uint32_t(std::strtoul(s, nullptr, 10)) | 1;
    if (const char *s = std::getenv("HD2_SH_SHOW"))
        g_shShow = std::atoi(s) ? std::atoi(s) : 1;
    int cases = std::getenv("HD2_SH_QUICK") ? 300 : 1500;
    if (const char *s = std::getenv("HD2_SH_CASES"))
        cases = std::atoi(s);
    new (&reinterpret_cast<C_game *>(g_portGameBuf)->m_missionName) C_str();
    SetUp();
    SetUpShots();
    SetMission("AFRICA1");
    CreateThread(nullptr, 0, Watchdog, nullptr, 0, nullptr);
    for (int n = 0; n < cases; ++n)
        RunShCase(RandomShCase());
    std::string ops;
    for (int i = 0; i < OP_KINDS; ++i)
        ops += F("%s%s %d", i ? ", " : "", OP_KIND_NAMES[i], g_opCounts[i]);
    std::printf("sh_diff: %d cases (%s), %d calls logged, %d skipped (overruns), %d checks, %d failures\n", g_shCases, ops.c_str(),
                g_calls[0], g_overruns, checks, failures);
    return failures != 0;
}
