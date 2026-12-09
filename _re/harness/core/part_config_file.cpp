// common/config_file.cpp for small_diff.cpp (a file of its own: the mutation runner's), its system calls the test's.
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <string>
#include <vector>

#include "small_system.h"

#define protected public
#define private public
#include "common/config_file.cpp"
#undef private
#undef protected

char *GameDirectoryForTest() { return g_gameDirectory; }
