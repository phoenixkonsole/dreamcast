/* The picture: takes the polygons of the graphics chip for the PowerVR, draws into textures, shows pictures that the program made itself, and has
 * letters and boxes for the menu. After ps2/sys/video.c.
 * (c) 2027 Pascal Papara. GPL v3 or later. */
#include <kos.h>
#include <dc/sq.h>
#include <dc/biosfont.h>
#include <string.h>
#include <stdlib.h>
#include "draw.h"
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
void draw_less(void) { collect(0); for (int i = 0; i < 21; i++) while (pool_[i].n) pvr_mem_free(pool_[i].p[--pool_[i].n]); }        /* what is free goes back to where others can have it */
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
int draw_texture(int old, int w, int h, int format) {
	int i = old; if (w > 1024 || h > 1024 || (w > 512 && h > 512)) return -1;
	if (i >= 0 && (1 << tex[i].lw != w || 1 << tex[i].lh != h || tex[i].flat)) { draw_free(i); i = -1; }
	if (i < 0) {
		if (!spares) return -1;
		pvr_ptr_t p = place(log2_(w) + log2_(h)); if (!p) { video_stats.full++; return -1; }
		i = spare[--spares]; tex[i].p = p; tex[i].lw = log2_(w); tex[i].lh = log2_(h); tex[i].used = 1;
	}
	tex[i].format = format; tex[i].flat = 0; return i;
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
	int t = l->tex >= 0 && tex[l->tex].used, smooth = l->smooth && video_smooth, cut = l->list == L_CUT, mixed = l->list == L_BLEND;
	h[0] = 0x80840000 | kind[l->list] << 24 | (l->tile[2] ? 2 << 16 : 0) | t << 3 | (l->offset && t) << 2 | 1 << 1;
	h[1] = (u32)(cut ? 6 : l->depth) << 29 | (u32)l->cull << 27 | (l->write || cut ? 0 : 1 << 26) | t << 25 | (l->offset && t) << 24 | 1 << 23;
	h[2] = (u32)(mixed ? l->src : 1) << 29 | (u32)(mixed ? l->dst : 0) << 26 | 2 << 22 | (l->list != L_OPAQUE) << 20 | (!l->texalpha) << 19 | l->flip_u << 18 | l->flip_v << 17 | l->clamp_u << 16 | l->clamp_v << 15 | smooth << 13
	     | 1 << 8 | l->shade << 6 | (t ? (tex[l->tex].lw - 3) << 3 | (tex[l->tex].lh - 3) : 0);
	static const u8 form[4] = { 0, 0, 2, 1 };
	h[3] = t ? (u32)form[tex[l->tex].format] << 27 | (u32)tex[l->tex].flat << 26 | ((u32)tex[l->tex].p & 0x7FFFFF) >> 3 : 0;
	h[4] = h[5] = h[6] = h[7] = 0;
}
static int stale; void draw_drop(void) { stale = 0; clear(); }
static void renew(void) { if (stale) draw_drop(); }        /* the last picture stays until something new is drawn */
void draw_look(const Look *l) { current = *l; now_list = l->list; if (list[now_list].look_ok && memcmp(l, &list[now_list].look, sizeof *l)) list[now_list].look_ok = 0; }
static Corner *draw_room_plain(int n) { Corner *c = space(L_OPAQUE, n); fill[list[L_OPAQUE].last] += 5; return c; }        /* header and four corners */
int draw_full(void) { return lost && !stale; }
int draw_count(int l) { return stale ? 0 : list[l].n; }
static int threshold = 96; void draw_threshold(int a) { threshold = a; }
Corner *draw_room(int n) {
	renew(); Corner *c = space(now_list, n + 2); if (!c) return nowhere;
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
	Look plain = { .tex = -1, .list = L_BLEND, .depth = 7, .src = 4, .dst = 5, .shade = S_BOTH }, text = plain; text.tex = font; text.texalpha = 1;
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
	const int was = stale; stale = 0;
	for (int l = 0; l < LISTS; l++) { kept[l].first = list[l].first; kept[l].last = list[l].last; kept[l].n = list[l].n; kept_fill[l] = list[l].last >= 0 ? fill[list[l].last] : 0; } const int pool_was = pool_n;
	overlay();
	u64 t = timer_us_gettime64(); pvr_wait_ready(); u64 t2 = timer_us_gettime64(); video_stats.us_wait += t2 - t;
	PVR_SET(0x11C, threshold); pvr_scene_begin(); send_list(L_OPAQUE); send_list(L_BLEND); send_list(L_CUT); pvr_scene_finish();
	video_stats.us_send += timer_us_gettime64() - t2; video_stats.shown++;
	scene_no++; collect(0);
	for (int l = 0; l < LISTS; l++) { list[l].first = kept[l].first; list[l].last = kept[l].last; list[l].n = kept[l].n; list[l].look_ok = 0; if (kept[l].last >= 0) { fill[kept[l].last] = kept_fill[l]; next_of[kept[l].last] = -1; } } pool_n = pool_was; stale = was;      /* without the letters */
}
/* the scene so far as a texture, smaller if the memory is not enough */
#define TILES(n) (((n) + 31) & ~31)
int draw_shot(int old, int w, int h, float sx, float sy) {
	renew(); int lw, lh, i = -1; draw_free(old);
	for (int half = 0; half < 3; half++, w = (w + 1) >> 1, h = (h + 1) >> 1, sx *= .5f, sy *= .5f) {
		lw = log2_(w < 32 ? 32 : w); lh = log2_(h < 32 ? 32 : h); if (lw > 10 || lh > 10 || !spares) continue;
		pvr_ptr_t p = place(lw + lh); if (!p) continue;
		i = spare[--spares]; tex[i].p = p; tex[i].lw = lw; tex[i].lh = lh; tex[i].used = 1; tex[i].format = T_565; tex[i].flat = 1; break;
	}
	if (i < 0) return -1; int rh = TILES(h), rw = TILES(w); if (rw > 640) rw = 640; if (rh > 480) rh = 480;
	const int same = sx > .999f && sx < 1.001f && sy > .999f && sy < 1.001f; pvr_wait_ready(); PVR_SET(0x11C, threshold);
	if (pvr_scene_begin_rtt(tex[i].p, rw, rh, 1 << lw)) return i;
	static const u8 order[LISTS] = { L_OPAQUE, L_BLEND, L_CUT }; static Corner part_[CHUNK] __attribute__((aligned(32)));
	for (int k = 0; k < LISTS; k++) {
		int l = order[k]; pvr_list_begin(l == L_OPAQUE ? PVR_LIST_OP_POLY : l == L_CUT ? PVR_LIST_PT_POLY : PVR_LIST_TR_POLY);
		for (int c = list[l].first; c >= 0; c = next_of[c]) if (fill[c]) {
			const Corner *from = pool + c * CHUNK;
			if (!same) {
				memcpy(part_, from, fill[c] * sizeof(Corner)); from = part_;
				for (int n = 0; n < fill[c]; n++) {
					if (part_[n].flags >= VERTEX) { part_[n].x *= sx; part_[n].y *= sy; } else if (part_[n].flags >> 29 == 1) { u32 *t = (u32 *)&part_[n]; t[4] = (u32)(t[4] * sx); t[5] = (u32)(t[5] * sy); t[6] = (u32)((t[6] + 1) * sx + .999f) - 1; t[7] = (u32)((t[7] + 1) * sy + .999f) - 1; }
				}
			}
			sq_fast_cpy(sq_open(PVR_TA_INPUT), from, fill[c]); sq_close();
		}
		pvr_list_finish();
	}
	pvr_scene_finish(); scene_no++; video_stats.shots++; return i;
}
void draw_shot_size(int t, int *w, int *h) { *w = 1 << tex[t].lw; *h = 1 << tex[t].lh; }
void draw_show(int s) { video_stats.lost += lost; picture(); if (s == 1) stale = 1; else if (pool_n > CHUNKS / 2) draw_drop(); }
/* A picture in memory. Its words have two points, Y U Y V; the PowerVR wants their halves the other way round */
void draw_memory(const u32 *s, int w, int h, int stride) {
	static pvr_ptr_t at; const int wide = (w + 31) & ~31; if (w < 32 || h < 16 || w > 720 || h > 576) return;
	if (!at) { u32 n = 720 * 576 * 2 + 1024; at = pvr_mem_malloc(n); while (!at && pages_less()) at = pvr_mem_malloc(n); if (!at) { at = NULL; return; } }
	u64 t = timer_us_gettime64(); pvr_wait_ready(); video_stats.us_wait += timer_us_gettime64() - t;
	for (int y = 0; y < h; y++) {
		u32 *q = sq_open((u32)at + y * wide * 2); const u32 *p = s + y * (stride >> 2);
		for (int x = 0; x < wide; x += 16, q += 8, p += 8) { __builtin_prefetch(p + 8); for (int i = 0; i < 8; i++) q[i] = p[i] << 16 | p[i] >> 16; __asm__("pref @%0" : : "r"(q) : "memory"); }
		sq_close();
	}
	PVR_SET(PVR_TEXTURE_MODULO, wide / 32); draw_drop();
	Corner *c = draw_room_plain(8); u32 *k = (u32 *)c; k[0] = 0x8084000A; k[1] = 7u << 29 | 1 << 25 | 1 << 23; k[2] = 1u << 29 | 2 << 22 | 1 << 19 | 3 << 15 | video_smooth << 13 | 1 << 8 | 1 << 6 | 7 << 3 | 7; k[3] = 3u << 27 | 1 << 26 | 1 << 25 | ((u32)at & 0x7FFFFF) >> 3; k[4] = k[5] = k[6] = k[7] = 0;
	for (int i = 0; i < 4; i++) c[1 + i] = (Corner){ i == 3 ? END : VERTEX, i & 1 ? 640 : 0, i & 2 ? 480 : 0, 1e-4f, (i & 1) * w / 1024.f, (i >> 1) * h / 1024.f, 0xFFFFFFFF, 0 };
	picture(); stale = 1;
}
void video_again(void) {                            /* the menu, before a plain ground */
	clear(); Look l = { .tex = -1, .list = L_OPAQUE, .depth = 7, .write = 1, .src = 1, .shade = S_MODULATE }; draw_look(&l); rect(0, 0, 640, 480, 0, 0, 0, 0, 0xFF101830); picture(); clear();
}
void video_reset(void) { clear(); }
int video_init(void) {
	pvr_init_params_t p = { { PVR_BINSIZE_16, 0, PVR_BINSIZE_16, 0, PVR_BINSIZE_16 }, 1024 * 1024, 0, 0, 1, 2, 0 };
	if (pvr_init(&p)) return -1;
	pvr_set_bg_color(0, 0, 0); pvr_set_zclip(1e-12f); PVR_SET(PVR_CHEAP_SHADOW, 0x100); PVR_SET(0x11C, 96);       /* punch-through from this alpha on */
	for (int i = 0; i < 512; i++) { u32 v = 0; for (int b = 0; b < 9; b++) v |= (i >> b & 1) << (2 * b); part[i] = v; }
	for (int i = 0; i < TEXTURES; i++) spare[spares++] = i;
	pool = memalign(32, CHUNKS * CHUNK * sizeof(Corner)); if (!pool) return -1;
	clear(); font_make();
	return font < 0;
}
