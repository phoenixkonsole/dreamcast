/* The processor of the PSP, instruction by instruction: what the recompiler is compared with, and what it calls for rare instructions.
 * (c) 2026 Pascal Papara. GPL v3 or later. */
#include <string.h>
#include <math.h>
#include "psp.h"

Cpu cpu __attribute__((aligned(32)));
void (*cpu_go)(void) = cpu_interpret;
static void no_forget(u32 a, u32 b) { (void)a; (void)b; }
void (*cpu_forget)(u32, u32) = no_forget;

void cpu_reset(void) { memset(&cpu, 0, sizeof cpu); cpu.vs = cpu.vt = 0xE4; cpu.vcc = 0x3F; }

static u32 bitrev(u32 v) { v = (v >> 1 & 0x55555555) | (v & 0x55555555) << 1; v = (v >> 2 & 0x33333333) | (v & 0x33333333) << 2; v = (v >> 4 & 0x0F0F0F0F) | (v & 0x0F0F0F0F) << 4; return __builtin_bswap32(v); }
static s32 to_int(float f, int how) {
	if (f != f) return 0x7FFFFFFF; 
	if (f >= 2147483648.f) return 0x7FFFFFFF; if (f < -2147483648.f) return 0x80000000;
	s32 i = (s32)f; float d = f - (float)i;
	switch (how) {
	case 0: if (d > .5f || (d == .5f && (i & 1))) i++; else if (d < -.5f || (d == -.5f && (i & 1))) i--; return i;
	case 2: return d > 0 ? i + 1 : i;
	case 3: return d < 0 ? i - 1 : i;
	}
	return i;
}
typedef union { float f; u32 u; s32 i; } Bits;
#define R cpu.r
#define F cpu.f
#define rs (op >> 21 & 31)
#define rt (op >> 16 & 31)
#define rd (op >> 11 & 31)
#define sa (op >> 6 & 31)
#define fs rd
#define ft rt
#define fd sa
#define imm ((s16)op)
static void fpu(u32 op) {
	Bits b;
	switch (rs) {
	case 0: b.f = F[fs]; if (rt) R[rt] = b.u; return;
	case 2: if (rt) R[rt] = fs == 31 ? (cpu.fcr31 & ~(1u << 23)) | (cpu.fcc & 1) << 23 : fs == 0 ? 0x3351 : 0; return;
	case 4: b.u = R[rt]; F[fs] = b.f; return;
	case 6: if (fs == 31) { cpu.fcr31 = R[rt] & 0x0181FFFF; cpu.fcc = R[rt] >> 23 & 1; } return;
	case 20: b.f = F[fs]; if ((op & 63) == 32) F[fd] = (float)b.i; return;
	}
	float a = F[fs], c = F[ft];
	switch (op & 63) {
	case 0: F[fd] = a + c; break; case 1: F[fd] = a - c; break; case 2: F[fd] = a * c; break; case 3: F[fd] = a / c; break;
	case 4: F[fd] = sqrtf(a); break; case 5: b.f = a; b.u &= 0x7FFFFFFF; F[fd] = b.f; break; case 6: F[fd] = a; break; case 7: b.f = a; b.u ^= 0x80000000; F[fd] = b.f; break;
	case 12: case 13: case 14: case 15: b.i = to_int(a, op & 3); F[fd] = b.f; break;
	case 36: b.i = to_int(a, cpu.fcr31 & 3); F[fd] = b.f; break;
	default:
		if ((op & 63) >= 48) { int un = a != a || c != c; cpu.fcc = (!un && ((op & 4 && a < c) || (op & 2 && a == c))) || (un && op & 1); }
	}
}
void cpu_op(u32 op) {
	u32 a; u64 m;
	switch (op >> 26) {
	case 0:
		switch (op & 63) {
		case 0: a = R[rt] << sa; break; case 2: a = R[rt] >> sa; if (op & 1 << 21 && sa) a |= R[rt] << (32 - sa); break; case 3: a = (s32)R[rt] >> sa; break;
		case 4: a = R[rt] << (R[rs] & 31); break; case 6: { int n = R[rs] & 31; a = R[rt] >> n; if (op & 64 && n) a |= R[rt] << (32 - n); break; } case 7: a = (s32)R[rt] >> (R[rs] & 31); break;
		case 10: if (R[rt]) return; a = R[rs]; break; case 11: if (!R[rt]) return; a = R[rs]; break;
		case 12: hle_call(op >> 6 & 0xFFFFF); return; case 13: case 15: return;
		case 16: a = cpu.hi; break; case 17: cpu.hi = R[rs]; return; case 18: a = cpu.lo; break; case 19: cpu.lo = R[rs]; return;
		case 22: a = R[rs] ? __builtin_clz(R[rs]) : 32; break; case 23: a = ~R[rs] ? __builtin_clz(~R[rs]) : 32; break;
		case 24: m = (s64)(s32)R[rs] * (s32)R[rt]; cpu.lo = m; cpu.hi = m >> 32; return; case 25: m = (u64)R[rs] * R[rt]; cpu.lo = m; cpu.hi = m >> 32; return;
		case 26: if (!R[rt]) { cpu.lo = (s32)R[rs] < 0 ? 1 : -1; cpu.hi = R[rs]; } else if (R[rs] == 0x80000000 && R[rt] == ~0u) { cpu.lo = 0x80000000; cpu.hi = -1; } else { cpu.lo = (s32)R[rs] / (s32)R[rt]; cpu.hi = R[rs] - cpu.lo * R[rt]; } return;
		case 27: if (!R[rt]) { cpu.lo = R[rs] <= 0xFFFF ? 0xFFFF : -1; cpu.hi = R[rs]; } else { cpu.lo = R[rs] / R[rt]; cpu.hi = R[rs] - cpu.lo * R[rt]; } return;
#define ACC ((u64)cpu.hi << 32 | cpu.lo)
		case 28: m = ACC + (s64)(s32)R[rs] * (s32)R[rt]; cpu.lo = m; cpu.hi = m >> 32; return; case 29: m = ACC + (u64)R[rs] * R[rt]; cpu.lo = m; cpu.hi = m >> 32; return;
		case 46: m = ACC - (s64)(s32)R[rs] * (s32)R[rt]; cpu.lo = m; cpu.hi = m >> 32; return; case 47: m = ACC - (u64)R[rs] * R[rt]; cpu.lo = m; cpu.hi = m >> 32; return;
		case 32: case 33: a = R[rs] + R[rt]; break; case 34: case 35: a = R[rs] - R[rt]; break; case 36: a = R[rs] & R[rt]; break; case 37: a = R[rs] | R[rt]; break; case 38: a = R[rs] ^ R[rt]; break; case 39: a = ~(R[rs] | R[rt]); break;
		case 42: a = (s32)R[rs] < (s32)R[rt]; break; case 43: a = R[rs] < R[rt]; break; case 44: a = (s32)R[rs] > (s32)R[rt] ? R[rs] : R[rt]; break; case 45: a = (s32)R[rs] < (s32)R[rt] ? R[rs] : R[rt]; break;
		default: say("unknown instruction %08x at %08x", op, cpu.pc); return;
		}
		if (rd) R[rd] = a; return;
	case 8: case 9: a = R[rs] + imm; break; case 10: a = (s32)R[rs] < imm; break; case 11: a = R[rs] < (u32)imm; break;
	case 12: a = R[rs] & (u16)op; break; case 13: a = R[rs] | (u16)op; break; case 14: a = R[rs] ^ (u16)op; break; case 15: a = op << 16; break;
	case 16: if (rs == 0 && rt) R[rt] = 0; return;
	case 17: fpu(op); return;
	case 18: case 24: case 25: case 27: case 50: case 52: case 53: case 54: case 55: case 58: case 60: case 61: case 62: case 63: vfpu_op(op); return;
	case 28: if ((op & 63) == 36 && rt) R[rt] = 0; return;           /* mfic */
	case 31:
		switch (op & 63) {
		case 0: a = R[rs] >> sa; if (rd < 31) a &= (2u << rd) - 1; break;
		case 4: { int n = rd - sa + 1; u32 k = n >= 32 ? ~0u : (1u << n) - 1; if (n < 1) return; a = (R[rt] & ~(k << sa)) | (R[rs] & k) << sa; break; }
		case 32:
			a = R[rt];
			switch (sa) { case 2: a = (a >> 8 & 0xFF00FF) | (a & 0xFF00FF) << 8; break; case 3: a = __builtin_bswap32(a); break; case 16: a = (s8)a; break; case 20: a = bitrev(a); break; case 24: a = (s16)a; break; default: return; }
			if (rd) R[rd] = a; return;
		default: return;
		}
		break;
	case 47: return;
	default: {
		u32 at = R[rs] + imm; int n = (at & 3) * 8; Bits b;
		switch (op >> 26) {
		case 32: a = (s8)M8(at); break; case 33: a = (s16)M16(at); break; case 35: case 48: a = M32(at); break; case 36: a = M8(at); break; case 37: a = M16(at); break;
		case 34: a = M32(at & ~3u) << (24 - n) | (R[rt] & (n == 24 ? 0 : 0xFFFFFFu >> n)); break;
		case 38: a = M32(at & ~3u) >> n | (n ? R[rt] & ~(0xFFFFFFFFu >> n) : 0); break;
		case 40: M8(at) = R[rt]; return; case 41: M16(at) = R[rt]; return; case 43: M32(at) = R[rt]; return;
		case 56: M32(at) = R[rt]; a = 1; break;
		case 42: M32(at & ~3u) = R[rt] >> (24 - n) | (n == 24 ? 0 : M32(at & ~3u) & 0xFFFFFF00u << n); return;
		case 46: M32(at & ~3u) = R[rt] << n | (n ? M32(at & ~3u) & ~(0xFFFFFFFFu << n) : 0); return;
		case 49: b.u = M32(at); F[rt] = b.f; return; case 57: b.f = F[rt]; M32(at) = b.u; return;
		default: say("unknown instruction %08x at %08x", op, cpu.pc); return;
		}
	} }
	if (rt) R[rt] = a;
}
/* 1: a jump; to: where; likely ones that do not jump leave out the next instruction */
static int jumps(u32 op, u32 pc, u32 *to, int *skip) {
	u32 near = pc + 4 + (u32)imm * 4; int yes, lik = 0; *skip = 0;
	switch (op >> 26) {
	case 0: if ((op & 63) == 8) { *to = R[rs] & 0x3FFFFFFF; return 1; } if ((op & 63) == 9) { *to = R[rs] & 0x3FFFFFFF; if (rd) R[rd] = pc + 8; return 1; } return 0;
	case 1: yes = (s32)R[rs] < 0; if (rt & 1) yes = !yes; lik = rt & 2; if (rt & 16) R[31] = pc + 8; break;
	case 2: case 3: *to = ((pc + 4) & 0xF0000000) | (op & 0x3FFFFFF) << 2; if (op >> 26 == 3) R[31] = pc + 8; return 1;
	case 4: case 20: yes = R[rs] == R[rt]; lik = op >> 30; break; case 5: case 21: yes = R[rs] != R[rt]; lik = op >> 30; break;
	case 6: case 22: yes = (s32)R[rs] <= 0; lik = op >> 30; break; case 7: case 23: yes = (s32)R[rs] > 0; lik = op >> 30; break;
	case 17: if (rs != 8) return 0; yes = (cpu.fcc & 1) == (rt & 1); lik = rt & 2; break;
	case 18: if (rs != 8) return 0; yes = (cpu.vcc >> (op >> 18 & 7) & 1) == (op >> 16 & 1); lik = op >> 17 & 1; break;
	default: return 0;
	}
	*to = yes ? near : pc + 8; if (!yes && lik) *skip = 1; return 1;
}
void cpu_interpret(void) {
	while (cpu.left > 0) {
		u32 pc = cpu.pc, op = M32(pc), to; int skip; cpu.left--;
		if (jumps(op, pc, &to, &skip)) { cpu.pc = to; if (!skip) { op = M32(pc + 4); cpu.left--; cpu_op(op); } }
		else { cpu.pc = pc + 4; cpu_op(op); }
	}
}
#undef rs
#undef rt
#undef rd
#undef sa
#undef fs
#undef ft
#undef fd

