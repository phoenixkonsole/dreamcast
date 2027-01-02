/* Runs random programs of the SH-2 through the interpreter and through the recompiler and compares everything they
 * leave behind. Then both have to finish the same work, for the speed. Output on the serial console:
 *   make -C saturn jit-test && FLYCAST=... scripts/test-flycast.sh build/saturn/jit.elf */
#include <kos.h>
#include <stdlib.h>
#include "sh2core.h"
#include "sh2int.h"
#include "vdp1.h"
#include "vdp2.h"
#include "scsp.h"
#include "cdbase.h"
#include "m68kc68k.h"
#include "peripheral.h"
#include "yabause.h"
#include "saturn.h"
#include "sh2jit.h"
#include "disc.h"
#include "cs2.h"
#include "scu.h"
#include "stub.h"
#include "m68kjit.h"

SH2Interface_struct *SH2CoreList[] = { &SH2Jit, NULL };
int m68k_test(int first, int tests);              /* jit68.c */
int dsp_test(int first, int tests);               /* jitdsp.c */
static u32 seed = 1;
static u32 rnd(void) { return seed = seed * 1103515245u + 12345u ^ seed >> 13; }
static u32 in(u32 n) { return (rnd() >> 7) % n; }
static u32 pc; static int len, pointers;
static u16 prog[4096];
/* Flycast's own recompiler drops a div1 whose result is not used, and its Q with it: a mistake there is one of ours only
 * when it also shows with -config config:Dynarec.Enabled=no */
#define CODE 0x06010000
static void w(u32 v) { prog[len++] = v; }
/* pointers: R4, R5 (R13, R14 in the second half), stack R15, GBR. R0 is an index where one is needed. */
static const u8 ptrs[] = { 4, 5, 9, 14, 15 };
static int val(void) { static const u8 v[] = { 0, 1, 2, 3, 6, 7, 8, 10, 11, 12, 13 }; return v[in(11)]; }
static int ptr(void) { return ptrs[in(5)]; }

static int simple(int slot) {              /* one instruction, or a few outside of a delay slot */
	int n = val(), m = in(4) ? val() : ptr(), p = ptr(), s = in(3), k;
	switch (in(44)) {
	case 0: w(0x300C | n << 8 | m << 4); break;
	case 1: w(0x3008 | n << 8 | m << 4); break;
	case 2: w(0x7000 | n << 8 | in(256)); break;
	case 3: w(0x7000 | p << 8 | ((in(17) - 8) * 4 & 255)); break;
	case 4: { static const u8 o[] = { 9, 10, 11, 13 }; w(0x2000 | n << 8 | m << 4 | o[in(4)]); break; }
	case 5: { static const u8 o[] = { 8, 12, 7 }; w(0x2000 | n << 8 | m << 4 | o[in(3)]); break; }
	case 6: { static const u8 o[] = { 0, 2, 3, 6, 7 }; w(0x3000 | n << 8 | m << 4 | o[in(5)]); break; }
	case 7: { static const u8 o[] = { 4, 10, 11, 14, 15 }; { int q = o[in(5)]; if (q == 4 && m == n) m = n ? 0 : 1; w(0x3000 | n << 8 | m << 4 | q); } break; }
	case 8: { static const u8 o[] = { 0x00, 0x20, 0x01, 0x21, 0x04, 0x05, 0x24, 0x25, 0x10, 0x11, 0x15 }; w(0x4000 | n << 8 | o[in(11)]); break; }
	case 9: { static const u8 o[] = { 0x08, 0x18, 0x28, 0x09, 0x19, 0x29 }; w(0x4000 | n << 8 | o[in(6)]); break; }
	case 10: { static const u8 o[] = { 3, 7, 8, 9, 10, 11, 12, 13, 14, 15 }; w(0x6000 | n << 8 | m << 4 | o[in(10)]); break; }
	case 11: w(0xE000 | n << 8 | in(256)); break;
	case 12: { static const u8 o[] = { 0x88, 0xC8, 0xC9, 0xCA, 0xCB }; w(o[in(5)] << 8 | in(256)); break; }
	case 13: { static const u16 o[] = { 0x0008, 0x0018, 0x0019, 0x0028 }; w(o[in(4)]); break; }
	case 14: w(0x0029 | n << 8); break;
	case 15: { static const u16 o[] = { 0x0007, 0x200E, 0x200F, 0x3005, 0x300D }; w(o[in(5)] | n << 8 | m << 4); break; }
	case 16: w(0x000A | n << 8 | in(3) << 4); break;
	case 17: { static const u16 o[] = { 0x400A, 0x401A, 0x402A }; w(o[in(3)] | n << 8); break; }
	/* memory */
	case 18: case 19: w(0x6000 | n << 8 | p << 4 | s); break;
	case 20: case 21: w(0x2000 | p << 8 | m << 4 | s); break;
	case 22: case 23: w(0x5000 | n << 8 | p << 4 | in(16)); break;
	case 24: case 25: w(0x1000 | p << 8 | m << 4 | in(16)); break;
	case 26: w(0x8000 | in(2) << 8 | p << 4 | in(16)); break;
	case 27: w(0x8400 | in(2) << 8 | p << 4 | in(16)); break;
	case 28: w(0xC000 | in(3) << 8 | in(256)); break;
	case 29: w(0xC400 | in(3) << 8 | in(256)); break;
	case 30: if (slot) { w(0x6006 | n << 8 | p << 4); break; } w(0x6004 | n << 8 | p << 4 | s); if (s < 2) w(0x7000 | p << 8 | (4 - (1 << s))); break;
	case 31: if (slot) { w(0x2006 | p << 8 | m << 4); break; } w(0x2004 | p << 8 | m << 4 | s); if (s < 2) w(0x7000 | p << 8 | ((-4 + (1 << s)) & 255)); break;
	case 32: { static const u8 o[] = { 0x02, 0x12, 0x22, 0x13, 0x06, 0x16, 0x26 }; w(0x4000 | p << 8 | o[in(7)]); break; }
	case 33: if (slot) { w(9); break; } w(0xE000 | in(32) * 4); w(0x000C | n << 8 | p << 4 | s); break;
	case 34: if (slot) { w(9); break; } w(0xE000 | in(32) * 4); w(0x0004 | p << 8 | m << 4 | s); break;
	case 35: if (slot) { w(9); break; } w(0xE000 | in(128)); w(0xCC00 | in(4) << 8 | in(256)); break;
	case 36: k = ptr(); w(0x000F | p << 8 | k << 4); break;
	case 37: if (slot) { w(9); break; } k = ptr(); w(0x400F | p << 8 | k << 4); w(0x7000 | p << 8 | 2); w(0x7000 | k << 8 | 2); break;
	case 38: w(0x0012 | n << 8); break;
	case 39: w(len & 3 ? 0x401B | p << 8 : 9); break;
	case 40: w(0x0002 | n << 8); break;
	case 41: if (slot) { w(0x0002 | n << 8); break; } if (in(4)) { w(0xE000 | (in(256) & 0xF1)); n = 0; } w(0x400E | n << 8); break;
	case 42: case 43: {                      /* the divider */
		if (slot) { w(9); break; }
		int b = val(), v = val(); k = val(); if (b == n) break;
		w(0xE080 | b << 8); w(0x7080 | b << 8); if (k == b) k = n; if (v == b) v = n; if (m == b) m = n;
		w(0x1000 | b << 8 | n << 4); w(0x1004 | b << 8 | m << 4); w(0x1000 | b << 8 | v << 4 | (in(3) ? 5 : 1)); 
		w(0x5000 | k << 8 | b << 4 | 5 + 2 * in(2)); w(0x5000 | n << 8 | b << 4 | 4 + 2 * in(2)); w(0x5001 | b << 8 | b << 4); break;
	}
	}
	return 0;
}
static void put(void) { for (int i = 0; i < len; i++) ((u16 *)(HighWram + (CODE & 0xFFFFF)))[i] = prog[i]; SH2WriteNotify(CODE, len * 2); }
static void program(int size) {
	int fix[8], nfix = 0, skips = 0;
	len = 0;
	while (len < size) {
		int k = in(12);
		if (k == 0) {                            /* over some instructions */
			static const u8 o[] = { 0x89, 0x8B, 0x8D, 0x8F };
			int c = in(4), at = len; w(0);
			if (c > 1) simple(1); 
			if (len - at > 2) len = at + 2;
			for (int i = in(6) + 1; i--; ) simple(0);
			prog[at] = o[c] << 8 | (len - at - 2);
		} else if (k == 1) {                     /* a loop, counted in R11 */
			w(0xEB00 | (1 + in(5))); int at = len;
			for (int i = in(5) + 1; i--; ) { int b = len; simple(0); for (int j = b; j < len; j++) if ((prog[j] >> 8 & 15) == 11 || (prog[j] >> 4 & 15) == 11) { len = b; w(9); } }
			w(0x4B10); 
			if (in(2)) { w(0x8B00 | ((at - len - 2) & 255)); }
			else { int j = len; w(0x8F00 | ((at - len - 2) & 255)); simple(1); len = j + 2; if ((prog[j + 1] >> 8 & 15) == 11 || (prog[j + 1] >> 4 & 15) == 11) prog[j + 1] = 9; }
		} else if (k == 2 && !in(2)) {           /* a function behind the next jump: bsr f; slot; bra on; nop; f: .. rts; slot; on: */
			int at = len; w(0); simple(1); len = at + 2; int on = len; w(0); w(9);
			prog[at] = 0xB000 | (len - at - 2);
			int f = len; for (int i = in(4) + 1; i--; ) simple(0);
			for (int j = f; j < len; j++) if ((prog[j] & 0xF0FF) == 0x402A || (prog[j] & 0xF0FF) == 0x4026) prog[j] = 9;
			w(0x000B); { int j = len; simple(1); len = j + 1; }
			prog[on] = 0xA000 | (len - on - 2);
			if ((prog[at + 1] & 0xF0FF) == 0x402A || (prog[at + 1] & 0xF0FF) == 0x4026) prog[at + 1] = 9;
		} else simple(0);
	}
	w(0xAFFE); w(9);
	put();
}
#define DATA 0x6000
#ifndef TRACE
#define TRACE 0
#endif
#ifndef FIRST
#define FIRST 0
#endif
static u8 *areas[4]; static u8 *before[4], *after[4];
static sh2regs_struct start(int mix) {
	static const u32 base[] = { 0x06020C00, 0x26021800, 0x00228C00, 0x20229800, 0x25E00C00, 0xC0000400 };
	sh2regs_struct r; memset(&r, 0, sizeof r);
	for (int i = 0; i < 16; i++) r.R[i] = in(3) ? rnd() : in(200) - 100;
	for (int i = 0; i < 5; i++) r.R[ptrs[i]] = base[mix && !in(3) ? in(6) : 0] + in(256) * 4;
	r.GBR = base[mix ? in(5) == 4 ? 5 : in(4) : 0] + in(256) * 4; r.PR = rnd(); r.MACH = rnd(); r.MACL = rnd();
	r.VBR = 0x06000000; r.SR.all = rnd() & 0x303; r.PC = CODE;
	return r;
}
static u8 cache[2][0x1000];
static void snapshot(u8 **to) { memcpy(cache[to == after], MSH2->DataArray, 0x1000); for (int i = 0; i < 4; i++) memcpy(to[i], areas[i], DATA / 2); }
static void restore(void) { memcpy(MSH2->DataArray, cache[0], 0x1000); for (int i = 0; i < 4; i++) memcpy(areas[i], before[i], DATA / 2); }

