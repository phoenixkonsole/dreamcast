/* What the driver of the video chip wants from the picture of the platform: polygons in the manner of the PowerVR.
 * (c) 2026 Pascal Papara. GPL v3 or later. */
#ifndef DRAW_H
#define DRAW_H
#include "x.h"
/* a corner, laid out like the PowerVR takes it: x, y in points of 640 x 480, z grows towards the eye (1/w) */
typedef struct { u32 flags; float x, y, z, u, v; u32 argb, oargb; } Corner;
enum { L_OPAQUE, L_CUT, L_BLEND, LISTS };           /* drawn one after the other; L_CUT leaves out what has little alpha */
enum { F_NEVER, F_LESS, F_SAME, F_NOT_NEARER, F_NEARER, F_NOT_SAME, F_NEAR_OR_SAME, F_ALWAYS };     /* as the PowerVR counts them: z against the one that is there */
enum { B_ZERO, B_ONE, B_OTHER, B_NOT_OTHER, B_ALPHA, B_REST, B_DST_ALPHA, B_DST_REST };    /* also: OTHER is the colour that is there for the source, and the new one for what is there */
enum { T_NONE, T_1555, T_4444, T_565 };
typedef struct {
	s16 tex;                            /* -1: none */
	u8 list, depth, write, src, dst;
	u8 smooth, clamp_u, clamp_v, flip_u, flip_v;
	u8 texalpha;                        /* the alpha of the texture counts */
	u8 offset;                          /* oargb is added */
	u8 cull;                            /* 2, 3: triangles that turn one way or the other are left out */
	u8 tile[4];                         /* only inside: left, top, right, bottom in blocks of 32 points; right 0: everywhere */
} Look;
void draw_look(const Look *l);              /* for the following polygons */
Corner *draw_room(int n);                   /* space for n corners of one strip, 250 at most; the last gets flags END */
void draw_done(int n);
#ifdef DREAMCAST
#define VERTEX 0xE0000000u
#define END 0xF0000000u
#else
#define VERTEX 0u
#define END 1u
#endif
/* a power of two each. order 0: in lines, 1: as the Xbox puts squares into its memory; for the PowerVR that is the same with the sides exchanged. -1: no space.
 * points NULL: only the place, what goes there comes in pieces */
int draw_texture(int old, int w, int h, int format, const u16 *points, int order);
u32 draw_space(void); void draw_rows(int tex, int y, int n, const u16 *points);     /* n lines from line y on */
void draw_free(int tex);
void draw_show(int show);                   /* the scene is complete; 0: forget it */
int draw_any(void);                         /* corners so far */
/* a picture that the program made itself: from (linear) memory to the screen */
void draw_memory(u32 address, u32 pitch, int bytes, int w, int h, int fifteen);
#endif
