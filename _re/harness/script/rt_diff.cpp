// Melee tracker route part 1: the meleeTracker's route around parked cars (C_MeleeTrackerAI::RouteAroundCars and its
// helpers, game/melee_tracker_route.cpp; the original's 0x005c9080..0x005ca5a0) against the original executable's.
// cmd_diff.cpp's world, fakes and call logger are included (CMD_DIFF_NO_MAIN); the route's calls go through rt_calls.s /
// rt_calls.inc (gen_cmd_calls.py rt): the car's IsCheckpointMarked and GetFootprint answered from the case on both sides
// (logged by the answers: the original pushes the checkpoint's word with a leftover above it). The port's source is
// included here (its helpers are the file's own): the mutation runner rebuilds this file in its place (MUT_WRAPPER
// rt_diff.cpp).
//
// Each case builds the same world on each side (cmd_diff's): one to three parked cars in the car list (each a BODY frame
// turned, now and then tilted or scaled, its footprint and the checkpoints it marked), a meleeTracker on a frame of its
// own with the full AI's controller, and the controller's path: waypoints of the test's pool (the original's
// AllocMeleeTrackerWaypoint and ReleaseMeleeTrackerWaypoint sent to the test's, as the port's are), runs of them over
// the cars' checkpoints (CHECKPOINT_FLAG_CAR_0200) placed about the footprints (inside, outside, on their sides and
// corners), the array's spare room; now and then a car straight on the axes with legs at exact places (RandomRtCase's
// modes: ties, sides' lines, zero and unit distances). Then RouteAroundCars once or twice (the tracker moved between,
// now and then). The original's fifth corner (WalkCorners going up from side 7; the port's Fix) is not compared. After
// each the answer, every call made (the marks asked, the waypoints made and released) and the path (every waypoint's
// fields, the array's size and room) are compared. MinGW; build_rt.bat; runs rt_diff.exe ("rt_diff: N checks, 0
// failures"). Env: HD2_RT_CASES (default 1,500; HD2_RT_QUICK: 300), HD2_RT_SEED, HD2_RT_SHOW (1: the port's lines; 2:
// both), HD2_RT_ONLY (the case shown).
#define HARNESS_NAME "rt_diff"
#define CMD_CALLS_INC "rt_calls.inc"
#define CMD_DIFF_NO_MAIN
#include "cmd_diff.cpp"

#include <functional>

#define private public
#define protected public
#include "game/melee_tracker_route.cpp"
#undef protected
#undef private

// ---- the port's side of what the route calls and the test provides ----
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
// (LS3DF.dll's own, as the original imports them.)
bool __stdcall S_matrix::Inverse(const S_matrix &src)
{
    using T = uint32_t(__stdcall *)(S_matrix *, const S_matrix &);
    static const T inverse = reinterpret_cast<T>(reinterpret_cast<void *>(Ls3df("?Inverse@S_matrix@@QAG_NABU1@@Z")));
    return (inverse(this, src) & 0xFF) != 0;
}
S_vector &__stdcall S_vector::operator*=(const S_matrix &m)
{
    using T = S_vector &(__stdcall *)(S_vector *, const S_matrix &);
    static const T mul = reinterpret_cast<T>(reinterpret_cast<void *>(Ls3df("??XS_vector@@QAGAAU0@ABUS_matrix@@@Z")));
    return mul(this, m);
}
std::vector<C_Car *> g_cars;

