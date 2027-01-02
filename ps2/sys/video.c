/* The picture: takes the polygons of the graphics chip for the PowerVR, and has letters and boxes for the menu.
 * (c) 2027 Pascal Papara. GPL v3 or later. */
#include <kos.h>
#include <dc/sq.h>
#include <dc/biosfont.h>
#include <string.h>
#include <stdlib.h>
#include "draw.h"
#include "film.h"
#include "dc.h"

int video_smooth = 1; struct Video video_stats;

/* ---- textures. What is given back is still being shown: its memory is free two pictures later */
#define TEXTURES 1100
static struct { pvr_ptr_t p; u8 lw, lh, format, used, flat; } tex[TEXTURES]; static s16 spare[TEXTURES]; static int spares;
static struct { pvr_ptr_t p; int when, size; } gone[TEXTURES * 2]; static int gones, scene_no;
static u32 part[512];                               /* the shorter side counts, and that is at most 512 */
/* places of textures that are gone, by their size: the next one of that size takes it. pvr_mem_malloc keeps its lists in the video memory and is slow */
#define POOLED 48
static struct { int n; pvr_ptr_t p[POOLED]; } pool_[21];
static void place_free(pvr_ptr_t p, int k) { if (pool_[k].n < POOLED) pool_[k].p[pool_[k].n++] = p; else pvr_mem_free(p); }
static void collect(int all);
static pvr_ptr_t place(int k) {                     /* for 1 << k points */
	if (pool_[k].n) return pool_[k].p[--pool_[k].n];
	/* the store queues reach 1 MB from the page where they start: nothing may lie over its end */
	u32 size = (2u << k) + 1024; pvr_ptr_t p = pvr_mem_malloc(size); if (p) return p;
	collect(0); if (pool_[k].n) return pool_[k].p[--pool_[k].n];
	for (int i = 0; i < 21; i++) while (pool_[i].n) pvr_mem_free(pool_[i].p[--pool_[i].n]);
	p = pvr_mem_malloc(size); if (p) return p; while (pages_less()) if ((p = pvr_mem_malloc(size))) return p; if (!gones) return NULL;
	collect(1); if (pool_[k].n) return pool_[k].p[--pool_[k].n];      /* those of the last pictures, too: better than throwing away all that is known */
	for (int i = 0; i < 21; i++) while (pool_[i].n) pvr_mem_free(pool_[i].p[--pool_[i].n]);
	return pvr_mem_malloc(size);
}
static void collect(int all) { int k = 0; for (int i = 0; i < gones; i++) if (all || scene_no - gone[i].when > 2) place_free(gone[i].p, gone[i].size); else gone[k++] = gone[i]; gones = k; }
static int log2_(int n) { int l = 0; while (1 << l < n) l++; return l; }
static void upload(pvr_ptr_t to, const u16 *s, int w, int h, int from, int rows) {      /* twiddled, squares of 4 x 4 points at once */
	int m = w < h ? w : h, k = m - 1; const u32 base = (u32)to; int lm = log2_(m);
	u32 *q0 = sq_open(base);
	for (int y = from; y < from + rows; y += 4) for (int x = 0; x < w; x += 4) {
		u32 at = (part[y & k] | (u32)part[x & k] << 1) + (((w > h ? x : y) >> lm) << (2 * lm));
		u32 *q = (u32 *)(((u32)q0 + at * 2) & ~31u); const u16 *a = s + (y - from) * w + x, *b = a + w, *c = b + w, *d = c + w;
#define TWO(p, r) ((p) | (u32)(r) << 16)
		q[0] = TWO(a[0], b[0]); q[1] = TWO(a[1], b[1]); q[2] = TWO(c[0], d[0]); q[3] = TWO(c[1], d[1]);
		q[4] = TWO(a[2], b[2]); q[5] = TWO(a[3], b[3]); q[6] = TWO(c[2], d[2]); q[7] = TWO(c[3], d[3]);
		__asm__("pref @%0" : : "r"(q) : "memory");
	}
	sq_close(); video_stats.texels += w * rows;
}
void draw_gives(void) { collect(0); for (int i = 0; i < 21; i++) while (pool_[i].n) pvr_mem_free(pool_[i].p[--pool_[i].n]); }
int draw_texture(int old, int w, int h, int format) {
	int i = old; if (w > 512 && h > 512) return -1;
	if (i >= 0 && (1 << tex[i].lw != w || 1 << tex[i].lh != h)) { draw_free(i); i = -1; }
	if (i < 0) {
		if (!spares) return -1;
		pvr_ptr_t p = place(log2_(w) + log2_(h)); if (!p) return -1;
		i = spare[--spares]; tex[i].p = p; tex[i].lw = log2_(w); tex[i].lh = log2_(h); tex[i].used = 1;
	}
	tex[i].format = format; tex[i].flat = 0;
	return i;
}
void draw_rows(int t, int y, int n, const u16 *s) { upload(tex[t].p, s, 1 << tex[t].lw, 1 << tex[t].lh, y, n); }
void draw_free(int t) {
	if (t < 0 || !tex[t].used) return;
	if (gones == TEXTURES * 2) collect(1);
	gone[gones].p = tex[t].p; gone[gones].size = tex[t].lw + tex[t].lh; gone[gones++].when = scene_no; tex[t].used = 0; spare[spares++] = t;
}

