/* The graphics chip of the PS2. Its polygons become polygons of the PowerVR, its textures textures of the PowerVR: nothing is
 * painted here. Only what programs send to its memory is kept, to make textures from it.
 * (c) 2027 Pascal Papara. GPL v3 or later. */
#include <string.h>
#include <stdlib.h>
#include <math.h>
#include "draw.h"
enum { PRIM, RGBAQ, ST, UV, XYZF2, XYZ2, TEX0, CLAMP = 8, FOG = 10, XYZF3 = 12, XYZ3, TEX1 = 0x14, TEX2 = 0x16, XYOFFSET = 0x18, PRMODECONT = 0x1A, PRMODE, TEXCLUT, TEXA = 0x3B, FOGCOL = 0x3D, TEXFLUSH = 0x3F,
       SCISSOR = 0x40, ALPHA = 0x42, TEST = 0x47, FBA = 0x4A, FRAME = 0x4C, ZBUF = 0x4E, BITBLTBUF = 0x50, TRXPOS, TRXREG, TRXDIR, HWREG, SIGNAL = 0x60, FINISH, LABEL };
enum { CT32 = 0, CT24 = 1, CT16 = 2, CT16S = 10, T8 = 19, T4 = 20, T8H = 27, T4HL = 36, T4HH = 44, Z32 = 48, Z24 = 49, Z16 = 50, Z16S = 58 };
static u64 reg[128]; static u64 csr_sig; static u32 csr, imr, priv[32][2]; static int dirty;
#define BITS(v, from, n) ((u32)((v) >> (from)) & ((1u << (n)) - 1))

/* ---- the memory: 16384 blocks of 256 bytes. Inside of a block the points lie in lines here, not in the order of the chip;
 * form[] says what kind of points they are. Blocks that are read as another kind are brought into the other order */
static const u8 block32[32] = { 0,1,4,5,16,17,20,21, 2,3,6,7,18,19,22,23, 8,9,12,13,24,25,28,29, 10,11,14,15,26,27,30,31 };
static const u8 block16[32] = { 0,2,8,10, 1,3,9,11, 4,6,12,14, 5,7,13,15, 16,18,24,26, 17,19,25,27, 20,22,28,30, 21,23,29,31 };
static const u8 block16s[32] = { 0,2,16,18, 1,3,17,19, 8,10,24,26, 9,11,25,27, 4,6,20,22, 5,7,21,23, 12,14,28,30, 13,15,29,31 };
static u8 form[16384]; enum { F_32, F_16, F_8, F_4 };
static u32 stamp, page_stamp[512]; static u8 page_cpu[512];     /* when something changed in a page, and whether the program sent it */
static u8 *const mem_(void) { return mem_base + GSMEM_AT; }
typedef struct { u8 f, lx, ly, px, py, bits, flip; const u8 *table; } Kind;     /* logarithms of the sizes of a block and a page, in points */
static const Kind *kind_of(int psm) {
	static const Kind k32 = { F_32, 3, 3, 6, 5, 32, 0, block32 }, k16 = { F_16, 4, 3, 6, 6, 16, 0, block16 }, k16s = { F_16, 4, 3, 6, 6, 16, 0, block16s }, k8 = { F_8, 4, 4, 7, 6, 8, 0, block32 }, k4 = { F_4, 5, 4, 7, 7, 4, 0, block16 },
		z32 = { F_32, 3, 3, 6, 5, 32, 24, block32 }, z16 = { F_16, 4, 3, 6, 6, 16, 24, block16 }, z16s = { F_16, 4, 3, 6, 6, 16, 24, block16s };
	switch (psm) { case CT16: return &k16; case CT16S: return &k16s; case T8: return &k8; case T4: return &k4; case Z32: case Z24: return &z32; case Z16: return &z16; case Z16S: return &z16s; } return &k32;
}
static inline u32 block_at(const Kind *k, u32 bp, u32 bw, u32 x, u32 y) {       /* bw: in 64 points */
	u32 pages = (y >> k->py) * (k->px == 7 ? bw >> 1 : bw) + (x >> k->px), nx = k->px - k->lx;
	return (bp + pages * 32 + (k->table[(((y >> k->ly) & ((1 << (k->py - k->ly)) - 1)) << nx) | ((x >> k->lx) & ((1 << nx) - 1))] ^ k->flip)) & 16383;
}
static u16 col32[64], col16[128], col8[256], col4[512];
static void tables(void) {
	static const u8 c8[8] = { 0, 4, 16, 20, 32, 36, 48, 52 };
	for (int y = 0; y < 8; y++) for (int x = 0; x < 8; x++) col32[y * 8 + x] = (y >> 1) * 16 + (y & 1) * 2 + (x >> 1) * 4 + (x & 1);
	for (int y = 0; y < 8; y++) for (int x = 0; x < 16; x++) col16[y * 16 + x] = (y >> 1) * 32 + (y & 1) * 4 + ((x & 7) >> 1) * 8 + (x & 1) * 2 + (x >> 3);
	for (int y = 0; y < 16; y++) for (int x = 0; x < 16; x++) { int c = y >> 2, r = y & 3, swap = (r >> 1) ^ (c & 1); col8[y * 16 + x] = c * 64 + (r >> 1) + (r & 1) * 8 + c8[(x & 7) ^ (swap ? 4 : 0)] + (x >> 3) * 2; }
	for (int y = 0; y < 16; y++) for (int x = 0; x < 32; x++) { int c = y >> 2, r = y & 3, swap = (r >> 1) ^ (c & 1); col4[y * 32 + x] = c * 128 + (r >> 1) + (r & 1) * 16 + c8[(x & 7) ^ (swap ? 4 : 0)] * 2 + (x >> 3) * 2; }
}
static void turn(u32 b, int to) {
	u8 raw[256], *p = mem_() + b * 256; int from = form[b]; if (from == to) return; form[b] = to;
	u32 any = 0; for (int i = 0; i < 64; i++) any |= ((u32 *)p)[i]; if (!any) return;
	switch (from) {
	case F_32: for (int i = 0; i < 64; i++) ((u32 *)raw)[col32[i]] = ((u32 *)p)[i]; break;
	case F_16: for (int i = 0; i < 128; i++) ((u16 *)raw)[col16[i]] = ((u16 *)p)[i]; break;
	case F_8: for (int i = 0; i < 256; i++) raw[col8[i]] = p[i]; break;
	default: memset(raw, 0, 256); for (int i = 0; i < 512; i++) raw[col4[i] >> 1] |= (p[i >> 1] >> (i & 1) * 4 & 15) << (col4[i] & 1) * 4;
	}
	switch (to) {
	case F_32: for (int i = 0; i < 64; i++) ((u32 *)p)[i] = ((u32 *)raw)[col32[i]]; break;
	case F_16: for (int i = 0; i < 128; i++) ((u16 *)p)[i] = ((u16 *)raw)[col16[i]]; break;
	case F_8: for (int i = 0; i < 256; i++) p[i] = raw[col8[i]]; break;
	default: memset(p, 0, 256); for (int i = 0; i < 512; i++) p[i >> 1] |= (raw[col4[i] >> 1] >> (col4[i] & 1) * 4 & 15) << (i & 1) * 4;
	}
}
static inline u8 *block(u32 b, int f) { if (unlikely(form[b] != f)) turn(b, f); return mem_() + b * 256; }
static u32 get_point(int psm, u32 bp, u32 bw, u32 x, u32 y) {
	const Kind *k = kind_of(psm); const u8 *p = block(block_at(k, bp, bw, x, y), k->f); u32 i = (y & ((1 << k->ly) - 1)) << k->lx | (x & ((1 << k->lx) - 1));
	switch (k->bits) { case 16: return ((u16 *)p)[i]; case 8: return p[i]; case 4: return p[i >> 1] >> (i & 1) * 4 & 15; }
	u32 v = ((u32 *)p)[i]; switch (psm) { case CT24: case Z24: return v & 0xFFFFFF; case T8H: return v >> 24; case T4HL: return v >> 24 & 15; case T4HH: return v >> 28; } return v;
}
static void changed(u32 b) { page_stamp[b >> 5] = ++stamp; }
static void put_point(int psm, u32 bp, u32 bw, u32 x, u32 y, u32 v) {
	const Kind *k = kind_of(psm); u32 b = block_at(k, bp, bw, x, y); u8 *p = block(b, k->f); u32 i = (y & ((1 << k->ly) - 1)) << k->lx | (x & ((1 << k->lx) - 1)), was, m = ~0u;
	page_cpu[b >> 5] = 1;
	switch (k->bits) {
	case 16: if (((u16 *)p)[i] != (u16)v) { ((u16 *)p)[i] = v; changed(b); } return;
	case 8: if (p[i] != (u8)v) { p[i] = v; changed(b); } return;
	case 4: { u8 n = (p[i >> 1] & ~(15 << (i & 1) * 4)) | (v & 15) << (i & 1) * 4; if (n != p[i >> 1]) { p[i >> 1] = n; changed(b); } } return;
	}
	switch (psm) { case CT24: case Z24: m = 0xFFFFFF; break; case T8H: m = 0xFF000000; v <<= 24; break; case T4HL: m = 0x0F000000; v = (v & 15) << 24; break; case T4HH: m = 0xF0000000; v <<= 28; break; }
	was = ((u32 *)p)[i]; v = (was & ~m) | (v & m); if (v != was) { ((u32 *)p)[i] = v; changed(b); }
}

