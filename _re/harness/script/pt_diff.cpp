// Path points part 1: an order's path on the command map (game/path_points.cpp, the original's 0x007ce930) against the
// original executable's. cmd_diff.cpp's world, fakes and call logger are included (CMD_DIFF_NO_MAIN); the function's
// calls go through pt_calls.s / pt_calls.inc (gen_cmd_calls.py pt): the walking network's Get is answered from the
// case's points on both sides, unlogged (the original asks twice for a path point's place and radius, the port once:
// the points built show which were read). _aligned_malloc and _aligned_free are the test's on both sides.
//
// Each case builds the same world on each side (cmd_diff's: the game's checkpoints) with the case's five walking
// points (places on a grid or anywhere, radii 0 to 255 sixteenths, some equal), then calls BuildPathPoints a few times:
// from and to (near or on the points, equal now and then), a path of 0 to 8 of the points (repeats), the out array
// empty or holding an earlier result, its growth step 1 to 9 (0 never: the original's AddPoint would loop). After
// each call the array's fields and every point are compared; the w of points after the first stretch is not (the
// original's stale locals: the w of the points it inserts), the last point's is.
// MinGW; build_pt.bat; runs pt_diff.exe ("pt_diff: N checks, 0 failures"). Env: HD2_PT_CASES (default 1,500;
// HD2_PT_QUICK: 300), HD2_PT_SEED, HD2_PT_SHOW (1: the port's lines; 2: both), HD2_PT_ONLY (the case shown).
#define HARNESS_NAME "pt_diff"
#define CMD_CALLS_INC "pt_calls.inc"
#define CMD_DIFF_NO_MAIN
#include "cmd_diff.cpp"

#include "game/checkpoints.h"

// ---- the port's side of what the function calls and the test provides ----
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

