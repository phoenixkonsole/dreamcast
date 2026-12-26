// Several players at one console: what each sees over his part of the screen, his
// menu (side, weapon, stick), the band between the parts, and the end of a match.
#pragma once
#include "moh_map.h"
void partyInit(const Map &map);
bool partyOn();                                 // a game against each other, also with one player
// Buttons just pressed (HUD_...). True: the menu of this player is open, he stands still.
bool partyMenu(int player, unsigned pressed);
void partyMessage(int player, const char *text, bool special);
void partyOver();                               // the match is over
void partyDraw(int player);                     // over the view of a player
void partyShared();                             // once, over the whole screen
struct Stick { bool inverted; int speed; };     // speed: 1..10
extern Stick sticks[];
