/* Boreout DC: engine, tyres, knocks and music through the console's sound chip. GPL v3 */
#ifndef BD_SOUND_H
#define BD_SOUND_H
#include <stddef.h>
#include "game.h"
/* the order of NAMES in tools/bdata/sound.py */
enum { SND_SKID, SND_ROAD, SND_WIND, SND_SCRAPE, SND_CRASH, SND_NUDGE = 11, SND_GLASS = 14, SND_WALL = 18, SND_HORN = 21, SND_RUSH = 27, SND_SHIFT2 = 29, SND_BEEP = 31, SND_GO, SND_NEAR, SND_CHECK, SND_HEART, SND_MOVE, SND_PICK, SND_BACK, SND_SHIFT, SND_BLAZE, SND_CURB, SND_CARS, SND_VANS, SND_BIGS, NSND };
void sound_init(void *(*load)(const char *file, size_t *size));
void sound_engine(const char *file);
void sound_music(const char *file);                     /* NULL: silence. The song stays in memory: the drive rests during a race */
void sound_levels(int music, int effects);              /* 0 to 10 */
void sound_mono(int on);
void sound_play(int s, int vol);
void sound_crash(void);                                  /* the noise of a crash, for a camera that shows it once more */
void sound_frame(int driving);                          /* once a picture, menus too */
int  voices_open(void);                                 /* what the disc says aloud: how many there are */
void voices_play(int i);
void voices_close(void);
#endif
