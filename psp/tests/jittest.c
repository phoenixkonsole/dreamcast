/* Random programs, once interpreted and once translated, have to end in the same state. Runs under qemu-sh4.
 *   jit-sh4 [programs] [first seed]                 (c) 2026 Pascal Papara. GPL v3 or later. */
#define PART
#include "host.c"
static u32 seed; static u32 rnd_(void) { seed ^= seed << 13; seed ^= seed >> 17; seed ^= seed << 5; return seed; }
#define RN(n) (rnd_() % (n))
#define PROG 0x08810000u
#define DATA 0x08900000u
static u32 *at; static int vf_on;
static int reg(void) { static const u8 few[6] = { 2, 4, 5, 8, 16, 18 }; return RN(3) ? few[RN(6)] : RN(12) == 0 ? 0 : 1 + RN(25); }       /* 26: data, 27: counter */
static int freg(void) { return RN(3) ? RN(5) : RN(32); }
static u32 mem_op(int h) { int al = h == 32 || h == 36 || h == 40 || h == 34 || h == 38 || h == 42 || h == 46 ? 1 : h == 33 || h == 37 || h == 41 ? 2 : 4; return h << 26 | 26 << 21 | reg() << 16 | (RN(4) ? RN(40) * 4 + RN(4) / al * al : RN(900) / al * al * 4) ; }
static u32 plain_op(void) {
	static const u8 alu[] = { 32, 33, 34, 35, 36, 37, 38, 39, 42, 43, 42, 43, 33, 33, 10, 11, 44, 45, 4, 6, 7 }, im[] = { 9, 9, 9, 10, 11, 12, 13, 14, 15 }, md[] = { 24, 25, 26, 27, 28, 29, 46, 47 }, mm[] = { 32, 33, 35, 36, 37, 40, 41, 43, 35, 43, 49, 57, 34, 38, 42, 46 };
	switch (RN(vf_on ? 15 : 11)) {
	case 0: case 1: case 2: return reg() << 21 | reg() << 16 | reg() << 11 | alu[RN(sizeof alu)];
	case 3: { static const u8 k[3] = { 0, 2, 3 }; u32 r = RN(32); return reg() << 16 | reg() << 11 | r << 6 | k[RN(3)] | (RN(8) ? 0 : 1 << 21) * 0 | (RN(8) == 0 ? 1u << 21 | 2 : 0); }
	case 4: case 5: return (u32)im[RN(sizeof im)] << 26 | reg() << 21 | reg() << 16 | (RN(2) ? RN(65536) : (u16)(RN(300) - 150));
	case 6: case 7: return mem_op(mm[RN(sizeof mm)]);
	case 8: if (RN(2)) return reg() << 21 | reg() << 16 | md[RN(8)]; return reg() << 11 | (RN(2) ? 16 : 18);
	case 9: { int p = RN(32), z = RN(32 - p); switch (RN(3)) { case 0: return 31u << 26 | reg() << 21 | reg() << 16 | z << 11 | p << 6; case 1: return 31u << 26 | reg() << 21 | reg() << 16 | (p + z) << 11 | p << 6 | 4; } static const u8 k[] = { 16, 24, 2, 3, 20 }; return 31u << 26 | reg() << 16 | reg() << 11 | k[RN(5)] << 6 | 32; }
	case 10: { static const u8 k[] = { 0, 1, 2, 3, 4, 5, 6, 7, 0, 1, 2, 50, 60, 62, 52, 54 }; int f = k[RN(16)]; if (RN(8) == 0) return 17u << 26 | (RN(2) ? 0 : 4) << 21 | reg() << 16 | freg() << 11; if (f == 4) return 17u << 26 | 16 << 21 | freg() << 11 | freg() << 6 | 5; return 17u << 26 | 16 << 21 | freg() << 16 | freg() << 11 | (f >= 48 ? 0 : freg()) << 6 | f; }
	}
	int n = RN(4), sz = (n & 1) << 7 | (n & 2) << 14, ok = n == 3 ? 63 : 127, d = RN(128) & ok, s = RN(128) & ok, t = RN(128) & ok;
	switch (RN(12)) {
	case 0: { static const u8 k[] = { 0, 1 }; return 24u << 26 | (u32)k[RN(2)] << 23 | t << 16 | sz | s << 8 | d; }
	case 1: { static const u8 k[] = { 0, 2, 1, 4 }; return 25u << 26 | (u32)k[RN(4)] << 23 | t << 16 | sz | s << 8 | d; }
	case 2: return 27u << 26 | (u32)(2 + RN(2)) << 23 | t << 16 | sz | s << 8 | d;
	case 3: { static const u8 k[] = { 0, 1, 2, 3, 6, 7, 4, 5 }; return 52u << 26 | k[RN(8)] << 16 | sz | s << 8 | d; }
	case 4: return 50u << 26 | 26 << 21 | RN(32) << 16 | RN(200) << 2 | RN(4); case 5: return 58u << 26 | 26 << 21 | RN(32) << 16 | RN(200) << 2 | RN(4);
	case 6: return 54u << 26 | 26 << 21 | RN(32) << 16 | RN(50) << 4 | RN(2); case 7: return 62u << 26 | 26 << 21 | RN(32) << 16 | RN(50) << 4 | RN(2);
	case 8: { int k = 1 + RN(3); n = k - RN(2); if (n < 1) n = k; if (k == 1) n = 1; sz = (n & 1) << 7 | (n & 2) << 14; if (k == 3) s &= 63, d &= 63, t &= n == 4 ? 63 : 127; return 60u << 26 | (u32)k << 23 | t << 16 | sz | s << 8 | d; }
	case 9: s &= 63; t &= 63; d &= 63; return 60u << 26 | t << 16 | 0x8080 | s << 8 | d;
	case 10: return 18u << 26 | 3 << 21 | reg() << 16 | d; 
	case 11: if (RN(2)) return 55u << 26 | 6 << 23 | t << 16 | RN(200); return 60u << 26 | 7u << 23 | (RN(2) ? 0 : 3) << 16 | 0x8080 | (s & 63) << 8 | (d & 63);
	}
	return 0;
}
static u32 branch(int off) {
	int k = RN(8), lik = RN(4) == 0 ? 16 : 0; u32 o = (u16)off; switch (k) { case 0: case 1: return (4u + lik) << 26 | reg() << 21 | (RN(2) ? 0 : reg()) << 16 | o; case 2: case 3: return (5u + lik) << 26 | reg() << 21 | (RN(2) ? 0 : reg()) << 16 | o; case 4: return (6u + RN(2) + lik) << 26 | reg() << 21 | o; case 5: return 1u << 26 | reg() << 21 | (RN(2) + (lik ? 2 : 0)) << 16 | o; }
	return 17u << 26 | 8 << 21 | (RN(2) + (lik ? 2 : 0)) << 16 | o;
}
static void make(void) {                            /* pieces with jumps ahead, and loops that count down in r27 */
	at = AT(PROG); int pieces = 2 + RN(5);
	for (int p = 0; p < pieces; p++) {
		int lp = RN(2); u32 *top = NULL; if (lp) { *at++ = 9u << 26 | 27 << 16 | (1 + RN(5)); top = at; *at++ = 9u << 26 | 27 << 21 | 27 << 16 | 0xFFFF; }
		int n = RN(25); u32 *end = at + n; while (at < end) { int l = end - at; if (l > 3 && RN(5) == 0) { int to = 2 + RN(l - 1); *at = branch(to - 1); at++; *at++ = RN(3) ? plain_op() : 0; } else if (RN(14) == 0 && l > 1) { int st = RN(2) * 8, o_ = RN(900) - (RN(4) ? 0 : 100), r_ = reg(), b_ = RN(2); if (o_ < 0) o_ = RN(8); *at++ = (34u + st + b_ * 4) << 26 | 26 << 21 | r_ << 16 | (o_ + 3 * !b_); *at++ = (34u + st + !b_ * 4) << 26 | 26 << 21 | r_ << 16 | (o_ + 3 * b_); }      /* a word that lies anywhere */
			else if (vf_on && RN(16) == 0 && l > 1) { u32 w = (RN(2) ? 53u : 61u) << 26 | 26 << 21 | RN(32) << 16 | RN(2), k = RN(200) * 4, t = RN(2) * 2; *at++ = w | (k + (t ? 0 : 12)) | t; *at++ = w | (k + (t ? 12 : 0)) | (t ^ 2); }      /* four numbers that lie anywhere */
			else if (vf_on && RN(12) == 0) *at++ = 60u << 26 | 5u << 23 | (RN(128) & 127) << 16 | 0x8000 | RN(128) << 8 | RN(128);
			else if (vf_on && RN(12) == 0 && l > 1) { int k = RN(5), x = RN(128); static const u8 f[] = { 18, 19, 26 }; *at++ = 55u << 26 | 7 << 23 | x << 16 | RN(2) << 15 | (12 + RN(7)) << 10 | RN(1024); *at++ = k < 2 ? 52u << 26 | f[RN(3)] << 16 | x << 8 | RN(128) : 60u << 26 | 7u << 23 | 1 << 21 | RN(32) << 16 | ((k - 1) & 1) << 7 | ((k - 1) & 2) << 14 | x << 8 | (RN(128) & (k == 4 ? 63 : 127)); }        /* turned by an angle */
			else if (vf_on && RN(12) == 0 && l > 1) { int w = RN(3), k = RN(4), ok = k == 3 ? 63 : 127; u32 f = RN(0x100000) & (RN(2) ? 0xFFFFF : 0xF0FFF); for (int i = 0; i < 4; i++) if ((int)(f >> i * 2 & 3) > k) f &= ~(3u << i * 2); *at++ = 55u << 26 | (u32)w << 24 | (w == 2 ? RN(16) << 8 | (RN(2) ? RN(256) & 0x55 : 0) : f); *at++ = 24u << 26 | (u32)RN(2) << 23 | (RN(128) & ok) << 16 | (k & 1) << 7 | (k & 2) << 14 | (RN(128) & ok) << 8 | (RN(128) & ok); } else *at++ = plain_op(); }
		if (lp) { *at = 7u << 26 | 27 << 21 | (u16)(top - at - 1); if (RN(3) == 0) *at = (RN(2) ? 5u : 21u) << 26 | 27 << 21 | (u16)(top - at - 1); at++; *at++ = RN(3) ? plain_op() : 0; }
	}
	*at++ = 0x3E00008; *at++ = 0;
}
static const u32 often[] = { 0, 1, ~0u, 0x80000000, 0x7FFFFFFF, 255, 0xFFFF, 0x3F800000, 0x40490FDB, 0xC1200000, 32, 31, 0xFFFF8000 };
static float fl(void) { return (int)(RN(2001) - 1000) / 16.f; }
static void fill(u32 s) { seed = s * 2654435761u | 1; cpu_reset(); for (int i = 1; i < 32; i++) cpu.r[i] = RN(2) ? often[RN(13)] : rnd_(); for (int i = 0; i < 32; i++) cpu.f[i] = fl(); for (int i = 0; i < 128; i++) cpu.v[i] = fl(); cpu.lo = rnd_(); cpu.hi = rnd_(); cpu.r[26] = DATA; cpu.r[31] = PROG + 0x8000; for (int i = 0; i < 1024; i++) { union { float f; u32 u; } b = { fl() }; M32(DATA + i * 4) = RN(2) ? b.u : rnd_() & 0xBFFFFFFF; } cpu.pc = PROG; cpu.fcc = RN(2); }
static int same_f(float a, float b) { union { float f; u32 u; } x = { a }, y = { b }; if (x.u == y.u || (a != a && b != b)) return 1; if (!(x.u << 1 >> 24) && !(y.u << 1 >> 24)) return 1; return fabsf(a - b) <= 1e-3f * (fabsf(a) + fabsf(b)) + 1e-3f; }
int jit_start(void);
/* calls of functions this machine has itself, see native.c: in the middle of a block whose registers are in use */
static u64 bits(double d) { u64 u; memcpy(&u, &d, 8); return u; }
static double dbl(void) { static const double d[] = { 0, -0.0, 1, -1, 0.1, 1e300, -1e-300, 3.5, INFINITY, NAN, 65536, 2147483000. }; switch (RN(4)) { case 0: return d[RN(12)]; case 1: return (int)rnd_(); case 2: return (int)rnd_() / 65536.; default: return ldexp((int)rnd_(), (int)RN(80) - 40); } }
static int natives(void) {
	int bad = 0; for (int k = 0; k < 4000; k++) {
		seed = k * 7717 + 5; rnd_(); int what = 1 + RN(N_COPY - 1); double x = dbl(), y = dbl(); u32 fn = PROG + 0x1000 + what * 64, *p = AT(PROG); if (what == N_TOINT && !(fabs(x) < 2147483000.)) x = 12.75; if (what == N_TOUINT) x = k & 64 ? (u32)rnd_() : x > -1 && x < 4294967295. ? x : k & 128 ? 4294967295. : 2147483648.; if ((what == N_TRUNC || what == N_EXTEND) && (x != x || fabs(x) > 1e30 || (x && fabs(x) < 1e-30))) x = -7.3;
		native_add(fn, what); cpu_reset(); u64 a = bits(x), b = bits(y); for (int i = 8; i < 29; i++) cpu.r[i] = i * 1000; cpu.f[20] = 20; cpu.f[1] = 3; cpu.f[13] = x;
		/* a0 to a3 come from other registers, v0 and v1 were in use before, and the result is used behind it */
		cpu.r[16] = a; cpu.r[17] = a >> 32; cpu.r[18] = b; cpu.r[19] = b >> 32; *p++ = 0x24020007; *p++ = 0x00431021; for (int i = 0; i < 4; i++) *p++ = (16u + i) << 21 | (4u + i) << 11 | 33; *p++ = 17u << 26 | 16 << 21 | 13 << 11 | 12 << 6 | 6; *p++ = 17u << 26 | 16 << 21 | 1 << 16 | 20 << 11 | 0 << 6;
		*p++ = 3u << 26 | (fn & 0x0FFFFFFF) >> 2; *p++ = 0x25080001; *p++ = 2 << 21 | 9 << 11 | 33; *p++ = 3 << 21 | 10 << 11 | 33; *p++ = 17u << 26 | 16 << 21 | 0 << 11 | 2 << 6 | 6; *p++ = 0x1000FFFF; *p++ = 0; cpu_forget(0, ~0u); cpu.pc = PROG; cpu.left = 60; cpu_go();
		u64 r = cpu.r[9] | (u64)cpu.r[10] << 32, w = 0; int half = 0; double d; int none = x != x || y != y, c = x < y ? -1 : x > y;
		switch (what) { case N_ADD: w = bits(x + y); break; case N_SUB: w = bits(x - y); break; case N_MUL: w = bits(x * y); break; case N_DIV: w = bits(x / y); break; case N_EXTEND: w = bits((float)x); break; case N_FROMINT: w = bits((int)(u32)a); break;
		case N_CMP: w = (u32)(none ? 1 : c); half = 1; break; case N_CMPG: w = (u32)(none ? -1 : c); half = 1; break; case N_TOINT: w = (u32)(int)x; half = 1; break; case N_TOUINT: w = (u32)(long long)x; half = 1; break; case N_TRUNC: { float f = x; if (memcmp(&f, &cpu.f[2], 4)) { bad++; printf("native %d(%g): %g\n", what, x, cpu.f[2]); } continue; } }
		if (half) r = (u32)r; memcpy(&d, &w, 8); int tiny = !half && d == d && fabs(d) < 1e-307, nan = !half && d != d; if (nan ? (r >> 52 & 2047) != 2047 : !tiny && r != w) { bad++; if (bad < 9) printf("native %d(%g, %g): %016llx, should be %016llx\n", what, x, y, (unsigned long long)r, (unsigned long long)w); }
		if (cpu.r[8] != 8001 || cpu.r[20] != 20000 || cpu.f[20] != 20) { bad++; printf("native %d: other registers have changed\n", what); }
	}
	for (int k = 0; k < 200; k++) {                 /* memcpy and memset */
		static u8 want[700]; seed = k * 991 + 3; rnd_(); int what = N_COPY + RN(2); u32 fn = PROG + 0x1000 + what * 64, *p = AT(PROG), to = DATA + 64 + RN(32), from = DATA + 1024 + RN(32), n = RN(5) ? RN(600) : 0, v = rnd_();
		native_add(fn, what); cpu_reset(); cpu.r[16] = 77; for (int i = 0; i < 2048; i++) M8(DATA + i) = i * 7 + k; for (int i = 0; i < 700; i++) want[i] = M8(DATA + i); for (u32 i = 0; i < n; i++) want[to - DATA + i] = what == N_COPY ? M8(from + i) : v;
		cpu.r[4] = to; cpu.r[5] = what == N_COPY ? from : v; cpu.r[6] = n; *p++ = 0x26100001; *p++ = 3u << 26 | (fn & 0x0FFFFFFF) >> 2; *p++ = 0; *p++ = 0x26100001; *p++ = 0x1000FFFF; *p++ = 0; cpu_forget(0, ~0u); cpu.pc = PROG; cpu.left = 40; cpu_go();
		if (memcmp(AT(DATA), want, 700) || cpu.r[2] != to || cpu.r[16] != 79) { if (bad++ < 9) printf("native %d: %u bytes from %08x to %08x\n", what, n, from, to); }
	}
	for (int k = 0; k < 4; k++) {                    /* a matrix: into another place, or into one of those it comes from */
		u32 *p = AT(PROG), fn = PROG + 0x8000, to = DATA + (k == 1 ? 128 : k == 2 ? 196 : 0); float *a = AT(DATA + 128), *b = AT(DATA + 196), want[16]; for (int i = 0; i < 16; i++) { a[i] = (i * 7 + k) % 11 - 4.5f; b[i] = (i * 5 + k) % 13 - 6.25f; }
		for (int i = 0; i < 16; i++) { want[i] = 0; for (int j = 0; j < 4; j++) want[i] += a[j * 4 + (i & 3)] * b[(i & 12) + j]; }
		native_add(fn, N_MATRIX); cpu_reset(); cpu.r[16] = 77; cpu.r[4] = to; cpu.r[5] = DATA + 128; cpu.r[6] = DATA + 196; *p++ = 0x26100001; *p++ = 3u << 26 | (fn & 0x0FFFFFFF) >> 2; *p++ = 0; *p++ = 0x26100001; *p++ = 0x1000FFFF; *p++ = 0; cpu_forget(0, ~0u); cpu.pc = PROG; cpu.left = 40; cpu_go();
		for (int i = 0; i < 16; i++) if (fabsf(((float *)AT(to))[i] - want[i]) > 1e-3f || cpu.r[16] != 79) { bad++; printf("matrix %d is wrong at %d\n", k, i); break; }
	}
	native_look(0, 0); cpu_forget(0, ~0u); printf("functions of our own: %d wrong\n", bad); return bad;
}
/* jit-sh4 -b EBOOT.PBP address...: what becomes of these blocks, see blocks.sh */
static int blocks_(int n, char **v) {
	extern const char *jit_dump; const void *jit_find(u32 pc); host_memory(); hle_init(); if (!jit_start()) return 1; kernel_reset(); if (load_program(v[2], &module)) fatal("%s", load_error); native_look(0, 0);
	for (int i = 3; i < n; i++) { static char name[32]; snprintf(name, sizeof name, "%s.sh4", v[i]); jit_dump = name; u32 a = strtoul(v[i], NULL, 16); jit_find(a); snprintf(name, sizeof name, "%s.mips", v[i]); FILE *f = fopen(name, "wb"); fwrite(AT(a), 4, 80, f); fclose(f); } return 0;
}
int main(int n, char **v) {
	if (n > 3 && !strcmp(v[1], "-b")) return blocks_(n, v);
	int count = n > 1 ? atoi(v[1]) : 1000, first = n > 2 ? atoi(v[2]) : 1, bad = 0; host_memory(); hle_init(); void (*inter)(void) = cpu_go; if (!jit_start()) return 1; extern const char *jit_dump; jit_dump = getenv("DUMP"); extern int jit_strict; jit_strict = 1; void (*jit)(void) = cpu_go; static Cpu a; static u32 ma[1024]; long total = 0;
	bad += natives(); M32(PROG + 0x8000) = 0x1000FFFF; M32(PROG + 0x8004) = 0;      /* b . */
	for (int k = first; k < first + count; k++) {
		vf_on = k & 1; seed = k * 7919 + 1; for (int i = 0; i < 8; i++) rnd_(); make(); cpu_forget(0, ~0u); int len = at - (u32 *)AT(PROG);
		fill(k); cpu.left = 6000; inter(); int nan = 0; a = cpu; memcpy(ma, AT(DATA), 4096); fill(k); cpu.left = 6000; jit(); total += len;
		int w = -1; for (int i = 0; i < 32; i++) if (cpu.r[i] != a.r[i]) { w = i; break; } if (w < 0) for (int i = 0; i < 32; i++) if (!same_f(cpu.f[i], a.f[i])) { w = 100 + i; break; } if (w < 0 && (cpu.lo != a.lo || cpu.hi != a.hi)) w = 200; if (w < 0) for (int i = 0; i < 128; i++) if (!same_f(cpu.v[i], a.v[i])) { w = 300 + i; break; } if (w < 0) for (int i = 0; i < 1024; i++) if (ma[i] != M32(DATA + i * 4)) { float x, y; memcpy(&x, &ma[i], 4); memcpy(&y, AT(DATA + i * 4), 4); if (!vf_on || !same_f(x, y)) { w = 1000 + i; break; } }
		if (w < 0 && cpu.pc != a.pc) w = 400; (void)nan;
		if (w >= 0 && getenv("WORDS")) { for (int i = 0; i < len; i++) printf("%08x ", M32(PROG + i * 4)); puts(""); }
		if (w >= 0) { bad++; printf("program %d (%d long): %d differs", k, len, w); if (w >= 1000) printf(": %08x, should be %08x", M32(DATA + (w - 1000) * 4), ma[w - 1000]); else if (w == 200) printf(": %08x %08x, should be %08x %08x", cpu.lo, cpu.hi, a.lo, a.hi); else if (w < 32) printf(": %08x, should be %08x", cpu.r[w], a.r[w]); else if (w >= 100 && w < 132) printf(": %g, should be %g", cpu.f[w - 100], a.f[w - 100]); else if (w >= 300 && w < 400) printf(": %g, should be %g", cpu.v[w - 300], a.v[w - 300]); printf(", pc %08x %08x\n", cpu.pc, a.pc); if (count == 1) for (int i = 0; i < len; i++) printf(".word 0x%08x\n", M32(PROG + i * 4)); if (bad > 20) break; }
	}
	printf("%d programs, %ld instructions, %d wrong\n", count, total, bad); jit_report(); return bad > 0;
}
