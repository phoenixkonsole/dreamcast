/* The parts that only the Dreamcast has: picture, sound, drive. GPL v3 or later. */
#pragma once
#include "jag.h"
/* video.c */
int video_init(void);
void video_frame(void);                  /* shows screen, and what was written over it */
void video_plain(void);                  /* only what was written, before a plain ground */
void video_text(float x, float y, u32 colour, const char *t);
void video_box(float x, float y, float w, float h, u32 colour);
int video_text_width(const char *t);
extern int video_smooth, video_dim, video_square;
extern u32 video_us_load, video_us_wait;
/* sound.c */
int sound_init(void);
void sound_frame(void);                  /* takes what is new in sound_ring */
void sound_pause(int on);
/* drive.c */
enum { DRIVE_WAIT, DRIVE_READY, DRIVE_OPEN, DRIVE_EMPTY, DRIVE_WRONG };
#define GAMES 300
typedef struct { char file[16], title[48]; u32 at, size; } Game;
extern Game game[GAMES]; extern int games;
int drive_init(void);
int drive_state(void);
int drive_changed(void);                 /* counts the discs that were looked at */
void drive_look(void);
int drive_load(const Game *g, u8 *to, void (*progress)(u32 done, u32 all));
int drive_insert(int n);                 /* game n becomes the CD of the Jaguar; -1: the real one that is in the drive; 0: done */
int drive_real(void);                    /* a real disc of the Jaguar */
void drive_block(int on);                /* 1: cd_sector waits for the sector */
extern struct DriveStats { u32 reads, late, errors; } drive_stats;
