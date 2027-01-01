/* The Mega CD, what its parts share. (c) 2026 Pascal Papara, GPL v2 or later */
#pragma once
#include "md.h"
typedef struct { u8 number, data; u32 lba, sectors, first; u8 native; } CdTrack;     /* first: its first sector in the file of data */
typedef struct { char id[4]; int tracks; u32 leadout; CdTrack track[99]; } CdDisc;
extern CdDisc cddisc;
/* the platform */
int cdisc_read(u32 lba, u8 *to);              /* 2048 bytes: 1, or 0 when they are not here yet, -1 cannot be read */
void cdisc_ahead(u32 lba);
void cdisc_music(u32 from, u32 to, int loop); /* sectors */
void cdisc_music_pause(int on);
void cdisc_music_stop(void);
int cdisc_music_at(void);                     /* sector that plays, -1: none */
void cdisc_volume(int v);                     /* 0..1024 */
int cdisc_tray(void);                         /* 0: a disc is in and closed, 1: open, 2: none */

#define PCM_MOST 700
extern struct Cd {
	u8 *prg;                                  /* 512 KB */
	u8 *word;                                 /* 256 KB as one piece, or two pieces of 128 KB */
	u8 *bram, *boot; int bram_dirty;
	u8 pcm[0x10000];
	u16 r[0x100];                             /* the gate array as the sub processor sees it, words */
	int mode1m, ret, dmna, bank, sub_reset, sub_bus;
	int irq;                                  /* bits 1..6 */
	int timer, sub_at, stopwatch, tick, over;
	int gfx_left;
	struct { u8 buf[8][2052]; int in, out, count; u32 lba, left; int seek, on, taken; u32 pos; int size, open; } dc;
	struct { int status, playing, paused, track, from, to, loop, volume, fade_to, fade_by; int fresh; } da;
	int games;
} cd;
extern s16 pcm_buf[PCM_MOST * 2]; extern int pcm_count;
void cd_sync(void);
void cd_irq(int n);
void cd_map(void);
int cdbios_main(u32 pc, u32 op), cdbios_sub(u32 pc, u32 op);
void cdbios_reset(void);
void cdbios_tick(void);                       /* 75 times a second */
int cdc_host(void);                           /* a word of a sector for one of the processors */
void cdc_start(void);                         /* sends the sector to where the register says */
void pcm_reset(void); void pcm_write(u32 a, u32 v); u32 pcm_read(u32 a); void pcm_run(int upto);
void cd_scale(void);
