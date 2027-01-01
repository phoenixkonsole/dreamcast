/* Between the graphics processor of the PSP (ge.c) and the PowerVR (video.c) or the PC (tests/host.c).
 * (c) 2026 Pascal Papara. GPL v3 or later.
 *
 * Corners are what the PowerVR takes. They are always in the places of the screen; a picture that becomes a texture is made smaller on its way. */
#ifndef DRAW_H
#define DRAW_H
#include "psp.h"
typedef struct { u32 flags; float x, y, z, u, v; u32 argb, more; } Corner;
#define VERTEX 0xE0000000
#define END 0xF0000000
enum { L_OPAQUE, L_CUT, L_BLEND, LISTS };
enum { T_1555, T_565, T_4444, T_PAL4, T_PAL8, T_DRAWN, T_TURN = 16 };     /* T_DRAWN: made by draw_to_texture(). T_TURN: with one of the first three, red and blue are as the PSP has them */
enum { F_NEARER, F_ALWAYS, F_CLOSER, F_NEVER };     /* as near or nearer; always; only nearer */
enum { B_ZERO, B_ONE, B_OTHER, B_NOT_OTHER, B_ALPHA, B_NOT_ALPHA, B_DST, B_NOT_DST };      /* as the PowerVR counts them */
enum { E_REPLACE, E_MODULATE, E_DECAL, E_MODULATE_ALPHA };
typedef struct { s16 tex; u8 list, depth, write, cull, clamp_u, clamp_v, smooth, src, dst, env, texalpha, offset, fog, flat, pal; u8 tile[4]; } Look;      /* tile: x0 y0 x1 y1 in 32 points, the last ones included */
void draw_look(const Look *l);
Corner *draw_room(int n); int draw_left(void);                           /* never NULL. Strips, the last corner of each is an END */
void draw_done(int n);
int draw_texture(int old, int w, int h, int format, const void *s, int pw, int ph);      /* the slot, -1: no memory. Pixels in rows, T_PAL4 two to a byte, the left one low. Only the first pw x ph of them are needed */
extern u32 draw_all;                                /* after a texture with T_TURN: the bits that all of its points have, in pairs */
void draw_part(int t, int x, int y, int w, int h, const u8 *s);      /* into a T_PAL8 (made with s = NULL), y and h are even */
void draw_free(int t);
void draw_palette(int from, int n, const u32 *argb); /* of 1024 entries; valid for the picture that is made now */
void draw_fog(u32 argb);
int draw_begin(void);                               /* an empty picture. 0: this one will not be shown, there is no time */
extern int draw_early;                              /* this picture will be on the screen: it may go to the chip in parts when there is no more room */
int draw_sent(void);                                /* that has happened: it cannot start anew */
void draw_show(void);
int draw_to_texture(int old, int w, int h);         /* what was drawn becomes a texture of this size (points of the PSP). The slot */
int draw_frame(int old, const void *at, int width, int format);      /* the 480 x 272 points at this place as a texture of 512 x 512 */
int draw_overlay(int old, void *at, int width, int format, u32 key);      /* only those that are not key, which are set to key. -1: none */
int plat_touched(u32 at);                           /* has the program used this part of the video memory itself? */
int plat_written(u32 at, u32 n); void plat_clean(u32 at, u32 n); u32 plat_version(u32 at);     /* and has it written there since plat_clean()? The MMU knows, nothing is read */
/* for what is not drawn by the lists of the program, see quake.c: a picture begins; the colours that are set now */
void ge_own_begin(void); void ge_colours(u32 *c);
extern float view_sx, view_sy, view_ox, view_oy;    /* from the PSP's 480 x 272 to the screen */
#endif
