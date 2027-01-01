/* Quick packing for save states: repeated bytes as a distance and a length, the format of LZ4 blocks.
 * From the Saturn emulator of this collection, GPL v2 or later. */
#include <stdint.h>
#include <string.h>
#include "pack.h"
typedef uint8_t u8; typedef uint32_t u32;
static inline u32 four(const u8 *p) { u32 v; memcpy(&v, p, 4); return v; }
static int more(Flow *f) { return !f->turn || f->turn(f) || f->p >= f->end; }
#define NEED(n) do { if (f->end - f->p < (n) && (more(f) || f->end - f->p < (n))) return -1; } while (0)
static int number(Flow *f, size_t n) {
	for (; ; n -= 255) { NEED(1); *f->p++ = n >= 255 ? 255 : n; if (n < 255) return 0; }
}
static int copy(Flow *f, const u8 *s, size_t n) {
	while (n) { NEED(1); size_t k = f->end - f->p; if (k > n) k = n; memcpy(f->p, s, k); f->p += k; s += k; n -= k; }
	return 0;
}

int pack_flow(const void *from, size_t n, Flow *f) {
	static u32 seen[1 << 13];
	const u8 *s = from, *p = s, *lit = s, *end = s + n, *stop = n > 16 ? end - 12 : s;
	memset(seen, 0, sizeof seen);
	while (p < stop) {
		u32 v = four(p), h = v * 2654435761u >> 19;
		const u8 *m = s + seen[h];
		seen[h] = p - s;
		if (m >= p || p - m > 65535 || four(m) != v) { p += 1 + ((p - lit) >> 6); continue; }
		const u8 *e = p + 4, *q = m + 4;
		while (e < end - 5 && *e == *q) e++, q++;
		size_t l = p - lit, k = e - p - 4;
		NEED(1);
		*f->p++ = (l < 15 ? l : 15) << 4 | (k < 15 ? k : 15);
		if ((l >= 15 && number(f, l - 15)) || copy(f, lit, l)) return -1;
		NEED(2);
		*f->p++ = p - m; *f->p++ = (p - m) >> 8;
		if (k >= 15 && number(f, k - 15)) return -1;
		p = lit = e;
	}
	size_t l = end - lit;
	NEED(1);
	*f->p++ = (l < 15 ? l : 15) << 4;
	return (l >= 15 && number(f, l - 15)) || copy(f, lit, l) ? -1 : 0;
}
/* it ends when all of it is there */
int unpack_flow(Flow *f, void *to, size_t size) {
	u8 *o = to, *oend = o + size; int b;
	for (;;) {
		NEED(1);
		int t = *f->p++; size_t l = t >> 4, k = t & 15;
		if (l == 15) do { NEED(1); b = *f->p++; l += b; } while (b == 255);
		if (l > (size_t)(oend - o)) return -1;
		while (l) { NEED(1); size_t c = f->end - f->p; if (c > l) c = l; memcpy(o, f->p, c); o += c; f->p += c; l -= c; }
		if (o == oend) return 0;
		NEED(1); size_t d = *f->p++; NEED(1); d |= *f->p++ << 8;
		if (k == 15) do { NEED(1); b = *f->p++; k += b; } while (b == 255);
		k += 4;
		if (!d || d > (size_t)(o - (u8 *)to) || k > (size_t)(oend - o)) return -1;
		const u8 *m = o - d;
		if (d >= 8 && k >= 16) { while (k >= 8) { memcpy(o, m, 8); o += 8; m += 8; k -= 8; } }
		while (k--) *o++ = *m++;
	}
}
size_t pack(const void *from, size_t n, void *to, size_t room) {
	Flow f = { to, (u8 *)to + room, NULL };
	return pack_flow(from, n, &f) ? 0 : f.p - (u8 *)to;
}
int unpack(const void *from, size_t n, void *to, size_t size) {
	Flow f = { (u8 *)from, (u8 *)from + n, NULL };
	return unpack_flow(&f, to, size) || f.p != f.end ? -1 : 0;
}
