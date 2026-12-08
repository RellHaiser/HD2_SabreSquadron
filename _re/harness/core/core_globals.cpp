// Raw storage for the objects the core files only name (core_diff.cpp; g++ does not put a variable's type in its name).
#include <cstdint>

alignas(16) unsigned char g_actorsModule[0x1000];
alignas(16) unsigned char g_temporaryActors[0x1000];
uint32_t g_gameRole = 7;                                // GAME_ROLE_LOCAL
