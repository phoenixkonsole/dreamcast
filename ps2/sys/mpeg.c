/* A decoder for films in MPEG-2. It makes pictures of half the width and height: the Dreamcast shows no more of them in motion, and there is a quarter
 * of the points to move. Of each block of 8 x 8 only the lower frequencies count, 4 x 4 of them become 4 x 4 points, and motion is taken in quarters
 * of a point. What is lost by that adds up until the next whole picture, half a second at most. (c) 2027 Pascal Papara. GPL v3 or later. */
#include <string.h>
#include "mpeg.h"
#include "ipu_tab.h"
enum { INTRA = 1, PATTERN = 2, BACK = 4, FORTH = 8, QUANT = 16 };
enum { I = 1, P, B };
struct Mpeg mpeg;
static u8 *room; static u32 room_n; static Plane pic[3]; static int have, newer;      /* pic[newer] is the last one that others need, pic[!newer] the one before; have: how many of them */
static u8 matrix[2][64]; static int wide, across, down;      /* macroblocks */
static int type, fcode[2][2], precision, structure, top_first, frame_only, conceal, linear, b15, second;
static u8 low[2][64]; static const u8 *low_;
static u16 fast[2][1024]; static int made;          /* codes of up to 10 bits with their sign: bits, run + 1, level, sign. 0: a longer one */
static const u8 zigzag[64] = { 0, 1, 8, 16, 9, 2, 3, 10, 17, 24, 32, 25, 18, 11, 4, 5, 12, 19, 26, 33, 40, 48, 41, 34, 27, 20, 13, 6, 7, 14, 21, 28, 35, 42, 49, 56, 57, 50, 43, 36, 29, 22, 15, 23, 30, 37, 44, 51, 58, 59, 52, 45, 38, 31, 39, 46, 53, 60, 61, 54, 47, 55, 62, 63 };
static const u8 alternate[64] = { 0, 8, 16, 24, 1, 9, 2, 10, 17, 25, 32, 40, 48, 56, 57, 49, 41, 33, 26, 18, 3, 11, 4, 12, 19, 27, 34, 42, 50, 58, 35, 43, 51, 59, 20, 28, 5, 13, 6, 14, 21, 29, 36, 44, 52, 60, 37, 45, 53, 61, 22, 30, 7, 15, 23, 31, 38, 46, 54, 62, 39, 47, 55, 63 };
static const u8 scales[32] = { 0, 1, 2, 3, 4, 5, 6, 7, 8, 10, 12, 14, 16, 18, 20, 22, 24, 28, 32, 36, 40, 44, 48, 52, 56, 64, 72, 80, 88, 96, 104, 112 };
static const u8 usual[64] = { 8, 16, 19, 22, 26, 27, 29, 34, 16, 16, 22, 24, 27, 29, 34, 37, 19, 22, 26, 27, 29, 34, 34, 38, 22, 22, 26, 27, 29, 34, 37, 40, 22, 26, 27, 29, 32, 35, 40, 48, 26, 27, 29, 32, 35, 40, 48, 58, 26, 27, 29, 34, 38, 46, 56, 69, 27, 29, 35, 38, 46, 56, 69, 83 };

/* ---- bits: the next ones are at the top of buf, at least 16 of them; over: how many of the lower 16 are used up, minus 16 */
static u32 buf; static int over; static const u8 *from_, *stop;
#define WORD(p) ((u32)((p)[0] << 8 | (p)[1]))
static void bits_at(const u8 *p) { buf = WORD(p) << 16 | WORD(p + 2); from_ = p + 4; over = -16; }
#define MORE() do { if (over > 0) { buf |= WORD(from_) << over; from_ += 2; over -= 16; } } while (0)
#define DROP(n) (buf <<= (n), over += (n))
static inline u32 bits(int n) { const u32 v = buf >> (32 - n); DROP(n); MORE(); return v; }      /* up to 16 */

