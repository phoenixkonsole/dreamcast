/* TEST_JIT=n: n random programs run with the interpreter and with translated code; all that a saved state holds must be the same.
 * Part of the PC Engine CD emulator for the Dreamcast, GPL v3 or later. */
#ifdef TEST_JIT
#ifndef TEST_SEED
#define TEST_SEED 0
#endif
#include <kos.h>
#include <malloc.h>
#include "jit.h"
extern int jit_heat, jit_single; int jit_trace;
typedef struct { u16 pc; u8 a, x, y, s; s32 left; u32 sum; } Step; static Step steps[2][60000]; static int stepped[2];
void jit_log(u32 pc, u32 a, u32 x, u32 y, u32 s, s32 left) { const int w = jit_on; u32 sum = 0; if (TEST_JIT > 2000) for (int i = 0; i < 0x2000; i++) sum = sum * 33 + pce.ram[i]; if (stepped[w] < 60000) steps[w][stepped[w]++] = (Step){ pc, a, x, y, s, left, sum }; }
static u32 seed; static u32 rnd(void) { seed ^= seed << 13; seed ^= seed >> 17; seed ^= seed << 5; return seed; }
static u8 *a_, *b_, *now; static u32 at; static void out(void *p, u32 n) { memcpy(now + at, p, n); at += n; }
static const u8 often[] = { 0xA9, 0xA5, 0xB5, 0xAD, 0xBD, 0xB9, 0xB2, 0xB1, 0x85, 0x95, 0x8D, 0x9D, 0x99, 0x92, 0x91, 0x69, 0x65, 0x75, 0x7D, 0xE9, 0xE5, 0xF1, 0xC9, 0xC5, 0xD9, 0x09, 0x29, 0x49, 0x25, 0x05, 0x45, 0xA2, 0xA0, 0xA6, 0xB6, 0xAE, 0xBE, 0xA4, 0xB4, 0xAC, 0xBC,
	0xE0, 0xE4, 0xEC, 0xC0, 0xC4, 0xCC, 0x86, 0x96, 0x8E, 0x84, 0x94, 0x8C, 0x64, 0x74, 0x9C, 0x9E, 0x89, 0x24, 0x34, 0x2C, 0x3C, 0x83, 0xA3, 0x93, 0xB3, 0x06, 0x16, 0x0E, 0x1E, 0x46, 0x5E, 0x26, 0x3E, 0x66, 0x7E, 0xE6, 0xF6, 0xEE, 0xFE, 0xC6, 0xCE, 0xDE, 0x0A, 0x4A, 0x2A, 0x6A, 0x1A, 0x3A,
	0xE8, 0xCA, 0xC8, 0x88, 0xAA, 0xA8, 0x8A, 0x98, 0xBA, 0x02, 0x22, 0x42, 0x62, 0x82, 0xC2, 0x48, 0xDA, 0x5A, 0x68, 0xFA, 0x7A, 0x18, 0x38, 0xB8, 0x78, 0x58, 0xEA, 0x03, 0x13, 0x23, 0x20, 0x4C, 0x60, 0x44, 0x80, 0x10, 0x30, 0x50, 0x70, 0x90, 0xB0, 0xD0, 0xF0, 0xD0, 0xF0, 0x08, 0x28 };
