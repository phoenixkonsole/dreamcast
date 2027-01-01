/* The object processor: builds each line of the picture from the program's list. GPL v3 or later. */
#include "jag.h"
#ifdef TRAP                      /* on the PC: OL=n lists the objects of picture n */
#include <stdlib.h>
#endif

u16 *screen; int screen_w = 320, screen_h = 240, screen_skip; u16 cry565[0x10000];
static u16 line[SCREEN_W + 80];                  /* 32 words of room on each side */
#define LBUF (line + 32)
static int released, top_line = 38;
/* The objects of a line are drawn into the picture itself, with the colours of the Dreamcast, as long as nothing has to know what lies below:
 * objects that add colours, and a GPU that uses the line buffer, need it as the Jaguar has it. Whether that is so shows by the first of them. */
static u32 raw_until;                    /* a picture */
static int direct, direct_mode = -1;     /* this line; what pal565 is made for */
static u16 *out = LBUF; static int out_w = SCREEN_W; static u16 pal565[256]; static const u16 *colours;
extern u32 jag_frames;
static void need_raw(void) { raw_until = jag_frames + 200; }

/* the line under construction, F01800: the GPU may draw there itself */
u32 op_line_read(u32 n) { need_raw(); return n < SCREEN_W ? LBUF[n] : 0; }
/* the chip has two lines, one is shown while the other is made. Written by a program (side 1 and 2: a certain one, 3: the one being made): seen in the next line or the one after that */
static u16 later_line[2][SCREEN_W]; static u8 later_set[2][SCREEN_W]; static int later_any[2];
void op_line_write(u32 n, u32 v, int side) {
	need_raw(); if (n >= SCREEN_W) return;
	LBUF[n] = v; const int k = side == 3 ? jag_vc / 2 + 1 & 1 : side - 1 & 1; later_line[k][n] = v; later_set[k][n] = 1; later_any[k] = 1;
}
void op_release(void) { released = 1; }

static const u8 cry_red[16][16] = {
	{ 0 }, { 34, 34, 34, 34, 34, 34, 34, 34, 34, 34, 34, 34, 34, 34, 19, 0 }, { 68, 68, 68, 68, 68, 68, 68, 68, 68, 68, 68, 68, 64, 43, 21, 0 },
	{ 102, 102, 102, 102, 102, 102, 102, 102, 102, 102, 102, 95, 71, 47, 23, 0 }, { 135, 135, 135, 135, 135, 135, 135, 135, 135, 135, 130, 104, 78, 52, 26, 0 },
	{ 169, 169, 169, 169, 169, 169, 169, 169, 169, 170, 141, 113, 85, 56, 28, 0 }, { 203, 203, 203, 203, 203, 203, 203, 203, 203, 183, 153, 122, 91, 61, 30, 0 },
	{ 237, 237, 237, 237, 237, 237, 237, 237, 230, 197, 164, 131, 98, 65, 32, 0 }, { 255, 255, 255, 255, 255, 255, 255, 255, 247, 214, 181, 148, 115, 82, 49, 17 },
	{ 255, 255, 255, 255, 255, 255, 255, 255, 255, 235, 204, 173, 143, 112, 81, 51 }, { 255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 227, 198, 170, 141, 113, 85 },
	{ 255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 249, 223, 197, 171, 145, 119 }, { 255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 248, 224, 200, 177, 153 },
	{ 255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 252, 230, 208, 187 }, { 255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 240, 221 },
	{ 255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255 } };
static const u8 cry_green[8][16] = {
	{ 0, 17, 34, 51, 68, 85, 102, 119, 136, 153, 170, 187, 204, 221, 238, 255 }, { 0, 19, 38, 57, 77, 96, 115, 134, 154, 173, 192, 211, 231, 250, 255, 255 },
	{ 0, 21, 43, 64, 86, 107, 129, 150, 172, 193, 215, 236, 255, 255, 255, 255 }, { 0, 23, 47, 71, 95, 119, 142, 166, 190, 214, 238, 255, 255, 255, 255, 255 },
	{ 0, 26, 52, 78, 104, 130, 156, 182, 208, 234, 255, 255, 255, 255, 255, 255 }, { 0, 28, 56, 85, 113, 141, 170, 198, 226, 255, 255, 255, 255, 255, 255, 255 },
	{ 0, 30, 61, 91, 122, 153, 183, 214, 244, 255, 255, 255, 255, 255, 255, 255 }, { 0, 32, 65, 98, 131, 164, 197, 230, 255, 255, 255, 255, 255, 255, 255, 255 } };
