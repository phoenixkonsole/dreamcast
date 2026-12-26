// What the player sees: reads the entities of the server and hands them to
// moh_draw together with the visible part of the map.
#pragma once
#include "moh_map.h"
#include "moh_effects.h"
void viewTick();                        // after every step of the server
// the animated hands of a player; nullptr: not visible
const struct frameInfo_s *viewHands(int player, struct dtiki_s *&tiki);
// Where an entity was in the last picture, also when somebody carries it. False: nowhere.
// "others": what a player holds, as the other ones see it.
bool viewPlace(int entity, Source &to, bool others = false);
void viewKick(int player, const char *const *args, int count);      // "viewkick" of a weapon
bool viewSees(int entity);                      // in the visible part of the map, for anybody
bool viewTag(Source &from, const char *tag);    // moves to a tag of the model
void viewFrame(const Map &map, float part, void (*handOver)());     // part of a step since then, 0..1
