/* The loops of native.c against the interpreter: native PROGRAM... looks for them in programs of the PS2 and runs each with random numbers.
 * (c) 2027 Pascal Papara. GPL v3 or later. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdarg.h>
#include <sys/mman.h>
#include "../sys/ps2.h"
int talk; struct Stats stats; void gif_kick(u32 at_) { (void)at_; }
void say(const char *f, ...) { va_list a; va_start(a, f); vprintf(f, a); puts(""); va_end(a); } void fatal(const char *f, ...) { va_list a; va_start(a, f); vprintf(f, a); puts(""); exit(2); }
void kernel_syscall(void) {} u64 now(void) { return 5; }
u32 io_read(u32 a) { (void)a; return 0; } void io_write(u32 a, u32 v) { (void)a; (void)v; } u64 io_read64(u32 a) { (void)a; return 0; } void io_write64(u32 a, u64 v) { (void)a; (void)v; } void io_write128(u32 a, const u32 *v) { (void)a; (void)v; }
#ifndef JIT
u8 *mem_base;
#endif
static u32 seed = 1; static u32 rnd(u32 n) { seed = seed * 1103515245 + 12345; return (seed >> 12) % n; }
#define CODE 0x100000u
#define DATA 0x200000u
#define SIZE 0x40000u
static u8 first[SIZE], other[SIZE]; static Cpu begin, end;
static void all(int r, u32 v) { cpu.lo[r] = cpu.hi[r] = cpu.up[r][0] = cpu.up[r][1] = v; }
static void go_on(u32 to) { for (int i = 0; i < 200000 && cpu.pc >= CODE && cpu.pc < to; i++) { cpu.left = 1; ee_run(); } }
static int try_(int k, int rounds) {
	const int n = native_length(k); u8 *d = at(DATA); u32 *w = (u32 *)first; const int wild = rnd(8) == 0;
	for (u32 i = 0; i < SIZE / 4; i++) w[i] = wild ? rnd(65536) << 16 | rnd(65536) : rnd(256) << 16 | rnd(256);
	if (!wild) for (u32 i = 0; i < SIZE / 16; i++) { const u32 v = rnd(65536) << 16 | rnd(65536); if (rnd(4) == 0) w[i] = v; if (i < SIZE / 32) w[i] = v; }
	memset(&cpu, 0, sizeof cpu); for (int r = 1; r < 32; r++) { cpu.lo[r] = w[r]; cpu.hi[r] = w[r + 32]; cpu.up[r][0] = w[r + 64]; cpu.up[r][1] = w[r + 96]; }
	const u32 first_ = *(u32 *)at(CODE), step = (1 + rnd(4)) * 16;
	cpu.sa = rnd(16); set32(a1, DATA + 0x8000 + rnd(256) * 16 + rnd(16)); set32(a2, DATA + 0x10000 + rnd(256) * 16 + rnd(16)); set32(a0, DATA + 0x30000); set32(t6, DATA + 0x28000 + rnd(64) * 16); set32(a3, rounds); set32(t4, rounds);
	all(t3, 0x00FF00FF); for (int r = t0; r <= t1; r++) { cpu.lo[r] = rnd(256) << 16 | rnd(256); cpu.hi[r] = rnd(256) << 16 | rnd(256); cpu.up[r][0] = rnd(256) << 16 | rnd(256); cpu.up[r][1] = rnd(256) << 16 | rnd(256); }
	cpu.lo[t7] = rnd(256) << 16 | rnd(256); cpu.hi[t7] = rnd(256) << 16 | rnd(256); cpu.up[t7][0] = rnd(256) << 16 | rnd(256); cpu.up[t7][1] = rnd(256) << 16 | rnd(256);
	set32(t5, rnd(16));
	switch (k) {                                    /* as the program has them there */
	case 1: case 2: break; case 19: set32(a0, rounds * 16 - rnd(16)); set32(a2, DATA + 0x30000); all(t0, 0xFFFF8000u); all(t1, 0x7FFF); break;
	case 3: case 4: set32(t4, step); set32(t3, step * 2); break;
	case 5: set32(t8, step); set32(t4, step * 2); all(t9, 0x00010001); break; case 6: case 13: case 14: set32(t4, step); set32(t8, step * 2); all(t9, 0x00010001); break;
	case 7: case 11: case 15: set32(t1, step); set32(t0, step * 2); set32(t8, 1); all(t9, 0x00010001); break; case 8: case 12: case 16: set32(v1, step); set32(v0, step * 2); set32(t8, 1); all(t9, 0x00010001); break;
	case 9: case 10: case 18: set32(t4, step); set32(t8, 1); all(t9, 0x00020002); break; case 17: set32(t8, step); set32(t4, 1); all(t9, 0x00020002); break;
	}
	if (first_ == 0xDCA80000 || first_ == 0x00CC3021 || k == 6 || k == 14) { cpu.lo[a1] &= ~7u; cpu.lo[a2] &= ~7u; }      /* these read 64 bits */
	if (rnd(6) == 0) set32(a2, cpu.lo[a1] & ~15u); cpu.pc = CODE; begin = cpu;
	memcpy(d, first, SIZE); go_on(CODE + n * 4); end = cpu; memcpy(other, d, SIZE);
	memcpy(d, first, SIZE); cpu = begin; cpu.left = 0; native_run(k); const int did = -cpu.left / n; go_on(CODE + n * 4);
	cpu.left = end.left; cpu.wide = end.wide; cpu.cop0[C0_COUNT] = end.cop0[C0_COUNT];
	if (memcmp(&cpu, &end, sizeof cpu) || memcmp(other, d, SIZE)) {
		printf("loop %d, %d rounds: wrong", k, rounds); for (u32 i = 0; i < sizeof(Cpu) / 4; i++) if (((u32 *)&cpu)[i] != ((u32 *)&end)[i]) printf(" %s%d: %x not %x", i < 32 ? "r" : i < 64 ? "hi " : "word ", i % 32, ((u32 *)&cpu)[i], ((u32 *)&end)[i]);
		for (u32 i = 0; i < SIZE; i += 4) if (memcmp(d + i, other + i, 4)) { printf(" memory %x: %x not %x", i, *(u32 *)(d + i), *(u32 *)(other + i)); break; } puts(""); return -1;
	}
	return did;
}
/* what unpacks: the same, with random pieces. kind: where it has its registers */
static u64 *bw; static u32 bn, bi; static void bits(u32 v, u32 n) { const u32 s = 64 - bn; if (n <= s) { bw[bi] |= (u64)v << bn; bn += n; return; } const u32 r = n - s; if (s) bw[bi] |= (u64)(v >> r) << bn; bw[++bi] = v & ((1u << r) - 1); bn = r; }
static void till_end(void) { for (int i = 0; i < 3000000 && cpu.pc != CODE + 124; i++) { cpu.left = 1; ee_run(); } }
static int try_unpack(int k, int second) {
	static const u8 reg[2][9] = { { t3, t5, t4, t8, t9, a1, a2, t2, t6 }, { s4, s3, t0, s7, s6, s1, s5, t2, t1 } }; const u8 *r = reg[second]; const u32 near = 4 + rnd(9), more = 2 + rnd(6), want = 2 + rnd(3000); u8 *d = at(DATA);
	memset(first, 0, SIZE); bw = (u64 *)(first + 0x20000); bn = bi = 0; u32 made = 0; const u32 start = DATA + 0x100 + rnd(16);
	while (made < want) { if (!made || rnd(2)) { bits(1, 1); bits(rnd(256), 8); made++; } else { u32 m = 2 + rnd(1u << more), b = 1 + rnd(made < 1u << near ? made : 1u << near); if (m > want - made) { m = want - made; if (m < 2) continue; } bits(0, 1); bits(b - 1, near); bits(m - 2, more); made += m; } }
	memset(&cpu, 0, sizeof cpu); for (int i = 1; i < 32; i++) set32(i, rnd(1 << 20)); cpu.wide = 1; set32(r[0], start); set32(r[1], want); set32(r[2], more << 8 | near); set32(r[3], 0); set32(r[4], 0); set32(r[5], bi + 9); set32(r[6], DATA + 0x20000); set32(r[7], start); set32(r[8], 64);
	cpu.pc = CODE; begin = cpu; memcpy(d, first, SIZE); till_end(); end = cpu; memcpy(other, d, SIZE); int did = 0;
	memcpy(d, first, SIZE); cpu = begin; for (int i = 0; i < 40; i++) { cpu.left = 1 + rnd(4000); const s32 was = cpu.left; native_run(k); did += was - cpu.left; for (int j = 0; j < 20 && cpu.pc < CODE + 124; j++) { cpu.left = 1; ee_run(); } while (cpu.pc != CODE && cpu.pc != CODE + 124) { cpu.left = 1; ee_run(); } if (cpu.pc != CODE) break; } till_end();
	cpu.left = end.left; cpu.wide = end.wide; cpu.cop0[C0_COUNT] = end.cop0[C0_COUNT]; if (memcmp(&cpu, &end, sizeof cpu) || memcmp(other, d, SIZE) || cpu.lo[r[1]]) { printf("unpacking: wrong, %u bytes, left %d %d\n", want, cpu.lo[r[1]], end.lo[r[1]]); return -1; }
	return did;
}
int main(int n, char **v) {
#ifdef JIT
	mmap((void *)CODE, 0x200000, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED, -1, 0);
#else
	mem_base = mmap(NULL, 0x80000000u, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE, -1, 0);
#endif
	static u8 seen[64]; int bad = 0, kinds = 0;
	for (int i = 1; i < n; i++) {
		FILE *f = fopen(v[i], "rb"); if (!f) continue; static u32 code[0x80000]; const int words = (int)fread(code, 4, 0x80000, f); fclose(f);
		for (int p = 0; p + 64 < words; p++) {
			u32 *c = (u32 *)at(CODE);
			if (code[p] >> 26 == 3 && p + 300 < words && code[p + 2] == 0x10400007) for (int g = p + 32; g < p + 300; g++) {      /* the function is not far behind it */
				memcpy(c, code + p, 31 * 4); c[30] = 0; memcpy(c + 64, code + g, 24 * 4); for (int i = 0; i < 30; i++) if (c[i] >> 26 == 3) c[i] = 3u << 26 | (CODE + 256) >> 2;
				c[30] = code[p + 30]; const int k = native_unpack(CODE); if (!k || seen[40 + k % 10]) continue; seen[40 + k % 10] = 1; kinds++; int wrong = 0; long did = 0; for (int t = 0; t < 400 && wrong < 2; t++) { const int r = try_unpack(k, k % 10 - 1); if (r < 0) { wrong++; bad++; } else did += r; }
				printf("unpacking %d: %s, %ld\n", k, wrong ? "WRONG" : "right", did); break;
			}
			memcpy(c, code + p, 4); if (!code[p]) continue; memcpy(c, code + p, 256); const int k = native_loop(CODE); if (!k || seen[k]) continue; seen[k] = 1; kinds++;
			long did = 0, could = 0; int wrong = 0; for (int t = 0; t < 400 && wrong < 2; t++) { const int rounds = 1 + rnd(20), r = try_(k, rounds); if (r < 0) { wrong++; bad++; } else { did += r; could += rounds - 1; } }
			printf("loop %2d (%2d instructions): %s, %ld of %ld rounds here\n", k, native_length(k), wrong ? "WRONG" : "right", did, could);
		}
	}
	printf("%d loops, %d bad\n", kinds, bad); return bad != 0;
}
