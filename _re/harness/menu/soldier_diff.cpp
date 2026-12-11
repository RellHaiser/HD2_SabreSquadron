// The equipment menus' soldier (game/menu_soldier.cpp, 0x007d0200 .. 0x007d3650, and its frames' helpers in
// game/equipment_frames.cpp, inlined in the original) against the original executable's. The scene, lights, camera, models
// and item frames are loggers, the matrices' math LS3DF.dll's own on both sides; the weapon pose, the item types, the
// caches and the effects module faked. (The original's inlined caches: their maps' lookups answer.)
//
// A round: the game's camera or none, the soldier set up (a scene, light or camera missing at times), then items put on
// and taken off, uniforms, holsters, animations, ticks, the soldier's words logged after every step; the frames at the end.
//
// Not given (the original crashes or reads what is not there): items in the hands or a long gun of an unknown type over a
// model, backpacks and uniforms of one, anything but a uniform without a model, models without a file name.
// The original's diving gear keeps the bottles' released frame (the port's "Fix"): forgotten here in its ReleaseFrameTree.
// Not compared: m_posW once the model is taken off (the original's stack), the scale's fourth word.
// build_soldier_diff.bat; HD2_PROFILE_ROUNDS (1,500; HD2_PROFILE_QUICK: 300), HD2_PROFILE_SEED.
#include <windows.h>

#include <algorithm>
#include <cmath>
#include <cstdarg>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <random>
#include <string>
#include <vector>

#include "menu_screen.h"

#include "game/equipment_frames.h"
#include "game/game.h"
#include "game/geffects.h"
#include "game/human_weapon_pose.h"
#include "game/item_defs.h"
#include "game/menu_soldier.h"
#include "game/resource_cache.h"

#include "original_exe.h"

#define INTERFACE_FRAMES 420
#include "../interface/interface_kit.inc"
#include "../profile/profile_kit.inc"

template <> HRESULT C_ResourceCache<I3D_model>::OpenInto(I3D_model *, const char *, uint32_t, void *, void *, int);
template <> HRESULT C_ResourceCache<I3D_animation_set>::Get(const char *, I3D_animation_set **, T_CacheErrorProc, void *);

