// Voices and music that are read from the disc while they play (tools/mohdata/streams.py).
// A thread fills rings in the memory of the sound chip. Only the game starts and
// stops the voices of the chip.
#pragma once
#include <cstdint>
constexpr int kLines = 4, kMusic = 4, kAround = 5, kRings = 6;      // people that speak at once, music, surroundings
struct Stream { uint32_t hash, sector : 24, volume : 8, samples : 30, music : 1, stereo : 1; };    // volume: 200 is as it was
bool streamInit(const char *path);
const Stream *streamFind(const char *file);
int streamRate(const Stream &stream);
void streamPlay(int ring, const Stream *stream, int voice);         // fills the ring; null: nothing any more
bool streamReady(int ring);                 // the voice may start now, ...
void streamStarted(int ring);               // ... and has
uint32_t streamMemory(int ring, int side);  // in the sound chip
uint32_t streamSamples(int ring);           // in a round of the ring
