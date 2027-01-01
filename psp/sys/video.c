/* The picture: takes the polygons of ge.c for the PowerVR, and has letters and boxes for the menu. (c) 2026 Pascal Papara. GPL v3 or later. */
#include <kos.h>
#include <dc/sq.h>
#include <dc/biosfont.h>
#include <malloc.h>
#include <string.h>
#include <stdlib.h>
#include "draw.h"
#include "dc.h"
int video_smooth = 1; struct Video video_stats;

/* ---- textures. What is given back is still being shown: its memory is free two pictures later */
#define TEXTURES 700
#define SCREENS 19                                  /* the size of a picture that was drawn: 512 x 288, in rows */
#define SCREEN_BYTES (512 * 288 * 2)
static struct Tx { pvr_ptr_t p; u8 lw, lh, format, used, flat, size; } tex[TEXTURES]; static s16 spare[TEXTURES]; static int spares;
static struct { pvr_ptr_t p; int when, size; } gone[TEXTURES * 2]; static int gones, scene_no;
static u32 part[1024];
/* places of textures that are gone, by their size: the next one of that size takes it. pvr_mem_malloc keeps its lists in the video memory and is slow */
#define POOLED 64
static struct { int n; pvr_ptr_t p[POOLED]; } pool_[SCREENS + 1];
static void place_free(pvr_ptr_t p, int k) { if (pool_[k].n < POOLED) pool_[k].p[pool_[k].n++] = p; else pvr_mem_free(p); }
static void collect(int all) { int k = 0; for (int i = 0; i < gones; i++) if (all || scene_no - gone[i].when > 2) place_free(gone[i].p, gone[i].size); else gone[k++] = gone[i]; gones = k; }
static void pool_empty(void) { for (int i = 0; i <= SCREENS; i++) while (pool_[i].n) pvr_mem_free(pool_[i].p[--pool_[i].n]); }
static pvr_ptr_t place(int k) {                     /* for 32 << k bytes */
	if (pool_[k].n) return pool_[k].p[--pool_[k].n];
	u32 size = k == SCREENS ? SCREEN_BYTES : 32u << k; pvr_ptr_t p = pvr_mem_malloc(size); if (p) return p;
	collect(0); if (pool_[k].n) return pool_[k].p[--pool_[k].n]; pool_empty(); p = pvr_mem_malloc(size); if (p) return p;
	if (gones) { collect(1); if (pool_[k].n) return pool_[k].p[--pool_[k].n]; pool_empty(); } do { p = pvr_mem_malloc(size); while (!p && pvr_mem_available() > size + (32 << 10) && pages_closer()) p = pvr_mem_malloc(size); } while (!p && pages_less()); return p;
}
/* pages of the program need the memory */
void video_less(void) { ge_less(); collect(1); pool_empty(); }
static int log2_(int n) { int l = 0; while (1 << l < n) l++; return l; }
#define TWIDDLE(x, y) ((part[(y) & k] | part[(x) & k] << 1) + (((w > h ? (x) : (y)) >> lm) << (2 * lm)))
#define OUT(q) __asm__("pref @%0" : : "r"(q) : "memory")
u32 draw_all;
static void upload(pvr_ptr_t to, const void *from, int w, int h, int bits, int pw, int ph, int turn) {       /* turn: 0, or the format + 1 */
	int m = w < h ? w : h, k = m - 1, lm = log2_(m); u32 q0 = (u32)sq_open((u32)to);
	if (bits == 16 && turn) {                               /* squares of 4 x 4 points at once */
		const u32 *s = from; u32 all = ~0u, keep = turn == T_1555 + 1 ? 0x83E083E0 : turn == T_565 + 1 ? 0x07E007E0 : 0xF0F0F0F0, low = turn == T_4444 + 1 ? 0x000F000F : 0x001F001F; int by = turn == T_1555 + 1 ? 10 : turn == T_565 + 1 ? 11 : 8, r = w / 2;
#define TURN(n, x) { u32 v_ = (x); all &= v_; q[n] = (v_ & keep) | (v_ & low) << by | (v_ >> by & low); }
#define ALL_(by) for (int y = 0; y < ph; y += 4) for (int x = 0; x < pw; x += 4) { u32 *q = (u32 *)(q0 + TWIDDLE(x, y) * 2); const u32 *p = s + y * r + x / 2; \
			u32 a0 = p[0], a1 = p[1]; p += r; u32 b0 = p[0], b1 = p[1]; p += r; u32 c0 = p[0], c1 = p[1]; p += r; u32 d0 = p[0], d1 = p[1]; \
			TURN(0, (a0 & 0xFFFF) | b0 << 16) TURN(1, a0 >> 16 | (b0 & 0xFFFF0000)) TURN(2, (c0 & 0xFFFF) | d0 << 16) TURN(3, c0 >> 16 | (d0 & 0xFFFF0000)) TURN(4, (a1 & 0xFFFF) | b1 << 16) TURN(5, a1 >> 16 | (b1 & 0xFFFF0000)) TURN(6, (c1 & 0xFFFF) | d1 << 16) TURN(7, c1 >> 16 | (d1 & 0xFFFF0000)) OUT(q); }
		if (by == 10) ALL_(10) else if (by == 11) ALL_(11) else ALL_(8)
		draw_all = all;
	} else if (bits == 16) {                               /* squares of 4 x 4 points at once */
		const u16 *s = from; for (int y = 0; y < ph; y += 4) for (int x = 0; x < pw; x += 4) {
			u32 *q = (u32 *)(q0 + TWIDDLE(x, y) * 2); const u16 *a = s + y * w + x, *b = a + w, *c = b + w, *d = c + w;
#define TWO(p, r) ((p) | (u32)(r) << 16)
			q[0] = TWO(a[0], b[0]); q[1] = TWO(a[1], b[1]); q[2] = TWO(c[0], d[0]); q[3] = TWO(c[1], d[1]); q[4] = TWO(a[2], b[2]); q[5] = TWO(a[3], b[3]); q[6] = TWO(c[2], d[2]); q[7] = TWO(c[3], d[3]); OUT(q);
		}
	} else if (bits == 8) {                         /* 4 x 8 */
		const u8 *s = from; for (int y = 0; y < ph; y += 8) for (int x = 0; x < pw; x += 4) {
			u32 *q = (u32 *)(q0 + TWIDDLE(x, y)); const u8 *a = s + y * w + x;
			for (int j = 0; j < 2; j++, a += w * 4) { const u8 *b = a + w, *c = b + w, *d = c + w; q[j * 4] = a[0] | b[0] << 8 | a[1] << 16 | (u32)b[1] << 24; q[j * 4 + 1] = c[0] | d[0] << 8 | c[1] << 16 | (u32)d[1] << 24; q[j * 4 + 2] = a[2] | b[2] << 8 | a[3] << 16 | (u32)b[3] << 24; q[j * 4 + 3] = c[2] | d[2] << 8 | c[3] << 16 | (u32)d[3] << 24; } OUT(q);
		}
	} else {                                        /* 8 x 8 */
		const u8 *s = from; for (int y = 0; y < ph; y += 8) for (int x = 0; x < pw; x += 8) {
			u32 *q = (u32 *)(q0 + TWIDDLE(x, y) / 2);
#define FOUR(a, b) ((u32)(((a) & 15) | ((b) & 15) << 4 | ((a) & 0xF0) << 4 | ((b) & 0xF0) << 8))
			for (int i = 0; i < 8; i++) { const u8 *a = s + (y + (i >> 1 & 1) * 4) * (w / 2) + x / 2 + (i & 1) + (i >> 2) * 2, *b = a + w / 2, *c = b + w / 2, *d = c + w / 2; q[i] = FOUR(*a, *b) | FOUR(*c, *d) << 16; } OUT(q);
		}
	}
	sq_close(); video_stats.texels += pw * ph;
}
static int slot_for(int old, int lw, int lh, int format, int flat) {
	int bits = format == T_PAL4 ? 4 : format == T_PAL8 ? 8 : 16, size = flat ? SCREENS : lw + lh + log2_(bits) - 8; if (size < 0) size = 0; int i = old;
	/* the place of the old one may still be on its way to the screen: a new one */
	if (i >= 0) draw_free(i); if (!spares) return -1; pvr_ptr_t p = place(size); if (!p) return -1;
	i = spare[--spares]; tex[i].p = p; tex[i].lw = lw; tex[i].lh = lh; tex[i].used = 1; tex[i].format = format; tex[i].flat = flat; tex[i].size = size; return i;
}
int draw_texture(int old, int w, int h, int format, const void *s, int pw, int ph) { int turn = format & T_TURN ? (format & 15) + 1 : 0; format &= 15; int i = slot_for(old, log2_(w), log2_(h), format, 0); if (i >= 0 && s) upload(tex[i].p, s, w, h, format == T_PAL4 ? 4 : format == T_PAL8 ? 8 : 16, pw, ph, turn); return i; }
void draw_part(int t, int x, int y, int w, int h, const u8 *s) {
	volatile u16 *q = (volatile u16 *)tex[t].p; for (int j = 0; j < h; j += 2, s += w * 2) { u32 b = part[y + j] >> 1; for (int i = 0; i < w; i++) q[b | part[x + i]] = s[i] | s[i + w] << 8; } video_stats.texels += w * h;
}
void draw_free(int t) {
	if (t < 0 || !tex[t].used) return; if (gones == TEXTURES * 2) collect(1);
	gone[gones].p = tex[t].p; gone[gones].size = tex[t].size; gone[gones++].when = scene_no; tex[t].used = 0; spare[spares++] = t;
}
static u32 pal_copy[1024]; static int pal_a = 1024, pal_z;       /* goes to the chip when the picture before is drawn */
void draw_palette(int from, int n, const u32 *c) { memcpy(pal_copy + from, c, n * 4); if (from < pal_a) pal_a = from; if (from + n > pal_z) pal_z = from + n; }
static void pal_out(void) { for (; pal_a < pal_z; pal_a++) PVR_SET(PVR_PALETTE_TABLE_BASE + pal_a * 4, pal_copy[pal_a]); pal_a = 1024; pal_z = 0; }
static u32 fog_;
void draw_fog(u32 c) { fog_ = c & 0xFFFFFF; }

