/* rspjit.c against rsp.c: programs of random instructions with random contents, the same afterwards?      rsp-sh4 first count
 * (c) 2026 Pascal Papara. GPL v3 or later. */
#define NO_MAIN
#include "host.c"
#include "../sys/rsp.h"
int rsp_go(int many);
static u32 seed; static u32 rnd(void) { seed ^= seed << 13; seed ^= seed >> 17; return seed ^= seed << 5; }
static u32 pick(const u8 *l, int n) { return l[rnd() % n]; }
static int few; static u32 vreg(void) { if (!(rnd() & 63)) few = rnd() & 31; return rnd() & 3 ? (few + rnd() % 6) & 31 : rnd() & 31; }
static u32 random_op(int kind) {
	static const u8 mul[] = { 0, 4, 5, 6, 7, 8, 12, 13, 14, 15 }, oth[] = { 16, 17, 19, 20, 21, 29, 32, 33, 34, 35, 36, 37, 38, 39, 40, 41, 42, 43, 44, 45, 51, 48, 49, 50, 52, 53, 54, 1, 9, 2, 10, 3, 11, 55, 18 }, imms[] = { 8, 9, 10, 11, 12, 13, 14, 15 }, mems[] = { 32, 33, 35, 36, 37, 39, 40, 41, 43 }, spec[] = { 0, 2, 3, 4, 6, 7, 32, 33, 34, 35, 36, 37, 38, 39, 42, 43 };
	u32 e = rnd() & 1 ? 8 + (rnd() & 7) : rnd() & 1 ? 0 : rnd() & 7;
	if (kind < 40) return 0x4A000000 | e << 21 | vreg() << 16 | vreg() << 11 | vreg() << 6 | pick(mul, sizeof mul);
	if (kind < 65) { u32 f = pick(oth, sizeof oth); if (f == 29) e = 8 + rnd() % 3; return 0x4A000000 | e << 21 | vreg() << 16 | vreg() << 11 | vreg() << 6 | f; }
	if (kind < 77) { int k = rnd() % 12, el = rnd() & 3 ? (rnd() & 15) >> k << k & 15 : rnd() & 15; return (rnd() & 1 ? 50u : 58u) << 26 | (rnd() % 12) << 21 | vreg() << 16 | k << 11 | el << 7 | (rnd() & 127); }
	if (kind < 80) return 18u << 26 | (rnd() % 4 * 2) << 21 | (rnd() % 12) << 16 | (rnd() & 31) << 11 | (rnd() & 15) << 7;
	if (kind < 86) return (u32)pick(mems, sizeof mems) << 26 | (rnd() % 12) << 21 | (rnd() % 12) << 16 | (rnd() & 0xFFFF);
	if (kind < 93) return (u32)pick(imms, sizeof imms) << 26 | (rnd() % 12) << 21 | (rnd() % 12) << 16 | (rnd() & 0xFFFF);
	return (rnd() % 12) << 21 | (rnd() % 12) << 16 | (rnd() % 12) << 11 | (rnd() & 31) << 6 | pick(spec, sizeof spec);
}
static u32 value(void) { static const u16 odd[] = { 0, 1, 0x7FFF, 0x8000, 0xFFFF, 0x8001, 2, 0x4000 }; u32 a = rnd() & 3 ? rnd() & 0xFFFF : odd[rnd() & 7], b = rnd() & 3 ? rnd() & 0xFFFF : odd[rnd() & 7]; return a << 16 | b; }
static int differs(const u32 *mem, const Rsp *start, int t, int loud) {
	static Rsp b; rsp = *start; memcpy(spmem, mem, 8192); sp.status = 0; rsp_interpret(1000); b = rsp; static u32 m2[1024]; memcpy(m2, spmem, 4096);
		rsp = *start; memcpy(spmem, mem, 8192); sp.status = 0; rsp_new = 1; rsp_go(1000);
		int w = 0; for (int i = 0; i < 32 && !w; i++) if (rsp.r[i] != b.r[i]) { if (loud) printf("%d: r%d %08x and not %08x\n", t, i, rsp.r[i], b.r[i]); w = 1; }
		for (int i = 0; i < 256 && !w; i++) if (rsp.v[i >> 3].u[i & 7] != b.v[i >> 3].u[i & 7]) { if (loud) printf("%d: v%d.%d %04x and not %04x\n", t, i >> 3, i & 7, rsp.v[i >> 3].u[i & 7], b.v[i >> 3].u[i & 7]); w = 1; }
		for (int i = 0; i < 1024 && !w; i++) if (spmem[i] != m2[i]) { if (loud) printf("%d: memory %03x: %08x and not %08x\n", t, i * 4, spmem[i], m2[i]); w = 1; }
		if (!w && memcmp(rsp.al, b.al, 48)) { if (loud) printf("%d: accumulator\n", t); w = 1; } if (!w && memcmp(rsp.co, b.co, 40)) { if (loud) printf("%d: flags\n", t); w = 1; } if (!w && rsp.pc != b.pc) { if (loud) printf("%d: pc %x and not %x\n", t, rsp.pc, b.pc); w = 1; }
		return w;
}
int main(int argc, char **argv) {
	int first = atoi(argv[1]), count = atoi(argv[2]), bad = 0, size = argc > 3 ? atoi(argv[3]) : 40; rdram_size = 4 << 20; rdram = calloc(1, rdram_size); rsp_init(); talk = 0; if (argc > 4) rsp_jit_off = atoi(argv[4]);
	for (int t = first; t < first + count; t++) {
		seed = t * 0x9E3779B1u | 1; few = 0; for (int i = 0; i < 8; i++) rnd(); int mode = rnd() % 4, n = 4 + rnd() % size;
		static u32 mem[2048]; static Rsp a; for (int i = 0; i < 1024; i++) mem[i] = value(); memset(mem + 1024, 0, 4096);
		for (int i = 0; i < n; i++) {
			u32 op = random_op(mode == 0 ? rnd() % 40 : mode == 1 ? rnd() % 65 : rnd() % 100);
			if (mode == 3 && !(rnd() & 7) && i < n - 2) { int to = 1 + rnd() % (n - i); static const u8 br[] = { 4, 5, 6, 7, 1, 1, 2, 3 }; int k = pick(br, 8); op = k == 2 || k == 3 ? (u32)k << 26 | (i + 1 + to) : (u32)k << 26 | (rnd() % 12) << 21 | (k == 1 ? rnd() & 1 : k < 6 ? rnd() % 12 : 0) << 16 | to; }
			mem[1024 + i] = op;
		}
		for (int i = 0; i < 4; i++) mem[1024 + n + i] = 13;
		memset(&rsp, 0, sizeof rsp); for (int i = 1; i < 32; i++) rsp.r[i] = rnd() & 1 ? value() : (rnd() & 0xFF8); for (int i = 0; i < 32; i++) for (int k = 0; k < 4; k++) rsp.v[i].w[k] = value();
		for (int i = 0; i < 8; i++) { rsp.al[i] = value(); rsp.ah[i] = value(); int z = rnd() & 1; rsp.co[i] = rnd() & z; rsp.ne[i] = rnd() & z; rsp.cl[i] = rnd() & 1; rsp.ch[i] = rnd() & 1; rsp.ce[i] = rnd() & 1; }
		if (rnd() & 1) memset(rsp.co, 0, 16);
		rsp.npc = 4; a = rsp; int w = differs(mem, &a, t, 1); if (w && !bad) for (int i = 0; i < n; i++) { u32 o = mem[1024 + i]; mem[1024 + i] = 0; if (!differs(mem, &a, t, 0)) mem[1024 + i] = o; }     /* only what matters is left */
		if (w && !bad) differs(mem, &a, t, 1);
		if (w && ++bad == 1) for (int i = 0; i < n; i++) { u32 o = mem[1024 + i]; if (!o) continue; if (o >> 25 == 0x25) printf("  %03x vec %2d d%d s%d t%d e%d\n", i * 4, o & 63, o >> 6 & 31, o >> 11 & 31, o >> 16 & 31, o >> 21 & 15); else printf("  %03x %08x op %d.%d rs%d rt%d rd%d\n", i * 4, o, o >> 26, o & 63, o >> 21 & 31, o >> 16 & 31, o >> 11 & 31); }
	}
	printf("%d programs, %d wrong\n", count, bad); return bad != 0;
}