/* ---- transfers */
static struct { int on, psm; u32 bp, bw, x0, y0, w, h, x, y; u32 rest[2]; int nrest, bits; } tx;
static int psm_bits(int psm) { switch (psm) { case CT24: case Z24: return 24; case CT16: case CT16S: case Z16: case Z16S: return 16; case T8: case T8H: return 8; case T4: case T4HL: case T4HH: return 4; } return 32; }
static void sent(u32 y0, u32 y1);
/* a piece of a line of a block. 1: it was something else before. Most of what comes is there already */
static inline int piece(u8 *to, const u8 *from, u32 bytes) {
	if (unlikely(((uintptr_t)to | (uintptr_t)from | bytes) & 3)) { if (!memcmp(to, from, bytes)) return 0; memcpy(to, from, bytes); return 1; }
	u32 *p = (u32 *)to; const u32 *s = (const u32 *)from; int n = bytes >> 2;
	while (*p == *s) { p++; s++; if (!--n) return 0; }
	do *p++ = *s++; while (--n); return 1;
}
/* a block with lines that begin 'step' bytes apart, all at even addresses */
static inline int whole(u32 *p, const u8 *from, u32 step, int words, int lines) {
	const u32 *s = (const u32 *)from; int k = 0; const u32 more = step - words * 4;
	for (; lines; lines--) { __builtin_prefetch((const u8 *)s + step); for (k = words; k; k--) { if (*p != *s) goto other; p++; s++; } s = (const u32 *)((const u8 *)s + more); } return 0;
other:
	for (;;) { do *p++ = *s++; while (--k); if (!--lines) return 1; s = (const u32 *)((const u8 *)s + more); __builtin_prefetch((const u8 *)s + step); k = words; }
}
/* points of three bytes, in a line of a block. The fourth one belongs to somebody else */
static inline int three(u32 *p, const u8 *s, u32 n) {
	u32 other = 0; const u32 m = 0xFFFFFF;
#define ONE(v) do { const u32 w = *p, x = (w & ~m) | (v); other |= w ^ x; *p++ = x; } while (0)
	if (!((uintptr_t)s & 3)) for (const u32 *q; n >= 4; n -= 4, s += 12) { q = (const u32 *)s; const u32 a = q[0], b = q[1], c = q[2]; ONE(a & m); ONE(a >> 24 | (b & 0xFFFF) << 8); ONE(b >> 16 | (c & 255) << 16); ONE(c >> 8); }
	for (; n; n--, s += 3) ONE(s[0] | s[1] << 8 | (u32)s[2] << 16); return other != 0;
}
static void tx_points(const u8 *s, u32 n) {         /* n points that begin at a byte */
	const Kind *k = kind_of(tx.psm);
	while (n && tx.y < tx.h) {
		u32 x = (tx.x0 + tx.x) & 2047, y = (tx.y0 + tx.y) & 2047, left = tx.w - tx.x; if (left > n) left = n;
		const u32 high = 1u << k->ly, step = tx.w * tx.bits >> 3;
		if (!tx.x && k->bits == tx.bits && !((x | tx.w) & ((1 << k->lx) - 1)) && !(y & (high - 1)) && tx.h - tx.y >= high && n >= tx.w << k->ly && !((uintptr_t)s & 3)) {      /* whole blocks, which is what most programs send */
			const int words = k->bits << k->lx >> 5;
			for (u32 c = 0; c < tx.w; c += 1 << k->lx) { const u32 b = block_at(k, tx.bp, tx.bw, (x + c) & 2047, y); page_cpu[b >> 5] = 1; if (whole((u32 *)block(b, k->f), s + (c * tx.bits >> 3), step, words, high)) changed(b); }
			s += step << k->ly; n -= tx.w << k->ly; tx.y += high; continue;
		}
		if (k->bits == tx.bits && !(tx.bits == 4 && (x & 1 || tx.x & 1))) {     /* pieces of blocks */
			const u32 m = (1 << k->lx) - 1, line = (y & ((1 << k->ly) - 1)) << k->lx, nx = k->px - k->lx, mx = (1 << nx) - 1, first = tx.bp + (y >> k->py) * (k->px == 7 ? tx.bw >> 1 : tx.bw) * 32; n -= left; tx.x += left;
			const u8 *row = k->table + (((y >> k->ly) & ((1 << (k->py - k->ly)) - 1)) << nx); const int lx = k->lx, px = k->px, bits = k->bits, f = k->f, flip = k->flip;      /* as in block_at() */
			while (left) {
				u32 c = m + 1 - (x & m), b = (first + (x >> px) * 32 + (row[(x >> lx) & mx] ^ flip)) & 16383; if (c > left) c = left; u32 bytes = (c * bits + 7) >> 3;
				page_cpu[b >> 5] = 1; if (piece(block(b, f) + ((line | (x & m)) * bits >> 3), s, bytes)) changed(b); s += bytes; x += c; left -= c;
			}
		} else {
			n -= left;
			if (tx.bits == 24) while (left) { u32 c = 8 - (x & 7), b = block_at(k, tx.bp, tx.bw, x, y); if (c > left) c = left; page_cpu[b >> 5] = 1; if (three((u32 *)block(b, F_32) + ((y & 7) << 3 | (x & 7)), s, c)) changed(b); s += c * 3; x += c; tx.x += c; left -= c; }
			else if (tx.bits == 4) { static int half; if (!tx.x) half = 0; for (; left; left--, tx.x++) { put_point(tx.psm, tx.bp, tx.bw, x++, y, half ? *s++ >> 4 : *s & 15); half ^= 1; } if (half && !n) { s++; half = 0; } }
			else for (; left; left--, tx.x++) { u32 v = tx.bits == 24 ? s[0] | s[1] << 8 | s[2] << 16 : tx.bits == 8 ? s[0] : tx.bits == 16 ? s[0] | s[1] << 8 : *(u32 *)s; s += tx.bits >> 3; put_point(tx.psm, tx.bp, tx.bw, x++, y, v); }
		}
		if (tx.x >= tx.w) { tx.x = 0; tx.y++; }
	}
	if (tx.y >= tx.h && tx.on) { tx.on = 0; sent(tx.y0, tx.y0 + tx.h); }
}
static void tx_some(const u32 *p, u32 qwords) {     /* lines need not begin at a word */
	if (tx.bits == 24) {
		const u8 *s = (const u8 *)p; u32 n = qwords * 16; static u8 keep[4]; if (!tx.x && !tx.y) tx.nrest = 0;
		if (tx.nrest) { while (tx.nrest < 3) { keep[tx.nrest++] = *s++; n--; } tx_points(keep, 1); if (!tx.on) return; }      /* one that lies in two packets */
		const u32 all = n / 3; tx.nrest = n - all * 3; tx_points(s, all); for (int i = 0; i < tx.nrest; i++) keep[i] = s[all * 3 + i]; return;
	}
	tx_points((const u8 *)p, qwords * 128 / tx.bits);
}
/* the last change in a rectangle */
static u32 rect_stamp(const Kind *k, u32 bp, u32 bw, u32 x, u32 y, u32 w, u32 h) {
	u32 m = 0; const u32 wide = k->px == 7 ? bw >> 1 : bw, x1 = (x + w - 1) >> k->px, y1 = (y + h - 1) >> k->py, more = (bp & 31) != 0;
	for (u32 j = y >> k->py; j <= y1; j++) for (u32 i = x >> k->px; i <= x1 + more; i++) { const u32 s = page_stamp[((bp >> 5) + j * wide + i) & 511]; if (s > m) m = s; } return m;
}
static void rect_sent(const Kind *k, u32 bp, u32 bw, u32 x, u32 y, u32 w, u32 h) {
	const u32 wide = k->px == 7 ? bw >> 1 : bw; for (u32 j = y >> k->py; j <= (y + h - 1) >> k->py; j++) for (u32 i = x >> k->px; i <= (x + w - 1) >> k->px; i++) page_cpu[((bp >> 5) + j * wide + i) & 511] = 1;
}
/* Copies inside of the memory. Some programs make the same one for every picture: as long as nothing has changed on either side there is nothing to do */
static struct { u64 b, t, r; u32 made; } moves[64]; static int nmoves;
/* the same for whole pages, in both directions: twin[page] was copied to this page at twin_at[page] */
static u16 twin[512]; static u32 twin_at[512];
static inline int twins(u32 a, u32 b) { return twin[b] == a && page_stamp[a] <= twin_at[b] && page_stamp[b] <= twin_at[b]; }
/* Many programs send their textures again for each picture. When the same comes from the same place, nobody has written there, and here it still
 * is as it came, then there is nothing to do */
