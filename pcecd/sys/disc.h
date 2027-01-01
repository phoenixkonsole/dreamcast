/* A disc of the PC Engine: what the creator writes, and what the platform must be able to do.
 * CDnnn.TOC: a DiscIndex. CDnnn.DAT: the data tracks as sectors of 2048 bytes, one after the other.
 * Part of the PC Engine CD emulator for the Dreamcast, GPL v3 or later. */
#ifndef DISC_H
#define DISC_H
#include "pce.h"
typedef struct { u8 number, control, native, zero; u32 lba, sectors, first; } DiscTrack;       /* control 4: data. lba: from the start of the disc, without the 150 of the lead-in. first: in CDnnn.DAT. native: music is this track of our disc */
typedef struct {
	char id[4];                                /* PCE1 */
	u8 tracks, sgx, zero[2]; u32 leadout, sectors;
	char title[64], product[16];
	DiscTrack track[99];
} DiscIndex;
extern DiscIndex disc;
const DiscTrack *disc_track_at(u32 lba);
s32 disc_place(u32 lba);                       /* the sector in CDnnn.DAT, -1: no data */
int disc_sector(u32 lba, u8 *to);              /* 1: 2048 bytes are there, 0: not yet, -1: there is no data */
void disc_ahead(u32 lba);
void disc_play(u32 from, u32 to, int again);   /* music, from and to: lba */
void disc_pause(int on);
void disc_stop(void);
int disc_playing(void);
u32 disc_position(void);                       /* lba that is heard */
void disc_volume(int v);                       /* 0 to 256 */
#endif