namespace H {

#define TC __attribute__((thiscall))
template <class T> const void *Fn(T f) { return reinterpret_cast<const void *>(f); }

// ---- the engine's objects: every slot used logs its arguments ----
std::string ArgText(int v) { return std::to_string(v); }
std::string ArgText(uint32_t v) { return std::to_string(v); }
std::string ArgText(float v) { return FloatText(v); }
std::string ArgText(const char *v) { return v ? std::string("'") + v + "'" : "null"; }
std::string ArgText(const S_vector *v) { return VecText(*v); }
std::string ArgText(const void *v) { return Name(v); }
template <int SLOT, class... A> uint32_t __stdcall Slot(void *self, A... a)
{
    std::string line = Name(self) + " slot " + std::to_string(SLOT);
    ((line += " " + ArgText(a)), ...);
    g_log.push_back(line);
    return 0;
}
void *g_madeSceneVt[96], *g_sectorVt[64], *g_lightVt[64], *g_cameraVt[64], *g_animVt[8];
struct S_Anim {
    void **vt;
    int refs;
} g_anims[9];
S_Fake g_sector{g_sectorVt}, g_effects{nullptr};

// ---- the frames: 0 .. 119 by name, the others made in turn ----
constexpr int FIRST_MADE = 120;
int g_nextMade;
uint32_t g_missingSeed;
int g_framesMissing;
bool Missing(const std::string &name, int percent)
{
    uint32_t h = g_missingSeed;
    for (char c : name)
        h = (h ^ uint8_t(c)) * 16777619u;
    return int((h >> 8) % 100) < percent;
}
std::map<std::string, int> g_namedFrames;
I3D_frame *NamedFrame(const std::string &name)
{
    const auto it = g_namedFrames.emplace(name, int(g_namedFrames.size())).first;
    if (it->second >= FIRST_MADE) {
        std::printf("too many frames by name\n");
        std::exit(3);
    }
    return FrameAt(it->second);
}
I3D_frame *FindChild(I3D_frame *, const char *name) { return Missing(name, g_framesMissing) ? nullptr : NamedFrame(name); }
I3D_frame *MadeFrame()
{
    if (FIRST_MADE + g_nextMade >= FRAMES) {
        std::printf("too many frames made\n");
        std::exit(3);
    }
    return FrameAt(FIRST_MADE + g_nextMade++);
}

// ---- the world ----
constexpr int TYPES = 24, LAST_TYPE = MAX_ITEM_TYPES - 1;
struct S_Type {
    int carry, behaviour, slot;
    bool gear;
    std::string model;
};
struct S_World {
    std::vector<S_Type> types;                          // (the last one's id is LAST_TYPE)
    std::vector<std::string> files;                     // the models' files, in turn
    int game;                                           // 0 none, 1 no scene, 2 no camera, 3 all
    int setupMissing;                                   // the frame of a set up not made (-1: none)
    uint32_t state5, state6;
    unsigned seed;
} g_w;
int g_setupFrame, g_nextModelFile;
int TypeIndex(int id) { return id == LAST_TYPE ? TYPES : id >= 0 && id < TYPES ? id : -1; }
class C_TestDef : public C_ItemDef {
public:
    C_TestDef() : C_ItemDef(static_cast<E_ItemRecordType>(0), 0) {}
    int index = 0;
    int GetCarryMode() override { return g_w.types[size_t(index)].carry; }
    int GetBehaviour() override { return g_w.types[size_t(index)].behaviour; }
};
C_TestDef *g_portDefs;
struct S_ODef {
    void **vt;
    uint32_t words[0x13];
    int index;
} g_oDefs[TYPES + 1];
void *g_defVt[16];
int TC OD_Carry(S_ODef *d) { return g_w.types[size_t(d->index)].carry; }
int TC OD_Behaviour(S_ODef *d) { return g_w.types[size_t(d->index)].behaviour; }
int DefIndex(const void *d) { return g_side ? static_cast<const C_TestDef *>(d)->index : static_cast<const S_ODef *>(d)->index; }
I3D_frame *__fastcall DefModel(void *d)
{
    Log("type %d GetModel", DefIndex(d));
    return NamedFrame("item" + std::to_string(DefIndex(d) % 6));
}
I3D_frame **__fastcall DefGear(void *d)
{
    static I3D_frame *gear[4];
    for (int k = 0; k < 4; ++k)
        gear[k] = NamedFrame("gear" + std::to_string(k));
    Log("type %d GetDivingGear", DefIndex(d));
    return g_w.types[size_t(DefIndex(d))].gear ? gear : nullptr;
}
int __fastcall HolsterSlot(int type)
{
    const int k = TypeIndex(type);
    return k < 0 ? int(HOLSTER_SLOT_COUNT) : g_w.types[size_t(k)].slot;
}

void RollWorld()
{
    S_World &w = g_w;
    w.types.clear();
    for (int k = 0; k <= TYPES; ++k) {
        S_Type t;
        t.carry = I(0, 8);
        t.behaviour = P(0.4) ? 4 : I(0, 12);
        t.slot = P(0.15) ? int(HOLSTER_SLOT_COUNT) : P(0.4) ? I(2, 3) : I(0, 13);
        t.gear = P(0.3);
        t.model = Pick({"EN01", "GE03", "x", "us03"});
        w.types.push_back(t);
    }
    w.files.clear();
    for (int k = 0; k < 40; ++k) {
        const std::string name = P(0.1) ? "mp_XX99" : P(0.15) ? "mp_EN06" : P(0.15) ? "mp_US03"
                                                  : std::string("mp_") + equipment::g_holsterModels[I(0, int(equipment::g_holsterModelCount) - 1)].model;
        std::string file = (P(0.8) ? "MODELS\\" : P(0.5) ? "a.b\\c\\" : "") + name + Pick({".i3d", ".i3d", "", ".x.y"});
        if (P(0.2))
            for (char &c : file)
                c = char(std::tolower(c));
        w.files.push_back(file);
    }
    w.game = P(0.8) ? 3 : I(0, 2);
    w.setupMissing = P(0.15) ? I(0, 3) : -1;
    w.state5 = uint32_t(I(0, 3));
    w.state6 = uint32_t(I(0, 3));
    w.seed = U32();
    g_missingSeed = U32();
    g_framesMissing = P(0.5) ? Pick({10, 30}) : 0;
    for (int k = 0; k < FRAMES; ++k) {
        RandomFrame(k);
        FrameAt(k)->m_scale = S_vector(F(0.5f, 2), F(0.5f, 2), F(0.5f, 2));
        FrameAt(k)->m_frameFlags |= (P(0.6) ? uint32_t(FRMFLAGS_LMATRIX_VALID) : 0u) | (P(0.5) ? uint32_t(FRMFLAGS_ROT_VALID) : 0u);
    }
    for (int k = 0; k < FRAMES; ++k)
        FrameAt(k)->m_parent = NamedFrame("parent");
    g_arenaStart = g_arena;
}

void *__stdcall DR_CreateFrame(void *, int type)
{
    I3D_frame *f = MadeFrame();
    if (type != FRAME_MODEL && g_setupFrame++ == g_w.setupMissing)
        f = nullptr;
    Log("CreateFrame %d -> %s", type, Name(f).c_str());
    if (!f)
        return nullptr;
    void **const vt = type == FRAME_SCENE ? g_madeSceneVt : type == FRAME_LIGHT ? g_lightVt : type == FRAME_CAMERA ? g_cameraVt : g_frameVt;
    Ref<void *>(f, 0) = vt;
    if (type == FRAME_SCENE) {
        auto *const scene = f;
        Ref<void *>(scene, 0x1F8) = &g_sector;
    }
    return f;
}
// A model opened: its file's name set. (A set of holsters may be missing: "in_...".)
bool OpenModel(void *object, const char *name)
{
    const bool found = !Missing(std::string("file") + name, name[0] == 'm' ? 0 : g_framesMissing);
    Log("OpenInto %s %s -> %d", Name(object).c_str(), name, found);
    Ref<const char *>(object, 0x134) = g_w.files[size_t(g_nextModelFile++) % g_w.files.size()].c_str();
    return found;
}
HRESULT TC OM_OpenInto(void *, void *object, const char *name, uint32_t, void *, void *, int) { return OpenModel(object, name) ? 0 : HRESULT(0x80000001); }
struct S_OString {
    uint32_t allocator;
    const char *text;
};
void *g_mapped;
void **TC O_ModelMap(void *, const S_OString &name)
{
    g_mapped = OpenModel(FrameAt(FIRST_MADE + g_nextMade - 1), name.text) ? &g_mapped : nullptr;
    return &g_mapped;
}
void TC O_ModelDuplicate(void *, void *, void *) {}
void *FindAnim(const char *name)
{
    const bool found = !Missing(name, g_framesMissing / 2);
    Log("animation %s -> %d", name, found);
    if (!found)
        return nullptr;
    uint32_t h = 0;
    for (const char *c = name; *c; ++c)
        h = h * 31 + uint8_t(*c);
    return &g_anims[h % 9];
}
void **TC O_AnimMap(void *, const S_OString &name)
{
    g_mapped = FindAnim(name.text);
    return &g_mapped;
}

void *g_soldier;                                        // the side's
bool CloneTree(I3D_frame **copy, I3D_frame *source, I3D_frame *parent)
{
    *copy = MadeFrame();
    Log("CloneFrameTree %s %s -> %s", Name(source).c_str(), Name(parent).c_str(), Name(*copy).c_str());
    return true;
}
bool __fastcall O_CloneTree(I3D_frame **copy, I3D_frame *source, I3D_frame *parent) { return CloneTree(copy, source, parent); }
void __fastcall ReleaseTree(I3D_frame *f)
{
    Log("ReleaseFrameTree %s", Name(f).c_str());
    if (!g_side && Ref<I3D_frame *>(g_soldier, 0xB8) == f)
        Ref<I3D_frame *>(g_soldier, 0xB8) = nullptr;    // (the port's Fix)
}
void *TC PO_Make(void *p)
{
    Log("pose made");
    return p;
}
void TC PO_End(void *) { Log("pose deleted"); }
void TC PO_Attach(void *, void *model, void *owner, int reload) { Log("pose Attach %s %s %d", Name(model).c_str(), Name(owner).c_str(), reload & 0xFF); }
void TC PO_SetModel(void *, void *model, int behaviour) { Log("pose SetModel %s %d", Name(model).c_str(), behaviour); }
void TC PO_Support(void *, int on) { Log("pose SetSupportHand %d", on & 0xFF); }
void TC PO_Update(void *, int time) { Log("pose Update %d", time); }
bool TC EF_Face(void *, void *model, const char *texture)
{
    Log("SwitchFaceTexture %s %s", Name(model).c_str(), texture ? texture : "null");
    return true;
}
void *O_Effects() { return &g_effects; }
alignas(16) uint8_t g_gameBlocks[2][0x2000];
void *O_Game() { return g_w.game ? g_gameBlocks[g_side] : nullptr; }
void *__cdecl O_AlignedMalloc(size_t size, size_t alignment) { return _aligned_malloc(size, alignment); }
void __cdecl O_AlignedFree(void *p) { _aligned_free(p); }
int __cdecl O_Stricmp(const char *a, const char *b) { return _stricmp(a, b); }

std::string PartName(const void *p)
{
    if (p == &g_sector)
        return "sector";
    for (int k = 0; k < 9; ++k)
        if (p == &g_anims[k])
            return "a" + std::to_string(k);
    return "";
}
bool g_posW;
void Snap()
{
    std::string line = "soldier";
    for (uint32_t at = 0; at < 0x210; at += 4) {
        if ((at == 0xC && !g_posW) || at == 0x1C)
            continue;
        const uint32_t w = Ref<uint32_t>(g_soldier, at);
        char text[16];
        std::snprintf(text, sizeof text, "%x", unsigned(at == 0x70 ? w & 0xFF : at == 0x2C ? (w != 0) : w));
        const std::string name = w > 0xFFFF && at != 0x20C ? Name(reinterpret_cast<const void *>(w)) : "?";
        line += std::string(" ") + (name == "?" ? text : name);
    }
    g_log.push_back(line);
}

struct S_Step {
    int op, a, b;
    uint32_t place;
    bool all;
    float rect[4];
    const char *face;
};
void Test(std::vector<std::string> *logs)
{
    static const char *const faces[] = {"face1", "face2", nullptr};
    RollWorld();
    std::vector<S_Step> steps;
    for (int k = I(1, 12); k-- > 0;) {
        S_Step s;
        s.op = k == 0 && P(0.1) ? 0 : I(1, 17);
        s.a = P(0.85) ? I(0, TYPES - 1) : Pick({-1, LAST_TYPE, LAST_TYPE + 1, 100});
        s.b = I(0, 9);
        s.place = P(0.03) ? Pick({0u, 0x40u, 3u}) : 1u << I(0, 5);
        s.all = P(0.3);
        s.face = Pick(faces);
        steps.push_back(s);
    }
    S_Step first = {};
    first.op = 0;
    steps.insert(steps.begin(), first);
    for (S_Step &s : steps) {
        s.rect[0] = F(-100, 400);
        s.rect[1] = F(-100, 400);
        s.rect[2] = s.rect[0] + F(1, 800);
        s.rect[3] = s.rect[1] + F(1, 800);
    }
    for (int side = 0; side < 2; ++side) {
        g_side = side;
        g_log.clear();
        g_arena = g_arenaStart;
        g_nextMade = g_setupFrame = g_nextModelFile = 0;
        g_posW = true;
        std::srand(g_w.seed);
        g_driverState[5] = g_w.state5;
        g_driverState[6] = g_w.state6;
        I3D_frame *gameScene = NamedFrame("game scene");
        Ref<void *>(gameScene, 0x15C) = g_w.game == 3 ? NamedFrame("game camera") : nullptr;
        (side ? reinterpret_cast<C_game *>(g_gameBlocks[1])->m_scene : Ref<I3D_scene *>(g_gameBlocks[0], 0x18)) =
            g_w.game >= 2 ? reinterpret_cast<I3D_scene *>(gameScene) : nullptr;
        auto *p = new (_aligned_malloc(0x210, 16)) C_MenuSoldier();
        g_soldier = p;
        for (const S_Step &s : steps) {
            const bool known = TypeIndex(s.a) >= 0;
            const bool whole = p->m_scene && p->m_model;
            Log("step %d %d %d place %x", s.op, s.a, s.b, unsigned(s.place));
            if (s.op == 0) {
                if (g_w.game == 3)
                    g_posW = true;
                side ? p->Setup(s.rect[0], s.rect[1], s.rect[2], s.rect[3]) : OThis<void>(0x007d02c0, p, s.rect[0], s.rect[1], s.rect[2], s.rect[3]);
            } else if (s.op < 10) {
                uint32_t place = s.place;
                if (!whole && place != MENU_SOLDIER_HOLSTERS)
                    place = MENU_SOLDIER_BODY;
                if (!known && (place == MENU_SOLDIER_BODY || (place == MENU_SOLDIER_HANDS && p->m_handsModel) || (place == MENU_SOLDIER_LONG_GUN && p->m_longGunModel) ||
                               (place == MENU_SOLDIER_BACKPACK && s.a != -1)))
                    continue;
                side ? p->AddItem(place, s.a) : OThis<void>(0x007d1fc0, p, place, s.a);
            } else if (s.op < 13) {
                uint32_t place = s.place;
                if (!whole)
                    place = MENU_SOLDIER_HOLSTERS;
                if (place == MENU_SOLDIER_BODY)
                    g_posW = false;
                side ? p->RemoveItem(place, s.a, s.all) : OThis<void>(0x007d3080, p, place, s.a, int(s.all));
            } else if (s.op == 13) {
                if (s.b < 2)
                    side ? p->HideHolsters() : OThis<void>(0x007d0f30, p);
                else if (s.b < 5)
                    side ? p->AddToHolsterSlot(HolsterSlot(s.a), s.b) : OThis<void>(0x007d1b40, p, HolsterSlot(s.a), s.b);
                else if (s.b < 7)
                    side ? p->AddToHolster(s.a, s.b) : OThis<void>(0x007d1b20, p, s.a, s.b);
                else {
                    // (At times from a known count, four of it left: the second frame's first.)
                    if (s.all)
                        side ? p->HideHolsters() : OThis<void>(0x007d0f30, p);
                    if (s.all || s.place == 1)
                        side ? p->AddToHolster(s.a, s.b - 2) : OThis<void>(0x007d1b20, p, s.a, s.b - 2);
                    side ? p->RemoveFromHolster(s.a, s.b - 6) : OThis<void>(0x007d1a70, p, s.a, s.b - 6);
                }
            } else if (s.op == 14) {
                if (OriginalHas(0x007d35d0))                // (the server draws none)
                    side ? p->Render() : OThis<void>(0x007d35d0, p);
            } else if (s.op < 17) {
                const int time = s.b * (s.place == 1 ? 200 : 100) + (s.all ? 0 : s.a);
                for (int k = 0; k < 1 + s.b / 3; ++k)
                    side ? p->Tick(time) : OThis<void>(0x007d3510, p, time);
            } else if (whole) {
                if (s.b < 2)
                    side ? p->ResetItems() : OThis<void>(0x007d3220, p);
                else if (s.b < 5)
                    side ? p->SetFace(s.face) : OThis<void>(0x007d3360, p, s.face);
                else if (s.b < 7)
                    side ? p->PlayIdle(s.a % 9) : OThis<void>(0x007d32a0, p, s.a % 9);
                else
                    side ? p->PlayPose(s.a % 12) : OThis<void>(0x007d3310, p, s.a % 12);
            }
            Snap();
        }
        // The panel's end of it.
        if (side) {
            p->Release();
            p->ReleaseDivingGear();
            _aligned_free(p);
        } else {
            void *panel[2] = {nullptr, p};
            OThis<void>(0x00670e40, panel);
        }
        for (int k = 0; k < FIRST_MADE + g_nextMade; ++k) {
            const I3D_frame *f = FrameAt(k);
            if (std::memcmp(g_arena.frames[k], g_arenaStart.frames[k], FRAME_BYTES) != 0)
                g_log.push_back(Name(f) + " " + Hex(Raw(&f->m_localMatrix, 64)) + " " + Hex(Raw(&f->m_rot, 16)) + " " + Hex(Raw(&f->m_scale, 12)) + " " +
                                Hex(Raw(&f->m_frameFlags, 4)) + " refs " + std::to_string(f->m_refCount) +
                                (Ref<void *>(f, 0) == g_madeSceneVt ? " " + Hex(Raw(g_arena.frames[k] + 0x210, 12)) : ""));
        }
        logs[side].swap(g_log);
    }
}

void SetUp()
{
    static_assert(sizeof(C_MenuSoldier) == 0x210, "the original's soldier");
    SetUpProfileKit();
    g_partName = PartName;
    g_findChild = FindChild;
    const auto set = [](void **vt, int slot, const void *f) { vt[slot / 4] = const_cast<void *>(f); };
    set(g_driverVt, 0x54, Fn(DR_CreateFrame));
    set(g_frameVt, 0x20, Fn(Slot<0x20, int>));
    set(g_frameVt, 0x80, Fn(Slot<0x80, const void *>));
    set(g_frameVt, 0x84, Fn(Slot<0x84, const void *, int, float, int>));
    set(g_frameVt, 0x94, Fn(Slot<0x94, int, float>));
    for (void **vt : {g_madeSceneVt, g_lightVt, g_cameraVt}) {
        std::copy(g_frameVt, g_frameVt + 0x74 / 4, vt);
        set(vt, 0x34, Fn(Slot<0x34, const char *>));
    }
    set(g_madeSceneVt, 0x78, Fn(Slot<0x78, int>));
    set(g_madeSceneVt, 0x80, Fn(Slot<0x80, const void *>));
    set(g_madeSceneVt, 0x84, Fn(Slot<0x84, const void *>));
    set(g_madeSceneVt, 0x90, Fn(Slot<0x90, const void *>));
    set(g_madeSceneVt, 0xEC, Fn(Slot<0xEC, const void *, const S_vector *>));
    set(g_madeSceneVt, 0x148, Fn(Slot<0x148, int, int, int, int>));
    set(g_sectorVt, 0x74, Fn(Slot<0x74, const void *>));
    set(g_lightVt, 0x74, Fn(Slot<0x74, int>));
    set(g_lightVt, 0x78, Fn(Slot<0x78, float, float, float>));
    set(g_lightVt, 0x88, Fn(Slot<0x88, float>));
    set(g_lightVt, 0x98, Fn(Slot<0x98, float>));
    set(g_lightVt, 0xA4, Fn(Slot<0xA4, float, float>));
    set(g_cameraVt, 0x74, Fn(Slot<0x74, float>));
    set(g_cameraVt, 0x7C, Fn(Slot<0x7C, float, float>));
    set(g_cameraVt, 0x88, Fn(Slot<0x88, int>));
    set(g_cameraVt, 0x8C, Fn(Slot<0x8C, float>));
    set(g_animVt, 0, Fn(Slot<0>));
    for (S_Anim &a : g_anims)
        a = S_Anim{g_animVt, 1};
    // (The effects' table: the slot of each side, g++'s has one more before it.)
    static void *effectsVt[64];
    set(effectsVt, 0xAC, Fn(EF_Face));
    set(effectsVt, 0xB0, Fn(EF_Face));
    g_effects.vt = effectsVt;
    // The item types.
    set(g_defVt, 0x0C, Fn(OD_Carry));
    set(g_defVt, 0x10, Fn(OD_Behaviour));
    g_portDefs = new C_TestDef[TYPES + 1];
    static char names[TYPES + 1][8];
    for (int k = 0; k <= TYPES; ++k) {
        std::snprintf(names[k], sizeof names[k], k % 5 ? "EN%02d" : "x", k);
        g_portDefs[k].index = k;
        g_portDefs[k].m_modelName = names[k];
        g_oDefs[k] = S_ODef{g_defVt, {}, k};
        Ref<char *>(&g_oDefs[k], 0x34) = names[k];
        OriginalAt<void **>(0x0098b030)[k == TYPES ? LAST_TYPE : k] = &g_oDefs[k];
    }
    // The caches: a table each, a spare animation.
    static void *cacheVt[16];
    set(cacheVt, 0x30, Fn(O_ModelDuplicate));
    *OriginalAt<void **>(0x008aeda0) = cacheVt;
    static uint32_t spare[4];
    *OriginalAt<void **>(0x008aed60) = spare;
    for (uint32_t at : {0x007d0230u, 0x007d0260u, 0x007d0290u})
        OriginalAt<void(__cdecl *)()>(at)();
    const struct {
        uint32_t at;
        const void *to;
    } redirects[] = {
        {0x004290a0, Fn(OM_OpenInto)}, {0x00409660, Fn(O_ModelMap)},  {0x00429da0, Fn(O_AnimMap)},   {0x007dc800, Fn(O_CloneTree)},
        {0x007dc8c0, Fn(ReleaseTree)}, {0x0079bd70, Fn(PO_Make)},     {0x0079bf20, Fn(PO_End)},      {0x0079c190, Fn(PO_Attach)},
        {0x007b9510, Fn(PO_SetModel)}, {0x007b9b20, Fn(PO_Support)},  {0x007a78d0, Fn(PO_Update)},   {0x00486510, Fn(O_Effects)},
        {0x006987d0, Fn(O_Game)},      {0x007dfbb0, Fn(DefModel)},    {0x007dfcb0, Fn(DefGear)},     {0x00791b80, Fn(HolsterSlot)},
        {0x007e53c2, Fn(O_AlignedMalloc)}, {0x007e559c, Fn(O_AlignedFree)}, {0x007e8d50, Fn(O_Stricmp)},
    };
    for (const auto &r : redirects)
        RedirectOriginal(r.at, r.to);
}

}  // namespace H

