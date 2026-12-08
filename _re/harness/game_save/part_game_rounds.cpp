// game/game_rounds.cpp for game_diff.cpp (a file of its own: the mutation runner's).
#include <algorithm>
#include <cmath>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <string>
#include <vector>

#define protected public
#define private public
#include "game/game_rounds.cpp"
#undef private
#undef protected

// Its timers: the round check's, the scores', the areas', the count of checks.
int *RoundTimer(int i)
{
    static int *const timers[4] = {&g_roundCheckTimer, &g_scoreSendTimer, &g_areaCheckTimer, &g_roundChecks};
    return timers[i];
}
