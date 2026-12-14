// The small core files against the original's: game/module.cpp (0x0048d950 .. 0x0048de60), sound_table.cpp (0x00431f80 ..
// 0x0043aa50), resource_cache.cpp (0x006d5020 .. 0x006da270, 0x006ed940 .. 0x006edb30), actor.cpp (0x00610070 ..
// 0x006115b0), console.cpp (0x007447a0 .. 0x007450c0), globals.cpp's functions, mp_text_ids.cpp. MinGW;
// build_core_diff.bat; runs core_diff.exe ("core_diff: N checks, 0 failures"). Each source is in a file of its own
// (part_*.cpp). What they reach outside themselves is the test's on both sides, logged: the engine's objects, the system
// (the windows, the drawing, the directories), the data files (in memory: core_files.inc; the chunks real on both sides).
// A round runs each section once (core_*.inc): the same operations on each side from one start, the logs compared (the
// calls out, the answers, the fields after each operation).
// Not given (the original crashes, never ends or reads what nothing has set):
// - modules and sounds: a first child's header cut off; a module id without a module (its "Fix:" tested apart); names not
//   ended within what is read of them, values the file has not got before one of their kind was read; a dubbing list with
//   1 to 3 bytes left;
// - caches: no object made for a new file; names with a %; paths longer than the buffers;
// - the console: a backspace on an empty input line;
// - actors: short values in a save, a parent's name not ended; an actor without a frame activated;
// - ReadUnicodeInput: an input that fills the buffer (a "Fix:").
// Not compared: the caches' extra AddRef / Release pairs while entries move (the counts after each operation are), the w
// of box corners and loaded positions, the fields the original's C_Actor constructor leaves unset.
// HD2_CORE_ROUNDS: rounds (default 1,500); HD2_CORE_SEED; HD2_INTERFACE_SHOW, _ECHO, _FIRST_CHANCE: the kit's.
#include <windows.h>

#include <algorithm>
#include <climits>
#include <cmath>
#include <cstdarg>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <list>
#include <map>
#include <random>
#include <string>
#include <vector>

#define protected public
#define private public
#include "common/chunk.h"
#include "game/actor.h"
#include "game/actors_module.h"
#include "game/console.h"
#include "game/game.h"
#include "game/game_app.h"
#include "game/game_menu.h"
#include "game/human_movement.h"
#include "game/item_defs.h"
#include "game/items.h"
#include "game/items_module.h"
#include "game/melee_tracker.h"
#include "game/module.h"
#include "game/pending.h"
#include "game/resource_cache.h"
#include "game/rigid_body.h"
#include "game/sound_table.h"
#include "ls3d/i3d.h"
#include "ls3d/igraph.h"
#include "ls3d/rw_data.h"
#undef private
#undef protected

#include "original_exe.h"

#define GetIGraph KitGetIGraph   // (the test's own below: there may be none)
#include "../interface/interface_kit.inc"
#undef GetIGraph

#include "core_system.h"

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
template <class M> int Slot(M m)   // a port virtual's slot (g++: the member pointer holds 1 + its byte offset)
{
    struct {
        uintptr_t p;
        ptrdiff_t adjust;
    } r;
    static_assert(sizeof r == sizeof m, "member pointer");
    std::memcpy(&r, &m, sizeof r);
    return int(r.p - 1) / 4;
}
#define OFS(type, member) uint32_t(offsetof(type, member))
// The original's function at `at`.
template <class R, class... A> R This(uint32_t at, void *self, A... a) { return OriginalAt<R(TC *)(void *, A...)>(at)(self, a...); }
template <class R, class... A> R Virtual(void *self, uint32_t slot, A... a)
{
    return (*reinterpret_cast<R(TC ***)(void *, A...)>(self))[slot / 4](self, a...);
}
uint32_t Hash(const char *s, uint32_t h)
{
    for (; *s; ++s)
        h = (h ^ uint8_t(*s)) * 16777619u;
    h ^= h >> 15;
    h *= 2246822519u;
    return h ^ (h >> 13);
}
const char *CStr(const void *at)   // a C_str in memory (the same on both sides)
{
    const char *rep = At<const char *>(at, 0);
    return rep ? rep + 8 : "";
}

// `run` on each side from the state `start` makes, the logs compared.
std::vector<std::string> RunSides(const char *name, const std::function<void()> &start, const std::function<void()> &run)
{
    g_case = name;
    std::vector<std::string> logs[2];
    const unsigned seed = U32();
    for (g_side = 0; g_side < 2; ++g_side) {
        g_log.clear();
        std::srand(seed);
        start();
        run();
        logs[g_side] = g_log;
    }
    g_side = 0;
    ShowLogs(logs[0], logs[1]);
    CompareLogs(logs[0], logs[1]);
    return logs[0];
}

IGraph *g_graphNow = reinterpret_cast<IGraph *>(&g_graph);
void *__cdecl O_GraphNow() { return g_graphNow; }
void __cdecl MyDbgPrintf(const char *format, ...)
{
    char text[500];
    va_list args;
    va_start(args, format);
    std::vsnprintf(text, sizeof text, format, args);
    va_end(args);
    Log("dbgPrintf %s", text);
}
void TC NoLock(void *) {}
int __cdecl NoAtexit(void *) { return 0; }

}  // namespace H

extern "C" IGraph *GetIGraph() { return H::g_graphNow; }
void dbgPrintf(const char *format, ...)
{
    char text[500];
    va_list args;
    va_start(args, format);
    std::vsnprintf(text, sizeof text, format, args);
    va_end(args);
    H::Log("dbgPrintf %s", text);
}

#include "core_files.inc"
#include "core_modules.inc"
#include "core_sounds.inc"
#include "core_caches.inc"
#include "core_console.inc"
#include "core_actor.inc"
#include "core_misc.inc"

int main()
{
    using namespace H;
    int exitCode = 0;
    if (!StartKit("core_diff", exitCode))
        return exitCode;
    RedirectOriginal(0x007e530e, Fn(O_GraphNow));
    RedirectOriginal(0x007e52d8, Fn(MyDbgPrintf));
    RedirectOriginal(0x007e42d9, Fn(NoLock));
    RedirectOriginal(0x007e4375, Fn(NoLock));
    RedirectOriginal(0x007e562e, Fn(NoAtexit));
    FilesSetUp();
    SoundsSetUp();
    CachesSetUp();
    ConsoleSetUp();
    ActorSetUp();
    MiscSetUp();
    int rounds = 1500;
    if (const char *r = std::getenv("HD2_CORE_ROUNDS"))
        rounds = std::atoi(r);
    if (const char *s = std::getenv("HD2_CORE_SEED"))
        g_rng.seed(uint32_t(std::atoi(s)));
    g_round = -1;
    TextIds();
    for (g_round = 0; g_round < rounds; ++g_round) {
        for (int k = 0; k < 5; ++k) {
            Modules();
            Sounds();
            Caches();
            Actors();
            Misc();
        }
        Console();
    }
    std::printf("core_diff: %d checks, %d failures\n", checks, failures);
    std::fflush(stdout);
    return failures != 0;
}