static inline u32 rgb565(u32 r, u32 g, u32 b) { return r >> 3 << 11 | g >> 2 << 5 | b >> 3; }
static inline u32 rbg(u32 v) { return (v & 0xF800) | (v & 0x3F) << 5 | (v >> 6 & 31); }          /* the Jaguar has red, blue, green */
static int later_end;
void op_reset(void) {
	for (int i = 0; i < 0x10000; i++) {
		int c = i >> 12, r = i >> 8 & 15, y = i & 255;
		/* blue is red upside down, green is the same on both sides of the middle */
		cry565[i] = rgb565(cry_red[c][r] * y >> 8, cry_green[c < 8 ? c : 15 - c][r] * y >> 8, cry_red[15 - c][r] * y >> 8);
	}
	released = 0; top_line = 38; later_end = 0; memset(later_set, 0, sizeof later_set); later_any[0] = later_any[1] = 0; op_list_changed(); memset(line, 0, sizeof line); direct_mode = -1; raw_until = 0;
}

static inline u32 colour(u32 v) { return direct_mode == 0 ? cry565[v] : direct_mode == 6 || v & 1 ? rbg(v) : cry565[v]; }
void op_palette(u32 n) { pal565[n] = colour(tom[0x200 + n]); }
static void set_mode(int m) { direct_mode = m; for (int i = 0; i < 256; i++) op_palette(i); }

static inline u32 long_at(u32 a) {
	a &= 0xFFFFFC;
	if (LIKELY(a < 0x800000)) return mem32(jag_ram, a & 0x1FFFFC);
	if (a - 0x800000 < jag_rom_size) return mem32(jag_rom, a - 0x800000);
	return bus_r32(a, BLIT);
}
static inline void long_to(u32 a, u32 v) { if (a < 0x800000) put32(jag_ram, a & 0x1FFFFC, v); else bus_w32(a, v, BLIT); }
/* colours add to what is there: intensity and both parts of the colour with a sign */
static inline u32 add_pixel(u32 d, u32 s) {
	int y = (d & 255) + (s8)s; if ((u32)y > 255) y = y < 0 ? 0 : 255;
	if (!(s >> 8)) return (d & 0xFF00) | y;
	int r = (d >> 8 & 15) + ((s32)(s << 20) >> 28), c = (d >> 12) + ((s32)(s << 16) >> 28);
	if ((u32)r > 15) r = r < 0 ? 0 : 15; if ((u32)c > 15) c = c < 0 ? 0 : 15;
	return c << 12 | r << 8 | y;
}
typedef struct { u32 data; int depth, x, width, first, step, index, pitch, trans, add; } Obj;
/* n pixels of 16 bits with other colours */
static void words(u16 *to, const u16 *f, int n, int trans) {
	if (!direct) {
		if (!trans) { memcpy(to, f, n * 2); return; }
		for (; n >= 2; n -= 2, to += 2, f += 2) { u32 v = f[0], w = f[1]; if (v) to[0] = v; if (w) to[1] = w; }
		if (n && *f) *to = *f;
	} else if (direct_mode == 6) {
		if (!trans) {
			if ((uintptr_t)to & 2 && n) { *to++ = rbg(*f++); n--; }
			if (!((uintptr_t)f & 2)) for (; n >= 2; n -= 2, f += 2, to += 2) { u32 v = *(const a32 *)f; *(a32 *)to = (v & 0xF800F800) | (v & 0x003F003F) << 5 | (v >> 6 & 0x001F001F); }
			for (; n > 0; n--) *to++ = rbg(*f++);
		} else {
			if ((uintptr_t)f & 2 && n) { u32 v = *f++; if (v) *to = rbg(v); to++; n--; }
			for (; n >= 2; n -= 2, f += 2, to += 2) { u32 v = *(const a32 *)f; if (!v) continue; u32 w = (v & 0xF800F800) | (v & 0x003F003F) << 5 | (v >> 6 & 0x001F001F); if (v & 0xFFFF) to[0] = w; if (v >> 16) to[1] = w >> 16; }
			if (n) { u32 v = *f; if (v) *to = rbg(v); }
		}
	} else if (!direct_mode) {
		const u16 *c = cry565;
		if (!trans) { for (; n >= 4; n -= 4, to += 4, f += 4) { u32 v = f[0], w = f[1], x = f[2], y = f[3]; to[0] = c[v]; to[1] = c[w]; to[2] = c[x]; to[3] = c[y]; } for (; n > 0; n--) *to++ = c[*f++]; }
		else {
			if ((uintptr_t)f & 2 && n) { u32 v = *f++; if (v) *to = c[v]; to++; n--; }
			for (; n >= 2; n -= 2, f += 2, to += 2) { u32 v = *(const a32 *)f; if (!v) continue; if (v & 0xFFFF) to[0] = c[v & 0xFFFF]; if (v >> 16) to[1] = c[v >> 16]; }
			if (n) { u32 v = *f; if (v) *to = c[v]; }
		}
	} else for (; n > 0; n--, to++) { u32 v = *f++; if (!trans || v) *to = colour(v); }
}
#define PUT(v) do { u32 v_ = (v); if (o->add) { if (!v_) break; v_ = add_pixel(*to, v_); } *to = v_; } while (0)

