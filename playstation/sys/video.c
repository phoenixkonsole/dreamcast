/* What the program draws into and what the screen shows. A program works on one or several pictures in VRAM; each such area has a scene of its own.
 * As long as every picture begins empty or covers everything, its scene goes straight to the screen. Otherwise, or if the picture is used again as a
 * texture, it is drawn into a texture ("surface"), which the screen then shows, and with which the next one begins.
 * Consulted: gpulib (vout_pl.c, gpu.c), plugin_lib.h, psx-spx ("GPU Display Control").
 * Part of the PlayStation emulator. SPDX-License-Identifier: GPL-2.0-or-later */
#include <kos.h>
#include <stdlib.h>
#include <string.h>
#include "gpudc.h"
#include "ui.h"

extern void gpu_state_change(int what, int cycles);

float screen_fw = 2, screen_fh = 2; unsigned screen_bpp = 16, frames_drawn, screen_waited;
#define AREAS 10
#define SINGLE 6                                 /* so many vertical blanks without another display address: the program draws into what is seen */
static struct area area[AREAS], *seen; struct area *cur; static uint32_t clock_;
static uint64_t drawn[64]; int drawn_any;        /* 64 x 64 pieces of 16 words and 8 lines that the PowerVR has drawn and gpu.vram lacks */
int clipping; float clip_x0, clip_y0, clip_x1, clip_y1;
static int e_x0, e_y0, e_x1, e_y1, e_ox, e_oy, e_changed = 1, flip_age, ticks = 99, dark = 1, dark_shown;
static int dirty24, waits24;                     /* something new in a picture with 24 bits */
static struct { short x, y, sx, sy, w, h, hres, vres; } scr = { 0, 0, 0, 0, 320, 240, 320, 240 };
int lists;                                /* since the last vertical blank */
#ifdef TRACE                                     /* make TRACE=400: what happens with the areas */
static int traced;
#define LOG(...) do { if (traced++ < TRACE) printf("PS gpu: " __VA_ARGS__); } while (0)
#else
#define LOG(...) do { } while (0)
#endif
#define MIN(a, b) ((a) < (b) ? (a) : (b))
#define MAX(a, b) ((a) > (b) ? (a) : (b))

/* ---- what gpu.vram lacks */
/* Drawn are only pieces that are covered whole. One that the program has loaded something into counts as loaded (2): mostly these are textures where
 * a picture was before. In a picture that is in use the rest of it still counts (0). 3: drawn, if only in part. */
static void mark(int x, int y, int w, int h, int on) {
	if (on >= 2) { on -= 2; w += x & 15; x &= ~15; w = (w + 15) & ~15; h += y & 7; y &= ~7; h = (h + 7) & ~7; }
	const int x0 = (x + 15) >> 4, x1 = (x + w) >> 4, y0 = (y + 7) >> 3, y1 = (y + h) >> 3; if (x1 <= x0) return;
	const uint64_t m = (x1 - x0 > 63 ? ~0ull : (1ull << (x1 - x0)) - 1) << x0;
	for (int j = y0; j < y1 && j < 64; j++) if (on) drawn[j] |= m; else drawn[j] &= ~m;
	drawn_any = 0; for (int j = 0; j < 64; j++) drawn_any |= drawn[j] != 0;
}
int drawn_at(int x, int y, int w, int h) {
	if (!drawn_any) return 0;
	const int x0 = x >> 4, x1 = (x + w - 1) >> 4; const uint64_t m = (x1 - x0 > 62 ? ~0ull : (1ull << (x1 - x0 + 1)) - 1) << x0;
	for (int j = y >> 3; j <= (y + h - 1) >> 3; j++) if (drawn[j & 63] & m) return 1;
	return 0;
}

