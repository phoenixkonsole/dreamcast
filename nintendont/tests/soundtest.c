/* Lists of sound commands, on the SH-4 the way of alistf.c: SOUND=file host game -a writes every 20th list of sound
 * commands with the memory before and after it (the ones the PC version was compared for), this does them again.
 * (c) 2026 Pascal Papara. GPL v3 or later. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include "../sys/n64.h"
u8 *rdram; u32 rdram_size; void alist_task(u32, u32, u32); 
#ifdef __sh__
#define FLOATS
#endif
#ifdef FLOATS
void alistf_task(u32, u32, u32);
#define alist_task alistf_task
#endif
#ifdef FLOATS
#define LIMIT 1600                                  /* a voice that is too loud is not cut before the end, which may last */
#else
#define LIMIT 80
#endif
extern u32 alist_loose[256], alist_n; extern int sound_half;
int main(int argc, char **argv) {
	FILE *f = fopen(argv[1], "rb"); u32 h[4]; int n = 0, wrong = 0, most = 0; double low = 0, lowoff = 0; double loud = 0, off = 0, sum = 0, count = 0; u8 *after = NULL;
	while (f && fread(h, 4, 4, f) == 4) {
		if (!rdram) { rdram_size = h[3]; rdram = malloc(rdram_size); after = malloc(rdram_size); }
		if (fread(rdram, 1, rdram_size, f) != rdram_size || fread(after, 1, rdram_size, f) != rdram_size) break;
		alist_n = 0; sound_half = getenv("HALF") != NULL; alist_task(h[0], h[1], h[2]);
#ifdef FLOATS
		extern void alistf_out(void); alistf_out();
#endif
		int bad = 0; n++;
		for (u32 i = 0; i < alist_n && i < 256; i++) memcpy(rdram + alist_loose[i] + 8, after + alist_loose[i] + 8, 24);
		for (u32 i = 0; i < rdram_size; i += 2) { int v = *(s16 *)(after + i), d = *(s16 *)(rdram + i) - v; if (!d) continue; loud += (double)v * v; off += (double)d * d; if (abs(d) > LIMIT) { if (!bad++) printf("task %d at %06x: %d and not %d\n", n, i ^ 2, *(s16 *)(rdram + i), *(s16 *)(after + i)); } else { if (abs(d) > most) most = abs(d); sum += abs(d); count++; } }
		if (sound_half) for (u32 i = 16; i + 16 < rdram_size; i += 2) { if (!memcmp(rdram + (i & ~15u), after + (i & ~15u), 16)) continue; double p = 0, q = 0; for (int k = -8; k < 8; k++) { p += *(s16 *)(after + ((i + k * 2) ^ 2)); q += *(s16 *)(rdram + ((i + k * 2) ^ 2)); } low += p * p; lowoff += (p - q) * (p - q); }
		wrong += bad != 0;
	}
	if (low > 0) printf("with every second sample, below 1/16 of the rate: noise %.1f dB\n", 10 * log10(lowoff / low));
	printf("%d lists, %d wrong, the others off by %d at most, by %.2f on average, noise %.1f dB\n", n, wrong, most, count ? sum / count : 0, off > 0 ? 10 * log10(off / loud) : 0); return wrong != 0;
}
