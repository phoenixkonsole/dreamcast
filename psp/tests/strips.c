/* corner.S: many strips in one go against the same strips one after the other. Under qemu-sh4:  make -C psp/tests strips
 * (c) 2026 Pascal Papara. GPL v3 or later. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
typedef uint32_t u32; typedef uint16_t u16;
typedef struct { u32 flags; float x, y, z, u, v; u32 argb, more; } Corner;
struct Fast { float us, vs, uo, vo, fa, fb, scale, near, x0, x1, y0, y1; u32 vaddr; Corner *ready; int on, kind; float m[4][4] __attribute__((aligned(32))); int lift, row; Corner *end; };
int corners_short(Corner *, const void *, int, struct Fast *), corners_float(Corner *, const void *, int, struct Fast *), strips_short(Corner *, const void *, const u32 *, struct Fast *, int), strips_float(Corner *, const void *, const u32 *, struct Fast *, int);
static void single(void) { u32 x; asm volatile("sts fpscr,%0" : "=r"(x)); x &= ~(3u << 19); asm volatile("lds %0,fpscr" : : "r"(x)); }
static void twice(void) { u32 x; asm volatile("sts fpscr,%0" : "=r"(x)); x = (x & ~(1u << 20)) | 1u << 19; asm volatile("lds %0,fpscr" : : "r"(x)); }
static void matrix(const float *m) { asm volatile("frchg\n\tfmov.s @%0+,fr0\n\tfmov.s @%0+,fr1\n\tfmov.s @%0+,fr2\n\tfmov.s @%0+,fr3\n\tfmov.s @%0+,fr4\n\tfmov.s @%0+,fr5\n\tfmov.s @%0+,fr6\n\tfmov.s @%0+,fr7\n\tfmov.s @%0+,fr8\n\tfmov.s @%0+,fr9\n\tfmov.s @%0+,fr10\n\tfmov.s @%0+,fr11\n\tfmov.s @%0+,fr12\n\tfmov.s @%0+,fr13\n\tfmov.s @%0+,fr14\n\tfmov.s @%0+,fr15\n\tfrchg" : "+r"(m)); }
static Corner a[4096] __attribute__((aligned(32))), b[4096] __attribute__((aligned(32))), ready[64] __attribute__((aligned(32)));
static u32 vert[6 * 300]; static u16 ix[4096]; static u32 words[64];
int main(void) {
	int wrong = 0, seen = 0, gone = 0, behind = 0; srand(5);
	for (int round = 0; round < 4000; round++) {
		int isf = round & 1, k = 1 + rand() % 30, n = 0; float push = round % 5 ? 300 : 30;
		for (int i = 0; i < 300; i++) { int x = rand() % 400 - 200, y = rand() % 400 - 200, z = rand() % 400 - 200; u32 c = rand() * 77u; if (isf) { float *f = (float *)vert + i * 6; f[0] = rand() % 100 / 50.f; f[1] = rand() % 100 / 50.f; ((u32 *)f)[2] = c; f[3] = x; f[4] = y; f[5] = z; } else { short *s = (short *)vert + i * 8; s[0] = rand(); s[1] = rand(); ((u32 *)s)[1] = c; s[4] = x; s[5] = y; s[6] = z; } }
		for (int i = 0; i < k; i++) { int c = 3 + rand() % 12, at = rand() % 290; words[i] = 0x04040000 | c; for (int j = 0; j < c; j++) ix[n++] = at + rand() % 10; }
		struct Fast f = { 1 / 32768.f, 1 / 32768.f, .25f, .5f, -.3f, 300, .7f, 0, 0, 640, 0, 480, (u32)(uintptr_t)vert, ready, 1, 1, { { 300, 0, 1, 1 * (round % 3 ? 0 : 1) }, { 0, 300, 0, 0 }, { 320, 240, 1, 1 }, { (320 + (round % 7 - 3) * 200) * push, 240 * push, push, push } } }, g;
		float w[16]; single(); memcpy(w, f.m, 64); matrix(w); twice(); g = f;
		for (int i = 0; i < 64; i++) ready[i].flags = 0; memset(a, 0, sizeof a); memset(b, 0, sizeof b); Corner *t = a; const u16 *p = ix; int left = k; float near = 0;
		for (; left; left--) { int c = words[k - left] & 0xFFFF; float was = f.near; f.near = 0; single(); int r = (isf ? corners_float : corners_short)(t, p, c, &f); twice(); if (r < 0) break; if (!(r >> 8)) { if (f.near > near) near = f.near; t += c; t[-1].flags = 0xF0000000; seen++; } else { gone++; memset(t, 0, c * 32); } p += c; (void)was; }
		for (int i = 0; i < 64; i++) ready[i].flags = 0; single(); int r = (isf ? strips_float : strips_short)(b, ix, words, &g, k); twice(); if (left) behind++;
		if (r != left || g.end - b != t - a || memcmp(a, b, (char *)t - (char *)a) || g.near != near) { if (wrong++ < 5) printf("round %d: left %d %d, corners %d %d, near %g %g\n", round, left, r, (int)(t - a), (int)(g.end - b), near, g.near); }
	}
	printf("%d strips seen, %d left out, %d times behind the eye, %d wrong\n", seen, gone, behind, wrong); return wrong != 0;
}
