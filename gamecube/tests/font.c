/* Is the font that programs find in the ROM the one it was made from? Unpacks it as the library of the programs does. FONT: see host.c
 * (c) 2027 Pascal Papara. GPL v3 or later. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../sys/gc.h"
static u8 f[224][36]; const u8 *font_glyph(int c) { return c >= 32 && c < 256 ? f[c - 32] : 0; }
static u8 rom[12288], out[1 << 17]; static u32 r16(const u8 *p) { return p[0] << 8 | p[1]; } static u32 r32(const u8 *p) { return r16(p) << 16 | r16(p + 2); }
int main(int n, char **v) {
	FILE *i = fopen(n > 1 ? v[1] : "", "rb"); if (!i || fread(f, sizeof f, 1, i) != 1) return 2; fclose(i);
	for (int k = 0; k < 12288; k++) rom[k] = font_rom(0x1FCF00 + k);
	if (memcmp(rom, "Yay0", 4)) { puts("no font"); return 1; }
	u32 size = r32(rom + 4), a = r32(rom + 8), b = r32(rom + 12), at = 0, bits = 0; const u8 *m = rom + 16;
	while (at < size) {
		int one = m[bits >> 3] << (bits & 7) & 128; bits++; if (one) { out[at++] = rom[b++]; continue; }
		u32 l = r16(rom + a), k = l >> 12, from = at - (l & 4095) - 1; a += 2; k = k ? k + 2 : rom[b++] + 18u; while (k--) { out[at] = out[from++]; at++; }
	}
	int wrong = at != size, cols = r16(out + 26), rows = r16(out + 28), w = r16(out + 16), h = r16(out + 18), sheet = r32(out + 20);
	for (int c = 0; c < 224; c++) for (int y = 0; y < h; y++) for (int x = 0; x < w; x++) {
		int k = c % (cols * rows), px = k % cols * w + x, py = k / cols * h + y; u8 *s = out + r32(out + 36) + c / (cols * rows) * (sheet / 2);
		int got = s[(py >> 3) * (int)(r16(out + 30) >> 3) * 16 + (px >> 3) * 16 + (py & 7) * 2 + (px >> 2 & 1)] >> (6 - (px & 3) * 2) & 3, is = c >= 95 && c < 129 ? 0 : f[c][(y * w + x) >> 3] << ((y * w + x) & 7) & 128;
		wrong += got != (is ? 3 : 0);
	}
	printf("font: %u bytes packed of %u, %d wrong\n", b, size, wrong); return wrong != 0;
}
