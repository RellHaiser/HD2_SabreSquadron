// game/globals.cpp for core_diff.cpp (a file of its own: the mutation runner's), its system calls the test's.
#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <list>
#include <map>
#include <string>
#include <vector>

#include "core_system.h"

#define protected public
#define private public
#include "game/globals.cpp"
#undef private
#undef protected

void *DebugFontForTest(uint32_t **matrix)
{
    *matrix = g_debugFontMatrix;
    return g_debugFont;
}
