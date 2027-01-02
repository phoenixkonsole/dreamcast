/* The decoder for films of the PS2: takes a stream of MPEG-2 apart, a macroblock at a time, and gives back differences of pictures or finished points.
 * A macroblock is either made whole, or not at all when the data ends in the middle: then it begins again when there is more. (c) 2027 Pascal Papara. GPL v3 or later. */
#include <string.h>
#include "ps2.h"
#include "ipu_tab.h"
enum { BCLR, IDEC, BDEC, VDEC, FDEC, SETIQ, SETVQ, CSC, PACK, SETTH };
enum { INTRA = 1, PATTERN = 2, QUANT = 16 };
#define ROOM 2048
static u8 in[ROOM + 16] __attribute__((aligned(16))); static u32 pos, have; static int starved;      /* bits that were taken, bytes that are there */
static u8 out[1024] __attribute__((aligned(16))); static u32 out_n, out_at;
static u32 ctrl, result, top, cmd; static int busy, step, left; static u32 th0, th1; static u16 clut[16];
static u8 iq[2][64]; static int qs, dc[3]; static u32 cbp; static s16 mb[6][64]; static int lace;
static const u8 zigzag[64] = { 0, 1, 8, 16, 9, 2, 3, 10, 17, 24, 32, 25, 18, 11, 4, 5, 12, 19, 26, 33, 40, 48, 41, 34, 27, 20, 13, 6, 7, 14, 21, 28, 35, 42, 49, 56, 57, 50, 43, 36, 29, 22, 15, 23, 30, 37, 44, 51, 58, 59, 52, 45, 38, 31, 39, 46, 53, 60, 61, 54, 47, 55, 62, 63 };
static const u8 alternate[64] = { 0, 8, 16, 24, 1, 9, 2, 10, 17, 25, 32, 40, 48, 56, 57, 49, 41, 33, 26, 18, 3, 11, 4, 12, 19, 27, 34, 42, 50, 58, 35, 43, 51, 59, 20, 28, 5, 13, 6, 14, 21, 29, 36, 44, 52, 60, 37, 45, 53, 61, 22, 30, 7, 15, 23, 31, 38, 46, 54, 62, 39, 47, 55, 63 };
static const u8 scales[32] = { 0, 1, 2, 3, 4, 5, 6, 7, 8, 10, 12, 14, 16, 18, 20, 22, 24, 28, 32, 36, 40, 44, 48, 52, 56, 64, 72, 80, 88, 96, 104, 112 };
int dma_to_ipu(u32 *q);                             /* machine.c: the next quadword, if the DMA has one */
void dma_ipu(void);

/* ---- bits */
static u32 held(void) { return have / 16 - (pos >> 7); }
static int more(void) { if (have + 16 > ROOM) return 0; if (!dma_to_ipu((u32 *)(in + have))) return 0; have += 16; return 1; }
static void tidy(void) { u32 k = pos >> 7 << 4; if (k && (k >= ROOM / 2 || k == have)) { memmove(in, in + k, have - k); have -= k; pos -= k * 8; } }
static inline u32 look(void) {                      /* the next 32 bits */
	while (pos + 32 > have * 8) if (!more()) { starved = 1; return 0; }
	const u8 *p = in + (pos >> 3); const int s = pos & 7; const u32 v = (u32)p[0] << 24 | p[1] << 16 | p[2] << 8 | p[3]; return s ? v << s | p[4] >> (8 - s) : v;
}
static inline u32 bits(int n) { u32 v = look() >> (32 - n); pos += n; return v; }
static int bytes(u8 *to, u32 n) { while (pos + n * 8 > have * 8) if (!more()) return 0; if (pos & 7) { for (u32 i = 0; i < n; i++, pos += 8) { const u8 *p = in + (pos >> 3); to[i] = p[0] << (pos & 7) | p[1] >> (8 - (pos & 7)); } } else { memcpy(to, in + (pos >> 3), n); pos += n * 8; } return 1; }
static int skip(u32 n) { while (pos + n > have * 8) if (!more()) return 0; pos += n; return 1; }
static u32 top_now(void) { u32 v = 0; while (pos + 32 > have * 8 && more()) ; for (int i = 0; i < 32; i++) { u32 b = pos + i; v = v << 1 | (b < have * 8 ? in[b >> 3] >> (7 - (b & 7)) & 1 : 0); } return v; }

