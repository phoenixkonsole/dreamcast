/* Packs a page of 64 KB in a few cycles for each word: whole words are compared and copied, nothing smaller. Graphics and lists of programs come to
 * a little more than half. The result goes in pieces of 4 KB to wherever there is room.
 * A group: number of words that follow as they are | words from before << 8 | how far back << 16. (c) 2026 Pascal Papara. GPL v3 or later. */
#ifndef WORDS_H
#define WORDS_H
#include <stdint.h>
#include <string.h>
#define W_PAGE 16384
#define W_PIECE 1024
/* next: the next piece to write, NULL: there is no more. most: pieces. How many it has become, or 0 */
static int words_pack(const uint32_t *s, volatile uint32_t *(*next)(void), int most) {
	static uint16_t seen[2048]; memset(seen, 0, sizeof seen); volatile uint32_t *o = NULL, *e = NULL; int n = 0, from = 0;
#define W_PUT(v) do { if (o == e) { if (n == most || !(o = next())) return 0; n++; e = o + W_PIECE; } *o++ = (v); } while (0)
	for (int i = 0; ; ) {
		int len = 0, c = 0; if (i < W_PAGE) { uint32_t v = s[i], k = (v * 2654435761u) >> 21; c = seen[k]; seen[k] = i; if (c < i && s[c] == v) { len = 1; while (len < 255 && i + len < W_PAGE && s[c + len] == s[i + len]) len++; } }
		if (!len && i < W_PAGE && i - from < 254) { i++; continue; }
		if (!len && i < W_PAGE) i++;
		W_PUT((i - from) | len << 8 | (uint32_t)(len ? i - c : 0) << 16); for (; from < i; from++) W_PUT(s[from]); i += len; from = i; if (i >= W_PAGE) return n;
	}
#undef W_PUT
}
/* next: the next piece, in memory that can be read fast */
static void words_unpack(uint32_t *to, const uint32_t *(*next)(void)) {
	const uint32_t *p = NULL, *e = NULL; uint32_t *end = to + W_PAGE;
#define W_GET() (p == e ? (p = next(), e = p + W_PIECE, *p++) : *p++)
	while (to < end) {
		uint32_t g = W_GET(); int n = g & 255, len = g >> 8 & 255;
		while (n) { if (p == e) { p = next(); e = p + W_PIECE; } int k = e - p < n ? e - p : n; n -= k; do *to++ = *p++; while (--k); }
		const uint32_t *b = to - (g >> 16); while (len--) *to++ = *b++;
	}
#undef W_GET
}
#endif
