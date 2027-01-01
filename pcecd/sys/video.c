/* Picture: VDC (HuC6270), VCE (HuC6260) and the VPC of the SuperGrafx, line by line into texels of 16 bits.
 * The course of a line follows what is known from the PC Engine Fast core of Mednafen.
 * Part of the PC Engine CD emulator for the Dreamcast, GPL v3 or later. */
#include "pce.h"
Vdc vdc[2]; Vce vce; LineInfo line_info[LINES]; u16 *picture;

static u32 spread[256], spread_back[256];     /* a byte of one plane as eight nibbles; the left dot is the lowest nibble */
static u8 mirror[256]; static u16 number[512];   /* number: instead of colours, 8000 and the number */
/* the rows of all cells as eight nibbles, always up to date */
static u32 cells[2][0x4000];
static inline void cell(Vdc *v, u32 at) {
	const u16 w = v->vram[at]; const u32 d = spread[w & 255] | spread[w >> 8] << 1; u32 *c = cells[v - vdc] + ((at >> 4) << 3) + (at & 7);
	*c = at & 8 ? (*c & 0x33333333) | d << 2 : (*c & 0xCCCCCCCC) | d;
}
void video_cells(void) { for (int n = 0; n < 2; n++) for (int i = 0; i < 0x8000; i++) cell(vdc + n, i); }
static struct { u8 n, zero; struct { s16 x; u16 cell, look; } s[16]; u8 over; } lists[2][264];     /* which sprites are on a line; look: colours, 100 in front, 200 from right to left, 400 number zero */

#define CR 5
#define HDS (v->reg[10] >> 8 & 0x7F)
#define HDW (v->reg[11] & 0x7F)
#define HDE (v->reg[11] >> 8 & 0x7F)
#define VSW (v->reg[12] & 0x1F)
#define VDS (v->reg[12] >> 8)
#define VDW (v->reg[13] & 0x1FF)
#define VCR (v->reg[14] & 0xFF)

static u16 to565(u32 c) { u32 g = c >> 6 & 7, r = c >> 3 & 7, b = c & 7; if (vce.ctl & 0x80) { g = (g * 150 + r * 77 + b * 29) >> 3; return (g >> 3) << 11 | (g >> 2) << 5 | g >> 3; }     /* without its colours */
	 return (r << 2 | r >> 1) << 11 | (g << 3 | g) << 5 | (b << 2 | b >> 1); }
static void color(int i) {
	u16 o = vce.out[i] = to565(vce.color[i]);
	if (i < 256) { if (i & 15) vce.bg[i] = o; else if (!i) for (int k = 0; k < 256; k += 16) vce.bg[k] = o; }
}
void video_colors(void) { for (int i = 0; i < 512; i++) color(i); vdc[0].lists_old = vdc[1].lists_old = 1; }
void video_reset(void) {
	memset(vdc, 0, sizeof vdc); memset(&vce, 0, sizeof vce);
	for (int i = 0; i < 256; i++) { spread[i] = spread_back[i] = 0; for (int k = 0; k < 8; k++) if (i >> k & 1) { spread[i] |= 1u << (7 - k) * 4; spread_back[i] |= 1u << k * 4; } mirror[i] = 0; for (int k = 0; k < 8; k++) if (i >> k & 1) mirror[i] |= 128 >> k; }
	for (int i = 0; i < 512; i++) number[i] = 0x8000 | i;
	vce.prio[0] = vce.prio[1] = 0x11;
	video_cells(); video_colors();
}
void video_state(void) { ST(vdc[0]); if (pce.sgx) ST(vdc[1]); ST(vce); }

