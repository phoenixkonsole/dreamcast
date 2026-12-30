/* Boreout DC: engine, tyres, knocks and music through the console's sound chip. GPL v3 */
#ifndef BD_SOUND_H
#define BD_SOUND_H
#include <stddef.h>
#include "game.h"
enum { SND_SKID, SND_ROAD, SND_WIND, SND_SCRAPE, SND_CRASH, SND_NUDGE = 7, SND_HORN = 9, SND_PASS = 11, SND_BEEP = 13, SND_GO, SND_MOVE, SND_PICK, SND_NEAR, SND_SHIFT, SND_BLAZE, NSND };
void sound_init(void *(*load)(const char *file, size_t *size));
void sound_engine(const char *file);
void sound_music(const char *file);                     /* NULL: silence. The song stays in memory: the drive rests during a race */
void sound_play(int s, int vol);
void sound_frame(int driving);                          /* once a picture, menus too */
#endif
