/* What the picture of the platform takes: polygons in the manner of the PowerVR. (c) 2026 Pascal Papara. GPL v3 or later. */
#ifndef DRAW_H
#define DRAW_H
#include "nds.h"
/* a corner, laid out like the PowerVR takes it: x, y in points of 640 x 480, z grows towards the eye (1/w) */
typedef struct { u32 flags; float x, y, z, u, v; u32 argb, oargb; } Corner;
enum { L_OPAQUE, L_CUT, L_BLEND, LISTS };           /* L_CUT leaves out what has little alpha, L_BLEND is drawn last, in its order */
enum { F_ALWAYS, F_NEARER, F_NEAR_OR_SAME, F_BEHIND };      /* F_BEHIND: farther than what is there */
enum { B_ZERO, B_ONE, B_ALPHA, B_REST };            /* factors of the new point and the one that is there; B_REST: 1 - alpha */
enum { T_1555, T_4444, T_565, T_PAL8 };             /* T_PAL8: one of four palettes of 256 colours, that of the chip itself */
typedef struct {
	s16 tex;                            /* -1: none */
	u8 list, depth, write, src, dst, smooth;
	u8 clamp_u, clamp_v, flip_u, flip_v;
	u8 texalpha;                        /* the alpha of the texture counts */
	u8 offset;                          /* oargb is added */
	u8 bank;                            /* palette of T_PAL8 */
	u8 decal;                           /* the texture lies over the colour by its alpha */
	u8 fog, pad;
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
int tex_new(int w, int h, int format);      /* powers of two from 8 on; -1: no space */
void tex_free(int t);
/* 8 x 8 points at a time, tx and ty count these. The points are in the order of the PowerVR: see TW */
void tex_tile8(int t, int tx, int ty, const u8 *p); void tex_tile16(int t, int tx, int ty, const u16 *p);
void tex_done(void);                        /* after the last of them */
#define TW(x, y) (((y) & 1) | ((x) & 1) << 1 | ((y) & 2) << 1 | ((x) & 2) << 2 | ((y) & 4) << 2 | ((x) & 4) << 3)
int tex_target(int old);                    /* a texture of 256 x 256 that the picture so far goes to, see draw_capture */
void draw_palette(int from, int n, const u16 *argb1555);
void draw_show(int show);                   /* the scene is complete; 0: forget it */
/* what is drawn from now on goes into a texture, in points of 256 x 192, until it is called with -1 */
int draw_capture(int t);
int draw_late(void);
void draw_fog(const u8 *density, u32 colour, float from, float to);
extern struct Place { float x, y, s; u8 on; } place[2];      /* the upper and the lower screen on the picture */
extern int smooth_all;
static inline u16 swap_rb(u32 v) { return (v & 0x83E0) | (v & 31) << 10 | (v >> 10 & 31); }
/* gx.c draws its polygons between two layers */
void gx_draw(const struct Place *p, float x0, float y0, float x1, float y1, float shift, float zbase);
extern int gx_any;
#endif