/* ---- areas */
static pvr_poly_hdr_t plain[3]; static int plain_made;
static pvr_poly_hdr_t *flat(int l) {
	if (!plain_made) { plain_made = 1; header(plain + OP, OP, PVR_BLEND_ONE, PVR_BLEND_ZERO, 0, 0, 0, 0); header(plain + TR, TR, PVR_BLEND_SRCALPHA, PVR_BLEND_INVSRCALPHA, 0, 0, 0, 0); }
	return plain + l;
}
static void area_scale(struct area *a) {
	if (a->is_screen) { a->kx = 640.0f / scr.hres; a->ky = 480.0f / scr.vres; a->ox = scr.x * a->kx; a->oy = scr.y * a->ky; }
	else { a->kx = a->ky = 1; a->ox = a->oy = 0; }
}
static void surf_free(struct area *a) { if (a->surf) vram_later(a->surf, STRIDE * 2 * a->surf_h, scene_last()); if (a->other) vram_later(a->other, STRIDE * 2 * a->surf_h, scene_last()); a->surf = a->other = 0; a->valid = 0; }
static void area_end(struct area *a) {
	if (a->s) scene_drop(a->s);
	surf_free(a); if (cur == a) cur = NULL;
	if (seen == a) seen = NULL;
	memset(a, 0, sizeof *a); e_changed = 1;
}
static struct area *area_new(int x, int y, int w, int h, int is_screen) {
	struct area *a = NULL;
	for (int i = 0; i < AREAS; i++) { struct area *b = area + i; if (b != seen && (!a || !b->w || (a->w && b->age < a->age))) a = b; }
	area_end(a); a->x = x; a->y = y; a->w = w; a->h = h; a->is_screen = is_screen; a->keep = 4; a->from_vram = 1; a->age = ++clock_; area_scale(a);
	return a;
}
/* The display has moved or has another resolution: what was drawn is where it was in VRAM, so everything moves on the screen. */
static void area_fit(struct area *a, int x, int y, int w, int h) {
	/* with no new picture begun, the old one stays, in the new size */
	const int old = !a->s && (x != a->x || y != a->y || w != a->w || h != a->h || !a->is_screen);
	if (old && a->valid && drawn_at(a->x, a->y, MIN(a->w, 1024 - a->x), MIN(a->h, 512 - a->y))) vram_fetch(a->x, a->y, a->w, a->h);
	struct area o = *a; a->x = x; a->y = y; a->w = w; a->h = h; a->is_screen = 1; area_scale(a);
	if (a->x == o.x && a->y == o.y && a->kx == o.kx && a->ky == o.ky && a->ox == o.ox && a->oy == o.oy) return;
	const float fx = a->kx / o.kx, fy = a->ky / o.ky;
	if (a->s) scene_move(a->s, fx, fy, a->ox - o.ox * fx + (o.x - a->x) * a->kx, a->oy - o.oy * fy + (o.y - a->y) * a->ky);
	a->valid = 0; e_changed = 1; draw_forget();
	if (old && !a->from_vram && !drawn_at(x, y, MIN(w, 1024 - x), MIN(h, 512 - y))) a->from_vram = 1;
}
static int shared(const struct area *a, int x, int y, int w, int h) {        /* texels in common */
	const int sw = MIN(a->x + a->w, x + w) - MAX(a->x, x), sh = MIN(a->y + a->h, y + h) - MAX(a->y, y); return sw > 0 && sh > 0 ? sw * sh : 0;
}
static struct area *area_most(int x, int y, int w, int h, int only_screens) {
	struct area *best = NULL; int most = 0;
	for (int i = 0; i < AREAS; i++) if (area[i].w && (area[i].is_screen || !only_screens)) { const int n = shared(area + i, x, y, w, h); if (n > most) { most = n; best = area + i; } }
	return best;
}
/* The pixels in VRAM of a 24 bit picture are 1.5 words wide; the PowerVR never draws into one. */
static uint32_t upload24(int w, int h) {
	static uint16_t line[1024 + 16] __attribute__((aligned(32))); const uint32_t at = vram_get(1024 * 2 * h); if (!at) return 0;
	for (int y = 0; y < h; y++) {
		const uint8_t *p = (uint8_t *)(gpu.vram + ((scr.sy + y) & 511) * 1024 + scr.sx);
		int x = 0;
		if (!((uintptr_t)p & 3)) for (uint32_t *o = (uint32_t *)line; x < w; x += 4, p += 12, o += 2) {      /* four in three words: RGBR GBRG BRGB */
			const uint32_t a = ((uint32_t *)p)[0], b = ((uint32_t *)p)[1], c = ((uint32_t *)p)[2];
			o[0] = (a & 0xF8) << 8 | (a >> 5 & 0x7E0) | (a >> 19 & 0x1F) | ((a >> 16 & 0xF800) | (b << 3 & 0x7E0) | (b >> 11 & 0x1F)) << 16;
			o[1] = (b >> 8 & 0xF800) | (b >> 21 & 0x7E0) | (c >> 3 & 0x1F) | ((c & 0xF800) | (c >> 13 & 0x7E0) | c >> 27) << 16;
		}
		else for (; x < w; x++, p += 3) line[x] = (p[0] & 0xF8) << 8 | (p[1] & 0xFC) << 3 | p[2] >> 3;
		vram_load(at + y * 2048, line, (w * 2 + 31) & ~31);
	}
	return at;
}
/* a piece of VRAM into the scene, as it is */
static void from_vram(struct area *a, int x, int y, int w, int h, float z) {
	if (x < a->x) { w -= a->x - x; x = a->x; }
	if (y < a->y) { h -= a->y - y; y = a->y; }
	w = MIN(w, a->x + a->w - x); h = MIN(h, a->y + a->h - y); w = MIN(w, 1024 - x); h = MIN(h, 512 - y); if (w <= 0 || h <= 0) return;
	while (w > 0 && vram_room()) {               /* in textures with a width of 2^n */
		int n = w < 8 ? 8 : 1 << (31 - __builtin_clz(w)), part = MIN(n, w), x0 = x; if (x0 + n > 1024) x0 = 1024 - n;
		if (n > 512) n = part = 512;
		const uint32_t at = upload(gpu.vram + y * 1024 + x0, n, h); if (!at) return;
		pvr_poly_hdr_t hd; int th = 8; while (th < h) th *= 2;
		header(&hd, OP, PVR_BLEND_ONE, PVR_BLEND_ZERO, PVR_TXRFMT_RGB565 | PVR_TXRFMT_NONTWIDDLED, n, th, at);
		a->s->head[OP] = NULL;
		const float px = (x - a->x) * a->kx + a->ox, py = (y - a->y) * a->ky + a->oy, u = (float)(x - x0) / n;
		quad(a->s, OP, &hd, px, py, px + part * a->kx, py + h * a->ky, z, u, 0, u + (float)part / n, (float)h / th, 0xFFFFFFFF); a->s->head[OP] = NULL;
		vram_later(at, n * h * 2, a->s->number); x += part; w -= part;
	}
}
/* Surfaces are sampled a little inside of their pixels: exactly at the border a rounding error takes the neighbour, and a picture that begins with the
 * one before would creep away. */
