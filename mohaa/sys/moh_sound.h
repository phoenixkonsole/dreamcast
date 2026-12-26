// Sounds of the map, all in the memory of the sound chip (tools/mohdata/sounds.py).
#pragma once
#include "moh_map.h"
struct SoundPlace { int entity, channel; Vec at; float volume, nearest, farthest, pitch; };     // full volume up to "nearest"
bool soundInit(const char *path);
void soundVolume(float volume);         // of everything, 0..1
// The engine wants to know when a sound with "report" is over, also when it is not there.
void soundStart(const char *file, const SoundPlace &place, bool report);
void soundStop(int entity, int channel);
void soundLoop(const char *file, const SoundPlace &place);      // again after every step, or it ends
struct Ears { Vec at; float yaw; };
void soundTick(const Ears *ears, int count);                    // once per step, after the others: who listens
