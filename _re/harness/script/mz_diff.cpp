// MP zone part 1: the multiplayer zones (game/mp_zone.cpp, the original's 0x005ebde0..0x005edcf0) against the original
// executable's. cmd_diff.cpp's world, fakes and call logger are included (CMD_DIFF_NO_MAIN); the zones' calls go through
// mz_calls.s / mz_calls.inc (gen_cmd_calls.py mz). The network game's players and their humans are the test's (the
// original's LockPlayers answers a vector, the port's the array of its g_netGame's players; a human's team, whether it
// is in play, the local player's team and human are the test's answers; health, frame, position and the zone id set
// written at each side's offset); the actors module's list holds the zones and the test's other zones (the original's
// vector at +0x0C, the port's m_actors); the flags and the spawn points are frames of the test's under the primary sector
// (a flag's "vlajka" visual of any kind, or none); the vertex animation is the test's (FindAnimation's answer), the
// players' Init, Reset and RemovePlayer logged (RemovePlayer takes the player out of each side's module list: the
// original's PlayerVectorInsert 0x00474cf0 and the port's push_back put it there); the multiplayer settings (game
// type, warmup), the mission (+0x60, ordered zones) and the mission time are the case's.
//
// Each case builds the same world on each side (cmd_diff's) and one to three zones (dummies under the primary sector,
// turned, their boxes the case's; a spawn frame with up to five spawn points now and then), then runs a random sequence
// of operations in the case's role: SetFrame, properties read (versioned or old, cut short) and written, CopyFrom,
// starts, stops, restarts, the network state written and read, the messages, GetProgress, EnableForSide, ticks and
// updates (captures started, stopped, neutralised, taken; objectives), PickSpawnPosition (cycling or not, blocked
// places), the players moved, hurt or turned, the clock, the empty virtuals. After each the answer, every zone's
// fields (its flag player's while started: the original's is left dangling after StopMission), the module's players,
// the humans' zone ids and every call into the game and the engine are compared. The creator makes and destroys one.
// MinGW; build_mz.bat; runs mz_diff.exe ("mz_diff: N checks, 0 failures"). Env: HD2_MZ_CASES (default 1,500;
// HD2_MZ_QUICK: 300), HD2_MZ_SEED, HD2_MZ_SHOW (1: the port's lines; 2: both), HD2_MZ_ONLY (the case shown),
// HD2_MZ_TRACE (a case's operations as they start).
#define HARNESS_NAME "mz_diff"
#define CMD_CALLS_INC "mz_calls.inc"
#define CMD_DIFF_NO_MAIN
#include "cmd_diff.cpp"

#include <deque>

#define private public
#define protected public
#include "common/chunk.h"
#include "game/actors_module.h"
#include "game/campaign.h"
#include "game/game.h"
#include "game/human.h"
#include "game/interface.h"
#include "game/mp_zone.h"
#include "game/pending.h"
#include "game/profile.h"
#include "game/vertex_anim.h"
#include "net/bitstream.h"
#include "net/net_game.h"
#undef protected
#undef private

// ---- the port's side of what the zones call and the test provides ----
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