/* ---- from frequencies to points: Chen and Wang, as in the reference decoder */
#define W1 2841
#define W2 2676
#define W3 2408
#define W5 1609
#define W6 1108
#define W7 565
static void idct(s16 *b) {
	for (s16 *p = b; p < b + 64; p += 8) {
		s32 x0, x1 = p[4] << 11, x2 = p[6], x3 = p[2], x4 = p[1], x5 = p[7], x6 = p[5], x7 = p[3], x8;
		if (!(x1 | x2 | x3 | x4 | x5 | x6 | x7)) { const s16 v = p[0] << 3; p[0] = p[1] = p[2] = p[3] = p[4] = p[5] = p[6] = p[7] = v; continue; }
		x0 = (p[0] << 11) + 128; x8 = W7 * (x4 + x5); x4 = x8 + (W1 - W7) * x4; x5 = x8 - (W1 + W7) * x5; x8 = W3 * (x6 + x7); x6 = x8 - (W3 - W5) * x6; x7 = x8 - (W3 + W5) * x7;
		x8 = x0 + x1; x0 -= x1; x1 = W6 * (x3 + x2); x2 = x1 - (W2 + W6) * x2; x3 = x1 + (W2 - W6) * x3; x1 = x4 + x6; x4 -= x6; x6 = x5 + x7; x5 -= x7;
		x7 = x8 + x3; x8 -= x3; x3 = x0 + x2; x0 -= x2; x2 = (181 * (x4 + x5) + 128) >> 8; x4 = (181 * (x4 - x5) + 128) >> 8;
		p[0] = (x7 + x1) >> 8; p[1] = (x3 + x2) >> 8; p[2] = (x0 + x4) >> 8; p[3] = (x8 + x6) >> 8; p[4] = (x8 - x6) >> 8; p[5] = (x0 - x4) >> 8; p[6] = (x3 - x2) >> 8; p[7] = (x7 - x1) >> 8;
	}
	for (s16 *p = b; p < b + 8; p++) {
		s32 x0, x1 = p[32] << 8, x2 = p[48], x3 = p[16], x4 = p[8], x5 = p[56], x6 = p[40], x7 = p[24], x8;
		x0 = (p[0] << 8) + 8192; x8 = W7 * (x4 + x5) + 4; x4 = (x8 + (W1 - W7) * x4) >> 3; x5 = (x8 - (W1 + W7) * x5) >> 3; x8 = W3 * (x6 + x7) + 4; x6 = (x8 - (W3 - W5) * x6) >> 3; x7 = (x8 - (W3 + W5) * x7) >> 3;
		x8 = x0 + x1; x0 -= x1; x1 = W6 * (x3 + x2) + 4; x2 = (x1 - (W2 + W6) * x2) >> 3; x3 = (x1 + (W2 - W6) * x3) >> 3; x1 = x4 + x6; x4 -= x6; x6 = x5 + x7; x5 -= x7;
		x7 = x8 + x3; x8 -= x3; x3 = x0 + x2; x0 -= x2; x2 = (181 * (x4 + x5) + 128) >> 8; x4 = (181 * (x4 - x5) + 128) >> 8;
		p[0] = (x7 + x1) >> 14; p[8] = (x3 + x2) >> 14; p[16] = (x0 + x4) >> 14; p[24] = (x8 + x6) >> 14; p[32] = (x8 - x6) >> 14; p[40] = (x0 - x4) >> 14; p[48] = (x3 - x2) >> 14; p[56] = (x7 - x1) >> 14;
	}
}