/* ---- blocks */
static void make(void) {
	for (int b = 0; b < 2; b++) for (u32 i = 0; i < 1024; i++) {
		const u32 v = i << 22; const u8 *t; fast[b][i] = 0; if (v < 0x04000000) continue;
		t = b ? DCT_B15_8[(v >> 24) - 4] : v >= 0x28000000 ? DCT_B14AC_5[(v >> 27) - 5] : DCT_B14_8[(v >> 24) - 4]; if (t[0] == 129) { fast[b][i] = t[2] << 12; continue; } if (t[0] == 65 || t[2] > 9 || t[0] > 31) continue;
		fast[b][i] = (t[2] + 1) << 12 | t[0] << 7 | t[1] << 1 | (v << t[2] >> 31);
	}
	for (int b = 0; b < 2; b++) for (int i = 0; i < 64; i++) { const u8 p = (b ? alternate : zigzag)[i]; low[b][i] = (p & 7) < 4 && p < 32 ? (p >> 3) * 4 + (p & 7) : 16; }
	made = 1;
}
static s32 co[17]; static int dc[3], far_; static u16 quant[2][17]; static int qs;      /* co[16] takes those that do not count. far_: something else than the average is there */
static void quants(int code) { const int q = linear ? code << 1 : scales[code]; if (q == qs) return; qs = q; for (int m = 0; m < 2; m++) for (int i = 0; i < 16; i++) quant[m][i] = matrix[m][(i >> 2) * 8 + (i & 3)] * q; }
static int coefficients(int intra, int i) {
	const u16 *f = fast[intra && b15], *q = quant[!intra]; const u8 *lo = low_; u32 buf_ = buf; int over_ = over; const u8 *at_ = from_;
#define buf buf_
#define over over_
#define from_ at_
	if (!intra && buf >> 31) { const int l = (3 * q[0]) >> 5; co[0] = buf >> 30 & 1 ? -l : l; DROP(2); MORE(); i = 1; }
	for (;;) {
		const u32 e = f[buf >> 22]; int level, minus;
		if (e) { DROP(e >> 12); MORE(); const int run = e >> 7 & 31; if (!run) break; i += run; level = e >> 1 & 63; minus = e & 1; }
		else {
			const u32 v = buf; const u8 *t;
			if (v >= 0x04000000) t = b15 && intra ? DCT_B15_8[(v >> 24) - 4] : DCT_B14_8[(v >> 24) - 4]; else if (v >= 0x02000000) t = b15 && intra ? DCT_B15_10[(v >> 22) - 8] : DCT_B14_10[(v >> 22) - 8]; else if (v >= 0x00800000) t = DCT_13[(v >> 19) - 16];
			else if (v >= 0x00200000) t = DCT_15[(v >> 17) - 16]; else if (v >= 0x00100000) t = DCT_16[v >> 16]; else return 0;
			if (t[0] == 65) { DROP(12); MORE(); i += (v >> 20 & 63) + 1; level = (s32)buf >> 20; DROP(12); MORE(); minus = level < 0; if (minus) level = -level; }
			else { const int n = t[2] ? t[2] : 16; i += t[0]; level = t[1]; DROP(n); MORE(); minus = buf >> 31; DROP(1); MORE(); }
		}
		if (i > 64) return 0; const int k = lo[i - 1]; if (k == 16) continue;
		int c = intra ? (level * q[k]) >> 4 : ((2 * level + 1) * q[k]) >> 5; if (c > 2047) c = 2047; co[k] = minus ? -c : c; far_ |= k;
	}
#undef buf
#undef over
#undef from_
	buf = buf_; over = over_; from_ = at_; return 1;
}
static inline u32 clip(int v) { return (u32)v > 255 ? v < 0 ? 0 : 255 : v; }
/* adds the block, which is empty then, or puts it there */
static void put(u8 *o, int line, int add) {
	if (!far_) {
		const int v = (co[0] + 4) >> 3; co[0] = 0;
		if (!add) { const u32 w = clip(v) * 0x01010101; for (int y = 0; y < 4; y++, o += line) *(u32 *)o = w; }
		else if (v) for (int y = 0; y < 4; y++, o += line) { o[0] = clip(o[0] + v); o[1] = clip(o[1] + v); o[2] = clip(o[2] + v); o[3] = clip(o[3] + v); } return;
	}
#define C1 2676                                     /* 2048 x 2 x cos(pi / 8) / sqrt(2), and with the sine */
#define C3 1108
	if (!(far_ & 3)) {                              /* only from above to below */
		const s32 a = (co[0] + co[8]) * 2048 + 8192, b = (co[0] - co[8]) * 2048 + 8192, e = co[4] * C1 + co[12] * C3, f = co[4] * C3 - co[12] * C1; const int v[4] = { (a + e) >> 14, (b + f) >> 14, (b - f) >> 14, (a - e) >> 14 };
		co[0] = co[4] = co[8] = co[12] = far_ = 0;
		for (int y = 0; y < 4; y++, o += line) { const int d = v[y]; if (!add) *(u32 *)o = clip(d) * 0x01010101; else if (d) { o[0] = clip(o[0] + d); o[1] = clip(o[1] + d); o[2] = clip(o[2] + d); o[3] = clip(o[3] + d); } } return;
	}
	if (!(far_ & 12)) {                             /* only from left to right */
		const s32 a = (co[0] + co[2]) * 2048 + 8192, b = (co[0] - co[2]) * 2048 + 8192, e = co[1] * C1 + co[3] * C3, f = co[1] * C3 - co[3] * C1; const int v0 = (a + e) >> 14, v1 = (b + f) >> 14, v2 = (b - f) >> 14, v3 = (a - e) >> 14;
		co[0] = co[1] = co[2] = co[3] = far_ = 0;
		if (!add) { const u32 w = clip(v0) | clip(v1) << 8 | clip(v2) << 16 | clip(v3) << 24; for (int y = 0; y < 4; y++, o += line) *(u32 *)o = w; }
		else for (int y = 0; y < 4; y++, o += line) { o[0] = clip(o[0] + v0); o[1] = clip(o[1] + v1); o[2] = clip(o[2] + v2); o[3] = clip(o[3] + v3); } return;
	}
	for (s32 *c = co; c < co + 16; c += 4) {
		const s32 a = (c[0] + c[2]) << 11, b = (c[0] - c[2]) << 11, e = c[1] * C1 + c[3] * C3, f = c[1] * C3 - c[3] * C1;
		c[0] = (a + e + 128) >> 8; c[1] = (b + f + 128) >> 8; c[2] = (b - f + 128) >> 8; c[3] = (a - e + 128) >> 8;
	}
	for (int x = 0; x < 4; x++) {
		s32 *c = co + x; const s32 a = ((c[0] + c[8]) << 11) + (1 << 16), b = ((c[0] - c[8]) << 11) + (1 << 16), e = c[4] * C1 + c[12] * C3, f = c[4] * C3 - c[12] * C1;
		c[0] = (a + e) >> 17; c[4] = (b + f) >> 17; c[8] = (b - f) >> 17; c[12] = (a - e) >> 17;
	}
	const s32 *c = co;
	if (add) for (int y = 0; y < 4; y++, o += line, c += 4) { o[0] = clip(o[0] + c[0]); o[1] = clip(o[1] + c[1]); o[2] = clip(o[2] + c[2]); o[3] = clip(o[3] + c[3]); }
	else for (int y = 0; y < 4; y++, o += line, c += 4) { o[0] = clip(c[0]); o[1] = clip(c[1]); o[2] = clip(c[2]); o[3] = clip(c[3]); }
	memset(co, 0, 64); far_ = 0;
}
static int intra_block(int c, u8 *o, int line) {
	const u32 v = buf; const u8 *t; int size;
	if (v < 0xF8000000) { t = c ? DC_chrom_5[v >> 27] : DC_lum_5[v >> 27]; DROP(t[1]); } else if (c) { t = DC_long[(v >> 22) - 0x3E0]; DROP(t[1] + 1); } else { t = DC_long[(v >> 23) - 0x1E0]; DROP(t[1]); }
	MORE(); size = t[0]; if (size) { int k = bits(size); if (!(k >> (size - 1))) k -= (1 << size) - 1; dc[c] += k; }
	co[0] = dc[c] << (3 - precision); if (!coefficients(1, 1)) return 0; put(o, line, 0); return 1;
}

