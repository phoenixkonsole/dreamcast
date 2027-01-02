/* The picture: takes the polygons of the video chip (gpu.c) for the PowerVR, and has letters and boxes for the menu. After nintendont/sys/video.c.
 * (c) 2026 Pascal Papara. GPL v3 or later. */
#include <kos.h>
#include <dc/sq.h>
#include <dc/biosfont.h>
#include <string.h>
#include <stdlib.h>
#include "draw.h"
#include "dc.h"

struct Video video_stats;

/* ---- textures. What is given back is still being shown: its memory is free two pictures later */
#define TEXTURES 1100
static struct { pvr_ptr_t p; u8 lw, lh, format, used, flat, swap; } tex[TEXTURES]; static s16 spare[TEXTURES]; static int spares;
static struct { pvr_ptr_t p; int when, size; } gone[TEXTURES * 2]; static int gones, scene_no;
static u32 part[1024];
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
	p = pvr_mem_malloc(size); if (p) return p; while (mem_leave()) if ((p = pvr_mem_malloc(size))) return p; if (!gones) return NULL;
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
	sq_close(); video_stats.texels += w * h;
}
/* order 1: squares as the Xbox has them are the ones of the PowerVR with the sides exchanged, so they go there as they are, and u and v of the corners are exchanged, too */
int draw_texture(int old, int w, int h, int format, const u16 *s, int order) {
	int i = old, flat = !s; if (w > 1024 || h > 1024 || w < 8 || h < 8) return -1; int lw = log2_(order ? h : w), lh = log2_(order ? w : h);
	if (i >= 0 && tex[i].lw + tex[i].lh != lw + lh) { draw_free(i); i = -1; }
	if (i < 0) { if (!spares) return -1; pvr_ptr_t p = place(lw + lh); if (!p) return -1; i = spare[--spares]; tex[i].p = p; tex[i].used = 1; }
	tex[i].lw = lw; tex[i].lh = lh; tex[i].format = format; tex[i].flat = flat; tex[i].swap = order;
	if (order && s) { u32 n = (u32)w * h / 16; const u16 *from = s; for (u32 to = (u32)tex[i].p; n; ) { u32 k = n > 4096 ? 4096 : n; sq_fast_cpy(sq_open(to), from, k); sq_close(); n -= k; to += k * 32; from += k * 16; } video_stats.texels += w * h; }
	else if (s) upload(tex[i].p, s, w, h);
	return i;
}
u32 draw_space(void) { return pvr_mem_available(); }
void draw_rows(int t, int y, int n, const u16 *s) { int w = 1 << tex[t].lw; if (t < 0) return; sq_fast_cpy(sq_open((u32)tex[t].p + y * w * 2), s, n * w / 16); sq_close(); video_stats.texels += n * w; }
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
		if (pool_n == CHUNKS) { lost = 1; return NULL; }
		c = pool_n++; next_of[c] = -1; fill[c] = 0; if (list[l].last < 0) list[l].first = c; else next_of[list[l].last] = c; list[l].last = c;
	}
	return pool + c * CHUNK + fill[c];
}
static void head(u32 *h, const Look *l) {
	int t = l->tex >= 0 && tex[l->tex].used, x = t && tex[l->tex].swap;
	h[0] = 0x80840000 | kind[l->list] << 24 | (l->tile[2] ? 2 << 16 : 0) | t << 3 | (l->offset && t) << 2 | 1 << 1;
	h[1] = (u32)(l->list == L_CUT ? 6 : l->depth) << 29 | (u32)l->cull << 27 | (l->write ? 0 : 1 << 26) | t << 25 | (l->offset && t) << 24 | 1 << 23;
	h[2] = (u32)l->src << 29 | (u32)l->dst << 26 | 2 << 22 | (l->list != L_OPAQUE) << 20 | (!l->texalpha) << 19 | (x ? l->flip_v : l->flip_u) << 18 | (x ? l->flip_u : l->flip_v) << 17 | (x ? l->clamp_v : l->clamp_u) << 16 | (x ? l->clamp_u : l->clamp_v) << 15 | !!l->smooth << 13
	     | 1 << 8 | 3 << 6 | (t ? (tex[l->tex].lw - 3) << 3 | (tex[l->tex].lh - 3) : 0);
	if (l->list == L_OPAQUE || l->list == L_CUT) h[2] = (h[2] & 0x03FFFFFF) | 1u << 29;
	static const u8 form[4] = { 0, 0, 2, 1 };
	h[3] = t ? (u32)form[tex[l->tex].format] << 27 | (u32)tex[l->tex].flat << 26 | ((u32)tex[l->tex].p & 0x7FFFFF) >> 3 : 0;
	h[4] = h[5] = h[6] = h[7] = 0;
}
u32 draw_looks;
void draw_look(const Look *l) { draw_looks++; current = *l; now_list = l->list; if (list[now_list].look_ok && memcmp(l, &list[now_list].look, sizeof *l)) list[now_list].look_ok = 0; }
static Corner *room_;
Corner *draw_room(int n) {
	Corner *c = space(now_list, n + 2); if (!c) return room_ = nowhere;
	int chunk = list[now_list].last;
	if (!list[now_list].look_ok) {
		const Look *l = &current;
		if (l->tile[2]) { u32 *u = (u32 *)c; memset(u, 0, 32); u[0] = 0x20000000 | kind[now_list] << 24; u[4] = l->tile[0]; u[5] = l->tile[1]; u[6] = l->tile[2] - 1; u[7] = l->tile[3] - 1; c++; fill[chunk]++; }
		head((u32 *)c, l); c++; fill[chunk]++;
		list[now_list].look_ok = 1; list[now_list].look = *l;
	}
	return room_ = c;
}
void draw_done(int n) {
	int c = list[now_list].last; if (c >= 0 && !lost) {
		if (current.tex >= 0 && tex[current.tex].swap) { Corner *q = room_; for (int i = 0; i < n; i++) { float u = q[i].u; q[i].u = q[i].v; q[i].v = u; } }
		 fill[c] += n; list[now_list].n += n; }
}
int draw_any(void) { return list[0].n + list[1].n + list[2].n; }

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
	font = draw_texture(-1, 256, 256, T_1555, px, 0); free(px);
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
	pvr_scene_begin(); send_list(L_OPAQUE); send_list(L_BLEND); send_list(L_CUT); pvr_scene_finish();
	video_stats.us_send += timer_us_gettime64() - t2; video_stats.shown++;
	scene_no++; collect(0);
}
void draw_show(int yes) {
#ifdef DUMP
	static int k; void video_dump(void); if (yes && ++k == DUMP) video_dump();
#endif
	if (yes) picture(); clear(); overs = 0; }
