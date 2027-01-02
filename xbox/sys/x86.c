/* The Pentium III without a recompiler: takes instructions apart (for jit.c, too) and carries them out one by one. It is the reference
 * for the recompiler, and on the console it does what is rare. Against a real x86: tests/fuzz.c
 * (c) 2026 Pascal Papara. GPL v3 or later. */
#include <math.h>
#include "x.h"
u64 x86_steps; Cpu cpu __attribute__((aligned(32))); int x86_bad;
#ifdef DREAMCAST
#define COLD __attribute__((optimize("Os")))
#else
#define COLD
#endif

/* ---- taking apart */
enum { M = 1, I8 = 2, IZ = 4, I16 = 8, MOFF = 16 };
static const u8 one_[256] = {
#define ALU M, M, M, M, I8, IZ, 0, 0
	ALU, ALU, ALU, ALU, ALU, ALU, ALU, ALU,
	[0x62] = M, M, [0x68] = IZ, M | IZ, I8, M | I8, [0x70 ... 0x7F] = I8, [0x80] = M | I8, M | IZ, M | I8, M | I8, [0x84 ... 0x8F] = M, [0x9A] = IZ | I16,
	[0xA0 ... 0xA3] = MOFF, [0xA8] = I8, IZ, [0xB0 ... 0xB7] = I8, [0xB8 ... 0xBF] = IZ, [0xC0] = M | I8, M | I8, I16, 0, M, M, M | I8, M | IZ, I16 | I8, 0, I16, 0, 0, I8,
	[0xD0 ... 0xD3] = M, [0xD4] = I8, I8, [0xD8 ... 0xDF] = M, [0xE0 ... 0xE7] = I8, [0xE8] = IZ, IZ, IZ | I16, I8, [0xF6] = M, M, [0xFE] = M, M };
static const u8 two_[256] = {
	[0x00 ... 0x03] = M, [0x0D] = M, [0x10 ... 0x1F] = M, [0x20 ... 0x23] = M, [0x28 ... 0x2F] = M, [0x40 ... 0x6F] = M, [0x70 ... 0x73] = M | I8, [0x74 ... 0x76] = M, [0x78 ... 0x7F] = M,
	[0x80 ... 0x8F] = IZ, [0x90 ... 0x9F] = M, [0xA3] = M, M | I8, M, [0xAB] = M, M | I8, M, M, M, [0xB0 ... 0xB9] = M, [0xBA] = M | I8, [0xBB ... 0xC1] = M, M | I8, M, M | I8, M | I8, M | I8, M, [0xD0 ... 0xFF] = M };
void x86_decode(u32 at, Ins *i) {
	memset(i, 0, sizeof *i); i->base = i->index = 8; u8 b;
	for (;;) {
		b = G8(at++);
		if (b == 0x66) i->o16 = 1; else if (b == 0xF2 || b == 0xF3) i->rep = b; else if (b == 0x64) i->seg = 4; else if (b == 0xF0 || b == 0x2E || b == 0x3E || b == 0x26 || b == 0x36) ; else break;
	}
	u8 f; if (b == 0x0F) { i->map = 1; b = G8(at++); f = two_[b]; } else f = one_[b];
	i->op = b;
	if (f & M) {
		u8 m = G8(at++); i->m = 1; i->mod = m >> 6; i->reg = m >> 3 & 7; i->rm = m & 7;
		if (i->mod != 3) {
			if (i->rm == 4) { u8 s = G8(at++); i->scale = s >> 6; if ((s >> 3 & 7) != 4) i->index = s >> 3 & 7; i->base = s & 7; } else i->base = i->rm;
			if (i->base == 5 && !i->mod) { i->base = 8; i->disp = G32(at); at += 4; }
			else if (i->mod == 1) i->disp = (s8)G8(at++); else if (i->mod == 2) { i->disp = G32(at); at += 4; }
		}
		if (!i->map && b >= 0xF6 && b <= 0xF7 && i->reg < 2) f |= b == 0xF6 ? I8 : IZ;
	}
	if (f & MOFF) { i->disp = G32(at); at += 4; }
	if (f & IZ) { if (i->o16) { i->imm = (s16)G16(at); at += 2; } else { i->imm = G32(at); at += 4; } }
	if (f & I16) { if (!i->map && b != 0xC2 && b != 0xCA && b != 0xC8) at += 2; else { i->imm = G16(at); at += 2; } }
	if (f & I8) { if (b == 0xC8 && !i->map) i->disp = G8(at++); else i->imm = (s8)G8(at++); }
	i->next = at;
}

/* ---- flags */
static inline u32 par(u32 r) { r ^= r >> 4; return 0x9669 >> (r & 15) & 1 ? PF : 0; }       /* even: set */
static inline u32 szp(u32 r, int n) { u32 top = 1u << (n * 8 - 1); r &= top * 2 - 1; return (r & top ? SF : 0) | (r ? 0 : ZF) | par(r); }
#define ARITH (CF | PF | AF | ZF | SF | OF)
static inline void put(u32 f) { cpu.flags = (cpu.flags & ~ARITH) | f; }
void flags_sync(void) {
	u32 k = cpu.fl & 15, a = cpu.fa, b = cpu.fb, r = cpu.fr, f; int n = cpu.fl >> 4; if (!k) return;
	u32 top = 1u << (n * 8 - 1), all = top * 2 - 1; cpu.fl = 0; f = szp(r, n); a &= all; r &= all;
	switch (k) {
	case FL_ADD: b &= all; f |= (r < a ? CF : 0) | ((a ^ b ^ r) & AF) | (~(a ^ b) & (a ^ r) & top ? OF : 0); break;
	case FL_SUB: b &= all; f |= (a < b ? CF : 0) | ((a ^ b ^ r) & AF) | ((a ^ b) & (a ^ r) & top ? OF : 0); break;
	case FL_LOGIC: break;
	case FL_INC: f |= (b & 1) | ((a ^ 1 ^ r) & AF) | (r == top ? OF : 0); break;              /* b: the carry of before */
	case FL_DEC: f |= (b & 1) | ((a ^ 1 ^ r) & AF) | (a == top ? OF : 0); break;
	case FL_SHL: { u32 c = b <= (u32)n * 8 ? a >> (n * 8 - b) & 1 : 0; f |= c | ((r & top ? 1 : 0) ^ c ? OF : 0); break; }
	case FL_SHR: f |= (b <= 32 ? (u64)a >> (b - 1) & 1 : 0) | (a & top ? OF : 0); break;
	case FL_SAR: { s32 s = n == 4 ? (s32)a : n == 2 ? (s16)a : (s8)a; f |= s >> (b > 31 ? 31 : b - 1) & 1; break; }
	}
	put(f);
}
static int cond(int c) {
	u32 f = cpu.flags; int r;
	switch (c >> 1) { case 0: r = (f & OF) != 0; break; case 1: r = f & CF; break; case 2: r = (f & ZF) != 0; break; case 3: r = (f & (CF | ZF)) != 0; break;
	case 4: r = (f & SF) != 0; break; case 5: r = (f & PF) != 0; break; case 6: r = !(f & SF) != !(f & OF); break; default: r = (f & ZF) || !(f & SF) != !(f & OF); }
	return r ^ (c & 1);
}

/* a condition, mostly without making all of the flags for it */
#ifdef PROFILE
u32 x86_conds[8][16][4];
#endif
int x86_cond(int c) {
#ifdef PROFILE
	x86_conds[c >> 1][cpu.fl & 15][cpu.fl >> 4 & 3]++;
#endif
	u32 k = cpu.fl & 15, a = cpu.fa, b = cpu.fb, r = cpu.fr; int h; if (!k) return cond(c) != 0; int s = 32 - (cpu.fl >> 4) * 8, t = c >> 1;
	if (t == 5) { flags_sync(); return cond(c) != 0; }
	if (t == 2) h = !(r << s); else if (t == 4) h = (s32)(r << s) < 0;
	else if (k == FL_SUB) { a <<= s; b <<= s; h = t == 1 ? a < b : t == 3 ? a <= b : t == 6 ? (s32)a < (s32)b : t == 7 ? (s32)a <= (s32)b : (s32)((a ^ b) & (a ^ (a - b))) < 0; }
	else if (k == FL_LOGIC) { s32 v = r << s; h = t == 3 ? !v : t == 6 ? v < 0 : t == 7 ? v <= 0 : 0; }
	else if (k == FL_ADD && (t == 1 || t == 3)) h = r << s < a << s || (t == 3 && !(r << s));
	else if ((k == FL_INC || k == FL_DEC) && t != 7 && t != 6 && t) h = (b & 1) || (t == 3 && !(r << s));
	else if (k == FL_DEC && t) { s32 v = a << s; h = t == 6 ? v < 1 << s : v <= 1 << s; }
	else { flags_sync(); return cond(c) != 0; }
	return h ^ (c & 1);
}

