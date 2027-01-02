/* A decoder for films in MPEG-2, in half the size: mpeg.c. (c) 2027 Pascal Papara. GPL v3 or later. */
#ifndef MPEG_H
#define MPEG_H
#include "ps2.h"
typedef struct { u8 *y, *c[2]; } Plane;     /* brightness, and two of colour with half the sides */
extern struct Mpeg { int w, h, line; int rate; Plane out; u32 bad, left_out; } mpeg;     /* w, h: of the small picture, multiples of 8; line: bytes of a line of brightness; rate: pictures in 1000 seconds */
u32 mpeg_start(u8 *room, u32 n);            /* room for three pictures. 0, or how much it would have to be */
int mpeg_picture(const u8 *p, const u8 *end, int hurry);     /* one picture with all that is before it. 1: mpeg.out is the next one to show. hurry: leaves out those no other needs. There have to be 8 bytes behind end */
const u8 *mpeg_code(const u8 *p, const u8 *end);   /* the next start code (0 0 1), or end - 3 at most */
int mpeg_rest(void);                        /* at the end: 1: there is one left */
#endif
