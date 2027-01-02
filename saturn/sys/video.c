/* The picture of the Saturn, drawn by the PowerVR. Part of the Saturn emulator, GPL v2 or later.
 *
 * VDP2: each scroll screen is a texture that wraps around, big enough for what can be seen of the map. Its
 * squares of 8 x 8 dots remember which character they show; only what has changed is made again. A screen is
 * then a few rectangles: squares without dots are left out, full ones go to the opaque list, where the
 * PowerVR throws hidden dots away for nothing.
 * VDP1: every sprite and polygon is a quad at the full 640 x 480. Its texture is kept until the video memory
 * or the colours below it are written.
 * The colours of the Saturn have 15 bits, so have the textures. A screen with 16 or 256 colours whose squares all take
 * them from the same 256 has a texture of numbers instead, and the PowerVR looks the colours up: when they change,
 * and in many games they do so all the time, no texture is made again. */
#include <malloc.h>
#include <stddef.h>
#include <kos.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>
#include "vdp1.h"
#include "vdp2.h"
#include "vidshared.h"
#include "yabause.h"
#include "saturn.h"
#include "video.h"
#include "sh2jit.h"

int video_filter = FILTER_SHARP, video_full, video_dim;
__typeof__(video_stats) video_stats;

/* ---- texture memory */
#define LAYER_MEM   (3072 * 1024)
static u32 layer_mem, ring_mem, ring_size, font_mem, lines_mem;       /* offsets in texture memory */

static u8 spread[256][2];                    /* unused high byte: bits 0-3 of y and x for a square */
static u16 part[1024];                       /* bits spread to even places */
static u8 order[64];                         /* dot (y * 8 + x) of each place in a twiddled square */
static void tables(void) {
	for (int i = 0; i < 1024; i++) { u32 v = 0; for (int b = 0; b < 8; b++) v |= ((i >> b) & 1) << (2 * b); part[i] = v; }
	for (int y = 0; y < 8; y++) for (int x = 0; x < 8; x++) order[part[y] | part[x] << 1] = y * 8 + x;
}
/* place of a square in a twiddled texture of 1 << lw by 1 << lh squares */
static inline u32 place(u32 x, u32 y, int lw, int lh) {
	int m = lw < lh ? lw : lh;
	u32 k = (1 << m) - 1;
	return (part[y & k] | (u32)part[x & k] << 1) + (((lw > lh ? x : y) >> m) << (2 * m));
}
/* 64 dots go through the store queues; the caller has set QACR0 and 1 */
static inline void put_square(u32 to, const u16 *dots) {
	u32 *q = (u32 *)(0xE0000000 | ((0x11000000 + to) & 0x03FFFFE0));
	const u32 *s = (const u32 *)dots;
	for (int n = 4; n--; q += 8, s += 8) {
		q[0] = s[0]; q[1] = s[1]; q[2] = s[2]; q[3] = s[3]; q[4] = s[4]; q[5] = s[5]; q[6] = s[6]; q[7] = s[7];
		__asm__("pref @%0" : : "r"(q) : "memory");
	}
}
/* the same from eight lines of the picture: always four dots at once, two of two lines */
static inline void put_lines(u32 to, const u16 *const *line, int x) {
	u32 *q = (u32 *)(0xE0000000 | ((0x11000000 + to) & 0x03FFFFE0));
	for (int k = 0; k < 4; k++, q += 8) {
		const u16 *const *l = line + (k & 1) * 4; const int at = x + (k & 2) * 2;
#define FOUR(i, a, b) do { const u32 A = *(const u32 *)(a), B = *(const u32 *)(b); q[i] = (A & 0xFFFF) | B << 16; q[i + 1] = A >> 16 | (B & 0xFFFF0000); } while (0)
		FOUR(0, l[0] + at, l[1] + at); FOUR(2, l[2] + at, l[3] + at); FOUR(4, l[0] + at + 2, l[1] + at + 2); FOUR(6, l[2] + at + 2, l[3] + at + 2);
#undef FOUR
		__asm__("pref @%0" : : "r"(q) : "memory");
	}
}
static inline void put_numbers(u32 to, const void *dots) {
	u32 *q = (u32 *)(0xE0000000 | ((0x11000000 + to) & 0x03FFFFE0)); const u32 *s = dots;
	for (int n = 2; n--; q += 8, s += 8) {
		q[0] = s[0]; q[1] = s[1]; q[2] = s[2]; q[3] = s[3]; q[4] = s[4]; q[5] = s[5]; q[6] = s[6]; q[7] = s[7];
		__asm__("pref @%0" : : "r"(q) : "memory");
	}
}
static void textures_begin(void) { sq_lock((void *)0x11000000); }
static void textures_end(void) { sq_wait(); sq_unlock(); }

/* ---- colours: the colour RAM as texture dots, without and with the two colour offsets */
static u16 colors[3][2048] __attribute__((aligned(32)));
static u16 colors_time[3][128], big_time[3][8], color_time[3][2048 + 256], offset_time[3];      /* when 16, 256 and one of them changed */
static u8 color_msb[2048];
static int offset_now[3][3], color_mode = -1;
static u16 cram_done;
static const u8 *channel(int v, int c) {     /* a channel of 5 bits with the offset added */
	static u8 t[3][3][32]; static int have[3][3] = { { 999, 999, 999 }, { 999, 999, 999 }, { 999, 999, 999 } };
	int o = offset_now[v][c];
	if (have[v][c] != o) { have[v][c] = o; for (int i = 0; i < 32; i++) { int x = (i << 3 | i >> 2) + o; t[v][c][i] = x < 0 ? 0 : x > 255 ? 31 : x >> 3; } }
	return t[v][c];
}
static inline u16 plain(u32 c) { return 0x8000 | (c & 0x1F) << 10 | (c & 0x3E0) | (c >> 10 & 0x1F); }
static inline u16 rgb(int v, u32 c) {        /* the Saturn has red below, the texture blue */
	if (!v) return plain(c);
	return 0x8000 | channel(v, 0)[c & 31] << 10 | channel(v, 1)[c >> 5 & 31] << 5 | channel(v, 2)[c >> 10 & 31];
}
static int signed9(int v) { return (v & 0xFF) - (v & 0x100); }
/* A colour offset is left to the PowerVR where it can do it: it adds exactly, but instead of taking away it
 * darkens. That is the same at both ends of a fade and close between them, so a dark offset that stays
 * (drawn four times) is put into the textures, a moving one makes none of them again. */
typedef struct { u8 mul[3], plus[3]; } Tint;                        /* red, green, blue */
static void offsets_of(const Vdp2 *r, int v, int *o) {
	o[0] = v == 1 ? signed9(r->COAR) : v ? signed9(r->COBR) : 0; o[1] = v == 1 ? signed9(r->COAG) : v ? signed9(r->COBG) : 0; o[2] = v == 1 ? signed9(r->COAB) : v ? signed9(r->COBB) : 0;
}
static int same_offsets(void) {              /* in all parts of the picture */
	const Vdp2 *a = &vdp2_band[0].regs;
	for (int i = 1; i < vdp2_bands; i++) { const Vdp2 *b = &vdp2_band[i].regs; if (a->CLOFEN != b->CLOFEN || a->CLOFSL != b->CLOFSL || memcmp((void *)&a->COAR, (void *)&b->COAR, 12)) return 0; }
	return 1;
}
static void make_colors(const Vdp2 *r) {
	int o[3][3]; static int seen[3][3], steady[3]; const int same = same_offsets();
	for (int v = 0; v < 3; v++) {
		int exact = 1; offsets_of(r, v, o[v]);
		for (int c = 0; c < 3; c++) if (o[v][c] < 0 && o[v][c] > -250) exact = 0;
		if (memcmp(o[v], seen[v], sizeof seen[v])) { memcpy(seen[v], o[v], sizeof seen[v]); steady[v] = 0; } else if (steady[v] < 4) steady[v]++;
		if (exact || !same || steady[v] < 4) o[v][0] = o[v][1] = o[v][2] = 0;
	}
	int all = color_mode != Vdp2Internal.ColorMode;
	color_mode = Vdp2Internal.ColorMode;
	for (int v = 0; v < 3; v++) {
		int again = all;
		if (memcmp(o[v], offset_now[v], sizeof o[v])) { memcpy(offset_now[v], o[v], sizeof o[v]); again = 1; }
		if (v && !(r->CLOFEN & 0x7F)) { if (again) offset_now[v][0] = 9999; continue; }
		if (v && !(o[v][0] | o[v][1] | o[v][2])) { colors_time[v][0] = 0; continue; }
		if (v && !again && colors_time[v][0] == 0) again = 1;
		if (again) offset_time[v] = video_now;
		if (!again && cram_last < cram_done) continue;
		for (int b = 0; b < 128; b++) {
			int src = color_mode == 2 ? (b * 2) & 127 : b, t = cram_time[src];
			if (color_mode == 2 && cram_time[src + 1] > t) t = cram_time[src + 1];
			if (!again && t < cram_done) continue;
			u16 *to = colors[v] + b * 16, c16; int other = again;
#define SET(i, c) do { c16 = (c); if (to[i] != c16 || moved || again) { other = 1; color_time[v][b * 16 + i] = video_now; } to[i] = c16; } while (0)
			if (color_mode == 2) for (int i = 0; i < 16; i++) {
				u32 c = T2ReadLong(Vdp2ColorRam, ((b * 16 + i) * 4) & 0xFFC);
				const int moved = color_msb[b * 16 + i] != c >> 31; color_msb[b * 16 + i] = c >> 31;
				SET(i, rgb(v, (c >> 3 & 31) | (c >> 11 & 31) << 5 | (c >> 19 & 31) << 10));
			} else for (int i = 0; i < 16; i++) {
				u32 c = ((u16 *)Vdp2ColorRam)[(b * 16 + i) & 2047];
				const int moved = color_msb[b * 16 + i] != c >> 15; color_msb[b * 16 + i] = c >> 15;
				SET(i, rgb(v, c));
			}
			colors_time[v][b] = other || !colors_time[v][b] ? video_now : colors_time[v][b]; if (other) big_time[v][b >> 4] = video_now;
		}
	}
	cram_done = video_now;
}
/* the colours for a screen: number of the table, and what the PowerVR does with them */
static int offset_of(const Vdp2 *r, int bit, Tint *t) {
	int v = !(r->CLOFEN >> bit & 1) ? 0 : r->CLOFSL >> bit & 1 ? 2 : 1, o[3];
	memset(t->mul, 255, 3); memset(t->plus, 0, 3);
	if (!v) return 0;
	offsets_of(r, v, o);
	if (!(o[0] | o[1] | o[2])) return 0;
	if (!memcmp(o, offset_now[v], sizeof o)) return v;
	for (int c = 0; c < 3; c++) if (o[c] < 0) t->mul[c] = o[c] < -250 ? 0 : 255 + o[c]; else t->plus[c] = o[c];
	return 0;
}
static inline u32 mul_of(const Tint *t) { return t->mul[0] << 16 | t->mul[1] << 8 | t->mul[2]; }
static inline u32 plus_of(const Tint *t) { return t->plus[0] << 16 | t->plus[1] << 8 | t->plus[2]; }
static u32 with_offset(const Vdp2 *r, int bit, u32 c15) {            /* one colour, exactly */
	int v = !(r->CLOFEN >> bit & 1) ? 0 : r->CLOFSL >> bit & 1 ? 2 : 1, o[3]; u32 c = 0; offsets_of(r, v, o);
	for (int k = 0; k < 3; k++) { int x = (c15 >> (k * 5) & 31) << 3; if (x) x |= x >> 5; x += o[k]; c = c << 8 | (x < 0 ? 0 : x > 255 ? 255 : x); }
	return c;
}

/* ---- what goes to the PowerVR: three lists in memory, sent at the end */
typedef struct { u32 flags; float x, y, z, u, v; u32 argb, oargb; } Vert;
typedef struct { u32 w[8]; } Head;
enum { OP, PT, TR };
typedef struct { Head *at, *start, *end; Head last; } List;
static List list[2];
#define OP_ROOM 12288                         /* pieces of 32 bytes: a quad is 4 or 5 */
#define PT_ROOM 14336
#define BLENDED 1536                          /* quads that shine through, sorted before they are sent */
typedef struct { Head head; Vert v[4]; } Quad;
static Quad *blended; static u16 *blended_next; static int blended_n;
static u16 first_of[72], last_of[72];
static Head base_head[3][2][3];              /* list, textured, blend: normal, add, dark */

static void heads(void) {
	for (int l = 0; l < 3; l++) for (int t = 0; t < 2; t++) for (int b = 0; b < 3; b++) {
		pvr_poly_cxt_t c; pvr_poly_hdr_t h;
		int k = l == OP ? PVR_LIST_OP_POLY : l == PT ? PVR_LIST_PT_POLY : PVR_LIST_TR_POLY;
		if (t) pvr_poly_cxt_txr(&c, k, PVR_TXRFMT_ARGB1555 | PVR_TXRFMT_TWIDDLED, 8, 8, (pvr_ptr_t)PVR_RAM_INT_BASE, PVR_FILTER_NONE);
		else pvr_poly_cxt_col(&c, k);
		c.gen.culling = PVR_CULLING_NONE; c.depth.comparison = PVR_DEPTHCMP_GEQUAL;
		c.gen.specular = t ? PVR_SPECULAR_ENABLE : PVR_SPECULAR_DISABLE;
		c.gen.alpha = l == TR ? PVR_ALPHA_ENABLE : PVR_ALPHA_DISABLE;
		if (t) { c.txr.env = l == TR ? PVR_TXRENV_MODULATEALPHA : PVR_TXRENV_MODULATE; c.txr.alpha = PVR_TXRALPHA_ENABLE; }
		if (l == TR) { c.blend.src = PVR_BLEND_SRCALPHA; c.blend.dst = b == 1 ? PVR_BLEND_ONE : PVR_BLEND_INVSRCALPHA; c.depth.write = PVR_DEPTHWRITE_DISABLE; }
		pvr_poly_compile(&h, &c);
		memcpy(&base_head[l][t][b], &h, 32);
	}
}
/* lw, lh: size of the texture as a power of two; clamp: it does not repeat */
static inline Head head(int l, int blend, u32 tex, int lw, int lh, int clamp) {
	Head h = base_head[l][tex != 0][blend];
	if (tex) {
		h.w[2] = (h.w[2] & ~0x0001E03F) | (lw - 3) << 3 | (lh - 3) | (clamp ? 0x18000 : 0) | (video_filter & 1 ? 1 << 13 : 0);
		h.w[3] = (h.w[3] & ~0x1FFFFF) | tex >> 3;
	}
	return h;
}
#define NUMBERS(h, b) ((h).w[3] |= (b) < 64 ? 6 << 27 | (b) << 25 : 5 << 27 | ((b) - 64) << 21)      /* 256 colours, or 16 of them */
static Vert *room(int l, const Head *h, int verts) {
	List *k = list + l;
	if (k->at + verts + 1 > k->end) return NULL;
	if (memcmp(&k->last, h, 16)) { k->last = *h; *k->at++ = *h; }
	Vert *v = (Vert *)k->at; k->at += verts; video_stats.quads++;
	return v;
}
static Vert *room_blended(const Head *h, float z) {
	if (blended_n >= BLENDED) return NULL;
	int c = (int)z; if (c > 71) c = 71;
	Quad *q = blended + blended_n; q->head = *h;
	blended_next[blended_n] = 0xFFFF;
	if (first_of[c] == 0xFFFF) first_of[c] = blended_n; else blended_next[last_of[c]] = blended_n;
	last_of[c] = blended_n++; video_stats.quads++;
	return q->v;
}
static inline void vert(Vert *v, int end, float x, float y, float z, float tu, float tv, u32 argb, u32 oargb) {
	v->flags = end ? 0xF0000000 : 0xE0000000; v->x = x; v->y = y; v->z = z; v->u = tu; v->v = tv; v->argb = argb; v->oargb = oargb;
}
static float sx = 2, sy = 2, ox, oy;         /* dots of the VDP2 -> screen */
static int width, height;                    /* of the picture, in dots */

static void rect(int l, const Head *h, float x0, float y0, float x1, float y1, float z, float u0, float v0, float u1, float v1, u32 argb, u32 oargb) {
	Vert *v = l == TR ? room_blended(h, z) : room(l, h, 4);
	if (!v) return;
	x0 = x0 * sx + ox; x1 = x1 * sx + ox; y0 = y0 * sy + oy; y1 = y1 * sy + oy;
	vert(v + 0, 0, x0, y0, z, u0, v0, argb, oargb); vert(v + 1, 0, x1, y0, z, u1, v0, argb, oargb);
	vert(v + 2, 0, x0, y1, z, u0, v1, argb, oargb); vert(v + 3, 1, x1, y1, z, u1, v1, argb, oargb);
}
/* nearer is bigger: the priority, then the order of the screens */
enum { R_NBG3, R_NBG2, R_NBG1, R_NBG0, R_RBG0, R_SPRITE };
#define DEPTH(prio, rank) (1.0f + (prio) * 8 + (rank))

/* ---- windows: the part of the picture where something is drawn, as rectangles */
typedef struct { s16 x0, y0, x1, y1; } Rect;
#define RECTS 480                             /* a circle: one for each line, or for two when there are more than 256 */
typedef struct { int n; Rect r[RECTS]; } Region;
static int inside(int x, int y, const clipping_struct *c) { return x >= c->xstart && x <= c->xend && y >= c->ystart && y <= c->yend; }
static int shown(int w, int in0, int in1) {
	int a = (w & 2) ? in0 == (w & 1) : -1, b = (w & 8) ? in1 == (w >> 2 & 1) : -1;
	if (a < 0 && b < 0) return 1;
	if (a < 0) return b;
	if (b < 0) return a;
	return w & 0x80 ? a | b : a & b;
}
static void add_rect(Region *g, int *open, int x0, int x1, int y0, int y1) {
	if (x0 >= x1 || y0 >= y1) return;
	for (int i = *open; i < g->n; i++) if (g->r[i].x0 == x0 && g->r[i].x1 == x1 && g->r[i].y1 == y0) { g->r[i].y1 = y1; return; }
	if (g->n < RECTS) g->r[g->n++] = (Rect){ x0, y0, x1, y1 };
}
static int covered = -1, outside;             /* this window lies over all of the picture and is cut out at the end, see cover(); the other side is asked for */
static void region(Region *g, const Vdp2 *r, int w, int y0, int y1) {
	g->n = 0;
	if ((w & 0x8F) == covered) { add_rect(g, &(int){ 0 }, 0, width, y0, y1); return; }
	if (!(w & 0x0A)) { if (!(w & 0x80) || (w & 0x20)) add_rect(g, &(int){ 0 }, 0, width, y0, y1); return; }
	clipping_struct c[2] = { 0 };
	ReadWindowData(w, c, (Vdp2 *)r);
	int per_line = 0; u32 at[2] = { 0, 0 };
	ReadLineWindowData(&per_line, w, &at[0], &at[1], (Vdp2 *)r);
	int cuts[6], open = 0;
	for (int y = y0; y < y1; ) {
		int next = y1;
		clipping_struct k[2] = { c[0], c[1] };
		if (per_line) {
			next = y + (height > 256 ? 2 : 1); if (next > y1) next = y1;
			for (int i = 0; i < 2; i++) if (per_line >> i & 1) {
				u32 a = (at[i] + y * 4) & 0x7FFFC;
				int s = T1ReadWord(Vdp2Ram, a), e = T1ReadWord(Vdp2Ram, a + 2);
				if (s == 0xFFFF || e == 0xFFFF || s > e) { k[i].xstart = 1; k[i].xend = 0; }
				else if (r->TVMD & 2) { k[i].xstart = s & 0x3FF; k[i].xend = e & 0x3FF; }
				else { k[i].xstart = (s >> 1) & 0x1FF; k[i].xend = (e >> 1) & 0x1FF; }
			}
		}
		for (int i = 0; i < 2; i++) if (w >> (i * 2 + 1) & 1) {
			if (k[i].ystart > y && k[i].ystart < next) next = k[i].ystart;
			if (k[i].yend + 1 > y && k[i].yend + 1 < next) next = k[i].yend + 1;
		}
		int n = 0;
		cuts[n++] = 0; cuts[n++] = width;
		for (int i = 0; i < 2; i++) if (w >> (i * 2 + 1) & 1) { cuts[n++] = k[i].xstart; cuts[n++] = k[i].xend + 1; }
		for (int i = 1; i < n; i++) for (int j = i; j && cuts[j - 1] > cuts[j]; j--) { int t = cuts[j]; cuts[j] = cuts[j - 1]; cuts[j - 1] = t; }
		int from = -1;
		for (int i = 0; i + 1 < n; i++) {
			int a = cuts[i], b = cuts[i + 1];
			if (a >= b || a < 0 || b > width) continue;
			int s = shown(w, inside(a, y, &k[0]), inside(a, y, &k[1])) ^ outside;
			if (s && from < 0) from = a;
			if (from >= 0 && (!s || b == width)) { add_rect(g, &open, from, s ? b : a, y, next); from = -1; }
		}
		y = next;
	}
}

/* ---- the textures of the scroll screens */
/* When the colours of a screen changed last. In 32768 and 16 million colours the dots are colours themselves: nothing but an offset that is put into
 * them counts (the films of Solo Crisis: three times the squares were made again, for a palette they do not have) */
static u16 colors_of(int colornumber, int table) {
	const u16 *big = big_time[table]; u16 newest = 0;
	if (colornumber > 2) return table ? offset_time[table] : 0;
	for (int k = 0; k < 8; k++) if (big[k] > newest) newest = big[k];
	return newest;
}
typedef struct { u32 key; u16 time; u8 kind, used; } Square;  /* kind: 0 empty, 1 some dots, 2 full; + 4 priority bit, + 8 mixes; used: a bit for each 32 of its 256 colours */
typedef struct {
	u32 mem, size; int lw, lh;                /* in squares, powers of two */
	u16 used;                                 /* number of the last picture with it */
	u32 format[4];
	Square *sq;
	struct Names { u32 at, sum, uses, cells; u16 time; u8 mask; } *names;     /* eight squares in a row: which place of the map says what they are, and which of them were right at that time. uses: a bit for each 32 of their colours, 0: not known yet; cells: for where their dots are, modulo 32 */
	u16 time; int x0, y0, x1, y1;             /* all of these squares were right at that time */
	int numbers, group, plain, pause; u32 plain_for, plain_at, asked;      /* it holds numbers of colours, out of these 256; it cannot, that is known of this format since then */
	u32 picture, full; u16 first, before, calm;     /* when it was looked through first in this picture and in the last one that did; full: in this one everything; calm: neither dots nor colours changed since */
	u16 cleared; u32 reads[4], dots[512]; int turns, span, busy;       /* a bit for each 4 KB of the memory they are made from; for each 32 bytes of the dots. To forget what is not in use any more, all is looked through after so many turns (span); busy: many dots were new since then */
	u32 filled;                               /* the last picture that needed all of this size */
	u8 uses;                                  /* one big picture: which of its colours are in any square, as in Square */
} Ring;
static Ring ring[6];                          /* the last one: the overview of a big map */
typedef struct {
	vdp2draw_struct i;
	int n, rank, prio, colors, cc, ratio, add, mapx, mapy;       /* map in squares, as masks */
	u32 plane[16];
	u16 sfcode; Tint tint;
	int bank;                                 /* a quarter of the PowerVR's colours, when the texture holds numbers */
	int lined;                                /* it mixes with the screen of line colours, not with what is behind */
	int split;                                /* the screen that turns, and its colours say which dots mix: see split_colors() */
} Layer;

static u32 frame_no;
static void forget(Ring *g) { memset(g->sq, 0, sizeof(Square) << (g->lw + g->lh)); memset(g->names, 0, sizeof *g->names << (g->lw + g->lh - 3)); g->time = 0; g->uses = 0; }
/* memory for the texture of a screen: where it was, else where none of this and the last picture lies; 0: there is none */
static void last_one_done(void);
static u32 no_overview, tidied = -1000; static int tidy;    /* tidy: this picture is made once more, with all of them in a row */
static int ring_shape(Ring *g, int lw, int lh, int numbers) {
	const u32 size = (numbers ? 64u : 128u) << (lw + lh); u32 at = 0;
	if (g->lw == lw && g->lh == lh && g->size == size && g->numbers == numbers) { g->used = frame_no; return 1; }
	for (int since = 1; since >= 0; since--) for (at = 0; at + size <= LAYER_MEM; at += 0x40000) {
		int free = 1;
		for (int k = 0; k < 6; k++) { Ring *o = ring + k; if (o != g && o->size && (u16)(frame_no - o->used) <= since && o->mem < layer_mem + at + size && o->mem + o->size > layer_mem + at) free = 0; }
		if (free) goto found;
	}
	/* when that did not help it will not the next time either */
	static u32 failed, wanted; const u32 want = (g - ring) | size;
	if (frame_no == tidied) { failed = frame_no; wanted = want; }
	else if (frame_no - tidied > 40 && (wanted != want || frame_no - failed > 600)) { tidy = 1; return 0; }
	if (g != ring + 5) { no_overview = frame_no + 300; ring[5].size = 0; }      /* rather a coarse distance than a screen less */
	return 0;
found:
	if (g->size && (u16)(frame_no - g->used) <= 1 && g->mem < layer_mem + at + size && g->mem + g->size > layer_mem + at) last_one_done();
	for (int k = 0; k < 6; k++) { Ring *o = ring + k; if (o->size && o->mem < layer_mem + at + size && o->mem + o->size > layer_mem + at) o->size = 0; }
	g->mem = layer_mem + at; g->size = size; g->lw = lw; g->lh = lh; g->numbers = numbers; g->group = -1; g->used = frame_no; forget(g);
	return 1;
}
static inline u32 vram16(u32 a) { return __builtin_bswap16(*(u16 *)(Vdp2Ram + (a & 0x7FFFE))); }

static u16 kept[8][64] __attribute__((aligned(32))), *dots = kept[0];      /* the last squares that were made, and the one that is made now */

/* ---- the colours in the PowerVR: four times 256 */
static u16 pal_want[1024], pal_have[1024];
static struct { int key; u32 used; u16 time; } bank[4];
/* some of the quarters hold sets of 16 for sprites, see set_for() */
static struct Set { u32 k0, k1; u32 used; u16 time, seen; u8 prio, cc, shadow, msb, groups; } set[64];      /* seen: a bit for each colour that is not clear; groups: which 256 colours they are from */
static u8 set_at[256], set_quarters; static int set_limit; static u32 set_short;      /* the quarters are bits; no more than so many until this picture */
static int set_idle(int q) { for (int k = 0; k < 16; k++) if (set[q * 16 + k].k0 && set[q * 16 + k].used == frame_no) return 0; return 1; }
static void set_release(int q) { set_quarters &= ~(1 << q); memset(set + q * 16, 0, sizeof(struct Set) * 16); }
static int bank_with(int table, int group, int clear) {      /* a quarter with these colours, -1: all are in use */
	const int key = 1 | clear << 1 | group << 3 | table << 6; int b = -1;
	for (int k = 0; k < 4 && b < 0; k++) if (bank[k].key == key) b = k;
	if (b < 0) {
		for (int k = 0; k < 4; k++) if (!(set_quarters >> k & 1) && bank[k].used != frame_no && (b < 0 || frame_no - bank[k].used > frame_no - bank[b].used)) b = k;
		if (b < 0 && set_quarters) {          /* these come first. The next pictures leave them one */
			for (int k = 0; k < 4 && b < 0; k++) if (set_quarters >> k & 1 && set_idle(k)) { set_release(k); b = k; }
			set_limit = __builtin_popcount(set_quarters) - (b < 0); set_short = frame_no + 600;
		}
		if (b < 0) return -1;
		bank[b].key = key; bank[b].time = 0;
	}
	bank[b].used = frame_no;
	if (!bank[b].time || big_time[table][group] >= bank[b].time) {
		u16 *to = pal_want + b * 256; memcpy(to, colors[table] + group * 256, 512);
		if (clear) for (int k = 0; k < 256; k += clear == 2 ? 16 : 256) to[k] = 0;
		bank[b].time = video_now + 1;
	}
	return b;
}
static int bank_for(const Layer *l, int group) { return bank_with(l->colors, group, !l->i.transparencyenable ? 0 : l->i.colornumber ? 1 : 2); }
static void send_colors(void) {
	for (int k = 0; k < 1024; k++) if (pal_want[k] != pal_have[k]) ((volatile u32 *)0xA05F9000)[k] = pal_have[k] = pal_want[k];
}
#define HAS_ZERO(v) (((v) - 0x01010101) & ~(v) & 0x80808080)
/* a square of numbers into dots */
/* two lines at once: a word of the texture is two dots of one and those below them. hole is not 0 when a dot is number 0 */
#define HOLE(v) __asm__("cmp/str %2,%1\n\trotcl %0" : "+r"(hole) : "r"(v), "r"(0) : "t")
#define SWAP_ODD(p, q) { const u32 t_ = ((p) >> 8 ^ (q)) & 0x00FF00FF; (q) ^= t_; (p) ^= t_ << 8; }      /* p: dots 0 and 2 of both, q: 1 and 3 */
#define LOWER(p, q) ((p) & 0xFFFF | (q) << 16)
#define UPPER(p, q) ((p) >> 16 | (q) & 0xFFFF0000)
static int make_numbers(const Layer *l, u32 base, u32 pitch, int flip, int sub) {
	const u8 *v = Vdp2Ram; u32 *o = (u32 *)dots, hole = 0, any = 0; const int fx = flip & 1;
	video_stats.cells++;
	if (flip & 2) base += 7 * pitch, pitch = -pitch;
	if (l->i.colornumber) {
		for (int k = 0; k < 4; k++, base += 2 * pitch) {
			const u32 *s = (const u32 *)(v + (base & 0x7FFF8)), *t = (const u32 *)(v + ((base + pitch) & 0x7FFF8));
			u32 a = s[fx], b = t[fx], c = s[!fx], d = t[!fx]; any |= a | b | c | d;
			HOLE(a); HOLE(b); HOLE(c); HOLE(d);
			if (fx) a = __builtin_bswap32(a), b = __builtin_bswap32(b), c = __builtin_bswap32(c), d = __builtin_bswap32(d);
			SWAP_ODD(a, b) SWAP_ODD(c, d)
			u32 *w = o + ((k & 2) << 1 | (k & 1)); w[0] = LOWER(a, b); w[2] = UPPER(a, b); w[8] = LOWER(c, d); w[10] = UPPER(c, d);
		}
	} else {
		u32 line[8], at = base;
		for (int y = 0; y < 8; y += 2, at += 2 * pitch) any |= (line[y] = *(const u32 *)(v + (at & 0x7FFFC))) | (line[y + 1] = *(const u32 *)(v + ((at + pitch) & 0x7FFFC)));
		const u32 with = sub * 0x01010101u, four = 0x0F0F0F0F;
		if (any) for (int k = 0; k < 4; k++) {
			u32 a = line[2 * k], b = line[2 * k + 1]; if (fx) a = __builtin_bswap32(a), b = __builtin_bswap32(b);
			u32 c = a & four, d = b & four; a = a >> 4 & four; b = b >> 4 & four;      /* in a byte the upper half is first */
			HOLE(a); HOLE(b); HOLE(c); HOLE(d);
			if (fx) { u32 e = a; a = c; c = e; e = b; b = d; d = e; }
			SWAP_ODD(a, b) SWAP_ODD(c, d)
			u32 *w = o + ((k & 2) << 1 | (k & 1)); w[0] = LOWER(a, c) | with; w[2] = LOWER(b, d) | with; w[8] = UPPER(a, c) | with; w[10] = UPPER(b, d) | with;
		}
	}
	if (!any) { memset(dots, sub, 64); return l->i.transparencyenable ? 0 : 2; }
	return !hole || !l->i.transparencyenable ? 2 : 1;
}
#undef HOLE
#undef SWAP_ODD
#undef LOWER
#undef UPPER
static u32 format_for(const Layer *l) { return l->i.colornumber | l->i.coloroffset << 4 | l->i.isbitmap << 16 | l->i.supplementdata << 17; }
static int numbers_for(const Layer *l, Ring *g) {
	if (l->i.colornumber > 1 || (l->cc && l->i.specialcolormode == 3)) return 0;
	if (!g->plain || g->plain_for != format_for(l)) return 1;
	const u32 since = frame_no - g->plain_at; const int over = since >= (u32)g->pause;
	if (g->numbers && g->size) return 1;      /* it does already */
	if (!g->size || !g->time || g->used == frame_no) return over;
	/* It has its colours in it now. When these change, as in each step while they fade, all of it is made again anyway. Then, and when the pause
	 * is over, its squares are asked whether numbers would do: to find that out by making them costs as much as the whole screen (DonPachi) */
	if (!over) {
		int fade = 0; for (int k = 0; k < 8; k++) fade |= big_time[l->colors][k] >= g->time;
		if (!fade || since < (u32)g->pause / 10 || frame_no - g->asked < 3) return 0;
	}
	g->asked = frame_no;
	const int mx = (1 << g->lw) - 1, my = (1 << g->lh) - 1; int group = -1;
	for (int y = g->y0; y <= g->y1; y++) {
		const Square *row = g->sq + ((y & my) << g->lw);
		for (int x = g->x0; x <= g->x1; x++) {
			const Square *q = row + (x & mx); if (!(q->kind & 3) && l->i.transparencyenable) continue;
			const int p = ((l->i.isbitmap ? l->i.paladdr : q->key >> 13 & 0x7F0) + l->i.coloroffset) & 0x7FF;
			if (group < 0) group = p >> 8;
			if (group != p >> 8 || (l->i.colornumber && p & 255)) { if (over) g->plain_at = frame_no; return 0; }
		}
	}
	return 1;
}
/* makes a square. base: its first byte, pitch: from line to line, flip: 1 horizontal, 2 vertical */
static u8 used_colors;
/* Dots that mix and others can lie side by side: the ground of Sonic R is meadow and water, only the water takes the colours of the
 * lines. Then the bit for a clear dot says that it does not mix. All of it is drawn mixed, without looking at that bit, and once more
 * as it is over that, where only the dots that do not mix are seen. A map with clear dots cannot have this */
