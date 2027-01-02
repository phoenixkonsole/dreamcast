/* A film through mpeg.c into plain pictures: mpeg_test FILM.m2v OUT.yuv [hurry]. (c) 2027 Pascal Papara. GPL v3 or later. */
#include <stdio.h>
#include <stdlib.h>
#include <time.h>
#include "../sys/mpeg.h"
int main(int c, char **v) {
	FILE *f = fopen(v[1], "rb"), *o = fopen(v[2], "wb"); fseek(f, 0, SEEK_END); u32 n = ftell(f); rewind(f); u8 *p = calloc(1, n + 16); if (fread(p, 1, n, f) != n) return 1; static u8 room[3 * 384 * 304 * 3 / 2]; mpeg_start(room, sizeof room);
	u32 from = 0, seen = 0, shown = 0; clock_t t = clock();
	for (u32 i = 0; i + 4 <= n; i++) {
		const int last = i + 4 == n; if (!last && (p[i] | p[i + 1] || p[i + 2] != 1)) continue; const int k = p[i + 3];
		if (last || (seen && (!k || k == 0xB3 || k == 0xB8 || k == 0xB7))) {
			if (mpeg_picture(p + from, p + (last ? n : i), c > 3)) { shown++; show: for (int k = 0; k < 3; k++) for (int y = 0; y < mpeg.h >> !!k; y++) fwrite((k ? mpeg.out.c[k - 1] : mpeg.out.y) + y * (mpeg.line >> !!k), 1, mpeg.w >> !!k, o); } from = i; seen = 0; if (last && mpeg_rest()) goto show;
		}
		if (!k) seen = 1;
	}
	printf("%d x %d, %d.%03d pictures a second, %u shown, %u left out, %u bad, %.2f s\n", mpeg.w, mpeg.h, mpeg.rate / 1000, mpeg.rate % 1000, shown, mpeg.left_out, mpeg.bad, (double)(clock() - t) / CLOCKS_PER_SEC); return 0;
}
