/* Packs 64 KB quickly, in whole words: pictures and empty memory become much smaller. Each group: a word with the number of new words (8 bits), the
 * number of words to repeat (10) and how far back they are (14), then the new words. (c) 2026 Pascal Papara. GPL v3 or later. */
#define PACK_WORDS 16384u
static PART u32 pack(const u32 *s, u32 *to, u32 most) {  /* the number of words, 0 if that would be more than most */
	static u16 seen[2048]; u32 i = 0, from = 0, o = 0, miss = 0; memset(seen, 0, sizeof seen);
	while (i < PACK_WORDS) {
		u32 w = s[i], h = w * 2654435761u >> 21, c = seen[h], n = 0; seen[h] = i;
		if (s[c] == w && c < i) { const u32 *x = s + c + 1, *y = s + i + 1, *e = y + 1022; if (e > s + PACK_WORDS) e = s + PACK_WORDS; while (y < e && *x == *y) { x++; y++; } n = y - (s + i); }
		if (n < 2) {                            /* the longer nothing was found, the larger the steps; what begins badly is given up early */
			i += 1 + (miss++ >> 3); if (i - from < 255 && i < PACK_WORDS) continue; if (i - from > 255) i = from + 255; if (i > PACK_WORDS) i = PACK_WORDS; n = 0; if (i > 3000 && o + (i - from) > i - (i >> 4)) return 0;
		} else { while (i > from && c && s[c - 1] == s[i - 1] && n < 1023) { i--; c--; n++; } miss = 0; }
		u32 l = i - from; if (o + l + 1 > most) return 0;
		to[o++] = l << 24 | n << 14 | (n ? i - c : 0); while (l--) to[o++] = s[from++]; i += n; from = i;
	}
	return o;
}
static PART void unpack(const u32 *s, u32 *to) {
	u32 *end = to + PACK_WORDS;
	while (to < end) {
		u32 k = *s++, l = k >> 24, n = k >> 14 & 1023, back = k & 16383;
		for (; l >= 4; l -= 4, s += 4, to += 4) { u32 a = s[0], b = s[1], c = s[2], d = s[3]; to[0] = a; to[1] = b; to[2] = c; to[3] = d; } while (l--) *to++ = *s++;
		const u32 *b = to - back; if (back == 1) { u32 w = *b; for (; n >= 4; n -= 4, to += 4) to[0] = to[1] = to[2] = to[3] = w; while (n--) *to++ = w; continue; }
		if (back >= 4) for (; n >= 4; n -= 4, b += 4, to += 4) { u32 a = b[0], c = b[1], d = b[2], e = b[3]; to[0] = a; to[1] = c; to[2] = d; to[3] = e; } while (n--) *to++ = *b++;
	}
}