/* ---- motion */
static int pmv[2][2][2]; static int field_of[2][2];  /* first or second vector, forth or back, x or y */
static int motion(int was, int r) {
	const u32 v = buf; if (v >> 31) { DROP(1); MORE(); return was; } const u8 *t; if (v >> 28 || v >> 26 == 3) t = MV_4[v >> 28]; else { if (v >> 22 < 12) return was; t = MV_10[v >> 22]; }
	int d = t[0]; const int minus = v << t[1] >> 31; DROP(t[1] + 1); MORE(); if (r) d = (d << r) + bits(r); d++; return (s32)((u32)(was + (minus ? -d : d)) << (27 - r)) >> (27 - r);
}
static int dual(void) { if (!(buf >> 31)) { DROP(1); MORE(); return 0; } const int m = buf >> 30 & 1; DROP(2); MORE(); return m ? -1 : 1; }
/* w x h points from s to o, a and b quarters of a point further. mix: the average with what is there */
static void move(u8 *o, const u8 *s, int line, int w, int h, int a, int b, int mix) {
	if (!(a | b)) {
		if (mix) for (; h--; o += line, s += line) for (int x = 0; x < w; x++) o[x] = (o[x] + s[x] + 1) >> 1;
		else if (!((size_t)s & 3)) for (; h--; o += line, s += line) { *(u32 *)o = *(const u32 *)s; if (w == 8) ((u32 *)o)[1] = ((const u32 *)s)[1]; }
		else for (; h--; o += line, s += line) for (int x = 0; x < w; x++) o[x] = s[x];
	} else if (!b) {
		const int a_ = 4 - a; for (; h--; o += line, s += line) { int l = s[0]; for (int x = 0; x < w; x++) { const int r = s[x + 1], v = (l * a_ + r * a + 2) >> 2; l = r; o[x] = mix ? (o[x] + v + 1) >> 1 : v; } }
	} else if (!a) {
		const int b_ = 4 - b; for (; h--; o += line, s += line) { const u8 *n = s + line; for (int x = 0; x < w; x++) { const int v = (s[x] * b_ + n[x] * b + 2) >> 2; o[x] = mix ? (o[x] + v + 1) >> 1 : v; } }
	} else {
		const int b_ = 4 - b, a_ = 4 - a; for (; h--; o += line, s += line) { const u8 *n = s + line; int l = s[0] * b_ + n[0] * b; for (int x = 0; x < w; x++) { const int r = s[x + 1] * b_ + n[x + 1] * b, v = (l * a_ + r * a + 8) >> 4; l = r; o[x] = mix ? (o[x] + v + 1) >> 1 : v; } }
	}
}
/* h: lines of brightness in the small picture; to and from: 0 the whole picture, 1 the upper field, 2 the lower one; x, y: in points of that */
static void predict(const Plane *o, const Plane *s, int x, int y, int h, int to, int from, int mx, int my, int mix) {
	const int lace = to != 0, line = mpeg.line << lace, tall = mpeg.h >> lace;
	for (int c = 0; c < 3; c++) {
		const int k = c != 0, w = 8 >> k, n = h >> k, l = line >> k; int a = x >> k, b = y >> k, vx = k ? mx / 2 : mx, vy = k ? my / 2 : my; u8 *d = (c ? o->c[c - 1] : o->y) + b * l + a + (to == 2 ? l >> 1 : 0);
		a += vx >> 2; b += vy >> 2; vx &= 3; vy &= 3; const int right = (mpeg.w >> k) - w, low_end = (tall >> k) - n; if (a < 0) a = vx = 0; else if (a >= right) { a = right; vx = 0; } if (b < 0) b = vy = 0; else if (b >= low_end) { b = low_end; vy = 0; }
		move(d, (c ? s->c[c - 1] : s->y) + b * l + a + (from == 2 ? l >> 1 : 0), l, w, n, vx, vy, mix);
	}
}
static const Plane *from_picture(int s, int f) {    /* f: a field that is wanted */
	if (type == B) return &pic[s ? newer : !newer]; if (structure != 3 && second && f != structure) return &pic[!newer]; return &pic[newer];      /* the second field of a picture goes by the first */
}
static int kind, moves;                             /* of the macroblock before: for those that are left out. kind: 1 by fields, 2 as a whole, 3 both */
static void guess(const Plane *o, int mx, int my) {
	int mix = 0;
	for (int s = 0; s < 2; s++) {
		if (!(moves & (s ? BACK : FORTH))) continue;
		if (structure == 3) {
			if (kind == 2) predict(o, from_picture(s, 0), mx * 8, my * 8, 8, 0, 0, pmv[0][s][0], pmv[0][s][1], mix);
			else for (int r = 0; r < 2; r++) predict(o, from_picture(s, 0), mx * 8, my * 4, 4, r + 1, field_of[r][s] + 1, pmv[r][s][0], pmv[r][s][1] >> 1, mix);
		} else if (kind != 2) predict(o, from_picture(s, field_of[0][s] + 1), mx * 8, my * 8, 8, structure, field_of[0][s] + 1, pmv[0][s][0], pmv[0][s][1], mix);
		else for (int r = 0; r < 2; r++) predict(o, from_picture(s, field_of[r][s] + 1), mx * 8, my * 8 + r * 4, 4, structure, field_of[r][s] + 1, pmv[r][s][0], pmv[r][s][1], mix);
		mix = 1;
	}
}
static void vectors(int s) {
	const int rx = fcode[s][0] - 1, ry = fcode[s][1] - 1;
	if (structure == 3 && kind == 2) { pmv[0][s][0] = pmv[1][s][0] = motion(pmv[0][s][0], rx); pmv[0][s][1] = pmv[1][s][1] = motion(pmv[0][s][1], ry); return; }
	if (kind == 3) {                                /* made of two fields each; here only the nearer one is taken */
		int x = motion(pmv[0][s][0], rx), dx = dual(), y = motion(structure == 3 ? pmv[0][s][1] >> 1 : pmv[0][s][1], ry), dy = dual(); (void)dx; (void)dy; if (structure == 3) y *= 2;
		pmv[0][s][0] = pmv[1][s][0] = x; pmv[0][s][1] = pmv[1][s][1] = y; field_of[0][s] = structure == 3 ? 0 : structure - 1; field_of[1][s] = 1; return;
	}
	const int two = structure == 3 || kind == 2;
	for (int r = 0; r <= two; r++) { field_of[r][s] = bits(1); pmv[r][s][0] = motion(pmv[r][s][0], rx); pmv[r][s][1] = structure == 3 ? motion(pmv[r][s][1] >> 1, ry) * 2 : motion(pmv[r][s][1], ry); }
	if (!two) { pmv[1][s][0] = pmv[0][s][0]; pmv[1][s][1] = pmv[0][s][1]; }
}
static void no_motion(void) { memset(pmv, 0, sizeof pmv); moves = FORTH; kind = structure == 3 ? 2 : 1; field_of[0][0] = structure - 1; }

