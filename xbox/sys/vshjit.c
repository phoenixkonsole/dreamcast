/* Programs for corners of the NV2A as code of the SH-4. They have no jumps, so everything is known in advance: which results nobody looks at, what is
 * in which of the 16 registers, where a constant lies. Sums of four products are FIPR; the four rows of a matrix follow each other in the memory of the
 * constants, and the pointer just goes on. What needs a logarithm is done in C. vsh.c carries out what is missing here (programs that write constants).
 * (c) 2026 Pascal Papara. GPL v3 or later. */
#include <math.h>
#include "nv2a.h"
#include "vsh.h"
struct VshMem vsh_mem __attribute__((aligned(32)));
#ifndef __sh__
void (*vsh_ready(int start, const u8 *need))(void) { (void)start; (void)need; return NULL; }
#else
#include "jit.h"
#ifdef __linux__
#include <sys/mman.h>
#endif
#define ROOM_ 24576
u16 vsh_space[ROOM_] __attribute__((aligned(4096))); static u16 *p;
#define code vsh_space
#define O(x) (*p++ = (x))
#define F(k, m, n) O(0xF000 | (n) << 8 | (m) << 4 | (k))
#define F1(k, n) O(0xF00D | (n) << 8 | (k) << 4)
#ifdef __linux__                                    /* the tests: qemu gets FIPR wrong, and does not know FSRRA */
#define FIPR(a, b) do { for (int q_ = 0; q_ < 3; q_++) F(11, (b) + q_, 15); for (int q_ = 0; q_ < 4; q_++) F(2, (a) + q_, (b) + q_); for (int q_ = 0; q_ < 3; q_++) F(0, (b) + q_, (b) + 3); for (int q_ = 3; q_--; ) F(9, 15, (b) + q_); } while (0)
#define FSRRA(x, t) do { F1(6, x); F1(9, t); F(3, x, t); F(12, t, x); } while (0)
#else
#define FSRRA(x, t) F1(7, x)
#define FIPR(a, b) O(0xF0ED | (b) << 8 | (a) << 6)
#endif
#define NM(op, n, m) O((op) | (n) << 8 | (m) << 4)
/* r11, r12, r13: the middle of the corner that comes in, of the one that goes out, and of the registers; r10: of the constants; r8: the register for addresses */
enum { A_V, A_O, A_R, A_C, A_REL, A_IS = 8 }; enum { ONE = A_IS << 10, ZERO };
#define TAG(a, reg, c) ((a) << 10 | (reg) << 2 | (c))
#define OFF(f) ((int)offsetof(struct VshMem, f) - 640)
static int tag[16], clock_, used[16]; static u8 dirty[16]; static u32 lock; static u64 alive; static int r3_at;       /* r3_at: what r3 points to, as a tag * 4; -1 unknown */
static int is_temp(int t) { return t >= 0 && t >> 10 == A_R; }
static int matters(int i) { return dirty[i] && is_temp(tag[i]) && alive >> (tag[i] & 63) & 1; }
static void spill(int i) { if (matters(i)) { O(0xE000 | ((512 + (tag[i] & 1023) * 4 - 640) & 255)); F(7, i, 13); } dirty[i] = 0; }
static void lose(int i) { spill(i); tag[i] = -1; }
static int room(void) {
	int best = -1, cost = 1 << 30; for (int i = 0; i < 16; i++) { if (lock >> i & 1) continue; int c = tag[i] < 0 || (is_temp(tag[i]) && !(alive >> (tag[i] & 63) & 1)) ? 0 : (matters(i) ? 1 << 20 : 1) + used[i]; if (c < cost) { cost = c; best = i; } }
	if (best < 0) die("vsh: no register"); lose(best); used[best] = ++clock_; return best;
}
static int where(int t) { for (int i = 0; i < 16; i++) if (tag[i] == t) return i; return -1; }
static u64 begun;                                   /* registers that were written so far: the others are 0 */
static void fetch(int t, int i) {                   /* from memory into register i */
	int a = t >> 10, k = t & 1023; tag[i] = t; dirty[i] = 0; used[i] = ++clock_;
	if (t == ONE) { F1(9, i); return; } if (t == ZERO || (a == A_R && !(begun >> k & 1))) { F1(8, i); return; }
	if (a < A_C) { O(0xE000 | ((k * 4 - (a == A_R ? 128 : 128)) & 255)); F(6, 11 + a, i); return; }
	if (r3_at < 0 || r3_at >> 12 != a || t * 4 - r3_at < -128 || t * 4 - r3_at > 127) {
		int n = k >> 2; if (a == A_C) { O(0xE300 | ((n - 96) & 255)); O(0x4308); O(0x4308); NM(0x300C, 3, 10); }
		else { O(0xE000 | (OFF(limit) & 255)); NM(0x000E, 2, 13); O(0xE300 | ((n - 96) & 255)); NM(0x300C, 3, 8); NM(0x6003, 0, 3); O(0x7060); NM(0x3002, 0, 2); O(0x4308); O(0x4308); NM(0x300C, 3, 10); O(0xE000 | (OFF(nothing) & 255)); O(0x8B00); NM(0x000E, 3, 13); }
		r3_at = (t & ~3) * 4;
	}
	if (t * 4 != r3_at) O(0x7300 | ((t * 4 - r3_at) & 255)); F(9, 3, i); r3_at = t * 4 + 4;
}
static int value(int t) { int i = where(t); if (i < 0) { i = room(); fetch(t, i); } used[i] = ++clock_; lock |= 1u << i; return i; }
static int own(int t, int neg) { int s = value(t), d = room(); F(12, s, d); lock |= 1u << d; if (neg) F1(4, d); return d; }      /* a copy to calculate with */
static int group(const int *t, u32 not) {           /* four values in a row, for FIPR */
	int best = -1, cost = 1 << 30;
	for (int g = 0; g < 16; g += 4) { if ((lock | not) >> g & 15) continue; int c = 0; for (int k = 0; k < 4; k++) if (tag[g + k] != t[k]) c += 16 + (tag[g + k] < 0 ? 0 : matters(g + k) ? 24 : 3 + 4 * used[g + k] / (clock_ + 1)); if (c < cost) { cost = c; best = g; } }
	if (best < 0) die("vsh: no group"); for (int k = 0; k < 4; k++) { int i = best + k; if (tag[i] == t[k]) { used[i] = ++clock_; continue; } lose(i); int s = where(t[k]); if (s >= 0 && t[k] < ONE) { F(12, s, i); tag[i] = -1; if (!(s >= best && s < best + 4)) { /* the value moves here */ tag[i] = t[k]; dirty[i] = dirty[s]; tag[s] = -1; dirty[s] = 0; } else tag[i] = t[k]; used[i] = ++clock_; } else fetch(t[k], i); }
	return best;
}
static void result(int t, int i) {                  /* register i is the new value of a place */
	for (int k = 0; k < 16; k++) if (tag[k] == t && k != i) { tag[k] = -1; dirty[k] = 0; } begun |= 1ull << (t & 63); tag[i] = t; dirty[i] = 1; used[i] = ++clock_;
}
/* ---- in C: t[0], t[1], t[2]: x, y, w; the answer is in t */
static float log2_(float x) { union { float f; s32 i; } u = { x }; int e = (u.i >> 23) - 127; u.i = (u.i & 0x7FFFFF) | 0x3F800000; float m = u.f; m -= 1; return e + m * ((((((-0.0338220f) * m + 0.1444711f) * m - 0.3016380f) * m + 0.4686589f) * m - 0.7203588f) * m + 1.4426815f); }
static float exp2_(float x) { if (x < -126) return 0; if (x > 127) x = 127; int n = (int)x; if (n > x) n--; float f = x - n; union { s32 i; float f; } u = { (n + 127) << 23 }; return u.f * (1 + f * (.6931472f + f * (.2402265f + f * (.0555041f + f * (.0096181f + f * .0013333f))))); }
static void h_rcc(float *t) { float x = t[0], r = x == 0 ? 1.884467e19f : 1 / x, a = fabsf(r); if (a < 5.42101e-20f) a = 5.42101e-20f; if (a > 1.884467e19f) a = 1.884467e19f; t[0] = t[1] = t[2] = t[3] = r < 0 ? -a : a; }
static void h_exp(float *t) { float x = t[0], f = floorf(x); t[0] = exp2_(f); t[1] = x - f; t[2] = exp2_(x); t[3] = 1; }
static void h_log(float *t) { float x = fabsf(t[0]); if (x == 0) { t[0] = t[2] = -INFINITY; t[1] = 1; } else { union { float f; s32 i; } u = { x }; t[0] = (u.i >> 23) - 127; u.i = (u.i & 0x7FFFFF) | 0x3F800000; t[1] = u.f; t[2] = log2_(x); } t[3] = 1; }
static void h_lit(float *t) { float x = t[0], y = t[1], q = t[2]; if (q > 127.9961f) q = 127.9961f; if (q < -127.9961f) q = -127.9961f; t[0] = t[3] = 1; t[1] = x > 0 ? x : 0; t[2] = x > 0 && y > 0 ? exp2_(q * log2_(y)) : 0; }
static void store_lit(int i, int off) { O(0xE000 | (off & 255)); F(7, i, 13); }
static void call(int fn) {
	for (int i = 0; i < 16; i++) { lose(i); } O(0xE000 | ((OFF(fn) + fn * 4) & 255)); NM(0x000E, 1, 13); NM(0x6003, 4, 13);
#ifdef __linux__
	O(0xE008); O(0x4028); O(0x406A);
#endif
	O(0x410B); O(0x7400 | (OFF(tmp) & 255)); r3_at = -1;
#ifdef __linux__
	O(0xE004); O(0x4028); O(0x406A);
#endif
}
static int source(const Op *o, int k, int c) {      /* the place of component c of source k */
	const Src *q = &o->s[k]; int w = q->sw[c];
	switch (q->kind) { case 1: return q->reg == 12 ? TAG(A_O, 0, w) : q->reg > 12 ? ZERO : TAG(A_R, q->reg, w); case 2: return TAG(A_V, o->v, w); case 3: return o->c >= 192 && !o->rel ? ZERO : TAG(o->rel ? A_REL : A_C, o->c, w); } return ZERO;
}
/* which components of the sources count: 4 bits for each of a, b, c. m, i: the components of both results that somebody wants */
static u32 wants(const Op *o, int m, int i) {
	u32 a = 0, b = 0, c = 0;
	if (m || o->mac == I_ARL) switch (o->mac) {
		case I_MOV: a = m; break; case I_MUL: case I_MIN: case I_MAX: case I_SLT: case I_SGE: a = b = m; break; case I_ADD: a = c = m; break; case I_MAD: a = b = c = m; break; case I_DP3: a = b = 7; break; case I_DPH: a = 7; b = 15; break; case I_DP4: a = b = 15; break; case I_DST: a = 6; b = 10; break; case I_ARL: a = 1; break; }
	if (i) c |= o->ilu == 1 ? i : o->ilu == 7 ? 11 : 1;
	return a | b << 4 | c << 8;
}
static u32 flip4(u32 m) { return (m >> 3 & 1) | (m >> 1 & 2) | (m << 1 & 4) | (m << 3 & 8); }        /* the chip counts x as the highest bit */
#define KEEP(reg) (lock = held | 1u << (reg), held = lock)
static u32 ilu(const Op *o, int i, int *ir, u32 held) {      /* the half for functions of one number. In front of the other half when it calls C, which needs all registers */
	lock = held;
	int neg = o->s[2].neg, x;
	if (o->ilu == 1) { for (int c = 0; c < 4; c++) if (i >> c & 1) { ir[c] = own(source(o, 2, c), neg); KEEP(ir[c]); } }
	else if (o->ilu == 2) { int s = own(source(o, 2, 0), neg); x = room(); F1(9, x); F(3, s, x); KEEP(x); for (int c = 0; c < 4; c++) ir[c] = x; }
	else if (o->ilu == 4) { x = own(source(o, 2, 0), 0); int t = room(); O(0xE000 | (OFF(tiny) & 255)); F(6, 13, t); F1(5, x); F(0, t, x); FSRRA(x, t); KEEP(x); for (int c = 0; c < 4; c++) ir[c] = x; }
	else {
		static const u8 comp[3] = { 0, 1, 3 }; for (int c = 0; c < (o->ilu == 7 ? 3 : 1); c++) { x = own(source(o, 2, comp[c]), neg); store_lit(x, OFF(tmp) + c * 4); lock = 0; }
		call(o->ilu == 3 ? 0 : o->ilu == 5 ? 1 : o->ilu == 6 ? 2 : 3); for (int c = 0; c < 4; c++) if (i >> c & 1) { x = room(); O(0xE000 | ((OFF(tmp) + c * 4) & 255)); F(6, 13, x); ir[c] = x; KEEP(x); }
	}
	return held;
}
static int compile(int start, const u8 *need) {
	static u64 after[136]; static u8 mw[136], iw[136]; int n = start; u64 live = 0;
	for (;; n++) { if (n == 136) return 0; const Op *o = vsh_op(n); if (o->omask && !o->orb && o->out < 192) return 0; if (o->last) break; } int end = n;
	for (; n >= start; n--) {
		const Op *o = vsh_op(n); u32 rm = flip4(o->rmask), im = flip4(o->imask), om = flip4(o->omask), m = 0, i = 0; after[n] = live; u64 gone = 0;
		if (o->omask && o->orb) { u32 w = om & need[o->out & 15]; if (o->omux) i |= w; else m |= w; }
		if (o->mac && rm) { if (o->r == 12) m |= rm; else if (o->r < 12) { m |= rm & live >> o->r * 4; gone |= (u64)rm << o->r * 4; } } if (o->ilu && im) { if (o->ireg == 12) i |= im; else if (o->ireg < 12) { i |= im & live >> o->ireg * 4; gone |= (u64)im << o->ireg * 4; } }
		if (!o->mac || o->mac == I_ARL) m = 0; if (!o->ilu) i = 0; mw[n] = m; iw[n] = i; u32 w = wants(o, m, i); live &= ~gone;
		for (int k = 0; k < 3; k++) for (int c = 0; c < 4; c++) if (w >> (k * 4 + c) & 1) { int t = source(o, k, c); if (is_temp(t)) live |= 1ull << (t & 63); }
	}
	for (int i = 0; i < 16; i++) { tag[i] = -1; dirty[i] = 0; used[i] = 0; } clock_ = 0; r3_at = -1; begun = 0; lock = 0;
	static const u8 saved[5] = { 8, 10, 11, 12, 13 }; for (int i = 0; i < 5; i++) NM(0x2006, 15, saved[i]); O(0x4F22); for (int i = 12; i < 16; i++) F(11, i, 15);
	/* r4: the middle of the corner that comes in */
	NM(0x6003, 11, 4); O(0xEC40); O(0x4C08); NM(0x6003, 13, 12); NM(0x300C, 12, 4); NM(0x300C, 13, 12); O(0xE000 | (OFF(middle) & 255)); NM(0x000E, 10, 13); O(0xE800);
#ifdef __linux__
	O(0xE004); O(0x4028); O(0x406A);
#endif
	for (n = start; n <= end; n++) {
		const Op *o = vsh_op(n); u32 m = mw[n], i = iw[n], w = wants(o, m, i); int mr[4] = { -1, -1, -1, -1 }, ir[4] = { -1, -1, -1, -1 }; if (!m && !i && o->mac != I_ARL) continue;
		alive = after[n]; for (int k = 0; k < 3; k++) for (int c = 0; c < 4; c++) if (w >> (k * 4 + c) & 1) { int t = source(o, k, c); if (is_temp(t)) alive |= 1ull << (t & 63); }
		lock = 0; if (p - code > ROOM_ - 300) return -1;
		u32 held = 0; const Src *q = o->s;
		int late = o->mac != I_ARL && o->ilu != 3 && o->ilu < 5; if (i && !late) held = ilu(o, i, ir, held);
		if (o->mac == I_ARL) {
			int x = own(source(o, 0, 0), q[0].neg), t = room(); O(0xE000 | (OFF(little) & 255)); F(6, 13, t); F(0, t, x); F1(3, x); O(0x085A); F1(2, t); F(5, x, t); O(0x8B00); O(0x78FF); lock = held;
			for (int k = 0; k < 16; k++) if (tag[k] >= 0 && tag[k] >> 10 == A_REL) tag[k] = -1; if (r3_at >> 12 == A_REL) r3_at = -1; r3_at = r3_at >= 0 && r3_at >> 12 == A_C ? r3_at : -1;
		} else if (m && o->mac >= I_DP3 && o->mac <= I_DP4) {
			int a[4], b[4]; for (int c = 0; c < 4; c++) { a[c] = source(o, 0, c); b[c] = source(o, 1, c); } if (o->mac == I_DP3) a[3] = b[3] = ZERO; if (o->mac == I_DPH) a[3] = ONE;
			int neg = q[0].neg ^ q[1].neg; if (o->mac == I_DPH && q[0].neg) { neg = q[1].neg; a[3] = ZERO; }
			if (q[0].kind == 3) for (int c = 0; c < 4; c++) { int t = a[c]; a[c] = b[c]; b[c] = t; }                /* the constants are the ones that lose a place */
			int ga = group(a, 0); held |= 15u << ga; lock = held; int gb = ga, same = 1; for (int c = 0; c < 4; c++) same &= a[c] == b[c]; if (!same) gb = group(b, 0); lock = held | 15u << gb;
			spill(gb + 3); FIPR(ga, gb); int x = gb + 3; tag[x] = -1; dirty[x] = 0; held &= ~(15u << ga); KEEP(x);
			if (o->mac == I_DPH && q[0].neg) { /* -(a . b) + b.w */ F1(4, x); int w4 = value(source(o, 1, 3)); F(0, w4, x); KEEP(x); } if (neg) F1(4, x);
			for (int c = 0; c < 4; c++) mr[c] = x;
		} else if (m) for (int c = 0; c < 4; c++) if (m >> c & 1) {
			int ta = source(o, 0, c), tb = source(o, 1, c), tc = source(o, 2, c), d, s, t;
			switch (o->mac) {
			case I_MOV: d = own(ta, q[0].neg); break;
			case I_MUL: d = own(ta, q[0].neg ^ q[1].neg); s = value(tb); F(2, s, d); break;
			case I_ADD: d = own(ta, q[0].neg); s = value(tc); F(q[2].neg ? 1 : 0, s, d); break;
			case I_MAD: d = own(ta, q[0].neg ^ q[1].neg); s = value(tb); F(2, s, d); s = value(tc); F(q[2].neg ? 1 : 0, s, d); break;
			case I_DST: if (c == 0) { d = room(); F1(9, d); } else if (c == 1) { d = own(ta, q[0].neg ^ q[1].neg); s = value(tb); F(2, s, d); } else d = own(c == 2 ? ta : tb, q[c == 3].neg); break;
			case I_MIN: d = own(ta, q[0].neg); s = own(tb, q[1].neg); F(5, s, d); O(0x8B00); F(12, s, d); break;
			case I_MAX: d = own(ta, q[0].neg); s = own(tb, q[1].neg); F(5, d, s); O(0x8B00); F(12, s, d); break;
			default: s = own(ta, q[0].neg); t = own(tb, q[1].neg); d = room(); F(5, s, t); F1(o->mac == I_SLT ? 9 : 8, d); O(0x8900); F1(o->mac == I_SLT ? 8 : 9, d); break;
			}
			mr[c] = d; KEEP(d);
		}
		if (i && late) held = ilu(o, i, ir, held);
		/* who gets it. First the one that goes out, then the registers, as the register of the result may become the new home */
		alive = after[n]; u32 om = flip4(o->omask); int *from = o->omux ? ir : mr; lock = held;
#define OUTPUT(reg, c, x) do { int t_ = TAG(A_O, reg, c); O(0xE000 | (((reg) * 16 + (c) * 4 - 128) & 255)); F(7, x, 12); for (int k_ = 0; k_ < 16; k_++) if (tag[k_] == t_) tag[k_] = -1; } while (0)
		u32 taken = 0; for (int part = 0; part < 2; part++) { u32 mask = flip4(part ? o->imask : o->rmask) & (part ? i : m); int reg = part ? o->ireg : o->r, *x = part ? ir : mr; if (part ? !o->ilu : !o->mac) continue;
			for (int c = 0; c < 4; c++) if (mask >> c & 1) { if (reg == 12) { OUTPUT(0, c, x[c]); continue; } if (reg > 12 || !(after[n] >> (reg * 4 + c) & 1)) continue; int y = x[c]; if (taken >> y & 1) { y = room(); F(12, x[c], y); lock |= 1u << y; } taken |= 1u << y; result(TAG(A_R, reg, c), y); } }
		if (om && o->orb) for (int c = 0; c < 4; c++) if (om >> c & need[o->out & 15] >> c & 1) { int x = from[c] < 0 ? value(ZERO) : from[c]; OUTPUT(o->out & 15, c, x); }
	}
#ifdef __linux__
	O(0xE008); O(0x4028); O(0x406A);
#endif
	for (int i = 15; i >= 12; i--) F(9, 15, i); O(0x4F26); for (int i = 4; i > 0; i--) NM(0x6006, saved[i], 15); O(0x000B); NM(0x6006, saved[0], 15); return 1;
}
#define PROGRAMS 48
static struct { u32 key, key2; void (*go)(void); } have[PROGRAMS]; static int have_n;
void (*vsh_ready(int start, const u8 *need))(void) {
	static int was_start = -1, was_gen = -1; static u8 was_need[16]; static void (*was)(void);
	if (was_start == start && was_gen == vsh_generation && !memcmp(was_need, need, 16)) return was; was_start = start; was_gen = vsh_generation; memcpy(was_need, need, 16);
	u32 k = 2166136261u, k2 = start; for (int i = 0; i < 16; i++) k = (k ^ need[i]) * 16777619; for (int n = start; n < 136; n++) { for (int j = 0; j < 4; j++) { k = (k ^ vsh_code[n][j]) * 16777619; k2 = (k2 << 5 | k2 >> 27) + vsh_code[n][j]; } if (vsh_code[n][3] & 1) break; }
	for (int i = 0; i < have_n; i++) if (have[i].key == k && have[i].key2 == k2) return was = have[i].go;
	struct VshMem *q = &vsh_mem; q->tiny = 1.2e-38f; q->little = .001f; static float zeros[2 * 192 * 4 + 8]; q->nothing = zeros + 192 * 4;     /* the pointer goes on from there to other constants, in both directions */ q->limit = 192; q->middle = vsh_c + 96; q->fn[0] = h_rcc; q->fn[1] = h_exp; q->fn[2] = h_log; q->fn[3] = h_lit;
#ifdef __linux__
	mprotect(code, sizeof code, 7);
#endif
	int ok; for (int again = 0; ; again++) { if (have_n == PROGRAMS || !p || again) { have_n = 0; p = code; } while ((u32)p & 31) O(9); u16 *at = p; ok = compile(start, need); if (ok < 0 && !again && at != code) continue; if (ok <= 0) { p = at; ok = 0; } else jit_flush_icache(at, (p - at) * 2);
		have[have_n].key = k; have[have_n].key2 = k2; have[have_n].go = ok ? (void (*)(void))at : NULL; return was = have[have_n++].go; }
}
#endif
