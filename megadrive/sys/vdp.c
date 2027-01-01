/* The picture chip of the Mega Drive. Makes one line after the other. (c) 2026 Pascal Papara, GPL v2 or later */
#include <string.h>
#include "md.h"
#include "state.h"
Vdp vdp; Picture picture;
#ifndef POLL
#define POLL 1                                   /* 0: loops that wait for the status run as they are */
#endif
#define R(n) vdp.reg[n]
#define H40 (R(12) & 1)
#define HILITE (R(12) & 8)
#define DOUBLE ((R(12) & 6) == 6)

/* A line is left as it is when nothing has changed since it was drawn: `touch` goes on with every change of the memory or a register */
static u32 touch = 1, seen_at[240]; static u8 seen[240];
#ifndef REDRAW
#define REDRAW 0                                 /* 1: every line is drawn every time */
#endif
static void nothing(void);
void vdp_reset(void) { memset(&vdp, 0, sizeof vdp); nothing(); vdp.status = 0x3400; vdp.lines = 224; vdp.total = md.pal ? 313 : 262; R(15) = 2; }

/* ---- the 68000 */
void vdp_irq(void) {
	int l = vdp.vint_pending && R(1) & 0x20 ? 6 : vdp.hint_pending && R(0) & 0x10 ? 4 : 0;
	if (cpu_main.IRQLine != l) m68k_irq(&cpu_main, l);
}
s32 vdp_ack(s32 level) {
	if (level == 6) { vdp.vint_pending = 0; vdp.status &= ~0x80; } else vdp.hint_pending = 0;
	cpu_main.IRQLine = vdp.vint_pending && R(1) & 0x20 ? 6 : vdp.hint_pending && R(0) & 0x10 ? 4 : 0;
	return C68K_INT_ACK_AUTOVECTOR;
}
static inline u32 sat_base(void) { return (R(5) & (H40 ? 0x7E : 0x7F)) << 9; }
/* Four pixels are handled at once, as one word. Each has its colour in bits 0..5, and bit 6 for a cell in front. Before the layers
 * are put together the low four bits tell whether there is something at all. `dots` has the whole memory in this form. */