/* ---- a slice: macroblocks in a row */
static int distance(void) {
	int n = 0;
	for (;;) {
		const u32 v = buf; if (v >> 31) { DROP(1); MORE(); return n + 1; }
		if (v >= 0x10000000) { const u8 *t = MBA_5[(v >> 27) - 2]; DROP(t[1]); MORE(); return n + t[0] + 1; }
		if (v >= 0x03000000) { const u8 *t = MBA_11[(v >> 21) - 24]; DROP(t[1]); MORE(); return n + t[0] + 1; }
		if (v >> 21 != 8) return 0; DROP(11); MORE(); n += 33;
	}
}
static void slice_of(const Plane *o, int my, const u8 *p) {
	bits_at(p); qs = -1; quants(bits(5)); while (buf >> 31) { bits(9); } bits(1);
	const int tall = structure == 3 ? down : (down + 1) / 2, line = mpeg.line << (structure != 3), half = line >> 1; int mx = -1; if (my >= tall) return;
	dc[0] = dc[1] = dc[2] = 128 << precision; no_motion();
	while (from_ - 4 < stop) {
		int n = distance(); if (!n) { mpeg.bad++; return; }
		if (n > 1 && mx >= 0) {
			dc[0] = dc[1] = dc[2] = 128 << precision; if (type == P) no_motion(); else if (structure == 3) kind = 2; else { kind = 1; field_of[0][0] = field_of[0][1] = structure - 1; }
			while (--n) { if (++mx >= wide) { mx = 0; if (++my >= tall) return; } guess(o, mx, my); }
		} else if (mx < 0) mx += n - 1;
		if (++mx >= wide) { mx = 0; if (++my >= tall) return; }
		const u32 v = buf; const u8 *t; u32 m; if (type == I) { m = v >> 31 ? INTRA : INTRA | QUANT; DROP(v >> 31 ? 1 : 2); } else if (type == P) { if (v >> 27) { t = MB_P[v >> 27]; m = t[0]; DROP(t[1]); } else { m = INTRA | QUANT; DROP(6); } } else { t = MB_B[v >> 26]; m = t[0]; DROP(t[1]); } MORE();
		int lace = 0, how = structure == 3 ? 2 : 1;
		if (m & (FORTH | BACK) && !(structure == 3 && frame_only)) how = bits(2); if (structure == 3 && !frame_only && m & (INTRA | PATTERN)) lace = bits(1); if (m & QUANT) quants(bits(5));
		u8 *y = o->y + my * 8 * line + mx * 8 + (structure == 2 ? half : 0); const int yl = lace ? line * 2 : line, yd = lace ? line : line * 4; u8 *c0 = o->c[0] + my * 4 * half + mx * 4 + (structure == 2 ? half >> 1 : 0), *c1 = o->c[1] + (c0 - o->c[0]);
		if (m & INTRA) {
			if (conceal) { kind = how; if (structure != 3) kind = 1; else kind = 2; vectors(0); bits(1); } else memset(pmv, 0, sizeof pmv); moves = 0;
			if (!intra_block(0, y, yl) || !intra_block(0, y + 4, yl) || !intra_block(0, y + yd, yl) || !intra_block(0, y + yd + 4, yl) || !intra_block(1, c0, half) || !intra_block(2, c1, half)) { mpeg.bad++; memset(co, 0, sizeof co); far_ = 0; return; }
		} else {
			dc[0] = dc[1] = dc[2] = 128 << precision;
			if (m & (FORTH | BACK)) { kind = how; moves = m & (FORTH | BACK); if (m & FORTH) vectors(0); if (m & BACK) vectors(1); } else no_motion();
			guess(o, mx, my);
			if (m & PATTERN) {
				const u32 w = buf; t = w >= 0x20000000 ? CBP_7[(w >> 25) - 16] : CBP_9[w >> 23]; DROP(t[1]); MORE(); const int which = t[0]; int ok = 1;
				if (which & 32) { ok = coefficients(0, 0); put(y, yl, 1); } if (ok && which & 16) { ok = coefficients(0, 0); put(y + 4, yl, 1); } if (ok && which & 8) { ok = coefficients(0, 0); put(y + yd, yl, 1); } if (ok && which & 4) { ok = coefficients(0, 0); put(y + yd + 4, yl, 1); }
				if (ok && which & 2) { ok = coefficients(0, 0); put(c0, half, 1); } if (ok && which & 1) { ok = coefficients(0, 0); put(c1, half, 1); } if (!ok) { mpeg.bad++; return; }
			}
		}
		if (!(buf >> 9)) return;                    /* 23 zeros: the end */
	}
}

