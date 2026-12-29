// Part of the game module, in place of fgame/g_bot.cpp, playerbot*.cpp and
// navigation_*.cpp: computer players and their net of ways exist only in games
// with several players and would take 330 KB.
#include "../../engine/mohaa/code/fgame/g_local.h"
#include "../../engine/mohaa/code/fgame/entity.h"

struct bot_info_t;
class BotManager { public: void BroadcastEvent(Entity *, Vector, int, float); };
class NavigationMap { public: void LoadWorldMap(const char *); void CleanUp(int); };
void NavigationMap::LoadWorldMap(const char *) {}
void NavigationMap::CleanUp(int) {}
void BotManager::BroadcastEvent(Entity *, Vector, int, float) {}
BotManager botManager;
NavigationMap navigationMap;

gentity_t *G_AddBot(const bot_info_t *) { return nullptr; }
void G_BotBegin(gentity_t *) {}
void G_BotFrame() {}
void G_BotInit() {}
void G_BotPostInit() {}
void G_BotShift(int) {}
void G_BotThink(gentity_t *, int) {}
unsigned int G_GetBotId(gentity_t *) { return 0; }
const char *G_GetBotSkill() { return ""; }
unsigned int G_GetNumBots() { return 0; }
void G_Navigation_Frame() {}
void G_ResetBots() {}
void G_RestartBots() {}
void G_SpawnBots() {}