// ---- the port's side ----
template <> HRESULT C_ResourceCache<I3D_model>::OpenInto(I3D_model *object, const char *name, uint32_t, void *, void *, int)
{
    return H::OpenModel(object, name) ? I3D_OK : HRESULT(0x80000001);
}
template <> HRESULT C_ResourceCache<I3D_animation_set>::Get(const char *name, I3D_animation_set **out, T_CacheErrorProc, void *)
{
    void *anim = H::FindAnim(name);
    if (anim)
        *out = static_cast<I3D_animation_set *>(anim);
    return anim ? I3D_OK : HRESULT(0x80000001);
}
bool CloneFrameTree(I3D_frame *&copy, I3D_frame *source, I3D_frame *parent) { return H::CloneTree(&copy, source, parent); }
void ReleaseFrameTree(I3D_frame *frame) { H::ReleaseTree(frame); }
C_HumanWeaponPose::C_HumanWeaponPose() { H::PO_Make(this); }
C_HumanWeaponPose::~C_HumanWeaponPose() { H::PO_End(this); }
void C_HumanWeaponPose::Attach(I3D_frame *model, C_Human *owner, bool reload) { H::PO_Attach(this, model, owner, reload); }
void C_HumanWeaponPose::SetModel(I3D_frame *model, int behaviour) { H::PO_SetModel(this, model, behaviour); }
void C_HumanWeaponPose::SetSupportHand(bool on) { H::PO_Support(this, on); }
void C_HumanWeaponPose::Update(int time) { H::PO_Update(this, time); }
int C_HumanEquipment::GetHolsterSlot(int type) { return H::HolsterSlot(type); }
C_GEffectsModule *GetGEffects() { return static_cast<C_GEffectsModule *>(H::O_Effects()); }
C_game *GetGame() { return static_cast<C_game *>(H::O_Game()); }
C_ItemDef::C_ItemDef(E_ItemRecordType recordType, int id) : m_recordType(recordType), m_id(id) {}
C_ItemDef::~C_ItemDef() {}
void C_ItemDef::Save(int *, void *) {}
void C_ItemDef::Load(int *, const void *) {}
I3D_frame *C_ItemDef::GetModel() { return H::DefModel(this); }
I3D_frame **C_ItemDef::GetDivingGear() { return H::DefGear(this); }
C_ItemDef *GetItemDef(int type)
{
    const int k = H::TypeIndex(type);
    return k < 0 ? nullptr : &H::g_portDefs[k];
}
namespace H {
template <class T> T Ls3dfFn(const char *name) { return reinterpret_cast<T>(Ls3df(name)); }
}  // namespace H
S_vector __stdcall S_matrix::GetScale() const
{
    static const auto f = H::Ls3dfFn<void *(__stdcall *)(const S_matrix *, float *)>("?GetScale@S_matrix@@QBG?AUS_vector@@XZ");
    alignas(16) float r[4] = {};
    f(this, r);
    return S_vector(r[0], r[1], r[2]);
}
S_matrix __stdcall S_matrix::operator*(const S_matrix &m) const
{
    static const auto f = H::Ls3dfFn<void *(__stdcall *)(const S_matrix *, S_matrix *, const S_matrix &)>("??DS_matrix@@QBG?AU0@ABU0@@Z");
    S_matrix r;
    f(this, &r, m);
    return r;
}
void __stdcall S_matrix::SetRot3(const S_quat &q)
{
    static const auto f = H::Ls3dfFn<void(__stdcall *)(S_matrix *, const S_quat &)>("?SetRot3@S_matrix@@QAGXABUS_quat@@@Z");
    f(this, q);
}
void __stdcall S_quat::Make(const S_vector &axis, float angle)
{
    static const auto f = H::Ls3dfFn<void(__stdcall *)(S_quat *, const S_vector &, float)>("?Make@S_quat@@QAGXABUS_vector@@M@Z");
    f(this, axis, angle);
}
S_matrix __stdcall S_quat::RotationMatrix() const
{
    static const auto f = H::Ls3dfFn<void *(__stdcall *)(const S_quat *, S_matrix *)>("?RotationMatrix@S_quat@@QBG?AUS_matrix@@XZ");
    S_matrix m;
    f(this, &m);
    return m;
}
S_vector __stdcall S_vector::operator*(const S_matrix &m) const
{
    static const auto f = H::Ls3dfFn<void *(__stdcall *)(const S_vector *, float *, const S_matrix &)>("??DS_vector@@QBG?AU0@ABUS_matrix@@@Z");
    alignas(16) float r[4] = {};
    f(this, r, m);
    return S_vector(r[0], r[1], r[2]);
}

int main()
{
    using namespace H;
    int exitCode = 0;
    if (!StartKit("soldier_diff", exitCode))
        return exitCode;
    SetUp();
    const int rounds = Rounds();
    g_case = "Soldier";
    for (g_round = 0; g_round < rounds; ++g_round) {
        std::vector<std::string> logs[2];
        Test(logs);
        CompareLogs(logs[0], logs[1]);
        ShowLogs(logs[0], logs[1]);
    }
    std::printf("soldier_diff: %d checks, %d failures\n", checks, failures);
    return failures != 0;
}
