// The system calls console.cpp, resource_cache.cpp and globals.cpp make, renamed to the test's (core_diff.cpp: X_*),
// included after the system's headers and before the source.
#pragma once
#include <direct.h>
#include <windows.h>

#define SYS(ret, name, args) extern ret WINAPI X_##name args;
#include "core_system.inc"
#undef SYS
char *X_getcwd(char *buffer, int size);

#define InitializeCriticalSection X_InitializeCriticalSection
#define DeleteCriticalSection X_DeleteCriticalSection
#define EnterCriticalSection X_EnterCriticalSection
#define LeaveCriticalSection X_LeaveCriticalSection
#define GetDC X_GetDC
#define ReleaseDC X_ReleaseDC
#define SelectObject X_SelectObject
#define SetBkColor X_SetBkColor
#define SetBkMode X_SetBkMode
#undef DrawTextA
#define DrawTextA X_DrawTextA
#define InvalidateRect X_InvalidateRect
#define BeginPaint X_BeginPaint
#define GetClientRect X_GetClientRect
#define EndPaint X_EndPaint
#define SetScrollRange X_SetScrollRange
#define SetScrollPos X_SetScrollPos
#define DefWindowProcA X_DefWindowProcA
#define LoadIconA X_LoadIconA
#define LoadCursorA X_LoadCursorA
#define GetStockObject X_GetStockObject
#define RegisterClassExA X_RegisterClassExA
#define CreateWindowExA X_CreateWindowExA
#define ShowWindow X_ShowWindow
#define GetDeviceCaps X_GetDeviceCaps
#define MulDiv X_MulDiv
#define CreateFontA X_CreateFontA
#define MessageBoxA X_MessageBoxA
#define MultiByteToWideChar X_MultiByteToWideChar
#define FindFirstFileA X_FindFirstFileA
#define FindNextFileA X_FindNextFileA
#define FindClose X_FindClose
#define _getcwd X_getcwd
