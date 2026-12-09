// The last small files against the original's: game/copy_protection.cpp's frame data (0x006e9ea0 .. 0x006e9f40; its
// InitProtectionTables a pass-through, the original's seed unknown), game/lightmap_groups.cpp (0x0048c790 .. 0x0048d4e0), mesh_player.cpp
// (0x00484100 .. 0x00484ae0), tshift.cpp (0x0048e190 .. 0x0048e780), car_tables.cpp (0x004d57a0, 0x004d6900, 0x004ec980 ..
// 0x004ecde0), perf_timer.cpp (0x0073ee20 .. 0x0073ee90, 0x00748da0, 0x00748dc0), common/config_file.cpp (0x006e92a0 ..
// 0x006e9e40), os_files.cpp (0x006e9170, 0x006edc30 .. 0x006edd30), color.cpp (0x006e9fe0, 0x006ea100). MinGW;
// build_small_diff.bat; runs small_diff.exe ("small_diff: N checks, 0 failures"). Each source is in a file of its own
// (part_*.cpp). Outside themselves both sides reach the test's, logged: the engine's objects, the system and C library
// calls (the directories never real ones), the data files (in memory: core_files.inc; the chunks real on both sides).
// A round runs each section (small_*.inc): the same operations on each side from one start, the logs compared.
// Not given (the original crashes, writes past a buffer or reads what nothing has set):
// - lightmap groups, the mesh player: a first name of its kind not read or not ended, one of 999 characters or more, names
//   with a %; files their loops never end in (LoaderEnds); a frame before the first group (a "Fix:", tested apart); saved names of 0x400 bytes or more, or not ended;
// - tyres: a file cut off, a type without a table, fewer than 12 values (the last two "Fix:"es, tested apart);
// - surfaces: more than 256 materials (a "Fix:", tested apart);
// - settings files: a matching line without '=' (a "Fix:", tested apart), a line of 1,024 characters or more, a first word
//   of 20 or more or none for GetInt; a game directory with a %;
// - DeleteDirectoryTree: a directory not entered (the original empties the current one; a "Fix:", tested apart).
// Not compared: the hue of a gray (the original's 0 / 0; unused without saturation), AddVisual's `reverse` and a default
// timer's period (left unset).
// HD2_SMALL_ROUNDS: rounds (default 3,000); HD2_SMALL_SEED; HD2_INTERFACE_SHOW, _ECHO, _FIRST_CHANCE: the kit's.
#include <windows.h>

#include <algorithm>
#include <cmath>
#include <cstdarg>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <functional>
#include <io.h>
#include <map>
#include <random>
#include <string>
#include <utility>
#include <vector>

#define protected public
#define private public
#include "common/chunk.h"
#include "common/color.h"
#include "common/config_file.h"
#include "common/os_files.h"
#include "game/car_tables.h"
#include "game/copy_protection.h"
#include "game/game.h"
#include "game/lightmap_groups.h"
#include "game/mesh_player.h"
#include "game/perf_timer.h"
#include "game/shots.h"
#include "game/tshift.h"
#include "ls3d/i3d.h"
#include "ls3d/igraph.h"
#include "ls3d/rw_data.h"
#undef private
#undef protected

#include "original_exe.h"

#include "../interface/interface_kit.inc"

#define TC __attribute__((thiscall))
#define FC __attribute__((fastcall))

namespace H {

int g_side;
template <class T> void Put(void *b, uint32_t o, T v) { std::memcpy(static_cast<uint8_t *>(b) + o, &v, sizeof v); }
template <class T> T At(const void *b, uint32_t o)
{
    T v;
    std::memcpy(&v, static_cast<const uint8_t *>(b) + o, sizeof v);
    return v;
}
template <class T> const void *Fn(T f) { return reinterpret_cast<const void *>(f); }
#define OFS(type, member) uint32_t(offsetof(type, member))
// The original's function at `at`.
template <class R, class... A> R This(uint32_t at, void *self, A... a) { return OriginalAt<R(TC *)(void *, A...)>(at)(self, a...); }
template <class R, class... A> R Fast(uint32_t at, A... a) { return OriginalAt<R(FC *)(A...)>(at)(a...); }
const char *CStr(const void *at)   // a C_str in memory (the same on both sides)
{
    const char *rep = At<const char *>(at, 0);
    return rep ? rep + 8 : "";
}
// A vector of the original's (its first element at +4, the end at +8).
template <class T> std::vector<T> OrigVector(const void *at)
{
    const T *const first = At<const T *>(at, 4), *const last = At<const T *>(at, 8);
    return first ? std::vector<T>(first, last) : std::vector<T>();
}

// `run` on each side from the state `start` makes, the logs compared.
void RunSides(const char *name, const std::function<void()> &start, const std::function<void()> &run)
{
    g_case = name;
    std::vector<std::string> logs[2];
    for (g_side = 0; g_side < 2; ++g_side) {
        g_log.clear();
        start();
        run();
        logs[g_side] = g_log;
    }
    g_side = 0;
    ShowLogs(logs[0], logs[1]);
    CompareLogs(logs[0], logs[1]);
}
void PatchImport(uint32_t slot, const void *to)
{
    DWORD old;
    VirtualProtect(OriginalAt<void *>(slot), 4, PAGE_READWRITE, &old);
    *OriginalAt<const void **>(slot) = to;
}
int __cdecl NoAtexit(void *) { return 0; }

}  // namespace H

#include "core_files.inc"
#include "small_system.inc"
#include "small_engine.inc"
#include "small_values.inc"

int main()
{
    using namespace H;
    int exitCode = 0;
    if (!StartKit("small_diff", exitCode))
        return exitCode;
    RedirectOriginal(0x007e562e, Fn(NoAtexit));
    FilesSetUp();
    SystemSetUp();
    EngineSetUp();
    int rounds = 3000;
    if (const char *r = std::getenv("HD2_SMALL_ROUNDS"))
        rounds = std::atoi(r);
    if (const char *s = std::getenv("HD2_SMALL_SEED"))
        g_rng.seed(uint32_t(std::atoi(s)));
    for (g_round = 0; g_round < rounds; ++g_round) {
        PerfTimers();
        Directories();
        Dates();
        Settings();
        Lightmaps();
        MeshPlayer();
        TShift();
        Colors();
        Tyres();
        Surfaces();
        FrameData();
    }
    std::printf("small_diff: %d checks, %d failures\n", checks, failures);
    std::fflush(stdout);
    return failures != 0;
}
