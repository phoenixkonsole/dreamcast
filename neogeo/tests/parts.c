/* The parts video.c makes of a column of tiles, line by line against the rules of host.c. (c) 2026 Pascal Papara. GPL v2 or later. */
#include <stdio.h>
#include <stdlib.h>
#include "../sys/neo.h"
#include "../sys/draw.h"
struct Neo neo;
typedef struct { s16 y0, y1; u8 tile, clipped; u8 v0, v1; } Part;
static Part part[264]; static int parts;
#include "parts.inc"
int main(void) {
	int bad = 0; draw_init();
	for (int i = 0; i < 300000; i++) {
		int y = rand() & 511, size = rand() % 5 ? 1 + rand() % 33 : 33, v = rand() % 3 ? rand() & 255 : 255, top = 16 + rand() % 224, bottom = rand() & 1 ? 240 : top + 1 + rand() % (240 - top); if (rand() & 1) top = 16;
		make_parts(y, size, v, top, bottom); int k = 0;
		for (int l = top; l < bottom; l++) {
			int d = (l + y) & 511, t = -1, r = 0;
			if (size > 32 || d < size * 16) {
				int p = d, turned = d > 255; if (turned) p = 511 - d;
				if (size > 32) { p %= 2 * (v + 1); if (p > v) { p = 2 * (v + 1) - 1 - p; turned ^= 1; } }
				int z = p > v ? 255 : zoom_rows[v][p]; t = z >> 4; r = z & 15; if (turned) { t = 31 - t; r = 15 - r; }
			}
			while (k < parts && part[k].y1 <= l) k++;
			int in = k < parts && part[k].y0 <= l; if (in != (t >= 0)) { bad++; break; } if (!in) continue;
			Part *q = part + k; int row = q->v0 + ((l - q->y0) * 2 + 1) * (q->v1 - q->v0) / (2 * (q->y1 - q->y0));
			/* the PowerVR takes the rows evenly, the console by its table: up to three rows apart, more for very small ones */
			if (q->tile != t || abs(row - r) > (v < 64 ? 6 : 3)) { if (bad++ < 9) printf("y %d size %d v %d line %d: tile %d row %d, wanted %d %d\n", y, size, v, l, q->tile, row, t, r); break; }
		}
	}
	printf("parts: %d wrong\n", bad); return bad != 0;
}
