// cr_diff.cpp's fakes of system calls, force-included into every file of the test (build_cr.bat: -include cr_fakes.h):
// vh_diff's timeGetTime, and the performance counter (game/perf_timer.cpp's GetPerfTimeMs: the car's timers) as the
// test's clock, milliseconds of the game's time on each side. The original's are its import slots (cr_diff.cpp SetUpCr).
#pragma once
#include "vh_fakes.h"

BOOL WINAPI CrQueryPerformanceCounter(LARGE_INTEGER *count);
BOOL WINAPI CrQueryPerformanceFrequency(LARGE_INTEGER *frequency);
#define QueryPerformanceCounter CrQueryPerformanceCounter
#define QueryPerformanceFrequency CrQueryPerformanceFrequency
