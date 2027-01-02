/* Textures. The pages of the PlayStation stay what they are, indices with 4 or 8 bits into a palette, so that other colours cost nothing. A page
 * is loaded in cells of 32 x 32 texels when a polygon needs them, and a cell again when the program has changed its piece of VRAM. If a picture
 * that is not drawn yet needs the old content, the new one goes into a second copy of the page.
 * Consulted: psx-spx ("GPU Texture", "CLUT"), Dreamcast System Architecture (twiddled and palette textures).
 * Part of the PlayStation emulator. SPDX-License-Identifier: GPL-2.0-or-later */
#include <kos.h>
#include <malloc.h>
#include <stdlib.h>
#include <string.h>
#include "gpudc.h"

uint32_t vram_version[16][64], page_version[32];
static struct tex *hash[128], *all_tex;
static uint16_t at2x2[256];                      /* where the blocks of 2 x 2 texels of a cell lie: y << 8 | x */
#define V16(x, y) (gpu.vram + ((y) & 511) * 1024 + ((x) & 1023))

void vram_changed(int x, int y, int w, int h) {
	if (w <= 0 || h <= 0) return;
	draw_forget();
	const int x0 = x >> 4, x1 = (x + w - 1) >> 4, y0 = y >> 5, y1 = (y + h - 1) >> 5;
	for (int j = y0; j <= y1; j++) for (int i = x0; i <= x1; i++) vram_version[j & 15][i & 63]++;
	for (int j = y0 >> 3; j <= y1 >> 3; j++) for (int i = x0 >> 2; i <= x1 >> 2; i++) page_version[(j & 1) * 16 + (i & 15)]++;
}

/* ---- colours */
static inline uint32_t argb(uint32_t c) { return 0xFF000000 | (c << 19 & 0xF80000) | (c << 14 & 0x70000) | (c << 6 & 0xF800) | (c << 1 & 0x700) | (c >> 7 & 0xF8) | (c >> 12 & 7); }
static inline uint16_t swap(uint32_t c) { return (c & 0x83E0) | (c & 31) << 10 | (c >> 10 & 31); }
static uint32_t clut_ver(int clut, int mode) {
	const int x = (clut & 63), y = clut >> 6 & 511; const uint32_t *v = vram_version[y >> 5]; uint32_t n = v[x];
	if (mode) for (int i = 1; i < 16; i++) n += v[(x + i) & 63];
	return n;
}
static struct clut info[64];
const struct clut *clut_info(int clut, int mode) {
	clut &= 0x7FFF; const uint32_t key = clut | mode << 16 | 1u << 31, ver = clut_ver(clut, mode); struct clut *c = info + ((clut ^ clut >> 6 ^ mode << 3) & 63);
	if (c->key == key && c->ver == ver) return c;
	c->key = key; c->ver = ver; memset(c->zero, 0, sizeof c->zero); memset(c->stp, 0, sizeof c->stp);
	const int y = clut >> 6, x = (clut & 63) * 16;
	for (int i = 0; i < (mode ? 256 : 16); i++) {
		const uint32_t v = *V16(x + i, y);
		if (!v) c->zero[i >> 5] |= 1u << (i & 31); else if (v & 0x8000) c->stp[i >> 5] |= 1u << (i & 31);
	}
	return c;
}
/* A colour for the PowerVR. 0000 is transparent everywhere. Translucent polygons with textures are so only where bit 15 is set; the forms MIX0,
 * MIX1 and MIX3 have the right share of the background in the alpha value, so that one pass does for both kinds of texels.
 * What is multiplied by MARK keeps its colour, and only bit 15 takes its alpha. */
