/* The picture: every tile of a sprite is a sprite of the PowerVR, with textures and colours in tables like in the Neo Geo.
 *
 * Tiles are in the video memory with 4 bits for a point, 32768 (4 MB) of the disc console all at once, those of a cartridge as far as they
 * have been needed, in blocks of 32. 1024 x 1024 points are one texture: tiles of the same colours need no new header. The PowerVR has 64 tables
 * of 16 colours and the Neo Geo 256; the ones a picture needs are put there, and what has no room is drawn with textures of 16 bits.
 * Everything is in the list of transparent polygons in the order of the Neo Geo, the PowerVR does not sort.
 *
 * (c) 2026 Pascal Papara. GPL v2 or later. */
#include <kos.h>
#include <dc/sq.h>
#include <arch/timer.h>
#include <stdlib.h>
#include "dc.h"
#include "draw.h"
struct Video video_stats;
#define NONE 0xFFFF
#define TILE_BLOCK 32                               /* tiles that are loaded together: 4 KB */

/* ---- the way into the tile accelerator */
static u32 *sq; static int scene;                   /* 0 no, 1 begun */
static u32 scene_no = 1; static u32 last_header; static u32 h0, h1, h2;
#define PREF(p) __asm__ __volatile__("pref @%0" : : "r"(p))
/* The picture before is still being drawn while the next one is put together. What it uses stays as it is; only when there is
 * nothing else left that can be replaced its end is waited for. This tells whether something last used then may go */
static int waited;
static int may_go(u32 used) {
	if (used == scene_no) return 0;
	if (used + 1 == scene_no && !waited) { u64 t = timer_us_gettime64(); pvr_wait_render_done(); video_stats.us_wait += timer_us_gettime64() - t; waited = 1; }
	return 1;
}
static void begin_scene(void) {
	u64 t = timer_us_gettime64(); pvr_wait_ready(); video_stats.us_wait += timer_us_gettime64() - t; waited = 0;
	pvr_scene_begin(); pvr_list_begin(PVR_LIST_TR_POLY); scene = 1; scene_no++; last_header = 0;
}
static void open_sq(void) { if (!scene) begin_scene(); sq = sq_lock((void *)PVR_TA_INPUT); last_header = 0; }
static void close_sq(void) { sq_unlock(); }
static inline void header(u32 texture) {            /* the last word tells the texture, its format and colours */
	if (texture == last_header) return; last_header = texture; video_stats.headers++;
	u32 *p = sq; p[0] = h0; p[1] = h1; p[2] = h2; p[3] = texture; p[4] = 0xFFFFFFFF; p[5] = 0; p[6] = p[7] = 0; PREF(p); sq = p + 8;
}
static inline __attribute__((always_inline)) void quad(float x0, float y0, float x1, float y1, u32 a, u32 b, u32 c) {
	u32 *p = sq; float *f = (float *)p; const float z = 1;
	p[0] = PVR_CMD_VERTEX_EOL; f[1] = x0; f[2] = y0; f[3] = z; f[4] = x1; f[5] = y0; f[6] = z; f[7] = x1; PREF(p);
	f[8] = y1; f[9] = z; f[10] = x0; f[11] = y1; p[12] = 0; p[13] = a; p[14] = b; p[15] = c; PREF(p + 8); sq = p + 16;
}
static void plain(float x0, float y0, float x1, float y1, u32 argb) {     /* without a texture */
	static u32 k[8]; static int made;
	if (!made) {
		made = 1; pvr_sprite_cxt_t c; pvr_sprite_cxt_col(&c, PVR_LIST_TR_POLY); c.gen.culling = PVR_CULLING_NONE; c.depth.comparison = PVR_DEPTHCMP_ALWAYS; c.depth.write = PVR_DEPTHWRITE_DISABLE;
		pvr_sprite_hdr_t h __attribute__((aligned(32))); pvr_sprite_compile(&h, &c); memcpy(k, &h, 32);
	}
	u32 *p = sq; for (int i = 0; i < 8; i++) p[i] = k[i]; p[4] = argb; PREF(p); sq = p + 8; last_header = 0;
	quad(x0, y0, x1, y1, 0, 0, 0);
}
static u32 uv64[65], uv16[17], uv8[9];               /* k / 64, 16, 8 as the upper half of a float */
static u32 half(float f) { union { float f; u32 u; } v = { f }; return v.u >> 16; }
#define UV(u, v) ((u) << 16 | (v))
/* the size is part of the second word of a header; there are three kinds of textures here */
static u32 mode_big, mode_letters, mode_tile, mode_letter;
static void make_headers(void) {
	u32 *m[4] = { &mode_big, &mode_letters, &mode_tile, &mode_letter }; static const int s[4] = { 1024, 512, 16, 8 };
	for (int i = 0; i < 4; i++) {
		pvr_sprite_cxt_t c; pvr_sprite_hdr_t h __attribute__((aligned(32))); pvr_sprite_cxt_txr(&c, PVR_LIST_TR_POLY, PVR_TXRFMT_PAL4BPP | PVR_TXRFMT_TWIDDLED, s[i], s[i], (pvr_ptr_t)PVR_RAM_INT_BASE, PVR_FILTER_NONE);
		c.gen.culling = PVR_CULLING_NONE; c.depth.comparison = PVR_DEPTHCMP_ALWAYS; c.depth.write = PVR_DEPTHWRITE_DISABLE; c.gen.alpha = PVR_ALPHA_ENABLE;
		c.txr.env = PVR_TXRENV_REPLACE; c.txr.alpha = PVR_TXRALPHA_ENABLE; c.blend.src = PVR_BLEND_SRCALPHA; c.blend.dst = PVR_BLEND_INVSRCALPHA;
		pvr_sprite_compile(&h, &c); u32 *w = (u32 *)&h; h0 = w[0]; h1 = w[1]; *m[i] = w[2];
	}
	for (int i = 0; i <= 64; i++) uv64[i] = half(i / 64.f); for (int i = 0; i <= 16; i++) uv16[i] = half(i / 16.f); for (int i = 0; i <= 8; i++) uv8[i] = half(i / 8.f);
}
static void mode(u32 m) { if (h2 != m) { h2 = m; last_header = 0; } }

