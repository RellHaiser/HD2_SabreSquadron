// Car part 1 on: the car actor (game/car*.cpp, the original's C_Car 0x004d04f0..0x004e2880) against the original
// executable's. vh_diff.cpp is included (VH_DIFF_NO_MAIN): its rigs (the shipped cars' dumps), parameter blocks, ground,
// fakes and answers, over cmd_diff.cpp's world and call logger; the car's calls go through cr_calls.s / cr_calls.inc
// (gen_cmd_calls.py cr). The vehicle inside the car is the port's and the original's own on each side; the seat weapons,
// the seats' camera keepers and the texts are the test's on both sides (the original's redirected), as are the inline
// accessors of the net objects (network games: later parts). The car marks' part adds the marks op (RunMarksOp: the
// marks' four functions called directly, unflagged marks, tiny and tied velocities), drawn from a sequence of its own.
// MinGW; build_cr.bat; runs cr_diff.exe ("cr_diff: N checks, 0 failures").
#define HARNESS_NAME "cr_diff"
#define CMD_CALLS_INC "cr_calls.inc"
#define VH_DIFF_NO_MAIN
#include "vh_diff.cpp"

#include <cfloat>
#include <functional>

#define private public
#define protected public
#include "common/chunk.h"
#include "game/camera_module.h"
#include "game/car.h"
#include "game/game_texts.h"
#include "game/human_movement.h"
#include "game/perf_timer.h"
#include "game/seat_weapon.h"
#include "game/shots.h"
#include "net/bitstream.h"
#include "net/net_game.h"
#include "net/net_object.h"
#undef protected
#undef private

// The actors' creators (the car's registers itself before main: a table of the test's, set up as the program loads).
static C_ActorCreator *g_creatorTable[ACTOR_TYPE_COUNT];
C_ActorCreator **g_actorCreators = g_creatorTable;

// ---- the base's virtuals the car's vtable holds but the test never reaches (C_Actor::SetFrame is logged) ----
void C_Actor::Init() {}
void C_Actor::Done() {}
int C_Actor::GetSeatAmmoCount(int) { return 0; }
void C_Actor::GetBoxCorners(S_vector4 *) {}

// ---- the texts: logged, "T<id>" on both sides ----
namespace H {
std::string TextOf(int id) { return F("T%X", id); }
}  // namespace H
C_str C_GameTexts::Get(int id) const
{
    H::g_log[H::g_side].push_back(H::F("texts %d", id));
    return C_str(H::TextOf(id).c_str());
}

// ---- the LS3DF rotation's axis and angle (LS3DF.dll's on both sides) ----
void __stdcall S_quat::Inverse(S_vector &axis, float &angle) const
{
    static const auto f = Ls3dfFn<void(__stdcall *)(const S_quat *, S_vector &, float &)>("?Inverse@S_quat@@QBGXAAUS_vector@@AAM@Z");
    f(this, axis, angle);
}

// ---- the seats' camera keepers: logged on both sides (the original's constructor, Restore and Update redirected; its
// StopMission restores and frees the keeper inline, the port's destructor restores) ----
namespace H {
void KeeperLog(const void *k, const std::string &what) { g_log[g_side].push_back(NameOf(reinterpret_cast<uint32_t>(k)) + " " + what); }
int g_keepers[2];
void KeeperMade(void *k, const void *owner, const void *frame)
{
    Name(k, F("keeper %d", g_keepers[g_side]++));
    KeeperLog(k, "made(" + NameOf(reinterpret_cast<uint32_t>(owner)) + ", " + NameOf(reinterpret_cast<uint32_t>(frame)) + ")");
}
}  // namespace H
C_CameraFrameKeeper::C_CameraFrameKeeper(C_Actor *owner, I3D_frame *frame) : m_frame(frame), m_owner(owner)
{
    H::KeeperMade(this, owner, frame);
}
C_CameraFrameKeeper::~C_CameraFrameKeeper() { Restore(); }
bool C_CameraFrameKeeper::Restore()
{
    H::KeeperLog(this, "Restore");
    return m_frame != nullptr;
}
bool C_CameraFrameKeeper::Update(int time)
{
    H::KeeperLog(this, H::F("Update(%d)", time));
    return m_frame && m_owner;
}

// ---- the seat weapons: the test's on both sides (the original's redirected; the fields its car reads inline set
// alike: the limits +0x128.., the sender +0x16C, the refill +0x174 / +0x178) ----
namespace H {
int g_seatWeapons[2];
void SwLog(const void *w, const std::string &what) { g_log[g_side].push_back(NameOf(reinterpret_cast<uint32_t>(w)) + " " + what); }
void SwMade(void *w)
{
    Name(w, F("seat weapon %d", g_seatWeapons[g_side]++));
    SwLog(w, "made");
}
// (Its name forgotten: its block may come back as another object.)
void SwDestroyed(void *w)
{
    SwLog(w, "destroyed");
    g_names[g_side].erase(reinterpret_cast<uint32_t>(w));
}
// The limits Init sets (the same on both sides).
float SwLimit() { return NextFake() % 3 == 0 ? 1e6f : float(NextFake() % 200) * 0.01f; }
bool SwInit(void *w, void *owner, void *frame, void *seatFrame, int seat, float *limits)
{
    const bool ok = NextFake() % 4 != 0;
    for (int k = 0; k < 4; ++k)
        limits[k] = SwLimit();
    SwLog(w, F("Init(%s, %s, %s, %d) -> %d", NameOf(reinterpret_cast<uint32_t>(owner)).c_str(),
               NameOf(reinterpret_cast<uint32_t>(frame)).c_str(), NameOf(reinterpret_cast<uint32_t>(seatFrame)).c_str(),
               seat, int(ok)));
    return ok;
}
int SwRounds(void *w)
{
    const int r = FakeInt();
    SwLog(w, F("GetRounds -> %d", r));
    return r;
}
int SwText(void *w)
{
    const int r = FakeInt();
    SwLog(w, F("GetItemText -> %d", r));
    return r;
}
uint8_t g_swDefs[2][0x100];
void *SwItemDef(void *w)
{
    Name(g_swDefs[g_side], "seat item def");
    SwLog(w, "GetItemDef");
    return g_swDefs[g_side];
}
S_vector SwVector(void *w, const char *what)
{
    const S_vector v(FakeFloat(), FakeFloat(), FakeFloat());
    SwLog(w, std::string(what) + " -> " + VectorText(reinterpret_cast<uint32_t>(&v.x), 3));
    return v;
}
bool SwC8(void *w, int *a, int *b, int *c)
{
    const bool ok = NextFake() % 2 != 0;
    const int x = FakeInt(), y = FakeInt(), z = FakeInt();
    if (a)
        *a = x;
    if (b)
        *b = y;
    if (c)
        *c = z;
    SwLog(w, F("UnknownC8 -> %d %d %d %d", int(ok), x, y, z));
    return ok;
}
bool SwCanAim(void *w, const float *pos)
{
    const bool ok = NextFake() % 2 != 0;
    SwLog(w, "CanAim(" + VectorText(reinterpret_cast<uint32_t>(pos), 3) + F(") -> %d", int(ok)));
    return ok;
}
bool SwChunk(void *w, const char *what)
{
    const bool ok = NextFake() % 4 != 0;
    SwLog(w, F("%s -> %d", what, int(ok)));
    return ok;
}
bool SwFire(void *w, const S_vector4 *pos, const S_vector4 *dir, int barrel, int unused)
{
    const bool ok = NextFake() % 2 != 0;
    SwLog(w, "FireShot(" + VectorText(reinterpret_cast<uint32_t>(pos), 3) + ", " + VectorText(reinterpret_cast<uint32_t>(dir), 3) +
                 F(", %d, %d) -> %d", barrel, unused, int(ok)));
    return ok;
}
std::string Axes(const float *axes, const float *buttons)
{
    return "(" + (axes ? VectorText(reinterpret_cast<uint32_t>(axes), 4) : std::string("null")) + ", " +
           (buttons ? VectorText(reinterpret_cast<uint32_t>(buttons), 4) : std::string("null")) + ")";
}
}  // namespace H
C_SeatWeapon::C_SeatWeapon() { H::SwMade(this); }
C_SeatWeapon::~C_SeatWeapon() { H::SwDestroyed(this); }
bool C_SeatWeapon::Init(C_Actor *owner, I3D_frame *frame, I3D_frame *seatFrame, int seat)
{
    return H::SwInit(this, owner, frame, seatFrame, seat, &m_upLimit);
}
void C_SeatWeapon::Stop() { H::SwLog(this, "Stop"); }
void C_SeatWeapon::Restart() { H::SwLog(this, "Restart"); }
bool C_SeatWeapon::FireShot(const S_vector4 *pos, const S_vector4 *dir, int barrel, int unused)
{
    return H::SwFire(this, pos, dir, barrel, unused);
}
void C_SeatWeapon::PlayShot(int barrel) { H::SwLog(this, H::F("PlayShot(%d)", barrel)); }
void C_SeatWeapon::Reload(C_ItemContainer *store) { H::SwLog(this, "Reload(" + H::NameOf(reinterpret_cast<uint32_t>(store)) + ")"); }
void C_SeatWeapon::ShowReload(C_ItemContainer *store) { H::SwLog(this, "ShowReload(" + H::NameOf(reinterpret_cast<uint32_t>(store)) + ")"); }
void C_SeatWeapon::SetRounds(int rounds) { H::SwLog(this, H::F("SetRounds(%d)", rounds)); }
bool C_SeatWeapon::SaveGame(C_chunk &) { return H::SwChunk(this, "SaveGame"); }
bool C_SeatWeapon::LoadGame(C_chunk &) { return H::SwChunk(this, "LoadGame"); }
void C_SeatWeapon::SetGunner(C_Human *gunner) { H::SwLog(this, "SetGunner(" + H::NameOf(reinterpret_cast<uint32_t>(gunner)) + ")"); }
int C_SeatWeapon::GetRounds() { return H::SwRounds(this); }
C_ItemDef *C_SeatWeapon::GetItemDef() { return static_cast<C_ItemDef *>(H::SwItemDef(this)); }
int C_SeatWeapon::GetItemText() { return H::SwText(this); }
S_vector C_SeatWeapon::GetAim() { return H::SwVector(this, "GetAim"); }
S_vector C_SeatWeapon::GetOrigin() { return H::SwVector(this, "GetOrigin"); }
void C_SeatWeapon::GetLimits(float *up, float *down, float *left, float *right) const
{
    *up = m_upLimit;
    *down = m_downLimit;
    *left = m_leftLimit;
    *right = m_rightLimit;
}
bool C_SeatWeapon::CanAim(float *pos) { return H::SwCanAim(this, pos); }
void C_SeatWeapon::ApplyControls(float *axes, float *buttons) { H::SwLog(this, "ApplyControls" + H::Axes(axes, buttons)); }
void C_SeatWeapon::ShowView(bool on) { H::SwLog(this, H::F("ShowView(%d)", int(on))); }
bool C_SeatWeapon::UnknownC8(int *a, int *b, int *c) { return H::SwC8(this, a, b, c); }
void C_SeatWeapon::Update(int time) { H::SwLog(this, H::F("Update(%d)", time)); }
void C_SeatWeapon::Tick(int time) { H::SwLog(this, H::F("Tick(%d)", time)); }
uint32_t C_SeatWeapon::GetRefillTime() const { return m_refillTime; }
void C_SeatWeapon::SetRefillTime(uint32_t time) { m_refillTime = time; }
int C_SeatWeapon::GetRefillBelow() const { return m_refillBelow; }
void C_SeatWeapon::SetRefillBelow(int rounds) { m_refillBelow = rounds; }
void C_SeatWeapon::SetMessageSender(T_MessageSender sender, C_Actor *context)
{
    m_sender = sender;
    m_senderContext = context;
}

// ---- the unexpected ----
namespace H {
[[noreturn]] void Unexpected(const char *what)
{
    std::printf("cr_diff: unexpected %s in %s\n", what, g_current.c_str());
    std::fflush(stdout);
    ExitProcess(5);
}
}  // namespace H
// (Part 4: as the original inlines them, net_object.cpp's fields.)
C_NetPositionTrack &C_NetProperty::GetTrack() { return m_position; }
C_NetDirTrack &C_NetProperty::GetDirTrack() { return m_direction; }
uint32_t C_NetProperty::GetFlags() const { return m_flags; }
void C_NetObject::SetStateHandlers(NetStateHandler read, NetStateHandler write, void *context)
{
    m_readState = read;
    m_writeState = write;
    m_stateContext = context;
}
void C_NetObject::SetMessageFactory(NetMessageFactory factory, void *context)
{
    m_factory = factory;
    m_factoryContext = context;
}
void C_NetObject::SetSendMask(int mask) { m_sendMask = mask; }
void C_NetObject::SetLive(int value) { m_live = value; }
int C_NetObject::GetLive() const { return m_live; }
void C_NetObject::SetForwarding(bool value) { m_forward = value; }
int C_NetReplication::GetLocalId() const { return m_localId; }
void C_NetReplication::SetWriteEpoch(int value) { m_writeEpoch = value; }
void C_NetReplication::SetReadEpoch(int value) { m_readEpoch = value; }
// A position with the sender's quantisations: inline in the original's messages (GetSender(-1), then the quantised
// write or read with mask 7; the read through a 4-float temporary), its calls logged alike.
void C_NetMessage::WritePosition(const S_vector &pos)
{
    S_NetPlayer *sender = GetSender(-1);
    WriteQuantized(&pos.x, sender, 7);
}
void C_NetMessage::ReadPosition(S_vector &pos)
{
    S_NetPlayer *sender = GetSender(-1);
    float values[4] = {};
    ReadQuantized(values, sender, 7);
    pos = S_vector(values[0], values[1], values[2]);
}

// ---- the performance counter: milliseconds of each side's game time (cr_fakes.h) ----
namespace H {
int64_t g_perfMs[2];
}  // namespace H
BOOL WINAPI CrQueryPerformanceCounter(LARGE_INTEGER *count)
{
    count->QuadPart = H::g_perfMs[H::g_side];
    return TRUE;
}
BOOL WINAPI CrQueryPerformanceFrequency(LARGE_INTEGER *frequency)
{
    frequency->QuadPart = 1000;
    return TRUE;
}

// ---- the chunks' files (the port's C_chunk on both sides: the original's chunk code writes through its imports) ----
int RW_DATA_CALL dtaOpenWrite(const char *name, int) { return H::FileOpenWrite(name); }
int RW_DATA_CALL dtaSeek(int h, int offset, int origin) { return H::FileSeek(h, offset, origin); }
int RW_DATA_CALL dtaWrite(int h, const void *data, int size) { return H::FileWrite(h, data, size); }

// ---- the multiplayer settings (both sides' blocks; the original's pointer set to its own; the play mode is cmd_diff's) ----
alignas(16) static uint8_t g_mpSettingsBlock[2][0x400];
static S_MultiplayerSettings *g_mpSettingsPointer = reinterpret_cast<S_MultiplayerSettings *>(g_mpSettingsBlock[0]);
S_MultiplayerSettings *&g_mpSettings = g_mpSettingsPointer;
int g_localPlayerSlot;                                  // (the original's at 0x00982104)