static inline uint32_t form_colour(uint32_t c, int form) {
	if (!c) return form == MARK ? ~0u : 0;
	const uint32_t p = argb(c);
	switch (form) {
	case ALL: return p;
	case NOSTP: return c & 0x8000 ? 0 : p;
	case STP: return c & 0x8000 ? p : 0;
	case MASK: return c & 0x8000 ? 0xFFFFFFFF : 0;
	case MIX0: return c & 0x8000 ? (p & 0xFFFFFF) | 0x80000000 : p;
	case MIX1: return c & 0x8000 ? p & 0xFFFFFF : p;
	case MARK: return c & 0x8000 ? 0xFFFFFF : 0xFFFFFFFF;
	default: return c & 0x8000 ? p >> 2 & 0x3F3F3F : p;
	}
}
int palette(struct scene *s, int clut, int mode, int form) {
	clut &= 0x7FFF;
	const uint32_t key = clut | mode << 15 | form << 16 | 1u << 31, ver = clut_ver(clut, mode); const int step = mode ? 16 : 1, n = mode ? 256 : 16;
	const int y = clut >> 6, x = (clut & 63) * 16; int place = -1;
	/* those with 256 colours from below, those with 16 from above */
	for (int i = 0; i < BANKS; i += step) {
		const int b = mode ? i : BANKS - 1 - i;
		if (s->palkey[b] == key) {
			if (s->palver[b] == ver) return b;
			/* something near it has changed, or the palette itself */
			int k = 0; while (k < n && s->pal[b][k] == form_colour(*V16(x + k, y), form)) k++;
			if (k == n) { s->palver[b] = ver; return b; }
		}
		if (place < 0 && !(s->banks >> b & (mode ? 0xFFFF : 1))) place = b;
	}
	if (place < 0) return -1;
	s->banks |= (mode ? 0xFFFFull : 1ull) << place;
	for (int i = 0; i < step; i++) s->palkey[place + i] = 0;
	s->palkey[place] = key; s->palver[place] = ver;
	uint32_t *o = s->pal[place]; for (int i = 0; i < n; i++) o[i] = form_colour(*V16(x + i, y), form);
	return place;
}

int palette_free(const struct scene *s, int clut, int mode) {
	const uint32_t key = (clut & 0x7FFF) | mode << 15 | 1u << 31;
	for (int i = BANKS - (mode ? 16 : 1); i >= 0; i -= mode ? 16 : 1) if (!(s->banks >> i & (mode ? 0xFFFF : 1)) || (s->palkey[i] & 0x8000FFFF) == key) return 1;
	return 0;
}