static struct { const u32 *p; u32 n; u64 b, t, r; u32 state, made; u8 missed; } sends[256];
static void tx_data(const u32 *p, u32 qwords) {
	if (!tx.on || !tx.w) return; stats.gif += qwords; const u32 bytes = (tx.w * tx.h * tx.bits + 7) >> 3; if (tx.x || tx.y || bytes > qwords * 16 || bytes < 512) { tx_some(p, qwords); return; }
	__typeof__(sends[0]) *s = &sends[(((uintptr_t)p >> 4) ^ (uintptr_t)p >> 12) & 255]; const Kind *k = kind_of(tx.psm);
	if (s->p != p || s->n != bytes || s->b != reg[BITBLTBUF] || s->t != reg[TRXPOS] || s->r != reg[TRXREG]) { s->p = p; s->n = bytes; s->b = reg[BITBLTBUF]; s->t = reg[TRXPOS]; s->r = reg[TRXREG]; s->state = s->missed = 0; }
	else if (s->state) {
		if (s->state != mem_state(p, bytes, 0)) s->missed += s->missed < 255;
		else if (rect_stamp(k, tx.bp, tx.bw, tx.x0, tx.y0, tx.w, tx.h) <= s->made) {
#ifdef CHECK_KEPT                                   /* was that right? */
			{ const u32 was = stamp; static u32 right, wrong; tx_some(p, qwords); if (stamp != was) wrong++; else right++; if (!((right + wrong) & 255)) say("kept: %u right, %u wrong", right, wrong); stats.kept += bytes; return; }
#endif
			stats.kept += bytes; rect_sent(k, tx.bp, tx.bw, tx.x0, tx.y0, tx.w, tx.h); tx.on = 0; sent(tx.y0, tx.y0 + tx.h); return; }
	}
	const u32 before = stamp; tx_some(p, qwords); s->made = stamp; s->state = stamp == before && (s->missed < 8 || !(frames & 63)) ? mem_state(p, bytes, 1) : 0;
}
static void tx_start(void) {
	u64 b = reg[BITBLTBUF], t = reg[TRXPOS], r = reg[TRXREG]; u32 w = BITS(r, 0, 12), h = BITS(r, 32, 12), dir = reg[TRXDIR] & 3;
	if (dir == 2) {
		u32 sb = BITS(b, 0, 14), sw = BITS(b, 16, 6), db = BITS(b, 32, 14), dw = BITS(b, 48, 6), sx = BITS(t, 0, 11), sy = BITS(t, 16, 11), dx = BITS(t, 32, 11), dy = BITS(t, 48, 11), d = BITS(t, 59, 2); int sp = BITS(b, 24, 6), dp = BITS(b, 56, 6);
		const Kind *ks = kind_of(sp), *kd = kind_of(dp); int m_ = 0; if (!w || !h) { tx.on = 0; return; }
		while (m_ < 64 && !(moves[m_].b == b && moves[m_].t == t && moves[m_].r == r)) m_++; const u32 before = stamp;
		if (m_ < 64 && moves[m_].made && rect_stamp(ks, sb, sw, sx, sy, w, h) <= moves[m_].made && rect_stamp(kd, db, dw, dx, dy, w, h) <= moves[m_].made) goto moved;
		const u32 lx = 1u << ks->lx, ly = 1u << ks->ly, rows_s = ((sy + h - 1) >> ks->py) * (ks->px == 7 ? sw >> 1 : sw) + ((sx + w - 1) >> ks->px) + 1, rows_d = ((dy + h - 1) >> kd->py) * (kd->px == 7 ? dw >> 1 : dw) + ((dx + w - 1) >> kd->px) + 1;      /* pages from the first to the last */
		if (sp == dp && psm_bits(sp) == ks->bits && !d && !((sx | dx | w) & (lx - 1)) && !((sy | dy | h) & (ly - 1)) && (sb + rows_s * 32 <= db || db + rows_d * 32 <= sb) && sb + rows_s * 32 <= 16384 && db + rows_d * 32 <= 16384)      /* whole blocks */
			for (u32 py = (sb | db) & 31 || (sx | dx) & ((1 << ks->px) - 1) || (sy | dy) & ((1 << ks->py) - 1) ? 0 : 1 << ks->py, px = 1 << ks->px, Y = 0; Y < h; Y += py ? py : h) for (u32 X = 0; X < w; X += py ? px : w) {
			const u32 high = py ? py : h, wide = py ? px : w, all = py && Y + py <= h && X + px <= w, pa = (sb + ((sy + Y) >> ks->py) * (ks->px == 7 ? sw >> 1 : sw) * 32 + ((sx + X) >> ks->px) * 32) >> 5 & 511, pb = (db + ((dy + Y) >> ks->py) * (ks->px == 7 ? dw >> 1 : dw) * 32 + ((dx + X) >> ks->px) * 32) >> 5 & 511;
			if (all && (twins(pa, pb) || twins(pb, pa))) { page_cpu[pb] = 1; continue; }
			for (u32 y = Y; y < h && y < Y + high; y += ly) for (u32 x = X; x < w && x < X + wide; x += lx) {
				const u32 to = block_at(kd, db, dw, dx + x, dy + y); const u8 *from = block(block_at(ks, sb, sw, sx + x, sy + y), ks->f); page_cpu[to >> 5] = 1; if (whole((u32 *)block(to, kd->f), from, ks->bits << ks->lx >> 3, ks->bits << ks->lx >> 5, ly)) changed(to);
			}
			if (all) { twin[pb] = pa; twin_at[pb] = stamp; } }
		else if (sp == dp && ks->bits >= 8 && psm_bits(sp) == ks->bits && (!d || sb != db)) for (u32 i = 0; i < h; i++) {        /* pieces of blocks */
			const u32 j = d & 1 ? h - 1 - i : i, m = (1 << ks->lx) - 1, n = (1 << ks->ly) - 1; u32 x = sx, X = dx, left = w, y = sy + j, Y = dy + j; const int b8 = ks->bits >> 3;
			while (left) {
				u32 c = m + 1 - (x & m), c2 = m + 1 - (X & m), to = block_at(kd, db, dw, X, Y), from = block_at(ks, sb, sw, x, y); if (c > c2) c = c2; if (c > left) c = left;
				u8 line[64] __attribute__((aligned(4))); const u8 *s = block(from, ks->f) + ((y & n) << ks->lx | (x & m)) * b8; if (from == to) { memcpy(line, s, c * b8); s = line; } u8 *q = block(to, kd->f) + ((Y & n) << kd->lx | (X & m)) * b8;
				page_cpu[to >> 5] = 1; if (piece(q, s, c * b8)) changed(to); x += c; X += c; left -= c;
			}
		}
		else for (u32 i = 0; i < h; i++) for (u32 k = 0; k < w; k++) { u32 x = d & 2 ? w - 1 - k : k, y = d & 1 ? h - 1 - i : i; put_point(dp, db, dw, dx + x, dy + y, get_point(sp, sb, sw, sx + x, sy + y)); }
		if (m_ == 64) { m_ = nmoves++ & 63; moves[m_].b = b; moves[m_].t = t; moves[m_].r = r; } moves[m_].made = rect_stamp(ks, sb, sw, sx, sy, w, h) <= before ? stamp : 0;      /* not when it has written over what it read */
moved:
		tx.on = 0; tx.bp = db; tx.bw = dw; tx.psm = dp; tx.x0 = dx; tx.w = w; sent(dy, dy + h); return;
	}
	if (dir > 2) { tx.on = 0; return; }
	tx.on = dir == 0; if (dir) { tx.psm = BITS(b, 24, 6); tx.bp = BITS(b, 0, 14); tx.bw = BITS(b, 16, 6); tx.x0 = BITS(t, 0, 11); tx.y0 = BITS(t, 16, 11); } else { tx.psm = BITS(b, 56, 6); tx.bp = BITS(b, 32, 14); tx.bw = BITS(b, 48, 6); tx.x0 = BITS(t, 32, 11); tx.y0 = BITS(t, 48, 11); }
	tx.w = w; tx.h = h; tx.x = tx.y = 0; tx.nrest = 0; tx.bits = psm_bits(tx.psm);
}
u32 gs_read_back(u32 *to, u32 qwords) {
	u8 *o = (u8 *)to; u32 n = qwords * 128 / tx.bits; int half = 0;
	for (; n && tx.y < tx.h; n--) {
		u32 v = get_point(tx.psm, tx.bp, tx.bw, tx.x0 + tx.x, tx.y0 + tx.y);
		switch (tx.bits) { case 4: if (half) *o++ |= v << 4; else *o = v; half ^= 1; break; case 8: *o++ = v; break; case 16: *(u16 *)o = v; o += 2; break; case 24: o[0] = v; o[1] = v >> 8; o[2] = v >> 16; o += 3; break; default: *(u32 *)o = v; o += 4; }
		if (++tx.x == tx.w) { tx.x = 0; tx.y++; }
	}
	return qwords;
}

/* ---- palettes */
static u32 clut[512], clut_hash; static u16 clut16[256]; static int clut_kind;
static void clut_load(u64 t) {
	static u64 last; static u32 at_; u32 cbp = BITS(t, 37, 14), cpsm = BITS(t, 51, 4) == CT24 ? CT32 : BITS(t, 51, 4), csm = BITS(t, 55, 1), csa = BITS(t, 56, 5); int psm = BITS(t, 20, 6), n = psm == T8 || psm == T8H ? 256 : 16;
	u64 key = (t & 0x1FFFFFE000000000ull) | n | (csm ? reg[TEXCLUT] << 10 : 0); if (key == last && at_ == stamp) return; last = key; at_ = stamp;
	u32 to = (csa * 16) & (cpsm == CT32 ? 255 : 511), h = 2166136261u; clut_kind = cpsm;
	if (!csm) {
		const Kind *k = kind_of(cpsm);
		for (int b = 0; b < n; b += 8) {            /* eight in a row, always inside of a block */
			u32 pos = (b & 0xE0) | (b & 8) << 1 | (b & 16) >> 1, x = pos & 15, y = pos >> 4; const u8 *p = block(block_at(k, cbp, 1, x, y), k->f); u32 i = (y & 7) << k->lx | (x & ((1 << k->lx) - 1));
			for (int j = 0; j < 8; j++) { u32 v = k->bits == 32 ? ((u32 *)p)[i + j] : ((u16 *)p)[i + j]; clut[(to + b + j) & 511] = v; h = (h ^ v) * 16777619u; h ^= h >> 15; }
		}
	} else { u32 bw = BITS(reg[TEXCLUT], 0, 6), x = BITS(reg[TEXCLUT], 6, 6) * 16, y = BITS(reg[TEXCLUT], 12, 10); for (int i = 0; i < n; i++) { u32 v = get_point(cpsm, cbp, bw, x + i, y); clut[(to + i) & 511] = v; h = (h ^ v) * 16777619u; h ^= h >> 15; } }
	clut_hash = h;
}

