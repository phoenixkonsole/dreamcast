/* The GameCube has a font in its ROM, which programs fetch with SYS_InitFont. That one belongs to Nintendo: here they get the font
   from the BIOS of the Dreamcast, packed as they expect it ("Yay0", at most 12 KB): a header, the width of each character and
   sheets of 256x256 points with 2 bits each, in the order of a texture.
   (c) 2027 Pascal Papara, GPL v3 or later */
#include "gc.h"
#include <stdlib.h>
#include <string.h>

enum { FIRST = 32, COUNT = 224, W = 12, H = 24, COLS = 256 / W, ROWS = 256 / H, SHEETS = (COUNT + COLS * ROWS - 1) / (COLS * ROWS), SHEET = 256 * 256 / 2, IMAGE = 288, PLAIN = IMAGE + SHEETS * SHEET / 2, PACKED = 12288 };
static u8 *packed; static int tried;
static void w16(u8 *p, u32 v) { p[0] = v >> 8; p[1] = v; }
static void w32(u8 *p, u32 v) { w16(p, v >> 16); w16(p + 2, v); }

static void plain(u8 *o) {
	static const u16 head[] = { 0, FIRST, FIRST + COUNT - 1, 0, 20, 4, W, H, W, H, SHEET >> 16, SHEET & 0xFFFF, 0, COLS, ROWS, 256, 256, 48, 0, IMAGE, SHEETS * SHEET >> 16, SHEETS * SHEET & 0xFFFF, 0x0055, 0xAAFF };
	for (u32 i = 0; i < sizeof head / 2; i++) w16(o + i * 2, head[i]);
	memset(o + 48, W, COUNT);
	for (int c = 0; c < COUNT; c++) {
		const u8 *g = c + FIRST >= 127 && c + FIRST < 161 ? 0 : font_glyph(c + FIRST); if (!g) continue;
		int k = c % (COLS * ROWS), x0 = k % COLS * W, y0 = k / COLS * H; u8 *s = o + IMAGE + c / (COLS * ROWS) * (SHEET / 2);
		for (int i = 0; i < W * H; i++) if (g[i >> 3] << (i & 7) & 128) { int x = x0 + i % W, y = y0 + i / W; s[(y >> 3) * 512 + (x >> 3) * 16 + (y & 7) * 2 + (x >> 2 & 1)] |= 3 << (6 - (x & 3) * 2); }
	}
}
/* bits that say what comes, 16-bit links to what was there before, and bytes: each in a part of its own */
static int pack(const u8 *p, u8 *o) {
	u16 *last = calloc(4096, 2), *link = malloc(PACKED); u8 *raw = malloc(PACKED); int bits = 0, links = 0, raws = 0, at = 0, ok = last && link && raw;
	while (ok && at < PLAIN) {
		int n = 0, from = 0;
		if (at + 3 <= PLAIN) {
			u16 *h = &last[((p[at] << 16 | p[at + 1] << 8 | p[at + 2]) * 0x9E3779B1u) >> 20]; from = *h - 1; *h = at + 1;
			if (from >= 0 && at - from <= 4096) while (n < 273 && at + n < PLAIN && p[from + n] == p[at + n]) n++;
		}
		if (16 + (bits >> 3) + 8 + links * 2 + raws + 4 > PACKED) { ok = 0; break; }
		if (!(bits & 31)) w32(o + 16 + (bits >> 3), 0);
		if (n >= 3) { link[links++] = (n >= 18 ? 0 : n - 2) << 12 | (at - from - 1); if (n >= 18) raw[raws++] = n - 18; at += n; }
		else { o[16 + (bits >> 3)] |= 128 >> (bits & 7); raw[raws++] = p[at++]; }
		bits++;
	}
	if (ok) {
		int a = 16 + (bits + 31) / 32 * 4, b = a + (links * 2 + 3 & ~3); memcpy(o, "Yay0", 4); w32(o + 4, PLAIN); w32(o + 8, a); w32(o + 12, b);
		for (int i = 0; i < links; i++) w16(o + a + i * 2, link[i]); memcpy(o + b, raw, raws);
	}
	free(last); free(link); free(raw); return ok;
}
u8 font_rom(u32 at) {                               /* where the two fonts are: for Japan and for the others */
	u32 k = at >= 0x1FCF00 ? at - 0x1FCF00 : at - 0x1AFF00; if (at < 0x1AFF00 || k >= PACKED) return 0;
	if (!tried) {
		tried = 1; u8 *p = font_glyph('A') ? calloc(1, PLAIN) : 0; packed = p ? calloc(1, PACKED) : 0;
		if (packed) { plain(p); if (!pack(p, packed)) { free(packed); packed = 0; } }
		free(p);
	}
	return packed ? packed[k] : 0;
}