/* ---- colours */
static u32 high[256], low[256]; static struct { u16 name, version; u32 used; } table[64]; static u8 table_of[1024];
static int overflow;
static void make_colours(void) {                    /* 6 bits each, the lowest one for all three together and the other way round */
	for (int i = 0; i < 256; i++) {
		int d = i >> 7 ^ 1, r = (i << 2 & 0x3C) | (i >> 5 & 2) | d, g = (i >> 4 & 2) | d, b = (i >> 3 & 2) | d;
		#define L(x) ((x) * 259 >> 6)
		high[i] = 0xFF000000 | L(r) << 16 | L(g) << 8 | L(b); g = i >> 2 & 0x3C; b = i << 2 & 0x3C; low[i] = L(g) << 8 | L(b);
	}
}
static inline u32 colour(u16 c) { u32 v = high[c >> 8] + low[c & 255]; return neo.shadow ? (v >> 1 & 0x7F7F7F) | 0xFF000000 : v; }
/* where the 16 colours are, or -1 */
static int table_for(int n) {
	int name = n | neo.palbank << 8 | (neo.shadow ? 512 : 0), v = pal_version[neo.palbank][n], t = table_of[name];
	if (t < 64 && table[t].name == name) {
		if (table[t].version == v) { table[t].used = scene_no; return t; }
		if (table[t].used + 1 < scene_no) goto fill;      /* an old one */
	}
	{ u32 oldest = scene_no; t = -1; static int from; for (int i = 0; i < 64; i++) { int k = (from + i) & 63; if (table[k].used < oldest) { oldest = table[k].used; t = k; } } from++; }
	if (t < 0 || !may_go(table[t].used)) { overflow = 1; return -1; }
fill:
	table[t].name = name; table[t].version = v; table[t].used = scene_no; table_of[name] = t;
	const u16 *p = neo.pal[neo.palbank] + n * 16; volatile u32 *to = (volatile u32 *)(0xA05F9000 + t * 64);
	to[0] = 0; for (int i = 1; i < 16; i++) to[i] = colour(p[i]);
	return t;
}

