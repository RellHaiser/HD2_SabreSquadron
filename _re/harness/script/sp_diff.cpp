// Spawn point part 1: the spawn points (game/spawn_point.cpp, the original's 0x00611730..0x006131d0) against the original
// executable's. cmd_diff.cpp's world, fakes and call logger are included (CMD_DIFF_NO_MAIN); the spawn points' calls go
// through sp_calls.s / sp_calls.inc (gen_cmd_calls.py sp). The humans made are the test's objects (each side's vtable:
// SetFrame and StartMission logged; their controllers' SetSpectating too; the VIP flags written inline compared); the
// network game's players are the test's (the original's LockPlayers answers a vector, the port's the array); the zones'
// spawn positions, the random spawn points, the blocked places, the free slots and the controllers' types are the
// test's answers; the model cache is real on both sides (the original's inline lookup on its own cache, built here)
// over the test's models ("NA01" and the uniforms'); the item definitions are the test's (the original's table at
// 0x0098b030, the port's GetItemDef); a frame's script's OnUse is logged on both sides; timeGetTime is the test's; the
// team manager's player and co-op teams get each side's vtable (AddMember logged; IsMember the test's answer). The
// fields each side touches inline are at its own offsets (g++ lays the port's humans and actors out otherwise).
// Properties files the original cannot read the same way twice are skipped (counted): an endless loop (a failed
// descent with an id it has no case for) or a stale stack word (a value it fails to read before it read one).
//
// Each case builds the same world on each side (cmd_diff's) and one or two spawn points (a dummy frame under the
// primary sector, turned, now and then scaled; a script now and then), then runs a random sequence of operations in
// the case's role and game type: properties (version 3 or not, the chunks in any order, short, unknown), the mission's
// start, stop and restart, Spawn (slots, states with and without a uniform, the stats; single player, the zones' game
// types, deathmatch and team games with blocked places; loading a saved game; no human made, no model), the clients'
// message (spawned or other kinds; the soldier state read), the empty virtuals. After each operation the answer, every
// spawn point's fields, the players' humans and activity times, the slots' reuse counts, the humans' VIP flags, the
// frames made, and every call into the game and the engine are compared. The creator makes and destroys one.
// MinGW; build_sp.bat; runs sp_diff.exe ("sp_diff: N checks, 0 failures"). Env: HD2_SP_CASES (default 1,500;
// HD2_SP_QUICK: 300), HD2_SP_SEED, HD2_SP_SHOW (1: the port's lines; 2: both), HD2_SP_ONLY (the case shown),
// HD2_SP_TRACE (a case's operations as they start).
#define HARNESS_NAME "sp_diff"
#define CMD_CALLS_INC "sp_calls.inc"
#define CMD_DIFF_NO_MAIN
#include "cmd_diff.cpp"

#include <deque>
#include <functional>

#define private public
#define protected public
#include "common/chunk.h"
#include "game/actors_module.h"
#include "game/game.h"
#include "game/game_app.h"
#include "game/game_texts.h"
#include "game/human.h"
#include "game/human_controller.h"
#include "game/item_defs.h"
#include "game/items_module.h"
#include "game/pending.h"
#include "game/profile.h"
#include "game/resource_cache.h"
#include "game/spawn_point.h"
#include "game/team.h"
#include "net/bitstream.h"
#include "net/net_game.h"
#include "script/script.h"
#undef protected
#undef private

// ---- the port's side of what the spawn points call and the test provides ----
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
// The actors' creators (the spawn points' registers itself before main: a table of the test's).
static C_ActorCreator *g_creatorTable[ACTOR_TYPE_COUNT];
C_ActorCreator **g_actorCreators = g_creatorTable;
// The session's settings pointer (a reference in the port: the test sets what it points at).
static S_MultiplayerSettings *g_mpSettingsPointer;
S_MultiplayerSettings *&g_mpSettings = g_mpSettingsPointer;
// The base's virtuals the actor's vtable holds but the test never reaches.
void C_Actor::Init() {}
void C_Actor::Done() {}
int C_Actor::GetSeatAmmoCount(int) { return 0; }
void C_Actor::GetBoxCorners(S_vector4 *) {}