/* ---- three lists of polygons in memory; they go to the chip when the scene is complete */
#define CHUNK 256                                   /* corners */
#define CHUNKS 88
static Corner *pool; static int pool_n;
static struct { s16 first, last, look_ok; int n; Look look; } list[LISTS]; static s16 next_of[CHUNKS]; static u16 fill[CHUNKS];
static int now_list; static Look current; static int lost;
static Corner nowhere[CHUNK] __attribute__((aligned(32)));
static const u8 kind[LISTS] = { 0, 4, 2 };          /* opaque, punch-through, translucent */
static void clear(void) { pool_n = 0; for (int i = 0; i < LISTS; i++) { list[i].first = list[i].last = -1; list[i].look_ok = 0; list[i].n = 0; } lost = 0; }
static Corner *space(int l, int n) {
	int c = list[l].last;
	if (c < 0 || fill[c] + n > CHUNK) {
		if (pool_n == CHUNKS) { lost = 1; video_stats.lost++; return NULL; }
		c = pool_n++; next_of[c] = -1; fill[c] = 0; if (list[l].last < 0) list[l].first = c; else next_of[list[l].last] = c; list[l].last = c;
	}
	return pool + c * CHUNK + fill[c];
}
static void head(u32 *h, const Look *l) {
	static const u8 factor[2][6] = { { 0, 1, 4, 5, 3, 2 }, { 0, 1, 4, 5, 3, 2 } };
	int t = l->tex >= 0 && tex[l->tex].used, smooth = l->smooth && video_smooth;
	h[0] = 0x80840000 | kind[l->list] << 24 | (l->tile[2] ? 2 << 16 : 0) | t << 3 | (l->offset && t) << 2 | 1 << 1;
	h[1] = (u32)(l->list == L_CUT ? 6 : l->depth == F_ALWAYS ? 7 : l->depth == F_NEARER ? 4 : 6) << 29 | (l->write ? 0 : 1 << 26) | t << 25 | (l->offset && t) << 24 | 1 << 23;
	h[2] = (u32)factor[0][l->src] << 29 | (u32)factor[1][l->dst] << 26 | 2 << 22 | (l->list != L_OPAQUE) << 20 | (!l->texalpha) << 19  | l->clamp_u << 16 | l->clamp_v << 15 | smooth << 13
	     | 1 << 8 | (l->plain ? 0 : 3) << 6 | (t ? (tex[l->tex].lw - 3) << 3 | (tex[l->tex].lh - 3) : 0);
	if (l->list == L_OPAQUE || l->list == L_CUT) h[2] = (h[2] & 0x03FFFFFF) | 1u << 29;
	static const u8 form[5] = { 0, 0, 2, 1, 3 };
	h[3] = t ? (u32)form[tex[l->tex].format] << 27 | (u32)tex[l->tex].flat << 26 | ((u32)tex[l->tex].p & 0x7FFFFF) >> 3 : 0;
	h[4] = h[5] = h[6] = h[7] = 0;
}
u32 draw_looks;
void draw_look(const Look *l) { draw_looks++; current = *l; now_list = l->list; if (list[now_list].look_ok && memcmp(l, &list[now_list].look, sizeof *l)) list[now_list].look_ok = 0; }
Corner *draw_room(int n) {
	Corner *c = space(now_list, n + 2); if (!c) return nowhere;
	int chunk = list[now_list].last;
	if (!list[now_list].look_ok) {
		const Look *l = &current;
		if (l->tile[2]) { u32 *u = (u32 *)c; memset(u, 0, 32); u[0] = 0x20000000 | kind[now_list] << 24; u[4] = l->tile[0]; u[5] = l->tile[1]; u[6] = l->tile[2] - 1; u[7] = l->tile[3] - 1; c++; fill[chunk]++; }
		head((u32 *)c, l); c++; fill[chunk]++;
		list[now_list].look_ok = 1; list[now_list].look = *l;
	}
	return c;
}
void draw_done(int n) { int c = list[now_list].last; if (c >= 0 && !lost) { fill[c] += n; list[now_list].n += n; } }
int draw_full(void) { return pool_n > CHUNKS - 6; }
int draw_busy(void) { return !pvr_check_ready(); }