/* ---- tiles in the video memory */
static u32 tiles_at, tiles_got; static int last_sheet; static u32 places;              /* address in the video memory; tiles there is room for */
static u16 *place_of, *block_in; static u32 *block_used; static u32 slots, clock_hand;
static u32 spread[2][256];                          /* 8 points of one plane, 4 bits for each */
static u8 *cd_empty; static u8 *spare_tile;
static inline u32 wide(u32 x) { x &= 0xFFFF; x = (x | x << 8) & 0x00FF00FF; return (x | x << 4) & 0x0F0F0F0F; }
static inline u32 close_(u32 x) { x &= 0x0F0F0F0F; x = (x | x >> 4) & 0x00FF00FF; return (x | x >> 8) & 0xFFFF; }
/* n x n points, 8 in a word, to the order of the PowerVR and back: the bits of y and x take turns */
static void square8(const u32 *rows, int step, u16 *to) {
	for (int bx = 0; bx < 2; bx++) for (int by = 0; by < 2; by++, to += 4) {
		const u32 *r = rows + by * 4 * step; int s = bx * 16;
		u32 a = wide(r[0] >> s) | wide(r[step] >> s) << 4, b = wide(r[2 * step] >> s) | wide(r[3 * step] >> s) << 4;
		to[0] = a; to[1] = b; to[2] = a >> 16; to[3] = b >> 16;
	}
}
static void unsquare8(const u16 *from, u32 *rows, int step) {
	for (int i = 0; i < 8; i++) rows[i * step] = 0;
	for (int bx = 0; bx < 2; bx++) for (int by = 0; by < 2; by++, from += 4) {
		u32 *r = rows + by * 4 * step; int s = bx * 16; u32 a = from[0] | from[2] << 16, b = from[1] | from[3] << 16;
		r[0] |= close_(a) << s; r[step] |= close_(a >> 4) << s; r[2 * step] |= close_(b) << s; r[3 * step] |= close_(b >> 4) << s;
	}
}
static void from_disc(const u8 *p, u16 *to) {        /* a tile as the disc console has it; the first 64 bytes are the right half */
	u32 rows[32];
	for (int h = 0; h < 2; h++) for (int y = 0; y < 16; y++) { const u8 *q = p + (h ? 0 : 64) + y * 4; rows[y * 2 + h] = spread[0][q[1]] | spread[0][q[0]] << 1 | spread[0][q[3]] << 2 | spread[0][q[2]] << 3; }
	square8(rows, 2, to); square8(rows + 16, 2, to + 16); square8(rows + 1, 2, to + 32); square8(rows + 17, 2, to + 48);
}
static void to_disc(const u16 *from, u8 *p) {
	u32 rows[32]; unsquare8(from, rows, 2); unsquare8(from + 16, rows + 16, 2); unsquare8(from + 32, rows + 1, 2); unsquare8(from + 48, rows + 17, 2);
	for (int h = 0; h < 2; h++) for (int y = 0; y < 16; y++) {
		u32 v = rows[y * 2 + h]; u8 *q = p + (h ? 0 : 64) + y * 4; static const u8 o[4] = { 1, 0, 3, 2 };
		for (int k = 0; k < 4; k++) { u32 b = v >> k & 0x11111111; b = (b | b >> 3) & 0x03030303; b = (b | b >> 6) & 0x000F000F; q[o[k]] = b | b >> 12; }
	}
}
static void to_video(u32 at, const void *from, u32 n) { sq_cpy((void *)(0x10000000 | PVR_TA_TEX_MEM | (at & 0x7FFFFF)), from, n); }
/* one tile is kept here while a program writes it bit by bit */
static u32 kept = ~0u; static int kept_new; static u8 kept_tile[128] __attribute__((aligned(32)));
static u16 one[64] __attribute__((aligned(32)));
static int nothing(const void *p, int words) { const u32 *q = p; u32 v = 0; while (words--) v |= *q++; return !v; }
static void put_tile(u32 n, const u8 *p) {
	from_disc(p, one); to_video(tiles_at + n * 128, one, 128);
	if (nothing(one, 32)) cd_empty[n >> 3] |= 1 << (n & 7); else cd_empty[n >> 3] &= ~(1 << (n & 7));
}
static void keep_done(void) { if (kept_new) { kept_new = 0; put_tile(kept, kept_tile); } }
static void get_tile(u32 n, u8 *p) {
	if (n == kept) { if (p != kept_tile) memcpy(p, kept_tile, 128); return; }
	const volatile u32 *v = (const volatile u32 *)(0xA4000000 + ((tiles_at + n * 128) & 0x7FFFFF)); for (int i = 0; i < 32; i++) ((u32 *)one)[i] = v[i];
	to_disc(one, p);
}
void gfx_spr_write(u32 at, const u8 *from, u32 bytes) {
	if (!cd_empty) return;
	at &= 0x3FFFFF;
	while (bytes) {
		u32 n = at >> 7, o = at & 127, k = 128 - o; if (k > bytes) k = bytes;
		if (k == 128) { if (n == kept) { kept = ~0u; kept_new = 0; } put_tile(n, from); }
		else { if (n != kept) { keep_done(); get_tile(n, kept_tile); kept = n; } memcpy(kept_tile + o, from, k); kept_new = 1; }
		at = (at + k) & 0x3FFFFF; from += k; bytes -= k;
	}
}
void gfx_spr_read(u32 at, u8 *to, u32 bytes) {
	if (!cd_empty) { memset(to, 0, bytes); return; }
	static u8 t[128]; keep_done(); at &= 0x3FFFFF;
	while (bytes) { u32 o = at & 127, k = 128 - o; if (k > bytes) k = bytes; if (at >> 7 != kept) { get_tile(at >> 7, kept_tile); kept = at >> 7; } memcpy(to, kept_tile + o, k); at = (at + k) & 0x3FFFFF; to += k; bytes -= k; }
}
/* a block of a cartridge comes into the video memory; the place, or NONE while the disc turns */
static int budget;                                  /* so many for one picture, the rest a little later */
static int unpack_block(const u8 *p, const u8 *end, u8 *to) {
	u8 *o = to, *const stop = to + TILE_BLOCK * 128;
	while (p < end) {
		u32 t = *p++, n = t >> 4, k = (t & 15) + 4; if (n == 15) { u32 b; do n += b = *p++; while (b == 255); }
		if (n > (u32)(stop - o)) return -1; while (n--) *o++ = *p++;
		if (o == stop) return 0;
		u32 d = p[0] | p[1] << 8; p += 2; if (k == 19) { u32 b; do k += b = *p++; while (b == 255); }
		if (!d || d > (u32)(o - to) || k > (u32)(stop - o)) return -1;
		const u8 *m = o - d; while (k--) *o++ = *m++;
	}
	return -1;
}
static u32 __attribute__((noinline)) load_block(u32 b) {
	static u8 room[TILE_BLOCK * 128] __attribute__((aligned(32)));
	if (b >= block_count || budget <= 0) { video_stats.missing++; return NONE; }
	u32 at = block_at[b];
	u32 size = PAGE - (at >> 1) % PAGE;             /* no block goes over the end of a page, and unpacking stops by itself */
	const u8 *p = disc_page((at >> 1) / PAGE); if (!p) { video_stats.missing++; return NONE; }
	p += (at >> 1) % PAGE;
	const void *from = p; if (at & 1) { if (unpack_block(p, p + size, room)) memset(room, 0, sizeof room); from = room; }
	else if ((u32)p & 7) { memcpy(room, p, sizeof room); from = room; }
	/* the place that has not been used for the longest time, looked for in small parts */
	u32 best = clock_hand % slots, old = ~0u; for (int i = 0; i < 24; i++) { u32 k = (clock_hand + i) % slots; if (block_used[k] < old) { old = block_used[k]; best = k; } } clock_hand = (clock_hand + 24) % slots;
	if (old == scene_no) { for (u32 k = 0; k < slots; k++) if (block_used[k] < old) { old = block_used[k]; best = k; } if (old == scene_no) { video_stats.missing++; return NONE; } }
	if (!may_go(old)) { video_stats.missing++; return NONE; }
	if (block_in[best] != NONE) place_of[block_in[best]] = NONE;
	block_in[best] = b; place_of[b] = best; block_used[best] = scene_no;
	sq_unlock(); to_video(tiles_at + best * sizeof room, from, sizeof room); sq = sq_lock((void *)PVR_TA_INPUT);
	video_stats.loads++; budget--;
	return best;
}
/* where a tile is, or -1: there is nothing to draw */
static inline int place(u32 t) {
	t &= neo.tiles - 1;
	if (neo.cd) return cd_empty[t >> 3] >> (t & 7) & 1 ? -1 : (int)t;
	u32 b = t / TILE_BLOCK; if (b >= block_count || tile_empty[t >> 3] >> (t & 7) & 1) return -1;
	u32 s = place_of[b]; if (s == NONE && (s = load_block(b)) == NONE) return -1;
	block_used[s] = scene_no; return s * TILE_BLOCK + (t & (TILE_BLOCK - 1));
}
/* textures with 16 bits, for more than 64 tables of colours */
#define MORE 1024
static u32 more_at; static struct { u32 key; u32 used; u16 version; } more[MORE];
static u32 with_colours(int where, int n) {         /* the word for the header, or 0 */
	static u16 t[256] __attribute__((aligned(32))), c[16];
	u32 key = where | (u32)n << 16 | (neo.palbank ? 1u << 24 : 0) | (neo.shadow ? 1u << 25 : 0), h = (where * 37 + n * 101) % (MORE - 4), best = h; const u16 version = pal_version[neo.palbank][n];
	for (u32 k = h; k < h + 4; k++) { if (more[k].key == key && more[k].version == version && more[k].used) { more[k].used = scene_no; best = k; goto have; } if (more[k].used < more[best].used) best = k; }
	if (!may_go(more[best].used)) return 0;
	for (int i = 1; i < 16; i++) { u32 v = colour(neo.pal[neo.palbank][n * 16 + i]); c[i] = 0x8000 | (v >> 9 & 0x7C00) | (v >> 6 & 0x3E0) | (v >> 3 & 31); }
	{ const volatile u32 *v = (const volatile u32 *)(0xA4000000 + ((tiles_at + where * 128) & 0x7FFFFF)); u16 *q = t; for (int i = 0; i < 32; i++) { u32 x = v[i]; for (int k = 0; k < 8; k++, x >>= 4) *q++ = c[x & 15]; } }
	sq_unlock(); to_video(more_at + best * 512, t, 512); sq = sq_lock((void *)PVR_TA_INPUT); more[best].key = key; more[best].version = version; more[best].used = scene_no; video_stats.more_colours++;
have:
	return PVR_TXRFMT_ARGB1555 | PVR_TXRFMT_TWIDDLED | ((more_at + best * 512) & 0x7FFFFF) >> 3;
}