/* ---- a block. 0: this is no code that exists */
#define MP1 (ctrl >> 23 & 1)
static int scale(int code) { return ctrl >> 22 & 1 ? scales[code] : code << 1; }
static int coefficients(s16 *to, int intra, int i, const u8 *m) {
	const u8 *scan = ctrl >> 20 & 1 ? alternate : zigzag; const int b15 = intra && ctrl >> 21 & 1; int odd = intra ? to[0] : 0; const u8 *t;
	for (int first = !intra; ; first = 0) {
		const u32 v = look();
		if (b15) { if (v >= 0x04000000) t = DCT_B15_8[(v >> 24) - 4]; else if (v >= 0x02000000) t = DCT_B15_10[(v >> 22) - 8]; else goto rare; }
		else if (v >= 0x28000000) t = first ? DCT_B14DC_5[(v >> 27) - 5] : DCT_B14AC_5[(v >> 27) - 5]; else if (v >= 0x04000000) t = DCT_B14_8[(v >> 24) - 4]; else if (v >= 0x02000000) t = DCT_B14_10[(v >> 22) - 8];
		else { rare: if (v >= 0x00800000) t = DCT_13[(v >> 19) - 16]; else if (v >= 0x00200000) t = DCT_15[(v >> 17) - 16]; else if (v >= 0x00100000) t = DCT_16[v >> 16]; else return 0; }
		if (t[0] == 129) { pos += t[2]; break; }        /* end of the block */
		int run = t[0], level, minus, n = t[2] ? t[2] : 16;
		if (run == 65) {                                /* written out */
			pos += 6; run = bits(6) + 1;
			if (MP1) { level = (s8)bits(8); if (!(level & 127)) { int w = bits(8); level = level ? w - 256 : w; } } else level = (s32)(bits(12) << 20) >> 20;
			minus = level < 0; if (minus) level = -level;
		} else { level = t[1]; minus = v << n >> 31; pos += n + 1; }
		i += run; if (i > 64) return starved; const int at = scan[i - 1];
		s32 c = intra ? (level * qs * m[at]) >> 4 : ((2 * level + 1) * qs * m[at]) >> 5; if (MP1 && c) c = (c - 1) | 1;
		if (c > 2047 + minus) c = 2047 + minus; if (minus) c = -c; to[at] = c; odd ^= c;
	}
	if (!MP1 && !(odd & 1)) to[63] ^= 1; return 1;
}
static int intra_block(int n, s16 *to) {
	const int c = n < 4 ? 0 : n - 3; u32 v = look(); const u8 *t; int size, k = 0; memset(to, 0, 128);
	if (v < 0xF8000000) { t = c ? DC_chrom_5[v >> 27] : DC_lum_5[v >> 27]; pos += t[1]; } else if (c) { t = DC_long[(v >> 22) - 0x3E0]; pos += t[1] + 1; } else { t = DC_long[(v >> 23) - 0x1E0]; pos += t[1]; }
	size = t[0]; if (size) { k = bits(size); if (!(k >> (size - 1))) k -= (1 << size) - 1; }
	dc[c] += k; to[0] = dc[c] << (3 - (ctrl >> 16 & 3)); if (!coefficients(to, 1, 1, iq[0])) return 0;
	if (starved) return 1; idct(to); for (int i = 0; i < 64; i++) to[i] = to[i] < 0 ? 0 : to[i] > 255 ? 255 : to[i]; return 1;
}
static int other_block(s16 *to) { memset(to, 0, 128); if (!coefficients(to, 0, 0, iq[1])) return 0; if (starved) return 1; idct(to); for (int i = 0; i < 64; i++) to[i] = to[i] < -256 ? -256 : to[i] > 255 ? 255 : to[i]; return 1; }
static void dc_reset(void) { dc[0] = dc[1] = dc[2] = 128 << (ctrl >> 16 & 3); }
/* a row of brightness of the macroblock in mb[] */
static inline const s16 *row_of(int y, int right) { return lace ? mb[(y & 1) * 2 + right] + (y >> 1) * 8 : mb[(y >> 3) * 2 + right] + (y & 7) * 8; }

