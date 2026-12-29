/* The drive of the Dreamcast (dcdisc.c). */
#pragma once
enum { DRIVE_WAIT, DRIVE_READY, DRIVE_OPEN, DRIVE_EMPTY, DRIVE_WRONG };
int drive_init(void);            /* starts the thread that reads */
int drive_state(void);           /* one of the above */
void drive_look(int boot);       /* reads the disc that lies in the drive; boot: the one that was started from, may be ours */
void drive_block(int on);        /* 1: disc_data waits for the sector, while a program is started */
void drive_frame(void);          /* once a picture */
extern struct { unsigned reads, waits, errors; } drive_stats;