#define INSIDE 0.25f
static void from_surf(struct scene *s, const struct area *a, float z) {
	static pvr_poly_hdr_t hd; const int w = a->is_screen ? 640 : a->w, h = a->is_screen ? 480 : a->h;
	header(&hd, OP, PVR_BLEND_ONE, PVR_BLEND_ZERO, SURF_FORMAT(a), 1024, 512, a->surf);
	s->head[OP] = NULL; quad(s, OP, &hd, 0, 0, w, h, z, INSIDE / 1024, INSIDE / 512, (w + INSIDE) / 1024, (h + INSIDE) / 512, 0xFFFFFFFF); s->head[OP] = NULL;
}
static struct scene *begin(struct area *a) {
	if (!a->s) { if (!(a->s = scene_new())) return NULL; a->lost = 0; a->sum = 0; a->covered = 0; a->polys = 0; a->few = 0; a->fetched = 0; a->twin = 0; }
	return a->s;
}
static void loads_go(struct area *a) {           /* what the program has loaded into the picture, in the order of drawing */
	if (!a->loads || !begin(a)) return;
	for (int i = 0; i < a->loads; i++) {
		const short *r = a->load[i]; from_vram(a, r[0], r[1], r[2], r[3], a->s->z); a->s->z += 1; a->sum += shared(a, r[0], r[1], r[2], r[3]);
		if (shared(a, r[0], r[1], r[2], r[3]) >= a->w * a->h) a->covered = 1;
	}
	a->loads = 0;
}
static void load_add(struct area *a, int x, int y, int w, int h) {
	for (int i = a->loads; i-- > 0;) {           /* films come in strips */
		short *r = a->load[i];
		if (y == r[1] && h == r[3] && x >= r[0] && x <= r[0] + r[2]) { r[2] = MAX(r[2], x + w - r[0]); return; }
		if (x == r[0] && w == r[2] && y >= r[1] && y <= r[1] + r[3]) { r[3] = MAX(r[3], y + h - r[1]); return; }
	}
	if (a->loads == 16) {                        /* many small ones, and nothing drawn yet: everything around them at once */
		short *q = a->load[0]; int x0 = q[0], y0 = q[1], x1 = x0 + q[2], y1 = y0 + q[3];
		for (int i = 1; i < 16; i++) { const short *r = a->load[i]; x0 = MIN(x0, r[0]); y0 = MIN(y0, r[1]); x1 = MAX(x1, r[0] + r[2]); y1 = MAX(y1, r[1] + r[3]); }
		if (!drawn_at(x0, y0, x1 - x0, y1 - y0)) { q[0] = x0; q[1] = y0; q[2] = x1 - x0; q[3] = y1 - y0; a->loads = 1; if (x >= x0 && y >= y0 && x + w <= x1 && y + h <= y1) return; }
		else loads_go(a);
	}
	if (a->loads < 16) { short *r = a->load[a->loads++]; r[0] = x; r[1] = y; r[2] = w; r[3] = h; }
}
static int ui_shown;                             /* a note is in the picture on the screen */
static void show(struct scene *s) {
	if (scr.y > 0) quad(s, OP, flat(OP), 0, 0, 640, scr.y * 480.0f / scr.vres, s->z + 1, 0, 0, 0, 0, 0xFF000000);
	if (scr.y + scr.h < scr.vres) quad(s, OP, flat(OP), 0, (scr.y + scr.h) * 480.0f / scr.vres, 640, 480, s->z + 1, 0, 0, 0, 0, 0xFF000000);
	if (scr.x > 0) quad(s, OP, flat(OP), 0, 0, scr.x * 640.0f / scr.hres, 480, s->z + 1, 0, 0, 0, 0, 0xFF000000);
	if (scr.x + scr.w < scr.hres) quad(s, OP, flat(OP), (scr.x + scr.w) * 640.0f / scr.hres, 0, 640, 480, s->z + 1, 0, 0, 0, 0, 0xFF000000);
	if ((ui_shown = ui_waiting())) ui_draw(s, s->z + 2);
	scene_go(s); dark_shown = 0;
}
/* The picture of this area is complete, or is needed as it is now: surface: as a texture. */
static void finish(struct area *a, int to_screen, int surface) {
	if (to_screen || a != seen) a->waits = 0;
	LOG("finish %d,%d %dx%d screen %d surface %d scene %u sum %d covered %d keep %d valid %d vram %d loads %d age %d\n", a->x, a->y, a->w, a->h, to_screen, surface, a->s ? (unsigned)a->s->number : 0, (int)a->sum, a->covered, a->keep, a->valid, a->from_vram, a->loads, flip_age);
	draw_forget(); loads_go(a);
	if (!a->s) {
		a->unseen = 0;
		if (to_screen && a->valid) { struct scene *s = scene_new(); if (s) { from_surf(s, a, 0.5f); show(s); frames_drawn++; } }
		else if (surface && !a->valid && a->from_vram && begin(a)) a->sum = 1;
		if (!a->s) return;
	}
	struct scene *s = a->s; const int single = a == seen && flip_age >= SINGLE;
	if (a->sum >= a->w * a->h * 1.25f) a->covered = 1;
	if (!a->covered) {
		if (a->valid) from_surf(s, a, 0.5f); else if (a->from_vram) from_vram(a, a->x, a->y, a->w, a->h, 1e-4f);
		a->keep = 30;
	} else if (a->keep) a->keep--;
	if (surface || single || a->keep || !to_screen) {
		const int h = a->is_screen ? 480 : a->h;
		if ((a->twin || (!a->covered && a->valid)) && a->surf) {     /* it reads from its surface: then it goes into a second one, the two take turns */
			if (!a->other) a->other = vram_get(STRIDE * 2 * a->surf_h);
			if (a->other) { const uint32_t o = a->surf; a->surf = a->other; a->other = o; }
		}
		a->twin = 0;
		if (!a->surf && (a->surf = vram_get(STRIDE * 2 * h))) a->surf_h = h;
		if (a->surf) {
			s->target = a->surf; s->mask = !a->is_screen; a->stp = gpu.ex_regs[6] & 1; s->tw = a->is_screen ? 640 : a->w; s->th = h; scene_go(s); a->s = NULL; a->valid = 1; a->from_vram = 0;
			/* the screen can wait for its turn: if the next picture is there before, nobody misses this one */
			if ((a->unseen = to_screen && hw_behind())) return;
			if (to_screen && (s = scene_new())) { from_surf(s, a, 0.5f); show(s); frames_drawn++; }
			return;
		}
	} else if (a->surf) surf_free(a);
	a->s = NULL; a->valid = 0; a->from_vram = 0;
	if (to_screen) { a->drawn_in = s->number; show(s); frames_drawn++; } else scene_drop(s);
}