namespace H {

int __cdecl O_Atexit(void *) { return 0; }
int g_allocs[2];
void *__cdecl O_AlignedMalloc(size_t size, size_t align)
{
    ++g_allocs[g_side];
    void *p = _aligned_malloc(size ? size : 1, align);
    std::memset(p, 0xCD, size ? size : 1);
    return p;
}
void __cdecl O_AlignedFree(void *p) { _aligned_free(p); }

constexpr uint32_t O_BUILD_PATH_POINTS = 0x007ce930;
using T_Build = void(__fastcall *)(const void *, const void *, const void *, void *);

// ---- one case ----
struct S_PtCall {
    S_vector4 from, to;
    std::vector<uint16_t> path;
    int growBy = 8;
    bool keep = false;                                  // (the array's earlier result kept, not freed first)
};
struct S_PtCase {
    S_vector pos[5];
    int radius[5] = {};
    std::vector<S_PtCall> calls;
};
int g_ptCases, g_ptCalls, g_ptPoints;

float Coord(bool grid)
{
    return grid ? float(I(-6, 6)) : float(I(-4000, 4000)) * 0.01f;
}
S_PtCase RandomPtCase()
{
    S_PtCase c;
    const bool grid = P(0.5), flat = P(0.6);
    for (int i = 0; i < 5; ++i) {
        c.pos[i] = S_vector(Coord(grid), flat ? 0.0f : Coord(grid) * 0.25f, Coord(grid));
        if (i && P(0.1))
            c.pos[i] = c.pos[i - 1];
        static const int radii[] = {0, 1, 8, 16, 24, 32, 48, 64, 255};
        c.radius[i] = P(0.8) ? radii[I(0, 8)] : I(0, 255);
    }
    for (int n = I(1, 6); n > 0; --n) {
        S_PtCall k;
        auto place = [&](S_vector4 &v) {
            if (P(0.3)) {
                const S_vector &p = c.pos[I(0, 4)];
                v = {p.x + float(I(-2, 2)), p.y, p.z + float(I(-2, 2)), 0.0f};
            } else {
                v = {Coord(grid), flat ? 0.0f : Coord(grid) * 0.25f, Coord(grid), 0.0f};
            }
            v.w = P(0.5) ? 1.0f : float(I(-100, 100)) * 0.5f;
        };
        place(k.from);
        place(k.to);
        if (P(0.05))
            k.to = k.from;
        for (int m = P(0.1) ? 0 : I(1, 8); m > 0; --m)
            k.path.push_back(uint16_t(I(0, 4)));
        k.growBy = P(0.6) ? 8 : I(1, 9);
        k.keep = P(0.5);
        c.calls.push_back(k);
    }
    return c;
}

std::string V4Text(const S_vector4 &v, bool withW)
{
    return F("(%s %s %s", FloatText(v.x).c_str(), FloatText(v.y).c_str(), FloatText(v.z).c_str()) +
           (withW ? " " + FloatText(v.w) : std::string()) + ")";
}

volatile DWORD g_caseStart;
DWORD WINAPI Watchdog(void *)
{
    for (;;) {
        Sleep(1000);
        const DWORD start = g_caseStart;
        if (start && GetTickCount() - start > 60000) {
            std::printf("pt_diff: HANG in %s (%s)\n", g_current.c_str(), g_case);
            std::fflush(stdout);
            ExitProcess(4);
        }
    }
}
int g_ptShow;
void RunPtCase(const S_PtCase &c)
{
    g_caseStart = GetTickCount();
    ++g_ptCases;
    g_holdFrees = true;
    g_current = F("case %d", g_ptCases);
    const uint32_t worldSeed = U32(), fakeBase = U32();
    S_Result r;
    for (int side = 1; side >= 0; --side) {
        g_side = side;
        FreeWorld(side);
        BuildWorld(side, worldSeed);
        for (int i = 0; i < 5; ++i) {
            uint8_t *p = W().points[0] + 0x24 * i;
            *reinterpret_cast<S_vector *>(p) = c.pos[i];
            p[0x13] = uint8_t(c.radius[i]);
        }
        g_fakeBase = fakeBase;
        g_fakeCount = 0;
        g_log[side].clear();
        g_allocs[side] = 0;
        std::vector<std::string> &out = side ? r.orig : r.port;
        g_case = SIDE_NAMES[side];
        S_Vector4Array points;                          // (the same layout on both sides)
        for (const S_PtCall &k : c.calls) {
            if (!k.keep) {
                _aligned_free(points.data);
                points = S_Vector4Array();
            }
            points.growBy = k.growBy;
            alignas(16) S_vector4 from = k.from, to = k.to;
            if (side) {
                // (An MSVC6 vector: its allocator's byte, first, last, end.)
                uint16_t *items = reinterpret_cast<uint16_t *>(Block(2 * k.path.size() + 2));
                std::copy(k.path.begin(), k.path.end(), items);
                uint32_t vec[4] = {0, uint32_t(reinterpret_cast<uintptr_t>(items)),
                                   uint32_t(reinterpret_cast<uintptr_t>(items + k.path.size())),
                                   uint32_t(reinterpret_cast<uintptr_t>(items + k.path.size()))};
                if (k.path.empty())
                    vec[1] = vec[2] = vec[3] = 0;
                OriginalAt<T_Build>(O_BUILD_PATH_POINTS)(&from, &to, vec, &points);
            } else {
                BuildPathPoints(from, to, k.path, points);
            }
            ++g_ptCalls;
            g_ptPoints += points.count;
            std::string path;
            for (uint16_t x : k.path)
                path += F(" %d", int(x));
            out.push_back(F("Build from ") + V4Text(k.from, true) + " to " + V4Text(k.to, true) + " path" + path +
                          F(" grow %d keep %d -> count %d capacity %d grow %d data %d", k.growBy, int(k.keep), points.count,
                            points.capacity, points.growBy, int(points.data != nullptr)));
            for (const std::string &s : g_log[side])
                out.push_back("  call " + s);
            g_log[side].clear();
            for (int i = 0; i < points.count; ++i)
                out.push_back(F("  %d ", i) + V4Text(points.data[i], i < 10 || i == points.count - 1));
        }
        _aligned_free(points.data);
        g_case = "";
        for (const std::string &s : g_log[side])
            out.push_back("call " + s);
        g_log[side].clear();
    }
    static const int only = std::getenv("HD2_PT_ONLY") ? std::atoi(std::getenv("HD2_PT_ONLY")) : 0;
    if (g_ptShow && (!only || only == g_ptCases)) {
        std::printf("%s\n", g_current.c_str());
        for (const std::string &s : r.port)
            std::printf("  %s\n", s.c_str());
        if (g_ptShow == 2)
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

void SetUpPt()
{
    SetUpCmd();
    g_extraQuiet.insert("C_CheckpointNetwork::Get");
    const struct {
        uint32_t at;
        const void *to;
    } redirects[] = {
        {0x007e52d8, reinterpret_cast<const void *>(&O_dbgPrintf)},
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
    std::puts("pt_diff: main");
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
        std::printf("pt_diff: no original executable (HD2_ORIGINAL_EXE): nothing to compare with\n");
        return 1;
    }
    _controlfp(0x00020000u, 0x00030000u);                       // _PC_24, _MCW_PC: the game's precision
    if (const char *s = std::getenv("HD2_PT_SEED"))
        g_seed = uint32_t(std::strtoul(s, nullptr, 10)) | 1;
    if (const char *s = std::getenv("HD2_PT_SHOW"))
        g_ptShow = std::atoi(s) ? std::atoi(s) : 1;
    int cases = std::getenv("HD2_PT_QUICK") ? 300 : 1500;
    if (const char *s = std::getenv("HD2_PT_CASES"))
        cases = std::atoi(s);
    new (&reinterpret_cast<C_game *>(g_portGameBuf)->m_missionName) C_str();
    SetUp();
    SetUpPt();
    SetMission("AFRICA1");
    CreateThread(nullptr, 0, Watchdog, nullptr, 0, nullptr);
    for (int n = 0; n < cases; ++n)
        RunPtCase(RandomPtCase());
    std::printf("pt_diff: %d cases, %d builds, %d points, %d calls logged, %d skipped (overruns), %d checks, %d failures\n",
                g_ptCases, g_ptCalls, g_ptPoints, g_calls[0], g_overruns, checks, failures);
    return failures != 0;
}
