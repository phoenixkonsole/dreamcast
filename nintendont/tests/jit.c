/* Random programs, once by the interpreter and once by the recompiler: everything must be the same afterwards.
 *   make -C nintendont/tests sh4 && qemu-sh4 build/nintendont/jit-sh4 [FIRST [HOW MANY]]
 * (c) 2026 Pascal Papara. GPL v3 or later. */
#define NO_MAIN
#include "host.c"
static u32 seed; static u32 rnd(u32 n) { seed = seed * 1103515245 + 12345; return (seed >> 8) % n; }
static u32 code[4096]; static int nc;
static void put(u32 v) { code[nc++] = v; }
static int wide, calls, fp, fr, only, high;             /* high: registers around f15 and f16, which are not neighbours in memory */
static int src(void) { static const u8 r[] = { 0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 12, 16, 17, 25, 30 }; return r[rnd(sizeof r)]; }
static int dst(void) { static const u8 r[] = { 1, 2, 3, 4, 5, 6, 7, 8, 9, 12, 16, 17, 25, 30 }; return rnd(20) ? r[rnd(sizeof r)] : 0; }
static int base(void) { static const u8 r[] = { 20, 21, 29, 22 }; return r[rnd(4)]; }
static u32 imm(void) { switch (rnd(4)) { case 0: return rnd(256); case 1: return -(s32)rnd(130) & 0xFFFF; case 2: return rnd(4); default: return rnd(65536); } }
static int fr_(int d) { int r = rnd(d ? 6 : 8) * (d && !fr ? 2 : 1); return r + high; }
/* the functions that make whole numbers against the interpreter */
static int rounding(void) {
	extern u8 jit_near[], jit_up[], jit_down[], jit_round[]; int bad = 0; static const float k[] = { 0, .5f, 1, 1.5f, 2.5f, .49999997f, 8388607.5f, 8388608, 8388609, 2147483520.f, 2147483648.f, 1e20f, 1e-30f, 4194303.5f, 255.5f };
	for (int i = 0; i < 400000; i++) {
		union { u32 u; float f; } v; if (i < 30) v.f = i & 1 ? -k[i >> 1] : k[i >> 1]; else if (i & 1) v.f = ((s32)rnd(4096) - 2048) * .25f; else v.u = rnd(65536) << 16 | rnd(65536);
		if (v.f != v.f || (v.f && fabsf(v.f) < 1.2e-38f)) continue;
		int m = i / 30 & 3; for (int w = 0; w < 5; w++) {
			static const u8 fn[] = { 12, 14, 15, 36, 36 }; void *to = w == 0 ? jit_near : w == 1 ? jit_up : w == 2 ? jit_down : jit_round; s32 got;
			cpu.fcr31 = m;
			asm volatile("fmov %1,fr0\n\tmov #0,r0\n\tsts fpscr,r3\n\tlds r0,fpscr\n\tjsr @%2\n\tnop\n\tlds r3,fpscr\n\tsts fpul,%0" : "=r"(got) : "f"(v.f), "r"(to) : "r0", "r2", "r3", "pr", "t", "fpul", "fr0", "fr1", "fr2");
			double d = v.f, f = floor(d); int mode = fn[w] == 36 ? m : fn[w] - 12;
			double e = mode == 0 ? (d - f > .5 || (d - f == .5 && fmod(f, 2) != 0) ? f + 1 : f) : mode == 1 ? trunc(d) : mode == 2 ? ceil(d) : f;
			s32 want = e >= 2147483648.0 ? 0x7FFFFFFF : e < -2147483648.0 ? (s32)0x80000000 : (s32)e;
			if (got != want && bad++ < 5) printf("rounding %d of %.9g (%d): %d, not %d\n", fn[w], v.f, m, got, want);
		}
	}
	return bad;
}
static int products;
static void product(void) {                         /* of 64 bits, in all ways: with numbers of 32 bits or not, and somebody asks for the upper half or not */
	int s = src(), t = src();
	if (rnd(2)) put((rnd(2) ? 55u : 35u) << 26 | base() << 21 | s << 16 | (rnd(16) * 8)); if (rnd(2)) put(s << 21 | t << 16 | t << 11 | (rnd(2) ? 33 : 38)); if (rnd(4) == 0) put(s << 11 | s << 16 | rnd(32) << 6 | (rnd(2) ? 0 : 63));
	put(s << 21 | t << 16 | (28 + rnd(2))); if (rnd(4) == 0) put(rnd(2) ? dst() << 11 | 18 : 43u << 26 | base() << 21 | src() << 16 | rnd(16) * 4);
	if (rnd(4)) put(dst() << 11 | 18); if (rnd(3) == 0) put(dst() << 11 | 16); if (rnd(4) == 0) put(src() << 21 | src() << 16 | (24 + rnd(2)));
}
static void pairs(void) {                           /* four or eight bytes at any address, loaded or stored in two halves, one or two of them */
	int b = base(), l = rnd(2), t = l ? dst() : src(), u = l ? dst() : src(), n = rnd(3), o = (int)rnd(400) - 200, wide = !calls && rnd(2), far = wide ? 7 : 3, p = rnd(5) ? o + far + 1 : o + (int)rnd(4 * far) - 2 * far; u32 x = (wide ? l ? 26u : 44u : l ? 34u : 42u) << 26 | b << 21, y = wide ? x | 1u << 26 : x | 4u << 26;
	static const u8 other[] = { 35, 43, 55, 63, 26, 27, 44, 45 };
	put(x | t << 16 | (o & 0xFFFF)); if (n == 1) put(x | u << 16 | (p & 0xFFFF)); if (rnd(4) == 0) { int c = other[rnd(calls ? 2 : 8)];      /* upper halves are not kept over calls */ put((u32)c << 26 | base() << 21 | src() << 16 | rnd(16) * (c == 35 || c == 43 ? 4 : c > 50 ? 8 : 5)); } else if (rnd(4) == 0) put(src() << 21 | src() << 16 | dst() << 11 | 33);
	put(y | t << 16 | ((o + far) & 0xFFFF)); if (n == 1) put(y | u << 16 | ((p + far) & 0xFFFF)); if (n == 2) { put(x | u << 16 | (p & 0xFFFF)); put(y | u << 16 | ((p + far) & 0xFFFF)); }
}
static void rows(void) {                            /* a structure at any address is copied, perhaps with something else in it */
	int b = base(), e = base(), n = 1 + rnd(5), o = (int)rnd(200) - 100, p = (int)rnd(200) - 100, r[5]; for (int i = 0; i < n; i++) r[i] = rnd(6) ? 2 + rnd(6) : dst();
	for (int i = 0; i < n; i++) { put(34u << 26 | b << 21 | r[i] << 16 | ((o + 4 * i) & 0xFFFF)); put(38u << 26 | b << 21 | r[i] << 16 | ((o + 4 * i + 3) & 0xFFFF)); }
	if (rnd(3) == 0) put(33u << 26 | b << 21 | dst() << 16 | (rnd(32) * 2));
	for (int i = 0; i < n; i++) { int t = rnd(9) ? r[i] : 0; put(42u << 26 | e << 21 | t << 16 | ((p + 4 * i) & 0xFFFF)); put(46u << 26 | e << 21 | t << 16 | ((p + 4 * i + 3) & 0xFFFF)); }
}
static void plain(void) {
	if (rnd(40) == 0) { rows(); return; }
	if (rnd(24) == 0) { pairs(); return; }
	if (rnd(24) == 0) {                             /* as after a division: a likely jump to what comes next, over a break that never happens */
		int r, m = dst(); do r = dst(); while (!r || r == m); put(13u << 26 | r << 21 | r << 16 | 1); if (!calls && rnd(3) == 0) put(m << 11 | 18); else put(9u << 26 | src() << 21 | (r == 8 ? 9 : 8) << 16 | imm()); put((rnd(2) ? 20u << 26 : 21u << 26 | r << 16) | r << 21 | 1); put(7 << 16 | 13); return;
	}
	if (products && rnd(3) == 0) { product(); return; }
	int s = src(), t = src(), d = dst(), k = rnd(100);
	if (fp && k < 45) {
		static const u8 one[] = { 0, 1, 2, 0, 1, 2, 3, 5, 6, 7, 33, 60, 50, 62, 12, 14, 15, 36, 36 }, two[] = { 0, 1, 2, 3, 4, 5, 6, 7, 32, 13, 60, 50, 62 };
		int dd = rnd(4) == 0; static const u8 split[] = { 16, 17 };
		if (rnd(8) == 0) {                      /* a row of them, as for a matrix */
			int n = rnd(6) + 3, f = rnd(9 - n) + high, b = base(), at = (rnd(40) - 20) * 4, load = rnd(3); for (int i = 0; i < n; i++) put((load ? 49u : 57u) << 26 | b << 21 | (f + i) << 16 | ((at + i * 4) & 0xFFFF));
			return;
		}
		if (k < 30) { int f = dd ? two[rnd(sizeof two)] : one[rnd(sizeof one)], out = f == 33 ? 1 : f == 32 || f == 13 ? 0 : dd; put(17u << 26 | split[dd] << 21 | fr_(dd) << 16 | fr_(dd) << 11 | (f < 48 ? fr_(out) << 6 : 0) | f); }
		else if (k < 33) put(17u << 26 | 0 << 21 | d << 16 | fr_(0) << 11);
		else if (k < 36) put(17u << 26 | 4 << 21 | src() << 16 | fr_(0) << 11);
		else if (k < 37 && rnd(2)) put(17u << 26 | (rnd(2) ? 2u << 21 | d << 16 : 6u << 21 | src() << 16) | 31 << 11);
		else if (k < 38) put(17u << 26 | 20 << 21 | fr_(0) << 11 | (k & 1 ? fr_(0) << 6 | 32 : fr_(1) << 6 | 33));
		else if (k < 42) put((rnd(2) ? 49u : 57u) << 26 | base() << 21 | fr_(0) << 16 | (rnd(64) - 32) * 4 % 65536 & 0xFFFF);
		else put((rnd(2) ? 53u : 61u) << 26 | base() << 21 | fr_(1) << 16 | ((rnd(32) - 16) * 8 & 0xFFFF));
		return;
	}
	if (k < 30) { static const u8 f[] = { 33, 35, 36, 37, 38, 39, 42, 43, 0, 2, 3, 4, 6, 7, 33, 35, 37 }; int x = f[rnd(sizeof f)]; put((x < 4 ? 0 : s << 21) | t << 16 | d << 11 | (x < 4 ? rnd(32) << 6 : 0) | x); }
	else if (k < 50) { static const u8 f[] = { 9, 9, 9, 10, 11, 12, 13, 14, 15 }; int x = f[rnd(sizeof f)]; put((u32)x << 26 | (x == 15 ? 0 : s << 21) | d << 16 | imm()); }
	else if (k < 58) { static const u8 f[] = { 24, 25, 24, 26, 27 }; put(s << 21 | t << 16 | f[rnd(5)]); if (rnd(3)) put(dst() << 11 | 18); if (rnd(2)) put(dst() << 11 | 16); }
	else if (k < 60 && !calls) put(d << 11 | (rnd(2) ? 16 : 18));
	else if (k < 80) { static const u8 op[] = { 32, 36, 33, 37, 35, 35, 35, 40, 41, 43, 43, 34, 38, 42, 46 }, al[] = { 0, 0, 1, 1, 2, 2, 2, 0, 1, 2, 2, 0, 0, 0, 0 }; int x = rnd(sizeof op); int big = rnd(6) == 0; s32 o = big ? (s32)rnd(4096) - 2048 : (s32)rnd(200) - 100; o = o & ~((1 << al[x]) - 1); put((u32)op[x] << 26 | base() << 21 | (op[x] < 40 ? dst() : src()) << 16 | (o & 0xFFFF)); }
	else if (wide && k < 98) {
		int x = rnd(12);
		if (x < 3) { static const u8 f[] = { 45, 47, 45 }; put(s << 21 | t << 16 | d << 11 | f[x]); }
		else if (x < 5) { static const u8 f[] = { 56, 58, 59, 60, 62, 63 }; put(t << 16 | d << 11 | rnd(32) << 6 | f[rnd(6)]); }
		else if (x == 5) put(25u << 26 | s << 21 | d << 16 | imm());
		else if (x < 9) put(55u << 26 | base() << 21 | d << 16 | ((rnd(32) - 16) * 8 & 0xFFFF));
		else if (x < 11) put(63u << 26 | base() << 21 | s << 16 | ((rnd(32) - 16) * 8 & 0xFFFF));
		else if (!rnd(5)) { int up = rnd(2); put(17u << 26 | (up ? 5 : 1) << 21 | (up ? s : d) << 16 | rnd(16) << 12); }
		else { static const u8 f[] = { 28, 29, 28, 29, 20, 22, 23, 30, 31 }; int y = f[rnd(9)]; put(s << 21 | t << 16 | (y < 28 ? d << 11 : 0) | y); if (y >= 28 && rnd(2)) put(d << 11 | 18); if (y >= 28 && rnd(3) == 0) put(dst() << 11 | 16); }
	} else if (k == 99) {                           /* the data cache, and the registers for the TLB */
		static const u8 c[] = { 1, 5, 25, 21 }, r[] = { 0, 2, 3, 5, 10 };
		if (d && rnd(4) == 0) { put(9u << 26 | 1 << 16 | 0xFFFE); put(16u << 26 | d << 16 | 12 << 11); put(d << 21 | 1 << 16 | d << 11 | 36); put(16u << 26 | 4 << 21 | d << 16 | 12 << 11); if (rnd(2)) { put(13u << 26 | d << 21 | d << 16 | 1); put(16u << 26 | 4 << 21 | d << 16 | 12 << 11); } }
		else if (rnd(3) == 0) put(47u << 26 | base() << 21 | c[rnd(4)] << 16 | rnd(16) * 4); else if (rnd(2)) put(16u << 26 | 4 << 21 | s << 16 | r[rnd(5)] << 11); else put(16u << 26 | d << 16 | r[rnd(5)] << 11);
	} else put(35u << 26 | base() << 21 | d << 16 | rnd(16) * 4);
}
static u32 slot_(void) { int n = nc; do { nc = n; plain(); } while (nc != n + 1); u32 v = code[n]; nc = n; return v; }
static void branch(int over) {                      /* over the next instructions */
	int k = rnd(8), s = src(), t = rnd(2) ? 0 : src(); u32 op;
	if (rnd(3) == 0) { op = (rnd(2) ? 42 : 43) | src() << 21 | src() << 16 | 1 << 11; put(op); s = 1; t = 0; k = rnd(2); }
	else if (fp && rnd(3) == 0) { static const u8 c[] = { 50, 60, 62, 52 }; put(17u << 26 | 16 << 21 | fr_(0) << 16 | fr_(0) << 11 | c[rnd(4)]); if (rnd(2)) plain(); op = 17u << 26 | 8 << 21 | rnd(4) << 16; put(op | (over + 1)); put(slot_()); return; }
	int l = rnd(4) == 0 ? 16 : 0;
	if (k < 2) op = (u32)(4 + k + l) << 26 | s << 21 | t << 16; else if (k < 4) op = (u32)(4 + k + l) << 26 | s << 21; else if (k < 6) op = 1u << 26 | s << 21 | (k - 4 + (l ? 2 : 0)) << 16; else op = 5u << 26 | s << 21 | t << 16;
	put(op | (over + 1)); put(rnd(3) ? slot_() : 0);
}
static void body(int n, int depth) {
	for (int i = 0; i < n; i++) {
		int k = rnd(12);
		if (k < 8 || depth > 2) plain();
		else if (k < 10) { int at = nc; branch(0); int b = nc - 2; if (rnd(4)) body(rnd(5) + 1, depth + 1);      /* or none: a likely one is only for what is behind it */
		 if (rnd(4) == 0) { put(4u << 26 | 1); put(slot_()); if (code[nc - 1]) { } } code[b] = (code[b] & 0xFFFF0000) | (nc - b - 1); (void)at; }
		else if (k == 11 && depth == 0 && rnd(3) == 0) {     /* the data cache is cleaned: from 24 to 25 */
			put(15u << 26 | 24 << 16 | 0x8010); put(9u << 26 | 24 << 21 | 25 << 16 | rnd(rnd(2) ? 0x7000 : 100)); put(9u << 26 | 24 << 21 | 24 << 16 | rnd(100));
			put(4u << 26 | 1); put(0);              /* a block begins here */
			put(47u << 26 | 24 << 21 | (rnd(2) ? 1 : 25) << 16); put(24u << 21 | 25 << 16 | 1 << 11 | 43); put(5u << 26 | 1 << 21 | 0xFFFD); put(9u << 26 | 24 << 21 | 24 << 16 | 16);
		}
		else if (k == 10 && depth == 0) {           /* a loop, counted in 23 */
			put(9u << 26 | 23 << 16 | (rnd(5) + 1)); int top = nc; int m = rnd(6) + 1; for (int j = 0; j < m; j++) if (rnd(6) || only) plain(); else body(1, 1);
			if (rnd(2)) { put(9u << 26 | 23 << 21 | 23 << 16 | 0xFFFF); u32 s = slot_(); put((rnd(3) ? 5u : 21u) << 26 | 23 << 21 | ((top - nc - 1) & 0xFFFF)); put(s); } else { put((rnd(2) ? 7u : 23u) << 26 | 23 << 21 | ((top - nc - 1) & 0xFFFF)); put(9u << 26 | 23 << 21 | 23 << 16 | 0xFFFF); }
		} else if (calls && depth == 0) { put(3u << 26 | (0x1000 + rnd(3) * 0x400) >> 2); put(slot_()); }
		else plain();
	}
}
#define START 0x2000
static u8 before[0x10000], one[0x10000]; static Cpu c0, c1; static void (*the_jit)(void);
void jit_table_set(void); extern u32 jit_scratch;
static int quiet;
#define P if (!quiet) printf
static int compare(int n, int slow);
void jit_slow_set(int v);
static int both(int n) { return compare(n, 0) || compare(n, 255); }     /* accesses to devices by exceptions, and all accesses by calls */
static void devices(void) { for (int i = 0; i < 16; i++) mem_write(0xA3F00000 + i * 4, 0, 2); }
static int compare(int n, int slow) {
	int e = 0; devices();
	cpu = c0; memcpy(rdram, before, sizeof before); for (int i = 0; i < 1024; i++) spmem[i] = i * 0x1234567; jit_table_set(); cpu_interpret(1 << 30); c1 = cpu; memcpy(one, rdram, sizeof one); static u32 dm[1024]; memcpy(dm, spmem, 4096);
	devices(); cpu = c0; memcpy(rdram, before, sizeof before); for (int i = 0; i < 1024; i++) spmem[i] = i * 0x1234567; jit_table_set(); cpu_forget(0, 0x10000); jit_slow_set(slow);
	for (int k = 0; k < 1000 && now() < 1000000; k++) { cpu.left = 1000000 - (s32)now(); cpu.due = 1000000; the_jit(); }      /* it comes back early when a block had to go */
	
	for (int i = 1; i < 32; i++) { u32 h = cpu.wide ? cpu.hi[i] : (u32)((s32)cpu.lo[i] >> 31); if (cpu.lo[i] != c1.lo[i] || (!calls && h != c1.hi[i])) { P("%d: r%d is %08x_%08x and not %08x_%08x (before %08x)\n", n, i, h, cpu.lo[i], c1.hi[i], c1.lo[i], c0.lo[i]); e = 1; } }
	for (int i = 0; i < 32; i++) for (int k = 0; k < 2; k++) if (FPR(cpu, i).w[k] != FPR(c1, i).w[k]) { P("%d: f%d.%d is %08x and not %08x (before %08x)\n", n, i, k, FPR(cpu, i).w[k], FPR(c1, i).w[k], FPR(c0, i).w[k]); e = 1; }
	if (cpu.pc != c1.pc) { P("%d: pc %08x and not %08x\n", n, cpu.pc, c1.pc); e = 1; }
	for (int i = 0; i < 0x10000; i += 4) if (*(u32 *)(one + i) != RAM32(i)) { P("%d: memory %x is %08x and not %08x (before %08x)\n", n, i, RAM32(i), *(u32 *)(one + i), *(u32 *)(before + i)); e = 1; P("r1 %08x r21 %08x pc %x left %d blocks %u; seen at 1000..: %08x, 3000..: %08x, faults %u\n", c0.lo[1], c0.lo[21], c0.pc, cpu.left, jit_stats.blocks, *(u32 *)(0x10000000 + i), *(u32 *)(0x30000000 + i), jit_stats.faults); break; }
	for (int i = 0; i < 1024; i++) if (dm[i] != spmem[i]) { P("%d: dmem %x is %08x and not %08x (before %08x)\n", n, i * 4, spmem[i], dm[i], i * 0x1234567); e = 1; break; }
	return e;
}
static void small(int n) {                          /* takes away what the fault does not need */
	quiet = 1; for (int round = 0; round < 3; round++) for (int k = 0; k < nc - 2 + 0x300; k++) { u32 *p = (u32 *)(before + (k < nc - 2 ? START + k * 4 : 0x1000 + (k - nc + 2) * 4)), v = *p; if (!v || v == (31 << 21 | 8)) continue; *p = 0; if (!both(n)) *p = v; }
	quiet = 0; puts("small:"); both(n); for (int i = 0; i < nc; i++) code[i] = RAM32(START + i * 4);
}
/* With a third argument: two of the registers for addresses go through the TLB, by pages that lie in another order and perhaps 1 MB apart */
static void mapped(int n) {
	static const u32 at[4] = { 0x70008000, 0x7F108000, 0x00408000, 0xC0008000 }; const u32 keep[3] = { cpu.cop0[2], cpu.cop0[3], cpu.cop0[5] }, hi = cpu.cop0[C0_HI]; const u32 v = at[n % 4];
	for (int i = 0; i < 2; i++) { cpu.cop0[C0_HI] = v + i * 0x2000; cpu.cop0[2] = (8 + i * 2) << 6 | 7; cpu.cop0[3] = (9 + i * 2) << 6 | 7; cpu.cop0[5] = 0; tlb_write(i); }
	cpu.cop0[2] = keep[0]; cpu.cop0[3] = keep[1]; cpu.cop0[5] = keep[2]; cpu.cop0[C0_HI] = hi;
	cpu.lo[20] = v + 0x1000; cpu.hi[20] = (s32)v >> 31; if (n % 4) { cpu.lo[22] = v + (n % 3 ? 0x1040 : 0x1FC0); cpu.hi[22] = (s32)v >> 31; }
}
#ifdef __SH4__
/* the quick divisions alone: small numbers and the limits of 16 bits, by everything */
static int divisions(void) {
	extern u8 jit_sdiv[], jit_udiv[]; int bad = 0;
	for (int i = 0; i < 1500000; i++) {
		u32 a = rnd(65536) * (rnd(3) ? 1 : 2) - (rnd(2) ? 0 : 65536), b = rnd(4) ? rnd(rnd(3) ? 300 : 65536) : rnd(65536) << 16 | rnd(65536); int z = rnd(16);
		if (z == 0) a = 65534 + rnd(4); else if (z == 1) a = -65538 + rnd(4); else if (z == 2) a = b * rnd(300); else if (z == 3) a = b * rnd(300) - 1; else if (z == 4) b = 0x80000000u + rnd(2); if (rnd(2)) b = -b;
		for (int u = 0; u < 2; u++) {
			u32 q, r, lo, hi; if (!b) { q = u || (s32)a >= 0 ? ~0u : 1; r = a; } else if (u) { q = a / b; r = a % b; } else if (b == ~0u) { q = -a; r = 0; } else { q = (s32)a / (s32)b; r = (s32)a % (s32)b; }
			register u32 x asm("r2") = a, y asm("r0") = b, f asm("r1") = (u32)(u ? jit_udiv : jit_sdiv), old;
			asm volatile("sts fpscr,%5\n\tmov #0,r3\n\tlds r3,fpscr\n\tjsr @%4\n\tnop\n\tlds %5,fpscr\n\tsts macl,%0\n\tsts mach,%1" : "=&r"(lo), "=&r"(hi), "+r"(x), "+r"(y), "+r"(f), "=&r"(old) : : "r3", "r4", "r5", "r6", "r7", "r12", "pr", "macl", "mach", "fpul", "fr0", "fr1", "t", "memory");
			if (lo != q || hi != r) { if (bad++ < 5) P("%08x / %08x, %d: %08x %08x and not %08x %08x\n", a, b, u, lo, hi, q, r); }
		}
	}
	P("divisions: %d wrong\n", bad); return bad;
}
#endif
/* Loops that wait are left out, and those that only look like it are not. r1 points to data: a flag, a counter, random numbers */
#define I(c, s, t, n) ((u32)(c) << 26 | (s) << 21 | (t) << 16 | ((n) & 0xFFFF))
#define R(s, t, d, f) ((s) << 21 | (t) << 16 | (d) << 11 | (f))
static int waiting(void) {
	extern int jit_wait(u32); int bad = 0;
	enum { LW = 35, SW = 43, SH = 41, LHU = 37, BEQ = 4, BNE = 5, ADDIU = 9, SLTIU = 11, ANDI = 12 };
#define RANDOM I(LW, 1, 2, 8), I(13, 0, 3, 20077), R(2, 3, 0, 25), R(0, 0, 2, 18), I(ADDIU, 2, 2, 12345), I(SW, 1, 2, 8)
#define AKI I(LW, 1, 4, 8), R(0, 4, 14, 2 << 6), I(ADDIU, 14, 15, 2), I(ADDIU, 14, 24, 3), R(15, 24, 0, 25), R(0, 0, 5, 18), R(0, 5, 2, 2 << 6 | 2), I(SW, 1, 2, 8)
	static const struct { const char *what; int yes, counts; u32 first, code[16], back; } t[] = {
		{ "a flag", 1, 0, 5, { I(LW, 1, 2, 0), I(BEQ, 2, 0, -2), 0 } },
		{ "a flag, and it counts", 1, 1, 5, { I(LW, 1, 3, 4), I(ADDIU, 3, 3, 1), I(SW, 1, 3, 4), I(LW, 1, 2, 0), I(BEQ, 2, 0, -5), 0 } },
		{ "counts to a limit", 0, 0, 5, { I(LW, 1, 3, 4), I(ADDIU, 3, 3, 1), I(SW, 1, 3, 4), I(SLTIU, 3, 2, 1000), I(BNE, 2, 0, -5), 0 } },
		{ "counts to a limit that is read again", 0, 0, 5, { I(LW, 1, 3, 4), I(ADDIU, 3, 3, 1), I(SW, 1, 3, 4), I(LHU, 1, 3, 6), I(SLTIU, 3, 2, 1000), I(BNE, 2, 0, -6), 0 } },
		{ "counts where the number points to", 0, 0, 0x80003000, { I(LW, 1, 3, 4), I(ADDIU, 3, 3, 1), I(SW, 1, 3, 4), I(LW, 3, 2, 3), I(BEQ, 0, 0, -5), 0 } },
		{ "a counter of two words", 1, 1, 5, { I(LW, 1, 3, 4), I(LW, 1, 4, 12), I(ADDIU, 3, 3, 1), I(SLTIU, 3, 2, 1), R(4, 2, 5, 33), I(SW, 1, 5, 12), I(BEQ, 0, 0, -7), I(SW, 1, 3, 4) } },
		{ "a counter of two words, soon full", 0, 0, 0xFFFFFFF0, { I(LW, 1, 3, 4), I(LW, 1, 4, 12), I(ADDIU, 3, 3, 1), I(SLTIU, 3, 2, 1), R(4, 2, 5, 33), I(SW, 1, 5, 12), I(BEQ, 0, 0, -7), I(SW, 1, 3, 4) } },
		{ "random numbers", 1, 0, 5, { RANDOM, I(LW, 1, 5, 0), I(BEQ, 5, 0, -8), 0 } },
		{ "random numbers, and they count", 0, 0, 5, { RANDOM, I(ANDI, 2, 5, 64), I(BEQ, 5, 0, -8), 0 } },
		{ "random numbers, and the one before counts", 0, 0, 5, { R(2, 0, 6, 33), RANDOM, I(ANDI, 6, 5, 64), I(BEQ, 5, 0, -9), 0 } },
		{ "other random numbers", 1, 0, 5, { AKI, I(BEQ, 0, 0, -9), 0 } },
		{ "other random numbers, and they count", 0, 0, 5, { AKI, I(ANDI, 5, 5, 64), I(BEQ, 5, 0, -10), 0 } },
		{ "for ever, a register counts", 1, 0, 5, { I(BEQ, 0, 0, -1), I(ADDIU, 4, 4, 1) } },
		{ "a register counts to a limit", 0, 0, 5, { I(ADDIU, 4, 4, 1), I(BNE, 4, 7, -2), 0 } },
		{ "for ever, and it fills memory", 0, 0, 5, { I(ADDIU, 4, 4, 4), I(SW, 4, 4, 0), I(BEQ, 0, 0, -3), 0 } },
		{ "a function that is done twice", 0, 0, 5, { I(LW, 7, 5, 0), R(31, 0, 0, 8), 0, I(3, 0, 0, 0x1000 >> 2), 0, I(SW, 1, 7, 4), I(BEQ, 0, 0, -1), 0 }, 12 },
		{ "a function for ever", 1, 0, 5, { I(LW, 1, 5, 0), R(31, 0, 0, 8), 0, I(3, 0, 0, 0x1000 >> 2), 0, I(BEQ, 0, 0, -3), 0 }, 20 },
		{ "writes the same half", 1, 0, 5, { I(LW, 1, 2, 0), I(SH, 1, 2, 16), I(LHU, 1, 3, 16), I(BEQ, 3, 0, -4), 0 } },
		{ "writes another half", 0, 0, 5, { I(LHU, 1, 3, 16), I(ADDIU, 3, 3, 1), I(SH, 1, 3, 16), I(LW, 1, 2, 0), I(BEQ, 2, 0, -5), 0 } },
	};
	for (int i = 0; i < (int)(sizeof t / sizeof *t); i++) {
		const u32 top = 0x80001000 + i * 0x104; for (int k = 0; k < 16; k++) RAM32((top & 0x7FFFFF) + k * 4) = t[i].code[k] >> 26 == 3 ? 3u << 26 | (top & 0x0FFFFFFF) >> 2 : t[i].code[k];
		memset(&cpu, 0, sizeof cpu); cpu.left = 20000; cpu.due = 20000; for (int k = 2; k < 32; k++) cpu.lo[k] = 0; cpu.lo[1] = 0x80002000; cpu.lo[4] = 0x80004000; cpu.lo[7] = 0x80004800; cpu.lo[31] = top + t[i].back; cpu.cop0[C0_STATUS] = ST_CU1; jit_table_set();
		for (int k = 0; k < 8; k++) RAM32(0x2000 + k * 4) = 0; RAM32(0x2004) = t[i].first; RAM32(0x2008) = 77;
		const int yes = jit_wait(top); const u32 n = RAM32(0x2004) - t[i].first;
		if (yes != t[i].yes || (t[i].counts ? n < 500 || n > 10000 : n != 0) || (yes && cpu.left)) { P("waiting, %s: %d, counted %u\n", t[i].what, yes, n); bad++; }
	}
	P("waiting: %d wrong\n", bad); return bad;
}
#undef I
#undef R
int main(int argc, char **argv) { jit_scratch = 0;
	int first = argc > 1 ? atoi(argv[1]) : 1, many = argc > 2 ? atoi(argv[2]) : 2000, bad = 0; talk = 0;
	if (!jit_start()) fatal("no memory"); the_jit = cpu_go;
	if (first == 1 && (rounding() || waiting())) return 1;
#ifdef __SH4__
	if (first == 1 && divisions()) return 1;
#endif
	for (int n = first; n < first + many && bad < 5; n++) {
		seed = n * 7919u; rnd(2); wide = n % 3 == 0; calls = n % 3 == 1; fp = n % 5 == 0; fr = n % 2; only = rnd(2); high = n / 10 % 2 * 12; products = wide && n % 5 == 1;
		memset(&cpu, 0, sizeof cpu); cpu.due = 1000000; cpu.left = 1000000; cpu.cop0[C0_STATUS] = ST_CU1 | (fr ? ST_FR : 0);
		for (int i = 0; i < 0x10000; i += 4) RAM32(i) = rnd(3) ? rnd(65536) << 16 | rnd(65536) : rnd(100);
		for (int i = 0x8000; i < 0xC000; i += 4) if (fp && rnd(3)) { union { float f; u32 u; } x = { .f = (float)rnd(20000) / 16 - 600 }; RAM32(i) = x.u; }
		nc = 0;
		for (int f = 0; f < 3; f++) { int k = nc; body(rnd(12) + 1, 1); put(31 << 21 | 8); put(slot_()); for (int i = k; i < nc; i++) RAM32(0x1000 + f * 0x400 + (i - k) * 4) = code[i]; if (nc - k > 256) fatal("long"); nc = 0; }
		body(rnd(30) + 3, 0); put(0x1000FFFF); put(0); if (nc * 4 > 0x5000) continue;
		memcpy(rdram + START, code, nc * 4);
		for (int i = 1; i < 32; i++) { u32 v = rnd(4) ? rnd(65536) << 16 | rnd(65536) : rnd(10); cpu.lo[i] = v; cpu.hi[i] = wide && n % 2 ? rnd(65536) << 16 | rnd(65536) : (u32)((s32)v >> 31); FPR(cpu, i).s = (float)rnd(20000) / 16 - 600; }
		cpu.lo[20] = 0x80009000; cpu.lo[21] = 0xA0009800; cpu.lo[22] = n % 4 == 0 ? 0xA4000400 : 0x80009040; cpu.lo[29] = 0x8000A000; cpu.hi[20] = cpu.hi[21] = cpu.hi[22] = cpu.hi[29] = ~0u;
		if (argc > 3) mapped(n);
		cpu.wide = wide && n % 2; jit_table_set();
		cpu.pc = 0x80000000 + START; cpu.npc = cpu.pc + 4; c0 = cpu; memcpy(before, rdram, sizeof before);
		int e = both(n);
		if (e) { bad++; if (many <= 2) { if (many == 1) small(n); FILE *f = fopen("prog.bin", "wb"); for (int i = 0; i < nc; i++) { u32 v = __builtin_bswap32(code[i]); fwrite(&v, 4, 1, f); } fclose(f); f = fopen("host.bin", "wb"); extern u16 *jit_dump(int *); int l; u16 *p = jit_dump(&l); fwrite(p, 2, l, f); fclose(f); f = fopen("funcs.bin", "wb"); for (int i = 0; i < 0xC00; i += 4) { u32 v = __builtin_bswap32(RAM32(0x1000 + i)); fwrite(&v, 4, 1, f); } fclose(f); printf("wide %d calls %d fp %d fr %d\n", wide, calls, fp, fr); } }
	}
	printf("%s: %d to %d\n", bad ? "FAILED" : "all the same", first, first + many - 1); return bad != 0;
}