static int split_holes; static u32 no_split, no_split_for;
static const u16 *split_colors(const Layer *l) {
	static u16 of[2048]; static int table = -1; static u16 time;
	const u16 *big = big_time[l->colors], *one = colors_time[l->colors]; u16 newest = 0;      /* that the bit alone has changed is known to table 0 only */
	for (int k = 0; k < 8; k++) { if (big[k] > newest) newest = big[k]; if (big_time[0][k] > newest) newest = big_time[0][k]; }
	if (table != l->colors || newest >= time || time > video_now + 1) {
		const int all = table != l->colors || time > video_now + 1;
		for (int b = 0; b < 128; b++) if (all || one[b] >= time || colors_time[0][b] >= time) for (int k = b * 16; k < b * 16 + 16; k++) of[k] = (colors[l->colors][k] & 0x7FFF) | (color_msb[k] ? 0 : 0x8000);
		table = l->colors; time = video_now + 1;
	}
	return of;
}
static u32 split_format(const Layer *l) { return l->i.colornumber | l->i.coloroffset << 4 | l->i.supplementdata << 16; }
static int make_square(const Layer *l, u32 base, u32 pitch, int flip, const u16 *pal, int cmode, int *cc) {
	const int fx = flip & 1 ? 7 : 0, fy = flip & 2 ? 7 : 0, clear = l->i.transparencyenable;
	u16 line[64]; u32 any = 0, all = 0x8000;
	const u8 *v = Vdp2Ram;
	u16 zero = clear ? 0 : 0xFFFF; u32 groups = 0;
	const u8 *red = NULL, *green = NULL, *blue = NULL;
	if (l->colors && l->i.colornumber == 3) { red = channel(l->colors, 0); green = channel(l->colors, 1); blue = channel(l->colors, 2); }
	video_stats.cells++;
	if (cc) {                                 /* the colours say what mixes: most of the dots decide for the square */
		int yes = 0, no = 0, first = l->i.colornumber == 2 ? 0 : pal - colors[l->colors]; u32 at = base;
		for (int y = 0; y < 8; y++, at += pitch) for (int x = 0; x < 8; x++) {
			const u8 *s = v + (at & 0x7FFFF);
			int p = l->i.colornumber == 0 ? s[x >> 1] >> (x & 1 ? 0 : 4) & 15 : l->i.colornumber == 1 ? s[x] : (s[x * 2] << 8 | s[x * 2 + 1]) & 2047;
			if (p || !clear) { if (color_msb[(first + p) & 2047]) yes++; else no++; }
		}
		*cc = yes > no;
	}
	if (l->i.colornumber < 2) {               /* with a palette: the numbers of the colours first, then all in the order of the texture */
		static u32 b[16]; const u8 *n = (const u8 *)b; const u16 none = zero & pal[0];
		if (l->i.colornumber) {
			u32 last = ~b[0];
			for (int y = 0; y < 16; y += 2, base += pitch) {
				const u32 *s = (const u32 *)(v + (base & 0x7FFF8)), p = s[0], q = s[1]; b[y] = p; b[y + 1] = q;
				if (p != last) groups |= 1u << (p >> 5 & 7) | 1u << (p >> 13 & 7) | 1u << (p >> 21 & 7) | 1u << (p >> 29);
				if (q != p) groups |= 1u << (q >> 5 & 7) | 1u << (q >> 13 & 7) | 1u << (q >> 21 & 7) | 1u << (q >> 29);
				last = q;
			}
		} else for (int y = 0; y < 16; y += 2, base += pitch) {
			const u32 s = *(const u32 *)(v + (base & 0x7FFFC)), p = s & 0xFFFF, q = s >> 16;       /* two dots in each byte, the upper half is first */
			b[y] = (p >> 4 & 15) | (p & 15) << 8 | (p & 0xF000) << 4 | (p & 0x0F00) << 16;
			b[y + 1] = (q >> 4 & 15) | (q & 15) << 8 | (q & 0xF000) << 4 | (q & 0x0F00) << 16;
		}
		if (l->split && clear) for (int i = 0; i < 16; i++) split_holes |= HAS_ZERO(b[i]) != 0;
		if (!none) {                              /* nothing in it, that is most of many screens */
			u32 some = 0; for (int i = 0; i < 16; i += 4) some |= b[i] | b[i + 1] | b[i + 2] | b[i + 3];
			if (!some) { memset(dots, 0, 128); used_colors = groups; return 0; }
		}
		/* two dots, one below the other, are a word of the texture */
		static u16 look[16]; u32 *o = (u32 *)dots; all = 0x80008000;
		if (!l->i.colornumber) { for (int i = 0; i < 16; i++) look[i] = pal[i]; look[0] = none; }
#define PAIR(LOOK) for (int h = 0; h < 2; h++) for (int y = 0; y < 16; y += 4) { \
			u32 p = b[(y ^ fy << 1) + (h ^ (fx & 1))], q = b[((y + 2) ^ fy << 1) + (h ^ (fx & 1))]; \
			if (fx) p = __builtin_bswap32(p), q = __builtin_bswap32(q); \
			u32 *w = o + (h << 4 | (y & 8) | (y & 4) >> 1); \
			for (int x = 0; x < 4; x++) { u32 c; { const u32 k = p & 255; c = LOOK; } { const u32 k = q & 255; c |= (u32)(LOOK) << 16; } w[(x & 1) + (x & 2) * 2] = c; any |= c; all &= c; p >>= 8; q >>= 8; } }
		if (!l->i.colornumber) { PAIR(look[k]) } else { PAIR(k ? pal[k] : none) }
#undef PAIR
		any |= any >> 16; all = all == 0x80008000;
		used_colors = groups;
		return !(any & 0x8000) ? 0 : all ? 2 : 1;
	}
	if (l->i.colornumber == 3 && !red && !flip) {      /* pictures in 16 bits: two dots at once, one below the other. Two lines of four make eight words in the order of the texture */
		u32 *q = (u32 *)dots; const u32 on = 0x80008000, five = 0x001F001F; u32 full = on;
		const u32 *z = (const u32 *)(v + (base & 0x7FFFC));
		if (clear && !(z[0] | z[1] | z[2] | z[3])) {  /* nothing in it? */
			u32 some = 0; for (int y = 0, at = base; y < 8 && !some; y++, at += pitch) { z = (const u32 *)(v + (at & 0x7FFFC)); some = z[0] | z[1] | z[2] | z[3]; }
			if (!some) { memset(dots, 0, 128); used_colors = groups; return 0; }
		}
		for (int y = 0; y < 8; y += 2, base += 2 * pitch) {
			const u32 *a = (const u32 *)(v + (base & 0x7FFFC)), *b = (const u32 *)(v + ((base + pitch) & 0x7FFFC));
			u32 *w = q + ((y & 2) | (y & 4) << 1);
			for (int x = 0; x < 2; x++, w += 16 - 8) for (int k = 0; k < 2; k++, w += 4) {
				u32 c = *a++, d = *b++, e = c << 16 | c >> 16, f = d << 16 | d >> 16, t;
				__asm__("xtrct %1,%0" : "+r"(f) : "r"(c)); __asm__("xtrct %1,%0" : "+r"(d) : "r"(e));      /* the left two, the right two */
				f = __builtin_bswap32(f); d = __builtin_bswap32(d);
				t = (f ^ f >> 10) & five; f ^= t; f ^= t << 10; t = (d ^ d >> 10) & five; d ^= t; d ^= t << 10;      /* red and blue change places */
				full &= f; full &= d; w[0] = f; w[1] = d;
			}
		}
		used_colors = groups;
		if (full == on) return 2;
		if (!clear) { for (int k = 0; k < 32; k++) q[k] |= on; return 2; }
		for (int k = 0; k < 32; k++) { const u32 c = q[k] & (q[k] >> 15 & 0x00010001) * 0xFFFF; q[k] = c; any |= c; }
		return any ? 1 : 0;
	}
	if (l->i.colornumber == 4 && !flip) {     /* films in 24 bits: a flag, blue, green, red. In the order of the texture, too */
		if (l->colors) { red = channel(l->colors, 0); green = channel(l->colors, 1); blue = channel(l->colors, 2); }
		const u32 always = clear ? 0 : 0x80;
		if (!red) {                               /* nearly always every dot is shown: then two at once, one below the other */
			u32 *o = (u32 *)dots, at = base, flags = 0x80; int y = 0;
			const u32 high = 0xF800F800, low = 0x00F800F8, on = 0x80008000;
			for (; y < 8 && flags & 0x80; y += 2, at += 2 * pitch, o = (u32 *)dots + ((y & 2) | (y & 4) << 1)) {
				const u32 *a = (const u32 *)(v + (at & 0x7FFFC)), *b = (const u32 *)(v + ((at + pitch) & 0x7FFFC));
				__builtin_prefetch(b); __builtin_prefetch(v + ((at + 2 * pitch) & 0x7FFFC));
#define TWO(i) ({ const u32 c = a[i], d = b[i], up = c >> 16 | (d & 0xFFFF0000), down = (c & 0xFFFF) | d << 16; flags &= c & d; (up & high) >> 1 | (up & low) << 2 | (down & high) >> 11 | on; })
				o[0] = TWO(0); o[1] = TWO(1); o[4] = TWO(2); o[5] = TWO(3); o[16] = TWO(4); o[17] = TWO(5); o[20] = TWO(6); o[21] = TWO(7);
#undef TWO
				flags |= always;
			}
			if (flags & 0x80) { used_colors = groups; return 2; }
			/* some are not there: on from the last two lines, and what does not have the flag becomes 0 */
			u32 some = y > 2; at -= 2 * pitch;
			for (y -= 2; y < 8; y += 2, at += 2 * pitch) {
				const u32 *a = (const u32 *)(v + (at & 0x7FFFC)), *b = (const u32 *)(v + ((at + pitch) & 0x7FFFC));
				__builtin_prefetch(b); __builtin_prefetch(v + ((at + 2 * pitch) & 0x7FFFC));
				o = (u32 *)dots + ((y & 2) | (y & 4) << 1);
#define TWO(i) ({ const u32 c = a[i], d = b[i], up = c >> 16 | (d & 0xFFFF0000), down = (c & 0xFFFF) | d << 16, m = down >> 7 & 0x00010001; some |= m; ((up & high) >> 1 | (up & low) << 2 | (down & high) >> 11 | on) & ((m << 16) - m); })
				o[0] = TWO(0); o[1] = TWO(1); o[4] = TWO(2); o[5] = TWO(3); o[16] = TWO(4); o[17] = TWO(5); o[20] = TWO(6); o[21] = TWO(7);
#undef TWO
			}
			used_colors = groups; return some ? 1 : 0;
		}
		for (int y = 0; y < 8; y += 2, base += 2 * pitch) {
			const u32 *a = (const u32 *)(v + (base & 0x7FFFC)), *b = (const u32 *)(v + ((base + pitch) & 0x7FFFC));
			u32 *o = (u32 *)dots + ((y & 2) | (y & 4) << 1);
			for (int x = 0; x < 4; x++, a += 2, b += 2) {
#define DOT(to, from) u32 to = (from) | always; to = !(to & 0x80) ? 0 : !red ? 0x8000 | (to >> 17 & 0x7C00) | (to >> 14 & 0x3E0) | (to >> 11 & 0x1F) \
				: 0x8000 | red[to >> 27] << 10 | green[to >> 19 & 31] << 5 | blue[to >> 11 & 31]; any |= to; all &= to;
				DOT(c, a[0]) DOT(d, b[0]) DOT(e, a[1]) DOT(f, b[1])
#undef DOT
				u32 *w = o + ((x & 1) << 2 | (x & 2) << 3); w[0] = c | d << 16; w[1] = e | f << 16;
			}
		}
		used_colors = groups;
		return !any ? 0 : all ? 2 : 1;
	}
	for (int y = 0; y < 8; y++, base += pitch) {
		u16 *o = line + ((y ^ fy) << 3);
		const u8 *s = v + (base & 0x7FFFF);
		switch (l->i.colornumber) {
		case 2:
			for (int x = 0; x < 8; x++, s += 2) { int b = (s[0] << 8 | s[1]) & 2047; o[x ^ fx] = b ? colors[l->colors][b] : zero & colors[l->colors][0]; }
			break;
		case 3:
			for (int x = 0; x < 8; x += 2, s += 4) {     /* two dots at once, the first one is above */
				u32 b = __builtin_bswap32(*(const u32 *)s), t = red ? 0 : (b & 0x001F001F) << 10 | (b & 0x03E003E0) | (b >> 10 & 0x001F001F);
				if (red) t = (red[b >> 16 & 31] << 10 | green[b >> 21 & 31] << 5 | blue[b >> 26 & 31]) << 16 | red[b & 31] << 10 | green[b >> 5 & 31] << 5 | blue[b >> 10 & 31];
				o[x ^ fx] = (s32)b < 0 || !clear ? 0x8000 | t >> 16 : 0; o[(x + 1) ^ fx] = b & 0x8000 || !clear ? 0x8000 | t : 0;
			}
			break;
		default:
			for (int x = 0; x < 8; x++, s += 4) o[x ^ fx] = s[0] & 0x80 || !clear ? rgb(l->colors, s[3] >> 3 | (s[2] >> 3) << 5 | (s[1] >> 3) << 10) : 0;
		}
	}
	for (int i = 0; i < 64; i++) { u16 c = line[order[i]]; dots[i] = c; any |= c; all &= c; }
	used_colors = groups;
	return !(any & 0x8000) ? 0 : all ? 2 : 1;
}
/* what a map says about one of its squares */
typedef struct { u32 from, key, at; int pal, flip, special, specialc; } Name;
static inline u32 name_at(const Layer *l, int cx, int cy) {
	const vdp2draw_struct *i = &l->i;
	const int big_cells = i->patternwh == 2, page = 6 - big_cells, dataw = i->patterndatasize * 2;
	int plane = (cy >> (6 + i->planeh_bits)) * i->mapwh + (cx >> (6 + i->planew_bits));
	u32 pg = ((cy >> 6 & (i->planeh - 1)) << i->planew_bits) + (cx >> 6 & (i->planew - 1));
	return l->plane[plane] + (pg * dataw << (2 * page)) + ((((cy & 63) >> big_cells) << page) + ((cx & 63) >> big_cells)) * dataw;
}
static inline Name name_in(const Layer *l, const u32 a, int cx, int cy) {
	const vdp2draw_struct *i = &l->i;
	const int bytes = i->colornumber == 0 ? 32 : i->colornumber == 1 ? 64 : i->colornumber < 4 ? 128 : 256, big_cells = i->patternwh == 2, dataw = i->patterndatasize * 2;
	u32 ch; int pal, flip = 0, special, specialc;
	if (dataw == 2) {
		u32 t = vram16(a), s = i->supplementdata;
		special = s >> 9 & 1; specialc = s >> 8 & 1;
		pal = i->colornumber ? (t & 0x7000) >> 4 : (t & 0xF000) >> 8 | (s & 0xE0) << 3;
		if (!i->auxmode) { flip = t >> 10 & 3; ch = big_cells ? (t & 0x3FF) << 2 | (s & 3) | (s & 0x1C) << 10 : (t & 0x3FF) | (s & 0x1F) << 10; }
		else ch = big_cells ? (t & 0xFFF) << 2 | (s & 3) | (s & 0x10) << 10 : (t & 0xFFF) | (s & 0x1C) << 10;
	} else {
		u32 t = vram16(a); ch = vram16(a + 2) & 0x7FFF;
		flip = t >> 14; special = t >> 13 & 1; specialc = t >> 12 & 1;
		pal = i->colornumber ? (t & 0x70) << 4 : (t & 0x7F) << 4;
	}
	if (big_cells) { int px = (cx & 1) ^ (flip & 1), py = (cy & 1) ^ (flip >> 1); ch += (py * 2 + px) * (bytes >> 5); }
	const u32 key = 0x40000000 | (ch & 0x7FFF) | flip << 15 | pal << 13 | special << 28 | specialc << 29;
	return (Name){ a, key, (ch & 0x3FFF) << 5, pal, flip, special, specialc };
}
static inline Name name_of(const Layer *l, int cx, int cy) { return name_in(l, name_at(l, cx, cy), cx, cy); }
static inline float floor_of(float v) { const int i = v; return i - (i > v); }      /* no function for numbers this small */
/* the squares x0..x1, y0..y1 of a screen are put in order */
/* when one of these colours changed last, in groups of 32 from p on */
static u16 newest_of(const u16 *stamps, int p, u32 used) {
	u16 n = 0;
	for (int b = p >> 4; used; used >>= 1, b += 2) if (used & 1) { u16 x = stamps[b & 127], y = stamps[(b + 1) & 127]; if (x > n) n = x; if (y > n) n = y; }
	return n;
}
/* the dots a screen is made from: a bit for each 32 bytes. Pages hold other things too, and those change all the time */
static inline void need_dots(u32 *bits, u32 at, int bytes) { at = (at & 0x7FFFF) >> 5; bits[at >> 5] |= ((1u << (bytes >> 5)) - 1) << (at & 31); if ((at & 31) + (bytes >> 5) > 32) bits[((at >> 5) + 1) & 511] |= 0xFF; }
static int dots_changed(const u32 *bits, int since) {
	if (vdp2_last < since) return 0;
	for (int k = 0; k < 128; k++) if (vdp2_page[k] >= since) for (int w = k * 4; w < k * 4 + 4; w++) {
		u32 b = bits[w]; const u16 *t = vdp2_time + w * 32;
		for (; b; b >>= 1, t++) if (b & 1 && *t >= since) return 1;
	}
	return 0;
}
/* the same, but which: a bit for each square that begins at one of them, its place modulo 256. More than 64 are not looked for */
static int dots_moved(const u32 *bits, int since, int units, u32 *moved) {
	int n = 0;
	if (vdp2_last < since) return 0;
	for (int k = 0; k < 128; k++) if (vdp2_page[k] >= since) for (int w = k * 4; w < k * 4 + 4; w++) {
		u32 b = bits[w]; const u16 *t = vdp2_time + w * 32;
		for (; b; b >>= 1, t++) if (b & 1 && *t >= since) {
			if (++n > 64) return n;
			for (int u = t - vdp2_time, e = u - units; u > e; u--) moved[u >> 5 & 7] |= 1u << (u & 31);
		}
	}
	return n;
}
/* The PowerVR may still be busy with the last picture, or not have begun it. What is written over squares of it is then seen a picture too early.
 * No one notices when a square changes where it is, but for holes: one without them was drawn as such, and they are black in it (Fighting
 * Vipers: a line of text that goes). And squares can take the place of others that are far from them in the map: the ground of Die Hard
 * Arcade had holes, through which the town was seen. Both wait until the last picture is done */
