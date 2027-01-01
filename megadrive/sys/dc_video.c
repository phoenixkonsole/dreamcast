/* The picture on the Dreamcast. It goes to the PowerVR as 8 bits for each point with the colours in the palette of the
 * chip: 1024 places are 16 sets of 64 colours, or 4 with shadows. A picture with more changes of colour than that goes there
 * in 16 bits. (c) 2026 Pascal Papara, GPL v2 or later */
#include <kos.h>
#include <dc/biosfont.h>
#include <dc/sq.h>
#include <string.h>
#include "dc.h"
#include "mars.h"
struct Video video_stats; int video_smooth, video_full, video_scan;
static pvr_ptr_t tex8[2], tex16[2], letters; static int turn; static u16 part[256];
static struct { s16 x, y, w, h; u32 colour; int glyph; } over[1000]; static int overs;

int video_init(void) {
	pvr_init_params_t p = { { PVR_BINSIZE_16, PVR_BINSIZE_0, PVR_BINSIZE_16, PVR_BINSIZE_0, PVR_BINSIZE_0 }, 192 * 1024, 0, 0, 0, 2 };
	if (pvr_init(&p) < 0) return -1;
	pvr_set_pal_format(PVR_PAL_ARGB8888);
	for (int i = 0; i < 256; i++) for (int b = 0; b < 8; b++) part[i] |= (i >> b & 1) << (b * 2);
	for (int i = 0; i < 2; i++) if (!(tex8[i] = pvr_mem_malloc(512 * 256)) || !(tex16[i] = pvr_mem_malloc(512 * 256 * 2))) return -1;
	/* the letters of the console */
	u16 *t = calloc(256 * 256, 2), one[24 * 16]; if (!t) return -1;
	for (int c = 32; c < 256; c++) {
		memset(one, 0, sizeof one); bfont_draw_ex(one, 12, 0xFFFF, 0, 16, false, c, false, false);
		int k = c - 32, x = k % 21 * 12, y = k / 21 * 24; if (y + 24 > 256) break;
		for (int j = 0; j < 24; j++) for (int i = 0; i < 12; i++) t[(y + j) * 256 + x + i] = one[j * 12 + i];
	}
	letters = pvr_mem_malloc(256 * 256 * 2); pvr_txr_load_ex(t, letters, 256, 256, PVR_TXRLOAD_16BPP); free(t);
	return 0;
}
int video_width(const char *t) { return strlen(t) * 12; }
void video_text(int x, int y, u32 colour, const char *t) {
	for (; *t && overs < 1000; t++, x += 12) if (*t != ' ') { int k = (u8)*t - 32; over[overs].x = x; over[overs].y = y; over[overs].w = 12; over[overs].h = 24; over[overs].colour = colour; over[overs++].glyph = k < 210 ? k : 0; }
}
void video_box(int x, int y, int w, int h, u32 colour) { if (overs < 1000) { over[overs].x = x; over[overs].y = y; over[overs].w = w; over[overs].h = h; over[overs].colour = colour; over[overs++].glyph = -1; } }
static void quad(float x0, float y0, float x1, float y1, float z, float u0, float v0, float u1, float v1, u32 colour) {
	pvr_vertex_t v; v.flags = PVR_CMD_VERTEX; v.z = z; v.argb = colour; v.oargb = 0;
	v.x = x0; v.y = y0; v.u = u0; v.v = v0; pvr_prim(&v, sizeof v); v.x = x1; v.u = u1; pvr_prim(&v, sizeof v);
	v.x = x0; v.y = y1; v.u = u0; v.v = v1; pvr_prim(&v, sizeof v); v.flags = PVR_CMD_VERTEX_EOL; v.x = x1; v.u = u1; pvr_prim(&v, sizeof v);
}
#define SPREAD(v) (((v) | (v) << 8) & m)
/* ---- the picture of the 32X: 8 bits with colours of its own, the last 256 in the palette, or 15 bits. It is taken when the beam is
 * at the bottom, before the program changes the frame buffer. In the alpha of a colour is whether it lies in front of the Mega Drive:
 * so the same texture is drawn once behind it, opaque, and once more in front of it with what is not in front left out */