// LS3DF.dll's math (the original's calls go there too).
template <class T> T Ls3dfFn(const char *name) { return reinterpret_cast<T>(reinterpret_cast<void *>(Ls3df(name))); }
bool __stdcall S_matrix::Inverse(const S_matrix &src)
{
    static const auto f = Ls3dfFn<bool(__stdcall *)(S_matrix *, const S_matrix &)>("?Inverse@S_matrix@@QAG_NABU1@@Z");
    return f(this, src);
}
// (net_game.cpp's, as there: the original's 0x00725e10 sets these.)
S_NetPlayerState::S_NetPlayerState()
{
    team = 2;
    pendingTeam = 2;
    keyQuery = -1;
    unknownB8 = 50;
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
// The actors' creators (the zones' registers itself before main: a table of the test's).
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
// A frame and its children: their world matrices out of date.
void Stale(I3D_frame *x)
{
    x->m_frameFlags &= ~uint32_t(FRMFLAGS_SETPOS_CLEAR);
    for (I3D_frame *c = x->m_firstChild; c; c = c->m_nextSibling)
        Stale(c);
}
std::string Hex(const void *p, size_t n)
{
    std::string hex;
    for (size_t i = 0; i < n; ++i)
        hex += F("%02x", static_cast<const unsigned char *>(p)[i]);
    return hex;
}
std::string Hex(const std::string &bytes) { return Hex(bytes.data(), bytes.size()); }

// ---- the zones ----
constexpr int MAX_ZONES = 3;
uint8_t *g_zone[2][MAX_ZONES];
uint8_t *g_zoneFrame[2][MAX_ZONES];
int g_zoneCount;
C_MPZone *PortZone(int i) { return reinterpret_cast<C_MPZone *>(g_zone[0][i]); }
constexpr uint32_t ZONE_BYTES = 0x120;
constexpr uint32_t O_MZ_CTOR = 0x005ebed0, O_MZ_DTOR = 0x005ebfc0, O_MZ_SETFRAME = 0x005ebfd0, O_MZ_COPY = 0x005ebff0,
                   O_MZ_WRITE = 0x005ed920, O_MZ_READ = 0x005eda60, O_MZ_START = 0x005ed110, O_MZ_STOP = 0x005ed260,
                   O_MZ_RESTART = 0x005ed8b0, O_MZ_WSTATE = 0x005ed2d0, O_MZ_RSTATE = 0x005ed2f0,
                   O_MZ_MESSAGE = 0x005ed390, O_MZ_PROGRESS = 0x005ec840, O_MZ_ENABLE = 0x005ed900,
                   O_MZ_TICK = 0x005ec060, O_MZ_UPDATE = 0x005ec540, O_MZ_PICK = 0x005ed700, O_MZ_SAVE = 0x005ebf80,
                   O_MZ_LOAD = 0x005ebf90;
constexpr uint32_t O_MZ_CREATOR = 0x008ac9dc, O_MZ_CREATE = 0x005ebe40, O_MZ_DESTROY = 0x005ebeb0, O_MZ_NAME = 0x005ebea0;
// The original's globals: the multiplayer settings' pointer (g_gameProfile +0x24), the local player's slot, the network
// game, the vertex animation module (its players' vector +0x20: first +0x24, last +0x28).
constexpr uint32_t O_MP_SETTINGS = 0x008aea30, O_LOCAL_PLAYER_SLOT = 0x00982104, O_NET_GAME = 0x0097d070,
                   O_VERTEX_ANIM = 0x0089b474;
using T_MzVoid = void(TC *)(void *);
using T_MzInt = void(TC *)(void *, int);
using T_MzPtr = void(TC *)(void *, const void *);
using T_MzChunk = bool(TC *)(void *, C_chunk *);
using T_MzSetFrame = bool(TC *)(void *, void *);
using T_MzProgress = bool(TC *)(void *, int *, int *, int *);
using T_MzPick = bool(TC *)(void *, S_vector4 *, S_vector4 *, bool);

// The messages' words (each side's in turn).
std::deque<uint32_t> g_bits[2];
template <class T> T Pop(std::deque<T> &q, const T &none)
{
    if (q.empty())
        return none;
    const T v = q.front();
    q.pop_front();
    return v;
}

// ---- the players and their humans ----
constexpr int PLAYERS = 8;
constexpr uint32_t PLAYER_SIZE = 0xC4;
struct S_MzPlayer {
    bool connected = true;
    bool human = true;
    int team = 0;                                       // GetTeam's answer (0..2)
    int health = 100;
    bool inPlay = true;
    S_vector at;                                        // the human's frame (world, under the sector)
    S_vector position;                                  // its actor position (GetPosition)
};
S_MzPlayer g_player[PLAYERS];
// An actor's position (world space) from the test's place in the sector (the frames': the sector has its own matrix).
S_vector4 SectorToWorld(const S_vector &v)
{
    const S_matrix &m = AsFrame(*reinterpret_cast<uint8_t **>(W().scene + 0x1F8))->GetMatrix();
    return {v.x * m.m[0][0] + v.y * m.m[1][0] + v.z * m.m[2][0] + m.m[3][0],
            v.x * m.m[0][1] + v.y * m.m[1][1] + v.z * m.m[2][1] + m.m[3][1],
            v.x * m.m[0][2] + v.y * m.m[1][2] + v.z * m.m[2][2] + m.m[3][2], 1.0f};
}
uint8_t *g_human[2][PLAYERS];
uint8_t *g_humanFrame[2][PLAYERS];
uint8_t *g_playersArray[2], *g_playersHolder[2];
std::map<uint32_t, int> g_humanIndex[2];
// The human's fields both sides read or write inline, at each side's offset.
constexpr uint32_t O_HUMAN_FRAME = 0x20, O_HUMAN_POSITION = 0x30, O_HUMAN_HEALTH = 0xEC, O_HUMAN_MPZONE = 0x210;

// ---- the case's answers ----
struct S_Answers {
    bool coop = false;
    int localTeam = 0;                                  // C_NetGame::GetLocalTeam
    bool localHuman = true;                             // C_NetGame::GetLocalHuman: the local slot's human
    bool animation = true;                              // FindAnimation finds "vlajka"
    int levels = 3;                                     // its levels
    std::vector<bool> blocked;                          // IsSpawnBlocked's, in turn (then false)
};
S_Answers g_ans;
std::deque<bool> g_blocked[2];
uint8_t *g_animation[2], *g_missionDef[2], *g_settings[2];
std::vector<uint8_t *> g_otherZones[2];

int VertexAnimPlayers()
{
    if (g_side) {
        const uint32_t first = *OriginalAt<uint32_t *>(O_VERTEX_ANIM + 0x24), last = *OriginalAt<uint32_t *>(O_VERTEX_ANIM + 0x28);
        return first ? int((last - first) / 4) : 0;
    }
    return int(g_vertexAnimModule.m_players.size());
}
void RemoveVertexAnimPlayer(uint32_t player)
{
    if (g_side) {
        uint32_t *first = *OriginalAt<uint32_t **>(O_VERTEX_ANIM + 0x24);
        uint32_t *&last = *OriginalAt<uint32_t **>(O_VERTEX_ANIM + 0x28);
        for (uint32_t *p = first; p && p < last; ++p)
            if (*p == player) {
                *p = last[-1];
                --last;
                return;
            }
        return;
    }
    auto &v = g_vertexAnimModule.m_players;
    for (size_t i = 0; i < v.size(); ++i)
        if (Ptr(v[i]) == player) {
            v[i] = v.back();
            v.pop_back();
            return;
        }
}

void SetUpZoneAnswers()
{
    g_answers["C_GameProfile::IsCooperativeGame"] = [](const std::vector<uint32_t> &) { return uint32_t(g_ans.coop); };
    g_answers["C_Human::GetTeam"] = [](const std::vector<uint32_t> &a) {
        const auto it = g_humanIndex[g_side].find(a[0]);
        return uint32_t(it != g_humanIndex[g_side].end() ? g_player[it->second].team : 0);
    };
    g_answers["C_Human::IsInPlay"] = [](const std::vector<uint32_t> &a) {
        const auto it = g_humanIndex[g_side].find(a[0]);
        return uint32_t(it != g_humanIndex[g_side].end() && g_player[it->second].inPlay);
    };
    g_answers["C_NetGame::GetLocalTeam"] = [](const std::vector<uint32_t> &) { return uint32_t(g_ans.localTeam); };
    g_answers["C_NetGame::GetLocalHuman"] = [](const std::vector<uint32_t> &) {
        const int slot = g_side ? *OriginalAt<int *>(O_LOCAL_PLAYER_SLOT) : g_localPlayerSlot;
        return g_ans.localHuman ? Ptr(g_human[g_side][slot]) : 0u;
    };
    // The players: the original's LockPlayers answers its vector (first +4, last +8), the port's the array.
    g_answers["C_NetGame::LockPlayers"] = [](const std::vector<uint32_t> &) {
        return g_side ? Ptr(g_playersHolder[1]) : Ptr(g_netGame.m_players.data());
    };
    g_answers["C_VertexAnimModule::FindAnimation"] = [](const std::vector<uint32_t> &) {
        return g_ans.animation ? Ptr(g_animation[g_side]) : 0u;
    };
    // (Logged here: the player and whether the module had it; out of the module's list on each side.)
    g_extraQuiet.insert("C_VertexAnimModule::RemovePlayer");
    g_answers["C_VertexAnimModule::RemovePlayer"] = [](const std::vector<uint32_t> &a) {
        const int before = VertexAnimPlayers();
        RemoveVertexAnimPlayer(a[1]);
        g_log[g_side].push_back(F("C_VertexAnimModule::RemovePlayer(%s, %s, had %d)", NameOf(a[0]).c_str(),
                                  a[1] ? "player" : "null", before - VertexAnimPlayers()));
        return 0u;
    };
    g_answers["IsSpawnBlocked"] = [](const std::vector<uint32_t> &) { return uint32_t(Pop(g_blocked[g_side], false)); };
    g_answers["CreateActorMessage"] = [](const std::vector<uint32_t> &) { return Ptr(W().bitstream); };
    g_answers["C_BitStream::ReadBits"] = [](const std::vector<uint32_t> &) { return Pop(g_bits[g_side], 0u); };
}

// ---- the compared state ----
std::string FrameText(const I3D_frame *f)
{
    if (!f)
        return "none";
    return F("%s flags %08x refs %d on %d", NameOf(Ptr(f)).c_str(), f->m_frameFlags, f->m_refCount,
             int((f->m_frameFlags & 1u) != 0));
}
std::vector<std::string> ZonesState()
{
    std::vector<std::string> out;
    const bool o = g_side != 0;
    for (int i = 0; i < g_zoneCount; ++i) {
        const uint8_t *b = g_zone[g_side][i];
        const C_MPZone *p = PortZone(i);
#define FIELD(off, member) (o ? At<int>(b, off) : int(p->member))
#define BYTE(off, member) (o ? int(b[off]) : int(p->member))
        out.push_back(F("zone%d number %d shape %d team %d start %d text %d objective %d capture %d both %d reset %d new %d "
                        "check %d progress %d inside %d shown %d present %d %d %d spawn %d state %d started %d", i,
                        FIELD(0x90, m_number), FIELD(0x94, m_shape), FIELD(0x98, m_team), FIELD(0x9C, m_startTeam),
                        FIELD(0xA0, m_textId), FIELD(0xA4, m_objective), FIELD(0xA8, m_captureTime),
                        BYTE(0xAC, m_bothWays), BYTE(0xAD, m_resetPending), FIELD(0xE4, m_newTeam),
                        FIELD(0xE8, m_checkTime), FIELD(0xEC, m_progress), BYTE(0xF0, m_localInside),
                        BYTE(0xF1, m_progressShown), FIELD(0xF4, m_present[0]), FIELD(0xF8, m_present[1]),
                        FIELD(0xFC, m_present[2]), FIELD(0x100, m_spawnIndex), FIELD(0x114, m_captureState),
                        BYTE(0x118, m_started)));
        const char *names = o ? reinterpret_cast<const char *>(b + 0xAE) : &p->m_flagNames[0][0];
        std::string flags = "  flags";
        for (int k = 0; k < 3; ++k)
            flags += F(" '%.16s' %s", names + 16 * k, NameOf(o ? At<uint32_t>(b, 0x104 + 4 * k) : Ptr(p->m_flags[k])).c_str());
        flags += " spawn " + NameOf(o ? At<uint32_t>(b, 0x110) : Ptr(p->m_spawnFrame)) + " frame " +
                 NameOf(o ? At<uint32_t>(b, 0x20) : Ptr(p->m_frame));
        out.push_back(flags);
        // The flag player (its layout the same on both sides), while started.
        const uint8_t *m = reinterpret_cast<const uint8_t *>(o ? At<uint32_t>(b, 0xE0) : Ptr(p->m_flagAnim));
        if (BYTE(0x118, m_started))
            out.push_back(m ? F("  player max %d start %d frameTime %d pingPong %d stopped %d loop %d", At<int>(m, 0),
                                At<int>(m, 8), At<int>(m, 0x18), int(m[0x1C]), int(m[0x1E]), int(m[0x1F]))
                            : std::string("  player none"));
#undef FIELD
#undef BYTE
    }
    out.push_back(F("module players %d", VertexAnimPlayers()));
    std::string zones = "humans' zones";
    for (int k = 0; k < PLAYERS; ++k)
        if (uint8_t *h = g_human[g_side][k])
            zones += F(" %d", o ? At<int>(h, O_HUMAN_MPZONE) : reinterpret_cast<C_Human *>(h)->m_mpZone);
    out.push_back(zones);
    for (int i = 0; i < g_zoneCount; ++i)
        out.push_back(F("frame%d ", i) + FrameText(AsFrame(g_zoneFrame[g_side][i])));
    return out;
}

// ---- one case ----
struct S_Writer {
    std::string out;
    void Raw(const void *p, size_t n) { out.append(static_cast<const char *>(p), n); }
    template <class T> void Put(const T &v) { Raw(&v, sizeof v); }
};
enum {
    OP_SETFRAME, OP_READ, OP_WRITE, OP_COPY, OP_START, OP_STOP, OP_RESTART, OP_WSTATE, OP_RSTATE, OP_MESSAGE,
    OP_PROGRESS, OP_ENABLE, OP_TICK, OP_UPDATE, OP_PICK, OP_PLAYER, OP_CLOCK, OP_EMPTY, OP_KINDS
};
const char *const OP_KIND_NAMES[] = {"SetFrame", "Read", "Write", "Copy", "Start", "Stop", "Restart", "WriteState",
                                     "ReadState", "Message", "Progress", "Enable", "Tick", "Update", "Pick", "Player",
                                     "Clock", "Empty"};
struct S_MzOp {
    int kind = 0;
    int zone = 0;
    int a = 0, b = 0, c = 0, d = 0;
};
struct S_MzZone {
    float x = 0.0f, y = 0.0f, z = 0.0f, heading = 0.0f;
    S_vector boxMin, boxMax;
    int spawnPoints = -1;                               // (-1: no spawn frame)
    bool longName = false;
};
struct S_MzCase {
    std::vector<S_MzZone> zones;
    std::vector<S_MzOp> ops;
    std::vector<S_MzPlayer> players;
    std::vector<std::pair<int, int>> otherZones;        // (number, team)
    uint32_t role = GAME_ROLE_SERVER;
    int gameType = MP_GAME_OCCUPATION;
    int warmup = 0;
    int ordered = 0;                                    // the mission's +0x60
    int localSlot = 0;
    int localZone = -1;                                 // (the zone the local player is put in)
    bool othersAt32 = false;                            // (the other zones first after the player slots)
    uint32_t missionTime = 0;
    S_Answers ans;
};
int g_mzCases, g_opCounts[OP_KINDS];

S_vector RandomPoint(const S_MzZone &z)
{
    return S_vector(z.x + float(I(-12, 12)) * 0.5f, z.y + float(I(-4, 6)) * 0.5f, z.z + float(I(-12, 12)) * 0.5f);
}
S_MzPlayer RandomPlayer(const S_MzCase &c)
{
    S_MzPlayer p;
    p.connected = P(0.85);
    p.human = P(0.85);
    p.team = I(0, 2);
    static const int healths[] = {100, 100, 50, 1, 0, -5};
    p.health = healths[I(0, 5)];
    p.inPlay = P(0.85);
    const S_MzZone &z = c.zones[size_t(I(0, int(c.zones.size()) - 1))];
    p.at = RandomPoint(z);
    p.position = P(0.8) ? p.at : RandomPoint(z);
    return p;
}
S_MzCase RandomMzCase()
{
    S_MzCase c;
    const int zones = P(0.6) ? 1 : I(2, 3);
    for (int i = 0; i < zones; ++i) {
        S_MzZone z;
        z.x = float(I(-20, 20)) * 0.5f;
        z.y = float(I(-4, 4)) * 0.5f;
        z.z = float(I(-20, 20)) * 0.5f;
        z.heading = P(0.3) ? 0.0f : float(I(0, 628)) * 0.01f;
        z.boxMin = S_vector(-float(I(1, 8)) * 0.5f, -float(I(0, 4)) * 0.5f, -float(I(1, 8)) * 0.5f);
        z.boxMax = S_vector(float(I(1, 8)) * 0.5f, float(I(1, 6)) * 0.5f, float(I(1, 8)) * 0.5f);
        if (P(0.05)) {
            if (P(0.5))
                z.boxMin = S_vector(0.0f, 0.0f, 0.0f);
            z.boxMax = z.boxMin;                         // (an empty box: radius 0)
        }
        z.spawnPoints = P(0.7) ? I(0, 5) : -1;
        z.longName = P(0.05);
        c.zones.push_back(z);
    }
    for (int k = 0; k < PLAYERS; ++k)
        c.players.push_back(RandomPlayer(c));
    for (int k = I(0, 3); k > 0; --k)
        c.otherZones.push_back({I(-1, 4), I(0, 2)});
    static const uint32_t roles[] = {GAME_ROLE_LOCAL, GAME_ROLE_SERVER, GAME_ROLE_CLIENT, GAME_ROLE_SERVER | GAME_ROLE_CLIENT,
                                     GAME_ROLE_SERVER, GAME_ROLE_SERVER | GAME_ROLE_CLIENT, GAME_ROLE_CLIENT, GAME_ROLE_CLIENT};
    c.role = roles[I(0, 7)];
    static const int types[] = {MP_GAME_OCCUPATION, MP_GAME_OCCUPATION, MP_GAME_OBJECTIVES, 0, 3};
    c.gameType = types[I(0, 4)];
    c.warmup = P(0.6) ? 0 : I(1, 30);
    c.ordered = P(0.5) ? 1 : I(0, 2);
    c.localSlot = I(0, PLAYERS - 1);
    // (The local player often stands in a zone: a client's progress shown.)
    if (P(0.6)) {
        c.localZone = I(0, zones - 1);
        const S_MzZone &z = c.zones[size_t(c.localZone)];
        S_MzPlayer &local = c.players[size_t(c.localSlot)];
        local.position = S_vector(z.x, z.y + 0.25f, z.z);
        local.connected = local.human = true;
        local.health = 100;
        if (P(0.7))
            local.at = local.position;
    }
    c.missionTime = P(0.1) ? uint32_t((c.warmup + 5) * 1000) : P(0.3) ? uint32_t(I(0, 40000)) : 100000u;
    c.othersAt32 = P(0.5);
    S_Answers &a = c.ans;
    a.coop = P(0.1);
    a.localTeam = I(0, 2);
    a.localHuman = P(0.8);
    a.animation = P(0.8);
    a.levels = I(1, 4);
    if (P(0.1))
        a.blocked.assign(size_t(I(31, 40)), true);      // (the picks' 32 tries used up)
    else
        for (int k = I(0, 40); k > 0; --k)
            a.blocked.push_back(P(0.6));
    const int count = P(0.1) ? I(30, 80) : I(5, 30);
    for (int i = 0; i < count; ++i) {
        S_MzOp op;
        const int r = I(0, 99);
        op.kind = r < 3 ? OP_SETFRAME : r < 12 ? OP_READ : r < 15 ? OP_WRITE : r < 17 ? OP_COPY : r < 24 ? OP_START
                : r < 28 ? OP_STOP : r < 32 ? OP_RESTART : r < 34 ? OP_WSTATE : r < 37 ? OP_RSTATE : r < 44 ? OP_MESSAGE
                : r < 47 ? OP_PROGRESS : r < 50 ? OP_ENABLE : r < 68 ? OP_TICK : r < 78 ? OP_UPDATE : r < 85 ? OP_PICK
                : r < 93 ? OP_PLAYER : r < 97 ? OP_CLOCK : OP_EMPTY;
        op.zone = I(0, zones - 1);
        op.a = I(0, 1000);
        op.b = I(0, 1000);
        op.c = I(0, 1000);
        op.d = I(0, 1000);
        c.ops.push_back(op);
        // (A server: now and then a capture started, then small ticks through its half and whole time.)
        if ((c.role & GAME_ROLE_SERVER) && P(0.12)) {
            S_MzOp m = op;
            m.kind = OP_MESSAGE;
            m.b = 0;
            c.ops.push_back(m);
            for (int k = I(2, 6); k > 0; --k) {
                m.kind = OP_TICK;
                m.b = I(1, 4);
                c.ops.push_back(m);
            }
        }
        // (A pure client: now and then a capture started, a second's update, its progress.)
        if (c.role == GAME_ROLE_CLIENT && P(0.3)) {
            S_MzOp m = op;
            if (c.localZone >= 0)
                m.zone = c.localZone;
            m.kind = OP_MESSAGE;
            m.b = 0;
            c.ops.push_back(m);
            m.kind = OP_UPDATE;
            m.b = I(3, 8);
            c.ops.push_back(m);
            m.kind = OP_PROGRESS;
            c.ops.push_back(m);
            if (P(0.5)) {                               // (a second exactly: no check yet)
                for (int b : {2, 2, 1, 1}) {
                    m.kind = OP_UPDATE;
                    m.b = b;
                    c.ops.push_back(m);
                }
            }
            if (P(0.5)) {                               // (a new team: the progress hidden at the next update)
                m.kind = OP_MESSAGE;
                m.b = 2;
                c.ops.push_back(m);
                m.kind = OP_UPDATE;
                m.b = I(0, 8);
                c.ops.push_back(m);
            }
        }
    }
    return c;
}

// The properties: versioned (0x8001) or old (the number first, no both-ways byte), now and then cut short.
std::string PropertyBytes(const S_MzOp &op)
{
    S_Writer w;
    uint32_t r = uint32_t(op.a) * 2654435761u + uint32_t(op.b) * 40503u + uint32_t(op.c);
    auto next = [&](int n) {
        r = r * 1103515245u + 12345u;
        return int((r >> 8) % uint32_t(n));
    };
    const bool versioned = next(4) != 0;
    if (versioned)
        w.Put(int(0x8001));
    w.Put(next(8) == 0 ? 0x8000 : int(next(5)));        // the number (now and then the version's bound)
    static const int shapes[] = {0, 0, 1, 1, 2};
    w.Put(shapes[next(5)]);
    w.Put(int(next(3)));                                // the team
    w.Put(int(next(4) ? 0x100 + next(50) : -1));        // the text
    static const char *const flags[] = {"flag0", "flag1", "flag2", "flag3", "", "nothere", "flag4", "flag5"};
    char names[3][16] = {};
    for (auto &n : names)
        std::snprintf(n, sizeof n, "%s", flags[next(8)]);
    w.Raw(names, sizeof names);
    static const int objectives[] = {-1, -1, -1, 0, 2};
    w.Put(objectives[next(5)]);
    static const int captures[] = {0, 1, 2, 5, 10};
    w.Put(captures[next(5)]);
    if (versioned)
        w.Put(uint8_t(next(3) != 0));
    if (next(8) == 0)
        w.out.resize(size_t(next(int(w.out.size()))));
    return w.out;
}

std::string RunMzOp(const S_MzOp &op, int index)
{
    const bool o = g_side != 0;
    const int zi = op.zone < g_zoneCount ? op.zone : 0;
    uint8_t *b = g_zone[g_side][zi];
    C_MPZone *p = PortZone(zi);
    switch (op.kind) {
    case OP_SETFRAME: {
        uint8_t *frame = op.a % 4 ? g_zoneFrame[g_side][zi] : nullptr;
        const bool r = o ? OriginalAt<T_MzSetFrame>(O_MZ_SETFRAME)(b, frame) : p->SetFrame(AsFrame(frame));
        return F("SetFrame %d %s -> %d", zi, NameOf(Ptr(frame)).c_str(), int(r));
    }
    case OP_READ: {
        const std::string bytes = PropertyBytes(op);
        const std::string name = F("mz_props%d.bin", index);
        S_Writer w;
        w.Put(uint16_t(0x2000));
        w.Put(uint32_t(bytes.size() + 6));
        w.out += bytes;
        g_overrides[Lower(name)] = w.out;
        C_chunk chunk;
        chunk.Open(name.c_str(), false);
        uint16_t id;
        chunk.Descend(id);
        const bool r = o ? OriginalAt<T_MzChunk>(O_MZ_READ)(b, &chunk) : p->ReadProperties(chunk);
        chunk.Close();
        return F("ReadProperties %d -> %d ", zi, int(r)) + Hex(bytes);
    }
    case OP_WRITE: {
        const std::string file = F("mz_write%d.bin", index);
        C_chunk chunk;
        chunk.Open(file.c_str(), true);
        chunk.Begin(0x2000);
        const bool r = o ? OriginalAt<T_MzChunk>(O_MZ_WRITE)(b, &chunk) : p->WriteProperties(chunk);
        chunk.Ascend();
        chunk.Close();
        std::string bytes;
        FileText(file, bytes);
        return F("WriteProperties %d -> %d ", zi, int(r)) + Hex(bytes);
    }
    case OP_COPY: {
        const int from = op.b % g_zoneCount;
        if (o)
            OriginalAt<T_MzPtr>(O_MZ_COPY)(b, g_zone[1][from]);
        else
            p->CopyFrom(PortZone(from));
        return F("CopyFrom %d %d", zi, from);
    }
    case OP_START:
    case OP_STOP:
    case OP_RESTART: {
        const bool server = op.c & 1;
        const uint32_t at = op.kind == OP_START ? O_MZ_START : op.kind == OP_STOP ? O_MZ_STOP : O_MZ_RESTART;
        if (o)
            OriginalAt<T_MzInt>(at)(b, server);
        else if (op.kind == OP_START)
            p->StartMission(server);
        else if (op.kind == OP_STOP)
            p->StopMission(server);
        else
            p->RestartMission(server);
        return F("%s %d %d", OP_KIND_NAMES[op.kind], zi, int(server));
    }
    case OP_WSTATE:
        if (o)
            OriginalAt<T_MzPtr>(O_MZ_WSTATE)(b, W().bitstream);
        else
            p->WriteState(reinterpret_cast<C_BitStream *>(W().bitstream));
        return F("WriteState %d", zi);
    case OP_RSTATE: {
        g_bits[g_side].clear();
        g_bits[g_side].push_back(uint32_t(op.b % 3));
        if (o)
            OriginalAt<T_MzPtr>(O_MZ_RSTATE)(b, W().bitstream);
        else
            p->ReadState(reinterpret_cast<C_BitStream *>(W().bitstream));
        return F("ReadState %d %d", zi, op.b % 3);
    }
    case OP_MESSAGE: {
        // 0 a capture starts, 1 it stops, 2 a new team (and now and then an unknown kind).
        g_bits[g_side].clear();
        const uint32_t kind = uint32_t(op.b % 4);
        g_bits[g_side].push_back(kind);
        g_bits[g_side].push_back(uint32_t(op.c % 3));
        if (o)
            OriginalAt<T_MzPtr>(O_MZ_MESSAGE)(b, W().bitstream);
        else
            p->OnMessage(reinterpret_cast<C_BitStream *>(W().bitstream));
        return F("OnMessage %d %u %d", zi, kind, op.c % 3);
    }
    case OP_PROGRESS: {
        int time = -7, total = -7, text = -7;
        const bool r = o ? OriginalAt<T_MzProgress>(O_MZ_PROGRESS)(b, &time, &total, &text) : p->GetProgress(&time, &total, &text);
        return F("GetProgress %d -> %d %d %d %d", zi, int(r), time, total, text);
    }
    case OP_ENABLE: {
        const int team = op.b % 3;
        if (o)
            OriginalAt<T_MzInt>(O_MZ_ENABLE)(b, team);
        else
            p->EnableForSide(team);
        return F("EnableForSide %d %d", zi, team);
    }
    case OP_TICK:
    case OP_UPDATE: {
        static const int deltas[] = {0, 100, 400, 1001, 1500, 2600, 5100, 10001, 30000};
        const int delta = deltas[op.b % 9];
        const bool tick = op.kind == OP_TICK;
        if (o)
            OriginalAt<T_MzInt>(tick ? O_MZ_TICK : O_MZ_UPDATE)(b, delta);
        else if (tick)
            p->Tick(delta);
        else
            p->Update(delta);
        return F("%s %d %d", tick ? "Tick" : "Update", zi, delta);
    }
    case OP_PICK: {
        S_vector4 pos = {-9.0f, -9.0f, -9.0f, -9.0f}, dir = {-9.0f, -9.0f, -9.0f, -9.0f};
        const bool cycle = op.b & 1;
        g_blocked[g_side].assign(g_ans.blocked.begin() + (op.c % (g_ans.blocked.size() + 1)), g_ans.blocked.end());
        // (No spawn frame: both read it unchecked; an index past the points (the frame swapped for a smaller one, or
        // cycling at the end a plain pick left): both take a null child.)
        const uint8_t *spawn = o ? reinterpret_cast<uint8_t *>(At<uint32_t>(b, 0x110)) : reinterpret_cast<uint8_t *>(p->m_spawnFrame);
        if (!spawn)
            return F("PickSpawnPosition %d skipped", zi);
        int children = 0;
        for (I3D_frame *c = AsFrame(const_cast<uint8_t *>(spawn))->m_firstChild; c; c = c->m_nextSibling)
            ++children;
        const int index = o ? At<int>(b, 0x100) : p->m_spawnIndex;
        if (index < 0 || index > children || (cycle && index == children))
            return F("PickSpawnPosition %d skipped", zi);
        const bool r = o ? OriginalAt<T_MzPick>(O_MZ_PICK)(b, &pos, &dir, cycle) : p->PickSpawnPosition(&pos, &dir, cycle);
        return F("PickSpawnPosition %d %d -> %d ", zi, int(cycle), int(r)) + VectorText(Ptr(&pos), 4) + " " +
               VectorText(Ptr(&dir), 4);
    }
    case OP_PLAYER: {
        // A player moved, hurt or healed, turned, in play or not.
        const int k = op.b % PLAYERS;
        S_MzPlayer &pl = g_player[k];
        uint8_t *h = g_human[g_side][k];
        switch (op.c % 4) {
        case 0: {
            const S_vector at(float(op.d % 25 - 12) * 0.5f, float(op.a % 9 - 3) * 0.5f, float(op.a % 25 - 12) * 0.5f);
            if (h) {
                I3D_frame *f = AsFrame(g_humanFrame[g_side][k]);
                f->m_localMatrix(3) = at;
                Stale(f);
                const S_vector4 pos = SectorToWorld(at);
                if (o)
                    Mut<S_vector4>(h, O_HUMAN_POSITION) = pos;
                else
                    reinterpret_cast<C_Human *>(h)->m_position = pos;
            }
            break;
        }
        case 1: {
            static const int healths[] = {100, 0, 1, -3, 70};
            pl.health = healths[op.d % 5];
            if (h) {
                if (o)
                    Mut<int>(h, O_HUMAN_HEALTH) = pl.health;
                else
                    reinterpret_cast<C_Human *>(h)->m_stats[STAT_HEALTH] = pl.health;
            }
            break;
        }
        case 2:
            pl.team = op.d % 3;
            break;
        default:
            pl.inPlay = !pl.inPlay;
            break;
        }
        return F("Player %d %d", k, op.c % 4);
    }
    case OP_CLOCK: {
        const uint32_t t = uint32_t(op.b) * 100u;
        if (o)
            SetGameField(0x28, t);
        else
            reinterpret_cast<C_game *>(g_portGameBuf)->m_missionTime = t;
        return F("Clock %u", t);
    }
    default: {
        C_chunk chunk;
        if (op.a & 1) {
            const bool r = o ? OriginalAt<T_MzChunk>(O_MZ_SAVE)(b, &chunk) : p->SaveGame(chunk);
            return F("SaveGame %d -> %d", zi, int(r));
        }
        const bool r = o ? OriginalAt<T_MzChunk>(O_MZ_LOAD)(b, &chunk) : p->LoadGame(chunk);
        return F("LoadGame %d -> %d", zi, int(r));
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
            std::printf("mz_diff: HANG in %s (%s) at %08lx (linked %08x)\n", g_current.c_str(), g_case, context.Eip,
                        unsigned(context.Eip - base + 0x20000000));
            std::fflush(stdout);
            ExitProcess(4);
        }
    }
}
void Place(uint8_t *frame, float x, float y, float z, float heading)
{
    S_matrix &m = AsFrame(frame)->m_localMatrix;
    m.Identity();
    const float ch = std::cos(heading), sh = std::sin(heading);
    m.m[0][0] = ch;
    m.m[0][2] = -sh;
    m.m[2][0] = sh;
    m.m[2][2] = ch;
    m.m[3][0] = x;
    m.m[3][1] = y;
    m.m[3][2] = z;
    AsFrame(frame)->m_rot = S_quat(1.0f, 0.0f, 0.0f, 0.0f);
    AsFrame(frame)->m_scale = S_vector(1.0f, 1.0f, 1.0f);
    AsFrame(frame)->m_frameFlags &= ~uint32_t(FRMFLAGS_ROT_DIRTY);
    Stale(AsFrame(frame));
}
// A zone's dummy (its box) under the sector, its spawn frame and points.
uint8_t *BuildZoneFrame(int i, const S_MzZone &z, uint8_t *sector)
{
    // (The original copies the name and "spawn" into a 28-byte buffer: the longest name the test gives is 22 bytes.)
    const std::string name = z.longName ? F("zone%d_a_longer_name_", i) : F("zone%d", i);
    uint8_t *frame = Child(sector, FRAME_DUMMY, name, nullptr);
    Place(frame, z.x, z.y, z.z, z.heading);
    I3D_bbox &box = *reinterpret_cast<I3D_bbox *>(frame + 0x120);
    box.min = z.boxMin;
    box.max = z.boxMax;
    if (z.spawnPoints >= 0) {
        uint8_t *spawn = Child(sector, FRAME_DUMMY, name + "spawn", nullptr);
        Place(spawn, z.x, z.y, z.z, 0.0f);
        for (int k = 0; k < z.spawnPoints; ++k) {
            uint8_t *pt = Child(spawn, FRAME_DUMMY, F("%s_sp%d", name.c_str(), k), nullptr);
            Place(pt, float(k) - 2.0f, 0.0f, float(k % 3), float(k) * 0.7f);
            // (Now and then a z axis scaled, tiny or zero.)
            S_matrix &m = AsFrame(pt)->m_localMatrix;
            switch ((i + k) % 5) {
            case 3:
                if (k % 2) {                            // (its square 1.5 exactly)
                    m.m[2][0] = 1.0f;
                    m.m[2][1] = m.m[2][2] = 0.5f;
                } else {
                    for (int j = 0; j < 3; ++j)
                        m.m[2][j] *= 2.0f;
                }
                break;
            case 4:
                if (k == 4)
                    m.m[2][0] = m.m[2][1] = m.m[2][2] = 0.0f;
                else
                    m.m[2][2] = 1e-5f, m.m[2][0] = m.m[2][1] = 0.0f;
                break;
            default:
                break;
            }
        }
    }
    return frame;
}
// The flags: "flag0".."flag5" under the sector, a "vlajka" visual under most.
void BuildFlags(uint8_t *sector)
{
    for (int k = 0; k < 6; ++k) {
        uint8_t *flag = Child(sector, k % 2 ? FRAME_MODEL : FRAME_DUMMY, F("flag%d", k), nullptr);
        if (k != 5)
            Child(flag, FRAME_VISUAL, "vlajka", nullptr);
    }
}
// The case's objects on this side: the players and their humans, the other zones, the settings, the mission, the
// animation, the globals.
void BuildObjects(const S_MzCase &c, uint8_t *sector)
{
    const int side = g_side;
    static void **humanVtable[2], **actorVtable[2];
    if (!humanVtable[side]) {
        humanVtable[side] = GameVtable("C_Human", VirtualSlots("C_Human::", side != 0));
        actorVtable[side] = GameVtable("C_Actor", VirtualSlots("C_Actor::", side != 0));
    }
    g_humanIndex[side].clear();
    g_playersArray[side] = Block(PLAYERS * PLAYER_SIZE);
    if (!side) {
        g_netGame.m_players.clear();
        g_netGame.m_players.resize(PLAYERS);
    }
    for (int k = 0; k < PLAYERS; ++k) {
        const S_MzPlayer &pl = c.players[size_t(k)];
        g_player[k] = pl;
        uint8_t *h = nullptr;
        g_humanFrame[side][k] = nullptr;
        if (pl.human) {
            h = Block(std::max(sizeof(C_Human), size_t(0x300)) + 0x40);
            *reinterpret_cast<void ***>(h) = humanVtable[side];
            Name(h, F("human %d", k));
            uint8_t *frame = Child(sector, FRAME_MODEL, F("h%d", k), nullptr);
            Place(frame, pl.at.x, pl.at.y, pl.at.z, 0.0f);
            g_humanFrame[side][k] = frame;
            const S_vector4 pos = SectorToWorld(pl.position);
            if (side) {
                Mut<uint8_t *>(h, O_HUMAN_FRAME) = frame;
                Mut<S_vector4>(h, O_HUMAN_POSITION) = pos;
                Mut<int>(h, O_HUMAN_HEALTH) = pl.health;
                Mut<int>(h, 0x18) = ACTOR_HUMAN;
            } else {
                C_Human *x = reinterpret_cast<C_Human *>(h);
                x->m_frame = AsFrame(frame);
                x->m_position = pos;
                x->m_stats[STAT_HEALTH] = pl.health;
                x->m_type = ACTOR_HUMAN;
            }
            g_humanIndex[side][Ptr(h)] = k;
        }
        g_human[side][k] = h;
        const char *name = pl.connected ? "player" : "";
        if (side) {
            uint8_t *q = g_playersArray[1] + k * PLAYER_SIZE;
            std::snprintf(reinterpret_cast<char *>(q + 8), 0x34, "%s", name);
            Mut<uint8_t *>(q, 0x3C) = h;
        } else {
            S_NetPlayerState &q = g_netGame.m_players[size_t(k)];
            std::snprintf(q.name, sizeof q.name, "%s", name);
            q.human = reinterpret_cast<C_Human *>(h);
        }
    }
    g_playersHolder[side] = Block(0x20);
    Mut<uint8_t *>(g_playersHolder[side], 4) = g_playersArray[side];
    Mut<uint8_t *>(g_playersHolder[side], 8) = g_playersArray[side] + PLAYERS * PLAYER_SIZE;
    Mut<uint8_t *>(g_playersHolder[side], 12) = g_playersArray[side] + PLAYERS * PLAYER_SIZE;
    Name(side ? static_cast<void *>(g_playersHolder[1]) : static_cast<void *>(g_netGame.m_players.data()), "players");
    // The other zones (type, number, team at each side's offset).
    g_otherZones[side].clear();
    for (size_t k = 0; k < c.otherZones.size(); ++k) {
        uint8_t *z = Block(std::max(sizeof(C_MPZone), size_t(ZONE_BYTES)) + 0x40);
        *reinterpret_cast<void ***>(z) = actorVtable[side];
        Name(z, F("other zone %d", int(k)));
        if (side) {
            Mut<int>(z, 0x18) = ACTOR_MP_ZONE;
            Mut<int>(z, 0x90) = c.otherZones[k].first;
            Mut<int>(z, 0x98) = c.otherZones[k].second;
        } else {
            C_MPZone *x = reinterpret_cast<C_MPZone *>(z);
            x->m_type = ACTOR_MP_ZONE;
            x->m_number = c.otherZones[k].first;
            x->m_team = c.otherZones[k].second;
        }
        g_otherZones[side].push_back(z);
    }
    // The animation (its levels +0x18), the mission (+0x60), the settings (game type +0x224, warmup +0x238).
    g_animation[side] = Block(0x40);
    Mut<int>(g_animation[side], 0x18) = c.ans.levels;
    Name(g_animation[side], "vlajka animation");
    g_missionDef[side] = Block(std::max(sizeof(C_MpMissionDef), size_t(0x100)) + 0x40);
    Name(g_missionDef[side], "mission");
    if (side)
        Mut<int>(g_missionDef[side], 0x60) = c.ordered;
    else
        reinterpret_cast<C_MpMissionDef *>(g_missionDef[side])->m_unknown60 = c.ordered;
    g_settings[side] = Block(0x400);
    Mut<int>(g_settings[side], 0x224) = c.gameType;
    Mut<int>(g_settings[side], 0x238) = c.warmup;
    if (side) {
        *OriginalAt<uint8_t **>(O_MP_SETTINGS) = g_settings[side];
        *OriginalAt<int *>(O_LOCAL_PLAYER_SLOT) = c.localSlot;
        SetGameField(0xA8, Ptr(g_missionDef[side]));
        SetGameField(0x28, c.missionTime);
        // The module's players: none.
        *OriginalAt<uint32_t *>(O_VERTEX_ANIM + 0x24) = 0;
        *OriginalAt<uint32_t *>(O_VERTEX_ANIM + 0x28) = 0;
        *OriginalAt<uint32_t *>(O_VERTEX_ANIM + 0x2C) = 0;
    } else {
        g_mpSettings = reinterpret_cast<S_MultiplayerSettings *>(g_settings[side]);
        g_localPlayerSlot = c.localSlot;
        C_game *g = reinterpret_cast<C_game *>(g_portGameBuf);
        g->m_mission = reinterpret_cast<C_MissionDef *>(g_missionDef[side]);
        g->m_missionTime = c.missionTime;
        g_vertexAnimModule.m_players.clear();
    }
    Name(side ? OriginalAt<void *>(O_NET_GAME) : static_cast<void *>(&g_netGame), "net game");
    Name(side ? OriginalAt<void *>(O_VERTEX_ANIM) : static_cast<void *>(&g_vertexAnimModule), "vertex anims");
}
// The actors module's list: the world's, then the zones and the other zones (the original's vector at +0x0C).
bool g_othersAt32;
void ListZones()
{
    std::vector<uint8_t *> list = W().list;
    for (int i = 0; i < g_zoneCount; ++i)
        list.push_back(g_zone[g_side][i]);
    const size_t at = std::min(list.size(), size_t(32));
    for (size_t k = 0; k < g_otherZones[g_side].size(); ++k) {
        if (g_othersAt32)
            list.insert(list.begin() + std::ptrdiff_t(at + k), g_otherZones[g_side][k]);
        else
            list.push_back(g_otherZones[g_side][k]);
    }
    if (g_side) {
        uint8_t **items = reinterpret_cast<uint8_t **>(Block(4 * (list.size() + 1)));
        std::copy(list.begin(), list.end(), items);
        *OriginalAt<uint8_t ***>(O_ACTORS_MODULE + 0x10) = items;
        *OriginalAt<uint8_t ***>(O_ACTORS_MODULE + 0x14) = items + list.size();
        *OriginalAt<uint8_t ***>(O_ACTORS_MODULE + 0x18) = items + list.size();
    } else {
        g_actorsModule.m_actors.clear();
        for (uint8_t *x : list)
            g_actorsModule.m_actors.push_back(reinterpret_cast<C_Actor *>(x));
    }
}
int g_mzShow;
void RunMzCase(const S_MzCase &c)
{
    g_caseStart = GetTickCount();
    ++g_mzCases;
    g_holdFrees = true;
    g_current = F("case %d", g_mzCases);
    const uint32_t worldSeed = U32(), fakeBase = U32(), randSeed = U32();
    g_zoneCount = int(c.zones.size());
    g_ans = c.ans;
    S_Result r;
    for (int side = 1; side >= 0; --side) {
        g_side = side;
        FreeWorld(side);
        g_bits[side].clear();
        BuildWorld(side, worldSeed);
        uint8_t *sector = *reinterpret_cast<uint8_t **>(W().scene + 0x1F8);
        for (int i = 0; i < g_zoneCount; ++i)
            g_zoneFrame[side][i] = BuildZoneFrame(i, c.zones[size_t(i)], sector);
        BuildFlags(sector);
        BuildObjects(c, sector);
        SetRole(c.role);
        g_fakeBase = fakeBase;
        g_fakeCount = 0;
        g_nextHandle = 1;
        std::srand(randSeed);
        g_log[side].clear();
        std::vector<std::string> &out = side ? r.orig : r.port;
        g_case = SIDE_NAMES[side];
        for (int i = 0; i < g_zoneCount; ++i) {
            uint8_t *b;
            if (side) {
                b = Block(ZONE_BYTES + 0x40);
                OriginalAt<T_Void>(O_MZ_CTOR)(b);
                Mut<uint8_t *>(b, 0x20) = g_zoneFrame[1][i];
                Mut<int>(b, 0x10) = 40 + i;
            } else {
                b = Block(sizeof(C_MPZone) + 0x40);
                new (b) C_MPZone();
                reinterpret_cast<C_MPZone *>(b)->m_frame = AsFrame(g_zoneFrame[0][i]);
                reinterpret_cast<C_MPZone *>(b)->m_netId = 40 + i;
            }
            g_zone[side][i] = b;
            Name(b, F("zone %d", i));
        }
        g_othersAt32 = c.othersAt32;
        ListZones();
        for (const std::string &s : g_log[side])
            out.push_back("call " + s);
        g_log[side].clear();
        for (const std::string &s : ZonesState())
            out.push_back(s);
        static const int trace = std::getenv("HD2_MZ_TRACE") ? std::atoi(std::getenv("HD2_MZ_TRACE")) : -1;
        for (size_t i = 0; i < c.ops.size(); ++i) {
            ++g_opCounts[c.ops[i].kind];
            if (trace == g_mzCases)
                std::printf("trace %s op %d kind %s a %d b %d c %d d %d\n", SIDE_NAMES[side], int(i),
                            OP_KIND_NAMES[c.ops[i].kind], c.ops[i].a, c.ops[i].b, c.ops[i].c, c.ops[i].d);
            out.push_back(RunMzOp(c.ops[i], int(i)));
            for (const std::string &s : g_log[side])
                out.push_back("  call " + s);
            g_log[side].clear();
            for (const std::string &s : ZonesState())
                out.push_back("  " + s);
        }
        // The end: stopped (the frames let go), destroyed.
        for (int i = 0; i < g_zoneCount; ++i) {
            uint8_t *b = g_zone[side][i];
            if (side) {
                OriginalAt<T_MzInt>(O_MZ_STOP)(b, 1);
                OriginalAt<T_MzVoid>(O_MZ_DTOR)(b);
            } else {
                PortZone(i)->StopMission(true);
                PortZone(i)->~C_MPZone();
            }
            for (const std::string &s : g_log[side])
                out.push_back("  call " + s);
            g_log[side].clear();
        }
        if (side) {
            void *made = OriginalAt<void *(TC *)(void *)>(O_MZ_CREATE)(OriginalAt<void *>(O_MZ_CREATOR));
            Name(made, "created actor");
            out.push_back(F("created team %d type %d name %s", At<int>(made, 0x98), At<int>(made, 0x18),
                            OriginalAt<const char *(TC *)(void *)>(O_MZ_NAME)(OriginalAt<void *>(O_MZ_CREATOR))));
            OriginalAt<void(TC *)(void *, void *)>(O_MZ_DESTROY)(OriginalAt<void *>(O_MZ_CREATOR), made);
        } else {
            C_ActorCreator *creator = g_actorCreators[ACTOR_MP_ZONE];
            C_Actor *made = creator->Create();
            Name(made, "created actor");
            out.push_back(F("created team %d type %d name %s", static_cast<C_MPZone *>(made)->m_team, int(made->m_type),
                            creator->GetName()));
            creator->Destroy(made);
        }
        g_case = "";
        for (const std::string &s : g_log[side])
            out.push_back("call " + s);
        for (int i = 0; i < MAX_ZONES; ++i)
            g_zone[side][i] = nullptr;
    }
    static const int only = std::getenv("HD2_MZ_ONLY") ? std::atoi(std::getenv("HD2_MZ_ONLY")) : 0;
    if (g_mzShow && (!only || only == g_mzCases)) {
        std::printf("%s\n", g_current.c_str());
        for (const std::string &s : r.port)
            std::printf("  %s\n", s.c_str());
        if (g_mzShow == 2)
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

void SetUpZones()
{
    SetUpCmd();
    SetUpZoneAnswers();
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
    // The layouts both sides read inline.
    static_assert(sizeof(S_NetPlayerState) == PLAYER_SIZE && offsetof(S_NetPlayerState, human) == 0x3C &&
                      offsetof(S_NetPlayerState, name) == 0x08,
                  "the players");
    static_assert(offsetof(S_MultiplayerSettings, gameType) == 0x224 && offsetof(S_MultiplayerSettings, warmup) == 0x238,
                  "the multiplayer settings");
    static_assert(offsetof(S_VertexAnimPlayer, maxLevel) == 0 && offsetof(S_VertexAnimPlayer, startFrame) == 8 &&
                      offsetof(S_VertexAnimPlayer, frameTime) == 0x18 && offsetof(S_VertexAnimPlayer, pingPong) == 0x1C &&
                      offsetof(S_VertexAnimPlayer, stopped) == 0x1E && offsetof(S_VertexAnimPlayer, loop) == 0x1F &&
                      sizeof(S_VertexAnimPlayer) == 0x2C,
                  "the vertex animation player");
}

}  // namespace H

int main()
{
    using namespace H;
    std::puts("mz_diff: main");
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
        std::printf("mz_diff: no original executable (HD2_ORIGINAL_EXE): nothing to compare with\n");
        return 1;
    }
    _controlfp(0x00020000u, 0x00030000u);                       // _PC_24, _MCW_PC: the game's precision
    if (const char *s = std::getenv("HD2_MZ_SEED"))
        g_seed = uint32_t(std::strtoul(s, nullptr, 10)) | 1;
    if (const char *s = std::getenv("HD2_MZ_SHOW"))
        g_mzShow = std::atoi(s) ? std::atoi(s) : 1;
    int cases = std::getenv("HD2_MZ_QUICK") ? 300 : 1500;
    if (const char *s = std::getenv("HD2_MZ_CASES"))
        cases = std::atoi(s);
    new (&reinterpret_cast<C_game *>(g_portGameBuf)->m_missionName) C_str();
    SetUp();
    SetUpZones();
    SetMission("AFRICA1");
    DuplicateHandle(GetCurrentProcess(), GetCurrentThread(), GetCurrentProcess(), &g_mainThread, 0, FALSE, DUPLICATE_SAME_ACCESS);
    CreateThread(nullptr, 0, Watchdog, nullptr, 0, nullptr);
    for (int n = 0; n < cases; ++n)
        RunMzCase(RandomMzCase());
    std::string ops;
    for (int i = 0; i < OP_KINDS; ++i)
        ops += F("%s%s %d", i ? ", " : "", OP_KIND_NAMES[i], g_opCounts[i]);
    std::printf("mz_diff: %d cases (%s), %d calls logged, %d skipped (overruns), %d checks, %d failures\n", g_mzCases,
                ops.c_str(), g_calls[0], g_overruns, checks, failures);
    return failures != 0;
}
