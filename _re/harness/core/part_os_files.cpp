// common/os_files.cpp for small_diff.cpp (a file of its own: the mutation runner's), its system calls the test's.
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
#include "common/os_files.cpp"
#undef private
#undef protected

void DateForTest(C_str **text, tm **time)
{
    *text = &g_dateText;
    *time = &g_dateTime;
}
