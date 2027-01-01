/* Graphics of large cartridges: a block of 4096 bytes is packed with lengths and distances, and all of that with one set of Huffman codes for the
 * whole cartridge. The points are packed in rows, which are alike more often than what the PowerVR wants; they get their order here.
 * The other side is tools/gdicreator/wasm/neotiles.c.
 *
 * (c) 2026 Pascal Papara. GPL v2 or later. */
#include "small.h"
enum { BITS = 11, FAR = 8, BLOCK = 4096 };
static u16 sign[1 << BITS], far[1 << FAR];          /* symbol << 4 | bits */
static u16 len_base[SMALL_LENS], far_base[SMALL_FAR]; static u8 len_more[SMALL_LENS], far_more[SMALL_FAR];

static int table(const u8 *bits, int n, u16 *to, int most) {
	u32 code = 0; for (int i = 0; i < 1 << most; i++) to[i] = 0;
	for (int k = 1; k <= most; k++, code <<= 1) for (int i = 0; i < n; i++) if (bits[i] == k) {
		if (code >> k) return -1;
		u32 r = 0; for (int b = 0; b < k; b++) r |= (code >> b & 1) << (k - 1 - b);
		for (; r < 1u << most; r += 1 << k) to[r] = i << 4 | k;
		code++;
	}
	return code == 2u << most ? 0 : -1;             /* every sequence of bits means something: unpacking needs no test for that */
}
int small_codes(const u8 *bits) {
	for (int i = 0; i < SMALL_LENS; i++) { int b = i < 8 ? 0 : (i >> 1) - 2; len_more[i] = b; len_base[i] = 2 + (i < 8 ? i : (2 + (i & 1)) << b); }
	for (int i = 0; i < SMALL_FAR; i++) { int b = i < 4 ? 0 : (i >> 1) - 1; far_more[i] = b; far_base[i] = 1 + (i < 4 ? i : (2 + (i & 1)) << b); }
	return table(bits, 256 + SMALL_LENS, sign, BITS) | table(bits + 256 + SMALL_LENS, SMALL_FAR, far, FAR);
}
/* reads up to 4 bytes more than there are; p is even */
#define MORE_BITS() do { if (have < 16) { bits |= (u32)*p++ << have; have += 16; } } while (0)
#define TAKE(n) do { int t_ = (n); bits >>= t_; have -= t_; } while (0)
int small_unpack(const void *from, const void *end, u32 *to) {
	static u32 rows[BLOCK / 4 + 1]; u8 *o = (u8 *)rows, *const stop = o + BLOCK; const u16 *p = from; u32 bits = 0; int have = 0;
	while (o < stop) {
		MORE_BITS(); u32 s = sign[bits & ((1 << BITS) - 1)]; TAKE(s & 15); s >>= 4;
		if (s < 256) { *o++ = s; continue; }
		if (p > (const u16 *)end + 2) return -1;
		s -= 256; MORE_BITS(); int k = len_more[s], n = len_base[s] + (bits & ((1 << k) - 1)); TAKE(k);
		MORE_BITS(); s = far[bits & ((1 << FAR) - 1)]; TAKE(s & 15); s >>= 4;
		MORE_BITS(); k = far_more[s]; int d = far_base[s] + (bits & ((1 << k) - 1)); TAKE(k);
		if (d > o - (u8 *)rows || n > stop - o) return -1;
		const u8 *m = o - d;
		if (!(d & 3) && n >= 8) {                   /* mostly the row above: whole words */
			while ((uintptr_t)o & 3) { *o++ = *m++; n--; }
			u32 *a = (u32 *)o; const u32 *b = (const u32 *)m; for (int i = n >> 2; i; i--) *a++ = *b++;
			o = (u8 *)a; m = (const u8 *)b; if (!(n &= 3)) continue;
		}
		do *o++ = *m++; while (--n);
	}
	/* two rows of 8 points become 4 squares of 2 x 2 */
	static const u8 place[8][2] = { { 0, 32 }, { 1, 33 }, { 4, 36 }, { 5, 37 }, { 16, 48 }, { 17, 49 }, { 20, 52 }, { 21, 53 } };
	u16 *t = (u16 *)to; const u32 *r = rows;
	for (int i = 0; i < BLOCK / 128; i++, t += 64) for (int y = 0; y < 8; y++, r += 4) for (int x = 0; x < 2; x++) {
		u32 a = r[x], b = r[x + 2]; if (!(a | b)) { u16 *q = t + place[y][x]; q[0] = q[2] = q[8] = q[10] = 0; continue; }
		u32 l = (a & 0x0F0F0F0F) | (b & 0x0F0F0F0F) << 4, h = (a >> 4 & 0x0F0F0F0F) | (b & 0xF0F0F0F0); u16 *q = t + place[y][x];
		q[0] = (l & 255) | (h & 255) << 8; q[2] = (l >> 8 & 255) | (h & 0xFF00); q[8] = (l >> 16 & 255) | (h >> 8 & 0xFF00); q[10] = l >> 24 | (h >> 16 & 0xFF00);
	}
	return 0;
}
