/* The discs of the PlayStation: what the creator writes (PS1.TOC and PS1.DAT) and original CDs in the drive.
 * Part of the PlayStation emulator, GPL v2 or later. */
#pragma once
#include <stdint.h>
#define DISCS 250

/* PS1.TOC: 2048 bytes with DiscFile, then 2048 bytes for each disc, all little endian */
typedef struct { char id[4]; uint16_t discs, pad; char name[40]; } DiscFile;         /* "PSD1" */
typedef struct {
	char title[40], serial[12];
	uint32_t at;                                /* where the disc starts in PS1.DAT, in sectors of 2048 bytes */
	uint32_t sectors, leadout;                  /* sectors in the file; LBA of the end */
	uint16_t size;                              /* of a sector in the file: 2048, 2336 or 2352 */
	uint8_t tracks, pal;
	uint32_t group;                             /* discs of one game have the same number, else 0 */
} DiscHead;                                    /* 72 bytes */
typedef struct {
	uint8_t number, mode, native, pad;          /* mode 0: music, native: its track on the disc in the drive */
	uint32_t lba, sectors, first;               /* first: sector in the file */
} DiscTrack;

enum { DRIVE_WAIT, DRIVE_READY, DRIVE_EMPTY, DRIVE_OPEN, DRIVE_WRONG };
extern DiscHead *disc_list; extern int disc_count, disc_now;       /* the discs on the one in the drive */
extern DiscHead disc;                          /* the one in the PlayStation */
extern struct { unsigned reads, waits, errors; } drive_stats;
int  drive_init(void);
int  drive_state(void);
void drive_look(void);                         /* examine the disc in the drive */
int  disc_select(int n);                       /* puts disc n into the PlayStation; 0: done */
void disc_lid(int frames);                     /* the lid of the PlayStation is open for that many pictures */
int  disc_frame(void);                         /* once a picture; 1: the lid of the PlayStation has just been opened */
void disc_pause(int on);                       /* the menu is open: music waits */