/* ---- three lists of polygons in memory; they go to the chip when the picture is complete */
#define CHUNK 256                                   /* corners */
#ifndef CHUNKS
#define CHUNKS 80
#endif
static Corner *pool; static s16 room[CHUNKS]; static int rooms, sent;     /* sent: the scene has begun, and the list of the opaque ones is open */
static struct { s16 first, last, look_ok; Look look; } list[LISTS]; static s16 next_of[CHUNKS]; static u16 fill[CHUNKS];
static int now_list; static Look current; static int lost; static Corner nowhere[CHUNK + 4] __attribute__((aligned(32)));
static const u8 kind[LISTS] = { 0, 4, 2 };          /* opaque, punch-through, translucent */
static int white = -1, font = -1;
static void scene_start(void), corners_out(int l, int small), scene_end(void);
static void clear(void) { if (sent) scene_end(); rooms = CHUNKS; for (int i = 0; i < CHUNKS; i++) room[i] = CHUNKS - 1 - i; for (int i = 0; i < LISTS; i++) { list[i].first = list[i].last = -1; list[i].look_ok = 0; } lost = 0; }
static Corner *space(int l, int n) {
	int c = list[l].last;
	if (c < 0 || fill[c] + n > CHUNK) {
		if (!rooms && draw_early && list[L_OPAQUE].first >= 0) { if (!sent) { scene_start(); pvr_list_begin(PVR_LIST_OP_POLY); sent = 1; } corners_out(L_OPAQUE, 0); }
		if (!rooms) { lost = 1; video_stats.lost++; return NULL; }
		c = room[--rooms]; next_of[c] = -1; fill[c] = 0; if (list[l].last < 0) list[l].first = c; else next_of[list[l].last] = c; list[l].last = c;
	}
	return pool + c * CHUNK + fill[c];
}
static void head(u32 *h, const Look *l) {
	int s = l->tex >= 0 && tex[l->tex].used ? l->tex : l->fog ? white : -1, t = s >= 0, off = t && (l->offset || l->fog), clip = l->tile[0] || l->tile[1] || l->tile[2] < 19 || l->tile[3] < 14; const struct Tx *x = &tex[t ? s : 0];
	static const u8 depth[4] = { 6, 7, 4, 0 }, form[6] = { 0, 1, 2, 5, 6, 1 };
	h[0] = 0x80840000 | kind[l->list] << 24 | (clip ? 2 << 16 : 0) | t << 3 | off << 2 | (!l->flat) << 1;
	h[1] = (u32)(l->list == L_CUT ? 6 : depth[l->depth]) << 29 | (u32)l->cull << 27 | (l->write || l->list != L_BLEND ? 0 : 1 << 26) | t << 25 | off << 24 | (!l->flat) << 23;
	h[2] = (l->list == L_BLEND ? (u32)((l->src & 7) == B_DST ? 6 : l->src) << 29 | (u32)l->dst << 26 : 1u << 29) | (l->fog ? 1 : 2) << 22 | (l->list != L_OPAQUE) << 20 | (!l->texalpha) << 19 | l->clamp_u << 16 | l->clamp_v << 15 | (l->smooth && video_smooth) << 13
	     | 1 << 8 | (t ? l->env << 6 | (x->lw - 3) << 3 | (x->lh - 3) : 0);
	h[3] = t ? (u32)form[x->format] << 27 | (u32)x->flat << 26 | (x->format == T_PAL4 || x->format == T_PAL8 ? (u32)l->pal << 21 : 0) | ((u32)x->p & 0x7FFFFF) >> 3 : 0;
	h[4] = h[5] = h[6] = h[7] = 0;
}
void draw_look(const Look *l) { current = *l; now_list = l->list; if (list[now_list].look_ok && memcmp(l, &list[now_list].look, sizeof *l)) list[now_list].look_ok = 0; }
Corner *draw_room(int n) {
	Corner *c = space(now_list, n + 2); if (!c) return nowhere; int chunk = list[now_list].last;
	if (!list[now_list].look_ok) {
		const Look *l = &current; u32 *u = (u32 *)c; memset(u, 0, 32); u[0] = 0x20000000 | kind[now_list] << 24; for (int i = 0; i < 4; i++) u[4 + i] = l->tile[i]; c++;
		head((u32 *)c, l); c++; fill[chunk] += 2; list[now_list].look_ok = 1; list[now_list].look = *l;
	}
	return c;
}
int draw_left(void) { int c = list[now_list].last; return c < 0 || lost || fill[c] > CHUNK - 4 ? 0 : CHUNK - 4 - fill[c]; }      /* how many more fit in without a new piece of memory */
void draw_done(int n) { int c = list[now_list].last; if (c >= 0 && !lost) fill[c] += n; }
int draw_begin(void) { clear(); return 1; }

