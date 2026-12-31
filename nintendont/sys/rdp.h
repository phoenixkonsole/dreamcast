/* The drawing processor, see rdp.c. (c) 2026 Pascal Papara. GPL v3 or later. */
#ifndef RDP_H
#define RDP_H
#include "draw.h"
typedef struct { float x, y, iw, z, s, t, r, g, b, a, fog; u32 stamp, argb, oargb; } Point;     /* x, y in points of the N64's picture; iw: 1/w, 0 if flat; s, t in texels; colours 0..1. stamp: argb and oargb are right in this mode */
#define POINT_FLOATS 11
typedef struct { u8 fmt, siz, pal, cs, ct, ms, mt, masks, maskt, shs, sht; u16 line, tmem; s16 sl, tl, sh, th; } Tile;      /* sl.. in quarters of a texel */
extern struct Rdp {
	u32 hi, lo;                         /* other modes */
	u32 comb[2];
	u32 fill, prim, env, blend, fog; u8 lod, minlod;
	u16 primz;
	Tile tile[8];
	struct { u32 addr; int fmt, siz, width; } timg, cimg; u32 zimg;
	s16 sx0, sy0, sx1, sy1;             /* scissor in quarters */
	int by_list;                        /* 1: triangles come from gfx.c, 2: from there with whole places in the texture even without perspective, 0: from the program itself */
	int tight;                          /* bits 6 to 9: the open part ends well inside the picture at the left, right, top, bottom; below 0: not known yet */
	float width, height;                /* of the picture shown */
	int dirty;                          /* bits: 1 colours or modes, 2 texture */
	int tri_tile;
} rdp;
enum { CYC_1, CYC_2, CYC_COPY, CYC_FILL };
#define CYCLE (rdp.hi >> 20 & 3)
#define ZCMP (rdp.lo & 16)
#define ZUPD (rdp.lo & 32)
void rdp_command(const u32 *w);
void rdp_settle(void);                              /* what was loaded has to be in the TMEM now: the program goes on */             /* one command of known length, except triangles and rectangles with texture */
void rdp_triangle(const Point *a, const Point *b, const Point *c, int tile, int textured, int shaded);
/* Many triangles in a row in the same look. rdp_same_look: 1 if the next ones may come together (what they need is in rdp_same then), 0 if one has to go through
 * rdp_triangle first, -1 if these never may. Then rdp_same_colour for corners with an old stamp, and rdp_same_draw for up to RUN triangles */
#define RUN 10
extern struct Same { float most; int solid; u32 stamp; } rdp_same;       /* most: with a larger 1/w it is not the same any more; solid: no colours needed */
int rdp_same_look(int tile, int textured, int shaded); void rdp_same_colour(Point *p); void rdp_same_draw(const Point **v, int n);
void rdp_rect(int x0, int y0, int x1, int y1);      /* fill rectangle, quarters */
void rdp_texrect(int x0, int y0, int x1, int y1, int tile, int s, int t, int dsdx, int dtdy, int flip);
void rdp_image(u32 at, u32 tlut, int stride, int x, int y, int w, int h, int fmt, int siz, float px, float py, float ds, float dt, int flip_x, int flip_y, int pal);
void rdp_piece(int fmt, int siz, int pal, int line, int tmem, int clamp, float w, float h, float x, float y, float ds, float dt, int flip_x, int flip_y);
void rdp_target(void);                      /* before something is drawn: is it for the picture? */
int rdp_late(void); int rdp_screen(const u32 *c);                         /* this picture will not be shown: nothing needs to be drawn */
extern u32 rdp_list, rdp_again; void rdp_restart(void);       /* the list that is drawn; one that has to be drawn once more, because a picture was left out that is asked for now */
extern int rdp_skips;                       /* as long as this is true, nothing at all needs to be done for things that are drawn */
void rdp_none(void);                        /* something would have been drawn */
#define RDP_CORNERS 0x436F726E                      /* behind command 1: a triangle as three corners, from rspknown.c */
#endif