static void last_one_done(void) {
	static u32 in; if (in == frame_no) return; in = frame_no;
	pvr_wait_ready(); pvr_wait_render_done();
}
/* All squares of a map from the start, as numbers. What update() asks for each of them is known here: nothing was right before. 0: numbers do not do */
static int build(const Layer *of, Ring *g, const int x0, const int y0, const int x1, const int y1, const u16 before) {
	const Layer l = *of; const vdp2draw_struct *const i = &l.i;      /* a copy of its own, so that no write in here can change it */
	const int mx = (1 << g->lw) - 1, my = (1 << g->lh) - 1, lw = g->lw, lh = g->lh, big = i->patternwh == 2, size = i->patterndatasize * 2, chunk = (big ? 4 : 8) * size;
	const int deep = i->colornumber, bytes = deep ? 64 : 32, clear = i->transparencyenable, prime = i->specialprimode, mixes = i->specialcolormode, offset = i->coloroffset;
	const u16 now = video_now + 1; const u32 mem = g->mem; u32 *const reads = g->reads, *const need = g->dots;
	u32 made[8] = { 0 }, last = 0; u8 kinds[8]; int group = g->group;
	for (int y = y0; y <= y1; y++) {
		Square *const row = g->sq + ((y & my) << lw); struct Names *const all = g->names + ((y & my) << lw >> 3); const int cy = y & l.mapy;
		for (int x = x0; x <= x1; ) {
			int end = x | 7; if (end > x1) end = x1;
			const u32 a = name_at(&l, x & l.mapx, cy) & -chunk; struct Names *const c = all + ((x & mx) >> 3);
			const int elsewhere = c->at && c->at != (a | 1) && c->time >= before;
			const u32 *w = (const u32 *)(Vdp2Ram + (a & 0x7FFFF)); u32 sum = 0x811C9DC5;
			for (int k = 0; k < chunk; k += 4) { sum = (sum ^ *w++) * 0x01000193; sum ^= sum >> 15; }
			c->sum = sum; c->at = a | 1; c->mask = 255 << (x & 7) & 255 >> (7 - (end & 7)); c->time = now; c->uses = c->cells = 0;
			reads[(a & 0x7FFFF) >> 17] |= 1u << (a >> 12 & 31);
			for (; x <= end; x++) {
				const Name m = name_in(&l, a + ((x & 7) >> big) * size, x & l.mapx, cy); Square *const q = row + (x & mx); const u32 key = m.key;
				const u16 *const t = vdp2_time + (m.at >> 5);
				if (key != last) {
					last = key; reads[m.at >> 17] |= 1u << (m.at >> 12 & 31); reads[(m.at + bytes - 1 & 0x7FFFF) >> 17] |= 1u << (m.at + bytes - 1 >> 12 & 31); need_dots(need, m.at, bytes);
				}
				if (q->key == key && t[0] < q->time && !(deep && vdp2_time[(m.at + 32 & 0x7FFFF) >> 5] >= q->time)) continue;
				const int n = key & 7; dots = kept[n];
				if (made[n] != key) {
					const int p = (m.pal + offset) & 0x7FF; int kind = make_numbers(&l, m.at, bytes >> 3, m.flip, deep ? 0 : p & 0xF0);
					if (kind || !clear) { if (group < 0) g->group = group = p >> 8; if (group != p >> 8 || (deep && p & 255)) { g->time = 0; return 0; } }
					if (prime && m.special) kind |= 4;
					if (!mixes || m.specialc) kind |= 8;
					kinds[n] = kind; made[n] = key;
				}
				const int kind = kinds[n], was = q->kind, put = (kind | was) & 3 || !q->key;
				const int holes = (was & 3) == 2 && (kind & 3) != 2 && ((x - g->x0) & mx) <= g->x1 - g->x0 && ((y - g->y0) & my) <= g->y1 - g->y0;
				q->key = key; q->time = now; q->kind = kind; q->used = 0;
				if (!put) continue;
				if (holes || elsewhere) last_one_done();
				put_numbers(mem + (place(x & mx, y & my, lw, lh) << 6), dots);
			}
		}
	}
	return 1;
}
static u32 map_as[4][5];                      /* of the screen whose squares are in a texture */
static void map_of(const Layer *l, u32 *m) { m[0] = l->i.mapwh | l->i.planew << 4 | l->i.planeh << 8 | l->mapx << 12 | (l->i.cellh >> 3) << 24; m[1] = l->mapy; u32 *p = m + 2; p[0] = l->plane[0]; p[1] = l->plane[1]; p[2] = l->i.mapwh > 1 ? l->plane[2] * 31 + l->plane[3] : 0; }
/* all that says what a square looks like, except for its name */
static void squares_as(const Layer *l, int numbers, u32 *f) {
	const vdp2draw_struct *i = &l->i;
	f[0] = i->colornumber | i->transparencyenable << 4 | (numbers ? 3 : l->colors) << 5 | i->coloroffset << 8 | i->isbitmap << 20 | i->patterndatasize << 21 | i->patternwh << 23 | color_mode << 26 | i->auxmode << 28 | l->split << 30;
	f[1] = i->supplementdata | i->specialprimode << 16 | i->specialcolormode << 18 | i->paladdr << 20;
	f[2] = i->charaddr | (i->specialcolormode == 3 && l->cc) << 24 | i->cellw << 12; f[3] = l->sfcode;
}
static int update(Layer *l, Ring *g, int x0, int y0, int x1, int y1) {     /* 0: numbers do not do */
	const vdp2draw_struct *i = &l->i;
	const int now = video_now, mx = (1 << g->lw) - 1, my = (1 << g->lh) - 1;
	const u16 *stamps = colors_time[l->colors], *big = big_time[l->colors];
	const int numbers = g->numbers;
	const u16 newest_color = numbers ? 0 : colors_of(i->colornumber, l->colors);
	u32 f[4]; squares_as(l, numbers, f);
	if (x1 - x0 > mx) x1 = x0 + mx; 
	if (y1 - y0 > my) y1 = y0 + my;
	if (memcmp(f, g->format, sizeof f)) { memcpy(g->format, f, sizeof f); forget(g); g->group = -1; }
	u32 planes = 0; for (int k = 0; k < i->mapwh * i->mapwh; k++) planes = planes * 31 + l->plane[k];
	if (g < ring + 4) map_of(l, map_as[g - ring]);
	static u32 planes_of[5];
	if (planes_of[l->n] != planes) { planes_of[l->n] = planes; g->time = 0; }
	int old = !g->time;
	if (!old && vdp2_last >= g->time) for (int k = 0; k < 128 && !old; k++) old = g->reads[k >> 5] >> (k & 31) & 1 && vdp2_page[k] >= g->time;
	if (!old && x0 >= g->x0 && y0 >= g->y0 && x1 <= g->x1 && y1 <= g->y1) {
		if (newest_color < g->time) return 1;
		/* One big picture has one palette. Colours that change somewhere else are nothing to it (Shining Force III: 8192 squares were looked at each time) */
		const int p = (i->paladdr + i->coloroffset) & 0x7FF;
		if (i->isbitmap && i->colornumber < 2 && (i->colornumber ? newest_of(stamps, p, g->uses) : stamps[p >> 4]) < g->time) return 1;
	}
	const int bytes = i->colornumber == 0 ? 32 : i->colornumber == 1 ? 64 : i->colornumber < 4 ? 128 : 256;
	/* Names that were right in the last picture have to be read again only when their place in the map was written since,
	 * and then mostly say the same. When neither dots nor colours changed that is all there is to do, eight at a time.
	 * A picture can be in bands, each of which asks for another part. */
	const int since = i->isbitmap ? 0 : g->time;
	if (g->picture != frame_no) { g->before = g->first; g->first = now + 1; g->picture = frame_no; if (++g->turns >= g->span) { g->full = frame_no; g->turns = 0; g->span = g->busy ? 32 : g->span < 512 ? g->span * 2 : 512; g->busy = 0; } else if (g->full == frame_no) g->full = 0;
		if (g->full == frame_no) { memset(g->reads, 0, sizeof g->reads); memset(g->dots, 0, sizeof g->dots); g->cleared = now; } }
	if (!since) { g->turns = 0; g->span = 32; g->full = frame_no; memset(g->reads, 0, sizeof g->reads); memset(g->dots, 0, sizeof g->dots); g->cleared = now; }
	const u16 before = g->before; u32 moved[8] = { 0 };
	if (!since && numbers && !i->isbitmap) {
		if (!build(l, g, x0, y0, x1, y1, before)) return 0;
		g->calm = g->time = now + 1; g->x0 = x0; g->y0 = y0; g->x1 = x1; g->y1 = y1;
		return 1;
	}
	const int moves = g->full == frame_no ? 65 : i->isbitmap ? 0 : dots_moved(g->dots, before, bytes >> 5, moved), quiet = moves < 65;
	if (!quiet && g->full != frame_no) g->busy = 1;
	u32 fresh = newest_color < before ? 0 : ~0u;       /* which colours are new. Often only a few that move, as in water */
	if (quiet && fresh && i->colornumber < 2) { fresh = 0; for (int k = 0; k < 128; k++) if (stamps[k] >= before) fresh |= 1u << (k >> 1 & 31); }
	const u16 *with = l->split ? split_colors(l) : colors[l->colors];
	const u16 calm = g->calm; if (moves || fresh) g->calm = now + 1;      /* what was out of sight for a while and is older than that has to be looked at */
	u32 made_[8] = { 0 }; u8 kinds[8], useds[8]; int kind = 0; const int chunk = (i->patternwh == 2 ? 4 : 8) * i->patterndatasize * 2;
#define READS(a) (g->reads[((a) & 0x7FFFF) >> 17] |= 1u << (((a) >> 12) & 31))

	/* A picture of which only a part is new (NiGHTS): rows whose pages nobody has written to since are right, as far as they were seen. Each of their squares
	 * was asked before, eight lines of it */
	const int row_bytes = (i->cellw >> 3) * bytes, rows = i->isbitmap && g->time && newest_color < g->time && x0 >= g->x0 && x1 <= g->x1;
	u32 moved_any = 0; if (moves) for (int k = 0; k < 8; k++) moved_any |= moved[k];
	int elsewhere = 0;                            /* the last picture shows another part of the map in the place of these eight */
	const int swift = since && quiet && (!fresh || i->colornumber < 2);
	for (int y = y0; y <= y1; y++) {
		Square *row = g->sq + ((y & my) << g->lw);
		if (i->isbitmap) {
			const u32 at = i->charaddr + (y & (i->cellh >> 3) - 1) * row_bytes; int new = 0;
			for (u32 a = at >> 12; a <= at + row_bytes - 1 >> 12; a++) { new |= vdp2_page[a & 127] >= g->time; READS(a << 12); }
			if (!new && rows && y >= g->y0 && y <= g->y1) continue;
		}
		u32 names = 0;                            /* where the names of these eight squares are */
		for (int x = x0, next = x0, same = 0, seen = 0, known = 0, have = 0; x <= x1; x++) {
			if (x == next && !i->isbitmap) {
				u32 a = name_at(l, x & l->mapx, y & l->mapy) & -chunk, sum = 0, need; struct Names *c, *const all = g->names + ((y & my) << g->lw >> 3);
				for (;;) {                        /* nearly all of them are as they were: these go by in here */
					next = (x | 7) + 1; need = 255 << (x & 7) & 255 >> (x1 < next ? next - 1 - x1 : 0); c = all + ((x & mx) >> 3);
					const u32 time = c->time;
					if (!swift || c->at != (a | 1) || need & ~c->mask || time < before || vdp2_time[(a & 0x7FFFF) >> 5] >= time
					    || (moves && (!c->cells || c->cells & moved_any)) || (fresh && (!c->uses || c->uses & fresh))) break;
					c->time = now + 1; x = next; if (x > x1) break;
					a = x & 63 ? a + chunk : name_at(l, x & l->mapx, y & l->mapy) & -chunk;
				}
				if (x > x1) break;
				/* as they were, but the picture has moved and more of the eight are seen: those that were are right, only the new ones are looked at */
				if (swift && c->at == (a | 1) && c->time >= before && vdp2_time[(a & 0x7FFFF) >> 5] < c->time && !(moves && (!c->cells || c->cells & moved_any)) && !(fresh && (!c->uses || c->uses & fresh))) {
					have = c->mask; c->mask |= need; c->time = now + 1; c->uses = c->cells = 0; names = a; same = seen = known = elsewhere = 0; goto look;
				}
				have = 0; names = a; elsewhere = c->at && c->at != (a | 1) && c->time >= before;
				same = since && c->at == (a | 1) && (c->mask & need) == need;
				if (!same || vdp2_time[(a & 0x7FFFF) >> 5] >= c->time) {
					const u32 *w = (u32 *)(Vdp2Ram + (a & 0x7FFFF)); sum = 0x811C9DC5;
					for (int k = 0; k < chunk; k += 4) { sum = (sum ^ *w++) * 0x01000193; sum ^= sum >> 15; }
					same = same && sum == c->sum; c->sum = sum;
				}
				int skip = same && quiet && (c->time >= before || (c->time >= calm && c->time > g->cleared));
				seen = skip && (i->colornumber < 2 || !fresh); known = same && c->time > g->cleared;
				if (skip && moves && !c->cells) for (int k = 0; k < 8; k++) if (c->mask >> k & 1) c->cells |= 1u << (row[((x & ~7) + k) & mx].key & 31);
				if (skip && moves && c->cells & moved_any) for (int k = 0; k < 8; k++) if (c->mask >> k & 1) { const u32 u = row[((x & ~7) + k) & mx].key; if (moved[u >> 5 & 7] >> (u & 31) & 1) { skip = 0; break; } }
				if (skip && fresh) {
					if (i->colornumber > 1) skip = 0;
					else if (!c->uses) for (int k = 0; k < 8; k++) if (c->mask >> k & 1) {
						const Square *q = row + (((x & ~7) + k) & mx); const int p = (((q->key >> 13 & 0x7F0) + i->coloroffset) & 0x7FF) >> 5;
						for (u32 u = i->colornumber ? q->used : 1, b = p; u; u >>= 1, b++) if (u & 1) c->uses |= 1u << (b & 31);
					}
					if (c->uses & fresh) skip = 0;
				}
				c->time = now + 1;
				if (skip) { x = next - 1; continue; }
				c->uses = c->cells = 0; c->at = a | 1; c->mask = need; if (same) READS(a);
			}
		look:;
			if (have >> (x & 7) & 1) continue;
			Square *q = row + (x & mx);
			if (seen) {                               /* right in the last picture: then only its dots or its colours can have changed */
				const u32 u = q->key;
				if (!(moved[u >> 5 & 7] >> (u & 31) & 1)) {
					if (!fresh || (i->transparencyenable && !(q->kind & 3))) continue;      /* other colours are nothing to an empty one */
					const int b = (((u >> 13 & 0x7F0) + i->coloroffset) & 0x7FF) >> 5 & 31; const u32 in = i->colornumber ? q->used : 1;
					if (!((in << b | (b ? in >> (32 - b) : 0)) & fresh)) continue;
				}
			}
			u32 key, at; int pal, flip = 0, special = 0, specialc = 0, stale;
			if (i->isbitmap) {
				int bx = x & ((i->cellw >> 3) - 1), by = y & ((i->cellh >> 3) - 1);
				key = 0x80000000 | by << 10 | bx; pal = i->paladdr;
				u32 w = bytes >> 3, pitch = (i->cellw >> 3) * w; at = i->charaddr + by * 8 * pitch + bx * w;
				stale = q->key != key;
				if (!stale) for (int r = 0; r < 8 && !stale; r++) { u32 a = (at + r * pitch) & 0x7FFFF; stale = vdp2_time[a >> 5] >= q->time; }
			} else {
				if (same) { key = q->key; at = (key & 0x3FFF) << 5; pal = key >> 13 & 0x7F0; flip = key >> 15 & 3; special = key >> 28 & 1; specialc = key >> 29 & 1; stale = 0; }
				else {
					Name m = name_in(l, names + ((x & 7) >> (i->patternwh == 2)) * i->patterndatasize * 2, x & l->mapx, y & l->mapy);
					READS(m.from); key = m.key; at = m.at; pal = m.pal; flip = m.flip; special = m.special; specialc = m.specialc;
					stale = q->key != key;
				}
				if (!known) { READS(at); READS(at + bytes - 1); need_dots(g->dots, at, bytes); }
				if (!stale) for (int b = 0; b < bytes && !stale; b += 32) stale = vdp2_time[((at + b) & 0x7FFFF) >> 5] >= q->time;
			}
			int p = (pal + i->coloroffset) & 0x7FF; const int old_look = stale;
			if (!stale && !numbers) stale = i->colornumber == 0 ? stamps[p >> 4] >= q->time : i->colornumber == 1 ? big[p >> 8] >= q->time && newest_of(stamps, p, q->used) >= q->time : newest_color >= q->time;
			if (stale && !old_look && i->transparencyenable && !(q->kind & 3)) { q->time = now + 1; continue; }      /* empty stays empty */
			if (stale && !old_look && i->colornumber < 2) {       /* a colour near one of its own changed: is it in there? */
				const u16 *ct = color_time[l->colors] + p; const u32 t = q->time, first = i->transparencyenable, wide = i->isbitmap ? i->cellw >> !i->colornumber : 8 >> !i->colornumber; stale = 0;
				u32 changed = 0;
				if (!i->colornumber) for (int c = first; c < 16; c++) changed |= (ct[c] >= t) << c;
				for (int r = 0; r < 8 && !stale; r++) {
					const u8 *v = Vdp2Ram + ((at + r * wide) & 0x7FFFF);
					if (!i->colornumber) for (int c = 0; c < 4; c++) stale |= (changed >> (v[c] >> 4) | changed >> (v[c] & 15)) & 1;
					else for (int c = 0; c < 8; c++) stale |= ct[v[c]] >= t && v[c] >= first;
				}
				if (!stale) q->time = now + 1;
			}
			if (!stale) continue;
			const int asks = l->cc && i->specialcolormode == 3 && i->colornumber < 3 && !l->split;
			const int n = (i->isbitmap ? 0 : key & 7); dots = kept[n];
			if (key == made_[n]) kind = kinds[n], used_colors = useds[n];
			else if (numbers) {
				kind = make_numbers(l, at, i->isbitmap ? (i->cellw >> 3) * (bytes >> 3) : bytes >> 3, flip, i->colornumber ? 0 : p & 0xF0);
				if (kind || !i->transparencyenable) { if (g->group < 0) g->group = p >> 8; if (g->group != p >> 8 || (i->colornumber && p & 255)) { g->time = 0; return 0; } }
				if (i->specialprimode && special) kind |= 4;
				if (i->specialcolormode == 0 || specialc) kind |= 8;
			} else {
				int cc = 0; kind = make_square(l, at, i->isbitmap ? (i->cellw >> 3) * (bytes >> 3) : bytes >> 3, flip, with + p, 0, asks ? &cc : NULL);
				if (l->split) kind = 2;
				if (i->specialprimode && special) kind |= 4;
				if (i->specialcolormode == 3 ? cc || !asks : i->specialcolormode == 0 || specialc) kind |= 8;
			}
			made_[n] = key; kinds[n] = kind; useds[n] = used_colors;      /* the same one again is still there */
			/* an empty one is written too when something else was there, strips run across it */
			const int put = (kind | q->kind) & 3 || !q->key, holes = (q->kind & 3) == 2 && (kind & 3) != 2 && ((x - g->x0) & mx) <= g->x1 - g->x0 && ((y - g->y0) & my) <= g->y1 - g->y0;
			q->key = key; q->time = now + 1; q->kind = kind; q->used = used_colors; g->uses |= used_colors;
			if (!put) continue;
			if (holes || elsewhere) last_one_done();
			if (numbers) put_numbers(g->mem + (place(x & mx, y & my, g->lw, g->lh) << 6), dots);
			else put_square(g->mem + (place(x & mx, y & my, g->lw, g->lh) << 7), dots);
		}
	}
	g->time = now + 1; g->x0 = x0; g->y0 = y0; g->x1 = x1; g->y1 = y1;
	return 1;
}
/* All of that: with numbers if it can be, else with colours. 0: it does not work, 2: there is nothing but clear dots. Then no quarter of the colours
 * is known, and it must not be drawn: with those of another, number 0 may well be seen (Daytona USA: one colour over all of the race) */
static int fill(Layer *l, Ring *g, int x0, int y0, int x1, int y1) {
	const int old = g->numbers && g->group >= 0 && g->picture != frame_no; int ok = update(l, g, x0, y0, x1, y1);
	/* Another 256 colours than those of the last picture: when all of it is new that is no mixture. Once more from the start, before it is made with
	 * its colours in it, and then again for each step when they fade (Sonic Jam: 50 ms, fifteen times one after the other) */
	if (!ok && old) { last_one_done(); forget(g); g->group = -1; ok = update(l, g, x0, y0, x1, y1); }
	if (ok) {
		if (!g->numbers) return 1;
		if (g->group < 0) return 2;
		if ((l->bank = bank_for(l, g->group)) >= 0) return 1;
	}
	/* Often that is only so for a moment, while a scene is built up. So it is soon tried again, and later each time it is in vain: colours cost far
	 * more when they change (the ground of the Jo Engine's fighters: 5300 squares each time, for as long as it lasted) */
	const u32 is = format_for(l);
	g->pause = g->plain && g->plain_for == is && frame_no - g->plain_at < (u32)g->pause * 4 ? (g->pause < 640 ? g->pause * 2 : 640) : 20;
	g->plain = 1; g->plain_for = is; g->plain_at = frame_no;
	return ring_shape(g, g->lw, g->lh, 0) && update(l, g, x0, y0, x1, y1);
}
/* A screen whose squares are all in the texture of one before it in this picture. While a program sets up a scene its registers are 0 for a moment,
 * and all four show the same: each was made for itself, and as they had no room, twice (Hansha de Spark: one picture took 120 ms) */
static Ring *same_as(Layer *l, int x0, int y0, int x1, int y1) {
	for (Ring *g = ring; g < ring + 4; g++) {
		if (g == ring + l->n || !g->size || g->used != (u16)frame_no || g->picture != frame_no || g->time != video_now + 1 || x0 < g->x0 || y0 < g->y0 || x1 > g->x1 || y1 > g->y1) continue;
		u32 f[5]; squares_as(l, g->numbers, f); if (memcmp(f, g->format, 16)) continue;
		map_of(l, f); if (memcmp(f, map_as[g - ring], sizeof f)) continue;
		if (g->numbers && g->group >= 0 && (l->bank = bank_for(l, g->group)) < 0) continue;
		return g;
	}
	return NULL;
}
static inline Head head_of(const Layer *l, const Ring *g, int where, int blend) {
	Head h = head(where, blend, g->mem, g->lw + 3, g->lh + 3, 0);
	if (g->numbers) h.w[3] |= 6 << 27 | l->bank << 25;
	return h;
}

/* ---- the screen of line colours: with it a screen mixes with one colour for each line, so the light of the corners does it */
static u32 line_color[512];                   /* 0xRRGGBB, the offset of the screen is in it */
static void read_lines(const Vdp2 *r, int bit) {
	u32 a = (r->LCTA.all & 0x7FFFF) << 1; const int step = r->LCTA.part.U & 0x8000 ? 2 : 0;
	int last = -1; u32 c = 0;
	for (int y = 0; y < height && y < 512; y++) {
		int n = vram16(a + y * step) & 0x7FF;
		if (n != last) {
			u32 k; last = n;
			if (color_mode == 2) { k = T2ReadLong(Vdp2ColorRam, (n * 4) & 0xFFC); k = (k >> 3 & 31) | (k >> 11 & 31) << 5 | (k >> 19 & 31) << 10; }
			else k = ((u16 *)Vdp2ColorRam)[n & 2047] & 0x7FFF;
			c = with_offset(r, bit, k) & 0xFFFFFF;
		}
		line_color[y] = c;
	}
}
static Tint lined(const Tint *t, u32 c, int ratio, int add) {
	Tint o;
	for (int k = 0; k < 3; k++) {
		int b = c >> (16 - k * 8) & 255, v = add ? t->plus[k] + b : (t->plus[k] * ratio + b * (255 - ratio)) / 255;
		o.mul[k] = add ? t->mul[k] : t->mul[k] * ratio / 255; o.plus[k] = v > 255 ? 255 : v;
	}
	return o;
}
static int line_at(float y) { const int j = y, last = height < 512 ? height - 1 : 511; return j < 0 ? 0 : j > last ? last : j; }      /* the middle of a quad may lie below the picture */
static int alike(float y, float y1) { int j = line_at(y), e = j + 1; while (e < y1 && e < 512 && line_color[e] == line_color[j]) e++; return e; }

/* one piece of a screen: dots x0..x1, y0..y1 of the picture; u, v: its first dot in the map */
static u32 light(const Layer *l, int a) { return (u32)a << 24 | mul_of(&l->tint); }
static void piece(const Layer *l, const Ring *g, int kind, int mix, float x0, float y0, float x1, float y1, float u, float v, float du, float dv) {
	float z = DEPTH((l->prio & ~(l->i.specialprimode ? 1 : 0)) | (l->i.specialprimode ? kind >> 2 & 1 : 0), l->rank);
	if (z < 9) return;                        /* priority 0 is not shown */
	if (mix && l->lined && (kind & 8)) {
		Layer q = *l; q.lined = q.cc = 0;
		for (float y = y0, e; y < y1; y = e) {
			e = alike(y, y1); if (e > y1) e = y1;
			q.tint = lined(&l->tint, line_color[line_at(y)], l->ratio, l->add);
			piece(&q, g, kind, 0, x0, y, x1, e, u, v + (y - y0) * dv, du, dv);
		}
		return;
	}
	int blend = mix && l->cc && (kind & 8), where = blend ? TR : (kind & 3) == 2 ? OP : PT;
	Head h = head_of(l, g, where, blend && l->add);
	float iu = 1.0f / (8 << g->lw), iv = 1.0f / (8 << g->lh);
	u += 1 / 64.0f; v += 1 / 64.0f;           /* an edge can lie in the very middle of a dot of the screen: not the line before it */
	rect(where, &h, x0, y0, x1, y1, z, u * iu, v * iv, (u + du * (x1 - x0)) * iu, (v + dv * (y1 - y0)) * iv, light(l, blend && !l->add ? l->ratio : 255), plus_of(&l->tint));
}
/* a rectangle of a screen that is neither zoomed nor bent: runs of like squares */
static void squares(const Layer *l, const Ring *g, int mix, Rect r, int u, int v) {
	struct { s16 x0, x1, y0, kind; } open[2][64]; int n[2] = { 0, 0 }, cur = 0;
	const int mx = (1 << g->lw) - 1, my = (1 << g->lh) - 1, mask = 3 | (l->i.specialprimode ? 4 : 0) | (l->cc ? 8 : 0);
	int fv = v & 7;
	for (int y = r.y0 - fv; ; y += 8, cur ^= 1) {
		int m = 0;
		if (y < r.y1) {
			const Square *row = g->sq + ((((v - r.y0 + y) >> 3) & my) << g->lw);
			int x = r.x0 - (u & 7), c = u >> 3;
			while (x < r.x1) {
				int k = row[c & mx].kind & mask, a = x;
				do { x += 8; c++; } while (x < r.x1 && (row[c & mx].kind & mask) == k);
				if (!(k & 3)) continue;
				if (m == 64) { open[cur][63].x1 = r.x1; open[cur][63].kind = (open[cur][63].kind & ~3) | 1; break; }
				open[cur][m].x0 = a < r.x0 ? r.x0 : a; open[cur][m].x1 = x > r.x1 ? r.x1 : x; open[cur][m].kind = k; open[cur][m].y0 = y < r.y0 ? r.y0 : y; m++;
			}
		}
		n[cur] = m;
		for (int i = 0, j = 0; i < n[!cur]; i++) {        /* runs that end here, and those that go on */
			__typeof__(open[0][0]) *o = &open[!cur][i];
			while (j < m && open[cur][j].x0 < o->x0) j++;
			if (j < m && open[cur][j].x0 == o->x0 && open[cur][j].x1 == o->x1 && open[cur][j].kind == o->kind) { open[cur][j].y0 = o->y0; continue; }
			piece(l, g, o->kind, mix, o->x0, o->y0, o->x1, y > r.y1 ? r.y1 : y, u + o->x0 - r.x0, v + o->y0 - r.y0, 1, 1);
		}
		if (y >= r.y1) break;
	}
}
static int common_kind(const Layer *l) { return 1 | (l->i.specialprimode ? 0 : 4) | (l->i.specialcolormode == 0 ? 8 : 0); }

/* How often a column of the screen (12: NBG0, 13: NBG1) is asked for in the plan of accesses to the memory. Each time takes the
 * next entry of the table, the last one counts: with two of them every second entry is a column (the film of Street Fighter Zero 2) */
static int column_reads(const Vdp2 *r, u32 what) {
	const u16 plan[8] = { r->CYCA0L, r->CYCA0U, r->CYCA1L, r->CYCA1U, r->CYCB0L, r->CYCB0U, r->CYCB1L, r->CYCB1U }; int n = 0;
	for (int k = 0; k < 8; k++) {
		if ((k >> 1 == 1 && !(r->RAMCTL & 0x100)) || (k >> 1 == 3 && !(r->RAMCTL & 0x200))) continue;      /* one bank with the one before */
		for (int s = 0; s < 16; s += 4) n += (plan[k] >> s & 15) == what;
	}
	return n;
}
/* While a program loads, all colours are often black, and it writes over the tables that move the lines: those of Sonic Jam then cut it into 8175
 * parts, 9639 squares of them found no room, and the back showed. One black area is the same picture. Which of two priorities a square
 * has does not count then: only where lines and columns are moved both, so that a whole screen is not put wrongly before sprites */
static int all_black(const Layer *l) {
	const vdp2draw_struct *i = &l->i; const u32 *c = (const u32 *)colors[l->colors];
	if (i->transparencyenable || i->colornumber > 2 || l->cc || (i->specialprimode && !(i->islinescroll && i->isverticalscroll))) return 0;
	for (int k = 0; k < 1024; k++) if (c[k] != 0x80008000) return 0;
	return 1;
}
static void draw_scroll(Layer *l, const Vdp2 *r, int y0, int y1, int band) {
	vdp2draw_struct *i = &l->i;
	Ring *g = ring + l->n;
	Region see, mix; region(&see, r, i->wctl, y0, y1);
	if (!see.n) return;
	if (all_black(l)) {
		const Head h = head(OP, 0, 0, 0, 0, 0);
		for (int k = 0; k < see.n; k++) rect(OP, &h, see.r[k].x0, see.r[k].y0, see.r[k].x1, see.r[k].y1, DEPTH(l->prio, l->rank), 0, 0, 0, 0, 0xFF000000 | plus_of(&l->tint), 0);
		return;
	}
	int ccw = l->cc ? r->WCTLD >> 8 & 0x8F : 0;
	if (ccw & 10) region(&mix, r, ccw, y0, y1); else mix.n = 0;

	const int hires = width > 512;
	float incx = i->coordincx, incy = i->coordincy, x = i->x, y = i->y;
	int plain = incx == 1 && incy == 1 && !i->islinescroll && !i->isverticalscroll;
	if (plain) {
		Ring *o = same_as(l, (int)x >> 3, ((int)y + y0) >> 3, ((int)x + width - 1) >> 3, ((int)y + y1 - 1) >> 3);
		if (o) { if (o->numbers && o->group < 0) return; g = o; goto made; }
	}
	int lw = width * incx + 16 > 512 || (hires && incx >= 1) ? 7 : 6, lh = height * incy + 16 > 512 ? 7 : 6;
	if (lw == 7) lh = height * incy + 8 > 256 || i->islinescroll || i->isverticalscroll ? 6 : 5;
	if (i->isbitmap && i->cellw == 512 && lw > 6) lw = lh = 6;       /* it repeats, and so does the texture */
	if (i->isbitmap && i->cellh == 256) lh = 5;       /* twice the same below each other (Solo Crisis: films whose lines are moved) */
	/* A camera that goes near and far changes the size again and again, and each time all of it would be made anew: it stays big for a while */
	const int numbers = numbers_for(l, g), fits = g->size && g->time && g->numbers == numbers && g->lw >= lw && g->lh >= lh;
	if (fits && (g->lw > lw || g->lh > lh) && !i->isbitmap && frame_no - g->filled < 600) lw = g->lw, lh = g->lh;
	else g->filled = frame_no;
	if (!ring_shape(g, lw, lh, numbers)) return;
	if (plain) {
		if (fill(l, g, (int)x >> 3, ((int)y + y0) >> 3, ((int)x + width - 1) >> 3, ((int)y + y1 - 1) >> 3) != 1) return;
	made:
		for (int k = 0; k < see.n; k++) {
			Rect a = see.r[k];
			if (!(ccw & 10)) { squares(l, g, 1, a, (int)x + a.x0, (int)y + a.y0); continue; }
			/* the colour calculation window: within the shown part nothing mixes outside of it */
			squares(l, g, 0, a, (int)x + a.x0, (int)y + a.y0);
			for (int m = 0; m < mix.n; m++) {
				Rect b = mix.r[m];
				if (b.x0 < a.x0) b.x0 = a.x0; if (b.y0 < a.y0) b.y0 = a.y0; if (b.x1 > a.x1) b.x1 = a.x1; if (b.y1 > a.y1) b.y1 = a.y1;
				if (b.x0 < b.x1 && b.y0 < b.y1) squares(l, g, 1, b, (int)x + b.x0, (int)y + b.y0);
			}
		}
		return;
	}
	/* bent or zoomed: a strip for each line, or for lines that go on alike */
	static float lx[512], ly[512], lz[512];
	float minx = 1e9, maxx = -1e9, miny = 1e9, maxy = -1e9;
	int step = 4 * ((i->islinescroll & 1) + (i->islinescroll >> 1 & 1) + (i->islinescroll >> 2 & 1));
	for (int j = y0; j < y1; j++) {
		lx[j] = x; ly[j] = y + incy * j; lz[j] = incx;
		if (i->islinescroll) {
			u32 a = i->linescrolltbl + (j / i->lineinc) * step;
			if (i->islinescroll & 1) { lx[j] = i->x + (float)(((s32)(T1ReadLong(Vdp2Ram, a & 0x7FFFC) << 5) >> 5) * (1 / 65536.0f)); a += 4; }
			if (i->islinescroll & 2) { ly[j] = i->y + (float)((T1ReadLong(Vdp2Ram, a & 0x7FFFC) & 0x7FFFFFF) * (1 / 65536.0f)) + (j % i->lineinc) * incy; a += 4; }
			if (i->islinescroll & 4) lz[j] = (T1ReadLong(Vdp2Ram, a & 0x7FFFC) & 0x7FF00) * (1 / 65536.0f);
		}
		if (lx[j] < minx) minx = lx[j];
		if (lx[j] + lz[j] * width > maxx) maxx = lx[j] + lz[j] * width;
		if (ly[j] < miny) miny = ly[j];
		if (ly[j] + incy > maxy) maxy = ly[j] + incy;
	}
	int cells = i->isverticalscroll ? (width + 7) >> 3 : 0;
	u32 column = i->verticalscrolltbl, column_next = i->verticalscrollinc;
	if (cells && column_next == 4 && column_reads(r, 12 + l->n) == 2) column += 4, column_next = 8;
	static float cy[96];
	if (cells) {
		float lo = 1e9, hi = -1e9;
		for (int c = 0; c < cells + 1 && c < 96; c++) {
			cy[c] = (T1ReadLong(Vdp2Ram, (column + c * column_next) & 0x7FFFC) & 0x7FFFFFF) * (1 / 65536.0f);
			if (cy[c] > 1024) cy[c] -= 2048;
			if (cy[c] < lo) lo = cy[c]; if (cy[c] > hi) hi = cy[c];
		}
		miny += lo; maxy += hi;
	}
	if (fill(l, g, (int)floor_of(minx) >> 3, (int)floor_of(miny) >> 3, (int)maxx >> 3, (int)maxy >> 3) != 1) return;
	int kind = common_kind(l);
	/* squares that differ in how they mix or how near they are */
	const int differ = (l->cc && i->specialcolormode) || i->specialprimode;
#define PART(x0, y0, x1, y1, u, v, du) do { if (differ && (du) == 1 && incy == 1) squares(l, g, 1, (Rect){ x0, y0, x1, y1 }, (int)floor_of(u) & 2047, (int)floor_of(v) & 2047); else piece(l, g, kind, 1, x0, y0, x1, y1, u, v, du, incy); } while (0)
	for (int k = 0; k < see.n; k++) {
		Rect a = see.r[k];
		for (int j = a.y0; j < a.y1; ) {
			int e = j + 1;
			while (e < a.y1 && lx[e] == lx[j] && lz[e] == lz[j] && fabsf(ly[e] - ly[j] - (e - j) * incy) < 0.01f) e++;
			/* Columns, too: those side by side that show the same go together. One line is cut off to whole dots: some films lie in memory
			 * without gaps, there the columns only tell where in the line the next line of the memory begins */
			const int fine = (int)lx[j] & 7, one = e == j + 1 && incy == 1;
#define AT(c) (one ? floor_of(ly[j] + cy[c]) : ly[j] + cy[c])
			for (int c = 0; cells && c < cells + 1; ) {
				const float v = AT(c); int d = c + 1; while (d < cells + 1 && AT(d) == v) d++;
				int p = c * 8 - fine, q = d * 8 - fine; c = d;
				if (p < a.x0) p = a.x0; if (q > a.x1) q = a.x1;
				if (p < q) PART(p, j, q, e, lx[j] + p * lz[j], v, lz[j]);
			}
#undef AT
			if (!cells) PART(a.x0, j, a.x1, e, lx[j] + a.x0 * lz[j], ly[j], lz[j]);
			j = e;
		}
	}
}

/* ---- the screen that turns */
/* A big map in a quarter of its size, for the lines that lie far away: they see more of it than the big texture holds.
 * It holds 256 squares each way around the middle of what is seen, and is filled and renewed a part at a time. */
static struct { u16 row[1024], checked, changed; u8 tag[1024]; u32 format[4], planes, reads[512], used[64]; int next, full; u16 lines[1024], line_time[16]; u8 late[1024], lates; u16 pass; u32 pages[4]; } far;     /* lines: of 16 colours, which are in it (a bit for every 16th).
   pass: when all rows were last found to be right, 0: not yet. pages: where the map says what is in them, a bit for each 4 KB */
static struct Small { u32 key; u16 time, lines, c[4]; } *small;     /* squares in small: what the same name looks like */
#define SMALL 4096
/* The keys of 64 names in a row, as name_in() makes them. Functions of their own: there are 65536 when a new map comes, and in the
 * big one below nothing stays in a register */