/* ---- colours */
static inline int clip(int v) { return v < 0 ? 0 : v > 255 ? 255 : v; }
static void put_points(const u8 *y, int ystep, const u8 *cb, const u8 *cr, int how) {      /* 16 x 16 points. how: 1 = 16 bits, 2 = shake, 4 = signed */
	if (!(how & 3) && !th0 && !th1) {                /* the usual way: two lines with the same colour at once */
		u32 *o = (u32 *)out; const u32 sign = how & 4 ? 0x80808080 ^ 0x80000000 : 0;
		for (int v = 0; v < 16; v += 2, y += ystep * 2, o += 16) for (int u = 0; u < 8; u++, o += 2) {
			const int b = *cb++ - 128, r = *cr++ - 128, kr = 204 * r + 64 - 16 * 149, kg = 64 - 16 * 149 - 104 * r - 50 * b, kb = 258 * b + 64 - 16 * 149; const u8 *p = y + u * 2;
			for (int q = 0; q < 4; q++) {
				const int l = (q & 2 ? p[ystep + (q & 1)] : p[q]) * 149; int R = (l + kr) >> 7, G = (l + kg) >> 7, B = (l + kb) >> 7;
				if ((R | G | B) & ~255) { R = clip(R); G = clip(G); B = clip(B); } o[(q & 2) * 8 + (q & 1)] = (R | G << 8 | B << 16 | 0x80000000) ^ sign;
			}
		}
		out_at = 0; out_n = 1024; return;
	}
	static const s8 shake[4][4] = { { -4, 0, -3, 1 }, { 2, -2, 3, -1 }, { -3, 1, -4, 0 }, { 3, -1, 2, -2 } }; u32 *o = (u32 *)out; u16 *h = (u16 *)out; const u32 sign = how & 4 ? 0x808080 : 0;
	for (int v = 0; v < 16; v++, y += ystep) for (int u = 0; u < 16; u++) {
		const int b = cb[(v >> 1) * 8 + (u >> 1)] - 128, r = cr[(v >> 1) * 8 + (u >> 1)] - 128, l = (y[u] - 16) * 149;
		int R = clip((l + 204 * r + 64) >> 7), G = clip((l - 104 * r - 50 * b + 64) >> 7), B = clip((l + 258 * b + 64) >> 7); const u32 a = (u32)R < th0 && (u32)G < th0 && (u32)B < th0 ? 0 : (u32)R < th1 && (u32)G < th1 && (u32)B < th1 ? 0x40 : 0x80;
		if (how & 1) { if (how & 2) { const int d = shake[v & 3][u & 3]; R = clip(R + d); G = clip(G + d); B = clip(B + d); } *h++ = R >> 3 | G >> 3 << 5 | B >> 3 << 10 | (a == 0x40) << 15; } else *o++ = (R | G << 8 | B << 16 | a << 24) ^ sign;
	}
	out_at = 0; out_n = how & 1 ? 512 : 1024;
}