namespace H {

#include "cr_fields.inc"

// ---- the original's cars ----
constexpr uint32_t O_CR_CTOR = 0x004d0b60, O_CR_DTOR = 0x004d0f20, O_CR_SET_FRAME = 0x004d10a0, O_CR_WRITE_PROPS = 0x004d1280,
                   O_CR_READ_PROPS = 0x004d55c0, O_CR_COPY = 0x004d1220, O_CR_START = 0x004d16a0, O_CR_STOP = 0x004d25c0,
                   O_CR_RESTART = 0x004dd0d0, O_CR_UPDATE = 0x004d3110, O_CR_TICK = 0x004d2790, O_CR_SET_INPUT = 0x004d9280,
                   O_CR_CONTROLS = 0x004d9050, O_CR_DRIVABLE = 0x004d5430, O_CR_ENV = 0x004dd090, O_CR_FOOTPRINT = 0x004dac00,
                   O_CR_DESTROYED = 0x004ddcf0, O_CR_MARKED = 0x004dab20, O_CR_SEAT_COUNT = 0x004d0e30, O_CR_HIT_POINTS = 0x004d0e20,
                   O_CR_ENGINE_NOISE = 0x004d2dc0;
// The seats (part 2).
constexpr uint32_t O_CR_IS_BLOCKED = 0x004d93c0, O_CR_SET_BLOCKED = 0x004d93e0, O_CR_SET_OCCUPANT = 0x004d9430,
                   O_CR_GET_OCCUPANT = 0x004d99d0, O_CR_FIND_SEAT = 0x004d9a00, O_CR_LEAVE_SEAT = 0x004d9a40,
                   O_CR_EXIT_SEAT = 0x004d9be0, O_CR_SEAT_CAMERA = 0x004d9e10, O_CR_SEAT_FLAGS = 0x004d9fc0,
                   O_CR_SEAT_TEXT = 0x004d9ff0, O_CR_HAS_SW = 0x004da020, O_CR_SW_ROUNDS = 0x004da040,
                   O_CR_SW_CONTROLS = 0x004da060, O_CR_SW_ORIGIN = 0x004da110, O_CR_SW_AIM = 0x004da150,
                   O_CR_SW_AC = 0x004da190, O_CR_SW_TEXT = 0x004da1b0, O_CR_SW_DEF = 0x004da1d0, O_CR_SW_LIMITS = 0x004da1f0,
                   O_CR_SW_CAN_AIM = 0x004da240, O_CR_SW_C8 = 0x004da270, O_CR_FIRST_PERSON_ONLY = 0x004da2a0,
                   O_CR_PUT_OUTSIDE = 0x004da2f0, O_CR_SEAT_ENTRY = 0x004da420;
// The hits, the damage parts, the wreck and the charges (part 3).
constexpr uint32_t O_CR_HIT = 0x004dba10, O_CR_HIT_MATERIAL = 0x004dbed0, O_CR_MATERIAL_ID = 0x004dbee0, O_CR_WRECK = 0x004dbf00,
                   O_CR_PLACE_CHARGE = 0x004dead0, O_CR_UPDATE_CHARGE = 0x004dec10, O_CR_RAY_TEST = 0x004dec60,
                   O_CR_LOCAL_ABOARD = 0x004dea90, O_CR_ENEMY_ABOARD = 0x004dde20, O_CR_CAN_ENTER = 0x004ddd10,
                   O_CR_CREW_SIDE = 0x004ddee0, O_CR_TYRE_HIT = 0x004d3b70, O_CR_ON_COLLISION = 0x004d3ef0, O_CR_BLAST = 0x004dc580,
                   O_CP_WRECK_EFFECTS = 0x004e2000, O_CP_PART_EFFECT = 0x004e1f70, O_BLAST_ACTORS = 0x0089b4cc,
                   O_MATERIALS = 0x0097b9b4, O_ALIGNED_MALLOC = 0x007e53c2, O_CP_EXPLOSIVE_ALLOC = 0x004e0b79;
constexpr uint32_t CAR_PARTS = CO(0x24E0);
constexpr uint32_t O_G_CARS = 0x0089bd34, O_CAR_CREATOR = 0x0089bd44, O_CAR_CREATOR_VTABLE = 0x00810758, O_MP_SETTINGS = 0x008aea30, O_NET_GAME = 0x0097d070,
                   O_LOCAL_PLAYER_SLOT = 0x00982104;
constexpr uint32_t CAR_BYTES = 0x25C0, CAR_VEHICLE = 0x90;

uint8_t *g_car[2];
bool g_carReady[2];                                     // (SetFrame set the car up)
uint8_t *g_carScript[2];                                // (the case's script on the car's frame, or null)
std::set<uint32_t> g_putOutside[2];                     // (humans put outside since they last sat: their w are the original's stack words)
C_Car *Car() { return reinterpret_cast<C_Car *>(g_car[g_side]); }
// The car's field `off` (the original's) or the port's member.
#define CR_FIELD(off, member) (g_side ? static_cast<void *>(g_car[1] + CO(off)) : static_cast<void *>(&Car()->member))

std::string PoolVisuals();
uint32_t g_caseRole = GAME_ROLE_LOCAL;                  // (part 4b: the case's network role)
std::string NetState();
extern std::deque<uint8_t *> g_popQueue[2];
void QueueTestMessages(int n);
uint8_t *g_chargeModel[2];                              // (the case's charge model: C_ItemDef::GetModel's answer)
// (The world's humans' movement blocks are 0x1000 bytes: ShowDestroyed writes the crew's lighting in them.)
static_assert(sizeof(C_HumanMovement) <= 0x1000, "the test world's movement blocks");
extern std::vector<uint8_t *> g_storeItems[2];
std::string ItemText(const void *item);

// ---- the damage models (part 3): the shipped "DM<model>" listings (run_suites' dm4ds beside cars4ds) ----
std::vector<S_VhModel> g_dmModels;
std::vector<uint8_t *> g_dmFrames[2];                   // (the case's damage model's frames, the listing's order)
bool g_dmNoMatid;                                       // (the case's: every third zone without "matid")
// The listing of a damage model's file ("dm<file>", lower case, now and then under a directory), or null.
const S_VhModel *DmModel(const std::string &file)
{
    std::string stem = file.substr(2);
    const size_t slash = stem.find_last_of("\\/");
    if (slash != std::string::npos)
        stem = stem.substr(slash + 1);
    stem = "dm" + stem.substr(0, stem.find('.'));
    for (const S_VhModel &m : g_dmModels)
        if (Lower(m.file.substr(0, m.file.find('.'))) == stem)
            return &m;
    return nullptr;
}
// The listing's frames under the model the cache opens into (named "dm.<name>", their short names the listing's;
// visuals and dummies, their places, scales and user properties) and its list of model frames (+0x120, the count +0x128).
void BuildDmModel(uint8_t *model, const S_VhModel &m)
{
    std::vector<uint8_t *> &made = g_dmFrames[g_side];
    made.clear();
    for (const S_VhFrame &f : m.frames) {
        uint8_t *parent = f.parent > 0 && size_t(f.parent) <= made.size() ? made[size_t(f.parent - 1)] : model;
        uint8_t *x = LooseFrame(f.type == 1 ? FRAME_VISUAL : FRAME_DUMMY, "dm." + f.name);
        I3D_frame *fx = AsFrame(x);
        fx->m_nameOffset = 3;
        fx->m_ownerModel = AsFrame(model);
        LinkLast(fx, AsFrame(parent));
        std::string props = f.props;
        const size_t matid = props.find("matid");
        if (g_dmNoMatid && made.size() % 3 == 0 && Upper(f.name).compare(0, 6, "D_ZONE") == 0 && matid != std::string::npos)
            props[matid + 1] = 'X';
        if (!props.empty())
            fx->m_userProps = Text(props);
        SetLocal(x, f.local, f.scale);
        made.push_back(x);
    }
    uint8_t **list = reinterpret_cast<uint8_t **>(Block(4 * std::max<size_t>(made.size(), 1)));
    std::copy(made.begin(), made.end(), list);
    Mut<uint8_t **>(model, 0x120) = list;
    Mut<int>(model, 0x128) = int(made.size());
}
// The original's damage parts' explosive records (S_CarParts::Gather's _aligned_malloc, 0x004e0b79): its own allocation,
// all bytes 0xFF, so the effect handle it leaves unset is -1 as the port's Fix sets it (the rest Gather sets).
extern "C" void *__cdecl CrExplosiveAlloc(size_t size, size_t align)
{
    void *p = OriginalAt<void *(__cdecl *)(size_t, size_t)>(O_ALIGNED_MALLOC)(size, align);
    if (p)
        std::memset(p, 0xFF, size);
    return p;
}
// The materials (g_materials, both sides' the same bytes): 128 records, absorptions 20..180, and a record before the
// first (absorbing 0) for a zone without "matid" (-1: the original reads it, the port's Fix takes 0).
void SetUpMaterials()
{
    constexpr int COUNT = 128;
    static S_MaterialDef materials[COUNT + 1];
    std::memset(materials, 0, sizeof materials);
    for (int k = 0; k < COUNT; ++k) {
        materials[k + 1].absorption = uint32_t((k % 9 + 1) * 20);
        materials[k + 1].penetrationCost = uint32_t(k % 5 * 50);
    }
    g_materials = materials + 1;
    g_materialCount = COUNT;
    *OriginalAt<S_MaterialDef **>(O_MATERIALS) = materials + 1;
    *OriginalAt<uint32_t *>(O_MATERIALS + 4) = COUNT;
}
void __stdcall FakeSetPosRot(I3D_frame *f, const S_vector &pos, const S_quat &rot)
{
    g_log[g_side].push_back("I3D_frame::SetPosRot(" + NameOf(Ptr(f)) + ", " + VN(&pos, 3) + ", " + VN(&rot, 4) + ")");
    f->SetPosInline(pos);
    f->SetRot(rot);
}
// The car's place, and a place about it (n: within 3 m in x and z, -0.5..2.5 m in y, a tenth's steps) and a direction.
S_vector CarPlace()
{
    const I3D_frame *mf = AsFrame(g_modelFrame[g_side]);
    return S_vector(mf->m_worldMatrix.m[3][0], mf->m_worldMatrix.m[3][1], mf->m_worldMatrix.m[3][2]);
}
S_vector HitPlace(int n)
{
    const S_vector c = CarPlace();
    return S_vector(c.x + float(n % 61 - 30) * 0.1f, c.y + float(n / 61 % 31 - 5) * 0.1f, c.z + float(n / 1891 % 61 - 30) * 0.1f);
}
S_vector HitDir(int n)
{
    static const S_vector dirs[] = {S_vector(1, 0, 0),       S_vector(-1, 0, 0),     S_vector(0, 0, 1),
                                    S_vector(0, 0, -1),      S_vector(0, -1, 0),     S_vector(0.6f, -0.8f, 0),
                                    S_vector(0, 0.6f, 0.8f), S_vector(-0.48f, -0.6f, 0.64f)};
    return dirs[n % 8];
}

// ---- the compared state ----
// The calls made since the last time, taken off the log, sound requests' position w masked. (Not
// C_CheckpointNetwork::Get, a lookup: the original's
// MarkCheckpoints looks each point up twice more to move it into the body's space and drops the result; the port
// leaves that out. The points' flags are compared instead.)
std::vector<std::string> Calls()
{
    std::vector<std::string> out;
    for (const std::string &s : g_log[g_side]) {
        if (s.compare(0, 25, "C_CheckpointNetwork::Get(") == 0)
            continue;
        // (The original's SetSeatOccupant asks whether no one is the local player; see the answer.)
        if (s.compare(0, 28, "C_Human::IsLocalPlayer(null)") == 0)
            continue;
        // (Part 4: LoadGame's charge item definition. The original reads the items module's table (0x0098b138; its entry
        // null here), the port asks GetItemDef, answered null alike.)
        if (s.compare(0, 26, "C_ItemsModule::GetItemDef(") == 0 && s.find(", 66)") != std::string::npos)
            continue;
        // (C_ItemDef::GetModel loads the model at its first call and then answers it: the original's LoadGame asks twice,
        // the port once. The calls that take the model show it.)
        if (s.compare(0, 20, "C_ItemDef::GetModel(") == 0)
            continue;
        // (A sound request's position's w, +0x0C: the original's is a stack word, the port's 0.)
        if (s.compare(0, 20, "C_SoundModule::Play(") == 0) {
            const size_t open = s.find('{'), close = s.find('}', open);
            if (open != std::string::npos && close != std::string::npos) {
                const size_t last = s.rfind(' ', close);
                out.push_back(s.substr(0, last + 1) + "-" + s.substr(close));
                continue;
            }
        }
        out.push_back(s);
    }
    g_log[g_side].clear();
    return out;
}
std::string CStrText(uint32_t rep) { return rep ? std::string(reinterpret_cast<const char *>(rep + 8)) : std::string(); }
std::vector<std::string> CarState()
{
    std::vector<std::string> out;
    const uint8_t *o = g_side ? g_car[1] : nullptr;
    const C_Car *p = g_side ? nullptr : Car();
    Fields_C_Actor(o, p, "actor", out);
    out.push_back("actor.m_name " + (g_side ? CStrText(At<uint32_t>(o, 0x80)) : std::string(p->m_name.c_str())));
    Fields_C_Car(o, p, "car", out);
    // The damage parts' zones (0x0C bytes each: the frame, the hit points, the material).
    {
        const uint8_t *v = o ? o + CAR_PARTS + 0x44 : nullptr;
        const size_t count = g_side ? OrigCount(v, 0xC) : p->m_parts.zones.size();
        out.push_back(F("car.m_parts.zones size %d", int(count)));
        for (size_t k = 0; k < count && k < 64; ++k) {
            const uint8_t *z = g_side ? reinterpret_cast<const uint8_t *>(At<uint32_t>(v, 4)) + 0xC * k : nullptr;
            const S_CarZone *pz = g_side ? nullptr : &p->m_parts.zones[k];
            out.push_back(F("car.m_parts.zones[%d] ", int(k)) + NameOf(g_side ? At<uint32_t>(z, 0) : Ptr(pz->frame)) +
                          F(" hp %d material %d", g_side ? At<int>(z, 4) : pz->hp, g_side ? At<int>(z, 8) : pz->material));
        }
    }
    // (Part 3.) The damage parts' explosive records (pointers to 0x14 bytes: the frame, the fuse, the effect's handle, the
    // effect, started).
    {
        const uint8_t *v = o ? o + CAR_PARTS + 0x24 : nullptr;
        const size_t count = g_side ? OrigCount(v, 4) : p->m_parts.explosives.size();
        std::string s = F("explosives %d:", int(count));
        for (size_t k = 0; k < count && k < 64; ++k) {
            const uint8_t *e = g_side ? reinterpret_cast<const uint8_t *>(reinterpret_cast<const uint32_t *>(At<uint32_t>(v, 4))[k])
                                      : reinterpret_cast<const uint8_t *>(p->m_parts.explosives[k]);
            s += " [" + NameOf(At<uint32_t>(e, 0)) + F(" %d %d %d %d]", At<int>(e, 4), At<int>(e, 8), At<int>(e, 12), At<int>(e, 16));
        }
        out.push_back(s);
    }
    out.push_back(PoolVisuals());
    out.push_back(NetState());
    {
        std::string st = "store";
        for (const uint8_t *x : g_storeItems[g_side])
            st += " " + ItemText(x);
        out.push_back(st);
    }
    // The marks (the original's: pointers to 4-byte records, the point's index +0, flagged +2).
    {
        const uint8_t *v = o ? o + CO(0x2598) : nullptr;
        const size_t count = g_side ? OrigCount(v, 4) : p->m_marks.size();
        std::string s = F("car.m_marks size %d:", int(count));
        for (size_t k = 0; k < count && k < 64; ++k) {
            if (g_side) {
                const uint32_t r = reinterpret_cast<const uint32_t *>(At<uint32_t>(v, 4))[k];
                s += F(" %d/%d", int(At<uint16_t>(reinterpret_cast<const void *>(r), 0)), int(At<uint8_t>(reinterpret_cast<const void *>(r), 2)));
            } else {
                s += F(" %d/%d", int(p->m_marks[k].checkpoint), int(p->m_marks[k].flagged));
            }
        }
        out.push_back(s);
    }
    // The walking network's points: their flags (+0x14) and +0x1A.
    {
        std::string s = "points";
        for (int i = 0; i < CHECKPOINT_NAME_COUNT; ++i)
            s += F(" %x/%d", int(At<uint16_t>(W().points[0], 0x24 * uint32_t(i) + 0x14)), int(At<uint8_t>(W().points[0], 0x24 * uint32_t(i) + 0x1A)));
        out.push_back(s);
    }
    // (HD2_CR_MESH: the damage parts' meshes' vertices, hashed per level.)
    if (std::getenv("HD2_CR_MESH")) {
        const uint8_t *v = g_vehicle[g_side];
        const size_t count = g_side ? OrigCount(v + VO(0x664), 60) : Vehicle()->m_parts.size();
        std::string s = "meshes";
        for (size_t k = 0; k < count && k < 64; ++k) {
            const uint32_t mesh = g_side ? At<uint32_t>(reinterpret_cast<const uint8_t *>(At<uint32_t>(v + VO(0x664), 4)) + 60 * k, 8)
                                         : Ptr(Vehicle()->m_parts[k].mesh);
            s += F(" %d:", int(k));
            if (!mesh)
                continue;
            for (int l = 0; l < 2 && l < At<int>(reinterpret_cast<void *>(mesh), 0x44); ++l) {
                const uint8_t *level = MeshLevel(reinterpret_cast<uint8_t *>(mesh), l);
                uint32_t h = 2166136261u;
                for (int x = 0; level && x < At<int>(level, 0x54) * 0x20; ++x)
                    h = (h ^ At<uint8_t>(At<uint8_t *>(level, 0x60), uint32_t(x))) * 16777619u;
                s += F("%08x/", h);
            }
        }
        out.push_back(s);
    }
    // The seats (the vehicle's +0xFA8, 0x40 bytes each, the count +0xFB0): flags, load, occupant, camera keeper, text.
    {
        const uint8_t *v = g_vehicle[g_side];
        const int seats = g_side ? At<int>(v, VO(0xFB0)) : int(p->m_vehicle.m_seats.size());
        std::string s = F("seats %d:", seats);
        for (int k = 0; k < seats && k < 16; ++k) {
            const uint8_t *so = g_side ? At<uint8_t *>(v, VO(0xFA8)) + 0x40 * k : nullptr;
            const S_VehicleSeat *sp = g_side ? nullptr : &p->m_vehicle.m_seats[size_t(k)];
            s += F(" [%x ", g_side ? At<uint32_t>(so, 0x24) : sp->flags) + Fl(g_side ? At<float>(so, 0x20) : sp->load) + " " +
                 NameOf(g_side ? At<uint32_t>(so, 0x30) : Ptr(sp->occupant)) + " " +
                 NameOf(g_side ? At<uint32_t>(so, 0x34) : Ptr(sp->camera)) + F(" %d]", g_side ? At<int>(so, 0x38) : sp->text);
        }
        out.push_back(s);
    }
    // The world's humans (the occupants): the actor's place and direction, its frame's parent and local place.
    for (int h : W().humans) {
        const uint8_t *a = W().actors[size_t(h)].bytes;
        const C_Actor *pa = reinterpret_cast<const C_Actor *>(a);
        const I3D_frame *f = g_side ? At<I3D_frame *>(a, 0x20) : pa->m_frame;
        const int n = g_putOutside[g_side].count(Ptr(a)) ? 3 : 4;
        out.push_back("human " + NameOf(Ptr(a)) + " " + VN(g_side ? a + 0x30 : reinterpret_cast<const uint8_t *>(&pa->m_position), n) +
                      " " + VN(g_side ? a + 0x40 : reinterpret_cast<const uint8_t *>(&pa->m_direction), n) + " in " +
                      (f ? NameOf(Ptr(f->m_parent)) + " at " + VN(&f->m_localMatrix.m[3][0], 3) : std::string("-")));
        // (Part 4: its lighting's level and shown level, the original's movement +0xDA8 / +0xDAC.)
        const uint8_t *movement = g_side ? At<uint8_t *>(a, 0xA0) : reinterpret_cast<const uint8_t *>(reinterpret_cast<const C_Human *>(a)->m_body.movement);
        if (movement)
            out.back() += " light " + (g_side ? VN(movement + 0xDA8, 2)
                                             : VN(&reinterpret_cast<const C_HumanMovement *>(movement)->m_visual.m_lighting.m_level, 2));
    }
    // The car frame's script (OnUse): its instruction pointer and running flag.
    if (uint8_t *sc = g_carScript[g_side])
        out.push_back(F("script ip %d running %d", g_side ? At<int>(sc, 0xD8) : reinterpret_cast<C_Script *>(sc)->m_ip,
                        int(g_side ? At<uint8_t>(sc, 0x104) : reinterpret_cast<C_Script *>(sc)->m_running)));
    // The random sequence (std::rand on both sides, the original's redirected): its next number, which shows at once
    // a side that drew more.
    out.push_back(F("rand %d", std::rand()));
    // The getters, after every operation: IsDrivable with each mask, the environment flags, the wreck, the engine's
    // noise, the marked checkpoints. (Once SetFrame set the vehicle up: the original reads its wheels unchecked.)
    if (g_carReady[g_side]) {
        uint8_t *b = g_car[g_side];
        C_Car *p2 = Car();
        std::string s = "getters drivable";
        for (uint32_t checks = 0; checks < 8; ++checks)
            s += F(" %d", int(g_side ? OriginalAt<bool(TC *)(void *, uint32_t)>(O_CR_DRIVABLE)(b, checks) : p2->IsDrivable(checks)));
        s += F(" env %x destroyed %d", g_side ? OriginalAt<uint32_t(TC *)(void *)>(O_CR_ENV)(b) : p2->GetEnvironmentFlags(),
               int(g_side ? OriginalAt<bool(TC *)(void *)>(O_CR_DESTROYED)(b) : p2->IsDestroyed()));
        float volume = -1.0f, range = -1.0f;
        if (g_side)
            OriginalAt<void(TC *)(void *, float *, float *)>(O_CR_ENGINE_NOISE)(b, &volume, &range);
        else
            p2->GetEngineNoise(&volume, &range);
        s += " noise " + Fl(volume) + " " + Fl(range) + " marked";
        for (int point = 0; point < CHECKPOINT_NAME_COUNT; ++point)
            if (g_side ? OriginalAt<bool(TC *)(void *, int)>(O_CR_MARKED)(b, point) : p2->IsCheckpointMarked(point))
                s += F(" %d", point);
        out.push_back(s);
    }
    // The list of cars.
    {
        std::string s = "cars";
        if (g_side) {
            const uint8_t *v = OriginalAt<uint8_t *>(O_G_CARS);
            const size_t count = OrigCount(v, 4);
            for (size_t k = 0; k < count && k < 16; ++k)
                s += " " + NameOf(reinterpret_cast<const uint32_t *>(At<uint32_t>(v, 4))[k]);
        } else {
            for (const C_Car *x : g_cars)
                s += " " + NameOf(Ptr(x));
        }
        out.push_back(s);
    }
    return out;
}

// ---- the case ----
enum { CR_UPDATE, CR_TICK, CR_START, CR_STOP, CR_RESTART, CR_INPUT, CR_CONTROLS, CR_DRIVER, CR_GETTERS, CR_WRITE_PROPS,
       CR_READ_PROPS, CR_RESTRICT, CR_VEHICLE, CR_COPY, CR_CREATOR, CR_CAMERA, CR_FUEL, CR_SEAT, CR_HIT, CR_CALLBACK, CR_EMITTER, CR_MESSAGE, CR_NET_STATE, CR_SAVE,
       CR_MARKS, CR_KINDS };
const char *const CR_KIND_NAMES[] = {"Update", "Tick", "StartMission", "StopMission", "RestartMission", "SetInput", "ApplyControls",
                                     "Driver", "Getters", "WriteProperties", "ReadProperties", "Restrict", "Vehicle",
                                     "CopyFrom", "Creator", "Camera", "Fuel", "Seat", "Hit", "Callback", "Emitters", "Message", "NetState", "Save",
                                     "Marks"};
// The vehicle's own operations run on the car's (vh_diff's).
const int VEHICLE_OPS[] = {OP_GEAR, OP_THROTTLE, OP_BRAKE, OP_STEER, OP_HANDBRAKE, OP_ENGINE, OP_FUEL, OP_IMPULSE, OP_FORCE,
                           OP_FIELDS, OP_DOOR, OP_LIGHTS, OP_APPLY_PARAMS};
struct S_CrOp {
    int kind = 0;
    int a = 0, b = 0, c = 0, d = 0;
    S_VhOp vh;
};
struct S_CrCase {
    S_VhCase vh;                                        // (the rig, the ground, the parameter block)
    bool readProps = false;                             // (the block read as the mission file's properties first)
    bool started = true;                                // (StartMission first)
    bool server = true;                                 // (its argument)
    bool allowVehicles = true;
    int fileDir = 0;                                    // (the model's file name: 0 bare, 1 under a directory, 2 none)
    bool wreckLoads = true;                             // (the wreck's model "C<file>" found)
    uint32_t groundEnv = 0;                             // (HUMAN_ENV_DEADLY / RESTRICTED on the ground's volumes)
    int driver = -1;                                    // (>= 0: a living human of the world the driver from the start)
    int camera = 0;                                     // (the camera placed at the start: PlaceCamera(camera, camera / 13))
    int script = -1;                                    // (>= 0: a script on the car's frame, its handlers from this)
    int blast = -1;                                     // (>= 0: the blast's actors, g_blastActors, from this)
    bool realPool = false;                              // (the emitter pool InitCarEffects' own, not vh_diff's)
    bool dmNoMatid = false;                             // (every third damage zone without "matid")
    uint32_t role = GAME_ROLE_LOCAL;                    // (part 4b: the single player, a server or a client)
    int localHuman = -1;                                // (>= 0: the local player's human, a world human)
    int gameType = 0;                                   // (the network game's type, the multiplayer settings')
    float actorOffset[3] = {};                          // (the actor's place off its model's)
    bool actorTurned = false;                           // (its direction another than the model's)
    int netId = 0;
    std::vector<S_CrOp> ops;
};
int g_crCases, g_crOpCounts[CR_KINDS];
int g_periodicLinks[2];
bool g_wreckLoads;                                      // (the case's: the wreck's model found)
std::string g_modelFile;                                // (the case's model file, lower case, without a directory)
const int FRAME_TIMES[] = {0, 10, 16, 33, 60, 83, 84, 85, 100, 250};   // (83: Update's most)
// (The marks' op, car_marks.cpp's part: drawn from a sequence of its own, so the cases' other draws stay as they were.)
uint32_t g_seed3 = 0x85EBCA6Bu;
int Ic(int lo, int hi)
{
    g_seed3 ^= g_seed3 << 13;
    g_seed3 ^= g_seed3 >> 17;
    g_seed3 ^= g_seed3 << 5;
    return lo + int(g_seed3 % uint32_t(hi - lo + 1));
}

S_CrCase RandomCrCase()
{
    S_CrCase c;
    c.vh = RandomVhCase();
    c.readProps = P(0.5);
    c.started = P(0.9);
    c.server = P(0.5);
    c.allowVehicles = P(0.8);
    c.netId = I(0, 60);
    c.fileDir = P(0.6) ? 0 : P(0.8) ? 1 : 2;
    c.wreckLoads = P(0.7);
    c.groundEnv = P(0.7) ? 0u : P(0.5) ? 0x2000u : P(0.5) ? 0x4000u : 0x6000u;
    c.driver = P(0.7) ? I(0, 1000) : -1;
    c.camera = I(0, 100000);
    if (P(0.3)) {
        c.actorOffset[0] = RF(-30, 30, 0.1f);
        c.actorOffset[1] = RF(-10, 10, 0.1f);
        c.actorOffset[2] = RF(-30, 30, 0.1f);
    }
    c.actorTurned = P(0.2);
    // (Not started at once: now and then lights set first, which the start's light setup changes.)
    if (!c.started && P(0.5)) {
        S_CrOp op;
        op.kind = CR_VEHICLE;
        op.vh.kind = OP_LIGHTS;
        op.vh.a = I(0, 100000);
        op.vh.b = I(0, 100000);
        op.vh.c = I(0, 100000);
        op.vh.d = I(0, 100000);
        c.ops.insert(c.ops.begin(), op);
        S_CrOp start;
        start.kind = CR_START;
        start.a = I(0, 1);
        c.ops.insert(c.ops.begin() + 1, start);
    }
    const int count = P(0.1) ? I(60, 150) : I(10, 50);
    for (int i = 0; i < count; ++i) {
        S_CrOp op;
        const int r = I(0, 149);
        op.kind = r < 30 ? CR_UPDATE : r < 45 ? CR_TICK : r < 48 ? CR_START : r < 50 ? CR_STOP : r < 52 ? CR_RESTART
                : r < 58 ? CR_INPUT : r < 64 ? CR_CONTROLS : r < 68 ? CR_DRIVER : r < 74 ? CR_GETTERS : r < 76 ? CR_WRITE_PROPS
                : r < 78 ? CR_READ_PROPS : r < 81 ? CR_RESTRICT : r < 83 ? CR_COPY : r < 84 ? CR_CREATOR : r < 88 ? CR_CAMERA
                : r < 90 ? CR_FUEL : r < 100 ? CR_SEAT : r < 112 ? CR_HIT
                : r < 120 ? CR_CALLBACK : r < 124 ? CR_EMITTER : r < 134 ? CR_MESSAGE : r < 137 ? CR_NET_STATE
                : r < 140 ? CR_SAVE : CR_VEHICLE;
        op.a = I(0, 100000);
        op.b = I(0, 100000);
        op.c = I(0, 100000);
        op.d = I(0, 100000);
        if (op.kind == CR_VEHICLE) {
            op.vh.kind = VEHICLE_OPS[I(0, int(sizeof VEHICLE_OPS / sizeof *VEHICLE_OPS) - 1)];
            op.vh.a = I(0, 100000);
            op.vh.b = I(0, 100000);
            op.vh.c = I(0, 100000);
            op.vh.d = I(0, 100000);
        }
        c.ops.push_back(op);
    }
    // (Part 2: often a crew at once, living humans in the seats; after the late start when there is one.)
    if (P(0.6)) {
        const size_t at = c.started ? 0 : std::min(c.ops.size(), size_t(2));
        for (int n = I(1, 4); n > 0; --n) {
            S_CrOp op;
            op.kind = CR_SEAT;
            op.a = 0;
            op.b = 4 * I(0, 1000) + 1;
            op.c = 3;
            op.d = I(0, 100000);
            c.ops.insert(c.ops.begin() + std::ptrdiff_t(at), op);
        }
    }
    c.script = P(0.3) ? I(0, 100000) : -1;
    c.blast = P(0.5) ? I(0, 100000) : -1;
    c.realPool = P(0.5);
    c.dmNoMatid = P(0.3);
    c.role = P(0.6) ? GAME_ROLE_LOCAL : P(0.5) ? GAME_ROLE_SERVER : GAME_ROLE_CLIENT;
    if (SERVER_BUILD)   // (the server's role never changes; its Update calls UpdateNetwork in every role, DS 0x004bfa03)
        c.role = GAME_ROLE_SERVER;
    // (A network game's car is started at once and not stopped before the case's end: its network update reads the
    // arrays of who left the seats, which its StartMission makes and its StopMission frees, unchecked. Its stops are
    // restarts.)
    if (c.role != GAME_ROLE_LOCAL) {
        c.started = true;
        for (S_CrOp &op : c.ops)
            if (op.kind == CR_STOP)
                op.kind = CR_RESTART;
        // (Part 4b: one to three ReadMessages of their own, the state op's sub-op 5: one op in 150 of the state ops,
        // a sixth of them ReadMessages, seldom met a seat with a weapon.)
        for (int n = I(1, 3); n > 0; --n) {
            S_CrOp op;
            op.kind = CR_NET_STATE;
            op.a = 2 * (6 * I(0, 1000) + 5) + I(0, 1);
            op.b = I(0, 100000);
            op.c = I(0, 100000);
            op.d = I(0, 100000);
            c.ops.insert(c.ops.begin() + std::ptrdiff_t(I(0, int(c.ops.size()))), op);
        }
    }
    c.localHuman = P(0.7) ? I(0, 1000) : -1;
    c.gameType = I(0, 3);
    // (The marks' op in half the cases, one to six: the marks and the points' counters set, the velocity made tiny.)
    if (Ic(0, 1) == 0) {
        for (int n = Ic(1, 6); n > 0; --n) {
            S_CrOp op;
            op.kind = CR_MARKS;
            op.a = Ic(0, 100000);
            op.b = Ic(0, 100000);
            op.c = Ic(0, 100000);
            op.d = Ic(0, 100000);
            c.ops.insert(c.ops.begin() + std::ptrdiff_t(Ic(0, int(c.ops.size()))), op);
        }
    }
    return c;
}

void AdvanceTime(int t)
{
    g_perfMs[g_side] += t;
    if (g_side)
        Mut<uint32_t>(g_origGame, 0x2C) += uint32_t(t);
    else
        reinterpret_cast<C_game *>(g_portGameBuf)->m_time += uint32_t(t);
}
// A living human of the world (health over 0: the original's +0xEC; the port's member), else any.
uint8_t *LivingHuman(int n)
{
    const auto &humans = W().humans;
    for (size_t k = 0; k < humans.size(); ++k) {
        uint8_t *a = W().actors[size_t(humans[(size_t(n) + k) % humans.size()])].bytes;
        const int health = g_side ? At<int>(a, 0xEC) : reinterpret_cast<C_Human *>(a)->m_stats[STAT_HEALTH];
        if (health > 0)
            return a;
    }
    return humans.empty() ? nullptr : W().actors[size_t(humans[size_t(n) % humans.size()])].bytes;
}
uint8_t *HumanActor(int n)
{
    const auto &humans = W().humans;
    return humans.empty() ? nullptr : W().actors[size_t(humans[size_t(n) % humans.size()])].bytes;
}
// The parameter block as the mission file keeps it (version, size, the packed blob), or a spoiled one.
std::string PropsBytes(const S_CrCase &c, int salt)
{
    std::vector<uint8_t> blob(VEHICLE_PARAMS_BLOB_SIZE, 0);
    if (c.vh.params >= 0)
        WriteVehicleParams(blob.data(), g_vhParams[size_t(c.vh.params)].params, false);
    std::vector<uint8_t> packed;
    PackVehicleBlob(blob.data(), VEHICLE_PARAMS_BLOB_SIZE, packed);
    int version = 3;
    if (salt % 10 == 0)
        version = 2;
    std::string s(reinterpret_cast<const char *>(&version), 4);
    const uint32_t size = uint32_t(packed.size());
    s.append(reinterpret_cast<const char *>(&size), 4);
    s.append(reinterpret_cast<const char *>(packed.data()), packed.size());
    // (Now and then cut short: the blob, or the size itself.)
    if (salt % 10 == 1)
        s.resize(s.size() - std::min(s.size() - 8, size_t(salt / 10 % 200)));
    else if (salt % 10 == 2)
        s.resize(4 + size_t(salt / 10 % 4));
    return s;
}
// The parameter block's name slots (16 bytes each: the glass textures, the sounds) with their tails after the name
// cleared: ReadProperties reads the block into a stack copy, whose name tails the reader leaves as they were (the
// original's: stack leftovers; the port zeroes its copy). Both sides' stored blocks (the vehicle's +0xFDC).
void TidyParamNames()
{
    uint8_t *params = g_side ? g_vehicle[1] + VO(0xFDC) : reinterpret_cast<uint8_t *>(&Vehicle()->m_params);
    static const uint32_t runs[][2] = {{0x780, 0x7A0}, {0x894, 0xB14}, {0xD20, 0xFB0}};
    for (const auto &run : runs)
        for (uint32_t slot = run[0]; slot < run[1]; slot += VEHICLE_SOUND_NAME) {
            char *name = reinterpret_cast<char *>(params + slot);
            const size_t n = strnlen(name, VEHICLE_SOUND_NAME);
            if (n < size_t(VEHICLE_SOUND_NAME))
                std::memset(name + n, 0, size_t(VEHICLE_SOUND_NAME) - n);
        }
}
// ReadProperties on a chunk of those bytes (its id 0xAE50, its size, the bytes).
std::string ReadProps(const S_CrCase &c, int salt, int index)
{
    const std::string payload = PropsBytes(c, salt);
    std::string bytes = "\x50\xAE";
    const uint32_t size = uint32_t(payload.size() + 6);
    bytes.append(reinterpret_cast<const char *>(&size), 4);
    bytes += payload;
    const std::string name = F("cr_props%d.bin", index);
    g_overrides[Lower(name)] = bytes;
    C_chunk chunk;
    chunk.Open(name.c_str(), false);
    uint16_t id;
    chunk.Descend(id);
    const bool r = g_side ? OriginalAt<bool(TC *)(void *, void *)>(0x004d55c0)(g_car[1], &chunk) : Car()->ReadProperties(chunk);
    chunk.Close();
    TidyParamNames();
    return F(" %s salt %d -> %d", c.vh.params >= 0 ? g_vhParams[size_t(c.vh.params)].file.c_str() : "-", salt % 10, int(r));
}

// The active camera (the scene's +0x15C) placed at a distance from the car about UpdateDetail's thresholds (the squares
// 400, 600, 900, 10000, 22500), in a direction by `b`; the car shown or not in the last frame (the scene's and the
// model's render stamps, +0x11C).
std::string PlaceCamera(int a, int b)
{
    static const float distances[] = {0.0f,  5.0f,  19.9f, 20.1f, 24.0f,  24.4f,  24.6f,  27.0f,  29.9f,  30.1f, 33.0f,
                                      40.0f, 99.9f, 100.1f, 110.0f, 130.0f, 149.9f, 150.1f, 160.0f, 170.0f, 190.0f, 400.0f};
    // (Every fourth: an offset whose square is a threshold exactly: 20, (10, 10, 20) = 600, 30, 100, 150.)
    static const float exact[][3] = {{20.0f, 0.0f, 0.0f}, {10.0f, 10.0f, 20.0f}, {30.0f, 0.0f, 0.0f}, {0.0f, 0.0f, 100.0f}, {0.0f, 150.0f, 0.0f}};
    uint8_t *scene = W().scene;
    uint8_t *camera = At<uint8_t *>(scene, 0x15C);
    if (!camera)
        return "Camera (none)";
    I3D_frame *model = AsFrame(g_modelFrame[g_side]);
    const S_vector at = model->GetMatrix()(3);
    const float d = distances[a % 22];
    const float angle = float(b % 628) * 0.01f;
    S_vector pos(at.x + d * std::cos(angle), at.y + float(b % 7) - 3.0f, at.z + d * std::sin(angle));
    if (b % 4 == 1) {
        const float *e = exact[a % 5];
        pos = S_vector(at.x + e[0], at.y + e[1], at.z + e[2]);
    }
    I3D_frame *c = AsFrame(camera);
    c->m_localMatrix.m[3][0] = c->m_worldMatrix.m[3][0] = pos.x;
    c->m_localMatrix.m[3][1] = c->m_worldMatrix.m[3][1] = pos.y;
    c->m_localMatrix.m[3][2] = c->m_worldMatrix.m[3][2] = pos.z;
    c->m_frameFlags |= 0x20;
    const int stamp = 100 + a % 50;
    Mut<int>(scene, 0x11C) = stamp;
    Mut<int>(g_modelFrame[g_side], 0x11C) = b % 3 == 0 ? stamp : stamp - 1;
    return "Camera " + V3(&pos.x) + F(" shown %d", int(b % 3 == 0));
}

using T_CrVoid = void(TC *)(void *);
using T_CrBool = void(TC *)(void *, int);
using T_CrInt = void(TC *)(void *, int);
using T_CrChunk = bool(TC *)(void *, void *);

// The original's StartMission; when it started the vehicle (+0x24A1 set now), the skid marks' "fresh" flags the
// vehicle's Start leaves unset cleared (the port's 0), as vh_diff does after its Start.
void OrigStartMission(uint8_t *b, bool server)
{
    const bool before = At<uint8_t>(b, CO(0x24A1)) != 0;
    OriginalAt<T_CrBool>(O_CR_START)(b, server);
    if (before || !At<uint8_t>(b, CO(0x24A1)))
        return;
    for (uint32_t w = At<uint32_t>(b + CAR_VEHICLE, VO(0xF60)); w; w = At<uint32_t>(reinterpret_cast<void *>(w), 0x278)) {
        uint8_t *wb = reinterpret_cast<uint8_t *>(w);
        for (uint32_t m = At<uint32_t>(wb, 0x208); m && m < At<uint32_t>(wb, 0x20C); m += 12)
            Mut<uint8_t>(reinterpret_cast<void *>(m), 9) = 0;
    }
}

// ---- the seats (part 2) ----
int SeatCount()
{
    return g_side ? At<int>(g_vehicle[1], VO(0xFB0)) : int(Car()->m_vehicle.m_seats.size());
}
// A seat's occupant read directly (null out of range).
uint8_t *SeatOccupantAt(int seat)
{
    if (seat < 0 || seat >= SeatCount())
        return nullptr;
    return g_side ? At<uint8_t *>(At<uint8_t *>(g_vehicle[1], VO(0xFA8)) + 0x40 * seat, 0x30)
                  : reinterpret_cast<uint8_t *>(Car()->m_vehicle.m_seats[size_t(seat)].occupant);
}
// A world human that can sit: its frame neither an ancestor of the car's model nor of the scene's primary sector
// (LeaveSeat links the occupant there): the world puts actors on any of its frames, the sector's included.
bool Seatable(uint8_t *a)
{
    const I3D_frame *f = g_side ? At<I3D_frame *>(a, 0x20) : reinterpret_cast<C_Actor *>(a)->m_frame;
    if (!f)
        return false;
    for (const I3D_frame *x = AsFrame(g_modelFrame[g_side]); x; x = x->m_parent)
        if (x == f)
            return false;
    for (const I3D_frame *x = AsFrame(At<uint8_t *>(W().scene, 0x1F8)); x; x = x->m_parent)
        if (x == f)
            return false;
    return true;
}
// The first seatable world human from `n` on (living ones only when asked), else null.
uint8_t *SeatHuman(int n, bool living)
{
    const auto &humans = W().humans;
    for (size_t k = 0; k < humans.size(); ++k) {
        uint8_t *a = W().actors[size_t(humans[(size_t(n) + k) % humans.size()])].bytes;
        const int health = g_side ? At<int>(a, 0xEC) : reinterpret_cast<C_Human *>(a)->m_stats[STAT_HEALTH];
        if (Seatable(a) && (!living || health > 0))
            return a;
    }
    return nullptr;
}
// The occupant of the first taken seat from `n` on, else null.
uint8_t *SomeOccupant(int n)
{
    const int seats = SeatCount();
    for (int k = 0; k < seats; ++k)
        if (uint8_t *h = SeatOccupantAt((n + k) % seats))
            return h;
    return nullptr;
}
// For leaving: mostly a taken seat (the first from op.d on), else `seat`.
int TakenSeatOr(const S_CrOp &op, int seat)
{
    const int seats = SeatCount();
    if (op.c % 3 != 0)
        for (int k = 0; k < seats; ++k)
            if (SeatOccupantAt((op.d + k) % seats))
                return (op.d + k) % seats;
    return seat;
}
std::string RunSeatOp(const S_CrOp &op)
{
    const bool o = g_side != 0;
    uint8_t *b = g_car[g_side];
    C_Car *p = Car();
    const int seats = SeatCount();
    // A seat for the checked functions (one before and two past the seats now and then), or one of the seats.
    // (The driver's seat more often: its own paths.)
    const int checked0 = op.b % 4 == 0 ? op.b / 4 % (seats + 3) - 1 : op.b % 8 == 3 || !seats ? 0 : op.b / 4 % seats;
    const int checked = checked0;
    const int seat = seats ? op.b % seats : -1;
    // Before a sit or an exit, now and then the car script's place set again (its OnUse jumps from where it is).
    const int sub = op.a % 16;
    std::string pre;
    if (sub <= 7 && sub != 4 && sub != 5 && g_carScript[g_side] && op.d % 2) {
        static const int ips[] = {-1, 3, 11, 13};
        const int ip = ips[op.d / 2 % 4];
        const bool running = op.d / 8 % 2 != 0;
        if (o) {
            Mut<int>(g_carScript[1], 0xD8) = ip;
            Mut<uint8_t>(g_carScript[1], 0x104) = running;
        } else {
            reinterpret_cast<C_Script *>(g_carScript[0])->m_ip = ip;
            reinterpret_cast<C_Script *>(g_carScript[0])->m_running = running;
        }
        pre = F("(script at %d running %d) ", ip, int(running));
    }
    switch (sub) {
    case 0:
    case 1:
    case 2:
    case 3: {
        // An occupant: none, any human, a living one, or one already sitting.
        uint8_t *h = nullptr;
        switch (op.c % 8) {
        case 0: break;
        case 1: h = SeatHuman(op.d, false); break;
        case 2: h = SomeOccupant(op.d) ? SomeOccupant(op.d) : SeatHuman(op.d, true); break;
        default: h = SeatHuman(op.d, true); break;
        }
        // (Now and then the vehicle's bytes +0x2299..+0x229C the sit clears set first, as a saved game leaves them.)
        if (op.d % 3 == 0) {
            pre += "(bytes 2299 set) ";
            for (uint32_t k = 0; k < 4; ++k)
                Mut<uint8_t>(g_vehicle[g_side], (o ? VO(0x2299) : uint32_t(offsetof(C_Vehicle, m_unknown2299))) + k) = uint8_t(1 + k);
        }
        if (o)
            OriginalAt<void(TC *)(void *, int, void *)>(O_CR_SET_OCCUPANT)(b, checked, h);
        else
            p->SetSeatOccupant(checked, reinterpret_cast<C_Actor *>(h));
        if (h && SeatOccupantAt(checked) == h)
            g_putOutside[g_side].erase(Ptr(h));
        return pre + F("SetSeatOccupant %d ", checked) + NameOf(Ptr(h));
    }
    case 4:
    case 5: {
        const int checked = TakenSeatOr(op, checked0);
        void *r = o ? OriginalAt<void *(TC *)(void *, int)>(O_CR_LEAVE_SEAT)(b, checked) : p->LeaveSeat(checked);
        return F("LeaveSeat %d -> ", checked) + NameOf(Ptr(r));
    }
    case 6:
    case 7: {
        const int checked = TakenSeatOr(op, checked0);
        uint8_t *h = SeatOccupantAt(checked);
        const bool r = o ? OriginalAt<bool(TC *)(void *, int)>(O_CR_EXIT_SEAT)(b, checked) : p->ExitSeat(checked);
        if (r)
            g_putOutside[g_side].insert(Ptr(h));
        return pre + F("ExitSeat %d -> %d", checked, int(r));
    }
    case 8: {
        const bool blocked = op.c % 2 != 0;
        // (Now and then blocked first, then the asked: an unblock that finds the flag.)
        if (op.c % 4 == 2) {
            if (o)
                OriginalAt<bool(TC *)(void *, int, bool)>(O_CR_SET_BLOCKED)(b, checked, true);
            else
                p->SetSeatBlocked(checked, true);
            pre = "(blocked first) ";
        }
        const bool r = o ? OriginalAt<bool(TC *)(void *, int, bool)>(O_CR_SET_BLOCKED)(b, checked, blocked)
                         : p->SetSeatBlocked(checked, blocked);
        std::string s = pre + F("SetSeatBlocked %d %d -> %d", checked, int(blocked), int(r));
        // (IsSeatBlocked: the original's reads any index; only the seats asked.)
        if (seat >= 0)
            s += F(" blocked(%d) %d", seat, int(o ? OriginalAt<bool(TC *)(void *, int)>(O_CR_IS_BLOCKED)(b, seat) : p->IsSeatBlocked(seat)));
        return s;
    }
    case 9: {
        uint8_t *h = op.c % 4 == 0 ? nullptr : op.c % 4 == 1 ? HumanActor(op.d) : SomeOccupant(op.d);
        const bool r = o ? OriginalAt<bool(TC *)(void *, void *)>(O_CR_PUT_OUTSIDE)(b, h) : p->PutOutside(reinterpret_cast<C_Actor *>(h));
        if (r)
            g_putOutside[g_side].insert(Ptr(h));
        return "PutOutside " + NameOf(Ptr(h)) + F(" -> %d", int(r));
    }
    case 10: {
        S_vector4 pos = {-7.0f, -7.0f, -7.0f, -7.0f}, dir = pos;
        const bool r = o ? OriginalAt<bool(TC *)(void *, int, S_vector4 *, S_vector4 *)>(O_CR_SEAT_ENTRY)(b, checked, &pos, &dir)
                         : p->GetSeatEntry(checked, &pos, &dir);
        // (The w of both: the original's are stack words.)
        return F("GetSeatEntry %d -> %d ", checked, int(r)) + V3(&pos.x) + " " + V3(&dir.x);
    }
    case 11:
    case 12: {
        uint8_t *h = op.c % 3 == 0 ? nullptr : op.c % 3 == 1 ? HumanActor(op.d) : SomeOccupant(op.d);
        const uint32_t occupant = o ? Ptr(OriginalAt<void *(TC *)(void *, int)>(O_CR_GET_OCCUPANT)(b, checked)) : Ptr(p->GetSeatOccupant(checked));
        const int found = o ? OriginalAt<int(TC *)(void *, void *)>(O_CR_FIND_SEAT)(b, h) : p->FindSeat(reinterpret_cast<C_Actor *>(h));
        const uint32_t flags = o ? OriginalAt<uint32_t(TC *)(void *, int)>(O_CR_SEAT_FLAGS)(b, checked) : p->GetSeatFlags(checked);
        const int text = o ? OriginalAt<int(TC *)(void *, int)>(O_CR_SEAT_TEXT)(b, checked) : p->GetSeatText(checked);
        const bool fpo = o ? OriginalAt<bool(TC *)(void *, int)>(O_CR_FIRST_PERSON_ONLY)(b, checked) : p->IsSeatFirstPersonOnly(checked);
        std::string s = F("SeatGetters %d occupant ", checked) + NameOf(occupant) + " find " + NameOf(Ptr(h)) +
                        F(" %d flags %x text %d first person only %d", found, flags, text, int(fpo));
        // The camera (not for an empty passenger seat without a weapon, shown: the original reads its occupant's frame).
        const bool weapon = checked >= 0 && checked < 10 &&
                            (o ? OriginalAt<bool(TC *)(void *, int)>(O_CR_HAS_SW)(b, checked) : p->HasSeatWeapon(checked));
        if (checked < 0 || checked >= seats || checked == 0 || weapon || (flags & SEAT_FLAG_HIDDEN) || occupant) {
            const uint32_t camera = o ? Ptr(OriginalAt<void *(TC *)(void *, int)>(O_CR_SEAT_CAMERA)(b, checked)) : Ptr(p->GetSeatCamera(checked));
            s += " camera " + NameOf(camera);
        }
        return s;
    }
    case 13:
    case 14: {
        const int w = op.b % 10;
        std::string s = F("SeatWeapon %d has %d rounds %d", w,
                          int(o ? OriginalAt<bool(TC *)(void *, int)>(O_CR_HAS_SW)(b, w) : p->HasSeatWeapon(w)),
                          o ? OriginalAt<int(TC *)(void *, int)>(O_CR_SW_ROUNDS)(b, w) : p->GetSeatWeaponRounds(w));
        S_vector aim(-7.0f, -7.0f, -7.0f), origin = aim;
        if (o) {
            OriginalAt<void *(TC *)(void *, S_vector *, int)>(O_CR_SW_AIM)(b, &aim, w);
            OriginalAt<void *(TC *)(void *, S_vector *, int)>(O_CR_SW_ORIGIN)(b, &origin, w);
        } else {
            aim = p->GetSeatWeaponAim(w);
            origin = p->GetSeatWeaponOrigin(w);
        }
        s += " aim " + V3(&aim) + " origin " + V3(&origin);
        s += " ac " + Fl(o ? OriginalAt<float(TC *)(void *, int)>(O_CR_SW_AC)(b, w) : p->UnknownAC(w));
        s += F(" text %d def ", o ? OriginalAt<int(TC *)(void *, int)>(O_CR_SW_TEXT)(b, w) : p->GetSeatWeaponText(w)) +
             NameOf(o ? Ptr(OriginalAt<void *(TC *)(void *, int)>(O_CR_SW_DEF)(b, w)) : Ptr(p->GetSeatWeaponDef(w)));
        float limits[4] = {-7.0f, -7.0f, -7.0f, -7.0f};
        if (o)
            OriginalAt<void(TC *)(void *, int, float *, float *, float *, float *)>(O_CR_SW_LIMITS)(b, w, &limits[0], &limits[1], &limits[2], &limits[3]);
        else
            p->GetSeatWeaponLimits(w, &limits[0], &limits[1], &limits[2], &limits[3]);
        s += " limits " + VN(limits, 4);
        float pos[3] = {float(op.c % 7) - 3.0f, float(op.c / 7 % 5), float(op.d % 9) - 4.0f};
        s += F(" can aim %d", int(o ? OriginalAt<bool(TC *)(void *, int, float *)>(O_CR_SW_CAN_AIM)(b, w, pos) : p->CanSeatWeaponAim(w, pos)));
        int x[3] = {-7, -7, -7};
        const bool c8 = o ? OriginalAt<bool(TC *)(void *, int, int *, int *, int *)>(O_CR_SW_C8)(b, w, &x[0], &x[1], &x[2])
                          : p->UnknownC8(w, &x[0], &x[1], &x[2]);
        return s + F(" c8 %d %d %d %d", int(c8), x[0], x[1], x[2]);
    }
    default: {
        const int w = op.b % 10;
        float axes[64] = {}, buttons[64] = {};
        axes[0] = float(op.c % 5) * 0.25f;
        axes[1] = float(op.d % 5) * 0.25f;
        buttons[0] = float(op.c / 5 % 2);
        if (o)
            OriginalAt<void(TC *)(void *, int, float *, float *)>(O_CR_SW_CONTROLS)(b, w, axes, buttons);
        else
            p->ApplySeatControls(w, axes, buttons);
        return F("ApplySeatControls %d", w);
    }
    }
}

// The hit operation (part 3), by op.a % 20: C_Car::Hit (0..5 and 19: bullets most, explosions, projectiles,
// script kills, thrown objects, melee; 1 .. 30000; at a place about the car along a direction; by no one, a world human,
// a living one or an occupant), the hit material, a frame's material id, the wreck (told or not), a charge placed
// (now and then without an item or a human), its fuse run down, the ray test, the crew's queries (12, 18), a tyre's hit, a
// contact (with a world human or the car itself), the blast, the wreck's effects and an explosive part's.
std::string RunHitOp(const S_CrOp &op)
{
    const bool o = g_side != 0;
    uint8_t *b = g_car[g_side];
    C_Car *p = Car();
    uint8_t *parts = o ? b + CAR_PARTS : reinterpret_cast<uint8_t *>(&p->m_parts);
    const S_vector pos = HitPlace(op.b), dir = HitDir(op.b / 7);
    uint8_t *attacker = op.d % 5 == 0   ? nullptr
                        : op.d % 5 == 3 ? LivingHuman(op.d / 5)
                        : op.d % 5 == 4 ? SomeOccupant(op.d / 5)
                                        : HumanActor(op.d / 5);
    const std::string at = " " + VN(&pos, 3) + " " + VN(&dir, 3) + " " + NameOf(Ptr(attacker));
    switch (op.a % 20) {
    case 6: {
        const int m = o ? OriginalAt<int(TC *)(void *, const S_vector *, const S_vector *)>(O_CR_HIT_MATERIAL)(b, &pos, &dir)
                        : p->GetHitMaterial(pos, dir);
        return F("GetHitMaterial -> %d", m) + at;
    }
    case 7: {
        const std::vector<uint8_t *> &dm = g_dmFrames[g_side], &model = g_modelFrames[g_side];
        const size_t n = size_t(op.c) % (dm.size() + model.size() + 1);
        uint8_t *frame = n < dm.size() ? dm[n] : n < dm.size() + model.size() ? model[n - dm.size()] : nullptr;
        const int m = o ? OriginalAt<int(TC *)(void *, void *)>(O_CR_MATERIAL_ID)(b, frame) : p->GetMaterialId(AsFrame(frame));
        return "GetMaterialId " + NameOf(Ptr(frame)) + F(" -> %d", m);
    }
    case 8: {
        const bool told = op.c % 2 != 0;
        // (Now and then the lights set first: the wreck's ShutDown clears them.)
        std::string lights;
        if (op.c / 2 % 3 == 0) {
            const uint32_t bits = uint32_t(op.d) * 2654435761u & 0x3FFFFFFFu;
            Mut<uint32_t>(g_vehicle[g_side], o ? VO(0x5B0) : uint32_t(offsetof(C_Vehicle, m_unknown5B0))) = bits;
            lights = F(" (lights %x)", bits);
        }
        if (o)
            OriginalAt<void(TC *)(void *, bool)>(O_CR_WRECK)(b, told);
        else
            p->Wreck(told);
        return F("Wreck %d", int(told)) + lights;
    }
    case 9: {
        // (An item of the test's: its definition +0x04, its id +0x10; the definition's model a visual of its own.)
        uint8_t *item = nullptr;
        if (op.c % 7) {
            item = Block(0x40);
            uint8_t *def = Block(0x40);
            Name(item, "charge item");
            Name(def, "charge def");
            Mut<uint8_t *>(item, 4) = def;
            Mut<int>(item, 0x10) = op.c % 1000;
        }
        uint8_t *human = op.d % 6 == 0 ? nullptr : attacker ? attacker : LivingHuman(op.d);
        const S_vector4 at4 = {pos.x, pos.y, pos.z, 0.0f}, normal = {dir.x, dir.y, dir.z, 0.0f};
        const bool r = o ? OriginalAt<bool(TC *)(void *, void *, void *, const S_vector4 *, const S_vector4 *)>(O_CR_PLACE_CHARGE)(
                               b, item, human, &at4, &normal)
                         : p->PlaceCharge(reinterpret_cast<C_Item *>(item), reinterpret_cast<C_Human *>(human), at4, normal);
        return "PlaceCharge " + NameOf(Ptr(item)) + " " + NameOf(Ptr(human)) + at + F(" -> %d", int(r));
    }
    case 10: {
        static const int times[] = {0, 1, 100, 5000, 14999, 15000, 20000};
        const int t = times[op.c % 7];
        if (o)
            OriginalAt<void(TC *)(void *, int)>(O_CR_UPDATE_CHARGE)(b, t);
        else
            p->UpdateCharge(t);
        return F("UpdateCharge %d", t);
    }
    case 11: {
        const S_vector4 from = {pos.x, pos.y, pos.z, 0.0f};
        S_vector4 hit = {}, normal = {};
        const bool r = o ? OriginalAt<bool(TC *)(void *, const S_vector4 *, const S_vector *, S_vector4 *, S_vector4 *)>(O_CR_RAY_TEST)(
                               b, &from, &dir, &hit, &normal)
                         : p->RayTest(from, dir, &hit, &normal);
        // (The w: the original leaves its stack's.)
        return F("RayTest -> %d", int(r)) + at + (r ? " " + VN(&hit, 3) + " " + VN(&normal, 3) : std::string());
    }
    case 12:
    case 18: {
        uint8_t *h = attacker ? attacker : HumanActor(op.d);
        const bool local = o ? OriginalAt<bool(TC *)(void *)>(O_CR_LOCAL_ABOARD)(b) : p->HasLocalPlayerAboard();
        const bool enemy = h && (o ? OriginalAt<bool(TC *)(void *, void *)>(O_CR_ENEMY_ABOARD)(b, h)
                                   : p->HasEnemyAboard(reinterpret_cast<C_Human *>(h)));
        const bool enter = o ? OriginalAt<bool(TC *)(void *)>(O_CR_CAN_ENTER)(b) : p->CanEnter();
        const int side = o ? OriginalAt<int(TC *)(void *)>(O_CR_CREW_SIDE)(b) : p->GetCrewSide();
        return F("Crew local %d enemy(", int(local)) + NameOf(Ptr(h)) + F(") %d enter %d side %d", int(enemy), int(enter), side);
    }
    case 13: {
        const uint8_t *v = g_vehicle[g_side];
        const int count = o ? At<int>(v, VO(0x7C0)) : Vehicle()->m_wheelCount;
        const uint32_t wheels = o ? At<uint32_t>(v, VO(0xF64)) : Ptr(Vehicle()->m_wheels);
        if (count < 1 || !wheels)
            return "IsTyreHit (no wheels)";
        const int w = op.c % count;
        // (Not a missing wheel: the original reads through it.)
        if (!reinterpret_cast<const uint32_t *>(wheels)[w])
            return F("IsTyreHit %d (missing)", w);
        const bool axle = op.c / count % 2 != 0;
        // (Half the time within 0.25 m of the wheel's place, +0x40.)
        S_vector nearby = pos;
        if (op.d % 2) {
            const uint8_t *wheel = reinterpret_cast<const uint8_t *>(reinterpret_cast<const uint32_t *>(wheels)[w]);
            nearby = S_vector(At<float>(wheel, 0x40) + float(op.d / 2 % 11 - 5) * 0.05f, At<float>(wheel, 0x44) + float(op.d / 22 % 11 - 5) * 0.05f,
                            At<float>(wheel, 0x48));
        }
        const S_vector &pos = nearby;
        // (The original's answer is 1 or 2, Hit tests its bit 0: 2 is false.)
        const bool r = o ? (OriginalAt<int(TC *)(void *, int, const S_vector *, bool)>(O_CR_TYRE_HIT)(b, w, &pos, axle) & 1) != 0
                         : p->IsTyreHit(w, pos, axle);
        return F("IsTyreHit %d %d ", w, int(axle)) + VN(&pos, 3) + F(" -> %d", int(r));
    }
    case 14: {
        uint8_t *other = op.c % 3 == 0 ? b : HumanActor(op.c / 3);
        if (!other)
            return "OnCollision (no one)";
        static const float pushes[] = {0.0f, 0.5f, 2.0f, 10.0f};
        const float k = pushes[op.d % 4];
        const S_vector4 at4 = {pos.x, pos.y, pos.z, 0.0f};
        const S_vector push(dir.x * k, dir.y * k, dir.z * k), normal = HitDir(op.d / 4);
        const int a3 = int(Ptr(&push)), a4 = int(Ptr(&normal)), a5 = op.d / 32 % 3;
        // (Now and then the vehicle's +0x550 mode set for the call; now and then as a client or a server.)
        int &mode = Mut<int>(g_vehicle[g_side], o ? 0x550u : uint32_t(offsetof(C_Vehicle, m_unknown550)));
        const int was = mode;
        if (op.b % 4 == 0)
            mode = 1;
        SetRole(SERVER_BUILD ? GAME_ROLE_SERVER : op.c / 3 % 4 == 1 ? GAME_ROLE_CLIENT : op.c / 3 % 4 == 2 ? GAME_ROLE_SERVER : GAME_ROLE_LOCAL);
        if (o)
            OriginalAt<void(TC *)(void *, void *, const void *, int, int, int, int)>(O_CR_ON_COLLISION)(b, other, &at4, a3, a4, a5, 0);
        else
            p->OnCollision(reinterpret_cast<C_Actor *>(other), reinterpret_cast<const S_vector *>(&at4), a3, a4, a5, 0);
        mode = was;
        SetRole(g_caseRole);
        return "OnCollision " + NameOf(Ptr(other)) + at + " " + VN(&push, 3) + " " + VN(&normal, 3) + F(" %d", a5);
    }
    case 15: {
        // (Half the time the vehicle's model place (+0x2C0) put within 0..6 m of the first blast human's body for the
        // call; the humans are far apart.)
        float *place = &Mut<float>(g_vehicle[g_side], o ? 0x2C0u : uint32_t(offsetof(C_Vehicle, m_modelMatrix) + 48));
        const float was[3] = {place[0], place[1], place[2]};
        std::string moved;
        const uint8_t *blast = o ? At<uint8_t *>(OriginalAt<uint8_t *>(O_BLAST_ACTORS), 4) : reinterpret_cast<const uint8_t *>(g_blastActors.data());
        const size_t count = o ? OrigCount(OriginalAt<uint8_t *>(O_BLAST_ACTORS), 4) : g_blastActors.size();
        for (size_t k = 0; k < count && op.c % 2; ++k) {
            const uint8_t *a = reinterpret_cast<const uint8_t *>(reinterpret_cast<const uint32_t *>(blast)[k]);
            if (!a || (o ? At<int>(a, 0x18) : int(reinterpret_cast<const C_Actor *>(a)->m_type)) != ACTOR_HUMAN)
                continue;
            I3D_frame *body = o ? At<I3D_frame *>(a, 0x260) : reinterpret_cast<const C_Human *>(a)->m_bodyFrame;
            if (!body)
                break;
            const S_vector at = body->GetWorldPos();
            place[0] = at.x + float(op.d % 25 - 12) * 0.5f;
            place[1] = at.y - 0.5f;
            place[2] = at.z + float(op.d / 25 % 5 - 2) * 0.25f;
            moved = " (at " + VN(place, 3) + ")";
            break;
        }
        if (o)
            OriginalAt<void(TC *)(void *)>(O_CR_BLAST)(b);
        else
            p->BlastAround();
        std::memcpy(place, was, sizeof was);
        return "BlastAround" + moved;
    }
    case 16:
        if (o)
            OriginalAt<void(__fastcall *)(void *)>(O_CP_WRECK_EFFECTS)(parts);
        else
            p->m_parts.StartWreckEffects();
        return "StartWreckEffects";
    case 17: {
        const int count = int(o ? OrigCount(parts + 0x24, 4) : p->m_parts.explosives.size());
        // (Not past the list: the original indexes by the number, the port's Fix ignores it.)
        if (!count)
            return "StartPartEffect (no explosive parts)";
        const int part = op.c % count;
        if (o)
            OriginalAt<void(TC *)(void *, int)>(O_CP_PART_EFFECT)(parts, part);
        else
            p->m_parts.StartPartEffect(part);
        return F("StartPartEffect %d", part);
    }
    default: {
        static const int types[] = {HIT_BULLET,       HIT_BULLET,    HIT_BULLET,       HIT_EXPLOSION, HIT_EXPLOSION,
                                    HIT_PROJECTILE,   HIT_SCRIPT_KILL, HIT_THROWN_OBJECT, HIT_MELEE};
        static const float amounts[] = {1.0f, 10.0f, 25.0f, 50.0f, 100.0f, 300.0f, 500.0f, 1000.0f, 5000.0f, 30000.0f};
        const int type = types[op.c % 9];
        const float amount = amounts[op.c / 9 % 10];
        if (o)
            OriginalAt<void(TC *)(void *, int, float, const S_vector *, const S_vector *, void *, int)>(O_CR_HIT)(b, type, amount, &pos, &dir,
                                                                                                              attacker, 0);
        else
            p->Hit(E_HitType(type), amount, pos, dir, reinterpret_cast<C_Actor *>(attacker), 0);
        return F("Hit %d ", type) + Fl(amount) + at;
    }
    }
}

// ---- the callbacks (part 3b) ----
// The car's vehicle callback `i` as SetFrame set it (each side's own, from its vehicle's table).
void *CarCallback(int i)
{
    return Mut<void *>(g_vehicle[g_side], g_side ? VO(0x680) + 4 * uint32_t(i) : uint32_t(offsetof(C_Vehicle, m_callbacks) + 4 * size_t(i)));
}
// A collision volume of the test's (0x60 bytes, the layouts alike): flags (the material the top byte), frame, type, actor.
uint8_t *TestVolume(uint32_t flags, I3D_frame *frame, uint32_t type, uint8_t *actor)
{
    S_CollisionVolume *v = reinterpret_cast<S_CollisionVolume *>(Block(sizeof(S_CollisionVolume)));
    Name(v, "test volume");
    v->flags = flags;
    v->frame = frame;
    v->type = type;
    v->actor = reinterpret_cast<C_Actor *>(actor);
    return reinterpret_cast<uint8_t *>(v);
}
// An actor of the test's of a type at a place (C_Actor's type and place, all a firmness test reads).
uint8_t *TestActor(int type, const S_vector &pos)
{
    uint8_t *a = Block(0x300);
    Name(a, F("test actor %d", type));
    const S_vector4 p4 = {pos.x, pos.y, pos.z, 0.0f};
    if (g_side) {
        Mut<int>(a, 0x18) = type;
        Mut<S_vector4>(a, 0x30) = p4;
    } else {
        reinterpret_cast<C_Actor *>(a)->m_type = E_ActorType(type);
        reinterpret_cast<C_Actor *>(a)->m_position = p4;
    }
    return a;
}
// A frame of the test's with frame data (its actor; physics object: n % 4 == 1 the test's, else the side's none; a version
// master n % 4 == 2), or without (n % 4 == 3).
I3D_frame *TestFrame(uint8_t *actor, int n)
{
    I3D_frame *f = AsFrame(LooseFrame(FRAME_VISUAL, "test frame"));
    if (n % 4 == 3)
        return f;
    S_FrameData *d = reinterpret_cast<S_FrameData *>(Block(0x20));
    d->actor = reinterpret_cast<C_Actor *>(actor);
    static int object;
    d->physicsObject = n % 4 == 1 ? reinterpret_cast<S_PhysicsHandle *>(&object)
                                  : g_side ? *OriginalAt<S_PhysicsHandle **>(0x00832cdc)
                                           : const_cast<S_PhysicsHandle *>(reinterpret_cast<const S_PhysicsHandle *>(g_noPhysicsObject));
    Name(&object, "physics object");
    if (n % 4 == 2) {
        uint8_t *master = Block(0x40);
        Name(master, "version master");
        d->versionMaster = reinterpret_cast<C_VersionMaster *>(master);
    }
    f->m_data = d;
    return f;
}
// The physics module (GetPhysicsModule): every slot one logger, as its Hit (a C++ object: g++ counts its destructor twice).
bool __attribute__((thiscall)) FakePhysicsHit(void *, void *object, int kind, const S_vector *dir, void *extra)
{
    g_log[g_side].push_back("C_PhysicsModule::Hit(" + NameOf(Ptr(object)) + F(", %d, ", kind) + (dir ? VN(dir, 3) : std::string("null")) +
                            ", " + (extra ? VN(extra, 3) : std::string("null")) + ")");
    return true;
}
void *g_physicsModule[2];

// The callback operation (part 3b), by op.a % 10: the car's vehicle callbacks called directly with the test's arguments:
// the impulse for another actor (the car itself, a world human, another world actor; the volume dynamic or not; its
// frame's data naming the actor), a human touched, another actor's contact response, an actor's firmness (the actor
// types), an impact (none, a human or the car; the volume a dynamic human's now and then), a damage part and a wheel
// thrown off (the push now and then none), a glass part broken, the body's ground and a wheel's (water, minefields, other
// materials; dynamic volumes: physics objects, destructibles, light objects, mines).
bool g_allLocalPlayers;   // (part 4b: IsLocalPlayer true for every human during a callback op)
std::string RunCallback(const S_CrOp &op, const std::string &set);
std::string RunCallbackOp(const S_CrOp &op)
{
    const bool o = g_side != 0;
    // (The car's speed, the vehicle's +0x8C8, set for the impulse, touch and firmness callbacks; the +0x550 mode for the body's
    // ground now and then; restored after.)
    float &speed = Mut<float>(g_vehicle[g_side], o ? VO(0x8C8) : uint32_t(offsetof(C_Vehicle, m_speed)));
    int &mode = Mut<int>(g_vehicle[g_side], o ? 0x550u : uint32_t(offsetof(C_Vehicle, m_unknown550)));
    const float speedWas = speed;
    const int modeWas = mode;
    static const float speeds[] = {0.0f, 1.9f, 2.0f, 3.9f, 4.0f, 4.1f, 10.0f};
    std::string set;
    if (op.a % 10 <= 1 || op.a % 10 == 3) {
        speed = speeds[op.b % 7];
        set = " (speed " + Fl(speed) + ")";
    }
    if (op.a % 10 == 8 && op.b % 3 == 0) {
        mode = 1;
        set = " (mode 1)";
    }
    // (Part 4: the impact callback now and then as a client or a server. Not the impulse's: its network side reads who
    // left the seats, arrays a network StartMission makes.)
    // (Never on the server: its role never changes.)
    if (op.a % 10 == 4 && op.d / 7 % 3 && !SERVER_BUILD) {
        SetRole(op.d / 7 % 3 == 1 ? GAME_ROLE_CLIENT : GAME_ROLE_SERVER);
        set += op.d / 7 % 3 == 1 ? " (client)" : " (server)";
    }
    // (Part 4b: in network games the actor impulse now and then as a client (a run-over's hit message); the impact
    // callback as a client with every human the local player (its driver's client: the hit message).)
    if (op.a % 10 == 0 && g_caseRole != GAME_ROLE_LOCAL && op.d / 7 % 3 == 1 && !SERVER_BUILD) {
        SetRole(GAME_ROLE_CLIENT);
        set += " (client)";
    }
    g_allLocalPlayers = op.a % 10 == 4 && op.d / 7 % 3 == 1 && op.d / 21 % 2 == 0;
    if (g_allLocalPlayers)
        set += " (local players)";
    const std::string r = RunCallback(op, set) + set;
    g_allLocalPlayers = false;
    SetRole(g_caseRole);
    speed = speedWas;
    mode = modeWas;
    return r;
}
std::string RunCallback(const S_CrOp &op, const std::string &set)
{
    const bool o = g_side != 0;
    uint8_t *b = g_car[g_side];
    void *context = b;
    const S_vector pos = HitPlace(op.b), dir = HitDir(op.b / 7);
    const S_vector4 point = {pos.x, pos.y, pos.z, 0.0f};
    static const float sizes[] = {0.0f, 0.5f, 3.0f, 20.0f, 300.0f, 5000.0f};
    const float k = sizes[op.c % 6] * (op.a % 10 == 4 ? 20.0f : 1.0f);
    const S_vector4 impulse = {dir.x * k, dir.y * k, dir.z * k, 0.0f};
    const S_vector normal = HitDir(op.c / 6);
    const auto &actors = W().actors;
    // (Another actor: the car itself, a world human, any world actor.)
    uint8_t *other = op.d % 3 == 0 ? b : op.d % 3 == 1 || actors.empty() ? HumanActor(op.d / 3) : actors[size_t(op.d / 3) % actors.size()].bytes;
    const uint8_t *v = g_vehicle[g_side];
    switch (op.a % 10) {
    case 0: {
        if (!other)
            return "ActorImpulse (no actor)";
        const bool dynamic = op.c / 36 % 4 != 0;
        uint8_t *hit = TestVolume(dynamic ? COLLISION_FLAG_DYNAMIC : 0u, TestFrame(other, op.c / 144 % 3 == 2 ? 3 : 0), 0,
                                  op.c / 432 % 2 ? HumanActor(op.d) : other);
        const float mass = float(op.b % 5) * 400.0f;
        reinterpret_cast<void(__fastcall *)(void *, void *, const S_vector4 *, const S_vector4 *, const S_vector *, float)>(CarCallback(
            VEHICLE_CALLBACK_ACTOR_IMPULSE))(context, hit, &point, &impulse, &normal, mass);
        return "ActorImpulse " + NameOf(Ptr(other)) + F(" %d ", int(dynamic)) + VN(&point, 3) + " " + VN(&impulse, 3) + " " + VN(&normal, 3) + " " + Fl(mass);
    }
    case 1: {
        uint8_t *actor = op.d % 5 == 4 ? nullptr : other;
        uint8_t *hit = TestVolume(COLLISION_FLAG_DYNAMIC, TestFrame(actor, 3), 0, actor);
        reinterpret_cast<void(__fastcall *)(void *, void *, const S_vector4 *, const S_vector4 *, const S_vector *)>(CarCallback(
            VEHICLE_CALLBACK_ACTOR_TOUCH))(context, hit, &point, &impulse, &normal);
        return "ActorTouch " + NameOf(Ptr(actor)) + " " + VN(&point, 3) + " " + VN(&impulse, 3) + " " + VN(&normal, 3);
    }
    case 2: {
        if (!other)
            return "ActorResponse (no actor)";
        uint8_t *hit = TestVolume(COLLISION_FLAG_DYNAMIC, TestFrame(other, 3), 0, other);
        // (What the callback leaves: the test's values.)
        S_vector4 arm = {7, 7, 7, 7}, velocity = {7, 7, 7, 7}, turn = {7, 7, 7, 7};
        float mass = 7.0f, scale = 7.0f;
        bool push = op.c % 2 != 0;
        const bool r = reinterpret_cast<bool(__fastcall *)(void *, void *, const S_vector4 *, const S_vector *, S_vector4 *, S_vector4 *, float *,
                                                           S_vector4 *, float *, bool *)>(CarCallback(VEHICLE_CALLBACK_ACTOR_RESPONSE))(
            g_vehicle[g_side], hit, &point, &normal, &arm, &velocity, &mass, &turn, &scale, &push);
        // (The w: a human's arm and velocity, the original's are a stack word, the port's 0; a car's turn, the vehicle's
        // GetContactResponse leaves the original's stack word, the port's 0.)
        return "ActorResponse " + NameOf(Ptr(other)) + " " + VN(&point, 3) + " " + VN(&normal, 3) + F(" -> %d ", int(r)) + VN(&arm, 3) + " " +
               VN(&velocity, 3) + " " + Fl(mass) + " " + VN(&turn, 3) + " " + Fl(scale) + F(" %d", int(push));
    }
    case 3: {
        static const int types[] = {ACTOR_HUMAN, ACTOR_HUMAN, ACTOR_MELEE_TRACKER, 0, 1, ACTOR_MINE, ACTOR_CAR, ACTOR_SPAWN_POINT, ACTOR_ITEM,
                                    ACTOR_DEBRIS, ACTOR_EXPLOSIVE_PLACE, ACTOR_FOWL_GENERATOR, ACTOR_FISH, ACTOR_NULL, ACTOR_MP_ZONE,
                                    ACTOR_DOOR, ACTOR_BARREL, ACTOR_STATIC_WEAPON, -1};
        const int type = types[op.c % 19];
        const S_vector carAt = CarPlace();
        // (A human about the car's height: 0.3 m up or down, a tenth's steps.)
        uint8_t *actor = type < 0 ? nullptr : TestActor(type, S_vector(pos.x, carAt.y + float(op.d % 9 - 4) * 0.1f, pos.z));
        uint8_t *hit = TestVolume(op.d / 9 % 4 ? COLLISION_FLAG_DYNAMIC : 0u, nullptr, 0, actor);
        bool deform = true;
        const bool r = reinterpret_cast<bool(__fastcall *)(void *, void *, bool *)>(CarCallback(VEHICLE_CALLBACK_ACTOR_FIRM))(context, hit, &deform);
        return F("ActorFirm %d %d -> %d %d", type, int(op.d / 9 % 4 != 0), int(r), int(deform));
    }
    case 4: {
        uint8_t *actor = op.d % 3 == 0 ? nullptr : op.d % 3 == 1 ? HumanActor(op.d / 3) : b;
        uint8_t *volume = op.c / 36 % 3 == 0 ? nullptr
                                              : TestVolume(op.c / 36 % 3 == 1 ? COLLISION_FLAG_DYNAMIC : 0u, nullptr, 0, HumanActor(op.d));
        const S_vector imp(impulse.x, impulse.y, impulse.z), largest(impulse.x * 0.5f, impulse.y * 0.5f, impulse.z * 0.5f), vel = normal;
        reinterpret_cast<void(__fastcall *)(void *, const S_vector *, const S_vector *, const S_vector4 *, float, const S_vector *, void *,
                                            void *, int)>(CarCallback(VEHICLE_CALLBACK_IMPACT))(context, &imp, &largest, &point, 0.45f, &vel,
                                                                                              actor, volume, 1);
        return "Impact " + VN(&imp, 3) + " " + VN(&point, 3) + " " + NameOf(Ptr(actor)) + " " + NameOf(Ptr(volume));
    }
    case 5: {
        const int count = int(o ? OrigCount(v + VO(0x664), 60) : Vehicle()->m_parts.size());
        if (!count)
            return "PartOff (no parts)";
        const int index = op.c % count;
        const S_vector vel(normal.x * 2.0f, normal.y * 2.0f, normal.z * 2.0f), push(impulse.x, impulse.y, impulse.z);
        const bool r = reinterpret_cast<bool(__fastcall *)(void *, int, const S_vector *, const S_vector *)>(CarCallback(
            VEHICLE_CALLBACK_PART_OFF))(context, index, &vel, op.d % 4 ? &push : nullptr);
        return F("PartOff %d ", index) + VN(&vel, 3) + " " + (op.d % 4 ? VN(&push, 3) : std::string("null")) + F(" -> %d", int(r));
    }
    case 6: {
        const int count = o ? At<int>(v, VO(0x7C0)) : Vehicle()->m_wheelCount;
        const uint32_t wheels = o ? At<uint32_t>(v, VO(0xF64)) : Ptr(Vehicle()->m_wheels);
        if (count < 1 || !wheels)
            return "WheelOff (no wheels)";
        const int index = op.c % count;
        if (!reinterpret_cast<const uint32_t *>(wheels)[index])
            return F("WheelOff %d (missing)", index);
        const S_vector vel(normal.x * 2.0f, normal.y * 2.0f, normal.z * 2.0f), push(impulse.x, impulse.y, impulse.z);
        const bool r = reinterpret_cast<bool(__fastcall *)(void *, int, const S_vector *, const S_vector *)>(CarCallback(
            VEHICLE_CALLBACK_WHEEL_OFF))(context, index, &vel, op.d % 4 ? &push : nullptr);
        return F("WheelOff %d ", index) + VN(&vel, 3) + " " + (op.d % 4 ? VN(&push, 3) : std::string("null")) + F(" -> %d", int(r));
    }
    case 7: {
        const int count = int(o ? OrigCount(v + VO(0x664), 60) : Vehicle()->m_parts.size());
        if (!count)
            return "GlassBroken (no parts)";
        const int index = op.c % count;
        reinterpret_cast<void(__fastcall *)(void *, int, const S_vector *, const char *)>(CarCallback(VEHICLE_CALLBACK_GLASS_BROKEN))(
            context, index, &normal, "glass");
        return F("GlassBroken %d", index);
    }
    case 8: {
        static const int materials[] = {0, 5, 0x1F, 0x20, 0x46, 0x44, 0x23};
        const int material = materials[op.c % 7];
        const bool dynamic = op.c / 7 % 3 != 0;
        uint8_t *actor = HumanActor(op.d);
        uint8_t *hit = TestVolume(uint32_t(material) << 24 | (dynamic ? COLLISION_FLAG_DYNAMIC : 0u), TestFrame(actor, op.d / 7),
                                  op.c / 21 % 2 ? COLLISION_TYPE_LIGHT_OBJECT : 0u, actor);
        S_vector hitPos = pos, n = normal;
        void *r = reinterpret_cast<void *(__fastcall *)(void *, void *, S_vector *, S_vector *)>(CarCallback(VEHICLE_CALLBACK_BODY_GROUND))(
            context, hit, &hitPos, &n);
        return F("BodyGround %x %d %d %d -> ", material, int(dynamic), op.d / 7 % 4, int(op.c / 21 % 2)) + (r == hit ? "the volume" : NameOf(Ptr(r)));
    }
    default: {
        const int count = o ? At<int>(v, VO(0x7C0)) : Vehicle()->m_wheelCount;
        const uint32_t wheels = o ? At<uint32_t>(v, VO(0xF64)) : Ptr(Vehicle()->m_wheels);
        if (count < 1 || !wheels)
            return "WheelGround (no wheels)";
        const int wheel = op.c % count;
        if (!reinterpret_cast<const uint32_t *>(wheels)[wheel])
            return F("WheelGround %d (missing)", wheel);
        static const int materials[] = {0, 5, 0x1F, 0x20, 0x46, 0x44, 0x45, 0x62, 0x44, 0x62};
        const int material = materials[op.d % 10];
        const bool mine = op.d / 10 % 3 == 0;
        uint8_t *actor = mine && !actors.empty() ? actors[size_t(op.d / 30) % actors.size()].bytes : nullptr;
        uint8_t *ground = TestVolume(uint32_t(material) << 24 | (op.d / 10 % 6 != 1 ? COLLISION_FLAG_DYNAMIC : 0u), nullptr,
                                     mine ? COLLISION_TYPE_MINE : 0u, actor);
        void *r = reinterpret_cast<void *(__fastcall *)(void *, void *, int)>(CarCallback(VEHICLE_CALLBACK_WHEEL_GROUND))(context, ground, wheel);
        return F("WheelGround %d %x %d ", wheel, material, int(mine)) + NameOf(Ptr(actor)) + " -> " + (r == ground ? "the volume" : NameOf(Ptr(r)));
    }
    }
}

// ---- the emitter pool (part 3b: game/car_effects.cpp) ----
constexpr uint32_t O_INIT_CAR_EFFECTS = 0x004d5a50, O_FREE_CAR_EMITTERS = 0x004ed0c0, O_UPDATE_CAR_EMITTERS = 0x004ed130,
                   O_SETUP_CAR_EMITTER = 0x004d5b10, O_REUSE_CAR_EMITTER = 0x004d62c0, O_CAR_EFFECTS = 0x0097b9ac;
bool g_realPool[2];                                     // (the case's pool is InitCarEffects' own: its Free may run)
bool g_texturesFail;                                    // (LoadTexture fails every texture)
int PoolCount() { return SERVER_BUILD ? 0 : g_side ? *OriginalAt<int *>(O_CAR_EMITTERS + 8) : int(g_carEmitters.size()); }
uint8_t *PoolEmitter(int i)
{
    uint8_t *base = g_side ? *OriginalAt<uint8_t **>(O_CAR_EMITTERS) : reinterpret_cast<uint8_t *>(g_carEmitters.data());
    return base + (g_side ? 0x30 : sizeof(S_CarEmitter)) * size_t(i);
}
// The effects' definitions (both sides' copies, after SetUpCarTables): textures shared by every seventh effect (so an
// emitter is reused for another effect), every thirteenth from 1 on not found ("FAIL"), alpha files' names of 0, 3, 4
// and 9 characters (from 4 on loaded); the texture rectangles of three kinds.
void SetUpCrEffects()
{
    S_CarEffectDef *copies[2] = {g_carEffects, *OriginalAt<S_CarEffectDef **>(O_CAR_EFFECTS)};
    for (S_CarEffectDef *defs : copies)
        for (uint32_t k = 1; k < g_carEffectCount; ++k) {
            S_CarEffectDef &d = defs[k];
            std::snprintf(d.texture, sizeof d.texture, k % 13 == 1 ? "fxFAIL%u.bmp" : "fx%u.bmp", k % 7);
            static const char *const alphas[] = {"", "fx%ua.bmp", "a.b", "a%u.b"};
            std::snprintf(d.alphaTexture, sizeof d.alphaTexture, alphas[k % 4], k % 7);
            for (int c = 0; c < 4; ++c)
                d.rect[c] = float((k / 7 % 3 + uint32_t(c)) % 4) * 0.25f;
        }
}
// The emitters' visuals: their texture's name (+0x1F0 its texture, +0x18 the name), the keys (+0x1FC), the particles (+0x220).
std::string PoolVisuals()
{
    std::string s = "emitter visuals";
    for (int i = 0; i < PoolCount() && i < 40; ++i) {
        const uint8_t *visual = At<uint8_t *>(PoolEmitter(i), 0x20);
        if (!visual) {
            s += " -";
            continue;
        }
        const uint8_t *texture = At<uint8_t *>(visual, 0x1F0);
        const char *name = texture ? At<const char *>(texture, 0x18) : nullptr;
        uint32_t h = 2166136261u;
        const uint8_t *keys = At<uint8_t *>(visual, 0x1F4);
        for (int x = 0; keys && x < 0x3C * At<int>(visual, 0x1FC); ++x)
            h = (h ^ keys[x]) * 16777619u;
        s += " " + NameOf(Ptr(visual)) + "/" + (texture ? (name ? name : "\"\"") : "none") + F("/%d/%08x/%d", At<int>(visual, 0x1FC), h, At<int>(visual, 0x220));
    }
    return s;
}
// The emitter operation (part 3b), by op.a % 6: the pool's update (0, 5), an emitter set up for an effect (effects past
// the definitions too), a slot reused for an effect, the pool made again (InitCarEffects) and freed and made again (only a pool
// InitCarEffects made: the original frees with its own allocator; else the update).
std::string RunEmitterOp(const S_CrOp &op)
{
    if (SERVER_BUILD)   // (the server has no car effects: car_effects.cpp's pool is the client's)
        return "Emitter (not on the server)";
    const bool o = g_side != 0;
    switch (op.a % 6) {
    case 1:
    case 2: {
        const int count = PoolCount();
        if (!count)
            return "Emitter (no emitters)";
        const int slot = op.b % count;
        const uint32_t effect = uint32_t(op.c % 80);
        if (op.a % 6 == 1) {
            uint8_t *e = PoolEmitter(slot);
            const bool r = o ? OriginalAt<bool(__fastcall *)(void *, uint32_t)>(O_SETUP_CAR_EMITTER)(e, effect)
                             : SetupCarEmitter(reinterpret_cast<S_CarEmitter *>(e), effect);
            return F("SetupCarEmitter %d %u -> %d", slot, effect, int(r));
        }
        const int r = o ? OriginalAt<int(__fastcall *)(int, uint32_t)>(O_REUSE_CAR_EMITTER)(slot, effect) : ReuseCarEmitter(slot, effect);
        return F("ReuseCarEmitter %d %u -> %d", slot, effect, r);
    }
    case 3:
        if (g_realPool[g_side]) {
            // (Now and then first with no definitions, or none of their textures loading; then made again at once: the
            // car's vehicle keeps its emitters' slots.)
            std::string first;
            if (op.c % 4 == 1 || op.c % 4 == 2) {
                uint32_t &count = o ? *OriginalAt<uint32_t *>(O_CAR_EFFECTS + 4) : g_carEffectCount;
                const uint32_t was = count;
                if (op.c % 4 == 1)
                    count = 0;
                else
                    g_texturesFail = true;
                const bool r = o ? OriginalAt<bool (*)()>(O_INIT_CAR_EFFECTS)() : InitCarEffects();
                count = was;
                g_texturesFail = false;
                first = F("InitCarEffects (%s) -> %d ", op.c % 4 == 1 ? "no definitions" : "no textures", int(r)) + EmitterState() + ", ";
            }
            const bool r = o ? OriginalAt<bool (*)()>(O_INIT_CAR_EFFECTS)() : InitCarEffects();
            return first + F("InitCarEffects -> %d", int(r));
        }
        break;
    case 4:
        if (g_realPool[g_side]) {
            // (Made again at once: the car's vehicle keeps its emitters' slots, which an empty pool leaves out of range;
            // the game frees the pool when no vehicle is left.)
            if (o)
                OriginalAt<void (*)()>(O_FREE_CAR_EMITTERS)();
            else
                FreeCarEffectEmitters();
            const std::string freed = "FreeCarEffectEmitters " + EmitterState();
            const bool r = o ? OriginalAt<bool (*)()>(O_INIT_CAR_EFFECTS)() : InitCarEffects();
            return freed + F(", InitCarEffects -> %d", int(r));
        }
        break;
    default:
        break;
    }
    const int t = FRAME_TIMES[op.b % 10];
    if (o)
        OriginalAt<void(__fastcall *)(int)>(O_UPDATE_CAR_EMITTERS)(t);
    else
        UpdateCarEffectEmitters(t);
    return F("UpdateCarEffectEmitters %d", t);
}

// ---- the network messages (part 4) ----
// A message's bits (the bitstream's ReadBits, ReadQuantized, ReadDirection3D while an operation feeds one): the kind
// first (the first 4-bit read), then values by their widths from a sequence of the operation's: bits, small and
// large indices, 0xFFFF (the store's end) one time in three, floats from a table.
bool g_msgActive;
uint32_t g_msgState;
int g_msgKind = -1;
int g_msgWheelBits = -1, g_msgWheels;                  // (CarNetReadState: its wheel indices' width, the count)
int g_msgWheelEnds;                                     // (its wheel lists ended so far; after both, the gear)
bool g_msgGearNext;
std::vector<int> g_msgIndices;                          // (the read after the kind: one of these, when any)
bool g_msgIndexNext;
uint32_t MsgNext()
{
    g_msgState = g_msgState * 1664525u + 1013904223u;
    return g_msgState >> 8;
}
float MsgFloat()
{
    static const float values[] = {0.0f, 1.0f, -2.5f, 10.0f, 0.5f, -0.25f, 300.0f, 3.0f, -40.0f, 0.001f};
    return values[MsgNext() % 10];
}
uint32_t MsgBits(int n)
{
    if (n == 4 && g_msgKind >= 0) {
        const int kind = g_msgKind;
        g_msgKind = -1;
        g_msgIndexNext = true;
        return uint32_t(kind);
    }
    const uint32_t g = MsgNext();
    // (The message's part, wheel or explosive: one the car has. The original indexes by any, the port's Fixes only by
    // the car's.)
    if (g_msgIndexNext) {
        g_msgIndexNext = false;
        if (!g_msgIndices.empty())
            return uint32_t(g_msgIndices[g % g_msgIndices.size()]);
    }
    // (A wheel's index: 0..the count, which ends the list. The original indexes by any, the port's Fix only by those
    // of its wheels.)
    if (n == g_msgWheelBits) {
        const uint32_t i = g % uint32_t(g_msgWheels + 1);
        if (i == uint32_t(g_msgWheels) && ++g_msgWheelEnds == 2) {
            g_msgWheelBits = -1;
            g_msgGearNext = true;
        }
        return i;
    }
    // (The gear + 1 after them: reverse to the second, as every car has.)
    if (g_msgGearNext && n == 4) {
        g_msgGearNext = false;
        return g % 4;
    }
    switch (n) {
    case 1:
        return g & 1u;
    case 4:
        return g % 8;
    case 8:
        return g % 3 == 0 ? g / 3 % 256 : g / 3 % 8;
    case 10:
        return g % 4 == 0 ? 0u : g % 4 == 1 ? g / 4 % 1024 : g / 4 % 16;
    case 16:
        return g % 3 == 0 ? 0xFFFFu : g % 3 == 1 ? g / 3 % 64 : g / 3 % 65536;
    case 32: {
        const float f = MsgFloat();
        uint32_t bits;
        std::memcpy(&bits, &f, 4);
        return bits;
    }
    default:
        return n >= 32 ? g : g & ((1u << n) - 1u);
    }
}

// ---- the car's item store (part 4: C_Actor::Init is the test's, and made none): a store of the test's on each side,
// its AddItem, GetUsedSlotCount and GetSlots (one slot of every item; the original's C_ItemStore keeps an array of
// pointers to its slots, MSVC 6 vectors, the port's an array of vectors) ----
std::vector<uint8_t *> g_storeItems[2];
uint8_t *g_store[2];
std::string ItemText(const void *item)
{
    return item ? NameOf(Ptr(item)) + F(" %d/%d", At<int>(item, 0x10), At<int>(item, 0x0C)) : std::string("null");
}
#define STORE_TC __attribute__((thiscall))
void STORE_TC StoreUnexpected(void *) { Unexpected("a slot of the car's item store"); }
int STORE_TC StoreAddItem(void *, void *item, void **replaced, int index)
{
    g_log[g_side].push_back("store AddItem(" + ItemText(item) + F(", %d, %d)", int(replaced != nullptr), index));
    g_storeItems[g_side].push_back(static_cast<uint8_t *>(item));
    return 0;
}
int STORE_TC StoreUsedSlots(void *) { return g_storeItems[g_side].empty() ? 0 : 1; }
int STORE_TC StoreCountItems(void *, int typeId)
{
    int n = 0;
    for (const uint8_t *x : g_storeItems[g_side])
        n += At<int>(x, 0x0C) == typeId;
    g_log[g_side].push_back(F("store CountItems(%d) -> %d", typeId, n));
    return n;
}
// (Part 4b: the seat weapons' item definition's GetAmmoItemId, a network StartMission's: 77.)
int STORE_TC DefAmmoItemId(void *) { return 77; }
void *STORE_TC StoreSlots(void *)
{
    static std::vector<C_Item *> portSlot;
    const std::vector<uint8_t *> &items = g_storeItems[g_side];
    if (!g_side) {
        portSlot.clear();
        for (uint8_t *x : items)
            portSlot.push_back(reinterpret_cast<C_Item *>(x));
        return &portSlot;
    }
    uint8_t *vector = Block(16);
    uint8_t *data = Block(4 * std::max<size_t>(items.size(), 1));
    std::memcpy(data, items.data(), 4 * items.size());
    Mut<uint8_t *>(vector, 4) = data;
    Mut<uint8_t *>(vector, 8) = data + 4 * items.size();
    Mut<uint8_t *>(vector, 12) = data + 4 * items.size();
    uint8_t **slots = reinterpret_cast<uint8_t **>(Block(4));
    slots[0] = vector;
    return slots;
}
// The store given to the car (C_Actor's containers, +0x74), empty.
void GiveStore()
{
    static void **vtables[2];
    if (!vtables[g_side]) {
        void **vt = new void *[64];
        for (int k = 0; k < 64; ++k)
            vt[k] = reinterpret_cast<void *>(&StoreUnexpected);
        const bool o = g_side != 0;
        vt[(o ? 0x2C : PortSlot(&C_ItemContainer::AddItem)) / 4] = reinterpret_cast<void *>(&StoreAddItem);
        vt[(o ? 0x28 : PortSlot(&C_ItemContainer::GetUsedSlotCount)) / 4] = reinterpret_cast<void *>(&StoreUsedSlots);
        vt[(o ? 0x3C : PortSlot(&C_ItemContainer::GetSlots)) / 4] = reinterpret_cast<void *>(&StoreSlots);
        vt[(o ? 0x24 : PortSlot(&C_ItemContainer::CountItems)) / 4] = reinterpret_cast<void *>(&StoreCountItems);
        vtables[g_side] = vt;
    }
    g_storeItems[g_side].clear();
    uint8_t *store = Block(0x40);
    *reinterpret_cast<void ***>(store) = vtables[g_side];
    Name(store, "car store");
    g_store[g_side] = store;
    uint8_t **containers = reinterpret_cast<uint8_t **>(Block(4));
    containers[0] = store;
    if (g_side)
        Mut<uint8_t **>(g_car[1], 0x74) = containers;
    else
        Car()->m_containers = reinterpret_cast<C_ItemContainer **>(containers);
}

// The message operation (part 4), the car's OnMessage (a server's or another client's messages) or Unknown20 (the
// server's side of a client's), as the single player, a server or a client, by op.a; the kind by op.b (12, 13: none);
// the message's values by op.c. (A restart as the local game only: RestartMission's network side needs the net object,
// the network part's.)
std::string RunMessageOp(const S_CrOp &op)
{
    static const uint32_t roles[] = {GAME_ROLE_LOCAL, GAME_ROLE_SERVER, GAME_ROLE_CLIENT};
    const int kind = op.b % 14;
    const uint32_t role = SERVER_BUILD ? GAME_ROLE_SERVER : kind == CAR_MSG_RESTART ? GAME_ROLE_LOCAL : roles[op.a % 3];
    const bool toServer = op.a / 3 % 2 != 0;
    SetRole(role);
    // (The indices the message may name: the damage parts for glass and parts, the wheels there for wheels and tyres,
    // the explosive parts for their effect; none for the rest.)
    g_msgIndices.clear();
    const uint8_t *v = g_vehicle[g_side];
    if (kind == CAR_MSG_GLASS || kind == CAR_MSG_PART) {
        const int parts = int(g_side ? OrigCount(v + VO(0x664), 60) : Vehicle()->m_parts.size());
        for (int k = 0; k < parts; ++k)
            g_msgIndices.push_back(k);
    } else if (kind == CAR_MSG_WHEEL || kind == CAR_MSG_TYRE) {
        const int count = g_side ? At<int>(v, VO(0x7C0)) : Vehicle()->m_wheelCount;
        const uint32_t wheels = g_side ? At<uint32_t>(v, VO(0xF64)) : Ptr(Vehicle()->m_wheels);
        for (int k = 0; k < count && wheels; ++k)
            if (reinterpret_cast<const uint32_t *>(wheels)[k])
                g_msgIndices.push_back(k);
    } else if (kind == CAR_MSG_HIT) {
        // (The human hurt: the crew (-1), or a world human by its net id.)
        g_msgIndices.push_back(0xFFFF);
        for (int h : W().humans) {
            const uint8_t *a = W().actors[size_t(h)].bytes;
            g_msgIndices.push_back(g_side ? At<int>(a, 0x10) : reinterpret_cast<const C_Actor *>(a)->m_netId);
        }
    } else if (kind == CAR_MSG_IMPULSE) {
        // (The pusher: the car itself (id 1000, GetActor's answer), or none. Only cars push: the original reads any actor
        // as one, the port's Fix passes the others over; the world's actors are not C_Cars.)
        g_msgIndices.push_back(1000);
        g_msgIndices.push_back(int(W().list.size()) + 3);
    } else if (kind == CAR_MSG_PART_EFFECT) {
        const int count = int(g_side ? OrigCount(g_car[1] + CAR_PARTS + 0x24, 4) : Car()->m_parts.explosives.size());
        for (int k = 0; k < count; ++k)
            g_msgIndices.push_back(k);
    }
    // (The wreck shown without its model: not sent. ShowWreck enumerates the missing model in the original, the port's
    // Fix does nothing.)
    const bool shown = Mut<uint8_t>(CR_FIELD(0x2548, m_wreckShown), 0) != 0;
    const bool wreckModel = Mut<uint8_t *>(CR_FIELD(0x24A4, m_wreckModel), 0) != nullptr;
    if (kind == CAR_MSG_DESTROYED && !toServer && !wreckModel && !shown) {
        SetRole(g_caseRole);
        return F("Message kind %d (no wreck model)", kind);
    }
    // (None to name: not sent, as no machine would.)
    if (g_msgIndices.empty() && (kind <= CAR_MSG_TYRE || kind == CAR_MSG_PART_EFFECT)) {
        SetRole(g_caseRole);
        return F("Message kind %d (nothing to name)", kind);
    }
    g_msgActive = true;
    g_msgState = uint32_t(op.c) * 2654435761u + 1u;
    g_msgKind = kind;
    g_msgIndexNext = false;
    uint8_t *stream = W().bitstream;
    if (g_side)
        OriginalAt<void(TC *)(void *, void *)>(toServer ? 0x004db760u : 0x004db360u)(g_car[1], stream);
    else if (toServer)
        Car()->Unknown20(reinterpret_cast<C_BitStream *>(stream));
    else
        Car()->OnMessage(reinterpret_cast<C_BitStream *>(stream));
    g_msgActive = false;
    g_msgKind = -1;
    g_msgIndexNext = false;
    SetRole(g_caseRole);
    return F("Message %s role %x kind %d values %d", toServer ? "Unknown20" : "OnMessage", role, kind, op.c);
}

// The state handlers' operation (part 4): the net object's write (the car's gears, steering and revs; its 300 ms timer)
// or read (a test net object for the call: live or not), a joining client's state written (WriteState: the place, the
// rotation, the store, the wreck, the wheels off, the fuel), the fuel sent (SendFuel); as a server or a client.
std::string RunNetStateOp(const S_CrOp &op)
{
    const bool o = g_side != 0;
    uint8_t *b = g_car[g_side];
    uint8_t *stream = W().bitstream;
    SetRole(op.a % 2 || SERVER_BUILD ? GAME_ROLE_SERVER : GAME_ROLE_CLIENT);
    std::string s;
    // (Part 4b: a joining client's ReadState and ReadMessages, with the car's net object (a network game's started car).
    // Not ReadState's wreck shown without the wreck's model: see RunMessageOp.)
    uint8_t *object = At<uint8_t *>(CR_FIELD(0x2360, m_netObject), 0);
    const bool wreckModel = Mut<uint8_t *>(CR_FIELD(0x24A4, m_wreckModel), 0) != nullptr;
    if (op.a / 2 % 6 == 4 && object && wreckModel) {
        g_msgActive = true;
        g_msgState = uint32_t(op.c) * 2654435761u + 11u;
        g_msgKind = -1;
        if (o)
            OriginalAt<void(TC *)(void *, void *)>(0x004de270)(b, stream);
        else
            Car()->ReadState(reinterpret_cast<C_BitStream *>(stream));
        g_msgActive = false;
        SetRole(g_caseRole);
        return F("ReadState values %d", op.c);
    }
    if (op.a / 2 % 6 == 5 && object) {
        QueueTestMessages(op.c);
        if (o)
            OriginalAt<void(TC *)(void *)>(0x004d2ec0)(b);
        else
            Car()->ReadMessages();
        const size_t left = g_popQueue[g_side].size();
        g_popQueue[g_side].clear();
        SetRole(g_caseRole);
        return F("ReadMessages %d left %d", op.c, int(left));
    }
    if (op.a / 2 % 6 == 2) {
        if (o)
            OriginalAt<void(TC *)(void *, void *)>(0x004ddf90)(b, stream);
        else
            Car()->WriteState(reinterpret_cast<C_BitStream *>(stream));
        s = "WriteState";
    } else if (op.a / 2 % 6 == 3) {
        if (o)
            OriginalAt<void(TC *)(void *)>(0x004db310)(b);
        else
            Car()->SendFuel();
        s = "SendFuel";
    } else if (op.a / 2 % 6 == 1) {
        if (o)
            OriginalAt<void(__fastcall *)(void *, void *)>(0x004d08c0)(b, stream);
        else
            CarNetWriteState(b, reinterpret_cast<C_BitStream *>(stream));
        s = "CarNetWriteState";
    } else {
        uint8_t *object = Block(std::max(sizeof(C_NetObject), size_t(0x80)));
        Name(object, "test net object");
        const int live = op.b % 3 == 0 ? 0 : 7;
        if (o)
            Mut<int>(object, 0x3C) = live;
        else
            reinterpret_cast<C_NetObject *>(object)->m_live = live;
        uint8_t *&net = Mut<uint8_t *>(CR_FIELD(0x2360, m_netObject), 0);
        uint8_t *was = net;
        net = object;
        g_msgActive = true;
        g_msgState = uint32_t(op.c) * 2654435761u + 7u;
        g_msgKind = -1;
        g_msgWheels = o ? At<int>(g_vehicle[1], VO(0x7C0)) : Vehicle()->m_wheelCount;
        g_msgWheelBits = g_msgWheels > 0 ? int(std::log(float(g_msgWheels)) / std::log(2.0f) + 1.0f) : -1;
        g_msgWheelEnds = 0;
        g_msgGearNext = g_msgWheels <= 0;
        if (o)
            OriginalAt<void(__fastcall *)(void *, void *)>(0x004d0610)(b, stream);
        else
            CarNetReadState(b, reinterpret_cast<C_BitStream *>(stream));
        g_msgActive = false;
        g_msgWheelBits = -1;
        g_msgGearNext = false;
        net = was;
        s = F("CarNetReadState live %d values %d", live, op.c);
    }
    SetRole(g_caseRole);
    return s;
}

// The saved game's operation (part 4): SaveGame into a chunk (its bytes compared), now and then with the wreck shown
// first (+0x2548); then now and then LoadGame of those bytes on the same side (whole, cut short, or with an unknown
// chunk first: both read its contents as the next chunks, and stop in it).
std::string RunSaveOp(const S_CrOp &op, int index)
{
    const bool o = g_side != 0;
    uint8_t *b = g_car[g_side];
    // (Not with a weapon seat whose weapon could not be set up: the original saves through null, the port's Fix passes
    // the seat over.)
    const uint8_t *v = g_vehicle[g_side];
    const int seats = o ? At<int>(v, VO(0xFB0)) : int(Car()->m_vehicle.m_seats.size());
    for (int k = 0; k < seats && k < 10; ++k) {
        const uint32_t flags = o ? At<uint32_t>(At<uint8_t *>(v, VO(0xFA8)) + 0x40 * k, 0x24) : Car()->m_vehicle.m_seats[size_t(k)].flags;
        const void *weapon = o ? At<void *>(b, CO(0x24B4) + 4 * uint32_t(k)) : Car()->m_seatWeapons[k];
        if ((flags & SEAT_FLAG_WEAPON) && !weapon)
            return F("SaveGame (seat %d's weapon not set up)", k);
    }
    std::string set;
    // (Not without the wreck's model: see RunMessageOp.)
    if (op.a % 4 == 0 && Mut<uint8_t *>(CR_FIELD(0x24A4, m_wreckModel), 0)) {
        Mut<uint8_t>(CR_FIELD(0x2548, m_wreckShown), 0) = 1;
        set = " (wreck shown)";
    }
    const std::string file = F("cr_save%d_%d.bin", index, g_side);
    C_chunk chunk;
    chunk.Open(file.c_str(), true);
    chunk.Begin(0xAE51);
    const bool r = o ? OriginalAt<T_CrChunk>(0x004dd350)(b, &chunk) : Car()->SaveGame(chunk);
    chunk.Ascend();
    chunk.Close();
    std::string bytes;
    FileText(file, bytes);
    // (HD2_CR_SAVES: each side's saved bytes to cr_save<op>_<side>.bin.)
    if (std::getenv("HD2_CR_SAVES")) {
        FILE *f = std::fopen(file.c_str(), "wb");
        std::fwrite(bytes.data(), 1, bytes.size(), f);
        std::fclose(f);
    }
    // (Hashed with NaNs' signs cleared, at any byte offset: x87 and the harness's SSE pick a NaN result's sign
    // differently, as the state lines' "nan" shows neither.)
    std::string hashed = bytes;
    for (size_t i = 3; i < hashed.size(); ++i)
        if ((uint8_t(hashed[i]) & 0x7F) == 0x7F && (uint8_t(hashed[i - 1]) & 0x80) &&
            ((uint8_t(hashed[i - 1]) & 0x7F) | uint8_t(hashed[i - 2]) | uint8_t(hashed[i - 3])))
            hashed[i] = char(uint8_t(hashed[i]) & 0x7F);
    uint32_t h = 2166136261u;
    for (char x : hashed)
        h = (h ^ uint8_t(x)) * 16777619u;
    std::string s = F("SaveGame -> %d size %d hash %08x", int(r), int(bytes.size()), h) + set;
    if (op.a / 4 % 3 == 0 || bytes.size() < 6)
        return s;
    // (The fields LoadGame reads set otherwise first, so it must read them back: the wreck's flags, the link, the last
    // attacker, the charge, the damage parts' fuse, wrecked flag, zones' hit points and explosive records. The wreck shown
    // cleared only with the wreck's model: see RunMessageOp.)
    if (op.a / 12 % 2 == 0) {
        uint8_t *c = b;
        Mut<uint8_t>(CR_FIELD(0x254A, m_wrecked), 0) ^= 1;
        if (Mut<uint8_t *>(CR_FIELD(0x24A4, m_wreckModel), 0))
            Mut<uint8_t>(CR_FIELD(0x2548, m_wreckShown), 0) = 0;
        Mut<int>(CR_FIELD(0x24B0, m_lastAttacker), 0) = -7;
        Mut<int>(CR_FIELD(0x2554, m_chargeOwner), 0) = 77;
        Mut<int>(CR_FIELD(0x2550, m_chargeTime), 0) = -1;
        float *chargePos = &Mut<float>(CR_FIELD(0x2560, m_chargePos), 0);
        for (int k = 0; k < 8; ++k)
            chargePos[k] = 9.0f;
        uint8_t *parts = o ? c + CAR_PARTS : reinterpret_cast<uint8_t *>(&Car()->m_parts);
        Mut<int>(parts, o ? 0x0Cu : uint32_t(offsetof(S_CarParts, fuse))) = 4321;
        Mut<uint8_t>(parts, o ? 0x64u : uint32_t(offsetof(S_CarParts, wrecked))) ^= 1;
        const size_t zones = o ? OrigCount(parts + 0x44, 0xC) : Car()->m_parts.zones.size();
        for (size_t k = 0; k < zones; ++k)
            Mut<int>(o ? At<uint8_t *>(parts + 0x44, 4) + 0xC * k : reinterpret_cast<uint8_t *>(&Car()->m_parts.zones[k]), 4) = 1;
        const size_t explosives = o ? OrigCount(parts + 0x24, 4) : Car()->m_parts.explosives.size();
        for (size_t k = 0; k < explosives; ++k) {
            uint8_t *e = o ? reinterpret_cast<uint8_t *>(reinterpret_cast<uint32_t *>(At<uint32_t>(parts + 0x24, 4))[k])
                           : reinterpret_cast<uint8_t *>(Car()->m_parts.explosives[k]);
            Mut<int>(e, 4) = 3;                          // (fuse, effect, started)
            Mut<int>(e, 8) = 2;
            Mut<int>(e, 16) = 5;
        }
        s += " (changed)";
    }
    // The load: the car's chunk's contents (after its id and size), whole, cut short, or after an unknown chunk.
    std::string body = bytes.substr(6);
    const int how = op.b % 3;
    if (how == 1) {
        // (Cut between its chunks: a chunk cut inside leaves the original's vehicle block as its allocation had it, the
        // port's Fix zeroes it.)
        std::vector<size_t> ends;
        for (size_t at = 0; at + 6 <= body.size();) {
            uint32_t size;
            std::memcpy(&size, &body[at + 2], 4);
            if (size < 6)
                break;
            at += size;
            ends.push_back(std::min(at, body.size()));
        }
        // (None at all now and then.)
        const size_t cut = op.c % 7 == 0 || ends.empty() ? 0 : ends[size_t(op.c) % ends.size()];
        body = body.substr(0, cut);
    }
    else if (how == 2)
        body = std::string("\x34\x12\x0C\x00\x00\x00\x77\x77\x06\x00\x00\x00", 12) + body;   // (an empty chunk inside)
    std::string load = "\x51\xAE";
    const uint32_t size = uint32_t(body.size() + 6);
    load.append(reinterpret_cast<const char *>(&size), 4);
    load += body;
    const std::string name = F("cr_load%d_%d.bin", index, g_side);
    g_overrides[Lower(name)] = load;
    C_chunk in;
    in.Open(name.c_str(), false);
    uint16_t id;
    in.Descend(id);
    const bool l = o ? OriginalAt<T_CrChunk>(0x004dd750)(b, &in) : Car()->LoadGame(in);
    in.Close();
    return s + F(", LoadGame (%s) -> %d", how == 0 ? "whole" : how == 1 ? "cut" : "unknown chunk first", int(l));
}

// ---- the network (part 4b): the replication, net objects and their properties, the test's on each side ----
// A net object (each side's layout: the port's std::vector is smaller than MSVC 6's) and its property 1 (0x580: its
// tracks at +0x30 and +0xC0, their values at the tracks' +0x20 current, +0x30 target, +0x50 rate, a direction's +0x90
// direction and +0x28 angle), with vtables of the test's: the quantisations and Update logged (an update moves the
// property's tracks as a replicated car's would move), the tracks' setters logged and kept, their getters answered.
static_assert(offsetof(C_NetProperty, m_position) == 0x30 && offsetof(C_NetProperty, m_direction) == 0xC0, "C_NetProperty");
static_assert(offsetof(C_NetTrack, m_current) == 0x20 && offsetof(C_NetTrack, m_target) == 0x30 && offsetof(C_NetTrack, m_rate) == 0x50,
              "C_NetTrack");
static_assert(offsetof(C_NetDirTrack, m_direction) == 0x90, "C_NetDirTrack");
#define NET_TC __attribute__((thiscall))
std::map<uint8_t *, uint8_t *> g_netProperty[2];        // (each net object's property 1)
int g_netUpdates[2];
uint8_t *g_netObjectMade[2];
std::string NetVector(const void *v) { return VN(v, 4); }
void NET_TC NetUnexpected(void *) { Unexpected("a slot of a net object of the test's"); }
void NET_TC NetSetReadQ(uint8_t *self, void *v, void *d, void *r)
{
    g_log[g_side].push_back("net SetReadQuantizations(" + NameOf(Ptr(self)) + ", " + NameOf(Ptr(v)) + ", " + NameOf(Ptr(d)) + ", " +
                            NameOf(Ptr(r)) + ")");
}
void NET_TC NetSetWriteQ(uint8_t *self, void *v, void *d, void *r)
{
    g_log[g_side].push_back("net SetWriteQuantizations(" + NameOf(Ptr(self)) + ", " + NameOf(Ptr(v)) + ", " + NameOf(Ptr(d)) + ", " +
                            NameOf(Ptr(r)) + ")");
}
void NET_TC NetObjectUpdate(uint8_t *self, float seconds)
{
    g_log[g_side].push_back("net Update(" + NameOf(Ptr(self)) + ", " + Fl(seconds) + ")");
    auto it = g_netProperty[g_side].find(self);
    if (it == g_netProperty[g_side].end())
        return;
    uint8_t *position = it->second + 0x30, *direction = it->second + 0xC0;
    const int k = ++g_netUpdates[g_side];
    const S_vector c = CarPlace();
    // (Every fifth update the direction's target is zero: not taken. One mostly up: y squared over x's and z's.)
    static const S_vector4 dirs[] = {{0, 0, 1, 0}, {0.6f, 0, 0.8f, 0}, {-1, 0, 0, 0}, {0, 0.8f, -0.6f, 0}};
    const S_vector4 at = {c.x + float(k % 7) * 0.3f, c.y + 0.1f, c.z - float(k % 5) * 0.2f, 0.0f};
    Mut<S_vector4>(position, 0x20) = at;
    Mut<S_vector4>(position, 0x30) = at;
    Mut<S_vector4>(position, 0x50) = {float(k % 3), 0.0f, 2.0f - float(k % 4), 0.0f};
    Mut<S_vector4>(direction, 0x90) = dirs[k % 4];
    Mut<S_vector4>(direction, 0x30) = k % 5 == 0 ? S_vector4{0, 0, 0, 0} : dirs[k % 4];
    Mut<float>(direction, 0x28) = 0.1f * float(k % 9);
}
void NET_TC TrackSetValue(uint8_t *self, const S_vector4 *v)
{
    // (The w: ReadState's is the original's stack word, the port's 0.)
    g_log[g_side].push_back("track SetValue(" + NameOf(Ptr(self)) + ", " + VN(v, 3) + ")");
    Mut<S_vector4>(self, 0x20) = *v;
    Mut<S_vector4>(self, 0x30) = *v;
}
void NET_TC TrackSetRate(uint8_t *self, const S_vector4 *v)
{
    // (The rate's w: the original's is its stack's, the port's 0.)
    g_log[g_side].push_back("track SetRate(" + NameOf(Ptr(self)) + ", " + VN(v, 3) + ")");
    Mut<S_vector4>(self, 0x50) = {v->x, v->y, v->z, 0.0f};
}
const void *NET_TC TrackGetCurrent(uint8_t *self) { return self + 0x20; }
const void *NET_TC TrackGetTarget(uint8_t *self) { return self + 0x30; }
const void *NET_TC TrackGetRate(uint8_t *self) { return self + 0x50; }
const void *NET_TC DirGetCurrent(uint8_t *self) { return self + 0x90; }
void NET_TC DirSetDirection(uint8_t *self, const S_vector4 *dir, float angle)
{
    g_log[g_side].push_back("track SetDirection(" + NameOf(Ptr(self)) + ", " + VN(dir, 3) + ", " + Fl(angle) + ")");
    Mut<S_vector4>(self, 0x90) = {dir->x, dir->y, dir->z, 0.0f};
    Mut<float>(self, 0x28) = angle;
}
float NET_TC DirGetAngle(uint8_t *self) { return At<float>(self, 0x28); }
// The vtables, each side's (the original's slots by offset, the port's from its classes).
void **NetVtable(int kind)
{
    static void **made[2][3];
    void **&vt = made[g_side][kind];
    if (vt)
        return vt;
    vt = new void *[64];
    for (int k = 0; k < 64; ++k)
        vt[k] = reinterpret_cast<void *>(&NetUnexpected);
    const bool o = g_side != 0;
    const auto set = [&](int origOffset, int portOffset, auto fn) { vt[(o ? origOffset : portOffset) / 4] = reinterpret_cast<void *>(fn); };
    if (kind == 0) {
        set(0x00, PortSlot(&C_NetObject::SetReadQuantizations), &NetSetReadQ);
        set(0x04, PortSlot(&C_NetObject::SetWriteQuantizations), &NetSetWriteQ);
        set(0x08, PortSlot(&C_NetObject::Update), &NetObjectUpdate);
        return vt;
    }
    set(0x1C, PortSlot(&C_NetTrack::SetValue), &TrackSetValue);
    set(0x24, PortSlot(static_cast<void (C_NetTrack::*)(const S_vector4 &)>(&C_NetTrack::SetRate)), &TrackSetRate);
    set(0x2C, PortSlot(&C_NetTrack::GetTarget), &TrackGetTarget);
    set(0x34, PortSlot(&C_NetTrack::GetRate), &TrackGetRate);
    if (kind == 1) {
        set(0x28, PortSlot(&C_NetTrack::GetCurrent), &TrackGetCurrent);
    } else {
        set(0x28, PortSlot(&C_NetDirTrack::GetCurrent), &DirGetCurrent);
        set(0x50, PortSlot(&C_NetDirTrack::SetDirection), &DirSetDirection);
        set(0x58, PortSlot(&C_NetDirTrack::GetAngle), &DirGetAngle);
    }
    return vt;
}
// The local player's net id (its human's, the case's; 0 without one).
int LocalHumanId(const S_CrCase &c)
{
    const uint8_t *h = c.localHuman >= 0 ? HumanActor(c.localHuman) : nullptr;
    return h ? (g_side ? At<int>(h, 0x10) : reinterpret_cast<const C_Actor *>(h)->m_netId) : 0;
}
uint8_t *g_localHuman[2];
// The replication (g_netReplication: its local id 5 and epochs) and the local human, the case's.
void SetUpNet(const S_CrCase &c)
{
    g_netProperty[g_side].clear();
    g_netUpdates[g_side] = 0;
    g_netObjectMade[g_side] = nullptr;
    g_localHuman[g_side] = c.localHuman >= 0 ? HumanActor(c.localHuman) : nullptr;
    uint8_t *r = Block(std::max(sizeof(C_NetReplication), size_t(0x100)));
    Name(r, "replication");
    if (g_side) {
        Mut<int>(r, 0xDC) = 5;
        *OriginalAt<uint8_t **>(0x0097d084) = r;
    } else {
        reinterpret_cast<C_NetReplication *>(r)->m_localId = 5;
        g_netReplication = reinterpret_cast<C_NetReplication *>(r);
    }
    // (The handlers and factory the car gives its net object, named alike.)
    Name(g_side ? OriginalAt<void *>(0x004d0610) : reinterpret_cast<void *>(&CarNetReadState), "car net read state");
    Name(g_side ? OriginalAt<void *>(0x004d08c0) : reinterpret_cast<void *>(&CarNetWriteState), "car net write state");
    Name(g_side ? OriginalAt<void *>(0x004c14b0) : reinterpret_cast<void *>(&MakeSeatWeaponMessage), "seat weapon message factory");
}
// The car's net object and replication: the object's send mask, live, forward, handlers, quantisations; its property's
// tracks; the replication's epochs.
std::string NetState()
{
    const bool o = g_side != 0;
    const uint8_t *r = o ? *OriginalAt<uint8_t **>(0x0097d084) : reinterpret_cast<const uint8_t *>(g_netReplication);
    std::string s = "net";
    if (r)
        s += o ? F(" epochs %d %d", At<int>(r, 0xC4), At<int>(r, 0xC8))
               : F(" epochs %d %d", reinterpret_cast<const C_NetReplication *>(r)->m_writeEpoch, reinterpret_cast<const C_NetReplication *>(r)->m_readEpoch);
    const uint8_t *object = At<uint8_t *>(CR_FIELD(0x2360, m_netObject), 0);
    if (!object)
        return s;
    if (o) {
        s += " object " + NameOf(Ptr(object)) + F(" mask %d live %d forward %d", At<int>(object, 0x38), At<int>(object, 0x3C), int(At<uint8_t>(object, 0x40)));
        for (uint32_t off : {0x54u, 0x58u, 0x5Cu, 0x60u, 0x64u})
            s += " " + NameOf(At<uint32_t>(object, off));
    } else {
        const C_NetObject *n = reinterpret_cast<const C_NetObject *>(object);
        s += " object " + NameOf(Ptr(object)) + F(" mask %d live %d forward %d", n->m_sendMask, n->m_live, int(n->m_forward));
        for (const void *x : std::initializer_list<const void *>{reinterpret_cast<const void *>(n->m_readState),
                                                                 reinterpret_cast<const void *>(n->m_writeState), n->m_stateContext,
                                                                 n->m_factoryContext, reinterpret_cast<const void *>(n->m_factory)})
            s += " " + NameOf(Ptr(x));
    }
    auto it = g_netProperty[g_side].find(const_cast<uint8_t *>(object));
    if (it != g_netProperty[g_side].end()) {
        const uint8_t *position = it->second + 0x30, *direction = it->second + 0xC0;
        s += " track " + VN(position + 0x20, 3) + " " + VN(position + 0x30, 3) + " " + VN(position + 0x50, 3) + " dir " + VN(direction + 0x90, 3) +
             " " + Fl(At<float>(direction, 0x28));
    }
    return s;
}

// ---- the seat weapons' messages (ReadMessages; part 4b): the test's, each side's own blocks (C_NetObjectMessage's
// fields: the type +0x1C, the sent mask +0x20, the references +0x24; the shot's dir +0x30, pos +0x40, seat +0x50, barrel
// +0x54; a reload's seat +0x30; rounds' rounds +0x30, seat +0x34; ammo's type +0x30, uid +0x34), their deletion logged
// (the original's scalar deleting destructor at +0x10 takes a flag, the port's deleting destructor none) ----
std::deque<uint8_t *> g_popQueue[2];
void NET_TC MessageDelete(uint8_t *self, int flag)
{
    g_log[g_side].push_back("message deleted(" + NameOf(Ptr(self)) + F(", %d)", flag));
}
void NET_TC MessageDeletePort(uint8_t *self) { g_log[g_side].push_back("message deleted(" + NameOf(Ptr(self)) + ", 1)"); }
void **MessageVtable()
{
    static void **made[2];
    void **&vt = made[g_side];
    if (vt)
        return vt;
    vt = new void *[32];
    for (int k = 0; k < 32; ++k)
        vt[k] = reinterpret_cast<void *>(&NetUnexpected);
    if (g_side) {
        vt[4] = reinterpret_cast<void *>(&MessageDelete);
    } else {
        vt[4] = reinterpret_cast<void *>(&MessageDeletePort);   // (g++: the complete and the deleting destructor)
        vt[5] = reinterpret_cast<void *>(&MessageDeletePort);
    }
    return vt;
}
// One to three messages of the kinds, their seats 0..the count (one past now and then), their values by `n`.
void QueueTestMessages(int n)
{
    g_popQueue[g_side].clear();
    const int seats = g_side ? At<int>(g_vehicle[1], VO(0xFB0)) : int(Car()->m_vehicle.m_seats.size());
    for (int k = 0; k < n % 3 + 1; ++k) {
        const int m = n / 3 + 11 * k;
        uint8_t *msg = Block(0x60);
        *reinterpret_cast<void ***>(msg) = MessageVtable();
        const int type = m % 4;
        Name(msg, F("message %d type %d", k, type));
        Mut<int>(msg, 0x1C) = type;
        int seat = m / 4 % (seats + 1);
        // (A shot, a reload or rounds name a seat with a weapon: the original uses the seat's weapon unchecked, the port's
        // Fixes pass the others over. None: an ammo message instead.)
        int type2 = type;
        if (type != 3) {
            int armed = -1;
            for (int t = 0; t < seats && t < 10 && armed < 0; ++t) {
                const int at = (seat + t) % std::min(seats, 10);
                if (g_side ? At<void *>(g_car[1], CO(0x24B4) + 4 * uint32_t(at)) : static_cast<void *>(Car()->m_seatWeapons[at]))
                    armed = at;
            }
            if (armed < 0)
                type2 = 3;
            else
                seat = armed;
        }
        Mut<int>(msg, 0x1C) = type2;
        if (type2 == 0) {
            Mut<S_vector4>(msg, 0x30) = {0.0f, 0.0f, 1.0f, 0.0f};
            Mut<S_vector4>(msg, 0x40) = {float(m % 5), 1.5f, -2.0f, 0.0f};
            Mut<int>(msg, 0x50) = seat;
            Mut<int>(msg, 0x54) = m / 7 % 3;
        } else if (type2 == 1) {
            Mut<int>(msg, 0x30) = seat;
        } else if (type2 == 2) {
            Mut<int>(msg, 0x30) = m / 9 % 40;
            Mut<int>(msg, 0x34) = seat;
        } else {
            Mut<int>(msg, 0x30) = 77;
            Mut<int>(msg, 0x34) = 900 + m % 50;
        }
        g_popQueue[g_side].push_back(msg);
    }
}

// The marks (car_marks.cpp): MarkCheckpoints, ClearMarks, MarkAhead and ClearAhead called directly. Before ClearMarks
// some marks unflagged and their points' +0x1A set (the original's records +2; no such mark in this exe otherwise);
// before the marks now and then the vehicle's velocity made tiny, zero or a unit vector and its speed set (MarkAhead's
// normalisation and its speed test).
std::string RunMarksOp(const S_CrOp &op)
{
    if (!g_carReady[g_side])
        return "Marks (no vehicle)";
    const bool o = g_side != 0;
    uint8_t *b = g_car[g_side];
    C_Car *p = Car();
    const int kind = op.a % 4;
    std::string s = F("Marks %d", kind);
    if (kind == 1) {
        static const uint8_t counters[] = {0x00, 0x20, 0xE0, 0x1F, 0x40, 0xFF, 0xC3};
        const size_t count = o ? OrigCount(b + CO(0x2598), 4) : p->m_marks.size();
        for (size_t k = 0; k < count; ++k) {
            if (!(op.b >> (k % 16) & 1))
                continue;
            uint8_t *record = o ? reinterpret_cast<uint8_t *>(reinterpret_cast<uint32_t *>(At<uint32_t>(b + CO(0x2598), 4))[k]) : nullptr;
            const int point = o ? int(At<uint16_t>(record, 0)) : int(p->m_marks[k].checkpoint);
            if (o)
                record[2] = 0;
            else
                p->m_marks[k].flagged = false;
            const uint8_t counter = counters[size_t(op.c + int(k)) % 7];
            Mut<uint8_t>(W().points[0], 0x24 * uint32_t(point) + 0x1A) = counter;
            s += F(" (%d unflagged, +0x1A %x)", point, counter);
        }
    }
    if ((kind == 0 || kind == 2) && op.d % 3 != 0) {
        static const float dirs[][3] = {{0, 0, 0},     {1e-5f, 0, 0}, {-1e-5f, 0, 0}, {0, 0, 1e-5f}, {0, 0, -1e-5f}, {0, 1e-5f, 0},
                                        {0, -1e-5f, 0}, {1, 0, 0},     {0, 0, -1},     {3, 0.5f, -4}, {1e-20f, 0, 0},
                                        // (squares of exactly 1.5 and, summed z, y, x, exactly 1e-8f: 0x38d1b713, 0x33abcc45)
                                        {1, 0.5f, 0.5f}, {9.999996836995706e-05f, 7.999964424243444e-08f, 0}};
        const float *v = dirs[op.d / 3 % 13];
        const float speed = op.d / 33 % 3 == 0 ? 0.05f : op.d / 33 % 3 == 1 ? 0.1f : 2.5f;
        uint8_t *vh = g_vehicle[g_side];
        S_vector4 &velocity = Mut<S_vector4>(vh, o ? VO(0x410) : uint32_t(offsetof(C_Vehicle, m_velocity)));
        velocity.x = v[0];
        velocity.y = v[1];
        velocity.z = v[2];
        Mut<float>(vh, o ? VO(0x8C8) : uint32_t(offsetof(C_Vehicle, m_speed))) = speed;
        s += " (velocity " + Fl(v[0]) + " " + Fl(v[1]) + " " + Fl(v[2]) + " speed " + Fl(speed) + ")";
    }
    static const uint32_t at[] = {0x004db060, 0x004dab60, 0x004dac80, 0x004dafe0};
    if (o) {
        OriginalAt<T_CrVoid>(at[kind])(b);
    } else if (kind == 0) {
        p->MarkCheckpoints();
    } else if (kind == 1) {
        p->ClearMarks();
    } else if (kind == 2) {
        p->MarkAhead();
    } else {
        p->ClearAhead();
    }
    return s;
}

std::string RunCrOp(const S_CrCase &c, const S_CrOp &op, int index)
{
    const bool o = g_side != 0;
    uint8_t *b = g_car[g_side];
    C_Car *p = Car();
    switch (op.kind) {
    case CR_UPDATE:
    case CR_TICK: {
        // (A network game's update not of 0 ms: its UpdateNetwork divides by the time, the original's too, and the NaN
        // state that follows is not compared.)
        const int t = op.kind == CR_UPDATE && g_caseRole != GAME_ROLE_LOCAL && FRAME_TIMES[op.a % 10] == 0 ? 10 : FRAME_TIMES[op.a % 10];
        // (Part 4b: in network games now and then 38 s waited before a tick (the clocks only), for the respawn timer
        // (38 s) and the seat weapons' refill (30 s).)
        std::string wait;
        if (op.kind == CR_TICK && g_caseRole != GAME_ROLE_LOCAL && op.b % 8 == 0) {
            AdvanceTime(38000);
            wait = " (38 s waited)";
        }
        AdvanceTime(t);
        // (Part 2: now and then an engine sound of group 2 switched on at a volume first, for the engine noise's sound
        // request; the vehicle's own updates seldom leave one on.)
        std::string poke;
        if (op.c % 4 == 0) {
            const int slot = op.d % 16 == 15 ? 3 : 4 + op.d % 16;
            uint8_t *s = Mut<uint8_t *>(g_vehicle[g_side], o ? VO(0xC48) + 4 * uint32_t(slot) : uint32_t(offsetof(C_Vehicle, m_sounds2) + 4 * size_t(slot)));
            if (s) {
                AsFrame(s)->m_frameFlags |= 1u;
                Mut<float>(s, 0x16C) = float(op.d / 16 % 4) * 0.25f;
                poke = F(" (sound %d on)", slot);
            }
        }
        if (op.kind == CR_UPDATE) {
            if (o)
                OriginalAt<T_CrInt>(O_CR_UPDATE)(b, t);
            else
                p->Update(t);
        } else if (o) {
            OriginalAt<T_CrInt>(O_CR_TICK)(b, t);
        } else {
            p->Tick(t);
        }
        return F("%s %d", CR_KIND_NAMES[op.kind], t) + poke + wait;
    }
    case CR_START:
    case CR_STOP:
    case CR_RESTART: {
        const bool server = op.a % 2 != 0;
        const uint32_t at = op.kind == CR_START ? O_CR_START : op.kind == CR_STOP ? O_CR_STOP : O_CR_RESTART;
        if (o && op.kind == CR_START)
            OrigStartMission(b, server);
        else if (o)
            OriginalAt<T_CrBool>(at)(b, server);
        else if (op.kind == CR_START)
            p->StartMission(server);
        else if (op.kind == CR_STOP)
            p->StopMission(server);
        else
            p->RestartMission(server);
        return F("%s %d", CR_KIND_NAMES[op.kind], int(server));
    }
    case CR_INPUT: {
        static const float values[] = {0.0f, 1.0f, -1.0f, 0.5f, -0.25f, 0.7f, 2.0f};
        const float throttle = values[op.a % 7], steering = values[op.b % 7];
        const bool r = o ? OriginalAt<bool(TC *)(void *, float, float)>(O_CR_SET_INPUT)(b, throttle, steering) : p->SetInput(throttle, steering);
        return "SetInput " + Fl(throttle) + " " + Fl(steering) + F(" -> %d", int(r));
    }
    case CR_CONTROLS: {
        static const float values[] = {0.0f, 1.0f, 0.5f, 0.25f, 0.9f};
        float axes[64] = {}, buttons[64] = {};
        axes[0] = values[op.a % 5];
        axes[1] = values[op.a / 5 % 5] * float(op.a / 25 % 2);
        axes[2] = values[op.b % 5] * float(op.b / 5 % 2);
        axes[3] = values[op.b / 10 % 5] * float(op.b / 50 % 2);
        axes[18] = float(op.c % 4 == 0);
        axes[61] = values[op.c / 4 % 5];
        if (o)
            OriginalAt<void(TC *)(void *, float *, float *)>(O_CR_CONTROLS)(b, axes, buttons);
        else
            p->ApplyControls(axes, buttons);
        return "ApplyControls " + Fl(axes[0]) + " " + Fl(axes[1]) + " " + Fl(axes[2]) + " " + Fl(axes[3]) + " " + Fl(axes[18]) + " " +
               Fl(axes[61]);
    }
    case CR_DRIVER: {
        // (The field set directly, as the seats would: a world human, or none.)
        uint8_t *h = op.a % 4 == 0 ? nullptr : op.a % 4 == 1 ? HumanActor(op.b) : LivingHuman(op.b);
        Mut<uint8_t *>(CR_FIELD(0x24AC, m_driver), 0) = h;
        return "Driver " + NameOf(Ptr(h));
    }
    case CR_RESTRICT: {
        const uint32_t r = uint32_t(op.a % 8);
        Mut<uint32_t>(CR_FIELD(0x24A8, m_restrictions), 0) = r;
        return F("Restrict %x", r);
    }
    case CR_GETTERS: {
        const uint32_t checks = uint32_t(op.a % 8);
        const bool drivable = o ? OriginalAt<bool(TC *)(void *, uint32_t)>(O_CR_DRIVABLE)(b, checks) : p->IsDrivable(checks);
        const uint32_t env = o ? OriginalAt<uint32_t(TC *)(void *)>(O_CR_ENV)(b) : p->GetEnvironmentFlags();
        const bool destroyed = o ? OriginalAt<bool(TC *)(void *)>(O_CR_DESTROYED)(b) : p->IsDestroyed();
        const int point = op.b % 40;
        const bool marked = o ? OriginalAt<bool(TC *)(void *, int)>(O_CR_MARKED)(b, point) : p->IsCheckpointMarked(point);
        const int seats = o ? OriginalAt<int(TC *)(void *)>(O_CR_SEAT_COUNT)(b) : p->GetSeatCount();
        const int hp = o ? OriginalAt<int(TC *)(void *)>(O_CR_HIT_POINTS)(b) : p->GetHitPoints();
        I3D_frame *frame = nullptr;
        float mn[2] = {}, mx[2] = {};
        if (o)
            OriginalAt<void(TC *)(void *, I3D_frame **, float *, float *)>(O_CR_FOOTPRINT)(b, &frame, mn, mx);
        else
            p->GetFootprint(&frame, mn, mx);
        return F("Getters drivable(%x) %d env %x destroyed %d marked(%d) %d seats %d hp %d footprint %s ", checks, int(drivable), env,
                 int(destroyed), point, int(marked), seats, hp, NameOf(Ptr(frame)).c_str()) +
               Fl(mn[0]) + " " + Fl(mn[1]) + " " + Fl(mx[0]) + " " + Fl(mx[1]);
    }
    case CR_WRITE_PROPS: {
        const std::string file = F("cr_write%d.bin", index);
        C_chunk chunk;
        chunk.Open(file.c_str(), true);
        chunk.Begin(0xAE50);
        const bool r = o ? OriginalAt<T_CrChunk>(O_CR_WRITE_PROPS)(b, &chunk) : p->WriteProperties(chunk);
        chunk.Ascend();
        chunk.Close();
        std::string bytes;
        FileText(file, bytes);
        // The chunk: its id and size, the version, the packed size, the packed blob. Compared unpacked: the port's Fix
        // writes unknown11A0[5] and unknown11B8[8] (blob +0x10BF, +0x10F3), which the original leaves unwritten (it
        // stores [4] and [7] twice): the port's words shown against the block's, then both sides' bytes cleared.
        if (bytes.size() < 14)
            return F("WriteProperties -> %d ", int(r)) + Hex(bytes);
        int version;
        uint32_t packedSize;
        std::memcpy(&version, &bytes[6], 4);
        std::memcpy(&packedSize, &bytes[10], 4);
        std::vector<uint8_t> blob;
        const bool unpacked = UnpackVehicleBlob(reinterpret_cast<const uint8_t *>(bytes.data() + 14), uint32_t(bytes.size() - 14), blob);
        std::string fixed;
        if (blob.size() >= 0x10F7) {
            float words[2];
            std::memcpy(&words[0], &blob[0x10BF], 4);
            std::memcpy(&words[1], &blob[0x10F3], 4);
            if (!o) {
                const S_VehicleParams &params = p->m_vehicle.m_params;
                fixed = " fixed " + Fl(words[0]) + " " + Fl(words[1]) + " block " + Fl(params.unknown11A0[5]) + " " + Fl(params.unknown11B8[8]);
            } else {
                const uint8_t *params = g_vehicle[1] + VO(0xFDC);
                fixed = " fixed " + Fl(At<float>(params, uint32_t(offsetof(S_VehicleParams, unknown11A0) + 20))) + " " +
                        Fl(At<float>(params, uint32_t(offsetof(S_VehicleParams, unknown11B8) + 32))) + " block " +
                        Fl(At<float>(params, uint32_t(offsetof(S_VehicleParams, unknown11A0) + 20))) + " " +
                        Fl(At<float>(params, uint32_t(offsetof(S_VehicleParams, unknown11B8) + 32)));
            }
            std::memset(&blob[0x10BF], 0, 4);
            std::memset(&blob[0x10F3], 0, 4);
        }
        uint32_t h = 2166136261u;
        for (uint8_t x : blob)
            h = (h ^ x) * 16777619u;
        return F("WriteProperties -> %d chunk %02x%02x version %d unpacked %d size %d hash %08x", int(r), uint8_t(bytes[0]),
                 uint8_t(bytes[1]), version, int(unpacked), int(blob.size()), h) +
               fixed;
    }
    case CR_READ_PROPS: {
        S_CrCase other = c;
        if (op.b % 3 == 0 && !g_vhParams.empty())
            other.vh.params = op.c % int(g_vhParams.size());
        return "ReadProperties" + ReadProps(other, op.a, index);
    }
    case CR_VEHICLE:
        return "Vehicle: " + RunVhOp(c.vh, op.vh, index);
    case CR_COPY: {
        // From the car itself (its block applied again) or from a world actor (not a car: only the frame taken).
        const auto &actors = W().actors;
        uint8_t *source = op.a % 3 == 0 || actors.empty() ? b : actors[size_t(op.b) % actors.size()].bytes;
        if (o)
            OriginalAt<void(TC *)(void *, void *)>(O_CR_COPY)(b, source);
        else
            p->CopyFrom(reinterpret_cast<C_Actor *>(source));
        return "CopyFrom " + NameOf(Ptr(source));
    }
    case CR_CAMERA:
        return PlaceCamera(op.a, op.b);
    case CR_FUEL: {
        static const float litres[] = {0.0f, 0.0009f, 0.001f, 0.0012f, 0.0014f, 0.0016f, 0.002f, 5.0f};
        const float f = litres[op.a % 8];
        Mut<float>(g_vehicle[g_side], o ? VO(0xF5C) : uint32_t(offsetof(C_Vehicle, m_fuel))) = f;
        return "Fuel " + Fl(f);
    }
    case CR_SEAT:
        return RunSeatOp(op);
    case CR_HIT:
        return RunHitOp(op);
    case CR_CALLBACK:
        return RunCallbackOp(op);
    case CR_EMITTER:
        return RunEmitterOp(op);
    case CR_MESSAGE:
        return RunMessageOp(op);
    case CR_NET_STATE:
        return RunNetStateOp(op);
    case CR_SAVE:
        return RunSaveOp(op, index);
    case CR_MARKS:
        return RunMarksOp(op);
    case CR_CREATOR: {
        // The creator: a car made, the list of cars, its name, the car destroyed.
        using T_Create = void *(TC *)(void *);
        using T_Name = const char *(TC *)(void *);
        using T_Destroy = void(TC *)(void *, void *);
        void *creator = o ? OriginalAt<void *>(O_CAR_CREATOR) : static_cast<void *>(g_actorCreators[ACTOR_CAR]);
        void **vt = *static_cast<void ***>(creator);
        void *made = o ? reinterpret_cast<T_Create>(vt[0])(creator) : static_cast<void *>(g_actorCreators[ACTOR_CAR]->Create());
        void *made2 = o ? reinterpret_cast<T_Create>(vt[0])(creator) : static_cast<void *>(g_actorCreators[ACTOR_CAR]->Create());
        Name(made, "created car");
        Name(made2, "created car 2");
        if (op.b % 2)
            std::swap(made, made2);
        std::string s = "Creator " + NameOf(Ptr(made)) + " " +
                        (o ? reinterpret_cast<T_Name>(vt[1])(creator) : g_actorCreators[ACTOR_CAR]->GetName());
        for (const std::string &x : CarState())
            if (x.compare(0, 4, "cars") == 0)
                s += " " + x;
        for (void *x : {made, made2}) {
            if (o)
                reinterpret_cast<T_Destroy>(vt[2])(creator, x);
            else
                g_actorCreators[ACTOR_CAR]->Destroy(static_cast<C_Actor *>(x));
            for (const std::string &y : CarState())
                if (y.compare(0, 4, "cars") == 0)
                    s += " then " + y;
            g_names[g_side].erase(Ptr(x));
        }
        return s;
    }
    }
    return "?";
}

// ---- the original's side of the test's seat weapons, keepers and texts (thiscall; GetRounds, GetItemDef and
// GetItemText __fastcall with `this` alone, the same; GetAim / GetOrigin through a hidden pointer after `this`) ----
#define OT __attribute__((thiscall))
void *OT O_SwCtor(void *w)
{
    SwMade(w);
    return w;
}
void OT O_SwDtor(void *w) { SwDestroyed(w); }
bool OT O_SwInit(uint8_t *w, void *owner, void *frame, void *seatFrame, int seat)
{
    return SwInit(w, owner, frame, seatFrame, seat, reinterpret_cast<float *>(w + 0x128));
}
void OT O_SwStop(void *w) { SwLog(w, "Stop"); }
void OT O_SwRestart(void *w) { SwLog(w, "Restart"); }
bool OT O_SwFire(void *w, const S_vector4 *pos, const S_vector4 *dir, int barrel, int unused) { return SwFire(w, pos, dir, barrel, unused); }
void OT O_SwPlayShot(void *w, int barrel) { SwLog(w, F("PlayShot(%d)", barrel)); }
void OT O_SwReload(void *w, void *store) { SwLog(w, "Reload(" + NameOf(Ptr(store)) + ")"); }
void OT O_SwShowReload(void *w, void *store) { SwLog(w, "ShowReload(" + NameOf(Ptr(store)) + ")"); }
void OT O_SwSetRounds(void *w, int rounds) { SwLog(w, F("SetRounds(%d)", rounds)); }
bool OT O_SwSave(void *w, void *) { return SwChunk(w, "SaveGame"); }
bool OT O_SwLoad(void *w, void *) { return SwChunk(w, "LoadGame"); }
void OT O_SwSetGunner(void *w, void *gunner) { SwLog(w, "SetGunner(" + NameOf(Ptr(gunner)) + ")"); }
int OT O_SwGetRounds(void *w) { return SwRounds(w); }
void *OT O_SwGetItemDef(void *w) { return SwItemDef(w); }
int OT O_SwGetItemText(void *w) { return SwText(w); }
void *OT O_SwGetAim(void *w, S_vector *ret)
{
    *ret = SwVector(w, "GetAim");
    return ret;
}
void *OT O_SwGetOrigin(void *w, S_vector *ret)
{
    *ret = SwVector(w, "GetOrigin");
    return ret;
}
bool OT O_SwCanAim(void *w, float *pos) { return SwCanAim(w, pos); }
void OT O_SwApplyControls(void *w, float *axes, float *buttons) { SwLog(w, "ApplyControls" + Axes(axes, buttons)); }
void OT O_SwShowView(void *w, int on) { SwLog(w, F("ShowView(%d)", on & 0xFF)); }
bool OT O_SwC8(void *w, int *a, int *b, int *c) { return SwC8(w, a, b, c); }
void OT O_SwUpdate(void *w, int time) { SwLog(w, F("Update(%d)", time)); }
void OT O_SwTick(void *w, int time) { SwLog(w, F("Tick(%d)", time)); }
void *OT O_KeeperCtor(uint8_t *k, void *owner, void *frame)
{
    *reinterpret_cast<void **>(k + 0x40) = frame;
    *reinterpret_cast<void **>(k + 0x44) = owner;
    KeeperMade(k, owner, frame);
    return k;
}
bool OT O_KeeperRestore(uint8_t *k)
{
    KeeperLog(k, "Restore");
    return *reinterpret_cast<void **>(k + 0x40) != nullptr;
}
bool OT O_KeeperUpdate(uint8_t *k, int time)
{
    KeeperLog(k, F("Update(%d)", time));
    return *reinterpret_cast<void **>(k + 0x40) && *reinterpret_cast<void **>(k + 0x44);
}
void *OT O_TextsGet(void *, void *ret, int id)
{
    g_log[g_side].push_back(F("texts %d", id));
    *reinterpret_cast<uint32_t *>(ret) = 0;
    OriginalAt<T_Fstr>(0x00405100)(ret, "%s", TextOf(id).c_str());
    return ret;
}

int g_crTyreStops;
// A wheel on the ground (WHEEL_ON_GROUND) with a tyre type (index past 0) and its surface's entry outside the type's
// table (each side's wheel; the port's tables, the same as the original's).
bool WheelOutsideTyreTable()
{
    const uint8_t *v = g_vehicle[g_side];
    const int count = g_side ? At<int>(v, VO(0x7C0)) : Vehicle()->m_wheelCount;
    const uint32_t wheels = g_side ? At<uint32_t>(v, VO(0xF64)) : Ptr(Vehicle()->m_wheels);
    for (int k = 0; k < count && wheels; ++k) {
        const uint8_t *w = reinterpret_cast<const uint8_t *>(reinterpret_cast<const uint32_t *>(wheels)[k]);
        if (!w)
            continue;
        const S_VehicleWheel *pw = reinterpret_cast<const S_VehicleWheel *>(w);
        const uint32_t flags = g_side ? At<uint32_t>(w, 0x1FC) : pw->flags;
        const int index = g_side ? At<int>(w, 0x180) : pw->tyreIndex;
        const int entry = g_side ? At<int>(w, 0x184) : pw->surfaceEntry;
        if (!(flags & WHEEL_ON_GROUND) || index <= 0 || index >= int(g_tyreTypes.size()))
            continue;
        const std::vector<S_TyreSurface> *surfaces = g_tyreTypes[size_t(index)].surfaces;
        if (!surfaces || entry < 0 || entry >= int(surfaces->size()))
            return true;
    }
    return false;
}

void RunCrCase(const S_CrCase &c)
{
    g_caseStart = GetTickCount();
    ++g_crCases;
    ++g_vhCases;
    g_holdFrees = true;
    g_current = F("case %d (%s)", g_crCases, g_vhModels[size_t(c.vh.model)].file.c_str());
    const uint32_t worldSeed = U32(), fakeBase = U32(), randSeed = U32();
    static const int skipTo = std::getenv("HD2_CR_SKIP") && std::getenv("HD2_CR_ONLY") ? std::atoi(std::getenv("HD2_CR_ONLY")) : 0;
    if (g_crCases < skipTo)
        return;
    g_ground = c.vh.ground;
    g_skidFails = c.vh.skidFails;
    S_Result r;
    for (int side = 1; side >= 0; --side) {
        g_side = side;
        FreeWorld(side);
        g_vhTexts[side].clear();
        BuildWorld(side, worldSeed);
        g_caseRole = c.role;
        SetRole(c.role);
        BuildVhModel(c.vh);
        BuildVhGround(c.vh.ground);
        // (The moving actor's platform, a dynamic volume: its frame, without data, as the game's have one; the car's
        // CarOnBodyGround reads its data.)
        reinterpret_cast<S_CollisionVolume *>(g_groundVolume[side][VOLUME_PLATFORM])->frame = AsFrame(NewFrame(FRAME_DUMMY, "platform frame"));
        BuildEmitters(c.vh.emitters);
        // (Part 3b: the car's own emitter callbacks. vh_diff's pool's visuals get the textures of their effects; or the pool
        // is InitCarEffects' own, the original's vector emptied first: its Free frees with its own allocator.)
        for (int i = 0; i < PoolCount(); ++i) {
            uint8_t *e = PoolEmitter(i);
            uint8_t *texture = Block(0x40);
            *reinterpret_cast<void ***>(texture) = EngineVtable("I3D_texture");
            Mut<int>(texture, 4) = 1;
            const int effect = At<int>(e, 0x24);
            Mut<const char *>(texture, 0x18) = effect >= 0 && uint32_t(effect) < g_carEffectCount ? Text(g_carEffects[effect].texture) : nullptr;
            Name(texture, F("pool texture %d", i));
            Mut<uint8_t *>(At<uint8_t *>(e, 0x20), 0x1F0) = texture;
        }
        g_realPool[side] = c.realPool && !SERVER_BUILD;
        if (g_realPool[side]) {
            if (side) {
                for (uint32_t k = 0; k < 12; k += 4)
                    *OriginalAt<uint32_t *>(O_CAR_EMITTERS + k) = 0;
                *OriginalAt<uint32_t *>(O_CAR_EMITTERS + 12) = 2;   // (the growth)
                OriginalAt<bool (*)()>(O_INIT_CAR_EFFECTS)();
            } else {
                g_carEmitters.clear();
                InitCarEffects();
            }
        }
        // (The ground's stripes: the case's environment flags.)
        for (int g = 0; g < GROUND_STRIPES; ++g)
            reinterpret_cast<S_CollisionVolume *>(g_groundVolume[side][g])->flags |= c.groundEnv;
        if (side)
            *OriginalAt<uint8_t **>(O_CAR_SCENE) = W().scene;
        else
            g_carScene = reinterpret_cast<I3D_scene *>(W().scene);
        // The multiplayer settings (vehicles allowed), each side's.
        std::memset(g_mpSettingsBlock[side], 0, sizeof g_mpSettingsBlock[side]);
        if (side) {
            g_mpSettingsBlock[1][offsetof(S_MultiplayerSettings, allowVehicles)] = c.allowVehicles;
            reinterpret_cast<S_MultiplayerSettings *>(g_mpSettingsBlock[1])->gameType = c.gameType;
            *OriginalAt<void **>(O_MP_SETTINGS) = g_mpSettingsBlock[1];
            *OriginalAt<int *>(O_LOCAL_PLAYER_SLOT) = LocalHumanId(c);
            Name(OriginalAt<void *>(O_NET_GAME), "net game");
        } else {
            g_mpSettings->allowVehicles = c.allowVehicles;
            g_mpSettings->gameType = c.gameType;
            g_localPlayerSlot = LocalHumanId(c);
            Name(&g_netGame, "net game");
        }
        // The performance counter (the car's timers): from the same count on each side, its base taken now.
        g_perfMs[side] = 100000;
        if (side)
            OriginalAt<void(__cdecl *)()>(0x00748da0)();
        else
            InitPerfTime();
        g_fakeBase = fakeBase;
        g_fakeCount = 0;
        g_nextHandle = 1;
        std::srand(randSeed);
        g_log[side].clear();
        std::vector<std::string> &out = side ? r.orig : r.port;
        g_case = SIDE_NAMES[side];
        g_keepers[side] = 0;
        g_periodicLinks[side] = 0;
        g_seatWeapons[side] = 0;
        uint8_t *b = Block((side ? CAR_BYTES : sizeof(C_Car)) + 16);
        if (side) {
            OriginalAt<T_CrVoid>(O_CR_CTOR)(b);
            // (What the original's constructors leave unset: the port's defaults. The vehicle's effect slots and its
            // body volume's descriptor as vh_diff sets them; the charge's and the attacker's -1.)
            uint8_t *v = b + CAR_VEHICLE;
            Mut<int>(v, VO(0x638)) = -1;
            for (int k = 0; k < 3; ++k)
                Mut<int>(v, VO(0x7A8) + 4 * k) = -1;
            Mut<uint32_t>(v, VO(0x2278)) = 0x40;
            Mut<uint8_t>(v, VO(0x227C)) = 1;
            Mut<int>(b, CO(0x24B0)) = -1;
            Mut<int>(b, CO(0x2550)) = -1;
            Mut<int>(b, CO(0x2554)) = -1;
        } else {
            new (b) C_Car();
        }
        g_car[side] = b;
        g_vehicle[side] = side ? b + CAR_VEHICLE : reinterpret_cast<uint8_t *>(&Car()->m_vehicle);
        Name(b, "car");
        Name(g_vehicle[side], "vehicle");
        g_framesMade[side] = 0;
        g_looseFrames[side].clear();
        g_started[side] = false;
        g_vhSaved[side].clear();
        g_vhClock[side] = 1000;
        g_callbackCalls[side] = 0;
        g_soundCalls[side] = 0;
        // (The case's skid marks per wheel and +0xF74, as vh_diff's.)
        Mut<int>(g_vehicle[side], side ? VO(0x678) : uint32_t(offsetof(C_Vehicle, m_unknown678))) = c.vh.skidMarks;
        Mut<uint32_t>(g_vehicle[side], side ? VO(0xF74) : uint32_t(offsetof(C_Vehicle, m_unknownF74))) = c.vh.f74;
        // The actor's own (the base's constructor and SetFrame are logged): its type, net id, frame and place.
        uint8_t *model = g_modelFrame[side];
        // The model's file name (+0x134).
        {
            const std::string file = g_vhModels[size_t(c.vh.model)].file;
            const std::string base = file.substr(0, file.find('.')) + ".i3d";
            Mut<const char *>(model, 0x134) = c.fileDir == 2 ? nullptr : Text(c.fileDir == 1 ? "models\\cars\\" + base : base);
            g_modelFile = c.fileDir == 2 ? std::string() : Lower(base);
        }
        g_wreckLoads = c.wreckLoads;
        // (Part 2: a script on the car's frame now and then, for the seats' OnUse: its handlers and where it is.)
        g_carScript[side] = nullptr;
        g_putOutside[side].clear();
        g_storeItems[side].clear();
        g_chargeModel[side] = nullptr;
        AsFrame(model)->m_data = nullptr;
        if (c.script >= 0) {
            uint8_t *sc = Block(std::max(sizeof(C_Script), size_t(0x110)));
            Name(sc, "car script");
            const int onDeath = c.script % 3 == 0 ? -1 : 11, onUse = c.script / 3 % 4 == 0 ? -1 : 7,
                      onAlarm = c.script / 12 % 3 == 0 ? -1 : 13;
            static const int ips[] = {-1, 3, 11, 13};
            const int ip = ips[c.script / 36 % 4];
            const bool running = c.script / 144 % 2 != 0;
            if (side) {
                Mut<int>(sc, 0xD8) = ip;
                Mut<int>(sc, 0xDC) = onDeath;
                Mut<int>(sc, 0xE0) = onUse;
                Mut<int>(sc, 0xE8) = onAlarm;
                Mut<uint8_t>(sc, 0x104) = running;
            } else {
                C_Script *s = reinterpret_cast<C_Script *>(sc);
                s->m_ip = ip;
                s->m_onDeath = onDeath;
                s->m_onUse = onUse;
                s->m_onAlarm = onAlarm;
                s->m_running = running;
            }
            S_FrameData *data = reinterpret_cast<S_FrameData *>(Block(0x20));
            data->script = reinterpret_cast<C_Script *>(sc);
            AsFrame(model)->m_data = data;
            g_carScript[side] = sc;
        }
        // (Part 4b: the replication, the net objects made, the local human.)
        SetUpNet(c);
        // (Part 3: the blast's actors, g_blastActors, which nothing in this exe fills: the case's world humans, now and
        // then another actor or none.)
        {
            std::vector<uint8_t *> blast;
            const auto &actors = W().actors;
            for (int k = 0; c.blast >= 0 && k < c.blast % 6 + 1; ++k) {
                const int n = c.blast / 6 + 7 * k;
                blast.push_back(n % 5 == 4 && !actors.empty() ? actors[size_t(n) % actors.size()].bytes : HumanActor(n));
            }
            if (c.blast >= 0 && c.blast % 11 == 0)
                blast.push_back(nullptr);
            if (side) {
                uint8_t *data = Block(4 * std::max<size_t>(blast.size(), 1));
                std::memcpy(data, blast.data(), 4 * blast.size());
                *OriginalAt<uint8_t **>(O_BLAST_ACTORS + 4) = data;
                *OriginalAt<uint8_t **>(O_BLAST_ACTORS + 8) = data + 4 * blast.size();
                *OriginalAt<uint8_t **>(O_BLAST_ACTORS + 12) = data + 4 * blast.size();
            } else {
                g_blastActors.clear();
                for (uint8_t *x : blast)
                    g_blastActors.push_back(reinterpret_cast<C_Actor *>(x));
            }
        }
        g_dmFrames[side].clear();
        g_dmNoMatid = c.dmNoMatid;
        const I3D_frame *mf = AsFrame(model);
        const S_vector4 pos = {mf->m_worldMatrix.m[3][0] + c.actorOffset[0], mf->m_worldMatrix.m[3][1] + c.actorOffset[1],
                               mf->m_worldMatrix.m[3][2] + c.actorOffset[2], 0.0f};
        const S_vector4 dir = c.actorTurned ? S_vector4{mf->m_worldMatrix.m[0][0], mf->m_worldMatrix.m[0][1], mf->m_worldMatrix.m[0][2], 0.0f}
                                            : S_vector4{mf->m_worldMatrix.m[2][0], mf->m_worldMatrix.m[2][1], mf->m_worldMatrix.m[2][2], 0.0f};
        if (side) {
            Mut<int>(b, 0x18) = ACTOR_CAR;
            Mut<int>(b, 0x10) = c.netId;
            Mut<uint8_t *>(b, 0x20) = model;
            Mut<S_vector4>(b, 0x30) = pos;
            Mut<S_vector4>(b, 0x40) = dir;
        } else {
            C_Car *p = Car();
            p->m_type = ACTOR_CAR;
            p->m_netId = c.netId;
            p->m_frame = AsFrame(model);
            p->m_position = pos;
            p->m_direction = dir;
        }
        for (const std::string &s : Calls())
            out.push_back("call " + s);
        g_log[side].clear();
        for (const std::string &s : CarState())
            out.push_back(s);
        for (const std::string &s : VhState())
            out.push_back(s);
        const bool ok = side ? OriginalAt<bool(TC *)(void *, void *)>(O_CR_SET_FRAME)(b, model) : Car()->SetFrame(AsFrame(model));
        out.push_back(F("SetFrame -> %d", int(ok)));
        // (Part 4: an item store of the test's, as the game's C_Actor::Init makes for a car.)
        if (ok)
            GiveStore();
        g_carReady[side] = ok;
        // (The wheels' effect slots the original leaves unset until Start: the port's -1, as vh_diff sets them.)
        if (side && ok)
            for (uint32_t w = At<uint32_t>(g_vehicle[1], VO(0xF60)); w; w = At<uint32_t>(reinterpret_cast<void *>(w), 0x278))
                Mut<int>(reinterpret_cast<void *>(w), 0x270) = -1;
        // The car's vehicle callbacks named alike on both sides (the emitters' too since part 3b).
        if (ok) {
            uint8_t *v = g_vehicle[side];
            for (int i = 0; i < VEHICLE_CALLBACKS; ++i) {
                void *const fn = Mut<void *>(v, side ? VO(0x680) + 4 * uint32_t(i) : uint32_t(offsetof(C_Vehicle, m_callbacks) + 4 * size_t(i)));
                if (fn)
                    Name(fn, F("car callback %d", i));
            }
        }
        if (c.readProps)
            out.push_back("ReadProperties" + ReadProps(c, 5, -1));
        if (ok && c.started) {
            if (side)
                OrigStartMission(b, c.server);
            else
                Car()->StartMission(c.server);
            out.push_back(F("StartMission %d", int(c.server)));
        }
        if (ok) {
            out.push_back(PlaceCamera(c.camera, c.camera / 13));
            if (c.driver >= 0) {
                uint8_t *h = LivingHuman(c.driver);
                Mut<uint8_t *>(CR_FIELD(0x24AC, m_driver), 0) = h;
                out.push_back("Driver " + NameOf(Ptr(h)));
            }
        }
        for (const std::string &s : Calls())
            out.push_back("  call " + s);
        g_log[side].clear();
        for (const std::string &s : CarState())
            out.push_back("  " + s);
        for (const std::string &s : VhState())
            out.push_back("  " + s);
        for (const std::string &s : VhFrameState())
            out.push_back("  " + s);
        static const int trace = std::getenv("HD2_CR_TRACE") ? std::atoi(std::getenv("HD2_CR_TRACE")) : -1;
        for (size_t k = 0; k < c.ops.size() && ok; ++k) {
            // (Not past a wheel on the ground with a tyre type but no entry for its surface: the original's solver then
            // reads outside the type's table, the port's Fix takes the wheel's own values. ApplyParams leaves a wheel so
            // mid-drive (it resets the surface, not the entry); the game applies blocks before the cars drive.)
            if (WheelOutsideTyreTable()) {
                out.push_back("stopped: a wheel on the ground outside its tyre table");
                if (side == 0)
                    ++g_crTyreStops;
                break;
            }
            ++g_crOpCounts[c.ops[k].kind];
            if (trace == g_crCases)
                std::printf("trace %s op %d kind %s a %d b %d\n", SIDE_NAMES[side], int(k), CR_KIND_NAMES[c.ops[k].kind], c.ops[k].a,
                            c.ops[k].b);
            out.push_back(RunCrOp(c, c.ops[k], int(k)));
            for (const std::string &s : Calls())
                out.push_back("  call " + s);
            g_log[side].clear();
            const bool full = k % size_t(g_fullEvery) == size_t(g_fullEvery - 1) || k + 1 == c.ops.size() || c.ops[k].kind == CR_START ||
                              c.ops[k].kind == CR_RESTART || c.ops[k].kind == CR_READ_PROPS;
            g_showConstant = full;
            for (const std::string &s : CarState())
                out.push_back("  " + s);
            for (const std::string &s : full ? VhState() : VhCompactState())
                out.push_back("  " + s);
            if (full)
                for (const std::string &s : VhFrameState())
                    out.push_back("  " + s);
            g_showConstant = true;
        }
        // The end: the mission stopped half the time, then the car destroyed.
        if (ok && c.vh.destroy) {
            if (side)
                OriginalAt<T_CrBool>(O_CR_STOP)(b, c.server);
            else
                Car()->StopMission(c.server);
            out.push_back("StopMission");
        }
        g_carReady[side] = false;
        if (side)
            OriginalAt<T_CrVoid>(O_CR_DTOR)(b);
        else
            Car()->~C_Car();
        // (A pool InitCarEffects made freed: the original's with its own allocator.)
        if (g_realPool[side]) {
            if (side)
                OriginalAt<void (*)()>(O_FREE_CAR_EMITTERS)();
            else
                FreeCarEffectEmitters();
        }
        g_case = "";
        for (const std::string &s : Calls())
            out.push_back("call " + s);
        g_log[side].clear();
        for (const std::string &s : CarState())
            if (s.compare(0, 4, "cars") == 0)
                out.push_back(s);
        g_vehicle[side] = nullptr;
        g_car[side] = nullptr;
        g_carReady[side] = false;
    }
    static const int only = std::getenv("HD2_CR_ONLY") ? std::atoi(std::getenv("HD2_CR_ONLY")) : 0;
    if (g_vhShow && (!only || only == g_crCases)) {
        std::printf("%s\n", g_current.c_str());
        for (const std::string &s : r.port)
            std::printf("  %s\n", s.c_str());
        if (g_vhShow == 2)
            for (const std::string &s : r.orig)
                std::printf("  orig: %s\n", s.c_str());
    }
    // (HD2_CR_DUMP with HD2_CR_ONLY: both sides' lines written to cr_port.txt and cr_orig.txt.)
    if (std::getenv("HD2_CR_DUMP") && only == g_crCases) {
        for (int k = 0; k < 2; ++k) {
            FILE *f = std::fopen(k ? "cr_orig.txt" : "cr_port.txt", "w");
            for (const std::string &s : k ? r.orig : r.port)
                std::fprintf(f, "%s\n", s.c_str());
            std::fclose(f);
        }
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

// The original's StartMission loads the wreck's model through an inline copy of the model cache's OpenInto (its map,
// its directories, the model's Open); the port calls it, logged. From 0x004d1f2c (the model just made, in EAX, kept at
// [ESP+0x14]; its name at [ESP+0x110]) the original here calls its own OpenInto (0x004290a0, logged) as its
// S_CarParts::Setup does, the result to [ESP+0x20], and goes on at 0x004d24ef (a result: the model forgotten).
extern "C" void CrWreckOpenThunk();
asm(".text\n"
    ".globl _CrWreckOpenThunk\n"
    "_CrWreckOpenThunk:\n"
    "    movl %eax, 0x14(%esp)\n"
    "    leal 0x110(%esp), %edx\n"
    "    pushl $0\n"
    "    pushl $0\n"
    "    pushl $0\n"
    "    pushl $0\n"
    "    pushl %edx\n"
    "    pushl %eax\n"
    "    movl $0x008aeda0, %ecx\n"
    "    movl $0x004290a0, %eax\n"
    "    call *%eax\n"
    "    movl %eax, 0x20(%esp)\n"
    "    testl %eax, %eax\n"
    "    jz 1f\n"
    "    pushl 0x14(%esp)\n"
    "    call _CrWreckNotFound\n"
    "    addl $4, %esp\n"
    "1:\n"
    "    pushl $0x004d24ef\n"
    "    ret\n");
// (A wreck's model not found: the port's Fix releases it, the original forgets it with its reference. Released here
// too, the engine's call logged alike.)
extern "C" void __cdecl CrWreckNotFound(I3D_frame *model) { model->Release(); }

// (HD2_CR_WMATRIX: every world matrix refresh logged, the original's through its import, the port's through
// cmd_diff.cpp's g_onWMatrixRefresh: where a frame's world matrix was read at different times.)
extern void (*g_onWMatrixRefresh)(I3D_frame *) asm("_g_onWMatrixRefresh");
void CrLogRefresh(I3D_frame *f) { H::g_log[H::g_side].push_back("refresh " + H::NameOf(H::Ptr(f))); }
void __attribute__((thiscall)) O_UpdateWMatrix(I3D_frame *f)
{
    using T = void(__attribute__((thiscall)) *)(I3D_frame *);
    static const T update = reinterpret_cast<T>(reinterpret_cast<void *>(Ls3df("?UpdateWMatrixProc@I3D_frame@@AAEXXZ")));
    CrLogRefresh(f);
    update(f);
}

// (HD2_CR_STACK: at a fault, the stack's words that look like code addresses, the original's or the test's.)
LONG WINAPI CrStack(EXCEPTION_POINTERS *e)
{
    if (e->ExceptionRecord->ExceptionCode != EXCEPTION_ACCESS_VIOLATION)
        return EXCEPTION_CONTINUE_SEARCH;
    const uintptr_t base = reinterpret_cast<uintptr_t>(GetModuleHandleA(nullptr));
    const uint32_t *sp = reinterpret_cast<const uint32_t *>(e->ContextRecord->Esp);
    std::printf("  eip %08lx esp %08lx\n", e->ContextRecord->Eip, e->ContextRecord->Esp);
    for (int k = 0; k < 200; ++k) {
        const uint32_t w = sp[k];
        if (w >= 0x00401000 && w < 0x007f0000)
            std::printf("  stack +%03x %08x (original)\n", k * 4, w);
        else if (w >= base + 0x1000 && w < base + 0x400000)
            std::printf("  stack +%03x %08x (linked %08x)\n", k * 4, w, unsigned(w - base + 0x20000000));
    }
    std::fflush(stdout);
    return EXCEPTION_CONTINUE_SEARCH;
}

void SetUpCr()
{
    if (std::getenv("HD2_CR_STACK"))
        AddVectoredExceptionHandler(1, CrStack);
    // (The original's car creator: its vtable, which its static initialiser would have set.)
    *OriginalAt<uint32_t *>(O_CAR_CREATOR) = O_CAR_CREATOR_VTABLE;
    if (std::getenv("HD2_CR_WMATRIX")) {
        g_onWMatrixRefresh = &CrLogRefresh;
        RedirectOriginal(0x007e5296, reinterpret_cast<const void *>(&O_UpdateWMatrix));
    }
    SetUpVh();
    // A frame's Update as the engine's (ls3df/src/i3d/frame.cpp Update / UpdateChildren, the flags alone): below a frame
    // that changed (or has a changed descendant) each child's world matrix and bound go stale (+0xE0 bits 0x120) and
    // it counts as changed; the changed flags cleared on the way back up. (vh_diff leaves the flags, so a child's world
    // matrix read once stays for good.)
    g_answers["I3D_frame::Update"] = [](const std::vector<uint32_t> &a) {
        constexpr uint32_t CHANGED = 0x40000000u, CHILD_CHANGED = 0x2000u, BOUND_VALID = 0x100u;
        std::function<void(I3D_frame *)> children = [&children](I3D_frame *f) {
            const uint32_t changed = f->m_frameFlags & (CHANGED | CHILD_CHANGED);
            for (I3D_frame *c = f->m_firstChild; c; c = c->m_nextSibling) {
                if (changed)
                    c->m_frameFlags = (c->m_frameFlags & ~0x120u) | CHILD_CHANGED;
                children(c);
                if (c->m_frameFlags & (CHANGED | CHILD_CHANGED)) {
                    c->m_frameFlags &= ~(CHANGED | CHILD_CHANGED);
                    f->m_frameFlags = (f->m_frameFlags & ~BOUND_VALID) | CHILD_CHANGED;
                }
            }
        };
        I3D_frame *f = reinterpret_cast<I3D_frame *>(a[0]);
        children(f);
        f->m_frameFlags &= ~(CHANGED | CHILD_CHANGED);
        return 0u;
    };
    // A frame switched on or off (+0xE0 bit 1, which IsOn reads); a sound's volume kept (+0x16C, GetVolumeInline's).
    g_answers["I3D_frame::SetOn"] = [](const std::vector<uint32_t> &a) {
        I3D_frame *f = reinterpret_cast<I3D_frame *>(a[0]);
        f->m_frameFlags = (a[1] & 0xFF) ? (f->m_frameFlags | 1u) : (f->m_frameFlags & ~1u);
        return 0u;
    };
    g_answers["I3D_sound::SetVolume"] = [](const std::vector<uint32_t> &a) {
        Mut<uint32_t>(reinterpret_cast<void *>(a[0]), 0x16C) = a[1];
        return 0u;
    };
    // (Part 2.) The local player: by turns (the default); no one for null, without a turn: the original's
    // SetSeatOccupant asks for an empty seat (it would read through null), the port's Fix doesn't (Calls() drops it).
    g_answers["C_Human::IsLocalPlayer"] = [](const std::vector<uint32_t> &a) {
        return a[0] ? g_allLocalPlayers ? 1u : NextFake() & 1 : 0u;
    };
    // The points' distances from the segment ahead (MarkAhead): about its 4 (2 m), by turns.
    g_answers["SegmentDistance2"] = [](const std::vector<uint32_t> &) {
        static const float values[] = {0.0f, 1.0f, 3.99f, 4.0f, 4.01f, 5.0f, 5.99f, 6.0f, 6.01f, 10.0f};
        uint32_t bits;
        std::memcpy(&bits, &values[NextFake() % 10], 4);
        return bits;
    };
    // The water (the car's CheckWater): the heights of the case's water (none: -FLT_MAX both); the ray up from the frame
    // meets it when it is above.
    // The periodic links: an id of its own each (the car keeps it; -1 is its "none").
    g_answers["PeriodicLinks_Add"] = [](const std::vector<uint32_t> &) { return uint32_t(40 + g_periodicLinks[g_side]++); };
    g_answers["C_CollisionWorld::GetWaterHeightRange"] = [](const std::vector<uint32_t> &a) {
        const float y = g_ground.water ? g_ground.waterY : -FLT_MAX;
        *reinterpret_cast<float *>(a[1]) = y;
        *reinterpret_cast<float *>(a[2]) = y;
        return 0u;
    };
    g_answers["C_CollisionWorld::RayTestWater"] = [](const std::vector<uint32_t> &a) {
        const S_vector &from = *reinterpret_cast<const S_vector *>(a[1]);
        return g_ground.water && from.y < g_ground.waterY ? Ptr(g_groundVolume[g_side][VOLUME_WATER]) : 0u;
    };
    // The model cache: the damage model ("DM<file>") always found, empty (the original reads through a missing one: part
    // 3 gives it parts); the wreck's ("C<file>") by the case; the model's own file (RestoreModel) found; the rest
    // vh_diff's.
    {
        const auto vhOpen = g_answers["C_ResourceCache<I3D_model>::OpenInto"];
        g_answers["C_ResourceCache<I3D_model>::OpenInto"] = [vhOpen](const std::vector<uint32_t> &a) {
            const std::string file = a[2] ? Lower(reinterpret_cast<const char *>(a[2])) : std::string();
            // (Part 3: the damage model's frames from its listing, when the car's model has one.)
            if (file.compare(0, 2, "dm") == 0) {
                if (const S_VhModel *m = DmModel(file))
                    BuildDmModel(reinterpret_cast<uint8_t *>(a[1]), *m);
                return 0u;
            }
            if (file == g_modelFile)
                return 0u;
            if (file == "c" + g_modelFile)
                return g_wreckLoads ? 0u : 1u;
            return vhOpen(a);
        };
    }
    // (Part 3.) The scene's ray test (C_Car::Hit, RayTest, the damage parts'): a visual of the frame's tree that is on
    // (it and its parents up to the frame) by the fake sequence, none one time in six, half the rest the damage model's
    // zones, seats and explosives when the tree has them; the distance and the normal by the sequence too.
    g_answers["I3D_scene::IntersectFrame"] = [](const std::vector<uint32_t> &a) {
        std::vector<I3D_frame *> all, preferred;
        std::function<void(I3D_frame *)> visit = [&](I3D_frame *f) {
            if (!(f->m_frameFlags & 1u))
                return;
            if (f->m_type == FRAME_VISUAL) {
                all.push_back(f);
                const std::string n = Upper(f->GetShortName());
                if (n.compare(0, 6, "D_ZONE") == 0 || n.compare(0, 4, "SEAT") == 0 || n.compare(0, 6, "EXPL_D") == 0)
                    preferred.push_back(f);
            }
            for (I3D_frame *c = f->m_firstChild; c; c = c->m_nextSibling)
                visit(c);
        };
        if (a[3])
            visit(reinterpret_cast<I3D_frame *>(a[3]));
        const uint32_t r = NextFake();
        if (all.empty() || r % 6 == 0)
            return 0u;
        I3D_frame *hit = (r / 6) % 2 && !preferred.empty() ? preferred[(r / 12) % preferred.size()] : all[(r / 12) % all.size()];
        if (a[4]) {
            I3D_collision_info *info = reinterpret_cast<I3D_collision_info *>(a[4]);
            const uint32_t s = NextFake();
            static const S_vector normals[] = {S_vector(0, 1, 0),  S_vector(0, 0, 1),    S_vector(1, 0, 0),
                                               S_vector(0, -1, 0), S_vector(-0.6f, 0.8f, 0), S_vector(0.48f, 0.6f, 0.64f)};
            info->distance = float(s % 200) * 0.05f;
            info->normal = normals[s / 200 % 6];
        }
        return Ptr(hit);
    };
    // A frame's slot 0x18 (SetPosRot, i3d.h calls it by its offset: not among the logged slots), logged, as the inline
    // SetPos and SetRot.
    for (const char *cls : {"I3D_frame", "I3D_object_visual", "I3D_particle_visual", "I3D_projector_visual", "I3D_light",
                            "I3D_camera", "I3D_sound", "I3D_sector", "I3D_dummy", "I3D_target", "I3D_model", "I3D_joint"})
        EngineVtable(cls)[0x18 / 4] = reinterpret_cast<void *>(&FakeSetPosRot);
    // (Part 3b.) The physics module: every slot the logged Hit.
    {
        static void *vtable[64];
        for (void *&slot : vtable)
            slot = reinterpret_cast<void *>(&FakePhysicsHit);
        for (void *&module : g_physicsModule)
            module = new void *(vtable);
        g_answers["GetPhysicsModule"] = [](const std::vector<uint32_t> &) {
            Name(g_physicsModule[g_side], "physics module");
            return Ptr(g_physicsModule[g_side]);
        };
    }
    // A texture loaded keeps its file's name (+0x18, which a particle visual's GetTextureFileName reads through +0x1F0);
    // a particle visual's texture set (+0x1F0), its keys added and removed (0x3C bytes each at +0x1F4, the count +0x1FC),
    // its particles after a tick (+0x220: 0..2 by the sequence).
    {
        const auto vhLoad = g_answers["IGraph::LoadTexture"];
        g_answers["IGraph::LoadTexture"] = [vhLoad](const std::vector<uint32_t> &a) {
            if (g_texturesFail)
                return 0x80004005u;
            const uint32_t r = vhLoad(a);
            if (r == 0 && a[4] && a[1])
                Mut<const char *>(*reinterpret_cast<uint8_t **>(a[4]), 0x18) = Text(reinterpret_cast<const char *>(a[1]));
            return r;
        };
    }
    // (Render states 0x15 and 0x16, flags: the original stores a byte into a stack word and passes the word, its upper
    // bytes the stack's. Shown by the low byte.)
    {
        const auto vhState = g_answers["I3D_particle_visual::SetRenderState"];
        g_answers["I3D_particle_visual::SetRenderState"] = [vhState](const std::vector<uint32_t> &a) {
            if (a[1] != 0x15 && a[1] != 0x16)
                return vhState(a);
            std::vector<uint32_t> low = a;
            low[2] &= 0xFFu;
            return vhState(low);
        };
    }
    g_answers["I3D_particle_visual::SetTexture"] = [](const std::vector<uint32_t> &a) {
        Mut<uint32_t>(reinterpret_cast<uint8_t *>(a[0]), 0x1F0) = a[1];
        return 0u;
    };
    g_answers["I3D_particle_visual::AddKey"] = [](const std::vector<uint32_t> &a) {
        uint8_t *visual = reinterpret_cast<uint8_t *>(a[0]);
        constexpr int MAX = 128;
        if (!At<uint8_t *>(visual, 0x1F4))
            Mut<uint8_t *>(visual, 0x1F4) = Block(0x3C * MAX);
        uint8_t *keys = At<uint8_t *>(visual, 0x1F4);
        int &count = Mut<int>(visual, 0x1FC);
        const int at = int(a[2]) < 0 || int(a[2]) > count ? count : int(a[2]);
        if (count >= MAX)
            return 0u;
        std::memmove(keys + 0x3C * (at + 1), keys + 0x3C * at, size_t(0x3C * (count - at)));
        // (The key passed is an I3D_emitter_key, 0x34 bytes; the visual's records 0x3C.)
        std::memcpy(keys + 0x3C * at, reinterpret_cast<const void *>(a[1]), sizeof(I3D_emitter_key));
        std::memset(keys + 0x3C * at + sizeof(I3D_emitter_key), 0, 0x3C - sizeof(I3D_emitter_key));
        ++count;
        return 0u;
    };
    g_answers["I3D_particle_visual::RemoveKey"] = [](const std::vector<uint32_t> &a) {
        uint8_t *visual = reinterpret_cast<uint8_t *>(a[0]);
        uint8_t *keys = At<uint8_t *>(visual, 0x1F4);
        int &count = Mut<int>(visual, 0x1FC);
        const int at = int(a[1]);
        if (!keys || at < 0 || at >= count)
            return 0u;
        std::memmove(keys + 0x3C * at, keys + 0x3C * (at + 1), size_t(0x3C * (count - at - 1)));
        --count;
        return 0u;
    };
    g_answers["I3D_frame::Tick"] = [](const std::vector<uint32_t> &a) {
        uint8_t *f = reinterpret_cast<uint8_t *>(a[0]);
        if (*reinterpret_cast<void ***>(f) == EngineVtable("I3D_particle_visual"))
            Mut<int>(f, 0x220) = int(NextFake() % 3);
        return 0u;
    };
    // (Part 3.) A quantised write's values (its mask's) and a wheel's debris parameters (velocity, radius, width, weight,
    // +0x1C, +0x20, the moving flag) shown after their calls.
    g_answers["C_NetMessage::WriteQuantized"] = [](const std::vector<uint32_t> &a) {
        std::string s = "  quantized";
        for (int k = 0; k < 3; ++k)
            if (a[3] & (1u << k))
                s += " " + Fl(reinterpret_cast<const float *>(a[1])[k]);
        g_log[g_side].push_back(s);
        return 1u;
    };
    g_answers["C_Debris::SetupWheel"] = [](const std::vector<uint32_t> &a) {
        const uint8_t *q = reinterpret_cast<const uint8_t *>(a[1]);
        g_log[g_side].push_back("  wheel debris " + VN(q, 3) + " " + VN(q + 0x10, 5) + F(" %d", int(At<uint8_t>(q, 0x28))));
        return 0u;
    };
    // (Part 4.) An impulse message's pusher, id 1000: the car itself.
    {
        const auto byIndex = g_answers["C_ActorsModule::GetActor"];
        g_answers["C_ActorsModule::GetActor"] = [byIndex](const std::vector<uint32_t> &a) {
            return g_msgActive && a[1] == 1000 ? Ptr(g_car[g_side]) : byIndex(a);
        };
    }
    // An actor by its net id (C_Car's attackers: Wreck, BlastAround): the world actor with that id (the original's +0x10), else the
    // module's list's.
    {
        const auto byIndex = g_answers["C_ActorsModule::GetActor"];
        g_answers["C_ActorsModule::GetActorById"] = [byIndex](const std::vector<uint32_t> &a) {
            for (const auto &x : W().actors)
                if ((g_side ? At<int>(x.bytes, 0x10) : reinterpret_cast<const C_Actor *>(x.bytes)->m_netId) == int(a[1]))
                    return Ptr(x.bytes);
            return byIndex(a);
        };
    }
    // (Part 4b.) The seat weapons' item definition (g_swDefs, each side's): a vtable of the test's, its GetAmmoItemId.
    for (int side = 0; side < 2; ++side) {
        void **vt = new void *[64];
        for (int k = 0; k < 64; ++k)
            vt[k] = reinterpret_cast<void *>(&StoreUnexpected);
        vt[(side ? 0x18 : PortSlot(&C_ItemDef::GetAmmoItemId)) / 4] = reinterpret_cast<void *>(&DefAmmoItemId);
        *reinterpret_cast<void ***>(g_swDefs[side]) = vt;
    }
    // (Part 4b.) The net objects: FindObject makes one (its vtable the test's), GetProperty its property 1 (made once,
    // its tracks' vtables the test's); the local player's human, the case's.
    g_answers["C_NetReplication::FindObject"] = [](const std::vector<uint32_t> &) {
        uint8_t *object = Block(std::max(sizeof(C_NetObject), size_t(0x80)));
        *reinterpret_cast<void ***>(object) = NetVtable(0);
        Name(object, "net object");
        g_netObjectMade[g_side] = object;
        return Ptr(object);
    };
    g_answers["C_NetObject::GetProperty"] = [](const std::vector<uint32_t> &a) {
        uint8_t *object = reinterpret_cast<uint8_t *>(a[0]);
        if (!object || a[1] != 1)
            return 0u;
        uint8_t *&property = g_netProperty[g_side][object];
        if (!property) {
            property = Block(std::max(sizeof(C_NetProperty), size_t(0x580)));
            Name(property, "net property");
            *reinterpret_cast<void ***>(property + 0x30) = NetVtable(1);
            *reinterpret_cast<void ***>(property + 0xC0) = NetVtable(2);
            Name(property + 0x30, "position track");
            Name(property + 0xC0, "direction track");
        }
        return Ptr(property);
    };
    g_answers["C_NetObject::PopMessage"] = [](const std::vector<uint32_t> &a) {
        if (a[1] || g_popQueue[g_side].empty())
            return 0u;
        uint8_t *msg = g_popQueue[g_side].front();
        g_popQueue[g_side].pop_front();
        return Ptr(msg);
    };
    // A queued seat weapon message's body (QueueMessage logs only its name): the type +0x1C, fromClient +0x2C; the
    // shot's dir +0x30, pos +0x40, seat +0x50, barrel +0x54; a reload's seat +0x30; rounds' rounds +0x30, seat +0x34;
    // ammo's type +0x30, uid +0x34.
    // (The message base's constructor, logged: its fields as the real one (0x0073fb40) sets them, the type +0x1C,
    // sentTo, refCount, age 0.)
    g_answers["C_NetObjectMessage::C_NetObjectMessage"] = [](const std::vector<uint32_t> &a) {
        if (uint8_t *msg = reinterpret_cast<uint8_t *>(a[0])) {
            Mut<int>(msg, 0x1C) = int(a[1]);
            Mut<int>(msg, 0x20) = 0;
            Mut<int>(msg, 0x24) = 0;
            Mut<float>(msg, 0x28) = 0.0f;
        }
        return 0u;
    };
    g_answers["C_NetObject::QueueMessage"] = [](const std::vector<uint32_t> &a) {
        const uint8_t *msg = reinterpret_cast<const uint8_t *>(a[1]);
        if (!msg)
            return 0u;
        // (As the real one: sentTo set, the queue's reference counted.)
        uint8_t *held = reinterpret_cast<uint8_t *>(a[1]);
        Mut<int>(held, 0x20) = int(a[2]);
        ++Mut<int>(held, 0x24);
        const int type = At<int>(msg, 0x1C);
        std::string body = F("queued type %d fromClient %d", type, int(At<uint8_t>(msg, 0x2C)));
        if (type == 0)
            body += " dir " + VectorText(Ptr(msg + 0x30), 3) + " pos " + VectorText(Ptr(msg + 0x40), 3) +
                    F(" seat %d barrel %d", At<int>(msg, 0x50), At<int>(msg, 0x54));
        else if (type == 1)
            body += F(" seat %d", At<int>(msg, 0x30));
        else
            body += F(" %d %d", At<int>(msg, 0x30), At<int>(msg, 0x34));
        g_log[g_side].push_back(body);
        return 0u;
    };
    g_answers["C_NetGame::GetLocalHuman"] = [](const std::vector<uint32_t> &) { return Ptr(g_localHuman[g_side]); };
    // (Part 4.) A message's values while an operation feeds one (else the default answers); the items made (their id
    // +0x10, type +0x0C).
    g_answers["C_BitStream::ReadBits"] = [](const std::vector<uint32_t> &a) {
        return g_msgActive ? MsgBits(int(a[1])) : uint32_t(FakeInt());
    };
    g_answers["C_NetMessage::ReadQuantized"] = [](const std::vector<uint32_t> &a) {
        float *values = reinterpret_cast<float *>(a[1]);
        for (int k = 0; k < 4; ++k)
            if (a[3] & (1u << k))
                values[k] = g_msgActive ? MsgFloat() : 0.0f;
        return 0u;
    };
    g_answers["C_NetMessage::ReadDirection3D"] = [](const std::vector<uint32_t> &a) {
        static const S_vector dirs[] = {S_vector(1, 0, 0), S_vector(0, 1, 0), S_vector(0, 0, -1), S_vector(0.6f, 0, 0.8f)};
        *reinterpret_cast<S_vector *>(a[1]) = dirs[(g_msgActive ? MsgNext() : 0u) % 4];
        return 0u;
    };
    g_answers["C_ItemsModule::CreateItem"] = [](const std::vector<uint32_t> &a) {
        uint8_t *item = Block(0x40);
        Mut<int>(item, 0x0C) = int(a[1]);
        Mut<int>(item, 0x10) = int(a[4]);
        Name(item, F("item %d", int(a[4])));
        return Ptr(item);
    };
    // The particles' handles: 0..3 by the sequence (0 a handle as well).
    g_answers["C_ParticlesModule::Create"] = [](const std::vector<uint32_t> &) { return NextFake() % 4; };
    // The charge's model (C_ItemDef::GetModel, which loads it at its first call): one a case.
    g_answers["C_ItemDef::GetModel"] = [](const std::vector<uint32_t> &) {
        if (!g_chargeModel[g_side])
            g_chargeModel[g_side] = LooseFrame(FRAME_VISUAL, "charge model");
        return Ptr(g_chargeModel[g_side]);
    };
    SetUpMaterials();
    {
        uint8_t *call = OriginalAt<uint8_t *>(O_CP_EXPLOSIVE_ALLOC);
        if (call[0] != 0xE8)
            std::printf("cr_diff: no call at 0x%08x\n", O_CP_EXPLOSIVE_ALLOC);
        const int32_t rel = int32_t(reinterpret_cast<uintptr_t>(&CrExplosiveAlloc) - (reinterpret_cast<uintptr_t>(call) + 5));
        std::memcpy(call + 1, &rel, 4);
    }
    // The original's performance counter and frequency imports.
    for (const auto &x : {std::make_pair(0x0080f1c8u, reinterpret_cast<void *>(&CrQueryPerformanceCounter)),
                          std::make_pair(0x0080f1c4u, reinterpret_cast<void *>(&CrQueryPerformanceFrequency))}) {
        void **slot = OriginalAt<void **>(x.first);
        DWORD old;
        VirtualProtect(slot, 4, PAGE_READWRITE, &old);
        *slot = x.second;
        VirtualProtect(slot, 4, old, &old);
    }
    const struct {
        uint32_t at;
        const void *to;
    } redirects[] = {
        {0x007e53aa, reinterpret_cast<const void *>(&O_dtaOpenWrite)},
        {0x007e5398, reinterpret_cast<const void *>(&O_dtaSeek)},
        {0x007e5392, reinterpret_cast<const void *>(&O_dtaWrite)},
        {0x006e5380, reinterpret_cast<const void *>(&O_TextsGet)},
        {0x00465f00, reinterpret_cast<const void *>(&O_KeeperCtor)},
        {0x00466010, reinterpret_cast<const void *>(&O_KeeperRestore)},
        {0x00466110, reinterpret_cast<const void *>(&O_KeeperUpdate)},
        {0x004c19d0, reinterpret_cast<const void *>(&O_SwCtor)},
        {0x004c1aa0, reinterpret_cast<const void *>(&O_SwDtor)},
        {0x004c1ad0, reinterpret_cast<const void *>(&O_SwInit)},
        {0x004c2380, reinterpret_cast<const void *>(&O_SwStop)},
        {0x004c6620, reinterpret_cast<const void *>(&O_SwRestart)},
        {0x004c3dc0, reinterpret_cast<const void *>(&O_SwFire)},
        {0x004c4010, reinterpret_cast<const void *>(&O_SwPlayShot)},
        {0x004c6270, reinterpret_cast<const void *>(&O_SwReload)},
        {0x004c62e0, reinterpret_cast<const void *>(&O_SwShowReload)},
        {0x004c6560, reinterpret_cast<const void *>(&O_SwSetRounds)},
        {0x004c6660, reinterpret_cast<const void *>(&O_SwSave)},
        {0x004c68b0, reinterpret_cast<const void *>(&O_SwLoad)},
        {0x004c6dd0, reinterpret_cast<const void *>(&O_SwSetGunner)},
        {0x004c6550, reinterpret_cast<const void *>(&O_SwGetRounds)},
        {0x004c57b0, reinterpret_cast<const void *>(&O_SwGetItemDef)},
        {0x004c57d0, reinterpret_cast<const void *>(&O_SwGetItemText)},
        {0x004c5870, reinterpret_cast<const void *>(&O_SwGetAim)},
        {0x004c5800, reinterpret_cast<const void *>(&O_SwGetOrigin)},
        {0x004c6230, reinterpret_cast<const void *>(&O_SwCanAim)},
        {0x004c3b60, reinterpret_cast<const void *>(&O_SwApplyControls)},
        {0x004c6d90, reinterpret_cast<const void *>(&O_SwShowView)},
        {0x004c7670, reinterpret_cast<const void *>(&O_SwC8)},
        {0x004c56a0, reinterpret_cast<const void *>(&O_SwUpdate)},
        {0x004c55e0, reinterpret_cast<const void *>(&O_SwTick)},
        {0x004d1f2c, reinterpret_cast<const void *>(&CrWreckOpenThunk)},
    };
    for (const auto &x : redirects)
        RedirectOriginal(x.at, x.to);
}

}  // namespace H

int main()
{
    using namespace H;
    std::puts("cr_diff: main");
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
        std::printf("cr_diff: no original executable (HD2_ORIGINAL_EXE): nothing to compare with\n");
        return 1;
    }
    _controlfp(0x00020000u, 0x00030000u);                       // _PC_24, _MCW_PC: the game's precision
    if (const char *s = std::getenv("HD2_CR_SEED"))
        g_seed = uint32_t(std::strtoul(s, nullptr, 10)) | 1;
    g_seed2 = (g_seed * 0x9E3779B9u) | 1;
    g_seed3 = (g_seed * 0x85EBCA6Bu) | 1;
    if (const char *s = std::getenv("HD2_VH_FULL_EVERY"))
        g_fullEvery = std::max(1, std::atoi(s));
    if (const char *s = std::getenv("HD2_CR_SHOW"))
        g_vhShow = std::atoi(s) ? std::atoi(s) : 1;
    int cases = std::getenv("HD2_CR_QUICK") ? 300 : 1500;
    if (const char *s = std::getenv("HD2_CR_CASES"))
        cases = std::atoi(s);
    new (&reinterpret_cast<C_game *>(g_portGameBuf)->m_missionName) C_str();
    SetUp();
    SetUpCr();
    {
        const char *cars = std::getenv("HD2_VH_CARS");
        const char *temp = std::getenv("TEMP");
        const std::string dir = cars ? cars : std::string(temp ? temp : ".") + "\\hd2_suites\\inputs\\cars4ds";
        LoadVhModels(dir);
        // (Part 3: the damage models, "dm4ds" beside the cars' folder.)
        std::vector<S_VhModel> carModels;
        carModels.swap(g_vhModels);
        LoadVhModels(dir + "\\..\\dm4ds");
        g_dmModels.swap(g_vhModels);
        g_vhModels.swap(carModels);
        std::printf("cr_diff: %d damage models\n", int(g_dmModels.size()));
    }
    if (g_vhModels.empty()) {
        std::printf("cr_diff: no car models (HD2_VH_CARS, or the suites' inputs\\cars4ds)\n");
        return 1;
    }
    {
        const char *params = std::getenv("HD2_VH_PARAMS");
        const char *temp = std::getenv("TEMP");
        LoadVhParams(params ? params : std::string(temp ? temp : ".") + "\\hd2_suites\\inputs\\carbins");
    }
    SetUpCarTables();
    SetUpCrEffects();
    // (Not a block with a tyre id tables\tyres.bin lacks: as vh_diff.)
    g_vhParams.erase(std::remove_if(g_vhParams.begin(), g_vhParams.end(),
                                    [](const S_VhParams &p) {
                                        for (int a = 0; a < VEHICLE_AXLES; ++a) {
                                            bool known = false;
                                            for (const S_TyreType &type : g_tyreTypes)
                                                known = known || type.id == p.params.axleTyreType[a];
                                            if (!known)
                                                return true;
                                        }
                                        return false;
                                    }),
                     g_vhParams.end());
    SetMission("AFRICA1");
    DuplicateHandle(GetCurrentProcess(), GetCurrentThread(), GetCurrentProcess(), &g_mainThread, 0, FALSE, DUPLICATE_SAME_ACCESS);
    CreateThread(nullptr, 0, Watchdog, nullptr, 0, nullptr);
    const bool firstFail = std::getenv("HD2_CR_FIRST_FAIL") != nullptr;
    for (int n = 0; n < cases && !(firstFail && failures); ++n)
        RunCrCase(RandomCrCase());
    std::string ops;
    for (int i = 0; i < CR_KINDS; ++i)
        ops += F("%s%s %d", i ? ", " : "", CR_KIND_NAMES[i], g_crOpCounts[i]);
    std::printf("cr_diff: %d cases (%s), %d car models, %d calls logged, %d skipped (overruns), %d stopped (tyre tables), %d checks, "
                "%d failures\n",
                g_crCases, ops.c_str(), int(g_vhModels.size()), g_calls[0], g_overruns, g_crTyreStops, checks, failures);
    return failures != 0;
}

