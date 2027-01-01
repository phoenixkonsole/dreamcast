/* Compares the recompiler for GPU and DSP with the interpreter: random pieces of programs, the same registers and memory for both.
 *   make -C jaguar/tests jit; qemu-sh4 build/jaguar/jit/jit [pieces] [first] */
#include "../sys/rjit.h"
#include <stdlib.h>
u8 *jag_rom; u32 jag_rom_size; u8 *jag_ram; static u8 was_ram[RAM_SIZE], was_local[8192], now_local[8192];
void risc_jit_reset(void);
static u32 seed; static u32 rnd(void) { u32 x = seed += 0x9E3779B9; x = (x ^ x >> 16) * 0x21F0AAAD; x = (x ^ x >> 15) * 0x735A2D97; return x ^ x >> 15; }
/* a bus with nothing but memory: everything else counts what it sees */
u16 tom[0x2000]; u32 blreg[0x28]; static u32 seen; Risc *runs; int blit_no;
static u32 odd(u32 a) { return a * 0x9E3779B1u ^ a >> 7; }
#define IN(a) ((a) & 0xFFFFFF)
u32 bus_r8(u32 a, int w) { a = IN(a); return a < RAM_SIZE ? jag_ram[a ^ 1] : odd(a) & 255; }
u32 bus_r16(u32 a, int w) { a = IN(a) & ~1u; return a < RAM_SIZE ? mem16(jag_ram, a) : odd(a) & 0xFFFF; }
u32 bus_r32(u32 a, int w) { a = IN(a) & ~3u; if (a < RAM_SIZE) return mem32(jag_ram, a); if (a - runs->base <= runs->mask) return mem32(runs->ram, a - runs->base); return odd(a); }
void bus_w8(u32 a, u32 v, int w) { a = IN(a); if (a < RAM_SIZE) jag_ram[a ^ 1] = v; else seen = seen * 31 + a + (v & 255); }
void bus_w16(u32 a, u32 v, int w) { a = IN(a) & ~1u; if (a < RAM_SIZE) put16(jag_ram, a, v); else seen = seen * 31 + a + (v & 0xFFFF); }
void bus_w32(u32 a, u32 v, int w) { a = IN(a) & ~3u; if (a < RAM_SIZE) put32(jag_ram, a, v); else if (a - runs->base <= runs->mask) { put32(runs->ram, a - runs->base, v); risc_code_changed(runs, a - runs->base, 4); } else if (a - 0xF02200 < 0x7C && a != 0xF02238) { a = (a & 0xFF) >> 2; blreg[a >= 16 && a < 28 ? a ^ 1 : a] = v; } else if (a == 0xF00058) tom[0x2C] = v >> 16, tom[0x2D] = v; else seen = seen * 31 + a + v; }
u32 outside(void) { u32 s = seen + tom[0x2C] * 3 + tom[0x2D] * 5; for (int i = 0; i < 0x28; i++) s = s * 31 + blreg[i]; memset(blreg, 0, 0xA0); tom[0x2C] = tom[0x2D] = 0; return s; }
u32 tom_beam(void) { return odd(0xF00004); } u32 tom_blitter(void) { return odd(0xF02238); } u32 jerry_clock(void) { return odd(0xF1003C); }
u16 jer[0x8000]; void tom_irq(int b) {} void jerry_irq(int b) {} void jag_sync(int w) {} void jag_dsp_starts(void) {} u8 cpu_code[0x2000]; void cpu_code_changed(u32 a, u32 n) { if (!(cpu_code[(a & 0x1FFFFF) >> 8] & 2)) seen += 1; }
static void set(Risc *p, u32 n, int bank) { for (int i = 0; i < 64; i++) p->r[i] = rnd() & 7 ? rnd() & 3 ? rnd() : (s32)rnd() >> (rnd() & 31) : (u32[]){ 0, 1, 0x80000000, 0x7FFFFFFF, 0xFFFFFFFF, 32, 255, 0xFFFF }[rnd() & 7]; }
static u8 was_far[0x800];
int main(int n, char **v) {
	int pieces = n > 1 ? atoi(v[1]) : 3000, first = n > 2 ? atoi(v[2]) : 0, bad = 0;
	jag_ram = aligned_alloc(4096, RAM_SIZE + 4096); gpu.ram = gpu_ram; dsp.ram = dsp_ram;
	gpu.base = 0xF03000; gpu.mask = 0xFFF; dsp.base = 0xF1B000; dsp.mask = 0x1FFF; dsp.dsp = 1;
	for (u32 i = 0; i < RAM_SIZE; i += 4) *(u32 *)(jag_ram + i) = rnd();
	memcpy(was_ram, jag_ram, RAM_SIZE);
	for (int k = first; k < first + pieces && bad < 5; k++) {
		seed = k * 7919 * 65537 + 1; Risc *p = rnd() & 1 ? &dsp : &gpu; runs = p; int len = rnd() % 30 + 1; const int one = (rnd() & 7) == 0 ? (int)(rnd() & 63) : -1;
		u8 *ram = p->ram; memset((u8 *)p + 0, 0, 256); set(p, 0, 0);
		p->mtxc = rnd() & 31; p->mtxa = rnd() & 0x7FC; p->divc = rnd() & 1; p->hidata = rnd(); p->mod = 0xFFFFFFFFu << (rnd() & 15); p->acc = (s64)((u64)rnd() << 32 | rnd()) >> (rnd() & 63); p->remain = 0;
		p->flags = rnd() & 1 ? REGPAGE : 0; p->bank = p->flags ? 32 : 0; p->fz = rnd() & 1 ? 0 : rnd(); p->fn = rnd(); p->fc = rnd() & 1; p->ctrl = 1; p->idle = p->spare = p->retire = p->recheck = p->slot = 0;
		for (u32 i = 0; i <= p->mask; i += 4) *(u32 *)(ram + i) = rnd();
		/* addresses that lead somewhere */
		for (int i = 0; i < 6; i++) { int g = rnd() & 31; u32 a = rnd(); p->r[p->bank + (i < 2 ? 14 + i : g)] = a & 1 ? (a >> 8 & 0x1FFFFF & (a & 2 ? ~3u : ~0u)) : a & 4 ? p->base + 0x800 + (a >> 8 & 0x3FC) : a & 8 ? 0xF02200 + (a >> 8 & 0xFC) : a >> 8; }
		u32 a = 0x100, first_a = a; const int far = k % 3 == 2; const u32 cb = far ? 0x40000 + (k & 7) * 0x2000 : p->base; u8 *cm = far ? jag_ram + cb : ram;       /* the program may be in the main memory */
#define PUT(x) do { put16(cm, a, x); a += 2; } while (0)
		for (int i = 0; i < len; i++) {
			u32 op = rnd() & 63; if (one >= 0 && rnd() & 1) op = one; u32 s = rnd() & 31, d = rnd() & 31;
			if (op == 47 && rnd() & 1) { PUT(38 << 10 | s); PUT((p->base + (rnd() & 1 && !far ? 0x100 + (rnd() & 0xFC) : 0x800 + (rnd() & 0x3FC))) & 0xFFFF); PUT(p->base >> 16); }      /* to a place that is known, maybe where code is */
			if (op == 53) { d = rnd() & 31; s = rnd() % 6 + 1; }         /* a jump some instructions ahead */
			else if (op == 52) { if (rnd() & 3) continue; int t = rnd() & 31; PUT(38 << 10 | t); PUT((cb + a + 4 + 8) & 0xFFFF); PUT(cb >> 16); PUT(52 << 10 | t << 5 | (rnd() & 1 ? 0 : d)); continue; }
			PUT(op << 10 | s << 5 | d); if (op == 38) { u32 x = rnd(); PUT(x); PUT(x >> 16); }
		}
		u32 last = a; for (int i = 0; i < 16; i++) PUT(57 << 10); PUT(53 << 10 | 31 << 5 | 0); PUT(57 << 10);       /* ends in a loop on the spot */
		for (int i = 0; i < 12; i++) PUT(57 << 10);
		if (getenv("SHOW")) { printf("piece %d (%s)%s:", k, p->dsp ? "dsp" : "gpu", far ? " far" : ""); for (u32 i = first_a; i < last; i += 2) printf(" %03X:%d(%d,%d)", i, mem16(cm, i) >> 10, mem16(cm, i) >> 5 & 31, mem16(cm, i) & 31); printf("\n"); for (int i = 0; i < 32; i++) printf("r%d %08X ", i, p->r[p->bank + i]); printf("\n"); fflush(stdout); }
		memcpy(was_far, cm, sizeof was_far); p->pc = cb + first_a; p->left = 0; Risc start = *p; memcpy(was_local, ram, p->mask + 1); outside(); seen = 0;
		risc_jit_reset(); p->left = 0; risc_run(p, 400);
		Risc j = *p; u32 js = outside(); memcpy(now_local, ram, p->mask + 1); static u8 now_ram[RAM_SIZE]; memcpy(now_ram, jag_ram, RAM_SIZE);
		*p = start; memcpy(ram, was_local, p->mask + 1); memcpy(jag_ram, was_ram, RAM_SIZE); memcpy(cm, was_far, sizeof was_far); seen = 0;
		seed = k * 7919 * 65537 + 1; p->left = 400;
		while (p->left > 0 && !(p->pc >= cb + last && p->pc < cb + a)) { if (getenv("ALL")) printf("%06X %04X\n", p->pc, mem16(cm, p->pc - cb)); risc_step(p); }
		/* both stand in the padding at the end: only what the program did counts */
		if (memcmp((far ? now_ram + cb : now_local) + last, was_far + last, a - last) || far && memcmp(now_ram + cb, was_far, a)) { memcpy(jag_ram, was_ram, RAM_SIZE); continue; }      /* it has overwritten the padding */
		int jin = j.pc >= cb + last && j.pc < cb + a, iin = p->pc >= cb + last && p->pc < cb + a;
		char why[200] = ""; if (!iin || !jin) { if (iin != jin) sprintf(why, "end: jit %06X interpreter %06X", j.pc, p->pc); else { memcpy(jag_ram, was_ram, RAM_SIZE); continue; } }
		for (int i = 0; i < 64 && !*why; i++) if (j.r[i] != p->r[i]) sprintf(why, "r%d: jit %08X interpreter %08X", i, j.r[i], p->r[i]);
		if (!*why && js != outside()) strcpy(why, "outside"); if (!*why && memcmp(now_local, ram, p->mask + 1)) strcpy(why, "local memory"); if (!*why && memcmp(now_ram, jag_ram, RAM_SIZE)) strcpy(why, "main memory");
		if (!*why && ((u32)j.acc != (u32)p->acc || p->dsp && j.acc != p->acc)) strcpy(why, "acc"); if (!*why && (j.hidata != p->hidata || j.remain != p->remain || j.mtxa != p->mtxa)) strcpy(why, "hidata, remain, mtxa");
		/* the program ends in a loop that waits, 3 cycles a round, behind 16 that take one each */
		{ int jc = 400 - j.spare, ic = 400 - p->left + 16 - (int)(p->pc - cb - last) / 2 + 3; if (!*why && j.spare > 0 && jc != ic) sprintf(why, "cycles: jit %d interpreter %d", jc, ic); }
		memcpy(jag_ram, was_ram, RAM_SIZE);
		if (*why && getenv("ALL")) for (int i = 0; i < 64; i++) printf("r%d %08X jit %08X int %08X%s", i, start.r[i], j.r[i], p->r[i], i % 2 ? "\n" : j.r[i] != p->r[i] ? " *" : "   ");
		if (*why) { bad++; printf("piece %d (%s): %s\n", k, p->dsp ? "dsp" : "gpu", why); for (u32 i = first_a; i < last; i += 2) { u32 op = mem16(was_far, i); printf(" %03X:%d(%d,%d)", i, op >> 10, op >> 5 & 31, op & 31); if (op >> 10 == 38) { printf("=%04X%04X", mem16(was_local, i + 4), mem16(was_local, i + 2)); i += 4; } } puts(""); }
	}
	printf("JIT TEST %d pieces, %d bad, %d in the main memory, %d stepped\n", pieces, bad, rj_stats.moves, rj_stats.stepped); return !!bad;
}