#ifdef TRACE
void areas_print(void) { for (int i = 0; i < AREAS; i++) if (area[i].w) printf("PS gpu: has %d,%d %dx%d surf %d valid %d seen %d keep %d age %u\n", area[i].x, area[i].y, area[i].w, area[i].h, area[i].surf ? area[i].surf_h : 0, area[i].valid, area + i == seen, area[i].keep, (unsigned)(clock_ - area[i].age)); }
#endif
/* All that one scene can hold is in use: what there is so far becomes the ground of a second one. 0: that does not help. */
struct scene *draw_split(void) {
	if (!cur || !cur->s || !cur->s->chunks) return NULL;
	finish(cur, 0, 1); return draw_begin();
}

/* ---- from the renderer */
void area_set(const uint32_t *e) {
	static uint32_t is[3]; if (!e_changed && e[3] == is[0] && e[4] == is[1] && e[5] == is[2]) return;
	is[0] = e[3]; is[1] = e[4]; is[2] = e[5];
	e_x0 = e[3] & 1023; e_y0 = e[3] >> 10 & 511; e_x1 = (e[4] & 1023) + 1; e_y1 = (e[4] >> 10 & 511) + 1;
	e_ox = (int32_t)(e[5] << 21) >> 21; e_oy = (int32_t)(e[5] << 10) >> 21; e_changed = 1; draw_elsewhere();
}
struct scene *draw_begin(void) {
	lists++;
	if (e_changed) {
		e_changed = 0; const int w = e_x1 - e_x0, h = e_y1 - e_y0; struct area *a; cur = NULL; if (w <= 0 || h <= 0) return NULL;
		int x = e_x0, y = e_y0;
		if (w > scr.hres + 64 || h > scr.vres + 32) {         /* much more than a picture: where is the program in it? */
			if (!(a = area_most(e_ox, e_oy, 1, 1, 1))) {
				if (!(e_ox >= x && e_ox < x + scr.hres && e_oy >= y && e_oy < y + scr.vres)) { x = e_ox; y = e_oy; }
				a = area_new(x, y, scr.hres, scr.vres, 1);
			}
		} else {
			a = area_most(x, y, w, h, 0);
			if (a && (a->is_screen ? shared(a, x, y, w, h) * 2 < w * h : a->x != x || a->y != y || a->w < w || a->h < h)) a = NULL;
			/* an old screen of another size: with the new one all of it has a place */
			if (a && a->is_screen && a != seen && (w > a->w || h > a->h) && (a->w < scr.hres || a->h < scr.vres) && w <= scr.hres && h <= scr.vres) area_fit(a, x, y, scr.hres, scr.vres);
			if (!a) { if (w * 4 >= scr.hres * 3 && h * 2 >= scr.vres) a = area_new(x, y, scr.hres, scr.vres, 1); else a = area_new(x, y, MIN(w, STRIDE), h, 0); }
		}
		cur = a; a->age = ++clock_; LOG("draw %d,%d-%d,%d offset %d,%d into %d,%d %dx%d\n", e_x0, e_y0, e_x1, e_y1, e_ox, e_oy, a->x, a->y, a->w, a->h);
		clipping = e_x0 > a->x || e_y0 > a->y || e_x1 < a->x + a->w || e_y1 < a->y + a->h;
		clip_x0 = e_x0; clip_y0 = e_y0; clip_x1 = e_x1; clip_y1 = e_y1;
		draw_elsewhere();
	}
	if (!cur) return NULL;
	if (cur->s && cur->s->chunks > SCENE_CHUNKS - 10) finish(cur, 0, 1);     /* too much for one scene: in two halves */
	if (cur->loads) loads_go(cur);
	if ((!cur->polys || !cur->s) && begin(cur)) {
		cur->polys = 1; cur->few = 0;
	}
	return cur->s;
}
/* A polygon covers this much of VRAM. That is noted for each of the first ones, in case that there are only a few; then it is all of the area. */
void draw_mark(float fx0, float fy0, float fx1, float fy1) {
	int x = MAX(e_x0, cur->x), y = MAX(e_y0, cur->y), x1 = MIN(e_x1, cur->x + cur->w), y1 = MIN(e_y1, cur->y + cur->h);
	if (++cur->few < FEW) { x = MAX(x, (int)fx0); y = MAX(y, (int)fy0); x1 = MIN(x1, (int)fx1 + 1); y1 = MIN(y1, (int)fy1 + 1); }
	if (x1 > x && y1 > y) { mark(x, y, x1 - x, y1 - y, 3); vram_changed(x, y, x1 - x, y1 - y); }
}
void area_fill(int x, int y, int w, int h, uint32_t c) {
	int inside = 0; lists++; LOG("fill %d,%d %dx%d %06x\n", x, y, w, h, (unsigned)c);
	for (int i = 0; i < AREAS; i++) if (area[i].w) {
		struct area *a = area + i; const int n = shared(a, x, y, w, h); if (!n) continue;
		if (a->twin) finish(a, 0, 1);
		const uint32_t rgb = 0xFF000000 | (c & 0xF8) << 16 | (c & 0xF800) | (c >> 16 & 0xF8);
		if (n == w * h) inside = 1;
		/* nothing of before is seen any more; if it is the picture on the screen, it was complete */
		const int whole = n >= a->w * a->h || (a->is_screen && shared(a, a->x, a->y, scr.w, scr.h) <= shared(a, x, y, w, h) && a->h - h < 32 && a->w - w < 16);
		if (whole) {
			a->loads = 0;
			if (a->s && a->polys && a == seen && flip_age >= SINGLE) finish(a, !dark, 0);
			if (a->s) { scene_drop(a->s); a->s = NULL; draw_forget(); }
			if (begin(a)) { a->covered = 1; a->s->back = rgb; }
		} else {
			loads_go(a); if (!begin(a)) continue;
			const float x0 = (MAX(x, a->x) - a->x) * a->kx + a->ox, y0 = (MAX(y, a->y) - a->y) * a->ky + a->oy, x1 = (MIN(x + w, a->x + a->w) - a->x) * a->kx + a->ox, y1 = (MIN(y + h, a->y + a->h) - a->y) * a->ky + a->oy;
			quad(a->s, OP, flat(OP), x0, y0, x1, y1, a->s->z, 0, 0, 0, 0, rgb); a->s->z += 1; a->sum += n;
		}
	}
	if (inside) mark(x, y, w, h, 1);
	else {
		const uint16_t v = (c >> 3 & 31) | (c >> 6 & 0x3E0) | (c >> 9 & 0x7C00);
		for (int j = 0; j < h; j++) { uint16_t *p = gpu.vram + ((y + j) & 511) * 1024; if (x + w <= 1024) { uint32_t *q = (uint32_t *)(p + x); for (int i = 0; i < w / 2; i++) q[i] = v * 0x10001; } else for (int i = 0; i < w; i++) p[(x + i) & 1023] = v; }
		mark(x, y, MIN(w, 1024 - x), h, 0);
	}
	vram_changed(x, y, w, h); dirty24 = 1;
}
/* Emulators of the Dreamcast often leave out that what the PowerVR draws into a texture is in its memory too. Then it is better to keep what there is. */
static int can_fetch(void) {
	static int can = -1; if (can >= 0) return can;
	struct scene *s; const uint32_t at = vram_get(STRIDE * 2 * 32); if (!at) return 0;
	memset(TEX(at), 0, 64); if (!(s = scene_new())) { vram_put(at, STRIDE * 2 * 32); return 0; }
	quad(s, OP, flat(OP), 0, 0, 32, 32, 1, 0, 0, 0, 0, 0xFFFFFFFF); s->target = at; s->tw = s->th = 32; const uint32_t n = s->number; scene_go(s); while (!scene_done(n)) hw_wait();
	can = *(volatile uint32_t *)TEX(at) != 0; vram_put(at, STRIDE * 2 * 32); if (!can) printf("PS: no way to read what the PowerVR has drawn\n"); return can;
}
/* Waits for the PowerVR, so as little of it as possible is brought: only this piece. */
void vram_fetch(int x, int y, int w, int h) {
	if (!can_fetch()) { mark(x, y, w, h, 2); return; }
	/* a second piece of the same picture: then everything */
	struct area *o = area_most(x, y, w, h, 0); if (o && o->valid && !o->s && o->fetched++ && shared(o, x, y, w, h) == w * h) { x = o->x; y = o->y; w = o->w; h = o->h; }
	COUNT(fetches, 1); LOG("fetch %d,%d %dx%d\n", x, y, w, h);
	w += x & 15; x &= ~15; w = (w + 15) & ~15; h += y & 7; y &= ~7; h = (h + 7) & ~7; w = MIN(w, 1024 - x); h = MIN(h, 512 - y); mark(x, y, w, h, 0);
	for (int i = 0; i < AREAS; i++) {
		struct area *a = area + i; if (!a->w || !shared(a, x, y, w, h)) continue;
		const int x0 = MAX(x, a->x), y0 = MAX(y, a->y), fw = (MIN(MIN(x + w, a->x + a->w) - x0, STRIDE) + 1) & ~1, fh = MIN(y + h, a->y + a->h) - y0; const uint16_t *fb; uint32_t at; struct scene *s;
		if (a->s && a->covered && !a->loads && !a->s->chunks) {             /* only cleared as yet */
			const uint32_t c = a->s->back; const uint16_t p = (c >> 19 & 31) | (c >> 6 & 0x3E0) | (c << 7 & 0x7C00);
			for (int j = 0; j < fh; j++) for (int k = 0; k < fw; k++) gpu.vram[(y0 + j) * 1024 + ((x0 + k) & 1023)] = p;
			continue;
		}
		if (!a->valid && !a->s && !a->loads) {
			if (!a->drawn_in || !(fb = screen_with(a->drawn_in))) continue;
			for (int j = 0; j < fh; j++) {   /* it has gone to the screen only, and is there yet */
				const uint16_t *p = fb + MIN(479, (int)((y0 - a->y + j + 0.25f) * a->ky + a->oy)) * 640; float u = (x0 - a->x + 0.25f) * a->kx + a->ox;
				for (int k = 0; k < fw && u < 640; k++, u += a->kx) { const uint32_t c = p[(int)u]; gpu.vram[(y0 + j) * 1024 + ((x0 + k) & 1023)] = c >> 11 | (c >> 1 & 0x3E0) | (c & 31) << 10; }
			}
			a->keep = MAX(a->keep, 30); continue;
		}
		a->keep = MAX(a->keep, 30);
		if (a->s || a->loads) finish(a, 0, 1);
		if (!a->valid || !(at = vram_get(STRIDE * 2 * fh))) continue;
		if (!(s = scene_new())) { vram_put(at, STRIDE * 2 * fh); continue; }
		static pvr_poly_hdr_t hd; header(&hd, OP, PVR_BLEND_ONE, PVR_BLEND_ZERO, SURF_FORMAT(a), 1024, 512, a->surf);
		const float u = (x0 - a->x) * a->kx + a->ox + INSIDE, t = (y0 - a->y) * a->ky + a->oy + INSIDE;
		quad(s, OP, &hd, 0, 0, fw, fh, 1, u / 1024, t / 512, (u + fw * a->kx) / 1024, (t + fh * a->ky) / 512, 0xFFFFFFFF);
		s->target = at; s->tw = fw; s->th = fh; const uint32_t n = s->number; scene_go(s); while (!scene_done(n)) hw_wait();
		const uint32_t *p = (uint32_t *)TEX(at);
		for (int j = 0; j < fh; j++, p += STRIDE / 2) {
			uint16_t *o = gpu.vram + (y0 + j) * 1024;
			for (int k = 0; k < fw; k += 2) { const uint32_t c = p[k / 2]; o[(x0 + k) & 1023] = (c >> 11 & 31) | (c >> 1 & 0x3E0) | (c & 31) << 10; o[(x0 + k + 1) & 1023] = c >> 27 | (c >> 17 & 0x3E0) | (c >> 16 & 31) << 10; }
		}
		vram_put(at, STRIDE * 2 * fh);
	}
	vram_changed(x, y, w, h);
}

