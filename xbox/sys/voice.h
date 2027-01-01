/* Between the sound processor of the Xbox (apu.c) and what makes sound here: one voice there is one or two channels of the AICA.
 * (c) 2026 Pascal Papara. GPL v3 or later. */
#ifndef VOICE_H
#define VOICE_H
#include "x.h"
#define VOICES 256
enum { V_U8, V_S16, V_S24, V_S32, V_ADPCM };        /* ADPCM: blocks of 36 bytes a channel for 64 samples */
typedef struct {
	u8 on, paused, stream, loop, format, channels;
	u32 base, at, from, to;             /* where the samples are (by the table of pages); which one is heard, where the loop begins, the last one */
	u32 rest; u32 step;                 /* fractions of a sample and samples for each of 48000 in a second, both with 16 bits behind the point */
	u16 left, right;                    /* 256: as loud as it is */
	u8 seg[2], segs[2], ssl; u16 seg_base[2];
	u16 number;                         /* counts up with every start */
} Voice;
extern Voice voice[VOICES];
u32 voice_page(u32 linear);                 /* the address in memory of a byte of the samples; the next page may be somewhere else */
/* by the platform */
void voice_start(int v);                    /* from voice[v].at on. Also after a jump */
void voice_change(int v);                   /* speed, loudness or pause are different */
void voice_stop(int v);
void voice_mix(u32 samples);                /* so many of the 48000 in a second have passed, before the voices move on */
#endif