/* ---- numbers of 1, 2 and 4 bytes */
#define R cpu.r
static inline u32 ea(const Ins *i) { return (i->base < 8 ? R[i->base] : 0) + (i->index < 8 ? R[i->index] << i->scale : 0) + i->disp + (i->seg == 4 ? cpu.fs : 0); }
static inline u32 reg(int r, int n) { return n == 4 ? R[r] : n == 2 ? R[r] & 0xFFFF : R[r & 3] >> (r & 4 ? 8 : 0) & 255; }
static inline void set(int r, u32 v, int n) { if (n == 4) R[r] = v; else if (n == 2) R[r] = (R[r] & 0xFFFF0000) | (v & 0xFFFF); else if (r & 4) R[r & 3] = (R[r & 3] & 0xFFFF00FF) | (v & 255) << 8; else R[r] = (R[r] & 0xFFFFFF00) | (v & 255); }
static inline u32 rd(u32 a, int n) { return n == 4 ? R32(a) : n == 2 ? R16(a) : R8(a); }
static inline void wr(u32 a, u32 v, int n) { if (n == 4) W32(a, v); else if (n == 2) W16(a, v); else W8(a, v); }
static inline void push(u32 v) { R[ESP] -= 4; W32(R[ESP], v); }
static inline u32 pop(void) { u32 v = R32(R[ESP]); R[ESP] += 4; return v; }
static u32 alu(int k, u32 a, u32 b, int n) {
	u32 top = 1u << (n * 8 - 1), all = top * 2 - 1, r, c, f; a &= all; b &= all;
	switch (k) {
	case 0: case 2: c = k == 2 ? cpu.flags & 1 : 0; r = (a + b + c) & all; f = ((u64)a + b + c > all ? CF : 0) | ((a ^ b ^ r) & AF) | (~(a ^ b) & (a ^ r) & top ? OF : 0); break;
	case 3: case 5: case 7: c = k == 3 ? cpu.flags & 1 : 0; r = (a - b - c) & all; f = ((u64)b + c > a ? CF : 0) | ((a ^ b ^ r) & AF) | ((a ^ b) & (a ^ r) & top ? OF : 0); break;
	case 1: r = a | b; f = 0; break; case 4: r = a & b; f = 0; break; default: r = a ^ b; f = 0;
	}
	put(f | szp(r, n)); return r;
}
static u32 shift(int k, u32 a, u32 c, int n) {
	int w = n * 8; u32 top = 1u << (w - 1), all = top * 2 - 1, r, f; c &= 31; a &= all; if (!c) return a;
	switch (k) {
	case 0: { u32 s = c % w; r = s ? (a << s | a >> (w - s)) & all : a; f = (cpu.flags & ~(CF | OF)) | (r & 1) | (((r & top) != 0) ^ (r & 1) ? OF : 0); cpu.flags = f; return r; }
	case 1: { u32 s = c % w; r = s ? (a >> s | a << (w - s)) & all : a; cpu.flags = (cpu.flags & ~(CF | OF)) | (r & top ? CF : 0) | ((r ^ r << 1) & top ? OF : 0); return r; }
	case 2: { u64 v = a | (u64)(cpu.flags & 1) << w; u32 s = c % (w + 1); u64 m = ((u64)2 << w) - 1; if (s) v = (v << s | v >> (w + 1 - s)) & m; r = v & all; u32 o = v >> w & 1; cpu.flags = (cpu.flags & ~(CF | OF)) | o | (((r & top) != 0) ^ o ? OF : 0); return r; }
	case 3: { u64 v = a | (u64)(cpu.flags & 1) << w; u32 s = c % (w + 1); u64 m = ((u64)2 << w) - 1; if (s) v = (v >> s | v << (w + 1 - s)) & m; r = v & all; cpu.flags = (cpu.flags & ~(CF | OF)) | (v >> w & 1) | ((r ^ r << 1) & top ? OF : 0); return r; }
	case 5: r = (u64)a >> c; f = (a >> (c - 1) & 1) | (a & top ? OF : 0); break;
	case 7: { s32 s = n == 4 ? (s32)a : n == 2 ? (s16)a : (s8)a; r = (s >> c) & all; f = s >> (c - 1) & 1; break; }
	default: r = (c < 32 ? (u64)a << c : 0) & all; { u32 o = (u64)a << c >> w & 1; f = o | (((r & top) != 0) ^ o ? OF : 0); } break;
	}
	put(f | szp(r, n)); return r;
}

/* ---- x87. Numbers have 64 bits here, not 80 */
#define ST(i) cpu.st[(cpu.top + (i)) & 7]
static void fclean(int i) { cpu.is_whole &= ~(1u << ((cpu.top + i) & 7)); }
static void fpush(double v) { cpu.top = (cpu.top - 1) & 7; fclean(0); cpu.tag |= 1u << cpu.top; ST(0) = v; }
static void fpop(void) { fclean(0); cpu.tag &= ~(1u << cpu.top); cpu.top = (cpu.top + 1) & 7; }
static double fround(double v) { switch (cpu.fcw >> 10 & 3) { case 0: return rint(v); case 1: return floor(v); case 2: return ceil(v); default: return trunc(v); } }
static double f80_read(u32 a) {
	u64 m = R32(a) | (u64)R32(a + 4) << 32; u32 e = R16(a + 8); int x = e & 0x7FFF; double v;
	if (x == 0x7FFF) v = m << 1 ? NAN : INFINITY; else v = m ? ldexp((double)m, x - 16383 - 63) : 0;
	return e & 0x8000 ? -v : v;
}
static void f80_write(u32 a, double v) {
	union { double d; u64 u; } q = { v }; u32 s = q.u >> 63 << 15; u64 m = q.u & 0xFFFFFFFFFFFFFull; int x = q.u >> 52 & 0x7FF;
	if (x == 0x7FF) { x = 0x7FFF; m = m << 11 | 1ull << 63; } else if (x) { x += 16383 - 1023; m = m << 11 | 1ull << 63; }
	else if (m) { int z = __builtin_clzll(m); m <<= z; x = 16383 - 1022 - (z - 11); }
	W32(a, m); W32(a + 4, m >> 32); W16(a + 8, s | x);
}
static inline double rdd(u32 a) { union { u64 u; double d; } q = { R32(a) | (u64)R32(a + 4) << 32 }; return q.d; }
static inline void wrd(u32 a, double v) { union { double d; u64 u; } q = { v }; W32(a, q.u); W32(a + 4, q.u >> 32); }
static inline float rdf(u32 a) { union { u32 u; float f; } q = { R32(a) }; return q.f; }
static inline void wrf(u32 a, float v) { union { float f; u32 u; } q = { v }; W32(a, q.u); }
static s64 fint(double v, double lim, s64 bad) { v = fround(v); return v >= -lim && v < lim ? (s64)v : bad; }
static double farith(int k, double a, double b) { switch (k) { case 0: return a + b; case 1: return a * b; case 4: return a - b; case 5: return b - a; case 6: return a / b; default: return b / a; } }
static void fcom(double a, double b) { cpu.fsw = (cpu.fsw & ~0x4500) | (a != a || b != b ? 0x4500 : a < b ? 0x100 : a == b ? 0x4000 : 0); }
static void fcomi(double a, double b) { put(a != a || b != b ? ZF | PF | CF : a < b ? CF : a == b ? ZF : 0); }
/* for the recompiler: a number of the stack as a whole one. k: which, | 128: whole[] is old, | bits << 8 */
u64 x86_fist(u32 k) { int i = k & 7; double v = cpu.st[i]; if (!(k & 128) && (k >> 8) == 64 && cpu.is_whole >> i & 1) return cpu.whole[i]; switch (k >> 8) { case 16: return (s64)(s16)fint(v, 32768.0, INT16_MIN); case 32: return (s64)(s32)fint(v, 2147483648.0, INT32_MIN); } return fint(v, 9223372036854775808.0, INT64_MIN); }
static u32 fsw(void) { return (cpu.fsw & ~0x3800) | cpu.top << 11; }
static void fenv_write(u32 a) { W32(a, cpu.fcw | 0xFFFF0000); W32(a + 4, fsw() | 0xFFFF0000); u32 t = 0; for (int i = 0; i < 8; i++) if (!(cpu.tag >> i & 1)) t |= 3u << i * 2; W32(a + 8, t | 0xFFFF0000); for (int i = 12; i < 28; i += 4) W32(a + i, 0); }
static void fenv_read(u32 a) { cpu.fcw = R16(a); cpu.fsw = R16(a + 4); cpu.top = cpu.fsw >> 11 & 7; u32 t = R16(a + 8); cpu.tag = 0; for (int i = 0; i < 8; i++) if ((t >> i * 2 & 3) != 3) cpu.tag |= 1u << i; }
static void finit(void) { cpu.fcw = 0x37F; cpu.fsw = 0; cpu.top = 0; cpu.tag = 0; cpu.is_whole = 0; }
/* Powers. The x87 has 11 bits more than a double, and programs count on them: (int)pow(3, 4) must be 81, not 80. So what is missing of y * log2(x) is kept (log_rest), and when 2 to
 * the power of its fraction is wanted, it is added again */
