// What the player sees: reads the entities of the server and hands them to
// moh_draw together with the visible part of the map.
#pragma once
#include "moh_map.h"
void viewTick();                        // after every step of the server
// the animated hands of the player; nullptr: not visible
const struct frameInfo_s *viewHands(struct dtiki_s *&tiki);
void viewFrame(const Map &map, float part);     // part of a step since then, 0..1