/* ---- textures. Points get 16 bits; which ones depends on what is in their alpha */
typedef struct { u64 key; u32 pal, seen, made; s16 id, next; u32 used; u8 lw, lh, half, format, alpha; u16 first, pages; } Tex;
#define TEXTURES 1024
static Tex tex[TEXTURES]; static s16 heads[256]; static int ntex; static u32 clock_, scene_from;
static u32 pages_stamp(const Tex *t) { u32 m = 0; for (u32 i = 0; i < t->pages; i++) { u32 s = page_stamp[(t->first + i) & 511]; if (s > m) m = s; } return m; }
static inline u32 alpha2(u32 a) { return a >= 128 ? 255 : a * 2; }
static inline u16 pack(int f, u32 c) {              /* c: as on the PS2, 0xAABBGGRR */
	if (f == T_565) return (c & 0xF8) << 8 | (c >> 5 & 0x7E0) | (c >> 19 & 0x1F);
	if (f == T_1555) return (c >> 24 >= 64 ? 0x8000 : 0) | (c & 0xF8) << 7 | (c >> 6 & 0x3E0) | (c >> 19 & 0x1F);
	return (alpha2(c >> 24) >> 4) << 12 | (c & 0xF0) << 4 | (c >> 8 & 0xF0) | (c >> 20 & 15);
}
static u32 wide16(u32 v) { u64 a = reg[TEXA]; u32 r = v & 31, g = v >> 5 & 31, b = v >> 10 & 31, al = v >> 15 ? BITS(a, 32, 8) : (a >> 15 & 1 && !v) ? 0 : BITS(a, 0, 8); return (r << 3 | r >> 2) | (g << 3 | g >> 2) << 8 | (b << 3 | b >> 2) << 16 | al << 24; }
static u32 wide24(u32 v) { u64 a = reg[TEXA]; v &= 0xFFFFFF; return v | ((a >> 15 & 1) && !v ? 0 : BITS(a, 0, 8)) << 24; }
static int alpha_form(u32 a) { return a >= 127 ? 1 : a <= 1 ? 2 : 4; }       /* which kinds of alpha there are: bits */
static int tex_make(Tex *t) {
	const u64 k = t->key; const int psm = BITS(k, 20, 6), lw = t->lw, lh = t->lh; const u32 bp = BITS(k, 0, 14), bw = BITS(k, 14, 6), w = 1u << lw, h = 1u << lh; const Kind *kd = kind_of(psm);
	const int pal = psm == T8 || psm == T4 || psm == T8H || psm == T4HL || psm == T4HH; u32 kinds = 0, base = BITS(k, 56, 5) * 16; int f = T_565;
	if (t->alpha) {
		if (pal) { int n = psm == T8 || psm == T8H ? 256 : 16; for (int i = 0; i < n; i++) { u32 c = clut[(base + i) & 511]; kinds |= alpha_form((clut_kind == CT32 ? c : wide16(c)) >> 24); } }
		else if (psm == CT32 || psm == Z32) { for (u32 y = 0; y < h && !(kinds & 4); y += 8) for (u32 x = 0; x < w; x += 8) { const u32 *p = (const u32 *)block(block_at(kd, bp, bw, x, y), F_32); for (int i = 0; i < 64; i++) kinds |= alpha_form(p[i] >> 24); } }
		else if (psm == CT24 || psm == Z24) kinds = alpha_form(BITS(reg[TEXA], 0, 8)) | (reg[TEXA] >> 15 & 1 ? 2 : 0);
		else kinds = alpha_form(BITS(reg[TEXA], 0, 8)) | alpha_form(BITS(reg[TEXA], 32, 8)) | (reg[TEXA] >> 15 & 1 ? 2 : 0);
		f = kinds & 4 ? T_4444 : kinds & 2 ? T_1555 : T_565;
	}
	if (pal) { int n = psm == T8 || psm == T8H ? 256 : 16; for (int i = 0; i < n; i++) { u32 c = clut[(base + i) & 511]; clut16[i] = pack(f, clut_kind == CT32 ? c : wide16(c)); } }
	const int half = lw > 10 || lh > 10 || lw + lh > 19, sw = lw < 3 ? 3 - lw : 0, sh = lh < 3 ? 3 - lh : 0;        /* at least 8 x 8 */
	int id = draw_texture(t->id, 1 << (half ? lw - 1 : lw + sw), 1 << (half ? lh - 1 : lh + sh), f); if (id < 0) { t->id = -1; return -1; }
	t->id = id; t->half = half; t->format = f; static u16 rows[1024 * 16] __attribute__((aligned(32))); const u32 bh = 1u << kd->ly, bx = 1u << kd->lx;
	stats.tex++; stats.texels += w * h;
	if (half && psm == CT32 && f == T_565) {        /* a film: every other point of every other line, and only where there is a picture */
		const u32 width = bw * 64 < w ? bw * 64 : w; memset(rows, 0, w / 2 * 4 * 2);
		for (u32 y = 0; y < h; y += 8) {
			for (u32 x = 0; x < width; x += 8) { const u32 *s = (const u32 *)block(block_at(kd, bp, bw, x, y), F_32); u16 *o = rows + x / 2; for (int j = 0; j < 4; j++, s += 16, o += w / 2) for (int i = 0; i < 4; i++) { const u32 v = s[i * 2]; o[i] = (v & 0xF8) << 8 | (v >> 5 & 0x7E0) | (v >> 19 & 31); } }
			draw_rows(id, y / 2, 4, rows);
		}
		return 0;
	}
	for (u32 y = 0; y < h; y += bh) {
		for (u32 x = 0; x < w; x += bx) {
			const u8 *p = block(block_at(kd, bp, bw, x, y), kd->f); u16 *o = rows + x; const u32 cw = bx < w ? bx : w, ch = bh < h ? bh : h;
			for (u32 j = 0; j < ch; j++, o += w) switch (psm) {
				case T8: { const u8 *s = p + j * 16; for (u32 i = 0; i < cw; i++) o[i] = clut16[s[i]]; } break;
				case T4: { const u8 *s = p + j * 16; for (u32 i = 0; i < cw; i += 2, s++) { o[i] = clut16[*s & 15]; o[i + 1] = clut16[*s >> 4]; } } break;
				case CT16: case CT16S: case Z16: case Z16S: { const u16 *s = (const u16 *)p + j * 16; if (f == T_565) for (u32 i = 0; i < cw; i++) o[i] = (s[i] & 31) << 11 | (s[i] & 0x3E0) << 1 | (s[i] >> 10 & 31); else for (u32 i = 0; i < cw; i++) o[i] = pack(f, wide16(s[i])); } break;
				case CT32: case Z32: { const u32 *s = (const u32 *)p + j * 8; if (f == T_565) for (u32 i = 0; i < cw; i++) o[i] = pack(T_565, s[i]); else for (u32 i = 0; i < cw; i++) o[i] = pack(f, s[i]); } break;
				case CT24: case Z24: { const u32 *s = (const u32 *)p + j * 8; for (u32 i = 0; i < cw; i++) o[i] = pack(f, wide24(s[i])); } break;
				default: { const u32 *s = (const u32 *)p + j * 8; for (u32 i = 0; i < cw; i++) o[i] = clut16[psm == T8H ? s[i] >> 24 : psm == T4HL ? s[i] >> 24 & 15 : s[i] >> 28]; }
			}
		}
		if (half) { for (u32 j = 0; j < bh; j += 2) for (u32 x = 0; x < w; x += 2) rows[(j / 2) * (w / 2) + x / 2] = rows[j * w + x]; draw_rows(id, y / 2, bh / 2, rows); }
		else if (sw || sh) { static u16 big[8 * 1024]; for (u32 j = 0; j < 8; j++) for (u32 i = 0; i < w << sw; i++) big[j * (w << sw) + i] = rows[(j & (h - 1)) * w + (i & (w - 1))]; if (h <= 8) { draw_rows(id, 0, 8, big); } else for (u32 q = 0; q < bh; q += 8) { for (u32 j = 0; j < 8; j++) for (u32 i = 0; i < w << sw; i++) big[j * (w << sw) + i] = rows[(q + j) * w + (i & (w - 1))]; draw_rows(id, y + q, 8, big); } }
		else draw_rows(id, y, bh < h ? bh : h, rows);
	}
	return 0;
}
static void tex_drop(int n) {                       /* gives back those that were not used for the longest time */
	for (; n > 0; n--) { int b = -1; for (int i = 0; i < ntex; i++) if (tex[i].id >= 0 && (b < 0 || tex[i].used < tex[b].used)) b = i; if (b < 0) return; draw_free(tex[b].id); tex[b].id = -1; }
}
/* the memory of the PS2 needs place in the video memory (pages.c): textures that nobody looked at for a while can be made again */
void gs_gives(void) { for (int i = 0, n = 0; i < ntex && n < 8; i++) if (tex[i].id >= 0 && tex[i].used < scene_from && clock_ - tex[i].used > 2) { draw_free(tex[i].id); tex[i].id = -1; n++; } draw_gives(); }
static Tex *tex_get(u64 t0, int alpha) {
	const int psm = BITS(t0, 20, 6), pal = psm == T8 || psm == T4 || psm == T8H || psm == T4HL || psm == T4HH; int lw = BITS(t0, 26, 4), lh = BITS(t0, 30, 4); if (lw > 10) lw = 10; if (lh > 10) lh = 10;
	u64 key = (t0 & 0x3FFFFFFFFull) | (pal ? t0 & 0x1F00000000000000ull : 0) | (u64)alpha << 40; u32 p = pal ? clut_hash : 0; if (alpha && !(psm == CT32 || (pal && clut_kind == CT32))) p ^= (u32)reg[TEXA] * 31 + (u32)(reg[TEXA] >> 32) * 77;
	u32 h = ((u32)key ^ (u32)key >> 11 ^ (u32)(key >> 32) ^ p ^ p >> 9) * 2654435761u >> 24; Tex *t = NULL;
	for (int i = heads[h]; i >= 0; i = tex[i].next) if (tex[i].key == key && tex[i].pal == p) { t = &tex[i]; break; }
	if (!t) {
		if (ntex == TEXTURES) { for (int i = 0; i < ntex; i++) if (tex[i].id >= 0) draw_free(tex[i].id); ntex = 0; memset(heads, -1, sizeof heads); }
		t = &tex[ntex]; memset(t, 0, sizeof *t); t->key = key; t->pal = p; t->id = -1; t->lw = lw; t->lh = lh; t->alpha = alpha; t->next = heads[h]; heads[h] = ntex++;
		const Kind *k = kind_of(psm); u32 bw = BITS(t0, 14, 6), rows_ = ((1u << lh) + (1u << k->py) - 1) >> k->py, wide = k->px == 7 ? bw >> 1 : bw, cols = ((1u << lw) + (1u << k->px) - 1) >> k->px; t->first = BITS(t0, 0, 14) >> 5; u32 n = (rows_ - 1) * wide + (cols > wide && rows_ == 1 ? cols : cols) + ((t0 & 31) != 0); t->pages = n > 512 ? 512 : n ? n : 1;
	}
	t->used = clock_; if (t->seen == stamp && t->id >= 0) return t;
	u32 s = t->id >= 0 ? pages_stamp(t) : 0; t->seen = stamp; if (t->id >= 0 && s <= t->made) return t;
	t->made = stamp; if (t->id >= 0 && 0) draw_free(t->id);
	for (int tries = 0; tries < 6; tries++) { if (!tex_make(t)) return t; tex_drop(ntex / 8 + 4); }
	return t->id >= 0 ? t : NULL;
}

/* ---- the picture. There is one scene: all polygons for a screen in the memory of the chip. The PowerVR draws it from the
 * beginning each time, so it is kept after it was shown, until something covers all of it or another screen gets its turn */
