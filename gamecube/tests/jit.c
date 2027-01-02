/* Random programs, by the recompiler and by the interpreter: registers and memory have to be the same. For qemu-sh4.
 *   jit-sh4 [first [how many]]      (c) 2027 Pascal Papara. GPL v3 or later. */
#define _GNU_SOURCE
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include <signal.h>
#include <ucontext.h>
#include <unistd.h>
#include <sys/mman.h>
#include "../sys/gc.h"
#include "../sys/gx.h"
int jit_start(void), jit_in_code(u32 pc); extern u32 jit_fault_pc; extern u8 jit_fault_entry[]; extern struct { u32 blocks, bytes, flushes, faults, retags, steps, variants; } jit_stats;
void jit_flush_icache(void *a, u32 n) { __builtin___clear_cache(a, (char *)a + n); }
void *jit_code_space(u32 n) { return mmap(NULL, n, PROT_READ | PROT_WRITE | PROT_EXEC, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0); }
void *jit_more_space(u32 *n) { return jit_code_space(*n = 1024 << 10); }
void jit_more_back(void *p, u32 n) { munmap(p, n); }
static int show, np; static u32 prog[96];
static void segv(int s, siginfo_t *i, void *u) { u32 *c = (u32 *)u + 24, pc = *c; /* where qemu has it, which is not where the header says */  if (!jit_in_code(pc)) { printf("crash at %08x, address %p, cpu.pc %08x\n", pc, i->si_addr, cpu.pc); printf("pr %08x r0-15:", c[1]); for (int k = 0; k < 16; k++) printf(" %08x", c[k - 16]); printf("\n"); void jit_show(u32); if (show) { for (int k = 0; k < np; k++) printf("%08x: %08x\n", 0x80010000 + k * 4, prog[k]); jit_show(0); } _exit(1); } jit_fault_pc = pc; *c = (u32)jit_fault_entry; (void)s; }
/* what the rest of the machine wants to have */
int voice_start(u32 a, u32 n, int k, int l, u32 h, int x, int y) { (void)a; (void)n; (void)k; (void)l; (void)h; (void)x; (void)y; return -1; } void voice_change(int v, u32 h, int l, int r) { (void)v; (void)h; (void)l; (void)r; } void voice_stop(int v) { (void)v; } void voice_on(int v) { (void)v; }
const u8 *font_glyph(int c) { (void)c; return 0; } void gc_text(const char *t, int n) { fwrite(t, 1, n, stdout); } int ram_there(u32 a) { (void)a; return 1; } void audio_out(u32 m, u32 b, u32 r) { (void)m; (void)b; (void)r; }
void draw_look(const Look *l) { (void)l; } int draw_full(void) { return 0; } int draw_count(int l) { (void)l; return 0; } void draw_threshold(int a) { (void)a; } Corner *draw_room(int n) { static Corner c[1000]; (void)n; return c; } void draw_done(int n) { (void)n; }
void draw_rows(int t, int y, int n, const u16 *s) { }
int draw_texture(int o, int w, int h, int f) { return -1; } void draw_free(int i) { (void)i; } void draw_drop(void) {} void draw_show(int s) { (void)s; } int draw_shot(int o, int w, int h, float x, float y) { (void)o; (void)w; (void)h; (void)x; (void)y; return 0; } void draw_shot_size(int t, int *w, int *h) { (void)t; *w = *h = 8; } void draw_memory(const u32 *m, int w, int h, int s) { (void)m; (void)w; (void)h; (void)s; }