static __attribute__((noinline)) void keys_short(u32 *key, const u8 *name, const vdp2draw_struct *i, int y) {
	const u32 more = i->supplementdata, turn = i->auxmode ? 0 : 3; const int two = i->patternwh == 2, plenty = i->colornumber, units = !plenty ? 1 : plenty == 1 ? 2 : plenty < 4 ? 4 : 8;
	const u32 few = i->auxmode ? 0xFFF : 0x3FF, low = two ? (more & 3) | (i->auxmode ? (more & 0x10) << 10 : (more & 0x1C) << 10) : i->auxmode ? (more & 0x1C) << 10 : (more & 0x1F) << 10,
	          always = 0x40000000 | (more >> 9 & 1) << 28 | (more >> 8 & 1) << 29 | (plenty ? 0 : (more & 0xE0) << 16), colours = plenty ? 0x7000 : 0xF000; const int up = plenty ? 9 : 5;
	const u16 *n = (const u16 *)name; u32 *const end = key + 64; y = (y & 1) * 2;
	if (!two) for (; key < end; key++) { const u32 t = __builtin_bswap16(*n++); *key = always | (t >> 10 & turn) << 15 | (t & colours) << up | (t & few) | low; }
	else for (; key < end; key += 2) {
		const u32 t = __builtin_bswap16(*n++), f = t >> 10 & turn, k = always | f << 15 | (t & colours) << up, ch = ((t & few) << 2 | low) + (y ^ (f & 2)) * units;
		key[0] = k | (ch + (f & 1) * units & 0x7FFF); key[1] = k | (ch + (~f & 1) * units & 0x7FFF);
	}
}
static __attribute__((noinline)) void keys_long(u32 *key, const u8 *name, const vdp2draw_struct *i, int y) {
	const int two = i->patternwh == 2, plenty = i->colornumber, units = !plenty ? 1 : plenty == 1 ? 2 : plenty < 4 ? 4 : 8;
	for (int x = 0; x < 64; x++) {
		const u32 u = vram16(name - Vdp2Ram + (x >> two) * 4), f = u >> 14; u32 ch = vram16(name - Vdp2Ram + (x >> two) * 4 + 2) & 0x7FFF;
		if (two) ch += (((y & 1) ^ f >> 1) * 2 + ((x & 1) ^ (f & 1))) * units;
		*key++ = 0x40000000 | (ch & 0x7FFF) | f << 15 | (plenty ? (u & 0x70) << 17 : (u & 0x7F) << 17) | (u >> 13 & 1) << 28 | (u >> 12 & 1) << 29;
	}
}
/* writes them as far as they are known. Where it stopped, NULL: all done */
static __attribute__((noinline)) const u32 *put_row(const u32 *key, const u32 *end, const u32 *to_x, u32 line, u32 changed, u32 newest_line, u32 *lines) {
	const struct Small *const all = small; u32 in = *lines;
	for (; key < end; key++) {
		const u32 k = *key; const struct Small *q = all + (k * 2654435761u >> 20); const u32 time = q->time;
		if (q->key != k || time <= changed) break;
		if (time <= newest_line) { int stale = 0; for (u32 b = q->lines, n = 0; b && !stale; b >>= 1, n++) stale = b & 1 && time <= far.line_time[n]; if (stale) break; }
		in |= q->lines;
		volatile u32 *to = (volatile u32 *)(line + *to_x++); const u32 *c = (const u32 *)q->c; to[0] = c[0]; to[1] = c[1];
	}
	*lines = in; return key < end ? key : NULL;
}
static __attribute__((noinline)) int small_square(const Layer *l, const u32 key, const Name m, const u16 *with) {
	const vdp2draw_struct *i = &l->i; const int bytes = i->colornumber == 0 ? 32 : i->colornumber == 1 ? 64 : i->colornumber < 4 ? 128 : 256; struct Small *q = small + (key * 2654435761u >> 20);
	need_dots(far.reads, m.at, bytes);
	const int p = (m.pal + i->coloroffset) & 0x7FF;
	int kind = make_square(l, m.at, bytes >> 3, m.flip, with + p, 0, NULL);
	u32 in = 0;
	if (i->colornumber == 0) { far.used[p >> 5] |= 0xFFFFu << (p & 16); in = 1u << (p >> 4 & 15); }
	if (i->colornumber == 1) for (int k = 0; k < 64; k++) { int c = (p + Vdp2Ram[(m.at + k) & 0x7FFFF]) & 2047; far.used[c >> 5] |= 1u << (c & 31); in |= 1u << (c >> 4 & 15); }
	for (int k = 0; k < 4; k++) {
		u32 a = 0, n = 0;                /* the three sums and how many, side by side */
		if (l->split) {
			u32 plain = 0; for (const u16 *d = dots + k * 16, *e = d + 16; d < e; d++) { const u32 v = *d; plain += v >> 15; a += (v & 0x7C00) << 10 | (v & 0x3E0) << 5 | v & 31; }
			q->c[k] = (plain > 7) << 15 | (a >> 24) << 10 | (a >> 14 & 31) << 5 | (a & 1023) >> 4; continue;
		}
		if (kind) for (const u16 *d = dots + k * 16, *e = d + 16; d < e; d++) { const u32 v = *d; if (v & 0x8000) { n++; a += (v & 0x7C00) << 10 | (v & 0x3E0) << 5 | v & 31; } }
		const u32 part = n < 8 ? 0 : (65535 + n) / n;
		q->c[k] = n < 8 ? 0 : 0x8000 | ((a >> 20) * part >> 16) << 10 | ((a >> 10 & 1023) * part >> 16) << 5 | (a & 1023) * part >> 16;
	}
	q->key = key; q->time = video_now + 1; q->lines = in;
	return 1;
}
static int overview(Layer *l, int whole_w, int whole_h, int mid_x, int mid_y) {
	Ring *g = ring + 5; const vdp2draw_struct *i = &l->i; const int now = video_now;
	const int from_x = whole_w > 256 ? (mid_x - 128 + 32) & ~63 : 0, from_y = whole_h > 256 ? mid_y - 128 : 0;
	if (whole_w > 256) whole_w = 256;
	if (whole_h > 256) whole_h = 256;
	int lw = 0, lh = 0; while ((4 << lw) < whole_w) lw++; while ((4 << lh) < whole_h) lh++;
	if (frame_no < no_overview || lw + lh > 12 || whole_w < 64 || !ring_shape(g, lw, lh, 0)) return 0;
	const u16 newest_color = colors_of(i->colornumber, l->colors);
	const u32 f[4] = { i->colornumber | i->transparencyenable << 4 | l->colors << 5 | i->coloroffset << 8 | i->patterndatasize << 21 | i->patternwh << 23 | color_mode << 26 | i->auxmode << 28 | l->split << 30, i->supplementdata, whole_w | whole_h << 12, l->n };
	u32 planes = 0; for (int k = 0; k < i->mapwh * i->mapwh; k++) planes = planes * 31 + l->plane[k];
	if (!g->time || memcmp(f, far.format, sizeof f)) { memset(&far, 0, sizeof far); memcpy(far.format, f, sizeof f); far.planes = planes; far.changed = now; g->time = 1; }
	if (planes != far.planes) { far.planes = planes; memset(far.row, 0, sizeof far.row); memset(far.pages, 0, sizeof far.pages); far.pass = far.full = 0; }
	if (far.checked) {
		int hit = i->colornumber > 1 && newest_color >= far.checked;
		if (i->colornumber < 2 && newest_color >= far.checked) {      /* a few colours blink: only what shows them is made again */
			u32 lines = 0;
			for (int k = 0; k < 128; k++) if (colors_time[l->colors][k] >= far.checked) for (int c = k * 16; c < k * 16 + 16; c++)
				if (far.used[c >> 5] >> (c & 31) & 1 && color_time[l->colors][c] >= far.checked) { lines |= 1u << (k & 15); far.line_time[k & 15] = now; break; }
			if (lines) for (int k = 0; k < 1024; k++) if (far.lines[k] & lines) far.late[k] = far.lates = 1;
		}
		if (!hit) hit = dots_changed(far.reads, far.checked);
		if (hit) far.changed = now;
	}
	far.checked = now + 1;
	const int bytes = i->colornumber == 0 ? 32 : i->colornumber == 1 ? 64 : i->colornumber < 4 ? 128 : 256, per = whole_w >> 6, all = per * whole_h;
	static u32 column[256]; static int column_for; if (column_for != (lw << 4 | lh | 256)) { column_for = lw << 4 | lh | 256; for (int x = 0; x < whole_w; x++) column[x] = place(x, 0, lw + 2, lh + 2) << 3; }
	const u32 names = i->patterndatasize * 2 * (i->patternwh == 2 ? 32 : 64);
	int work = far.full ? 500 : 4000, spare = 40, first = -1;      /* spare: for places that only blink. Far away that may lag */
	const u16 *with = l->split ? split_colors(l) : colors[l->colors]; const int across = __builtin_ctz(per); int at = far.next;      /* all of these are powers of two */
	int still = far.pass && !far.lates && far.changed < far.pass;       /* mostly nothing is new but the rows that come into view */
	if (still && vdp2_last >= far.pass) for (int k = 0; k < 128 && still; k++) still = !(far.pages[k >> 5] >> (k & 31) & 1 && vdp2_page[k] >= far.pass);
	u32 tags = 0; if (per == 4) for (int k = 0; k < 4; k++) tags |= (((from_x + ((k * 64 - from_x) & (whole_w - 1))) & l->mapx) >> 8 << 4) << (k * 8);
	u16 newest_line = 0; for (int k = 0; k < 16; k++) if (far.line_time[k] > newest_line) newest_line = far.line_time[k];
	for (int n = 0; n < all && work > 0; n++) {
		if (still && per == 4 && !(at & 3) && n + 4 <= all) {      /* then a row of the texture is right when its four parts are where they were */
			const int ty = at >> 2, y = (from_y + ((ty - from_y) & (whole_h - 1))) & l->mapy;
			if (((const u32 *)far.tag)[ty] == (tags | (u32)(y >> 8) * 0x01010101)) { n += 3; at = (at + 4) & (all - 1); continue; }
		}
		const int s = at; at = (s + 1) & (all - 1);
		const int tx = (s & (per - 1)) << 6, ty = s >> across, x0 = (from_x + ((tx - from_x) & (whole_w - 1))) & l->mapx, y = (from_y + ((ty - from_y) & (whole_h - 1))) & l->mapy, tag = x0 >> 8 << 4 | y >> 8;
		if (far.tag[s] != tag) { far.tag[s] = tag; far.row[s] = 0; }
		if (still && far.row[s]) continue;
		if (far.row[s] > far.changed) {            /* its 64 names lie in a row */
			const u32 a = vdp2_last < far.row[s] ? 0 : name_at(l, x0, y) & 0x7FFFF; int same = 1;
			if (vdp2_last >= far.row[s] && (vdp2_page[a >> 12] >= far.row[s] || vdp2_page[(a + names - 1) >> 12 & 127] >= far.row[s]))
				for (u32 u = a >> 5; u <= (a + names - 1) >> 5 && same; u++) same = vdp2_time[u & 16383] < far.row[s];
			if (same) {
				if (!far.late[s]) continue;
				if (spare <= 0) { if (first < 0) first = s; continue; }
				spare -= 8;
			}
		}
		const int before = work;
		far.row[s] = now + 1; far.late[s] = 0; work -= 2; u32 lines = 0;
		const int two = i->patternwh == 2, wide = i->patterndatasize * 2; const u32 from = name_at(l, x0, y);
		for (int k = 0; k < 2; k++) { const u32 a = from + (k ? names - 1 : 0) & 0x7FFFF; far.pages[a >> 17] |= 1u << (a >> 12 & 31); }
		const u32 line = 0xA4000000 + g->mem + (place(0, ty, lw + 2, lh + 2) << 3);
		static u32 key[64]; if (wide == 2) keys_short(key, Vdp2Ram + (from & 0x7FFFF), i, y); else keys_long(key, Vdp2Ram + (from & 0x7FFFF), i, y);
		for (const u32 *k = key, *to_x = column + tx; (k = put_row(k, key + 64, to_x + (k - key), line, far.changed, newest_line, &lines)); )
			work -= small_square(l, *k, name_in(l, from + ((k - key) >> two) * wide, x0 + (k - key), y), with);      /* this one is new */
		far.lines[s] = lines; spare -= before - work;
	}
	far.next = at; far.pass = 0;
	if (work > 0) { far.full = 1; far.pass = now + 1; far.lates = first >= 0; if (first >= 0) far.next = first; }
	return 1;
}
/* one of them, with this tint. blend: it mixes with what lies below */
static void strip_put(const Layer *l, const Ring *g, int kind, int blend, const Tint *tint, float x0, float y0, float x1, float y1, float z, const float *uv) {
	const int where = blend ? TR : kind == 1 || (!kind && l->i.transparencyenable) ? PT : OP;
	Head h = head_of(l, g, where, blend && l->add); if (kind == 2) h.w[2] |= 1 << 19;      /* the clear bit of a dot does not count */
	Vert *v = blend ? room_blended(&h, z) : room(where, &h, 4);
	if (!v) return;
	float iu = 1.0f / (8 << g->lw), iv = 1.0f / (8 << g->lh);
	/* small numbers: the chip has few bits for them */
	float bu = floor_of(uv[0] * iu) , bv = floor_of(uv[1] * iv);
	u32 c = (u32)(blend && !l->add ? l->ratio : 255) << 24 | mul_of(tint), e = plus_of(tint);
	x0 = x0 * sx + ox; x1 = x1 * sx + ox; y0 = y0 * sy + oy; y1 = y1 * sy + oy;
	vert(v + 0, 0, x0, y0, z, uv[0] * iu - bu, uv[1] * iv - bv, c, e); vert(v + 1, 0, x1, y0, z, uv[2] * iu - bu, uv[3] * iv - bv, c, e);
	vert(v + 2, 0, x0, y1, z, uv[4] * iu - bu, uv[5] * iv - bv, c, e); vert(v + 3, 1, x1, y1, z, uv[6] * iu - bu, uv[7] * iv - bv, c, e);
}
/* a part of a screen that turns. kind: 1 only the dots that do not mix, 2 all of them. A picture has hundreds of these, and a Layer is big: no copies of it */
static void strip(const Layer *l, const Ring *g, int kind, float x0, float y0, float x1, float y1, const float *uv) {
	float z = DEPTH(l->prio, l->rank);
	if (z < 9) return;
	if (l->split) kind = 2;
	if (!l->lined) strip_put(l, g, kind, l->cc, &l->tint, x0, y0, x1, y1, kind == 1 ? z + 0.25f : z, uv);
	else for (float y = y0, e; y < y1; y = e) {
		float t[8], h = y1 - y0; const float *at = uv; e = alike(y, y1); if (e > y1) e = y1;
		if (y > y0 || e < y1) {
			for (int k = 0; k < 4; k++) { float d = uv[k + 4] - uv[k]; t[k] = uv[k] + d * (y - y0) / h; t[k + 4] = uv[k] + d * (e - y0) / h; }
			at = t;
		}
		const Tint tint = lined(&l->tint, line_color[line_at(y)], l->ratio, l->add);
		strip_put(l, g, kind, 0, &tint, x0, y, x1, e, kind == 1 ? z + 0.25f : z, at);
	}
	if (l->split) strip_put(l, g, 1, 0, &l->tint, x0, y0, x1, y1, z + 0.25f, uv);
}
typedef struct { vdp2rotationparameter_struct p; float x, y, dx, dy, ux, uy; int limit; } Turn;
static void turn_setup(Turn *t, int which, const Vdp2 *r) {
	vdp2rotationparameter_struct *p = &t->p;
	memset(t, 0, sizeof *t);
	Vdp2ReadRotationTable(which, p, (Vdp2 *)r, Vdp2Ram);
	CalculateRotationValues(p);
	t->x = p->A * (p->Xst - p->Px) + p->B * (p->Yst - p->Py) + p->C * (p->Zst - p->Pz);
	t->y = p->D * (p->Xst - p->Px) + p->E * (p->Yst - p->Py) + p->F * (p->Zst - p->Pz);
	t->dx = p->A * p->deltaXst + p->B * p->deltaYst; t->dy = p->D * p->deltaXst + p->E * p->deltaYst;
}
/* the map coordinates of a line; 0 when it is not drawn */
static int turn_line(Turn *t, float j, float x0, float x1, float *uv) {
	vdp2rotationparameter_struct *p = &t->p;
	float kx = p->kx, ky = p->ky, xp = p->Xp;
	if (p->coefenab) {
		float k = Vdp2ReadCoefficientMode0_2(p, p->coeftbladdr + (int)(p->deltaKAst * (int)j) * p->coefdatasize, Vdp2Ram);
		if (p->msb) return 0;
		if (p->coefmode == 0) kx = ky = k; else if (p->coefmode == 1) kx = k; else if (p->coefmode == 2) ky = k; else xp = k;
	}
	float a = t->x + t->dx * j, b = t->y + t->dy * j;
	uv[0] = kx * (a + p->dX * x0) + xp; uv[1] = ky * (b + p->dY * x0) + p->Yp;
	uv[2] = kx * (a + p->dX * x1) + xp; uv[3] = ky * (b + p->dY * x1) + p->Yp;
	return 1;
}
/* the part of a line (from *s0 to *s1, 0 to 1 is all of it) where the map is, when nothing is shown beside it; 0: none */
static int on_map(const float *c, float limx, float limy, float *s0, float *s1) {
	for (int n = 0; n < 2; n++) {
		float o = c[n], d = c[n + 2] - o, lim = n ? limy : limx;
		if (fabsf(d) < 1e-3f) { if (o < 0 || o >= lim) return 0; continue; }
		float p = -o / d, q = (lim - o) / d;
		if (p > q) { float z = p; p = q; q = z; }
		if (p > *s0) *s0 = p; if (q < *s1) *s1 = q;
	}
	return *s0 < *s1;
}
static void draw_turning(Layer *l, const Vdp2 *r, int y0, int y1, int which) {
	vdp2draw_struct *i = &l->i;
	Ring *g = ring + l->n;
	Region see; region(&see, r, i->wctl, y0, y1);
	if (!see.n) return;
	split_holes = 0; l->split = l->cc && i->specialcolormode == 3 && !i->isbitmap && i->colornumber < 2 && (frame_no >= no_split || no_split_for != split_format(l));
	static Turn t; turn_setup(&t, which, r);
	const float ws = width > 512 ? 2 : 1;                       /* it has 320 dots at most */
	const int hs = height > 256 ? 2 : 1;                        /* and in a picture of two halves each of its lines is there twice */
	static float uv[512][4], part[512][4]; static u8 on[512];
	const int over = t.p.screenover; float (*const in)[4] = over < 2 ? uv : part;      /* what is seen of each line, without what lies beside the map */
	float lo[2] = { 1e9, 1e9 }, hi[2] = { -1e9, -1e9 };
	int flat = !t.p.coefenab;
	const float limx = over == 3 ? 512 : i->isbitmap ? i->cellw : (l->mapx + 1) * 8, limy = over == 3 ? 512 : i->isbitmap ? i->cellh : (l->mapy + 1) * 8;
	for (int j = y0; j < y1; j++) {
		if (hs == 2 && (j & 1) && j > y0) { on[j] = on[j - 1]; memcpy(uv[j], uv[j - 1], sizeof *uv); if (over >= 2) memcpy(part[j], part[j - 1], sizeof *part); continue; }
		on[j] = turn_line(&t, j / hs, 0, width / ws, uv[j]);
		if (on[j] && over >= 2) {
			float s0 = 0, s1 = 1, *c = uv[j]; on[j] = on_map(c, limx, limy, &s0, &s1);
			part[j][0] = c[0] + (c[2] - c[0]) * s0; part[j][1] = c[1] + (c[3] - c[1]) * s0; part[j][2] = c[0] + (c[2] - c[0]) * s1; part[j][3] = c[1] + (c[3] - c[1]) * s1;
		}
		if (on[j]) for (int k = 0; k < 4; k++) { float c = in[j][k]; if (c < lo[k & 1]) lo[k & 1] = c; if (c > hi[k & 1]) hi[k & 1] = c; }
	}
	if (lo[0] > hi[0]) return;
	int same = 1; for (int k = 1; k < i->mapwh * i->mapwh; k++) if (l->plane[k] != l->plane[0]) same = 0;
	if (!i->isbitmap && same) { l->mapx = 64 * i->planew - 1; l->mapy = 64 * i->planeh - 1; }
	int whole_w = i->isbitmap ? i->cellw >> 3 : l->mapx + 1, whole_h = i->isbitmap ? i->cellh >> 3 : l->mapy + 1;
	int cx0 = (int)floor_of(lo[0]) >> 3, cx1 = (int)hi[0] >> 3, cy0 = (int)floor_of(lo[1]) >> 3, cy1 = (int)hi[1] >> 3;
	int lw = 7, lh = (l->n == 4 && !(r->BGON & 12)) ? 7 : 6;
	if (!i->isbitmap && (whole_w > 128 || whole_h > 128)) lh = 6;      /* it has the overview for the rest; two more screens need their memory */
	if (whole_w <= 64 && (cy1 - cy0 >= 64 || whole_h > 64) && lh == 6) { lw = 6; lh = 7; }
	if (l->n != 4) lw = lh = 6;
	while (1 << lw > whole_w) lw--; while (1 << lh > whole_h) lh--;      /* it repeats, and so does the texture: once is enough */
	if (!ring_shape(g, lw, lh, numbers_for(l, g))) return;
	int mw = 1 << lw, mh = 1 << lh;
	/* does it see more than fits? Then the big texture holds what is near, and the overview does for the rest */
	int near0 = y0, near1 = y1, split = 0;
	int m = -1; float least = 1e18f;
	if (!i->isbitmap && (whole_w > mw || whole_h > mh) && (cx1 - cx0 >= mw || cy1 - cy0 >= mh))
		for (int j = y0; j < y1; j++) if (on[j]) { float a = uv[j][2] - uv[j][0], b = uv[j][3] - uv[j][1], d = a * a + b * b; if (d <= least) { least = d; m = j; } }
	if (m >= 0) {
		int nx = (int)(in[m][0] + in[m][2]) >> 4, ny = (int)(in[m][1] + in[m][3]) >> 4;    /* what lies near, and from there to the side where most is seen */
#define AROUND(n, a, b) (((a) < (n) - 192 ? (n) - 192 : (a)) + ((b) > (n) + 192 ? (n) + 192 : (b))) / 2
		if (overview(l, whole_w, whole_h, AROUND(nx, cx0, cx1), AROUND(ny, cy0, cy1))) split = 1;
		else { if (cx1 - cx0 >= mw && whole_w > mw) { cx0 = nx - mw / 2; cx1 = cx0 + mw - 1; } if (cy1 - cy0 >= mh && whole_h > mh) { cy0 = ny - mh / 2; cy1 = cy0 + mh - 1; } }     /* at least what is near is right */
	}
	if (split) {
		float b[4] = { 1e9, 1e9, -1e9, -1e9 }; int up = m, down = m, more = 3;
		for (int j = m; ; ) {                  /* lines join from the nearest one on as long as all of them fit */
			float *c = in[j], n[4] = { fminf(b[0], fminf(c[0], c[2])), fminf(b[1], fminf(c[1], c[3])), fmaxf(b[2], fmaxf(c[0], c[2])), fmaxf(b[3], fmaxf(c[1], c[3])) };
			int fits = on[j] && n[2] - n[0] < mw * 8 - 16 && n[3] - n[1] < mh * 8 - 16;
			if (fits) memcpy(b, n, sizeof b); else if (j == m) break; else more &= j < m ? ~1 : ~2;
			if (j < m || j == m) { if (fits) up = j; } if (j >= m && fits) down = j;
			if (up <= y0) more &= ~1; if (down >= y1 - 1) more &= ~2;
			if (!more) break;
			j = more == 3 ? (m - up <= down - m ? up - 1 : down + 1) : more & 1 ? up - 1 : down + 1;
		}
		if (b[0] > b[2]) near0 = near1 = y0;
		else { near0 = up; near1 = down + 1; cx0 = (int)floor_of(b[0]) >> 3; cx1 = (int)floor_of(b[2]) >> 3; cy0 = (int)floor_of(b[1]) >> 3; cy1 = (int)floor_of(b[3]) >> 3; }
	}
	/* the map repeats: when it fits, all of it is there and the texture repeats with it */
	if (cx1 - cx0 >= mw) { int c = whole_w <= mw ? 0 : (cx0 + cx1 - mw) / 2; cx0 = c; cx1 = c + mw - 1; }
	if (cy1 - cy0 >= mh) { int c = whole_h <= mh ? 0 : cy1 - mh; cy0 = c; cy1 = c + mh - 1; }
	const int near = near0 < near1 ? fill(l, g, cx0, cy0, cx1, cy1) : 1; if (!near) return;
	if (l->split && split_holes) { no_split = frame_no + 3600; no_split_for = split_format(l); draw_turning(l, r, y0, y1, which); return; }
#define STRIP(j, ...) do { float u_[8]; if (split && ((j) < near0 || (j) >= near1)) { for (int k_ = 0; k_ < 8; k_++) u_[k_] = q[k_] * 0.25f; strip(l, ring + 5, 0, __VA_ARGS__, u_); } else if (near == 1) strip(l, g, 0, __VA_ARGS__, q); } while (0)
	for (int k = 0; k < see.n; k++) {
		Rect a = see.r[k];
		if (flat && over < 2) {
			float q[8], s0 = a.x0 / ws, s1 = a.x1 / ws, w[4]; const int cut[4] = { a.y0, near0, near1, a.y1 };
			for (int c = 0; c < 3; c++) {
				int from = cut[c] < a.y0 ? a.y0 : cut[c], to = cut[c + 1] > a.y1 ? a.y1 : cut[c + 1];
				if (from >= to) continue;
				turn_line(&t, (float)from / hs, s0, s1, w); memcpy(q, w, 16);
				turn_line(&t, (float)to / hs, s0, s1, w); memcpy(q + 4, w, 16);
				STRIP(from, a.x0, from, a.x1, to);
			}
			continue;
		}
		for (int j = a.y0, e_; j < a.y1; j = e_) {
			e_ = hs == 2 && !(j & 1) && j + 1 < a.y1 && (j + 1 < near0 || j >= near0) && (j + 1 < near1 || j >= near1) ? j + 2 : j + 1;
			if (!on[j]) continue;
			float w = width, s0 = a.x0 / w, s1 = a.x1 / w, *c = uv[j], du = c[2] - c[0], dv = c[3] - c[1];
			if (over >= 2 && !on_map(c, limx, limy, &s0, &s1)) continue;      /* only where the map is */
			float q[8] = { c[0] + du * s0, c[1] + dv * s0, c[0] + du * s1, c[1] + dv * s1 };
			q[4] = q[0]; q[5] = q[1]; q[6] = q[2]; q[7] = q[3];
			if (e_ < a.y1 && on[e_] && over < 2 && (video_filter & 1)) {
				float *e = uv[e_]; q[4] = e[0] + (e[2] - e[0]) * s0; q[5] = e[1] + (e[3] - e[1]) * s0; q[6] = e[0] + (e[2] - e[0]) * s1; q[7] = e[1] + (e[3] - e[1]) * s1;
			}
			STRIP(j, s0 * w, j, s1 * w, e_);
		}
	}
}

