// The Windows calls net/net_autorestart.cpp makes, renamed to the test's (autorestart_diff.cpp: X_*); included after
// <windows.h> and before the source. The original's go to the same functions through its import slots.
#pragma once
#include <windows.h>

HANDLE WINAPI X_CreateNamedPipeA(const char *name, DWORD openMode, DWORD pipeMode, DWORD instances, DWORD outSize, DWORD inSize,
                                 DWORD timeout, SECURITY_ATTRIBUTES *attributes);
BOOL WINAPI X_TerminateThread(HANDLE thread, DWORD code);
BOOL WINAPI X_ConnectNamedPipe(HANDLE pipe, OVERLAPPED *overlapped);
BOOL WINAPI X_FlushFileBuffers(HANDLE file);
BOOL WINAPI X_DisconnectNamedPipe(HANDLE pipe);
HANDLE WINAPI X_CreateMutexA(SECURITY_ATTRIBUTES *attributes, BOOL owner, const char *name);
BOOL WINAPI X_WaitNamedPipeA(const char *name, DWORD timeout);
HANDLE WINAPI X_CreateThread(SECURITY_ATTRIBUTES *attributes, SIZE_T stack, LPTHREAD_START_ROUTINE start, void *parameter, DWORD flags,
                             DWORD *id);
void WINAPI X_GetStartupInfoA(STARTUPINFOA *info);
BOOL WINAPI X_CreateProcessA(const char *application, char *commandLine, SECURITY_ATTRIBUTES *process, SECURITY_ATTRIBUTES *thread,
                             BOOL inherit, DWORD flags, void *environment, const char *directory, STARTUPINFOA *startup,
                             PROCESS_INFORMATION *information);
void WINAPI X_Sleep(DWORD ms);
BOOL WINAPI X_WriteFile(HANDLE file, const void *data, DWORD size, DWORD *written, OVERLAPPED *overlapped);
BOOL WINAPI X_ReadFile(HANDLE file, void *data, DWORD size, DWORD *read, OVERLAPPED *overlapped);
HANDLE WINAPI X_CreateFileA(const char *name, DWORD access, DWORD share, SECURITY_ATTRIBUTES *attributes, DWORD disposition, DWORD flags,
                            HANDLE templateFile);
BOOL WINAPI X_CloseHandle(HANDLE handle);
DWORD WINAPI X_GetLastError();
void WINAPI X_EnterCriticalSection(CRITICAL_SECTION *section);
void WINAPI X_LeaveCriticalSection(CRITICAL_SECTION *section);
void WINAPI X_DeleteCriticalSection(CRITICAL_SECTION *section);
void WINAPI X_InitializeCriticalSection(CRITICAL_SECTION *section);

#ifdef AUTORESTART_RENAME
#define CreateNamedPipeA X_CreateNamedPipeA
#define TerminateThread X_TerminateThread
#define ConnectNamedPipe X_ConnectNamedPipe
#define FlushFileBuffers X_FlushFileBuffers
#define DisconnectNamedPipe X_DisconnectNamedPipe
#define CreateMutexA X_CreateMutexA
#define WaitNamedPipeA X_WaitNamedPipeA
#define CreateThread X_CreateThread
#define GetStartupInfoA X_GetStartupInfoA
#define CreateProcessA X_CreateProcessA
#define Sleep X_Sleep
#define WriteFile X_WriteFile
#define ReadFile X_ReadFile
#define CreateFileA X_CreateFileA
#define CloseHandle X_CloseHandle
#define GetLastError X_GetLastError
#define EnterCriticalSection X_EnterCriticalSection
#define LeaveCriticalSection X_LeaveCriticalSection
#define DeleteCriticalSection X_DeleteCriticalSection
#define InitializeCriticalSection X_InitializeCriticalSection
#endif

// The port's state (part_autorestart.cpp).
struct S_AutorestartState {
    int sessions;
    const char *names[64];
    bool stopping;
};
void PortAutorestartState(S_AutorestartState &state);
void SetPortServerPort(int port);
DWORD WINAPI PortWatchPipeThread(void *);
