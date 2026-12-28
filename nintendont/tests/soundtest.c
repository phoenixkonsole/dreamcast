/* The loops for the SH-4 in alist_asm.S against the ones in C: SOUND=file host game -a writes every 20th list of sound
 * commands with the memory before and after it (the ones the PC version was compared for), this does them again.
 * (c) 2026 Pascal Papara. GPL v3 or later. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../sys/n64.h"
u8 *rdram; u32 rdram_size; void alist_task(u32, u32, u32); extern u32 alist_loose[64], alist_n;
int main(int argc, char **argv) {
	FILE *f = fopen(argv[1], "rb"); u32 h[4]; int n = 0, wrong = 0, most = 0; double sum = 0, count = 0; u8 *after = NULL;
	while (f && fread(h, 4, 4, f) == 4) {
		if (!rdram) { rdram_size = h[3]; rdram = malloc(rdram_size); after = malloc(rdram_size); }
		if (fread(rdram, 1, rdram_size, f) != rdram_size || fread(after, 1, rdram_size, f) != rdram_size) break;
		alist_n = 0; alist_task(h[0], h[1], h[2]); int bad = 0; n++;
		for (u32 i = 0; i < alist_n && i < 64; i++) memcpy(rdram + alist_loose[i] + 8, after + alist_loose[i] + 8, 24);
		for (u32 i = 0; i < rdram_size; i += 2) { int d = *(s16 *)(rdram + i) - *(s16 *)(after + i); if (!d) continue; if (abs(d) > 80) { if (!bad++) printf("task %d at %06x: %d and not %d\n", n, i ^ 2, *(s16 *)(rdram + i), *(s16 *)(after + i)); } else { if (abs(d) > most) most = abs(d); sum += abs(d); count++; } }
		wrong += bad != 0;
	}
	printf("%d lists, %d wrong, the others off by %d at most, by %.2f on average\n", n, wrong, most, count ? sum / count : 0); return wrong != 0;
}