/* ---- the registers of the screens */
static void read_map(Layer *l, const Vdp2 *r, void FASTCALL (*addr)(vdp2draw_struct *, int, Vdp2 *)) {
	vdp2draw_struct *i = &l->i;
	for (int k = 0; k < i->mapwh * i->mapwh; k++) { addr(i, k, (Vdp2 *)r); l->plane[k] = i->addr; }
	l->mapx = i->mapwh * i->planew * 64 - 1; l->mapy = i->mapwh * i->planeh * 64 - 1;
}
static void screens(const Vdp2 *r, int y0, int y1, int band) {
	static Layer L; Layer *l = &L; vdp2draw_struct *i = &l->i;
	static const u8 rank[5] = { R_NBG0, R_NBG1, R_NBG2, R_NBG3, R_RBG0 };
	int on = r->BGON & 0x3F;
	for (int n = 4; n >= 0; n--) {
		int turning = n == 4 || (n == 0 && (on & 0x20));
		if (!(on >> n & 1) && !(n == 0 && (on & 0x20))) continue;
		if ((n == 1 && (on & 1) && (r->CHCTLA >> 4 & 7) == 4) || (n == 2 && (on & 1) && (r->CHCTLA >> 4 & 7) >= 2) || (n == 3 && (on & 2) && (r->CHCTLA >> 12 & 3) >= 2)) continue;
		if (n == 3 && (on & 1) && (r->CHCTLA >> 4 & 7) == 4) continue;
		memset(l, 0, sizeof *l);
		l->n = n; l->rank = rank[n];
		int prio = n == 0 ? r->PRINA : n == 1 ? r->PRINA >> 8 : n == 2 ? r->PRINB : n == 3 ? r->PRINB >> 8 : r->PRIR;
		l->prio = prio & 7; i->priority = l->prio;
		i->specialprimode = r->SFPRMD >> (n * 2) & 3;
		if (!l->prio && !i->specialprimode) continue;
		i->transparencyenable = !(r->BGON >> (8 + n) & 1);
		i->specialcolormode = r->SFCCMD >> (n * 2) & 3;
		l->cc = r->CCCTL >> n & 1; l->add = r->CCCTL >> 8 & 1;
		int ratio = n == 0 ? r->CCRNA : n == 1 ? r->CCRNA >> 8 : n == 2 ? r->CCRNB : n == 3 ? r->CCRNB >> 8 : r->CCRR;
		l->ratio = 255 - (ratio & 31) * 255 / 32;
		l->colors = offset_of(r, n, &l->tint);
		if ((l->lined = l->cc && (r->LNCLEN >> n & 1))) {
			if (r->CCCTL & 0x200) l->ratio = 255 - (r->CCRLB & 31) * 255 / 32;
			read_lines(r, n);
		}
		i->coloroffset = n == 4 ? (r->CRAOFB & 7) << 8 : (r->CRAOFA >> (n * 4) & 7) << 8;
		i->wctl = n == 0 ? r->WCTLA : n == 1 ? r->WCTLA >> 8 : n == 2 ? r->WCTLB : n == 3 ? r->WCTLB >> 8 : r->WCTLC;
		i->wctl &= 0xFF;
		i->coordincx = i->coordincy = 1;
		int which = n == 0 ? 1 : (r->RPMD & 3) == 1;
		if (n < 2) {
			int c = r->CHCTLA >> (n * 8);
			i->colornumber = c >> 4 & (n ? 3 : 7);
			if ((i->isbitmap = c & 2)) {
				i->isbitmap = 1; ReadBitmapSize(i, c >> 2, 3);
				i->charaddr = turning ? (r->MPOFR & 0x70) * 0x2000 : (r->MPOFN >> (n * 4) & 7) * 0x20000;
				i->paladdr = (r->BMPNA >> (n * 8) & 7) << 8; i->mapwh = 0;
			} else {
				i->mapwh = turning ? 4 : 2; ReadPlaneSize(i, turning ? r->PLSZ >> 12 : r->PLSZ >> (n * 2)); ReadPatternData(i, n ? r->PNCN1 : r->PNCN0, c & 1);
				read_map(l, r, turning ? (void *)Vdp2ParameterBPlaneAddr : n ? (void *)Vdp2NBG1PlaneAddr : (void *)Vdp2NBG0PlaneAddr);
			}
			i->x = (n ? r->SCXIN1 : r->SCXIN0) & 0x7FF; i->y = (n ? r->SCYIN1 : r->SCYIN0) & 0x7FF;
			i->coordincx = ((n ? r->ZMXN1.all : r->ZMXN0.all) & 0x7FF00) * (1 / 65536.0f);
			i->coordincy = ((n ? r->ZMYN1.all : r->ZMYN0.all) & 0x7FF00) * (1 / 65536.0f);
			int s = r->SCRCTL >> (n * 8);
			ReadLineScrollData(i, s & 0xFF, n ? r->LSTA1.all : r->LSTA0.all);
			if (s & 1) {
				int both = (r->SCRCTL & 0x101) == 0x101;
				i->isverticalscroll = 1; i->verticalscrolltbl = ((r->VCSTA.all & 0x7FFFE) << 1) + (both && n ? 4 : 0); i->verticalscrollinc = both ? 8 : 4;
			}
		} else if (n < 4) {
			i->colornumber = r->CHCTLB >> (n == 2 ? 1 : 5) & 1;
			i->mapwh = 2; ReadPlaneSize(i, r->PLSZ >> (n * 2)); ReadPatternData(i, n == 2 ? r->PNCN2 : r->PNCN3, r->CHCTLB >> (n == 2 ? 0 : 4) & 1);
			read_map(l, r, n == 2 ? (void *)Vdp2NBG2PlaneAddr : (void *)Vdp2NBG3PlaneAddr);
			i->x = (n == 2 ? r->SCXN2 : r->SCXN3) & 0x7FF; i->y = (n == 2 ? r->SCYN2 : r->SCYN3) & 0x7FF;
		} else {
			i->colornumber = r->CHCTLB >> 12 & 7;
			if (r->CHCTLB & 0x200) {
				i->isbitmap = 1; ReadBitmapSize(i, r->CHCTLB >> 10, 1);
				i->charaddr = which ? (r->MPOFR & 0x70) * 0x2000 : (r->MPOFR & 7) * 0x20000; i->paladdr = (r->BMPNB & 7) << 8;
			} else {
				i->mapwh = 4; ReadPlaneSize(i, r->PLSZ >> (which ? 12 : 8)); ReadPatternData(i, r->PNCR, r->CHCTLB >> 8 & 1);
				read_map(l, r, which ? (void *)Vdp2ParameterBPlaneAddr : (void *)Vdp2ParameterAPlaneAddr);
			}
		}
		if (turning) draw_turning(l, r, y0, y1, which); else draw_scroll(l, r, y0, y1, band);
	}
}
static void back_screen(const Vdp2 *r, int y0, int y1) {
	u32 a = ((r->BKTAU & 7) << 16 | r->BKTAL) << 1;
	Head h = head(OP, 0, 0, 0, 0, 0);
	int step = r->BKTAU & 0x8000 ? 2 : 0;
	for (int y = y0, e; y < y1; y = e) {
		u32 c = vram16(a + y * step) & 0x7FFF;
		for (e = y + 1; e < y1 && (!step || (vram16(a + e * step) & 0x7FFF) == c); e++) ;
		u32 k = 0xFF000000 | with_offset(r, 5, c); if (!(k & 0xFFFFFF)) continue;
		rect(OP, &h, 0, y, width, e, 0.5f, 0, 0, 0, 0, k, 0);
	}
}
/* A circle that opens: all screens and the sprites have the same window. Then all is drawn whole, and what lies outside gets
 * the colour of the back once more, on top. Sprites cannot be cut otherwise */
static void cover(const Vdp2 *r, int y0, int y1) {
	const int w = r->WCTLC >> 8 & 0x8F, ctl[5] = { r->WCTLA & 0x8F, r->WCTLA >> 8 & 0x8F, r->WCTLB & 0x8F, r->WCTLB >> 8 & 0x8F, r->WCTLC & 0x8F };
	const int prio[5] = { r->PRINA & 7, r->PRINA >> 8 & 7, r->PRINB & 7, r->PRINB >> 8 & 7, r->PRIR & 7 };
	covered = -1; if (!(w & 0x0A)) return;
	for (int k = 0; k < 5; k++) if (r->BGON >> k & 1 && (prio[k] || r->SFPRMD) && ctl[k] != w) return;
	static Region g; region(&g, r, w, y0, y1); if (g.n < 2) return;
	outside = 1; region(&g, r, w, y0, y1); outside = 0;
	const u32 a = ((r->BKTAU & 7) << 16 | r->BKTAL) << 1; const int step = r->BKTAU & 0x8000 ? 2 : 0; const Head h = head(OP, 0, 0, 0, 0, 0);
	for (int k = 0; k < g.n; k++) { const Rect *q = g.r + k; rect(OP, &h, q->x0, q->y0, q->x1, q->y1, 65, 0, 0, 0, 0, 0xFF000000 | with_offset(r, 5, vram16(a + q->y0 * step) & 0x7FFF), 0); }
	covered = w;
}

/* ---- VDP1: textures of sprites, kept in a ring */
typedef struct {
	u32 key[3]; u32 mem, size; u16 time, used; u16 next; u8 lw, lh, kind, prio, cc, shadow, msb, live, bank;
	u16 numbers; u16 made, before, after; u8 old;          /* versions: when it was made for the frame buffer, the one before, the one after; old: no longer found by its key */
} Tex;                                        /* kind: like squares; prio, cc: numbers of the registers */
#define TEXS 2048
static Tex tex[TEXS]; static u16 tex_hash[512], tex_first, tex_count, tex_free[TEXS], tex_frees;
static struct { u16 t; } fifo[TEXS]; static u32 ring_at;

static void tex_unlink(int t) {
	Tex *x = tex + t; u16 *p = &tex_hash[(x->key[0] ^ x->key[0] >> 9 ^ x->key[1] ^ x->key[2] * 7) & 511];
	while (*p != t) p = &tex[*p].next;
	*p = x->next; x->old = 1;
}
static void tex_drop(int t) { if (!tex[t].old) tex_unlink(t); tex[t].live = 0; tex_free[tex_frees++] = t; }
/* The VDP1 has read its textures when it is done, a program may write the next ones to the same place while the picture is
 * still shown. Here they are read when that is made. So what has just been written is made into a texture at once, as a new
 * version, and a picture takes the one from before it was plotted, that was at tex_front. tex_now: do so */
static int tex_front, tex_now, tex_stale;
static void tex_clear(void) {
	memset(tex_hash, 0xFF, sizeof tex_hash); memset(tex, 0, sizeof tex);
	for (int i = 0; i < TEXS; i++) tex_free[i] = i;
	tex_frees = TEXS; tex_first = tex_count = 0; ring_at = 0;
}
/* The queue is sorted by place, from ring_at on and around. The oldest make room; what this or the last picture shows is stepped over */
static void tex_pass(void) { fifo[(tex_first + tex_count) % TEXS] = fifo[tex_first]; tex_first = (tex_first + 1) % TEXS; }
static u32 tex_room(u32 size) {
	for (int rounds = 0; ; ) {
		if (ring_at + size > ring_size) {
			if (++rounds > 1) return ~0u;
			for (int n = tex_count; n-- && tex[fifo[tex_first].t].mem >= ring_at; ) tex_pass();
			ring_at = 0;
		}
		if (!tex_count) return ring_at;
		int t = fifo[tex_first].t; Tex *x = tex + t;
		if (x->mem >= ring_at + size || x->mem + x->size <= ring_at) return ring_at;
		if ((u16)(frame_no - x->used) < 2) { ring_at = x->mem + x->size; tex_pass(); continue; }
		tex_drop(t); tex_first = (tex_first + 1) % TEXS; tex_count--;
	}
}

static int sprite_offset, sprite_colors, sprite_type, sprite_rgb;     /* of the picture that is made */
typedef struct { u16 color, index; u8 prio, cc, shadow, msb, rgb; } Pixel;
static Pixel decode_new(u32 p) {              /* a value in the frame buffer */
	Pixel o = { 0 };
	if (!p) return o;
	if ((p & 0x8000) && sprite_rgb) { o.color = rgb(sprite_colors, p); o.rgb = 1; return o; }
	spritepixelinfo_struct s; u16 c = p;
	Vdp1GetSpritePixelInfo(sprite_type, &c, &s);
	int n = (c + sprite_offset) & 0x7FF;
	o.index = n; o.prio = s.priority; o.cc = s.colorcalc; o.shadow = s.normalshadow; o.msb = color_msb[n];
	o.color = s.normalshadow ? 0x8000 : colors[sprite_colors][n];
	return o;
}
static struct { u32 key; Pixel is; } decoded[256]; static u32 decoded_in = 1;     /* few values, asked for again and again */
static inline const Pixel *decode_(u32 p) {
	const u32 k = (p & 0xFFFF) | decoded_in << 16; int n = (p ^ p >> 8) & 255;
	if (decoded[n].key != k) { decoded[n].is = decode_new(p); decoded[n].key = k; }
	return &decoded[n].is;
}
#define decode(p) (*decode_(p))
static inline u32 v1(u32 a) { return __builtin_bswap16(*(u16 *)(Vdp1Ram + (a & 0x7FFFE))); }

#ifdef STATS
int video_again_vram, video_again_color, video_new;
#endif
static u16 rows[8][520] __attribute__((aligned(32)));
int video_lost;
/* when a colour of a sprite changed last; many sprites share a table, it is looked at once in a picture */
static u32 newest_color_of(int mode, u32 colr, int narrow) {
	static struct { u32 in; u16 colr; u8 mode; u16 time; } kept[128];
	const int k = (colr ^ colr >> 7 ^ mode << 4) & 127;
	if (kept[k].in == decoded_in && kept[k].colr == colr && kept[k].mode == mode) return kept[k].time;
	u32 time = 0;
#define LATER(t) do { u32 t_ = (t); if (t_ > time) time = t_; } while (0)
	if (mode == 0) LATER(colors_time[sprite_colors][decode(colr | 1).index >> 4]);
	else if (mode == 1) for (int b = 0; b < 16; b++) {     /* a table of 16 values, those from the colour RAM count */
		u32 v = v1((colr << 3) + b * 2); if (narrow) v &= 0xFF;
		if (v) { const Pixel *d = &decode(v); LATER(d->rgb ? offset_time[sprite_colors] : color_time[sprite_colors][d->index & 2047]); }
	} else {                                       /* the 4, 8 or 16 lines of colours it uses */
		static const u16 mask[5] = { 0, 0, 0xFFC0, 0xFF80, 0xFF00 }, lines[5] = { 0, 0, 4, 8, 16 };
		for (int b = 0; b < lines[mode]; b++) LATER(colors_time[sprite_colors][decode((colr & mask[mode]) | b << 4 | 1).index >> 4]);
	}
	kept[k].in = decoded_in; kept[k].colr = colr; kept[k].mode = mode; kept[k].time = time;
	return time;
}
/* Sprites of 256 colours whose colours keep changing: like the screens they become textures of numbers, and the PowerVR looks
 * the colours up. group: which 256; -1: these are not in a row. Priority and the rest are those of the first colour, as in a texture
 * of colours; number 254 may be the shadow and stays clear then */
static u32 changing[3][8];                    /* until this picture */
static int group_shadow;
static int group_of(u32 colr) {               /* 0 for a frame buffer of 8 bits */
	static struct { u32 in; u16 colr; s8 group, shadow; } kept[16];
	const int k = colr >> 8 & 15; colr &= 0xFF00;
	if (kept[k].in == decoded_in && kept[k].colr == colr) { group_shadow = kept[k].shadow; return kept[k].group; }
	const Pixel a = decode(colr | 1); const int first = a.index - 1; int group = first & 255 ? -1 : first >> 8, shadow = 0;
	for (int i = 0x11; i < 256 && group >= 0; i += i == 0xF1 ? 13 : 0x10) {     /* the last one: 254 */
		const Pixel b = decode(colr | i);
		if (b.index != first + i || (b.shadow && i != 254) || b.rgb) group = -1;
		shadow = b.shadow;
	}
	if (a.shadow || a.rgb) group = -1;
	kept[k].in = decoded_in; kept[k].colr = colr; kept[k].group = group; kept[k].shadow = group_shadow = shadow;
	return group;
}
/* Sprites of 16 colours become textures of numbers too. Many programs draw the same picture with ever other colours: a landscape gets
 * paler with the distance, a car takes the light of the road, all of it is faded in. Only 16 colours are new then */
#define LUTS 512
static struct Lut { u32 serial; u16 at, time, made, next, raw[16]; } lut[LUTS]; static u16 lut_head[128], lut_turn; static u32 lut_serial;      /* tables in the memory of the VDP1; made: as in a texture */
static void lut_clear(void) { memset(lut_head, 0xFF, sizeof lut_head); memset(lut, 0, sizeof lut); lut_turn = 0; }
static struct Lut *lut_of(u32 colr) {
	u16 *head = lut_head + ((colr ^ colr >> 7) & 127); int k = *head; u16 now[16];
	const u32 a = colr << 3 & 0x7FFFF; const int w = vdp1_time[a >> 7];
	while (k != 0xFFFF && lut[k].at != colr) k = lut[k].next;
	if (k != 0xFFFF) {
		if (!tex_now) for (int o = k; lut[k].made > tex_front; k = o) {      /* that is for the next picture */
			do o = lut[o].next; while (o != 0xFFFF && lut[o].at != colr);
			if (o == 0xFFFF) break;
		}
		if (w < lut[k].time || (!tex_now && w >= tex_front)) return lut + k;
	}
	for (int i = 0; i < 16; i++) now[i] = v1(a + i * 2);
	if (k != 0xFFFF) {
		if (!memcmp(lut[k].raw, now, 32)) { lut[k].time = video_now + 1; return lut + k; }
		if (!tex_now) goto fill;
	}
	k = lut_turn; lut_turn = (k + 1) % LUTS;
	if (lut[k].serial) { u16 *p = lut_head + ((lut[k].at ^ lut[k].at >> 7) & 127); while (*p != k) p = &lut[*p].next; *p = lut[k].next; }
	lut[k].at = colr; lut[k].made = tex_now ? video_now + 1 : 0; lut[k].next = *head; *head = k;
fill:
	memcpy(lut[k].raw, now, 32); lut[k].time = video_now + 1; lut[k].serial = ++lut_serial;
	return lut + k;
}
static int set_new(void) {                    /* where the next set goes, -1: all are in use */
	int best = -1, more = -1;
	if (set_limit && frame_no >= set_short) set_limit = 0;
	const int limit = set_short > frame_no ? set_limit : 4;
	for (int q = 3; q >= 0 && __builtin_popcount(set_quarters) > limit; q--) if (set_quarters >> q & 1 && set_idle(q)) set_release(q);
	for (int k = 0; k < 64; k++) if (set_quarters >> (k >> 4) & 1) { if (!set[k].k0) return k; if (set[k].used != frame_no && (best < 0 || set[k].used < set[best].used)) best = k; }
	if (best >= 0 && frame_no - set[best].used > 2) return best;
	if (__builtin_popcount(set_quarters) < limit) for (int q = 0; q < 4; q++) if (!(set_quarters >> q & 1) && (!bank[q].key || frame_no - bank[q].used > 60)) more = q;
	if (more < 0) return best;
	set_quarters |= 1 << more; bank[more].key = 0; memset(set + more * 16, 0, sizeof(struct Set) * 16);
	return more * 16;
}
static __attribute__((noinline)) int set_for(const vdp1cmd_struct *c, int mode, int narrow) {
	const int spd = c->CMDPMOD & 0x40, ends = !(c->CMDPMOD & 0x80); const u32 colr = mode ? c->CMDCOLR : c->CMDCOLR & 0xFFF0;
	const struct Lut *l = mode ? lut_of(colr) : NULL;
	if (tex_now) return 0;
	const u32 k1 = l ? l->serial : 0, k0 = colr | mode << 16 | (spd != 0) << 17 | ends << 18 | narrow << 19 | sprite_colors << 20 | sprite_type << 22 | sprite_rgb << 26 | sprite_offset >> 8 << 27 | 1u << 31;
	u8 *at = set_at + ((k0 ^ k0 >> 7 ^ k0 >> 20 ^ k1 * 5) & 255); int k = *at;
	if (set[k].k0 != k0 || set[k].k1 != k1) {
		for (k = 0; k < 64 && (set[k].k0 != k0 || set[k].k1 != k1); k++) ;
		if (k == 64) { if ((k = set_new()) < 0) return -1; set[k].k0 = k0; set[k].k1 = k1; set[k].time = 0; set[k].used = 0; }
		*at = k;
	}
	struct Set *t = set + k; if (t->used == frame_no) return k;
	t->used = frame_no;
	if (t->time) {
		int newest = offset_time[sprite_colors]; for (int g = 0; g < 8; g++) if (t->groups >> g & 1 && big_time[sprite_colors][g] > newest) newest = big_time[sprite_colors][g];
		if (newest < t->time || (!mode && offset_time[sprite_colors] < t->time && colors_time[sprite_colors][decode(colr | 1).index >> 4] < t->time)) return k;
	}
	u16 *to = pal_want + k * 16; Pixel first = { 0 }; int got = 0, seen = 0; t->groups = 0;
	for (int i = 0; i < 16; i++) {
		u32 v = l ? l->raw[i] : colr | i; if (narrow) v &= 0xFF;
		const Pixel q = decode(v); to[i] = q.color; if (v && !q.rgb) t->groups |= 1 << (q.index >> 8);
		if (i && q.color && !got) { first = q; got = 1; }
	}
	if (!mode && first.color) first.shadow = decode(colr | 14).shadow;
	if (!spd) to[0] = 0; if (ends) to[15] = 0;
	for (int i = 0; i < 16; i++) seen |= (to[i] >> 15) << i;
	t->seen = seen; t->prio = first.prio; t->cc = first.cc; t->shadow = first.shadow; t->msb = first.msb; t->time = video_now + 1;
	return k;
}
/* The numbers, two dots in a byte. What ends a line is number 15, which is clear then, and so is what follows */
static void half_numbers_of(Tex *t, u32 src, int w, int h, int ends) {
	static u32 row[8][66]; static u16 pair[256]; if (!pair[0]) for (int i = 0; i < 256; i++) pair[i] = 1 << (i >> 4) | 1 << (i & 15);
	const int cw = 1 << (t->lw - 3), high = 1 << (t->lh - 3), cols = (w >> 3) + 1, words = w >> 3; u32 used = 0;
	for (int by = 0; by < high && by * 8 <= h; by++) {
		for (int y = 0; y < 8; y++) {
			const int sy = by * 8 + y; u32 *o = row[y];
			if (sy >= h) { if (sy == h) memcpy(o, row[(y - 1) & 7], (words + 1) * 4); else memset(o, ends ? 0xFF : 0, (words + 1) * 4); continue; }
			int x = 0, end = 0;
			for (; x < words; x++) {
				u32 v = *(const u32 *)(Vdp1Ram + ((src + sy * words * 4 + x * 4) & 0x7FFFC));
				if (ends && ((~v - 0x11111111) & v & 0x88888888)) for (int k = 4; k < 36; k += 8) for (int half = 0; half < 2 && end < 2; half++) {
					const int bit = k - half * 4;
					if ((v >> bit & 15) == 15 && ++end == 2) { if (!half) v |= 15u << (bit - 4); if (k < 28) v |= ~0u << (k + 4); }
				}
				o[x] = v; used |= pair[v & 255] | pair[v >> 8 & 255] | pair[v >> 16 & 255] | pair[v >> 24];
				if (end == 2) { x++; break; }
			}
			if (x < words) { used |= 1 << 15; memset(o + x, 0xFF, (words - x) * 4); }
			o[words] = (ends ? 0xFFFFFF0F : 0) | (o[words - 1] >> 24 & 15) << 4;      /* the last dot once more */
		}
		for (int bx = 0; bx < cols && bx < cw; bx++) {
			u32 *q = (u32 *)(0xE0000000 | ((0x11000000 + ring_mem + t->mem + (place(bx, by, t->lw - 3, t->lh - 3) << 5)) & 0x03FFFFE0));
			for (int k = 0; k < 8; k += 4) {
				const u32 a = row[k][bx], b = row[k + 1][bx], c = row[k + 2][bx], d = row[k + 3][bx];
				const u32 e = (a >> 4 & 0x0F0F0F0F) | (b & 0xF0F0F0F0), f = (a & 0x0F0F0F0F) | (b & 0x0F0F0F0F) << 4, g = (c >> 4 & 0x0F0F0F0F) | (d & 0xF0F0F0F0), i = (c & 0x0F0F0F0F) | (d & 0x0F0F0F0F) << 4;
#define ONE(n) ((e >> (n) & 255) | (f >> (n) & 255) << 8 | (g >> (n) & 255) << 16 | (i >> (n) & 255) << 24)
				q[k >> 1] = ONE(0); q[(k >> 1) + 1] = ONE(8); q[(k >> 1) + 4] = ONE(16); q[(k >> 1) + 5] = ONE(24);
#undef ONE
			}
			__asm__("pref @%0" : : "r"(q) : "memory");
		}
	}
	t->numbers = used;
}
static u8 number_rows[8][520] __attribute__((aligned(32)));
static void put_number_lines(u32 to, int x) {
	u32 *q = (u32 *)(0xE0000000 | ((0x11000000 + to) & 0x03FFFFE0));
	for (int k = 0; k < 4; k++) {
		const u8 (*l)[520] = (const u8 (*)[520])number_rows + (k & 1) * 4; const int at = x + (k & 2) * 2;
#define FOUR(i, y, d) do { const u32 A = *(const u16 *)(l[y] + at + d), B = *(const u16 *)(l[y + 1] + at + d); q[i] = (A & 255) | (B & 255) << 8 | (A >> 8) << 16 | (B >> 8) << 24; } while (0)
		FOUR(0, 0, 0); FOUR(1, 2, 0); FOUR(2, 0, 2); FOUR(3, 2, 2);
#undef FOUR
		q += 4; if (k & 1) __asm__("pref @%0" : : "r"(q - 8) : "memory");
	}
}
static void numbers_of(Tex *t, u32 src, int w, int h, int ends, int shadow) {
	const int cw = 1 << (t->lw - 3), rows_ = (h + 7) >> 3, high = 1 << (t->lh - 3), cols = (w >> 3) + 1; u32 any = 0, hole = 0;
	for (int by = 0; by < high && by < rows_ + !(h & 7); by++) {
		for (int y = 0; y < 8; y++) {
			const int sy = by * 8 + y; u8 *o = number_rows[y];
			if (sy >= h) { if (sy == h && y) memcpy(o, number_rows[y - 1], w + 8); else if (sy == h) { memset(o, 0, w + 8); } else memset(o, 0, w + 8); continue; }
			const u8 *s = Vdp1Ram + ((src + sy * w) & 0x7FFFF); int x = 0;
			for (; x < w; x += 4) { const u32 v = *(const u32 *)(s + x); if (ends && HAS_ZERO(~v)) break; *(u32 *)(o + x) = v; any |= v; hole |= HAS_ZERO(v); }
			if (x < w) {
				int end = 0;
				for (; x < w; x++) { int b = s[x]; if (b == 255) { b = 0; if (++end == 2) break; } o[x] = b; any |= b; hole |= !b; }
				if (x < w) { hole = 1; memset(o + x, 0, w - x); }
			}
			if (shadow) for (int i = 0; i < w; i += 4) if (HAS_ZERO(*(u32 *)(o + i) ^ 0xFEFEFEFE)) { for (int k = i; k < i + 4; k++) if (o[k] == 254) o[k] = 0; hole = 1; }
			memset(o + w, 0, 8); o[w] = o[w - 1];
		}
		for (int bx = 0; bx < cols && bx < cw; bx++) put_number_lines(ring_mem + t->mem + (place(bx, by, t->lw - 3, t->lh - 3) << 6), bx * 8);
	}
	t->kind = !any ? 0 : hole ? 1 : 2;
}
/* Eight lines of a figure in 16 bits, square by square and two dots at once: from the memory of the VDP1 in the order of the texture. 0: the mark for the end of a
 * line is in there */
static __attribute__((noinline)) int squares_16(const Tex *t, int by, const u8 *s, u32 bytes, int spd, int ends, u32 *any, u32 *all) {
	static u32 q[32] __attribute__((aligned(32))); const u32 on = 0x80008000, five = 0x001F001F; const int cols = bytes >> 4;
	for (int bx = 0; bx < cols; bx++, s += 16) {
		const u8 *line = s; u32 full = on;
		for (int y = 0; y < 8; y += 2, line += 2 * bytes) {
			const u32 *a = (const u32 *)line, *b = (const u32 *)(line + bytes); u32 *w = q + ((y & 2) | (y & 4) << 1);
			__builtin_prefetch(a + 8); __builtin_prefetch(b + 8);
			for (int x = 0; x < 2; x++, w += 16 - 8) for (int k = 0; k < 2; k++, w += 4) {
				u32 c = *a++, d = *b++, e = c << 16 | c >> 16, f = d << 16 | d >> 16, t;
				__asm__("xtrct %1,%0" : "+r"(f) : "r"(c)); __asm__("xtrct %1,%0" : "+r"(d) : "r"(e));      /* the left two, the right two */
				f = __builtin_bswap32(f); d = __builtin_bswap32(d);
				t = (f ^ f >> 10) & five; f ^= t; f ^= t << 10; t = (d ^ d >> 10) & five; d ^= t; d ^= t << 10;      /* red and blue change places */
				full &= f; full &= d; w[0] = f; w[1] = d;
			}
		}
		if (full == on) *any |= on;
		else {
			if (ends) for (int k = 0; k < 32; k++) if ((q[k] & 0xFFFF) == 0x7FFF || q[k] >> 16 == 0x7FFF) return 0;
			if (spd) { for (int k = 0; k < 32; k++) q[k] |= on; *any |= on; }
			else { *all = 0; for (int k = 0; k < 32; k++) { const u32 c = q[k] & (q[k] >> 15 & 0x00010001) * 0xFFFF; q[k] = c; *any |= c; } }
		}
		put_square(ring_mem + t->mem + (place(bx, by, t->lw - 3, t->lh - 3) << 7), (const u16 *)q);
	}
	if (cols < 1 << (t->lw - 3)) {            /* the last dots once more, beside the figure */
		memset(q, 0, sizeof q);
		for (int y = 0; y < 8; y++) {
			u32 c = __builtin_bswap16(*(const u16 *)(s + y * bytes - 2)); if (!(c & 0x8000)) c = spd ? c | 0x8000 : 0;
			q[(y & 2) | (y & 4) << 1] |= ((c & 0x83E0) | (c & 31) << 10 | (c >> 10 & 31)) << (y & 1) * 16;
		}
		put_square(ring_mem + t->mem + (place(cols, by, t->lw - 3, t->lh - 3) << 7), (const u16 *)q);
	}
	return 1;
}

