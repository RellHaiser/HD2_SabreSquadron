// net/net_autorestart.cpp for autorestart_diff.cpp (a file of its own: the mutation runner's), built as the dedicated
// server's, its Windows calls the test's and g_gameProfile a stand-in holding the settings.
#define HD2_DEDICATED 1
#include <windows.h>

#include <cstdio>
#include <cstring>
#include <vector>

#define AUTORESTART_RENAME
#include "autorestart_system.h"
#include "game/pending.h"
#include "game/profile.h"

namespace {
alignas(8) unsigned char g_testProfileBytes[sizeof(C_GameProfile)];
alignas(8) unsigned char g_testSettingsBytes[sizeof(S_MultiplayerSettings)];
}  // namespace
#define g_gameProfile (*reinterpret_cast<C_GameProfile *>(g_testProfileBytes))

#include "net/net_autorestart.cpp"

#undef g_gameProfile

void PortAutorestartState(S_AutorestartState &state)
{
    state.sessions = static_cast<int>(g_watchedSessions.size());
    for (int i = 0; i < state.sessions && i < 64; ++i)
        state.names[i] = g_watchedSessions[static_cast<size_t>(i)].name;
    state.stopping = g_watchStopping;
}
void SetPortServerPort(int port)
{
    S_MultiplayerSettings *const settings = reinterpret_cast<S_MultiplayerSettings *>(g_testSettingsBytes);
    reinterpret_cast<C_GameProfile *>(g_testProfileBytes)->m_mpSettings = settings;
    settings->port = port;
}
DWORD WINAPI PortWatchPipeThread(void *p) { return WatchPipeThread(p); }