/* ---- letters and boxes */
static int font = -1;
static struct { float x, y, w, h; u32 argb; int glyph; } over[900]; static int overs;
static void font_make(void) {                       /* the letters of the console, 12 x 24, in 256 x 256 */
	u16 *px = calloc(256 * 256, 2); static u16 one[24 * 16]; if (!px) return;
	for (int n = 1; n < 191; n++) {
		int c = n < 95 ? n + 32 : n + 65; memset(one, 0, sizeof one);        /* Latin 1: 33 to 126, 160 to 255 */
		bfont_draw_ex(one, 12, 0xFFFF, 0, 16, false, c, false, false);
		for (int y = 0; y < 24; y++) for (int x = 0; x < 12; x++) if (one[y * 12 + x]) px[(n / 20 * 24 + y) * 256 + n % 20 * 12 + x] = 0xFFFF;
	}
	font = draw_texture(-1, 256, 256, T_1555); draw_rows(font, 0, 256, px); free(px);
}
int video_text_width(const char *t) { return strlen(t) * 12; }
void video_text(float x, float y, u32 colour, const char *t) {
	for (; *t; t++, x += 12) { int c = (u8)*t, n = c > 32 && c < 127 ? c - 32 : c > 159 ? c - 65 : 0; if (n && overs < 900) { over[overs].x = x; over[overs].y = y; over[overs].argb = colour; over[overs++].glyph = n; } }
}
void video_box(float x, float y, float w, float h, u32 colour) { if (overs < 900) { over[overs].x = x; over[overs].y = y; over[overs].w = w; over[overs].h = h; over[overs].argb = colour; over[overs++].glyph = 0; } }
static void rect(float x, float y, float w, float h, float u, float v, float uw, float vh, u32 c) {
	Corner *p = draw_room(4); static float z = 1e6f;
	for (int i = 0; i < 4; i++) p[i] = (Corner){ i == 3 ? END : VERTEX, x + (i & 1) * w, y + (i >> 1) * h, z, u + (i & 1) * uw, v + (i >> 1) * vh, c, 0 };
	draw_done(4);
}
static void overlay(void) {
	Look plain = { .tex = -1, .list = L_BLEND, .depth = F_ALWAYS, .src = B_ALPHA, .dst = B_REST }, text = plain; text.tex = font; text.texalpha = 1;
	for (int i = 0; i < overs; i++) {
		int c = over[i].glyph;
		if (c) { draw_look(&text); rect(over[i].x, over[i].y, 12, 24, c % 20 * 12 / 256.f, c / 20 * 24 / 256.f, 12 / 256.f, 24 / 256.f, over[i].argb); }
		else { draw_look(&plain); rect(over[i].x, over[i].y, over[i].w, over[i].h, 0, 0, 0, 0, over[i].argb); }
	}
	overs = 0;
}

