/* Random programs for the vector units, by the recompiler and by the interpreter: vu [how many] [first]
 * (c) 2027 Pascal Papara. GPL v3 or later. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdarg.h>
#include <math.h>
#include "../sys/ps2.h"
int talk; struct Stats stats; static u8 mem[0x8800] __attribute__((aligned(64))); int vujit_start(void); const u16 *vujit_dump(int *n); extern struct { u32 programs, bytes, flushes, interpreted; } vujit_stats; Cpu cpu;
u32 jit_gbr; void *jit_table; void jit_link(void) {} void jit_find(void) {} void jit_learn(void) {} void jit_fault(void) {} void jit_widen(void) {} u32 jit_fault_pc, jit_fault_t;
static int endless; void say(const char *f, ...) { if (strstr(f, "not end")) { endless = 1; return; } va_list a; va_start(a, f); vprintf(f, a); puts(""); va_end(a); } void fatal(const char *f, ...) { va_list a; va_start(a, f); vprintf(f, a); puts(""); exit(2); }
static u32 kicks; extern u8 vujit_mac; void gif_kick(u32 at) { kicks = kicks * 31 + (at & 1023) + 1; } void jit_flush_icache(void *a, u32 n) { (void)a; (void)n; }
static u32 seed; static u32 rnd(u32 n) { seed = seed * 1103515245 + 12345; return (seed >> 12) % n; }
static u32 *c; static u32 up0(void) {
	u32 fd = rnd(8), fs = rnd(8), ft = rnd(8), d = rnd(3) ? 15 : rnd(16), k = rnd(12); u32 r = d << 21 | ft << 16 | fs << 11; static const u8 sp[] = { 0x10, 0x11, 0x12, 0x13, 0x14, 0x15, 0x16, 0x1D };
	if (k < 4) return r | fd << 6 | rnd(0x1C); if (k < 6) return r | fd << 6 | (0x1C + rnd(20)); if (k == 6) return 0x2FF;
	if (k < 9) { u32 j = rnd(16); return r | (j >> 2) << 6 | 0x3C | (j & 3); } if (k == 9) { u32 j = 0x18 + rnd(4); return r | (j >> 2) << 6 | 0x3C | (j & 3); }
	if (k == 10) { static const u8 o[] = { 0x1C, 0x1E, 0x1F, 0x1F, 0x1F, 0x20, 0x21, 0x22, 0x23, 0x24, 0x25, 0x26, 0x27, 0x28, 0x29, 0x2A, 0x2C, 0x2D, 0x2E }; u32 j = o[rnd(sizeof o)]; return r | (j >> 2) << 6 | 0x3C | (j & 3); }
	{ u32 j = sp[rnd(sizeof sp)]; return r | (j >> 2) << 6 | 0x3C | (j & 3); }
}
static int whole;              /* with numbers that are none of the FPU: then no flags, NaN has different ones */
static u32 up_(void) { u32 u = up0(); if ((u & 63) == 0x2E || (u & 0x7FF) == 0x2FE) u |= 0xE << 21, u &= ~(1u << 21); return !whole && (u & 0x3C) == 0x3C && (u >> 4 & 0x7C) == 0x14 ? 0x2FF : u; }
static u32 low0(void) {
	u32 fs = rnd(8), ft = rnd(8), it = rnd(8), is = rnd(8), id = rnd(8), d = rnd(3) ? 15 : rnd(16), off = (rnd(32) - 8) & 0x7FF, r = d << 21 | ft << 16 | fs << 11;
#define K(k) (0x80000000u | ((k) >> 2) << 6 | 0x3C | ((k) & 3))
	switch (rnd(22)) {
	case 0: case 1: return d << 21 | ft << 16 | is << 11 | off; case 2: case 3: return 1u << 25 | d << 21 | it << 16 | fs << 11 | off;
	case 4: return 4u << 25 | d << 21 | it << 16 | is << 11 | off; case 5: return 5u << 25 | d << 21 | it << 16 | is << 11 | off;
	case 6: return (8u + rnd(2)) << 25 | it << 16 | is << 11 | rnd(300); case 7: { static const u8 f[] = { 0x30, 0x31, 0x32, 0x34, 0x35 }; return 0x80000000u | it << 16 | is << 11 | id << 6 | f[rnd(5)]; }
	case 8: { static const u8 f[] = { 0x10, 0x12, 0x13, 0x12, 0x11 }; return (u32)f[rnd(5)] << 25 | (rnd(2) ? 1u << rnd(24) : rnd(1 << 18) * 64 + rnd(64)); } case 9: return (rnd(2) ? 0x1Au : 0x1Bu) << 25 | it << 16 | is << 11; case 10: return 0x1Cu << 25 | it << 16;
	case 11: return K(0x30) | r; case 12: return K(0x31) | r; case 13: return K(0x34) | d << 21 | ft << 16 | is << 11; case 14: return K(0x35) | d << 21 | it << 16 | fs << 11; case 15: return K(0x36 + rnd(2)) | d << 21 | it << 16 | is << 11;
	case 16: return K(0x38 + rnd(3)) | rnd(16) << 21 | ft << 16 | fs << 11; case 17: return K(0x3B) ; case 18: return K(0x3C) | rnd(4) << 21 | it << 16 | fs << 11; case 19: return K(0x3D) | d << 21 | ft << 16 | is << 11;
	case 20: return rnd(2) ? K(0x6C) | is << 11 : K(0x68) | it << 16; case 21: return rnd(4) ? 0x16u << 25 | it << 16 | rnd(4) : K(0x40 + rnd(2)) | d << 21 | ft << 16;
	} return 0x8000033C;
}
static u32 low(void) { u32 l = low0(), k = l >> 25; if (whole ? k >= 0x10 && k < 0x1D : (l & 0xFE0007FF) == K(0x3D) || k == 5) return 0x8000033C; return l; }
static int calm; static void calm_down(void) { if (calm) for (int i = 0; i < 14; i++) { c[0] = 0x8000033C; c[1] = 0x2FF; c += 2; } }        /* all is finished where ways meet */
static void program(void) {
	u32 *land[32]; int nl = 0;
	c = (u32 *)mem; int n = 2 + rnd(24), loop = rnd(3) == 0, top = 0; u32 *fix[6]; int nf = 0;
	if (loop) { c[0] = 8u << 25 | 9 << 16 | (1 + rnd(4)); c[1] = 0x2FF; c += 2; top = 1; calm_down(); }
	for (int i = 0; i < n; i++) {
		if (calm && !rnd(6)) { land[nl++] = c; calm_down(); }
		if (!rnd(7) && nf < 6) { fix[nf++] = c; static const u8 b[] = { 0x28, 0x29, 0x2C, 0x2D, 0x2E, 0x2F, 0x20, 0x21 }; u32 k = b[rnd(8)]; c[0] = k << 25 | (k == 0x21 ? 8 : rnd(8)) << 16 | (k < 0x22 ? 0 : rnd(8)) << 11; c[1] = up_(); c += 2; c[0] = low(); c[1] = up_(); c += 2; calm_down(); continue; }
		if (!rnd(12)) { float f = rnd(100) / 16.f - 3; memcpy(c, &f, 4); c[1] = up_() | 0x80000000; } else { c[0] = low(); c[1] = up_(); } c += 2;
	}
	if (calm) { land[nl++] = c; calm_down(); }
	if (loop) { c[0] = 9u << 25 | 9 << 16 | 9 << 11 | 1; c[1] = up_(); c[2] = 0x8000033C; c[3] = 0x2FF; c += 4; c[0] = 0x2Du << 25 | 9 << 11 | ((top - ((c - (u32 *)mem) / 2) - 1) & 0x7FF); c[1] = up_(); c[2] = low(); c[3] = up_(); c += 4; }
	u32 *end = c; c[0] = low(); c[1] = up_() | 0x40000000; c[2] = low(); c[3] = up_(); c += 4;
	for (int i = 0; i < nf; i++) { int a = (fix[i] - (u32 *)mem) / 2, e = (end - (u32 *)mem) / 2, to = a + 2 + rnd(e - a - 1); if (to > e) to = e; if (calm) { do to = (land[rnd(nl)] - (u32 *)mem) / 2; while (to < a + 2); } fix[i][0] |= (to - a - 1) & 0x7FF; }
}
static int same(u32 a, u32 b) {
	if (a == b || (!(a << 1) && !(b << 1))) return 1; float x, y; memcpy(&x, &a, 4); memcpy(&y, &b, 4); if (!isfinite(x) || !isfinite(y) || fabsf(x) > 1e15f || fabsf(y) > 1e15f) return 1; if (fabsf(x) < 1e-5f && fabsf(y) < 1e-5f) return 1; if (abs((int)(a - b)) < 64) return 1; return fabsf(x - y) <= 2e-4f * (fabsf(x) + fabsf(y)) + 2e-5f;
}
static u8 data0[0x4000]; static Vu begin_; static char why[200];
static int run(int s) {                             /* 1: different */
	static Vu a; static u8 da[0x4000]; (void)s;
	Vu *v = &vu[1]; *v = begin_; memcpy(mem + 0x4000, data0, 0x4000); kicks = 0; endless = 0; { u32 x = 0xC0000; __asm__ volatile("lds %0,fpscr" : : "r"(x)); } vu_run(1); if (endless) return 0; a = *v; memcpy(da, mem + 0x4000, 0x4000); u32 k = kicks;
	*v = begin_; memcpy(mem + 0x4000, data0, 0x4000); kicks = 0; memcpy(mem + 0x8000, data0, 0x800); memcpy(mem + 0x3800, data0 + 0x3800, 0x800); vu_code_changed(1); vu_go(1); if (memcmp(mem + 0x8000, data0, 0x800) || memcmp(mem + 0x3800, data0 + 0x3800, 0x800)) return 0;     /* written over the edge, which the recompiler does not do right */
#define BAD(...) { snprintf(why, sizeof why, __VA_ARGS__); return 1; }
	for (int r = 1; r < 32; r++) for (int i = 0; i < 4; i++) { u32 x, y; memcpy(&x, &a.vf[r][i], 4); memcpy(&y, &v->vf[r][i], 4); if (!same(x, y)) BAD("vf%d.%c is %08x %g and not %08x %g", r, "xyzw"[i], y, v->vf[r][i], x, a.vf[r][i]); }
	for (int i = 0; i < 4; i++) { u32 x, y; memcpy(&x, &a.acc[i], 4); memcpy(&y, &v->acc[i], 4); if (!same(x, y)) BAD("acc.%c is %g and not %g", "xyzw"[i], v->acc[i], a.acc[i]); }
	for (int r = 1; r < 16; r++) if (a.vi[r] != v->vi[r]) BAD("vi%d is %x and not %x", r, v->vi[r], a.vi[r]);
	{ u32 x, y; memcpy(&x, &a.q, 4); memcpy(&y, &v->q, 4); if (!same(x, y)) BAD("q is %g and not %g", v->q, a.q); } if (!whole && (a.clip ^ v->clip) & 0xFFFFFF) BAD("clip is %06x and not %06x", v->clip, a.clip); if (!whole && vujit_mac && (a.mac ^ v->mac) & 0xFF) BAD("mac is %x and not %x", v->mac, a.mac);
	if (k != kicks) BAD("kicks"); for (int i = 0; i < 0x1000; i++) if (!same(((u32 *)da)[i], ((u32 *)(mem + 0x4000))[i])) BAD("data %x.%d is %08x and not %08x", i / 4, i & 3, ((u32 *)(mem + 0x4000))[i], ((u32 *)da)[i]);
	return 0;
}
int main(int argc, char **argv) {
	int n = argc > 1 ? atoi(argv[1]) : 1000, first = argc > 2 ? atoi(argv[2]) : 1, bad = 0; vujit_start(); setvbuf(stdout, NULL, _IOLBF, 0);
	for (int s = first; s < first + n; s++) {
		seed = s * 7919; calm = argc > 3; whole = s % 4 == 0; memset(mem, 0, sizeof mem); memset(&begin_, 0, sizeof begin_); begin_.code = mem; begin_.data = mem + 0x4000; begin_.mask = 0x3FFF; begin_.q = 1; begin_.r = 1; begin_.i = 2; begin_.top = rnd(100); begin_.clip = rnd(1 << 18) * 64;
		for (int r = 1; r < 32; r++) for (int i = 0; i < 4; i++) begin_.vf[r][i] = (rnd(64) - 32.f) / 8; for (int i = 0; i < 4; i++) begin_.acc[i] = (rnd(64) - 32.f) / 8; begin_.vf[0][3] = 1; for (int r = 1; r < 16; r++) begin_.vi[r] = rnd(900) + 20;
		for (int i = 0; i < 0x1000; i++) ((float *)data0)[i] = (rnd(64) - 32.f) / 8; program();
		if (!run(s)) continue; char w[200]; strcpy(w, why); bad++;
		/* leave out what does not matter */
		for (int again = 1; again;) { again = 0; for (u32 *p = (u32 *)mem; p < c; p += 2) { u32 a = p[0], b = p[1]; if (a != 0x8000033C && !(b >> 31) && (a >> 16 & 15) != 9 && (a >> 11 & 15) != 9) { p[0] = 0x8000033C; if (run(s)) again = 1; else p[0] = a; } if ((b & 0x7FF) != 0x2FF) { p[1] = 0x2FF | (b & 0xC0000000); if (run(s)) again = 1; else p[1] = b; } } }
		run(s); printf("%d: %s\n", s, why); for (u32 *p = (u32 *)mem; p < c; p += 2) if (p[0] != 0x8000033C || p[1] != 0x2FF) printf("  %3d: %08x %08x\n", (int)(p - (u32 *)mem) / 2, p[1], p[0]);
		if (getenv("DUMP")) { int k; vujit_start(); run(s); const u16 *o = vujit_dump(&k); FILE *f = fopen(getenv("DUMP"), "wb"); fwrite(o, 2, k, f); fclose(f); break; } if (bad == 4) break;
	}
	printf("%d bad; %u programs, %u interpreted\n", bad, vujit_stats.programs, vujit_stats.interpreted); return bad != 0;
}
