// game/game.cpp for game_diff.cpp (a file of its own: the mutation runner's).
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
#include "game/game.cpp"
#undef private
#undef protected

void *NoControls(int pressed) { return pressed ? g_noPressedControls : g_noHeldControls; }