/* ---- the scene is complete */
static struct { s16 first, last; int n; } kept[LISTS]; static u16 kept_fill[LISTS];
static void send_list(int l) {
	pvr_list_begin(l == L_OPAQUE ? PVR_LIST_OP_POLY : l == L_CUT ? PVR_LIST_PT_POLY : PVR_LIST_TR_POLY);
	for (int c = list[l].first; c >= 0; c = next_of[c]) if (fill[c]) { sq_fast_cpy(sq_open(PVR_TA_INPUT), pool + c * CHUNK, fill[c]); sq_close(); video_stats.corners += fill[c]; }
	pvr_list_finish();
}
static void picture(void) {
	for (int l = 0; l < LISTS; l++) { kept[l].first = list[l].first; kept[l].last = list[l].last; kept[l].n = list[l].n; kept_fill[l] = list[l].last >= 0 ? fill[list[l].last] : 0; } const int pool_was = pool_n;
	overlay();
	u64 t = timer_us_gettime64(); pvr_wait_ready(); u64 t2 = timer_us_gettime64(); video_stats.us_wait += t2 - t;
	pvr_scene_begin(); send_list(L_OPAQUE); send_list(L_BLEND); send_list(L_CUT); pvr_scene_finish();
	video_stats.us_send += timer_us_gettime64() - t2; video_stats.shown++;
	scene_no++; collect(0);
	for (int l = 0; l < LISTS; l++) { list[l].first = kept[l].first; list[l].last = kept[l].last; list[l].n = kept[l].n; list[l].look_ok = 0; if (kept[l].last >= 0) { fill[kept[l].last] = kept_fill[l]; next_of[kept[l].last] = -1; } } pool_n = pool_was;      /* without the letters */
}
static int shot_room(int i, int *half) {            /* 1024 x 512 points, or 512 x 256 if there is no space for that */
	if (i < 0) {
		if (!spares) return -1; *half = 0; pvr_ptr_t p = place(19); if (!p) { *half = 1; p = place(17); } if (!p) return -1;
		i = spare[--spares]; tex[i].p = p; tex[i].lw = 10 - *half; tex[i].lh = 9 - *half; tex[i].used = 1; tex[i].format = T_565; tex[i].flat = 1;
	} else *half = tex[i].lw == 9;
	return i;
}
int draw_target(int old, float *w, float *h) {
	int small, i = shot_room(old, &small); if (i < 0) return -1; *w = 640 / 1024.f; *h = 480 / 512.f;
	pvr_wait_ready(); if (pvr_scene_begin_rtt(tex[i].p, 640 >> small, 480 >> small, 1024 >> small)) return i;
	static const u8 order[LISTS] = { L_OPAQUE, L_BLEND, L_CUT }; static Corner half[CHUNK] __attribute__((aligned(32)));
	for (int k = 0; k < LISTS; k++) {
		int l = order[k]; pvr_list_begin(l == L_OPAQUE ? PVR_LIST_OP_POLY : l == L_CUT ? PVR_LIST_PT_POLY : PVR_LIST_TR_POLY);
		for (int c = list[l].first; c >= 0; c = next_of[c]) if (fill[c]) {
			if (!small) { sq_fast_cpy(sq_open(PVR_TA_INPUT), pool + c * CHUNK, fill[c]); sq_close(); continue; }
			memcpy(half, pool + c * CHUNK, fill[c] * sizeof(Corner)); for (int n = 0; n < fill[c]; n++) if (half[n].flags >= VERTEX) { half[n].x *= .5f; half[n].y *= .5f; }
			sq_fast_cpy(sq_open(PVR_TA_INPUT), half, fill[c]); sq_close();
		}
		pvr_list_finish();
	}
	pvr_scene_finish(); scene_no++; return i;
}
void draw_clear(void) { clear(); }
void draw_show(void) { picture(); }
void video_again(void) {                            /* the menu, before a plain ground */
	clear(); Look l = { .tex = -1, .list = L_OPAQUE, .depth = F_ALWAYS, .write = 1, .src = B_ONE }; draw_look(&l); rect(0, 0, 640, 480, 0, 0, 0, 0, 0xFF101830); picture(); clear();
}
/* films: two pictures, one is made while the other is seen. The PowerVR takes brightness and colour as they are, but all of it from 0 to 255 */
static int film[2] = { -1, -1 }, film_now, film_w, film_h; static u32 bright[2][256], tint[2][256];      /* at their places: blue and first point, red and second */
int video_film(int on) {
	for (int i = 0; i < 2; i++) { draw_free(film[i]); film[i] = -1; } clear(); film_w = 0; if (!on) return 1;
	for (int i = 0; i < 256; i++) { int v = ((i - 16) * 298 + 128) >> 8; v = v < 0 ? 0 : v > 255 ? 255 : v; bright[0][i] = v << 8; bright[1][i] = (u32)v << 24; v = 128 + ((i - 128) * 291 >> 8); v = v < 0 ? 0 : v > 255 ? 255 : v; tint[0][i] = v; tint[1][i] = v << 16; } return 1;
}
void film_picture(const Plane *p, int w, int h, int line) {
	if (w != film_w || h != film_h) {
		video_film(1); film_w = w; film_h = h;
		for (int i = 0; i < 2; i++) { const int tall = h > 256 ? 512 : 256; film[i] = draw_texture(-1, 512, tall == 512 ? 256 : tall, T_YUV); if (tall == 512 && film[i] >= 0) { draw_free(film[i]); film[i] = -1; pvr_ptr_t q = spares ? place(18) : NULL; if (q) { film[i] = spare[--spares]; tex[film[i]].p = q; tex[film[i]].lw = tex[film[i]].lh = 9; tex[film[i]].used = 1; tex[film[i]].format = T_YUV; } } if (film[i] >= 0) tex[film[i]].flat = 1; }
	}
	const int i = film[film_now]; if (i < 0 || w > 512) return; 
	for (int y = 0; y < h; y++) {
		u32 *q = sq_open((u32)tex[i].p + y * 1024); const u32 *s = (const u32 *)(p->y + y * line); const u8 *u = p->c[0] + (y >> 1) * (line >> 1), *v = p->c[1] + (y >> 1) * (line >> 1);
		for (int x = 0; x < w; x += 16, q += 8) {
			if (!(x & 16)) { __builtin_prefetch(s + 8); if (!(x & 32)) { __builtin_prefetch(u + 32); __builtin_prefetch(v + 32); } }
			for (int k = 0; k < 8; k += 2) { const u32 w = *s++; q[k] = tint[0][u[0]] | bright[0][w & 255] | tint[1][v[0]] | bright[1][w >> 8 & 255]; q[k + 1] = tint[0][u[1]] | bright[0][w >> 16 & 255] | tint[1][v[1]] | bright[1][w >> 24]; u += 2; v += 2; } __asm__("pref @%0" : : "r"(q) : "memory");
		}
		sq_close();
	}
}
void film_show(void) {
	clear(); Look l = { .tex = film[film_now], .list = L_OPAQUE, .depth = F_ALWAYS, .write = 1, .src = B_ONE, .smooth = 1, .clamp_u = 1, .clamp_v = 1, .plain = 1 }; if (l.tex < 0) return; const int smooth = video_smooth; video_smooth = 1;
	draw_look(&l); rect(0, 0, 640, 480, .5f / 512, .5f / (1 << tex[l.tex].lh), (film_w - 1) / 512.f, (film_h - 1) / (float)(1 << tex[l.tex].lh), ~0u); picture(); clear(); video_smooth = smooth; film_now ^= 1;
}
void video_reset(void) { clear(); }
int video_init(void) {
	pvr_init_params_t p = { { PVR_BINSIZE_16, 0, PVR_BINSIZE_16, 0, PVR_BINSIZE_16 }, 768 * 1024, 0, 0, 1, 2, 0 };
	if (pvr_init(&p)) return -1;
	pvr_set_bg_color(0, 0, 0); pvr_set_zclip(1e-12f); PVR_SET(PVR_CHEAP_SHADOW, 0x100); PVR_SET(0x11C, 96);       /* punch-through from this alpha on */
	for (int i = 0; i < 512; i++) { u32 v = 0; for (int b = 0; b < 9; b++) v |= (i >> b & 1) << (2 * b); part[i] = v; }
	for (int i = 0; i < TEXTURES; i++) spare[spares++] = i;
	pool = memalign(32, CHUNKS * CHUNK * sizeof(Corner)); if (!pool) return -1;
	clear(); font_make();
	return font < 0;
}