/* Programs that read the picture on the screen as indices of colours want noise, and every time: now and then a new one does */
int fetch_due(int x, int y, int w, int h) {
	static int last; const struct area *a = area_most(x, y, w, h, 0); if (!a || !a->is_screen) return 1;
	if (ticks - last < 30) return 0;
	last = ticks; return 1;
}
/* A texture that is a piece of another picture, which the PowerVR has: its surface can be used as it is. NULL: not so. */
struct area *area_texture(int x, int y, int w, int h) {
	struct area *a = drawn_at(x, y, w, h) ? area_most(x, y, w, h, 0) : NULL;
	if (!a || shared(a, x, y, w, h) < w * h) return NULL;
	a->keep = 30;
	if (!a->surf && !a->s && !a->loads) return NULL;
	if (a != cur) { if (a->s || a->loads) finish(a, 0, 1); return a->valid ? a : NULL; }
	/* its own picture: as it was when this scene began, so that what the scene has drawn since may not be in it. The scene gets another surface. */
	if (a->twin ? x < a->dx1 && x + w > a->dx0 && y < a->dy1 && y + h > a->dy0 : !a->s || a->loads || a->covered || a->s->chunks) finish(a, 0, 1);
	if (!draw_begin() || !a->valid) return NULL;
	if (!a->twin) { a->twin = 1; a->dx0 = a->dy0 = 9999; a->dx1 = a->dy1 = -9999; }
	return a;
}
/* Video memory is full: the area that nobody has used for longest gives up its surface. 0: there is none. */
int area_spare(void) {
	struct area *a = NULL;
	for (int i = 0; i < AREAS; i++) { struct area *b = area + i; if (b->surf && b != cur && b != seen && !b->s && clock_ - b->age > 8 && (!a || b->age < a->age)) a = b; }
	if (!a) return 0;
	if (a->valid && drawn_at(a->x, a->y, MIN(a->w, 1024 - a->x), a->h)) vram_fetch(a->x, a->y, a->w, a->h);
	area_end(a); hw_idle(); return 1;
}

