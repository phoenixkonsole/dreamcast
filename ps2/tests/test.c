/* Random programs, by the recompiler and by the interpreter: jit [how many] [first] [f: with the FPU, v: with VU0]
 * (c) 2027 Pascal Papara. GPL v3 or later. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdarg.h>
#include <math.h>
#include <sys/mman.h>
#include "../sys/ps2.h"
int talk; struct Stats stats; void gif_kick(u32 at_) { (void)at_; } extern int jit_exact; int jit_start(void); u16 *jit_dump(int *n); extern struct { u32 blocks, bytes, flushes, faults, wide, interp, again, native; } jit_stats;
void say(const char *f, ...) { va_list a; va_start(a, f); vprintf(f, a); puts(""); va_end(a); } void fatal(const char *f, ...) { va_list a; va_start(a, f); vprintf(f, a); puts(""); exit(2); }
void kernel_syscall(void) { cpu.lo[2] = 7; cpu.hi[2] = 0; } u64 now(void) { return 5; }
static u32 dev[4]; u32 io_read(u32 a) { return dev[a >> 2 & 3]; } void io_write(u32 a, u32 v) { dev[a >> 2 & 3] = v; } u64 io_read64(u32 a) { return io_read(a); } void io_write64(u32 a, u64 v) { io_write(a, v); io_write(a + 4, v >> 32); } void io_write128(u32 a, const u32 *v) { for (int i = 0; i < 4; i++) io_write(a + i * 4, v[i]); }
static u32 seed; static u32 rnd(u32 n) { seed = seed * 1103515245 + 12345; return (seed >> 12) % n; }
#define CODE 0x100000u
#define DATA 0x200000u
static u32 *c; static int fpu_too, vu_too;
static int reg(void) { static const u8 r[] = { 0, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 16, 17, 18, 30 }; return r[rnd(rnd(3) ? 8 : 16)]; }
#define R3(f) (rs << 21 | rt << 16 | rd << 11 | (f))
static u32 plain(void) {
	u32 rs = reg(), rt = reg(), rd = reg(), sa = rnd(32), im = rnd(3) ? rnd(64) : rnd(65536), base = rnd(3) ? 29 : 19, off = (rnd(64) - 8) * 8 & 0xFFFF;
	if (vu_too && rnd(3)) {
		u32 fs = rnd(6), ft = rnd(6), fd = rnd(6), d = rnd(3) ? 15 : rnd(16), x = 0x4A000000 | d << 21 | ft << 16 | fs << 11, k; off = (off + 1024) & 0xFFF0;
		switch (rnd(10)) {
		case 0: return 54u << 26 | base << 21 | ft << 16 | off; case 1: return 62u << 26 | base << 21 | ft << 16 | off;
		case 2: return 18u << 26 | (rnd(2) ? 1 : 5) << 21 | (24 + rnd(2)) << 16 | fs << 11; case 3: return rnd(2) ? 18u << 26 | 2 << 21 | rt << 16 | (1 + rnd(4)) << 11 : 18u << 26 | 6 << 21 | rt << 16 | (1 + rnd(4)) << 11;
		case 4: { static const u8 o[] = { 0x1C, 0x1D, 0x1E, 0x20, 0x21, 0x22, 0x23, 0x24, 0x25, 0x26, 0x27, 0x28, 0x29, 0x2A, 0x2C, 0x2D, 0x2E, 0x2F, 0x30, 0x31, 0x10, 0x11, 0x12, 0x13, 0x14, 0x15 }; k = o[rnd(sizeof o)]; break; }
		case 5: case 6: k = rnd(32); if (k >= 28) return 0x4A000000 | rnd(16) << 21 | ft << 16 | fs << 11 | 0xE << 6 | 0x3C; if (k > 15 && k < 24) k = 0x18 + (k & 3); break;
		default: k = rnd(0x30); if (k == 0x2E) x = (x | 0xE << 21) & ~(1u << 21); return x | fd << 6 | k;
		}
		if (k == 0x2E) x = (x | 0xE << 21) & ~(1u << 21); return x | (k >> 2) << 6 | 0x3C | (k & 3);
	}
	if (fpu_too && rnd(3)) {
		u32 fs = rnd(10), ft = rnd(10), fd = rnd(10); static const u8 f[] = { 0, 1, 2, 3, 0, 1, 2, 4, 5, 6, 7, 24, 25, 26, 28, 29, 30, 31, 28, 29, 40, 41, 50, 52, 54 };
		switch (rnd(9)) { case 0: return 49u << 26 | base << 21 | ft << 16 | ((off + 1024) & 0xFFFF); case 1: return 57u << 26 | base << 21 | ft << 16 | ((off + 1024) & 0xFFFF); case 2: return 17u << 26 | 4 << 21 | 20 << 16 | fs << 11; }
		return 17u << 26 | 16 << 21 | ft << 16 | fs << 11 | fd << 6 | f[rnd(sizeof f)];
	}
	if (!rnd(12)) {                                 /* from and to any address, with two instructions */
		static const u8 a[] = { 34, 26, 42, 44 }, b[] = { 38, 27, 46, 45 }; const int k = rnd(4), first = rnd(2), most = k & 1 ? 7 : 3; off = (off & 0xFFF8) + rnd(8); rs = base;
		const u32 x = (u32)a[k] << 26 | rs << 21 | rt << 16 | ((off + most) & 0xFFFF), y = (u32)b[k] << 26 | rs << 21 | rt << 16 | (off & 0xFFFF); *c++ = first ? x : y; return first ? y : x;
	}
	if (!rnd(20)) { *c++ = 28u << 26 | R3(rnd(2) ? 24 : 25); return 28u << 26 | R3(rnd(2) ? 24 : 18); }
	switch (rnd(22)) {
	case 0: case 1: { static const u8 f[] = { 32, 33, 34, 35, 36, 37, 38, 39, 42, 43, 45, 47, 10, 11 }; return R3(f[rnd(sizeof f)]); }
	case 2: { static const u8 f[] = { 33, 35, 37, 45, 45, 37 }; if (rnd(2)) rt = 0; else rs = 0; return R3(f[rnd(6)]); }
	case 3: { static const u8 f[] = { 0, 2, 3, 56, 58, 59, 60, 62, 63 }; if (!rnd(4)) sa = 0; rs = 0; return R3(f[rnd(9)] | sa << 6); }
	case 4: { static const u8 f[] = { 4, 6, 7, 20, 22, 23 }; return R3(f[rnd(6)]); }
	case 5: { static const u8 f[] = { 24, 25, 26, 27, 24 }; int k = f[rnd(5)]; if (k > 25) rd = 0; return R3(k); }
	case 6: rs = rt = 0; return R3(rnd(2) ? 16 : 18); case 7: rt = rd = 0; return R3(rnd(2) ? 17 : 19);
	case 8: case 9: return (8 + rnd(8)) << 26 | rs << 21 | rt << 16 | im; case 10: return 25u << 26 | rs << 21 | rt << 16 | im;
	case 11: return 15u << 26 | rt << 16 | im;
	case 12: { static const u8 o[] = { 32, 33, 35, 36, 37, 39, 55, 30, 34, 38, 26, 27 }; u32 k = o[rnd(12)]; if (k == 30) off &= ~15; if (k == 32 || k == 36) off += rnd(8); if (k == 33 || k == 37) off += rnd(4) * 2; if (k == 35) off += rnd(2) * 4; if (k == 34 || k == 38 || k == 26 || k == 27) off += rnd(8); return k << 26 | base << 21 | rt << 16 | (off & 0xFFFF); }
	case 13: case 14: { static const u8 o[] = { 40, 41, 43, 63, 31, 42, 46, 44, 45 }; u32 k = o[rnd(9)]; if (k == 31) off &= ~15; if (k == 40) off += rnd(8); if (k == 41) off += rnd(4) * 2; if (k == 43) off += rnd(2) * 4; if (k == 42 || k == 46 || k == 44 || k == 45) off += rnd(8); return k << 26 | base << 21 | rt << 16 | (off & 0xFFFF); }
	case 15: { static const u32 f[] = { 41 | 18 << 6, 9 | 14 << 6, 41 | 14 << 6, 8 | 18 << 6, 9 | 18 << 6, 40 | 18 << 6, 0, 1, 24, 25, 16, 18, 4, 9 | 8 << 6, 9 | 9 << 6, 8, 48, 48 | 1 << 6, 41 | 8 << 6, 41 | 9 << 6, 60 | 3 << 6, 41 | 19 << 6,
			8 | 4 << 6, 8 | 7 << 6, 8 | 26 << 6, 8 | 27 << 6, 40 | 7 << 6, 40 | 26 << 6, 40 | 27 << 6, 54 }; u32 k = f[rnd(sizeof f / sizeof *f)]; if (k == 54) k |= sa << 6; if (k == (41 | 18 << 6) && rnd(2)) rt = 0; return 28u << 26 | R3(k); }
	case 16: return 28u << 26 | R3(rnd(2) ? 17 : 19); case 17: return (rnd(2) ? 35u : 43u) << 26 | 20 << 21 | rt << 16 | (rnd(4) * 4);      /* a device */
	case 18: { u32 k = rd ? rd : 2; rt = rs; c[0] = k << 11 | rt << 16 | 60; c++; return k << 11 | k << 16 | sa << 6 | (rnd(2) ? 63 : 62); }
	case 19: return 0x40 | 20 << 21 | 2 << 16 | 2 << 11 | 33;
	}
	return 0x2402u << 16 | im;
}
static void program(void) {
	c = (u32 *)CODE; int n = 4 + rnd(50), loop = rnd(3) == 0; u32 top = CODE; u32 *fix[8]; int nf = 0;
	if (rnd(2)) { *c++ = plain(); top = (u32)c; }
	for (int i = 0; i < n; i++) {
		if (rnd(6) == 0 && nf < 8) {
			u32 rs = reg(), rt = rnd(2) ? 0 : reg(), k = rnd(fpu_too ? 12 : 10); static const u8 b[] = { 4, 5, 20, 21, 4, 5 }; if (rnd(4) == 0) { *c++ = rs << 21 | reg() << 16 | 2 << 11 | 42; rs = 2; rt = 0; k = rnd(4); }
			fix[nf++] = c; *c++ = k < 6 ? (u32)b[k] << 26 | rs << 21 | rt << 16 : k == 6 ? (rnd(2) ? 6u : 22u) << 26 | rs << 21 : k == 7 ? (rnd(2) ? 7u : 23u) << 26 | rs << 21 : k < 10 ? 1u << 26 | rs << 21 | rnd(4) << 16 : 17u << 26 | 8 << 21 | rnd(4) << 16;
			u32 *at_ = c; u32 v = plain(); if (c != at_) c = at_; *c++ = v;
		} else { u32 v = plain(); *c++ = v; }
	}
	if (loop) { *c++ = 0x25EFFFFF; if (rnd(2)) { *c++ = (rnd(2) ? 5u : 21u) << 26 | 15 << 21; } else *c++ = 7u << 26 | 15 << 21; c[-1] |= ((top - (u32)c) >> 2) & 0xFFFF; u32 *at_ = c; u32 v = plain(); c = at_; *c++ = v; }
	if (rnd(4) == 0) *c++ = 12;
	for (int i = 0; i < nf; i++) { u32 to = rnd(2) ? (u32)c : (u32)(fix[i] + 2 + rnd(c - fix[i] - 1)); if (to > (u32)c) to = (u32)c; *fix[i] |= ((to - (u32)fix[i] - 4) >> 2) & 0xFFFF; }
	if (rnd(3) == 0) { *c = 3u << 26 | (u32)(c + 4) >> 2; { u32 *at_ = c; u32 v = plain(); c = at_; c[0] = 3u << 26 | (u32)(c + 4) >> 2; c[1] = v; } c[2] = 0x1000FFFF; c[3] = 0; c[4] = 31u << 21 | 8; c[5] = 0; } else { c[0] = 0x1000FFFF; c[1] = 0; }
}
static int same(u32 a, u32 b) { if (a == b) return 1; float x, y; memcpy(&x, &a, 4); memcpy(&y, &b, 4); if (!(a << 1) && !(b << 1)) return 1; if (!isfinite(x) || !isfinite(y) || fabsf(x) > 1e9f || fabsf(y) > 1e9f) return 1; return fabsf(x - y) <= 1e-4f * (fabsf(x) + fabsf(y)) + 1e-3f; }
static int stopped;
static int run(int s, int loud) {
	static Cpu c0, c1, c2; static u8 m0[4096], m1[4096];
	seed = s * 104729; cpu_forget();
	for (int i = 0; i < 4096; i += 4) *(u32 *)(m0 + i) = rnd(2) ? rnd(200) - 100 : rnd(1 << 20) * 4099; if (fpu_too) for (int i = 1024; i < 3072; i += 4) *(float *)(m0 + i) = (int)rnd(40) - 20;
	for (int i = 0; i < 128; i += 4) *(u32 *)(m0 + 0x800 + i) = 0;
	int wide = rnd(3) == 0 || vu_too; for (int i = 1; i < 32; i++) { cpu.lo[i] = rnd(2) ? rnd(100) - 50 : rnd(1 << 20) * 4099; cpu.hi[i] = wide && rnd(2) ? rnd(1 << 20) * 4099 : (u32)((s32)cpu.lo[i] >> 31); cpu.up[i][0] = rnd(1 << 20) * 4099; cpu.up[i][1] = rnd(1 << 20) * 4099; }
	for (int i = 0; i < 32; i++) { float f = (int)rnd(40) - 20; memcpy(&cpu.f[i], &f, 4); } float f = 3; memcpy(&cpu.acc, &f, 4); cpu.lo[20] = 0x10000000; cpu.hi[20] = 0; cpu.lo[29] = DATA + 0x400; cpu.hi[29] = 0; cpu.lo[19] = DATA + 0x800; cpu.hi[19] = 0; cpu.lo[15] = 1 + rnd(5); cpu.hi[15] = 0;
	static Vu v0; if (vu_too) { memset(vu, 0, sizeof vu); for (int i = 0; i < 128; i++) vu[0].vf[i >> 2][i & 3] = (int)rnd(40) - 20; vu[0].vf[0][0] = vu[0].vf[0][1] = vu[0].vf[0][2] = 0; vu[0].vf[0][3] = 1; vu[0].q = vu[0].i = 2; for (int i = 24; i < 26; i++) { float g[4] = { 1, -2, 3, i }; memcpy(&cpu.lo[i], g, 4); memcpy(&cpu.hi[i], g + 1, 4); memcpy(cpu.up[i], g + 2, 8); } v0 = vu[0]; }
	for (int i = 0; i < 4; i++) { cpu.mlo[i] = rnd(1 << 20); cpu.mhi[i] = rnd(1 << 20); dev[i] = i * 77777; } cpu.wide = wide; cpu.pc = CODE; cpu.sa = rnd(16); cpu.cc = 0; cpu.left = 3000; c0 = cpu; u32 d0[4]; memcpy(d0, dev, 16);
	memcpy((void *)DATA, m0, 4096); for (int k = 0; k < 60; k++) { cpu_go(); cpu.left = 1000; } c1 = cpu; memcpy(m1, (void *)DATA, 4096); u32 d1[4]; memcpy(d1, dev, 16); static Vu v1; v1 = vu[0]; vu[0] = v0;
	if (!c1.wide) for (int i = 1; i < 32; i++) c1.hi[i] = (u32)((s32)c1.lo[i] >> 31);
	cpu = c0; memcpy((void *)DATA, m0, 4096); memcpy(dev, d0, 16); ee_run(); c2 = cpu; if (*(u32 *)(uintptr_t)c2.pc != 0x1000FFFF) return 0; int e = 0; if (stopped) { stopped = 0; return 0; }
	for (int i = 0; i < 32; i++) { if (vu_too && (i & ~1) == 24) continue; if (c1.lo[i] != c2.lo[i] || c1.hi[i] != c2.hi[i]) { if (loud) say("%d: r%d is %08x %08x and not %08x %08x", s, i, c1.hi[i], c1.lo[i], c2.hi[i], c2.lo[i]); e = 1; } if (memcmp(c1.up[i], c2.up[i], 8)) { if (loud) say("%d: the upper half of r%d", s, i); e = 1; } if (!same(c1.f[i], c2.f[i])) { if (loud) say("%d: f%d is %08x and not %08x", s, i, c1.f[i], c2.f[i]); e = 1; } }
	if (memcmp(c1.mlo, c2.mlo, 32)) { if (loud) say("%d: LO HI %08x %08x %08x %08x and not %08x %08x %08x %08x", s, c1.mlo[0], c1.mlo[1], c1.mhi[0], c1.mhi[1], c2.mlo[0], c2.mlo[1], c2.mhi[0], c2.mhi[1]); e = 1; }
	for (int i = 0; i < 4096; i += 4) { u32 a = *(u32 *)(m1 + i), b = *(u32 *)(DATA + i); if (fpu_too ? !same(a, b) : a != b) { if (loud) say("%d: memory %x is %08x and not %08x", s, i, a, b); e = 1; break; } } if (memcmp(d1, dev, 16)) { if (loud) say("%d: the device", s); e = 1; }
	if (vu_too) for (int i = 0; i < 132; i++) { u32 a, b; memcpy(&a, &v1.vf[0][0] + i, 4); memcpy(&b, &vu[0].vf[0][0] + i, 4); if (!same(a, b)) { if (loud) say("%d: vf%d.%d is %08x and not %08x", s, i / 4, i & 3, a, b); e = 1; } }
	if (c1.cc != c2.cc && !fpu_too) e = 1;
	return e;
}
int main(int n, char **v) {
	int many = n > 1 ? atoi(v[1]) : 2000, start = n > 2 ? atoi(v[2]) : 1, bad = 0; fpu_too = n > 3; vu_too = n > 3 && *v[3] == 'v'; setvbuf(stdout, NULL, _IOLBF, 0);
	if (mmap((void *)CODE, 0x200000, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED, -1, 0) == MAP_FAILED || !jit_start()) return 1;
	jit_exact = 1;
	for (int s = start; s < start + many && bad < 3; s++) {
		seed = s * 7919; program(); if (!run(s, 0)) continue;
		for (int again = 1; again;) { again = 0; for (u32 *p = (u32 *)CODE; p < c; p++) if (*p) { u32 was = *p; *p = 0; if (!run(s, 0)) *p = was; else again = 1; } }      /* what it takes at least */
		run(s, 1); bad++; say("program %d:", s); for (u32 *p = (u32 *)CODE; p < c + 6; p++) if (*p) say("%08x %08x", (u32)(uintptr_t)p, *p);
		if (many == 1) { int k; u16 *p = jit_dump(&k); FILE *f = fopen("jit.bin", "wb"); fwrite(p, 2, k, f); fclose(f); }
	}
	say("%d bad; %u blocks, %u faults, %u wide, %u interpreted", bad, jit_stats.blocks, jit_stats.faults, jit_stats.wide, jit_stats.interp); return bad != 0;
}