static u32 dots[0x8000] __attribute__((aligned(32))); static u16 ex[256];      /* two pixels */
static void tables(void) { for (int i = 0; i < 256; i++) ex[i] = i >> 4 | (i & 15) << 8; }
static void nothing(void) { touch++; tables(); memset(dots, 0, sizeof dots); }
static inline u32 dots_of(u32 w) { return ex[w >> 8] | ex[w & 255] << 16; }
static inline u32 turned(u32 v) { return __builtin_bswap32(v); }
static inline void vram_word(u32 a, u32 v) {          /* a: address of a word */
	a &= 0xFFFF; u32 s = (a & 0xFFFE) - sat_base();
	if (s < 640 && vdp.sat[s >> 1] != (u16)v) { vdp.sat[s >> 1] = v; vdp.sat_new = 1; touch++; }
	if (vdp.vram[a >> 1] != (u16)v) { vdp.vram[a >> 1] = v; dots[a >> 1] = dots_of(v & 0xFFFF); touch++; }
}
static inline void vram_byte(u32 a, u32 v) {
	u16 w = vdp.vram[a >> 1 & 0x7FFF];
	vram_word(a & 0xFFFE, a & 1 ? (w & 0xFF00) | (v & 255) : (w & 255) | v << 8);
}
static void data_word(u32 v) {
	switch (vdp.code & 15) {
	case 1: vram_word(vdp.addr, vdp.addr & 1 ? (v >> 8 | v << 8) & 0xFFFF : v); break;
	case 3: { u16 *p = vdp.cram + (vdp.addr >> 1 & 63); v &= 0xEEE; if (*p != v) { *p = v; vdp.change++; } break; }
	case 5: { u16 *p = vdp.vsram + (vdp.addr >> 1 & 63); v &= 0x7FF; if (*p != v) { *p = v; vdp.vs_new = 1; touch++; } break; }
	}
	vdp.addr += R(15);
}
static int blank_now(void) { return vdp.line >= vdp.lines || !(R(1) & 0x40); }
static int dma_cycles(int n, int bytes) {        /* n accesses of the memory of the chip */
	int slots = blank_now() ? (H40 ? 205 : 167) : (H40 ? 18 : 16);
	return (int)((s64)n * bytes * 488 / slots);
}
/* words from memory to the picture memory, if there is nothing special about it */
static int words_in(const u8 *p, u32 src, int len) {
	if (!p || (vdp.code & 15) != 1 || vdp.addr & 1 || R(15) != 2 || (src & 0xFFFF) + len * 2 > 0x10000 || vdp.addr + len * 2 > 0x10000 ||
		(vdp.addr + len * 2 > sat_base() && vdp.addr < sat_base() + 640)) return 0;
	const u16 *f = (u16 *)(p + (src & 0xFFFE)); u16 *t = vdp.vram + (vdp.addr >> 1); u32 *o = dots + (vdp.addr >> 1);
	u32 other = 0; for (int i = 0; i < len; i++) { u32 w = f[i]; other |= t[i] ^ w; t[i] = w; o[i] = dots_of(w); }
	if (other) touch++;
	vdp.addr += len * 2; return 1;
}
void vdp_words(u32 src, int len) { for (; len > 0; len--, src += 2) if (words_in(cpu_main.map[src >> 16 & 255].rd, src, len)) return; else vdp_write(0, m68k_read16(&cpu_main, src)); }
static void dma(void) {
	int len = R(19) | R(20) << 8, mode = R(23) >> 6, v = (vdp.code & 15) == 1; if (!len) len = 0x10000;
	if (mode < 2) {
		u32 src = (R(21) | R(22) << 8 | (R(23) & 0x7F) << 16) << 1; int cost = dma_cycles(len, v ? 2 : 1);
		if (md.kind & MD_CD && src >= 0x200000 && src < 0x240000) src -= 2;      /* its word RAM answers one word late */
		u8 *p = cpu_main.map[src >> 16].rd;
		if (words_in(p, src, len)) src += len * 2;
		else for (int i = 0; i < len; i++) {
			data_word(p ? *(u16 *)(p + (src & 0xFFFE)) : vdp_dma_word(src));
			src = (src & 0xFE0000) | ((src + 2) & 0x1FFFF);
			if (!(src & 0xFFFF)) p = cpu_main.map[src >> 16].rd;
		}
		m68k_take(&cpu_main, cost);
		src >>= 1; R(21) = src; R(22) = src >> 8;
	} else if (mode == 3) {
		u32 src = R(21) | R(22) << 8;
		for (int i = 0; i < len; i++) { u16 w = vdp.vram[src >> 1 & 0x7FFF]; vram_byte(vdp.addr, src & 1 ? w & 255 : w >> 8); src++; vdp.addr += R(15); }
		R(21) = src; R(22) = src >> 8; vdp.busy_until = md_now() + dma_cycles(len, 2);
	} else { vdp.fill = 1; return; }
	R(19) = R(20) = 0; vdp.code &= ~0x20;
}
static void control(u32 v) {
	if (!vdp.pending) {
		if ((v & 0xC000) == 0x8000) {
			int r = v >> 8 & 31; if (r > 23 || (r > 10 && !(R(1) & 4))) return;
			static const u8 seen_bits[32] = { 0x20, 0x48, [2 ... 9] = 255, [11 ... 14] = 255, [16 ... 18] = 255 };      /* what matters for the picture */
			if ((R(r) ^ v) & seen_bits[r]) touch++;
			R(r) = v; vdp.code &= 0x3C;
			if (r == 0 || r == 1) vdp_irq();
			if (r == 7) vdp.change++; if (r == 5 || r == 12) vdp.sat_new = 1;
			return;
		}
		vdp.pending = 1; vdp.addr = (vdp.addr & 0xC000) | (v & 0x3FFF); vdp.code = (vdp.code & 0x3C) | v >> 14; return;
	}
	vdp.pending = 0; vdp.addr = (vdp.addr & 0x3FFF) | v << 14; vdp.code = (vdp.code & 3) | (v >> 2 & 0x3C);
	if (vdp.code & 0x20 && R(1) & 0x10) dma();
}
static u32 hv(void) {
	int at = md_now() - md.line_start; if (at < 0) at = 0; if (at > 487) at = 487;
	int h, v = vdp.line;
	if (H40) { h = at * 420 / 976; h = (h + 0) & 0x1FF; if (h > 0xB6) h += 0xE4 - 0xB7; }
	else { h = at * 342 / 976; if (h > 0x93) h += 0xE9 - 0x94; }
	if (!md.pal) { if (v > 0xEA) v -= 6; } else if (v > (vdp.lines == 240 ? 0x10A : 0x102)) v -= 56;
	if (R(12) & 2) v = (v << 1 & 0xFE) | (v >> 7 & 1);
	return (v & 255) << 8 | (h & 255);
}
u32 vdp_read(u32 a) {
	u32 v;
	switch (a & 0x1C) {
	case 0:
		vdp.pending = 0;
		switch (vdp.code & 15) {
		case 0: v = vdp.vram[vdp.addr >> 1 & 0x7FFF]; break;
		case 8: v = vdp.cram[vdp.addr >> 1 & 63]; break;
		case 4: v = vdp.vsram[vdp.addr >> 1 & 63]; break;
		default: v = 0;
		}
		vdp.addr += R(15); return v;
	case 4: {
		static int last, by, times; static u32 was;       /* a loop that asks for nothing else: on to the moment when the answer changes */
		vdp.pending = 0; v = vdp.status & ~0x20E; int now = md_now(), at = now - md.line_start;
		if (vdp.line >= vdp.lines || !(R(1) & 0x40)) v |= 8;
		if (at < 0 || at > 400) v |= 4;
		if (vdp.busy_until > now) v |= 2;
		v |= 0x200 | md.pal | (vdp.odd && R(12) & 2 ? 16 : 0); vdp.status &= ~0x60;
		/* dull: this loop went on when only the bit for the end of the line had changed, so it is not waiting for that */
		static int dull, line; int d = now - last; if (line != vdp.line) { line = vdp.line; if (d > -100 && d < 200 && times) d = by; }
		if (d == by && d > 0 && d < 80 && !((v ^ was) & ~4)) {
			if (v != was) { if (dull < 8) dull++; }
			if (++times > 2 && POLL) {
				int to = dull < 8 && at < 400 ? md.line_start + 401 : md.line_start + md.cycles, n; if (v & 2 && vdp.busy_until < to) to = vdp.busy_until;
				n = (to - now + (to == md.line_start + md.cycles ? by - 1 : 0)) / by * by; if (n > 0) { m68k_take(&cpu_main, n); now += n; }
			}
		} else { times = 0; if (d != by) dull = 0; by = d; }
		was = v;
		last = now; return v; }
	case 8: case 12: return hv();
	}
	return 0xFFFF;
}
void vdp_write(u32 a, u32 v) {
	switch (a & 0x1C) {
	case 0:
		vdp.pending = 0;
		if (vdp.fill) {
			int len = R(19) | R(20) << 8, b = v >> 8; if (!len) len = 0x10000;
			vdp.fill = 0; data_word(v);
			if ((vdp.code & 15) == 1) for (int i = 0; i < len; i++) { vram_byte(vdp.addr ^ 1, b); vdp.addr += R(15); }
			else for (int i = 0; i < len; i++) data_word(v);
			vdp.busy_until = md_now() + dma_cycles(len, 1); R(19) = R(20) = 0; vdp.code &= ~0x20; return;
		}
		data_word(v); break;
	case 4: control(v); break;
	case 16: case 20: psg_write(v & 255); break;
	}
}