/* ---- sprites */
typedef struct { s16 y0, y1; u8 tile, clipped; u8 v0, v1; } Part;      /* lines on the screen, tile in the column, rows of it */
static Part part[80]; static int parts;
static void add_part(int line, int n, int t, int v0, int v1, int top, int bottom) {
	line &= 511; if (line + n > 512) line -= 512;     /* over the edge of the 512 lines */
	if (line >= bottom || line + n <= top) return;
	Part *p = part + parts++; p->tile = t; p->v0 = v0; p->v1 = v1; p->y0 = line; p->y1 = line + n; p->clipped = 0;
	if (line < top || line + n > bottom) {           /* only a part of it is in this band */
		int a = line < top ? top - line : 0, b = line + n > bottom ? bottom - line : n, h = v1 - v0;
		p->y0 = line + a; p->y1 = line + b; p->clipped = 1;
		if (h == n) { p->v1 = v0 + b; p->v0 = v0 + a; } else { p->v0 = v0 + (a * h + n / 2) / n; p->v1 = v0 + (b * h + n / 2) / n; if (p->v1 <= p->v0) p->v1 = p->v0 + 1; if (p->v1 > 16) p->v0 = 15, p->v1 = 16; }
	}
}
/* the parts of a column of tiles: 256 lines from the top and the same from the bottom, both made smaller by the table */
static void make_parts(int y, int size, int v, int top, int bottom) {
	const u8 *first = zoom_first[v]; const int up = 512 - y, high = size > 32 ? 512 : size * 16;
	parts = 0;
	if (size <= 32) {
		for (int t = 0; t < 16; t++) {
			int a = first[t], n = (t == 15 ? v + 1 : first[t + 1]) - a; if (a >= high) break;
			if (n > 0) add_part(up + a, a + n > high ? high - a : n, t, 0, a + n > high ? (high - a) * 16 / n : 16, top, bottom);
		}
		if (v < 255 && v + 1 < high) add_part(up + v + 1, (high < 256 ? high : 256) - v - 1, 15, 15, 16, top, bottom);      /* its last line again and again */
		for (int t = 15; t >= 0 && high > 256; t--) {
			int a = first[t], n = (t == 15 ? v + 1 : first[t + 1]) - a, r = 512 - a - n; if (r >= high) break;
			if (n > 0) add_part(up + r, r + n > high ? high - r : n, 31 - t, 0, r + n > high ? (high - r) * 16 / n : 16, top, bottom);
		}
		if (v < 255 && high > 256) { int n = 255 - v; if (256 + n > high) n = high - 256; add_part(up + 256, n, 16, 0, 1, top, bottom); }
		return;
	}
	for (int side = 0; side < 2; side++) for (int base = 0; base < 256; base += 2 * (v + 1)) for (int back = 0; back < 2; back++) for (int t = 0; t < 16; t++) {
		int a = first[t], n = (t == 15 ? v + 1 : first[t + 1]) - a; if (n <= 0) continue;
		int p = base + (back ? 2 * (v + 1) - a - n : a), k = n; if (p >= 256) continue; if (p + k > 256) k = 256 - p;
		int turned = side ^ back;                    /* the lower half of the map */
		if (parts < 78) add_part(up + (side ? 512 - p - k : p), k, turned ? 31 - t : t, 0, 16, top, bottom);
	}
}
void gfx_sprites(int top, int bottom) {
	u64 begun = timer_us_gettime64(); open_sq();
	const float up = 240 - BOTTOM; (void)up;
	#define SY(y) ((float)((y) - TOP + 8))
	if (neo.dark) { plain(0, SY(top), 320, SY(bottom), 0xFF000000); close_sq(); return; }
	plain(0, SY(top), 320, SY(bottom), colour(neo.pal[neo.palbank][4095]));
	if (neo.no_sprites) { close_sq(); return; }
	if (neo.cd) keep_done();
	const u16 *scb2 = neo.vram + 0x8000, *scb3 = neo.vram + 0x8200, *scb4 = neo.vram + 0x8400; const u32 base = (tiles_at & 0x7FFFFF) >> 3;
	int x = 0, y = 0, size = 0, h = 15, v = 255, made = 0;
	int pal = -1, tab = -1; mode(mode_big);
	for (int i = 1; i < 382; i++) {
		u32 c = scb3[i];
		if (c & 0x40) x += h + 1; else { x = scb4[i] >> 7; y = c >> 7; size = c & 63; v = scb2[i] & 255; made = 0; }
		h = scb2[i] >> 8 & 15; x &= 511;
		if (!size || (x >= 320 && x + h < 512)) continue;
		if (!made) { made = 1; make_parts(y, size, v, top, bottom); }
		if (!parts) continue;
		const float x0 = x >= 320 ? x - 512 : x, x1 = x0 + h + 1; const u16 *map = neo.vram + i * 64;
		for (const Part *p = part, *end = part + parts; p < end; p++) {
			u32 m = map[p->tile * 2], a = map[p->tile * 2 + 1], t = m | (a & 0xF0) << 12;
			if (a & 12 && !neo.aa_off) t = a & 8 ? (t & ~7) | neo.aa : (t & ~3) | (neo.aa & 3);
			int w = place(t); if (w < 0) continue;
			int n = a >> 8; if (n != pal) { pal = n; tab = table_for(n); }
			video_stats.tiles++;
			if (tab >= 0 && !p->clipped && p->v1 - p->v0 == 16) {
				int sheet = w & ~4095; if (sheet > last_sheet) sheet = last_sheet;       /* 1024 x 1024 points must end inside the memory */
				header(PVR_TXRFMT_PAL4BPP | PVR_TXRFMT_TWIDDLED | tab << 21 | (base + sheet * 16)); w -= sheet;
				extern u8 tile_x[], tile_y[]; u32 u = tile_x[w & 4095], s = tile_y[w & 4095];
				u32 u0 = uv64[u + (a & 1)], u1 = uv64[u + (~a & 1)], v0 = uv64[s + (a >> 1 & 1)], v1 = uv64[s + (~a >> 1 & 1)];
				quad(x0, SY(p->y0), x1, SY(p->y1), UV(u0, v0), UV(u1, v0), UV(u1, v1));
				continue;
			}
			u32 k = tab >= 0 ? PVR_TXRFMT_PAL4BPP | PVR_TXRFMT_TWIDDLED | tab << 21 | (base + w * 16) : with_colours(w, n);
			if (!k) continue;
			mode(mode_tile); header(k);
			u32 u0 = uv16[a & 1 ? 16 : 0], u1 = uv16[a & 1 ? 0 : 16], v0 = uv16[a & 2 ? 16 - p->v0 : p->v0], v1 = uv16[a & 2 ? 16 - p->v1 : p->v1];
			quad(x0, SY(p->y0), x1, SY(p->y1), UV(u0, v0), UV(u1, v0), UV(u1, v1)); mode(mode_big);
		}
	}
	close_sq(); video_stats.us_draw += timer_us_gettime64() - begun;
}
u8 tile_x[4096], tile_y[4096];