static struct { int fb, any, unshown, blended, prims; } scene = { .fb = -1 };
static struct { int fb, bw, psm, w, h, two; } disp = { -1, 10, 0, 640, 448, 0 }; static int screens[4] = { -1, -1, -1, -1 }, flips, last_flip, shown_at, quiet, asked, calm;        /* asked: how often the program looked at the flags since it drew: it waits. calm: pictures without drawing */
static int shown[3] = { -1, -1, -1 };                /* the last ones on the screen. When two take turns nothing else is one, whatever it was before */
static int two_take_turns(void) { return shown[0] == shown[2] && shown[0] >= 0 && shown[1] >= 0; }
static int copied = -1;                               /* the scene that the program has copied to the screen: it is what one sees, without a copy */
static u32 copied_at; static int fresh;              /* fresh: how many boxes more may be the one that clears the next picture, and it need not reach the last line */
static struct { int on; u32 c; float y; } held;      /* the program clears the next picture at once, but may still draw on the one that is seen: this waits */
static void unhold(void);
static int waits(void) { return flips || (copied_at && frames - copied_at < 120); }       /* the program says itself when a picture is ready */
static int is_screen(int fb) { if (two_take_turns()) return fb == shown[0] || fb == shown[1]; for (int i = 0; i < 4; i++) if (screens[i] == fb) return 1; return 0; }
static struct { float a, k; int ok; int n; float q[16]; float z[16]; } fit;      /* 1/w = (z - a) * k */
static void fit_end(void) {
	if (fit.n < 6) { fit.n = 0; return; }
	int lo = 0, hi = 0; for (int i = 1; i < fit.n; i++) { if (fit.q[i] < fit.q[lo]) lo = i; if (fit.q[i] > fit.q[hi]) hi = i; }
	float dq = fit.q[hi] - fit.q[lo], dz = fit.z[hi] - fit.z[lo]; int n = fit.n; fit.n = 0; if (fit.q[lo] <= 0 || fit.q[hi] < fit.q[lo] * 1.02f || dz <= 0) return;
	float k = dq / dz, a = fit.z[lo] - fit.q[lo] / k; for (int i = 0; i < n; i++) { float e = (fit.z[i] - a) * k - fit.q[i]; if (fabsf(e) > dq * .04f + fit.q[i] * .01f) return; }
	fit.a = a; fit.k = k; fit.ok = 1;
}
static void strip_end(void);
void gs_show(void) { strip_end(); if (scene.any) { draw_show(); scene.unshown = 0; shown_at = frames; } fit_end(); dirty = 1; clock_++; }
static void scene_new(int fb) { draw_clear(); scene_from = clock_; copied = -1; held.on = 0; scene.fb = fb; scene.any = scene.unshown = scene.blended = scene.prims = 0; dirty = 1; }
static void mark(void) { scene.any = scene.unshown = 1; quiet = asked = calm = 0; }
static void scene_for(int fb) { if (scene.fb == fb) return; if (scene.unshown && is_screen(scene.fb)) gs_show(); scene_new(fb); }
static void quad(float x0, float y0, float x1, float y1, float z, float u0, float v0, float u1, float v1, u32 c0, u32 o) {
	Corner *p = draw_room(4);
	p[0] = (Corner){ VERTEX, x0, y0, z, u0, v0, c0, o }; p[1] = (Corner){ VERTEX, x1, y0, z, u1, v0, c0, o }; p[2] = (Corner){ VERTEX, x0, y1, z, u0, v1, c0, o }; p[3] = (Corner){ END, x1, y1, z, u1, v1, c0, o };
	draw_done(4);
}
/* what the program has sent to the screen itself: tiles of 128 x 128 points that are textures */
static u32 tiles_wanted[8]; static int tiles_any;
static void tiles_out(void) {
	if (!tiles_any) return; tiles_any = 0; const Kind *k = kind_of(disp.psm); int bw = disp.bw ? disp.bw : 10; float sx = 640.f / disp.w, sy = 480.f / disp.h; strip_end();
	for (int ty = 0; ty * 128 < disp.h; ty++) for (int tx_ = 0; tx_ * 128 < disp.w; tx_++) if (tiles_wanted[ty & 7] >> tx_ & 1) {
		u32 bp = scene.fb * 32 + (((ty * 128) >> k->py) * bw + ((tx_ * 128) >> 6)) * 32; u64 t0 = (bp & 16383) | (u64)bw << 14 | (u64)disp.psm << 20 | 7ull << 26 | 7ull << 30;
		Tex *t = tex_get(t0, 0); if (!t) continue; int w = disp.w - tx_ * 128 < 128 ? disp.w - tx_ * 128 : 128, h = disp.h - ty * 128 < 128 ? disp.h - ty * 128 : 128;
		Look l = { .tex = t->id, .list = scene.blended ? L_BLEND : L_OPAQUE, .depth = F_ALWAYS, .write = 1, .src = B_ONE, .plain = 1, .clamp_u = 1, .clamp_v = 1, .smooth = disp.w != 640 || disp.h != 480 };
		draw_look(&l); quad(tx_ * 128 * sx, ty * 128 * sy, (tx_ * 128 + w) * sx, (ty * 128 + h) * sy, 1e-9f, 0, 0, w / 128.f, h / 128.f, 0xFFFFFFFF, 0); mark();
	}
	memset(tiles_wanted, 0, sizeof tiles_wanted); dirty = 1;
}
static void tiles_ask(int fb, int y0, int y1, int x0, int x1) {       /* lines and columns of the screen that were sent */
	if (y1 > disp.h) y1 = disp.h; if (x1 > disp.w) x1 = disp.w; if (y0 >= y1 || x0 >= x1) return;
	if (held.on) unhold(); static int lines, from; if (copied == fb) { copied = -1; fresh = 64; }
	if (fb != scene.fb) scene_for(fb); else if (scene.prims) strip_end();
	if (scene.unshown && !waits() && y0 == 0 && x0 == 0) { tiles_out(); gs_show(); }
	if (y0 <= 0 && x0 <= 0 && x1 >= disp.w && (y1 >= disp.h)) { scene_new(fb); memset(tiles_wanted, 0, sizeof tiles_wanted); }
	if (x0 <= 0 && x1 >= disp.w && fresh) {         /* the next picture in pieces, and the lines below it are not used */
		if (y0 == 0) { lines = y1; from = scene.prims; } else if (y0 == lines && from == scene.prims) lines = y1; else lines = 0;
		if (lines >= disp.h * 7 / 8) { scene_new(fb); fresh = 0; }
	}
	for (int y = y0 / 128; y * 128 < y1; y++) for (int x = x0 / 128; x * 128 < x1; x++) tiles_wanted[y & 7] |= 1u << x;
	tiles_any = 1; mark();
}
static void sent(u32 y0, u32 y1) {                  /* a transfer is complete: was it to a screen? */
	if (tx.psm != CT32 && tx.psm != CT24 && tx.psm != CT16 && tx.psm != CT16S) return;
	if (kind_of(tx.psm)->bits != kind_of(disp.psm)->bits) return;      /* points of another size are no picture: a texture, in a place where a screen could be */
	u32 page = tx.bp >> 5; const Kind *k = kind_of(tx.psm); int bw = tx.bw ? tx.bw : 1;
	for (int i = 0; i < 4; i++) { int f = screens[i]; if (f < 0 || (int)page < f || disp.bw != bw || !is_screen(f)) continue; u32 rows_ = (page - f) / bw, col = (page - f) % bw; if ((rows_ << k->py) >= (u32)disp.h) continue; tiles_ask(f, y0 + (rows_ << k->py), y1 + (rows_ << k->py), tx.x0 + col * 64, tx.x0 + col * 64 + tx.w); return; }
}
static void display(void) {                         /* the registers of the video output have changed */
	u32 pm = priv[0][0]; int c = pm & 2 ? 1 : 0; if (!(pm & 3)) return; u32 fbl = priv[7 + c * 2][0], dl = priv[8 + c * 2][0], dh = priv[8 + c * 2][1], sm2 = priv[2][0];
	if ((pm & 3) == 3) { u32 o = priv[7][0]; if ((int)(o & 511) != disp.fb && (int)(fbl & 511) == disp.fb) { fbl = o; } }
	int fb = fbl & 511, bw = fbl >> 9 & 63, psm = fbl >> 15 & 31, mx = (dl >> 23 & 15) + 1, my = (dl >> 27 & 3) + 1, w = ((dh & 0xFFF) + 1) / mx, h = ((dh >> 12 & 0x7FF) + 1) / my, old = disp.fb; if (sm2 & 1 && sm2 & 2) h /= 2;
	if (psm == 18) psm = CT24;
	if (w < 64 || h < 64 || w > 2048) { w = 640; h = 448; } if (bw && w > bw * 64) w = bw * 64;
	if (w != disp.w || h != disp.h) dirty = 1; disp.fb = fb; disp.bw = bw; disp.psm = psm; disp.w = w; disp.h = h;
	if (fb != shown[0]) { shown[2] = shown[1]; shown[1] = shown[0]; shown[0] = fb; dirty = 1; } { int k = 0; while (k < 4 && screens[k] != fb) k++; if (k == 4) { static int n; screens[n++ & 3] = fb; dirty = 1; } }
	if (fb != old) {
		flips = frames - last_flip < 120 && old >= 0; last_flip = frames;
		if (scene.fb == fb) { tiles_out(); if (scene.unshown) gs_show(); }
		else { const Kind *k = kind_of(psm); int pages = bw * ((h + (1 << k->py) - 1) >> k->py), some = 0; for (int i = 0; i < pages; i++) some |= page_cpu[(fb + i) & 511]; if (some) { scene_for(fb); tiles_ask(fb, 0, h, 0, w); tiles_out(); gs_show(); } }
	}
}
void gs_vblank(int on) {
	if (!on) return; csr |= 8; if (!(imr & 0x800)) intc_raise(INTC_GS);
	csr ^= 1u << 13;                                /* the other half of the lines */
	if (frames - last_flip > 120) flips = 0;
	if (scene.unshown && copied >= 0 && copied == scene.fb) { tiles_out(); gs_show(); }
	else if (scene.unshown && (scene.fb == disp.fb || !is_screen(scene.fb)) && !waits() && (quiet || asked > 15 || ++calm > 2 || (int)frames - shown_at > 12)) { tiles_out(); gs_show(); }
}
void gs_waiting(void) { quiet = 1; }

