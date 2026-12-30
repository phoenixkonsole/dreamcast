/* The Saturn disc as the creator stores it (tools/gdicreator/creator/saturn.py), all little endian. */
#pragma once
#include "core.h"
typedef struct {
	u8 number, control;           /* 0x41 data, 0x01 music */
	u8 mode;                      /* of the sectors: 1, 2 */
	u8 native;                    /* the track of the Dreamcast disc with this music */
	u32 fad, sectors;             /* where it starts, how long it is */
	u32 first;                    /* data: its first sector in SATURN.DAT */
} DiscTrack;
typedef struct {
	char id[4];                   /* SAT1 */
	u16 size;                     /* of a sector in SATURN.DAT: 2048, or 2336 (from the subheader on); 2352: a real CD */
	u8 tracks, region;            /* region of the console: 1 Japan, 4 America, 12 Europe */
	u32 leadout, sectors;         /* sectors in SATURN.DAT */
	char product[16], title[112];
	DiscTrack track[99];
} DiscIndex;
extern DiscIndex disc;

/* the platform */
int disc_open(DiscIndex *);                    /* reads SATURN.TOC, 0: fine */
int disc_data(u32 sector, void *to);           /* a sector of SATURN.DAT: 1, or 0 when it has not arrived */
void disc_ahead(u32 sector);                   /* will be wanted soon */
void disc_music(const DiscTrack *t, u32 fad, u32 end);  /* called as long as music plays, with the position */
void disc_music_stop(void);
int disc_tray(void);                           /* 0: closed */
extern int disc_patient;         /* 1: disc_data waits for the drive, for directories */
extern u32 (*disc_left)(void);   /* how much memory is free, if somebody knows */
void disc_let_go(void);          /* gives back the memory with the directories */