static inline __attribute__((always_inline)) Tex *texture_with(const vdp1cmd_struct *c, int w, int h, int sixteen) {      /* the last: only the numbers of 16 colours */
	int mode = c->CMDPMOD >> 3 & 7, narrow = Vdp1Regs->TVMR & 1;
	u32 bytes = mode < 2 ? w >> 1 : mode < 5 ? w : w * 2, src = c->CMDSRCA << 3;
	u32 k0 = c->CMDSRCA | (u32)c->CMDSIZE << 16, k1 = c->CMDCOLR | (u32)(c->CMDPMOD & 0xF8) << 16, k2 = sprite_offset | sprite_colors << 12 | sprite_type << 16 | sprite_rgb << 20 | narrow << 21;
	const u32 colr = narrow ? 0 : c->CMDCOLR & 0xFF00;
	int group = -1, table = -1;
	if (mode == 4 && !(c->CMDPMOD & 0x40) && (group = group_of(colr)) >= 0 && changing[sprite_colors][group] > frame_no) table = bank_with(sprite_colors, group, 1);
	if (table >= 0) k2 |= 1 << 22;
	if (sixteen) k1 = c->CMDPMOD & 0x80, k2 = 1 << 23;
	else if (mode > 4) k1 = (u32)(c->CMDPMOD & 0xF8) << 16, k2 = !sprite_colors ? 0 : (offset_now[sprite_colors][0] & 511) | (offset_now[sprite_colors][1] & 511) << 9 | (offset_now[sprite_colors][2] & 511) << 18;
	/* that was one with its colours in it: the number of a colour means nothing there, but may be another each time. What is added to them counts */
	u16 *p = &tex_hash[(k0 ^ k0 >> 9 ^ k1 ^ k2 * 7) & 511];
	Tex *t = NULL;
	for (int i = *p; i != 0xFFFF; i = tex[i].next) if (tex[i].key[0] == k0 && tex[i].key[1] == k1 && tex[i].key[2] == k2) { t = tex + i; break; }
	if (t && !tex_now) while (t->made > tex_front) {      /* that is for the next picture */
		Tex *o = tex + t->before;
		if (t->before == 0xFFFF || !o->live || !o->old || o->after != t - tex || o->key[0] != k0 || o->key[1] != k1 || o->key[2] != k2) break;
		t = o;
	}
	u16 before = 0xFFFF;
	if (t) {
		int stale = 0, late = 0;
		if (vdp1_last >= t->time) {
			for (u32 a = src >> 7, e = (src + bytes * h - 1) >> 7; a <= e && !stale; a++) { const int w = vdp1_time[a & 4095]; if (w >= tex_front) late = 1; else stale = w >= t->time; }
			if (mode == 1 && !stale && !sixteen) { const int w = vdp1_time[(c->CMDCOLR << 3 & 0x7FFFF) >> 7]; if (w >= tex_front) late = 1; else stale = w >= t->time; }
		}
		if (tex_now) {
			t->used = frame_no; if (!stale) return t;
			before = t - tex; t = NULL;
		} else if (tex_stale = stale, t->old || (late && !stale)) { t->used = frame_no; if (table >= 0) t->bank = table; return t; }
	}
	if (t) {
		int stale = tex_stale;
#ifdef STATS
		int why = 0;
#endif
		if (table >= 0) {
			t->used = frame_no; t->bank = table;
			if (!stale) { const Pixel *q = &decode(colr | 1); t->prio = q->prio; t->cc = q->cc; t->msb = q->msb; return t; }
		} else if (!stale && mode < 5 && !sixteen) {
			stale = newest_color_of(mode, c->CMDCOLR, narrow) >= t->time;
			if (stale && group >= 0) changing[sprite_colors][group] = frame_no + 600;       /* from the next picture on */
		}
		t->used = frame_no;
#ifdef STATS
		if (stale) { for (u32 a = src >> 7, e = (src + bytes * h - 1) >> 7; a <= e && !why; a++) why = vdp1_time[a & 4095] >= t->time; video_again_vram += why; video_again_color += !why; }
#endif
		if (!stale) return t;
	} else {
		if (!tex_frees) {
			int o, left = tex_count;              /* what is shown is stepped over: figures made of hundreds of small squares fill the list */
			while ((u16)(frame_no - tex[o = fifo[tex_first].t].used) < 2) { if (!--left) { video_lost++; return NULL; } ring_at = tex[o].mem + tex[o].size; tex_pass(); }
			tex_drop(o); tex_first = (tex_first + 1) % TEXS; tex_count--;
		}
#ifdef STATS
		video_new++;
#endif
		int lw = 3, lh = 3; while ((1 << lw) < w) lw++; while ((1 << lh) < h) lh++;
		u32 size = (sixteen ? 1 : table >= 0 ? 2 : 4) << (lw + lh) >> 1, at = tex_room(size);
		if (at == ~0u) { video_lost++; return NULL; }
		int i = tex_free[--tex_frees]; t = tex + i;
		if (before != 0xFFFF && (!tex[before].live || tex[before].old)) before = 0xFFFF;
		if (before != 0xFFFF) { tex_unlink(before); tex[before].after = i; }
		p = &tex_hash[(k0 ^ k0 >> 9 ^ k1 ^ k2 * 7) & 511];
		*t = (Tex){ { k0, k1, k2 }, at, size, 0, frame_no, *p, lw, lh, 0, 0, 0, 0, 0, 1, 0, 0, tex_now ? video_now + 1 : 0, before };
		*p = i; fifo[(tex_first + tex_count++) % TEXS].t = i; ring_at = at + size;
	}
	t->time = video_now + 1; t->used = frame_no;
	video_stats.texels += w * h;
	if (table >= 0) {
		const Pixel *q = &decode(colr | 1);
		t->bank = table; t->prio = q->prio; t->cc = q->cc; t->shadow = 0; t->msb = q->msb;
		numbers_of(t, src, w, h, !(c->CMDPMOD & 0x80), group_shadow); return t;
	}
	if (sixteen) { half_numbers_of(t, src, w, h, !(c->CMDPMOD & 0x80)); return t; }
	t->bank = 255;
	/* the colours */
	static u16 pal[256]; static struct { u32 in, key; Pixel first; } kept; int n = 0, spd = c->CMDPMOD & 0x40, ends = !(c->CMDPMOD & 0x80), got = 0;
	Pixel first = { 0 };
	const u32 same = (narrow && mode != 1 ? c->CMDCOLR & 0xFF : c->CMDCOLR) | mode << 16 | spd << 16 | narrow << 23 | 1u << 24;
	if (mode < 5 && kept.in == decoded_in && kept.key == same) { static const u16 count[5] = { 16, 16, 64, 128, 256 }; n = count[mode]; first = kept.first; }   /* the sprite before had these colours */
	else if (mode < 5) {
		static const u16 mask[5] = { 0xFFF0, 0, 0xFFC0, 0xFF80, 0xFF00 }, count[5] = { 16, 16, 64, 128, 256 };
		n = count[mode];
		for (int i = 0; i < n; i++) {
			u32 v = mode == 1 ? v1((c->CMDCOLR << 3) + i * 2) : (c->CMDCOLR & mask[mode]) | i;
			if (narrow) v &= 0xFF;
			Pixel q = decode(v);
			pal[i] = q.color;
			if (i && q.color && !got) { first = q; got = 1; }
			if (i && q.shadow && mode != 1) { if (got == 1 && n > 16) pal[i] = 0; }
		}
		if (mode == 0 && first.color) { Pixel q = decode((c->CMDCOLR & 0xFFF0) | 14); if (q.shadow) first.shadow = 1; else first.shadow = 0; }
		if (!spd) pal[0] = 0;
		kept.in = decoded_in; kept.key = same; kept.first = first;
	}
	t->prio = first.prio; t->cc = first.cc; t->shadow = first.shadow; t->msb = first.msb;
	const int cw = 1 << (t->lw - 3), ch = (h + 7) >> 3, pad = w < (1 << t->lw);
	const int cols = (w + (pad ? 8 : 0) + 7) >> 3;
	u32 any = 0, all = 0x80008000; const u16 *line[8]; for (int y = 0; y < 8; y++) line[y] = rows[y];
	for (int by = 0; by < (1 << (t->lh - 3)); by++) {
		if (by > ch || (by == ch && (h & 7))) break;
		if (mode > 4 && !sprite_colors && !(w & 7) && by * 8 + 8 + (ch < 1 << (t->lh - 3)) <= h && (src & 0x7FFFF) + (by * 8 + 8) * bytes <= 0x80000
			&& squares_16(t, by, Vdp1Ram + (src & 0x7FFFF) + by * 8 * bytes, bytes, spd, ends, &any, &all)) continue;
		for (int y = 0; y < 8; y++) {
			int sy = by * 8 + y; u16 *o = rows[y];
			if (sy >= h) { if (sy == h && y) memcpy(o, rows[y - 1], (w + 8) * 2); else if (sy > h || !y) { if (sy > h) memset(o, 0, (w + 8) * 2); } continue; }
			const u8 *s = Vdp1Ram + ((src + sy * bytes) & 0x7FFFF);
			int end = 0, x = 0;
			switch (mode) {
			case 0: case 1:
				if (ends) for (; x < w; x += 2) {
					int b = *s++, p = b >> 4, q = b & 15;
					if (p == 15 && ++end == 2) break;
					o[x] = p == 15 ? 0 : pal[p];
					if (q == 15 && ++end == 2) { o[x + 1] = 0; x += 2; break; }
					o[x + 1] = q == 15 ? 0 : pal[q];
				} else for (; x < w; x += 2) { int b = *s++; o[x] = pal[b >> 4]; o[x + 1] = pal[b & 15]; }
				break;
			case 2: case 3: case 4:
				for (; x < w; x++) {
					int b = *s++;
					if (ends && b == 255) { o[x] = 0; if (++end == 2) break; continue; }
					o[x] = pal[b & (n - 1)];
				}
				break;
			default:
				if (!sprite_colors) {                 /* two at once: bytes and red and blue change places */
					for (; x < w; x += 2, s += 4) {
						u32 b = *(const u32 *)s; b = (b >> 8 & 0xFF00FF) | (b & 0xFF00FF) << 8;
						if (!b && !spd) { *(u32 *)(o + x) = 0; continue; }
						if ((b & 0x80008000) != 0x80008000) {      /* with dots that are not there */
							if (ends && ((b & 0xFFFF) == 0x7FFF || b >> 16 == 0x7FFF)) break;
							if (spd) b |= 0x80008000; else b &= (b >> 15 & 0x00010001) * 0xFFFF;
						}
						*(u32 *)(o + x) = (b & 0x83E083E0) | (b & 0x001F001F) << 10 | (b >> 10 & 0x001F001F);
					}
				}
				for (; x < w; x++, s += 2) {
					u32 b = s[0] << 8 | s[1];
					if (ends && b == 0x7FFF) { o[x] = 0; if (++end == 2) break; continue; }
					o[x] = b & 0x8000 ? rgb(sprite_colors, b) : spd ? rgb(sprite_colors, b) : 0;
				}
			}
			for (; x < w; x++) o[x] = 0;
			for (const u32 *q = (const u32 *)o, *e = q + (w >> 1); q < e; q++) { any |= *q; all &= *q; }
			if (pad) { o[w] = o[w - 1]; for (x = 1; x < 8; x++) o[w + x] = 0; }
		}
		for (int bx = 0; bx < cols && bx < cw; bx++) {
			put_lines(ring_mem + t->mem + (place(bx, by, t->lw - 3, t->lh - 3) << 7), line, bx * 8);
		}
	}
	t->kind = !(any & 0x80008000) ? 0 : all == 0x80008000 ? 2 : 1;
	return t;
}

static __attribute__((noinline)) Tex *texture_16(const vdp1cmd_struct *c, int w, int h) { return texture_with(c, w, h, 1); }
static __attribute__((noinline)) Tex *texture_colors(const vdp1cmd_struct *c, int w, int h) { return texture_with(c, w, h, 0); }
static Tex *texture(const vdp1cmd_struct *c, int w, int h) {
	static u32 crowded = -1000; const int mode = c->CMDPMOD >> 3 & 7, k = mode < 2 ? set_for(c, mode, Vdp1Regs->TVMR & 1) : -1;
	if (mode < 2 && k < 0) crowded = frame_no;
	/* in which way a picture was drawn lately: it is made in that way again (Bomberman makes two of 128 x 128 in each picture). at: of numbers, with colours */
	static struct { u32 k0, at[2]; } drawn_as[256]; const u32 d0 = c->CMDSRCA | (u32)c->CMDSIZE << 16; __typeof__(*drawn_as) *const d = drawn_as + ((d0 ^ d0 >> 8 ^ d0 >> 17) & 255);
	if (tex_now) {                            /* that with colours may be needed too when there were too many sets */
		if (k < 0) return texture_colors(c, w, h);
		if (frame_no - crowded > 60) return texture_16(c, w, h);
		const int as16 = d->k0 == d0 && frame_no - d->at[0] <= 60, with = d->k0 == d0 && frame_no - d->at[1] <= 60;
		Tex *t = as16 || !with ? texture_16(c, w, h) : NULL;
		return with || !as16 ? texture_colors(c, w, h) : t;
	}
	static struct { u32 k0, k1; int front; u32 in; Tex *t; } last[256];      /* what this picture has asked for already */
	const u32 k0 = c->CMDSRCA | c->CMDSIZE << 16, k1 = k < 0 ? (mode > 4 ? 0 : c->CMDCOLR) | (c->CMDPMOD & 0xF8) << 16 : (c->CMDPMOD & 0x80) | 1u << 31;
	__typeof__(*last) *m = last + ((k0 ^ k0 >> 8 ^ k0 >> 15 ^ k1 ^ k1 >> 6) & 255);
	if (m->k0 != k0 || m->k1 != k1 || m->in != frame_no || m->front != tex_front) {
		if (mode < 2) { if (d->k0 != d0) d->k0 = d0, d->at[0] = d->at[1] = frame_no - 1000; d->at[k < 0] = frame_no; }
		m->t = k < 0 ? texture_colors(c, w, h) : texture_16(c, w, h); m->k0 = k0; m->k1 = k1; m->in = frame_no; m->front = tex_front; }
	Tex *t = m->t; if (!t || k < 0) return t;
	const struct Set *s = set + k; const int seen = t->numbers & s->seen;
	t->bank = 64 + k; t->kind = !seen ? 0 : seen == t->numbers ? 2 : 1; t->prio = s->prio; t->cc = s->cc; t->shadow = s->shadow; t->msb = s->msb;
	return t;
}

/* ---- VDP1: what has been drawn into the frame buffers */
typedef struct {
	vdp1cmd_struct c;                         /* kept, for colours that change later. CMDLINK: when it was plotted, for what is written to the texture later */
	u8 shape, clipping;                       /* behind the 15 words of the command: two lines of the cache for all, new_item() counts on it */
	s16 x[4], y[4];                           /* place_of() reads them as longs; corners A B C D, with the local coordinates */
	s16 clip[4]; u16 gouraud[4];
} Item;
_Static_assert(sizeof(Item) == 64 && offsetof(Item, x) == 32, "two lines");
#define ITEMS 3072
static struct Frame { Item *item; int n; u16 erase; s16 ex0, ey0, ex1, ey1; int tvmr, fbcr, first, kept; } frame[2];
static int back;

static Item *new_item(u8 *ram, Vdp1 *r) {
	struct Frame *f = frame + back;
	if (f->n >= ITEMS) return NULL;
	Item *i = f->item + f->n;
	const u32 *w = (const u32 *)(ram + r->addr); u32 *to = (u32 *)i; __builtin_prefetch(w + 8);
	dcache_alloc_block(to, 0); dcache_alloc_block(to + 8, 0);      /* all of both is written: nothing has to be read before */
	for (int k = 0; k < 8; k++) { const u32 v = __builtin_bswap32(w[k]); to[k] = v << 16 | v >> 16; }
	i->shape = i->c.CMDCTRL & 7; i->c.CMDLINK = video_now + 1;
	i->clip[0] = 0; i->clip[1] = 0; i->clip[2] = r->systemclipX2 + 1; i->clip[3] = r->systemclipY2 + 1; i->clipping = 0;
	if (i->c.CMDPMOD & 0x400) {
		if (i->c.CMDPMOD & 0x200) i->clipping = 1;
		else {
			if (r->userclipX1 > i->clip[0]) i->clip[0] = r->userclipX1; if (r->userclipY1 > i->clip[1]) i->clip[1] = r->userclipY1;
			if (r->userclipX2 + 1 < i->clip[2]) i->clip[2] = r->userclipX2 + 1; if (r->userclipY2 + 1 < i->clip[3]) i->clip[3] = r->userclipY2 + 1;
		}
		if (i->clip[0] >= i->clip[2] || i->clip[1] >= i->clip[3]) return NULL;
	}
	to[14] = to[15] = 0; if (i->c.CMDPMOD & 4) for (int k = 0; k < 4; k++) i->gouraud[k] = v1((i->c.CMDGRDA << 3) + k * 2);
	return i;
}
/* Something without holes over all of the picture: what was there before is gone. Games clear it like that, with the value 0 */
static int covers(const Item *i, const Vdp1 *r) {
	int lo = 0, up = 0, hi = 0, dn = 0;
	/* some give the size here and not the last dot: 320 and 224, where nobody sees anything */
	int right = r->systemclipX2 - !(r->systemclipX2 & 7), low = r->systemclipY2 - !(r->systemclipY2 & 7);
	/* and some open all of the memory, 512 by 256, but clear only what is seen (Solo Crisis) */
	if (!(r->TVMR & 7) && !(Vdp2Regs->TVMD & 0xC2)) {
		const int w = Vdp2Regs->TVMD & 1 ? 351 : 319, h = 223 + (Vdp2Regs->TVMD >> 4 & 3) * 16;
		if (right > w) right = w; if (low > h) low = h;
	}
	if (i->clipping) return 0;
	if (i->clip[0] <= 0 && i->clip[1] <= 0 && i->clip[2] > right && i->clip[3] > low) {
		for (int k = 0; k < 4; k++) { lo += i->x[k] <= 0; hi += i->x[k] >= right; up += i->y[k] <= 0; dn += i->y[k] >= low; }
		if (lo == 2 && hi == 2 && up == 2 && dn == 2) return 1;
	}
	/* Or the first thing drawn hides all of the window of the program, when that is most of the picture (DonPachi: 56 to 296, with a
	 * crooked one) */
	if (frame[back].n != frame[back].first) return 0;
	lo = hi = 0;
	const int x0 = r->userclipX1, y0 = r->userclipY1, x1 = r->userclipX2 < right ? r->userclipX2 : right, y1 = r->userclipY2 < low ? r->userclipY2 : low;
	if (x1 <= x0 || y1 <= y0 || (x1 - x0) * (y1 - y0) * 2 <= right * low) return 0;
	for (int k = 0; k < 4; k++) {
		const int ax = i->x[k], ay = i->y[k], dx = i->x[(k + 1) & 3] - ax, dy = i->y[(k + 1) & 3] - ay;
		for (int c = 0; c < 4; c++) { const int s = dx * ((c & 2 ? y1 : y0) - ay) - dy * ((c & 1 ? x1 : x0) - ax); lo |= s > 0; hi |= s < 0; }
	}
	return lo != hi;
}
static int clears(const Item *i, const Vdp1 *r) {
	if (i->shape != 4 || (i->c.CMDPMOD & 0x8107) || !covers(i, r)) return 0;
	frame[back].n = frame[back].first = 0; frame[back].erase = 0;
	return !i->c.CMDCOLR;
}
static int clears_sprite(const Item *i, const Vdp1 *r) {
	static const u16 mask[8] = { 0xFFF0, 0xFFFF, 0xFFC0, 0xFF80, 0xFF00, 0, 0, 0 };
	const int mode = i->c.CMDPMOD >> 3 & 7, w = (i->c.CMDSIZE >> 8 & 0x3F) * 8, h = i->c.CMDSIZE & 0xFF;
	const u32 bytes = (mode < 2 ? w >> 1 : mode < 5 ? w : w * 2) * h, src = i->c.CMDSRCA << 3 & 0x7FFFF;
	if ((i->c.CMDPMOD & 0x8147) != 0x40 || !covers(i, r)) return 0;
	int zero = mode != 1 && !(i->c.CMDCOLR & mask[mode]) && bytes && bytes <= 512 && src + bytes <= 0x80000;
	for (u32 a = 0; zero && a < bytes; a++) zero = !Vdp1Ram[src + a];
	if (!zero && !(i->c.CMDPMOD & 0x80)) return 0;
	frame[back].n = frame[back].first = 0; frame[back].erase = 0;
	return zero;
}
/* only outside of the window of the program: the same up to four times, above, below, left and right of it (the frame around the
 * films of Stellar Assault). Rare, so it stays out of the way of all others */
static __attribute__((noinline)) void add_outside(Item *to) {
	const Item whole = *to; const s16 *c = whole.clip; int lo = whole.x[0], hi = lo, up = whole.y[0], dn = up;
	s16 w[4] = { Vdp1Regs->userclipX1, Vdp1Regs->userclipY1, Vdp1Regs->userclipX2 + 1, Vdp1Regs->userclipY2 + 1 };
	for (int k = 0; k < 4; k++) { const int far = c[2 + (k & 1)]; w[k] = w[k] < 0 ? 0 : w[k] > far ? far : w[k]; }
	if (w[0] >= w[2] || w[1] >= w[3]) w[0] = w[2] = 0, w[1] = w[3] = c[3];       /* no window: all of it, in one */
	for (int k = 1; k < 4; k++) { if (whole.x[k] < lo) lo = whole.x[k]; if (whole.x[k] > hi) hi = whole.x[k]; if (whole.y[k] < up) up = whole.y[k]; if (whole.y[k] > dn) dn = whole.y[k]; }
	const s16 part[4][4] = { { 0, 0, c[2], w[1] }, { 0, w[3], c[2], c[3] }, { 0, w[1], w[0], w[3] }, { w[2], w[1], c[2], w[3] } };
	for (int k = 0; k < 4 && frame[back].n < ITEMS; k++) {
		const s16 *q = part[k]; if (q[0] >= q[2] || q[1] >= q[3] || lo >= q[2] || hi < q[0] || up >= q[3] || dn < q[1]) continue;
		to = frame[back].item + frame[back].n++; *to = whole; memcpy(to->clip, q, 8);
	}
}
static void add_item(const Item *i) {          /* it lies behind the last one, or there where that was before the picture was cleared */
	Item *to = frame[back].item + frame[back].n;
	if (to != i) *to = *i;
	if (to->clipping) add_outside(to); else frame[back].n++;
}
static void corners(const Vdp1 *r, Item *i, int x0, int y0, int x1, int y1) {
	i->x[0] = i->x[3] = x0; i->x[1] = i->x[2] = x1; i->y[0] = i->y[1] = y0; i->y[2] = i->y[3] = y1;
	if (!clears_sprite(i, r)) add_item(i);
}
static void v_normal(u8 *ram, Vdp1 *r, u8 *fb) {
	Item *i = new_item(ram, r); if (!i) return;
	int w = (i->c.CMDSIZE >> 8 & 0x3F) * 8, h = i->c.CMDSIZE & 0xFF;
	if (!w || !h) return;
	int x = i->c.CMDXA + r->localX, y = i->c.CMDYA + r->localY;
	corners(r, i, x, y, x + w, y + h);
}
static void v_scaled(u8 *ram, Vdp1 *r, u8 *fb) {
	Item *i = new_item(ram, r); if (!i) return;
	int x = i->c.CMDXA + r->localX, y = i->c.CMDYA + r->localY, w = i->c.CMDXB, h = i->c.CMDYB, zoom = i->c.CMDCTRL >> 8 & 15;
	if (!(zoom & 3) || !(zoom & 12)) {        /* two corners */
		int x1 = i->c.CMDXC + r->localX, y1 = i->c.CMDYC + r->localY;
		corners(r, i, x + (x1 < x), y + (y1 < y), x1 + (x1 >= x), y1 + (y1 >= y));
		return;
	}
	if ((zoom & 3) == 2) x -= w / 2; else if ((zoom & 3) == 3) x -= w;
	if ((zoom >> 2) == 2) y -= h / 2; else if ((zoom >> 2) == 3) y -= h;
	corners(r, i, x, y, x + w + 1, y + h + 1);
}
static void v_quad(u8 *ram, Vdp1 *r, u8 *fb) {
	Item *i = new_item(ram, r); if (!i) return;
	const int lx = r->localX, ly = r->localY, x0 = (s16)(i->c.CMDXA + lx), y0 = (s16)(i->c.CMDYA + ly), x1 = (s16)(i->c.CMDXB + lx), y1 = (s16)(i->c.CMDYB + ly), x2 = (s16)(i->c.CMDXC + lx), y2 = (s16)(i->c.CMDYC + ly), x3 = (s16)(i->c.CMDXD + lx), y3 = (s16)(i->c.CMDYD + ly);
	i->x[0] = x0; i->x[1] = x1; i->x[2] = x2; i->x[3] = x3; i->y[0] = y0; i->y[1] = y1; i->y[2] = y2; i->y[3] = y3;
	if (i->shape == 4 && clears(i, r)) return;
	/* all four on the outer side of one edge: the signs of the distances tell */
	const int l = i->clip[0], t = i->clip[1], e = i->clip[2], b = i->clip[3];
	if (((x0 - e) | (x1 - e) | (x2 - e) | (x3 - e)) >= 0 || ((x0 - l) & (x1 - l) & (x2 - l) & (x3 - l)) < 0 || ((y0 - b) | (y1 - b) | (y2 - b) | (y3 - b)) >= 0 || ((y0 - t) & (y1 - t) & (y2 - t) & (y3 - t)) < 0) return;
	add_item(i);
}
static void v_user(u8 *ram, Vdp1 *r) { r->userclipX1 = v1(r->addr + 12); r->userclipY1 = v1(r->addr + 14); r->userclipX2 = v1(r->addr + 20); r->userclipY2 = v1(r->addr + 22); }
static void v_system(u8 *ram, Vdp1 *r) { r->systemclipX1 = r->systemclipY1 = 0; r->systemclipX2 = v1(r->addr + 20); r->systemclipY2 = v1(r->addr + 22); }
static void v_local(u8 *ram, Vdp1 *r) { r->localX = v1(r->addr + 12); r->localY = v1(r->addr + 14); }

/* The whole list. Most of it are quads, and some hundreds of these lie beside the picture (Sonic R: 50000 commands a second): their corners
 * are looked at first, and only what is seen is written down. All others, and quads that may clear the picture or are cut to the outside of
 * the window, go the way above. The jumps are those of Vdp1DrawCommands() */
extern int vdp1_spins;
static inline u32 halves(u32 v) { v = __builtin_bswap32(v); return v << 16 | v >> 16; }
static void read_list(void) {
	Vdp1 *const r = Vdp1Regs; u8 *const ram = Vdp1Ram; struct Frame *const f = frame + back; u32 at = r->addr, home = ~0u; const u32 stamp = (video_now + 1) << 16;
	struct { int l, t, e, b; u32 w[2]; } in[2]; int lx, ly, new_places = 1;      /* what is seen: without and with the window of the program */
	for (int count = 0; count < 2000; count++) {
		const u32 *const w = (const u32 *)(ram + at); const u32 head = __builtin_bswap32(w[0]), ctrl = head >> 16, type = ctrl & 15;
		if (ctrl & 0x8000) break;
		__builtin_prefetch(w + 8);
		if (ctrl & 0x4000) ;
		else if (type - 2 < 6) {
			if (new_places) {
				new_places = 0; lx = r->localX; ly = r->localY;
				s16 c[4] = { 0, 0, r->systemclipX2 + 1, r->systemclipY2 + 1 };
				for (int k = 0; k < 2; k++) {
					in[k].l = c[0]; in[k].t = c[1]; in[k].e = c[2]; in[k].b = c[3]; memcpy(in[k].w, c, 8);
					if (r->userclipX1 > c[0]) c[0] = r->userclipX1; if (r->userclipY1 > c[1]) c[1] = r->userclipY1;
					if (r->userclipX2 + 1 < c[2]) c[2] = r->userclipX2 + 1; if (r->userclipY2 + 1 < c[3]) c[3] = r->userclipY2 + 1;
				}
			}
			const u32 pmod_colr = halves(w[1]), pmod = pmod_colr & 0xFFFF;
			if ((pmod & 0x600) == 0x600 || (type == 4 && !(pmod & 0x8107))) { r->addr = at; v_quad(ram, r, NULL); goto next; }
			const __typeof__(*in) *const c = in + (pmod >> 10 & 1); const int l = c->l, t = c->t, e = c->e, b = c->b;
			if ((pmod & 0x400) && (l >= e || t >= b)) goto next;
			const u32 p0 = __builtin_bswap32(w[3]), p1 = __builtin_bswap32(w[4]), p2 = __builtin_bswap32(w[5]), p3 = __builtin_bswap32(w[6]);
			const int x0 = (s16)((p0 >> 16) + lx), x1 = (s16)((p1 >> 16) + lx), x2 = (s16)((p2 >> 16) + lx), x3 = (s16)((p3 >> 16) + lx);
			if (((x0 - e) | (x1 - e) | (x2 - e) | (x3 - e)) >= 0 || ((x0 - l) & (x1 - l) & (x2 - l) & (x3 - l)) < 0) goto next;
			const int y0 = (s16)(p0 + ly), y1 = (s16)(p1 + ly), y2 = (s16)(p2 + ly), y3 = (s16)(p3 + ly);
			if (((y0 - b) | (y1 - b) | (y2 - b) | (y3 - b)) >= 0 || ((y0 - t) & (y1 - t) & (y2 - t) & (y3 - t)) < 0 || f->n >= ITEMS) goto next;
			Item *const i = f->item + f->n++; u32 *const to = (u32 *)i;
			dcache_alloc_block(to, 0); dcache_alloc_block(to + 8, 0);      /* all of both is written: nothing has to be read before */
			const u32 grda = __builtin_bswap32(w[7]) >> 16;
			to[0] = ctrl | stamp; to[1] = pmod_colr; to[2] = halves(w[2]); to[3] = p0 << 16 | p0 >> 16; to[4] = p1 << 16 | p1 >> 16; to[5] = p2 << 16 | p2 >> 16; to[6] = p3 << 16 | p3 >> 16;
			to[7] = grda | (type & 7) << 16;
			to[8] = (x0 & 0xFFFF) | x1 << 16; to[9] = (x2 & 0xFFFF) | x3 << 16; to[10] = (y0 & 0xFFFF) | y1 << 16; to[11] = (y2 & 0xFFFF) | y3 << 16;
			to[12] = c->w[0]; to[13] = c->w[1];
			if (pmod & 4) { const u32 *const g = (const u32 *)(ram + (grda << 3 & 0x7FFF8)); to[14] = halves(g[0]); to[15] = halves(g[1]); } else to[14] = to[15] = 0;
		} else {
			r->addr = at;
			switch (type) {
			case 0: v_normal(ram, r, NULL); break;
			case 1: v_scaled(ram, r, NULL); break;
			case 8: case 11: v_user(ram, r); new_places = 1; break;
			case 9: v_system(ram, r); new_places = 1; break;
			case 10: v_local(ram, r); new_places = 1; break;
			default: r->EDSR |= 2; r->LOPR = r->COPR = at >> 3; return;
			}
		}
	next:
		switch (ctrl >> 12 & 3) {
		case 0: at += 32; break;
		case 1: { const u32 to = (head & 0xFFFF) * 8; if (to == at) { vdp1_spins = 1; r->addr = at; return; } at = to; break; }
		case 2: if (home == ~0u) home = at + 32; at = (head & 0xFFFF) * 8; break;
		case 3: if (home != ~0u) { at = home; home = ~0u; } else at += 32; break;
		}
	}
	r->addr = at;
}

