// Raw storage for the objects the game's sources only name (game_diff.cpp; g++ does not put a variable's type in its
// name).
#include <cstdint>

alignas(16) unsigned char g_gameProfile[0x4000];
alignas(16) unsigned char g_actorsModule[0x400];
alignas(16) unsigned char g_netGame[0x8000];
alignas(16) unsigned char g_stainManager[0x400];
alignas(16) unsigned char g_texts[0x400];
alignas(16) unsigned char g_collisionWorld[0x8000];
alignas(16) unsigned char g_loaderScreen[0x1000];
alignas(16) unsigned char g_particlesModule[0x1000];
alignas(16) unsigned char g_scriptModule[0x4000];
alignas(16) unsigned char g_teamManager[0x1000];
alignas(16) unsigned char g_temporaryActors[0x1000];
void *g_materials, *g_carEffects;
uint32_t g_materialCount, g_carEffectCount;
int g_localPlayerSlot;
uint32_t g_gameRole = 7;                                // GAME_ROLE_LOCAL
