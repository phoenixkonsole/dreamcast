/* The 68000: C68K from the engine of Yabause behind a few calls. GPL v2 or later. */
#include "../../engine/yabause/c68k/c68k.h"
#include <string.h>
extern u8 *jag_ram, *jag_rom; extern u32 jag_rom_size;
u32 bus_r8(u32 a, int who); u32 bus_r16(u32 a, int who); u32 bus_r32(u32 a, int who); void bus_w8(u32 a, u32 v, int who); void bus_w16(u32 a, u32 v, int who);
int cd_call(u32 pc);
#ifdef JIT68
void m68k_reset(void);
#endif
int cpu_waited;                          /* cycles a loop that waits gave away */

static u16 nowhere[0x8000];              /* what lies where nothing is: a jump to itself */
static u32 FASTCALL rb(u32 a) { return bus_r8(a, 0); }
static u32 FASTCALL rw(u32 a) { return bus_r16(a, 0); }
static void FASTCALL wb(u32 a, u32 d) { bus_w8(a, d, 0); }
static void FASTCALL ww(u32 a, u32 d) { bus_w16(a, d, 0); }
static s32 FASTCALL vector(s32 level) { return 64; }     /* all interrupts of the Jaguar */

void cpu_map(void) {
	for (int b = 0; b < 256; b++) {
		u32 a = b << 16; const u8 *p;
		if (b < 0x80) p = jag_ram + (a & 0x1FFFFF);
		else if (a - 0x800000 < jag_rom_size) p = jag_rom + a - 0x800000;
		else p = (const u8 *)nowhere;
		C68K.Fetch[b] = (pointer)p - a;
	}
}
void cpu_reset(u32 pc, u32 sp) {
	static int ready;
	if (!ready) { for (int i = 0; i < 0x8000; i++) nowhere[i] = 0x60FE; C68k_Init(&C68K, vector); C68k_Set_ReadB(&C68K, rb); C68k_Set_ReadW(&C68K, rw); C68k_Set_WriteB(&C68K, wb); C68k_Set_WriteW(&C68K, ww); ready = 1; }
	cpu_map();
	memset(C68K.D, 0, sizeof C68K.D); memset(C68K.A, 0, sizeof C68K.A);
	C68K.Status = 0; C68K.IRQLine = 0; C68K.hunt = 0;
#ifdef JIT68
	m68k_reset();
#endif
	C68k_Set_SR(&C68K, jag_rom ? 0x2000 : 0x2700); C68k_Set_AReg(&C68K, 7, sp); C68k_Set_PC(&C68K, pc);
}
int cpu_stopped(void) { return !!(C68K.Status & (C68K_HALTED | C68K_WAITING)); }
#ifdef JIT68
#include "m68kjit.h"
void cpu_irq(int level) { C68K.IRQLine = level; C68K.Status &= ~(C68K_HALTED | C68K_WAITING); if (m68k_state == 2) C68k_Set_IRQ(&C68K, level); else m68k_interrupt(); }
void cpu_irq_off(void) { C68K.IRQLine = 0; }
void cpu_break(void) { m68k_stop(); }
int cpu_left(void) { return m68k_left(); }
int cpu_running(void) { return m68k_state; }
int cpu_run(int cycles) { s32 n = m68k_run(cycles); return n > 0 ? n : 1; }
#else
void cpu_irq(int level) { C68k_Set_IRQ(&C68K, level); }
void cpu_irq_off(void) { C68K.IRQLine = 0; }
static s32 broke;
void cpu_break(void) { if (C68K.Status & C68K_RUNNING) { broke += C68K.CycleIO + C68K.CycleSup; C68k_Release_Cycle(&C68K); } }
int cpu_left(void) { return C68K.Status & C68K_RUNNING ? C68K.CycleIO + C68K.CycleSup + broke : 0; }
int cpu_running(void) { return C68K.Status & C68K_RUNNING; }
#ifdef TRAP              /* on the PC: stop where the program first runs into nonsense, and tell how it got there */
#include <stdio.h>
#include <stdlib.h>
static int traced(int cycles) {
	static u32 ring[64], w; int done = 0;
	while (done < cycles) {
		u32 pc = C68k_Get_PC(&C68K); if (ring[(w - 1) & 63] != pc) ring[w++ & 63] = pc;
		u32 op = bus_r16(pc, 3);
		if (pc == 0x402 || pc == 0x400 || (pc > 0x1000 && !op && !bus_r32(pc + 2, 3)) || (pc >= 0x200000 && pc < 0x800000)) {
			for (int i = 0; i < 64; i++) { u32 a = ring[(w + i) & 63]; fprintf(stderr, "%06X:%04X%s", a, bus_r16(a, 3), i % 8 == 7 ? "\n" : " "); }
			for (int i = 0; i < 16; i++) fprintf(stderr, "%c%d %08X%s", i < 8 ? 'd' : 'a', i & 7, i < 8 ? C68K.D[i] : C68K.A[i - 8], i % 8 == 7 ? "\n" : " ");
			exit(9);
		}
		static int from = -1; extern u32 jag_frames; static u8 *seen; if (from < 0) { from = getenv("AT") ? atoi(getenv("AT")) : 1 << 30; seen = calloc(1 << 24, 1); }
		if (jag_frames >= from && !seen[pc]) { seen[pc] = 1; fprintf(stderr, "%06X %04X %04X %04X sr %04X d0 %08X d1 %08X a0 %08X a1 %08X sp %08X\n", pc, op, bus_r16(pc + 2, 3), bus_r16(pc + 4, 3), C68k_Get_SR(&C68K), C68K.D[0], C68K.D[1], C68K.A[0], C68K.A[1], C68K.A[7]); }
		s32 n = C68k_Exec(&C68K, 1); if (n <= 0 || cpu_stopped()) return cycles; done += n;
	}
	return done;
}
#define C68k_Exec(a, b) traced(b)
#endif
int cpu_run(int cycles) { broke = 0; s32 n = C68k_Exec(&C68K, cycles); return n < 0 ? cycles : n - broke > 0 ? n - broke : 1; }
#endif
u32 cpu_get(int n) { return n < 8 ? C68K.D[n] : n < 16 ? C68K.A[n - 8] : n == 16 ? C68k_Get_PC(&C68K) : C68k_Get_SR(&C68K); }
void cpu_set(int n, u32 v) {
	if (n < 8) C68K.D[n] = v; else if (n < 16) C68K.A[n - 8] = v; else if (n == 16) C68k_Set_PC(&C68K, v);
	else if (n == 17) { if (C68K.Status & C68K_RUNNING || cpu_running()) C68K.CycleIO -= v; }
	else C68k_Set_SR(&C68K, v);
}
#ifndef JIT68
u8 cpu_code[0x2000]; void op_list_changed(void); void risc_far_changed(u32 a, u32 e);
#ifndef RAM_SIZE
#define RAM_SIZE 0x200000
#endif
void cpu_code_changed(u32 a, u32 n) {
	if (!n || a >= RAM_SIZE) return;
	u32 e = a + n - 1; if (e >= RAM_SIZE) e = RAM_SIZE - 1;
	for (u32 p = a >> 8; p <= e >> 8; p++) {
		if (cpu_code[p] & 4) op_list_changed();
#ifdef JIT
		if (cpu_code[p] & 2) risc_far_changed(p << 8 < a ? a & ~1u : p << 8, (p << 8) + 255 > e ? e : (p << 8) + 255);
#endif
	}
}
#endif

