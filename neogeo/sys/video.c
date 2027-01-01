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
#include "small.h"
struct Video video_stats;
#define LIST (544 * 1024)
#define NONE 0xFFFF
#define TILE_BLOCK 32                               /* tiles that are loaded together: 4 KB */

/* ---- the way into the tile accelerator */
static int room_left;                               /* bytes in the list of a picture; what is too much is not drawn, the list must not end in other memory */
static u32 *sq; static int scene;                   /* 0 no, 1 begun */
static u32 scene_no = 1; static u32 last_header; static u32 h0, h1, h2;
#define PREF(p) __asm__ __volatile__("pref @%0" : : "r"(p))
/* The picture before is still being drawn while the next one is put together. What it uses stays as it is; only when there is
 * nothing else left that can be replaced its end is waited for. This tells whether something last used then may go */
static int waited;
/* Exact pieces of tiles made smaller take up to nine times the room. A picture with thousands of tiles gets one piece for each: by what the last picture
 * took or would have taken with all pieces, or at once when the list gets full */
static int coarse, need[2];                        /* 0: all pieces, 1: only those of rows, 2: none; bytes that a picture takes with 0 and 1 */
static int may_go(u32 used) {
	if (used == scene_no) return 0;
	if (used + 1 == scene_no && !waited) { u64 t = timer_us_gettime64(); pvr_wait_render_done(); video_stats.us_wait += timer_us_gettime64() - t; waited = 1; }
	return 1;
}
static void begin_scene(void) {
	u64 t = timer_us_gettime64(); pvr_wait_ready(); video_stats.us_wait += timer_us_gettime64() - t; waited = 0;
	pvr_scene_begin(); pvr_list_begin(PVR_LIST_TR_POLY); scene = 1; scene_no++; last_header = 0;
	{ const int all = LIST - 65536, most = all - 32768; coarse = need[0] < most ? 0 : need[1] < most ? 1 : 2; room_left = all; need[0] = need[1] = 0; }
}
static void open_sq(void) { if (!scene) begin_scene(); sq = sq_lock((void *)PVR_TA_INPUT); last_header = 0; }
static void close_sq(void) { sq_unlock(); }
static inline void header(u32 texture) {            /* the last word tells the texture, its format and colours */
	if (texture == last_header) return; room_left -= 32; last_header = texture; video_stats.headers++;
	u32 *p = sq; p[0] = h0; p[1] = h1; p[2] = h2; p[3] = texture; p[4] = 0xFFFFFFFF; p[5] = 0; p[6] = p[7] = 0; PREF(p); sq = p + 8;
}
static inline __attribute__((always_inline)) void quad(float x0, float y0, float x1, float y1, u32 a, u32 b, u32 c) {
	if ((room_left -= 64) < 0) return;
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
/* The columns that are left of a tile made narrower: up to three pieces at even distances. First column on the screen, columns, column at its edge and step, in 1/32 */
static const struct { u8 from, count; s16 at, step; } narrow[16][3] = {
	{ { 0, 1, 256, 32 } },
	{ { 0, 2, 80, 128 } },
	{ { 0, 3, 80, 128 } },
	{ { 0, 1, 64, 32 }, { 1, 3, 80, 128 } },
	{ { 0, 1, 64, 32 }, { 1, 2, 80, 128 }, { 3, 2, 368, 64 } },
	{ { 0, 4, 48, 64 }, { 4, 2, 368, 64 } },
	{ { 0, 7, 48, 64 } },
	{ { 0, 8, -16, 64 } },
	{ { 0, 5, -16, 64 }, { 5, 4, 266, 54 } },
	{ { 0, 2, -16, 64 }, { 2, 4, 74, 54 }, { 6, 4, 266, 54 } },
	{ { 0, 3, 0, 48 }, { 3, 4, 126, 54 }, { 7, 4, 318, 54 } },
	{ { 0, 7, 7, 42 }, { 7, 5, 270, 52 } },
	{ { 0, 5, 7, 42 }, { 5, 8, 208, 40 } },
	{ { 0, 5, 0, 32 }, { 5, 9, 178, 38 } },
	{ { 0, 5, 0, 32 }, { 5, 10, 192, 32 } },
	{ { 0, 16, 0, 32 } } };
static u32 wide_u[16][3][2][2];                     /* from where to where for each piece, also turned */
static u32 half(float f) { union { float f; u32 u; } v = { f }; return v.u >> 16; }
#define UV(u, v) ((u) << 16 | (v))
/* the size is part of the second word of a header; there are three kinds of textures here */
static u32 mode_big, mode_letters, mode_tile, mode_letter, mode_more;
static void make_headers(void) {
	u32 *m[5] = { &mode_big, &mode_letters, &mode_tile, &mode_letter, &mode_more }; static const int s[5] = { 1024, 512, 16, 8, 32 };
	for (int i = 0; i < 5; i++) {
		pvr_sprite_cxt_t c; pvr_sprite_hdr_t h __attribute__((aligned(32))); pvr_sprite_cxt_txr(&c, PVR_LIST_TR_POLY, PVR_TXRFMT_PAL4BPP | PVR_TXRFMT_TWIDDLED, s[i], s[i], (pvr_ptr_t)PVR_RAM_INT_BASE, PVR_FILTER_NONE);
		c.gen.culling = PVR_CULLING_NONE; c.depth.comparison = PVR_DEPTHCMP_ALWAYS; c.depth.write = PVR_DEPTHWRITE_DISABLE; c.gen.alpha = PVR_ALPHA_ENABLE;
		c.txr.env = PVR_TXRENV_REPLACE; c.txr.alpha = PVR_TXRALPHA_ENABLE; c.blend.src = PVR_BLEND_SRCALPHA; c.blend.dst = PVR_BLEND_INVSRCALPHA;
		pvr_sprite_compile(&h, &c); u32 *w = (u32 *)&h; h0 = w[0]; h1 = w[1]; *m[i] = w[2];
	}
	for (int h = 0; h < 16; h++) {
		for (int k = 0; k < 3; k++) { float a = narrow[h][k].at / 512.f, b = a + narrow[h][k].count * narrow[h][k].step / 512.f; wide_u[h][k][0][0] = half(a); wide_u[h][k][0][1] = half(b); wide_u[h][k][1][0] = half(1 - a); wide_u[h][k][1][1] = half(1 - b); }
	}
	for (int i = 0; i <= 64; i++) uv64[i] = half(i / 64.f); for (int i = 0; i <= 16; i++) uv16[i] = half(i / 16.f); for (int i = 0; i <= 8; i++) uv8[i] = half(i / 8.f);
}
static void mode(u32 m) { if (h2 != m) { h2 = m; last_header = 0; } }

/* ---- colours */
static u32 high[256], low[256]; static struct { u16 name, version; u32 used; } table[64]; static u8 table_of[4096];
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
static int letters_now;                             /* as many as the letters took in the last scene are left for them, they come last: 8 to 36 */
static int table_with(int name, int v, const u16 *p) {
	static u32 full, scene_of; static int count; int t = table_of[name]; static u16 wanted[4096]; static int want, spare = 8, fresh, filled, old;      /* fresh: so many of the letters get new colours, old: so many tables the last picture does not need */
	if (scene_of != scene_no) { scene_of = scene_no; count = 0; spare = want < 8 ? 8 : want > 36 ? 36 : want; want = 0; fresh = filled; filled = old = 0; for (int i = 0; i < 64; i++) old += table[i].used + 1 < scene_no; }
	if (letters_now && wanted[name] != (u16)scene_no) { wanted[name] = scene_no; want++; }
	const int more = letters_now || count < 64 - spare;
	if (t < 64 && table[t].name == name) {
		if (table[t].version == v) { if (table[t].used != scene_no) { if (!more) return -1; count++; table[t].used = scene_no; } return t; }
		if (more && table[t].used + 1 < scene_no && (letters_now || old > fresh)) goto fill;      /* an old one */
	}
	if (full == scene_no || !more || (!letters_now && old <= fresh)) return -1;     /* without one left the letters would have to wait for the last picture */
	{ u32 oldest = scene_no; t = -1; static int from; for (int i = 0; i < 64; i++) { int k = (from + i) & 63; if (table[k].used < oldest) { oldest = table[k].used; t = k; } } from++; }
	if (t < 0) full = scene_no;
	else if (table[t].used + 1 == scene_no && !waited && !letters_now) return -1;     /* the last picture may still need it: with_these() is faster than to wait */
	if (t < 0 || !may_go(table[t].used)) { overflow = 1; return -1; }
fill:
	old -= table[t].used + 1 < scene_no; filled += letters_now;
	table[t].name = name; table[t].version = v; table[t].used = scene_no; table_of[name] = t; count++;
	volatile u32 *to = (volatile u32 *)(0xA05F9000 + t * 64);
	to[0] = 0; for (int i = 1; i < 16; i++) to[i] = colour(p[i]);
	return t;
}
static int table_for(int n) { return table_with(n | neo.palbank << 8 | (neo.shadow ? 512 : 0), pal_version[neo.palbank][n], neo.pal[neo.palbank] + n * 16); }

/* ---- changes in the middle of a picture. What was there before is kept with the line it ends at, for a column of sprites or a table of colours,
 * and all is drawn at the end. So a program can change something in every line, the rest of the picture is not drawn again for it */
#define SEGMENTS 1024
#define COLOURS 768
typedef struct { s16 next, from, to; u16 y, x; u16 members, count; } Segment; static Segment segment[SEGMENTS]; static int segments;
static u16 member[8192]; static int members; static s16 seg_first[384], seg_last[384], seg_from[384]; static u32 seg_time[384], seg_now = 1;
static struct { s16 next, until; u32 name; u16 c[16]; } kept_colours[COLOURS]; static int kept_count; static s16 col_first[256], col_last[256]; static u32 col_time[256], col_now = 1;
int gfx_keep_sprite(int i, int line) {
	if (neo.skip) return 1; const u16 *scb3 = neo.vram + 0x8200;
	while (i > 0 && scb3[i] & 0x40) i--; if (i < 1 || i > 381) return 1;
	int now = seg_time[i] == seg_now, from = now ? seg_from[i] : neo.sprites_y; if (line <= from) return 1;
	if (scb3[i] & 63) {
		int n = 1; while (i + n < 382 && scb3[i + n] & 0x40) n++;
		if (segments == SEGMENTS || members + n > (int)(sizeof member / 2)) return 0;
		Segment *s = segment + segments; s->next = -1; s->from = from; s->to = line; s->y = scb3[i]; s->x = neo.vram[0x8400 + i]; s->members = members; s->count = n;
		memcpy(member + members, neo.vram + 0x8000 + i, n * 2); members += n;
		if (now && seg_first[i] >= 0) segment[seg_last[i]].next = segments; else seg_first[i] = segments; seg_last[i] = segments++;
	} else if (!now) seg_first[i] = -1;
	seg_time[i] = seg_now; seg_from[i] = line; return 1;
}
int gfx_keep_colours(int n, int line) {
	if (neo.skip) return 1; int now = col_time[n] == col_now; if (now && kept_colours[col_last[n]].until >= line) return 1;
	if (kept_count == COLOURS) return 0;
	int k = kept_count++; kept_colours[k].next = -1; kept_colours[k].until = line; kept_colours[k].name = 0; memcpy(kept_colours[k].c, neo.pal[neo.palbank] + n * 16, 32);
	if (now) kept_colours[col_last[n]].next = k; else col_first[n] = k; col_last[n] = k; col_time[n] = col_now; return 1;
}
/* the first of the kept colours that is good for a line, or -1 for those of now */
static inline int colours_at(int n, int line) {
	if (col_time[n] != col_now) return -1;
	static struct { u32 time; s16 n, line, count, k; } found[256];      /* the tiles beside it ask for the same line */
	const int f = (n * 37 ^ line) & 255; if (found[f].time == col_now && found[f].n == n && found[f].line == line && found[f].count == kept_count) return found[f].k;
	int k = col_first[n]; while (k >= 0 && kept_colours[k].until <= line) k = kept_colours[k].next;
	found[f].time = col_now; found[f].n = n; found[f].line = line; found[f].count = kept_count; found[f].k = k; return k;
}
static u32 name_of(int k) {                         /* of the colours themselves: the next picture often has the same */
	if (!kept_colours[k].name) { u32 h = neo.shadow ? 77 : 7; for (int i = 1; i < 16; i++) h = (h ^ kept_colours[k].c[i]) * 0x01000193 + (h >> 15); kept_colours[k].name = h | 1; }
	return kept_colours[k].name;
}
static int table_kept(int k) { u32 h = name_of(k); return table_with(1024 + h % 3072, h >> 16, kept_colours[k].c); }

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
/* While the way into the tile accelerator is open the same store queues reach the textures: both lie in the same 64 MB */
static inline u32 *texture_sq(u32 at) { return (u32 *)(0xE1000000 | (at & 0x7FFFFF)); }
static void into_texture(u32 at, const u32 *from, int blocks) {      /* of 32 bytes */
	for (u32 *q = texture_sq(at); blocks--; from += 8, q += 8) { q[0] = from[0]; q[1] = from[1]; q[2] = from[2]; q[3] = from[3]; q[4] = from[4]; q[5] = from[5]; q[6] = from[6]; q[7] = from[7]; PREF(q); }
}
static void to_video(u32 at, const void *from, u32 n) { sq_cpy((void *)(0x10000000 | PVR_TA_TEX_MEM | (at & 0x7FFFFF)), from, n); }
/* one tile is kept here while a program writes it bit by bit */
static u32 kept = ~0u; static int kept_new; static u8 kept_tile[128] __attribute__((aligned(32)));
static u16 one[64] __attribute__((aligned(32)));
static int nothing(const void *p, int words) { const u32 *q = p; u32 v = 0; while (words--) v |= *q++; return !v; }
/* textures with 16 bits, for more than 64 tables of colours */
#define MORE 4096
static u32 more_count;
static u32 more_at; static struct { u32 key; u32 used; u16 version; u8 ring, in; } more[MORE]; static u16 ring[256], after_it[MORE], before_it[MORE];      /* rings of the textures of a tile */ static u32 has_more[2048];     /* tiles there are such textures of */
static void other_tile(u32 n) {                     /* they are of no use when the tile changes */
	has_more[n >> 5 & 2047] &= ~(1u << (n & 31)); for (int i = 0; i < MORE; i++) if ((more[i].key & 0xFFFF) == n) more[i].key = 0xFFFFFFFF;
}
#define OTHER_TILE(n) do { if (has_more[(n) >> 5 & 2047] >> ((n) & 31) & 1) other_tile(n); } while (0)
static void put_tile(u32 n, const u8 *p) {
	OTHER_TILE(n);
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
	const void *from = p; if (at & 1) { if (block_small ? small_unpack(p, p + size, (u32 *)room) : unpack_block(p, p + size, room)) memset(room, 0, sizeof room); from = room; if (block_small) budget--; }
	else if ((u32)p & 7) { memcpy(room, p, sizeof room); from = room; }
	/* the place that has not been used for the longest time, looked for in small parts */
	u32 best = clock_hand % slots, old = ~0u; for (int i = 0; i < 24; i++) { u32 k = (clock_hand + i) % slots; if (block_used[k] < old) { old = block_used[k]; best = k; } } clock_hand = (clock_hand + 24) % slots;
	if (old == scene_no) { for (u32 k = 0; k < slots; k++) if (block_used[k] < old) { old = block_used[k]; best = k; } if (old == scene_no) { video_stats.missing++; return NONE; } }
	if (!may_go(old)) { video_stats.missing++; return NONE; }
	if (block_in[best] != NONE) place_of[block_in[best]] = NONE;
	block_in[best] = b; place_of[b] = best; block_used[best] = scene_no;
	into_texture(tiles_at + best * sizeof room, from, sizeof room / 32);
	if (has_more[best & 2047]) for (int i = 0; i < TILE_BLOCK; i++) OTHER_TILE(best * TILE_BLOCK + i);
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
/* A tile with its own colours is a compressed texture of 32 x 32: one byte for each of its points, which names one of 16 blocks of 2 x 2 equal
 * points. Other colours for the same tile are 128 bytes. The bytes begin 2048 behind the blocks, so places of 384 bytes fit into each other */
static u16 color_15(u32 v) {
	if (neo.shadow) { u32 x = colour(v); return 0x8000 | (x >> 9 & 0x7C00) | (x >> 6 & 0x3E0) | (x >> 3 & 31); }
	return 0x8000 | (v << 3 & 0x7800) | (v >> 4 & 0x400) | (v << 2 & 0x3C0) | (v >> 8 & 0x20) | (v << 1 & 0x1E) | (v >> 12 & 1);
}
static void into_ring(u32 k, int where) {
	if (more[k].in) { const int r = more[k].ring; if (after_it[k] == k) ring[r] = NONE; else { after_it[before_it[k]] = after_it[k]; before_it[after_it[k]] = before_it[k]; if (ring[r] == k) ring[r] = after_it[k]; } }
	const int r = (where ^ where >> 8) & 255; more[k].in = 1; more[k].ring = r;
	if (ring[r] == NONE) ring[r] = after_it[k] = before_it[k] = k; else { const u32 a = ring[r], b = before_it[a]; before_it[k] = b; after_it[k] = a; after_it[b] = before_it[a] = k; }      /* as the last one */
}
static u32 with_these(int where, int n, u32 key, u16 version, const u16 *from) {         /* the word for the header, or 0 */
	static u32 t[64] __attribute__((aligned(32))); static struct { u16 last, before; } hint[2048]; static u16 order[2][2048]; static u32 scene_of, nth; u32 same = NONE;
	/* the same place in the order of a picture is often the same tile with the same colours */
	if (scene_of != scene_no) { scene_of = scene_no; nth = 0; }
	const u32 k = nth < 2047 ? nth++ : nth; u32 best = order[~scene_no & 1][k]; if (best < more_count && more[best].key == key && more[best].version == version && more[best].used) goto known;
	/* a tile with the same number of colours: the texture it had in the last picture, or the one before it gets other colours */
	__typeof__(hint[0]) *const was = hint + ((u32)(where ^ n << 16) * 0x9E3779B1 >> 21); best = was->last; int old = best < more_count && more[best].key == key;      /* old: there is one with the colours before, so none with these */
	if (best < more_count && more[best].key == key && more[best].version == version && more[best].used) goto have;
	best = was->before; old |= best < more_count && more[best].key == key;
	if (best < more_count && !((more[best].key ^ key) & 0xFFFF) && more[best].used && more[best].used + 1 < scene_no) { if (more[best].key == key && more[best].version == version) goto have; same = best; }
	else {
		u32 h = (key ^ key >> 15) * 0x9E3779B1; h = h >> 16 & (more_count - 1); best = h;     /* their number is a power of 2 */
		for (u32 i = 0, k = h; i < 16 && !old; i++, k = (k + 1) & (more_count - 1)) {
			if (more[k].key == key && more[k].version == version && more[k].used) { best = k; goto have; }
			if (more[k].used < more[best].used) best = k; if (!((more[k].key ^ key) & 0xFFFF) && more[k].used + 1 < scene_no) same = k;
		}
		if (same == NONE) {
			u16 *const r = ring + ((where ^ where >> 8) & 255);
			for (int i = 0; i < 4 && *r != NONE; i++) { const u32 c = *r; *r = after_it[c]; if (!((more[c].key ^ key) & 0xFFFF) && more[c].used + 1 < scene_no) { same = c; break; } }
		}
		if (same != NONE) best = same;
		else if (more[best].used + 1 >= scene_no) {     /* the last picture still needs all of these: any other one it does not need */
			static u32 hand, full;
			if (full != scene_no) for (int late = waited; ; late = 1) {
				u32 i = 0; for (; i < more_count; i++) { hand = (hand + 1) & (more_count - 1); if (more[hand].used + !late < scene_no) break; }
				if (i < more_count) { best = hand; break; }
				if (late) { full = scene_no; break; } may_go(scene_no - 1);      /* there is none: now its end has to be waited for */
			}
			if (full == scene_no || more[best].used == scene_no) { video_stats.dropped++; return 0; }
		}
	}
	const u32 at = more_at + best * 384; u32 *q = texture_sq(at);
	for (int i = 0; i < 16; q += 8) {
		for (int k = 0; k < 8; k += 4, i += 2) {        /* two colours at once */
			u32 v = from[i] | (u32)from[i + 1] << 16;
			if (neo.shadow) v = color_15(v & 0xFFFF) | (u32)color_15(v >> 16) << 16;
			else v = 0x80008000 | (v << 3 & 0x78007800) | (v >> 4 & 0x04000400) | (v << 2 & 0x03C003C0) | (v >> 8 & 0x00200020) | (v << 1 & 0x001E001E) | (v >> 12 & 0x00010001);
			const u32 a = i ? (v & 0xFFFF) | v << 16 : 0, b = (v & 0xFFFF0000) | v >> 16; q[k] = q[k + 1] = a; q[k + 2] = q[k + 3] = b;
		}
		PREF(q);
	}
	if (same == NONE) {
		const volatile u32 *v = (const volatile u32 *)(0xA4000000 + ((tiles_at + where * 128) & 0x7FFFFF)); for (int i = 0; i < 32; i++) { u32 x = v[i]; t[2 * i] = wide(x); t[2 * i + 1] = wide(x >> 16); }
		into_texture(at + 2048, t, 8); into_ring(best, where);
	}
	more[best].key = key; more[best].version = version; has_more[where >> 5 & 2047] |= 1u << (where & 31); video_stats.more_colours++;
have:
	if (was->last != best) { was->before = was->last; was->last = best; }
known:
	more[best].used = scene_no; order[scene_no & 1][k] = best;
	return PVR_TXRFMT_ARGB1555 | PVR_TXRFMT_TWIDDLED | PVR_TXRFMT_VQ_ENABLE | ((more_at + best * 384) & 0x7FFFFF) >> 3;
}
static u32 with_colours(int where, int n) { return with_these(where, n, where | (u32)n << 16 | (neo.palbank ? 1u << 24 : 0) | (neo.shadow ? 1u << 25 : 0), pal_version[neo.palbank][n], neo.pal[neo.palbank] + n * 16); }
static u32 with_kept(int where, int n, int k) { u32 h = name_of(k); return with_these(where, n | kept_colours[k].until << 8, where | h << 16 | 1u << 31, h >> 16, kept_colours[k].c); }

/* ---- sprites */
static u32 font_at; static struct { s16 x, y, w, h; u32 argb; int glyph; } over[700]; static int overs;
typedef struct { s16 y0, y1; u8 tile, clipped, v0, v1, n, in, turned; } Part;      /* lines on the screen, tile in the column, rows of it; how many are left of the 16, the first line, upside down */
static Part part[264]; static int parts;
/* A tile made smaller has certain rows left, the same ones for every tile with so many. The PowerVR takes rows at even distances: up to three
 * pieces for a tile give exactly the rows of the console. Demos draw into just these rows. First line, lines, row at its edge and step, in 1/32 */
static const struct { u8 from, count; s16 row, step; } piece[17][3] = { { { 0 } },
	{ { 0, 1, 256, 32 } },
	{ { 0, 2, -112, 256 } },
	{ { 0, 1, 0, 32 }, { 1, 2, 208, 128 } },
	{ { 0, 4, -48, 128 } },
	{ { 0, 2, -48, 128 }, { 2, 3, 240, 64 } },
	{ { 0, 3, -16, 64 }, { 3, 3, 240, 64 } },
	{ { 0, 3, -16, 64 }, { 3, 4, 240, 64 } },
	{ { 0, 8, -16, 64 } },
	{ { 0, 5, -16, 64 }, { 5, 4, 266, 54 } },
	{ { 0, 2, 0, 32 }, { 2, 4, 48, 64 }, { 6, 4, 266, 54 } },
	{ { 0, 4, -14, 42 }, { 4, 7, 199, 42 } },
	{ { 0, 12, -12, 42 } },
	{ { 0, 6, -14, 42 }, { 6, 7, 256, 32 } },
	{ { 0, 7, 0, 32 }, { 7, 7, 256, 32 } },
	{ { 0, 7, 0, 32 }, { 7, 8, 256, 32 } },
	{ { 0, 16, 0, 32 } } };
static int piece_of(const Part *p, int i, int *from, int *to, int *v0, int *v1) {     /* lines within the part, rows in 1/32; 0: nothing */
	const int n = p->n, f = piece[n][i].from, c = piece[n][i].count, r = piece[n][i].row, k = piece[n][i].step; if (!c) return 0;
	int s = p->turned ? n - f - c : f, e = s + c, len = p->y1 - p->y0; if (s < p->in) s = p->in; if (e > p->in + len) e = p->in + len; if (s >= e) return 0;
	if (p->turned) { *v0 = 512 - (r + (n - s - f) * k); *v1 = 512 - (r + (n - e - f) * k); } else { *v0 = r + (s - f) * k; *v1 = r + (e - f) * k; }
	*from = s - p->in; *to = e - p->in; return 1;
}
/* The parts of a column of tiles between two lines. 256 lines of it count from the top and 256 from the bottom, both made smaller by the
 * table; behind the end of the table its last line comes again and again, or all of it for columns of more than 32 tiles */
static void make_parts(int y, int size, int v, int top, int bottom) {
	const u8 *first = zoom_first[v], *rows = zoom_rows[v]; const int up = 512 - y, high = size > 32 ? 512 : size * 16;
	parts = 0;
	for (int l = top; l < bottom; ) {
		int d = (l - up) & 511; if (d >= high) { l += 512 - d; continue; }
		int side = d >> 8, p = side ? 511 - d : d, end = side ? 512 : 256, turned = side; if (end > high) end = high; end += l - d; if (end > bottom) end = bottom;
		Part *q = part + parts++;
		if (p > v) {
			if (size <= 32) { int n = side ? p - v : 512; q->tile = 15 + side; q->v0 = side ? 0 : 15; q->v1 = q->v0 + 1; q->clipped = 1; q->n = 16; q->y0 = l; l = l + n < end ? l + n : end; q->y1 = l; continue; }
			p %= 2 * v + 2; if (p > v) { p = 2 * v + 1 - p; turned ^= 1; }
		}
		int t = rows[p] >> 4, a = first[t], n = (t == 15 ? v + 1 : first[t + 1]) - a, in = turned ? a + n - 1 - p : p - a, to = l - in + n < end ? l - in + n : end;
		q->tile = turned ? 31 - t : t; q->y0 = l; q->y1 = to; q->v0 = 0; q->v1 = 16; q->clipped = in || to - l < n; q->n = n; q->in = in; q->turned = turned;
		if (q->clipped) {
			int out = in + to - l; if (n == 16) { q->v0 = in; q->v1 = out; } else { q->v0 = (in * 16 + n / 2) / n; q->v1 = (out * 16 + n / 2) / n; if (q->v1 <= q->v0) q->v1 = q->v0 + 1; if (q->v1 > 16) q->v0 = 15, q->v1 = 16; }
		}
		l = to;
	}
}
#define SY(y) ((float)((y) - TOP + 8))
static u32 base; static int pal, tab;
static const u8 many_v[17] = { 1, 1, 1, 2, 1, 2, 2, 2, 1, 2, 3, 2, 1, 2, 2, 2, 1 }, many_h[16] = { 1, 1, 1, 2, 3, 2, 1, 1, 2, 3, 3, 2, 2, 2, 2, 1 };     /* how many pieces */
static inline void wide_quad(float x, int h, int turned, float y0, float y1, u32 v0, u32 v1) {
	if (coarse && narrow[h][1].count) { quad(x, y0, x + h + 1, y1, UV(uv16[turned ? 16 : 0], v0), UV(uv16[turned ? 0 : 16], v0), UV(uv16[turned ? 0 : 16], v1)); return; }
	for (int k = 0; k < 3 && narrow[h][k].count; k++) { const u32 *u = wide_u[h][k][turned]; float a = x + narrow[h][k].from; quad(a, y0, a + narrow[h][k].count, y1, UV(u[0], v0), UV(u[1], v0), UV(u[1], v1)); }
}
/* a part of a tile whose colours change within it */
static void in_pieces(const Part *p, int k, int w, int n, u32 a, float x, int wd) {
	const int lines = p->y1 - p->y0, rows = p->v1 - p->v0;
	for (int y = p->y0; y < p->y1; ) {
		int to = p->y1, t; if (k >= 0 && kept_colours[k].until < to) to = kept_colours[k].until;
		t = k >= 0 ? table_kept(k) : table_for(n); u32 h = t >= 0 ? PVR_TXRFMT_PAL4BPP | PVR_TXRFMT_TWIDDLED | t << 21 | (base + w * 16) : k >= 0 ? with_kept(w, n, k) : with_colours(w, n); mode(t < 0 ? mode_more : mode_tile);
		int r0 = p->v0 + (y - p->y0) * rows / lines, r1 = p->v0 + ((to - p->y0) * rows + lines - 1) / lines;
		if (h) { header(h); u32 v0 = uv16[a & 2 ? 16 - r0 : r0], v1 = uv16[a & 2 ? 16 - r1 : r1]; wide_quad(x, wd, a & 1, SY(y), SY(to), v0, v1); }
		y = to; if (k >= 0) k = kept_colours[k].next;
	}
}
/* a sprite with those that are fixed to it: they have its height and place, each its own width */
static void column(int i, const u16 *scb2, int count, u32 c, u32 at, int top, int bottom) {
	int x = at >> 7; make_parts(c >> 7, c & 63, *scb2 & 255, top, bottom); if (!parts) return;
	for (int h; count--; i++, x = (x + h + 1) & 511) {
		h = *scb2++ >> 8 & 15; if (x >= 320 && x + h < 512) continue;
		const float x0 = x >= 320 ? x - 512 : x, x1 = x0 + h + 1; const u16 *map = neo.vram + i * 64;
		for (const Part *p = part, *end = part + parts; p < end; p++) {
			u32 m = map[p->tile * 2], a = map[p->tile * 2 + 1], t = m | (a & 0xF0) << 12;
			if (a & 12 && !neo.aa_off) t = a & 8 ? (t & ~7) | neo.aa : (t & ~3) | (neo.aa & 3);
			int w = place(t); if (w < 0) continue;
			int n = a >> 8; video_stats.tiles++;
			int k = colours_at(n, p->y0); if (k >= 0) { mode(mode_tile); in_pieces(p, k, w, n, a, x0, h); mode(mode_big); pal = -1; continue; }
			if (n != pal) { pal = n; tab = table_for(n); }
			if (tab >= 0 && !p->clipped && p->n == 16 && h == 15) {
				int sheet = w & ~4095; if (sheet > last_sheet) sheet = last_sheet;       /* 1024 x 1024 points must end inside the memory */
				header(PVR_TXRFMT_PAL4BPP | PVR_TXRFMT_TWIDDLED | tab << 21 | (base + sheet * 16)); w -= sheet;
				extern u8 tile_x[], tile_y[]; u32 u = tile_x[w & 4095], s = tile_y[w & 4095];
				u32 u0 = uv64[u + (a & 1)], u1 = uv64[u + (~a & 1)], v0 = uv64[s + (a >> 1 & 1)], v1 = uv64[s + (~a >> 1 & 1)];
				quad(x0, SY(p->y0), x1, SY(p->y1), UV(u0, v0), UV(u1, v0), UV(u1, v1)); need[0] += 64; need[1] += 64;
				continue;
			}
			u32 head = tab >= 0 ? PVR_TXRFMT_PAL4BPP | PVR_TXRFMT_TWIDDLED | tab << 21 | (base + w * 16) : with_colours(w, n);
			if (!head) continue;
			mode(tab < 0 ? mode_more : mode_tile); header(head);
			if (room_left < 65536) coarse = 2;
			{ const int v = many_v[p->n] * 64; need[0] += v * many_h[h] + 32; need[1] += v + 32; }
			if (p->n < 16 && !(coarse > 1 && many_v[p->n] > 1)) {
				for (int i = 0, s, e, r0, r1; i < 3; i++) if (piece_of(p, i, &s, &e, &r0, &r1)) {
					if (a & 2) r0 = 512 - r0, r1 = 512 - r1; u32 v0 = half(r0 * (1 / 512.f)), v1 = half(r1 * (1 / 512.f));
					wide_quad(x0, h, a & 1, SY(p->y0 + s), SY(p->y0 + e), v0, v1);
				}
				mode(mode_big); continue;
			}
			u32 v0 = uv16[a & 2 ? 16 - p->v0 : p->v0], v1 = uv16[a & 2 ? 16 - p->v1 : p->v1];
			wide_quad(x0, h, a & 1, SY(p->y0), SY(p->y1), v0, v1); mode(mode_big);
		}
	}
}
/* A cartridge that does not fit into the memory: before a picture is begun the graphics of everything that is new in it are fetched. If much of them has
 * to come from the disc or is too much for one picture, the last picture stays for up to half a second and the game goes on, instead of a picture with holes */
#define HOLES 4
#define HOLD 32
static int hold = 4 * HOLD, looked, holding;      /* hold: four for each picture that may still be left out, every one that is shown gives back one */
static int not_yet(void) {
	const u16 *scb3 = neo.vram + 0x8200, *scb4 = neo.vram + 0x8400; int holes = 0; sq = sq_lock((void *)PVR_TA_INPUT); budget = 90; const u32 missing = video_stats.missing;
	for (int i = 1, n; i < 382; i += n) {
		u32 c = scb3[i]; n = 1; while (i + n < 382 && scb3[i + n] & 0x40) n++;
		if (c & 0x40 || !(c & 63)) continue; const int rows = (c & 63) > 32 ? 32 : c & 63, x = scb4[i] >> 7;
		const int all = gfx_touched[i]; gfx_touched[i] = 0;      /* the first one stands for its height, which all of them have */
		for (int k = i; k < i + n; k++) {
			if (!gfx_touched[k] && !all) continue; const u16 *map = neo.vram + k * 64; int mine = 0;
			for (int r = 0; r < rows; r++, map += 2) { u32 t = (map[0] | (map[1] & 0xF0) << 12) & (neo.tiles - 1), b = t / TILE_BLOCK; if (b < block_count && place_of[b] == NONE && !(tile_empty[t >> 3] >> (t & 7) & 1) && load_block(b) == NONE) mine++; }
			gfx_touched[k] = mine != 0;
			if (x < 320 || x > 512 - 16 * n) holes += mine;
		}
	}
	sq_unlock(); video_stats.missing = missing; return holes;
}
void gfx_sprites(int top, int bottom) {
	if (!neo.cd && !looked) {
		looked = 1; int holes = not_yet();
		holding = holes > HOLES && hold >= 4; if (holding) { hold -= 4; video_stats.held++; neo.skip = 1; overs = 0; return; }
		if (hold < 4 * HOLD) hold++;
	}
	u64 begun = timer_us_gettime64(); open_sq(); const int now = seg_now++, any = segments; segments = members = 0;
	if (neo.dark) { plain(0, SY(top), 320, SY(bottom), 0xFF000000); close_sq(); return; }
	for (int y = top, k = colours_at(255, top); y < bottom; ) {     /* the ground, the last of all colours */
		int to = bottom; u16 c = k >= 0 ? kept_colours[k].c[15] : neo.pal[neo.palbank][4095];
		for (; k >= 0; k = kept_colours[k].next) { if (kept_colours[k].c[15] != c) { break; } to = kept_colours[k].until; }
		if (k < 0 && neo.pal[neo.palbank][4095] == c) to = bottom; if (to > bottom) to = bottom;
		plain(0, SY(y), 320, SY(to), colour(c)); y = to;
	}
	if (neo.no_sprites) { close_sq(); return; }
	if (neo.cd) keep_done();
	const u16 *scb2 = neo.vram + 0x8000, *scb3 = neo.vram + 0x8200, *scb4 = neo.vram + 0x8400;
	base = (tiles_at & 0x7FFFFF) >> 3; pal = -1; mode(mode_big);
	for (int i = 1, n; i < 382; i += n) {
		u32 c = scb3[i]; n = 1; if (c & 0x40) continue;
		while (i + n < 382 && scb3[i + n] & 0x40) n++;
		int from = top;
		if (any && seg_time[i] == (u32)now) {
			from = seg_from[i];
			for (int k = seg_first[i]; k >= 0; k = segment[k].next) { const Segment *s = segment + k; column(i, member + s->members, s->count, s->y, s->x, s->from, s->to < bottom ? s->to : bottom); }
		}
		if (c & 63 && from < bottom) column(i, scb2 + i, n, c, scb4[i], from, bottom);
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
	letters_now = 1; open_sq(); if (any_new) { close_sq(); new_letters(); open_sq(); }
	int pal = -1, tab = -1; const u32 base = (letters_at & 0x7FFFFF) >> 3, count = neo.fix_size / 32 - 1; mode(mode_letters);
	for (int row = top >> 3; row <= (bottom - 1) >> 3; row++) {
		const u16 *map = neo.vram + 0x7000 + row; int y0 = row * 8, y1 = y0 + 8, whole = y0 >= top && y1 <= bottom; const int a = whole ? 0 : y0 < top ? top - y0 : 0, b = whole ? 8 : y1 > bottom ? bottom - y0 : 8;
		for (int x = 0; x < 40; x++, map += 32) {
			u32 e = *map, n = e & 4095;
			if (neo.use_board) n &= 511; else { if (neo.fix_kind) n |= fix_bank(x, row) << 12; n = (n & count) + 512; }
			if (letter_empty[n >> 3] >> (n & 7) & 1) continue;
			int k = colours_at(e >> 12, y0 + a);
			if (k >= 0) {
				mode(mode_letter); video_stats.letters++;
				for (int y = y0 + a; y < y0 + b; ) {
					int to = y0 + b, t = k >= 0 ? table_kept(k) : table_for(e >> 12); if (k >= 0 && kept_colours[k].until < to) to = kept_colours[k].until;
					if (t >= 0) { header(PVR_TXRFMT_PAL4BPP | PVR_TXRFMT_TWIDDLED | t << 21 | (base + n * 4)); quad(x * 8, SY(y), x * 8 + 8, SY(to), UV(uv8[0], uv8[y - y0]), UV(uv8[8], uv8[y - y0]), UV(uv8[8], uv8[to - y0])); }
					y = to; if (k >= 0) k = kept_colours[k].next;
				}
				mode(mode_letters); pal = -1; continue;
			}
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
	close_sq(); letters_now = 0;
}

/* ---- texts over it and the end of a picture */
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
void gfx_begin(void) { looked = 0; budget = 60; col_now++; kept_count = 0; seg_now++; segments = members = 0; }
int video_holds(void) { return holding; }
void gfx_end(void) { if (!scene) return; end_scene(); }
void video_again(void) { if (!scene) begin_scene(); open_sq(); plain(0, 0, 320, 240, 0xFF101830); close_sq(); end_scene(); }

/* ---- */
int video_init(void) {
	vid_set_mode(vid_check_cable() == CT_VGA ? DM_320x240_VGA : DM_320x240_NTSC, PM_RGB565);
	pvr_init_params_t p = { { PVR_BINSIZE_0, 0, PVR_BINSIZE_32, 0, PVR_BINSIZE_0 }, LIST, 0, 0, 1, 12, 0 };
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
	letter_new = NULL; letter_empty = cd_empty = NULL; place_of = block_in = NULL; block_used = NULL; letters_at = more_at = tiles_got = 0; kept = ~0u; kept_new = 0; any_new = 0; clock_hand = 0; holding = 0; hold = 4 * HOLD; memset(more, 0, sizeof more); memset(has_more, 0, sizeof has_more);
}
int video_game(void) {
	letters = neo.fix_size / 32 + 512; letters_at = (u32)pvr_mem_malloc(letters * 32); letter_new = calloc(letters / 32 + 1, 4); letter_empty = calloc(letters / 8 + 1, 1);
	more_count = neo.cd ? pvr_mem_available() > (4 << 20) + MORE * 384 + 65536 ? MORE : MORE / 2 : block_count * TILE_BLOCK * 128 < 3 << 20 ? MORE : MORE / 4; more_at = (u32)pvr_mem_malloc(more_count * 384 + 2048); memset(ring, 255, sizeof ring); for (int i = 0; i < MORE; i++) { more[i].key = 0xFFFFFFFF; more[i].in = 0; } if (!letters_at || !letter_new || !letter_empty || !more_at) return -1;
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