static const u8 size_of[256] = { [0x00] = 2 };
static int len(int op) { const int l = op & 15; if (op == 0x20 || op == 0x4C || op == 0x44 + 0 * 0) return op == 0x44 ? 2 : 3; if (op == 0x93 || op == 0xB3) return 4; if (op == 0x83 || op == 0xA3 || l == 15) return 3; if (l == 13 || l == 14 || l == 12 || (op & 31) == 0x19) return 3; if (l == 8 || l == 10 || op == 0x60 || l == 2) return (op & 31) == 0x12 || op == 0xA2 ? 2 : 1; (void)size_of; return 2; }
void jit_test(void) {
	u8 *rom = memalign(32, 0x10000); a_ = malloc(0x90000); b_ = malloc(0x90000); int bad = 0, loose = 0, loosely = 0; jit_heat = 1; u32 clocks = 0; int t;
	for (t = TEST_JIT > 2000 ? TEST_JIT - 2000 : 0; t < (TEST_JIT > 2000 ? TEST_JIT - 1999 : TEST_JIT) && bad < 8; t++) {
		static s32 parts[40]; static Cpu each[2][40]; const u32 s0 = (t + TEST_SEED) * 7919 + 12345; u32 pc[2] = { 0, 0 }; Cpu end[2];
		for (int round = 0; round < 3; round++) {      /* the first is there to leave the same things behind for both */
			const int with = round == 2;
			jit_single = t & 1; jit_trace = jit_single || TEST_JIT > 2000; stepped[with] = 0;
			seed = s0; for (int i = 0; i < 8; i++) rnd();
			for (int i = 0; i < 0x10000; ) {
				const int op = rnd() % 60 == 0 ? (rnd() & 15) == 0 ? 0xF8 : 0xD8 : rnd() % 12 == 0 ? (rnd() & 0xF0) | (rnd() & 8) | 7 : often[rnd() % sizeof often];
				const int n = len(op); rom[i] = op; if (i + n >= 0x10000) break;
				for (int k = 1; k < n; k++) rom[i + k] = rnd();
				if (n == 3 && op != 0x20 && op != 0x4C && rnd() & 1) rom[i + 2] = 0x20 + rnd() % 32;
				if (op == 0x20 || op == 0x4C) rom[i + 2] = (rnd() & 3 ? 0xE0 : 0x40) + rnd() % 32;
				if ((op & 31) == 16 || op == 0x80) { if (rnd() & 1) rom[i + 1] = 256 - 4 - rnd() % 24; else rom[i + 1] = rnd() % 40; }
				i += n;
			}
			jit_on = 0; pce.mapper = 0; pce_card(rom, 0x10000, 0); pce.mapper = 2; pce_state_done();
			for (int i = 0; i < 0x2000; i++) pce.ram[i] = rnd(); for (int i = 0; i < 0x8000; i++) pce.cdram[i] = rom[i ^ 0x4000];
			for (int i = 0; i < 256; i += 2) if (rnd() & 3) pce.ram[i + 1] = 0x20 + rnd() % 0xC0;
			/* interrupts and BRK come back at once */
			for (int b = 0; b < 8; b++) { u8 *v = rom + b * 0x2000; for (int i = 0; i < 5; i++) if (b == 0 || b == 7) v[0x1FF6 + i * 2] = 0xF0, v[0x1FF7 + i * 2] = 0xFF; v[0x1FF0] = 0x40; }
			cpu_map(0, 0xFF); cpu_map(1, 0xF8); cpu_map(2, 0x40); cpu_map(3, 0x41); cpu_map(4, rnd() & 7); cpu_map(5, 0x42); cpu_map(6, rnd() & 7); cpu_map(7, rnd() & 7);
			cpu.pc = 0xE000 + (rnd() & 3 ? rnd() & 0xFFF : 0x1F00 + (rnd() & 0xC0)); cpu.s = rnd(); cpu.a = rnd(); cpu.x = rnd(); cpu.y = rnd(); cpu.slow = 0; cpu.p = rnd() & 0xC3; cpu.mask = 7;
			for (int i = 0; i < 40; i++) parts[i] = 100 + rnd() % 900;
			jit_on = with; pc[0] = cpu.pc;
			for (int i = 0; i < 40; i++) { cpu_run(parts[i]); each[with][i] = cpu; if (with) clocks += parts[i]; }
			at = 0; now = round == 1 ? a_ : b_; pce_state(out); if (round == 1) loose = memcmp(a_, b_, at) != 0; end[with] = cpu; pc[1] = cpu.pc;
		}
		loosely += loose;                          /* depends on what the program before left: says nothing */
		if (!loose && memcmp(a_, b_, at)) {
			u32 d = 0; while (a_[d] == b_[d]) d++;
			bad++; printf("JIT program %d from %04lx: differs at %lx of %lx. pc %04x %04x a %02x %02x x %02x %02x y %02x %02x s %02x %02x p %02x %02x run %ld %ld timer %ld %ld\n", t, (unsigned long)pc[0], (unsigned long)d, (unsigned long)at, end[0].pc, end[1].pc, end[0].a, end[1].a, end[0].x, end[1].x, end[0].y, end[1].y, end[0].s, end[1].s, end[0].p, end[1].p, (long)end[0].run, (long)end[1].run, (long)end[0].timer, (long)end[1].timer);
			int i = 0, k = 0; for (; i < stepped[1]; i++) { const Step *b = &steps[1][i]; int f = k; while (f < stepped[0] && memcmp(&steps[0][f], b, sizeof *b)) f++; if (f == stepped[0]) break; k = f; }
			if (i < stepped[1]) { for (int m = k; m < k + 40 && m < stepped[0]; m++) { const Step *q = &steps[0][m]; printf("  int %04x a %02x x %02x y %02x s %02x left %ld sum %lx: %02x %02x %02x\n", q->pc, q->a, q->x, q->y, q->s, (long)q->left, (unsigned long)q->sum, rd8(q->pc), rd8(q->pc + 1), rd8(q->pc + 2)); if (m > k && q->pc == steps[1][i].pc) break; }
				const Step *q = &steps[1][i]; printf("  jit %04x a %02x x %02x y %02x s %02x left %ld sum %lx\n", q->pc, q->a, q->x, q->y, q->s, (long)q->left, (unsigned long)q->sum); }
			if (TEST_JIT > 2000) for (int w = 0; w < 2; w++) for (int m = 0; m < stepped[w]; m++) if (m > stepped[w] - 4 || steps[w][m].left < 0 || (m < stepped[w] - 1 && steps[w][m + 1].left > steps[w][m].left)) { const Step *q = &steps[w][m]; printf("  %d %d: %04x a %02x x %02x left %ld: %02x %02x %02x %02x %02x %02x %02x\n", w, m, q->pc, q->a, q->x, (long)q->left, rd8(q->pc), rd8(q->pc + 1), rd8(q->pc + 2), rd8(q->pc + 3), rd8(q->pc + 4), rd8(q->pc + 5), rd8(q->pc + 6)); if (m > 300) break; }
			for (int i = 0; i < 40; i++) if (each[0][i].pc != each[1][i].pc || each[0][i].run != each[1][i].run || each[0][i].a != each[1][i].a || each[0][i].x != each[1][i].x) {      /* where it starts to differ */
				for (int k = i ? i - 1 : 0; k <= i; k++) for (int w = 0; w < 2; w++) printf("  part %d %s pc %04x a %02x x %02x y %02x s %02x p %02x run %ld slow %d\n", k, w ? "jit" : "int", each[w][k].pc, each[w][k].a, each[w][k].x, each[w][k].y, each[w][k].s, each[w][k].p, (long)each[w][k].run, each[w][k].slow);
				const u32 at = each[0][i ? i - 1 : 0].pc; printf("  code"); for (int k = -8; k < 40; k++) { const u8 *q = cpu.rd[(at + k) >> 13 & 7]; printf(k ? " %02x" : " | %02x", q ? q[(at + k) & 0xFFFF] : 0); } printf("\n"); break;
			}
		}
	}
	printf("JIT test: %d programs, %d bad, %d not comparable, %lu clocks, %lu blocks, %lu flushes, %lu writes to code\nPCE JIT END\n", t, bad, loosely, (unsigned long)clocks, (unsigned long)jit_stats.blocks, (unsigned long)jit_stats.flushes, (unsigned long)jit_stats.hits);
	free(rom); free(a_); free(b_); jit_heat = 3;
	for (;;) thd_sleep(1000);
}
#endif