/* ---- cells */
static uint32_t cell[512] __attribute__((aligned(32)));
static uint32_t cell_place(const struct tex *t, int c) {                     /* where a cell lies in the texture, in cells: y << 16 | x */
	int u = 0, v = 0; for (int i = 0; i < 3; i++) { v |= (c >> (2 * i) & 1) << i; u |= (c >> (2 * i + 1) & 1) << i; }
	if (t->w < t->h) { const int k = t->w >> 5 ? __builtin_ctz(t->w >> 5) : 0, m = (1 << 2 * k) - 1; u &= (1 << k) - 1; v = (v & ((1 << k) - 1)) | (c & ~m) >> 2 * k << k; }
	else if (t->w > t->h) { const int k = t->h >> 5 ? __builtin_ctz(t->h >> 5) : 0, m = (1 << 2 * k) - 1; v &= (1 << k) - 1; u = (u & ((1 << k) - 1)) | (c & ~m) >> 2 * k << k; }
	return v << 16 | u;
}
/* and where in VRAM. Of a piece of a page (see piece()) the texture repeats: what begins at column 3 lies there in the texture too */
static void cell_from(const struct tex *t, int c, int *x, int *y) {
	const uint32_t p = cell_place(t, c); const int m = t->mode & 3; int u = p & 15, v = p >> 16;
	if (t->piece) { u = (t->cu + ((u - t->cu) & ((t->w >> 5) - 1))) & 7; v = (t->cv + ((v - t->cv) & ((t->h >> 5) - 1))) & 7; }
	*x = t->x + (u << (m == 0 ? 3 : m == 1 ? 4 : 5)); *y = t->y + v * 32;
}
static void version_all(struct tex *t, struct copy *k) {                     /* which cells of this copy are as in VRAM */
	t->ok = 0; const uint32_t extra = t->mode & 4 ? clut_ver(t->clut, t->mode & 1) : 0; const int m = t->mode & 3;
	for (int c = 0; c < t->n; c++) {
		int x, y; cell_from(t, c, &x, &y);
		uint32_t ver = 1 + extra + vram_version[y >> 5 & 15][x >> 4 & 63]; if (m == 2) ver += vram_version[y >> 5 & 15][((x >> 4) + 1) & 63];
		if (k->ver[c] == ver) t->ok |= 1ull << c;
	}
}
/* The colours of a palette for a texture that has them itself: as ARGB1555, and in bits 16 to 18 which kind it is (0000, without bit 15, with it) */
static uint32_t texel(uint32_t c, int form) {
	if (!c) return 1 << 16;
	if (c & 0x8000) return 4 << 16 | (form == NOSTP ? 0 : form == MASK ? 0xFFFF : swap(c));
	return 2 << 16 | (form == STP || form == MASK ? 0 : swap(c) | 0x8000);
}
static const uint32_t *texels(const struct tex *t, uint32_t ver) {
	static struct { uint32_t key, ver; uint32_t c[256]; } last[2]; static int turn;
	const int m = t->mode & 1; const uint32_t key = t->clut | m << 15 | t->form << 16 | 1u << 31;
	for (int i = 0; i < 2; i++) if (last[i].key == key && last[i].ver == ver) return last[i].c;
	turn ^= 1; last[turn].key = key; last[turn].ver = ver; const uint16_t *s = V16((t->clut & 63) * 16, t->clut >> 6);
	for (int i = 0; i < (m ? 256 : 16); i++) last[turn].c[i] = texel(s[i], t->form);
	return last[turn].c;
}
static uint8_t seen[256];                        /* of a texture with 256 colours: which ones there are */
/* One square of blocks of 2 x 2 texels in twiddled order. s: its first word, n: how many blocks. The kinds of texels are returned. */
static uint32_t square(const struct tex *t, const uint32_t *col, const uint16_t *s, uint32_t *o, int n) {
	const uint16_t *b = at2x2, *e = at2x2 + n; uint32_t k = 0;
	switch (t->mode) {
	case 0:
		for (; b < e; b += 2) {
			const uint32_t b0 = b[0], b1 = b[1]; const uint8_t *p = (const uint8_t *)(s + (b0 >> 8) * 2048) + (b0 & 255), *q = (const uint8_t *)(s + (b1 >> 8) * 2048) + (b1 & 255);
			const uint32_t a = p[0], c = p[2048], f = q[0], g = q[2048];
			k |= 1u << (a & 15) | 1u << (a >> 4) | 1u << (c & 15) | 1u << (c >> 4) | 1u << (f & 15) | 1u << (f >> 4) | 1u << (g & 15) | 1u << (g >> 4);
			*o++ = (a & 15) | (c & 15) << 4 | (a & 0xF0) << 4 | (c & 0xF0) << 8 | (f & 15) << 16 | (g & 15) << 20 | (f & 0xF0) << 20 | (g & 0xF0) << 24;
		}
		return k;
	case 1:
		for (; b < e; b++) {
			const uint16_t *r = s + (*b >> 8) * 2048 + (*b & 255); const uint32_t a = r[0], d = r[1024], a0 = a & 255, a1 = a >> 8, d0 = d & 255, d1 = d >> 8;
			seen[a0] = seen[a1] = seen[d0] = seen[d1] = 1; *o++ = a0 | d0 << 8 | a1 << 16 | d1 << 24;
		}
		return 0;
	case 4:
		for (; b < e; b++) {
			const uint8_t *r = (const uint8_t *)(s + (*b >> 8) * 2048) + (*b & 255); const uint32_t e_ = r[0], d = r[2048];
			const uint32_t a0 = col[e_ & 15], a1 = col[d & 15], a2 = col[e_ >> 4], a3 = col[d >> 4]; k |= a0 | a1 | a2 | a3;
			*o++ = (a0 & 0xFFFF) | a1 << 16; *o++ = (a2 & 0xFFFF) | a3 << 16;
		}
		return k >> 16;
	case 5:
		for (; b < e; b++) {
			const uint16_t *r = s + (*b >> 8) * 2048 + (*b & 255); const uint32_t e_ = r[0], d = r[1024];
			const uint32_t a0 = col[e_ & 255], a1 = col[d & 255], a2 = col[e_ >> 8], a3 = col[d >> 8]; k |= a0 | a1 | a2 | a3;
			*o++ = (a0 & 0xFFFF) | a1 << 16; *o++ = (a2 & 0xFFFF) | a3 << 16;
		}
		return k >> 16;
	default:
		for (; b < e; b++) {
			const uint16_t *r = s + (*b >> 8) * 2048 + (*b & 255) * 2; const int f = t->form;
			const uint32_t a0 = texel(r[0], f), a1 = texel(r[1024], f), a2 = texel(r[1], f), a3 = texel(r[1025], f); k |= a0 | a1 | a2 | a3;
			*o++ = (a0 & 0xFFFF) | a1 << 16; *o++ = (a2 & 0xFFFF) | a3 << 16;
		}
		return k >> 16;
	}
}
static void cell_load(struct tex *t, struct copy *k, int c) {
	const int m = t->mode & 3; int x, y; cell_from(t, c, &x, &y);
	const int w = t->w < 32 ? t->w : 32, h = t->h < 32 ? t->h : 32; const uint32_t cver = t->mode & 4 ? clut_ver(t->clut, m) : 0;
	uint32_t ver = 1 + cver + vram_version[y >> 5 & 15][x >> 4 & 63]; if (m == 2) ver += vram_version[y >> 5 & 15][((x >> 4) + 1) & 63];
	k->ver[c] = ver;
	/* in cells that are not square the squares follow each other */
	const int side = w < h ? w : h, n = side * side / 4, words = (m == 0 ? side / 4 : m == 1 ? side / 2 : side) * (w > h), lines = w > h ? 0 : side;
	const uint32_t bytes = t->mode == 0 ? w * h / 2 : t->mode == 1 ? w * h : w * h * 2, part = bytes / (w * h / (side * side)); uint32_t kinds = 0; const uint32_t *col = t->mode & 4 ? texels(t, cver) : NULL;
	if (t->mode == 1) memset(seen, 0, sizeof seen);
	const uint16_t *s = V16(x, y); for (uint32_t at = 0; at < bytes; at += part, s += words + lines * 1024) kinds |= square(t, col, s, cell + at / 4, n);
	if (t->mode == 1) { for (int i = 0; i < 256; i++) if (seen[i] && !(t->used[i >> 5] >> (i & 31) & 1)) { t->used[i >> 5] |= 1u << (i & 31); t->changes++; } }
	else if (kinds & ~t->used[0]) { t->used[0] |= kinds; t->changes++; }
	vram_load(k->at + c * bytes, cell, (bytes + 31) & ~31);
	t->ok |= 1ull << c; COUNT(cells, 1);
}
static uint32_t tex_bytes(const struct tex *t) { const uint32_t n = t->w * t->h; const uint32_t b = t->mode == 0 ? n / 2 : t->mode == 1 ? n : n * 2; return b < 512 ? 512 : b; }

