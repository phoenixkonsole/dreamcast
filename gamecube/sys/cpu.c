/* The Gekko, one instruction after the other: what the recompiler does not do, and what it is compared with.
 * (c) 2027 Pascal Papara. GPL v3 or later. */
#include <math.h>
#include <string.h>
#include <stdio.h>
#include "gc.h"
#include "gx.h"
Cpu cpu __attribute__((aligned(32))); int cpu_cost = 4; u32 cpu_gqr_used;
#define D ((op) >> 21 & 31)
#define A ((op) >> 16 & 31)
#define B ((op) >> 11 & 31)
#define C ((op) >> 6 & 31)
#define RC (op & 1)
#define IMM ((s32)(s16)op)
#define R cpu.r
#define RA0 (A ? R[A] : 0)

void cpu_reset(u32 pc) { memset(&cpu, 0, sizeof cpu); cpu.pc = pc; cpu.msr = 0x2032; cpu.hid[0] = 0x0011C464; cpu.hid[2] = 0xE0000000; }
void cpu_exception(int vector, u32 back) {
#ifdef TRACE
	if (vector != 0x500 && vector != 0x900 && vector != 0xC00 && vector != 0x800) { static int k; if (k++ < 5) printf("exception %x at %08x op %08x dar %08x lr %08x\n", vector, back, RAM32(PHYS(back)), cpu.dar, cpu.lr); }
#endif
	cpu.srr0 = back; cpu.srr1 = cpu.msr & 0x87C0FFFF; cpu.msr &= ~0x04EF36u; cpu.npc = cpu.pc = vector;
}
static void cr0(u32 v) { cpu.cr[0] = ((s32)v < 0 ? LT : v ? GT : EQ) | (cpu.xer >> 31); }
static u32 get_cr(void) { u32 v = 0; for (int i = 0; i < 8; i++) v = v << 4 | cpu.cr[i]; return v; }
static u32 mask(int b, int e) { u32 m = (~0u >> b) ^ (e == 31 ? 0 : ~0u >> (e + 1)); return b <= e ? m : ~((~0u >> (e + 1)) ^ (~0u >> b)); }
static u32 rotl(u32 v, int n) { return n ? v << n | v >> (32 - n) : v; }
static void overflow(int o) { if (o) cpu.xer |= 0xC0000000; else cpu.xer &= ~0x40000000u; }
static u32 add(u32 a, u32 b, u32 c, u32 op, int carry) {
	u64 s = (u64)a + b + c; u32 v = (u32)s; if (carry) cpu.ca = s >> 32;
	if (op & 0x400) overflow((~(a ^ b) & (a ^ v)) >> 31);
	return v;
}
static double bits_d(u64 v) { double d; memcpy(&d, &v, 8); return d; }
static u64 d_bits(double d) { u64 v; memcpy(&v, &d, 8); return v; }
static u32 f_bits(float f) { u32 v; memcpy(&v, &f, 4); return v; }
static float bits_f(u32 v) { float f; memcpy(&f, &v, 4); return f; }

