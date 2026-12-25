// Music, read from the disc while it plays. GNU GPL v2.
//
// The converter (tools/sedc) turns the music into stereo ADPCM ("SADS"): a
// header of 2 KB, then blocks of 4 KB, 2 KB for the left and 2 KB for the
// right side, all of it on the borders of CD sectors.
#ifndef SAM_MUSIC_H
#define SAM_MUSIC_H

struct SamMusic;

SamMusic *Sam_MusicOpen(const char *file, long offset);  // NULL: not such a file
int Sam_MusicRate(const SamMusic *m);
void Sam_MusicClose(SamMusic *m);

#ifdef _arch_dreamcast
bool Sam_MusicStart(void);  // before all other sounds: it needs low channels
// the thread of the music does the rest
void Sam_MusicSet(SamMusic *m, float left, float right, bool loop);
bool Sam_MusicDone(const SamMusic *m);
#else
int Sam_MusicDecode(SamMusic *m, void *to, int bytes);  // 16 bit stereo
void Sam_MusicRewind(SamMusic *m);
#endif

#endif