/* ---- the picture */
void vdp_begin(void) {
	vdp.lines = R(1) & 8 && md.pal ? 240 : 224; vdp.odd ^= 1;
	picture.sets = 0; picture.lines = vdp.lines; vdp.change++;
	picture.drawn = !md.skip; vdp.sat_new = 1; if (DOUBLE || REDRAW) touch++;
	static int overlay, lines; if (overlay != picture.overlay || lines != vdp.lines) { overlay = picture.overlay; lines = vdp.lines; touch++; }
}
static const u32 tone[8] = { 0, 0x10101010, 0x20202020, 0x30303030, 0x40404040, 0x50505050, 0x60606060, 0x70707070 };
#define FULL(m) ((m) | ((m) - ((m) >> 7)))      /* bytes 80 become FF */
#define SOME(v) ((((v) & 0x0F0F0F0F) + 0x7F7F7F7F) & 0x80808080)
static inline const u32 *cell_row(u32 name, int fy, int dbl) {
	return dbl ? dots + (((name & 0x3FF) << 5 | (name & 0x1000 ? fy ^ 15 : fy) << 1) & 0x7FFF) : dots + ((name & 0x7FF) << 4 | (name & 0x1000 ? fy ^ 7 : fy) << 1);
}
static void __attribute__((optimize("O3"))) cells(u32 *o, const u16 *row, u32 tx, u32 wrap, int n, int fy, int dbl) {
	u32 last = ~0u; const u32 all = HILITE ? 0x40404040 : 0, *base = dots + fy * 2; const int turn = (7 - fy * 2) * 2;      /* to the line from below */
	if (dbl) { for (; n; n--, o += 2) {
		u32 name = row[tx++ & wrap], t = tone[name >> 13]; const u32 *c = cell_row(name, fy, 1); u32 a = c[0], b = c[1];
		if (!(a | b)) { o[0] = o[1] = t & all; continue; }
		if (name & 0x800) { o[0] = turned(b) | t; o[1] = turned(a) | t; } else { o[0] = a | t; o[1] = b | t; }
	} return; }
	for (u32 *e = o + n * 2; o != e; o += 2) {
		u32 name = row[tx & wrap]; tx++;
		if (name == last) { o[0] = o[-2]; o[1] = o[-1]; continue; }
		last = name; const u32 *c = base + ((name & 0x7FF) << 4); if (name & 0x1000) c += turn;
		u32 a = c[0], b = c[1];
		if (a | b) {
			u32 t = tone[name >> 13];
			if (name & 0x800) { o[0] = turned(b) | t; o[1] = turned(a) | t; } else { o[0] = a | t; o[1] = b | t; }
		} else o[0] = o[1] = tone[name >> 13] & all;
	}
}
static inline __attribute__((always_inline)) void pair(u32 *o, const u16 *row, u32 tx, u32 wrap, int fy, u32 all) {
	for (int k = 0; k < 2; k++, o += 2) {
		u32 name = row[(tx + k) & wrap]; const u32 *c = dots + ((name & 0x7FF) << 4) + (name & 0x1000 ? 7 - fy : fy) * 2; u32 a = c[0], b = c[1], t = tone[name >> 13];
		if (!(a | b)) o[0] = o[1] = t & all;
		else if (name & 0x800) { o[0] = turned(b) | t; o[1] = turned(a) | t; } else { o[0] = a | t; o[1] = b | t; }
	}
}
static u32 layer[92]; static u32 front[88];     /* front, with shadows: this place belongs to a cell in front */
/* columns of 16 pixels go to `layer`; returns where the first pixel of the line is in it */
static int plane(int line, int b, int from, int to) {
	static const u8 size[4] = { 32, 64, 64, 128 };
	int w = size[R(16) & 3], h = size[R(16) >> 4 & 3], dbl = DOUBLE;
	if (w == 128) h = 32; else if (w == 64 && h == 128) h = 64;
	const u16 *map = vdp.vram + ((b ? (R(4) & 7) << 13 : (R(2) & 0x38) << 10) >> 1);
	static const u16 hm[4] = { 0, 7, 0xF8, 0xFF };
	int hs = vdp.vram[(((R(13) & 0x3F) << 10 | (line & hm[R(11) & 3]) << 2) + (b ? 2 : 0)) >> 1 & 0x7FFF] & 0x3FF;
	int two = R(11) & 4, fine = hs & 15, y = dbl ? line * 2 + vdp.odd : line, at = -(hs >> 4) * 2, high = (dbl ? h * 16 : h * 8) - 1, sh = dbl ? 4 : 3, fm = dbl ? 15 : 7;
	if (two) {                                    /* mostly they are all the same */
		if (vdp.vs_new) { vdp.vs_new = 0; vdp.vs_flat = vdp.vsram[0] == vdp.vsram[1] ? 1 : 2; for (int i = 2; i < 40; i++) if (vdp.vsram[i] != vdp.vsram[i & 1]) { vdp.vs_flat = 0; break; } }
		if (vdp.vs_flat == 1 || (vdp.vs_flat == 2 && !fine)) two = 0;
	}
	const u32 all = HILITE ? 0x40404040 : 0;
	if (!fine) from++; from--;                    /* one more on the left when it is cut */
	if (!two) { int yy = (y + vdp.vsram[b]) & high; cells(layer + 4 + from * 4, map + (yy >> sh) * w, from * 2 + at, w - 1, (to - from) * 2, yy & fm, dbl); }
	else for (int c = from; c < to; c++) {
		int vs = c < 0 ? H40 ? vdp.vsram[38] & vdp.vsram[39] : 0 : vdp.vsram[c * 2 + b], yy = (y + vs) & high;
		if (!dbl) { pair(layer + 4 + c * 4, map + (yy >> 3) * w, c * 2 + at, w - 1, yy & 7, all); continue; }
		cells(layer + 4 + c * 4, map + (yy >> sh) * w, c * 2 + at, w - 1, 2, yy & fm, dbl);
	}
	return 16 - fine;
}
/* fr, when there are shadows: gets what is in front, even where the cell is empty */
#define FAST static inline __attribute__((always_inline))
FAST void behind_(u32 *d, int at, int n, u32 back, u32 *fr) {      /* plane B, before the ground */
	const u32 *s = layer + (at >> 2); int k = (at & 3) * 8; u32 v = *s++, w;
	for (; n; n--) {
		if (k) { w = *s++; u32 r = v >> k | w << (32 - k); v = w; w = r; } else { w = v; v = *s++; }
		if (fr) *fr++ = w;
		u32 m = SOME(w); if (m == 0x80808080) *d++ = w; else if (!m) *d++ = back; else { m = FULL(m); *d++ = (w & m) | (back & ~m); }
	}
}
FAST void before_(u32 *d, int at, int n, u32 *fr) {                /* plane A and the window */
	const u32 *s = layer + (at >> 2); int k = (at & 3) * 8; u32 v = *s++, w;
	for (; n; n--, d++) {
		if (k) { w = *s++; if (!(v | w)) { if (fr) fr++; continue; } u32 r = v >> k | w << (32 - k); v = w; w = r; } else { w = v; v = *s++; }
		if (fr) *fr++ |= w;
		if (!w) continue;
		u32 m = SOME(w); if (!m) continue;
		u32 o = *d, stop = o & ~w & 0x40404040; m &= ~(stop << 1);
		if (m == 0x80808080) *d = w; else { m = FULL(m); *d = (w & m) | (o & ~m); }
	}
}
static void behind(u32 *d, int at, int n, u32 back) { behind_(d, at, n, back, NULL); }
static void behind_sh(u32 *d, int at, int n, u32 back) { behind_(d, at, n, back, front); }
static void before(u32 *d, int at, int n) { before_(d, at, n, NULL); }
static void before_sh(u32 *d, int at, int n, int from) { before_(d, at, n, front + from); }
static void window(int line, int from, int to) {
	int dbl = DOUBLE, w = H40 ? 64 : 32, y = dbl ? line * 2 + vdp.odd : line;
	cells(layer + 4 + from * 4, vdp.vram + (((R(3) & (H40 ? 0x3C : 0x3E)) << 10) >> 1) + (line >> 3) * w, from * 2, w - 1, (to - from) * 2, y & (dbl ? 15 : 7), dbl);
}
/* ---- sprites. Which ones are in a line is found out once, and again when the table changes */
static struct { u8 n, more, s[20]; } in_line[240];
static void sort_sprites(void) {
	int most = H40 ? 80 : 64, left = H40 ? 20 : 16, dbl = DOUBLE, n = 0; vdp.sat_new = 0;
	for (int i = 0; i < 240; i++) in_line[i].n = in_line[i].more = 0;
	for (int i = 0; i < most; i++) {
		const u16 *s = vdp.sat + n * 4; int h = (s[1] >> 8 & 3) + 1, y = s[0] & (dbl ? 0x3FF : 0x1FF), end; if (dbl) { y >>= 1; }
		y -= 128; end = y + h * 8 + (dbl ? 1 : 0); if (y < 0) y = 0; if (end > vdp.lines) end = vdp.lines;
		for (; y < end; y++) if (in_line[y].n < left) in_line[y].s[in_line[y].n++] = n; else in_line[y].more = 1;
		int link = s[1] & 0x7F; if (!link || link >= most) break; n = link;
	}
}
static u32 sprite_line[(32 + 512 + 64) / 4]; static int low, high;      /* from pixel 32 on; what is used of it, in words */
static int sprites(int line) {                    /* returns whether there are any */
	int pixels = H40 ? 320 : 256, right = 128 + pixels, dbl = DOUBLE, y = dbl ? line * 2 + vdp.odd + 256 : line + 128;
	int seen = 0; const u16 *full = vdp.vram + (sat_base() >> 1); low = 999; high = 0;
	if (vdp.sat_new) sort_sprites();
	if (in_line[line].more) vdp.status |= 0x40;
	for (int i = 0; i < in_line[line].n; i++) {
		int n = in_line[line].s[i]; const u16 *s = vdp.sat + n * 4, *f = full + n * 4;
		int hc = (s[1] >> 8 & 3) + 1, h = hc * (dbl ? 16 : 8), dy = y - (s[0] & (dbl ? 0x3FF : 0x1FF)); if ((u32)dy >= (u32)h) continue;
		int x = f[3] & 0x1FF, wc = (s[1] >> 10 & 3) + 1, w = wc * 8; u32 name = f[2];
		if (!x) { if (seen) break; } else seen = 1;
		pixels -= w;
		if (x + w > 128 && x < right) {
			if (name & 0x1000) dy = h - 1 - dy;
			u32 tile = (name & 0x7FF) + (dy >> (dbl ? 4 : 3)), t = tone[name >> 13]; int fy = dy & (dbl ? 15 : 7), cols = pixels < 0 ? (w + pixels) >> 3 : wc;
			int step = hc; if (name & 0x800) { tile += (wc - 1) * hc; step = -hc; }
			for (int k = 0; k < cols; k++, tile += step, x += 8) {
				if (x <= 120 || x >= right) continue;
				const u32 *c = cell_row(tile & 0x7FF, fy, dbl); u32 o[2]; if (!(c[0] | c[1])) continue;
				if (name & 0x800) { o[0] = turned(c[1]) | t; o[1] = turned(c[0]) | t; } else { o[0] = c[0] | t; o[1] = c[1] | t; }
				u32 m0 = SOME(o[0]), m1 = SOME(o[1]); o[0] &= FULL(m0); o[1] &= FULL(m1);
				int at = x - 128 + 32, q = at >> 2; u32 *d = sprite_line + q, v[3]; at = (at & 3) * 8;
				if (at) { v[0] = o[0] << at; v[1] = o[0] >> (32 - at) | o[1] << at; v[2] = o[1] >> (32 - at); } else { v[0] = o[0]; v[1] = o[1]; v[2] = 0; }
				if (q < low) low = q; if (q + 3 > high) high = q + 3;
				for (int j = 0; j < 3; j++) { u32 old = d[j], m; if (!v[j]) continue; if (old) { m = SOME(old); if (m & SOME(v[j])) vdp.status |= 0x20; v[j] &= ~FULL(m); } d[j] = old | v[j]; }
			}
		}
		if (pixels <= 0) { if (pixels < 0) vdp.status |= 0x40; break; }
	}
	return low < high;
}
static void sprites_gone(void) { for (int i = low; i < high; i++) sprite_line[i] = 0; }
static void put_sprites(u32 *d, int words) {
	int a = low < 8 ? 8 : low, e = high > words + 8 ? words + 8 : high;
	for (int i = a; i < e; i++) {
		u32 v = sprite_line[i], o, m; if (!v) continue;
		o = d[i - 8]; m = SOME(v) & ~((o & ~v & 0x40404040) << 1); m = FULL(m); d[i - 8] = (v & m) | (o & ~m);
	}
}
/* the bits of the status that come from the sprites of a line: a program may look at them, so they come also when it is not drawn */
/* up to eight sprites that do not touch and fit into the line: there is nothing to tell, whatever they look like */
static int apart(int line) {
	if (vdp.sat_new) sort_sprites();
	int n = in_line[line].n, all = 0; if (in_line[line].more || n > 8) return 0; if (n < 2) return 1;
	const u16 *full = vdp.vram + (sat_base() >> 1); s16 at[8], to[8];
	for (int i = 0; i < n; i++) {
		int k = in_line[line].s[i], x = full[k * 4 + 3] & 0x1FF, w = ((vdp.sat[k * 4 + 1] >> 10 & 3) + 1) * 8; all += w; at[i] = x; to[i] = x + w;
		for (int j = 0; j < i; j++) if (x < to[j] && at[j] < x + w) return 0;
	}
	return all <= (H40 ? 320 : 256);
}
static int sprites_seen(int line) {
	int was = vdp.status & 0x60; vdp.status &= ~0x60; int any = sprites(line);
	seen[line] = vdp.status & 0x60; seen_at[line] = touch; vdp.status |= was; return any;
}
static void colours(int line) {
	static u32 last;
	if (!picture.sets || last != vdp.change) {
		last = vdp.change;
		if (picture.sets < SETS) picture.sets++;
		memcpy(picture.colour[picture.sets - 1], vdp.cram, 128);
	}
	picture.set[line] = picture.sets - 1;
}
void vdp_render(int line) {
	if (md.skip || line >= 240) { if (R(1) & 0x40 && line < 240) { if (seen_at[line] == touch) vdp.status |= seen[line]; else if (!DOUBLE && apart(line)) { seen[line] = 0; seen_at[line] = touch; } else { sprites_seen(line); sprites_gone(); } } return; }
	u32 *d = (u32 *)(picture.pix[line] + 16); int w = H40 ? 320 : 256, sh = HILITE, back = R(7) & 63, n = w >> 2; const u32 back4 = picture.overlay ? 0 : back * 0x01010101u;
	colours(line); if (picture.stamp[line] == touch) { if (R(1) & 0x40) vdp.status |= seen[line]; return; }
	picture.stamp[line] = touch; picture.wide[line] = H40 ? 1 : 0; picture.sh[line] = sh ? 1 : 0;
	if (!(R(1) & 0x40)) { for (int i = 0; i < n; i++) d[i] = back4; return; }
	int cols = w >> 4, a0 = 0, a1 = cols, w0 = 0, w1 = 0;
	int wv = R(18) & 31, wh = R(17) & 31, cell_y = line >> 3;
	if (R(18) & 0x80 ? cell_y >= wv : cell_y < wv) { w1 = cols; a1 = 0; }
	else if (R(17) & 0x80) { w0 = wh < cols ? wh : cols; w1 = cols; a1 = w0; }
	else { w1 = wh < cols ? wh : cols; a0 = w1; }
	int at = plane(line, 1, 0, cols); if (sh) behind_sh(d, at, n, back4); else behind(d, at, n, back4);
	if (a1 > a0) { at = plane(line, 0, a0, a1); if (sh) before_sh(d + a0 * 4, at + a0 * 16, (a1 - a0) * 4, a0 * 4); else before(d + a0 * 4, at + a0 * 16, (a1 - a0) * 4); }
	if (w1 > w0) { window(line, w0, w1); if (sh) before_sh(d + w0 * 4, 16 + w0 * 16, (w1 - w0) * 4, w0 * 4); else before(d + w0 * 4, 16 + w0 * 16, (w1 - w0) * 4); }
	int any = sprites_seen(line);
	if (sh) {
		for (int x = 0; x < n; x++) {
			u32 q = sprite_line[x + 8], o = d[x], l = ~front[x] & 0x40404040, m;
			if (!q) { d[x] = (o & 0x3F3F3F3F) | l; continue; }
			if (!(((q & 0x0F0F0F0F) + 0x02020202) & 0x10101010)) {      /* only common colours */
				m = SOME(q) & ~((o & ~q & 0x40404040) << 1); l &= ~(m >> 1 & q); m = FULL(m);
				d[x] = (((q & m) | (o & ~m)) & 0x3F3F3F3F) | l; continue;
			}
			/* 63 makes what is behind darker, 62 brighter, and colour 14 of the other three is never dark */
#define EQUAL(v, k) (~(((v) ^ (k) * 0x01010101u) + 0x7F7F7F7F) & 0x80808080)
			u32 q6 = q & 0x3F3F3F3F, m63, m62, dim;
			m = SOME(q) & ~((o & ~q & 0x40404040) << 1); m63 = m & EQUAL(q6, 63); m62 = m & EQUAL(q6, 62); m &= ~(m63 | m62);
			l |= m63 >> 1; dim = m62 >> 1; l = (l & ~dim) | (dim & ~l) << 1;
			l &= ~(m >> 1 & (q | EQUAL(q & 0x0F0F0F0F, 14) >> 1)); m = FULL(m);
			d[x] = (((q & m) | (o & ~m)) & 0x3F3F3F3F) | l;
		}
	} else if (any) put_sprites(d, n);
	if (any) sprites_gone();
	if (R(0) & 0x20) d[0] = d[1] = back4;
}
/* ---- saved states */
void vdp_state(State *s) {
	u32 change = vdp.change; STATE(s, vdp); if (s->mode != STATE_LOAD) return;
	touch++; vdp.change = change + 1; vdp.vs_new = vdp.sat_new = 1; for (int i = 0; i < 0x8000; i++) dots[i] = dots_of(vdp.vram[i]);
}