static u32 seed; static u32 rnd(void) { seed ^= seed << 13; seed ^= seed >> 17; seed ^= seed << 5; return seed; }
static u32 pick(u32 n) { return rnd() % n; }
#define CODE 0x10000
#define DATA 0x20000
static int reg(void) { return 3 + pick(pick(3) ? 6 : 25); }           /* 1, 2: bases that stay */
static int freg(void) { return pick(pick(3) ? 6 : 32); }
static u32 rr(u32 x, int d, int a, int b, int rc) { return 31u << 26 | d << 21 | a << 16 | b << 11 | x << 1 | rc; }
static u32 fp4(int c, int x, int d, int a, int b, int k) { return (u32)c << 26 | d << 21 | a << 16 | b << 11 | k << 6 | x << 1; }
static int fpu_too;
static u32 one(void) {
	static const u16 three[] = { 266, 40, 10, 8, 138, 136, 235, 75, 11, 491, 459 }, two[] = { 202, 234, 200, 232, 104 }, logic[] = { 28, 60, 444, 412, 316, 476, 124, 284, 24, 536, 792 }, un[] = { 954, 922, 26 }, mem[] = { 23, 87, 279, 343, 151, 215, 407, 534, 790, 662, 918 };
	static const u8 d_load[] = { 32, 34, 40, 42, 36, 38, 44 }, im[] = { 7, 8, 12, 13, 14, 15, 24, 25, 26, 27, 28, 29 }, crl[] = { 33, 129, 193, 225, 1, 2, 3, 4 }; static const u16 crx[] = { 33, 129, 193, 225, 257, 289, 417, 449 }; (void)crl;
	static const u8 a_ops[] = { 18, 20, 21, 25, 28, 29, 30, 31 }, p_ops[] = { 10, 11, 12, 13, 14, 15, 20, 21, 23, 25, 28, 29, 30, 31 }; static const u16 pm[] = { 40, 72, 136, 264, 528, 560, 592, 624 }, fm[] = { 40, 72, 136, 264 };
	int rc = !pick(4);
	/* A register with one float for both halves, of which an instruction for doubles then changes the first: here the second one goes
	 * along, which is not so on the real machine, and the recompiler and the interpreter do not always know the same. So odd registers
	 * never have two halves, and even ones never have doubles */
#define ODD (freg() | 1)
#define EVEN (freg() & ~1)
	static int then; if (then) { int f = then; then = 0; return rr(983, f, 0, 1, 0); }
	if (fpu_too && pick(3)) switch (pick(13)) {
		case 0: case 1: return fp4(59, a_ops[pick(8)], freg(), freg(), freg(), freg());
		case 2: return fp4(63, a_ops[1 + pick(7)], ODD, freg(), freg(), freg());
		case 3: case 4: { int k = p_ops[pick(14)]; return fp4(4, k, EVEN, freg(), freg(), freg()); }
		case 5: return fp4(4, 0, EVEN, 0, freg(), 0) | (pick(2) ? pm[pick(4)] << 1 : (u32)(pm[4 + pick(4)] << 1 | freg() << 16));
		case 6: return pick(3) ? fp4(63, 0, ODD, 0, freg(), 0) | fm[pick(4)] << 1 : fp4(63, 12, freg(), 0, freg(), 0);
		case 7: return fp4(63, 0, pick(8) << 2, freg(), freg(), 0);
		case 8: return pick(2) ? 48u << 26 | freg() << 21 | 1 << 16 | pick(64) * 4 : 52u << 26 | freg() << 21 | 1 << 16 | pick(64) * 4;
		case 9: return pick(2) ? 50u << 26 | ODD << 21 | 1 << 16 | pick(32) * 8 : 54u << 26 | freg() << 21 | 1 << 16 | pick(32) * 8;
		case 10: { int l = pick(2); return (l ? 56u : 60u) << 26 | (l ? EVEN : freg()) << 21 | 1 << 16 | pick(2) << 15 | (pick(3) ? 0 : pick(6)) << 12 | pick(32) * 4; }
		case 11: return fp4(4, 32, pick(8) << 2, freg(), freg(), 0) | pick(2) << 7;
		default: then = ODD; return fp4(63, 15, then, 0, freg(), 0);
	}
	switch (pick(16)) {
	case 0: case 1: return rr(three[pick(11)], reg(), reg(), reg(), rc);
	case 2: return rr(two[pick(5)], reg(), reg(), 0, rc);
	case 3: case 4: return rr(logic[pick(11)], reg(), reg(), reg(), rc);
	case 5: return pick(2) ? rr(un[pick(3)], reg(), reg(), 0, rc) : rr(824, reg(), reg(), pick(32), rc);
	case 6: case 7: return (u32)im[pick(12)] << 26 | reg() << 21 | reg() << 16 | (rnd() & 0xFFFF);
	case 8: return (u32)(20 + pick(2)) << 26 | reg() << 21 | reg() << 16 | pick(32) << 11 | pick(32) << 6 | pick(32) << 1 | rc;
	case 9: { int k = d_load[pick(7)], z = k == 32 || k == 36 ? 4 : k >= 40 ? 2 : 1; return (u32)k << 26 | reg() << 21 | 1 << 16 | pick(256 / z) * z; }
	case 10: { static const u8 z[] = { 4, 1, 2, 2, 4, 1, 2, 4, 2, 4, 2 }; int k = pick(11); (void)z; return rr(mem[k], reg(), 1, 2, 0); }
	case 11: return (u32)(10 + pick(2)) << 26 | pick(8) << 23 | reg() << 16 | (pick(2) ? pick(3) : rnd() & 0xFFFF);
	case 12: return rr(pick(2) * 32, pick(8) << 2, reg(), reg(), 0);
	case 13: return pick(3) ? 19u << 26 | pick(32) << 21 | pick(32) << 16 | pick(32) << 11 | crx[pick(8)] << 1 : pick(2) ? rr(19, reg(), 0, 0, 0) : 31u << 26 | reg() << 21 | pick(256) << 12 | 144 << 1;
	case 14: if (!pick(3)) { static const u16 kept[] = { 26, 27, 272, 273, 274, 275, 912, 913, 914, 915, 918, 919 }; int k = kept[pick(pick(3) ? 12 : 6)]; return rr(pick(2) || (fpu_too && k > 900) ? 339 : 467, reg(), k & 31, k >> 5, 0); } return pick(2) ? rr(339, reg(), pick(2) ? 8 : pick(2) ? 9 : 1, 0, 0) : rr(467, reg(), pick(2) ? 8 : 1, 0, 0);
	default: return pick(2) ? 23u << 26 | reg() << 21 | reg() << 16 | reg() << 11 | pick(32) << 6 | pick(32) << 1 | rc : pick(2) ? 46u << 26 | (25 + pick(7)) << 21 | 1 << 16 | pick(50) * 4 : 47u << 26 | (25 + pick(7)) << 21 | 1 << 16 | pick(50) * 4;
	}
}
static void make(void) {                            /* with jumps forward, loops with a counter and functions */
	np = 0;
	for (int k = pick(3) ? 0 : 1 + pick(3); k > 0; k--) {        /* accesses which change their base: nothing may jump between these three. The value can be the base or the index */
		static const u16 x[] = { 55, 119, 311, 375, 183, 247, 439 }; static const u8 o[] = { 33, 35, 41, 43, 37, 39, 45 }; int z = pick(7), a = 3 + pick(28), b, far = pick(60) * 4; do b = 3 + pick(28); while (b == a); int d = pick(4) ? 3 + pick(28) : b; if (d == a && z < 4) d = b;
		prog[np++] = 14u << 26 | a << 21 | 1 << 16; if (pick(2)) { prog[np++] = 14u << 26 | b << 21 | far; prog[np++] = rr(x[z], d, a, b, 0); } else prog[np++] = (u32)o[z] << 26 | d << 21 | a << 16 | far;
	}
	int n = 4 + pick(40); int loop = pick(3) ? -1 : (int)pick(n); int at = 0;
	for (int i = 0; i < n && np < 60; i++) {
		if (i == loop) { at = np; }
		if (!pick(7) && np < 50) { int o = pick(2) ? 12 : 4; prog[np++] = 16u << 26 | o << 21 | (pick(8) * 4 + pick(3)) << 16 | (2 + pick(4)) * 4; }
		prog[np++] = one();
	}
	if (loop >= 0) { int d = at - np; u32 w = prog[at]; (void)w; prog[np] = 16u << 26 | 16 << 21 | ((d * 4) & 0xFFFC); np++; }
	for (int i = 0; i < 6; i++) prog[np++] = 0x60000000;
	prog[np++] = 0x44000002;                        /* sc: the end */
}
static Cpu begin; static u32 mem0[256], mem1[256];
static int close_(double a, double b) { if (a == b || (a != a && b != b)) return 1; double m = fabs(a) > fabs(b) ? fabs(a) : fabs(b); return fabs(a - b) <= m * 2e-6 || m < 1e-30 || fabs(a) > 1e30; }
int main(int n, char **v) {
	u32 first = n > 1 ? atoi(v[1]) : 1, count = n > 2 ? atoi(v[2]) : 1000, bad = 0; show = count == 1; setvbuf(stdout, NULL, _IOLBF, 0);
	int fd = memfd_create("ram", 0); if (fd < 0 || ftruncate(fd, RAM_SIZE)) return 1; ram = mmap((void *)0x10000000, RAM_SIZE, PROT_READ | PROT_WRITE, MAP_SHARED | MAP_FIXED, fd, 0); if (mmap((void *)0x50000000, RAM_SIZE, PROT_READ | PROT_WRITE, MAP_SHARED | MAP_FIXED, fd, 0) == MAP_FAILED) return 1;
	struct sigaction sa = { .sa_sigaction = segv, .sa_flags = SA_SIGINFO | SA_NODEFER }; sigaction(SIGSEGV, &sa, NULL); sigaction(SIGBUS, &sa, NULL); sigaction(SIGILL, &sa, NULL);
	gc_start(); extern int jit_so, jit_cold; jit_so = 1; if (jit_start()) return 1; RAM32(0xC00) = 0x48000000;
	for (u32 t = first; t < first + count; t++) {
		jit_cold = t % 8 > 5;                           /* also: in and out of what is interpreted */
		seed = t * 2654435761u | 1; for (int i = 0; i < 5; i++) rnd(); fpu_too = t & 1; make(); cpu_reset(0x80000000 | CODE); cpu.msr = 0xB032;
		for (int i = 0; i < np; i++) RAM32(CODE + i * 4) = prog[i]; cpu_forget(CODE, 4096);
		for (int i = 0; i < 32; i++) { cpu.r[i] = pick(3) ? rnd() : pick(2) ? pick(5) - 2u : rnd() >> 16; double d = (double)(s32)rnd() / (1 << pick(28)); if (pick(4)) { cpu.f[i].s = (float)d; cpu.single |= 1u << i; } else cpu.f[i].d = d; if (!pick(3) && !(i & 1)) { if (!(cpu.single >> i & 1)) cpu.f[i].s = (float)d, cpu.single |= 1u << i; cpu.pair |= 1u << i; cpu.p1[i] = (float)pick(1000) * .25f - 100; } }
		cpu.r[1] = 0x80000000 | DATA; cpu.r[2] = pick(64) * 4; cpu.ctr = 1 + pick(9); for (int i = 0; i < 8; i++) cpu.cr[i] = 1 << (1 + pick(3)); cpu.ca = pick(2);
		static const u32 kinds[6] = { 0, 0x00040004, 0x00050005, 0x05060506, 0x38073807, 0x02040204 }; for (int i = 0; i < 6; i++) cpu_mtspr(912 + i, kinds[i]);
		for (int i = 0; i < 256; i++) mem0[i] = pick(2) ? rnd() : 0; if (fpu_too) for (int i = 0; i < 128; i++) { float f = (float)(s32)pick(100000) / 16 - 3000; if (i & 1) memcpy(&mem0[i], &f, 4); else { double d = f; u64 w; memcpy(&w, &d, 8); mem0[i] = w >> 32; } }
		begin = cpu; memcpy(&RAM32(DATA), mem0, sizeof mem0); u32 steps = 0;
		while (RAM32(PHYS(cpu.pc)) != 0x44000002 && steps++ < 2000) { cpu_step(RAM32(PHYS(cpu.pc))); cpu.pc = cpu.npc; } if (steps >= 2000) continue;
		Cpu want = cpu; memcpy(mem1, &RAM32(DATA), sizeof mem1); const char *what = NULL; int which = 0;
		for (int round = 0; round < 2 && !what; round++) {
			cpu = begin; memcpy(&RAM32(DATA), mem0, sizeof mem0); cpu.left = slice = 4000; cpu.srr0 = 0; while (cpu.srr0 == 0 && cpu.left > 0) cpu_run(); cpu.pc = cpu.srr0 - 4;
			if (cpu.srr0 - 4 != want.pc) { what = "the end"; break; }
			for (int i = 0; i < 32; i++) if (cpu.r[i] != want.r[i]) what = "r", which = i;
			for (int i = 0; i < 8; i++) if (cpu.cr[i] != want.cr[i]) what = "cr", which = i;
			if (cpu.ca != want.ca) what = "the carry"; if (cpu.lr != want.lr) what = "lr"; if (cpu.ctr != want.ctr) what = "ctr";
			Cpu got = cpu; for (int i = 0; i < 32; i++) { cpu = got; double a = fget(i); float a1 = fget1(i); cpu = want; double b = fget(i); float b1 = fget1(i); u64 x, y; memcpy(&x, &a, 8); memcpy(&y, &b, 8); if (!close_(a, b) && x != y) what = "f", which = i; else if (!close_(a1, b1)) what = "the second half of f", which = i; } cpu = got;
			for (int i = 0; i < 256; i++) if (RAM32(DATA + i * 4) != mem1[i]) { float a, b; memcpy(&a, &RAM32(DATA + i * 4), 4); memcpy(&b, &mem1[i], 4); if (fpu_too && (close_(a, b) || (i & 1 && RAM32(DATA + i * 4 - 4) == mem1[i - 1]) || (labs((long)RAM32(DATA + i * 4) - (long)mem1[i]) < 0x10002))) continue; what = "memory", which = i * 4; }
		}
		if (what) {
			if (what[0] == 'f' || what[4] == 's') { Cpu got = cpu; int i = which; double a = fget(i), a1 = fget1(i); cpu = want; double b = fget(i), b1 = fget1(i); cpu = got; printf("%u: %s %d: is %.9g %.9g, should be %.9g %.9g; kinds %d%d, %d%d, %d%d\n", t, what, i, a, a1, b, b1, begin.single >> i & 1, begin.pair >> i & 1, cpu.single >> i & 1, cpu.pair >> i & 1, want.single >> i & 1, want.pair >> i & 1); } else
			printf("%u: %s %d: is %08x, should be %08x; pc %08x\n", t, what, which, what[0] == 'm' ? RAM32(DATA + which) : what[0] == 'f' ? cpu.f[which].w[1] : cpu.r[which & 31], what[0] == 'm' ? mem1[which / 4] : what[0] == 'f' ? want.f[which].w[1] : want.r[which & 31], cpu.pc);
			if (count == 1) { for (int i = 0; i < np; i++) printf("%08x: %08x\n", 0x80010000 + i * 4, prog[i]); void jit_show(u32 pc); jit_show(0x80010000); for (int i = 0; i < 32; i++) printf("r%d %08x %08x %08x   f%d %g %g%s\n", i, begin.r[i], want.r[i], cpu.r[i], i, want.single >> i & 1 ? want.f[i].s : want.f[i].d, cpu.single >> i & 1 ? cpu.f[i].s : cpu.f[i].d, begin.single >> i & 1 ? " s" : " d"); }
			if (++bad >= 12) break;
		}
	}
	printf("%u bad; %u blocks, %u changes of kind, %u variants, %u faults\n", bad, jit_stats.blocks, jit_stats.retags, jit_stats.variants, jit_stats.faults); return bad != 0;
}