static double log_is, log_rest;
static inline double product(double a, double b, double *rest) { double p = a * b, t = 134217729. * a, h = t - (t - a), l = a - h, u = 134217729. * b, k = u - (u - b), m = b - k; *rest = ((h * k - p) + h * m + l * k) + l * m; return p; }
static inline double total(double a, double b, double *rest) { double s = a + b, t = s - a; *rest = (a - (s - t)) + (b - t); return s; }
static double y_log2(double y, double x) {
	log_is = log_rest = 0; if (!(x > 1e-300 && x < 1e300) || !(fabs(y) < 1e100)) return y * log2(x);
	int e; double m = frexp(x, &e); if (m < .70710678118654752) { m *= 2; e--; }
	double a = m - 1, br, b = total(m, 1, &br), s = a / b, pr, p = product(s, b, &pr), sr = ((a - p) - pr - s * br) / b, q = s * s, t = 0; for (int k = 27; k > 1; k -= 2) t = (t + 1. / k) * q;       /* s: (m - 1) / (m + 1) */
	double r, h = total(s, s * t, &r); r += sr; double lr, l = product(h, 2.8853900817779268, &lr); lr += r * 2.8853900817779268 + h * 4.0710547481862066e-17;
	double er, v = total(e, l, &er), wr, w = product(y, v, &wr); wr += y * (er + lr); log_is = total(w, wr, &log_rest); return log_is;
}
static double power_1(double a) {
	double rest = 0; if (log_is - a == rint(log_is - a) && fabs(log_is) < 1e15) rest = log_rest; if (fabs(a) > .5001) { double v = exp2(a); return v - 1 + rest * .69314718055994531 * v; }
	double ur, u = product(a, .69314718055994531, &ur); ur += a * 2.3190468138462996e-17 + rest * .69314718055994531; double t = 0; for (int k = 15; k > 2; k--) t = (t + 1) * u / k; t *= u * u * .5;
	double qr, q = product(u, u * .5, &qr), vr, v = total(u, q, &vr); return v + (vr + qr + t + ur * (1 + v));
}
/* Sine and cosine for the sizes that occur: the library asks more questions than it calculates. To the nearest quarter turn, and then a series in double */
static double turn(double x, int q) {
	if (!(x > -400000 && x < 400000)) return q ? cos(x) : sin(x); int n = (int)(x * 6.36619772367581382433e-01 + (x < 0 ? -.5 : .5)); double f = n, r = (x - f * 1.57079632673412561417e+00) - f * 6.07710050650619224932e-11, z = r * r, v;
	n += q; if (n & 1) v = 1 - z * .5 + z * z * (4.16666666666666019037e-02 + z * (-1.38888888888741095749e-03 + z * (2.48015872894767294178e-05 + z * (-2.75573143513906633035e-07 + z * (2.08757232129817482790e-09 + z * -1.13596475577881948265e-11)))));
	else v = r + r * z * (-1.66666666666666324348e-01 + z * (8.33333333332248946124e-03 + z * (-1.98412698298579493134e-04 + z * (2.75573137070700676789e-06 + z * (-2.50507602534068634195e-08 + z * 1.58969099521155010221e-10)))));
	return n & 2 ? -v : v;
}
static COLD int x87(const Ins *i) {
	int g = i->op & 7, k = i->reg;
	if (i->mod != 3) {
		u32 a = ea(i); double v;
		if (!(g & 1)) {                 /* D8 DA DC DE: calculate with a number from memory */
			v = g == 0 ? rdf(a) : g == 2 ? (s32)R32(a) : g == 4 ? rdd(a) : (s16)R16(a);
			if (k == 2 || k == 3) { fcom(ST(0), v); if (k == 3) fpop(); } else { ST(0) = farith(k, ST(0), v); fclean(0); }
			return 1;
		}
		switch (g << 3 | k) {
		case 010: fpush(rdf(a)); return 1; case 012: wrf(a, ST(0)); return 1; case 013: wrf(a, ST(0)); fpop(); return 1;
		case 014: fenv_read(a); return 1; case 015: cpu.fcw = R16(a); return 1; case 016: fenv_write(a); return 1; case 017: W16(a, cpu.fcw); return 1;
		case 030: fpush((s32)R32(a)); return 1; case 032: case 033: W32(a, fint(ST(0), 2147483648.0, INT32_MIN)); if (k == 3) fpop(); return 1;
		case 031: case 051: case 071: return 0;
		case 035: fpush(f80_read(a)); return 1; case 037: f80_write(a, ST(0)); fpop(); return 1;
		case 050: fpush(rdd(a)); return 1; case 052: wrd(a, ST(0)); return 1; case 053: wrd(a, ST(0)); fpop(); return 1;
		case 054: fenv_read(a); for (int n = 0; n < 8; n++) ST(n) = f80_read(a + 28 + n * 10); return 1;
		case 056: fenv_write(a); for (int n = 0; n < 8; n++) f80_write(a + 28 + n * 10, ST(n)); finit(); return 1;
		case 057: W16(a, fsw()); return 1;
		case 070: fpush((s16)R16(a)); return 1; case 072: case 073: W16(a, fint(ST(0), 32768.0, INT16_MIN)); if (k == 3) fpop(); return 1;
		case 075: { s64 n = R32(a) | (u64)R32(a + 4) << 32; fpush(n); cpu.whole[cpu.top] = n; cpu.is_whole |= 1u << cpu.top; return 1; }
		case 077: { s64 n = cpu.is_whole >> cpu.top & 1 ? cpu.whole[cpu.top] : fint(ST(0), 9223372036854775808.0, INT64_MIN); W32(a, n); W32(a + 4, n >> 32); fpop(); return 1; }
		}
		return 0;
	}
	int r = i->rm; double t;
	switch (g << 3 | k) {
	case 000: case 001: case 004: case 005: case 006: case 007: ST(0) = farith(k, ST(0), ST(r)); fclean(0); return 1;
	case 002: fcom(ST(0), ST(r)); return 1; case 003: fcom(ST(0), ST(r)); fpop(); return 1;
	case 010: { int w = cpu.is_whole >> ((cpu.top + r) & 7) & 1; s64 n = cpu.whole[(cpu.top + r) & 7]; fpush(ST(r)); if (w) { cpu.whole[cpu.top] = n; cpu.is_whole |= 1u << cpu.top; } return 1; }
	case 011: { u32 a = cpu.top, b = (cpu.top + r) & 7, w = cpu.is_whole; s64 n = cpu.whole[a]; t = ST(0); ST(0) = ST(r); ST(r) = t; cpu.whole[a] = cpu.whole[b]; cpu.whole[b] = n; if (a != b) cpu.is_whole = (w & ~(1u << a | 1u << b)) | (w >> b & 1) << a | (w >> a & 1) << b; return 1; }
	case 012: return 1;
	case 014: switch (r) { case 0: ST(0) = -ST(0); fclean(0); return 1; case 1: ST(0) = fabs(ST(0)); fclean(0); return 1; case 4: fcom(ST(0), 0); return 1;
		case 5: t = ST(0); cpu.fsw = (cpu.fsw & ~0x4700) | (signbit(t) ? 0x200 : 0) | (!(cpu.tag >> cpu.top & 1) ? 0x4100 : t != t ? 0x100 : isinf(t) ? 0x500 : t == 0 ? 0x4000 : 0x400); return 1; } return 0;
	case 015: { static const double c[7] = { 1, 3.32192809488736234787, 1.44269504088896340736, 3.14159265358979323846, 0.30102999566398119521, 0.69314718055994530942, 0 }; if (r == 7) return 0; fpush(c[r]); return 1; }
	case 016: switch (r) {
		case 0: ST(0) = power_1(ST(0)); fclean(0); return 1; case 1: ST(1) = y_log2(ST(1), ST(0)); fclean(1); fpop(); return 1; case 2: ST(0) = tan(ST(0)); fclean(0); fpush(1); cpu.fsw &= ~0x400; return 1;
		case 3: ST(1) = atan2(ST(1), ST(0)); fclean(1); fpop(); return 1; case 4: { int e; t = ST(0); if (t == 0) { ST(0) = -INFINITY; fpush(0); return 1; } t = frexp(t, &e); ST(0) = e - 1; fclean(0); fpush(t * 2); return 1; }
		case 5: case 0x10: { double q = ST(0) / ST(1); s64 n = (s64)rint(q); ST(0) = remainder(ST(0), ST(1)); fclean(0); cpu.fsw = (cpu.fsw & ~0x4700) | (n & 1 ? 0x200 : 0) | (n & 2 ? 0x4000 : 0) | (n & 4 ? 0x100 : 0); return 1; }
		case 6: cpu.top = (cpu.top - 1) & 7; return 1; case 7: cpu.top = (cpu.top + 1) & 7; return 1; } return 0;
	case 017: switch (r) {
		case 0: { s64 n = (s64)(ST(0) / ST(1)); ST(0) = fmod(ST(0), ST(1)); fclean(0); cpu.fsw = (cpu.fsw & ~0x4700) | (n & 1 ? 0x200 : 0) | (n & 2 ? 0x4000 : 0) | (n & 4 ? 0x100 : 0); return 1; }
		case 1: ST(1) = ST(1) * log2(ST(0) + 1); fclean(1); fpop(); return 1; case 2: ST(0) = sqrt(ST(0)); fclean(0); return 1; case 3: t = ST(0); ST(0) = turn(t, 0); fclean(0); fpush(turn(t, 1)); cpu.fsw &= ~0x400; return 1;
		case 4: ST(0) = fround(ST(0)); fclean(0); return 1; case 5: t = trunc(ST(1)); ST(0) = ldexp(ST(0), t > 9999 ? 9999 : t < -9999 ? -9999 : (int)t); fclean(0); return 1; case 6: ST(0) = turn(ST(0), 0); fclean(0); cpu.fsw &= ~0x400; return 1; case 7: ST(0) = turn(ST(0), 1); fclean(0); cpu.fsw &= ~0x400; return 1; } return 0;
	case 020: case 021: case 022: case 023: case 030: case 031: case 032: case 033: {
		int c = k == 0 ? cpu.flags & CF : k == 1 ? cpu.flags & ZF : k == 2 ? cpu.flags & (CF | ZF) : cpu.flags & PF; if (g == 3) c = !c; if (c) { ST(0) = ST(r); u32 a = cpu.top, b = (cpu.top + r) & 7; cpu.whole[a] = cpu.whole[b]; cpu.is_whole = (cpu.is_whole & ~(1u << a)) | (cpu.is_whole >> b & 1) << a; } return 1; }
	case 025: if (r == 1) { fcom(ST(0), ST(1)); fpop(); fpop(); return 1; } return 0;
	case 034: if (r == 2) { cpu.fsw &= ~0x80FF; return 1; } if (r == 3) { finit(); return 1; } return r < 5;
	case 035: case 036: fcomi(ST(0), ST(r)); return 1;
	case 040: case 041: case 044: case 045: case 046: case 047: case 060: case 061: case 064: case 065: case 066: case 067: ST(r) = farith(k > 3 ? k ^ 1 : k, ST(r), ST(0)); fclean(r); if (g == 6) fpop(); return 1;
	case 042: fcom(ST(0), ST(r)); return 1; case 043: fcom(ST(0), ST(r)); fpop(); return 1;
	case 050: cpu.tag &= ~(1u << ((cpu.top + r) & 7)); return 1;
	case 052: case 053: { u32 a = cpu.top, b = (cpu.top + r) & 7; ST(r) = ST(0); cpu.tag |= 1u << b; cpu.whole[b] = cpu.whole[a]; cpu.is_whole = (cpu.is_whole & ~(1u << b)) | (cpu.is_whole >> a & 1) << b; if (k == 3) fpop(); return 1; }
	case 054: fcom(ST(0), ST(r)); return 1; case 055: fcom(ST(0), ST(r)); fpop(); return 1;
	case 063: if (r == 1) { fcom(ST(0), ST(1)); fpop(); fpop(); return 1; } return 0;
	case 074: if (r == 0) { set(EAX, fsw(), 2); return 1; } return 0;
	case 075: case 076: fcomi(ST(0), ST(r)); fpop(); return 1;
	}
	return 0;
}