extern int vdp1_frame_written; extern u8 *Vdp1FrameBuffer;
static void erased(struct Frame *f) {
	f->n = 0; f->erase = Vdp1Regs->EWDR;
	f->ex0 = (Vdp1Regs->EWLR >> 6) & 0x1F8; f->ey0 = Vdp1Regs->EWLR & 0x1FF; f->ex1 = (Vdp1Regs->EWRR >> 6) & 0x3F8; f->ey1 = (Vdp1Regs->EWRR & 0x1FF) + 1;
	/* What the program itself writes there is not shown, but some read it again: the menus of the Sega Flash discs take their
	 * background from it and expect it to be clear */
	if (!vdp1_frame_written) return;
	const int pitch = (Vdp1Regs->TVMR & 3) == 3 ? 512 : 1024, from = (Vdp1Regs->EWLR >> 9 & 63) * 16, to = (Vdp1Regs->EWRR >> 9) * 16;
	for (int y = f->ey0; y < f->ey1 && (y + 1) * pitch <= 0x40000; y++) for (int x = from; x < to && x < pitch; x += 2) *(u16 *)(Vdp1FrameBuffer + y * pitch + x) = __builtin_bswap16(f->erase);
	vdp1_frame_written = 0;
}
static int hides, drawn_last;
static void forget_old(struct Frame *f) { if (f->first) { f->n -= f->first; memmove(f->item, f->item + f->first, f->n * sizeof(Item)); f->first = 0; } }
/* When nothing moves every picture is drawn over the same one. What is drawn again in the same way hides itself, dot for dot. */
static u32 place_of(const Item *i) {
	const u32 *w = (const u32 *)i->x; u32 k = (w[0] ^ w[1] * 5 ^ w[2] * 25 ^ w[3] * 125) * 0x9E3779B1u ^ i->c.CMDSRCA;
	return (k ^ k >> 15) & 1023;
}
static int same_item(const Item *a, const Item *b) {
	return !memcmp(a->x, b->x, sizeof *a - offsetof(Item, x)) && a->shape == b->shape && a->clipping == b->clipping && a->c.CMDSRCA == b->c.CMDSRCA && a->c.CMDSIZE == b->c.CMDSIZE
	       && a->c.CMDCOLR == b->c.CMDCOLR && a->c.CMDPMOD == b->c.CMDPMOD && a->c.CMDCTRL == b->c.CMDCTRL;
}
static void forget_same(struct Frame *f) {
	static u16 at[1024], next[ITEMS]; int left = 0;
	memset(at, 0xFF, sizeof at);
	for (int n = f->first; n < f->n; n++) {
		const Item *i = f->item + n; const int how = i->c.CMDPMOD & 3;
		if (how == 1 || how == 3) continue;             /* mixes with what is there */
		if (!(i->c.CMDPMOD & 4)) memset(f->item[n].gouraud, 0, 8);
		u16 *p = at + place_of(i); next[n] = *p; *p = n;
	}
	for (int n = 0; n < f->first; n++) {
		Item *i = f->item + n; int k;
		if (!(i->c.CMDPMOD & 4)) memset(i->gouraud, 0, 8);
		for (k = at[place_of(i)]; k != 0xFFFF && !same_item(i, f->item + k); k = next[k]);
		if (k != 0xFFFF) continue;
		if (left != n) f->item[left] = *i; left++;
	}
	if (left == f->first) return;
	memmove(f->item + left, f->item + f->first, (f->n - f->first) * sizeof(Item));
	f->n -= f->first - left; f->first = left;
}
/* what has been written lately and is used now: programs also bring the next figure some pictures before they show it */
static void read_new(struct Frame *f) {
	static u16 times[16]; static int turn; static u32 fresh[128]; const int first = f->n - drawn_last;
	int last = times[turn & 15]; if (last > video_now) last = 0;
	if (vdp1_last >= last && f->n) {
		int any = 0; const u16 *w = vdp1_time;
		for (int k = 0; k < 128; k++) { u32 m = 0; for (int b = 0; b < 32; b += 4, w += 4) m |= ((w[0] >= last) | (w[1] >= last) << 1 | (w[2] >= last) << 2 | (w[3] >= last) << 3) << b; fresh[k] = m; any |= m != 0; }
		int began = 0; tex_now = 1; tex_front = 0x10000;
		for (int n = first > 0 ? first : 0; any && n < f->n; n++) {
			const vdp1cmd_struct *c = &f->item[n].c; const int mode = c->CMDPMOD >> 3 & 7, tw = (c->CMDSIZE >> 8 & 0x3F) * 8, th = c->CMDSIZE & 0xFF;
			if (f->item[n].shape > 3 || !tw || !th) continue;
			/* hundreds have the same few textures: what was not new for one is not for the next */
			static struct { u32 k0, k1, in; } not_new[64]; const u32 k0 = c->CMDSRCA | c->CMDSIZE << 16, k1 = mode | c->CMDCOLR << 16; __typeof__(*not_new) *const m = not_new + ((k0 ^ k0 >> 6 ^ k0 >> 17) & 63);
			if (m->k0 == k0 && m->k1 == k1 && m->in == video_now + 1) continue;
			const u32 a = (c->CMDSRCA << 3 & 0x7FFFF) >> 7, e = ((c->CMDSRCA << 3 & 0x7FFFF) + (mode < 2 ? tw >> 1 : mode < 5 ? tw : tw * 2) * th - 1) >> 7; u32 hit = 0;
			for (u32 k = a >> 5; k <= e >> 5 && !hit; k++) hit = fresh[k & 127] & (k == a >> 5 ? ~0u << (a & 31) : ~0u) & (k == e >> 5 ? ~0u >> (31 - (e & 31)) : ~0u);
			if (mode == 1) { const u32 l = (c->CMDCOLR << 3 & 0x7FFFF) >> 7; hit |= fresh[l >> 5] >> (l & 31) & 1; }
			if (!hit) { m->k0 = k0; m->k1 = k1; m->in = video_now + 1; continue; }
			if (!began) { began = 1; textures_begin(); }
			texture(c, tw, th);
		}
		if (began) textures_end();
		tex_now = 0;
	}
	times[turn++ & 15] = ++video_now; jit_line[2] = 0;       /* new_item() has written that to each already */
}
static void v_start(void) {
	struct Frame *f = frame + back;
	f->tvmr = Vdp1Regs->TVMR; f->fbcr = Vdp1Regs->FBCR;
	if ((Vdp1Regs->FBCR & 2) && Vdp1External.manualerase) { erased(f); Vdp1External.manualerase = 0; }
	/* Some programs never clear, their new picture hides the old one completely. That is seen when it is drawn (hides below);
	 * from then on the old one goes at once as long as about as much is drawn as before. */
	f->kept = f->n > 0;
	if (hides && f->n + drawn_last > ITEMS - 64) f->n = 0;
	f->first = f->n;
	read_list();
	if (f->n < f->first) f->first = 0;
	const int now = f->n - f->first;
	if (hides && now * 10 >= drawn_last * 7) forget_old(f);
	if (f->first) forget_same(f);
	drawn_last = now; read_new(f);
}
static int moved = 1;                /* another frame buffer is shown than in the last picture that was drawn */
static void swap_frames(void) {
	int by_itself = !(Vdp1Regs->FBCR & 2);
	if (!by_itself && !Vdp1External.manualchange) return;
	back ^= 1; Vdp1External.manualchange = 0; moved = 1;
	if (by_itself || Vdp1External.manualerase) { erased(frame + back); Vdp1External.manualerase = 0; }
}

/* a quad with everything that is interpolated */
typedef struct { float x, y, u, v, c[3]; } P;
static int cut(const P *a, int n, P *o, int axis, float at, int above) {
	int m = 0;
	for (int i = 0; i < n; i++) {
		const P *p = a + i, *q = a + (i + 1) % n;
		float dp = (axis ? p->y : p->x) - at, dq = (axis ? q->y : q->x) - at;
		if (!above) dp = -dp, dq = -dq;
		if (dp >= 0) o[m++] = *p;
		if ((dp >= 0) != (dq >= 0)) { float t = dp / (dp - dq); const float *s = &p->x, *e = &q->x; float *d = &o[m++].x; for (int k = 0; k < 7; k++) d[k] = s[k] + (e[k] - s[k]) * t; }
	}
	return m;
}
static struct { Head h; int l; float z, fx, fy, coarse; int left; u32 alpha, flat, plus; int gouraud, half, tinted; Tint tint; } D;
static int tinted_channel(float g, int k) {  /* 0 to 31 of a colour without a texture */
	int x = (int)(g * (255 / 31.0f));
	if (D.tinted) { x = (x * (D.tint.mul[k] + 1) >> 8) + D.tint.plus[k]; if (x > 255) x = 255; }
	return D.half ? x >> 1 : x;
}
/* The light of one channel in steps of 1/16: what it multiplies, and above that what it adds. The second one: for half the light */
static u16 light_of[2][512];
static void lights(void) {
	for (int g = 0; g < 512; g++) {
		const int d = g < 256 ? 77 + (g * 178 >> 8) : 255, b = g < 256 ? 0 : (g - 256) >> 1;
		light_of[0][g] = b << 8 | d; light_of[1][g] = b >> 1 << 8 | d >> 1;
	}
}
/* The light of a corner for each of the 31 steps, for all of it and for half, with the tint that all figures of a picture have: as color_of() has it */
static struct { Tint of; int known, fine_known[2]; u16 step[2][3][32], fine[2][3][512]; u32 flat[2], plus; } lit;      /* fine: with 16 steps between two, like light_of */
static void light_with(const Tint *t) {
	if (lit.known && !memcmp(&lit.of, t, sizeof *t)) return;
	lit.known = 1; lit.fine_known[0] = lit.fine_known[1] = 0; lit.of = *t; lit.flat[0] = mul_of(t); lit.flat[1] = mul_of(t) >> 1 & 0x7F7F7F; lit.plus = plus_of(t);
	for (int half = 0; half < 2; half++) for (int k = 0; k < 3; k++) for (int g = 0; g < 32; g++) {
		int d = g < 16 ? 77 + (g * 178 >> 4) : 255, b = g < 16 ? 0 : (g - 16) * 8;
		d = (d >> half) * (t->mul[k] + 1) >> 8; b = ((b >> half) * (t->mul[k] + 1) >> 8) + t->plus[k]; if (b > 255) b = 255;
		lit.step[half][k][g] = b << 8 | d;
	}
}
static const u16 (*light_fine(int half))[512] {
	if (!lit.fine_known[half]) {
		lit.fine_known[half] = 1;
		for (int k = 0; k < 3; k++) for (int g = 0; g < 512; g++) {
			const int w = light_of[half][g]; int b = ((w >> 8) * (lit.of.mul[k] + 1) >> 8) + lit.of.plus[k]; if (b > 255) b = 255;
			lit.fine[half][k][g] = b << 8 | (w & 255) * (lit.of.mul[k] + 1) >> 8;
		}
	}
	return (const u16 (*)[512])lit.fine[half];
}
static void color_of(const P *p, u32 *a, u32 *o) {
	if (!D.gouraud) { *a = D.alpha << 24 | D.flat; *o = D.plus; return; }
	if (D.gouraud == 2) { *a = D.alpha << 24 | tinted_channel(p->c[0], 0) << 16 | tinted_channel(p->c[1], 1) << 8 | tinted_channel(p->c[2], 2); *o = 0; return; }
	/* 16 of 31 leaves a dot as it is, more is added, less taken off. The PowerVR can only multiply: 0.3 for 0 is nearest to that over
	 * all colours, for white it is still too dark. With 0 what stands in the dark would be a black hole */
	if (!D.tinted) {
		const u16 *t = light_of[D.half]; const u32 r = t[(int)(p->c[0] * 16)], g = t[(int)(p->c[1] * 16)], b = t[(int)(p->c[2] * 16)];
		*a = D.alpha << 24 | (r & 255) << 16 | (g & 255) << 8 | (b & 255); *o = (r >> 8) << 16 | (g & 0xFF00) | b >> 8; return;
	}
	u32 m = 0, s = 0;
	for (int k = 0; k < 3; k++) {
		float g = p->c[k]; int d = 255, b = 0;
		if (g < 16) d = 77 + (int)(g * (178 / 16.0f)); else b = (int)((g - 16) * 8);
		if (D.half) { d >>= 1; b >>= 1; }
		if (D.tinted) { d = d * (D.tint.mul[k] + 1) >> 8; b = (b * (D.tint.mul[k] + 1) >> 8) + D.tint.plus[k]; if (b > 255) b = 255; }
		m = m << 8 | d; s = s << 8 | b;
	}
	*a = D.alpha << 24 | m; *o = s;
}
static void put(Vert *v, int end, const P *p) {
	u32 a, o; color_of(p, &a, &o);
	vert(v, end, p->x * D.fx + ox, p->y * D.fy + oy, D.z, p->u, p->v, a, o);
}
static void polygon(const P *p, int n) {      /* convex */
	for (int i = 1; i + 1 < n; i += 2) {
		Vert *v = D.l == TR ? room_blended(&D.h, D.z) : room(D.l, &D.h, 4);
		if (!v) return;
		put(v, 0, p + i); put(v + 1, 0, p); put(v + 2, 0, p + i + 1); put(v + 3, 1, p + (i + 2 < n ? i + 2 : i + 1));
	}
}
static void clipped(const P *p, const s16 *c) {
	P a[12], b[12]; int n = 4, out = 0;
	for (int i = 0; i < 4; i++) out |= (p[i].x < c[0]) | (p[i].x > c[2]) << 1 | (p[i].y < c[1]) << 2 | (p[i].y > c[3]) << 3;
	if (!out) { polygon(p, 4); return; }
	memcpy(a, p, sizeof *p * 4);
	if (out & 1) { n = cut(a, n, b, 0, c[0], 1); memcpy(a, b, sizeof *a * n); }
	if (out & 2) { n = cut(a, n, b, 0, c[2], 0); memcpy(a, b, sizeof *a * n); }
	if (out & 4) { n = cut(a, n, b, 1, c[1], 1); memcpy(a, b, sizeof *a * n); }
	if (out & 8) { n = cut(a, n, b, 1, c[3], 0); memcpy(a, b, sizeof *a * n); }
	if (n > 2) polygon(a, n);
}
/* n + 1 corners along one side, every second one of a strip */
static void side(Vert *v, const P *a, const P *b, int n, float s, u32 alpha, u32 flat, u32 plus) {
	const float fx = D.fx, fy = D.fy, z = D.z, x1 = b->x * fx + ox, y1 = b->y * fy + oy;
	float x = a->x * fx + ox, y = a->y * fy + oy, u = a->u, w = a->v; const float dx = (x1 - x) * s, dy = (y1 - y) * s, du = (b->u - u) * s, dw = (b->v - w) * s;
	const int light = D.gouraud; const u16 *t0 = light_of[D.half], *t1 = t0, *t2 = t0; if (light && D.tinted) { const u16 (*t)[512] = light_fine(D.half); t0 = t[0]; t1 = t[1]; t2 = t[2]; }
	int c0 = 0, c1 = 0, c2 = 0, d0 = 0, d1 = 0, d2 = 0; const float k = 1048576.0f;
	if (light) { c0 = a->c[0] * k; c1 = a->c[1] * k; c2 = a->c[2] * k; d0 = (b->c[0] - a->c[0]) * k * s; d1 = (b->c[1] - a->c[1]) * k * s; d2 = (b->c[2] - a->c[2]) * k * s; }
	for (int j = n; ; j--) {
		if (!j) { x = x1; y = y1; u = b->u; w = b->v; if (light) c0 = b->c[0] * k, c1 = b->c[1] * k, c2 = b->c[2] * k; }
		dcache_alloc_block(v, 0xE0000000);         /* all of it is written: nothing has to be read before */
		v->x = x; v->y = y; v->z = z; v->u = u; v->v = w;
		if (light) { const u32 r = t0[c0 >> 16], g = t1[c1 >> 16], e = t2[c2 >> 16]; v->argb = alpha | (r & 255) << 16 | (g & 255) << 8 | (e & 255); v->oargb = (r >> 8) << 16 | (g & 0xFF00) | e >> 8; c0 += d0; c1 += d1; c2 += d2; }
		else { v->argb = alpha | flat; v->oargb = plus; }
		if (!j) break;
		x += dx; y += dy; u += du; w += dw; v += 2;
	}
}
static void divided(const P *p, const s16 *c) {
	/* Two triangles bend a texture; the Saturn draws lines from side to side. In n parts between such lines the middle of each is off by
	 * e / 4n dots: half a dot at most, as long as 36 parts do. They are one strip */
	float ex = fabsf(p[0].x - p[1].x + p[2].x - p[3].x), ey = fabsf(p[0].y - p[1].y + p[2].y - p[3].y), e = ex > ey ? ex : ey;
	e *= D.coarse; if (e < 2) { clipped(p, c); return; }
	int n = e < 72 ? 1 + (int)(e * 0.5f) : 36;
	if (D.gouraud) {                                 /* the same for the light: one step of 31, but not for any price */
		const int most = e < 12 ? 4 : e < 48 ? 16 : 36; float l = 0;
		for (int k = 0; k < 3; k++) { const float d = fabsf(p[0].c[k] - p[1].c[k] + p[2].c[k] - p[3].c[k]); if (d > l) l = d; }
		int m = 1 + (int)(l * 0.25f); if (m > most) m = most; if (m > n) n = m;
	}
	int out = 0; for (int i = 0; i < 4; i++) out |= (p[i].x < c[0]) | (p[i].x > c[2]) | (p[i].y < c[1]) | (p[i].y > c[3]);
	/* the lists have to do for all that follow, and the last ones are the nearest: a fair share for each, more for the big ones */
	if (D.l != TR) { const int share = (list[D.l].end - list[D.l].at - D.left * 8) * (e < 48 ? 2 : 4) / (D.left + 8), most = out ? share / 5 : (share - 3) / 2; if (n > most) n = most; }
	if (n < 2) { clipped(p, c); return; }
	const float s = 1.0f / n; const int all = D.gouraud ? 7 : 4;
	P l = p[0], r = p[1]; float dl[7], dr[7];        /* the two sides, and how they go on */
	for (int k = 0; k < all; k++) { dl[k] = ((&p[3].x)[k] - (&l.x)[k]) * s; dr[k] = ((&p[2].x)[k] - (&r.x)[k]) * s; }
	if (out) {
		for (int j = 1; j <= n; j++) {
			P q[4]; q[0] = l; q[1] = r;
			if (j == n) l = p[3], r = p[2]; else for (int k = 0; k < all; k++) { (&l.x)[k] += dl[k]; (&r.x)[k] += dr[k]; }
			q[2] = r; q[3] = l; clipped(q, c);
		}
		return;
	}
	if (!D.gouraud || (D.gouraud == 1 && (!D.tinted || !memcmp(&D.tint, &lit.of, sizeof D.tint)))) {
		static Vert parts[74] __attribute__((aligned(32))); Vert *v = D.l == TR ? parts : room(D.l, &D.h, 2 * n + 2); if (!v) return;
		side(v, p, p + 3, n, s, D.alpha << 24, D.flat, D.plus); side(v + 1, p + 1, p + 2, n, s, D.alpha << 24, D.flat, D.plus);
		if (D.l != TR) { v[2 * n + 1].flags = 0xF0000000; return; }
		for (int j = 0; j < n; j++, v += 2) { Vert *q = room_blended(&D.h, D.z); if (!q) return; memcpy(q, v, 4 * sizeof *q); q[3].flags = 0xF0000000; }
		return;
	}
	u32 a, o; color_of(p, &a, &o);
	Vert two[2], *to = D.l == TR ? two : room(D.l, &D.h, 2 * n + 2); if (!to) return;
	for (int j = 0; j <= n; j++) {
		if (j == n) l = p[3], r = p[2];
		Vert last[2]; if (D.l == TR) last[0] = two[0], last[1] = two[1];
		if (D.gouraud) color_of(&l, &a, &o);
		vert(to, 0, l.x * D.fx + ox, l.y * D.fy + oy, D.z, l.u, l.v, a, o);
		if (D.gouraud) color_of(&r, &a, &o);
		vert(to + 1, j == n, r.x * D.fx + ox, r.y * D.fy + oy, D.z, r.u, r.v, a, o);
		for (int k = 0; k < all; k++) { (&l.x)[k] += dl[k]; (&r.x)[k] += dr[k]; }
		if (D.l != TR) { to += 2; continue; }
		if (!j) continue;
		Vert *v = room_blended(&D.h, D.z); if (!v) return;
		v[0] = last[0]; v[1] = last[1]; v[2] = two[0]; v[3] = two[1]; v[3].flags = 0xF0000000;
	}
}
/* which of the middles of 16 x 16 dots are hidden */
static u64 hidden[36];
static void hide(const Item *i, const s16 *c) {
	int up = i->y[0], dn = up;
	for (int k = 1; k < 4; k++) { if (i->y[k] < up) up = i->y[k]; if (i->y[k] > dn) dn = i->y[k]; }
	if (up < c[1]) up = c[1]; if (dn > c[3]) dn = c[3];
	for (int j = (up + 7) >> 4; j < 36 && j * 16 + 8 <= dn; j++) {
		const int y = j * 16 + 8; int lo = 9999, hi = -9999;
		for (int k = 0; k < 4; k++) {
			const int x0 = i->x[k], y0 = i->y[k], x1 = i->x[(k + 1) & 3], y1 = i->y[(k + 1) & 3];
			if ((y0 < y && y1 < y) || (y0 > y && y1 > y)) continue;
			if (y0 == y1) { if (x0 < lo) lo = x0; if (x1 < lo) lo = x1; if (x0 > hi) hi = x0; if (x1 > hi) hi = x1; continue; }
			const int x = x0 + (x1 - x0) * (y - y0) / (y1 - y0);
			if (x < lo) lo = x; if (x > hi) hi = x;
		}
		if (lo < c[0]) lo = c[0]; if (hi > c[2]) hi = c[2];
		int a = (lo + 7) >> 4, b = (hi - 8) >> 4; if (a < 0) a = 0; if (b > 63) b = 63;
		if (a <= b) hidden[j] |= (~0ull >> (63 - b + a)) << a;
	}
}
static int all_hidden(int w, int h) {
	const int n = (w + 7) >> 4; const u64 want = n > 63 ? ~0ull : (1ull << n) - 1;
	for (int j = 0; j < 36 && j * 16 + 8 < h; j++) if ((hidden[j] & want) != want) return 0;
	return 1;
}
/* Among the dots of the VDP1 the last one drawn wins, their priorities only count against the screens. So those without a screen between them
 * become one: the snowboarder of Steep Slope Sliders has 2, the slope that is drawn before him 5 */
static void sprite_depths(u8 *of) {
	int screens = 0;                          /* a bit for each priority one of them has */
	for (int b = 0; !b || b < vdp2_bands; b++) {
		const Vdp2 *r = vdp2_bands ? &vdp2_band[b].regs : Vdp2Regs; const int on = r->BGON, prio[5] = { r->PRINA, r->PRINA >> 8, r->PRINB, r->PRINB >> 8, r->PRIR };
		for (int n = 0; n < 5; n++) if (on >> n & 1 || (!n && on & 0x20)) screens |= (r->SFPRMD >> (n * 2) & 3 ? 3 << (prio[n] & 6) : 1 << (prio[n] & 7));
	}
	of[7] = 7; for (int p = 6; p >= 0; p--) of[p] = screens >> (p + 1) & 1 ? p : of[p + 1];
}
/* How a figure with a texture looks: all that follows from its mode, its colours and its texture, up to what the PowerVR is told. Most in a
 * picture look like one before them. l: the list, 3: it is not seen. bank: as in Tex, which may have got other colours since */
typedef struct { u32 a, b, in; float z, iu, iv; Tex *t; u8 l, alpha, bank, kind : 2, black : 1, add : 1; Head h; } Look;
_Static_assert(sizeof(Look) == 64, "two lines");
/* One that bends and has a texture, in parts as divided() makes them: most figures of Fighting Vipers are made of these. Each side has one u, and v is
 * the same on both, so they go down together. x, y: the corners; e: how far its corners are from those of a parallelogram. 0: it is not one of these */
static __attribute__((noinline)) int bent_way(const Item *i, const int *x, const int *y, float e, const Look *m, float z) {
	const int mode = i->c.CMDPMOD & 7, turn = i->c.CMDCTRL, half = mode == 2 || mode == 6; int light = mode & 4 && !m->black; if (m->l == TR) return 0;
	u32 a = m->black ? 0 : lit.flat[half], o = m->black ? 0 : lit.plus; const u32 alpha = m->alpha << 24; const u16 *const g = i->gouraud;
	int n = e < 72 ? 1 + (int)(e * 0.5f) : 36;
	if (light && !((g[0] ^ g[1] | g[0] ^ g[2] | g[0] ^ g[3]) & 0x7FFF)) {      /* the same light everywhere */
		const u16 (*const t)[32] = lit.step[half]; const u32 r = t[0][g[0] & 31], e = t[1][g[0] >> 5 & 31], b = t[2][g[0] >> 10 & 31];
		light = 0; a = (r & 255) << 16 | (e & 255) << 8 | (b & 255); o = (r >> 8) << 16 | (e & 0xFF00) | b >> 8;
	}
	if (light) {
		const int most = e < 12 ? 4 : e < 48 ? 16 : 36; int l = 0;
		for (int k = 0; k < 15; k += 5) { int d = (g[0] >> k & 31) - (g[1] >> k & 31) + (g[2] >> k & 31) - (g[3] >> k & 31); if (d < 0) d = -d; if (d > l) l = d; }
		int k = 1 + (l >> 2); if (k > most) k = most; if (k > n) n = k;
	}
	const int most = ((list[m->l].end - list[m->l].at - D.left * 8) * (e < 48 ? 2 : 4) / (D.left + 8) - 3) / 2; if (n > most) n = most;
	if (n < 2) return 0;
	float ul = 0, ur = m->iu, vt = 0, vb = m->iv; if (turn & 0x10) ul = ur, ur = 0; if (turn & 0x20) vt = vb, vb = 0;
	Vert *v = room(m->l, &m->h, 2 * n + 2); if (!v) return 1;
	const float s = 1.0f / n; a |= alpha;
	if (light) {
		P q[4] = { { x[0], y[0], ul, vt }, { x[1], y[1], ur, vt }, { x[2], y[2], ur, vb }, { x[3], y[3], ul, vb } };
		for (int k = 0; k < 4; k++) { const u32 g = i->gouraud[k]; q[k].c[0] = g & 31; q[k].c[1] = g >> 5 & 31; q[k].c[2] = g >> 10 & 31; }
		D.gouraud = 1; D.half = half; D.z = z; D.tinted = lit.flat[0] != 0xFFFFFF || lit.plus;
		side(v, q, q + 3, n, s, alpha, 0, 0); side(v + 1, q + 1, q + 2, n, s, alpha, 0, 0);
	} else {
		const float fx = D.fx, fy = D.fy, x0 = x[3] * fx + ox, y0 = y[3] * fy + oy, x1 = x[2] * fx + ox, y1 = y[2] * fy + oy;
		float xl = x[0] * fx + ox, yl = y[0] * fy + oy, xr = x[1] * fx + ox, yr = y[1] * fy + oy, w = vt; const float dl = (x0 - xl) * s, el = (y0 - yl) * s, dr = (x1 - xr) * s, er = (y1 - yr) * s, dw = (vb - vt) * s;
		for (int j = n; ; j--, v += 2) {
			if (!j) xl = x0, yl = y0, xr = x1, yr = y1, w = vb;
			dcache_alloc_block(v, 0xE0000000); v->x = xl; v->y = yl; v->z = z; v->u = ul; v->v = w; v->argb = a; v->oargb = o; xl += dl; yl += el;
			dcache_alloc_block(v + 1, 0xE0000000); v[1].x = xr; v[1].y = yr; v[1].z = z; v[1].u = ur; v[1].v = w; v[1].argb = a; v[1].oargb = o; xr += dr; yr += er;
			if (!j) { v[1].flags = 0xF0000000; return 1; }
			w += dw;
		}
	}
	v[2 * n + 1].flags = 0xF0000000;
	return 1;
}
/* Most are small, have a texture and need no parts: their corners at once, the same as clipped() has at the end. 0: it is not one of these.
 * c: as far as they may go */