/* four bytes at once as long as none of them is 0 */
const u8 *mpeg_code(const u8 *p, const u8 *end) {
	for (end -= 3; p < end; ) {
		if (!((size_t)p & 3)) { while (p + 4 <= end) { const u32 w = *(const u32 *)p; if ((w - 0x01010101) & ~w & 0x80808080) break; p += 4; } if (p >= end) break; }
		if (p[2] > 1) p += 3; else if (!(p[0] | p[1]) && p[2] == 1) return p; else p++;
	}
	return end;
}

/* ---- the whole */
static void sequence(const u8 *p) {
	static const int rates[9] = { 25000, 23976, 24000, 25000, 29970, 30000, 50000, 59940, 60000 };
	const int w = p[0] << 4 | p[1] >> 4, h = (p[1] & 15) << 8 | p[2]; mpeg.rate = rates[(p[3] & 15) < 9 ? p[3] & 15 : 0]; bits_at(p + 7); bits(6);
	if (bits(1)) for (int i = 0; i < 64; i++) matrix[0][zigzag[i]] = bits(8); else memcpy(matrix[0], usual, 64);
	if (bits(1)) for (int i = 0; i < 64; i++) matrix[1][zigzag[i]] = bits(8); else memset(matrix[1], 16, 64);
	wide = (w + 15) / 16; down = (h + 15) / 16; down = (down + 1) & ~1; if (mpeg.w == wide * 8 && mpeg.h == down * 8) return;
	mpeg.w = wide * 8; mpeg.h = down * 8; mpeg.line = (mpeg.w + 31) & ~31; have = 0; second = 0; u32 a = 0; const u32 y = mpeg.line * mpeg.h;
	for (int i = 0; i < 3; i++) { pic[i].y = room + a; a += y; pic[i].c[0] = room + a; a += y / 4; pic[i].c[1] = room + a; a += y / 4; } across = a; if (a > room_n) mpeg.w = mpeg.h = 0;
}
u32 mpeg_start(u8 *to, u32 n) { if (!made) make(); memset(&mpeg, 0, sizeof mpeg); room = to; room_n = n; have = newer = second = 0; across = 0; memset(co, 0, sizeof co); far_ = 0; return 0; }
int mpeg_picture(const u8 *p, const u8 *end, int hurry) {
	int drawn = 0, show = 0; const Plane *o = NULL; stop = end;
	for (; (p = mpeg_code(p, end)) + 4 < end; ) {
		const int c = p[3]; const u8 *d = p + 4; p = d;
		if (c == 0xB3) { if (d + 136 < end || d + 8 < end) sequence(d); }
		else if (!c) { type = d[1] >> 3 & 7; structure = 3; precision = 0; top_first = 0; frame_only = linear = 1; conceal = b15 = 0; low_ = low[0]; fcode[0][0] = fcode[0][1] = (d[3] & 7) << 1 | d[4] >> 7; fcode[1][0] = fcode[1][1] = d[4] >> 3 & 15; drawn = 0; }
		else if (c == 0xB5) {
			if (d[0] >> 4 == 3) { bits_at(d); bits(4); for (int m = 0; m < 2; m++) if (bits(1)) for (int i = 0; i < 64; i++) matrix[m][zigzag[i]] = bits(8); }
			if (d[0] >> 4 != 8) continue; fcode[0][0] = d[0] & 15; fcode[0][1] = d[1] >> 4; fcode[1][0] = d[1] & 15; fcode[1][1] = d[2] >> 4; precision = d[2] >> 2 & 3; structure = d[2] & 3; top_first = d[3] >> 7; frame_only = d[3] >> 6 & 1;
			conceal = d[3] >> 5 & 1; linear = !(d[3] >> 4 & 1); b15 = d[3] >> 3 & 1; low_ = low[d[3] >> 2 & 1]; if (!structure) structure = 3;
		} else if (c && c < 0xB0) {
			if (!mpeg.w || type < I || type > B) return 0;
			if (!drawn) {
				drawn = 1; if (structure == 3) second = 0;
				if (type == B) { if (have < 2) return 0; if (hurry) { mpeg.left_out++; if (structure != 3) second = !second; return 0; } o = &pic[2]; if (!second) { mpeg.out = *o; show = structure == 3; } else show = 1; }
				else if (!second) { if (type == P && !have) return 0; if (have) { mpeg.out = pic[newer]; show = 1; } o = &pic[!newer]; }
				else o = &pic[!newer];
				if (fcode[0][0] == 0 || (type == B && !fcode[1][0])) { mpeg.bad++; return 0; }
			}
			slice_of(o, c - 1, d);
		}
	}
	if (!drawn) return 0;
	if (structure != 3) { second = !second; if (second) return type == B ? 0 : show; }
	if (type != B) { newer = !newer; if (have < 2) have++; } return show;
}
int mpeg_rest(void) { if (!have) return 0; mpeg.out = pic[newer]; have = 0; return 1; }