/* ---- letters */
static u32 letters_at, letters; static u32 *letter_new; static u8 *letter_empty; static int any_new;
static void letter_put(u32 n) {
	const u8 *p = n < 512 ? neo.board + n * 32 : neo.fix + (n - 512) * 32; u32 rows[8]; static u16 to[16] __attribute__((aligned(32)));
	for (int y = 0; y < 8; y++) rows[y] = p[16 + y] | p[24 + y] << 8 | p[y] << 16 | (u32)p[8 + y] << 24;
	square8(rows, 1, to); to_video(letters_at + n * 32, to, 32);
	if (nothing(to, 8)) letter_empty[n >> 3] |= 1 << (n & 7); else letter_empty[n >> 3] &= ~(1 << (n & 7));
}
void gfx_fix_changed(u32 at, u32 bytes) {
	if (!letter_new || !bytes) return;
	u32 a = at / 32 + 512, b = (at + bytes - 1) / 32 + 512; if (b >= letters) b = letters - 1;
	for (any_new = 1; a <= b; a++) letter_new[a >> 5] |= 1u << (a & 31);
}
static void new_letters(void) {
	any_new = 0;
	for (u32 i = 0; i < letters / 32; i++) if (letter_new[i]) { for (int b = 0; b < 32; b++) if (letter_new[i] >> b & 1) letter_put(i * 32 + b); letter_new[i] = 0; }
}
void gfx_fix(int top, int bottom) {
	if (neo.no_fix || neo.dark) return;
	open_sq(); if (any_new) { close_sq(); new_letters(); open_sq(); }
	int pal = -1, tab = -1; const u32 base = (letters_at & 0x7FFFFF) >> 3, count = neo.fix_size / 32 - 1; mode(mode_letters);
	for (int row = top >> 3; row <= (bottom - 1) >> 3; row++) {
		const u16 *map = neo.vram + 0x7000 + row; int y0 = row * 8, y1 = y0 + 8, whole = y0 >= top && y1 <= bottom; const int a = whole ? 0 : y0 < top ? top - y0 : 0, b = whole ? 8 : y1 > bottom ? bottom - y0 : 8;
		for (int x = 0; x < 40; x++, map += 32) {
			u32 e = *map, n = e & 4095;
			if (neo.use_board) n &= 511; else { if (neo.fix_kind) n |= fix_bank(x, row) << 12; n = (n & count) + 512; }
			if (letter_empty[n >> 3] >> (n & 7) & 1) continue;
			if ((int)(e >> 12) != pal) { pal = e >> 12; tab = table_for(pal); if (tab < 0) { pal = -1; continue; } }
			video_stats.letters++;
			if (whole) {
				header(PVR_TXRFMT_PAL4BPP | PVR_TXRFMT_TWIDDLED | tab << 21 | (base + ((n >> 12) << 14)));
				u32 u = tile_x[n & 4095], s = tile_y[n & 4095];
				quad(x * 8, SY(y0), x * 8 + 8, SY(y1), UV(uv64[u], uv64[s]), UV(uv64[u + 1], uv64[s]), UV(uv64[u + 1], uv64[s + 1]));
			} else {
				mode(mode_letter); header(PVR_TXRFMT_PAL4BPP | PVR_TXRFMT_TWIDDLED | tab << 21 | (base + n * 4));
				quad(x * 8, SY(y0 + a), x * 8 + 8, SY(y0 + b), UV(uv8[0], uv8[a]), UV(uv8[8], uv8[a]), UV(uv8[8], uv8[b])); mode(mode_letters);
			}
		}
	}
	close_sq();
}