/* ---- registers */
static void vdc_irq(void) { if ((vdc[0].status | vdc[1].status) & 0x3F) irq_set(IRQ1); else irq_clear(IRQ1); }
static const u8 step_of[4] = { 1, 32, 64, 128 };
static void copy_all(Vdc *v) {                /* VRAM to VRAM */
	u32 from = v->reg[16], to = v->reg[17], n = v->reg[18] + 1; const int f = v->reg[15] & 4 ? -1 : 1, t = v->reg[15] & 8 ? -1 : 1;
	while (n--) { const u16 w = from < 0x8000 ? v->vram[from] : 0; if (to < 0x8000 && v->vram[to] != w) v->vram[to] = w, cell(v, to); from = (from + f) & 0xFFFF; to = (to + t) & 0xFFFF; }
	v->reg[16] = from; v->reg[17] = to; v->reg[18] = 0xFFFF;
	v->dma = 0;
	if (v->reg[15] & 2) { v->status |= 0x10; vdc_irq(); }
}
u8 vdc_read(int n, int a) {
	Vdc *v = vdc + n; u8 r;
	switch (a) {
	case 0: r = v->status | (v->dma ? 0x40 : 0); v->status = 0; vdc_irq(); return r;
	case 2: return v->rbuf;
	case 3: r = v->rbuf >> 8;
		if (v->sel == 2) { v->reg[1] += step_of[v->reg[CR] >> 11 & 3]; v->rbuf = v->reg[1] < 0x8000 ? v->vram[v->reg[1]] : 0; }
		return r;
	}
	return 0;
}
void vdc_write(int n, int a, u8 d) {
	Vdc *v = vdc + n;
	if (a == 0) { v->sel = d & 31; return; }
	if (a < 2) return;
	const int hi = a & 1, s = v->sel;
	if (s == 2) {
		if (!hi) { v->rlow = d; return; }
		u32 at = v->reg[0];
		const u16 w = v->rlow | d << 8;
		if (at < 0x8000 && v->vram[at] != w) v->vram[at] = w, cell(v, at);      /* much of what is written is there already */
		v->reg[0] = at + step_of[v->reg[CR] >> 11 & 3];
		return;
	}
	if (s > 19) return;
	if (hi) v->reg[s] = (v->reg[s] & 0xFF) | d << 8; else v->reg[s] = (v->reg[s] & 0xFF00) | d;
	switch (s) {
	case 1: if (hi) v->rbuf = v->reg[1] < 0x8000 ? v->vram[v->reg[1]] : 0; break;
	case 6: v->reg[6] &= 0x3FF; break;
	case 7: v->reg[7] &= 0x3FF; break;
	case 8: v->reg[8] &= 0x1FF; v->yoff = v->reg[8]; break;
	case 18: if (hi) v->dma = 1; break;
	case 19: v->sat_pending = 1; break;
	}
}
u8 vce_read(int a) {
	u8 r = 0xFF;
	if (a == 4) r = vce.color[vce.at];
	else if (a == 5) { r = vce.color[vce.at] >> 8 | 0xFE; vce.at = (vce.at + 1) & 511; }
	return r;
}
void vce_write(int a, u8 d) {
	switch (a) {
	case 0: { const u8 was = vce.ctl; vce.ctl = d; if ((was ^ d) & 0x80) video_colors(); break; }
	case 2: vce.at = (vce.at & 0x100) | d; break;
	case 3: vce.at = (vce.at & 0xFF) | (d & 1) << 8; break;
	case 4: vce.color[vce.at] = (vce.color[vce.at] & 0x100) | d; color(vce.at); break;
	case 5: vce.color[vce.at] = (vce.color[vce.at] & 0xFF) | (d & 1) << 8; color(vce.at); vce.at = (vce.at + 1) & 511; break;
	}
}

/* ---- sprites. Once a picture it is worked out which of them are on which line */
static void make_lists(int n) {
	Vdc *v = vdc + n; v->lists_old = 0;
	for (int i = 0; i < 264; i++) lists[n][i].n = lists[n][i].over = lists[n][i].zero = 0;
	const int two = (v->reg[9] >> 2 & 3) == 1;
	for (int i = 0; i < 64; i++) {
		const u16 *s = v->sat + i * 4;
		int y = (s[0] & 0x3FF) - 64, x = (s[1] & 0x3FF) - 32, at = s[3], cell = s[2] >> 1 & 0x3FF, w = at >> 8 & 1, h = at >> 12 & 3;
		h = h == 0 ? 16 : h == 1 ? 32 : 64;
		if (y <= -h || y >= 264) continue;
		if (w) cell &= ~1;
		if (h == 32) cell &= ~2; else if (h == 64) cell &= ~6;
		u16 look = (at & 15) | (at & 0x80 ? 0x100 : 0) | (at & 0x800 ? 0x200 : 0) | (i ? 0 : 0x400) | (two ? (s[2] & 1 ? 0x1000 : 0x800) : 0);
		for (int l = y < 0 ? 0 : y; l < y + h && l < 264; l++) {
			int r = l - y; if (at & 0x8000) r = h - 1 - r;
			const int k = cell + (r >> 4) * 2;
			for (int j = 0; j <= w; j++) {
				__typeof__(lists[0][0]) *p = &lists[n][l];
				if (p->n == 16) { p->over = 1; break; }
				p->s[p->n].x = x + j * 16; p->s[p->n].cell = (k + (at & 0x800 ? w - j : j)) * 64 + (r & 15); p->s[p->n++].look = look;
			}
		}
	}
}
/* the sprites of a line over the background that is there already, those with the lowest number first. Masks of 16 dots say what is
 * covered and where the background hides one. all: the colours; to: NULL only looks for what the program is told, collisions and too many sprites */
