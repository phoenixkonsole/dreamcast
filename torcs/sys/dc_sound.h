/* Engines, tyres, crashes, music. (c) 2026 Pascal Papara, GPL v3 */
#ifndef DC_SOUND_H
#define DC_SOUND_H
#include "data.h"
#include "dc_render.h"
extern int snd_music_vol, snd_fx_vol;                       /* 0..10 */
void snd_start(const BaseFile *b);
void snd_play(int fx, int vol);
void snd_music(int on);
void snd_poll(void);                                        /* gives the music more to play */
void snd_race(const View *v, int n, const int *engines, const float *scales);         /* each frame; n 0: silence. By index of the car: its engine, how fast that turns */
#endif