/* ---- MMX and SSE */
typedef union { u64 q; u32 d[2]; s32 sd[2]; u16 w[4]; s16 sw[4]; u8 b[8]; s8 sb[8]; float f[2]; } Mm;
static inline u64 rdq(u32 a) { return R32(a) | (u64)R32(a + 4) << 32; }
static inline void wrq(u32 a, u64 v) { W32(a, v); W32(a + 4, v >> 32); }
static inline int sat(int v, int lo, int hi) { return v < lo ? lo : v > hi ? hi : v; }
static int mmx(const Ins *i) {
	Mm a = { cpu.mm[i->reg] }, b = { i->mod == 3 ? cpu.mm[i->rm] : i->op == 0x6E || i->op == 0x7E || i->op == 0x7F || i->op == 0xE7 || i->op == 0xC4 ? 0 : rdq(ea(i)) }, o = a; int n;
#define EACH(k) for (n = 0; n < k; n++)
	switch (i->op) {
	case 0x6E: o.q = i->mod == 3 ? R[i->rm] : R32(ea(i)); break;
	case 0x7E: if (i->mod == 3) R[i->rm] = a.d[0]; else W32(ea(i), a.d[0]); return 1;
	case 0x6F: o = b; break;
	case 0x7F: if (i->mod == 3) cpu.mm[i->rm] = a.q; else wrq(ea(i), a.q); return 1;
	case 0xE7: if (i->mod == 3) return 0; wrq(ea(i), a.q); return 1;
	case 0x77: return 1;
	case 0x60: EACH(4) { o.b[n * 2] = a.b[n]; o.b[n * 2 + 1] = b.b[n]; } break;
	case 0x61: EACH(2) { o.w[n * 2] = a.w[n]; o.w[n * 2 + 1] = b.w[n]; } break;
	case 0x62: o.d[1] = b.d[0]; break;
	case 0x68: EACH(4) { o.b[n * 2] = a.b[n + 4]; o.b[n * 2 + 1] = b.b[n + 4]; } break;
	case 0x69: EACH(2) { o.w[n * 2] = a.w[n + 2]; o.w[n * 2 + 1] = b.w[n + 2]; } break;
	case 0x6A: o.d[0] = a.d[1]; o.d[1] = b.d[1]; break;
	case 0x63: EACH(4) { o.sb[n] = sat(a.sw[n], -128, 127); o.sb[n + 4] = sat(b.sw[n], -128, 127); } break;
	case 0x67: EACH(4) { o.b[n] = sat(a.sw[n], 0, 255); o.b[n + 4] = sat(b.sw[n], 0, 255); } break;
	case 0x6B: EACH(2) { o.sw[n] = sat(a.sd[n], -32768, 32767); o.sw[n + 2] = sat(b.sd[n], -32768, 32767); } break;
	case 0x64: EACH(8) o.b[n] = a.sb[n] > b.sb[n] ? 255 : 0; break; case 0x65: EACH(4) o.w[n] = a.sw[n] > b.sw[n] ? 65535 : 0; break; case 0x66: EACH(2) o.d[n] = a.sd[n] > b.sd[n] ? ~0u : 0; break;
	case 0x74: EACH(8) o.b[n] = a.b[n] == b.b[n] ? 255 : 0; break; case 0x75: EACH(4) o.w[n] = a.w[n] == b.w[n] ? 65535 : 0; break; case 0x76: EACH(2) o.d[n] = a.d[n] == b.d[n] ? ~0u : 0; break;
	case 0x70: EACH(4) o.w[n] = b.w[i->imm >> n * 2 & 3]; break;
	case 0x71: case 0x72: case 0x73: {
		u32 c = i->imm & 255; Mm v = { cpu.mm[i->rm] }; if (i->mod != 3) return 0;
		if (i->op == 0x71) EACH(4) v.w[n] = i->reg == 2 ? (c > 15 ? 0 : v.w[n] >> c) : i->reg == 4 ? v.sw[n] >> (c > 15 ? 15 : c) : c > 15 ? 0 : v.w[n] << c;
		else if (i->op == 0x72) EACH(2) v.d[n] = i->reg == 2 ? (c > 31 ? 0 : v.d[n] >> c) : i->reg == 4 ? v.sd[n] >> (c > 31 ? 31 : c) : c > 31 ? 0 : v.d[n] << c;
		else v.q = c > 63 ? 0 : i->reg == 2 ? v.q >> c : v.q << c;
		cpu.mm[i->rm] = v.q; return 1; }
	case 0xD1: EACH(4) o.w[n] = b.q > 15 ? 0 : a.w[n] >> b.q; break; case 0xD2: EACH(2) o.d[n] = b.q > 31 ? 0 : a.d[n] >> b.q; break; case 0xD3: o.q = b.q > 63 ? 0 : a.q >> b.q; break;
	case 0xE1: EACH(4) o.sw[n] = a.sw[n] >> (b.q > 15 ? 15 : b.q); break; case 0xE2: EACH(2) o.sd[n] = a.sd[n] >> (b.q > 31 ? 31 : b.q); break;
	case 0xF1: EACH(4) o.w[n] = b.q > 15 ? 0 : a.w[n] << b.q; break; case 0xF2: EACH(2) o.d[n] = b.q > 31 ? 0 : a.d[n] << b.q; break; case 0xF3: o.q = b.q > 63 ? 0 : a.q << b.q; break;
	case 0xD5: EACH(4) o.w[n] = a.sw[n] * b.sw[n]; break; case 0xE5: EACH(4) o.w[n] = a.sw[n] * b.sw[n] >> 16; break; case 0xE4: EACH(4) o.w[n] = (u32)a.w[n] * b.w[n] >> 16; break;
	case 0xF5: EACH(2) o.d[n] = (u32)(a.sw[n * 2] * b.sw[n * 2]) + (u32)(a.sw[n * 2 + 1] * b.sw[n * 2 + 1]); break;
	case 0xD8: EACH(8) o.b[n] = sat(a.b[n] - b.b[n], 0, 255); break; case 0xD9: EACH(4) o.w[n] = sat(a.w[n] - b.w[n], 0, 65535); break;
	case 0xDC: EACH(8) o.b[n] = sat(a.b[n] + b.b[n], 0, 255); break; case 0xDD: EACH(4) o.w[n] = sat(a.w[n] + b.w[n], 0, 65535); break;
	case 0xE8: EACH(8) o.b[n] = sat(a.sb[n] - b.sb[n], -128, 127); break; case 0xE9: EACH(4) o.w[n] = sat(a.sw[n] - b.sw[n], -32768, 32767); break;
	case 0xEC: EACH(8) o.b[n] = sat(a.sb[n] + b.sb[n], -128, 127); break; case 0xED: EACH(4) o.w[n] = sat(a.sw[n] + b.sw[n], -32768, 32767); break;
	case 0xDA: EACH(8) o.b[n] = a.b[n] < b.b[n] ? a.b[n] : b.b[n]; break; case 0xDE: EACH(8) o.b[n] = a.b[n] > b.b[n] ? a.b[n] : b.b[n]; break;
	case 0xEA: EACH(4) o.sw[n] = a.sw[n] < b.sw[n] ? a.sw[n] : b.sw[n]; break; case 0xEE: EACH(4) o.sw[n] = a.sw[n] > b.sw[n] ? a.sw[n] : b.sw[n]; break;
	case 0xDB: o.q = a.q & b.q; break; case 0xDF: o.q = ~a.q & b.q; break; case 0xEB: o.q = a.q | b.q; break; case 0xEF: o.q = a.q ^ b.q; break;
	case 0xE0: EACH(8) o.b[n] = (a.b[n] + b.b[n] + 1) >> 1; break; case 0xE3: EACH(4) o.w[n] = (a.w[n] + b.w[n] + 1) >> 1; break;
	case 0xF6: { u32 s = 0; EACH(8) s += a.b[n] > b.b[n] ? a.b[n] - b.b[n] : b.b[n] - a.b[n]; o.q = s; break; }
	case 0xF8: EACH(8) o.b[n] = a.b[n] - b.b[n]; break; case 0xF9: EACH(4) o.w[n] = a.w[n] - b.w[n]; break; case 0xFA: EACH(2) o.d[n] = a.d[n] - b.d[n]; break;
	case 0xFC: EACH(8) o.b[n] = a.b[n] + b.b[n]; break; case 0xFD: EACH(4) o.w[n] = a.w[n] + b.w[n]; break; case 0xFE: EACH(2) o.d[n] = a.d[n] + b.d[n]; break;
	case 0xC4: o.w[i->imm & 3] = i->mod == 3 ? R[i->rm] : R16(ea(i)); break;
	case 0xC5: if (i->mod != 3) return 0; R[i->reg] = b.w[i->imm & 3]; return 1;
	case 0xD7: if (i->mod != 3) return 0; { u32 v = 0; EACH(8) v |= (b.b[n] >> 7) << n; R[i->reg] = v; } return 1;
	case 0xF7: if (i->mod != 3) return 0; EACH(8) if (b.b[n] & 128) W8(R[EDI] + n, a.b[n]); return 1;
	default: return 0;
	}
	cpu.mm[i->reg] = o.q; return 1;
}
static inline void rdx(u32 a, Xmm *v) { for (int n = 0; n < 4; n++) v->u[n] = R32(a + n * 4); }
static inline float sround(float v) { switch (cpu.mxcsr >> 13 & 3) { case 0: return rintf(v); case 1: return floorf(v); case 2: return ceilf(v); default: return truncf(v); } }
static s32 sint(float v, int cut) { v = cut ? truncf(v) : sround(v); return v >= -2147483648.f && v < 2147483648.f ? (s32)v : INT32_MIN; }
static float sarith(int op, float a, float b) {
	switch (op) { case 0x58: return a + b; case 0x59: return a * b; case 0x5C: return a - b; case 0x5D: return a < b ? a : b; case 0x5E: return a / b; case 0x5F: return a > b ? a : b;
	case 0x51: return sqrtf(b); case 0x52: return 1 / sqrtf(b); default: return 1 / b; }
}
static int scmp(int k, float a, float b) { int r; switch (k & 3) { case 0: r = a == b; break; case 1: r = a < b; break; case 2: r = a <= b; break; default: r = a != a || b != b; } return k & 4 ? !r : r; }
static int sse(const Ins *i) {
	Xmm *x = &cpu.x[i->reg], b; int op = i->op, one = i->rep == 0xF3, n; u32 a = i->mod == 3 ? 0 : ea(i);
	switch (op) {
	case 0x10: if (one) { if (i->mod == 3) x->u[0] = cpu.x[i->rm].u[0]; else { x->u[0] = R32(a); x->u[1] = x->u[2] = x->u[3] = 0; } return 1; }   /* fall through */
	case 0x28: if (i->mod == 3) *x = cpu.x[i->rm]; else rdx(a, x); return 1;
	case 0x11: if (one) { if (i->mod == 3) cpu.x[i->rm].u[0] = x->u[0]; else W32(a, x->u[0]); return 1; }   /* fall through */
	case 0x29: case 0x2B: if (i->mod == 3) cpu.x[i->rm] = *x; else for (n = 0; n < 4; n++) W32(a + n * 4, x->u[n]); return 1;
	case 0x12: if (i->mod == 3) x->q[0] = cpu.x[i->rm].q[1]; else x->q[0] = rdq(a); return 1;
	case 0x16: if (i->mod == 3) x->q[1] = cpu.x[i->rm].q[0]; else x->q[1] = rdq(a); return 1;
	case 0x13: wrq(a, x->q[0]); return i->mod != 3; case 0x17: wrq(a, x->q[1]); return i->mod != 3;
	case 0x2A: if (one) x->f[0] = (s32)(i->mod == 3 ? R[i->rm] : R32(a)); else { u64 q = i->mod == 3 ? cpu.mm[i->rm] : rdq(a); x->f[0] = (s32)q; x->f[1] = (s32)(q >> 32); } return 1;
	case 0x2C: case 0x2D: if (i->mod == 3) b = cpu.x[i->rm]; else { b.u[0] = R32(a); b.u[1] = one ? 0 : R32(a + 4); } if (one) R[i->reg] = sint(b.f[0], op == 0x2C); else cpu.mm[i->reg] = (u32)sint(b.f[0], op == 0x2C) | (u64)(u32)sint(b.f[1], op == 0x2C) << 32; return 1;
	case 0x50: { u32 v = 0; for (n = 0; n < 4; n++) v |= (cpu.x[i->rm].u[n] >> 31) << n; R[i->reg] = v; return i->mod == 3; }
	}
	if (one || op == 0x2E || op == 0x2F) { if (i->mod == 3) b = cpu.x[i->rm]; else b.u[0] = R32(a); } else if (i->mod == 3) b = cpu.x[i->rm]; else rdx(a, &b);
	switch (op) {
	case 0x2E: case 0x2F: fcomi(x->f[0], b.f[0]); return 1;
	case 0x14: { Xmm o = { .u = { x->u[0], b.u[0], x->u[1], b.u[1] } }; *x = o; return 1; } case 0x15: { Xmm o = { .u = { x->u[2], b.u[2], x->u[3], b.u[3] } }; *x = o; return 1; }
	case 0x51: case 0x52: case 0x53: case 0x58: case 0x59: case 0x5C: case 0x5D: case 0x5E: case 0x5F: for (n = 0; n < (one ? 1 : 4); n++) x->f[n] = sarith(op, x->f[n], b.f[n]); return 1;
	case 0x54: for (n = 0; n < 4; n++) x->u[n] &= b.u[n]; return 1; case 0x55: for (n = 0; n < 4; n++) x->u[n] = ~x->u[n] & b.u[n]; return 1;
	case 0x56: for (n = 0; n < 4; n++) x->u[n] |= b.u[n]; return 1; case 0x57: for (n = 0; n < 4; n++) x->u[n] ^= b.u[n]; return 1;
	case 0xC2: for (n = 0; n < (one ? 1 : 4); n++) x->u[n] = scmp(i->imm & 7, x->f[n], b.f[n]) ? ~0u : 0; return 1;
	case 0xC6: { Xmm o = { .u = { x->u[i->imm & 3], x->u[i->imm >> 2 & 3], b.u[i->imm >> 4 & 3], b.u[i->imm >> 6 & 3] } }; *x = o; return 1; }
	}
	return 0;
}