/* ---- commands. Each of these does one piece. 0: needs more data, 1: goes on, 2: done */
static int over(int bad) {                          /* what comes at the end of a piece of a picture: a start code is announced */
	ctrl &= ~0xC000u; if (bad) ctrl |= 0x4000; if (!bad) { u32 v = top_now(); if (!(v >> 24)) { pos = (pos + 7) & ~7u; ctrl |= 0x8000; } } top = top_now(); return 2;
}
static u32 mba(u32 v) { if (v >> 31) return 1 << 16 | 1; if (v >= 0x10000000) { const u8 *t = MBA_5[(v >> 27) - 2]; return t[1] << 16 | (t[0] + 1); } if (v >= 0x03000000) { const u8 *t = MBA_11[(v >> 21) - 24]; return t[1] << 16 | (t[0] + 1); } return v >> 21 == 8 ? 0xB0023 : v >> 21 == 15 && MP1 ? 0xB0022 : 0; }
static u32 modes(u32 v) { const u8 *t; switch (ctrl >> 24 & 7) { case 1: t = MB_I[v >> 31]; if (!(v >> 30)) return 0; break; case 2: if (!(v >> 26)) return 0; t = MB_P[v >> 27]; if (v >> 27 == 0) return 6 << 16 | INTRA | QUANT; break; case 3: if (v >> 26 < 1) return 0; t = MB_B[v >> 26]; break; case 4: return v >> 31 ? 1 << 16 | INTRA : 0; default: return 0; } return t[1] << 16 | t[0]; }
static u32 motion(u32 v) { if (v >> 31) return 1 << 16; const u8 *t; if (v >> 28 || v >> 26 == 3) t = MV_4[v >> 28]; else { if (v >> 22 < 12) return 0; t = MV_10[v >> 22]; } int d = t[0] + 1; if (v << t[1] >> 31) d = -d; return (t[1] + 1) << 16 | (d & 0xFFFF); }
static int idec(void) {
	const int was = qs, d0 = dc[0], d1 = dc[1], d2 = dc[2]; const u32 at = pos;
	/* whatever kind of picture the registers say: these are whole ones */
	if (step == 1) { u32 v = look(), m = v >> 31 ? 1 << 16 | INTRA : v >> 30 ? 2 << 16 | INTRA | QUANT : 0;       if (!starved && !(m & INTRA)) return over(1); pos += m >> 16; lace = cmd >> 24 & 1 ? bits(1) : 0; if (m & QUANT) qs = scale(bits(5)); for (int n = 0; n < 6 && !starved; n++) if (!intra_block(n, mb[n]) && !starved) return over(1); }
	else {                                          /* how far is the next one */
		int far = 0; for (;;) { u32 v = look(), k; if (starved) break; k = mba(v); if (!k) { return over(0); } pos += k >> 16; if ((k & 0xFFFF) == 0x22) continue; if ((k & 0xFFFF) == 0x23) { far += 33; continue; } far += (k & 0xFFFF) - 1; break; }
		if (!starved) { if (far) dc_reset(); step = 1; return 1; }
	}
	if (starved) { pos = at; qs = was; dc[0] = d0; dc[1] = d1; dc[2] = d2; return 0; }
	static u8 y[256], c[2][64]; for (int r = 0; r < 16; r++) { const s16 *a = row_of(r, 0), *b = row_of(r, 1); u8 *o = y + r * 16; for (int i = 0; i < 8; i++) { o[i] = a[i]; o[i + 8] = b[i]; } } for (int i = 0; i < 64; i++) { c[0][i] = mb[4][i]; c[1][i] = mb[5][i]; }
	put_points(y, 16, c[0], c[1], (cmd >> 27 & 1) | (cmd >> 26 & 1) << 1 | (cmd >> 25 & 1) << 2); step = 2; return 1;
}
static int bdec(void) {
	if (step == 2) return over(0);
	const int d0 = dc[0], d1 = dc[1], d2 = dc[2]; const u32 at = pos; int ok = 1; lace = cmd >> 25 & 1;
	if (cmd >> 27 & 1) { cbp = 63; for (int n = 0; n < 6 && !starved && ok; n++) ok = intra_block(n, mb[n]); }
	else { u32 v = look(); const u8 *t = v >= 0x20000000 ? CBP_7[(v >> 25) - 16] : CBP_9[v >> 23]; pos += t[1]; cbp = t[0]; for (int n = 0; n < 6 && !starved && ok; n++) if (cbp >> (5 - n) & 1) ok = other_block(mb[n]); else memset(mb[n], 0, 128); }
	if (starved) { pos = at; dc[0] = d0; dc[1] = d1; dc[2] = d2; return 0; } if (!ok) return over(1);
	ctrl = (ctrl & ~0x3F00u) | cbp << 8; s16 *o = (s16 *)out; for (int r = 0; r < 16; r++, o += 16) { memcpy(o, row_of(r, 0), 16); memcpy(o + 8, row_of(r, 1), 16); } memcpy(o, mb[4], 128); memcpy(o + 64, mb[5], 128);
	out_at = 0; out_n = 768; step = 2; return 1;
}
static int piece(void) {
	starved = 0; tidy(); const int c = cmd >> 28;
	if (!step) {
		if (c != CSC && c != PACK && !skip(cmd & 63)) return 0; step = 1;
		if (c == IDEC || c == BDEC) { qs = scale(cmd >> 16 & 31); if (c == IDEC || cmd >> 26 & 1) dc_reset(); ctrl &= ~0xC000u; } if (c == CSC || c == PACK) left = cmd & 0x7FF;
	}
	switch (c) {
	case IDEC: return idec();
	case BDEC: return bdec();
	case VDEC: { u32 v = look(); if (starved) return 0; switch (cmd >> 26 & 3) { case 0: result = mba(v); break; case 1: result = modes(v); break; case 2: result = motion(v); break; default: result = v >> 31 ? 2 << 16 | (v >> 30 & 1 ? 0xFFFF : 1) : 1 << 16; } pos += result >> 16; top = top_now(); } return 2;
	case FDEC: result = look(); if (starved) return 0; top = result; return 2;
	case SETIQ: { u8 m[64]; if (!bytes(m, 64)) return 0; for (int i = 0; i < 64; i++) iq[cmd >> 27 & 1][zigzag[i]] = m[i]; } return 2;
	case SETVQ: return bytes((u8 *)clut, 32) ? 2 : 0;
	case CSC: { static u8 m[384]; if (!left) return 2; if (!bytes(m, 384)) return 0; left--; put_points(m, 16, m + 256, m + 320, (cmd >> 27 & 1) | (cmd >> 26 & 1) << 1); } return 1;
	case PACK: {
		static u32 m[256]; if (!left) return 2; if (!bytes((u8 *)m, 1024)) return 0; left--; u16 *h = (u16 *)out;
		for (int i = 0; i < 256; i++) h[i] = (m[i] & 255) >> 3 | (m[i] >> 8 & 255) >> 3 << 5 | (m[i] >> 16 & 255) >> 3 << 10 | (m[i] >> 24 == 0x40) << 15;
		if (!(cmd >> 27 & 1)) { for (int i = 0; i < 256; i++) { int b = 0, far = 1 << 30; const u16 q = h[i]; for (int k = 0; k < 16; k++) { int r = (q & 31) - (clut[k] & 31), g = (q >> 5 & 31) - (clut[k] >> 5 & 31), l = (q >> 10 & 31) - (clut[k] >> 10 & 31), d = r * r + g * g + l * l; if (d < far) { far = d; b = k; } } if (i & 1) out[i >> 1] |= b << 4; else out[i >> 1] = b; } }
		out_at = 0; out_n = cmd >> 27 & 1 ? 512 : 128; } return 1;
	}
	return 2;
}
static void go_on(void) { static int inside; if (inside) return; inside = 1; while (busy && !out_n) { int r = piece(); if (!r) break; if (r == 2) { busy = 0; intc_raise(INTC_IPU); } } tidy(); while (held() < 8 && more()) ; inside = 0; }      /* it always reads ahead: the end of a picture must not stay in the DMA */