namespace H {
std::string TextOf(int id) { return F("T%X", id); }
// The item definitions (each side's; the original's table 0x0098b030, 500 entries).
constexpr int DEF_COUNT = 500;
uint8_t *g_defs[2][DEF_COUNT];
// timeGetTime: the case's clock (both sides').
DWORD g_time;
DWORD WINAPI FakeTimeGetTime() { return g_time; }
}  // namespace H
C_str C_GameTexts::Get(int id) const
{
    H::g_log[H::g_side].push_back(H::F("texts %d", id));
    return C_str(H::TextOf(id).c_str());
}
// The port's lookup (C_ItemsModule::GetItemDef's bounds, the test's table).
C_ItemDef *GetItemDef(int typeId)
{
    return typeId >= 0 && typeId < H::DEF_COUNT ? reinterpret_cast<C_ItemDef *>(H::g_defs[0][typeId]) : nullptr;
}
// (The port's import of timeGetTime: the test's.)
extern "C" {
void *g_impTimeGetTime __asm__("__imp__timeGetTime@0") = reinterpret_cast<void *>(&H::FakeTimeGetTime);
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
// A script's OnUse (the port's own patched to this at the start; the original's redirected): logged.
void OT B_OnUse(void *script, int unused)
{
    g_log[g_side].push_back(F("C_Script::OnUse(%s, %d)", NameOf(reinterpret_cast<uint32_t>(script)).c_str(), unused));
}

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
std::string V4(const float *v) { return VectorText(Ptr(v), 4); }
std::string Hex(const void *p, size_t n)
{
    std::string hex;
    for (size_t i = 0; i < n; ++i)
        hex += F("%02x", static_cast<const unsigned char *>(p)[i]);
    return hex;
}
std::string Hex(const std::string &bytes) { return Hex(bytes.data(), bytes.size()); }

// ---- the spawn points ----
constexpr int MAX_ACTORS = 2;
uint8_t *g_actor[2][MAX_ACTORS];
uint8_t *g_actorFrame[2][MAX_ACTORS];
int g_actorCount;
C_SpawnPoint *PortActor(int i) { return reinterpret_cast<C_SpawnPoint *>(g_actor[0][i]); }
constexpr uint32_t O_SP_CTOR = 0x006118d0, O_SP_DTOR = 0x00611940, O_SP_RESTART = 0x006117f0, O_SP_START = 0x00611970,
                   O_SP_STOP = 0x00611990, O_SP_READ = 0x006119b0, O_SP_SPAWN = 0x00611c90, O_SP_MESSAGE = 0x006125a0,
                   O_SP_SAVE = 0x006118b0, O_SP_LOAD = 0x006118c0, O_SP_COPY = 0x00611960;
constexpr uint32_t O_SP_CREATOR = 0x008aca60, O_SP_CREATE = 0x00611760, O_SP_DESTROY = 0x006117d0, O_SP_NAME = 0x006117c0;
// The original's globals: the multiplayer settings' pointer (g_gameProfile +0x24), the local player's slot, the item
// definitions, the network game, the model cache, timeGetTime's import.
constexpr uint32_t O_MP_SETTINGS = 0x008aea30, O_LOCAL_PLAYER_SLOT = 0x00982104, O_DEFS = 0x0098b030,
                   O_NET_GAME = 0x0097d070, O_MODEL_CACHE = 0x008aeda0, O_TIME_GET_TIME = 0x0080f3f8;
using T_SpVoid = void(TC *)(void *);
using T_SpInt = void(TC *)(void *, int);
using T_SpPtr = void(TC *)(void *, void *);
using T_SpChunk = bool(TC *)(void *, C_chunk *);

// The messages' words, quantized vectors, directions, strings (each side's in turn).
std::deque<uint32_t> g_bits[2];
std::deque<S_vector4> g_quantized[2];
std::deque<S_vector> g_dirs[2];
std::deque<std::string> g_strings[2];
template <class T> T Pop(std::deque<T> &q, const T &none)
{
    if (q.empty())
        return none;
    const T v = q.front();
    q.pop_front();
    return v;
}

// ---- the case's answers ----
struct S_Answers {
    bool coop = false;
    int freeSlot = 3;                                   // FindFreePlayerSlot
    std::vector<bool> blocked;                          // IsSpawnBlocked's, in turn (then false)
    bool pickOk = true;                                 // PickSpawnPosition
    S_vector4 pickPos = {2.0f, 0.5f, -1.0f, 1.0f}, pickDir = {0.0f, 0.0f, 1.0f, 0.0f};
    S_vector4 faceDir = {0.6f, 0.0f, -0.8f, 0.0f};      // FaceTargetZone's
    bool human = true;                                  // CreateActor makes one
    bool humanById = true;                              // GetActorById finds it
    int controllerType = HUMAN_CONTROLLER_PLAYER;
    bool localPlayer = false;
    bool voiceChat = false;
    bool member = false;                                // C_TeamBase::IsMember
    bool message = true;                                // CreateActorMessage makes one
    // The read soldier state: team, spectating, VIP, the uniform.
    int readTeam = 1;
    bool readSpectating = false, readVip = false;
    int readUniform = -1;
};
S_Answers g_ans;
std::deque<bool> g_blocked[2];
constexpr int ZONE_ID = 0x55;
uint8_t *g_zone[2], *g_human[2], *g_controller[2], *g_gameApp[2], *g_options[2], *g_players[2], *g_playersHolder[2];
std::vector<uint8_t *> g_points[2];
size_t g_nextPoint[2];
constexpr int PLAYERS = 8;
constexpr uint32_t PLAYER_SIZE = 0xC4;
// The humans' controller (+0xB0) and the controllers' VIP flags (a player's +0x550, a remote one's +0x2C0).
// The fields both sides touch inline, at each side's offset (g++ lays the port's humans out differently: MSVC6's
// vectors are 16 bytes).
inline uint32_t HumanController(int side) { return side ? 0xB0 : uint32_t(offsetof(C_Human, m_controller)); }
inline uint32_t PlayerVip(int side) { return side ? 0x550 : uint32_t(offsetof(C_PlayerController, m_vip)); }
inline uint32_t RemoteVip(int side) { return side ? 0x2C0 : uint32_t(offsetof(C_RemoteController, m_vip)); }

void SetUpSpawnAnswers()
{
    g_answers["GetGameApp"] = [](const std::vector<uint32_t> &) { return Ptr(g_gameApp[g_side]); };
    g_answers["GetCameraModule"] = [](const std::vector<uint32_t> &) { return Ptr(W().cameraModule); };
    g_answers["C_ActorsModule::FindFreePlayerSlot"] = [](const std::vector<uint32_t> &) { return uint32_t(g_ans.freeSlot); };
    g_answers["C_ActorsModule::FindRandomSpawnPoint"] = [](const std::vector<uint32_t> &) {
        std::vector<uint8_t *> &points = g_points[g_side];
        return Ptr(points[g_nextPoint[g_side]++ % points.size()]);
    };
    g_answers["C_ActorsModule::GetActorById"] = [](const std::vector<uint32_t> &a) {
        if (int(a[1]) == ZONE_ID)
            return Ptr(g_zone[g_side]);
        return g_ans.humanById ? Ptr(g_human[g_side]) : 0u;
    };
    g_answers["C_ActorsModule::CreateActor"] = [](const std::vector<uint32_t> &) {
        return g_ans.human ? Ptr(g_human[g_side]) : 0u;
    };
    g_answers["IsSpawnBlocked"] = [](const std::vector<uint32_t> &) { return uint32_t(Pop(g_blocked[g_side], false)); };
    // (Logged here: the places given and the answers written.)
    g_extraQuiet.insert("C_MPZone::PickSpawnPosition");
    g_answers["C_MPZone::PickSpawnPosition"] = [](const std::vector<uint32_t> &a) {
        float *pos = reinterpret_cast<float *>(a[1]), *dir = reinterpret_cast<float *>(a[2]);
        g_log[g_side].push_back(F("C_MPZone::PickSpawnPosition(%s, ", NameOf(a[0]).c_str()) + V4(pos) + ", " + V4(dir) +
                                F(", %d)", int(a[3] & 0xFF)));
        if (g_ans.pickOk) {
            std::memcpy(pos, &g_ans.pickPos, 16);
            std::memcpy(dir, &g_ans.pickDir, 16);
        }
        return uint32_t(g_ans.pickOk);
    };
    g_extraQuiet.insert("FaceTargetZone");
    g_answers["FaceTargetZone"] = [](const std::vector<uint32_t> &a) {
        float *dir = reinterpret_cast<float *>(a[0]);
        g_log[g_side].push_back("FaceTargetZone(" + V4(dir) + ", " + V4(reinterpret_cast<const float *>(a[1])) +
                                F(", %d)", int(a[2])));
        std::memcpy(dir, &g_ans.faceDir, 16);
        return 0u;
    };
    g_answers["C_Human::GetControllerType"] = [](const std::vector<uint32_t> &) { return uint32_t(g_ans.controllerType); };
    g_answers["C_Human::IsLocalPlayer"] = [](const std::vector<uint32_t> &) { return uint32_t(g_ans.localPlayer); };
    g_answers["C_GameProfile::GetDetailSettings"] = [](const std::vector<uint32_t> &) { return Ptr(g_options[g_side]); };
    g_answers["C_TeamBase::IsMember"] = [](const std::vector<uint32_t> &) { return uint32_t(g_ans.member); };
    g_answers["C_GameProfile::IsCooperativeGame"] = [](const std::vector<uint32_t> &) { return uint32_t(g_ans.coop); };
    // The players: the original's LockPlayers answers its vector (the array at +4), the port's the array.
    g_answers["C_NetGame::LockPlayers"] = [](const std::vector<uint32_t> &) {
        return Ptr(g_side ? g_playersHolder[1] : g_players[0]);
    };
    // (Logged here: the soldier state's fields, the stats, not their addresses.)
    // (The padding bytes +0x0B, +0x45..+0x47, +0x6A..+0x6B are stale stack in the original's local states: masked.)
    auto stateText = [](uint32_t state) {
        if (!state)
            return std::string("null");
        uint8_t bytes[0x6C];
        std::memcpy(bytes, reinterpret_cast<const uint8_t *>(state), sizeof bytes);
        bytes[0x0B] = bytes[0x45] = bytes[0x46] = bytes[0x47] = bytes[0x6A] = bytes[0x6B] = 0;
        return Hex(bytes + 4, 0x68);
    };
    g_extraQuiet.insert("C_Human::Setup");
    g_answers["C_Human::Setup"] = [stateText](const std::vector<uint32_t> &a) {
        std::string stats = "null";
        if (a[4]) {
            stats.clear();
            for (int k = 0; k < STAT_COUNT; ++k)
                stats += F("%s%d", k ? " " : "", reinterpret_cast<const int *>(a[4])[k]);
        }
        g_log[g_side].push_back(F("C_Human::Setup(%s, role %d, group %d, slot %d, stats ", NameOf(a[0]).c_str(), int(a[2]),
                                  int(a[3]), int(a[5])) + stats + ", state " + stateText(a[1]) + ")");
        return 0u;
    };
    g_extraQuiet.insert("S_SquadSoldier::PutItem");
    g_answers["S_SquadSoldier::PutItem"] = [](const std::vector<uint32_t> &a) {
        const S_SoldierItem &item = *reinterpret_cast<const S_SoldierItem *>(a[3]);
        g_log[g_side].push_back(F("S_SquadSoldier::PutItem(%s, slot %d, uid %d type %d present %d)", NameOf(a[0]).c_str(),
                                  int(a[2] & 0xFF), item.uid, item.typeId, item.present));
        return a[1];
    };
    // The client's read: the state as made before it logged; the test's fields written.
    g_extraQuiet.insert("NetReadSoldierState");
    g_answers["NetReadSoldierState"] = [stateText](const std::vector<uint32_t> &a) {
        g_log[g_side].push_back(F("NetReadSoldierState(%s, ", NameOf(a[0]).c_str()) + stateText(a[1]) +
                                F(", %d)", int(a[2] & 0xFF)));
        uint8_t *s = reinterpret_cast<uint8_t *>(a[1]);
        Mut<int>(s, 0x40) = g_ans.readTeam;
        Mut<bool>(s, 0x08) = g_ans.readSpectating;
        Mut<bool>(s, 0x09) = g_ans.readVip;
        Mut<int16_t>(s, 0x54) = int16_t(g_ans.readUniform);
        return 0u;
    };
    g_extraQuiet.insert("NetWriteSoldierState");
    g_answers["NetWriteSoldierState"] = [stateText](const std::vector<uint32_t> &a) {
        g_log[g_side].push_back(F("NetWriteSoldierState(%s, ", NameOf(a[0]).c_str()) + stateText(a[1]) +
                                F(", %d)", int(a[2] & 0xFF)));
        return 0u;
    };
    // The messages: the world's bit stream; the readers' values in turn.
    g_answers["CreateActorMessage"] = [](const std::vector<uint32_t> &) { return g_ans.message ? Ptr(W().bitstream) : 0u; };
    g_answers["C_BitStream::ReadBits"] = [](const std::vector<uint32_t> &) { return Pop(g_bits[g_side], 0u); };
    g_answers["C_NetMessage::WriteQuantized"] = [](const std::vector<uint32_t> &a) {
        g_log[g_side].push_back("  quantized " + VectorText(a[1], 3));
        return 1u;
    };
    g_answers["C_NetMessage::ReadQuantized"] = [](const std::vector<uint32_t> &a) {
        const S_vector4 v = Pop(g_quantized[g_side], S_vector4{0.0f, 0.0f, 0.0f, 0.0f});
        std::memcpy(reinterpret_cast<void *>(a[1]), &v, 12);
        return 0u;
    };
    g_answers["C_NetMessage::ReadDirection3D"] = [](const std::vector<uint32_t> &a) {
        *reinterpret_cast<S_vector *>(a[1]) = Pop(g_dirs[g_side], S_vector(0.0f, 0.0f, 1.0f));
        return 0u;
    };
    // (Logged here: the text read, not the buffer's leftovers before it.)
    g_extraQuiet.insert("C_BitStream::ReadString");
    g_answers["C_BitStream::ReadString"] = [](const std::vector<uint32_t> &a) {
        const std::string s = Pop(g_strings[g_side], std::string());
        char *out = reinterpret_cast<char *>(a[1]);
        std::strncpy(out, s.c_str(), size_t(a[2]));
        out[a[2] - 1] = '\0';
        g_log[g_side].push_back(F("C_BitStream::ReadString(%s, %d) \"%s\"", NameOf(a[0]).c_str(), int(a[2]), out));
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
    // The models: "NA01" (a body), the uniforms' "uniform_*" (a body and a head); others missing.
    g_answers["I3D_model::Open"] = [](const std::vector<uint32_t> &a) {
        std::string file = a[1] ? reinterpret_cast<const char *>(a[1]) : "";
        for (char &ch : file)
            ch = char(std::tolower(static_cast<unsigned char>(ch)));
        uint8_t *model = reinterpret_cast<uint8_t *>(a[0]);
        if (file.find("na01") != std::string::npos) {
            Child(model, FRAME_DUMMY, "body", model);
            return 0u;
        }
        if (file.find("uniform_") != std::string::npos) {
            Child(model, FRAME_DUMMY, "body", model);
            Child(model, FRAME_DUMMY, "head", model);
            return 0u;
        }
        return uint32_t(I3DERR_NOFILE);
    };
    g_answers["I3D_model::DuplicateModel"] = [](const std::vector<uint32_t> &a) {
        std::function<void(I3D_frame *, I3D_frame *)> copy = [&](I3D_frame *from, I3D_frame *to) {
            for (I3D_frame *c = from->m_firstChild; c; c = c->m_nextSibling) {
                uint8_t *b = NewFrame(c->m_type, c->m_name ? c->m_name : "");
                AsFrame(b)->m_name = W().frames.back().name.c_str();
                LinkUnder(b, reinterpret_cast<uint8_t *>(to));
                copy(c, AsFrame(b));
            }
        };
        copy(reinterpret_cast<I3D_frame *>(a[1]), reinterpret_cast<I3D_frame *>(a[0]));
        return 0u;
    };
}

// ---- the compared state ----
std::string FrameText(const I3D_frame *f)
{
    if (!f)
        return "none";
    return F("%s flags %08x refs %d at ", NameOf(Ptr(f)).c_str(), f->m_frameFlags, f->m_refCount) +
           VectorText(Ptr(&f->m_localMatrix.m[3][0]), 3) + " rot " + VectorText(Ptr(&f->m_rot), 4) + " parent " +
           NameOf(Ptr(f->m_parent));
}
size_t g_worldFrames;
std::vector<std::string> ActorsState()
{
    std::vector<std::string> out;
    const bool o = g_side != 0;
    for (int i = 0; i < g_actorCount; ++i) {
        const uint8_t *b = g_actor[g_side][i];
        const C_SpawnPoint *p = PortActor(i);
        out.push_back(F("point%d team %d kind %d unknown98 %d free %d npc %d uniform %d spawned %s frame %s", i,
                        o ? At<int>(b, 0x90) : p->m_team, o ? At<int>(b, 0x94) : p->m_kind,
                        o ? At<int>(b, 0x98) : p->m_unknown98, o ? int(b[0x9C]) : int(p->m_free),
                        o ? At<int>(b, 0xA0) : p->m_npc, o ? At<int>(b, 0xA4) : p->m_uniform,
                        NameOf(o ? At<uint32_t>(b, 0xA8) : Ptr(p->m_spawned)).c_str(),
                        NameOf(o ? At<uint32_t>(b, 0x20) : Ptr(p->m_frame)).c_str()));
    }
    // The players (their humans, their activity times), the slots' reuse counts.
    const uint8_t *players = g_players[g_side];
    std::string line = "players";
    for (int k = 0; k < PLAYERS; ++k) {
        const uint8_t *q = players + k * PLAYER_SIZE;
        line += F(" %s/%u", NameOf(At<uint32_t>(q, 0x3C)).c_str(), At<uint32_t>(q, 0xA8));
    }
    out.push_back(line);
    const uint8_t *uses = o ? OriginalAt<uint8_t *>(O_ACTORS_MODULE + 0x59) : g_actorsModule.m_playerSlotUse;
    out.push_back("slot uses " + Hex(uses, C_ActorsModule::PLAYER_SLOTS));
    // The humans' controller's VIP flags (written inline).
    out.push_back(F("vip %d %d", int(g_controller[g_side][PlayerVip(g_side)]), int(g_controller[g_side][RemoteVip(g_side)])));
    for (int i = 0; i < g_actorCount; ++i)
        out.push_back(F("frame%d ", i) + FrameText(AsFrame(g_actorFrame[g_side][i])));
    // The frames made since the world (the soldiers', the cache's).
    for (size_t k = g_worldFrames; k < W().frames.size(); ++k)
        out.push_back("made " + FrameText(AsFrame(W().frames[k].bytes)));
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
};
enum { OP_PROPERTIES, OP_START, OP_STOP, OP_RESTART, OP_SPAWN, OP_MESSAGE, OP_MOVE, OP_EMPTY, OP_KINDS };
const char *const OP_KIND_NAMES[] = {"Properties", "Start", "Stop", "Restart", "Spawn", "Message", "Move", "Empty"};
struct S_SpOp {
    int kind = 0;
    int actor = 0;
    int a = 0, b = 0, c = 0, d = 0;
};
struct S_SpActor {
    float x = 0.0f, y = 0.0f, z = 0.0f, heading = 0.0f;
    int scale = 0;                                      // (0 none; 1..3 scaled)
    bool script = false;                                // a script on the frame (OnUse)
    bool noScript = false;                              // its data without one
};
struct S_SpCase {
    std::vector<S_SpActor> actors;
    std::vector<S_SpOp> ops;
    uint32_t role = GAME_ROLE_LOCAL;
    int gameType = MP_GAME_DEATHMATCH;
    int allowRespawn = 0;
    int localSlot = 0;
    int roundState = ROUND_PLAYING;
    int mode = GAME_MODE_NORMAL;
    S_Answers ans;
    std::vector<uint8_t> slotUses;
};
int g_spCases, g_opCounts[OP_KINDS];

S_SpCase RandomSpCase()
{
    S_SpCase c;
    const int actors = P(0.75) ? 1 : 2;
    for (int i = 0; i < actors; ++i) {
        S_SpActor l;
        l.x = float(I(-20, 20)) * 0.5f;
        l.y = float(I(-4, 4)) * 0.5f;
        l.z = float(I(-20, 20)) * 0.5f;
        l.heading = float(I(0, 628)) * 0.01f;
        l.scale = P(0.15) ? I(1, 3) : 0;
        l.script = P(0.5);
        l.noScript = P(0.3);
        c.actors.push_back(l);
    }
    static const uint32_t roles[] = {GAME_ROLE_LOCAL, GAME_ROLE_SERVER, GAME_ROLE_CLIENT, GAME_ROLE_SERVER | GAME_ROLE_CLIENT};
    c.role = roles[I(0, 3)];
    c.gameType = I(0, 4);                               // (4: none of the four: a team game's search)
    c.allowRespawn = P(0.5) ? 0 : I(1, 2);
    c.localSlot = I(0, 3);
    static const int rounds[] = {ROUND_PLAYING, ROUND_WARMUP, 0, 2};
    c.roundState = rounds[I(0, 3)];
    c.mode = P(0.2) ? GAME_MODE_LOADING : P(0.5) ? GAME_MODE_NORMAL : I(2, 3);
    S_Answers &a = c.ans;
    a.coop = P(0.3);
    a.freeSlot = I(0, 5);
    for (int k = I(0, 33); k > 0; --k)
        a.blocked.push_back(P(0.7));
    if (P(0.08))
        a.blocked.assign(40, true);                     // (every try blocked)
    a.pickOk = P(0.8);
    a.pickPos = S_vector4{float(I(-6, 6)), 0.5f * float(I(0, 3)), float(I(-6, 6)), P(0.5) ? 1.0f : 0.0f};
    static const S_vector4 dirs[] = {{0.0f, 0.0f, 1.0f, 0.0f}, {0.6f, 0.0f, 0.8f, 0.0f}, {-1.0f, 0.0f, 0.0f, 0.25f}};
    a.pickDir = dirs[I(0, 2)];
    a.faceDir = dirs[I(0, 2)];
    a.human = P(0.85);
    a.humanById = P(0.85);
    static const int controllers[] = {HUMAN_CONTROLLER_PLAYER, HUMAN_CONTROLLER_REMOTE, 0, 2, HUMAN_CONTROLLER_PLAYER};
    a.controllerType = controllers[I(0, 4)];
    a.localPlayer = P(0.5);
    a.voiceChat = P(0.5);
    a.member = P(0.5);
    a.message = P(0.9);
    a.readTeam = I(0, 2);
    a.readSpectating = P(0.3);
    a.readVip = P(0.3);
    static const int uniforms[] = {-1, 0x30, 0x31, 0x32, 0x33, 0x34, 600, 7};
    a.readUniform = uniforms[I(0, 7)];
    for (int k = 0; k < C_ActorsModule::PLAYER_SLOTS; ++k)
        c.slotUses.push_back(P(0.5) ? 0xFF : uint8_t(I(0, 3)));
    const int count = P(0.1) ? I(20, 60) : I(3, 20);
    for (int i = 0; i < count; ++i) {
        S_SpOp op;
        const int r = I(0, 99);
        op.kind = r < 15 ? OP_PROPERTIES : r < 25 ? OP_START : r < 32 ? OP_STOP : r < 42 ? OP_RESTART : r < 75 ? OP_SPAWN
                : r < 90 ? OP_MESSAGE : r < 94 ? OP_MOVE : OP_EMPTY;
        op.actor = I(0, actors - 1);
        op.a = I(0, 1000);
        op.b = I(0, 1000);
        op.c = I(0, 1000);
        op.d = I(0, 1000);
        c.ops.push_back(op);
    }
    return c;
}

// The properties: the version chunk (3, now and then another, now and then cut short or missing) then chunks 1..5 (in
// the op's order, some left out, some short) and unknown ones.
std::string PropertyBytes(const S_SpOp &op)
{
    S_Writer w;
    w.Begin(0x2000);
    uint32_t r = uint32_t(op.a) * 2654435761u + uint32_t(op.b);
    auto next = [&](int n) {
        r = r * 1103515245u + 12345u;
        return int((r >> 8) % uint32_t(n));
    };
    const int head = next(8);
    if (head != 7) {
        w.Begin(0);
        if (head != 6) {
            const int version = head == 5 ? 2 : head == 4 ? 4 : 3;
            w.Raw(&version, 4);
        }
        w.End();
    }
    const int chunks = next(7);
    for (int k = 0; k < chunks; ++k) {
        const int id = next(9) < 7 ? 1 + next(5) : 6 + next(3);
        w.Begin(uint16_t(id));
        static const int values[] = {0, 1, 2, 3, -1, 0x30, 0x34, 0x100};
        const int v = values[next(8)];
        if (next(8) != 0)
            w.Raw(&v, 4);
        w.End();
    }
    w.End();
    return w.out;
}

// Why the test skips a properties file, or null. The original's ReadProperties loops for ever on a failed descent (the
// file at its end) with an id it has no case for; a value it fails to read before it read one in the call is a stale
// stack word there (the version's, the kind's, the uniform's, unknown98's, the NPC flag's; the team's shares the
// version's). (Its loop replayed with the chunk's own members.)
int g_propertiesSkipped;
const char *PropertiesSkip(const char *name)
{
    C_chunk chunk;
    chunk.Open(name, false);
    uint16_t id = 0;
    chunk.Descend(id);
    const char *skip = nullptr;
    if (chunk.HasMore()) {
        id = uint16_t(chunk.RemainingSize());
        chunk.Descend(id);
        int value = 0;
        if (id == 0) {
            if (!chunk.Read(value))
                skip = "the version unread";
            chunk.Ascend();
        }
        bool read[6] = {true, true};
        const bool version = id == 0 && value == 3;
        for (int guard = 0; !skip && version && chunk.HasMore(); ++guard) {
            const bool entered = chunk.Descend(id);
            if (id >= 1 && id <= 5) {
                int v = 0;
                if (chunk.Read(v))
                    read[id] = true;
                else if (!read[id])
                    skip = "a stale value";
                chunk.Ascend();
            } else if (!entered || guard > 10000) {
                skip = "the original's endless loop";
            }
        }
    }
    chunk.Close();
    return skip;
}

// A soldier state of the test's (each side's bytes alike before the vectors; the port's never constructed: it runs no
// member of its own here).
uint8_t *g_state[2];
int g_stats[2][STAT_COUNT];
void SetState(const S_SpOp &op)
{
    uint8_t *s = g_state[g_side];
    std::memset(s, 0, 0x100);
    Mut<int>(s, 0x04) = op.b % 3 == 0 ? ZONE_ID : op.b % 3 == 1 ? 0x3FF : ZONE_ID + 1;
    s[0x08] = uint8_t(op.c & 1);
    s[0x09] = uint8_t((op.c >> 1) & 1);
    Mut<int>(s, 0x0C) = 100;
    Mut<int>(s, 0x40) = op.d % 3;
    static const int16_t uniforms[] = {-1, 0x30, 0x31, -1, 0x33, 0x35, 600};
    Mut<int16_t>(s, 0x4C) = -1;
    Mut<int16_t>(s, 0x50) = int16_t(op.d % 5 - 1);
    Mut<int16_t>(s, 0x52) = int16_t(op.c % 4 - 1);
    Mut<int16_t>(s, 0x54) = uniforms[op.a % 7];
    Mut<int16_t>(s, 0x56) = 1;
    for (int k = 0; k < STAT_COUNT; ++k)
        g_stats[g_side][k] = (op.d * 7 + k * 13) % 100;
}

std::string RunSpOp(const S_SpOp &op, int index)
{
    const bool o = g_side != 0;
    const int li = op.actor < g_actorCount ? op.actor : 0;
    uint8_t *b = g_actor[g_side][li];
    C_SpawnPoint *p = PortActor(li);
    switch (op.kind) {
    case OP_PROPERTIES: {
        const std::string bytes = PropertyBytes(op);
        const std::string name = F("sp_props%d.bin", index);
        g_overrides[Lower(name)] = bytes;
        if (const char *skip = PropertiesSkip(name.c_str())) {
            ++g_propertiesSkipped;
            return F("ReadProperties skipped (%s) ", skip) + Hex(bytes);
        }
        C_chunk chunk;
        chunk.Open(name.c_str(), false);
        uint16_t id;
        chunk.Descend(id);
        const bool r = o ? OriginalAt<T_SpChunk>(O_SP_READ)(b, &chunk) : p->ReadProperties(chunk);
        const int depth = chunk.m_depth;
        chunk.Close();
        return F("ReadProperties %d -> %d depth %d ", li, int(r), depth) + Hex(bytes);
    }
    case OP_START:
    case OP_STOP: {
        const bool server = op.c & 1;
        const bool start = op.kind == OP_START;
        if (o)
            OriginalAt<T_SpInt>(start ? O_SP_START : O_SP_STOP)(b, server);
        else if (start)
            p->StartMission(server);
        else
            p->StopMission(server);
        return F("%s %d %d", start ? "StartMission" : "StopMission", li, int(server));
    }
    case OP_RESTART: {
        if (o)
            OriginalAt<T_SpInt>(O_SP_RESTART)(b, op.b & 1);
        else
            p->RestartMission(op.b & 1);
        return F("RestartMission %d", li);
    }
    case OP_SPAWN: {
        // A player's slot, the test's state and stats (single player: none now and then; the network games read them
        // unchecked on both sides).
        const int slot = op.a % 5;
        SetState(op);
        g_blocked[g_side].assign(g_ans.blocked.begin(), g_ans.blocked.end());
        g_nextPoint[g_side] = size_t(op.b);
        const bool local = (g_gameRole & GAME_ROLE_LOCAL) == GAME_ROLE_LOCAL;
        uint8_t *state = local && op.c % 11 == 0 ? nullptr : g_state[g_side];
        int *stats = local && op.d % 9 == 0 ? nullptr : g_stats[g_side];
        if (o)
            OriginalAt<void(TC *)(void *, int, void *, int *)>(O_SP_SPAWN)(b, slot, state, stats);
        else
            p->Spawn(slot, reinterpret_cast<S_SoldierState *>(state), stats);
        return F("Spawn %d slot %d state %s stats %s", li, slot, NameOf(Ptr(state)).c_str(), NameOf(Ptr(stats)).c_str());
    }
    case OP_MESSAGE: {
        // Spawned (and now and then another kind), its values.
        g_bits[g_side].clear();
        g_quantized[g_side].clear();
        g_dirs[g_side].clear();
        g_strings[g_side].clear();
        const uint32_t kind = op.a % 7 == 0 ? uint32_t(1 + op.b % 3) : 0u;
        g_bits[g_side].push_back(kind);
        g_bits[g_side].push_back(uint32_t(op.b % 5));                       // the player's slot
        g_bits[g_side].push_back(op.c % 17 == 16 ? 40u : uint32_t(op.c % 6)); // the actor's slot (now and then no player's)
        g_quantized[g_side].push_back(S_vector4{float(op.b % 9) - 4.0f, 0.25f * float(op.c % 5), float(op.d % 7) - 3.0f, 0.0f});
        static const S_vector dirs[] = {S_vector(1, 0, 0), S_vector(0, 0, 1), S_vector(0, 0, -1), S_vector(0.6f, 0, 0.8f)};
        g_dirs[g_side].push_back(dirs[op.c % 4]);
        static const uint32_t uses[] = {0, 1, 2, 0xFF, 0x80, 0x7F};
        g_bits[g_side].push_back(uses[op.d % 6]);
        static const char *const names[] = {"Brown", "", "a player with a long name", "Kowalski"};
        g_strings[g_side].push_back(names[op.d % 4]);
        g_bits[g_side].push_back(uint32_t(1000 + op.a));                    // the connection
        g_bits[g_side].push_back(uint32_t(op.b % 1024));                    // the health
        for (int k = 0; k < 11; ++k)
            g_bits[g_side].push_back(uint32_t((op.c + 11 * k) % 128));
        void *stream = op.d % 13 == 0 ? nullptr : W().bitstream;
        if (o)
            OriginalAt<T_SpPtr>(O_SP_MESSAGE)(b, stream);
        else
            p->OnMessage(reinterpret_cast<C_BitStream *>(stream));
        return F("OnMessage %d %u %s", li, kind, NameOf(Ptr(stream)).c_str());
    }
    case OP_MOVE: {
        I3D_frame *f = AsFrame(g_actorFrame[g_side][li]);
        f->m_localMatrix.m[3][0] += float(op.b % 9 - 4) * 0.125f;
        f->m_localMatrix.m[3][1] += float(op.c % 5 - 2) * 0.25f;
        Stale(f);
        return F("Move %d", li);
    }
    default: {
        // The virtuals that do nothing (or answer at once).
        C_chunk chunk;
        switch (op.a % 3) {
        case 0: {
            const bool r = o ? OriginalAt<T_SpChunk>(O_SP_SAVE)(b, &chunk) : p->SaveGame(chunk);
            return F("SaveGame %d -> %d", li, int(r));
        }
        case 1: {
            const bool r = o ? OriginalAt<T_SpChunk>(O_SP_LOAD)(b, &chunk) : p->LoadGame(chunk);
            return F("LoadGame %d -> %d", li, int(r));
        }
        default: {
            uint8_t *from = g_actor[g_side][(li + 1) % g_actorCount];
            if (o)
                OriginalAt<T_SpPtr>(O_SP_COPY)(b, from);
            else
                p->CopyFrom(reinterpret_cast<C_Actor *>(from));
            return F("CopyFrom %d", li);
        }
        }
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
            // (Where the test is stuck: the main thread's EIP.)
            CONTEXT context = {};
            context.ContextFlags = CONTEXT_CONTROL;
            SuspendThread(g_mainThread);
            GetThreadContext(g_mainThread, &context);
            const uintptr_t base = reinterpret_cast<uintptr_t>(GetModuleHandleA(nullptr));
            std::printf("sp_diff: HANG in %s (%s) at %08lx (linked %08x)\n", g_current.c_str(), g_case, context.Eip,
                        unsigned(context.Eip - base + 0x20000000));
            std::fflush(stdout);
            ExitProcess(4);
        }
    }
}
// A spawn point's dummy under the sector (its script now and then).
uint8_t *BuildActorFrame(int i, const S_SpActor &l, uint8_t *sector)
{
    uint8_t *frame = Child(sector, FRAME_DUMMY, F("spawn%d", i), nullptr);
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
    if (l.script) {
        uint8_t *data = Block(0x40);
        uint8_t *script = Block(0x40);
        Mut<uint8_t *>(data, 4) = l.noScript ? nullptr : script;
        Name(script, F("script %d", i));
        AsFrame(frame)->m_data = reinterpret_cast<S_FrameData *>(data);
    }
    return frame;
}
// The item definitions: uniforms (models with and without a dot, a missing one), a rifle.
std::map<std::string, void **> g_defVtables[2];
std::map<uint32_t, int> g_behaviour[2];
void BuildDefs()
{
    std::memset(g_defs[g_side], 0, sizeof g_defs[g_side]);
    auto vtable = [](const char *cls) {
        auto &cache = g_defVtables[g_side];
        if (!cache.count(cls))
            cache[cls] = GameVtable(cls, VirtualSlots((std::string(cls) + "::").c_str(), g_side != 0));
        return cache[cls];
    };
    static const struct {
        int id;
        int behaviour;
        const char *model;
    } defs[] = {{0x30, ITEM_BEHAVIOUR_UNIFORM, "uniform_a.i3d"}, {0x31, ITEM_BEHAVIOUR_UNIFORM, "Uniform_B.x.i3d"},
                {0x32, ITEM_BEHAVIOUR_UNIFORM, "uniform_c"}, {0x33, ITEM_BEHAVIOUR_UNIFORM, "missing.i3d"},
                {0x34, ITEM_BEHAVIOUR_RIFLE, "uniform_a.i3d"}, {7, ITEM_BEHAVIOUR_UNIFORM, "uniform_b.i3d"}};
    for (const auto &d : defs) {
        uint8_t *def = Block(0x100);
        *reinterpret_cast<void ***>(def) = vtable("C_ItemDef");
        char *model = reinterpret_cast<char *>(Block(0x40));
        std::strcpy(model, d.model);
        Mut<char *>(def, 0x34) = model;
        Name(def, F("def %x", d.id));
        g_behaviour[g_side][Ptr(def)] = d.behaviour;
        g_defs[g_side][d.id] = def;
    }
    if (g_side)
        std::memcpy(OriginalAt<uint8_t **>(O_DEFS), g_defs[1], sizeof g_defs[1]);
}
void ClearModelCache()
{
    if (g_side)
        OriginalAt<T_Void>(0x006d77e0)(OriginalAt<void *>(O_MODEL_CACHE));
    else
        g_modelCache.Clear();
}
// The case's objects on this side: the zone, the random spawn points, the human and its controller, the game app, the
// detail settings, the players, the multiplayer settings, the globals.
void BuildObjects(const S_SpCase &c)
{
    const int side = g_side;
    g_zone[side] = Block(0x100);
    Name(g_zone[side], "zone");
    g_points[side].clear();
    for (int k = 0; k < 3; ++k) {
        uint8_t *pt = Block(0x100);
        const S_vector4 pos = {float(k) * 3.0f - 3.0f, 0.0f, float(k) + 1.0f, 1.0f};
        const S_vector4 dir = {k == 1 ? 1.0f : 0.0f, 0.0f, k == 1 ? 0.0f : 1.0f, 0.0f};
        // (Each side's offsets: g++ puts the port's actor position at +0x18.)
        Mut<S_vector4>(pt, side ? 0x30 : uint32_t(offsetof(C_Actor, m_position))) = pos;
        Mut<S_vector4>(pt, side ? 0x40 : uint32_t(offsetof(C_Actor, m_direction))) = dir;
        Name(pt, F("point %d", k));
        g_points[side].push_back(pt);
    }
    // The human: SetFrame and StartMission logged; its controller (SetSpectating logged).
    static std::map<std::string, void **> vtables[2];
    auto vtable = [&](const char *cls) {
        if (!vtables[side].count(cls))
            vtables[side][cls] = GameVtable(cls, VirtualSlots((std::string(cls) + "::").c_str(), side != 0));
        return vtables[side][cls];
    };
    g_human[side] = Block(0x800);
    *reinterpret_cast<void ***>(g_human[side]) = vtable("C_Human");
    Name(g_human[side], "human");
    g_controller[side] = Block(0x800);
    *reinterpret_cast<void ***>(g_controller[side]) = vtable("C_HumanController");
    Name(g_controller[side], "controller");
    Mut<uint8_t *>(g_human[side], HumanController(side)) = g_controller[side];
    // The team manager's player and co-op teams: AddMember logged.
    void *playerTeam = side ? OriginalAt<void *>(O_TEAM_MANAGER + 0x1C) : static_cast<void *>(&g_teamManager.m_playerTeam);
    void *coopTeam = side ? OriginalAt<void *>(O_TEAM_MANAGER + 0xE8) : static_cast<void *>(&g_teamManager.m_coopTeam);
    *static_cast<void ***>(playerTeam) = vtable("C_Team");
    *static_cast<void ***>(coopTeam) = vtable("C_CoopTeam");
    Name(playerTeam, "player team");
    Name(coopTeam, "coop team");
    g_gameApp[side] = Block(0x100);
    Name(g_gameApp[side], "game app");
    g_options[side] = Block(0x100);
    g_options[side][0x38] = uint8_t(c.ans.voiceChat);
    Name(g_options[side], "options");
    // The players: names, connections.
    g_players[side] = Block(PLAYERS * PLAYER_SIZE);
    Name(g_players[side], "players");
    for (int k = 0; k < PLAYERS; ++k) {
        uint8_t *q = g_players[side] + k * PLAYER_SIZE;
        Mut<int>(q, 0) = k % 3 ? 100 + k : 0;
        std::snprintf(reinterpret_cast<char *>(q + 8), 0x34, "%s", k % 3 ? F("player %d", k).c_str() : "");
    }
    g_playersHolder[side] = Block(0x20);
    Mut<uint8_t *>(g_playersHolder[side], 4) = g_players[side];
    Name(g_playersHolder[side], "players");
    g_state[side] = Block(0x100);
    Name(g_state[side], "state");
    Name(g_stats[side], "stats");
    // The multiplayer settings.
    uint8_t *settings = Block(0x400);
    Mut<int>(settings, 0x224) = c.gameType;
    Mut<int>(settings, 0x240) = c.allowRespawn;
    if (side) {
        *OriginalAt<uint8_t **>(O_MP_SETTINGS) = settings;
        *OriginalAt<int *>(O_LOCAL_PLAYER_SLOT) = c.localSlot;
        std::memcpy(OriginalAt<uint8_t *>(O_ACTORS_MODULE + 0x59), c.slotUses.data(), C_ActorsModule::PLAYER_SLOTS);
        Mut<int>(g_origGame, 0x88) = c.roundState;
        Mut<int>(g_origGame, 0x1C) = c.mode;
    } else {
        g_mpSettings = reinterpret_cast<S_MultiplayerSettings *>(settings);
        g_localPlayerSlot = c.localSlot;
        std::memcpy(g_actorsModule.m_playerSlotUse, c.slotUses.data(), C_ActorsModule::PLAYER_SLOTS);
        C_game *g = reinterpret_cast<C_game *>(g_portGameBuf);
        g->m_roundState = c.roundState;
        g->m_mode = c.mode;
    }
    Name(side ? OriginalAt<void *>(O_NET_GAME) : static_cast<void *>(&g_netGame), "net game");
    BuildDefs();
}
int g_spShow;
void RunSpCase(const S_SpCase &c)
{
    g_caseStart = GetTickCount();
    ++g_spCases;
    g_holdFrees = true;
    g_current = F("case %d", g_spCases);
    const uint32_t worldSeed = U32(), fakeBase = U32(), randSeed = U32();
    g_actorCount = int(c.actors.size());
    g_ans = c.ans;
    g_time = 50000 + uint32_t(g_spCases) * 17;
    S_Result r;
    for (int side = 1; side >= 0; --side) {
        g_side = side;
        FreeWorld(side);
        ClearModelCache();
        g_bits[side].clear();
        g_behaviour[side].clear();
        BuildWorld(side, worldSeed);
        uint8_t *sector = *reinterpret_cast<uint8_t **>(W().scene + 0x1F8);
        for (int i = 0; i < g_actorCount; ++i)
            g_actorFrame[side][i] = BuildActorFrame(i, c.actors[size_t(i)], sector);
        BuildObjects(c);
        SetRole(c.role);
        g_fakeBase = fakeBase;
        g_fakeCount = 0;
        g_nextHandle = 1;
        std::srand(randSeed);
        g_worldFrames = W().frames.size();
        g_log[side].clear();
        std::vector<std::string> &out = side ? r.orig : r.port;
        g_case = SIDE_NAMES[side];
        for (int i = 0; i < g_actorCount; ++i) {
            uint8_t *b;
            if (side) {
                b = Block(0xB0);
                OriginalAt<T_Void>(O_SP_CTOR)(b);
                Mut<uint8_t *>(b, 0x20) = g_actorFrame[1][i];
                Mut<int>(b, 0x10) = 40 + i;
            } else {
                b = Block(sizeof(C_SpawnPoint));
                new (b) C_SpawnPoint();
                reinterpret_cast<C_SpawnPoint *>(b)->m_frame = AsFrame(g_actorFrame[0][i]);
                reinterpret_cast<C_SpawnPoint *>(b)->m_netId = 40 + i;
            }
            g_actor[side][i] = b;
            Name(b, F("spawn point %d", i));
        }
        for (const std::string &s : g_log[side])
            out.push_back("call " + s);
        g_log[side].clear();
        for (const std::string &s : ActorsState())
            out.push_back(s);
        static const int trace = std::getenv("HD2_SP_TRACE") ? std::atoi(std::getenv("HD2_SP_TRACE")) : -1;
        for (size_t i = 0; i < c.ops.size(); ++i) {
            ++g_opCounts[c.ops[i].kind];
            if (trace == g_spCases)
                std::printf("trace %s op %d kind %s a %d b %d c %d d %d\n", SIDE_NAMES[side], int(i),
                            OP_KIND_NAMES[c.ops[i].kind], c.ops[i].a, c.ops[i].b, c.ops[i].c, c.ops[i].d);
            out.push_back(RunSpOp(c.ops[i], int(i)));
            for (const std::string &s : g_log[side])
                out.push_back("  call " + s);
            g_log[side].clear();
            for (const std::string &s : ActorsState())
                out.push_back("  " + s);
        }
        // The end: destroyed.
        for (int i = 0; i < g_actorCount; ++i) {
            uint8_t *b = g_actor[side][i];
            if (side)
                OriginalAt<T_SpVoid>(O_SP_DTOR)(b);
            else
                PortActor(i)->~C_SpawnPoint();
            for (const std::string &s : g_log[side])
                out.push_back("  call " + s);
            g_log[side].clear();
        }
        if (side) {
            void *made = OriginalAt<void *(TC *)(void *)>(O_SP_CREATE)(OriginalAt<void *>(O_SP_CREATOR));
            Name(made, "created actor");
            out.push_back(F("created free %d type %d name %s", int(static_cast<uint8_t *>(made)[0x9C]), At<int>(made, 0x18),
                            OriginalAt<const char *(TC *)(void *)>(O_SP_NAME)(OriginalAt<void *>(O_SP_CREATOR))));
            OriginalAt<void(TC *)(void *, void *)>(O_SP_DESTROY)(OriginalAt<void *>(O_SP_CREATOR), made);
        } else {
            C_ActorCreator *creator = g_actorCreators[ACTOR_SPAWN_POINT];
            C_Actor *made = creator->Create();
            Name(made, "created actor");
            out.push_back(F("created free %d type %d name %s", int(static_cast<C_SpawnPoint *>(made)->m_free),
                            int(made->m_type), creator->GetName()));
            creator->Destroy(made);
        }
        g_case = "";
        for (const std::string &s : g_log[side])
            out.push_back("call " + s);
        for (int i = 0; i < MAX_ACTORS; ++i)
            g_actor[side][i] = nullptr;
        ClearModelCache();
    }
    static const int only = std::getenv("HD2_SP_ONLY") ? std::atoi(std::getenv("HD2_SP_ONLY")) : 0;
    if (g_spShow && (!only || only == g_spCases)) {
        std::printf("%s\n", g_current.c_str());
        for (const std::string &s : r.port)
            std::printf("  %s\n", s.c_str());
        if (g_spShow == 2)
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
    uint8_t *q = static_cast<uint8_t *>(at);
    const int32_t rel = static_cast<int32_t>(reinterpret_cast<uintptr_t>(to) - (reinterpret_cast<uintptr_t>(q) + 5));
    q[0] = 0xE9;
    std::memcpy(q + 1, &rel, 4);
    VirtualProtect(at, 5, old, &old);
    FlushInstructionCache(GetCurrentProcess(), at, 5);
}

using T_AddDir = void(TC *)(void *, const char *);
void SetUpSpawnPoints()
{
    SetUpCmd();
    // The calls through vtables the test adds: the humans', their controllers', the definitions'.
    g_virtuals.push_back({"C_Human::SetFrame", 0x2C, PortSlot(&C_Human::SetFrame), "p", 'b'});
    g_virtuals.push_back({"C_Human::StartMission", 0x3C, PortSlot(&C_Human::StartMission), "b", 'v'});
    g_virtuals.push_back({"C_HumanController::SetSpectating", 0x60, PortSlot(&C_HumanController::SetSpectating), "b", 'v'});
    g_virtuals.push_back({"C_Team::AddMember", 0x08, PortSlot(&C_TeamBase::AddMember), "p", 'b'});
    g_virtuals.push_back({"C_CoopTeam::AddMember", 0x08, PortSlot(&C_TeamBase::AddMember), "p", 'b'});
    g_virtuals.push_back({"C_ItemDef::GetBehaviour", 0x10, PortSlot(&C_ItemDef::GetBehaviour), "", 'i'});
    SetUpSpawnAnswers();
    g_answers["C_ItemDef::GetBehaviour"] = [](const std::vector<uint32_t> &a) {
        const auto it = g_behaviour[g_side].find(a[0]);
        return uint32_t(it != g_behaviour[g_side].end() ? it->second : 0);
    };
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
        {0x0041d960, reinterpret_cast<const void *>(&B_OnUse)},
    };
    for (const auto &x : redirects)
        RedirectOriginal(x.at, x.to);
    {
        auto onUse = &C_Script::OnUse;
        void *at;
        std::memcpy(&at, &onUse, sizeof at);
        PatchPort(at, reinterpret_cast<const void *>(&B_OnUse));
    }
    // The original's timeGetTime: the test's.
    {
        void **slot = OriginalAt<void **>(O_TIME_GET_TIME);
        DWORD old;
        VirtualProtect(slot, 4, PAGE_READWRITE, &old);
        *slot = reinterpret_cast<void *>(&FakeTimeGetTime);
    }
    // The original's CRT's float conversions.
    OriginalAt<void(__cdecl *)()>(0x007e599c)();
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
    // The layouts both sides read inline.
    static_assert(offsetof(C_ItemDef, m_modelName) == 0x34, "the definition's model");
    static_assert(offsetof(S_SoldierState, spawnZone) == 0x04 && offsetof(S_SoldierState, spectating) == 0x08 &&
                      offsetof(S_SoldierState, vip) == 0x09 && offsetof(S_SoldierState, team) == 0x40 &&
                      offsetof(S_SoldierState, uniform) == 0x52,
                  "the soldier state's fields");
    static_assert(sizeof(S_NetPlayerState) == PLAYER_SIZE && offsetof(S_NetPlayerState, human) == 0x3C &&
                      offsetof(S_NetPlayerState, activityTime) == 0xA8 && offsetof(S_NetPlayerState, name) == 0x08,
                  "the players");
    static_assert(offsetof(C_PlayerOptions, voiceChat) == 0x38, "the voice chat");
    static_assert(offsetof(S_MultiplayerSettings, gameType) == 0x224 && offsetof(S_MultiplayerSettings, allowRespawn) == 0x240,
                  "the multiplayer settings");
}

}  // namespace H

int main()
{
    using namespace H;
    std::puts("sp_diff: main");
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
        std::printf("sp_diff: no original executable (HD2_ORIGINAL_EXE): nothing to compare with\n");
        return 1;
    }
    _controlfp(0x00020000u, 0x00030000u);                       // _PC_24, _MCW_PC: the game's precision
    if (const char *s = std::getenv("HD2_SP_SEED"))
        g_seed = uint32_t(std::strtoul(s, nullptr, 10)) | 1;
    if (const char *s = std::getenv("HD2_SP_SHOW"))
        g_spShow = std::atoi(s) ? std::atoi(s) : 1;
    int cases = std::getenv("HD2_SP_QUICK") ? 300 : 1500;
    if (const char *s = std::getenv("HD2_SP_CASES"))
        cases = std::atoi(s);
    new (&reinterpret_cast<C_game *>(g_portGameBuf)->m_missionName) C_str();
    SetUp();
    SetUpSpawnPoints();
    SetMission("AFRICA1");
    DuplicateHandle(GetCurrentProcess(), GetCurrentThread(), GetCurrentProcess(), &g_mainThread, 0, FALSE, DUPLICATE_SAME_ACCESS);
    CreateThread(nullptr, 0, Watchdog, nullptr, 0, nullptr);
    for (int n = 0; n < cases; ++n)
        RunSpCase(RandomSpCase());
    std::string ops;
    for (int i = 0; i < OP_KINDS; ++i)
        ops += F("%s%s %d", i ? ", " : "", OP_KIND_NAMES[i], g_opCounts[i]);
    std::printf("sp_diff: %d cases (%s; %d properties files skipped), %d calls logged, %d skipped (overruns), %d checks, "
                "%d failures\n", g_spCases, ops.c_str(), g_propertiesSkipped / 2, g_calls[0], g_overruns, checks, failures);
    return failures != 0;
}