/* three sectors wait at the port of the drive, and both begin at the same place */
static block_struct sectors[3]; static partition_struct shelf; static int reads_cd, cd_from, cd_many;
static void fill_cd(void) {
	if (!Cs2Area) Cs2Area = calloc(1, sizeof *Cs2Area);
	for (int i = 0; i < 3; i++) shelf.block[i] = sectors + i;
	Cs2Area->datatranspartition = &shelf; Cs2Area->datatranstype = 0; Cs2Area->datatranssectpos = 0; Cs2Area->datanumsecttrans = 0;
	Cs2Area->datasectstotrans = cd_many; Cs2Area->datatransoffset = cd_from; Cs2Area->cdwnum = 0;
}
static int differs(sh2regs_struct r, int say) {
	SH2_struct *c = MSH2; sh2regs_struct a, b;
	extern opcodefunc opcodes[]; u32 left[3] = { 0 };
	if (reads_cd) fill_cd();
	c->regs = r; c->cycles = 0; c->NumberOfInterrupts = 0;
	SH2Jit.Exec(c, 100000); a = c->regs; snapshot(after);
	if (reads_cd) { left[0] = Cs2Area->datatransoffset; left[1] = Cs2Area->datanumsecttrans; left[2] = Cs2Area->cdwnum; fill_cd(); }
	restore();
	c->regs = r; c->cycles = 0; int steps = 0;
	while (c->regs.PC != CODE + len * 2 - 4 && steps++ < 20000) { c->instruction = *(u16 *)(HighWram + (c->regs.PC & 0xFFFFF)); opcodes[c->instruction](c); }
	b = c->regs;
	a.jT = b.jT = a.jCond = b.jCond = a.jTmp = b.jTmp = 0;
	int differ = memcmp(&a, &b, sizeof a), where = -1;
	for (int i = 0; i < 4 && where < 0; i++) if (memcmp(after[i], areas[i], DATA / 2)) for (int j = 0; j < DATA / 2; j++) if (after[i][j] != areas[i][j]) { where = i << 20 | j; break; }
	if (where < 0 && memcmp(cache[1], c->DataArray, 0x1000)) where = 0xC0000;
	if (reads_cd && (left[0] != (u32)Cs2Area->datatransoffset || left[1] != Cs2Area->datanumsecttrans || left[2] != Cs2Area->cdwnum)) { differ = 1; if (say) printf("  port %lu %lu %lu\n", (long)left[0], (long)left[1], (long)left[2]); }
	if (say) {
		if (where >= 0) printf("  memory %x\n", where);
		for (int i = 0; i < (int)(sizeof a / 4); i++) if (((u32 *)&a)[i] != ((u32 *)&b)[i]) printf("  %s%d: %08lx, should be %08lx\n", i < 16 ? "R" : "special ", i < 16 ? i : i - 16, (long)((u32 *)&a)[i], (long)((u32 *)&b)[i]);
	}
	return steps < 20000 && (differ || where >= 0);
}
/* mistakes there have been, and the divider with numbers of every size */
static void code(const u16 *c, int n) { memcpy(prog, c, n * 2); len = n; put(); }
static int places_of[4];
static int special(void) {
	int bad = 0;
	/* a constant next to a jump counts from the target: bra; mov.l @(0,PC),r1 */
	static const u16 slot[] = { 0xA002, 0xD100, 9, 9, 0xAFFE, 9, 0x1111, 0x1111, 0x2222, 0x2222 };
	sh2regs_struct r = start(0);
	code(slot, 10); len = 6; snapshot(before); u32 want = 0;
	{ u32 at = ((CODE + 8 - 2 + 4) & ~3) & 0xFFFFF; want = *(u16 *)(HighWram + at) << 16 | *(u16 *)(HighWram + at + 2); }
	MSH2->regs = r; MSH2->cycles = 0; SH2Jit.Exec(MSH2, 1000);
	if (MSH2->regs.R[1] != want) { printf("a constant in the slot of a jump: %08lx, should be %08lx\n", (long)MSH2->regs.R[1], (long)want); bad++; }
	/* a loop that counts in a variable on the stack: mov.l @(4,r15),r0; add #-1,r0; mov.l r0,@(4,r15); tst r0,r0; bf loop */
	static const u16 count[] = { 0xE078, 0x1F01, 0x50F1, 0x70FF, 0x1F01, 0x2008, 0x8BFA, 0xE255, 0xAFFE, 9 };
	code(count, 10); r = start(0); r.R[15] = 0x06020C00; MSH2->regs = r; MSH2->cycles = 0; SH2Jit.Exec(MSH2, 3000);
	if (MSH2->regs.R[2] != 0x55) { printf("a loop with its counter on the stack takes too long\n"); bad++; }
	/* divisor to 0, then 32 by 32 and 64 by 32 bits */
	static const u16 divide[] = { 0xE180, 0x7180, 0x1120, 0x1141, 0x5515, 0x5614, 0x1134, 0x1145, 0x5715, 0x5814, 0xAFFE, 9 };
	code(divide, 12);
	for (int i = 0; i < 6000 && bad < 6; i++) {
		r = start(0); r.R[2] = (s32)rnd() >> in(32); r.R[3] = (s32)rnd() >> in(32); r.R[4] = (s32)rnd() >> in(32);
		if (!in(9)) r.R[4] = 0x80000000u + in(3) - 1;
		if (!in(3)) { s64 v = (s64)(s32)r.R[2] * ((s32)rnd() >> in(32)) + in(3) - 1; r.R[3] = v >> 32; r.R[4] = v; }     /* just at the border of a result */
		snapshot(before);
		if (differs(r, 0)) { restore(); bad++; printf("%08lx%08lx / %08lx\n", (long)r.R[3], (long)r.R[4], (long)r.R[2]); differs(r, 1); }
	}
	/* variables next to the program, and a program that changes a function of its own: mov.l r1,@r4; mov.w r1,@r5; mov.b r1,@r6;
	 * mov.w r2,@r7; mov.l r1,@r11; two constants to r9 and r10, r11 points to the first; bsr; nop; mov r3,r8; bra. The function: mov #n,r3; rts; nop */
	static const u16 own[] = { 0x2412, 0x2511, 0x2610, 0x2721, 0x2B12, 0xD925, 0xDA34, 0xB017, 9, 0x6833, 0xAFFE, 9 };
	static const u8 places[] = { 0x18, 0x48, 0x60, 0x80, 0xC0, 0xF4 };
	for (int i = 0; i < 96 && bad < 6; i++) {
		SH2_struct *c = i & 1 ? SSH2 : MSH2; const u32 at = places[(i >> 1) % 6], v = rnd(), n = in(100); u16 *m = (u16 *)(HighWram + (CODE & 0xFFFFF) + at);
		if (i % 12 < 2) { for (int k = 0; k < 128; k++) prog[k] = 9; memcpy(prog, own, sizeof own); prog[32] = 0xE301; prog[33] = 0x000B; len = 128; put(); }
		m[3] = 0x5A5A; r = start(0); r.PC = CODE; r.R[1] = v; r.R[2] = 0xE300 | n; r.R[4] = CODE + at; r.R[5] = CODE + at + 4; r.R[6] = CODE + at + 6; r.R[7] = CODE + 0x40; r.R[11] = CODE + 0xA0;
		for (int k = 0; k < 2; k++) { c->regs = r; c->cycles = 0; SH2Jit.Exec(c, 1000); }      /* the block that is running keeps the old function until it is entered again */
		if (c->regs.R[8] != n || c->regs.R[9] != v || c->regs.R[10] != 0x00090009 || m[0] != v >> 16 || m[1] != (v & 0xFFFF) || m[2] != (v & 0xFFFF) || m[3] != ((v & 0xFF) << 8 | 0x5A)) {
			printf("next to the program, %d at %02lx: %lx should be %lx, constants %08lx %08lx, %04x %04x %04x %04x of %08lx\n", i, (long)at, (long)c->regs.R[8], (long)n, (long)c->regs.R[9], (long)c->regs.R[10], m[0], m[1], m[2], m[3], (long)v); bad++;
		}
	}
	/* four of them through one base register, some reach a constant of the program or its own (same) instructions: mov.l r1,@(0..12,r12); mov.l @(PC),r9; bra */
	static const u16 row[] = { 0x1C10, 0x1C11, 0x1C12, 0x1C13, 0xD925, 0xAFFE, 9 };
	static const u8 rows[] = { 0x10, 0x20, 0x40, 0x60, 0x7C, 0x80, 0x94, 0x9C, 0xA0, 0xA4, 0xC0, 0xF8 };
	for (int i = 0; i < 192 && bad < 6; i++) {
		SH2_struct *c = i & 1 ? SSH2 : MSH2; const u32 at = rows[(i >> 1) % 12], v = rnd(); u16 *m = (u16 *)(HighWram + (CODE & 0xFFFFF) + at), *k = (u16 *)(HighWram + (CODE & 0xFFFFF) + 0xA0);
		if (i % 48 < 2) { for (int j = 0; j < 136; j++) prog[j] = 9; memcpy(prog, row, sizeof row); len = 136; put(); }
		r = start(0); r.PC = CODE; r.R[1] = v; r.R[12] = CODE + at;
		for (int j = 0; j < 2; j++) { c->regs = r; c->cycles = 0; SH2Jit.Exec(c, 1000); }
		int ok = c->regs.R[9] == ((u32)k[0] << 16 | k[1]) && (at < 0x94 || at > 0xA0 || c->regs.R[9] == v);
		for (int j = 0; j < 4; j++) if (((u32)m[j * 2] << 16 | m[j * 2 + 1]) != v) ok = 0;
		if (!ok) { printf("a row next to the program, %d at %02lx: constant %08lx, %04x %04x .. %04x of %08lx\n", i, (long)at, (long)c->regs.R[9], m[0], m[1], m[7], (long)v); bad++; }
	}
	/* loops that copy or fill, of every size and between all places: [mov @Rs+,Rt or mov @Rs,Rt with add]; mov Rt,@Rd; dt Rc; bf/s; add #n,Rd */
	for (int i = 0; i < 3000 && bad < 6; i++) {
		if (!(i % 10)) {
			const int size = in(3), fill = !in(4), post = in(2), slot = in(2); int g[4], n = 0;
			for (int k = 0; k < 4; k++) { again: g[k] = in(15); for (int j = 0; j < k; j++) if (g[j] == g[k]) goto again; }
			u16 c[12]; if (!fill) c[n++] = 0x6000 | g[2] << 8 | g[0] << 4 | size | post << 2;
			c[n++] = 0x2000 | g[1] << 8 | g[2] << 4 | size; if (!fill && !post) c[n++] = 0x7000 | g[0] << 8 | 1 << size;
			if (!slot) c[n++] = 0x7000 | g[1] << 8 | 1 << size;
			c[n++] = 0x4010 | g[3] << 8; c[n] = (slot ? 0x8F00 : 0x8B00) | (-(n + 2) & 255); n++; if (slot) c[n++] = 0x7000 | g[1] << 8 | 1 << size;
			c[n++] = 0xAFFE; c[n++] = 9; code(c, n); places_of[0] = g[0]; places_of[1] = g[1]; places_of[2] = g[3]; places_of[3] = size;
		}
		static const u32 where[] = { 0x06020000, 0x26020000, 0x00228000, 0x25E00000, 0x25F00000 - 0x1000 };
		const u32 k = places_of[3], from = where[in(4)] + 400 + in(0x1400), to = in(3) ? where[in(4)] + in(0x1800) : from + in(200) - 100;
		r = start(0); r.PC = CODE; r.R[places_of[0]] = from >> k << k; r.R[places_of[1]] = to >> k << k; r.R[places_of[2]] = 1 + in(in(2) ? 12 : 3500 >> k);
		snapshot(before);
		if (differs(r, 0)) { restore(); bad++; printf("a loop that copies, %d: %08lx to %08lx, %lx of %d\n", i, (long)r.R[places_of[0]], (long)r.R[places_of[1]], (long)r.R[places_of[2]], 1 << places_of[3]); for (int j = 0; j < len; j++) printf(" %04x", prog[j]); printf("\n"); differs(r, 1); }
	}
	/* the same as the libraries have them: upwards or downwards, and ended by a counter, by a number of rounds or bytes, or by the last address */
	for (int i = 0; i < 6000 && bad < 6; i++) {
		static int size, fill, down, end, step, g[6];           /* g: from, to, value, counter, its end, one more that counts */
		if (!(i % 10)) {
			size = in(3); fill = !in(4); down = in(2); end = in(8); step = in(2) ? 1 : 1 + in(9); int n = 0;
			for (int k = 0; k < 6; k++) { again2: g[k] = in(15); for (int j = 0; j < k; j++) if (g[j] == g[k]) goto again2; }
			u16 c[16]; const int by = 1 << size, late = in(2), more = in(3); int added = 0;
			const u16 add_to = 0x7000 | g[1] << 8 | by, add_count = 0x7000 | g[3] << 8 | (end == 1 || end == 2 ? 255 : step);
			if (end > 2 && end < 7 && in(2)) { c[n++] = add_count; added = 1; }
			if (!fill) { if (down) c[n++] = 0x7000 | g[0] << 8 | (-by & 255); c[n++] = 0x6000 | g[2] << 8 | g[0] << 4 | size | (down ? 0 : in(2) * 4); if (!down && !(c[n - 1] & 4)) c[n++] = 0x7000 | g[0] << 8 | by; }
			const u16 store = 0x2000 | g[1] << 8 | g[2] << 4 | size | down << 2; int stored = end == 7 || !late;
			if (stored) c[n++] = store;
			if (end == 7 && !down) c[n++] = add_to;
			if (end == 1 || end == 2 || (end > 2 && end < 7 && !added)) c[n++] = add_count;
			if (more == 1) c[n++] = 0x7000 | g[5] << 8 | (1 + in(120));
			int met = 0, slot = 9;
			if (!end || (end == 7 && down)) c[n++] = 0x4010 | g[3] << 8;
			else if (end == 1) c[n++] = 0x4011 | g[3] << 8, met = 1;
			else if (end == 2) c[n++] = 0x4015 | g[3] << 8, met = 1;
			else { const int a = end == 7 ? g[1] : g[3], b = g[4], k = in(4); met = in(2); c[n++] = 0x3000 | (k & 1 ? 3 : 2) | (k & 2) << 1 | (met ? b << 8 | a << 4 : a << 8 | b << 4); }
			if (more == 2) slot = 0x6003 | g[5] << 8 | g[1] << 4;
			if (!stored) { if (down) slot = store; else { c[n++] = store; slot = add_to; } } else if (!down && end != 7) { if (in(2)) slot = add_to; else c[n++] = add_to; }
			c[n] = (met ? 0x8D00 : 0x8F00) | (-(n + 2) & 255); n++; c[n++] = slot; c[n++] = 0xAFFE; c[n++] = 9; code(c, n);
		}
		static const u32 where[] = { 0x06020000, 0x26020000, 0x00228000, 0x25E00000, 0x25F00000 - 0x1000, 0x25A00000, 0x05A00000 };
		const u32 from = where[in(4)] + 400 + in(0x1400), to = in(4) ? where[in(7)] + 0x1000 * down + in(0x1400) : from + in(200) - 100, rounds = in(in(2) ? 12 : 3000 >> size);
		r = start(0); r.PC = CODE; r.R[g[0]] = (from + 0x800 * down) >> size << size; r.R[g[1]] = to >> size << size; r.R[g[3]] = !end || end < 3 || end == 7 ? rounds + (!end || end == 7) : in(3) ? in(5) : 0x7FFFFFFF - in(5);
		r.R[g[4]] = end == 7 ? r.R[g[1]] + (rounds << size) : r.R[g[3]] + rounds * step;
		snapshot(before);
		if (differs(r, 0)) { restore(); bad++; printf("a loop of a library, %d: %08lx to %08lx, %lx and %lx of %d\n", i, (long)r.R[g[0]], (long)r.R[g[1]], (long)r.R[g[3]], (long)r.R[g[4]], 1 << size); for (int j = 0; j < len; j++) printf(" %04x", prog[j]); printf("\n"); differs(r, 1); }
		if (i == 5999) printf("loops that copy: %d rounds at once\n", jit_stats.copied);
	}
	/* two to four at a time, and ended when the counter or a copy of it is 0, or when it is -1 */
	for (int i = 0; i < 6000 && bad < 6; i++) {
		static int size, units, fill, down, end, step, g[5];           /* g: from, to, value, counter, its copy */
		if (!(i % 10)) {
			size = in(3); units = 1 + in(3); fill = units > 2 || in(2); down = in(2); end = in(4); step = end ? 1 : in(2) ? units << size : 1 + in(4); int n = 0;
			for (int k = 0; k < 5; k++) { again3: g[k] = k == 3 && end == 3 ? 0 : in(15); for (int j = 0; j < k; j++) if (g[j] == g[k]) goto again3; if (k < 3 && end == 3 && !g[k]) goto again3; }
			u16 c[20]; const int by = 1 << size, slot = in(2), late = end == 2; u16 rest = 9;
			if (end != 2) c[n++] = 0x7000 | g[3] << 8 | (-step & 255);
			for (int u = 0; u < units; u++) {
				if (!fill) { if (down) c[n++] = 0x7000 | g[0] << 8 | (-by & 255); c[n++] = 0x6000 | g[2] << 8 | g[0] << 4 | size | (down ? 0 : 4); }
				if (u == units - 1) { if (end == 2) { c[n++] = 0x6003 | g[4] << 8 | g[3] << 4; if (!slot) c[n++] = 0x7000 | g[3] << 8 | 255; } }
				c[n++] = 0x2000 | g[1] << 8 | g[2] << 4 | size | down << 2; const u16 add = 0x7000 | g[1] << 8 | by;
				if (!down) { if (u == units - 1 && slot && !late) rest = add; else c[n++] = add; }
			}
			if (late && slot) rest = 0x7000 | g[3] << 8 | 255;
			c[n++] = end == 3 ? 0x88FF : end == 2 ? 0x2008 | g[4] << 8 | g[4] << 4 : 0x2008 | g[3] << 8 | g[3] << 4;
			c[n] = 0x8F00 | (-(n + 2) & 255); n++; c[n++] = rest; c[n++] = 0xAFFE; c[n++] = 9; if (n > 20) { printf("too long\n"); bad++; } code(c, n);
		}
		static const u32 where[] = { 0x06020000, 0x26020000, 0x00228000, 0x25E00000, 0x25F00000 - 0x1000, 0x25A00000, 0x05A00000 };
		const u32 from = where[in(4)] + 400 + in(0x1400), to = in(4) ? where[in(7)] + 0x1000 * down + in(0x1400) : from + in(200) - 100, rounds = in(in(2) ? 12 : 1500 / (units << size));
		r = start(0); r.PC = CODE; r.R[g[0]] = (from + 0x800 * down) >> size << size; r.R[g[1]] = to >> size << size; r.R[g[3]] = end == 2 ? rounds : end == 3 ? rounds : (rounds + 1) * step;
		snapshot(before);
		if (differs(r, 0)) { restore(); bad++; printf("a loop of some at a time, %d: %08lx to %08lx, %lx of %d times %d\n", i, (long)r.R[g[0]], (long)r.R[g[1]], (long)r.R[g[3]], units, 1 << size); for (int j = 0; j < len; j++) printf(" %04x", prog[j]); printf("\n"); differs(r, 1); }
		if (i == 5999) printf("loops that copy: %d rounds at once\n", jit_stats.copied);
	}
	/* the two loops of the library of SEGA that read from the drive; the second one is for memory, too: what it goes on by is in registers */
	for (int i = 0; i < 3000 && bad < 6; i++) {
		static const u16 one[] = { 0x6012, 0x7201, 0x2302, 0x3243, 0x8FFA, 0x7304, 0xAFFE, 9 }, two[] = { 0x7401, 0x62D2, 0x3463, 0x2E22, 0x3E5C, 0x8FF9, 0x3D7C, 0xAFFE, 9 };
		static const u32 where[] = { 0x06020000, 0x26020000, 0x00228000, 0x25E00000, 0x25A00000, 0x05A00000 };
		const int kind = i / 5 % 3; if (!(i % 5)) { jit_flush(); if (kind) code(two, 9); else code(one, 8); for (int k = 0; k < 3; k++) { sectors[k].size = k == 1 ? 2336 : 2048; for (int j = 0; j < 2352; j++) sectors[k].data[j] = rnd() >> 9; } }
		const u32 to = where[in(6)] + 400 + in(0x400) * 4, rounds = in(in(3) ? 1100 : 12), port = in(40) ? 0x25818000 : 0x25890008, ram = where[in(3)] + 0x1000 + in(0x200) * 4;
		reads_cd = 1; cd_from = in(2) ? 0 : in(500) * 4; cd_many = in(8) ? 3 : in(3);
		r = start(0); r.PC = CODE;
		if (!kind) { r.R[1] = port; r.R[2] = 0; r.R[4] = rounds; r.R[3] = to; }
		else { const int mem = in(2); r.R[13] = mem ? ram : port; r.R[7] = mem ? 4 : in(20) ? 0 : 8; r.R[4] = 0; r.R[6] = rounds; r.R[14] = to; r.R[5] = in(20) ? 4 : in(3) * 4; }
		snapshot(before);
		if (differs(r, 0)) { restore(); bad++; printf("a loop from the drive, %d: to %08lx, %ld rounds, from %d of %d\n", i, (long)to, (long)rounds, cd_from, cd_many); differs(r, 1); }
		reads_cd = 0;
		if (i == 2999) printf("loops from the drive: %d rounds at once\n", jit_stats.copied);
	}
	/* loops that only wait and read the same place for it */
	int waited = 0;
	for (int i = 0; i < 2000 && bad < 6; i++) {
		static const u16 waits[4][9] = { { 0xA002, 9, 0x74FF, 0x63E2, 0x2448, 0x8BFB, 0xAFFE, 9, 9 }, { 0x63E2, 0x4410, 0x8BFC, 0xAFFE, 9, 9, 9, 9, 9 }, { 0xA002, 9, 0x63E1, 0x74FE, 0x4415, 0x89FB, 0xAFFE, 9, 9 }, { 0x63E0, 0x4410, 0x8FFC, 0x7201, 0xAFFE, 9, 9, 9, 9 } };
		static const u8 lens[] = { 8, 5, 8, 6 }; static const u32 where[] = { 0, 0x20000000, 0x06020000, 0x26020000, 0x00228000, 0x25E00000, 0x25C00000 };
		const int kind = i / 5 & 3, before_ = jit_stats.copied; if (!(i % 5)) { code(waits[kind], lens[kind]); jit_flush(); }
		r = start(0); r.PC = CODE; r.R[14] = where[in(7)] + in(64) * 4; r.R[4] = 1 + in(in(2) ? 40 : 1200); if (!kind) r.R[2] = 0;
		snapshot(before);
		if (differs(r, 0)) { restore(); bad++; printf("a loop that waits, %d: %08lx, %ld rounds\n", i, (long)r.R[14], (long)r.R[4]); differs(r, 1); }
		waited += jit_stats.copied - before_;
	}
	printf("loops that wait: %d rounds at once\n", waited); if (!waited) bad++;
	/* the shortest ones: dt, bf/s, mov @-; mov @-, dt, bf; mov, dt, bf/s, add */
	waited = 0;
	for (int i = 0; i < 3000 && bad < 6; i++) {
		static const u16 forms[4][6] = { { 0x4710, 0x8FFD, 0x2614, 0xAFFE, 9, 9 }, { 0x2616, 0x4710, 0x8BFC, 0xAFFE, 9, 9 }, { 0x2615, 0x4710, 0x8BFC, 0xAFFE, 9, 9 }, { 0x2612, 0x4710, 0x8FFC, 0x7604, 0xAFFE, 9 } };
		static const u32 where[] = { 0x06020000, 0x26020000, 0x00228000, 0x25E00000, 0x25C00000, 0x05E00000, 0x25A00000 };
		const int kind = i / 5 & 3, size = kind ? 4 >> (kind == 2) : 1, before_ = jit_stats.copied; if (!(i % 5)) { code(forms[kind], 6); jit_flush(); }
		r = start(0); r.PC = CODE; r.R[7] = 1 + in(in(3) ? 40 : 4096 / size); r.R[6] = where[in(7)] + 0x1800 + in(0x400) * size;
		snapshot(before);
		if (differs(r, 0)) { restore(); bad++; printf("short form %d, %d: to %08lx, %ld rounds\n", kind, i, (long)r.R[6], (long)r.R[7]); differs(r, 1); }
		waited += jit_stats.copied - before_;
	}
	printf("the shortest loops: %d rounds at once\n", waited);
	/* down to an address, the cache made to forget, and a wait for a line */
	waited = 0; int each[3] = { 0 };
	for (int i = 0; i < 6000 && bad < 6; i++) {
		static const u16 downs[6] = { 0x3127, 0x3123, 0x3126, 0x3122, 0x3213, 0x3217 };      /* r1 > r2, >=, hi, hs; not r2 >= r1, not r2 > r1 */
		static const u32 where[] = { 0x06020000, 0x26020000, 0x00228000, 0x25E00000, 0x25C00000, 0x05E00000, 0x25A00000 };
		const int kind = i / 5 % 3, form = i / 15 % 6, size = form & 1 ? 2 : 4, before_ = jit_stats.copied; int line = in(260);
		if (!(i % 5)) {
			u16 a[] = { 0x2136 - (size == 2), downs[form], form < 4 ? 0x8DFC : 0x8FFC, 0x6FE3, 0xAFFE, 9 }, b[] = { 0x2462, 0x7410, form & 1 ? 0x3452 : 0x3543, form & 1 ? 0x8BFB : 0x89FB, 0xAFFE, 9 }, c[] = { 0x4110, 0x8906, 0x6231, 0x6271, 0x622D, 0x3240, 0x8FF8, 0xE001, 0xAFFE, 9 };
			if (kind == 0) code(a, 6); else if (kind == 1) code(b, 6); else code(c, 10); jit_flush();
		}
		r = start(0); r.PC = CODE; const u32 rounds = in(3) ? in(40) : in(2000);
		if (kind == 0) { r.R[2] = where[in(7)] + 0x400 + in(0x100) * size; r.R[1] = r.R[2] + rounds * size + (in(8) ? 0 : in(3) - 1) * size; }
		else if (kind == 1) { r.R[4] = (in(4) ? 0x40000000 | where[in(3)] : where[in(7)]) + in(0x80) * 4; r.R[5] = r.R[4] + (in(4) ? rounds : in(20)) * 16 + in(3) * 4; }
		else { r.R[1] = 1 + rounds; r.R[3] = 0x25F80002; r.R[7] = in(20) ? 0x25F8000A : 0x06020010; r.R[4] = in(3) ? 300 : line; }
		yabsys.LineCount = line;
		snapshot(before);
		if (differs(r, 0)) { restore(); bad++; printf("down, purge or line: kind %d form %d, %d: r1 %08lx r2 %08lx r4 %08lx r5 %08lx\n", kind, form, i, (long)r.R[1], (long)r.R[2], (long)r.R[4], (long)r.R[5]); differs(r, 1); }
		each[kind] += jit_stats.copied - before_;
	}
	printf("down to an address, forget, a line: %d %d %d rounds at once\n", each[0], each[1], each[2]);
	/* the stack holds where to, from where and how often; one register for the value and the counter; within the memory of the VDPs, over each other, odd to even */
	waited = 0;
	for (int i = 0; i < 4000 && bad < 6; i++) {
		static const u16 forms[3][16] = { { 0xA006, 9, 0x53F2, 0x33EC, 0x52F1, 0x32EC, 0x6120, 0x2310, 0x7E01, 0x63F2, 0x3E32, 0x8BF5, 0xAFFE, 9 }, { 0x6174, 0x2610, 0x7601, 0x6133, 0x2118, 0x8FF9, 0x73FF, 0xAFFE, 9 }, { 0x6175, 0x2611, 0x7602, 0x6133, 0x2118, 0x8FF9, 0x73FF, 0xAFFE, 9 } };
		static const u8 lens[] = { 14, 9, 9 }; static const u32 where[] = { 0x06020000, 0x26020000, 0x00228000, 0x25E00000, 0x25C00000, 0x05E00000, 0x25A00000 };
		const int kind = i / 8 % 3, unit = kind == 2 ? 2 : 1, before_ = jit_stats.copied; if (!(i % 8)) { code(forms[kind], lens[kind]); jit_flush(); }
		else if (!in(3)) { SH2Jit.Reset(SSH2); code(forms[kind], lens[kind]); }      /* what was given up for a while is tried again */
		r = start(0); r.PC = CODE; const int near_ = i / 24 & 1 ? in(6) > 0 : in(3) == 0; u32 a = where[in(6)] + 0x400 + in(0x400) * unit, t = near_ ? a + (in(40) - (in(4) ? 0 : 20)) * unit : where[in(7)] + 0x400 + in(0x400) * unit; const u32 rounds = in(4) ? 1 + in(60) : 1 + in(1500 / unit);
		if (!kind) {
			const u32 sp = (in(9) ? 0x06021C00 : (t & ~3) - 8) & 0x0FFFFFFF, e = in(20) ? rounds : 0; r.R[15] = sp; r.R[14] = in(3) ? 0 : in(rounds);
			if (!in(9) || (sp >> 20) != 0x60) { r.R[15] = 0x06021C00; }
			const u32 b = r.R[15]; MappedMemoryWriteLongNocache(MSH2, b, e); MappedMemoryWriteLongNocache(MSH2, b + 4, a); MappedMemoryWriteLongNocache(MSH2, b + 8, t);
		} else { r.R[7] = a; r.R[6] = t; r.R[3] = rounds - 1; }
		snapshot(before);
		if (differs(r, 0)) { restore(); bad++; printf("form %d, %d: from %08lx to %08lx, %ld rounds, stack %08lx\n", kind, i, (long)a, (long)t, (long)rounds, (long)r.R[15]); differs(r, 1); }
		waited += jit_stats.copied - before_;
	}
	printf("loops of other forms: %d rounds at once\n", waited);
	/* given up because it writes over the stack it goes by, and after a reset done at once again */
	int anew = 0;
	for (int i = 0; i < 40; i++) {
		static const u16 c[] = { 0xA006, 9, 0x53F2, 0x33EC, 0x52F1, 0x32EC, 0x6120, 0x2310, 0x7E01, 0x63F2, 0x3E32, 0x8BF5, 0xAFFE, 9 };
		code(c, 14); if (!(i & 7)) jit_flush();
		for (int k = 0; k < 7; k++) {
			if (k == 6) { SH2Jit.Reset(SSH2); code(c, 14); }
			r = start(0); r.PC = CODE; r.R[15] = 0x06021C00; r.R[14] = 0;
			MappedMemoryWriteLongNocache(MSH2, 0x06021C00, k < 6 ? 40 : 1000); MappedMemoryWriteLongNocache(MSH2, 0x06021C04, 0x06020400 + i * 4); MappedMemoryWriteLongNocache(MSH2, 0x06021C08, k < 6 ? 0x06021C10 : 0x06024400);
			snapshot(before); const int before_ = jit_stats.copied; if (differs(r, 0)) { restore(); bad++; printf("given up and done again: wrong\n"); }
			if (k == 6) anew += jit_stats.copied - before_;
		}
	}
	printf("given up, done again after a reset: %d rounds at once\n", anew); if (anew < 30000) bad++;
	if (jit_stats.copied < 500000) { printf("loops that copy: only %d rounds at once\n", jit_stats.copied); bad++; }
	/* a loop that only counts: dt Rn; bf to it; mov #0x55,Rm; bra. All of its rounds are done at once, and have to end where they would one by one: 4 cycles each */
	for (int i = 0; i < 4000 && bad < 6; i++) {
		static int g; if (!(i % 50)) { g = i / 50 & 15; const u16 c[] = { 0x4010 | g << 8, 0x8BFD, 0xE055 | (g ^ 1) << 8, 0xAFFE, 9 }; code(c, 5); }
		SH2_struct *c = in(2) ? MSH2 : SSH2; const u32 most = 1 + in(in(2) ? 40 : 3000), rounds = in(9) ? in(in(2) ? 12 : 900) : rnd(), before = (most + 3) / 4;
		const int ends = rounds - 1 < before; r = start(0); r.PC = CODE; r.R[g] = rounds; r.R[g ^ 1] = 7; c->regs = r; c->cycles = 0; c->NumberOfInterrupts = 0; SH2Jit.Exec(c, most);
		if (!ends && rounds - before < 257 && !c->regs.R[g] && c->cycles == before * 4 + (rounds - before) * 4 - 2 && c->regs.PC == CODE + 4) continue;      /* count_down() */
		if (c->regs.R[g] != (ends ? 0 : rounds - before) || (ends ? c->cycles >= most && c->regs.PC == CODE : c->regs.R[g ^ 1] != 7 || c->regs.PC != CODE || c->cycles != before * 4)) {
			printf("a loop that counts, %d: r%d %lx of %lx in %lu cycles, PC %lx, %lu cycles\n", i, g, (long)c->regs.R[g], (long)rounds, (unsigned long)most, (long)c->regs.PC, (unsigned long)c->cycles); bad++;
		}
	}
	/* a program that starts in the middle of a word whose other half is a variable, and changes: mov #n,r3; mov.w @(PC),r9; bra */
	static const u16 half[] = { 0, 0xE300, 0x9904, 0xAFFE, 9, 9, 9, 9, 0, 9 };
	code(half, 10); extern u32 jit_c_ww(SH2_struct *sh, u32 a, u32 v);
	for (int i = 0; i < 200 && bad < 6; i++) {
		const u32 n = i < 20 ? i : in(3), v = in(65536);
		jit_c_ww(MSH2, CODE + 2, 0xE300 | n); jit_c_ww(MSH2, CODE, rnd()); if (in(2)) jit_c_ww(MSH2, CODE + 16, v);
		r = start(0); r.PC = CODE + 2; MSH2->regs = r; MSH2->cycles = 0; SH2Jit.Exec(MSH2, 1000);
		if (MSH2->regs.R[3] != n || MSH2->regs.R[9] != (u32)(s32)*(s16 *)(HighWram + ((CODE + 16) & 0xFFFFF))) { printf("half a word, %d: %lx should be %lx, constant %lx\n", i, (long)MSH2->regs.R[3], (long)n, (long)MSH2->regs.R[9]); bad++; }
	}
	/* a function that is too long to become part of its callers and gets other instructions, one of nine sets, for one or many calls:
	 * bsr; mov #1,r1; bsr; nop; bra. The function: mov #a,r3; ..; add #b,r3; ..; add r3,r8; ..; rts; nop. Sometimes it is written as a whole, with another end */
	for (int i = 0, a = 0, b = 0, end = 0, calls = 0; i < 4000 && bad < 6; i++) {
		static const u16 twice[] = { 0xB07E, 0xE101, 0xB07C, 9, 0xAFFE, 9 };
		if (!(i % 400)) { for (int j = 0; j < 0xC0; j++) prog[j] = 9; memcpy(prog, twice, sizeof twice); prog[0x80] = 0xE300 | a; prog[0x84] = 0x7300 | b; prog[0x86] = 0x383C; prog[0xB0] = 0x7900 | (end = i / 400); prog[0xB1] = 0xB; len = 0xC0; put(); }
		if (--calls < 0) { calls = in(3) ? 0 : in(12); if (in(3)) jit_c_ww(MSH2, CODE + 0x100, 0xE300 | (a = in(3))); if (in(3)) jit_c_ww(SSH2, CODE + 0x108, 0x7300 | (b = in(3) * 8)); }
		SH2_struct *c = in(4) ? MSH2 : SSH2; r = start(0); r.PC = CODE; c->regs = r; c->cycles = 0; SH2Jit.Exec(c, 1000);
		if (c->regs.R[8] != r.R[8] + 2 * (a + b) || c->regs.R[3] != a + b || c->regs.R[9] != r.R[9] + 2 * end) { printf("a function in variants, %d: %lx should be %lx, end %lx, %lx\n", i, (long)c->regs.R[3], (long)(a + b), (long)(c->regs.R[9] - r.R[9]), (long)(2 * end)); bad++; }
		static int made; if (i == 100) made = jit_stats.blocks; if (i == 399 && jit_stats.blocks - made > 12) { printf("variants: %d blocks made for them\n", jit_stats.blocks - made); bad++; }
	}
	/* addresses that are constants of the program, often right next to it or in its own constant (the one for r11), against the interpreter:
	 * r4, r5, r6 = @(PC); mov.b r1,@r4; mov.w r2,@r5; mov.l r3,@(4,r6); mov.b @r4,r8; mov.w @r5,r9; mov.l @(4,r6),r10; mov.l @(PC),r11; bra */
	static const u16 near[] = { 0xD407, 0xD508, 0xD608, 0x2410, 0x2521, 0x1631, 0x6840, 0x6951, 0x5A61, 0xDB06, 0xAFFE, 9, 9, 9, 9, 9, 0, 0, 0, 0, 0, 0, 0x1234, 0x5678 };
	extern opcodefunc opcodes[]; static u16 mem[3][0x300]; u16 *const here = (u16 *)(HighWram + (CODE & 0xFFFFF));
	for (int i = 0; i < 3000 && bad < 6; i++) {
		if (!(i & 7)) {
			for (int k = 24; k < 0x300; k++) prog[k] = rnd();
			memcpy(prog, near, sizeof near); len = 0x300;
			for (int k = 0; k < 3; k++) {
				u32 to = CODE + (in(3) ? 0x2C + in(0x60) : 0x30 + in(0x500)) & (k ? k == 2 ? ~3u : ~1u : ~0u);
				if (k == 2) to -= 4; if (!in(4)) to |= 0x20000000; if (!in(6)) to = 0x00228000 + (in(0x400) & (k ? ~3u : ~0u));
				prog[16 + k * 2] = to >> 16; prog[17 + k * 2] = to;
			}
			put();
		}
		SH2_struct *c = in(4) ? MSH2 : SSH2; sh2regs_struct a, b; r = start(0); r.PC = CODE; if (in(2)) r.R[3] = r.R[2] = r.R[1] = 0;
		memcpy(mem[0], here, sizeof mem[0]); static u16 low[2][0x210]; memcpy(low[0], LowWram + 0x28000, sizeof low[0]);
		for (int k = 0; k < 2; k++) { c->regs = r; c->cycles = 0; c->NumberOfInterrupts = 0; SH2Jit.Exec(c, 1000); }
		a = c->regs; memcpy(mem[1], here, sizeof mem[1]); memcpy(low[1], LowWram + 0x28000, sizeof low[1]);
		memcpy(here, mem[0], sizeof mem[0]); memcpy(LowWram + 0x28000, low[0], sizeof low[0]);
		for (int k = 0; k < 2; k++) { c->regs = r; c->cycles = 0; while (c->regs.PC != CODE + 20) { c->instruction = here[(c->regs.PC - CODE) / 2]; opcodes[c->instruction](c); } }
		b = c->regs;
		if (memcmp(a.R, b.R, sizeof a.R) || memcmp(here, mem[1], sizeof mem[1]) || memcmp(low[1], LowWram + 0x28000, sizeof low[1])) {
			printf("fixed addresses, %d: %04x%04x %04x%04x %04x%04x, r8 %lx %lx r9 %lx %lx r10 %lx %lx r11 %lx %lx\n", i, prog[16], prog[17], prog[18], prog[19], prog[20], prog[21],
				(long)a.R[8], (long)b.R[8], (long)a.R[9], (long)b.R[9], (long)a.R[10], (long)b.R[10], (long)a.R[11], (long)b.R[11]); bad++;
		}
	}
	/* films: longs into the memory of the VDP2, some of them there already, new pictures in between. The memory has to be right, and what
	 * has changed has to be known as changed in this picture, nothing else but the 32 bytes beside it: mov.l r1..r5,@(d,r6), @(d,r7); bra.
	 * Then downwards: mov.l r1,@-r6; r8; r2; add #-4,r6; mov.l @r7,r4 (that is there, too); mov.l r3,@-r6 */
	static const u16 films[2][8] = { { 0x1613, 0x1627, 0x1732, 0x1642, 0x1656, 0x1711, 0xAFFE, 9 }, { 0x2616, 0x2686, 0x2626, 0x76FC, 0x6472, 0x2636, 0xAFFE, 9 } };
	static const s8 whichs[2][6][3] = { { { 6, 1, 3 }, { 6, 2, 7 }, { 7, 3, 2 }, { 6, 4, 2 }, { 6, 5, 6 }, { 7, 1, 1 } }, { { 6, 1, -1 }, { 6, 8, -2 }, { 6, 2, -3 }, { 6, 3, -5 } } };
	static u16 is[0x1000 / 2], times[0x1000 / 32 + 1];
	for (int chip = 2; chip; chip--) {        /* then the same with the memory of the VDP1, where 128 bytes are told apart */
	u16 *const ram = (u16 *)((chip == 2 ? Vdp2Ram : Vdp1Ram) + 0x3000); const int line = chip == 2 ? 32 : 128, lines = 0x1000 / line; const u32 low = chip == 2 ? 0x05E03000 : 0x05C03000;
	for (int i = 0; i < 0x800; i++) { is[i] = rnd(); ram[i] = is[i] << 8 | is[i] >> 8; }
	SH2Jit.Reset(MSH2); jit_flush();          /* what it knows about these addresses is from other programs */
	const int bases = jit_stats.pointers;
	memset(vdp2_time, 0, sizeof vdp2_time); memset(vdp1_time, 0, sizeof vdp1_time); memset(times, 0, sizeof times); video_now = 5; jit_line[2] = 0;
	for (int i = 0; i < 8000 && bad < 6; i++) {
		const int way = i / 1000 & 1, all = way ? 4 : 6; const s8 (*which)[3] = whichs[way]; if (i % 1000 == 0) code(films[way], 8);
		SH2_struct *c = in(8) ? MSH2 : SSH2; if (!in(5)) { video_now++; jit_line[2] = 0; }
		static u32 at6, at7; if (i == 0) at6 = low, at7 = low | 0x20000000; if (in(2)) at6 = (in(4) ? low | 0x20000000 : low) + in(120) * 32 + (in(4) ? 0 : in(8) * 4); if (in(2)) at7 = in(3) ? at6 & ~31 : low + in(120) * 32;
		r = start(0); r.PC = CODE; r.R[6] = at6 + way * 32; r.R[7] = at7;
		for (int k = 0; k < all; k++) { const u32 o = (r.R[which[k][0]] & 0xFFF) + which[k][2] * 4; if (in(5) < 3) r.R[which[k][1]] = (u32)is[o / 2] << 16 | is[o / 2 + 1]; }
		for (int k = 0; k < all; k++) { const u32 o = (r.R[which[k][0]] & 0xFFF) + which[k][2] * 4, v = r.R[which[k][1]]; if (((u32)is[o / 2] << 16 | is[o / 2 + 1]) != v) times[o / line] = video_now; is[o / 2] = v >> 16; is[o / 2 + 1] = v; }
		c->regs = r; c->cycles = 0; SH2Jit.Exec(c, 1000);
		int m = -1, t = -1; for (int k = 0; k < 0x800 && m < 0; k++) if (ram[k] != (u16)(is[k] << 8 | is[k] >> 8)) m = k * 2;
		for (int k = 0; k < lines && t < 0; k++) {
			const u16 is = (chip == 2 ? vdp2_time : vdp1_time)[0x3000 / line + k]; if (is == times[k]) continue;
			if (is == video_now && ((k && times[k - 1] == is) || times[k + 1] == is)) times[k] = is; else t = k * line;
		}
		if (m >= 0 || t >= 0) { printf("a film, %d, picture %d: memory %x, changed %x, addresses %08lx %08lx\n", i, video_now, m, t, (long)at6, (long)at7); bad++; }
	}
	if (chip == 2 && jit_stats.pointers == bases) { printf("films: no group of words\n"); bad++; }
	}
	return bad;
}
/* A program goes, another one comes to its place, and then the first again: mov #k,r1; mov.w @(k,PC),r3; mov r1,r2; bra */
static int again_test(void) {
	int bad = 0; const int revived = jit_stats.revived, blocks = jit_stats.blocks; jit_flush();
	for (int i = 0; i < 3000 && bad < 6; i++) {
		const int k = in(7); const u16 c[] = { 0xE100 | (k & 3), 0x9302, 0x6213, 0xAFFE, 9, 0x1230 + k };
		if (!in(20)) { static const u8 none[64]; memcpy(HighWram + (CODE & 0xFFFFF), none, 64); SH2WriteNotify(0x06000000, 0x100000); }
		if (!in(10)) SH2Jit.Reset(SSH2);         /* then all is put aside */
		code(c, 6); sh2regs_struct r = start(0); r.PC = CODE; SH2_struct *p = in(8) ? MSH2 : SSH2; p->regs = r; p->cycles = 0; SH2Jit.Exec(p, 200);
		if (p->regs.R[2] != (k & 3) || p->regs.R[3] != 0x1230 + k) { bad++; printf("again %d, %d: %lx %lx\n", i, k, (long)p->regs.R[2], (long)p->regs.R[3]); }
	}
	printf("programs that come again: %d wrong, %d new, %d kept\n", bad, (int)(jit_stats.blocks - blocks), (int)(jit_stats.revived - revived)); return bad + (jit_stats.revived - revived < 1000);
}
/* Single values from the memories of VDP1, VDP2 and sound, and into that of the sound, which must be told about: mov @r1,r2; mov r3,@r4; bra */
extern u32 scsp_touch; extern int m68k_flush_wanted; extern u8 scsp_dirty[512], m68k_code[0x8000]; extern struct { int known; u8 looks[4096]; } scsp_rest;
static int memories_test(void) {
	static const u32 from[] = { 0x05A00000, 0x25A00000, 0x05C00000, 0x25C00000, 0x05E00000, 0x25E00000, 0x06020000, 0x00228000 }; int bad = 0;
	for (int i = 0; i < 6000 && bad < 6; i++) {
		const int size = i / 500 % 3; if (i % 500 == 0) { const u16 c[] = { 0x6210 | size, 0x2430 | size, 0xAFFE, 9 }; code(c, 4); }
		const u32 mask = ~((1u << size) - 1), n = in(4) ? 0x8000 : 0x80000, a = from[in(8)] + (in(n == 0x8000 ? n : 0x7000) & mask), to = (in(3) ? 0x05A00000 : 0x25A00000) + ((in(2) ? 0x78000 : 0) + in(0x8000) & mask), at = to & 0x7FFFF;
		for (int k = 0; k < 4; k++) ((u8 *)(a >> 20 == 0x05A || a >> 20 == 0x25A ? SoundRam : a >> 20 == 0x05C || a >> 20 == 0x25C ? Vdp1Ram : a >> 20 == 0x05E || a >> 20 == 0x25E ? Vdp2Ram : HighWram))[(a & 0x7FFFC) + k] = rnd();
		const u32 reads = size == 2 ? MappedMemoryReadLongNocache(MSH2, a) : size ? (u32)(s16)MappedMemoryReadWordNocache(MSH2, a) : (u32)(s8)MappedMemoryReadByteNocache(MSH2, a);
		const int heard = in(2), known = in(4) > 0, is_code = !in(8);
		memset(scsp_dirty, 0, sizeof scsp_dirty); scsp_rest.known = known; memset(scsp_rest.looks, 0, sizeof scsp_rest.looks); if (heard) scsp_rest.looks[at >> 7] = 1 << (at >> 4 & 7);
		m68k_flush(); if (is_code) m68k_code[at >> 4] = 0xFF;
		const u32 touched = scsp_touch, v = rnd(), beside = SoundRam[(at ^ 1) + (at & 4 ? -4 : 4)];
		sh2regs_struct r = start(0); r.PC = CODE; r.R[1] = a; r.R[3] = v; r.R[4] = to;
		SH2_struct *c = in(8) ? MSH2 : SSH2; c->regs = r; c->cycles = 0; SH2Jit.Exec(c, 200);
		const u32 is = size == 2 ? MappedMemoryReadLongNocache(MSH2, to) : size ? MappedMemoryReadWordNocache(MSH2, to) : MappedMemoryReadByteNocache(MSH2, to), want = size == 2 ? v : size ? v & 0xFFFF : v & 255;
		int dirty = 0; for (int k = 0; k < 512; k++) dirty += scsp_dirty[k] != (k == at >> 10 ? 3 : 0);
		const int overlaps = (a & 0x7FFFC) == (at & ~3u) && a >> 20 == (to >> 20 | 0) ;
		if ((!overlaps && !(((a ^ to) & 0x1FFFFFFF) < 4) && c->regs.R[2] != reads) || is != want || dirty || ((heard || !known) && scsp_touch == touched) || SoundRam[(at ^ 1) + (at & 4 ? -4 : 4)] != beside || (is_code && !m68k_flush_wanted)) {
			bad++; printf("memories %d: size %d from %08lx: %08lx for %08lx, to %08lx: %lx for %lx, dirty %d, touched %ld of %d %d, code %d %d\n", i, size, (long)a, (long)c->regs.R[2], (long)reads, (long)to, (long)is, (long)want, dirty, (long)(scsp_touch - touched), heard, known, is_code, m68k_flush_wanted); }
	}
	scsp_rest.known = 0; memset(scsp_dirty, 3, sizeof scsp_dirty); m68k_flush(); printf("single values: %d wrong\n", bad); return bad;
}
/* The SH-4 stops at odd addresses and Flycast does not, so the replacement is compared with what the processor does at right ones */
extern int odd_step(irq_context_t *c, int always);
void odd_real(u32 *r, u32 f);                 /* r0, r3 and r4 from there, the instruction, and back */
__asm__(".text\n.align 2\n_odd_real: mov.l r8,@-r15\n mov r4,r8\n sts.l pr,@-r15\n mov.l @r8,r0\n mov.l @(4,r8),r3\n jsr @r5\n mov.l @(8,r8),r4\n lds.l @r15+,pr\n"
        " mov.l r0,@r8\n mov.l r3,@(4,r8)\n mov.l r4,@(8,r8)\n rts\n mov.l @r15+,r8\n");