/* ---- registers, and the way in and out */
void ipu_reset(void) { ctrl = 0; result = top = cmd = 0; pos = have = out_n = 0; busy = 0; th0 = th1 = 0; }
void ipu_data(const u32 *p, u32 qwords) { for (; qwords; qwords--, p += 4) { tidy(); if (have + 16 > ROOM) return; memcpy(in + have, p, 16); have += 16; } go_on(); dma_ipu(); }
void ipu_wake(void) { tidy(); while (held() < 8 && more()) ; go_on(); dma_ipu(); }       /* the DMA has something */
u32 ipu_read(u32 a) {
	switch (a & 0xFF) {
	case 0: return result; case 4: case 0x34: return (u32)busy << 31; case 0x30: return top;
	case 0x10: { u32 n = held(), o = out_n / 16; return (ctrl & 0x77FFFF00) | (u32)busy << 31 | (n > 2 ? n - 2 > 8 ? 8 : n - 2 : 0) | (o > 8 ? 8 : o) << 4; }
	case 0x20: { u32 n = held(), fp = n > 2 ? 2 : n; return (pos & 127) | (n - fp > 8 ? 8 : n - fp) << 8 | fp << 16; }
	}
	return 0;
}
void ipu_write(u32 a, u32 v) {
	switch (a & 0xFF) {
	case 0x10: if (v >> 30 & 1) { ipu_reset(); return; } ctrl = (ctrl & 0xFF00) | (v & 0x07F30000); return;
	case 0:
		cmd = v; step = 0; out_n = 0; busy = 1;
		if (v >> 28 == BCLR) { have = 0; pos = v & 127; busy = 0; while (held() < 8 && have < 128 && more()) ; return; }
		if (v >> 28 == SETTH) { th0 = v & 511; th1 = v >> 16 & 511; busy = 0; intc_raise(INTC_IPU); return; }
		go_on(); dma_ipu();
	}
}
u32 ipu_out(u32 *to, u32 qwords) {                  /* how many there were */
	u32 n = 0; while (n < qwords) { if (!out_n) go_on(); if (!out_n) break; u32 k = out_n / 16; if (k > qwords - n) k = qwords - n; memcpy(to + n * 4, out + out_at, k * 16); out_at += k * 16; out_n -= k * 16; n += k; }
	if (!out_n) go_on(); return n;
}