/* ---- from gpulib */
/* VRAM has no border: what goes beyond it comes in again on the other side */
#define AROUND(x, y, w, h, what) do { const int w_ = w, h_ = h; for (int i_ = 0; i_ < 4; i_++) { \
		const int X = i_ & 1 ? 0 : (x), Y = i_ & 2 ? 0 : (y), W = i_ & 1 ? (x) + w_ - 1024 : MIN(w_, 1024 - (x)), H = i_ & 2 ? (y) + h_ - 512 : MIN(h_, 512 - (y)); if (W > 0 && H > 0) what; } } while (0)
void renderer_read(int x, int y, int w, int h) { if (drawn_any) AROUND(x, y, w, h, if (drawn_at(X, Y, W, H)) vram_fetch(X, Y, W, H)); }
int renderer_copy(int sx, int sy, int dx, int dy, int w, int h) { renderer_read(sx, sy, w, h); return 0; }
static void loaded(int x, int y, int w, int h) {
	LOG("load %d,%d %dx%d\n", x, y, w, h);
	vram_changed(x, y, w, h); { const struct area *a = area_most(x, y, w, h, 0); mark(x, y, w, h, a && (a == seen || a == cur || clock_ - a->age < 4) ? 0 : 2); } lists++;
	if (gpu.status & PSX_GPU_STATUS_RGB24) {     /* a film: most of it comes while the other half is shown */
		if (x < scr.sx + (scr.w * 3 + 1) / 2 && x + w > scr.sx && (((y - scr.sy) & 511) < scr.h || ((scr.sy - y) & 511) < h)) dirty24 = 1;
		return;
	}
	for (int i = 0; i < AREAS; i++) if (area[i].w && shared(area + i, x, y, w, h)) { struct area *a = area + i; if (a->polys || a->s || a->valid || !a->from_vram) load_add(a, x, y, w, h); else a->from_vram = 2; }
}
void renderer_update_caches(int x, int y, int w, int h, int state_changed) {
	if (state_changed && !w) return;
	AROUND(x & 1023, y & 511, w, h, loaded(X, Y, W, H));
}
void renderer_left_out(uint32_t e3, uint32_t e4) {
	const int x = e3 & 1023, y = e3 >> 10 & 511, w = (e4 & 1023) + 1 - x, h = (e4 >> 10 & 511) + 1 - y; if (w <= 0 || h <= 0) return;
	struct area *a = area_most(x, y, w, h, 0); if (!a) return;
	a->lost = 1; a->loads = 0; if (a->s) { scene_drop(a->s); a->s = NULL; draw_forget(); }
}
static void show24(void) {
	const int w = MIN(scr.w, 1024), h = scr.h; struct scene *s = scene_new(); if (!s || w <= 0 || h <= 0) { if (s) scene_drop(s); return; }
	const uint32_t at = upload24(w, h); static pvr_poly_hdr_t hd; const float kx = 640.0f / scr.hres, ky = 480.0f / scr.vres;
	if (at) {
		header(&hd, OP, PVR_BLEND_ONE, PVR_BLEND_ZERO, PVR_TXRFMT_RGB565 | PVR_TXRFMT_NONTWIDDLED, 1024, 512, at);
		quad(s, OP, &hd, scr.x * kx, scr.y * ky, (scr.x + w) * kx, (scr.y + h) * ky, 1, 0, 0, w / 1024.0f, h / 512.0f, 0xFFFFFFFF); vram_later(at, 2048 * h, s->number);
	}
	s->z = 2; show(s); frames_drawn++;
}
static void display(int flipped) {
	if (dark) return;
	if (gpu.status & PSX_GPU_STATUS_RGB24) { show24(); return; }
	if (!seen) return;
	if (seen->lost) { seen->lost = 0; seen->loads = 0; if (seen->s) { scene_drop(seen->s); seen->s = NULL; draw_forget(); } return; }
	if (!seen->s && !seen->loads && !seen->valid && seen->from_vram && begin(seen)) { finish(seen, 1, 0); return; }
	if (seen->s || seen->loads || (flipped && seen->valid)) finish(seen, 1, 0);
}
void renderer_notify_screen_change(const struct psx_gpu_screen *g) {
	const int moved = g->src_x != scr.sx || g->src_y != scr.sy, hres = scr.hres, vres = scr.vres, w = scr.w, h = scr.h;
	scr.sx = g->src_x; scr.sy = g->src_y;
	if (g->hres > 0 && g->vres > 0) { scr.hres = g->hres; scr.vres = g->vres; scr.w = g->w; scr.h = g->h; scr.x = g->x; scr.y = g->y; }
	screen_fw = 640.0f / scr.hres; screen_fh = 480.0f / scr.vres; if (moved) flip_age = 0;
	if (gpu.status & PSX_GPU_STATUS_RGB24) { seen = NULL; dirty24 = 1; return; }
	struct area *a = NULL; int best = 0;
	for (int i = 0; i < AREAS; i++) if (area[i].w) {
		const int n = shared(area + i, scr.sx, scr.sy, scr.hres, scr.vres); if (n * 2 < scr.hres * scr.vres && n * 2 < area[i].w * area[i].h) continue;
		if (n > best) { best = n; a = area + i; }
	}
	if (a && shared(a, scr.sx, scr.sy, scr.hres, scr.vres) * 2 < scr.hres * scr.vres && !a->is_screen && a->s) a = NULL;
	if (a) area_fit(a, scr.sx, scr.sy, scr.hres, scr.vres); else a = area_new(scr.sx, scr.sy, scr.hres, scr.vres, 1);
	seen = a; a->age = ++clock_; LOG("seen %d,%d %dx%d moved %d\n", a->x, a->y, a->w, a->h, moved);
	/* other size, same place: the picture that is there has to be shown again, if no new one is being drawn */
	if (moved || (!a->s && (hres != scr.hres || vres != scr.vres || w != scr.w || h != scr.h))) display(1);                       /* pictures that were skipped are known by renderer_left_out() */
}
void renderer_set_interlace(int enable, int is_odd) { }
void renderer_set_config(const struct rearmed_cbs *c) { }
void renderer_sync_ecmds(uint32_t *e) { area_set(e); extern void draw_ecmds(const uint32_t *); draw_ecmds(e); }
void renderer_flush_queues(void) { }