/* ---- VFPU */
#define V cpu.v
#define SIZE(op) (1 + ((op) >> 7 & 1) + ((op) >> 14 & 2))
#define VD (op & 127)
#define VS (op >> 8 & 127)
#define VT (op >> 16 & 127)
static void places(int reg, int n, u8 *p) {
	int m = (reg >> 2 & 7) * 16, col = reg & 3, row = n == 1 ? reg >> 5 & 3 : n == 3 ? reg >> 6 & 1 : reg >> 5 & 2, turn = n > 1 && reg & 32;
	for (int i = 0; i < n; i++) p[i] = turn ? m + ((row + i) & 3) * 4 + col : m + col * 4 + ((row + i) & 3);
}
static void get(float *d, int reg, int n) { u8 p[4]; places(reg, n, p); for (int i = 0; i < n; i++) d[i] = V[p[i]]; }
static void swizzle(float *d, u32 p, int n) {
	static const float k[8] = { 0, 1, 2, .5f, 3, 1 / 3.f, .25f, 1 / 6.f }; if (p == 0xE4) return;
	float o[4] = { 0 }; memcpy(o, d, n * 4);
	for (int i = 0; i < n; i++) {
		int w = p >> (i * 2) & 3, ab = p >> (8 + i) & 1; Bits b;
		if (p >> (12 + i) & 1) b.f = k[w + ab * 4]; else { b.f = o[w]; if (ab) b.u &= 0x7FFFFFFF; }
		if (p >> (16 + i) & 1) b.u ^= 0x80000000; d[i] = b.f;
	}
}
static void put(const float *s, int reg, int n) {
	u8 p[4]; places(reg, n, p); u32 d = cpu.vd;
	if (likely(!d)) { for (int i = 0; i < n; i++) V[p[i]] = s[i]; return; }
	for (int i = 0; i < n; i++) { float x = s[i]; int k = d >> (i * 2) & 3; if (k == 1) x = x < 0 ? 0 : x > 1 ? 1 : x; else if (k == 3) x = x < -1 ? -1 : x > 1 ? 1 : x; if (!(d >> (8 + i) & 1)) V[p[i]] = x; }
}
static void put_raw(const float *s, int reg, int n) { u32 d = cpu.vd; cpu.vd &= 0xF00; put(s, reg, n); cpu.vd = d; }
static void matrix(int reg, int n, u8 *p) {         /* p[column * 4 + row] */
	int m = (reg >> 2 & 7) * 16, col = reg & 3, row = n == 3 ? reg >> 6 & 1 : reg >> 5 & 2, turn = reg & 32;
	for (int j = 0; j < n; j++) for (int i = 0; i < n; i++) p[j * 4 + i] = turn ? m + ((row + i) & 3) * 4 + ((col + j) & 3) : m + ((col + j) & 3) * 4 + ((row + i) & 3);
}
static void mget(float *d, int reg, int n) { u8 p[16]; matrix(reg, n, p); for (int j = 0; j < n; j++) for (int i = 0; i < n; i++) d[j * 4 + i] = V[p[j * 4 + i]]; }
static void mput(const float *s, int reg, int n) { u8 p[16]; matrix(reg, n, p); for (int j = 0; j < n; j++) for (int i = 0; i < n; i++) V[p[j * 4 + i]] = s[j * 4 + i]; }
static const float konst[20] = { 0, 3.40282347e38f, 1.41421356f, .70710678f, 1.12837917f, .63661977f, .31830989f, .78539816f, 1.57079633f, 3.14159265f, 2.71828183f, 1.44269504f, .43429448f, .69314718f, 2.30258509f, 6.28318531f, .52359878f, .30103f, 3.32192809f, .8660254f };
static float half(u16 h) { int e = h >> 10 & 31, m = h & 1023; float f = e == 31 ? (m ? NAN : INFINITY) : e ? ldexpf(1024 + m, e - 25) : ldexpf(m, -24); return h & 0x8000 ? -f : f; }
static u16 to_half(float f) { Bits b = { f }; int s = b.u >> 16 & 0x8000, e = (b.u >> 23 & 255) - 112, m = b.u >> 13 & 1023; if ((b.u & 0x7FFFFFFF) > 0x7F800000) return s | 0x7C01; if (e >= 31) return s | 0x7C00; if (e <= 0) return e < -10 ? s : s | (m | 1024) >> (1 - e); return s | e << 10 | m; }
static u32 vrandom = 0x12345678; static u32 rnd(void) { vrandom = vrandom * 1664525 + 1013904223; return vrandom ^ vrandom >> 16; }
static float unary(int k, float x) {
	Bits b = { x };
	switch (k) {
	case 0: return x; case 1: b.u &= 0x7FFFFFFF; return b.f; case 2: b.u ^= 0x80000000; return b.f;
	case 4: return x < 0 ? 0 : x > 1 ? 1 : x; case 5: return x < -1 ? -1 : x > 1 ? 1 : x;
	case 16: return 1 / x; case 17: return 1 / sqrtf(x); case 18: return sinf(fmodf(x, 4) * 1.57079633f); case 19: return cosf(fmodf(x, 4) * 1.57079633f);
	case 20: return exp2f(x); case 21: return log2f(x); case 22: return sqrtf(fabsf(x)); case 23: return asinf(x) * .63661977f;
	case 24: return -1 / x; case 26: return -sinf(fmodf(x, 4) * 1.57079633f); case 28: return exp2f(-x);
	}
	return x;
}
static void compare(u32 op, int n, const float *s, const float *t) {
	u32 cc = 0, any = 0, all = 1;
	for (int i = 0; i < n; i++) {
		int c = 0; float a = s[i], b = t[i];
		switch (op & 15) {
		case 1: c = a == b; break; case 2: c = a < b; break; case 3: c = a <= b; break; case 4: c = 1; break; case 5: c = a != b; break; case 6: c = a >= b; break; case 7: c = a > b; break;
		case 8: c = a == 0; break; case 9: c = a != a; break; case 10: c = isinf(a) != 0; break; case 11: c = a != a || isinf(a); break; case 12: c = a != 0; break; case 13: c = a == a; break; case 14: c = !isinf(a); break; case 15: c = a == a && !isinf(a); break;
		}
		cc |= c << i; any |= c; all &= c;
	}
	u32 m = 0x30 | ((1 << n) - 1); cpu.vcc = (cpu.vcc & ~m) | cc | any << 4 | all << 5;
}
void vfpu_op(u32 op) {
	int n = SIZE(op), k; float s[16], t[16], d[16]; Bits b; u32 at; u8 p[4];
	switch (op >> 26) {
	case 18:
		k = op & 255;
		if ((op >> 21 & 31) == 3) { u32 v = 0; if (k < 128) { places(k, 1, p); b.f = V[p[0]]; v = b.u; } else switch (k - 128) { case 0: v = cpu.vs; break; case 1: v = cpu.vt; break; case 2: v = cpu.vd; break; case 3: v = cpu.vcc; break; } if (op >> 16 & 31) R[op >> 16 & 31] = v; }
		else if ((op >> 21 & 31) == 7) { b.u = R[op >> 16 & 31]; if (k < 128) { places(k, 1, p); V[p[0]] = b.f; } else switch (k - 128) { case 0: cpu.vs = b.u & 0xFFFFF; break; case 1: cpu.vt = b.u & 0xFFFFF; break; case 2: cpu.vd = b.u & 0xFFF; break; case 3: cpu.vcc = b.u & 0x3F; break; } }
		return;
	case 50: case 58: at = R[op >> 21 & 31] + (s16)(op & 0xFFFC); places((op >> 16 & 31) | (op & 3) << 5, 1, p); if (op >> 26 == 50) V[p[0]] = MF(at); else MF(at) = V[p[0]]; return;
	case 54: case 62: at = R[op >> 21 & 31] + (s16)(op & 0xFFFC); places((op >> 16 & 31) | (op & 1) << 5, 4, p); for (int i = 0; i < 4; i++) if (op >> 26 == 54) V[p[i]] = MF(at + i * 4); else MF(at + i * 4) = V[p[i]]; return;
	case 53: case 61: {
		at = R[op >> 21 & 31] + (s16)(op & 0xFFFC); places((op >> 16 & 31) | (op & 1) << 5, 4, p); int o = at >> 2 & 3, load = op >> 26 == 53;
		if (op & 2) { for (int i = 0; i < 4 - o; i++) if (load) V[p[i]] = MF(at + 4 * i); else MF(at + 4 * i) = V[p[i]]; }
		else for (int i = 0; i <= o; i++) if (load) V[p[3 - i]] = MF(at - 4 * i); else MF(at - 4 * i) = V[p[3 - i]];
		return; }
	case 55:
		switch (op >> 23 & 7) {
		case 0: case 1: cpu.vs = op & 0xFFFFF; return; case 2: case 3: cpu.vt = op & 0xFFFFF; return; case 4: case 5: cpu.vd = op & 0xFFF; return;
		case 6: d[0] = (s16)op; put(d, VT, 1); break; case 7: d[0] = half(op); put(d, VT, 1); break;
		}
		break;
	case 24: case 27:
		get(s, VS, n); swizzle(s, cpu.vs, n); get(t, VT, n); swizzle(t, cpu.vt, n); k = op >> 23 & 7;
		if (op >> 26 == 27 && !k) { compare(op, n, s, t); break; }
		for (int i = 0; i < n; i++) {
			if (op >> 26 == 24) d[i] = k == 0 ? s[i] + t[i] : k == 1 ? s[i] - t[i] : k == 7 ? s[i] / t[i] : ldexpf(s[i], (int)t[i]);
			else d[i] = k == 2 ? (s[i] < t[i] ? s[i] : t[i]) : k == 3 ? (s[i] > t[i] ? s[i] : t[i]) : k == 5 ? (s[i] > t[i]) - (s[i] < t[i]) : k == 6 ? s[i] >= t[i] : s[i] < t[i];
		}
		put(d, VD, n); break;
	case 25:
		get(s, VS, n); swizzle(s, cpu.vs, n); k = op >> 23 & 7;
		if (k == 2) { get(t, VT, 1); swizzle(t, cpu.vt, 1); for (int i = 0; i < n; i++) d[i] = s[i] * t[0]; put(d, VD, n); break; }
		get(t, VT, n); swizzle(t, cpu.vt, n);
		switch (k) {
		case 0: for (int i = 0; i < n; i++) d[i] = s[i] * t[i]; put(d, VD, n); break;
		case 4: s[n - 1] = 1; /* fall through */
		case 1: d[0] = 0; for (int i = 0; i < n; i++) d[0] += s[i] * t[i]; put(d, VD, 1); break;
		case 5: d[0] = s[1] * t[2]; d[1] = s[2] * t[0]; d[2] = s[0] * t[1]; put(d, VD, 3); break;
		case 6: d[0] = s[0] * t[1] - s[1] * t[0]; put(d, VD, 1); break;
		}
		break;
	case 52:
		k = op >> 16 & 31;
		switch (op >> 21 & 31) {
		case 0:
			if (k == 3) for (int i = 0; i < n; i++) d[i] = i == (VD & (n == 2 ? 1 : 3)); else if (k == 6 || k == 7) for (int i = 0; i < n; i++) d[i] = k - 6;
			else { get(s, VS, n); swizzle(s, cpu.vs, n); for (int i = 0; i < n; i++) d[i] = unary(k, s[i]); }
			put(d, VD, n); break;
		case 1: {
			Bits *i_ = (Bits *)s, *o_ = (Bits *)d; get(s, VS, n); if (k > 3) swizzle(s, cpu.vs, n); int m = n;
			switch (k) {
			case 0: vrandom = i_[0].u; m = 0; break; case 1: for (int i = 0; i < n; i++) o_[i].u = rnd(); break; case 2: case 3: for (int i = 0; i < n; i++) d[i] = (k - 1) + (rnd() & 0x7FFFFF) / 8388608.f * (k - 1); break;
			case 18: m = (n + 1) / 2; for (int i = 0; i < m; i++) o_[i].u = to_half(s[i * 2]) | to_half(s[i * 2 + 1]) << 16; break;
			case 19: m = n * 2; if (m > 4) m = 4; for (int i = 0; i < m; i++) d[i] = half(i_[i / 2].u >> (i & 1) * 16); break;
			case 24: m = 4; for (int i = 0; i < 4; i++) o_[i].u = (i_[0].u >> i * 8 & 255) * 0x01010101u >> 1; break; case 25: m = 4; for (int i = 0; i < 4; i++) o_[i].u = (i_[0].u >> i * 8) << 24; break;
			case 26: m = n * 2; if (m > 4) m = 4; for (int i = 0; i < m; i++) o_[i].u = (i_[i / 2].u >> (i & 1) * 16 & 0xFFFF) << 15; break; case 27: m = n * 2; if (m > 4) m = 4; for (int i = 0; i < m; i++) o_[i].u = (i_[i / 2].u >> (i & 1) * 16) << 16; break;
			case 28: m = 1; o_[0].u = 0; for (int i = 0; i < 4; i++) o_[0].u |= (i_[i].i < 0 ? 0 : i_[i].u >> 23) << i * 8; break; case 29: m = 1; o_[0].u = 0; for (int i = 0; i < 4; i++) o_[0].u |= (i_[i].u >> 24) << i * 8; break;
			case 30: m = n / 2; for (int i = 0; i < m; i++) o_[i].u = (i_[i * 2].i < 0 ? 0 : i_[i * 2].u >> 15) | (i_[i * 2 + 1].i < 0 ? 0 : i_[i * 2 + 1].u >> 15) << 16; break;
			case 31: m = n / 2; for (int i = 0; i < m; i++) o_[i].u = i_[i * 2].u >> 16 | (i_[i * 2 + 1].u & 0xFFFF0000); break;
			default: say("unknown VFPU instruction %08x", op); m = 0;
			}
			if (m) put_raw(d, VD, m); break; }
		case 2:
			if (k == 16) { b.u = (op & 127) < 16 ? 0 : 0; break; } if (k == 17) break;
			get(s, VS, n); swizzle(s, cpu.vs, n); k = op >> 16 & 31;
			switch (k) {
#define MIN(a, b) ((a) < (b) ? (a) : (b))
#define MAX(a, b) ((a) > (b) ? (a) : (b))
			case 0: d[0] = MIN(s[0], s[1]); d[1] = MAX(s[0], s[1]); d[2] = MIN(s[2], s[3]); d[3] = MAX(s[2], s[3]); break; case 1: d[0] = MIN(s[0], s[3]); d[1] = MIN(s[1], s[2]); d[2] = MAX(s[1], s[2]); d[3] = MAX(s[0], s[3]); break;
			case 8: d[0] = MAX(s[0], s[1]); d[1] = MIN(s[0], s[1]); d[2] = MAX(s[2], s[3]); d[3] = MIN(s[2], s[3]); break; case 9: d[0] = MAX(s[0], s[3]); d[1] = MAX(s[1], s[2]); d[2] = MIN(s[1], s[2]); d[3] = MIN(s[0], s[3]); break;
			case 2: d[0] = s[0] + s[1]; d[1] = s[0] - s[1]; if (n > 2) { d[2] = s[2] + s[3]; d[3] = s[2] - s[3]; } break; case 3: d[0] = s[0] + s[2]; d[1] = s[1] + s[3]; d[2] = s[0] - s[2]; d[3] = s[1] - s[3]; break;
			case 4: for (int i = 0; i < n; i++) d[i] = 1 - s[i]; break; case 5: for (int i = n - 1; i >= 0; i--) if (i * 2 + 1 < 4) { float x = s[i]; d[i * 2] = MIN(MAX(1 - x, 0), 1); d[i * 2 + 1] = MIN(MAX(x, 0), 1); } n = MIN(n * 2, 4); break;
			case 6: case 7: d[0] = 0; for (int i = 0; i < n; i++) d[0] += s[i]; if (k == 7) d[0] /= n; n = 1; break;
			case 10: for (int i = 0; i < n; i++) d[i] = (s[i] > 0) - (s[i] < 0); break;
			case 25: case 26: case 27: { Bits *i_ = (Bits *)s, *o_ = (Bits *)d; u16 c[4]; for (int i = 0; i < 4; i++) { u32 x = i_[i].u; c[i] = k == 25 ? (x >> 4 & 15) | (x >> 8 & 0xF0) | (x >> 12 & 0xF00) | (x >> 16 & 0xF000) : k == 26 ? (x >> 3 & 31) | (x >> 6 & 0x3E0) | (x >> 9 & 0x7C00) | (x >> 16 & 0x8000) : (x >> 3 & 31) | (x >> 5 & 0x7E0) | (x >> 8 & 0xF800); } o_[0].u = c[0] | c[1] << 16; o_[1].u = c[2] | c[3] << 16; put_raw(d, VD, 2); goto done; }
			default: say("unknown VFPU instruction %08x", op);
			}
			put(d, VD, n); break;
		case 3: for (int i = 0; i < n; i++) d[i] = k < 20 ? konst[k] : 0; put(d, VD, n); break;
		case 16: case 17: case 18: case 19: {
			get(s, VS, n); swizzle(s, cpu.vs, n); int how = op >> 21 & 3; Bits *o_ = (Bits *)d;
			for (int i = 0; i < n; i++) { float x = k ? ldexpf(s[i], k) : s[i]; o_[i].i = to_int(x, how); } put_raw(d, VD, n); break; }
		case 20: get(s, VS, n); swizzle(s, cpu.vs, n); for (int i = 0; i < n; i++) { b.f = s[i]; d[i] = k ? ldexpf(b.i, -k) : b.i; } put(d, VD, n); break;
		case 21: {
			get(s, VS, n); swizzle(s, cpu.vs, n); get(d, VD, n); int f = op >> 19 & 1; k = op >> 16 & 7;
			if (k < 6) { if ((cpu.vcc >> k & 1) == !f) memcpy(d, s, 16); } else if (k == 6) for (int i = 0; i < n; i++) if ((cpu.vcc >> i & 1) == !f) d[i] = s[i];
			put(d, VD, n); break; }
		default: say("unknown VFPU instruction %08x", op);
		}
		break;
	case 60:
		switch (op >> 23 & 7) {
		case 0: mget(s, VS, n); mget(t, VT, n); for (int a = 0; a < n; a++) for (int c = 0; c < n; c++) { float x = 0; for (int i = 0; i < n; i++) x += s[c * 4 + i] * t[a * 4 + i]; d[a * 4 + c] = x; } mput(d, VD, n); break;
		case 1: case 2: case 3: {
			int m = (op >> 23 & 7) + 1, h = n < m; mget(s, VS, m); get(t, VT, h ? m - 1 : m); if (h) t[m - 1] = 1;
			for (int i = 0; i < m; i++) { float x = 0; for (int j = 0; j < m; j++) x += s[i * 4 + j] * t[j]; d[i] = x; } put(d, VD, m); break; }
		case 4: mget(s, VS, n); get(t, VT, 1); for (int i = 0; i < 16; i++) d[i] = s[i] * t[0]; mput(d, VD, n); break;
		case 5:
			get(s, VS, n); get(t, VT, n);
			if (n == 3) { d[0] = s[1] * t[2] - s[2] * t[1]; d[1] = s[2] * t[0] - s[0] * t[2]; d[2] = s[0] * t[1] - s[1] * t[0]; }
			else { d[0] = s[0] * t[3] + s[1] * t[2] - s[2] * t[1] + s[3] * t[0]; d[1] = -s[0] * t[2] + s[1] * t[3] + s[2] * t[0] + s[3] * t[1]; d[2] = s[0] * t[1] - s[1] * t[0] + s[2] * t[3] + s[3] * t[2]; d[3] = -s[0] * t[0] - s[1] * t[1] - s[2] * t[2] + s[3] * t[3]; }
			put(d, VD, n); break;
		case 7:
			k = op >> 16 & 31;
			if (op & 1 << 21) {
				get(s, VS, 1); float x = fmodf(s[0], 4) * 1.57079633f, si = sinf(x), co = cosf(x); if (k & 16) si = -si; int ls = k >> 2 & 3, lc = k & 3;
				for (int i = 0; i < n; i++) d[i] = ls == lc ? si : 0; if (ls < n) d[ls] = si; if (lc < n) d[lc] = co; put(d, VD, n); break;
			}
			if (k == 0) mget(d, VS, n); else for (int i = 0; i < 16; i++) d[i] = k == 3 ? i >> 2 == (i & 3) : k == 7;
			mput(d, VD, n); break;
		default: say("unknown VFPU instruction %08x", op);
		}
		break;
	case 63: return;
	}
done:
	cpu.vs = cpu.vt = 0xE4; cpu.vd = 0;
}
