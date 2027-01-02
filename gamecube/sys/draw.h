/* What is drawn: polygons as the PowerVR takes them, in three lists. On the Dreamcast video.c does it, for tests on the PC tests/host.c.
 * (c) 2027 Pascal Papara. GPL v3 or later. */
#ifndef DRAW_H
#define DRAW_H
#include "gc.h"
/* a corner: x, y in points of 640 x 480, z grows towards the eye (1/w) */
typedef struct { u32 flags; float x, y, z, u, v; u32 argb, oargb; } Corner;
#define VERTEX 0xE0000000u
#define END 0xF0000000u
enum { L_OPAQUE, L_CUT, L_BLEND, LISTS };           /* drawn one after the other; within a list in the order in which they come */
enum { T_NONE, T_1555, T_4444, T_565 };
enum { S_MODULATE = 1, S_DECAL = 2, S_BOTH = 3 };   /* colours: texture * corner, alpha of the texture; corner under texture; as 1, alpha multiplied, too */
typedef struct {
	s16 tex;                            /* -1: none */
	u8 list, depth, write;              /* depth: when a point is drawn, as the PowerVR counts it: 4 nearer, 6 nearer or same, 7 always */
	u8 src, dst;                        /* factors, as both chips count them: 0 zero, 1 one, 2 the other colour, 3 1 - that, 4 alpha, 5 1 - alpha, 6 alpha there, 7 1 - that */
	u8 clamp_u, clamp_v, flip_u, flip_v, smooth, shade, texalpha, offset, cull;    /* cull: 0 no, 2 and 3 one of the sides */
	u8 tile[4];                         /* only inside: left, top, right, bottom in blocks of 32 points; right 0: everywhere */
} Look;
void draw_look(const Look *l);
Corner *draw_room(int n);                   /* space for n corners; the last one of each strip gets flags END */
void draw_done(int n);
int draw_full(void);                        /* there is no space for more in this scene */
int draw_count(int list);
void draw_threshold(int alpha);             /* L_CUT leaves out what has less */
int draw_texture(int old, int w, int h, int format);     /* a power of two each; -1: no space */
void draw_rows(int tex, int y, int n, const u16 *points);
void draw_free(int tex);
int draw_shot(int old, int w, int h, float sx, float sy);     /* the scene so far as a texture: so many of its points are used, a power of two or not. sx, sy: from the screen to there */
void draw_shot_size(int tex, int *w, int *h);
void draw_drop(void);                       /* forgets the scene */
void draw_show(int show);                   /* the scene is complete */
void draw_memory(const u32 *words, int w, int h, int stride);         /* a picture that the program made in memory, YUYV; stride in bytes */
#endif