/* ---- the state of the chip as the PowerVR knows it */
static struct {
	Look look; int skip, type, sprite_cover; float ofx, ofy, sx, sy, us, vs; float cx0, cy0, cx1, cy1; int clip, fst, tme, smooth, twice, twice_a; u32 fix_a; int has_fix, highlight; float zk, za; int region; float ru0, rv0;
} st;
static int blend(u64 a, Look *l) {                  /* (A - B) * C + D; 0: this is no mixing at all */
	int A = a & 3, B = a >> 2 & 3, C = a >> 4 & 3, D = a >> 6 & 3; u32 fix = BITS(a, 32, 8); st.has_fix = C != 0; st.fix_a = C == 2 ? alpha2(fix) : 255;
	if (A > 2) A = 2; if (B > 2) B = 2; if (D > 2) D = 2;
	static const u8 map[27][2] = {                  /* [A * 9 + B * 3 + D]: factors of the new and the old point */
		{ B_ONE, B_ZERO }, { B_ZERO, B_ONE }, { B_ZERO, B_ZERO },  { B_ONE, B_REST }, { B_ALPHA, B_REST }, { B_ALPHA, B_REST },  { B_ONE, B_ZERO }, { B_ALPHA, B_ONE }, { B_ALPHA, B_ZERO },
		{ B_REST, B_ALPHA }, { B_ZERO, B_ONE }, { B_ZERO, B_ALPHA },  { B_ONE, B_ZERO }, { B_ZERO, B_ONE }, { B_ZERO, B_ZERO },  { B_ONE, B_ALPHA }, { B_ZERO, B_ONE }, { B_ZERO, B_ALPHA },
		{ B_REST, B_ZERO }, { B_ZERO, B_DARK }, { B_ZERO, B_ZERO },  { B_ONE, B_REST }, { B_ZERO, B_REST }, { B_ZERO, B_ZERO },  { B_ONE, B_ZERO }, { B_ZERO, B_ONE }, { B_ZERO, B_ZERO } };
	const u8 *m = map[A * 9 + B * 3 + D]; l->src = m[0]; l->dst = m[1];
	if (C && st.fix_a == 255) { if (l->src == B_ALPHA) l->src = B_ONE; if (l->src == B_REST) l->src = B_ZERO; if (l->dst == B_ALPHA) l->dst = B_ONE; if (l->dst == B_REST) l->dst = B_ZERO; st.has_fix = 0; }
	return !(l->src == B_ONE && l->dst == B_ZERO);
}
static void setup(void) {
	dirty = 0; const u32 pr = reg[PRMODECONT] & 1 ? (u32)reg[PRIM] : (u32)((reg[PRMODE] & ~7ull) | (reg[PRIM] & 7)); const int c = pr >> 9 & 1; const u64 frame = reg[FRAME + c], zb = reg[ZBUF + c], test = reg[TEST + c], t0 = reg[TEX0 + c], sc = reg[SCISSOR + c], of = reg[XYOFFSET + c];
	Look l = { .tex = -1 }; int fb = BITS(frame, 0, 9); const int bw = BITS(frame, 16, 6), abe = pr >> 6 & 1; st.skip = 0; st.type = pr & 7; st.tme = pr >> 4 & 1; st.fst = pr >> 8 & 1; st.smooth = pr >> 3 & 1;
	st.ofx = BITS(of, 0, 16) / 16.f; st.ofy = BITS(of, 32, 16) / 16.f;
	/* where to */
	if (fb == disp.fb && fb != scene.fb) {
		if (st.tme && scene.any && BITS(t0, 0, 14) == (u32)scene.fb * 32 && (int)BITS(t0, 14, 6) == bw) { if (held.on) unhold(); if (scene.unshown) { tiles_out(); gs_show(); dirty = 0; } copied = scene.fb; copied_at = frames | 1; st.skip = 1; return; }
		if (copied >= 0 && copied == scene.fb) fb = copied;        /* still something on top */
		else if (held.on) { held.on = 0; scene.fb = fb; }
	} else if (fb == copied) { copied = -1; fresh = 64; }
	if (!is_screen(fb)) {
		if (disp.fb >= 0 && (two_take_turns() || bw != disp.bw || (fb == (int)BITS(zb, 0, 9) && is_screen(scene.fb)) || BITS(sc, 48, 11) < 199)) { st.skip = 1; return; }
		static int n; if (disp.fb < 0 && scene.fb != fb && scene.fb >= 0 && scene.any == 0) n = 0; screens[n++ & 3] = fb;
	}
	if ((u32)(frame >> 32) == 0xFFFFFFFF) { st.skip = 2; return; }
	if (scene.fb != fb) { scene_for(fb); dirty = 0; }
	st.sx = 640.f / disp.w; st.sy = 480.f / disp.h;
	float x0 = BITS(sc, 0, 11), x1 = BITS(sc, 16, 11) + 1, y0 = BITS(sc, 32, 11), y1 = BITS(sc, 48, 11) + 1; if (x1 > disp.w) x1 = disp.w; if (y1 > disp.h) y1 = disp.h; st.clip = x0 > 0 || y0 > 0 || x1 < disp.w || y1 < disp.h; st.cx0 = x0 * st.sx; st.cx1 = x1 * st.sx; st.cy0 = y0 * st.sy; st.cy1 = y1 * st.sy;
	if (x0 >= x1 || y0 >= y1) { st.skip = 1; return; }
	/* depth */
	const int zte = test >> 16 & 1, ztst = test >> 17 & 3; l.write = !(zb >> 32 & 1) && zte; l.depth = !zte ? F_ALWAYS : ztst == 0 ? F_NEVER : ztst == 1 ? F_ALWAYS : ztst == 2 ? F_NEAR_OR_SAME : F_NEARER; if (l.depth == F_NEVER) { st.skip = 1; return; }
	if (fit.ok) { st.za = fit.a; st.zk = fit.k; } else { st.za = -1; st.zk = 1e-5f; }
	/* how it mixes */
	const int ate = test & 1, atst = test >> 1 & 7, aref = BITS(test, 4, 8), afail = BITS(test, 12, 2); st.has_fix = 0; l.src = B_ONE; l.dst = B_ZERO; int mix = abe && blend(reg[ALPHA + c], &l); int cut = ate && (atst == 5 || atst == 6 || atst == 7) && !(atst == 5 && aref == 0);
	if (ate && atst == 0) { if (afail == 0 || afail == 2) { st.skip = 1; return; } if (afail == 1) l.write = 0; }
	if (!mix) { l.src = B_ONE; l.dst = B_ZERO; }
	l.texalpha = 1;
	/* textures */
	st.twice = st.twice_a = 1; st.highlight = 0; st.region = 0;
	if (st.tme) {
		const int tcc = t0 >> 34 & 1, tfx = t0 >> 35 & 3; Tex *t = tex_get(t0, tcc && (mix || cut)); if (!t) { st.skip = 1; return; }
		const u64 cl = reg[CLAMP + c]; const int wu = cl & 3, wv = cl >> 2 & 3; l.tex = t->id; l.clamp_u = wu == 1 || wu == 2; l.clamp_v = wv == 1 || wv == 2; l.smooth = reg[TEX1 + c] >> 5 & 1; l.texalpha = tcc && (mix || cut); st.us = 1.f / (1 << t->lw); st.vs = 1.f / (1 << t->lh);
		if (tfx == 1) { if (tcc) l.plain = 1; else st.twice = 2; } else if (tfx) { st.highlight = 1; l.offset = 1; }
	} else { st.twice = 0; }
	if (st.has_fix) { if (l.plain) { l.plain = 0; st.twice = 2; } l.texalpha = 0; }
	if (mix) { l.list = L_BLEND; }
	else if (cut && st.tme && !scene.blended) l.list = L_CUT;
	else if (cut && st.tme) { l.list = L_BLEND; l.src = B_ALPHA; l.dst = B_REST; }
	else if (scene.blended && l.depth == F_ALWAYS) l.list = L_BLEND;
	else l.list = L_OPAQUE;
	if (l.list == L_CUT && l.depth == F_ALWAYS) { l.list = L_BLEND; l.src = B_ALPHA; l.dst = B_REST; }
	st.look = l; draw_look(&l);
}