/* ---- pages */
static int texes;
static unsigned hash_of(uint32_t key) { return (key ^ key >> 7 ^ key >> 16) & 127; }
static void copy_free(struct tex *t, int i) { vram_put(t->copy[i]->at, tex_bytes(t)); free(t->copy[i]); t->copy[i] = NULL; }
/* make room: what was used longest ago and no picture needs any more */
static int make_room(const struct tex *keep) {
	const uint32_t alive = scenes_alive(); struct tex *old = NULL; int oi = 0;
	for (struct tex *t = all_tex; t; t = t->next) for (int i = 0; i < 3; i++) {
		struct copy *k = t->copy[i]; if (!k || (t == keep && i == t->now) || (int32_t)(k->last - alive) >= 0 || (t->touched && i == t->now && (int32_t)(t->scene - alive) >= 0)) continue;
		if (!old || (int32_t)(k->last - old->copy[oi]->last) < 0) { old = t; oi = i; }
	}
	if (!old) return 0;
	copy_free(old, oi); if (oi == old->now) { old->ok = 0; old->full = 0; old->seen = 0; draw_forget(); }
	if (!old->copy[0] && !old->copy[1] && !old->copy[2]) {
		struct tex **p; for (p = &all_tex; *p != old; p = &(*p)->next) ;
		*p = old->next; for (p = hash + hash_of(old->key); *p != old; p = &(*p)->same) ;
		*p = old->same; free(old); texes--;
	}
	return 1;
}
static struct copy *copy_new(struct tex *t) {
	struct copy *k = calloc(1, sizeof *k + t->n * 8); if (!k) return NULL;
	k->scene = k->ver + t->n;
	while (!(k->at = vram_get(tex_bytes(t)))) {
		if (make_room(t) || area_spare() || hw_waited()) continue;
		free(k); COUNT(no_copy, 1);
#ifdef TRACE
		unsigned n[8] = { 0 }, kb[8] = { 0 }, big[8] = { 0 }; for (struct tex *q = all_tex; q; q = q->next) for (int i = 0; i < 3; i++) if (q->copy[i]) { n[q->mode]++; kb[q->mode] += tex_bytes(q) >> 10; big[q->mode] += q->w == 256; }
		printf("PS gpu: full, wants %u; 4 bits %u %u KB, 8 bits %u %u KB, 16 bits %u %u KB, pieces %u %u KB (%u), %u %u KB (%u)\n", (unsigned)tex_bytes(t), n[0], kb[0], n[1], kb[1], n[2], kb[2], n[4], kb[4], big[4], n[5], kb[5], big[5]);
		extern void areas_print(void); areas_print();
#endif
		return NULL;
	}
	return k;
}
static uint32_t key_of(int page, int mode, int window, int clut, int form) { return ((page & 31) | mode << 5 | (mode > 1 ? form : 0) << 8 | (window & 0x1FFFFF) << 11) ^ (mode > 3 ? clut * 0x9E3779B1u : 0); }
struct tex *tex_find(int page, int mode, int window, int clut, int form) {
	const uint32_t key = key_of(page, mode, window, clut, form); const unsigned b = hash_of(key); struct tex *t;
	if (mode < 4) clut = 0;
	if (mode < 2) form = 0;
	for (t = hash[b]; t; t = t->same) if (t->key == key && t->clut == clut && t->form == form) break;
	if (!t) {
		if (texes > 700) make_room(NULL);        /* main memory has an end as well */
		if (!(t = calloc(1, sizeof *t))) return NULL;
		texes++;
		const int mx = window & 31, my = window >> 5 & 31, ox = window >> 10 & mx, oy = window >> 15 & my, m = mode & 3;
		t->key = key; t->clut = clut; t->form = form; t->mode = mode;
		t->w = mx ? (mx & -mx) * 8 : 256; t->h = my ? (my & -my) * 8 : 256;
		t->x = (page & 15) * 64 + (ox * 8 >> (m == 0 ? 2 : m == 1 ? 1 : 0)); t->y = (page >> 4 & 1) * 256 + oy * 8;
		if (window >> 20) { t->piece = 1; t->cu = window >> 12 & 7; t->cv = window >> 17 & 7; t->x = (page & 15) * 64; t->y = (page >> 4 & 1) * 256; }
		const int cx = t->w < 32 ? 1 : t->w / 32, cy = t->h < 32 ? 1 : t->h / 32; t->n = cx * cy; t->all = t->n == 64 ? ~0ull : (1ull << t->n) - 1;
		t->same = hash[b]; hash[b] = t; t->next = all_tex; all_tex = t; t->seen = 0;
	}
	/* has anything of its pages changed? */
	const int m = t->mode & 3; uint32_t v = 1; const int px = t->x >> 6, py = (t->y >> 8) * 16;
	for (int i = 0; i < (m == 0 ? 1 : m == 1 ? 2 : 4); i++) v += page_version[py + ((px + i) & 15)];
	if (t->mode & 4) v += clut_ver(t->clut, m) * 0x10001;
	if (!t->copy[t->now]) { if (!(t->copy[t->now] = copy_new(t))) return NULL; t->ok = 0; t->full = 0; t->seen = v; t->touched = 0; }
	else if (v != t->seen) { t->seen = v; version_all(t, t->copy[t->now]); t->full = t->ok == t->all; }
	t->copy[t->now]->last = scene_last();        /* nobody takes it away before it is used */
	return t;
}
static void settle(struct tex *t) {              /* notes which scene has used which cells */
	struct copy *k = t->copy[t->now];
	if (k) { if (t->touched) k->last = t->scene; for (uint64_t m = t->touched; m; m &= m - 1) k->scene[__builtin_ctzll(m)] = t->scene; }
	t->touched = 0;
}
static int stale_in_use(struct tex *t, struct copy *k, uint64_t cells, uint32_t alive) {
	for (uint64_t m = cells; m; m &= m - 1) if ((int32_t)(k->scene[__builtin_ctzll(m)] - alive) >= 0 && k->ver[__builtin_ctzll(m)]) return 1;
	return 0;
}
void tex_fetch(struct tex *t, uint64_t cells) {  /* before tex_need(): cells that the PowerVR has drawn itself */
	const int m = t->mode & 3, h = t->h < 32 ? t->h : 32, w = t->w < 32 ? t->w : 32, words = m == 0 ? w / 4 : m == 1 ? w / 2 : w;
	int x0 = 1024, y0 = 512, x1 = 0, y1 = 0;
	for (uint64_t c = cells & t->all & ~t->ok; c; c &= c - 1) {
		int x, y; cell_from(t, __builtin_ctzll(c), &x, &y);
		if (!drawn_at(x, y, words, h)) continue;
		if (x < x0) x0 = x; if (y < y0) y0 = y; if (x + words > x1) x1 = x + words; if (y + h > y1) y1 = y + h;
	}
	if (x1 > x0 && (m == 2 || fetch_due(x0, y0, x1 - x0, y1 - y0))) vram_fetch(x0, y0, x1 - x0, y1 - y0);
}
int tex_need(struct tex *t, struct scene *s, uint64_t cells) {
	if (t->scene != s->number) { settle(t); t->scene = s->number; }
	cells &= t->all; uint64_t miss = cells & ~t->ok; int moved = 0; struct copy *k = t->copy[t->now];
	if (miss) {
		settle(t); const uint32_t alive = scenes_alive();
		if (stale_in_use(t, k, miss, alive)) {
			const int was = t->now; int found = -1, empty = -1;
			for (int i = 0; i < 3; i++) if (i != was) {
				if (!t->copy[i]) { empty = i; continue; }
				version_all(t, t->copy[i]); if (!stale_in_use(t, t->copy[i], t->all & ~t->ok, alive)) { found = i; break; }
			}
			if (found < 0 && empty >= 0 && (t->copy[empty] = copy_new(t))) { found = empty; t->ok = 0; }
			if (found >= 0) { t->now = found; k = t->copy[found]; moved = 1; COUNT(copies, 1); if (!t->ok) { memset(t->used, 0, sizeof t->used); t->changes++; } }
			else version_all(t, k);                   /* no memory: the old picture gets the new texels */
			miss = cells & ~t->ok;
		}
		for (; miss; miss &= miss - 1) cell_load(t, k, __builtin_ctzll(miss));
		t->full = t->ok == t->all;
	}
	t->touched |= cells; k->last = s->number;
	return moved;
}
void tex_reset(void) {
	hw_idle();
	for (struct tex *t = all_tex, *n; t; t = n) { n = t->next; for (int i = 0; i < 3; i++) if (t->copy[i]) copy_free(t, i); free(t); }
	all_tex = NULL; texes = 0; memset(hash, 0, sizeof hash); memset(info, 0, sizeof info); draw_forget();
}
void tex_init(void) {
	for (int i = 0; i < 256; i++) { int x = 0, y = 0; for (int b = 0; b < 4; b++) { y |= (i >> (2 * b) & 1) << b; x |= (i >> (2 * b + 1) & 1) << b; } at2x2[i] = y << 8 | x; }
}