/* ---- texts over it and the end of a picture */
static u32 font_at; static struct { s16 x, y, w, h; u32 argb; int glyph; } over[700]; static int overs;
static void font_make(void) {                       /* the letters of the console, 12 x 24, in 256 x 256 */
	u16 *px = calloc(256 * 256, 2); static u16 g[24 * 16]; if (!px) return;
	for (int n = 1; n < 191; n++) {
		int c = n < 95 ? n + 32 : n + 65; memset(g, 0, sizeof g);           /* Latin 1: 33 to 126, 160 to 255 */
		bfont_draw_ex(g, 12, 0xFFFF, 0, 16, false, c, false, false);
		for (int y = 0; y < 24; y++) for (int x = 0; x < 12; x++) px[(n / 20 * 24 + y) * 256 + n % 20 * 12 + x] = g[y * 12 + x] ? 0xFFFF : 0x0FFF;
	}
	pvr_txr_load(px, (pvr_ptr_t)font_at, 256 * 256 * 2); free(px);
}
int video_text_width(const char *t) { return strlen(t) * 8; }
void video_text(int x, int y, u32 colour, const char *t) {
	for (; *t; t++, x += 8) { int c = (u8)*t, n = c > 32 && c < 127 ? c - 32 : c > 159 ? c - 65 : 0; if (n && overs < 700) { over[overs].x = x; over[overs].y = y; over[overs].argb = colour; over[overs++].glyph = n; } }
}
void video_box(int x, int y, int w, int h, u32 colour) { if (overs < 700) { over[overs].x = x; over[overs].y = y; over[overs].w = w; over[overs].h = h; over[overs].argb = colour; over[overs++].glyph = 0; } }
static void overlay(void) {
	pvr_poly_cxt_t c; pvr_poly_hdr_t h; int was = -1;
	for (int i = 0; i < overs; i++) {
		int g = over[i].glyph, t = g != 0; float x = over[i].x, y = over[i].y, w = t ? 8 : over[i].w, k = t ? 16 : over[i].h, u = g % 20 * 12 / 256.f, v = g / 20 * 24 / 256.f;
		if (t != was) {
			was = t; if (t) pvr_poly_cxt_txr(&c, PVR_LIST_TR_POLY, PVR_TXRFMT_ARGB4444 | PVR_TXRFMT_NONTWIDDLED, 256, 256, (pvr_ptr_t)font_at, PVR_FILTER_BILINEAR); else pvr_poly_cxt_col(&c, PVR_LIST_TR_POLY);
			c.gen.culling = PVR_CULLING_NONE; c.depth.comparison = PVR_DEPTHCMP_ALWAYS; pvr_poly_compile(&h, &c); pvr_prim(&h, sizeof h);
		}
		for (int j = 0; j < 4; j++) { pvr_vertex_t p = { .flags = j == 3 ? PVR_CMD_VERTEX_EOL : PVR_CMD_VERTEX, .x = x + (j & 1) * w, .y = y + (j >> 1) * k, .z = 1, .u = u + (j & 1) * 12 / 256.f, .v = v + (j >> 1) * 24 / 256.f, .argb = over[i].argb, .oargb = 0 }; pvr_prim(&p, sizeof p); }
	}
	overs = 0;
}
static void end_scene(void) { overlay(); pvr_list_finish(); pvr_scene_finish(); scene = 0; }
void gfx_begin(void) { budget = 60; }
void gfx_end(void) { if (!scene) return; end_scene(); }
void video_again(void) { if (!scene) begin_scene(); open_sq(); plain(0, 0, 320, 240, 0xFF101830); close_sq(); end_scene(); }