// The waypoints, the test's on both sides (the original's pool functions sent here): made zeroed, filled as the
// original's AllocMeleeTrackerWaypoint (0x005ce4c0) fills them; released ones logged and kept to the case's end.
namespace H {
std::vector<S_AIWaypoint *> g_rtWaypoints[2];           // (every one made this case: freed at its end)
// (The w of a waypoint the route made is not shown: the original's corners and path ends carry a stack word there. The
// step's, the tracker's w, is compared on its own: StepWText.)
std::string WaypointText(const S_AIWaypoint *w)
{
    const bool own = w->checkpoint == -1;
    return F("[%d %04x %d %s (%s %s %s %s) (%s %s %s %s)]", w->checkpoint, unsigned(w->flags), int(w->type),
             FloatText(w->radius).c_str(), FloatText(w->pos.x).c_str(), FloatText(w->pos.y).c_str(),
             FloatText(w->pos.z).c_str(), own ? "?" : FloatText(w->pos.w).c_str(), FloatText(w->pos2.x).c_str(),
             FloatText(w->pos2.y).c_str(), FloatText(w->pos2.z).c_str(), own ? "?" : FloatText(w->pos2.w).c_str());
}
int g_rtSteps;                                          // (the original's steps this call: its Alloc's return address)
// The original's blocks from _aligned_malloc are filled with this NaN: a waypoint made from it is the original's fifth
// corner (WalkCorners going up from side 7 pushes corner 4, past the array: uninitialised heap in the game; the port's
// Fix makes it corner 0). Such a case is not compared (counted).
constexpr uint32_t RT_UNSET = 0x7FC0DEADu;
bool g_rtFifthCorner;
int g_rtFifthCorners;
S_AIWaypoint *NewWaypoint()
{
    auto *w = static_cast<S_AIWaypoint *>(_aligned_malloc(sizeof(S_AIWaypoint), 16));
    std::memset(static_cast<void *>(w), 0, sizeof(S_AIWaypoint));
    g_rtWaypoints[g_side].push_back(w);
    return w;
}
S_AIWaypoint *MakeRtWaypoint(int checkpoint, const S_vector4 &pos, uint32_t flags, uint32_t type, uint32_t radiusByte)
{
    S_AIWaypoint *w = NewWaypoint();
    w->checkpoint = checkpoint;
    w->pos = pos;
    w->pos2 = pos;
    w->flags = uint16_t(flags);
    w->type = uint8_t(type);
    w->radius = float(radiusByte & 0xFF) * 0.0625f;
    if (*g_case)
        g_log[g_side].push_back("Alloc " + WaypointText(w));
    return w;
}
void ReleaseRtWaypoint(S_AIWaypoint *w)
{
    if (*g_case)
        g_log[g_side].push_back("Release " + (w ? WaypointText(w) : std::string("null")));
}
}  // namespace H
S_AIWaypoint *AllocMeleeTrackerWaypoint(int checkpoint, const S_vector4 &pos, uint16_t flags, uint8_t type,
                                        uint8_t radiusByte)
{
    return H::MakeRtWaypoint(checkpoint, pos, flags, type, radiusByte);
}
void ReleaseMeleeTrackerWaypoint(S_AIWaypoint *waypoint) { H::ReleaseRtWaypoint(waypoint); }

