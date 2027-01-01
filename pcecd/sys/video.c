/* Picture: VDC (HuC6270), VCE (HuC6260) and the VPC of the SuperGrafx, line by line into texels of 16 bits.
 * The course of a line follows what is known from the PC Engine Fast core of Mednafen.
 * Part of the PC Engine CD emulator for the Dreamcast, GPL v3 or later. */
#include "pce.h"
Vdc vdc[2]; Vce vce; LineInfo line_info[LINES]; u16 *picture;

static u32 spread[256], spread_back[256];     /* a byte of one plane as eight nibbles; the left dot is the lowest nibble */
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
	for (int i = 0; i < 256; i++) { spread[i] = spread_back[i] = 0; for (int k = 0; k < 8; k++) if (i >> k & 1) { spread[i] |= 1u << (7 - k) * 4; spread_back[i] |= 1u << k * 4; } }
	vce.prio[0] = vce.prio[1] = 0x11;
	video_cells(); video_colors();
}
void video_state(void) { ST(vdc[0]); if (pce.sgx) ST(vdc[1]); ST(vce); }

/* ---- registers */
static void vdc_irq(void) { if ((vdc[0].status | vdc[1].status) & 0x3F) irq_set(IRQ1); else irq_clear(IRQ1); }
static const u8 step_of[4] = { 1, 32, 64, 128 };
static void copy_all(Vdc *v) {                /* VRAM to VRAM */
	u32 from = v->reg[16], to = v->reg[17], n = v->reg[18] + 1; const int f = v->reg[15] & 4 ? -1 : 1, t = v->reg[15] & 8 ? -1 : 1;
	while (n--) { if (to < 0x8000) v->vram[to] = from < 0x8000 ? v->vram[from] : 0, cell(v, to); from = (from + f) & 0xFFFF; to = (to + t) & 0xFFFF; }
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
		if (at < 0x8000) v->vram[at] = v->rlow | d << 8, cell(v, at);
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
/* the sprites of a line: 100 to 1FF is the colour, 8000 in front of the background, 0 nothing. to has room for 16 texels on both sides of the line and is empty, see clean() */
static u8 cover[2][PITCH / 8 + 8];            /* the cells of the background in this line that a sprite touches, from the third entry on */
static int sprites(int n, int l, int width, u16 *to) {
	Vdc *v = vdc + n;
	if (v->lists_old) make_lists(n);
	if (l < 0 || l >= 264) return 0;
	__typeof__(lists[0][0]) *p = &lists[n][l];
	if (p->over && v->reg[CR] & 2) { v->status |= 2; vdc_irq(); }
	if (!p->n) return 0;
	int any = 0, hit = 0; const int fine = v->reg[7] & 7;
	for (int i = 0; i < p->n; i++) {
		const int x = p->s[i].x, k = p->s[i].look;
		if (x <= -16 || x >= width) continue;
		const u16 *q = v->vram + p->s[i].cell % 0x8000; u32 a = q[0], b = q[16], c = q[32], d = q[48];
		if (k & 0x1800) { if (k & 0x1000) a = c, b = d; c = d = 0; }
		if (!(a | b | c | d)) continue;
		any = 1; { u8 *m = cover[n] + 2 + ((x + fine) >> 3); m[0] = m[1] = m[2] = 1; }
		const u32 *t = k & 0x200 ? spread_back : spread; const u32 look = 0x100 | (k & 15) << 4 | (k & 0x100 ? 0x8000 : 0);
		u32 left = t[a >> 8] | t[b >> 8] << 1 | t[c >> 8] << 2 | t[d >> 8] << 3, right = t[a & 255] | t[b & 255] << 1 | t[c & 255] << 2 | t[d & 255] << 3;
		if (k & 0x200) { u32 z = left; left = right; right = z; }
		u16 *o = to + x;
		for (int part = 0; part < 2; part++, left = right, o = to + x + 8)
			for (; left; left >>= 4, o++) if (left & 15) { if (!*o) *o = look | (left & 15) | (k & 0x400); else if (*o & 0x400) hit = 1; }
	}
	if (hit && v->reg[CR] & 1) { v->status |= 1; vdc_irq(); }
	return any;
}

static void clean(int n, int width, u16 *to) { memset(to - 16, 0, (width + 32) * 2); memset(cover[n], 0, (width >> 3) + 6); }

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

static void background(Vdc *v, int width, u16 *spr, u16 *out) {
	const Bg b = bg_start(v); const int fine = v->reg[7] & 7, special = (v->reg[9] & 3) == 3; int at = b.at;
	u16 *o = out - fine, *end = out + width; u16 *s = spr ? spr - fine : NULL; const u16 *all = vce.out; u8 *m = cover[0] + 2;
	for (; o < end; o += 8, at++) {
		u32 pal, c = bg_cell(&b, at, &pal);
		if (unlikely(special)) c = two_planes(v, c);
		const u16 *k = vce.bg + pal;
		if (s) {
			u16 *t = s; s += 8;
			if (*m++) {
				m[-1] = 0;
				for (int i = 0; i < 8; i++, c >>= 4) { u32 z = t[i]; t[i] = 0; o[i] = z && (z & 0x8000 || !(c & 15)) ? all[z & 0x1FF] : k[c & 15]; }
				continue;
			}
		}
		if (!c) { u32 z = k[0]; if (((uintptr_t)o & 3) == 0) { z |= z << 16; u32 *q = (u32 *)o; q[0] = z; q[1] = z; q[2] = z; q[3] = z; continue; } }
		o[0] = k[c & 15]; o[1] = k[c >> 4 & 15]; o[2] = k[c >> 8 & 15]; o[3] = k[c >> 12 & 15];
		o[4] = k[c >> 16 & 15]; o[5] = k[c >> 20 & 15]; o[6] = k[c >> 24 & 15]; o[7] = k[c >> 28];
	}
	if (s) { cover[0][0] = cover[0][1] = 0; memset(spr - 16, 0, 32); for (int i = 0; i < 4; i++, m++, s += 8) if (*m) *m = 0, memset(s, 0, 16); }      /* what stands beyond the ends */
}
/* for the SuperGrafx: numbers of colours, 0 where nothing is; 8000 marks sprites, as they count for the priority */
static void layer(Vdc *v, int width, const u16 *spr, u16 *out, u16 *front) {
	const int cr = v->reg[CR];
	if (cr & 0x80) {
		const Bg b = bg_start(v); const int fine = v->reg[7] & 7; int at = b.at; u16 *o = out - fine;
		for (; o < out + width; o += 8, at++) { u32 pal, c = two_planes(v, bg_cell(&b, at, &pal)); if (!c) { memset(o, 0, 16); continue; } for (int i = 0; i < 8; i++, c >>= 4) o[i] = c & 15 ? pal | (c & 15) : 0; }
	} else memset(out, 0, width * 2);
	(void)front;
	if (spr) for (int i = 0; i < width; i++) if (spr[i] && (spr[i] & 0x8000 || !out[i])) out[i] = 0x8000 | (spr[i] & 0x1FF);
}
static void two_layers(int width, const u16 *s0, const u16 *s1, int on0, int on1, u16 *to) {
	static u16 room[2][1024 + 48]; u16 *l0 = room[0] + 16, *l1 = room[1] + 16;
	if (on0) layer(vdc, width, s0, l0, NULL); if (on1) layer(vdc + 1, width, s1, l1, NULL);
	const u16 *all = vce.out;
	for (int x = 0, end; x < width; x = end) {     /* from one edge of a window to the next */
		const int w0 = vce.win[0] >= 0x40 ? vce.win[0] - 0x40 : 0, w1 = vce.win[1] >= 0x40 ? vce.win[1] - 0x40 : 0, in0 = x < w0, in1 = x < w1;
		end = width; if (in0 && w0 < end) end = w0; if (in1 && w1 < end) end = w1;
		const int k = in0 ? in1 ? 0 : 2 : in1 ? 1 : 3;           /* 0 both windows, 1 only the second, 2 only the first, 3 none */
		const int m = vce.prio[k >> 1] >> (k & 1) * 4 & 15, see0 = m & 1 && on0, see1 = m & 2 && on1, n = end - x;
		const u16 *a = l0 + x, *b = l1 + x; u16 *o = to + x;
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
static u16 sprite_room[2][1024 + 64];
static void draw_line(int row, int l, int width, int draw) {
	const int cr = vdc[0].reg[CR]; u16 *spr = sprite_room[0] + 24;
	int any = 0;
	const int visible = draw && row >= 0 && row < LINES;
	if (cr & 0x40 && (visible || cr & 3)) any = sprites(0, l, width, spr);
	if (!visible) {
		if (any) clean(0, width, spr);
		 if (pce.sgx && vdc[1].reg[CR] & 0x40 && vdc[1].reg[CR] & 3 && sprites(1, l, width, sprite_room[1] + 24)) clean(1, width, sprite_room[1] + 24); return; }
	u16 *to = LINE_AT(row);
	if (pce.sgx) {
		int any1 = vdc[1].reg[CR] & 0x40 ? sprites(1, vdc[1].rcr, width, sprite_room[1] + 24) : 0;
		two_layers(width, any ? spr : NULL, any1 ? sprite_room[1] + 24 : NULL, !vdc[0].burst, !vdc[1].burst, to);
		if (any) clean(0, width, spr); if (any1) clean(1, width, sprite_room[1] + 24);
	} else if (cr & 0x80) background(vdc, width, any ? spr : NULL, to);
	else {
		const u16 z = cr & 0x40 ? vce.out[0x100] : vce.out[0];
		if (any) { for (int i = 0; i < width; i++) to[i] = spr[i] ? vce.out[spr[i] & 0x1FF] : z; clean(0, width, spr); } else for (int i = 0; i < width; i++) to[i] = z;
	}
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