u32 cpu_mfspr(int n) {
	switch (n) {
	case 1: return (cpu.xer & 0xC000007F) | cpu.ca << 29;
	case 8: return cpu.lr; case 9: return cpu.ctr; case 18: return cpu.dsisr; case 19: return cpu.dar;
	case 22: { s64 t = cpu.dec_at - NOW(); return t < 0 ? -(u32)by12(-t) : (u32)by12(t); }
	case 26: return cpu.srr0; case 27: return cpu.srr1;
	case 272: case 273: case 274: case 275: return cpu.sprg[n - 272];
	case 268: return tb_now(); case 269: return (u32)((by12(NOW()) + cpu.tb_off) >> 32);
	case 287: return 0x00083214;
	case 912 ... 919: return cpu.gqr[n - 912];
	case 920: return cpu.hid[2]; case 921: return cpu.wpar & ~31u; case 922: return cpu.dma[0]; case 923: return cpu.dma[1];
	case 1008: return cpu.hid[0]; case 1009: return cpu.hid[1]; case 1017: return cpu.l2cr;
	case 528 ... 543: return cpu.bat[n - 528];
	}
	return 0;
}
void cpu_mtspr(int n, u32 v) {
	switch (n) {
	case 1: cpu.xer = v & 0xC000007F; cpu.ca = v >> 29 & 1; break;
	case 8: cpu.lr = v; break; case 9: cpu.ctr = v; break; case 18: cpu.dsisr = v; break; case 19: cpu.dar = v; break;
	case 22: cpu.dec_at = NOW() + (u64)v * 12; ev_set(EV_DEC, cpu.dec_at); break;
	case 26: cpu.srr0 = v; break; case 27: cpu.srr1 = v; break;
	case 272: case 273: case 274: case 275: cpu.sprg[n - 272] = v; break;
	case 284: { u64 t = by12(NOW()) + cpu.tb_off; cpu.tb_off += ((t & ~0xFFFFFFFFull) | v) - t; break; }
	case 285: { u64 t = by12(NOW()) + cpu.tb_off; cpu.tb_off += ((u64)v << 32 | (u32)t) - t; break; }
	case 912 ... 919: if (cpu.gqr[n - 912] != v) { cpu.gqr[n - 912] = v; if (cpu_gqr_used >> (n - 912) & 1) cpu_forget(0, RAM_SIZE); } break;
	case 920: cpu.hid[2] = v; break; case 921: cpu.wpar = v; break; case 922: cpu.dma[0] = v; break;
	case 923:
		cpu.dma[1] = v & ~2u;
		if (v & 2) {                                /* between memory and the locked cache */
			u32 m = cpu.dma[0] & ~31u, l = v & ~31u, n = ((cpu.dma[0] & 31) << 2 | (v >> 2 & 3)) * 32; if (!n) n = 4096;
			if (v & 16) for (u32 i = 0; i < n; i += 4) mem_write(l + i, mem_read(m + i, 4), 4); else for (u32 i = 0; i < n; i += 4) mem_write(m + i, mem_read(l + i, 4), 4);
		}
		break;
	case 1008: cpu.hid[0] = v & ~0xC00u; break; case 1009: cpu.hid[1] = v; break; case 1017: cpu.l2cr = v & ~1u; break;
	case 528 ... 543: cpu.bat[n - 528] = v; break;
	}
}

/* ---- paired singles in memory */
static float scale_of(int s) { return ldexpf(1, -(s << 26 >> 26)); }
static float unpack(u32 a, int type, float k) {
	switch (type) { case 4: return mem_read(a, 1) * k; case 5: return mem_read(a, 2) * k; case 6: return (s8)mem_read(a, 1) * k; case 7: return (s16)mem_read(a, 2) * k; }
	return bits_f(mem_read(a, 4));
}
static void pack(u32 a, int type, float k, float v) {
	static const float low[] = { 0, 0, -128, -32768 }, high[] = { 255, 65535, 127, 32767 };
	if (type < 4) { mem_write(a, f_bits(v), 4); return; }
	v *= k; if (!(v > low[type - 4])) v = low[type - 4]; if (v > high[type - 4]) v = high[type - 4];
	mem_write(a, (u32)(s32)v, type & 1 ? 2 : 1);
}
static int size_of(int type) { return type < 4 ? 4 : type & 1 ? 2 : 1; }
static void psq_load(int d, u32 a, int one, int q) {
	u32 g = cpu.gqr[q]; int t = g >> 16 & 7; float k = scale_of(g >> 24 & 63), x = unpack(a, t, k), y = one ? 1 : unpack(a + size_of(t), t, k);
	fsets(d, x); cpu.p1[d] = y; cpu.pair |= 1u << d;
}
static void psq_store(int s, u32 a, int one, int q) {
	u32 g = cpu.gqr[q]; int t = g & 7; float k = 1 / scale_of(g >> 8 & 63), y = fget1(s);
	pack(a, t, k, (float)fget(s)); if (!one) pack(a + size_of(t), t, k, y);
}
static void pset(int d, float a, float b) { fsets(d, a); cpu.p1[d] = b; cpu.pair |= 1u << d; }
static int compare(double a, double b) { return a < b ? LT : a > b ? GT : a == b ? EQ : SO; }
static u32 to_int(double v, int nearest) {
	if (v != v) return 0x80000000; if (v >= 2147483647.0) return 0x7FFFFFFF; if (v <= -2147483648.0) return 0x80000000;
	return (u32)(s32)(nearest ? rint(v) : v);
}