/* ---- repeated ones */
void mem_copied(u32 to, u32 from, u32 n);
static void strings(const Ins *i, int n) {
	s32 d = cpu.flags & DF ? -n : n; u32 a; int op = i->op & ~1;
	u32 *c = &R[ECX], s = i->seg == 4 ? cpu.fs : 0;
	if (i->rep && !*c) return;
	if (i->rep && d > 0 && !IS_IO(R[EDI]) && !IS_IO(R[ESI]) && (op == 0xA4 || op == 0xAA)) {      /* in one go. Areas that overlap repeat their start */
		u32 bytes = *c * n; *c = 0;
		if (op == 0xAA) {
			if (n == 1 || (n == 4 && (R[EAX] & 0xFF) * 0x01010101u == R[EAX])) memset(GP(R[EDI]), R[EAX], bytes); else for (u32 k = 0; k < bytes; k += n) wr(R[EDI] + k, R[EAX], n);
		} else if (R[EDI] - R[ESI] < bytes) { for (u32 k = 0; k < bytes; k += n) wr(R[EDI] + k, rd(s + R[ESI] + k, n), n); R[ESI] += bytes; } else { memmove(GP(R[EDI]), GP(s + R[ESI]), bytes); if (bytes >= 32768) mem_copied(R[EDI], s + R[ESI], bytes); R[ESI] += bytes; }
		R[EDI] += bytes; return;
	}
	do {
		switch (op) {
		case 0xA4: wr(R[EDI], rd(s + R[ESI], n), n); R[ESI] += d; R[EDI] += d; break;
		case 0xA6: a = rd(s + R[ESI], n); alu(7, a, rd(R[EDI], n), n); R[ESI] += d; R[EDI] += d; break;
		case 0xAA: wr(R[EDI], R[EAX], n); R[EDI] += d; break;
		case 0xAC: set(EAX, rd(s + R[ESI], n), n); R[ESI] += d; break;
		case 0xAE: alu(7, reg(EAX, n), rd(R[EDI], n), n); R[EDI] += d; break;
		}
		if (!i->rep) return;
		--*c; if ((op == 0xA6 || op == 0xAE) && ((cpu.flags & ZF) != 0) != (i->rep == 0xF3)) return;
	} while (*c);
}

