// Sounds of the map, all in the memory of the sound chip (tools/mohdata/sounds.py).
// Voices and music come from the disc (moh_stream.h).
#pragma once
#include "moh_map.h"
struct SoundPlace { int entity, channel; Vec at; float volume, nearest, farthest, pitch; };     // full volume up to "nearest"
bool soundOpen(const char *path);       // the voices and the music, before anything else
bool soundInit(const char *path);
void soundVolume(float volume, float music);    // of everything and of the music, 0..1, for every picture
void soundMusic(const char *file);      // null: fades out
void soundAround(const char *file, float volume);       // the surroundings, null: silence
// The engine wants to know when a sound with "report" is over, also when it is not there.
extern void (*soundTold)(const char *file, const SoundPlace &place, uint32_t ms);       // every start
void soundReset();                      // silence, and nothing to report
void soundArchive(bool loading);        // what is still to report, for a saved game
void soundStart(const char *file, const SoundPlace &place, bool report);
void soundStop(int entity, int channel);
void soundLoop(const char *file, const SoundPlace &place);      // again after every step, or it ends
struct Ears { Vec at; float yaw; };
void soundTick(const Ears *ears, int count, Vec (*where)(int entity));     // once per step, after the others: who listens
