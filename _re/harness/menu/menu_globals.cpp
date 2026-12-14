// Raw storage for the objects the menus' sources only name (g++ does not put a variable's type in its name).
alignas(16) unsigned char g_gameProfile[0x400];
alignas(16) unsigned char g_modelCache[0x100];
alignas(16) unsigned char g_animationCache[0x100];
alignas(16) unsigned char g_soundCache[0x100];
alignas(16) unsigned char g_texts[0x40];
alignas(16) unsigned char g_netGame[0x6000];
alignas(16) unsigned char g_itemsModule[0x1000];
alignas(16) unsigned char g_teamManager[0x2000];
