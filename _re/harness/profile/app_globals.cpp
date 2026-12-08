// Raw storage for the objects app.cpp only names (g++ does not put a variable's type in its name).
alignas(16) unsigned char g_gameProfile[0x400];
alignas(16) unsigned char g_controls[0x400];
alignas(16) unsigned char g_netGame[0x4000];
alignas(16) unsigned char g_scriptModule[0x8000];
alignas(16) unsigned char g_modelCache[0x100];
alignas(16) unsigned char g_soundCache[0x100];
alignas(16) unsigned char g_shadowCache[0x100];
alignas(16) unsigned char g_versionModelCache[0x100];