static void op59(u32 op) {                          /* singles */
	double a = fget(A), b = fget(B), c = fget(C), v;
	switch (op >> 1 & 31) {
	case 18: v = a / b; break; case 20: v = a - b; break; case 21: v = a + b; break; case 24: v = 1 / b; break; case 25: v = a * c; break;
	case 28: v = a * c - b; break; case 29: v = a * c + b; break; case 30: v = -(a * c - b); break; case 31: v = -(a * c + b); break;
	default: return;
	}
	fsets(D, (float)v); if (RC) cpu.cr[1] = cpu.fpscr >> 28;
}
static void op63(u32 op) {
	int x = op >> 1 & 31; double a, b = fget(B), c;
	if (x & 16) {
		a = fget(A); c = fget(C);
		switch (x) {
		case 18: a = a / b; break; case 20: a = a - b; break; case 21: a = a + b; break; case 22: a = sqrt(b); break; case 23: a = a >= 0 ? c : b; break; case 25: a = a * c; break;
		case 26: a = 1 / sqrt(b); break; case 28: a = a * c - b; break; case 29: a = a * c + b; break; case 30: a = -(a * c - b); break; case 31: a = -(a * c + b); break;
		}
		if (x == 23 && (cpu.single >> (fget(A) >= 0 ? C : B) & 1)) { u32 p = cpu.pair; fsets(D, (float)a); cpu.pair = p; } else fset(D, a);
		if (RC) cpu.cr[1] = cpu.fpscr >> 28; return;
	}
	switch (op >> 1 & 1023) {
	case 0: case 32: cpu.cr[D >> 2] = compare(fget(A), b); break;
	case 12: fsets(D, (float)b); break;
	case 14: case 15: { u32 v = to_int(b, (op >> 1 & 1) == 0 && !(cpu.fpscr & 3)); fset(D, bits_d(0xFFF8000000000000ull | v)); break; }
	case 40: case 72: case 136: case 264: {
		int k = op >> 1 & 1023, s = cpu.single >> B & 1; u32 p = cpu.pair;
		if (s) { float v = cpu.f[B].s; fsets(D, k == 40 ? -v : k == 72 ? v : k == 136 ? -fabsf(v) : fabsf(v)); cpu.pair = p; }
		else { u64 v = d_bits(b); fset(D, bits_d(k == 40 ? v ^ 1ull << 63 : k == 72 ? v : k == 136 ? v | 1ull << 63 : v & ~(1ull << 63))); }
		break;
	}
	case 38: cpu.fpscr |= 0x80000000u >> D; break;
	case 70: cpu.fpscr &= ~(0x80000000u >> D); break;
	case 64: cpu.cr[D >> 2] = cpu.fpscr >> (28 - (A & 28)) & 15; break;
	case 134: { int s = 28 - (D & 28); cpu.fpscr = (cpu.fpscr & ~(15u << s)) | (op >> 12 & 15) << s; break; }
	case 583: fset(D, bits_d(0xFFF8000000000000ull | cpu.fpscr)); break;
	case 711: { u32 m = 0; for (int i = 0; i < 8; i++) if (op >> (17 + i) & 1) m |= 15u << (i * 4); cpu.fpscr = (cpu.fpscr & ~m) | ((u32)d_bits(b) & m); break; }
	}
	if (RC) cpu.cr[1] = cpu.fpscr >> 28;
}
static void op4(u32 op) {                           /* pairs */
	int x = op >> 1 & 31; float a0 = (float)fget(A), a1 = fget1(A), b0 = (float)fget(B), b1 = fget1(B), c0 = (float)fget(C), c1 = fget1(C);
	double A0 = fget(A), B0 = fget(B), C0 = fget(C);
	switch (x) {
	case 6: case 7: { int i = op >> 7 & 7, w = op >> 10 & 1; u32 at = RA0 + R[B]; if (x == 6) psq_load(D, at, w, i); else psq_store(D, at, w, i); if (op >> 6 & 1) R[A] = at; return; }
	case 10: pset(D, (float)(A0 + b1), c1); return;
	case 11: pset(D, c0, (float)(A0 + b1)); return;
	case 12: pset(D, (float)(A0 * C0), a1 * c0); return;
	case 13: pset(D, (float)(A0 * c1), a1 * c1); return;
	case 14: pset(D, (float)(A0 * C0 + B0), (float)((double)a1 * c0 + b1)); return;
	case 15: pset(D, (float)(A0 * c1 + B0), (float)((double)a1 * c1 + b1)); return;
	case 18: pset(D, (float)(A0 / B0), a1 / b1); return;
	case 20: pset(D, (float)(A0 - B0), a1 - b1); return;
	case 21: pset(D, (float)(A0 + B0), a1 + b1); return;
	case 23: pset(D, a0 >= 0 ? c0 : b0, a1 >= 0 ? c1 : b1); return;
	case 24: pset(D, 1 / b0, 1 / b1); return;
	case 25: pset(D, (float)(A0 * C0), a1 * c1); return;
	case 26: pset(D, 1 / sqrtf(b0), 1 / sqrtf(b1)); return;
	case 28: pset(D, (float)(A0 * C0 - B0), (float)((double)a1 * c1 - b1)); return;
	case 29: pset(D, (float)(A0 * C0 + B0), (float)((double)a1 * c1 + b1)); return;
	case 30: pset(D, -(float)(A0 * C0 - B0), -(float)((double)a1 * c1 - b1)); return;
	case 31: pset(D, -(float)(A0 * C0 + B0), -(float)((double)a1 * c1 + b1)); return;
	}
	switch (op >> 1 & 1023) {
	case 0: case 32: cpu.cr[D >> 2] = compare(a0, b0); return;
	case 64: case 96: cpu.cr[D >> 2] = compare(a1, b1); return;
	case 40: pset(D, -b0, -b1); return;
	case 72: pset(D, b0, b1); return;
	case 136: pset(D, -fabsf(b0), -fabsf(b1)); return;
	case 264: pset(D, fabsf(b0), fabsf(b1)); return;
	case 528: pset(D, a0, b0); return;
	case 560: pset(D, a0, b1); return;
	case 592: pset(D, a1, b0); return;
	case 624: pset(D, a1, b1); return;
	case 1014: mem_fill(PHYS(RA0 + R[B]) & ~31u, 32); return;
	}
}
static void op19(u32 op) {
	int x = op >> 1 & 1023;
	if (x == 16 || x == 528) {
		int o = D, i = A, ok = 1; u32 to = x == 16 ? cpu.lr : cpu.ctr;
		if (!(o & 4)) { cpu.ctr--; ok = (cpu.ctr != 0) ^ (o >> 1 & 1); }
		if (!(o & 16)) ok &= ((cpu.cr[i >> 2] >> (3 - (i & 3)) & 1) == (o >> 3 & 1));
		if (RC) cpu.lr = cpu.pc + 4;
		if (ok) cpu.npc = to & ~3u;
		return;
	}
	if (x == 50) { cpu.msr = (cpu.msr & ~0x87C0FFFFu) | (cpu.srr1 & 0x87C0FFFF); cpu.msr &= ~0x40000u; cpu.npc = cpu.srr0 & ~3u; cpu_soon(); return; }
	if (x == 0) { cpu.cr[D >> 2] = cpu.cr[A >> 2]; return; }
	if (x == 150) return;
	int a = cpu.cr[A >> 2] >> (3 - (A & 3)) & 1, b = cpu.cr[B >> 2] >> (3 - (B & 3)) & 1, v;
	switch (x) { case 33: v = !(a | b); break; case 129: v = a & !b; break; case 193: v = a ^ b; break; case 225: v = !(a & b); break; case 257: v = a & b; break; case 289: v = a == b; break; case 417: v = a | !b; break; case 449: v = a | b; break; default: return; }
	int s = 3 - (D & 3); cpu.cr[D >> 2] = (cpu.cr[D >> 2] & ~(1 << s)) | v << s;
}
static int trap(int to, s32 a, s32 b) { return (to & 16 && a < b) || (to & 8 && a > b) || (to & 4 && a == b) || (to & 2 && (u32)a < (u32)b) || (to & 1 && (u32)a > (u32)b); }
static void op31(u32 op) {
	int x = op >> 1 & 1023; u32 a = R[A], b = R[B], v;
	switch (x & 511) {                              /* bit 9 says that overflow counts */
	case 266: R[D] = v = add(a, b, 0, op, 0); goto rc;
	case 10: R[D] = v = add(a, b, 0, op, 1); goto rc;
	case 138: R[D] = v = add(a, b, cpu.ca, op, 1); goto rc;
	case 234: R[D] = v = add(a, ~0u, cpu.ca, op, 1); goto rc;
	case 202: R[D] = v = add(a, 0, cpu.ca, op, 1); goto rc;
	case 40: R[D] = v = add(~a, b, 1, op, 0); goto rc;
	case 8: R[D] = v = add(~a, b, 1, op, 1); goto rc;
	case 136: R[D] = v = add(~a, b, cpu.ca, op, 1); goto rc;
	case 232: R[D] = v = add(~a, ~0u, cpu.ca, op, 1); goto rc;
	case 200: R[D] = v = add(~a, 0, cpu.ca, op, 1); goto rc;
	case 104: R[D] = v = 0 - a; if (op & 0x400) overflow(a == 0x80000000); goto rc;
	case 235: { s64 p = (s64)(s32)a * (s32)b; R[D] = v = (u32)p; if (op & 0x400) overflow(p != (s32)p); goto rc; }
	case 75: if (x & 512) break; R[D] = v = (u32)((s64)(s32)a * (s32)b >> 32); goto rc;
	case 11: if (x & 512) break; R[D] = v = (u32)((u64)a * b >> 32); goto rc;
	case 491: if (!b || (a == 0x80000000 && b == ~0u)) { v = (s32)a < 0 ? ~0u : 0; if (op & 0x400) overflow(1); } else { v = (u32)((s32)a / (s32)b); if (op & 0x400) overflow(0); } R[D] = v; goto rc;
	case 459: if (!b) { v = 0; if (op & 0x400) overflow(1); } else { v = a / b; if (op & 0x400) overflow(0); } R[D] = v; goto rc;
	}
	u32 s = R[D], at = RA0 + b;
	switch (x) {
	case 0: cpu.cr[D >> 2] = ((s32)a < (s32)b ? LT : a == b ? EQ : GT) | cpu.xer >> 31; return;
	case 32: cpu.cr[D >> 2] = (a < b ? LT : a == b ? EQ : GT) | cpu.xer >> 31; return;
	case 4: if (trap(D, a, b)) { cpu_exception(0x700, cpu.pc); cpu.srr1 |= 0x20000; } return;
	case 28: R[A] = v = s & b; goto rc; case 60: R[A] = v = s & ~b; goto rc; case 444: R[A] = v = s | b; goto rc; case 412: R[A] = v = s | ~b; goto rc;
	case 316: R[A] = v = s ^ b; goto rc; case 476: R[A] = v = ~(s & b); goto rc; case 124: R[A] = v = ~(s | b); goto rc; case 284: R[A] = v = ~(s ^ b); goto rc;
	case 954: R[A] = v = (s32)(s8)s; goto rc; case 922: R[A] = v = (s32)(s16)s; goto rc;
	case 26: R[A] = v = s ? __builtin_clz(s) : 32; goto rc;
	case 24: R[A] = v = b & 32 ? 0 : s << (b & 31); goto rc;
	case 536: R[A] = v = b & 32 ? 0 : s >> (b & 31); goto rc;
	case 792: { int n = b & 63; v = n > 31 ? (u32)((s32)s >> 31) : (u32)((s32)s >> n); cpu.ca = (s32)s < 0 && (n > 31 ? s != 0 : (s & ((1u << n) - 1)) != 0); R[A] = v; goto rc; }
	case 824: { int n = B; v = (u32)((s32)s >> n); cpu.ca = (s32)s < 0 && (s & ((1u << n) - 1)) != 0; R[A] = v; goto rc; }
	case 19: R[D] = get_cr(); return;
	case 144: for (int i = 0; i < 8; i++) if (op >> (19 - i) & 1) cpu.cr[i] = s >> (28 - i * 4) & 15; return;
	case 512: cpu.cr[D >> 2] = cpu.xer >> 28 | cpu.ca << 1; cpu.xer &= 0x7F; cpu.ca = 0; return;
	case 83: R[D] = cpu.msr; return;
	case 146: cpu.msr = s & ~0x40000u; if (s & MSR_EE && cpu.wait) cpu_soon(); else if (s & 0x40000) gc_idle(); return;
	case 339: R[D] = cpu_mfspr(A | B << 5); return;
	case 467: cpu_mtspr(A | B << 5, s); return;
	case 371: R[D] = (A | B << 5) == 269 ? (u32)((by12(NOW()) + cpu.tb_off) >> 32) : tb_now(); return;
	case 595: R[D] = cpu.sr[A & 15]; return; case 210: cpu.sr[A & 15] = s; return; case 659: R[D] = cpu.sr[b >> 28]; return; case 242: cpu.sr[b >> 28] = s; return;
	case 55: R[A] = at; /* fall */ case 23: R[D] = mem_read(at, 4); return;
	case 119: R[A] = at; /* fall */ case 87: R[D] = mem_read(at, 1); return;
	case 311: R[A] = at; /* fall */ case 279: R[D] = mem_read(at, 2); return;
	case 375: R[A] = at; /* fall */ case 343: R[D] = (s32)(s16)mem_read(at, 2); return;
	case 183: R[A] = at; /* fall */ case 151: mem_write(at, s, 4); return;
	case 247: R[A] = at; /* fall */ case 215: mem_write(at, s, 1); return;
	case 439: R[A] = at; /* fall */ case 407: mem_write(at, s, 2); return;
	case 534: R[D] = __builtin_bswap32(mem_read(at, 4)); return; case 790: R[D] = __builtin_bswap16(mem_read(at, 2)); return;
	case 662: mem_write(at, __builtin_bswap32(s), 4); return; case 918: mem_write(at, __builtin_bswap16(s), 2); return;
	case 20: R[D] = mem_read(at, 4); cpu.reserve = 1; return;
	case 150: cpu.cr[0] = (cpu.reserve ? EQ : 0) | cpu.xer >> 31; if (cpu.reserve) mem_write(at, s, 4); cpu.reserve = 0; return;
	case 597: case 533: case 725: case 661: {
		int n = x & 64 ? (B ? B : 32) : (int)(cpu.xer & 127), r = D; at = x & 64 ? RA0 : at;
		for (int i = 0; i < n; i++, at++) {
			int k = 24 - (i & 3) * 8; if (x == 597 || x == 533) { if (!(i & 3)) R[r] = 0; R[r] |= mem_read(at, 1) << k; } else mem_write(at, R[r] >> k & 255, 1);
			if ((i & 3) == 3) r = (r + 1) & 31;
		}
		return;
	}
	case 567: R[A] = at; /* fall */ case 535: fsets(D, bits_f(mem_read(at, 4))); return;
	case 631: R[A] = at; /* fall */ case 599: { u64 h = mem_read(at, 4); fset(D, bits_d(h << 32 | mem_read(at + 4, 4))); return; }
	case 695: case 663: mem_write(at, f_bits((float)fget(D)), 4); if (x == 695) R[A] = at; return;
	case 759: case 727: { u64 h = d_bits(fget(D)); mem_write(at, h >> 32, 4); mem_write(at + 4, (u32)h, 4); if (x == 759) R[A] = at; return; }
	case 983: mem_write(at, (u32)d_bits(fget(D)), 4); return;
	case 1014: if ((at & 0xF0000000) == 0xE0000000) { for (int i = 0; i < 32; i += 4) mem_write((at & ~31u) + i, 0, 4); } else mem_fill(PHYS(at) & ~31u, 32); return;
	case 982: cpu_forget(PHYS(at) & ~31u, 32); return;
	case 54: case 86: case 470: gx_flushed(PHYS(at) & ~31u, 32); return;          /* written out, or thrown away */
	case 246: case 278: case 758: case 598: case 854: case 306: case 566: case 370: return;
	}
	return;
rc:	if (RC) cr0(v);
}
void cpu_step(u32 op) {
	u32 a = op >> 26; u32 at; cpu.npc = cpu.pc + 4;
	switch (a) {
	case 3: if (trap(D, R[A], IMM)) { cpu_exception(0x700, cpu.pc); cpu.srr1 |= 0x20000; } return;
	case 4: if (cpu.msr & MSR_FP) op4(op); else cpu_exception(0x800, cpu.pc); return;
	case 7: R[D] = R[A] * (u32)IMM; return;
	case 8: R[D] = add(~R[A], IMM, 1, 0, 1); return;
	case 10: { u32 x = R[A], y = (u16)op; cpu.cr[D >> 2] = (x < y ? LT : x == y ? EQ : GT) | cpu.xer >> 31; return; }
	case 11: { s32 x = R[A], y = IMM; cpu.cr[D >> 2] = (x < y ? LT : x == y ? EQ : GT) | cpu.xer >> 31; return; }
	case 12: R[D] = add(R[A], IMM, 0, 0, 1); return;
	case 13: R[D] = add(R[A], IMM, 0, 0, 1); cr0(R[D]); return;
	case 14: R[D] = RA0 + IMM; return;
	case 15: R[D] = RA0 + ((u32)IMM << 16); return;
	case 16: {
		int o = D, i = A, ok = 1;
		if (!(o & 4)) { cpu.ctr--; ok = (cpu.ctr != 0) ^ (o >> 1 & 1); }
		if (!(o & 16)) ok &= ((cpu.cr[i >> 2] >> (3 - (i & 3)) & 1) == (o >> 3 & 1));
		if (RC) cpu.lr = cpu.pc + 4;
		if (ok) cpu.npc = (op & 2 ? 0 : cpu.pc) + ((s32)(s16)(op & 0xFFFC));
		return;
	}
	case 17: cpu_exception(0xC00, cpu.pc + 4); return;
	case 18: if (RC) cpu.lr = cpu.pc + 4; cpu.npc = (op & 2 ? 0 : cpu.pc) + ((s32)((op & 0x3FFFFFC) << 6) >> 6); return;
	case 19: op19(op); return;
	case 20: { u32 m = mask(C, op >> 1 & 31); R[A] = (R[A] & ~m) | (rotl(R[D], B) & m); if (RC) cr0(R[A]); return; }
	case 21: R[A] = rotl(R[D], B) & mask(C, op >> 1 & 31); if (RC) cr0(R[A]); return;
	case 23: R[A] = rotl(R[D], R[B] & 31) & mask(C, op >> 1 & 31); if (RC) cr0(R[A]); return;
	case 24: R[A] = R[D] | (u16)op; return; case 25: R[A] = R[D] | op << 16; return;
	case 26: R[A] = R[D] ^ (u16)op; return; case 27: R[A] = R[D] ^ op << 16; return;
	case 28: R[A] = R[D] & (u16)op; cr0(R[A]); return; case 29: R[A] = R[D] & op << 16; cr0(R[A]); return;
	case 31: { int x = op >> 1 & 1023; if ((x >= 535 && x <= 759 && (x & 31) == 23 && x != 758) || x == 983) if (!(cpu.msr & MSR_FP)) { cpu_exception(0x800, cpu.pc); return; } op31(op); return; }
	}
	if (a >= 48 && !(cpu.msr & MSR_FP)) { cpu_exception(0x800, cpu.pc); return; }
	at = RA0 + IMM;
	switch (a) {
	case 33: R[A] = at; /* fall */ case 32: R[D] = mem_read(at, 4); return;
	case 35: R[A] = at; /* fall */ case 34: R[D] = mem_read(at, 1); return;
	case 41: R[A] = at; /* fall */ case 40: R[D] = mem_read(at, 2); return;
	case 43: R[A] = at; /* fall */ case 42: R[D] = (s32)(s16)mem_read(at, 2); return;
	case 36: mem_write(at, R[D], 4); return; case 37: mem_write(at, R[D], 4); R[A] = at; return;
	case 38: mem_write(at, R[D], 1); return; case 39: mem_write(at, R[D], 1); R[A] = at; return;
	case 44: mem_write(at, R[D], 2); return; case 45: mem_write(at, R[D], 2); R[A] = at; return;
	case 46: for (int i = D; i < 32; i++, at += 4) R[i] = mem_read(at, 4); return;
	case 47: for (int i = D; i < 32; i++, at += 4) mem_write(at, R[i], 4); return;
	case 49: R[A] = at; /* fall */ case 48: fsets(D, bits_f(mem_read(at, 4))); return;
	case 51: R[A] = at; /* fall */ case 50: { u64 h = mem_read(at, 4); fset(D, bits_d(h << 32 | mem_read(at + 4, 4))); return; }
	case 53: case 52: mem_write(at, f_bits((float)fget(D)), 4); if (a == 53) R[A] = at; return;
	case 55: case 54: { u64 h = d_bits(fget(D)); mem_write(at, h >> 32, 4); mem_write(at + 4, (u32)h, 4); if (a == 55) R[A] = at; return; }
	case 56: case 57: at = RA0 + ((s32)(op << 20) >> 20); psq_load(D, at, op >> 15 & 1, op >> 12 & 7); if (a == 57) R[A] = at; return;
	case 60: case 61: at = RA0 + ((s32)(op << 20) >> 20); psq_store(D, at, op >> 15 & 1, op >> 12 & 7); if (a == 61) R[A] = at; return;
	case 59: op59(op); return;
	case 63: op63(op); return;
	}
	cpu_exception(0x700, cpu.pc); cpu.srr1 |= 0x80000;
}
#ifndef JIT
void cpu_forget(u32 a, u32 n) { (void)a; (void)n; }
#ifdef TRACE
static u32 trace[64], trace_n;
static void cpu_lost(void) { static int once; if (once++) return; for (u32 i = 0; i < 64; i++) { u32 p = trace[(trace_n + i) & 63]; printf("%08x %08x\n", p, RAM32(PHYS(p))); } printf("lost at %08x, lr %08x ctr %08x\n", cpu.pc, cpu.lr, cpu.ctr); }
#else
static void cpu_lost(void) { static int once; if (!once++) gc_text("lost\n", 5); }
#endif
void cpu_run(void) {
	while (cpu.left > 0) {
		u32 p = PHYS(cpu.pc); if (p >= RAM_SIZE) { cpu_lost(); cpu.left = 0; return; }
		u32 op = RAM32(p);
		if (op == 0x48000000) { gc_idle(); continue; }
#ifdef TRACE
		trace[trace_n++ & 63] = cpu.pc;
#endif
		cpu_step(op); cpu.pc = cpu.npc; cpu.left--;
	}
}
#endif