static u32 bg_mask(const Vdc *v, int x) {     /* 16 dots of the background from x on, the highest bit is the left one: is there something? */
	static const u8 wide[4] = { 32, 64, 128, 128 };
	const int mwr = v->reg[9], w = wide[mwr >> 4 & 3], h = mwr & 0x40 ? 64 : 32, y = v->yoff & (h * 8 - 1), at = x + v->reg[7]; u32 r = 0;
	const u16 *row = v->vram + (y >> 3) * w, *dots = v->vram + (y & 7);
	for (int i = 0; i < 3; i++) {
		const u32 e = row[((at >> 3) + i) & (w - 1)]; r <<= 8;
		if (e & 0x800) continue;
		const u16 *q = dots + (e & 0x7FF) * 16; const u32 m = (mwr & 3) != 3 ? q[0] | q[8] : mwr & 0x80 ? q[8] : q[0];
		r |= (m | m >> 8) & 255;
	}
	return r >> (8 - (at & 7)) & 0xFFFF;
}
static inline __attribute__((always_inline)) void dots8(u16 *o, u32 c, u32 m, const u16 *k) {   /* eight dots, m says which */
	if (m == 255) {
		o[0] = k[c & 15]; o[1] = k[c >> 4 & 15]; o[2] = k[c >> 8 & 15]; o[3] = k[c >> 12 & 15];
		o[4] = k[c >> 16 & 15]; o[5] = k[c >> 20 & 15]; o[6] = k[c >> 24 & 15]; o[7] = k[c >> 28];
	} else for (; m; m = m << 1 & 255, c >>= 4, o++) if (m & 128) *o = k[c & 15];
}
static void sprites(int n, int l, int width, u16 *to, const u16 *all) {
	Vdc *v = vdc + n;
	if (v->lists_old) make_lists(n);
	if (l < 0 || l >= 264) return;
	const __typeof__(lists[0][0]) *p = &lists[n][l]; const int cr = v->reg[CR];
	if (p->over && cr & 2) { v->status |= 2; vdc_irq(); }
	if (!p->n) return;
	u16 taken[PITCH / 16 + 4], zero[PITCH / 16 + 4]; int hit = 0; const int look_zero = cr & 1 && p->s[0].look & 0x400;
	if (!to && !look_zero) return;
	memset(taken, 0, (width >> 3) + 6); taken[0] = 0xFFFF; taken[(width >> 4) + 1] = width & 8 ? 0xFF : 0xFFFF; taken[(width >> 4) + 2] = 0xFFFF;
	if (look_zero) memset(zero, 0, (width >> 3) + 6);
	for (int i = 0; i < p->n; i++) {
		const int x = p->s[i].x, k = p->s[i].look;
		if (x <= -16 || x >= width) continue;
		const u16 *q = v->vram + p->s[i].cell % 0x8000; u32 a = q[0], b = q[16], c = q[32], d = q[48];
		if (k & 0x1800) { if (k & 0x1000) a = c, b = d; c = d = 0; }
		u32 m = a | b | c | d;
		if (!m) continue;
		if (k & 0x200) m = mirror[m & 255] << 8 | mirror[m >> 8];
		const int s = 16 - (x & 15), at = (x + 16) >> 4; const u32 wide = m << s;
		if (look_zero) { if (k & 0x400) { zero[at] |= wide >> 16; zero[at + 1] |= wide; } else if ((zero[at] << 16 | zero[at + 1]) & wide) hit = 1; }
		const u32 was = (u32)taken[at] << 16 | taken[at + 1], now = was | wide;
		if (now == was) continue;
		taken[at] = now >> 16; taken[at + 1] = now;
		if (!to) continue;
		m = (now ^ was) >> s;
		if (!(k & 0x100) && cr & 0x80) { m &= ~bg_mask(v, x); if (!m) continue; }
		const u32 *t = k & 0x200 ? spread_back : spread; const u16 *z = all + (0x100 | (k & 15) << 4); const int sl = k & 0x200 ? 0 : 8, sr = 8 - sl;
		if (m >> 8) dots8(to + x, t[a >> sl & 255] | t[b >> sl & 255] << 1 | t[c >> sl & 255] << 2 | t[d >> sl & 255] << 3, m >> 8, z);
		if (m & 255) dots8(to + x + 8, t[a >> sr & 255] | t[b >> sr & 255] << 1 | t[c >> sr & 255] << 2 | t[d >> sr & 255] << 3, m & 255, z);
	}
	if (hit) { v->status |= 1; vdc_irq(); }
}

