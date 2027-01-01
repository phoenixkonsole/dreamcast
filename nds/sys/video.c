/* The picture: takes layers, sprites and polygons of the DS for the PowerVR, and has letters and boxes for the menu. The palettes of the DS
 * are those of the chip: a layer that only changes its colours costs nothing.
 * (c) 2026 Pascal Papara. GPL v3 or later. */
#include <kos.h>
#include <dc/sq.h>
#include <dc/biosfont.h>
#include <string.h>
#include <stdlib.h>
#include "draw.h"
#include "dc.h"

int video_skip, smooth_all; struct Video video_stats; struct Place place[2] = { { 160, 0, 1.25f, 1 }, { 160, 240, 1.25f, 1 } };

/* ---- textures. What is given back is still being shown: its memory is free two pictures later */
#define TEXTURES 1100
static struct { pvr_ptr_t p; u8 lw, lh, format, used, flat; u32 *q; } tex[TEXTURES]; static s16 spare[TEXTURES]; static int spares;
static struct { pvr_ptr_t p; int when, size; } gone[TEXTURES * 2]; static int gones, scene_no;
static u16 part[1024];
/* places of textures that are gone, by their size: the next one of that size takes it. pvr_mem_malloc keeps its lists in the video memory and is slow */
#define POOLED 48
static struct { int n; pvr_ptr_t p[POOLED]; } pool_[21];
static void place_free(pvr_ptr_t p, int k) { if (pool_[k].n < POOLED) pool_[k].p[pool_[k].n++] = p; else pvr_mem_free(p); }
static void collect(int all);
static pvr_ptr_t space_for(int k) {                     /* for 1 << k points */
	if (pool_[k].n) return pool_[k].p[--pool_[k].n];
	/* the store queues reach 1 MB from the page where they start: nothing may lie over its end */
	u32 size = (2u << k) + 1024; pvr_ptr_t p = pvr_mem_malloc(size); if (p) return p;
	collect(0); if (pool_[k].n) return pool_[k].p[--pool_[k].n];
	for (int i = 0; i < 21; i++) while (pool_[i].n) pvr_mem_free(pool_[i].p[--pool_[i].n]);
	p = pvr_mem_malloc(size); if (p || !gones) return p;
	collect(1); if (pool_[k].n) return pool_[k].p[--pool_[k].n];      /* those of the last pictures, too: better than throwing away all that is known */
	for (int i = 0; i < 21; i++) while (pool_[i].n) pvr_mem_free(pool_[i].p[--pool_[i].n]);
	return pvr_mem_malloc(size);
}
static void collect(int all) { int k = 0; for (int i = 0; i < gones; i++) if (all || scene_no - gone[i].when > 2) place_free(gone[i].p, gone[i].size); else gone[k++] = gone[i]; gones = k; }
static int log2_(int n) { int l = 0; while (1 << l < n) l++; return l; }
static void upload(pvr_ptr_t to, const u16 *s, int w, int h) {      /* twiddled, squares of 4 x 4 points at once */
	int m = w < h ? w : h, k = m - 1; const u32 base = (u32)to; int lm = log2_(m);
	u32 *q0 = sq_open(base);
	for (int y = 0; y < h; y += 4) for (int x = 0; x < w; x += 4) {
		u32 at = (part[y & k] | (u32)part[x & k] << 1) + (((w > h ? x : y) >> lm) << (2 * lm));
		u32 *q = (u32 *)(((u32)q0 + at * 2) & ~31u); const u16 *a = s + y * w + x, *b = a + w, *c = b + w, *d = c + w;
#define TWO(p, r) ((p) | (u32)(r) << 16)
		q[0] = TWO(a[0], b[0]); q[1] = TWO(a[1], b[1]); q[2] = TWO(c[0], d[0]); q[3] = TWO(c[1], d[1]);
		q[4] = TWO(a[2], b[2]); q[5] = TWO(a[3], b[3]); q[6] = TWO(c[2], d[2]); q[7] = TWO(c[3], d[3]);
		__asm__("pref @%0" : : "r"(q) : "memory");
	}
	sq_close(); 
}
/* the last picture is still being drawn: what it needs may not change */
static int may_write; static void quiet(void) { if (may_write) return; u64 t = timer_us_gettime64(); pvr_wait_ready(); pvr_wait_render_done(); video_stats.us_wait += timer_us_gettime64() - t; may_write = 1; }
int tex_new(int w, int h, int format) {
	if (!spares) return -1; int lw = log2_(w), lh = log2_(h), k = lw + lh - (format == T_PAL8); pvr_ptr_t p = space_for(k); if (!p) return -1;
	int i = spare[--spares]; tex[i].p = p; tex[i].lw = lw; tex[i].lh = lh; tex[i].used = 1; tex[i].format = format; tex[i].flat = 0;
	tex[i].q = (u32 *)(0xE0800000 | ((u32)p & 0x7FFFE0)); return i;
}
void tex_free(int t) {
	if (t < 0 || !tex[t].used) return;
	if (gones == TEXTURES * 2) collect(1);
	gone[gones].p = tex[t].p; gone[gones].size = tex[t].lw + tex[t].lh - (tex[t].format == T_PAL8); gone[gones++].when = scene_no; tex[t].used = 0; spare[spares++] = t;
}
static inline u32 tile_at(int t, int x, int y) { int w = tex[t].lw - 3, h = tex[t].lh - 3, m = w < h ? w : h, k = (1 << m) - 1; return (part[y & k] | (u32)part[x & k] << 1) + (((w > h ? x : y) >> m) << (2 * m)); }
void tex_tile8(int t, int x, int y, const u8 *p) {
	quiet(); u32 *q = tex[t].q + tile_at(t, x, y) * 16; const u32 *s = (const u32 *)p; video_stats.tiles++;
	for (int i = 0; i < 2; i++, q += 8, s += 8) { q[0] = s[0]; q[1] = s[1]; q[2] = s[2]; q[3] = s[3]; q[4] = s[4]; q[5] = s[5]; q[6] = s[6]; q[7] = s[7]; __asm__("pref @%0" : : "r"(q) : "memory"); }
}
void tex_tile16(int t, int x, int y, const u16 *p) {
	quiet(); u32 *q = tex[t].q + tile_at(t, x, y) * 32; const u32 *s = (const u32 *)p; video_stats.tiles += 2;
	for (int i = 0; i < 4; i++, q += 8, s += 8) { q[0] = s[0]; q[1] = s[1]; q[2] = s[2]; q[3] = s[3]; q[4] = s[4]; q[5] = s[5]; q[6] = s[6]; q[7] = s[7]; __asm__("pref @%0" : : "r"(q) : "memory"); }
}
void tex_done(void) { sq_wait(); }
void draw_palette(int from, int n, const u16 *c) { quiet(); volatile u32 *p = (volatile u32 *)0xA05F9000 + from; for (int i = 0; i < n; i++) p[i] = c[i]; }
void draw_fog(const u8 *d, u32 colour, float a, float b) { (void)d; (void)a; (void)b; static u32 was = ~0u; if (colour == was) return; quiet(); PVR_SET(PVR_FOG_VERTEX_COLOR, was = colour); }

