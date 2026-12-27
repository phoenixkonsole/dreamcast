/* Quick packing for save states: repeated bytes as a distance and a length, the format of LZ4 blocks.
 * Part of the Saturn emulator, GPL v2 or later. */
#include <stdint.h>
#include <string.h>
#include "pack.h"
typedef uint8_t u8; typedef uint32_t u32;
static inline u32 four(const u8 *p) { u32 v; memcpy(&v, p, 4); return v; }
static u8 *number(u8 *o, size_t n) { for (; n >= 255; n -= 255) *o++ = 255; *o++ = n; return o; }

size_t pack(const void *from, size_t n, void *to, size_t room) {
	static u32 seen[1 << 13];
	const u8 *s = from, *p = s, *lit = s, *end = s + n, *stop = n > 16 ? end - 12 : s;
	u8 *o = to, *oend = o + room;
	memset(seen, 0, sizeof seen);
	while (p < stop) {
		u32 v = four(p), h = v * 2654435761u >> 19;
		const u8 *m = s + seen[h];
		seen[h] = p - s;
		if (m >= p || p - m > 65535 || four(m) != v) { p += 1 + ((p - lit) >> 6); continue; }
		const u8 *e = p + 4, *q = m + 4;
		while (e < end - 5 && *e == *q) e++, q++;
		size_t l = p - lit, k = e - p - 4;
		if (o + l + l / 255 + k / 255 + 12 > oend) return 0;
		*o++ = (l < 15 ? l : 15) << 4 | (k < 15 ? k : 15);
		if (l >= 15) o = number(o, l - 15);
		memcpy(o, lit, l); o += l;
		*o++ = p - m; *o++ = (p - m) >> 8;
		if (k >= 15) o = number(o, k - 15);
		p = lit = e;
	}
	size_t l = end - lit;
	if (o + l + l / 255 + 4 > oend) return 0;
	*o++ = (l < 15 ? l : 15) << 4;
	if (l >= 15) o = number(o, l - 15);
	memcpy(o, lit, l); o += l;
	return o - (u8 *)to;
}
int unpack(const void *from, size_t n, void *to, size_t size) {
	const u8 *p = from, *end = p + n; u8 *o = to, *oend = o + size;
	while (p < end) {
		int t = *p++; size_t l = t >> 4, k = t & 15;
		if (l == 15) { int b; do { if (p >= end) return -1; b = *p++; l += b; } while (b == 255); }
		if (l > (size_t)(end - p) || l > (size_t)(oend - o)) return -1;
		memcpy(o, p, l); o += l; p += l;
		if (p == end) break;
		if (end - p < 2) return -1;
		size_t d = p[0] | p[1] << 8; p += 2;
		if (k == 15) { int b; do { if (p >= end) return -1; b = *p++; k += b; } while (b == 255); }
		k += 4;
		if (!d || d > (size_t)(o - (u8 *)to) || k > (size_t)(oend - o)) return -1;
		const u8 *m = o - d;
		if (d >= 8 && k >= 16) { while (k >= 8) { memcpy(o, m, 8); o += 8; m += 8; k -= 8; } }
		while (k--) *o++ = *m++;
	}
	return o == oend ? 0 : -1;
}
