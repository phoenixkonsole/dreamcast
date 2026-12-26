// Sounds from sounds.dat with the 64 voices of the sound chip.
#pragma once
#include "ren_math.h"
bool soundInit(const char *folder);
void soundListener(Vec at, float yaw);
void soundPlay(int number, Vec at, float loud = 1, float reach = 60);   // reach: metres
void soundHere(int number, float loud = 1);                             // the same on both sides
void soundLoop(int number, float loud);                                 // one at a time, -1 ends it
void soundSay(int number);                                              // announcements, one after the other
void soundEngine(int slot, int owner, int number, Vec at, float loud, float speed);    // owner -1: silent; speed: 1 as recorded
void soundFrame(float dt, bool menu, int music);                        // every picture; music: 0 to 10
