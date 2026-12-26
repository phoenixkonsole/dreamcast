/* Draws a picture with js/canvas.c and measures: canvas.c [PICTURE.ppm] */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include "canvas.h"
#define W 320
#define H 240
static uint32_t px[W * H];
static float ID[6] = { 1, 0, 0, 1, 0, 0 };
static struct cv c;
static void fresh(void) { c = (struct cv){ px, W, H, W, 0, 0, W, H, NULL, CV_OVER, 255, W, H, 0, 0 }; }
static double ms(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return t.tv_sec * 1e3 + t.tv_nsec / 1e6; }
#define TIME(name, n, what) do { double t = ms(); int i_; for (i_ = 0; i_ < n; i_++) { what; } printf("%-22s %7.3f ms\n", name, (ms() - t) / n); } while (0)
static void circle(struct cv_path *p, float x, float y, float r)
{
	for (int i = 0; i < 32; i++) (i ? cv_line : cv_move)(p, x + cosf(i * .19635f) * r, y + sinf(i * .19635f) * r);
	cv_close(p);
}
int main(int n, char **a)
{
	struct cv_paint white = { .colour = 0xffffffff }, red = { .colour = 0xff0000ff }, blue = { .colour = 0x80ff0000 }, g = { .kind = CV_LINEAR };
	struct cv_path p = { 0 }, q = { 0 };
	static uint32_t ramp[256], im[64 * 64];
	static uint8_t mask[W * H];
	float at[] = { 0, .5f, 1 };
	uint32_t col[] = { 0xff0000ff, 0xff00ffff, 0xff00ff00 };
	unsigned sum = 0;

	/* the loops against plain C */
	for (int k = 0; k < 4000; k++) {
		uint32_t x[48], y[48], v = rand() * 7919u;
		int from = rand() % 9, len = rand() % 38, al = 1 + rand() % 255;
		for (int i = 0; i < 48; i++) x[i] = y[i] = rand() * 77u | 0xff000000;
		if (k & 1) { cv_fill32(x + from, v, len); for (int i = 0; i < len; i++) y[from + i] = v; }
		else {
			unsigned kk = al + (al >> 7), j = 256 - kk;
			cv_blend32(x + from, v, len, al);
			for (int i = from; i < from + len; i++)
				y[i] = ((((y[i] & 0xff00ff) * j + (v & 0xff00ff) * kk) >> 8) & 0xff00ff) | (((y[i] >> 8 & 255) * j + (v >> 8 & 255) * kk) & 0xff00) | 0xff000000;
		}
		if (k % 5 == 0) {
			static uint32_t z[128];
			const int step = rand() % 160000, st = step * 40 > 127 << 16 ? 65536 : step, at = rand() % 65536;
			for (int i = 0; i < 128; i++) z[i] = rand() * 77u;
			if (k & 1) { cv_opaque32(x + from, z + al % 40, len); for (int i = 0; i < len; i++) y[from + i] = z[al % 40 + i] | 0xff000000; }
			else { cv_scale32(x + from, z, at, st, len, v); for (int i = 0; i < len; i++) y[from + i] = z[(at + i * st) >> 16] | v; }
		}
		if (memcmp(x, y, sizeof(x))) { printf("WRONG loop %d from %d len %d a %d\n", k, from, len, al); return 1; }
	}
	fresh();
	cv_rect(&c, 0, 0, W, H, &white);
	cv_ramp(ramp, at, col, 3);
	g.ramp = ramp; g.m[0] = 255.f / 100; g.m[4] = -10 * 2.55f;
	cv_rect(&c, 10, 10, 110, 40, &g);
	g = (struct cv_paint){ .kind = CV_RADIAL, .ramp = ramp, .m = { 1, 0, 0, 1, -160, -40 }, .r0 = 0, .dr = 35 };
	g.a = g.cx * g.cx + g.cy * g.cy - g.dr * g.dr;
	circle(&p, 160, 40, 35); cv_fill(&c, &p, false, &g);
	cv_path_clear(&p); circle(&p, 60, 90, 40); circle(&p, 60, 90, 20); cv_fill(&c, &p, true, &red);
	cv_path_clear(&p); circle(&p, 90, 100, 30); cv_fill(&c, &p, false, &blue);
	struct cv_pen pen = { .width = 9, .miter = 10 };
	for (int j = 0; j < 3; j++) {
		cv_path_clear(&p); cv_path_clear(&q);
		cv_move(&p, 140 + j * 55, 130); cv_line(&p, 160 + j * 55, 90); cv_line(&p, 180 + j * 55, 130);
		pen.join = j; pen.cap = j; cv_stroke(&p, &pen, ID, &q); cv_fill(&c, &q, false, j == 1 ? &blue : &red);
	}
	pen = (struct cv_pen){ .width = 1, .miter = 10 };
	cv_path_clear(&p); cv_path_clear(&q); for (int j = 0; j < 8; j++) { cv_move(&p, 10, 150 + j * 3); cv_line(&p, 100, 150 + j * 9); }
	cv_stroke(&p, &pen, ID, &q); cv_fill(&c, &q, false, &(struct cv_paint){ .colour = 0xff000000 });
	float dash[] = { 8, 4 }; pen = (struct cv_pen){ .width = 3, .miter = 10, .dash = dash, .dashes = 2 };
	cv_path_clear(&p); cv_path_clear(&q); circle(&p, 270, 40, 30); cv_stroke(&p, &pen, ID, &q); cv_fill(&c, &q, false, &red);
	for (int i = 0; i < 4096; i++) im[i] = ((i ^ i >> 6) & 8 ? 0xff00a0ff : 0x40802000);
	struct cv_image pic = { im, 64, 64, 64, false };
	cv_draw(&c, &pic, 0, 0, 64, 64, (float[]){ 64, 0, 0, 64, 120, 150 });
	cv_draw(&c, &pic, 0, 0, 64, 64, (float[]){ 45, 45, -45, 45, 240, 145 });
	cv_draw(&c, &pic, 0, 0, 32, 32, (float[]){ 20, 0, 0, -30, 290, 230 });
	cv_path_clear(&p); circle(&p, 150, 215, 20); cv_clip(&c, &p, false, mask); cv_rect(&c, 0, 0, W, H, &blue); fresh();
	for (int i = 0; i < W * H; i++) sum = sum * 31 + px[i];
	printf("sum %08x\n", sum);
	if (n > 1) {
		FILE *f = fopen(a[1], "wb"); fprintf(f, "P6 %d %d 255\n", W, H);
		for (int i = 0; i < W * H; i++) fwrite(&px[i], 3, 1, f);
		fclose(f);
	}
#ifdef __DREAMCAST__
	const int R = 20;
#else
	const int R = 200;
#endif
	TIME("fill 320x240", R, cv_rect(&c, 0, 0, W, H, &white));
	TIME("clear 320x240", R, cv_clear(&c, 0, 0, W, H); );
	cv_rect(&c, 0, 0, W, H, &white);
	TIME("blend 320x240", R, cv_rect(&c, 0, 0, W, H, &blue));
	TIME("100 rects 8x8", R, for (int j = 0; j < 100; j++) cv_rect(&c, j * 3, j * 2, j * 3 + 8, j * 2 + 8, &red));
	TIME("circle r 40", R, cv_path_clear(&p); circle(&p, 60, 90, 40); cv_fill(&c, &p, false, &red));
	pen = (struct cv_pen){ .width = 2, .miter = 10 };
	TIME("10 lines", R, for (int j = 0; j < 10; j++) { cv_path_clear(&p); cv_path_clear(&q); cv_move(&p, 10, j * 20); cv_line(&p, 300, 200 - j * 10); cv_stroke(&p, &pen, ID, &q); cv_fill(&c, &q, false, &red); });
	TIME("picture 64x64", R, cv_draw(&c, &pic, 0, 0, 64, 64, (float[]){ 64, 0, 0, 64, 120, 150 }));
	TIME("picture larger 128", R, cv_draw(&c, &pic, 0, 0, 64, 64, (float[]){ 128, 0, 0, 128, 120, 50 }));
	TIME("picture turned 64", R, cv_draw(&c, &pic, 0, 0, 64, 64, (float[]){ 45, 45, -45, 45, 240, 145 }));
	cv_path_free(&p);
	cv_path_free(&q);
	printf("canvas end\n");
	return 0;
}