/* ---- once a vertical blank */
static void vblank(int dirty) {
	flip_age++; ticks++;
	if (!dark && gpu.status & PSX_GPU_STATUS_RGB24) { if (dirty24 && !gpu.dma.h && (!lists || ++waits24 > 2)) { display(0); dirty24 = waits24 = 0; } }
	else if (!dark && seen && (seen->s || seen->loads || seen->from_vram)) {
		/* not half a picture: when nothing was drawn since the last time, or after a while */
		if (flip_age >= SINGLE && (!lists || ++seen->waits > 2)) display(0);
	}
	else if (!dark && seen && seen->unseen && seen->valid && !hw_behind()) display(1);
	lists = 0;
	for (int i = 0; i < AREAS; i++) if (area[i].surf && area + i != seen && area + i != cur && !area[i].s && clock_ - area[i].age > 60 && !drawn_at(area[i].x, area[i].y, MIN(area[i].w, 1024 - area[i].x), area[i].h)) area_end(area + i);
	/* what is drawn elsewhere and not looked at would hold its textures for ever */
	for (int i = 0; i < AREAS; i++) if (area + i != seen && area[i].s && ++area[i].waits > 30) { finish(area + i, 0, 1); draw_forget(); }
	if (dark && !dark_shown) { struct scene *s = scene_new(); if (s) { show(s); dark_shown = 1; } }
	else if (ui_waiting() && seen && !dark && seen->valid && !seen->s) display(1);
	else if (ui_shown && !ui_waiting() && seen && !dark && !seen->s && !(gpu.status & PSX_GPU_STATUS_RGB24)) {       /* without the note */
		if (!seen->valid && !drawn_at(seen->x, seen->y, MIN(seen->w, 1024 - seen->x), MIN(seen->h, 512 - seen->y))) seen->from_vram = 1;
		ui_shown = 0; display(1);
	}
	if (ui_shown && !ui_waiting() && gpu.status & PSX_GPU_STATUS_RGB24) { ui_shown = 0; dirty24 = 1; }
}
void hw_render_blank(void) { vblank(0); }
static int vout_open(void) { return 0; }
static void vout_close(void) { }
static void set_mode(int w, int h, int raw_w, int raw_h, int bpp) { screen_bpp = bpp; }
static void flip(const void *vram, int offset, int bgr24, int x, int y, int w, int h, int dims_changed) {
	const int was = dark; dark = !vram; if (was != dark) LOG("dark %d\n", dark); if (was != dark) { dark_shown = 0; if (!dark && !(gpu.status & PSX_GPU_STATUS_RGB24)) display(1); }
	if (dims_changed && !dark) renderer_notify_screen_change(&gpu.screen);
	vblank(1);
}
struct rearmed_cbs dc_rearmed_cbs = {
	.pl_vout_open = vout_open, .pl_vout_set_mode = set_mode, .pl_vout_flip = flip, .pl_vout_close = vout_close,
	.frameskip = -1, .gpu_state_change = gpu_state_change,
};
void plugin_call_rearmed_cbs(void) {
	extern void GPUrearmedCallbacks(const struct rearmed_cbs *); extern unsigned hSyncCount, frame_counter;
	dc_rearmed_cbs.gpu_frame_count = &frame_counter; dc_rearmed_cbs.gpu_hcnt = &hSyncCount; GPUrearmedCallbacks(&dc_rearmed_cbs);
}
int renderer_init(void) {
	for (int i = 0; i < AREAS; i++) area_end(area + i);
	memset(drawn, 0, sizeof drawn); drawn_any = 0; dark = 1; dark_shown = 0; flip_age = 0; tex_reset(); return 0;
}
void gpu_clean(void) { renderer_init(); if (gpu.vram) memset(gpu.vram, 0, 1024 * 512 * 2); }        /* nothing of the last program remains */
void renderer_finish(void) { renderer_init(); }
int gpu_start(void) { if (hw_init()) return -1; tex_init(); return 0; }