/* the program drew itself: its picture as one texture of 640 points in lines */
static pvr_ptr_t own; static u16 row_[640] __attribute__((aligned(32)));
void draw_memory(u32 a, u32 pitch, int bytes, int w, int h, int fifteen) {
	if (!own) own = pvr_mem_malloc(640 * 480 * 2 + 1024); if (!own) return; if (h > 480) h = 480; int some = 0;
	for (int y = 0; y < h; y++) {
		u32 p = a + y * pitch; if (!mem_there(p) && !mem_there(p + w * bytes - 1)) memset(row_, 0, sizeof row_);
		else { some = 1; u32 f = (w << 16) / 640, x = 0;
			if (bytes == 4) { const u32 *q = GP(p); for (int i = 0; i < 640; i++, x += f) { u32 v = q[x >> 16]; row_[i] = (v >> 8 & 0xF800) | (v >> 5 & 0x7E0) | (v >> 3 & 31); } }
			else { const u16 *q = GP(p); for (int i = 0; i < 640; i++, x += f) { u32 v = q[x >> 16]; row_[i] = fifteen ? (v & 0x7FE0) << 1 | (v & 31) : v; } } }
		sq_fast_cpy(sq_open((u32)own + y * 1280), row_, 40); sq_close();
	}
	if (!some) return; clear(); PVR_SET(PVR_TEXTURE_MODULO, 640 / 32);
	Look l = { .tex = -1, .list = L_OPAQUE, .depth = F_ALWAYS, .write = 1, .src = B_ONE }; draw_look(&l); Corner *c = draw_room(4); u32 *k = (u32 *)c - 8;
	k[0] |= 8; k[1] |= 1 << 25; k[2] |= 1 << 19 | 1 << 13 | 7 << 3 | 6; k[3] = 1u << 27 | 1 << 26 | 1 << 25 | ((u32)own & 0x7FFFFF) >> 3;
	for (int i = 0; i < 4; i++) c[i] = (Corner){ i == 3 ? END : VERTEX, (i & 1) * 640, (i >> 1) * 480, 1, (i & 1) * 640 / 1024.f, (i >> 1) * h / 512.f, 0xFFFFFFFF, 0 };
	draw_done(4); picture(); clear();
}
void video_again(void) {                            /* the menu, before a plain ground */
	clear(); Look l = { .tex = -1, .list = L_OPAQUE, .depth = F_ALWAYS, .write = 1, .src = B_ONE }; draw_look(&l); rect(0, 0, 640, 480, 0, 0, 0, 0, 0xFF101830); picture(); clear();
}
int video_init(void) {
	pvr_init_params_t p = { { PVR_BINSIZE_16, 0, PVR_BINSIZE_16, 0, PVR_BINSIZE_16 }, 1024 * 1024, 0, 0, 1, 2, 0 };
	if (pvr_init(&p)) return -1;
	pvr_set_bg_color(0, 0, 0); pvr_set_zclip(1e-12f); PVR_SET(PVR_CHEAP_SHADOW, 0x100); PVR_SET(0x11C, 96);       /* punch-through from this alpha on */
	for (int i = 0; i < 1024; i++) { u32 v = 0; for (int b = 0; b < 10; b++) v |= (i >> b & 1) << (2 * b); part[i] = v; }
	for (int i = 0; i < TEXTURES; i++) spare[spares++] = i;
	pool = memalign(32, CHUNKS * CHUNK * sizeof(Corner)); if (!pool) return -1;
	clear(); font_make();
	return font < 0;
}
#ifdef DUMP
void video_dump(void) { for (int l = 0; l < LISTS; l++) { int n = 0; for (int c = list[l].first; c >= 0; c = next_of[c]) for (int i = 0; i < fill[c] && n < 9; i++, n++) { Corner *k = pool + c * CHUNK + i; u32 *w = (u32 *)k; if (w[0] >= 0xE0000000) printf("XBOX %d: %08x %d %d z %d e-6 col %08x %08x\n", l, w[0], (int)k->x, (int)k->y, (int)(k->z * 1e6f), w[6], w[7]); else printf("XBOX %d: head %08x %08x %08x %08x\n", l, w[0], w[1], w[2], w[3]); } } }
#endif