/* ---- the background of a line, as colours or as numbers of colours */
typedef struct { const u16 *row; const u32 *cells; int at, mask; } Bg;
static inline Bg bg_start(Vdc *v) {
	static const u8 wide[4] = { 32, 64, 128, 128 };
	const int mwr = v->reg[9], w = wide[mwr >> 4 & 3], h = mwr & 0x40 ? 64 : 32, y = v->yoff & (h * 8 - 1);
	Bg b = { v->vram + (y >> 3) * w, cells[v - vdc] + (y & 7), v->reg[7] >> 3 & (w - 1), w - 1 };
	return b;
}
static inline u32 bg_cell(const Bg *b, int at, u32 *pal) {
	const u32 e = b->row[at & b->mask];
	*pal = e >> 8 & 0xF0; if (unlikely(e & 0x800)) return 0;      /* behind the end of the memory */
	return b->cells[(e & 0x7FF) * 8];
}
/* 4 clocks for a cell leave time for two planes only, which two is in MWR */
static u32 two_planes(Vdc *v, u32 c) { if ((v->reg[9] & 3) != 3) return c; return v->reg[9] & 0x80 ? c >> 2 & 0x33333333 : c & 0x33333333; }

static void background(Vdc *v, int width, u16 *out) {
	const Bg b = bg_start(v); const int special = (v->reg[9] & 3) == 3; int at = b.at;
	u16 *o = out - (v->reg[7] & 7), *end = out + width; const int odd = (uintptr_t)o & 2;
	for (; o < end; o += 8, at++) {
		u32 pal, c = bg_cell(&b, at, &pal);
		if (unlikely(special)) c = two_planes(v, c);
		const u16 *k = vce.bg + pal;
		if (!c) {
			u32 z = k[0], *q = (u32 *)o; z |= z << 16;
			if (odd) { o[0] = o[7] = z; q = (u32 *)(o + 1); } else q[3] = z;
			q[0] = z; q[1] = z; q[2] = z; continue;
		}
		dots8(o, c, 255, k);
	}
}
static void background_over(Vdc *v, int width, u16 *out) {     /* only where something is */
	const Bg b = bg_start(v); int at = b.at; u16 *o = out - (v->reg[7] & 7), *end = out + width;
	for (; o < end; o += 8, at++) {
		u32 pal, c = two_planes(v, bg_cell(&b, at, &pal)); const u16 *k = vce.bg + pal;
		if (!c) continue;
		if (((c | c >> 1 | c >> 2 | c >> 3) & 0x11111111) == 0x11111111) dots8(o, c, 255, k);
		else for (u16 *e = o; c; c >>= 4, e++) if (c & 15) *e = k[c & 15];
	}
}
static void fill(u16 *to, int width, u16 z) { for (int i = 0; i < width; i++) to[i] = z; }
#define SPRITES(n) (vdc[n].reg[CR] & 0x40)
/* for the SuperGrafx: numbers of colours, 0 where nothing is; 8000 marks sprites, as they count for the priority */
static void layer(int n, int width, int l, u16 *out) {
	Vdc *v = vdc + n;
	if (v->reg[CR] & 0x80) {
		const Bg b = bg_start(v); int at = b.at; u16 *o = out - (v->reg[7] & 7);
		for (; o < out + width; o += 8, at++) { u32 pal, c = two_planes(v, bg_cell(&b, at, &pal)); if (!c) { memset(o, 0, 16); continue; } for (int i = 0; i < 8; i++, c >>= 4) o[i] = c & 15 ? pal | (c & 15) : 0; }
	} else memset(out, 0, width * 2);
	if (SPRITES(n)) sprites(n, l, width, out, number);
}
/* each pair of layers is drawn from behind to the front. Windows and the rare order with sprites behind the other background: dot by dot */
static void two_layers(int width, int l0, int l1, int on0, int on1, u16 *to) {
	const u16 *all = vce.out; const int w0 = vce.win[0] >= 0x40 ? vce.win[0] - 0x40 : 0, w1 = vce.win[1] >= 0x40 ? vce.win[1] - 0x40 : 0;
	const int first = w0 > 0 ? w1 > 0 ? 0 : 2 : w1 > 0 ? 1 : 3, m = vce.prio[first >> 1] >> (first & 1) * 4 & 15;       /* 0 both windows, 1 only the second, 2 only the first, 3 none */
	if ((w0 <= 0 || w0 >= width) && (w1 <= 0 || w1 >= width) && ((m & 3) != 3 || !on0 || !on1 || m >> 2 != 2)) {
		const int see0 = m & 1 && on0, see1 = m & 2 && on1, sprites_up = see0 && see1 && m >> 2 == 1; int there = 0;
		if (see1) {
			if (vdc[1].reg[CR] & 0x80) background(vdc + 1, width, to); else fill(to, width, all[0]);
			there = 1; if (SPRITES(1) && !sprites_up) sprites(1, l1, width, to, all);
		}
		if (see0) {
			if (vdc[0].reg[CR] & 0x80) { if (there) background_over(vdc, width, to); else background(vdc, width, to); } else if (!there) fill(to, width, all[0]);
			there = 1; if (sprites_up && SPRITES(1)) sprites(1, l1, width, to, all);
			if (SPRITES(0)) sprites(0, l0, width, to, all);
		}
		if (!there) fill(to, width, all[0]);
		if (!see0 && SPRITES(0)) sprites(0, l0, width, NULL, all);
		if (!see1 && SPRITES(1)) sprites(1, l1, width, NULL, all);
		return;
	}
	static u16 room[2][1024 + 48]; u16 *a0 = room[0] + 16, *a1 = room[1] + 16;
	if (on0) layer(0, width, l0, a0); else if (SPRITES(0)) sprites(0, l0, width, NULL, all);
	if (on1) layer(1, width, l1, a1); else if (SPRITES(1)) sprites(1, l1, width, NULL, all);
	for (int x = 0, end; x < width; x = end) {     /* from one edge of a window to the next */
		const int in0 = x < w0, in1 = x < w1;
		end = width; if (in0 && w0 < end) end = w0; if (in1 && w1 < end) end = w1;
		const int k = in0 ? in1 ? 0 : 2 : in1 ? 1 : 3, m = vce.prio[k >> 1] >> (k & 1) * 4 & 15, see0 = m & 1 && on0, see1 = m & 2 && on1, n = end - x;
		const u16 *a = a0 + x, *b = a1 + x; u16 *o = to + x;
		if (!see0 || !see1) {
			if (!see0) a = b;
			if (see0 || see1) for (int i = 0; i < n; i++) o[i] = all[a[i] & 0x1FF]; else for (int i = 0; i < n; i++) o[i] = all[0];
		} else if (m >> 2 == 1) for (int i = 0; i < n; i++) { u32 p = a[i], q = b[i]; if (!p || (q & 0x8000 && !(p & 0x8000))) p = q; o[i] = all[p & 0x1FF]; }      /* sprites of the second in front of the background of the first */
		else if (m >> 2 == 2) for (int i = 0; i < n; i++) { u32 p = a[i], q = b[i]; if (!p || (p & 0x8000 && q && !(q & 0x8000))) p = q; o[i] = all[p & 0x1FF]; } /* sprites of the first behind the background of the second */
		else for (int i = 0; i < n; i++) { u32 p = a[i]; if (!p) p = b[i]; o[i] = all[p & 0x1FF]; }
	}
}

