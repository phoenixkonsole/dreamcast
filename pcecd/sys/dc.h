/* What the files of the Dreamcast version need from each other.
 * Part of the PC Engine CD emulator for the Dreamcast, GPL v3 or later. */
#ifndef DC_H
#define DC_H
#include <kos.h>
#include "pce.h"
#include "disc.h"
/* ---- dcvideo.c */
enum { SIZE_TV, SIZE_EXACT, SIZE_FULL, SIZES };
extern int screen_smooth, screen_lines, screen_size, screen_dim;
int screen_init(void);
void screen_target(void);                      /* the next picture of the emulator goes into the other texture */
void screen_show(int fresh);                   /* the newest texture and what text() and box() were given */
int text_width(const char *t);
void text(float x, float y, u32 color, const char *t);
void box(float x, float y, float w, float h, u32 color);
extern volatile u32 blanks;                    /* vertical blanks since the start */
/* ---- dcsound.c */
int sound_init(void);
void sound_put(const s16 *s, int n);
void sound_pause(int on);
void sound_music(int v);                       /* how loud the disc is, 0 to 15 */
extern int sound_fill, sound_holes;
/* ---- dcdisc.c */
enum { DRIVE_WAIT, DRIVE_READY, DRIVE_OPEN, DRIVE_EMPTY, DRIVE_WRONG };
#define GAMES 200
typedef struct { char kind, file[9], title[44]; u32 toc, dat, size; } Game;      /* kind H: HuCard, S: for the SuperGrafx, C: CD, R: a real CD */
extern Game games[GAMES]; extern int game_count;
int drive_init(void);
void drive_look(void);
int drive_state(void);
int drive_changed(void);                       /* since the last question another disc was put in */
int drive_disc(int n);                         /* CD number n is now the one in the unit. 0: it is */
void drive_out(void);                          /* no CD is in the unit */
u8 *drive_card(int n, u32 *size);              /* reads a HuCard */
extern struct { u32 reads, waits, errors; } drive_stats;
#endif