/* ---- letters and boxes */
static struct { float x, y, w, h; u32 argb; int glyph; } over[900]; static int overs;
static void font_make(void) {                       /* the letters of the console, 12 x 24, in 256 x 256 */
	u16 *px = calloc(256 * 256, 2); static u16 one[24 * 16]; if (!px) return;
	for (int n = 1; n < 191; n++) {
		int c = n < 95 ? n + 32 : n + 65; memset(one, 0, sizeof one);        /* Latin 1: 33 to 126, 160 to 255 */
		bfont_draw_ex(one, 12, 0xFFFF, 0, 16, false, c, false, false);
		for (int y = 0; y < 24; y++) for (int x = 0; x < 12; x++) if (one[y * 12 + x]) px[(n / 20 * 24 + y) * 256 + n % 20 * 12 + x] = 0xFFFF;
	}
	font = draw_texture(-1, 256, 256, T_1555, px, 256, 256); for (int i = 0; i < 64; i++) px[i] = 0xFFFF; white = draw_texture(-1, 8, 8, T_565, px, 8, 8); free(px);
}
int video_text_width(const char *t) { return strlen(t) * 12; }
void video_text(float x, float y, u32 colour, const char *t) { for (; *t; t++, x += 12) { int c = (u8)*t, n = c > 32 && c < 127 ? c - 32 : c > 159 ? c - 65 : 0; if (n && overs < 900) { over[overs].x = x; over[overs].y = y; over[overs].argb = colour; over[overs++].glyph = n; } } }
void video_box(float x, float y, float w, float h, u32 colour) { if (overs < 900) { over[overs].x = x; over[overs].y = y; over[overs].w = w; over[overs].h = h; over[overs].argb = colour; over[overs++].glyph = 0; } }
static void rect(float x, float y, float w, float h, float u, float v, float uw, float vh, u32 c) { Corner *p = draw_room(4); for (int i = 0; i < 4; i++) p[i] = (Corner){ i == 3 ? END : VERTEX, x + (i & 1) * w, y + (i >> 1) * h, 2e10f, u + (i & 1) * uw, v + (i >> 1) * vh, c, 0 }; draw_done(4); }
static void overlay(void) {
	Look plain = { .tex = -1, .list = L_BLEND, .depth = F_ALWAYS, .src = B_ALPHA, .dst = B_NOT_ALPHA, .env = E_MODULATE_ALPHA, .tile = { 0, 0, 19, 14 } }, text = plain; text.tex = font; text.texalpha = 1;
	for (int i = 0; i < overs; i++) { int c = over[i].glyph; if (c) { draw_look(&text); rect(over[i].x, over[i].y, 12, 24, c % 20 * 12 / 256.f, c / 20 * 24 / 256.f, 12 / 256.f, 24 / 256.f, over[i].argb); } else { draw_look(&plain); rect(over[i].x, over[i].y, over[i].w, over[i].h, 0, 0, 0, 0, over[i].argb); } }
	overs = 0;
}