static void draw(const Obj *o) {
	int per = 6 - o->depth, x = o->x, n = o->width << per, i = o->first; const u16 *pal = colours; const int W = out_w;
	if (o->depth > 5) return;
#ifdef TRAP
	if (getenv("OL") && jag_frames == atoi(getenv("OL"))) fprintf(stderr, "obj vc %d d %d w %d x %d step %d trans %d add %d pitch %d first %d data %x\n", jag_vc, o->depth, o->width, o->x, o->step, o->trans, o->add, o->pitch, o->first, o->data);
#endif
	n -= i;
	if (o->step > 0) { if (x < 0) { i -= x; n += x; x = 0; } if (x + n > W) n = W - x; }
	else { if (x >= W) { int k = x - W + 1; i += k; n -= k; x -= k; } if (x - n < -1) n = x + 1; }
	if (n <= 0) return;
	if (o->add || o->depth == 5) need_raw();
	u16 *to = out + x; int step = o->step;
	u32 mask = (1 << per) - 1, a = o->data + (i >> per) * o->pitch; i &= mask;
	const u8 *m; u32 lim = a + (((n + i) >> per) + 1) * o->pitch;
	if (lim <= RAM_SIZE) m = jag_ram; else if (a >= 0x800000 && lim - 0x800000 <= jag_rom_size) { m = jag_rom; a -= 0x800000; }
	else {
		if (a < 0x800000) { m = jag_ram; a &= RAM_SIZE - 1; if (a + (((n + i) >> per) + 1) * o->pitch > RAM_SIZE) return; }
		else { /* somewhere else, such as the memory of the GPU */
			for (; n--; to += step) { u32 v = 0;
				if (o->depth == 4) v = bus_r16(a + i * 2, BLIT); else if (o->depth == 3) v = pal[bus_r8(a + i, BLIT)];
				if (!o->trans || v) PUT(o->depth == 4 && direct ? colour(v) : v);
				if (++i > (int)mask) { i = 0; a += o->pitch; } }
			return; }
	}
	int plain = !o->add && step == 1;
	switch (o->depth) {
	case 4: {
		if (plain && o->pitch == 8) {
			words(to, (const u16 *)(m + a) + i, n, o->trans);
			return;
		}
		for (;;) { const u16 *f = (const u16 *)(m + a); for (; i < 4; i++, to += step) { u32 v = f[i]; if (!o->trans || v) PUT(direct ? colour(v) : v); if (!--n) return; } i = 0; a += o->pitch; } }
	case 3:
		if (plain && o->pitch == 8) {
			const u8 *f = m + a + i; u32 v;
			for (; n && (uintptr_t)f & 3; n--, f++, to++) { v = *(const u8 *)((uintptr_t)f ^ 1); if (!o->trans || v) *to = pal[v]; }
			const a32 *l = (const a32 *)f;                /* four pixels at once: 1 0 3 2 */
			if (!o->trans) {
				if (!((uintptr_t)to & 2)) for (; n >= 4; n -= 4, to += 4) { v = *l++; *(a32 *)to = pal[v >> 8 & 255] | pal[v & 255] << 16; ((a32 *)to)[1] = pal[v >> 24] | pal[v >> 16 & 255] << 16; }
				else for (; n >= 4; n -= 4, to += 4) { v = *l++; to[0] = pal[v >> 8 & 255]; to[1] = pal[v & 255]; to[2] = pal[v >> 24]; to[3] = pal[v >> 16 & 255]; }
			} else for (; n >= 4; n -= 4, to += 4) {
				v = *l++; if (!v) continue;
				u32 k; if ((k = v >> 8 & 255)) to[0] = pal[k]; if ((k = v & 255)) to[1] = pal[k]; if ((k = v >> 24)) to[2] = pal[k]; if ((k = v >> 16 & 255)) to[3] = pal[k];
			}
			for (f = (const u8 *)l; n > 0; n--, f++, to++) { v = *(const u8 *)((uintptr_t)f ^ 1); if (!o->trans || v) *to = pal[v]; }
			return;
		}
		for (;;) { const u8 *f = m + a; for (; i < 8; i++, to += step) { u32 v = f[i ^ 1]; if (!o->trans || v) PUT(pal[v]); if (!--n) return; } i = 0; a += o->pitch; }
	case 5: {                                            /* 24 bits: two words a pixel */
		for (;;) { const u16 *f = (const u16 *)(m + a); for (; i < 2; i++, to += step) { u32 g = f[i * 2], r = f[i * 2 + 1]; if (!o->trans || g | r) { to[0] = g; if (to + 1 < out + W + 16) to[1] = r; } to += step; if (!--n) return; } i = 0; a += o->pitch; } }
	default: {
		/* 1, 2 or 4 bits: whole words of 16 bits, the pixel at the left in the upper bits */
		const int depth = o->depth, lw = 4 - depth, pw = 1 << lw, bits = 1 << depth, vm = (1 << bits) - 1, trans = o->trans, pitch = o->pitch, wm = (int)mask >> lw; pal += o->index & ~vm;
		if (plain && depth == 2 && pitch == 8) {     /* most backgrounds and sprites: eight pixels at once */
			const u16 *g = (const u16 *)(m + a) + (i >> 2); u32 v;
			for (; n && (i & 3 || (uintptr_t)g & 2); n--, to++) { v = *g >> ((~i & 3) << 2) & 15; if (!trans || v) *to = pal[v]; if (!(++i & 3)) g++; }
			const a32 *l = (const a32 *)g;
			if (!trans) for (; n >= 8; n -= 8, to += 8) {
				v = *l++; to[3] = pal[v & 15]; v >>= 4; to[2] = pal[v & 15]; v >>= 4; to[1] = pal[v & 15]; v >>= 4; to[0] = pal[v & 15]; v >>= 4;
				to[7] = pal[v & 15]; v >>= 4; to[6] = pal[v & 15]; v >>= 4; to[5] = pal[v & 15]; to[4] = pal[v >> 4];
			} else for (; n >= 8; n -= 8, to += 8) {
				v = *l++; if (!v) continue;
				u32 c; if ((c = v & 15)) to[3] = pal[c]; v >>= 4; if ((c = v & 15)) to[2] = pal[c]; v >>= 4; if ((c = v & 15)) to[1] = pal[c]; v >>= 4; if ((c = v & 15)) to[0] = pal[c]; v >>= 4; if (!v) continue;
				if ((c = v & 15)) to[7] = pal[c]; v >>= 4; if ((c = v & 15)) to[6] = pal[c]; v >>= 4; if ((c = v & 15)) to[5] = pal[c]; if ((v >>= 4)) to[4] = pal[v];
			}
			for (g = (const u16 *)l, i = 0; n; n--, to++) { v = *g >> ((~i & 3) << 2) & 15; if (!trans || v) *to = pal[v]; if (!(++i & 3)) g++; }
			return;
		}
		if (o->add && step == 1 && depth == 2 && pitch == 8 && trans) {      /* smoke, light, shadows: the same colour often comes again */
			const u16 *g = (const u16 *)(m + a) + (i >> 2); u32 last = 0, c = 0; int k = i & 3;
#define ADD(p, v) do { u32 q = (v); if (q) { if (q != last) c = pal[last = q]; if (c) (p) = add_pixel(p, c); } } while (0)
			for (; n > 0; k = 0) {
				u32 w = *g++; const int here = 4 - k > n ? n : 4 - k; n -= here;
				if (w) { if (here == 4) { ADD(to[0], w >> 12); ADD(to[1], w >> 8 & 15); ADD(to[2], w >> 4 & 15); ADD(to[3], w & 15); }
					else for (int j = 0; j < here; j++) ADD(to[j], w >> ((3 - k - j) << 2) & 15); }
				to += here;
			}
			return;
		}
		if (plain && depth == 0 && pitch == 8) {     /* two colours: eight pixels at once */
			const u16 *g = (const u16 *)(m + a) + (i >> 4); u32 w = (u32)*g++ << (16 + (i & 15)); int have = 16 - (i & 15); const u16 c0 = pal[0], c1 = pal[1];
			for (; n > 0; w = (u32)*g++ << 16, have = 16) {
				int here = have > n ? n : have; n -= here;
				if (trans) { if (w) for (int j = 0; w && j < here; j++, w <<= 1) if ((s32)w < 0) to[j] = c1; to += here; }
				else if (!w) for (; here; here--) *to++ = c0;
				else for (; here; here--, w <<= 1) *to++ = (s32)w < 0 ? c1 : c0;
				if (!n) return;
			}
			return;
		}
		const u8 *f = m + a; int k = i & (pw - 1), wi = i >> lw;
		for (;;) {
			u32 w = ((const u16 *)f)[wi] << 16; int here = pw - k; if (here > n) here = n; n -= here;
			if (!w && trans) to += step * here;
			else {
				w <<= k << depth;
				if (plain && here == 4 && depth == 2) {
					u32 v = w >> 28, x = w >> 24 & 15, y = w >> 20 & 15, z = w >> 16 & 15;
					if (!trans) { to[0] = pal[v]; to[1] = pal[x]; to[2] = pal[y]; to[3] = pal[z]; }
					else { if (v) to[0] = pal[v]; if (x) to[1] = pal[x]; if (y) to[2] = pal[y]; if (z) to[3] = pal[z]; }
					to += 4;
				} else for (; here; here--, to += step) { u32 v = w >> (32 - bits); w <<= bits; if (!trans || v) PUT(pal[v]); }
			}
			if (!n) return;
			k = 0; if (++wi > wm) { wi = 0; f += pitch; }
		} }
	}
}
static void draw_scaled(const Obj *o, int scale, int rest) {
	int per = 6 - o->depth, n = o->width << per, i = o->first, x = o->x, step = o->step, left = rest; const u16 *pal = colours; const int W = out_w;
	if (!scale || o->depth > 4) return;
	if (scale == 0x20) { draw(o); return; }                  /* as large as it is */
	if (o->add) need_raw();
	const u32 mask = (1 << per) - 1, vm = (1 << (1 << o->depth)) - 1; if (o->depth < 3) pal += o->index & ~vm;
	/* what is left of a pixel, in 1/32, tells whether it is shown once more */
	if (step > 0) while (x < 0 && i < n) { x++; left -= 0x20; while (left <= 0) { left += scale; i++; } }
	else while (x >= W && i < n) { x--; left -= 0x20; while (left <= 0) { left += scale; i++; } }
	if (x < 0 || x >= W || i >= n) return;
	u16 *to = out + x; int room = step > 0 ? W - x : x + 1;
	const u32 base = o->data; const u8 *m = base < 0x800000 ? jag_ram : jag_rom; const u32 size = base < 0x800000 ? RAM_SIZE : jag_rom_size; u32 at = base < 0x800000 ? base & (RAM_SIZE - 8) : (base - 0x800000) & ~7u;
	const int pitch = o->pitch, trans = o->trans, add = o->add, depth = o->depth;
	if (at + ((n + mask) >> per) * pitch > size) return;
	const int change = depth == 4 && direct;
	while (room > 0) {
		u32 a = at + (i >> per) * pitch, k = i & mask, v;
		if (depth == 4) v = ((const u16 *)(m + a))[k]; else if (depth == 3) v = m[a + (k ^ 1)];
		else v = ((const u16 *)(m + a))[k >> (4 - depth)] >> (((16 >> depth) - 1 - (k & ((16 >> depth) - 1))) << depth) & vm;
		int times = 0; do { times++; left -= 0x20; } while (left > 0);
		do { left += scale; i++; } while (left <= 0);
		if (times > room) times = room; room -= times;
		if (trans && !v) to += step * times;
		else {
			if (depth != 4) v = pal[v]; else if (change) v = colour(v);
			if (add) for (; times--; to += step) *to = add_pixel(*to, v); else for (; times--; to += step) *to = v;
		}
		if (i >= n) return;
	}
}

