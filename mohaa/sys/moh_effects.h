// Smoke, sparks, muzzle flashes, bullet holes: the commands of the original
// effects ("originspawn ( model ... life ... )"), from animations of the
// entities and from the texts in map.dat (tools/mohdata/sprites.py).
#pragma once
#include "moh_map.h"
struct dtiki_s;
// "near": in the hands of the player "who", as only this one sees it. The others see
// the same weapon at another place, with "who" as the one who does not see that.
struct Source { int entity; struct dtiki_s *tiki; Vec axis[3], at; float scale; bool near; signed char who = -1; };
bool effectsInit(const Map &map);
// One command. False: not for effects. A block "( ... )" comes as several calls;
// "source" is asked for only at its beginning.
bool effectCommand(int entity, const char *const *args, int count);
void effectAt(const char *name, Vec at, Vec normal);       // "models/fx/bh_dirt_lite.tik"
void effectHole(const char *name, Vec at, Vec normal, float radius, float turn);
void effectTracer(Vec from, Vec to);
void effectsTick();                                         // emitters, after every step of the server
void effectsDraw(int player, const Vec camera[3], Vec eye, float seconds);     // between the layers of drawEnd(); seconds: 0 after the first view