/* ---- the picture is complete */
static const u8 order[LISTS] = { L_OPAQUE, L_BLEND, L_CUT };
static void corners_out(int l, int small) {
	static Corner half[CHUNK] __attribute__((aligned(32))); const float kx = 1 / view_sx, ky = 1 / view_sy;
	for (int c = list[l].first; c >= 0; room[rooms++] = c, c = next_of[c]) if (fill[c]) {
		Corner *s = pool + c * CHUNK; video_stats.corners += fill[c];
		if (small) {
			memcpy(half, s, fill[c] * sizeof(Corner)); s = half;
			for (int n = 0; n < fill[c]; n++) { u32 f = half[n].flags; if (f >= VERTEX) { half[n].x = (half[n].x - view_ox) * kx; half[n].y = (half[n].y - view_oy) * ky; } else if (f >> 29 == 1) { u32 *t = (u32 *)&half[n] + 4; for (int i = 0; i < 2; i++) { int a = (t[i] * 32 - (i ? view_oy : view_ox)) * (i ? ky : kx), b = ((t[i + 2] + 1) * 32 - (i ? view_oy : view_ox)) * (i ? ky : kx); t[i] = a < 0 ? 0 : a / 32; t[i + 2] = b <= 0 ? 0 : (b - 1) / 32; } } }
		}
		sq_fast_cpy(sq_open(PVR_TA_INPUT), s, fill[c]); sq_close();
	}
	list[l].first = list[l].last = -1; list[l].look_ok = 0;
}
static void send_list(int l, int small) { if (!(sent && l == L_OPAQUE)) pvr_list_begin(l == L_OPAQUE ? PVR_LIST_OP_POLY : l == L_CUT ? PVR_LIST_PT_POLY : PVR_LIST_TR_POLY); corners_out(l, small); pvr_list_finish(); }
static void scene_start(void) { u64 t = timer_us_gettime64(); pvr_wait_ready(); video_stats.us_wait += timer_us_gettime64() - t; pal_out(); PVR_SET(PVR_FOG_VERTEX_COLOR, fog_); pvr_scene_begin(); }
static void scene_end(void) { for (int i = 0; i < LISTS; i++) send_list(order[i], 0); pvr_scene_finish(); sent = 0; scene_no++; }
int draw_sent(void) { return sent; }
void draw_show(void) {
	over_picture(); overlay(); if (sent) pal_out(); else scene_start(); u64 t2 = timer_us_gettime64(); scene_end();
	video_stats.us_send += timer_us_gettime64() - t2; video_stats.shown++; collect(0);
}
int draw_to_texture(int old, int w, int h) {
	if (sent) { clear(); return old; }                  /* has never been on the screen so far, but now it is */
	int i = slot_for(old, log2_(w), log2_(h), T_DRAWN, 1); if (i < 0) { clear(); return -1; } int rw = w < 480 ? w : 480, rh = h < 272 ? h : 288;
	pvr_wait_ready(); pal_out(); PVR_SET(PVR_FOG_VERTEX_COLOR, fog_); if (!pvr_scene_begin_rtt(tex[i].p, rw, rh, w)) { for (int k = 0; k < LISTS; k++) send_list(order[k], 1); pvr_scene_finish(); scene_no++; } clear(); return i;
}
#define RB565(c) ((c) << 11 | ((c) & 0x7E0) | (c) >> 11)
static inline u32 two(u32 c, int f) { if (f == 0) return (c & 0x07E007E0) | (c & 0x001F001F) << 11 | (c >> 11 & 0x001F001F); if (f == 1) return (c & 0x001F001F) << 11 | (c & 0x03E003E0) << 1 | (c >> 10 & 0x001F001F); return (c & 0x000F000F) << 12 | (c & 0x00F000F0) << 3 | (c >> 7 & 0x001E001E); }
static inline u32 one8(u32 c) { return (c & 0xF8) << 8 | (c >> 5 & 0x7E0) | (c >> 19 & 31); }
int draw_frame(int old, const void *at, int width, int format) {
	int i = slot_for(old, 9, 9, T_565, 1); if (i < 0) return -1; u32 *q0 = sq_open((u32)tex[i].p);
	for (int y = 0; y < 272; y++) { u32 *q = (u32 *)((u32)q0 + y * 1024); if (format == 3) { const u32 *s = (const u32 *)at + y * width; for (int x = 0; x < 30; x++, q += 8, s += 16) { for (int k = 0; k < 8; k++) q[k] = one8(s[k * 2]) | one8(s[k * 2 + 1]) << 16; OUT(q); } } else { const u32 *s = (const u32 *)((const u16 *)at + y * width); for (int x = 0; x < 30; x++, q += 8, s += 8) { for (int k = 0; k < 8; k++) q[k] = two(s[k], format); OUT(q); } } }
	sq_close(); video_stats.texels += 480 * 272; return i;
}
int draw_overlay(int old, void *at, int width, int format, u32 key) {       /* nearly always there is nothing: that has to be quick */
	int bytes = format == 3 ? 4 : 2, first = -1; u32 key2 = format == 3 ? key : (key & 0xFFFF) | key << 16; static u8 row[272]; memset(row, 0, sizeof row);
	for (int y = 0; y < 272; y++) { const u32 *p = (const u32 *)((u8 *)at + y * width * bytes), *e = p + 480 * bytes / 4; u32 d = 0, z = 0; for (; p < e; p += 4) { d |= (p[0] ^ key2) | (p[1] ^ key2) | (p[2] ^ key2) | (p[3] ^ key2); z |= p[0] | p[1] | p[2] | p[3]; } if (d) { row[y] = z ? 2 : 1; if (z && first < 0) first = y; } }
	for (int y = 0; y < 272; y++) if (row[y] == 1 || (row[y] && first < 0)) { u32 *p = (u32 *)((u8 *)at + y * width * bytes); for (int k = 0; k < 480 * bytes / 4; k++) p[k] = key2; } if (first < 0) return -1;
	int i = slot_for(old, 9, 9, T_1555, 1), some = 0; if (i < 0) return -1; static u16 line[480] __attribute__((aligned(32)));
	for (int y = 0; y < 272; y++) {
		memset(line, 0, sizeof line); if (row[y] == 2) for (int x = 0; x < 480; x++) { u32 c, q; if (format == 3) { u32 *p = (u32 *)at + y * width + x; c = *p; *p = key; if (c == key || !c) continue; q = one8(c); } else { u16 *p = (u16 *)at + y * width + x; c = *p; *p = key; if (c == (u16)key || !c) continue; q = two(c, format) & 0xFFFF; } line[x] = 0x8000 | (q & 31) | (q >> 1 & 0x7FE0); some = 1; }
		sq_fast_cpy(sq_open((u32)tex[i].p + y * 1024), line, 30); sq_close();
	}
	if (!some) { draw_free(i); return -1; } return i;
}
void video_again(void) { clear(); Look l = { .tex = -1, .list = L_OPAQUE, .depth = F_ALWAYS, .write = 1, .src = B_ONE, .tile = { 0, 0, 19, 14 } }; draw_look(&l); Corner *p = draw_room(4); for (int i = 0; i < 4; i++) p[i] = (Corner){ i == 3 ? END : VERTEX, (i & 1) * 640, (i >> 1) * 480, 1, 0, 0, 0xFF101830, 0 }; draw_done(4); draw_show(); clear(); }
void video_reset(void) { clear(); }
int video_init(void) {
	pvr_init_params_t p = { { PVR_BINSIZE_16, 0, PVR_BINSIZE_16, 0, PVR_BINSIZE_16 }, 768 * 1024, 0, 0, 1, 2, 0 }; if (pvr_init(&p)) return -1;
	pvr_set_bg_color(0, 0, 0); pvr_set_zclip(1e-12f); pvr_set_pal_format(PVR_PAL_ARGB8888); PVR_SET(PVR_CHEAP_SHADOW, 0x100); PVR_SET(0x11C, 96);       /* punch-through from this alpha on */
	for (int i = 0; i < 1024; i++) { u32 v = 0; for (int b = 0; b < 10; b++) v |= (i >> b & 1) << (2 * b); part[i] = v; }
	for (int i = 0; i < TEXTURES; i++) spare[spares++] = i; pool = memalign(32, CHUNKS * CHUNK * sizeof(Corner)); if (!pool) return -1; clear(); font_make(); return font < 0;
}
