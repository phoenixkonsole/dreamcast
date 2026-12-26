// What the player sees: soldiers, the weapon in the hands, doors, fire, displays, menus.
#pragma once
#include "ren_draw.h"
#include "ren_game.h"

enum { KEY_UP = 1, KEY_DOWN = 2, KEY_LEFT = 4, KEY_RIGHT = 8, KEY_YES = 16, KEY_NO = 32, KEY_START = 64 };
struct Options { int team, soldiers, skill, minutes; bool inverted; int speed, music; };
extern Options options;

void viewStart();
void viewEvents();                                          // after every step of the match
void viewFrame(const Input &input, float seconds, bool still = false, const Camera *other = nullptr);
bool menuMain(unsigned keys);                               // draws; true: begin
enum { MENU_STAY, MENU_BACK, MENU_END };
int menuMatch(unsigned keys);                               // while playing
void menuBackground(float time);