#ifdef DREAMCAST
#define LINE_AT(row) (picture + 8)                /* only this line, line_out() takes it to the texture memory */
#else
#define LINE_AT(row) (picture + (row) * PITCH + 8) /* the background may write 7 texels before it */
#define line_out(row, width)
#endif
static void draw_line(int row, int l, int width, int draw) {
	const int cr = vdc[0].reg[CR];
	if (!draw || row < 0 || row >= LINES) { for (int n = 0; n <= pce.sgx; n++) if (SPRITES(n) && vdc[n].reg[CR] & 3) sprites(n, n ? vdc[1].rcr : l, width, NULL, NULL); return; }
	u16 *to = LINE_AT(row);
	if (pce.sgx) { two_layers(width, l, vdc[1].rcr, !vdc[0].burst, !vdc[1].burst, to); return; }
	if (cr & 0x80) background(vdc, width, to); else fill(to, width, cr & 0x40 ? vce.out[0x100] : vce.out[0]);
	if (cr & 0x40) sprites(0, l, width, to, vce.out);
}

/* ---- a picture: 263 or 262 lines */
static void empty_line(int row) {
#ifndef DREAMCAST
	u16 *to = LINE_AT(row), z = vce.out[0x100]; for (int i = 0; i < 256; i++) to[i] = z;
#endif
	line_info[row].width = 256; line_info[row].left = 0; line_info[row].clock = 0; line_info[row].used = 0; }