static int odd_test(void) {
	static const u16 ops[] = { 0x0345, 0x0346, 0x034D, 0x034E, 0x1342, 0x5432, 0x2341, 0x2342, 0x2345, 0x2346, 0x6431, 0x6432, 0x6435, 0x6436, 0x6435, 0x6332, 0x8133, 0x8533, 0x5032 };
	static const u16 jumps[] = { 0, 0xA006, 0xB006, 0x8D06, 0x8F06, 0x420B, 0x422B, 0x0203, 0x0223, 0x000B };
	static u16 code[16] __attribute__((aligned(32))); static u32 mem[2][32]; int bad = 0;
	for (int i = 0; i < sizeof ops / 2; i++) for (int j = 0; j < 10; j++) for (int t = 0; t < 2; t++) {
		const u32 at = (u32)code; irq_context_t c; memset(&c, 0, sizeof c); int k = 0;
		if (jumps[j]) code[k++] = jumps[j]; code[k++] = ops[i]; code[k++] = 0x000B; code[k++] = 9; icache_flush_range(at, sizeof code);
		for (int n = 0; n < 32; n++) mem[0][n] = mem[1][n] = n * 0x8765431;
		u32 real[3] = { 8, (u32)(mem[0] + 8), (ops[i] & 15) >= 13 && ops[i] >> 12 == 0 ? (u32)(mem[0] + 8) : 0x89ABCDEF }; u32 f = at + (jumps[j] ? 2 : 0);
		c.r[0] = real[0]; c.r[3] = real[1] + sizeof mem[0] + 1; c.r[4] = real[2] == 0x89ABCDEF ? real[2] : real[2] + sizeof mem[0] + 1; c.r[2] = 0x8C123450; c.pr = 0x8C222220; c.sr = t; c.pc = at;
		odd_real(real, f); const u32 r0 = real[0], r3 = real[1], r4 = real[2];
		const int done = odd_step(&c, 0); u32 pc = at + 2, pr = 0x8C222220;
		if (j) pc = at + 4 + (j <= 2 ? 12 : j == 3 ? t * 12 : j == 4 ? !t * 12 : 0); if (j == 5 || j == 6) pc = c.r[2]; if (j == 7 || j == 8) pc = at + 4 + c.r[2]; if (j == 9) pc = 0x8C222220;
		if (j == 2 || j == 5 || j == 7) pr = at + 4;
		int odd3 = c.r[3] - r3 - sizeof mem[0], odd4 = c.r[4] - r4 - sizeof mem[0];
		const int same3 = odd3 == 1 || c.r[3] == r3, same4 = odd4 == 1 || c.r[4] == r4;
		if (!done || c.pc != pc || c.pr != pr || c.r[0] != r0 || !same3 || !same4 || memcmp(mem[0], mem[1], sizeof mem[0])) { bad++; printf("odd address: %04x %04x wrong, %d PC %08lx %08lx r0 %08lx %08lx r3 %d r4 %d\n", jumps[j], ops[i], done, (long)c.pc, (long)pc, (long)c.r[0], (long)r0, same3, same4); }
	}
	return bad;
}
/* The DMA of the SH-2: bytes, words, longs, the same value again and again, every kind of memory. Compared with what a byte after the other gives */
static int dma_test(void) {
	static const u32 places[] = { 0x06030000, 0x00228000, 0x05E10000, 0x25E10000, 0x05C10000, 0x26030000, 0x07F30000 }; static u8 want[0x1000]; int bad = 0, fast = 0, over = 0;
	extern int ScuFillAtOnce(u32, u32, u32, int);
	for (int i = 0; i < 3000 && bad < 5; i++) {
		SH2_struct *c = in(2) ? MSH2 : SSH2; const int size = in(3), same = in(2), mask = ~((1 << size) - 1);
		const u32 a = places[in(same ? 2 : 5)] + (in(0x400) & mask), t = places[in(7)] + 0x800, b = t + (in(0x100) & mask), n = 1 + in(in(3) ? 0x100 : 5);
		for (int k = 0; k < 0x800; k += 2) { MappedMemoryWriteWordNocache(c, (a & ~0xFFFu) + k, rnd()); MappedMemoryWriteWordNocache(c, t + k, rnd()); }
		for (int k = 0; k < 0x800; k++) want[k] = MappedMemoryReadByteNocache(c, t + k);
		for (u32 k = 0; k < n << size; k++) want[b - t + k] = MappedMemoryReadByteNocache(c, a + (same ? k & ~mask : k));
		if (same) { fast += ScuFillAtOnce(a, b, n << size, size); for (int k = 0; k < 0x800; k += 2) MappedMemoryWriteWordNocache(c, t + k, 0x5555); for (int k = 0; k < 0x800; k++) if ((u32)(k - (b - t)) >= n << size) MappedMemoryWriteByteNocache(c, t + k, want[k]); }
		if (++video_now > 60000) video_now = 5; memset(vdp2_time, 0, sizeof vdp2_time); vdp2_last = 0;
		c->onchip.SAR0 = a; c->onchip.DAR0 = b; c->onchip.TCR0 = n; c->onchip.CHCR0 = 0x4001 | (same ? 0 : 0x1000) | size << 10; c->onchip.CHCR1 = 0; c->onchip.DMAOR = 1;
		DMAExec(c); int k = 0; while (k < 0x800 && MappedMemoryReadByteNocache(c, t + k) == want[k]) k++;
		if (k < 0x800 || c->onchip.SAR0 != a + (same ? 0 : n << size) || c->onchip.DAR0 != b + (n << size) || c->onchip.TCR0 || !(c->onchip.CHCR0 & 2)) {
			bad++; printf("DMA %d: %d of size %d from %08lx to %08lx, same %d: wrong at %x, SAR %08lx DAR %08lx\n", i, (int)n, size, (long)a, (long)b, same, k, (long)c->onchip.SAR0, (long)c->onchip.DAR0); }
	}
	/* onto itself a little further on, into the memory of the sound, and over the border in the middle of the work RAM */
	static u8 from_[0x1000];
	for (int i = 0; i < 2000 && bad < 5; i++) {
		static const u32 at[] = { 0x05E10000, 0x05C10000, 0x06030000, 0x00228000, 0x05A10000, 0x0607FC00, 0x0027FC00 };
		const int size = in(3), kind = in(3), unit = 1 << size, p = in(kind == 2 ? 7 : 5); const u32 t = at[kind == 1 ? 4 : p], n = 1 + in(0x600 >> size), a = kind == 0 ? t + in(0x100) * unit : (kind == 1 ? 0x06020000 : 0x0607FC00 ^ (p == 5 ? 0x06020000 ^ 0x0607FC00 : 0)) + in(0x100) * unit, b = kind == 0 ? a + (1 << in(6)) * unit : t + in(0x100) * unit;
		for (int k = 0; k < 0x1000; k += 2) { MappedMemoryWriteWordNocache(MSH2, (a & ~0x3FFu) + k, rnd()); MappedMemoryWriteWordNocache(MSH2, t + k, rnd()); }
		for (int k = 0; k < 0x1000; k++) { want[k] = MappedMemoryReadByteNocache(MSH2, t + k); from_[k] = MappedMemoryReadByteNocache(MSH2, (a & ~0x3FFu) + k); }
		if (kind == 0) for (u32 k = 0; k < n << size; k++) want[b - t + k] = want[a - t + k]; else for (u32 k = 0; k < n << size; k++) want[b - t + k] = from_[(a & 0x3FF) + (kind == 1 ? k & (unit - 1) : k)];
		if (kind == 1) fast += ScuFillAtOnce(a, b, n << size, size);
		if (++video_now > 60000) video_now = 5;
		if (kind == 1) for (int k = 0; k < 0x1000; k++) if ((u32)(k - (b - t)) < n << size) MappedMemoryWriteByteNocache(MSH2, t + k, 0x55);
		MSH2->onchip.SAR0 = a; MSH2->onchip.DAR0 = b; MSH2->onchip.TCR0 = n; MSH2->onchip.CHCR0 = 0x4001 | (kind == 1 ? 0 : 0x1000) | size << 10; MSH2->onchip.CHCR1 = 0; MSH2->onchip.DMAOR = 1;
		DMAExec(MSH2); int k = 0; while (k < 0x1000 && MappedMemoryReadByteNocache(MSH2, t + k) == want[k]) k++;
		if (k < 0x1000 || MSH2->onchip.DAR0 != b + (n << size) || MSH2->onchip.TCR0) { bad++; printf("DMA %c %d: %d of size %d from %08lx to %08lx: wrong at %x\n", "osb"[kind], i, (int)n, size, (long)a, (long)b, k); }
	}
	/* the DMA of the SCU over the borders of 512 KB */
	for (int i = 0; i < 2000 && bad < 5; i++) {
		static const u32 from[] = { 0x06080000, 0x00280000, 0x06060000, 0x05E10000 }, to[] = { 0x05E10000, 0x05C10000, 0x06080000, 0x00280000, 0x05E80000 };
		const int kf = in(4), kt = in(5), unit = kt == 2 || kt == 3 ? 4 : 2; if (kf == 3 && kt == 4) continue;      /* out of the VDP2 into the VDP2 it is the same memory */
		const u32 a = from[kf] - 0x400 + in(0x400 / unit) * unit, b = to[kt] - 0x400 + in(0x400 / unit) * unit, n = (1 + in(0x600 / unit)) * unit, t = to[kt] - 0x410;
		if (kf == 0 && kt == 2) continue; if (kf == 1 && kt == 3) continue; if (kf == 3 && kt == 0) continue;
		for (int k = 0; k < 0x1000; k += 2) { MappedMemoryWriteWordNocache(MSH2, t + k, rnd()); MappedMemoryWriteWordNocache(MSH2, from[kf] - 0x400 + k, rnd()); }
		for (int k = 0; k < 0x1000; k++) want[k] = MappedMemoryReadByteNocache(MSH2, t + k);
		for (u32 k = 0; k < n; k++) want[b - t + k] = MappedMemoryReadByteNocache(MSH2, a + k);
		if (++video_now > 60000) video_now = 5;
		ScuWriteLong(0x10, 0); ScuWriteLong(0, a); ScuWriteLong(4, b); ScuWriteLong(8, n); ScuWriteLong(12, unit == 2 ? 0x101 : 0x102); ScuWriteLong(0x14, 7); ScuWriteLong(0x10, 0x101);
		over += (a & ~0x7FFFF) != ((a + n - 1) & ~0x7FFFF) || (b & ~0x7FFFF) != ((b + n - 1) & ~0x7FFFF);
		int k = 0; while (k < 0x1000 && MappedMemoryReadByteNocache(MSH2, t + k) == want[k]) k++;
		if (k < 0x1000) { bad++; printf("DMA of the SCU %d: %ld from %08lx to %08lx: wrong at %x\n", i, (long)n, (long)a, (long)b, k); }
	}
	printf("DMA of the SCU: %d over a border\n", over);
	printf("DMA: %d wrong, %d filled at once\n", bad, fast); return bad + !fast;
}
/* Two that fail with FIRST=5300 and are no faults of the recompilers:
 * 5360: only Q differs. Flycast leaves a div1 out when its register and T are overwritten behind it, and loses Q with it.
 * 68000 5303: an eor.w to an odd address, where a 68000 would stop, changes the bsr right behind it. C68k sees that at once. */