static pvr_ptr_t mars8[2], mars16[2]; static int mars_turn, mars_front, mars_back, mars_lines, mars_kind; static u8 mars_mode[240]; static u16 mars_colour[256];
u32 video_waited;                                 /* microseconds for the screen since somebody set it to 0: no work, so no reason to leave a picture out */
static void wait_ready(void) { u64 t = timer_us_gettime64(); pvr_wait_ready(); video_waited += timer_us_gettime64() - t; }
static void __attribute__((optimize("O3"))) mars_upload8(const MarsPicture *p, pvr_ptr_t to) {
	static u16 room[8][164] __attribute__((aligned(32))); u32 *q0 = sq_lock(to); const u32 m = 0xFF00FF;
	for (int y = 0; y < p->lines; y += 8) {
		const u8 *r[8]; int any = 0;
		for (int k = 0; k < 8; k++) {
			int l = y + k, mode = l < p->lines ? p->mode[l] : MARS_BLANK; u16 *t = room[k]; r[k] = (const u8 *)t;
			if (mode == MARS_PACKED) {
				u32 at = p->ram[l]; any = 1;
				if (!(at & 1) && !p->shift[l] && at <= 0x10000 - 160) { r[k] = (const u8 *)(p->ram + at); continue; }
				if (!p->shift[l]) for (int i = 0; i < 160; i++) t[i] = p->ram[(at + i) & 0xFFFF];
				else { u32 v = p->ram[at & 0xFFFF]; for (int i = 0; i < 160; i++) { u32 w = p->ram[(at + i + 1) & 0xFFFF]; t[i] = v << 8 | w >> 8; v = w; } }
			} else if (mode == MARS_RUNS) { any = 1; mars_runs(l, (u8 *)t); for (int i = 0; i < 160; i++) t[i] = __builtin_bswap16(t[i]); }
			else memset(t, 0, 320);
		}
		if (!any) continue;
		u32 row = part[y];
		for (int x = 0; x < 320; x += 4) {
			u32 *q = (u32 *)((u32)q0 + (row | part[x & 255] << 1 | (x >> 8) << 16));
			if (!(x & 31)) for (int k = 0; k < 8; k++) __builtin_prefetch(r[k] + x + 32);
#define TWO(k, i) { const u16 *a = (const u16 *)(r[k] + x), *b = (const u16 *)(r[(k) + 1] + x); u32 a0 = __builtin_bswap16(a[0]), a1 = __builtin_bswap16(a[1]), b0 = __builtin_bswap16(b[0]), b1 = __builtin_bswap16(b[1]); q[i] = SPREAD(a0) | SPREAD(b0) << 8; q[(i) + 2] = SPREAD(a1) | SPREAD(b1) << 8; }
			TWO(0, 0) TWO(2, 1) TWO(4, 4) TWO(6, 5) sq_flush(q);
		}
	}
	sq_unlock();
}
static void __attribute__((optimize("O3"))) mars_upload16(const MarsPicture *p, pvr_ptr_t to) {
	u32 *q = sq_lock(to), some = 0, all = ~0u; const u32 flip = p->pri ? 0x80008000 : 0; static u16 room[320] __attribute__((aligned(4)));
	for (int y = 0; y < p->lines; y++) {
		if (p->mode[y] != MARS_DIRECT) continue; u32 at = p->ram[y]; const u32 *c = (const u32 *)(p->ram + at); u32 *d = (u32 *)((u32)q + y * 1024);
		if (at & 1 || at > 0x10000 - 320) { for (int i = 0; i < 320; i++) room[i] = p->ram[(at + i) & 0xFFFF]; c = (const u32 *)room; }
		for (int x = 0; x < 320; x += 16, c += 8, d += 8) {
			__builtin_prefetch(c + 16);
			for (int i = 0; i < 8; i++) { u32 v = c[i]; some |= v; all &= v; d[i] = ((v & 0x001F001F) << 10 | (v >> 10 & 0x001F001F) | (v & 0x83E083E0)) ^ flip; }
			sq_flush(d);
		}
	}
	sq_unlock(); some ^= flip; all ^= flip; if ((p->pri ? all : some) & 0x80008000) mars_front = 1; if (~(p->pri ? some : all) & 0x80008000) mars_back = 1;
}
void mars_show(void) {
	const MarsPicture *p = &mars_picture; if (md.skip) return;
	static u32 swaps; static u8 shift[240]; static int pri, front, back; int same = mars_kind && swaps == mars_swaps && mars_lines == p->lines && pri == p->pri && !memcmp(mars_mode, p->mode, sizeof mars_mode) && !memcmp(shift, p->shift, sizeof shift);
	swaps = mars_swaps; pri = p->pri; memcpy(shift, p->shift, sizeof shift);
	u64 t0 = timer_us_gettime64(); mars_kind = 0; mars_lines = p->lines; memcpy(mars_mode, p->mode, sizeof mars_mode); mars_front = mars_back = 0;
	for (int y = 0; y < p->lines; y++) mars_kind |= p->mode[y] == MARS_BLANK ? 0 : p->mode[y] == MARS_DIRECT ? 2 : 1;
	if (mars_kind) for (int i = 0; i < 2; i++) if (!mars8[i] && (!(mars8[i] = pvr_mem_malloc(512 * 256)) || !(mars16[i] = pvr_mem_malloc(512 * 256 * 2)))) { mars_kind = 0; memset(mars_mode, 0, sizeof mars_mode); return; }
	if (mars_kind && !same) { wait_ready(); mars_turn ^= 1; }
	if (mars_kind & 1) { memcpy(mars_colour, p->colour, 512); for (int i = 0; i < 256; i++) if (mars_colour[i] >> 15 ^ p->pri) mars_front = 1; else mars_back = 1; if (!same) mars_upload8(p, mars8[mars_turn]); }
	if (mars_kind & 2 && same) { mars_front |= front; mars_back |= back; }
	else if (mars_kind & 2) { int f = mars_front, b = mars_back; mars_front = mars_back = 0; mars_upload16(p, mars16[mars_turn]); front = mars_front; back = mars_back; mars_front |= f; mars_back |= b; }
	video_stats.us += timer_us_gettime64() - t0;
}
static void look(int list, u32 format, int w, int h, pvr_ptr_t t, int filter) {
	pvr_poly_cxt_t c; pvr_poly_hdr_t p;
	if (t) pvr_poly_cxt_txr(&c, list, format, w, h, t, filter); else pvr_poly_cxt_col(&c, list);
	c.gen.culling = PVR_CULLING_NONE; c.depth.comparison = PVR_DEPTHCMP_ALWAYS; c.depth.write = PVR_DEPTHWRITE_DISABLE;
	if (t && list == PVR_LIST_TR_POLY) { c.txr.env = PVR_TXRENV_MODULATEALPHA; c.txr.alpha = PVR_TXRALPHA_ENABLE; }
	pvr_poly_compile(&p, &c); pvr_prim(&p, sizeof p);
}
static void draw_over(void) {
	int kind = -2;
	for (int i = 0; i < overs; i++) {
		int k = over[i].glyph < 0 ? -1 : 0; if (k != kind) { kind = k; if (k) look(PVR_LIST_TR_POLY, 0, 0, 0, NULL, 0); else look(PVR_LIST_TR_POLY, PVR_TXRFMT_ARGB1555, 256, 256, letters, PVR_FILTER_NONE); }
		int g = over[i].glyph; float u = g % 21 * 12 / 256.f, v = g / 21 * 24 / 256.f; quad(over[i].x, over[i].y, over[i].x + over[i].w, over[i].y + over[i].h, 10, u, v, u + 12 / 256.f, v + 24 / 256.f, over[i].colour);
	}
	overs = 0;
}
/* ---- 8 bits, in the order of the chip: 4 points of 8 lines are 32 bytes */
static u32 plus[248], keep[248];                             /* what comes on top of each point of a line: the place of its colours */
#define PAIR(k, i) { u32 a = K(k), b = K((k) + 1), c = a & 0xFFFF, d = b & 0xFFFF; a >>= 16; b >>= 16; q[i] = SPREAD(c) | SPREAD(d) << 8; q[(i) + 2] = SPREAD(a) | SPREAD(b) << 8; }
#define ROWS for (int x = 0; x < width; x += 4) { \
			u32 *q = (u32 *)((u32)q0 + (row | part[x & 255] << 1 | (x >> 8) << 16)); const u8 *p = s + x; \
			if (!(x & 31)) for (int k = 0; k < 8; k++) __builtin_prefetch(p + 32 + k * 352); \
			PAIR(0, 0) PAIR(2, 1) PAIR(4, 4) PAIR(6, 5) DONE sq_flush(q); }
