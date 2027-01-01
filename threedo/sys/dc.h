/* What the parts of the Dreamcast version know of each other. */
#ifndef DC_H
#define DC_H
#include <stdint.h>
/* picture */
extern int video_smooth, video_skip, video_dim;         /* bilinear filter; leave this field out; darkened below a menu */
int video_init(void);
void video_field(void);                                  /* before a field of the 3DO: where its lines go */
void video_show(void);                                   /* shows the last picture and the texts */
void video_text(int x, int y, uint32_t argb, const char *s);
void video_box(int x, int y, int w, int h, uint32_t argb);
int video_width(const char *s);
extern struct video_stats { uint32_t shown, lookup, us; } video_stats;
/* sound */
int sound_init(void);
void sound_sample(uint32_t both);
void sound_field(void);                                  /* sends what has gathered */
void sound_pause(void);
extern struct sound_stats { int lead, late; } sound_stats;
/* disc */
enum { DRIVE_BUSY, DRIVE_READY, DRIVE_OPEN, DRIVE_EMPTY, DRIVE_WRONG };
#define MOST_GAMES 200
struct game { uint32_t fad, sectors; char title[48]; };
extern struct game drive_game[MOST_GAMES]; extern int drive_games;       /* what is on the disc in the drive */
int drive_init(void);
int drive_state(void);
void drive_look(void);                                   /* examines the disc in the drive anew */
void drive_choose(int n);                                /* this one is in the 3DO; -1: none */
uint32_t drive_sectors(void); void drive_seek(uint32_t s); void drive_read(void *to, unsigned long n); int drive_there(uint32_t s);
extern struct drive_stats { uint32_t reads, waits, errors; } drive_stats;
/* memory card: the 32 KB the 3DO keeps its scores and saves in */
void nvram_load(void);
void nvram_watch(int now);                               /* once per field; now: do not wait */
extern int nvram_result;                                 /* 1: saved, -1: no card with room, 0: nothing new */
#endif