/* one line of a picture */
static void object(u32 at, u32 h, u32 l) {
	int scaled = l & 1, height = l >> 14 & 0x3FF;
		u32 a1 = scaled ? at + 8 : at | 8, h1 = long_at(a1), l1 = long_at(a1 + 4), data = h >> 11 << 3;
		u32 dwidth = (l1 >> 18 & 0x3FF) << 3;
		Obj o = { data, l1 >> 12 & 7, (s32)(l1 << 20) >> 20, (h1 & 0x3F) << 4 | l1 >> 28, h1 >> 17 & 0x3F, h1 >> 13 & 1 ? -1 : 1, h1 >> 5 & 0xFE, (l1 >> 15 & 7) << 3, h1 >> 15 & 1, h1 >> 14 & 1 };
		if (!o.width) o.width = 1;
		o.first = (o.first & 0x3E) >> o.depth;
		if (!scaled) {
			if (!screen_skip) draw(&o);
			height--; data += dwidth;
			long_to(at, (h & 0x7FF) | data >> 3 << 11); long_to(at + 4, (l & ~0xFFC000u) | height << 14);
		} else {
			u32 a2 = at + 16, l2 = long_at(a2 + 4); int hs = l2 & 255, vs = l2 >> 8 & 255; s32 rem = l2 >> 16 & 255;
			if (!screen_skip) draw_scaled(&o, hs, hs);
			if (!vs) vs = 0x20;
			if (rem < 0x20) {
				while (rem < 0x20) { rem += vs; if (height) height--; data += dwidth; }
				long_to(at, (h & 0x7FF) | data >> 3 << 11); long_to(at + 4, (l & ~0xFFC000u) | height << 14);
			}
			rem -= 0x20;
			long_to(a2 + 4, (l2 & ~0xFF0000u) | (rem & 255) << 16);
		}
}
static void list(int vc, int bitmaps) {
	u32 at = (u32)tom[0x22 >> 1] << 16 | tom[0x20 >> 1];
	at &= 0xFFFFF8; int zero = 0;                                   /* a list may begin at address 0, but only once */
	for (int guard = 0; guard < 2000; guard++) {
		if (!at && zero++ || at >= RAM_SIZE && at < 0x800000) return;
		/* most of a long list is not in this line: over those that lie in the memory, quickly */
		if (at < RAM_SIZE) for (int many = 2000; many; many--) {
			const a32 *p = (const a32 *)(jag_ram + at); u32 l = p[1]; l = l << 16 | l >> 16;
			const u32 y = l >> 3 & 0x7FF, kind = l & 7; int on;
			if (kind < 2) { if (bitmaps && vc >= (int)y && l & 0xFFC000) break; on = 1; }
			else if (kind == 3) { const u32 cc = l >> 14 & 7; if (cc > 2) break; on = cc == 0 ? vc == (int)y || y == 0x7FF : cc == 1 ? vc < (int)y : vc > (int)y; }
			else break;
			at = on ? ((p[0] >> 16 & 0x7FF) << 8 | l >> 24) << 3 : at + 8;
			if (!at && zero++) return;
			if (at >= RAM_SIZE) break;
		}
		u32 h = long_at(at), l = long_at(at + 4), link, next;
		link = ((h & 0x7FF) << 8 | l >> 24) << 3;                       /* bits 24..42 */
		int y = l >> 3 & 0x7FF;
		switch (l & 7) {
		case 0: case 1: {
			if (bitmaps && vc >= y && l & 0xFFC000) object(at, h, l);
			next = link; break; }
		case 2: {                                                /* the GPU has to do something first */
			tom[0x10 >> 1] = l; tom[0x12 >> 1] = l >> 16; tom[0x14 >> 1] = h; tom[0x16 >> 1] = h >> 16;
			released = 0; risc_irq(&gpu, 3);
			if (!RUNS(&gpu) || !(gpu.flags & 0x80)) return;
			for (int k = 0; k < 40 && !released && RUNS(&gpu); k++) { s32 was = gpu.left; gpu.left = 0; risc_run(&gpu, 100); gpu.left = was; }
			if (!released) return;
			/* it goes on at the same time: let it end its interrupt, or it would clear the one of the next object with it */
			for (int k = 0; k < 4 && gpu.flags & 8 && RUNS(&gpu); k++) { s32 was = gpu.left; gpu.left = 0; risc_run(&gpu, 50); gpu.left = was; }
			next = at + 8; break; }
		case 3: {
			int cc = l >> 14 & 7, yes = cc == 0 ? vc == y || y == 0x7FF : cc == 1 ? vc < y : cc == 2 ? vc > y : cc == 3 ? tom[0x26 >> 1] & 1 : 0;
			next = yes ? link : at + 8; break; }
		case 4:
			tom[0x10 >> 1] = l; tom[0x12 >> 1] = l >> 16; tom[0x14 >> 1] = h; tom[0x16 >> 1] = h >> 16;
			if (l & 8 && tom[0x70] & 4) tom_irq(2);
			return;
		default: next = at + 8;
		}
		at = next;
	}
}

