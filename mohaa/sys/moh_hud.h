// What lies over the picture: health, ammunition, compass, messages, the scope,
// and the menu that stops the game.
#pragma once
#include "moh_map.h"
void hudInit(const Map &map);
void hudCommand(int player, const char *text);          // a text of the server for a player
void hudDraw(int view);                     // between the layers of drawEnd()
void hudShared();                           // once for all views
// Buttons that were just pressed. False: the game goes on.
enum { HUD_START = 1, HUD_UP = 2, HUD_DOWN = 4, HUD_LEFT = 8, HUD_RIGHT = 16, HUD_YES = 32, HUD_NO = 64 };
void hudSubtitle(const char *text, int ms);      // what somebody says
void hudSay(const char *text);              // news that are not from the game
void hudReset();                            // another saved game: no menu, no old lines
bool hudMenu(unsigned pressed);
void hudControls(float x, float y, float step);      // what the buttons do, kControlLines lines
constexpr int kControlLines = 9;
void hudOver(bool won);                     // the mission is over
struct Options { bool inverted, restart, subtitles, save, load, again; int speed, volume, music; };      // steps 1..10 and 0..10; save, load: the memory card, again: the last checkpoint
extern Options options;