static __attribute__((noinline)) int short_way(const Item *i, const int *c, const Look *m, float z) {
	int xa = i->x[0], xb = i->x[1], xc = i->x[2], xd = i->x[3], ya = i->y[0], yb = i->y[1], yc = i->y[2], yd = i->y[3];
	float bend = 0;
	if (i->shape >= 2) {                             /* the corners are dots, the quad covers them */
		if (!(((xa ^ xd) | (ya ^ yd)) | ((xb ^ xc) | (yb ^ yc))) || !(((xa ^ xb) | (ya ^ yb)) | ((xc ^ xd) | (yc ^ yd)))) return 0;      /* a row of dots. With one side like that it is a triangle */
		const int mx = xa + xb + xc + xd, my = ya + yb + yc + yd;
		xa += xa * 4 >= mx; xb += xb * 4 >= mx; xc += xc * 4 >= mx; xd += xd * 4 >= mx; ya += ya * 4 >= my; yb += yb * 4 >= my; yc += yc * 4 >= my; yd += yd * 4 >= my;
		const int ex = xa - xb + xc - xd, ey = ya - yb + yc - yd, e = ex < 0 ? -ex : ex, g = ey < 0 ? -ey : ey;
		bend = (e > g ? e : g) * D.coarse;
	}
	{ const int l = c[0], t = c[1], r = c[2], b = c[3];      /* one of them is beyond: a sign */
	if (((xa - l) | (xb - l) | (xc - l) | (xd - l) | (r - xa) | (r - xb) | (r - xc) | (r - xd) | (ya - t) | (yb - t) | (yc - t) | (yd - t) | (b - ya) | (b - yb) | (b - yc) | (b - yd)) < 0) return 0; }
	if (bend >= 2) return bent_way(i, (int[4]){ xa, xb, xc, xd }, (int[4]){ ya, yb, yc, yd }, bend, m, z);
	Vert *v = m->l == TR ? room_blended(&m->h, z) : room(m->l, &m->h, 4); if (!v) return 1;
	const float fx = D.fx, fy = D.fy; const int mode = i->c.CMDPMOD & 7, turn = i->c.CMDCTRL, half = mode == 2 || mode == 6;
	float ul = 0, ur = m->iu, vt = 0, vb = m->iv; if (turn & 0x10) ul = ur, ur = 0; if (turn & 0x20) vt = vb, vb = 0;
	const u32 alpha = m->alpha << 24;
	if (mode & 4 && !m->black) {
		const u16 (*const l)[32] = lit.step[half];
#define CORNER(n, k, X, Y, U, V) do { const u32 g = i->gouraud[k], r = l[0][g & 31], e = l[1][g >> 5 & 31], b = l[2][g >> 10 & 31]; \
			vert(v + n, n == 3, (X) * fx + ox, (Y) * fy + oy, z, U, V, alpha | (r & 255) << 16 | (e & 255) << 8 | (b & 255), (r >> 8) << 16 | (e & 0xFF00) | b >> 8); } while (0)
		CORNER(0, 1, xb, yb, ur, vt); CORNER(1, 0, xa, ya, ul, vt); CORNER(2, 2, xc, yc, ur, vb); CORNER(3, 3, xd, yd, ul, vb);
#undef CORNER
		return 1;
	}
	const u32 a = alpha | (m->black ? 0 : lit.flat[half]), o = m->black ? 0 : lit.plus;
	vert(v, 0, xb * fx + ox, yb * fy + oy, z, ur, vt, a, o); vert(v + 1, 0, xa * fx + ox, ya * fy + oy, z, ul, vt, a, o);
	vert(v + 2, 0, xc * fx + ox, yc * fy + oy, z, ur, vb, a, o); vert(v + 3, 1, xd * fx + ox, yd * fy + oy, z, ul, vb, a, o);
	return 1;
}
static void sprites(const Vdp2 *r) {
	struct Frame *f = frame + !back;
	const int narrow = f->tvmr & 1, prio_of[8] = { r->PRISA & 7, r->PRISA >> 8 & 7, r->PRISB & 7, r->PRISB >> 8 & 7, r->PRISC & 7, r->PRISC >> 8 & 7, r->PRISD & 7, r->PRISD >> 8 & 7 };
	const int ratio_of[8] = { r->CCRSA & 31, r->CCRSA >> 8 & 31, r->CCRSB & 31, r->CCRSB >> 8 & 31, r->CCRSC & 31, r->CCRSC >> 8 & 31, r->CCRSD & 31, r->CCRSD >> 8 & 31 };
	const int lines = (r->CCCTL >> 6 & 1) && (r->LNCLEN >> 5 & 1); if (lines) read_lines(r, 6);
	const int mixes = r->CCCTL >> 6 & 1, cond = r->SPCTL >> 12 & 3, level = r->SPCTL >> 8 & 7;
	u8 depth_of[8]; sprite_depths(depth_of);
	if (!(++decoded_in & 0xFFFF)) { memset(decoded, 0, sizeof decoded); decoded_in = 1; }
	sprite_offset = (r->CRAOFB & 0x70) << 4; Tint tint; sprite_colors = offset_of(r, 6, &tint); D.plus = 0; D.tinted = 0;
	const int tinted = mul_of(&tint) != 0xFFFFFF || plus_of(&tint); sprite_type = r->SPCTL & 15; sprite_rgb = r->SPCTL >> 5 & 1;
	D.fx = sx * (width > 512 ? (narrow ? 1 : 2) : (narrow ? 0.5f : 1));
	D.fy = sy * (height > 256 && !(f->fbcr & 8) ? 2 : height <= 256 && (f->fbcr & 8) ? 0.5f : 1);
	D.coarse = f->n > 1500 ? 0.35f : f->n > 1000 || saturn_clock < 184 ? 0.6f : 1;      /* thousands of small ones: nobody sees the bend in each. Nor when time is short: a dot is off at most */
	float seq = 0; const float step = 0.95f / (f->n > 2000 ? f->n : 2000);
	Region see; region(&see, r, r->WCTLC >> 8 & 0xAF, 0, height);
	s16 window[4] = { 0, 0, 0x7FFF, 0x7FFF };
	if (!see.n) return;
	if (see.n == 1) { float kx = sx / D.fx, ky = sy / D.fy; window[0] = see.r[0].x0 * kx; window[1] = see.r[0].y0 * ky; window[2] = see.r[0].x1 * kx; window[3] = see.r[0].y1 * ky; }
	if (f->erase) {
		Pixel q = decode(f->erase);
		if (q.color && prio_of[q.prio]) {
			P p[4] = { { f->ex0, f->ey0 }, { f->ex1, f->ey0 }, { f->ex1, f->ey1 }, { f->ex0, f->ey1 } };
			D.h = head(OP, 0, 0, 0, 0, 0); D.l = OP; D.z = DEPTH(depth_of[prio_of[q.prio]], R_SPRITE); D.alpha = 255; D.gouraud = D.half = 0; D.tint = tint; D.tinted = tinted;
			D.flat = tinted_channel(q.color >> 10 & 31, 0) << 16 | tinted_channel(q.color >> 5 & 31, 1) << 8 | tinted_channel(q.color & 31, 2);
			clipped(p, window);
		}
	}
	if (f->kept) memset(hidden, 0, sizeof hidden);
	const s16 beyond[2] = { width * sx / D.fx, height * sy / D.fy };      /* the size of the picture in dots of the VDP1 */
	light_with(&tint);
	static Look looks[128] __attribute__((aligned(32))), one; static u16 look_in; if (!++look_in) { memset(looks, 0, sizeof looks); look_in = 1; }
	u32 was[2] = { 0, 0 }; s16 bound[4] = { 0, 0, 0, 0 }; int far[4], narrower = 0;      /* the same window for nearly all of them: what comes of it */
	for (int n = 0; n < f->n; n++) {
		Item *i = f->item + n; const vdp1cmd_struct *c = &i->c; D.left = f->n - n; tex_front = c->CMDLINK;
		const int textured = i->shape < 4, mode = c->CMDPMOD & 7; int w = 1, h = 1; Pixel q = { 0 };
		const u32 *const cut = (const u32 *)i->clip;
		if (((cut[0] ^ was[0]) | (cut[1] ^ was[1])) != 0) {
			was[0] = cut[0]; was[1] = cut[1]; memcpy(bound, i->clip, 8); narrower = 0;
			for (int k = 0; k < 2; k++) {
				if (window[k] > bound[k]) bound[k] = window[k], narrower = 1;
				if (window[k + 2] < bound[k + 2]) bound[k + 2] = window[k + 2], narrower = 1;
				far[k] = bound[k] <= 0 ? -beyond[k] : bound[k]; far[k + 2] = bound[k + 2] >= beyond[k] ? beyond[k] * 2 : bound[k + 2];
			}
		}
		if (bound[0] >= bound[2] || bound[1] >= bound[3]) continue;
		if (narrower || i->shape < 2) {                /* the others have been looked at by v_quad(), without the window of the VDP2 */
			if (i->x[0] > bound[2] && i->x[1] > bound[2] && i->x[2] > bound[2] && i->x[3] > bound[2]) continue;      /* beside it */
			if (i->y[0] > bound[3] && i->y[1] > bound[3] && i->y[2] > bound[3] && i->y[3] > bound[3]) continue;
			if (i->x[0] < bound[0] - 1 && i->x[1] < bound[0] - 1 && i->x[2] < bound[0] - 1 && i->x[3] < bound[0] - 1) continue;
			if (i->y[0] < bound[1] - 1 && i->y[1] < bound[1] - 1 && i->y[2] < bound[1] - 1 && i->y[3] < bound[1] - 1) continue;
		}
		Look *m = &one; u32 a = 0, b = 0; const u32 in = (u32)look_in << 16 | tex_front;
		if (textured) {
			const u32 *k = (const u32 *)&c->CMDPMOD; a = k[0]; b = k[1]; u32 at = a ^ a >> 16 ^ b ^ b >> 16; at ^= at >> 7; m = looks + (at & 127);
			w = (c->CMDSIZE >> 8 & 0x3F) * 8; h = c->CMDSIZE & 0xFF;
		}
		Tint own;
		if (!textured || lines || m->a != a || m->b != b || m->in != in) {
			Tex *t = NULL; int kind = 2, prio, cc, shadow = 0, msb = 0;
			m->a = a; m->b = b; m->in = in; m->l = 3;      /* not seen, until all of it has been found out */
			if (textured) {
				if (!w || !h || !(t = texture(c, w, h)) || !t->kind) continue;
				kind = t->kind; prio = t->prio; cc = t->cc; shadow = t->shadow; msb = t->msb;
			} else {
				q = decode(narrow ? c->CMDCOLR & 0xFF : c->CMDCOLR);
				if (!q.color) { if (!(c->CMDPMOD & 0x8000)) continue; }
				prio = q.prio; cc = q.cc; shadow = q.shadow; msb = q.msb;
			}
			prio = prio_of[prio];
			if (!prio) continue;
			int alpha = 255, add = 0, black = shadow; if (lines) own = tint;
			if (mode == 3 || mode == 7) alpha = 128;
			if (mode == 1 || (c->CMDPMOD & 0x8000)) black = 1;
			if (black) alpha = 128;
			else if (c->CMDPMOD & 0x100) alpha = 128;      /* a mesh of dots: every second one, here half the light */
			if (mixes && !black && (cond == 0 ? prio <= level : cond == 1 ? prio == level : cond == 2 ? prio >= level : msb)) {
				if (lines) own = lined(&tint, line_color[line_at((i->y[0] + i->y[1] + i->y[2] + i->y[3]) * 0.25f * D.fy / sy)], 255 - ratio_of[cc] * 255 / 32, r->CCCTL >> 8 & 1);
				else if (r->CCCTL & 0x100) add = 1; else alpha = alpha * (32 - ratio_of[cc]) >> 5;
			}
			m->l = add || alpha < 255 ? TR : kind == 2 ? OP : PT; m->z = DEPTH(depth_of[prio], R_SPRITE); m->t = t; m->kind = kind; m->black = black; m->add = add; m->alpha = alpha; m->bank = t ? t->bank : 255;
			m->iu = t ? w * (1.0f / (1 << t->lw)) : 0; m->iv = t ? h * (1.0f / (1 << t->lh)) : 0;
			m->h = head(m->l, add, t ? ring_mem + t->mem : 0, t ? t->lw : 0, t ? t->lh : 0, 1); if (m->bank != 255) NUMBERS(m->h, m->bank);
		}
		if (m->l == 3) continue;
		if (f->kept && n >= f->first && m->l == OP && (i->shape < 5)) hide(i, bound);
		const float z = m->z + seq; seq += step;
		/* what is half through for the VDP1 alone is drawn twice, see below */
		if (textured && !lines && (m->black || c->CMDPMOD & 0x100 || (mode & 3) != 3) && short_way(i, far, m, z)) continue;
		const Tex *const t = m->t; const int kind = m->kind, black = m->black, add = m->add;
		s16 clip[4]; memcpy(clip, bound, 8);
		D.l = m->l; D.z = z; D.h = m->h; D.alpha = m->alpha;
		D.gouraud = (mode & 4) && !black ? (textured ? 1 : 2) : 0; if (!lines) own = tint; D.tint = own; D.tinted = (tinted || lines) && !black; D.half = mode == 2 || mode == 6; D.flat = black ? 0 : mul_of(&own) >> D.half & (D.half ? 0x7F7F7F : 0xFFFFFF); D.plus = D.tinted && textured ? plus_of(&own) : 0;
		float u0 = 0, u1 = m->iu, v0 = 0, v1_ = m->iv, s;
		if (c->CMDCTRL & 0x10) { s = u0; u0 = u1; u1 = s; }
		if (c->CMDCTRL & 0x20) { s = v0; v0 = v1_; v1_ = s; }
		P p[4] = { { i->x[0], i->y[0], u0, v0 }, { i->x[1], i->y[1], u1, v0 }, { i->x[2], i->y[2], u1, v1_ }, { i->x[3], i->y[3], u0, v1_ } };
		if (!textured) {
			u32 k = q.color, e[3] = { k >> 10 & 31, k >> 5 & 31, k & 31 };
			if (D.gouraud) {                             /* no texture: the exact colour in each corner */
				for (int m = 0; m < 4; m++) for (int b = 0; b < 3; b++) { int g = (i->gouraud[m] >> (b * 5) & 31) - 16 + (int)e[b]; p[m].c[b] = g < 0 ? 0 : g > 31 ? 31 : g; }
			} else if (!black) D.flat = tinted_channel(e[0], 0) << 16 | tinted_channel(e[1], 1) << 8 | tinted_channel(e[2], 2);
		} else if (D.gouraud) for (int m = 0; m < 4; m++) for (int b = 0; b < 3; b++) p[m].c[b] = i->gouraud[m] >> (b * 5) & 31;
		if (D.gouraud == 1 && !((i->gouraud[0] ^ i->gouraud[1] | i->gouraud[0] ^ i->gouraud[2] | i->gouraud[0] ^ i->gouraud[3]) & 0x7FFF)) { u32 a; color_of(p, &a, &D.plus); D.flat = a & 0xFFFFFF; D.gouraud = 0; }      /* the same light everywhere */
		if (i->shape == 5 || i->shape == 6 || i->shape == 7) {      /* lines: as wide as a dot */
			int lines = i->shape == 6 ? 1 : 4;
			for (int m = 0; m < lines; m++) {
				P a = p[m], b = p[(m + 1) & 3];
				float dx = fabsf(b.x - a.x), dy = fabsf(b.y - a.y);
				if (dx >= dy) { if (a.x > b.x) { P t_ = a; a = b; b = t_; } b.x += 1; P o[4] = { a, b, b, a }; o[2].y += 1; o[3].y += 1; clipped(o, clip); }
				else { if (a.y > b.y) { P t_ = a; a = b; b = t_; } b.y += 1; P o[4] = { a, a, b, b }; o[1].x += 1; o[2].x += 1; clipped(o, clip); }
			}
			continue;
		}
		if (i->shape >= 2) {                             /* the corners are dots, the quad covers them */
			float mx = (p[0].x + p[1].x + p[2].x + p[3].x) * 0.25f, my = (p[0].y + p[1].y + p[2].y + p[3].y) * 0.25f;
			/* a side without length: it is a row of dots (the title of Grandia is made of them), and gets their width */
			const int flat = p[0].x == p[3].x && p[0].y == p[3].y && p[1].x == p[2].x && p[1].y == p[2].y ? 1 : p[0].x == p[1].x && p[0].y == p[1].y && p[2].x == p[3].x && p[2].y == p[3].y ? 3 : 0;
			const int down = flat && fabsf(p[2].y - p[0].y) > fabsf(p[2].x - p[0].x);
			for (int m = 0; m < 4; m++) {
				const int second = m == 2 || m == flat + (flat == 1 ? 2 : -2);       /* D, C or B, C */
				if (flat && !down ? second : p[m].y >= my) p[m].y += 1;
				if (flat && down ? second : p[m].x >= mx) p[m].x += 1;
			}
		}
		/* at the edge of the screen the PowerVR cuts by itself: only what goes far beyond is cut here. Above and below see bars() */
		for (int k = 0; k < 2; k++) { if (clip[k] <= 0) clip[k] = -beyond[k]; if (clip[k + 2] >= beyond[k]) clip[k + 2] = beyond[k] * 2; }
		const int whole = i->shape < 2 || (!textured && !D.gouraud);
		if ((mode == 3 || mode == 7) && !black && !(c->CMDPMOD & 0x100)) {
			/* half through only over what the VDP1 has drawn, not over the screens behind: there it is not. So one that is
			 * not lies below everything of the VDP1, and the mixture on it is itself */
			D.l = kind == 2 ? OP : PT; D.z = m->z - 0.5f + seq * 0.4f; D.alpha = 255;
			D.h = head(D.l, 0, t ? ring_mem + t->mem : 0, t ? t->lw : 0, t ? t->lh : 0, 1); if (m->bank != 255) NUMBERS(D.h, m->bank);
			if (!add && m->alpha == 128) { if (whole) clipped(p, clip); else divided(p, clip); }
			D.z = z; D.l = m->l; D.h = m->h; D.alpha = m->alpha;
		}
		if (whole) clipped(p, clip); else divided(p, clip);
	}
	if (f->kept) { hides = all_hidden(width * sx / D.fx, height * sy / D.fy); if (hides) forget_old(f); }
}

/* ---- text and boxes for the menu */
static struct { float x, y, w, h; u32 argb; int glyph; } over[1200]; static int overs;
static void font_make(void) {
	/* the letters of the console, 12 x 24, in a texture of 256 x 256 */
	static u16 *px; px = calloc(256 * 256, 2);
	for (int n = 1; n < 191; n++) {
		int c = n < 95 ? n + 32 : n + 65;                /* Latin 1: 33 to 126, 160 to 255 */
		static u16 one[24 * 16]; memset(one, 0, sizeof one);
		bfont_draw_ex(one, 12, 0xFFFF, 0, 16, false, c, false, false);
		int gx = n % 20 * 12, gy = n / 20 * 24;
		for (int y = 0; y < 24; y++) for (int x = 0; x < 12; x++) if (one[y * 12 + x]) px[(gy + y) * 256 + gx + x] = 0xFFFF;
	}
	textures_begin();
	for (int by = 0; by < 32; by++) for (int bx = 0; bx < 32; bx++) {
		for (int i = 0; i < 64; i++) dots[i] = px[(by * 8 + (order[i] >> 3)) * 256 + bx * 8 + (order[i] & 7)];
		put_square(font_mem + (place(bx, by, 5, 5) << 7), dots);
	}
	for (int i = 0; i < 64; i++) dots[i] = order[i] >> 3 & 1 ? 0x8000 : 0;       /* every second line is dark */
	put_square(lines_mem, dots);
	textures_end();
	free(px);
}
int video_text_width(const char *t) { return strlen(t) * 12; }
void video_text(float x, float y, u32 color, const char *t) {
	for (; *t; t++, x += 12) {
		int c = (u8)*t, n = c > 32 && c < 127 ? c - 32 : c > 159 ? c - 65 : 0;
		if (n && overs < 1200) { over[overs].x = x; over[overs].y = y; over[overs].argb = color; over[overs++].glyph = n; }
	}
}
void video_box(float x, float y, float w, float h, u32 color) {
	if (overs < 1200) { over[overs].x = x; over[overs].y = y; over[overs].w = w; over[overs].h = h; over[overs].argb = color; over[overs++].glyph = 0; }
}
static void overlay(void) {
	int filter = video_filter; video_filter = 0;
	sx = sy = 1; ox = oy = 0;
	float z = 68.5f;
	if (filter & 2) {
		Head h = head(TR, 0, lines_mem, 3, 3, 0);
		rect(TR, &h, 0, 0, 640, 480, 66, 0, 0, 80, 60, 0x60000000, 0);
	}
	if (video_dim) { Head h = head(TR, 0, 0, 0, 0, 0); rect(TR, &h, 0, 0, 640, 480, 67, 0, 0, 0, 0, 0x90000000, 0); }
	for (int i = 0; i < overs; i++) {
		if (over[i].glyph) {
			int c = over[i].glyph; float u = c % 20 * 12 / 256.0f, v = c / 20 * 24 / 256.0f;
			Head h = head(TR, 0, font_mem, 8, 8, 0);
			rect(TR, &h, over[i].x, over[i].y, over[i].x + 12, over[i].y + 24, z, u, v, u + 12 / 256.0f, v + 24 / 256.0f, over[i].argb, 0);
		} else { Head h = head(TR, 0, 0, 0, 0, 0); rect(TR, &h, over[i].x, over[i].y, over[i].x + over[i].w, over[i].y + over[i].h, z, 0, 0, 0, 0, over[i].argb, 0); }
	}
	overs = 0; video_filter = filter;
}

/* ---- the picture */
static void begin(void) {
	for (int i = 0; i < 2; i++) { list[i].at = list[i].start; memset(&list[i].last, 0, 32); }
	blended_n = 0; memset(first_of, 0xFF, sizeof first_of);
}
static void to_chip(const void *from, u32 bytes) { sq_fast_cpy(SQ_MASK_DEST((void *)PVR_TA_INPUT), from, bytes >> 5); }
static void finish(void) {
	overlay();
	u64 t = timer_us_gettime64();
	pvr_wait_ready(); send_colors();
	pvr_scene_begin();
	pvr_list_begin(PVR_LIST_OP_POLY);
	sq_lock((void *)PVR_TA_INPUT); to_chip(list[OP].start, (u8 *)list[OP].at - (u8 *)list[OP].start); sq_unlock();
	pvr_list_finish();
	pvr_list_begin(PVR_LIST_TR_POLY);
	sq_lock((void *)PVR_TA_INPUT);
	for (int c = 0; c < 72; c++) for (int i = first_of[c]; i != 0xFFFF; i = blended_next[i]) to_chip(blended + i, sizeof(Quad));
	sq_unlock();
	pvr_list_finish();
	pvr_list_begin(PVR_LIST_PT_POLY);
	sq_lock((void *)PVR_TA_INPUT); to_chip(list[PT].start, (u8 *)list[PT].at - (u8 *)list[PT].start); sq_unlock();
	pvr_list_finish();
	pvr_scene_finish();
	video_stats.ms_send += timer_us_gettime64() - t;
}
static void size_of(const Vdp2 *r) {
	static const u16 w[4] = { 320, 352, 640, 704 };
	width = w[r->TVMD & 3]; height = (r->TVMD >> 4 & 3) == 0 ? 224 : (r->TVMD >> 4 & 3) == 1 ? 240 : 256;
	int one = height;
	if ((r->TVMD >> 6 & 3) == 3) height *= 2;
	sx = 640.0f / width;
	sy = video_full || one > 240 ? 480.0f / height : 2.0f * one / height;
	ox = 0; oy = (480 - height * sy) * 0.5f;
}
static void bars(void) {                      /* black above and below the picture, over everything but the menu */
	if (oy < 0.5f) return;
	const Head h = head(OP, 0, 0, 0, 0, 0); Vert *v;
	for (int k = 0; k < 2; k++) if ((v = room(OP, &h, 4))) for (int i = 0; i < 4; i++) vert(v + i, i == 3, i & 1 ? 640 : 0, (k ? 480 - oy : 0) + (i & 2 ? oy : 0), 66, 0, 0, 0xFF000000, 0);
}
/* Many games bring a new picture only every second or third time. What would be the same again is not drawn again. */
static int nothing_new(void) {
	static Vdp2Band was[8]; static int bands = -1, again, figures; static u16 since; static u32 wrote;
	const int n = vdp2_bands ? vdp2_bands : 1; u32 text = overs; for (u32 *w = (u32 *)over, *e = (u32 *)(over + overs); w != e; w++) text = text * 33 ^ *w;
	int same = !moved && bands == vdp2_bands && n <= 8 && since && since <= video_now;
	for (int b = 0; b < n && same; b++) {     /* TVSTAT, HCNT and VCNT tell where the beam is */
		const Vdp2Band *k = vdp2_band + b; const Vdp2 *r = vdp2_bands ? &k->regs : Vdp2Regs;
		same = (!vdp2_bands || k->line == was[b].line) && r->TVMD == was[b].regs.TVMD && r->EXTEN == was[b].regs.EXTEN && !memcmp((const char *)r + 12, (const char *)&was[b].regs + 12, sizeof *r - 12);
	}
	/* The same figures, no screen has moved, only dots or colours are new: a clock, or the water of Sonic R. Its figures move in every second
	 * picture. While time is short that can wait for the next picture, but never for two */
	const int still = same; same = same && text == wrote && vdp2_last < since && cram_last < since && again < 30;
	if (same) { again++; overs = 0; return 1; }
	if (saturn_skip) return 0;
	if (still && figures && saturn_clock < 256) { figures = 0; overs = 0; return 1; }
	figures = moved && frame[!back].n > 64;
	for (int b = 0; b < n && b < 8; b++) { was[b].line = vdp2_band[b].line; was[b].regs = vdp2_bands ? vdp2_band[b].regs : *Vdp2Regs; }
	bands = vdp2_bands; wrote = text; moved = again = 0; since = video_now + 1;
	return 0;
}
static void draw(void) {
	u64 t = timer_us_gettime64();
	frame_no++;
	begin();
	const Vdp2 *r = vdp2_bands ? &vdp2_band[0].regs : Vdp2Regs;
	size_of(r);
	if (r->TVMD & 0x8000) {
		textures_begin();
		make_colors(r);
		int n = vdp2_bands ? vdp2_bands : 1, scale = height > 256 ? 2 : 1;
		tidy = 0;
	again:
		bars();
		for (int b = 0; b < n; b++) {
			const Vdp2 *q = vdp2_bands ? &vdp2_band[b].regs : Vdp2Regs;
			int y0 = b ? vdp2_band[b].line * scale : 0, y1 = b + 1 < n ? vdp2_band[b + 1].line * scale : height;
			if (y1 > height) y1 = height;
			if (y0 >= y1 || !(q->TVMD & 0x8000)) continue;
			back_screen(q, y0, y1); cover(q, y0, y1);
			screens(q, y0, y1, b);
		}
		if (tidy) { tidy = 0; tidied = frame_no; for (int k = 0; k < 6; k++) ring[k].size = 0; begin(); goto again; }
		sprites(r); covered = -1;
		textures_end();
	}
	video_stats.ms_make += timer_us_gettime64() - t;
	finish();
	video_stats.pictures++; jit_line[2] = 0;
	if (++video_now >= 65000) video_flush();
}
void video_again(void) { moved = 1; draw(); }
void video_flush(void) {
	moved = 1; video_now = 2; jit_line[2] = 0; for (int k = 0; k < 2; k++) for (int n = 0; n < frame[k].n; n++) frame[k].item[n].c.CMDLINK = 2;
	 vdp1_last = vdp2_last = cram_last = 1; cram_done = 0; color_mode = -1;
	memset(vdp1_time, 0, sizeof vdp1_time); memset(vdp2_time, 0, sizeof vdp2_time); memset(vdp2_page, 0, sizeof vdp2_page); memset(cram_time, 0, sizeof cram_time);
	memset(colors_time, 0, sizeof colors_time); memset(big_time, 0, sizeof big_time); memset(color_time, 0, sizeof color_time); memset(offset_time, 0, sizeof offset_time);
	for (int i = 0; i < 6; i++) { ring[i].time = 0; if (ring[i].lw) forget(ring + i); }
	memset(bank, 0, sizeof bank); memset(set, 0, sizeof set); set_quarters = 0; lut_clear();
	tex_clear();
	vdp2_touched = 1;
}
int video_init(void) {
	pvr_init_params_t p = { { PVR_BINSIZE_16, 0, PVR_BINSIZE_16, 0, PVR_BINSIZE_16 }, 896 * 1024, 0, 0, 1, 2, 0 };
	if (pvr_init(&p)) return -1;
	pvr_set_bg_color(0, 0, 0);
	PVR_SET(PVR_CHEAP_SHADOW, 0x100);
	for (int i = 0; i < 6; i++) { const int n = 1 << (i == 4 ? 14 : i == 5 ? 12 : 13); if (!(ring[i].sq = calloc(n, sizeof(Square))) || !(ring[i].names = calloc(n >> 3, sizeof *ring[i].names))) return -1; }
	pvr_set_pal_format(PVR_PAL_ARGB1555); for (int k = 0; k < 1024; k++) pvr_set_pal_entry(k, 0);
	tables(); heads(); lights();
	u32 all = pvr_mem_available() & ~0xFFF, at = (u32)pvr_mem_malloc(all - 0x1000);
	if (!at) return -1;
	at = ((at & 0x7FFFFF) + 0x7FF) & ~0x7FF; all -= 0x2000;
	font_mem = at; lines_mem = at + 0x20000; layer_mem = at + 0x20800; ring_mem = layer_mem + LAYER_MEM; ring_size = all - 0x20800 - LAYER_MEM;
	if (!(small = calloc(SMALL, sizeof *small))) return -1;
	list[OP].start = memalign(32, OP_ROOM * 32); list[PT].start = memalign(32, PT_ROOM * 32); blended = memalign(32, BLENDED * sizeof(Quad)); blended_next = malloc(BLENDED * 2);
	frame[0].item = memalign(32, ITEMS * sizeof(Item)); frame[1].item = memalign(32, ITEMS * sizeof(Item));
	if (!list[OP].start || !list[PT].start || !blended || !blended_next || !frame[0].item || !frame[1].item) return -1;
	list[OP].end = list[OP].start + OP_ROOM - 1; list[PT].end = list[PT].start + PT_ROOM - 1;
	font_make();
	video_flush();
	printf("SAT video: %lu KB for sprites\n", (unsigned long)ring_size >> 10);
	return 0;
}

/* The end of the memory for sprites, for something else: where it is, for the 64-bit area; 0: no more. bytes 0: all is given back */
u32 video_lend(u32 bytes) {
	static u32 all; if (!all) all = ring_size;
	if (bytes ? ring_size < bytes + (700 << 10) : ring_size == all) return 0;
	pvr_wait_ready(); pvr_wait_render_done();
	ring_size = bytes ? ring_size - bytes : all; video_flush();
	return bytes ? 0xA4000000 + ring_mem + ring_size : 0;
}

/* ---- the interface of a video core */
static int i_init(void) { return 0; } static void i_exit(void) { } static void i_size(unsigned a, unsigned b, int c) { } static int i_zero(void) { return 0; } static void i_none(void) { }
/* A film can be written over the picture that is shown, behind the beam: Grandia waits until half of it is on the screen, copies the upper
 * half and, when the picture is over, the lower one. The Saturn shows all of the old one until then. Here it is drawn in between and
 * would be cut in two, so the last picture stays, but never twice in a row */
static int half_written(void) {
	static int held; const struct Vdp2Pour p = vdp2_pour; const Vdp2 *r = Vdp2Regs; vdp2_pour.bytes = 0;
	if (p.bytes >= 0x4000 && !held && !(r->TVMD & 0xC0)) for (int n = 0; n < 2; n++) {
		const int c = r->CHCTLA >> n * 8, color = n ? c >> 4 & 3 : c >> 4 & 7;
		if (!(r->BGON >> n & 1) || !(c & 2)) continue;       /* only a screen that is one big picture */
		const u32 base = (r->MPOFN >> n * 4 & 7) << 17, pitch = (c & 8 ? 1024 : 512) * (color == 0 ? 1 : color == 1 ? 2 : color < 4 ? 4 : 8) >> 1, h = c & 4 ? 512 : 256;
		if (p.from < base || p.to > base + pitch * h) continue;
		const int down = (n ? r->SCYIN1 : r->SCYIN0) & (h - 1), top = (int)((p.from - base) / pitch) - down, end = (int)((p.to - 1 - base) / pitch) + 1 - down;
		if (top < p.first && end <= p.last + 1 && end > height / 20 && (top > height / 20 || end < height - height / 20)) return held = 1;
	}
	return held = 0;
}
static void i_end(void) { if (half_written()) { video_stats.same++; return; } if (nothing_new()) video_stats.same++; else if (!saturn_skip) draw(); }
static void i_native(int *w, int *h, int *i) { *w = width; *h = height; *i = 0; } static void i_gl(int *w, int *h) { *w = width; *h = height; }
VideoInterface_struct VIDPowerVR = {
	3, "PowerVR", i_init, i_exit, i_size, i_zero, i_zero, v_start, i_none, v_normal, v_scaled, v_quad, v_quad, v_quad, v_quad, v_user, v_system, v_local, NULL, NULL,
	i_zero, swap_frames, i_end, i_none, i_gl, i_native, i_none
};

/* what has been drawn into the frame buffers is part of a save state */
int video_save(STATE *f) {
	st_write(&back, sizeof back, 1, f);
	for (int i = 0; i < 2; i++) { struct Frame k = frame[i]; k.item = NULL; st_write(&k, sizeof k, 1, f);
		for (int n = 0; n < k.n; n++) { const Item *m = frame[i].item + n; const u8 end[4] = { m->shape, m->clipping }; st_write(m, sizeof *m, 1, f); st_write(end, 4, 1, f); } }      /* as it was in version 1.92: these two at the end */
	return 0;
}
int video_load(STATE *f) {
	if (f->pos >= f->size) { frame[0].n = frame[1].n = 0; video_flush(); return 0; }      /* from the version for the PC */
	st_read(&back, sizeof back, 1, f); back &= 1;
	for (int i = 0; i < 2; i++) {
		Item *keep = frame[i].item; st_read(&frame[i], sizeof frame[i], 1, f); frame[i].item = keep;
		if ((unsigned)frame[i].n > ITEMS) { frame[i].n = 0; return -1; }
		frame[i].first = frame[i].kept = 0;
		for (int n = 0; n < frame[i].n; n++) { u8 end[4]; st_read(keep + n, sizeof *keep, 1, f); st_read(end, 4, 1, f); keep[n].shape = end[0]; keep[n].clipping = end[1]; }
	}
	video_flush();
	return 0;
}