static COLD int two(const Ins *i) {
	int op = i->op, n = i->o16 ? 2 : 4; u32 a, b, c;
#define E (i->mod == 3 ? reg(i->rm, n) : rd(ea(i), n))
#define PUT(v) do { u32 v_ = (v); if (i->mod == 3) set(i->rm, v_, n); else wr(ea(i), v_, n); } while (0)
	if (op >= 0x80 && op < 0x90) { if (cond(op & 15)) cpu.eip += i->imm; return 1; }
	if (op >= 0x90 && op < 0xA0) { n = 1; PUT(cond(op & 15)); return 1; }
	if (op >= 0x40 && op < 0x50) { a = E; if (cond(op & 15)) set(i->reg, a, n); return 1; }
	if (op >= 0xC8 && op < 0xD0) { R[op & 7] = __builtin_bswap32(R[op & 7]); return 1; }
	switch (op) {
	case 0x01: return i->reg == 7; case 0x06: case 0x08: case 0x09: case 0x0D: case 0x18 ... 0x1F: return 1;
	case 0x20: R[i->rm] = i->reg ? 0 : 0x80010031; return 1; case 0x22: return 1; case 0x21: R[i->rm] = 0; return 1; case 0x23: return 1;
	case 0x30: return 1; case 0x32: R[EAX] = R[EDX] = 0; return 1;
	case 0x31: { u64 t = rdtsc_(); R[EAX] = t; R[EDX] = t >> 32; return 1; }
	case 0xA2: switch (R[EAX]) { case 0: R[EAX] = 2; R[EBX] = 0x756E6547; R[EDX] = 0x49656E69; R[ECX] = 0x6C65746E; break; case 1: R[EAX] = 0x68A; R[EBX] = 0; R[ECX] = 0; R[EDX] = 0x0383F9FF; break; default: R[EAX] = R[EBX] = R[ECX] = R[EDX] = 0; } return 1;
	case 0xA0: push(0x20); return 1; case 0xA1: pop(); return 1; case 0xA8: push(0); return 1; case 0xA9: pop(); return 1;
	case 0xA3: case 0xAB: case 0xB3: case 0xBB: case 0xBA: {
		int k = op == 0xBA ? i->reg & 3 : op >> 3 & 3; c = op == 0xBA ? i->imm & (n * 8 - 1) : reg(i->reg, n); u32 at = 0;
		if (i->mod == 3) { c &= n * 8 - 1; a = reg(i->rm, n); } else { at = ea(i); if (op != 0xBA) { s32 s = n == 4 ? (s32)c : (s16)c; at += (s >> (n == 4 ? 5 : 4)) * n; c &= n * 8 - 1; } a = rd(at, n); }
		cpu.flags = (cpu.flags & ~CF) | (a >> c & 1); b = 1u << c; a = k == 1 ? a | b : k == 2 ? a & ~b : a ^ b;
		if (k) { if (i->mod == 3) set(i->rm, a, n); else wr(at, a, n); } return 1; }
	case 0xA4: case 0xA5: case 0xAC: case 0xAD: {
		c = (op & 1 ? R[ECX] : i->imm) & 31; if (!c) return 1; a = E; b = reg(i->reg, n); int w = n * 8; u32 r, f, top = 1u << (w - 1);
		if (op < 0xA8) { u64 v = n == 4 ? (u64)a << 32 | b : ((u64)a << 32 | (u64)b << 16 | a) ; r = v << c >> 32; f = a >> (w - c) & 1; if (n == 2) { if (c > 16) return 1; r = (a << c | b >> (16 - c)) & 0xFFFF; } }
		else { if (n == 2 && c > 16) return 1; r = n == 4 ? (u32)(((u64)b << 32 | a) >> c) : (((u32)b << 16 | a) >> c) & 0xFFFF; f = a >> (c - 1) & 1; }
		put(f | szp(r, n) | ((r ^ a) & top ? OF : 0)); PUT(r); return 1; }
	case 0xAE: if (i->mod == 3) return 1; a = ea(i);
		if (i->reg == 2) { cpu.mxcsr = R32(a); return 1; } if (i->reg == 3) { W32(a, cpu.mxcsr); return 1; }
		if (i->reg == 0) { W16(a, cpu.fcw); W16(a + 2, fsw()); W32(a + 4, cpu.tag); for (c = 8; c < 32; c += 4) W32(a + c, 0); W32(a + 24, cpu.mxcsr); for (c = 0; c < 8; c++) { f80_write(a + 32 + c * 16, ST(c)); for (b = 0; b < 4; b++) W32(a + 160 + c * 16 + b * 4, cpu.x[c].u[b]); } return 1; }
		if (i->reg == 1) { cpu.fcw = R16(a); cpu.fsw = R16(a + 2); cpu.top = cpu.fsw >> 11 & 7; cpu.tag = R8(a + 4); cpu.is_whole = 0; cpu.mxcsr = R32(a + 24); for (c = 0; c < 8; c++) { ST(c) = f80_read(a + 32 + c * 16); rdx(a + 160 + c * 16, &cpu.x[c]); } return 1; }
		return 0;
	case 0xAF: a = E; b = reg(i->reg, n); { s64 v = n == 4 ? (s64)(s32)a * (s32)b : (s64)(s16)a * (s16)b; int o = n == 4 ? v != (s32)v : v != (s16)v; set(i->reg, v, n); put((o ? CF | OF : 0) | szp(v, n)); } return 1;
	case 0xB0: case 0xB1: if (op == 0xB0) n = 1; a = E; b = reg(EAX, n); alu(7, b, a, n); if (a == b) PUT(reg(i->reg, n)); else set(EAX, a, n); return 1;
	case 0xC0: case 0xC1: if (op == 0xC0) n = 1; a = E; b = reg(i->reg, n); c = alu(0, a, b, n); set(i->reg, a, n); PUT(c); return 1;
	case 0xB6: case 0xB7: case 0xBE: case 0xBF: { int s = op & 1 ? 2 : 1; a = i->mod == 3 ? reg(i->rm, s) : rd(ea(i), s); if (op >= 0xBE) a = s == 2 ? (s16)a : (s8)a; set(i->reg, a, n); return 1; }
	case 0xBC: case 0xBD: a = E; if (!a) { cpu.flags |= ZF; return 1; } cpu.flags &= ~ZF; set(i->reg, op == 0xBC ? __builtin_ctz(a) : 31 - __builtin_clz(a), n); return 1;
	case 0xC7: if (i->reg != 1 || i->mod == 3) return 0; a = ea(i); if (R32(a) == R[EAX] && R32(a + 4) == R[EDX]) { W32(a, R[EBX]); W32(a + 4, R[ECX]); cpu.flags |= ZF; } else { R[EAX] = R32(a); R[EDX] = R32(a + 4); cpu.flags &= ~ZF; } return 1;
	case 0xC3: if (i->mod == 3) return 0; W32(ea(i), R[i->reg]); return 1;
	case 0x0B: case 0xFF: say("UD2 at %08x\n", cpu.eip); return 0;
	}
	if (i->o16) return 0;                           /* the Pentium III has no SSE2 */
	if ((op >= 0x10 && op < 0x18) || (op >= 0x28 && op < 0x30) || (op >= 0x50 && op < 0x60) || op == 0xC2 || op == 0xC6) return sse(i);
	return mmx(i);
}

