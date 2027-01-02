/* Films that the emulator plays itself: film.c, and what it needs of the platform. (c) 2027 Pascal Papara. GPL v3 or later. */
#ifndef FILM_H
#define FILM_H
#include "mpeg.h"
#define FILM_ROOM (1024 << 10)
void film_look(u32 sector, u32 n);          /* the program has read these from the disc, and they are in its memory */
/* given by the platform */
u8 *film_begin(u32 at, u32 n);              /* stops the program; n bytes of film begin in this sector of the file. Room for the player, or NULL */
void film_end(void);
int film_more(u8 *to, u32 n);               /* up to n bytes of it; 0: none yet, -1: that was all */
void film_picture(const Plane *p, int w, int h, int line);      /* makes it ready, */
void film_show(void);                       /* and shows it */
u64 film_us(void);
int film_wait(void);                        /* a moment. 1: the player has had enough */
#endif
