// Reading from the disc in pieces of 64 KB through one buffer for all files:
// single small readings take 16 ms each, seeking on a real disc even longer.
#pragma once
#include <cstddef>
struct Disc { int file; long at, size; };
bool discOpen(Disc &disc, const char *path);
// Everything goes through here, the thread for voices and music, too. EXTRA=-DMOH_DISC makes an
// emulator as slow as a drive (guessed: 150 ms to another place, 1 MB a second).
enum DiscUse { DISC_REST, DISC_ANIMS, DISC_STREAMS, DISC_AHEAD, DISC_USES };
long discPull(int fd, long at, void *to, long bytes, DiscUse use);
void discLog(const char *when);         // the jumps and waits since the last time
extern DiscUse discUse;                 // for discRead
// Reads ahead in the thread of moh_stream.cpp, one place at a time; discRead then finds it in memory.
bool discAhead(const Disc &disc, long at, size_t bytes);        // false: busy, or there is no thread
bool discHas(const Disc &disc, long at, size_t bytes);
void discServe();                       // the thread calls this again and again
extern bool discThread;
const char *discLast();                 // the last reading, for moh_crash.cpp: "sounds.dat 4096+65536: 65536"
void discLoaded();                      // gives memory back that only the loading needs
size_t discRead(Disc &disc, void *to, size_t bytes);