/* ---- corners */
typedef struct { Corner c; u32 z; } Vertex;
static Vertex vq[3]; static int vn; static float cur_s, cur_t, cur_q = 1; static u32 cur_uv, cur_rgba; static u32 col_in = 1, col_out, off_out; static int col_state = -1;
static Corner strip[64]; static int strip_n;
static void strip_end(void) {
	if (strip_n >= 3) { strip[strip_n - 1].flags = END; Corner *p = draw_room(strip_n); memcpy(p, strip, strip_n * sizeof(Corner)); draw_done(strip_n); }
	strip_n = 0;
}
static inline u32 twice(u32 c) { u32 m = c & 0x80808080, r = (c & 0x7F7F7F7F) << 1; return r | (m - (m >> 7)) | m; }
static void colour(void) {
	u32 c = cur_rgba, a = alpha2(c >> 24); col_in = c; col_state = st.twice | st.highlight << 2 | st.has_fix << 3 | st.fix_a << 4;
	if (st.twice == 1) c = twice(c); else if (st.twice == 2) c = 0xFFFFFF;
	if (st.has_fix) a = st.fix_a;
	col_out = a << 24 | (c & 255) << 16 | (c & 0xFF00) | (c >> 16 & 255); if (st.highlight) { u32 f = cur_rgba >> 24; off_out = f * 0x010101; } else off_out = 0;
}
static int lerp_cut(Corner *o, const Corner *in, int n, int axis, float at_, int keep_less) {     /* cuts a polygon at a line */
	int m = 0;
	for (int i = 0; i < n; i++) {
		const Corner *a = in + i, *b = in + (i + 1) % n; float pa = axis ? a->y : a->x, pb = axis ? b->y : b->x; int ia = keep_less ? pa <= at_ : pa >= at_, ib = keep_less ? pb <= at_ : pb >= at_;
		if (ia) o[m++] = *a;
		if (ia != ib) { float t = (at_ - pa) / (pb - pa), wa = a->z * (1 - t), wb = b->z * t, z = wa + wb, k = z > 0 ? 1 / z : 0; Corner *c = &o[m++]; c->x = a->x + (b->x - a->x) * t; c->y = a->y + (b->y - a->y) * t; c->z = z; c->u = (a->u * wa + b->u * wb) * k; c->v = (a->v * wa + b->v * wb) * k; c->oargb = a->oargb; u32 r = 0; for (int s = 0; s < 32; s += 8) { int x = a->argb >> s & 255, y = b->argb >> s & 255; r |= (u32)(x + (int)((y - x) * t)) << s; } c->argb = r; }
	}
	return m;
}
static void triangle(const Corner *a, const Corner *b, const Corner *c, u32 colour_) {
	Corner p[12], q[12]; p[0] = *a; p[1] = *b; p[2] = *c; if (!st.smooth) p[0].argb = p[1].argb = p[2].argb = colour_; int n = 3;
	if (st.clip) {
		float lx = fminf(fminf(a->x, b->x), c->x), hx = fmaxf(fmaxf(a->x, b->x), c->x), ly = fminf(fminf(a->y, b->y), c->y), hy = fmaxf(fmaxf(a->y, b->y), c->y);
		if (hx <= st.cx0 || lx >= st.cx1 || hy <= st.cy0 || ly >= st.cy1) return;
		if (lx < st.cx0) { n = lerp_cut(q, p, n, 0, st.cx0, 0); memcpy(p, q, sizeof q); } if (hx > st.cx1) { n = lerp_cut(q, p, n, 0, st.cx1, 1); memcpy(p, q, sizeof q); }
		if (ly < st.cy0) { n = lerp_cut(q, p, n, 1, st.cy0, 0); memcpy(p, q, sizeof q); } if (hy > st.cy1) { n = lerp_cut(q, p, n, 1, st.cy1, 1); memcpy(p, q, sizeof q); }
		if (n < 3) return;
	}
	Corner *o = draw_room(n); for (int i = 0, lo = 0, hi = n - 1; i < n; i++) { o[i] = p[i & 1 ? hi-- : lo++]; o[i].flags = i == n - 1 ? END : VERTEX; } draw_done(n);
}
static float cover_x, cover_x0; static u32 cover_colour, cover_y;
/* no space for more corners: programs that never clear the screen draw over their old picture for ever. What is there becomes a texture, and the ground of a new scene */
static int ground = -1;
static void fold(void) {
	float w = 0, h = 0; int t = draw_target(-1, &w, &h), was = ground; if (t < 0) return; draw_clear(); dirty = 1;
	Look l = { .tex = t, .list = L_OPAQUE, .depth = F_ALWAYS, .write = 1, .src = B_ONE, .plain = 1, .clamp_u = 1, .clamp_v = 1, .smooth = w < .6f };
	draw_look(&l); quad(0, 0, 640, 480, 1e-9f, 0, 0, w, h, 0xFFFFFFFF, 0); if (was >= 0) draw_free(was); ground = t; draw_look(&st.look);
}
static void begin(void) { if (held.on) { unhold(); draw_look(&st.look); } if (fresh) fresh--; if (tiles_any) { tiles_out(); setup(); } mark(); if (!(++scene.prims & 15) && draw_full()) fold(); stats.prims++; if (st.look.list == L_BLEND) scene.blended = 1; }
static struct { int on, page, bw; u64 t0; Corner a, b; } small;
static void covered(const Corner *b, int same) {       /* all of the screen has one colour, or one picture */
	if (scene.unshown && scene.prims > 64 / 2 + 1 && !waits() && same == 0) { gs_show(); }
	memset(page_cpu + scene.fb, 0, scene.fb + 150 < 512 ? 150 : 512 - scene.fb); scene_new(scene.fb); scene.prims = 0; (void)b;
}
static void unhold(void) { const u32 c = held.c; const float y = held.y; Look l = { .tex = -1, .list = L_OPAQUE, .depth = F_ALWAYS, .write = 1, .src = B_ONE }; covered(NULL, 1); draw_look(&l); quad(0, 0, 640, y, 1e-9f, 0, 0, 0, 0, c, 0); mark(); dirty = 1; }
static void sprite(void) {
	Corner *a = &vq[0].c, *b = &vq[1].c; float x0 = a->x, y0 = a->y, x1 = b->x, y1 = b->y, u0 = a->u, v0 = a->v, u1 = b->u, v1 = b->v, z = b->z; u32 c = b->argb, o = b->oargb;
	if (x0 > x1) { float t = x0; x0 = x1; x1 = t; t = u0; u0 = u1; u1 = t; } if (y0 > y1) { float t = y0; y0 = y1; y1 = t; t = v0; v0 = v1; v1 = t; }
	if (x0 == x1 || y0 == y1 || x1 <= st.cx0 || x0 >= st.cx1 || y1 <= st.cy0 || y0 >= st.cy1) return;
	if (x0 < st.cx0) { u0 += (u1 - u0) * (st.cx0 - x0) / (x1 - x0); x0 = st.cx0; } if (x1 > st.cx1) { u1 = u0 + (u1 - u0) * (st.cx1 - x0) / (x1 - x0); x1 = st.cx1; }
	if (y0 < st.cy0) { v0 += (v1 - v0) * (st.cy0 - y0) / (y1 - y0); y0 = st.cy0; } if (y1 > st.cy1) { v1 = v0 + (v1 - v0) * (st.cy1 - y0) / (y1 - y0); y1 = st.cy1; }
	/* many programs clear the screen with a row of narrow boxes */
	if (st.look.depth == F_ALWAYS && st.look.src == B_ONE && st.look.dst == B_ZERO && st.look.list != L_CUT && y0 <= 1 && (y1 >= 478 || (fresh && y1 >= 418))) {
		if (x0 <= 1) { cover_x = x1; cover_x0 = x0; cover_colour = c; } else if (x0 <= cover_x + .5f && c == cover_colour) cover_x = fmaxf(cover_x, x1); else cover_x = 0;
		if (cover_x >= 638.5f) {
			cover_x = 0; int whole = x0 <= 1, tme = st.tme; const float low = y1 >= 478 ? 480 : y1; if (fresh && !tme && scene.fb != disp.fb && waits() && !flips) { held.on = 1; held.c = c; held.y = low; return; }
			covered(b, 0);
			if (whole || !tme) { setup(); if (!tme) { st.look.write = 1; draw_look(&st.look); x0 = 0; y0 = 0; x1 = 640; y1 = low; z = 1e-9f; dirty = 1; } else dirty = 1; mark(); quad(x0, y0, x1, y1, z, u0, v0, u1, v1, c, o); return; }
		}
	} else if (st.look.list != L_OPAQUE) cover_x = 0;
	if (x1 - x0 > 560 && y1 - y0 > 440 && st.look.list == L_OPAQUE) memset(page_cpu + scene.fb, 0, scene.fb + 80 < 512 ? 80 : 512 - scene.fb);      /* what was sent there is gone */
	quad(x0, y0, x1, y1, z, u0, v0, u1, v1, c, o);
}
/* Boxes below the lines that are shown. It can be the other screen, when a program draws both as one high picture. Or a picture is made smaller there to be
 * the texture of the next box, as films are: then that box takes its points from where they came from */
static int below(void) {
	Corner *c[2] = { &vq[0].c, &vq[1].c }; const int n = reg[PRMODECONT] & 1 ? reg[PRIM] >> 9 & 1 : reg[PRMODE] >> 9 & 1; const u64 f = reg[FRAME + n], t0 = reg[TEX0 + n] & 0x3FFFFFFFFull; const int fb = BITS(f, 0, 9), bw = BITS(f, 16, 6) ? BITS(f, 16, 6) : 1, py = kind_of(BITS(f, 24, 6))->py;
	const float y0 = fminf(c[0]->y, c[1]->y) / st.sy, y1 = fmaxf(c[0]->y, c[1]->y) / st.sy;
	if (small.on && st.tme && st.fst && t0 == small.t0) {
		const int d = (int)(BITS(t0, 0, 14) >> 5) - small.page; const float off = d / small.bw * 32, v0 = fminf(c[0]->v, c[1]->v) / st.vs + off, v1 = fmaxf(c[0]->v, c[1]->v) / st.vs + off;
		if (d % small.bw == 0 && v0 > small.a.y - 1 && v1 < small.b.y + 1) for (int i = 0; i < 2; i++) {
			c[i]->u = small.a.u + (c[i]->u / st.us - small.a.x) * (small.b.u - small.a.u) / (small.b.x - small.a.x); c[i]->v = small.a.v + (c[i]->v / st.vs + off - small.a.y) * (small.b.v - small.a.v) / (small.b.y - small.a.y);
		}
	}
	if (y0 < disp.h || disp.h < 64) return 0;
	for (int i = 0; i < 4; i++) {
		const int d = screens[i] - fb, rows = d / bw << py; if (screens[i] < 0 || d <= 0 || d % bw || y0 < rows || y0 >= rows + disp.h || !is_screen(screens[i])) continue;
		for (int k = 0; k < 2; k++) c[k]->y -= rows * st.sy; scene_for(screens[i]); draw_look(&st.look); begin(); sprite(); dirty = 1; return 1;
	}
	if (st.tme && st.fst && py == 5 && st.look.list == L_OPAQUE && y1 > y0 && c[0]->x != c[1]->x) { small.on = 1; small.page = fb; small.bw = bw; small.t0 = t0; small.a = *c[0]; small.b = *c[1]; small.a.x /= st.sx; small.b.x /= st.sx; small.a.y /= st.sy; small.b.y /= st.sy; }
	return 1;
}
static void line_(const Corner *a, const Corner *b) {
	float dx = b->x - a->x, dy = b->y - a->y; Corner *p; float ox = 0, oy = 0; if (fabsf(dx) >= fabsf(dy)) oy = .5f * st.sy; else ox = .5f * st.sx; p = draw_room(4); u32 ca = st.smooth ? a->argb : b->argb;
	p[0] = *a; p[1] = *a; p[2] = *b; p[3] = *b; p[0].argb = p[1].argb = ca; p[0].x -= ox; p[0].y -= oy; p[1].x += ox; p[1].y += oy; p[2].x -= ox; p[2].y -= oy; p[3].x += ox; p[3].y += oy; for (int i = 0; i < 4; i++) p[i].flags = i == 3 ? END : VERTEX; draw_done(4);
}
static void corner(u32 x, u32 y, u32 z, int draw) {
	if (unlikely(dirty)) { strip_end(); setup(); }
	Vertex *v; const int need[8] = { 1, 2, 2, 3, 3, 3, 2, 9 };
	if (st.type == 5 && vn == 3) { vq[1] = vq[2]; vn = 2; } else if (st.type == 4 && vn == 3) { vq[0] = vq[1]; vq[1] = vq[2]; vn = 2; } else if (st.type == 2 && vn == 2) { vq[0] = vq[1]; vn = 1; }
	v = &vq[vn++];
	if (likely(!st.skip)) {
		Corner *c = &v->c; c->flags = VERTEX; c->x = (x * (1 / 16.f) - st.ofx) * st.sx; c->y = (y * (1 / 16.f) - st.ofy) * st.sy; float zf = ((float)z - st.za) * st.zk; if (zf < 1e-8f) zf = 1e-8f; c->z = zf;
		if (cur_rgba != col_in || col_state != (int)(st.twice | st.highlight << 2 | st.has_fix << 3 | st.fix_a << 4)) colour(); c->argb = col_out; c->oargb = off_out;
		if (st.tme) { if (st.fst) { c->u = (cur_uv & 0x3FFF) * (1 / 16.f) * st.us; c->v = (cur_uv >> 16 & 0x3FFF) * (1 / 16.f) * st.vs; } else { float k = cur_q == 1.f || cur_q == 0 ? 1.f : 1.f / cur_q; c->u = cur_s * k; c->v = cur_t * k; if (fit.n < 16 && st.type >= 3 && st.type <= 5 && (stats.prims & 3) == 0) { int n = fit.n; if (!n || fabsf(fit.q[n - 1] - cur_q) > cur_q * .01f) { fit.q[n] = cur_q; fit.z[n] = (float)z; fit.n++; } } } } else c->u = c->v = 0;
	}
	if (vn < need[st.type]) return;
	if (!draw || st.skip) { strip_end(); if (st.type == 3 || st.type == 6 || st.type == 1 || st.type == 0) vn = 0; return; }
	switch (st.type) {
	case 0: begin(); quad(vq[0].c.x, vq[0].c.y, vq[0].c.x + st.sx, vq[0].c.y + st.sy, vq[0].c.z, vq[0].c.u, vq[0].c.v, vq[0].c.u, vq[0].c.v, vq[0].c.argb, 0); vn = 0; break;
	case 1: begin(); line_(&vq[0].c, &vq[1].c); vn = 0; break;
	case 2: begin(); line_(&vq[0].c, &vq[1].c); break;
	case 3: begin(); triangle(&vq[0].c, &vq[1].c, &vq[2].c, vq[2].c.argb); vn = 0; break;
	case 4:
		if (st.clip || !st.smooth) { begin(); triangle(&vq[0].c, &vq[1].c, &vq[2].c, vq[2].c.argb); break; }
		if (strip_n == 0) { begin(); if (dirty) setup(); strip[0] = vq[0].c; strip[1] = vq[1].c; strip_n = 2; }
		strip[strip_n++] = vq[2].c; stats.prims++; if (strip_n == 64) { strip_end(); } break;
	case 5: begin(); triangle(&vq[0].c, &vq[1].c, &vq[2].c, vq[2].c.argb); break;
	case 6: if ((small.on || vq[1].c.y > 480) && below()) { vn = 0; break; } begin(); sprite(); vn = 0; break;
	}
}