/* ---- pieces of VRAM as they are */
uint32_t upload(const uint16_t *src, int w, int h) {
	static uint32_t line[512 + 8] __attribute__((aligned(32)));
	uint32_t at; while (!(at = vram_get(w * h * 2))) if (!make_room(NULL) && !area_spare() && !hw_waited()) return 0;
	/* narrow ones several lines at once, 32 bytes are the least that goes */
	const int lines = w < 16 ? 1024 / w : 1; int have = 0; uint32_t *o = line, to = at;
	for (int y = 0; y < h; y++, src += 1024) {
		const uint32_t *s = (const uint32_t *)((uintptr_t)src & ~3), *e = s + w / 2;
#define TWO(c) { const uint32_t c_ = c, g_ = c_ & 0x03E003E0; *o++ = (c_ & 0x001F001F) << 11 | g_ << 1 | (c_ >> 10 & 0x001F001F) | ((g_ + 0x7FE07FE0) >> 10 & 0x00200020); }  /* the lowest bit of green: so that rounding takes nothing of the 5 bits */
		if (!((uintptr_t)src & 2)) while (s < e) TWO(*s++)
		else for (uint32_t a = *s++, b; s <= e; a = b) { b = *s++; TWO(a >> 16 | b << 16) }
		if (++have == lines || y == h - 1) { vram_load(to, line, ((uint8_t *)o - (uint8_t *)line + 31) & ~31); to += w * 2 * have; have = 0; o = line; }
	}
	return at;
}