static int carry_out(const Ins *i) {
	int op = i->op, n = i->o16 ? 2 : 4; u32 a, b;
	if (i->map) return two(i);
	if (op < 0x40) {
		int k = op >> 3, f = op & 7; if (!(f & 1)) n = 1;
		switch (f) {
		case 0: case 1: a = alu(k, E, reg(i->reg, n), n); if (k != 7) PUT(a); return 1;
		case 2: case 3: a = alu(k, reg(i->reg, n), E, n); if (k != 7) set(i->reg, a, n); return 1;
		case 4: case 5: a = alu(k, reg(EAX, n), i->imm, n); if (k != 7) set(EAX, a, n); return 1;
		}
		if (op == 0x27 || op == 0x2F) {         /* DAA, DAS */
			u32 al = R[EAX] & 255, c = cpu.flags & 1, o = al, f2 = 0; if ((al & 15) > 9 || cpu.flags & AF) { al += op == 0x27 ? 6 : -6; f2 |= AF; if (op == 0x2F ? o < 6 : o + 6 > 255) f2 |= CF; f2 |= c; } if (o > 0x99 || c) { al += op == 0x27 ? 0x60 : -0x60; f2 |= CF; } else if (op == 0x27) f2 &= ~CF;
			set(EAX, al, 1); put(f2 | szp(al, 1)); return 1;
		}
		if (op == 0x06 || op == 0x0E || op == 0x16 || op == 0x1E) { push(0x10); return 1; } if (op == 0x07 || op == 0x17 || op == 0x1F) { pop(); return 1; }
		return 0;
	}
	switch (op) {
	case 0x40 ... 0x47: b = cpu.flags & CF; a = alu(0, reg(op & 7, n), 1, n); cpu.flags = (cpu.flags & ~CF) | b; set(op & 7, a, n); return 1;
	case 0x48 ... 0x4F: b = cpu.flags & CF; a = alu(5, reg(op & 7, n), 1, n); cpu.flags = (cpu.flags & ~CF) | b; set(op & 7, a, n); return 1;
	case 0x50 ... 0x57: if (n == 2) { a = R[op & 7]; R[ESP] -= 2; W16(R[ESP], a); } else push(R[op & 7]); return 1;
	case 0x58 ... 0x5F: if (n == 2) { a = R16(R[ESP]); R[ESP] += 2; set(op & 7, a, 2); } else { a = pop(); R[op & 7] = a; } return 1;
	case 0x60: a = R[ESP]; for (b = 0; b < 8; b++) push(b == ESP ? a : R[b]); return 1;
	case 0x61: for (b = 8; b--;) { a = pop(); if (b != ESP) R[b] = a; } return 1;
	case 0x68: case 0x6A: if (n == 2) { R[ESP] -= 2; W16(R[ESP], i->imm); } else push(i->imm); return 1;
	case 0x69: case 0x6B: a = E; { s64 v = n == 4 ? (s64)(s32)a * (s32)i->imm : (s64)(s16)a * (s16)i->imm; int o = n == 4 ? v != (s32)v : v != (s16)v; set(i->reg, v, n); put((o ? CF | OF : 0) | szp(v, n)); } return 1;
	case 0x70 ... 0x7F: if (cond(op & 15)) cpu.eip += i->imm; return 1;
	case 0x80: case 0x82: n = 1;                            /* fall through */
	case 0x81: case 0x83: if (i->mod == 3) { a = alu(i->reg, reg(i->rm, n), i->imm, n); if (i->reg != 7) set(i->rm, a, n); } else { u32 at = ea(i); a = alu(i->reg, rd(at, n), i->imm, n); if (i->reg != 7) wr(at, a, n); } return 1;
	case 0x84: n = 1;                                       /* fall through */
	case 0x85: alu(4, E, reg(i->reg, n), n); return 1;
	case 0x86: n = 1;                                       /* fall through */
	case 0x87: a = E; b = reg(i->reg, n); PUT(b); set(i->reg, a, n); return 1;
	case 0x88: n = 1;                                       /* fall through */
	case 0x89: PUT(reg(i->reg, n)); return 1;
	case 0x8A: n = 1;                                       /* fall through */
	case 0x8B: set(i->reg, E, n); return 1;
	case 0x8C: PUT(0x10); return 1; case 0x8E: return 1;
	case 0x8D: set(i->reg, ea(i) - (i->seg == 4 ? cpu.fs : 0), n); return 1;
	case 0x8F: if (n == 2) return 0; a = pop(); PUT(a); return 1;
	case 0x90: return 1; case 0x91 ... 0x97: a = reg(EAX, n); set(EAX, reg(op & 7, n), n); set(op & 7, a, n); return 1;
	case 0x98: if (n == 2) set(EAX, (s8)R[EAX], 2); else R[EAX] = (s16)R[EAX]; return 1;
	case 0x99: if (n == 2) set(EDX, R[EAX] & 0x8000 ? 0xFFFF : 0, 2); else R[EDX] = (s32)R[EAX] >> 31; return 1;
	case 0x9B: return 1; case 0x9C: push((cpu.flags & 0x200FD5) | 2 | IF); return 1; case 0x9D: cpu.flags = pop() & 0x200ED5; return 1;
	case 0x9E: cpu.flags = (cpu.flags & ~0xD5) | (R[EAX] >> 8 & 0xD5); return 1; case 0x9F: set(4, (cpu.flags & 0xD5) | 2, 1); return 1;
	case 0xA0: set(EAX, R8(ea(i)), 1); return 1; case 0xA1: set(EAX, rd(ea(i), n), n); return 1; case 0xA2: W8(ea(i), R[EAX]); return 1; case 0xA3: wr(ea(i), R[EAX], n); return 1;
	case 0xA4 ... 0xA7: case 0xAA ... 0xAF: strings(i, op & 1 ? n : 1); return 1;
	case 0xA8: alu(4, reg(EAX, 1), i->imm, 1); return 1; case 0xA9: alu(4, reg(EAX, n), i->imm, n); return 1;
	case 0xB0 ... 0xB7: set(op & 7, i->imm, 1); return 1; case 0xB8 ... 0xBF: set(op & 7, i->imm, n); return 1;
	case 0xC0: case 0xD0: case 0xD2: n = 1;                 /* fall through */
	case 0xC1: case 0xD1: case 0xD3: b = op < 0xD0 ? i->imm : op < 0xD2 ? 1 : R[ECX]; if (i->mod == 3) set(i->rm, shift(i->reg, reg(i->rm, n), b, n), n); else { u32 at = ea(i); wr(at, shift(i->reg, rd(at, n), b, n), n); } return 1;
	case 0xC2: a = pop(); R[ESP] += i->imm; cpu.eip = a; return 1; case 0xC3: cpu.eip = pop(); return 1;
	case 0xC6: n = 1;                                       /* fall through */
	case 0xC7: PUT(i->imm); return 1;
	case 0xC8: push(R[EBP]); R[EBP] = R[ESP]; R[ESP] -= i->imm; return i->disp == 0; case 0xC9: R[ESP] = R[EBP]; R[EBP] = pop(); return 1;
	case 0xCC: case 0xCD: return 0;
	case 0xCF: cpu.eip = pop(); pop(); cpu.flags = pop() & 0xED5; return 1;
	case 0xD4: a = R[EAX] & 255; b = i->imm & 255; if (!b) return 0; set(EAX, a / b << 8 | a % b, 2); put(szp(a % b, 1)); return 1;
	case 0xD5: a = (R[EAX] & 255) + (R[EAX] >> 8 & 255) * (i->imm & 255); set(EAX, a & 255, 2); put(szp(a, 1)); return 1;
	case 0xD7: set(EAX, R8(R[EBX] + (R[EAX] & 255) + (i->seg == 4 ? cpu.fs : 0)), 1); return 1;
	case 0xD8 ... 0xDF: return x87(i);
	case 0xE0: case 0xE1: R[ECX]--; if (R[ECX] && ((cpu.flags & ZF) != 0) == (op & 1)) cpu.eip += i->imm; return 1;
	case 0xE2: if (--R[ECX]) cpu.eip += i->imm; return 1; case 0xE3: if (!R[ECX]) cpu.eip += i->imm; return 1;
	case 0xE4: case 0xE5: set(EAX, ~0u, op & 1 ? n : 1); return 1; case 0xEC: case 0xED: set(EAX, 0, op & 1 ? n : 1); return 1; case 0xE6: case 0xE7: case 0xEE: case 0xEF: return 1;
	case 0xE8: push(cpu.eip); cpu.eip += i->imm; return 1; case 0xE9: case 0xEB: cpu.eip += i->imm; return 1;
	case 0xF4: cpu.look = 1; return 1; case 0xF5: cpu.flags ^= CF; return 1; case 0xF8: cpu.flags &= ~CF; return 1; case 0xF9: cpu.flags |= CF; return 1; case 0xFA: case 0xFB: return 1; case 0xFC: cpu.flags &= ~DF; return 1; case 0xFD: cpu.flags |= DF; return 1;
	case 0xF6: n = 1;                                       /* fall through */
	case 0xF7: a = E;
		switch (i->reg) {
		case 0: case 1: alu(4, a, i->imm, n); return 1;
		case 2: PUT(~a); return 1; case 3: b = alu(5, 0, a, n); PUT(b); return 1;
		case 4: if (n == 1) { b = (R[EAX] & 255) * a; set(EAX, b, 2); put((b >> 8 ? CF | OF : 0) | szp(b, 1)); } else if (n == 2) { b = (R[EAX] & 0xFFFF) * a; set(EAX, b, 2); set(EDX, b >> 16, 2); put((b >> 16 ? CF | OF : 0) | szp(b, 2)); } else { u64 v = (u64)R[EAX] * a; R[EAX] = v; R[EDX] = v >> 32; put((v >> 32 ? CF | OF : 0) | szp(v, 4)); } return 1;
		case 5: if (n == 1) { s32 v = (s8)R[EAX] * (s8)a; set(EAX, v, 2); put((v != (s8)v ? CF | OF : 0) | szp(v, 1)); } else if (n == 2) { s32 v = (s16)R[EAX] * (s16)a; set(EAX, v, 2); set(EDX, v >> 16, 2); put((v != (s16)v ? CF | OF : 0) | szp(v, 2)); } else { s64 v = (s64)(s32)R[EAX] * (s32)a; R[EAX] = v; R[EDX] = v >> 32; put((v != (s32)v ? CF | OF : 0) | szp(v, 4)); } return 1;
		case 6: if (!a) return 0; if (n == 1) { b = R[EAX] & 0xFFFF; set(EAX, (b / a & 255) | b % a << 8, 2); } else if (n == 2) { b = R[EDX] << 16 | (R[EAX] & 0xFFFF); set(EAX, b / a, 2); set(EDX, b % a, 2); } else if (!R[EDX]) { b = R[EAX]; R[EAX] = b / a; R[EDX] = b - R[EAX] * a; } else { u64 v = (u64)R[EDX] << 32 | R[EAX]; R[EAX] = v / a; R[EDX] = v % a; } return 1;
		default: if (!a) return 0; if (n == 1) { s32 v = (s16)R[EAX], d = (s8)a; set(EAX, (v / d & 255) | (v % d & 255) << 8, 2); } else if (n == 2) { s32 v = R[EDX] << 16 | (R[EAX] & 0xFFFF), d = (s16)a; if (d == -1) { set(EAX, -v, 2); set(EDX, 0, 2); } else { set(EAX, v / d, 2); set(EDX, v % d, 2); } } else { s64 v = (u64)R[EDX] << 32 | R[EAX]; s32 d = a; if (d == -1) { R[EAX] = -v; R[EDX] = 0; } else if (v == (s32)v) { b = R[EAX]; R[EAX] = (s32)b / d; R[EDX] = b - R[EAX] * d; } else { R[EAX] = v / d; R[EDX] = v % d; } } return 1;
		}
	case 0xFE: n = 1; if (i->reg > 1) return 0;             /* fall through */
	case 0xFF:
		switch (i->reg) {
		case 0: case 1: { u32 at = 0; if (i->mod == 3) a = reg(i->rm, n); else a = rd(at = ea(i), n); b = cpu.flags & CF; a = alu(i->reg ? 5 : 0, a, 1, n); cpu.flags = (cpu.flags & ~CF) | b; if (i->mod == 3) set(i->rm, a, n); else wr(at, a, n); return 1; }
		case 2: a = E; push(cpu.eip); cpu.eip = a; return 1; case 4: cpu.eip = E; return 1;
		case 6: a = E; if (n == 2) { R[ESP] -= 2; W16(R[ESP], a); } else push(a); return 1; } return 0;
	}
	return 0;
}
s32 x86_sint(float f, int cut) { return sint(f, cut); }
/* for the recompiler: an instruction that has nothing to do with flags (0), or that makes all of them without looking (1) */
void x86_x87(const Ins *i) { x87(i); }
void x86_do_light(const Ins *i, int makes) {
	if (makes) cpu.fl = 0; u32 at = cpu.eip; cpu.eip = i->next;
	if (!carry_out(i)) { cpu.eip = at; x86_bad = 1; cpu.look = 1; }
}
void x86_do(const Ins *i) {
	flags_sync(); u32 at = cpu.eip; cpu.eip = i->next;
	if (!carry_out(i)) { cpu.eip = at; x86_bad = 1; cpu.look = 1; }
}
/* what was taken apart is kept for the next time */
#ifdef FLAT
#define KEEP 65536
static Ins kept[KEEP]; static u32 kept_at[KEEP];
void x86_forget(u32 from, u32 n) { if (n > KEEP) memset(kept_at, 0, sizeof kept_at); else for (u32 a = from; a - from < n; a++) kept_at[a % KEEP] = 0; }
int x86_step(void) { u32 k = cpu.eip % KEEP; if (kept_at[k] != cpu.eip) { x86_decode(cpu.eip, &kept[k]); kept_at[k] = cpu.eip; } x86_do(&kept[k]); return !x86_bad; }
#else
int x86_step(void) { static Ins i; x86_decode(cpu.eip, &i); x86_do(&i); return !x86_bad; }
#endif
void x86_run(int n) {
	while (n-- > 0 && !cpu.look) {
		if (IS_HLE(cpu.eip)) { hle(cpu.eip); continue; }
#ifdef HOST                                         /* whoever jumps into nothing is found at once, with where it came from */
		static u32 from[16]; static int at; u32 was = cpu.eip; if (was < 0x10000) { for (int k = 1; k <= 16; k++) say("from %08x\n", from[(at - k) & 15]); x86_bad = 1; cpu.look = 1; return; }
		x86_steps++; x86_step(); if (cpu.eip - was > 15) from[at++ & 15] = was;
#else
		x86_steps++; x86_step();
#endif
	}
}
