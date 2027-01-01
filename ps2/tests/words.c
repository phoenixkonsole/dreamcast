/* words.h: what was packed comes out as it was, also pages with nothing, with noise and with long repetitions. (c) 2026 Pascal Papara. GPL v3 or later. */
#include <stdio.h>
#include <stdlib.h>
#include "../sys/words.h"
static uint32_t piece[16][W_PIECE], page[W_PAGE], back[W_PAGE + 1]; static int at;
static volatile uint32_t *put(void) { return at < 16 ? piece[at++] : NULL; } static const uint32_t *get(void) { return piece[at++]; }
int main(int n, char **v) {
	srand(1); int total = 0, no = 0, bad = 0; FILE *f = n > 1 ? fopen(v[1], "rb") : NULL; int many = 4000;
	for (int t = 0; t < many; t++) {
		if (f) { if (fread(page, 1, sizeof page, f) != sizeof page) { many = t; break; } } else { int kind = t % 5, r = 1 + rand() % 400; for (int i = 0; i < W_PAGE; i++) page[i] = kind == 0 ? 0 : kind == 1 ? (uint32_t)rand() * 7 : kind == 2 ? (uint32_t)i % r : i && rand() % r ? page[i - 1 - (kind == 4 && i > r ? r - 1 : 0)] : (uint32_t)rand(); }
		at = 0; int k = words_pack(page, put, 14); if (!k) { no++; total += 16; continue; } total += k; at = 0; back[W_PAGE] = 0xABCD; words_unpack(back, get); if (memcmp(page, back, sizeof page) || back[W_PAGE] != 0xABCD || at != k) bad++;
	}
	printf("%d pages, %d as they are, %.2f of the size, %d wrong\n", many, no, many ? total / 16.0 / many : 0, bad); return bad != 0;
}