/* ---- three lists of polygons in memory; they go to the chip when the scene is complete */
#define CHUNK 256                                   /* corners */
#define CHUNKS 72
static Corner *pool; static int pool_n;
static struct { s16 first, last, look_ok; int n; Look look; } list[LISTS]; static s16 next_of[CHUNKS]; static u16 fill[CHUNKS];
static int now_list; static Look current; static int lost;
static Corner nowhere[CHUNK] __attribute__((aligned(32)));
static const u8 kind[LISTS] = { 0, 4, 2 };          /* opaque, punch-through, translucent */
static void clear(void) { pool_n = 0; for (int i = 0; i < LISTS; i++) { list[i].first = list[i].last = -1; list[i].look_ok = 0; list[i].n = 0; } lost = 0; }
static Corner *space(int l, int n) {
	int c = list[l].last;
	if (c < 0 || fill[c] + n > CHUNK) {
		if (pool_n == CHUNKS) { lost = 1; return NULL; }
		c = pool_n++; next_of[c] = -1; fill[c] = 0; if (list[l].last < 0) list[l].first = c; else next_of[list[l].last] = c; list[l].last = c;
	}
	return pool + c * CHUNK + fill[c];
}
static int white = -1;
static void head(u32 *h, const Look *l) {
	static const u8 factor[4] = { 0, 1, 4, 5 }; const int tx = l->tex >= 0 ? l->tex : l->fog ? white : -1, t = tx >= 0 && tex[tx].used, off = (l->offset || l->fog) && t;
	h[0] = 0x80840000 | kind[l->list] << 24 | t << 3 | off << 2 | 1 << 1;
	h[1] = (u32)(l->list == L_CUT ? 6 : l->depth == F_ALWAYS ? 7 : l->depth == F_NEARER ? 4 : l->depth == F_BEHIND ? 1 : 6) << 29 | (l->write ? 0 : 1 << 26) | t << 25 | off << 24 | 1 << 23;
	h[2] = (u32)factor[l->src] << 29 | (u32)factor[l->dst] << 26 | (l->fog && off ? 1 : 2) << 22 | (l->list != L_OPAQUE) << 20 | (!l->texalpha) << 19 | l->flip_u << 18 | l->flip_v << 17 | l->clamp_u << 16 | l->clamp_v << 15 | l->smooth << 13
	     | 1 << 8 | (l->decal ? 2 : 3) << 6 | (t ? (tex[tx].lw - 3) << 3 | (tex[tx].lh - 3) : 0);
	if (l->list == L_OPAQUE || l->list == L_CUT) h[2] = (h[2] & 0x03FFFFFF) | 1u << 29;
	static const u8 form[4] = { 0, 2, 1, 6 };
	h[3] = t ? (u32)form[tex[tx].format] << 27 | (tex[tx].format == T_PAL8 ? (u32)l->bank << 25 : (u32)tex[tx].flat << 26) | ((u32)tex[tx].p & 0x7FFFFF) >> 3 : 0;
	h[4] = h[5] = h[6] = h[7] = 0;
}
void draw_look(const Look *l) { current = *l; now_list = l->list; if (list[now_list].look_ok && memcmp(l, &list[now_list].look, sizeof *l)) list[now_list].look_ok = 0; }
Corner *draw_room(int n) {
	Corner *c = space(now_list, n + 2); if (!c) return nowhere;
	int chunk = list[now_list].last;
	if (!list[now_list].look_ok) {
		const Look *l = &current;
		head((u32 *)c, l); c++; fill[chunk]++;
		list[now_list].look_ok = 1; list[now_list].look = *l;
	}
	return c;
}
void draw_done(int n) { int c = list[now_list].last; if (c >= 0 && !lost) { fill[c] += n; list[now_list].n += n; } }
int draw_late(void) { return video_skip; }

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
	font = tex_new(256, 256, T_1555); if (font >= 0) upload(tex[font].p, px, 256, 256);
	white = tex_new(8, 8, T_1555); for (int i = 0; i < 64; i++) px[i] = 0xFFFF; if (white >= 0) upload(tex[white].p, px, 8, 8); free(px);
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
static void send_list(int l) {
	pvr_list_begin(l == L_OPAQUE ? PVR_LIST_OP_POLY : l == L_CUT ? PVR_LIST_PT_POLY : PVR_LIST_TR_POLY);
	for (int c = list[l].first; c >= 0; c = next_of[c]) if (fill[c]) { sq_fast_cpy(sq_open(PVR_TA_INPUT), pool + c * CHUNK, fill[c]); sq_close(); video_stats.corners += fill[c]; }
	pvr_list_finish();
}
static void picture(void) {
	overlay();
	u64 t = timer_us_gettime64(); pvr_wait_ready(); u64 t2 = timer_us_gettime64(); video_stats.us_wait += t2 - t;
	pvr_scene_begin(); send_list(L_OPAQUE); send_list(L_BLEND); send_list(L_CUT); pvr_scene_finish(); may_write = 0;
	video_stats.us_send += timer_us_gettime64() - t2; video_stats.shown++;
	scene_no++; collect(0);
}
/* ---- a picture that the program takes of its own screen: the PowerVR draws into a texture */
int tex_target(int old) {
	if (old >= 0 && tex[old].used) return old; int i = tex_new(256, 256, T_565); if (i >= 0) tex[i].flat = 1; return i;
}
int draw_capture(int t) {
	static int into; if (t >= 0) { into = t; return video_skip ? -1 : 0; }
	pvr_wait_ready(); if (!pvr_scene_begin_rtt(tex[into].p, 256, 256, 256)) { send_list(L_OPAQUE); send_list(L_BLEND); send_list(L_CUT); pvr_scene_finish(); may_write = 0; }
	clear(); return 0;
}
void draw_show(int yes) { if (yes) picture(); else overs = 0; clear(); }
void video_again(void) {                            /* the menu, before a plain ground */
	clear(); Look l = { .tex = -1, .list = L_OPAQUE, .depth = F_ALWAYS, .write = 1, .src = B_ONE }; draw_look(&l); rect(0, 0, 640, 480, 0, 0, 0, 0, 0xFF101830); picture(); clear();
}
void video_reset(void) { clear(); }
int video_init(void) {
	pvr_init_params_t p = { { PVR_BINSIZE_16, 0, PVR_BINSIZE_16, 0, PVR_BINSIZE_16 }, 1024 * 1024, 0, 0, 1, 2, 0 };
	if (pvr_init(&p)) return -1;
	pvr_set_bg_color(0, 0, 0); pvr_set_zclip(1e-12f); PVR_SET(PVR_CHEAP_SHADOW, 0x100); PVR_SET(0x11C, 96);       /* punch-through from this alpha on */
	for (int i = 0; i < 1024; i++) { u32 v = 0; for (int b = 0; b < 10; b++) v |= (i >> b & 1) << (2 * b); part[i] = v; }
	for (int i = 0; i < TEXTURES; i++) spare[spares++] = i;
	pool = memalign(32, CHUNKS * CHUNK * sizeof(Corner)); if (!pool) return -1;
	pvr_set_pal_format(PVR_PAL_ARGB1555); clear(); font_make();
	return font < 0;
}