static void __attribute__((optimize("O3"))) upload8(pvr_ptr_t to, int lines, int width) {
	static struct Was { int width; u32 stamp[248], plus[248], keep[248]; } was[2]; struct Was *h = &was[turn];      /* what is in the texture: rows that are the same stay */
	if (h->width != width) { memset(h, 0, sizeof *h); h->width = width; }
	u32 *q0 = sq_lock(to);
	for (int y = 0; y < lines; y += 8) {
		u32 other = 0; for (int k = y; k < y + 8; k++) { other |= (h->stamp[k] ^ picture.stamp[k]) | (h->plus[k] ^ plus[k]) | (h->keep[k] ^ keep[k]); h->stamp[k] = picture.stamp[k]; h->plus[k] = plus[k]; h->keep[k] = keep[k]; }
		if (!other) continue;
		u32 row = part[y]; const u8 *s = picture.pix[y] + 16; const u32 *o = plus + y, *e = keep + y; int same = 1;
		for (int k = 1; k < 8; k++) if (o[k] != o[0] || e[k] != e[0]) same = 0;
#define RAW(k) *(const u32 *)(p + (k) * 352)
#define DONE
		if (same) {                              /* the mask does two things, and the colours are the same everywhere */
			const u32 m = e[0] & 0xFF00FF, o0 = o[0];
#define K(k) RAW(k)
			if (!o0) { ROWS } else {
#undef DONE
#define DONE for (int k = 0; k < 8; k++) q[k] += o0;
			ROWS }
#undef K
		} else {
			const u32 m = 0xFF00FF;
#undef DONE
#define DONE
#define K(k) (RAW(k) & e[k]) + o[k]
			ROWS
#undef K
		}
	}
	sq_unlock();
}
static u32 levels[3][8];                          /* darker, as it is, brighter */
static u32 argb(u32 c, int l) { return 0xFF000000 | levels[l][c >> 1 & 7] << 16 | levels[l][c >> 5 & 7] << 8 | levels[l][c >> 9 & 7]; }
static void upload16(pvr_ptr_t to, int lines, int width, int over) {
	static u16 lut[256]; int last = -1; u32 *q = sq_lock(to);
	for (int y = 0; y < lines; y++) {
		int k = picture.set[y] | picture.sh[y] << 8;
		if (k != last) {
			last = k; const u16 *c = picture.colour[picture.set[y]];
			for (int l = 0; l < (picture.sh[y] ? 3 : 1); l++) for (int i = 0; i < 64; i++) { u32 v = argb(c[i], l == 1 ? 0 : l == 2 ? 2 : 1); lut[l * 64 + i] = over ? (i ? 0x8000 : 0) | (v >> 9 & 0x7C00) | (v >> 6 & 0x3E0) | (v >> 3 & 31) : (v >> 8 & 0xF800) | (v >> 5 & 0x7E0) | (v >> 3 & 31); }
			if (!picture.sh[y]) memcpy(lut + 64, lut, 128), memcpy(lut + 128, lut, 256);
		}
		const u8 *p = picture.pix[y] + 16; u32 *d = (u32 *)((u32)q + y * 1024);
		for (int x = 0; x < width; x += 16, p += 16, d += 8) { for (int i = 0; i < 8; i++) d[i] = lut[p[i * 2]] | lut[p[i * 2 + 1]] << 16; sq_flush(d); }
	}
	sq_unlock();
}
int video_ready(void) { return pvr_check_ready() == 0; }
void video_game(void) {
	static int ready; if (!ready) { ready = 1; for (int i = 0; i < 8; i++) { levels[1][i] = i * 255 / 7; levels[0][i] = i * 127 / 7; levels[2][i] = 128 + i * 127 / 7; } }
	/* a place in the palette for every set of colours: with shadows a whole quarter */
	static s8 place[SETS][2]; memset(place, -1, sizeof place); const int mars = md.kind & MD_32X && picture.overlay && mars_kind; int quarter = mars && mars_kind & 1 ? 3 : 4, slot = 0, end = 0, lines = picture.lines, wide = 0, fits = 1; u8 bank[240];
	for (int y = 0; y < lines && fits; y++) {
		int s = picture.set[y], h = picture.sh[y]; wide |= picture.wide[y];
		if (place[s][h] < 0) { if (h) { if (--quarter * 4 < slot) fits = 0; place[s][h] = quarter * 4; } else { if (slot >= quarter * 4) fits = 0; place[s][h] = slot++; } }
		int p = place[s][h]; bank[y] = p >> 2; plus[y] = h ? 0 : (p & 3) * 0x40404040u; keep[y] = h ? ~0u : 0x3F3F3F3F;
	}
	for (int y = lines; y < 248; y++) plus[y] = 0;
	if (!fits) { wide = 0; for (int y = 0; y < lines; y++) { wide |= picture.wide[y]; bank[y] = 0; } }
	u64 t0 = timer_us_gettime64();
	wait_ready(); turn ^= 1; int width = wide ? 320 : 256;
	if (fits) {
		upload8(tex8[turn], lines, width); pvr_wait_render_done();
		for (int s = 0; s < picture.sets; s++) for (int h = 0; h < 2; h++) if (place[s][h] >= 0) {
			volatile u32 *p = (volatile u32 *)(0xA05F9000 + place[s][h] * 256); const u16 *c = picture.colour[s];
			for (int l = 0; l < (h ? 3 : 1); l++) for (int i = 0; i < 64; i++) p[l * 64 + i] = i || !mars ? argb(c[i], l == 1 ? 0 : l == 2 ? 2 : 1) : argb(c[0], 1) & 0xFFFFFF;
		}
	} else { upload16(tex16[turn], lines, width, mars); pvr_wait_render_done(); video_stats.slow++; }
	if (mars && mars_kind & 1) { volatile u32 *p = (volatile u32 *)(0xA05F9000 + 3 * 1024); for (int i = 0; i < 256; i++) { u32 c = mars_colour[i], a = c & 31, b = c >> 5 & 31, d = c >> 10 & 31; p[i] = (c >> 15 ^ mars_picture.pri ? 0xFF000000 : 0) | (a << 3 | a >> 2) << 16 | (b << 3 | b >> 2) << 8 | (d << 3 | d >> 2); } }
	video_stats.sets += picture.sets;
	pvr_scene_begin(); pvr_list_begin(PVR_LIST_OP_POLY);
	float high = video_full ? 480.f / lines : 2, top = video_full ? 0 : 240 - lines; int filter = video_smooth ? PVR_FILTER_BILINEAR : PVR_FILTER_NONE;
#define MARS(y) (mars ? mars_mode[y] : MARS_BLANK)
#define GAME(list) { look(list, fits ? PVR_TXRFMT_PAL8BPP | PVR_TXRFMT_8BPP_PAL(bank[y]) : (list == PVR_LIST_TR_POLY || mars ? PVR_TXRFMT_ARGB1555 : PVR_TXRFMT_RGB565) | PVR_TXRFMT_NONTWIDDLED, 512, 256, fits ? tex8[turn] : tex16[turn], filter); \
		quad(0, top + y * high, 640, top + end * high, list == PVR_LIST_TR_POLY ? 2 : 1, 0, y / 256.f, (picture.wide[y] ? 320 : 256) / 512.f, end / 256.f, 0xFFFFFFFF); }
