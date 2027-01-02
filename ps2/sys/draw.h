/* What the graphics chip wants from the picture of the platform: polygons in the manner of the PowerVR.
 * (c) 2027 Pascal Papara. GPL v3 or later. */
#ifndef DRAW_H
#define DRAW_H
#include "ps2.h"
/* a corner, laid out like the PowerVR takes it: x, y in points of 640 x 480, z grows towards the eye (1/w) */
typedef struct { u32 flags; float x, y, z, u, v; u32 argb, oargb; } Corner;
enum { L_OPAQUE, L_CUT, L_BLEND, LISTS };           /* drawn one after the other; L_CUT leaves out what has little alpha */
enum { F_ALWAYS, F_NEARER, F_NEAR_OR_SAME, F_NEVER };   /* depth: when a point is drawn */
enum { B_ZERO, B_ONE, B_ALPHA, B_REST, B_DARK, B_COLOUR };  /* factors of the new point and the one that is there; B_REST: 1 - alpha */
enum { T_NONE, T_1555, T_4444, T_565, T_YUV };     /* T_YUV: two points share their colour; only for films */
typedef struct {
	s16 tex;                            /* -1: none */
	u8 list, depth, write;
	u8 src, dst;
	u8 smooth, clamp_u, clamp_v;
	u8 texalpha;                        /* the alpha of the texture counts */
	u8 plain;                           /* the colour of the corners does not count: only the texture */
	u8 offset;                          /* oargb is added */
	u8 tile[4];                         /* only inside: left, top, right, bottom in blocks of 32 points; right 0: everywhere */
} Look;
void draw_look(const Look *l);              /* for the following polygons */
Corner *draw_room(int n);                   /* space for n corners of one strip; the last gets flags END */
void draw_done(int n);
#ifdef DREAMCAST
#define VERTEX 0xE0000000u
#define END 0xF0000000u
#else
#define VERTEX 0u
#define END 1u
#endif
int draw_texture(int old, int w, int h, int format);        /* a power of two each, 8 to 1024; -1: no space */
void draw_rows(int tex, int y, int n, const u16 *points);   /* n: a multiple of 4 */
void draw_free(int tex); void draw_gives(void);      /* places that are kept for the next textures go back */
void draw_clear(void);                      /* forgets the scene */
void draw_show(void);                       /* shows it, and keeps it: what comes now is drawn over it */
int draw_full(void);                        /* there is no more space for corners */
int draw_busy(void);                        /* no new scene can be taken now without waiting */
int draw_target(int old, float *w, float *h);      /* the scene so far as a texture; w, h: the part of it that is used; -1: no space */
#endif