int main(void) {
	dbgio_dev_select("scif");
	if (platform_start()) { printf("JIT TEST FAILED: start\n"); return 1; }
	areas[0] = HighWram + 0x20000; areas[1] = LowWram + 0x28000; areas[2] = Vdp2Ram; areas[3] = SoundRam;
	for (int i = 0; i < 4; i++) { before[i] = malloc(DATA / 2); after[i] = malloc(DATA / 2); for (int j = 0; j < DATA / 2; j++) areas[i][j] = rnd(); }
	int bad = m68k_test(FIRST, TESTS / 4), runs = 0;
	bad += dsp_test(FIRST, TESTS); printf("DSP: %d wrong\n", bad);
	bad += again_test(); bad += memories_test(); bad += dma_test(); bad += special(); { const int n = odd_test(); printf("odd addresses: %d wrong\n", n); bad += n; }
	for (int t = FIRST; t < FIRST + TESTS && bad < 4; t++) {
		if (t % 100 == 0) printf("%d at %d ms\n", t, (int)timer_ms_gettime64());
		seed = 1000 + t; program(4 + in(t < 300 ? 6 : 90));
		for (int k = 0; k < 4; k++) {
			sh2regs_struct r = start(k & 1);
			snapshot(before); runs++; if (0) { printf("%d.%d", t, k); for (int i = 0; i < len; i++) printf(" %04x", prog[i]); printf("\n"); }
			if (!differs(r, 0)) continue;
			bad++; printf("test %d run %d wrong, %d instructions\n", t, k, len);
			static u16 keep[4096]; int again = 1;
			while (again) for (int i = again = 0; i < len - 2; i++) if (prog[i] != 9) {   /* what of it is needed for the mistake? */
				u16 was = prog[i]; prog[i] = 9; put(); if (TRACE) printf("%d %04x\n", i, was); restore();
				if (differs(r, 0)) again = 1; else prog[i] = was;
			}
			put(); restore(); printf("test %d run %d:\n", t, k); differs(r, 1);
			for (int i = 0; i < 15; i++) printf(" %08lx", (long)r.R[i]); printf(" %08lx GBR %08lx SR %lx\n", (long)r.R[15], (long)r.GBR, (long)r.SR.all);
			for (int i = 0, e = 0; i < len; i++) if (prog[i] != 9 || i >= len - 1) printf("%s%03x:%04x", i && prog[i - 1] == 9 ? "  " : " ", i * 2, prog[i]);
			printf("\n"); restore();
			break;
		}
	}
	printf("JIT: %d runs, %d wrong. %d blocks, %d -> %d instructions, %d bases, %d deopts, %d again, %d flushes, %d killed\n", runs, bad,
	       jit_stats.blocks, jit_stats.guest, jit_stats.host, jit_stats.pointers, jit_stats.deopts, jit_stats.again, jit_stats.flushes, jit_stats.killed);
	printf(bad ? "JIT TEST FAILED\n" : "JIT TEST PASSED\n");
	return 0;
}