#define SECOND(list, z) { int direct = MARS(y) == MARS_DIRECT; look(list, direct ? PVR_TXRFMT_ARGB1555 | PVR_TXRFMT_NONTWIDDLED : PVR_TXRFMT_PAL8BPP | PVR_TXRFMT_8BPP_PAL(3), 512, 256, direct ? mars16[mars_turn] : mars8[mars_turn], filter); \
		quad(0, top + y * high, 640, top + end * high, z, 0, y / 256.f, 320 / 512.f, end / 256.f, 0xFFFFFFFF); }
#define PARTS for (int y = 0; y < lines; y = end) { for (end = y + 1; end < lines && bank[end] == bank[y] && picture.wide[end] == picture.wide[y] && MARS(end) == MARS(y); end++) ;
	PARTS if (MARS(y) == MARS_BLANK) GAME(PVR_LIST_OP_POLY) else SECOND(PVR_LIST_OP_POLY, 1) }
	pvr_list_finish();
	if (overs || video_scan || mars) {
		pvr_list_begin(PVR_LIST_TR_POLY);
		if (mars) { PARTS if (MARS(y) == MARS_BLANK) continue; if (mars_back) GAME(PVR_LIST_TR_POLY) if (mars_front && mars_back) SECOND(PVR_LIST_TR_POLY, 3) } }
		if (video_scan) { look(PVR_LIST_TR_POLY, 0, 0, 0, NULL, 0); for (int y = 1; y < 480; y += 2) quad(0, y, 640, y + 1, 5, 0, 0, 0, 0, 0x60000000); }
		draw_over(); pvr_list_finish();
	}
	pvr_scene_finish(); video_stats.shown++; video_stats.us += timer_us_gettime64() - t0;
}
void video_again(void) {
	pvr_wait_ready(); pvr_scene_begin(); pvr_list_begin(PVR_LIST_OP_POLY); look(PVR_LIST_OP_POLY, 0, 0, 0, NULL, 0); quad(0, 0, 640, 480, 1, 0, 0, 0, 0, 0xFF101828); pvr_list_finish();
	pvr_list_begin(PVR_LIST_TR_POLY); draw_over(); pvr_list_finish(); pvr_scene_finish();
}