/* ---- */
int video_init(void) {
	vid_set_mode(vid_check_cable() == CT_VGA ? DM_320x240_VGA : DM_320x240_NTSC, PM_RGB565);
	pvr_init_params_t p = { { PVR_BINSIZE_0, 0, PVR_BINSIZE_32, 0, PVR_BINSIZE_0 }, 448 * 1024, 0, 0, 1, 2, 0 };
	if (pvr_init(&p)) return -1;
	pvr_set_bg_color(0, 0, 0); pvr_set_pal_format(PVR_PAL_ARGB8888);
	for (int i = 0; i < 4096; i++) { int x = 0, y = 0; for (int b = 0; b < 6; b++) { y |= (i >> (2 * b) & 1) << b; x |= (i >> (2 * b + 1) & 1) << b; } tile_x[i] = x; tile_y[i] = y; }
	for (int i = 0; i < 256; i++) { u32 v = 0; for (int b = 0; b < 8; b++) v |= (u32)(i >> b & 1) << (4 * b); spread[0][i] = v; }
	make_headers(); make_colours(); memset(table_of, 255, sizeof table_of);
	font_at = (u32)pvr_mem_malloc(256 * 256 * 2); if (!font_at) return -1;
	font_make(); draw_init(); return 0;
}
int video_idle(void) { return !scene; }
void video_game_end(void) {
	pvr_wait_ready(); pvr_wait_render_done(); void *v[] = { (void *)letters_at, (void *)more_at, (void *)tiles_got }; for (int i = 0; i < 3; i++) if (v[i]) pvr_mem_free(v[i]);
	free(letter_new); free(letter_empty); free(cd_empty); free(place_of); free(block_in); free(block_used);
	letter_new = NULL; letter_empty = cd_empty = NULL; place_of = block_in = NULL; block_used = NULL; letters_at = more_at = tiles_got = 0; kept = ~0u; kept_new = 0; any_new = 0; clock_hand = 0; memset(more, 0, sizeof more);
}
int video_game(void) {
	letters = neo.fix_size / 32 + 512; letters_at = (u32)pvr_mem_malloc(letters * 32); letter_new = calloc(letters / 32 + 1, 4); letter_empty = calloc(letters / 8 + 1, 1);
	more_at = (u32)pvr_mem_malloc(MORE * 512); if (!letters_at || !letter_new || !letter_empty || !more_at) return -1;
	for (u32 i = 0; i < letters; i++) letter_put(i);
	u32 all = pvr_mem_available() - 4096; if (neo.cd) all = 4 << 20;
	else { all &= ~4095u; u32 need = block_count * TILE_BLOCK * 128; if (all > need) all = need; }
	while (!(tiles_at = (u32)pvr_mem_malloc(all + 128)) && all > 1 << 20) all -= 65536; if (!tiles_at) return -1;
	tiles_got = tiles_at; tiles_at = (tiles_at + 127) & ~127u; places = all / 128; last_sheet = (0x780000 - (int)(tiles_at & 0x7FFFFF)) / 128;
	if (neo.cd) { cd_empty = malloc(4096); memset(cd_empty, 255, 4096); static const u32 none[512] __attribute__((aligned(32))); for (u32 i = 0; i < 4 << 20; i += sizeof none) to_video(tiles_at + i, none, sizeof none); return 0; }
	slots = places / TILE_BLOCK; place_of = malloc(block_count * 2); block_in = malloc(slots * 2); block_used = calloc(slots, 4); if (!place_of || !block_in || !block_used) return -1;
	memset(place_of, 255, block_count * 2); memset(block_in, 255, slots * 2);
	printf("NEO video: room for %lu of %lu tiles\n", (unsigned long)places, (unsigned long)neo.tiles);
	return 0;
}
