/* Atoll Nord: the demo mode as one plays it, and what main.c lends it. (c) 2026 Pascal Papara, GPL v3 */
#ifndef ATOLL_MISSION_H
#define ATOLL_MISSION_H
#include <stdint.h>
/* main.c */
uint8_t *load(const char *name, uint32_t *size);
void  play(int s, int vol, int pan);
void  middle(float y, float size, uint32_t c, const char *s);
void  bar(float x, float y, float w, float k, uint32_t c);
void  row(float y, int n, const char *what, const char *value);
const char *say(const char *e, const char *d);
enum { S_SHOT, S_BOLT, S_HIT, S_BOOM, S_STEP, S_HURT, S_LOAD, S_ALERT, S_PULSE, S_DONE, S_SEA, NSOUND };
#define WHITE 0xffffffff
#define SAND 0xffffe2a0
#define GREY 0xffb8c4c8
/* mission.c */
int   mission_there(void);                               /* is there one on the disc? */
int   mission_begin(int level, int german, int again);              /* 0: it runs; else nothing has changed but the island in use */
void  mission_end(void);
void  own_sounds(void);                                  /* main.c: those of our own game again */
void  mission_frame(uint32_t held, uint32_t pressed, int left, int right, float x, float y, float dt);       /* x, y: -1 .. 1 of the stick */
void  mission_over(void);
int   mission_film(void);                                /* one is being shown that cannot be paused, only left out */
void  mission_quiet(void);                               /* paused: nobody speaks */
void  mission_goals(float y);                            /* what is to be done, for the pause */
#ifdef TOUR
void  mission_tour(uint32_t *held, uint32_t *pressed, int *left, int *right, float *x, float *y);
#endif
#endif