/* ---- registers. FINISH takes some time: programs clear the flag after they have started to draw */
static u32 finish_prims; static void finished(u32 x) { (void)x; csr |= 2; if (!(imr & 0x200)) intc_raise(INTC_GS); }
static void gs_reg(int r, u64 v) {
	switch (r) {
	case PRIM: if (strip_n) strip_end(); if (reg[PRIM] != v) { reg[PRIM] = v; dirty = 1; } vn = 0; return;
	case RGBAQ: cur_rgba = (u32)v; { union { u32 i; float f; } q = { .i = (u32)(v >> 32) }; cur_q = q.f; } return;
	case ST: { union { u32 i; float f; } s = { .i = (u32)v }, t = { .i = (u32)(v >> 32) }; cur_s = s.f; cur_t = t.f; } return;
	case UV: cur_uv = (u32)v; return;
	case XYZF2: corner(v & 0xFFFF, v >> 16 & 0xFFFF, v >> 32 & 0xFFFFFF, 1); return;
	case XYZ2: corner(v & 0xFFFF, v >> 16 & 0xFFFF, (u32)(v >> 32), 1); return;
	case XYZF3: corner(v & 0xFFFF, v >> 16 & 0xFFFF, v >> 32 & 0xFFFFFF, 0); return;
	case XYZ3: corner(v & 0xFFFF, v >> 16 & 0xFFFF, (u32)(v >> 32), 0); return;
	case FOG: case 15: case TEXFLUSH: return;
	case TEX0: case TEX0 + 1: if (v >> 61) clut_load(v); reg[r] = v; dirty = 1; return;
	case TEX2: case TEX2 + 1: { u64 m = 0xFFFFFFE003F00000ull; reg[TEX0 + (r & 1)] = (reg[TEX0 + (r & 1)] & ~m) | (v & m); if (v >> 61) clut_load(reg[TEX0 + (r & 1)]); dirty = 1; } return;
	case TRXDIR: reg[r] = v; strip_end(); tx_start(); return;
	case HWREG: { u32 p[4] = { (u32)v, (u32)(v >> 32) }; if (tx.on) tx_points((u8 *)p, 64 / tx.bits); } return;
	case SIGNAL: csr_sig = (csr_sig & ~(v >> 32)) | (v & (v >> 32)); csr |= 1; if (!(imr & 0x100)) intc_raise(INTC_GS); return;
	case FINISH: { u32 n = stats.prims - finish_prims, t = 15000 + n * 60; finish_prims = stats.prims; kernel_after(t > 2000000 ? 2000000 : t, finished, 0); } return;
	case LABEL: { u64 m = v & 0xFFFFFFFF00000000ull; csr_sig = (csr_sig & ~m) | (v << 32 & m); } return;
	}
	if (reg[r & 127] != v) { reg[r & 127] = v; if (r < 0x50) dirty = 1; }
}
static struct { u32 loops, nreg, regs[2], flag, eop, at; } gif[4];
static inline void packed(int r, const u32 *p) {
	switch (r) {
	case RGBAQ: cur_rgba = (p[0] & 255) | (p[1] & 255) << 8 | (p[2] & 255) << 16 | (p[3] & 255) << 24; return;
	case ST: cur_s = ((float *)p)[0]; cur_t = ((float *)p)[1]; cur_q = ((float *)p)[2]; return;
	case UV: cur_uv = (p[0] & 0x3FFF) | (p[1] & 0x3FFF) << 16; return;
	case XYZF2: corner(p[0] & 0xFFFF, p[1] & 0xFFFF, p[2] >> 4 & 0xFFFFFF, !(p[3] >> 15 & 1)); return;
	case XYZ2: corner(p[0] & 0xFFFF, p[1] & 0xFFFF, p[2], !(p[3] >> 15 & 1)); return;
	case FOG: case 15: return;
	case 14: gs_reg(p[2] & 127, (u64)p[1] << 32 | p[0]); return;
	}
	gs_reg(r, (u64)p[1] << 32 | p[0]);
}
static int gif_some(int path, const u32 *p, u32 n, int once) {      /* once: until the end of the packet. Returns quadwords */
	const u32 *s = p, *e = p + n * 4;
	while (p < e) {
		if (!gif[path].loops) {
			if (once && gif[path].eop) { gif[path].eop = 0; break; }
			gif[path].loops = p[0] & 0x7FFF; gif[path].eop = p[0] >> 15 & 1; gif[path].flag = p[1] >> 26 & 3; gif[path].nreg = p[1] >> 28 ? p[1] >> 28 : 16; gif[path].regs[0] = p[2]; gif[path].regs[1] = p[3]; gif[path].at = 0;
			if (p[1] >> 14 & 1 && gif[path].loops && gif[path].flag == 0) gs_reg(PRIM, p[1] >> 15 & 0x7FF);
			p += 4; if (!gif[path].loops && once && gif[path].eop) { gif[path].eop = 0; break; } continue;
		}
		u32 *loops = &gif[path].loops, nr = gif[path].nreg; const u32 *r = gif[path].regs; u32 k = gif[path].at;
		if (gif[path].flag == 0) {
			stats.gif++;
			do { packed(r[k >> 3] >> (k & 7) * 4 & 15, p); p += 4; if (++k == nr) { k = 0; if (!--*loops) break; } } while (p < e);
			gif[path].at = k;
		} else if (gif[path].flag == 1) {
			do { for (int h = 0; h < 2 && *loops; h++) { gs_reg(r[k >> 3] >> (k & 7) * 4 & 15, (u64)p[h * 2 + 1] << 32 | p[h * 2]); if (++k == nr) { k = 0; --*loops; } } p += 4; } while (p < e && *loops);
			gif[path].at = k;
		} else { u32 c = (e - p) / 4; if (c > *loops) c = *loops; tx_data(p, c); p += c * 4; *loops -= c; }
	}
	if (once && !gif[path].loops) gif[path].eop = 0;
	return (p - s) / 4;
}
void gif_data(int path, const u32 *p, u32 qwords) { gif_some(path, p, qwords, 0); }
void gif_kick(u32 at_) {                            /* a packet in the memory of VU1, which begins again behind its end */
	at_ &= 1023; gif[1].loops = gif[1].eop = 0;
	for (int guard = 0; guard < 64; guard++) { u32 n = 1024 - at_; u32 k = gif_some(1, (const u32 *)vu[1].data + at_ * 4, n, 1); at_ = (at_ + k) & 1023; if (k < n || (!gif[1].loops && !gif[1].eop)) break; }
}

/* ---- the registers that the processor sees */
u32 gs_priv_read(u32 a) {
	switch (a & 0x1FF8) {
	case 0x1000: if (a & 4) return 0; asked++; return csr | 1u << 14 | 0x551B0000u; case 0x1080: return (u32)(csr_sig >> (a & 4 ? 32 : 0)); case 0x1010: return imr;
	}
	return 0;
}
void gs_priv_write(u32 a, u64 v) {
	u32 r = a & 0x1FFF;
	if (r == 0x1000) { if (v & 0x200) { memset(gif, 0, sizeof gif); csr = (csr & 0x2000); csr_sig = 0; imr = 0x7F00; } csr &= ~((u32)v & 0x1F); return; }
	if (r == 0x1010) { imr = (u32)v; return; }
	if (r == 0x1080) { csr_sig = v; return; }
	if (r >= 0x100) return;
	r >>= 4; if (r > 15) return; priv[r][0] = (u32)v; priv[r][1] = (u32)(v >> 32);
	if (r == 0 || r == 2 || (r >= 7 && r <= 10)) display();
}
void gs_reset(void) {
	if (!col32[1]) tables();
	for (int i = 0; i < ntex; i++) if (tex[i].id >= 0) draw_free(tex[i].id);
	if (ground >= 0) { draw_free(ground); ground = -1; } ntex = 0; memset(heads, -1, sizeof heads); memset(reg, 0, sizeof reg); reg[PRMODECONT] = 1; memset(priv, 0, sizeof priv); memset(gif, 0, sizeof gif); memset(form, 0, sizeof form); memset(page_cpu, 0, sizeof page_cpu); memset(page_stamp, 0, sizeof page_stamp); stamp = 1; memset(moves, 0, sizeof moves); memset(twin, 0, sizeof twin); memset(twin_at, 0, sizeof twin_at); memset(sends, 0, sizeof sends);
	csr = 0; csr_sig = 0; imr = 0x7F00; dirty = 1; copied = -1; copied_at = 0; fresh = 0; tx.on = 0; vn = strip_n = 0; fit.ok = fit.n = 0; disp.fb = -1; disp.bw = 10; disp.w = 640; disp.h = 448; disp.psm = 0; memset(screens, -1, sizeof screens); memset(shown, -1, sizeof shown); small.on = 0; flips = 0; last_flip = -1000; shown_at = 0; tiles_any = 0; cover_x = 0; memset(tiles_wanted, 0, sizeof tiles_wanted); scene_new(-1); scene.prims = 0; (void)cover_x0; (void)cover_y;
}
