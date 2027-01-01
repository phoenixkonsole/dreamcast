/* Packs 64 KB quickly, in whole words: pictures and empty memory become much smaller. Each group: a word with the number of new words (8 bits), the
 * number of words to repeat (10) and how far back they are (14), then the new words. (c) 2026 Pascal Papara. GPL v3 or later. */
#define PACK_WORDS 16384u
static u32 pack(const u32 *s, u32 *to, u32 most) {  /* the number of words, 0 if that would be more than most */
	static u16 seen[2048]; u32 i = 0, from = 0, o = 0; memset(seen, 0, sizeof seen);
	while (i < PACK_WORDS) {
		u32 w = s[i], h = w * 2654435761u >> 21, c = seen[h], n = 0; seen[h] = i;
		if (c < i && s[c] == w) { u32 m = PACK_WORDS - i; if (m > 1023) m = 1023; for (n = 1; n < m && s[c + n] == s[i + n]; ) n++; }
		if (n < 2) { i++; if (i - from < 255 && i < PACK_WORDS) continue; n = 0; }
		u32 l = i - from; if (o + l + 1 > most) return 0;
		to[o++] = l << 24 | n << 14 | (n ? i - c : 0); while (l--) to[o++] = s[from++]; i += n; from = i;
	}
	return o;
}
static void unpack(const u32 *s, u32 *to) {
	u32 *end = to + PACK_WORDS;
	while (to < end) { u32 k = *s++, l = k >> 24, n = k >> 14 & 1023; while (l--) *to++ = *s++; const u32 *b = to - (k & 16383); while (n--) *to++ = *b++; }
}