void video_frame(int draw) {
	static const s16 whole[4] = { 342, 455, 683, 683 };
	const int all = vce.ctl & 4 ? 263 : 262, chips = pce.sgx ? 2 : 1;
	/* the picture begins with the vertical pulse, the first line that a television shows is number 14 */
	int first[2], last[2];
	for (int n = 0; n < chips; n++) { Vdc *v = vdc + n; v->count = 0; first[n] = VDS + VSW; last[n] = first[n] + VDW + 1; if (last[n] > 261) last[n] = 261; v->burst = !(v->reg[CR] & 0xC0); }
	for (int line = 0; line < all; line++) {
		int blank = 0;
		for (int n = 0; n < chips; n++) {
			Vdc *v = vdc + n;
			if (v->count == first[n]) { v->burst = !(v->reg[CR] & 0xC0); v->rcr = 0; }
			const int shown = !v->burst && v->count >= first[n] && v->count < last[n];
			if (!shown && v->dma) copy_all(v);
			if (v->count == last[n]) {
				blank |= 1 << n;
				if (v->sat_pending || v->reg[15] & 0x10) {
					v->sat_pending = 0; v->sat_wait = 2;
					for (int i = 0; i < 256; i++) { u32 a = (v->reg[19] + i) & 0xFFFF; if (a < 0x8000 && v->sat[i] != v->vram[a]) v->sat[i] = v->vram[a], v->lists_old = 1; }
				}
			}
			if (v->rcr == (int)v->reg[6] - 0x40 && v->reg[CR] & 4) { v->status |= 4; vdc_irq(); }
		}
		/* until the picture starts in this line the program can still set where it is scrolled to */
		Vdc *v = vdc; const int clk = vce.ctl & 3; int lead = ((HDS + HDW + 1 + HDE + 2) & ~1) - (HDW + 1); lead = lead * 8 - 2;
		lead = clk == 0 ? 4 * lead / 3 : clk == 1 ? lead : 2 * lead / 3; if (lead < 0) lead = 0; if (lead > LINE - 10) lead = LINE - 10;
		cpu_run(lead);
		const int row = line - 14; int width = (HDW + 1) * 8;
		int show = 0;
		for (int n = 0; n < chips; n++) {
			v = vdc + n;
			if (v->count >= first[n] && v->count < last[n] && !v->burst) { v->yoff = v->count == first[n] ? v->reg[8] : v->yoff + 1; show |= 1 << n; }
		}
		if (show && width > 0) {
			v = vdc; if (width > PITCH - 24) width = PITCH - 24;
			draw_line(row, vdc[0].rcr, width, draw);
			if (draw && row >= 0 && row < LINES) {
				line_info[row].width = width; line_info[row].clock = clk; line_info[row].used = 1;
				/* where a television shows it: the start in dots, from the middle of the line */
				line_info[row].left = (HDS + 1) * 8 - (whole[clk] - width) / 2; line_out(row, width);
			}
		} else if (draw && row >= 0 && row < LINES) empty_line(row);
		for (int n = 0; n < chips; n++) if (blank >> n & 1 && vdc[n].reg[CR] & 8) vdc[n].status |= 0x20;
		cpu_run(2);
		if ((vdc[0].status | vdc[1].status) & 0x20) vdc_irq();
		cpu_run(LINE - lead - 2);
		if (pce.cd) cdu_line();
		for (int n = 0; n < chips; n++) {
			v = vdc + n; v->rcr++; v->count++;
			if (v->sat_wait && !--v->sat_wait && v->reg[15] & 1) { v->status |= 8; vdc_irq(); }
			if (v->count == VDS + VSW + VDW + VCR + 3) v->count = 0;
		}
	}
}