namespace H {

#define OT __attribute__((thiscall))
int __cdecl O_Atexit(void *) { return 0; }
S_AIWaypoint *OT O_Alloc(void *, int checkpoint, const S_vector4 *pos, uint32_t flags, uint32_t type, uint32_t radius)
{
    if (__builtin_return_address(0) == reinterpret_cast<void *>(0x005c91e8))
        ++g_rtSteps;
    uint32_t bits[3];
    std::memcpy(bits, pos, 12);
    if (bits[0] == RT_UNSET || bits[1] == RT_UNSET || bits[2] == RT_UNSET)
        g_rtFifthCorner = true;
    return MakeRtWaypoint(checkpoint, *pos, flags, type, radius);
}
void OT O_Release(void *, S_AIWaypoint *w) { ReleaseRtWaypoint(w); }
// (The original's _aligned_malloc and _aligned_free: its own CRT's heap, never set up here; the test's instead.)
void *__cdecl O_AlignedMalloc(size_t size, size_t align)
{
    void *p = _aligned_malloc(size ? size : 1, align);
    for (size_t i = 0; i + 4 <= size; i += 4)
        std::memcpy(static_cast<uint8_t *>(p) + i, &RT_UNSET, 4);
    return p;
}
void __cdecl O_AlignedFree(void *p) { _aligned_free(p); }

constexpr uint32_t O_ROUTE = 0x005ca5a0, O_NEW = 0x007e566f, O_DELETE = 0x007e2120;
constexpr uint32_t O_CARS = 0x0089bd34;                 // the original's car list (an MSVC6 vector: +4 begin)
using T_Route = uint32_t(OT *)(void *);
using T_New = void *(__cdecl *)(size_t);
using T_Delete = void(__cdecl *)(void *);

// ---- one case ----
struct S_RtCar {
    float rows[4][3];                                   // the BODY frame's matrix (right, up, ahead, place)
    float min[2], max[2];                               // the footprint GetFootprint answers (x, z)
    float height;                                       // the car's position's y
    std::vector<int> marks;                             // the checkpoints it marked
};
struct S_RtWaypoint {
    int checkpoint = 0;
    S_vector4 pos, pos2;
    uint16_t flags = 0;
    uint8_t type = 0, radius = 0;
};
struct S_RtCase {
    std::vector<S_RtCar> cars;
    std::vector<S_RtWaypoint> path;
    int room = 0;                                       // the array's spare room
    float tracker[4][4];                                // the tracker frame's matrix
    int calls = 1;
    bool move = false;                                  // (the tracker moved before the second call)
    float moved[3] = {};
};
int g_rtCases, g_rtCalls, g_rtChanged;

float Quarter(float lo, float hi) { return float(I(int(lo * 4), int(hi * 4))) * 0.25f; }

// A car's frame: turned about y (now and then a right angle exactly, the sides then along the axes), now and then
// tilted about x, now and then scaled.
void CarMatrix(S_RtCar &car)
{
    static const float yaws[] = {0.0f, 90.0f, 180.0f, 270.0f, 30.0f, 45.0f, -60.0f, 135.0f};
    float yaw = P(0.6) ? yaws[I(0, 7)] : float(I(-180, 180));
    const float rad = yaw * 0.017453292f;
    float c = std::cos(rad), s = std::sin(rad);
    if (yaw == 0.0f || yaw == 180.0f)
        s = 0.0f;
    if (yaw == 90.0f || yaw == 270.0f)
        c = 0.0f;
    if (yaw == 180.0f)
        c = -1.0f;
    if (yaw == 270.0f)
        s = -1.0f;
    float r[3][3] = {{c, 0.0f, -s}, {0.0f, 1.0f, 0.0f}, {s, 0.0f, c}};
    if (P(0.3)) {                                       // (tilted)
        const float t = float(I(-35, 35)) * 0.017453292f, tc = std::cos(t), ts = std::sin(t);
        for (int i = 0; i < 3; ++i) {
            const float y = r[i][1], z = r[i][2];
            r[i][1] = y * tc - z * ts;
            r[i][2] = y * ts + z * tc;
        }
    }
    if (P(0.1)) {                                       // (scaled)
        const float k = P(0.5) ? 2.0f : 0.5f;
        for (int i = 0; i < 3; ++i)
            for (int j = 0; j < 3; ++j)
                r[i][j] *= k;
    }
    for (int i = 0; i < 3; ++i)
        for (int j = 0; j < 3; ++j)
            car.rows[i][j] = r[i][j];
    car.rows[3][0] = Quarter(-30.0f, 30.0f);
    car.rows[3][1] = P(0.5) ? 0.0f : Quarter(-3.0f, 3.0f);
    car.rows[3][2] = Quarter(-30.0f, 30.0f);
}
// A point of the car's space (x, z) in the world (y: the car's height or about).
S_vector ToWorld(const S_RtCar &car, float x, float y, float z)
{
    S_vector v;
    for (int j = 0; j < 3; ++j)
        (&v.x)[j] = x * car.rows[0][j] + y * car.rows[1][j] + z * car.rows[2][j] + car.rows[3][j];
    return v;
}
// A place about the footprint (the route's: x 0.85): inside, a hair in or out, on a side, a corner, near, far.
void AboutFootprint(const S_RtCar &car, float &x, float &z, int where)
{
    const float minX = car.min[0] * 0.85f, maxX = car.max[0] * 0.85f, minZ = car.min[1] * 0.85f, maxZ = car.max[1] * 0.85f;
    switch (where) {
    case 0:                                             // inside
        x = minX + (maxX - minX) * float(I(1, 15)) / 16.0f;
        z = minZ + (maxZ - minZ) * float(I(1, 15)) / 16.0f;
        break;
    case 1: {                                           // on a side or a corner exactly
        const float xs[] = {minX, maxX, x}, zs[] = {minZ, maxZ, z};
        x = P(0.5) ? xs[I(0, 1)] : minX + (maxX - minX) * float(I(0, 8)) / 8.0f;
        z = P(0.5) ? zs[I(0, 1)] : minZ + (maxZ - minZ) * float(I(0, 8)) / 8.0f;
        break;
    }
    case 2:                                             // ahead or behind the car, near
        x = Quarter(minX - 2.0f, maxX + 2.0f);
        z = P(0.5) ? maxZ + Quarter(0.25f, 5.0f) : minZ - Quarter(0.25f, 5.0f);
        break;
    case 3:                                             // beside it
        x = P(0.5) ? maxX + Quarter(0.25f, 4.0f) : minX - Quarter(0.25f, 4.0f);
        z = Quarter(minZ - 1.0f, maxZ + 1.0f);
        break;
    default:                                            // anywhere about, or far
        x = Quarter(-8.0f, 8.0f) * (P(0.1) ? 10.0f : 1.0f);
        z = Quarter(-8.0f, 8.0f) * (P(0.1) ? 10.0f : 1.0f);
        break;
    }
}

S_RtCase RandomRtCase()
{
    S_RtCase c;
    const int cars = P(0.6) ? 1 : I(2, 3);
    std::vector<int> ids;
    for (int n = 0; n < 40; ++n)
        ids.push_back(1 + n * 7 + I(0, 6));
    for (int k = 0; k < cars; ++k) {
        S_RtCar car;
        CarMatrix(car);
        car.min[0] = -Quarter(0.5f, 1.75f);
        car.max[0] = P(0.7) ? -car.min[0] : Quarter(0.5f, 1.75f);
        car.min[1] = -Quarter(1.0f, 3.5f);
        car.max[1] = P(0.7) ? -car.min[1] : Quarter(1.0f, 3.5f);
        if (P(0.03))                                    // (a footprint off the frame's place)
            car.min[0] = car.max[0] * 0.25f;
        car.height = car.rows[3][1] + (P(0.6) ? 0.0f : Quarter(-1.0f, 1.0f));
        c.cars.push_back(car);
    }
    // The path: before the run, the run (over the checkpoints the car marked), after it; now and then a second run.
    const int target = I(0, cars - 1);
    const S_RtCar &car = c.cars[size_t(target)];
    const int before = P(0.3) ? 0 : I(1, 3), run = P(0.1) ? 0 : I(1, 5), after = P(0.25) ? 0 : I(1, 3);
    const int total = P(0.04) ? 0 : before + run + after;
    int legStyle = I(0, 4);
    float lastX = 0.0f, lastZ = 0.0f;
    for (int i = 0; i < total; ++i) {
        S_RtWaypoint w;
        w.checkpoint = ids[size_t(i)];
        const bool inRun = i >= before && i < before + run;
        float x = lastX, z = lastZ;
        int where;
        if (inRun)
            where = P(0.5) ? 0 : I(0, 4);
        else if (i < before)
            where = legStyle == 4 ? I(0, 4) : (P(0.7) ? 2 : 3);
        else
            where = legStyle == 4 ? I(0, 4) : (P(0.7) ? 2 : 3);
        if (P(0.08) && i > 0) {
            // (the same place again: a leg of no length)
        } else {
            AboutFootprint(car, x, z, where);
        }
        // (A leg along a side's direction: the same x or z as the last.)
        if (i > 0 && P(0.1))
            (P(0.5) ? x : z) = P(0.5) ? lastX : lastZ;
        lastX = x;
        lastZ = z;
        const float y = car.height + (P(0.7) ? 0.0f : Quarter(-1.0f, 1.0f));
        const S_vector p = ToWorld(car, x, 0.0f, z);
        w.pos = S_vector4{p.x, P(0.5) ? y : p.y, p.z, P(0.9) ? 1.0f : 0.0f};
        w.pos2 = P(0.8) ? w.pos : S_vector4{Quarter(-9, 9), Quarter(-9, 9), Quarter(-9, 9), 1.0f};
        static const uint16_t others[] = {0, 0, 0, 0x0001, 0x0004, 0x0010, 0x0800, 0x2000, 0x0400};
        w.flags = others[I(0, 8)];
        if (inRun || (P(0.05)))
            w.flags |= CHECKPOINT_FLAG_CAR_0200;
        if (i < 2 && P(0.04))
            w.flags |= 0x1000;                          // (a step or a corner of the route's own)
        w.type = uint8_t(I(0, 5));
        w.radius = uint8_t(I(0, 40));
        c.path.push_back(w);
    }
    // The marks: the run's checkpoints on the target car (now and then one missing), others on the others.
    for (int k = 0; k < cars; ++k) {
        S_RtCar &m = c.cars[size_t(k)];
        for (int i = 0; i < total; ++i) {
            const bool flagged = (c.path[size_t(i)].flags & CHECKPOINT_FLAG_CAR_0200) != 0;
            const bool mark = k == target ? (flagged ? !P(0.04) : P(0.2)) : (flagged ? P(0.35) : P(0.1));
            if (mark)
                m.marks.push_back(c.path[size_t(i)].checkpoint);
        }
        for (int n = I(0, 3); n > 0; --n)
            m.marks.push_back(ids[size_t(I(0, 39))]);
        for (int n = int(m.marks.size()); n > 1; --n)
            std::swap(m.marks[size_t(n - 1)], m.marks[size_t(I(0, n - 1))]);
    }
    c.room = P(0.4) ? 0 : I(1, 3);
    // The tracker: near the path's start, on the footprint now and then (it steps off), on a side exactly.
    float tx = 0.0f, tz = 0.0f;
    const int where = P(0.2) ? 0 : P(0.08) ? 1 : P(0.5) ? 2 : I(2, 4);
    AboutFootprint(car, tx, tz, where);
    const S_vector t = ToWorld(car, tx, 0.0f, tz);
    std::memset(c.tracker, 0, sizeof c.tracker);
    const float yaw = float(I(0, 359)) * 0.017453292f;
    c.tracker[0][0] = std::cos(yaw);
    c.tracker[0][2] = -std::sin(yaw);
    c.tracker[1][1] = 1.0f;
    c.tracker[2][0] = std::sin(yaw);
    c.tracker[2][2] = std::cos(yaw);
    c.tracker[3][0] = t.x;
    c.tracker[3][1] = car.height + (P(0.4) ? 0.0f : Quarter(-3.0f, 3.0f));
    c.tracker[3][2] = t.z;
    static const float ws[] = {1.0f, 1.0f, 1.0f, 0.5f, 0.0f, 2.0f};
    c.tracker[3][3] = ws[I(0, 5)];
    // Now and then the car straight on the axes at the world's x and z 0 (its space the world's but for y: exact) and
    // the run's legs at places known exactly (the run's first two waypoints and the one before):
    // 0: along x at a z inside the footprint, the second leg crossing the min x side (or both), the tracker at the
    //    crossing or 1 m from it (the distances' 0 and exactly-1 squares);
    // 1: a leg of 2e-9 m first (shorter than the normalisation's 1e-8);
    // 2, 3: along the max z side's line, the max x side's (no crossing: strictly between the corners);
    // 4: a leg of length 1 crossing the min x side;
    // 5: the footprint even about the frame, the legs along x at z 0 from the max x side, the tracker at its crossing
    //    (both ways round as long);
    // 6: the same along z at x 0 from the min z side, the tracker 5 m off the middle (both crossings as near; along x
    //    the original's walk would go up from side 7: not compared).
    if (total > 0 && before >= 1 && run >= 2 && P(0.15)) {
        S_RtCar &a = c.cars[size_t(target)];
        for (int i = 0; i < 3; ++i)
            for (int j = 0; j < 3; ++j)
                a.rows[i][j] = i == j ? 1.0f : 0.0f;
        a.rows[3][0] = 0.0f;
        a.rows[3][2] = 0.0f;
        const int mode = I(0, 6);
        if (mode >= 5) {
            a.min[0] = -a.max[0];
            a.min[1] = -a.max[1];
        }
        const float minX = a.min[0] * 0.85f, maxX = a.max[0] * 0.85f, minZ = a.min[1] * 0.85f, maxZ = a.max[1] * 0.85f;
        const float wz = mode >= 5 ? 0.0f : Quarter(-0.75f, 0.75f);   // (the footprint reaches past +-0.85 in z)
        const float y = a.rows[3][1];
        auto at = [&](int i, float x, float z) {
            S_RtWaypoint &w = c.path[size_t(i)];
            w.pos = S_vector4{x, y, z, 1.0f};
            w.pos2 = w.pos;
        };
        float tx = minX - 0.3f, tz = wz + (P(0.5) ? 0.0f : 1.0f);
        switch (mode) {
        case 1:
            at(before - 1, 0.0f, minZ - 2.0f);
            at(before, 2e-9f, minZ - 2.0f);
            break;
        case 2:
            at(before - 1, -6.0f, maxZ);
            at(before, -4.0f, maxZ);
            at(before + 1, 4.0f, maxZ);
            break;
        case 3:
            at(before - 1, maxX, -6.0f);
            at(before, maxX, -4.0f);
            at(before + 1, maxX, 4.0f);
            tx = maxX;
            tz = -7.0f;
            break;
        case 4:
            at(before - 1, -6.0f, wz);
            at(before, -1.0f, wz);
            at(before + 1, 0.0f, wz);
            break;
        case 5:
            at(before - 1, 6.0f, 0.0f);
            at(before, 4.0f, 0.0f);
            at(before + 1, -4.0f, 0.0f);
            tx = 0.3f + maxX;
            tz = 0.0f;
            break;
        case 6:
            at(before - 1, 0.0f, -6.0f);
            at(before, 0.0f, -4.0f);
            at(before + 1, 0.0f, 4.0f);
            tx = 5.0f;
            tz = 0.0f;
            break;
        default:
            at(before - 1, -6.0f, wz);
            at(before, -4.0f, wz);
            at(before + 1, P(0.5) ? 0.0f : 4.0f, wz);
            break;
        }
        c.tracker[3][0] = tx;
        c.tracker[3][1] = y;
        c.tracker[3][2] = tz;
    }
    c.calls = P(0.3) ? 2 : 1;
    c.move = c.calls == 2 && P(0.5);
    if (c.move) {
        float mx = 0.0f, mz = 0.0f;
        AboutFootprint(car, mx, mz, I(0, 4));
        const S_vector m = ToWorld(car, mx, 0.0f, mz);
        c.moved[0] = m.x;
        c.moved[1] = c.tracker[3][1];
        c.moved[2] = m.z;
    }
    return c;
}

// ---- the case on one side ----
struct S_RtBuilt {
    uint8_t *ai = nullptr, *tracker = nullptr, *frame = nullptr;
    std::vector<uint8_t *> cars;
    std::vector<uint8_t *> bodies;
    std::vector<std::vector<int>> marks;
    std::vector<const S_RtCar *> defs;
    S_AIWaypoint **buffer = nullptr;                    // (the path's array as built: freed by its side's delete)
};
S_RtBuilt g_rtBuilt[2];

void SetMatrix(uint8_t *frame, const float (*rows)[3], float w)
{
    I3D_frame *f = AsFrame(frame);
    f->m_localMatrix.Identity();
    for (int i = 0; i < 4; ++i)
        for (int j = 0; j < 3; ++j)
            f->m_localMatrix.m[i][j] = rows[i][j];
    f->m_localMatrix.m[3][3] = w;
    f->m_frameFlags = FRMFLAGS_LMATRIX_VALID | FRMFLAGS_ROT_VALID;
}
void BuildRt(const S_RtCase &c)
{
    S_RtBuilt &b = g_rtBuilt[g_side];
    b = S_RtBuilt();
    const bool o = g_side != 0;
    // The cars: blocks (the route reads the position's y: +0x30 on the original's, the port's C_Actor's), BODY frames.
    for (size_t k = 0; k < c.cars.size(); ++k) {
        const S_RtCar &d = c.cars[k];
        uint8_t *car = Block(ActorBytes(ACTOR_CAR));
        Name(car, F("car%d", int(k)));
        uint8_t *body = NewFrame(FRAME_DUMMY, F("body%d", int(k)));
        SetMatrix(body, d.rows, 1.0f);
        S_vector4 &p = o ? *reinterpret_cast<S_vector4 *>(car + 0x30) : reinterpret_cast<C_Actor *>(car)->m_position;
        p = S_vector4{d.rows[3][0], d.height, d.rows[3][2], 1.0f};
        b.cars.push_back(car);
        b.bodies.push_back(body);
        b.marks.push_back(d.marks);
        b.defs.push_back(&d);
    }
    // The meleeTracker and its frame (the original's +0x20; the port's C_Actor's).
    b.frame = NewFrame(FRAME_DUMMY, "tracker");
    float rows[4][3];
    for (int i = 0; i < 4; ++i)
        for (int j = 0; j < 3; ++j)
            rows[i][j] = c.tracker[i][j];
    SetMatrix(b.frame, rows, c.tracker[3][3]);
    b.tracker = Block(ActorBytes(ACTOR_MELEE_TRACKER));
    Name(b.tracker, "tracker");
    if (o) {
        *reinterpret_cast<int *>(b.tracker + 0x18) = ACTOR_MELEE_TRACKER;
        *reinterpret_cast<uint8_t **>(b.tracker + 0x20) = b.frame;
    } else {
        reinterpret_cast<C_Actor *>(b.tracker)->m_type = ACTOR_MELEE_TRACKER;
        reinterpret_cast<C_Actor *>(b.tracker)->m_frame = AsFrame(b.frame);
    }
    // The controller (the layouts are the same: the tracker +0x10, the path's array +0x78 / +0x7C / +0x80).
    b.ai = Block(0x100);
    Name(b.ai, "controller");
    *reinterpret_cast<uint8_t **>(b.ai + 0x10) = b.tracker;
    const size_t n = c.path.size(), cap = n + size_t(c.room);
    S_AIWaypoint **buffer = nullptr;
    if (cap) {
        buffer = static_cast<S_AIWaypoint **>(o ? OriginalAt<T_New>(O_NEW)(cap * 4) : operator new(cap * 4));
        for (size_t i = 0; i < n; ++i) {
            const S_RtWaypoint &d = c.path[i];
            S_AIWaypoint *w = NewWaypoint();
            w->checkpoint = d.checkpoint;
            w->pos = d.pos;
            w->pos2 = d.pos2;
            w->flags = d.flags;
            w->type = d.type;
            w->radius = float(d.radius) * 0.0625f;
            buffer[i] = w;
        }
    }
    b.buffer = buffer;
    *reinterpret_cast<S_AIWaypoint ***>(b.ai + 0x78) = buffer;
    *reinterpret_cast<S_AIWaypoint ***>(b.ai + 0x7C) = buffer ? buffer + n : nullptr;
    *reinterpret_cast<S_AIWaypoint ***>(b.ai + 0x80) = buffer ? buffer + cap : nullptr;
    // The car list.
    if (o) {
        uint8_t **list = reinterpret_cast<uint8_t **>(Block(4 * (b.cars.size() + 1)));
        for (size_t k = 0; k < b.cars.size(); ++k)
            list[k] = b.cars[k];
        uint32_t *v = OriginalAt<uint32_t *>(O_CARS);
        v[1] = reinterpret_cast<uint32_t>(list);
        v[2] = reinterpret_cast<uint32_t>(list + b.cars.size());
        v[3] = v[2];
    } else {
        g_cars.clear();
        for (uint8_t *car : b.cars)
            g_cars.push_back(reinterpret_cast<C_Car *>(car));
    }
}
void FreeRt()
{
    S_RtBuilt &b = g_rtBuilt[g_side];
    S_AIWaypoint **now = *reinterpret_cast<S_AIWaypoint ***>(b.ai + 0x78);
    if (now) {
        if (g_side)
            OriginalAt<T_Delete>(O_DELETE)(now);
        else
            operator delete(now);
    }
    for (S_AIWaypoint *w : g_rtWaypoints[g_side])
        _aligned_free(w);
    g_rtWaypoints[g_side].clear();
    if (g_side) {
        uint32_t *v = OriginalAt<uint32_t *>(O_CARS);
        v[1] = v[2] = v[3] = 0;
    } else {
        g_cars.clear();
    }
}

int CarIndex(uint32_t car)
{
    const S_RtBuilt &b = g_rtBuilt[g_side];
    for (size_t k = 0; k < b.cars.size(); ++k)
        if (reinterpret_cast<uint32_t>(b.cars[k]) == car)
            return int(k);
    return -1;
}
void SetUpRtAnswers()
{
    g_extraQuiet.insert("C_Car::IsCheckpointMarked");
    g_extraQuiet.insert("C_Car::GetFootprint");
    // (The checkpoint's low half: the original pushes the waypoint's word, a leftover above it.)
    g_answers["C_Car::IsCheckpointMarked"] = [](const std::vector<uint32_t> &a) {
        const int k = CarIndex(a[0]);
        const uint16_t checkpoint = uint16_t(a[1]);
        bool marked = false;
        if (k >= 0)
            for (int m : g_rtBuilt[g_side].marks[size_t(k)])
                marked = marked || uint16_t(m) == checkpoint;
        if (*g_case)
            g_log[g_side].push_back(F("IsCheckpointMarked car%d %d -> %d", k, int(checkpoint), int(marked)));
        return uint32_t(marked);
    };
    g_answers["C_Car::GetFootprint"] = [](const std::vector<uint32_t> &a) {
        const int k = CarIndex(a[0]);
        if (*g_case)
            g_log[g_side].push_back(F("GetFootprint car%d", k));
        if (k < 0)
            return 0u;
        const S_RtBuilt &b = g_rtBuilt[g_side];
        const S_RtCar &d = *b.defs[size_t(k)];
        *reinterpret_cast<uint8_t **>(a[1]) = b.bodies[size_t(k)];
        reinterpret_cast<float *>(a[2])[0] = d.min[0];
        reinterpret_cast<float *>(a[2])[1] = d.min[1];
        reinterpret_cast<float *>(a[3])[0] = d.max[0];
        reinterpret_cast<float *>(a[3])[1] = d.max[1];
        return 0u;
    };
}

std::string PathText()
{
    const S_RtBuilt &b = g_rtBuilt[g_side];
    S_AIWaypoint *const *first = *reinterpret_cast<S_AIWaypoint *const *const *>(b.ai + 0x78);
    S_AIWaypoint *const *last = *reinterpret_cast<S_AIWaypoint *const *const *>(b.ai + 0x7C);
    S_AIWaypoint *const *cap = *reinterpret_cast<S_AIWaypoint *const *const *>(b.ai + 0x80);
    std::string s = F("path %d room %d:", first ? int(last - first) : 0, first ? int(cap - last) : 0);
    for (S_AIWaypoint *const *p = first; p && p != last; ++p)
        s += " " + WaypointText(*p);
    return s;
}

volatile DWORD g_caseStart;
DWORD WINAPI Watchdog(void *)
{
    for (;;) {
        Sleep(1000);
        const DWORD start = g_caseStart;
        if (start && GetTickCount() - start > 60000) {
            std::printf("rt_diff: HANG in %s (%s)\n", g_current.c_str(), g_case);
            std::fflush(stdout);
            ExitProcess(4);
        }
    }
}
int g_rtShow;
void RunRtCase(const S_RtCase &c)
{
    g_caseStart = GetTickCount();
    ++g_rtCases;
    g_holdFrees = true;
    g_current = F("case %d", g_rtCases);
    const uint32_t worldSeed = U32(), fakeBase = U32();
    S_Result r;
    bool stepped[2] = {};
    g_rtFifthCorner = false;
    for (int side = 1; side >= 0; --side) {
        g_side = side;
        FreeWorld(side);
        BuildWorld(side, worldSeed);
        g_case = "";
        BuildRt(c);
        g_fakeBase = fakeBase;
        g_fakeCount = 0;
        g_log[side].clear();
        std::vector<std::string> &out = side ? r.orig : r.port;
        g_case = SIDE_NAMES[side];
        out.push_back(PathText());
        for (int k = 0; k < c.calls; ++k) {
            if (k == 1 && c.move) {
                I3D_frame *f = AsFrame(g_rtBuilt[side].frame);
                f->m_localMatrix.m[3][0] = c.moved[0];
                f->m_localMatrix.m[3][1] = c.moved[1];
                f->m_localMatrix.m[3][2] = c.moved[2];
                f->m_frameFlags &= ~uint32_t(FRMFLAGS_WMATRIX_VALID);
                out.push_back("moved");
            }
            ++g_rtCalls;
            if (side)
                g_rtSteps = 0;
            uint8_t *ai = g_rtBuilt[side].ai;
            const uint32_t answer = side ? OriginalAt<T_Route>(O_ROUTE)(ai) & 0xFF
                                         : uint32_t(reinterpret_cast<C_MeleeTrackerAI *>(ai)->RouteAroundCars());
            out.push_back(F("RouteAroundCars -> %d", int(answer)));
            for (const std::string &s : g_log[side])
                out.push_back("  call " + s);
            g_log[side].clear();
            out.push_back("  " + PathText());
            // (The step's w: the first waypoint's, when the original stepped off the car.)
            if (side)
                stepped[k] = g_rtSteps != 0;
            S_AIWaypoint *const *first = *reinterpret_cast<S_AIWaypoint *const *const *>(ai + 0x78);
            if (stepped[k] && first)
                out.push_back("  step w " + FloatText(first[0]->pos.w) + " " + FloatText(first[0]->pos2.w));
        }
        g_case = "";
        FreeRt();
        g_log[side].clear();
    }
    if (r.port.back().substr(2) != r.port.front())
        ++g_rtChanged;
    static const int only = std::getenv("HD2_RT_ONLY") ? std::atoi(std::getenv("HD2_RT_ONLY")) : 0;
    if (g_rtShow && (!only || only == g_rtCases)) {
        std::printf("%s\n", g_current.c_str());
        for (const std::string &s : r.port)
            std::printf("  %s\n", s.c_str());
        if (g_rtShow == 2)
            for (const std::string &s : r.orig)
                std::printf("  orig: %s\n", s.c_str());
    }
    if (g_rtFifthCorner)
        ++g_rtFifthCorners;
    else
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

void SetUpRt()
{
    SetUpCmd();
    SetUpRtAnswers();
    const struct {
        uint32_t at;
        const void *to;
    } redirects[] = {
        {0x007e52d8, reinterpret_cast<const void *>(&O_dbgPrintf)},
        {0x007e562e, reinterpret_cast<const void *>(&O_Atexit)},
        {0x005ce4c0, reinterpret_cast<const void *>(&O_Alloc)},
        {0x005cafc0, reinterpret_cast<const void *>(&O_Release)},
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
    std::puts("rt_diff: main");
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
        std::printf("rt_diff: no original executable (HD2_ORIGINAL_EXE): nothing to compare with\n");
        return 1;
    }
    _controlfp(0x00020000u, 0x00030000u);                       // _PC_24, _MCW_PC: the game's precision
    if (const char *s = std::getenv("HD2_RT_SEED"))
        g_seed = uint32_t(std::strtoul(s, nullptr, 10)) | 1;
    if (const char *s = std::getenv("HD2_RT_SHOW"))
        g_rtShow = std::atoi(s) ? std::atoi(s) : 1;
    int cases = std::getenv("HD2_RT_QUICK") ? 300 : 1500;
    if (const char *s = std::getenv("HD2_RT_CASES"))
        cases = std::atoi(s);
    new (&reinterpret_cast<C_game *>(g_portGameBuf)->m_missionName) C_str();
    SetUp();
    SetUpRt();
    SetMission("AFRICA1");
    CreateThread(nullptr, 0, Watchdog, nullptr, 0, nullptr);
    for (int n = 0; n < cases; ++n)
        RunRtCase(RandomRtCase());
    std::printf("rt_diff: %d cases, %d route calls, %d paths changed, %d the original's fifth corner (not compared), "
                "%d calls logged, %d skipped (overruns), %d checks, %d failures\n",
                g_rtCases, g_rtCalls, g_rtChanged, g_rtFifthCorners, g_calls[0], g_overruns, checks, failures);
    return failures != 0;
}