/* ---- waiting: a loop of a few instructions that reads memory, compares and goes back. pc: where it goes back to. The answer is kept. */
static u32 code(u32 a) { return a & 0x800000 ? a - 0x800000 < jag_rom_size ? *(u16 *)(jag_rom + (a - 0x800000 & ~1u)) : 0x4AFC : *(u16 *)(jag_ram + (a & 0x1FFFFE)); }
static int ea_words(u32 ea, int size) {      /* extra words of an address without side effects, -1: something else */
	switch (ea >> 3 & 7) { case 0: case 2: return 0; case 1: return 0; case 5: case 6: return 1; case 7: return (ea & 7) == 0 ? 1 : (ea & 7) == 1 ? 2 : (ea & 7) == 2 || (ea & 7) == 3 ? 1 : (ea & 7) == 4 ? size == 2 ? 2 : 1 : -1; }
	return -1;
}
static int look(u32 from, u32 to) {
	u32 written = 0, used = 0;
	for (u32 a = from; a < to; ) {
		u32 op = code(a); int size, w; a += 2;
		if ((op & 0xFF00) == 0x4A00 && (size = op >> 6 & 3) < 3) { if ((w = ea_words(op, size)) < 0) return 0; a += w * 2; if ((op & 0x38) == 0) used |= (1 << (op & 7)) & ~written; continue; }            /* tst */
		if ((op & 0xF000) == 0xB000 && (op >> 6 & 7) < 3) { if ((w = ea_words(op, op >> 6 & 3)) < 0) return 0; a += w * 2; used |= 1 << (op >> 9 & 7) & ~written; if ((op & 0x38) == 0) used |= (1 << (op & 7)) & ~written; continue; }  /* cmp */
		if ((op & 0xFF00) == 0x0C00 && (size = op >> 6 & 3) < 3) { a += size == 2 ? 4 : 2; if ((w = ea_words(op, size)) < 0) return 0; a += w * 2; if ((op & 0x38) == 0) used |= (1 << (op & 7)) & ~written; continue; }  /* cmpi */
		if ((op & 0xFFC0) == 0x0800) { a += 2; if ((w = ea_words(op, 0)) < 0) return 0; a += w * 2; if ((op & 0x38) == 0) used |= (1 << (op & 7)) & ~written; continue; }                                            /* btst # */
		if ((op & 0xFFF8) == 0x0240 || (op & 0xFFF8) == 0x0280) { a += op & 0x80 ? 4 : 2; used |= 1 << (op & 7) & ~written; written |= 1 << (op & 7); continue; }                                                       /* andi Dn */
		if ((op & 0xC1C0) == 0 && op >> 12 & 3) { size = (op >> 12 & 3) == 2 ? 2 : 1; if ((w = ea_words(op, size)) < 0) return 0; a += w * 2; if ((op & 0x38) == 0) used |= (1 << (op & 7)) & ~written; written |= 1 << (op >> 9 & 7); continue; }   /* move ,Dn */
		if (op == 0x4E71) continue;
		if ((op & 0xF000) == 0x6000 && a - 2 + 2 >= to) continue;                     /* the branch */
		return 0;
	}
	return !(used & written);
}
int cpu_waits(u32 pc, s32 by) {
	static u32 at[16]; static u8 yes[16]; u32 k = pc >> 1 & 15, key = pc << 8 | (by & 255);
	if (at[k] != key || C68K.hunt) { at[k] = key; C68K.hunt = 0; yes[k] = look(pc, pc - by); }
	return yes[k];
}

/* ---- for state.c */
void state_io(void *p, u32 n);
void cpu_state(int load) {
	u32 pc = cpu_get(16); state_io(&C68K, (u8 *)&C68K.PC - (u8 *)&C68K); state_io(&C68K.Status, (u8 *)&C68K.Read_Byte - (u8 *)&C68K.Status); state_io(&pc, 4);
	if (!load) return;
	cpu_map(); C68k_Set_PC(&C68K, pc);
#ifdef JIT68
	m68k_reset();
#endif
}
