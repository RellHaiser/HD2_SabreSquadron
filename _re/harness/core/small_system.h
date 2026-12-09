// The system and C library calls os_files.cpp, config_file.cpp and perf_timer.cpp make, renamed to the test's
// (small_system.inc: X_*), included after the system's headers and before the source.
#pragma once
#include <cstdio>
#include <ctime>
#include <direct.h>
#include <io.h>
#include <windows.h>

BOOL WINAPI X_RemoveDirectoryA(const char *path);
BOOL WINAPI X_DeleteFileA(const char *path);
BOOL WINAPI X_SetFileAttributesA(const char *path, DWORD attributes);
BOOL WINAPI X_MoveFileA(const char *from, const char *to);
DWORD WINAPI X_GetModuleFileNameA(HMODULE module, char *text, DWORD size);
BOOL WINAPI X_QueryPerformanceFrequency(LARGE_INTEGER *value);
BOOL WINAPI X_QueryPerformanceCounter(LARGE_INTEGER *value);
extern "C" {
FILE *X_fopen(const char *path, const char *mode);
int X_fclose(FILE *file);
int X_mkdir(const char *path);
int X_chdir(const char *path);
char *X_getcwd(char *text, int size);
intptr_t X_findfirst(const char *pattern, _finddata_t *data);
int X_findnext(intptr_t handle, _finddata_t *data);
int X_findclose(intptr_t handle);
time_t X_time(time_t *at);
tm *X_localtime(const time_t *at);
}
namespace std {
using ::X_fclose;
using ::X_fopen;
using ::X_localtime;
using ::X_time;
}  // namespace std

#undef _findfirst
#undef _findnext
#define RemoveDirectoryA X_RemoveDirectoryA
#define DeleteFileA X_DeleteFileA
#define SetFileAttributesA X_SetFileAttributesA
#define MoveFileA X_MoveFileA
#define GetModuleFileNameA X_GetModuleFileNameA
#define QueryPerformanceFrequency X_QueryPerformanceFrequency
#define QueryPerformanceCounter X_QueryPerformanceCounter
#define fopen X_fopen
#define fclose X_fclose
#define _mkdir X_mkdir
#define _chdir X_chdir
#define _getcwd X_getcwd
#define _findfirst X_findfirst
#define _findnext X_findnext
#define _findclose X_findclose
#define time(at) X_time(at)
#define localtime X_localtime