/* Most of a long list is not in a line, and in most lines the way through it is the same. The plan: which pictures can show from this line
 * on, and up to where that way holds. If nobody will see the picture, all its lines are done at once at the end. */
#define LATER 400
static struct { u32 at, h, l, more; int y, stop; } later[LATER]; static int laters, later_from, later_skip, later_not; static u32 later_list; int op_each;
/* cpu_code & 4 marks the 256 bytes in which objects of the plan are: a write there ends it */
static u16 pages[LATER * 2]; static int npages, later_new;
static void mark(u32 at) { at >>= 8; if (npages < LATER * 2 && !(cpu_code[at] & 4)) { cpu_code[at] |= 4; pages[npages++] = at; } }
void op_list_changed(void) { later_new = 1; while (npages) cpu_code[pages[--npages]] &= ~4; }
static int plan(int vc, int end) {
	later_new = 0;
	const int whole = end; u32 at = later_list = ((u32)tom[0x22 >> 1] << 16 | tom[0x20 >> 1]) & 0xFFFFF8; later_from = vc; laters = 0;
	for (int guard = 0; guard < 1000 && at < RAM_SIZE - 32; guard++) {
		if (!at && guard) goto good;
		mark(at); mark(at + 31);
		const u32 h = mem32(jag_ram, at), l = mem32(jag_ram, at + 4), link = ((h & 0x7FF) << 8 | l >> 24) << 3; const int y = l >> 3 & 0x7FF;
		switch (l & 7) {
		case 0: case 1:
			if (l & 0xFFC000 && y < end) {
				if (laters == LATER) goto bad;
				later[laters].at = at; later[laters].h = h; later[laters].l = l; later[laters].y = y; later[laters].stop = l & 1 ? 0x7FFF : (y > vc ? y : vc) + (l >> 14 & 0x3FF) * 2; later[laters++].more = l & 1 ? mem32(jag_ram, at + 20) : 0;
			}
			at = link; break;
		case 3: {
			const u32 cc = l >> 14 & 7; int yes, till = end;
			if (cc == 0) { yes = y == 0x7FF; if (!yes) { if (vc == y) goto bad; if (y > vc && !((y - vc) & 1)) till = y; } }
			else if (cc == 1) { yes = vc < y; if (yes) till = y; }
			else if (cc == 2) { yes = vc > y; if (!yes) till = y + 1; }
			else goto bad;
			if (till < end) { end = till; if (end - vc < 8) { later_not = end; return 0; } }
			at = yes ? link : at + 8; break; }
		case 4: if (l & 8) goto bad; tom[0x10 >> 1] = l; tom[0x12 >> 1] = l >> 16; tom[0x14 >> 1] = h; tom[0x16 >> 1] = h >> 16; goto good;
		default: goto bad;
		}
	}
bad: later_not = whole; return 0;
good: later_end = end; later_skip = screen_skip; return 1;
}
static void catch_up(int vc) {            /* all lines before vc */
	for (int i = 0; later_skip && i < laters; i++) {
		const u32 at = later[i].at, h = later[i].h, l = later[i].l; const int y = later[i].y, first = y > later_from ? later_from + ((y - later_from + 1) & ~1) : later_from;
		int k = (vc - first + 1) >> 1, height = l >> 14 & 0x3FF;
		if (k <= 0 || mem32(jag_ram, at) != h || mem32(jag_ram, at + 4) != l) continue;
		const u32 step = (mem32(jag_ram, (l & 1 ? at + 8 : at | 8) + 4) >> 18 & 0x3FF) << 3; u32 data = h >> 11 << 3;
		if (!(l & 1)) { if (k > height) k = height; height -= k; data += step * k; }
		else {
			const u32 m = later[i].more; if (mem32(jag_ram, at + 20) != m) continue;
			const int vs = m >> 8 & 255 ? m >> 8 & 255 : 0x20; int rem = m >> 16 & 255;
			for (; k-- && height; rem = (rem - 0x20) & 255) while (rem < 0x20) { rem += vs; if (height) height--; data += step; }
			put32(jag_ram, at + 20, (m & ~0xFF0000u) | rem << 16);
		}
		put32(jag_ram, at, (h & 0x7FF) | data >> 3 << 11); put32(jag_ram, at + 4, (l & ~0xFFC000u) | height << 14);
	}
	later_end = 0;
}
static void planned(int vc) {
	for (int i = 0; i < laters; i++) if (vc >= later[i].y && vc < later[i].stop) {
		const u32 at = later[i].at, l = mem32(jag_ram, at + 4); if ((l & 6) == 0 && l & 0xFFC000 && vc >= (int)(l >> 3 & 0x7FF)) object(at, mem32(jag_ram, at), l);
	}
}
static void show(int row, int pw) {
	u16 *to = screen + row * SCREEN_W; const u16 *f = LBUF; int mode = tom[0x28 >> 1], w = screen_w;
	int start = (int)tom[0x38 >> 1] - 125; if (start > 1000 || tom[0x38 >> 1] == 0) start = 0;
	start = start / pw;
	if (start > w) start = w;
	if (start > 0) { u32 b = rgb565(tom[0x2A >> 1] & 255, tom[0x2A >> 1] >> 8, tom[0x2C >> 1] & 255); for (int i = 0; i < start; i++) *to++ = b; w -= start; } else f -= start;
	if (f + w > LBUF + SCREEN_W + 32) w = LBUF + SCREEN_W + 32 - f;
	switch (mode >> 1 & 3) {
	case 0:
		if (mode & 0x100) for (; w > 0; w--) { u32 v = *f++; *to++ = v & 1 ? rbg(v) : cry565[v]; }
		else for (; w > 0; w--) *to++ = cry565[*f++];
		break;
	case 1: for (; w > 0; w--, f += 2) *to++ = rgb565(f[0] & 255, f[0] >> 8, f[1] & 255); break;
	case 2: for (; w > 0; w--) *to++ = rbg(*f++ >> 0); break;
	case 3: for (; w >= 2; w -= 2, f += 2, to += 2) { u32 v = f[0] | f[1] << 16;
			v = (v & 0xF800F800) | (v & 0x003F003F) << 5 | (v >> 6 & 0x001F001F); to[0] = v; to[1] = v >> 16; }
		if (w) *to = rbg(*f);
		break;
	}
}
static const s32 inverse[9] = { 0, 65536, 32768, 21846, 16384, 13108, 10923, 9363, 8192 };
void op_line(int vc) {
	int vdb = tom[0x46 >> 1], vde = tom[0x48 >> 1], vp = tom[0x3E >> 1] + 1, mode = tom[0x28 >> 1], pw = (mode >> 9 & 7) + 1;
	int end = vde > vp ? vp : vde;
	if (!vc) {
		screen_h = jag_pal ? 256 : 240;
		top_line = vdb < 16 || vdb > 160 ? 38 : vdb;
		int used = end - vdb; if (used > 0 && used < screen_h * 2 && vdb >= 16 && vdb <= 160) { top_line = vdb - (screen_h * 2 - used) / 2; if (top_line < 16) top_line = 16; }
		top_line &= ~1;
		static const u16 width[9] = { 0, 1409, 704, 469, 352, 281, 234, 201, 176 }; screen_w = width[pw]; if (screen_w > SCREEN_W) screen_w = SCREEN_W;
	}
	int row = (vc - top_line) >> 1, inside = vc >= vdb && vc < end;
	if (!(mode & 1)) inside = 0;
	if (!vc) later_not = 0;
	if (later_end && !(!later_new && inside && vc < later_end && vc > later_from && later_skip == screen_skip && later_list == (((u32)tom[0x22 >> 1] << 16 | tom[0x20 >> 1]) & 0xFFFFF8))) catch_up(vc > later_from ? vc : later_end);
	if (inside && !later_end && vc >= later_not && !op_each && !jag_booted) {
		const int vi = tom[0x4E >> 1]; int till = end; if (tom[0x70] & 1 && vi > vdb && vi < end) till = vi & ~1;          /* there the program makes a new list */
		if (till > vc + 8) plan(vc, till); else later_not = end;
	}
	if (later_end && later_skip) { if (vc + 2 >= later_end) catch_up(vc + 2); return; }
	const int seen = !screen_skip && row >= 0 && row < screen_h && vc >= top_line;
	u16 *const line_at = screen + row * SCREEN_W;
	if (inside) {
		const int kind = mode & 6, fill = mode & 0x80; const int m = kind == 6 ? 6 : mode & 0x100 ? 1 : 0;
		direct = 0; out = LBUF; out_w = SCREEN_W; colours = tom + 0x200;
		int start = (int)tom[0x38 >> 1] - 125; if (start > 1000 || tom[0x38 >> 1] == 0) start = 0; start = start < 0 ? -(-start * inverse[pw] >> 16) : start * inverse[pw] >> 16;
		if (seen && (kind == 0 || kind == 6) && jag_frames >= raw_until && start < screen_w && (start >= 0 || (row && screen_w - start <= SCREEN_W))) {
			if (m != direct_mode) set_mode(m);
			direct = 1; colours = pal565; out = line_at + start; out_w = screen_w - start;
			u16 *p = line_at; int n = start;
			if (start > 0) { u32 b = rgb565(tom[0x2A >> 1] & 255, tom[0x2A >> 1] >> 8, tom[0x2C >> 1] & 255); while (n--) *p++ = b; }
					if (fill) { u32 b = colour(tom[0x58 >> 1]); int k = out_w; p = out; if ((uintptr_t)p & 2) { *p++ = b; k--; } b |= b << 16; for (a32 *q = (a32 *)p, *e = q + ((k + 1) >> 1); q < e; q++) *q = b; }
			else if (row) memcpy(out, out - SCREEN_W, out_w * 2);
		}
		if (!direct && fill && !screen_skip) { u32 b = tom[0x58 >> 1]; b |= b << 16; for (a32 *p = (a32 *)LBUF, *e = p + SCREEN_W / 2; p < e; p++) *p = b; }
		const int side = vc / 2 & 1; if (later_any[side]) { if (!direct) for (int i = 0; i < SCREEN_W; i++) if (later_set[side][i]) LBUF[i] = later_line[side][i]; memset(later_set[side], 0, SCREEN_W); later_any[side] = 0; }
		if (later_end) planned(vc); else list(vc, 1);
		if (seen && !direct) show(row, pw);
	} else {
		if (mode & 1 && vc >= end && vde > vp) list(vc, 0);
		if (seen) { u32 b = rgb565(tom[0x2A >> 1] & 255, tom[0x2A >> 1] >> 8, tom[0x2C >> 1] & 255); for (int i = 0; i < screen_w; i++) line_at[i] = b; }
	}
}
void op_state(int load) {
	KEEP(line); KEEP(released); KEEP(top_line); KEEP(raw_until); KEEP(later_line); KEEP(later_set); KEEP(later_any); KEEP(screen_w); KEEP(screen_h);
	if (load) { later_end = 0; op_list_changed(); direct_mode = -1; }
}
