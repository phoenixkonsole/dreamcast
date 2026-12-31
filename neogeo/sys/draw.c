/* Tables for making sprites smaller and the banks of the text layer.
 *
 * (c) 2026 Pascal Papara. GPL v2 or later. */
#include "neo.h"
#include "draw.h"
u8 zoom_rows[256][256], zoom_first[256][17];
/* The lines come back in a fixed order while a sprite grows: this order makes the whole table, nothing of the ROM is needed */
void draw_init(void) {
	static const s16 a[8] = { 8, 12, 10, 14, 9, 13, 11, 15 }, b[4] = { 0, 16, -8, 8 }, c[8] = { 0, -128, 64, -64, 32, -96, 96, -32 }; u8 there[256] = { 0 }; int v = 0;
	for (int half = 0; half < 2; half++) for (int i = 0; i < 8; i++) for (int j = 0; j < 4; j++) for (int k = 0; k < 8; k++) {
		int l = (128 + a[i] + b[j] + c[k]) & 255; if (there[l] || v > 255) continue;
		there[l] = 1; int n = 0;
		for (int q = 0; q < 256; q++) if (there[q]) zoom_rows[v][n++] = q;
		while (n < 256) zoom_rows[v][n++] = 255;
		v++;
	}
	for (v = 0; v < 256; v++) { int r = 0; for (int t = 0; t < 16; t++) { while (r <= v && zoom_rows[v][r] >> 4 < t) r++; zoom_first[v][t] = r; } zoom_first[v][16] = v + 1; }
}
int fix_bank(int x, int row) {
	if (neo.fix_kind == 2) return ~(neo.vram[0x7500 + ((row - 1) & 31) + 32 * (x / 6)] >> (5 - x % 6) * 2) & 3;
	if (neo.fix_kind == 1) {
		int bank = 0, y = 0, k = 0, want = (row - 2) & 31;
		while (y <= want) { if (neo.vram[0x7500 + k] == 0x200 && neo.vram[0x7580 + k] >> 8 == 0xFF) { bank = ~neo.vram[0x7580 + k] & 3; if (y++ == want) break; } y++; k += 2; }
		return bank;
	}
	return 0;
}
const u8 *fix_tile(int n, int x, int row) {
	if (neo.use_board) return neo.board + (n & 511) * 32;
	if (neo.fix_kind) n |= fix_bank(x, row) << 12;
	return neo.fix + ((n * 32) & (neo.fix_size - 1));
}
