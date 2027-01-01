/* ipu.c against ffmpeg: decodes a film of whole pictures (only I) and compares the points. See the Makefile. (c) 2027 Pascal Papara. GPL v3 or later.
 *   ipu film.m2v points.rgb WIDTH HEIGHT LIMIT      stops when the differences are larger than LIMIT on average */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../sys/ps2.h"
int talk; void say(const char *f, ...) { } void intc_raise(int n) { } void dma_ipu(void) { }
static u8 *s; static u32 n, from_, stop;
int dma_to_ipu(u32 *q) { if (from_ >= stop) return 0; memcpy(q, s + from_, 16); from_ += 16; return 1; }
static u8 *load(const char *p, u32 *k) { FILE *f = fopen(p, "rb"); if (!f) exit(2); fseek(f, 0, SEEK_END); *k = ftell(f); rewind(f); u8 *m = calloc(*k + 64, 1); if (fread(m, 1, *k, f) != *k) exit(2); fclose(f); return m; }
static u32 want(u32 *to, u32 k) { u32 got = 0; while (got < k) { u32 r = ipu_out(to + got * 4, k - got); got += r; if (!r) { if (stop >= n + 64) return got; stop += 16 * (1 + rand() % 5); ipu_wake(); } } return got; }      /* the data comes in small pieces */
int main(int c, char **v) {
	u32 k; s = load(v[1], &n); u8 *p = load(v[2], &k); const int w = atoi(v[3]), h = atoi(v[4]); int ctl = 0, pics = 0; double all = 0, worst = 0; static u32 mb[256]; u8 *my = malloc(w * h * 3); int bad = 0, slices = 0;
	static const u8 intra[64] = { 8, 16, 16, 19, 16, 19, 22, 22, 22, 22, 22, 22, 26, 24, 26, 27, 27, 27, 26, 26, 26, 26, 27, 27, 27, 29, 29, 29, 34, 34, 34, 29, 29, 29, 27, 27, 29, 29, 32, 32, 34, 34, 37, 38, 37, 35, 35, 34, 35, 38, 38, 40, 40, 40, 48, 48, 46, 46, 56, 56, 58, 69, 69, 83 };
	ipu_reset(); ipu_write(0x10002000, 5u << 28); ipu_data((const u32 *)intra, 4); int dct = 0;
	for (u32 i = 0; i + 4 < n; i++) if (!s[i] && !s[i + 1] && s[i + 2] == 1) {
		int t = s[i + 3]; const u8 *q = s + i + 4;
		if (t == 0xB5 && q[0] >> 4 == 8) { ctl = (q[2] >> 2 & 3) << 16 | (q[3] >> 2 & 1) << 20 | (q[3] >> 3 & 1) << 21 | (q[3] >> 4 & 1) << 22 | 1 << 24; dct = !(q[3] >> 6 & 1); }
		if (t < 1 || t > 0xAF) continue;
		int qs = q[0] >> 3, row = t - 1; if (row == 0) memset(my, 0, w * h * 3);
		ipu_write(0x10002010, ctl); u32 from = i + 4; from_ = from & ~15u; stop = from_; ipu_write(0x10002000, (from & 15) * 8);      /* 5 bits, 1 bit, and the distance of the first one */
		stop = from_ + 16; ipu_write(0x10002000, 1u << 28 | 7 | qs << 16 | dct << 24); slices++;
		for (int x = 0; x < w / 16; x++) { if (want(mb, 64) != 64) { bad++; break; } for (int y = 0; y < 16; y++) for (int a = 0; a < 16; a++) if (row * 16 + y < h) memcpy(my + ((row * 16 + y) * w + x * 16 + a) * 3, &mb[y * 16 + a], 3); }
		if (row == (h + 15) / 16 - 1) { if ((u32)(pics + 1) * w * h * 3 > k) break; double d = 0; const u8 *r = p + (size_t)pics * w * h * 3; for (int j = 0; j < w * h * 3; j++) d += abs(my[j] - r[j]); d /= w * h * 3; all += d; if (d > worst) worst = d; pics++; if (pics == 1) { FILE *f = c > 6 ? fopen(v[6], "wb") : NULL; if (f) { fprintf(f, "P6 %d %d 255\n", w, h); fwrite(my, 1, w * h * 3, f); fclose(f); } } }
	}
	printf("%d pictures, %d slices, %d broken off, average difference %.2f, worst picture %.2f\n", pics, slices, bad, pics ? all / pics : 0, worst); return !pics || bad || worst > atof(v[5]);
}
