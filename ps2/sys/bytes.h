/* Packs a page of 64 KB tighter than words.h, in ten times the time: repetitions of four and more bytes, in the format of the blocks of LZ4. They are
 * looked for at every second byte only, which finds nearly as many, and the SH-4 cannot read words from odd places. (c) 2027 Pascal Papara. GPL v3 or later. */
#ifndef BYTES_H
#define BYTES_H
#include <stdint.h>
#include <string.h>
#define B_PAGE 65536
/* most: the room at o. How many bytes it has become, 0: too many */
static int bytes_pack(const uint8_t *s, uint8_t *o, int most) {
	static uint16_t seen[4096]; memset(seen, 0, sizeof seen); const uint16_t *h = (const uint16_t *)s; uint8_t *q = o, *const end = o + most; int from = 0, i = 2, miss = 0;
#define B_LENGTH(n) do { int k_ = (n); while (k_ >= 255) { *q++ = 255; k_ -= 255; } *q++ = k_; } while (0)
	while (i < B_PAGE - 12) {
		const uint32_t v = h[i >> 1] | (uint32_t)h[(i >> 1) + 1] << 16, k = (v * 2654435761u) >> 20; int c = seen[k]; seen[k] = i;
		if (c >= i || h[c >> 1] != (uint16_t)v || h[(c >> 1) + 1] != v >> 16) { i += 2 + (miss++ >> 6 << 1); continue; }
		miss = 0; int a = i, len = 4; while (a > from && c > 0 && s[a - 1] == s[c - 1]) a--, c--, len++; while (a + len < B_PAGE - 5 && s[a + len] == s[c + len]) len++;
		const int lit = a - from, more = len - 4; if (q + lit + lit / 255 + more / 255 + 8 > end) return 0;
		*q++ = (lit < 15 ? lit : 15) << 4 | (more < 15 ? more : 15); if (lit >= 15) B_LENGTH(lit - 15); memcpy(q, s + from, lit); q += lit; *q++ = a - c; *q++ = (a - c) >> 8; if (more >= 15) B_LENGTH(more - 15);
		from = a + len; i = (from + 1) & ~1;
	}
	const int lit = B_PAGE - from; if (q + lit + lit / 255 + 3 > end) return 0; *q++ = (lit < 15 ? lit : 15) << 4; if (lit >= 15) B_LENGTH(lit - 15); memcpy(q, s + from, lit); return q + lit - o;
#undef B_LENGTH
}
static void bytes_unpack(const uint8_t *p, uint8_t *to) {
	uint8_t *const end = to + B_PAGE;
	for (;;) {
		const int t = *p++; int n = t >> 4, k; if (n == 15) do n += k = *p++; while (k == 255);
		if (n < 16) while (n--) *to++ = *p++; else { memcpy(to, p, n); to += n; p += n; } if (to >= end) return;
		const uint8_t *b = to - (p[0] | p[1] << 8); p += 2; n = t & 15; if (n == 15) do n += k = *p++; while (k == 255); n += 4;
		if (!(((uintptr_t)to | (uintptr_t)b) & 3) && to - b >= 4) for (; n >= 4; n -= 4, to += 4, b += 4) *(uint32_t *)to = *(const uint32_t *)b; while (n--) *to++ = *b++;
	}
}
#endif
