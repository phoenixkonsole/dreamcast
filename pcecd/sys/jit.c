/* A recompiler for the HuC6280: stretches of the program up to the next jump become code of the SH-4.
 *
 * It does exactly what the interpreter does, to the clock: a block starts only if the clocks that are left reach its last
 * instruction, else the interpreter goes on, as it does for all that is not translated (block moves, interrupts, memory pages).
 * jittest.c compares both. The registers of the 6280 live in r8 to r14 and r4 to r7:
 *   r8 A  r9 X  r10 Y  r11 what N and Z come from  r12 &cpu (pages to read, then those to write)  r13 clocks left
 *   r14 zero page + 80  r4 C  r5 V in bit 7  r6 S  r7 the other flags; r0 to r3 are free
 * Memory that code was translated from is not written straight any more (jit_ram): a write to such a place throws all away.
 * Part of the PC Engine CD emulator for the Dreamcast, GPL v3 or later. */
#include <kos.h>
#include <arch/cache.h>
#include <malloc.h>
#include "jit.h"

#define CODE (1536 << 10)
#define BLOCKS 12288
#define TABLE 4096
JitRegs J; int jit_on; u8 *jit_ram[256]; __typeof__(jit_stats) jit_stats;
struct Fast { u32 key; void *code; } jit_table[TABLE] __attribute__((aligned(32)));
static struct { u32 key; void *code; int next; } *block; static int *first; static int blocks;
typedef struct { u32 key; u32 *at; int next; } Link; static Link *chain; static int *open_links; static int links;
static u16 *code, *code_end, *o; static u8 *heat; static u8 marks[256][32], hot[256][32];      /* 32 bytes for a bit: translated; written to although it was translated */
static int watched; int jit_heat = 3, jit_single;      /* jit_single: every block comes back, for jittest.c */
void jit_log(u32 pc, u32 a, u32 x, u32 y, u32 s, s32 left);
#define HASH(k) (((k) >> 3 ^ (k) >> 14) & (TABLE - 1))

/* ---- the way in and out, and calls of slow_read() and slow_write() */
__asm__(
	".text\n.align 2\n"
	"_jit_enter:\n"                              /* r4: the block */
	"	mov.l r8,@-r15\n mov.l r9,@-r15\n mov.l r10,@-r15\n mov.l r11,@-r15\n mov.l r12,@-r15\n mov.l r13,@-r15\n mov.l r14,@-r15\n sts.l pr,@-r15\n"
	"	mov.l 1f,r1\n mov.l 2f,r12\n mov r4,r0\n"
	"	mov.l @r1+,r8\n mov.l @r1+,r9\n mov.l @r1+,r10\n mov.l @r1+,r11\n mov.l @r1+,r13\n mov.l @r1+,r14\n"
	"	mov.l @r1+,r4\n mov.l @r1+,r5\n mov.l @r1+,r6\n mov.l @r1+,r7\n jmp @r0\n nop\n"
	".align 2\n1: .long _J\n2: .long _cpu\n"
	".align 5\n"
	"_jit_jump:\n"                               /* r0: where to, 16 bits */
	"	extu.w r0,r0\n mov #-13,r2\n mov r0,r1\n shld r2,r1\n mov r1,r3\n shll2 r3\n add r12,r3\n mov.l @r3,r3\n"
	"	tst r3,r3\n bt _jit_exit\n add r0,r3\n mov r3,r2\n shll2 r2\n add r2,r2\n or r1,r2\n"
	"	mov r2,r1\n mov #-11,r3\n shld r3,r1\n xor r2,r1\n mov.w 3f,r3\n and r3,r1\n mov.l 4f,r3\n add r3,r1\n"
	"	mov.l @r1+,r3\n cmp/eq r2,r3\n bf _jit_exit\n mov.l @r1,r1\n jmp @r1\n nop\n"
	"3: .word 0x7FF8\n.align 2\n4: .long _jit_table\n"
	"_jit_exit:\n"                               /* r0: where the program is */
	"	mov.l 1f,r1\n extu.w r0,r0\n add #44,r1\n"
	"	mov.l r0,@-r1\n mov.l r7,@-r1\n mov.l r6,@-r1\n mov.l r5,@-r1\n mov.l r4,@-r1\n mov.l r14,@-r1\n mov.l r13,@-r1\n mov.l r11,@-r1\n mov.l r10,@-r1\n mov.l r9,@-r1\n mov.l r8,@-r1\n"
	"	lds.l @r15+,pr\n mov.l @r15+,r14\n mov.l @r15+,r13\n mov.l @r15+,r12\n mov.l @r15+,r11\n mov.l @r15+,r10\n mov.l @r15+,r9\n rts\n mov.l @r15+,r8\n"
	".align 2\n1: .long _J\n"
#define KEEP "	sts.l pr,@-r15\n mov.l r4,@-r15\n mov.l r5,@-r15\n mov.l r6,@-r15\n mov.l r7,@-r15\n mov.l r2,@-r15\n mov r13,r3\n sub r2,r3\n mov.l 1f,r2\n mov.l r3,@r2\n mov r0,r4\n"
#define BACK "	mov.l 1f,r2\n mov.l @r2,r3\n mov.l @r15+,r2\n mov r3,r13\n add r2,r13\n mov.l @r15+,r7\n mov.l @r15+,r6\n mov.l @r15+,r5\n mov.l @r15+,r4\n lds.l @r15+,pr\n"
	"_jit_read:\n"                               /* r0: address, r2: clocks of the block until now; gives r1 */
	KEEP "	mov.l 2f,r3\n jsr @r3\n nop\n extu.b r0,r1\n" BACK "	rts\n nop\n"
	".align 2\n1: .long _cpu_left\n2: .long _slow_read\n"
	"_jit_store:\n"                              /* r0: address, r1: value, r2: as above; T: the block may go on */
	KEEP "	mov.l 2f,r3\n jsr @r3\n mov r1,r5\n" BACK "	rts\n cmp/pl r3\n"
	".align 2\n1: .long _cpu_left\n2: .long _slow_write\n"
	"_jit_st:\n"                                 /* the same for ST0 to ST2 */
	KEEP "	mov.l 2f,r3\n jsr @r3\n mov r1,r5\n" BACK "	rts\n cmp/pl r3\n"
	".align 2\n1: .long _cpu_left\n2: .long _jit_vdc\n");
extern char jit_jump[], jit_exit[], jit_read[], jit_store[], jit_st[]; void jit_enter(void *);
__asm__(".global _cpu_left\n.set _cpu_left, _cpu + %O0\n" :: "i"(offsetof(Cpu, left)));
void jit_vdc(int a, u8 v) { vdc_write(vce.st & pce.sgx, a, v); }

/* ---- writing code */
enum { A = 8, X, Y, NZ, CPU, LEFT, ZP, C = 4, V, S, P };
static void e(int v) { *o++ = v; }
#define OP2(name, k) static void name(int m, int n) { e(k | n << 8 | m << 4); }
OP2(MOV, 0x6003) OP2(ADD, 0x300C) OP2(SUB, 0x3008) OP2(AND, 0x2009) OP2(OR, 0x200B) OP2(XOR, 0x200A) OP2(NOT, 0x6007) OP2(EXTUB, 0x600C) OP2(EXTUW, 0x600D) OP2(TST, 0x2008) OP2(CMPHS, 0x3002) OP2(CMPGT, 0x3007) OP2(SHLD, 0x400D)
OP2(LDX, 0x000C) OP2(STX, 0x0004) OP2(LDL, 0x6002) OP2(LDB, 0x6000) OP2(STB, 0x2000)
#define OP1(name, k) static void name(int n) { e(k | n << 8); }
OP1(MOVT, 0x0029) OP1(SHLL, 0x4000) OP1(SHLR, 0x4001) OP1(SHLL2, 0x4008) OP1(SHLL8, 0x4018) OP1(SHLR8, 0x4019) OP1(JMP, 0x402B) OP1(JSR, 0x400B) OP1(CMPPL, 0x4015)
static void MOVI(int i, int n) { e(0xE000 | n << 8 | (i & 255)); }
static void ADDI(int i, int n) { e(0x7000 | n << 8 | (i & 255)); }
static void TSTI(int i) { e(0xC800 | (i & 255)); }
static void ANDI(int i) { e(0xC900 | (i & 255)); }
static void ORI(int i) { e(0xCB00 | (i & 255)); }
#define NOP 0x0009
static struct { u16 *at; u32 v; u8 size, link; u32 key; } pool[64]; static int pools;
static void lit(int size, u32 v, int n) { pool[pools].at = o; pool[pools].v = v; pool[pools].size = size; pool[pools++].link = 0; e((size == 2 ? 0x9000 : 0xD000) | n << 8); }
static void constant(int v, int n) {           /* 0 to FFFF */
	if (v < 128) MOVI(v, n); else if (v < 256) MOVI(v, n), EXTUB(n, n); else { lit(2, v, n); if (v & 0x8000) EXTUW(n, n); }
}
static void branch(u16 *at, u16 *to) { const int d = to - at - 2; *at |= (*at >> 12) == 10 ? d & 0xFFF : d & 255; if ((*at >> 12) == 8 && (d < -128 || d > 127)) pools = 999; }

/* what is done far from the straight way */
enum { READ, STORE, BAIL, VDC };
static struct { u8 kind, reg; s16 before; u16 pc, *from, *back; } far_[40]; static int fars;
static int total, slow, nzk;                  /* clocks until now; accesses that may take one more; r11 is a plain byte */
static u32 at_pc, next_pc;
static void far_call(int kind, int reg, int before, int pc) { far_[fars].kind = kind; far_[fars].reg = reg; far_[fars].before = before; far_[fars].pc = pc; far_[fars].from = o; e(kind == VDC ? 0xA000 : 0x8900); if (kind == VDC) e(NOP); far_[fars++].back = o; slow++; }
static void bail(void) { far_call(BAIL, 0, total, at_pc); far_[fars - 1].back = NULL; }

/* where an operand is: r0 the address, r1 its page. write: the page to write to */
static void page_of(int page, int write) { e(0x5000 | 1 << 8 | CPU << 4 | (page + (write ? 8 : 0))); }
static void page_dynamic(int write) { MOV(0, 1); MOVI(-13, 2); SHLD(2, 1); SHLL2(1); ADD(CPU, 1); if (write) e(0x5000 | 1 << 8 | 1 << 4 | 8); else LDL(1, 1); }
static void zp_at(int n) { MOVI(n - 128, 0); }
static void zp_index(int n, int r) { MOV(r, 0); if (n) ADDI(n, 0), EXTUB(0, 0); ADDI(-128, 0); }
static void zp16(int n) {                      /* a pointer from the zero page to r0 */
	if (!(n & 1)) { MOVI(n - 128, 0); e(0x000D | 0 << 8 | ZP << 4); EXTUW(0, 0); return; }
	MOVI(n - 128, 0); LDX(ZP, 1); MOVI(((n + 1) & 255) - 128, 0); LDX(ZP, 0); EXTUB(1, 1); EXTUB(0, 0); SHLL8(0); OR(1, 0);
}
/* gives 1 if it is in memory that is always there: then the operand is @(r0,r14) */
enum { M_IMM, M_ZP, M_ZPX, M_ZPY, M_ABS, M_ABX, M_ABY, M_IND, M_INY };
static int place(int mode, const u8 *q, int write) {
	const int n = q[1], w = n | q[2] << 8;
	switch (mode) {
	case M_ZP: zp_at(n); return 1;
	case M_ZPX: zp_index(n, X); return 1;
	case M_ZPY: zp_index(n, Y); return 1;
	case M_ABS: if (w >> 13 == 1) { const int d = w - 0x2080; if (d < 128) MOVI(d, 0); else lit(2, d, 0); return 1; } constant(w, 0); page_of(w >> 13, write); return 0;
	case M_ABX: case M_ABY: { const int r = mode == M_ABX ? X : Y, one = (w & 0x1FFF) + 255 < 0x2000;
		if (one && w >> 13 == 1) { const int d = w - 0x2080; if (d < 128) MOVI(d, 0); else lit(2, d, 0); ADD(r, 0); return 1; }
		if (one) { constant(w, 0); ADD(r, 0); page_of(w >> 13, write); return 0; }
		lit(2, w, 0); ADD(r, 0); EXTUW(0, 0); page_dynamic(write); return 0; }
	case M_IND: zp16(n); page_dynamic(write); return 0;
	default: zp16(n); ADD(Y, 0); EXTUW(0, 0); page_dynamic(write); return 0;
	}
}
static void load(int mode, const u8 *q, int d) {      /* before the clocks of the instruction are counted */
	if (mode == M_IMM) { constant(q[1], d); return; }
	if (place(mode, q, 0)) { LDX(ZP, d); EXTUB(d, d); return; }
	TST(1, 1); far_call(READ, d, total, at_pc); LDX(1, d); EXTUB(d, d); far_[fars - 1].back = o;
}
static void store(int mode, const u8 *q, int s) {     /* after counting them */
	if (place(mode, q, 1)) { STX(s, 0 + ZP); return; }
	TST(1, 1); far_call(STORE, s, total, next_pc); STX(s, 1); far_[fars - 1].back = o;
}
static void nz(int r) { MOV(r, NZ); nzk = 1; }
static void push(int r) { MOV(S, 0); ADDI(127, 0); ADDI(1, 0); STX(r, ZP); ADDI(-1, S); EXTUB(S, S); }
static void pop(int r) { ADDI(1, S); EXTUB(S, S); MOV(S, 0); ADDI(127, 0); ADDI(1, 0); LDX(ZP, r); EXTUB(r, r); }

static u32 key_of(u32 pc) { const u8 *q = cpu.rd[pc >> 13]; return q ? ((u32)(q + pc) << 3) | (u32)pc >> 13 : 0; }
static void leave(int pc) {                    /* goes on somewhere else in the program */
	pc &= 0xFFFF; lit(2, pc, 0);
	lit(4, (u32)(jit_single ? jit_exit : jit_jump), 1);
	if (!jit_single && (u32)pc >> 13 == at_pc >> 13) { const u32 k = key_of(pc); pool[pools - 1].link = 1; pool[pools - 1].key = k; for (int i = first[HASH(k)]; i >= 0; i = block[i].next) if (block[i].key == k && block[i].code) pool[pools - 1].v = (u32)block[i].code, pool[pools - 1].link = 0; }
	JMP(1); ADDI(-total, LEFT);
}
static void idle(int pc) {                     /* the program waits: all clocks are gone */
	ADDI(-total, LEFT); CMPPL(LEFT); e(0x8B00); MOVI(0, LEFT); lit(2, pc & 0xFFFF, 0); lit(4, (u32)jit_exit, 1); JMP(1); e(NOP);
}

static const u8 alu_mode[32] = { [0x09] = 1 + M_IMM, [0x05] = 1 + M_ZP, [0x15] = 1 + M_ZPX, [0x0D] = 1 + M_ABS, [0x1D] = 1 + M_ABX, [0x19] = 1 + M_ABY, [0x12] = 1 + M_IND, [0x11] = 1 + M_INY };
static const u8 mode_clocks[] = { 2, 4, 4, 4, 5, 5, 5, 7, 7 }, mode_size[] = { 2, 2, 2, 2, 3, 3, 3, 2, 2 };
#define COUNT(m) (total += mode_clocks[m], size = mode_size[m])
#define AFTER(m) next_pc = at_pc + mode_size[m]
static void compare(int r) { CMPHS(1, r); MOVT(C); MOV(r, NZ); SUB(1, NZ); EXTUB(NZ, NZ); nzk = 1; }

/* one instruction. Gives its size; 0: the interpreter does it; negative: it was the last of the block */
static int one(const u8 *q) {
	const int op = q[0]; int size = 0, m;
	next_pc = at_pc + 1;
	if ((m = alu_mode[op & 31]) && op != 0x89) {
		m--;
		if (op >> 5 == 4) { COUNT(m); AFTER(m); store(m, q, A); return size; }      /* STA */
		if (op >> 5 == 5) { load(m, q, A); COUNT(m); nz(A); return size; }
		if (op >> 5 == 3 || op >> 5 == 7) { MOV(P, 0); TSTI(8); e(0x8900 | 0); u16 *over = o - 1; bail(); far_[fars - 1].from[0] = 0xA000; e(NOP); branch(over, o); }      /* decimal */
		load(m, q, 1); COUNT(m);
		switch (op >> 5) {
		case 0: OR(1, A); break; case 1: AND(1, A); break; case 2: XOR(1, A); break;
		case 6: compare(A); return size;
		case 7: NOT(1, 1); EXTUB(1, 1);          /* A + not m + C */
		/* fall through */
		case 3: MOV(A, 2); ADD(1, A); ADD(C, A); MOV(A, V); XOR(2, V); XOR(1, 2); NOT(2, 2); AND(2, V); MOV(A, C); SHLR8(C); EXTUB(A, A); break;
		}
		nz(A); return size;
	}
	switch (op) {
	case 0xA2: m = M_IMM; goto ldx; case 0xA6: m = M_ZP; goto ldx; case 0xB6: m = M_ZPY; goto ldx; case 0xAE: m = M_ABS; goto ldx; case 0xBE: m = M_ABY; ldx: load(m, q, X); COUNT(m); nz(X); return size;
	case 0xA0: m = M_IMM; goto ldy; case 0xA4: m = M_ZP; goto ldy; case 0xB4: m = M_ZPX; goto ldy; case 0xAC: m = M_ABS; goto ldy; case 0xBC: m = M_ABX; ldy: load(m, q, Y); COUNT(m); nz(Y); return size;
	case 0xE0: m = M_IMM; goto cpx; case 0xE4: m = M_ZP; goto cpx; case 0xEC: m = M_ABS; cpx: load(m, q, 1); COUNT(m); compare(X); return size;
	case 0xC0: m = M_IMM; goto cpy; case 0xC4: m = M_ZP; goto cpy; case 0xCC: m = M_ABS; cpy: load(m, q, 1); COUNT(m); compare(Y); return size;
	case 0x86: m = M_ZP; goto stx; case 0x96: m = M_ZPY; goto stx; case 0x8E: m = M_ABS; stx: COUNT(m); AFTER(m); store(m, q, X); return size;
	case 0x84: m = M_ZP; goto sty; case 0x94: m = M_ZPX; goto sty; case 0x8C: m = M_ABS; sty: COUNT(m); AFTER(m); store(m, q, Y); return size;
	case 0x64: m = M_ZP; goto stz; case 0x74: m = M_ZPX; goto stz; case 0x9C: m = M_ABS; goto stz; case 0x9E: m = M_ABX; stz: COUNT(m); AFTER(m); MOVI(0, 3); store(m, q, 3); return size;
	case 0x89: m = M_IMM; goto bit; case 0x24: m = M_ZP; goto bit; case 0x34: m = M_ZPX; goto bit; case 0x2C: m = M_ABS; goto bit; case 0x3C: m = M_ABX;
	bit: load(m, q, 1); COUNT(m); MOV(A, NZ);
	flags: AND(1, NZ); MOVI(-128, 2); AND(1, 2); SHLL8(2); OR(2, NZ); MOV(1, V); SHLL(V); nzk = 0; return size;
	case 0x83: m = M_ZP; goto tst; case 0xA3: m = M_ZPX; goto tst; case 0x93: m = M_ABS; goto tst; case 0xB3: m = M_ABX;
	tst: load(m, q + 1, 1); total += mode_clocks[m] + 3; size = mode_size[m] + 1; constant(q[1], NZ); goto flags;
	/* change a place in memory */
#define RMW(z, zx, ab, ax) case z: m = M_ZP; break; case zx: m = M_ZPX; break; case ab: m = M_ABS; break; case ax: m = M_ABX; break;
	RMW(0x06, 0x16, 0x0E, 0x1E) RMW(0x46, 0x56, 0x4E, 0x5E) RMW(0x26, 0x36, 0x2E, 0x3E) RMW(0x66, 0x76, 0x6E, 0x7E) RMW(0xE6, 0xF6, 0xEE, 0xFE) RMW(0xC6, 0xD6, 0xCE, 0xDE)
	case 0x0A: m = 100; break; case 0x4A: m = 100; break; case 0x2A: m = 100; break; case 0x6A: m = 100; break;
	case 0x1A: ADDI(1, A); EXTUB(A, A); nz(A); total += 2; return 1; case 0x3A: ADDI(-1, A); EXTUB(A, A); nz(A); total += 2; return 1;
	case 0xE8: ADDI(1, X); EXTUB(X, X); nz(X); total += 2; return 1; case 0xCA: ADDI(-1, X); EXTUB(X, X); nz(X); total += 2; return 1;
	case 0xC8: ADDI(1, Y); EXTUB(Y, Y); nz(Y); total += 2; return 1; case 0x88: ADDI(-1, Y); EXTUB(Y, Y); nz(Y); total += 2; return 1;
	/* registers */
	case 0xAA: MOV(A, X); nz(A); total += 2; return 1; case 0xA8: MOV(A, Y); nz(A); total += 2; return 1;
	case 0x8A: MOV(X, A); nz(A); total += 2; return 1; case 0x98: MOV(Y, A); nz(A); total += 2; return 1;
	case 0xBA: MOV(S, X); nz(X); total += 2; return 1; case 0x9A: MOV(X, S); total += 2; return 1;
	case 0x02: MOV(X, 1); MOV(Y, X); MOV(1, Y); total += 3; return 1;
	case 0x22: MOV(A, 1); MOV(X, A); MOV(1, X); total += 3; return 1;
	case 0x42: MOV(A, 1); MOV(Y, A); MOV(1, Y); total += 3; return 1;
	case 0x62: MOVI(0, A); total += 2; return 1; case 0x82: MOVI(0, X); total += 2; return 1; case 0xC2: MOVI(0, Y); total += 2; return 1;
	case 0x48: push(A); total += 3; return 1; case 0xDA: push(X); total += 3; return 1; case 0x5A: push(Y); total += 3; return 1;
	case 0x68: pop(A); nz(A); total += 4; return 1; case 0xFA: pop(X); nz(X); total += 4; return 1; case 0x7A: pop(Y); nz(Y); total += 4; return 1;
	case 0x18: MOVI(0, C); total += 2; return 1; case 0x38: MOVI(1, C); total += 2; return 1; case 0xB8: MOVI(0, V); total += 2; return 1;
	case 0xD8: MOV(P, 0); ANDI(0xF7); MOV(0, P); total += 2; return 1; case 0xF8: MOV(P, 0); ORI(8); MOV(0, P); total += 2; return 1;
	case 0x78: MOV(P, 0); ORI(4); MOV(0, P); total += 2; return 1;
	case 0xEA: total += 2; return 1;
	case 0x03: case 0x13: case 0x23: total += 5; next_pc = at_pc + 2; MOVI(op == 3 ? 0 : op == 0x13 ? 2 : 3, 0); constant(q[1], 1); far_call(VDC, 1, total, next_pc); return 2;
	/* jumps */
	case 0x4C: { const u32 to = q[1] | q[2] << 8; total += 4; if (to <= at_pc && at_pc - to < 24 && to >> 13 == at_pc >> 13 && waits(q - (at_pc - to), q)) idle(to); else leave(to); return -3; }
	case 0x20: { const u32 r = at_pc + 2; MOVI(r >> 8, 1); push(1); MOVI(r, 1); push(1); total += 7; leave(q[1] | q[2] << 8); return -3; }
	case 0x44: { const u32 r = at_pc + 1; MOVI(r >> 8, 1); push(1); MOVI(r, 1); push(1); total += 8; leave(at_pc + 2 + (s8)q[1]); return -2; }
	case 0x60: pop(2); pop(1); SHLL8(1); OR(2, 1); MOV(1, 0); ADDI(1, 0); total += 7; lit(4, (u32)(jit_single ? jit_exit : jit_jump), 1); JMP(1); ADDI(-total, LEFT); return -1;
	default:
		if ((op & 0x0F) == 7) { MOVI(q[1] - 128, 3); ADD(ZP, 3); LDB(3, 0); if (op & 0x80) ORI(1 << (op >> 4 & 7)); else ANDI(~(1 << (op >> 4 & 7))); STB(0, 3); total += 7; return 2; }
		int taken, k = 2, more = 2; const int bits = (op & 0x0F) == 15;
		if (bits) { zp_at(q[1]); LDX(ZP, 0); TSTI(1 << (op >> 4 & 7)); taken = !(op & 0x80); k = 3; total += 6; }
		else switch (op) {
		case 0x80: taken = 2; total += 2; break;
		case 0x10: case 0x30: if (nzk) MOV(NZ, 0), TSTI(0x80); else lit(2, 0x8080, 0), TST(0, NZ); taken = op == 0x10; total += 2; break;
		case 0x50: case 0x70: MOV(V, 0); TSTI(0x80); taken = op == 0x50; total += 2; break;
		case 0x90: case 0xB0: TST(C, C); taken = op == 0x90; total += 2; break;
		case 0xD0: case 0xF0: if (nzk) TST(NZ, NZ); else EXTUB(NZ, 0), TST(0, 0); taken = op == 0xF0; total += 2; break;
		default: return 0;
		}
		const int d = (s8)q[k - 1]; const u32 to = at_pc + k + d; const int wait = d < 0 && d >= -20 && d <= -k && (to & 0xFFFF) >> 13 == at_pc >> 13 && waits(q + k + d, q);
		if (taken != 2) { u16 *over = o; e(taken ? 0x8B00 : 0x8900); total += more; if (wait) idle(to); else leave(to); total -= more; branch(over, o); leave(at_pc + k); }
		else { total += more; if (wait) idle(to); else leave(to); }
		return -k;
	}
	/* one of those that change a place: its value to r1, then what it becomes */
	int r = 1, there = 0;
	if (m == 100) { r = A; total += 2; size = 1; }
	else {
		there = place(m, q, 0);
		if (there) { LDX(ZP, 1); EXTUB(1, 1); }
		else { const int w = q[1] | q[2] << 8; TST(1, 1); bail();
			if (m == M_ABS || (w & 0x1FFF) + 255 < 0x2000) e(0x5000 | 2 << 8 | CPU << 4 | ((w >> 13) + 8)); else { MOV(0, 2); MOVI(-13, 3); SHLD(3, 2); SHLL2(2); ADD(CPU, 2); e(0x5000 | 2 << 8 | 2 << 4 | 8); }
			TST(2, 2); bail(); LDX(1, 1); EXTUB(1, 1); }
		total += mode_clocks[m] + 2; size = mode_size[m];
	}
	switch (op >> 5) {
	case 0: SHLL(r); MOV(r, C); SHLR8(C); EXTUB(r, r); break;
	case 1: SHLL(r); OR(C, r); MOV(r, C); SHLR8(C); EXTUB(r, r); break;
	case 2: SHLR(r); MOVT(C); break;
	case 3: SHLL8(C); OR(C, r); SHLR(r); MOVT(C); break;
	case 6: ADDI(-1, r); EXTUB(r, r); break;
	default: ADDI(1, r); EXTUB(r, r);
	}
	if (m != 100) { if (there) STX(1, ZP); else STX(1, 2); }
	nz(r);
	return size;
}

static int most_bytes(int op) { const int k = op & 15; return k == 3 ? 4 : k == 9 || k > 11 || op == 0x20 ? 3 : 2; }
static inline int is_hot(int bank, u32 a) { return hot[bank][a >> 8 & 31] >> (a >> 5 & 7) & 1; }
static void *attempt(u32 pc, int most) {
	const u8 *q = cpu.rd[pc >> 13] + pc; const u32 start = pc, key = key_of(pc); const int bank = cpu.mpr[pc >> 13];
	while ((u32)o & 7) e(NOP);
	u16 *const at = o; u16 *check, *no; int last = 0, before, n, count = 0;
	pools = fars = total = slow = 0; nzk = 0; at_pc = pc;
	check = o; MOVI(0, 0); CMPGT(0, LEFT); no = o; e(0x8B00);
	for (;;) {
		if (!(pc & 0x1FFF) && pc != start) { leave(pc); break; }      /* the next page can be somewhere else */
		if ((pc & 0x1FFF) + most_bytes(*q) > 0x2000 || is_hot(bank, pc) || is_hot(bank, pc + 3)) n = 0;
		else { at_pc = pc; before = last; last = total; n = one(q); if (!n) last = before; }
		if (n < 0) { pc -= n; break; }
		if (!n) { if (pc == start) { o = at; return NULL; } lit(2, pc, 0); lit(4, (u32)jit_exit, 1); JMP(1); ADDI(-total, LEFT); break; }
		pc += n; q += n;
		if (++count > 2) { const u32 k = key_of(pc); int i = first[HASH(k)]; while (i >= 0 && (block[i].key != k || !block[i].code)) i = block[i].next; if (i >= 0) { at_pc = pc - n; leave(pc); break; } }      /* from here on there is code already */
		if (o - at > most || total > 90 || fars > 7) { at_pc = pc - n; leave(pc); break; }
	}
	last += slow; if (last > 126) last = 126;
	*check |= last;
	branch(no, o); lit(2, start, 0); lit(4, (u32)jit_exit, 1); JMP(1); e(NOP);
	for (int i = 0; i < fars; i++) {
		branch(far_[i].from, o);
		if (far_[i].kind == BAIL) { lit(2, far_[i].pc, 0); lit(4, (u32)jit_exit, 1); JMP(1); ADDI(-far_[i].before, LEFT); continue; }
		if (far_[i].kind == READ) { lit(4, (u32)jit_read, 3); JSR(3); MOVI(far_[i].before, 2); u16 *b = o; e(0xA000); MOV(1, far_[i].reg); branch(b, far_[i].back); continue; }
		if (far_[i].reg != 1) MOV(far_[i].reg, 1);
		lit(4, (u32)(far_[i].kind == VDC ? jit_st : jit_store), 3); JSR(3); MOVI(far_[i].before, 2);
		{ u16 *stop = o; e(0x8B00); u16 *b = o; e(0xA000); e(NOP); branch(b, far_[i].back); branch(stop, o); }
		lit(2, far_[i].pc, 0); lit(4, (u32)jit_exit, 1); JMP(1); ADDI(-far_[i].before, LEFT);
	}
	if (pools > 60) { o = at; return NULL; }       /* too far for a branch: it stays with the interpreter */
	for (int size = 2; size <= 4; size += 2) {
		if (size == 4 && (u32)o & 2) e(NOP);
		for (int i = 0; i < pools; i++) {
			if (pool[i].size != size) continue;
			u16 *to = NULL; const int shared = !pool[i].link;
			if (shared) for (int k = 0; k < i; k++) if (pool[k].size == size && !pool[k].link && pool[k].v == pool[i].v) to = (u16 *)pool[k].key;
			if (!to) { to = o; if (size == 2) e(pool[i].v); else *(u32 *)o = pool[i].v, o += 2; }
			if (pool[i].link) { const int h = HASH(pool[i].key); chain[links].key = pool[i].key; chain[links].at = (u32 *)to; chain[links].next = open_links[h]; open_links[h] = links++; }
			else pool[i].key = (u32)to;
			const int d = size == 2 ? (int)(to - pool[i].at - 2) : (int)((u32)to - (((u32)pool[i].at & ~3) + 4)) >> 2;
			if (d > 255) { o = at; for (; links && chain[links - 1].at >= (u32 *)at; links--) open_links[HASH(chain[links - 1].key)] = chain[links - 1].next; return NULL; }
			*pool[i].at |= d;
		}
	}
	dcache_wback_range((u32)at, (o - at) * 2); icache_sync_range((u32)at, (o - at) * 2);
	/* the places in other blocks that lead here */
	{ int *p = open_links + HASH(key); for (int i = *p; i >= 0; i = *p) if (chain[i].key == key) { *chain[i].at = (u32)at; *p = chain[i].next; } else p = &chain[i].next; }
	/* memory that can change */
	if (jit_ram[bank] || pce.bank_w[bank] == pce.bank_r[bank]) {
		if (!jit_ram[bank]) { jit_ram[bank] = pce.bank_w[bank]; watched++; pce.bank_w[bank] = NULL; memset(marks[bank], 0, 32); cpu_remap(); }
		for (u32 a = start & 0x1FFF; a < (start & 0x1FFF) + (pc - start); a++) marks[bank][a >> 8] |= 1 << (a >> 5 & 7);
	}
	jit_stats.blocks++; jit_stats.bytes = (u32)o - (u32)code;
	return at;
}
static void *translate(u32 pc) {               /* NULL: only for the interpreter, and that is remembered */
	if (o + 1024 > code_end || blocks >= BLOCKS || links >= BLOCKS * 2 - 8) jit_flush();
	const u32 key = key_of(pc); const int h = HASH(key); void *c = NULL;
	for (int most = 78; most > 8 && !c; most /= 2) c = attempt(pc, most);
	block[blocks].key = key; block[blocks].code = c; block[blocks].next = first[h]; first[h] = blocks++;
	return c;
}
void jit_new(void) { memset(hot, 0, sizeof hot); jit_flush(); }
void jit_flush(void) {
	if (!code) return;
#ifdef STATS
	if (blocks) { int seen = 0; for (int i = 0; i < blocks; i++) seen += !block[i].code; printf("JIT flush: %d blocks %d not translated %d links %d bytes, first %lx last %lx\n", blocks, seen, links, (int)((u32)o - (u32)code), block[0].key, block[blocks - 1].key); }
#endif
	o = code; blocks = links = 0; memset(jit_table, 0, sizeof jit_table); memset(first, 0xFF, TABLE * 4); memset(open_links, 0xFF, TABLE * 4); int any = 0;
	for (int b = 0; b < 256; b++) if (jit_ram[b]) { pce.bank_w[b] = jit_ram[b]; jit_ram[b] = NULL; any = 1; }
	watched = 0; if (any) cpu_remap();
	jit_stats.flushes++;
}
void jit_banks(void) {                          /* pce.bank_w[] is new: what is watched stays so */
	if (watched) for (int b = 0; b < 256; b++) if (jit_ram[b]) { jit_ram[b] = pce.bank_w[b]; pce.bank_w[b] = NULL; }
}
void jit_loaded(int bank) { memset(hot[bank], 0, 32); if (jit_ram[bank]) jit_flush(); }      /* another program comes to this bank */
void jit_write(int bank, u32 a, u8 v) {
	jit_ram[bank][a] = v;
	if (!(marks[bank][a >> 8] >> (a >> 5 & 7) & 1)) return;
	jit_stats.hits++; hot[bank][a >> 8] |= 1 << (a >> 5 & 7);      /* what changes by the byte is left to the interpreter from now on */
	jit_flush(); cpu_look();                    /* the block that wrote is gone as well */
}
void jit_go(void) {
	while (J.left > 0) {
		const u32 pc = J.pc, page = pc >> 13, key = key_of(pc); const int bank = cpu.mpr[page];
		if (!key || bank >= 0xF7 || cpu.mpr[1] != 0xF8) return;
		const int h = HASH(key); void *c = NULL;
		if (jit_table[h].key == key) c = jit_table[h].code;
		else {
			int i = first[h]; while (i >= 0 && block[i].key != key) i = block[i].next;
			if (i >= 0) c = block[i].code; else {                                    /* only what comes three times is worth it */
				u8 *t = heat + (key >> 3 & 0xFFFF); const u8 tag = key >> 19 << 2;
				if ((*t ^ tag) & 0xFC) *t = tag;
				if ((++*t & 3) < jit_heat) return;
				*t = tag; c = translate(pc);
			}
			if (!c) return;
			jit_table[h].key = key; jit_table[h].code = c;
		}
		jit_enter(c);
#ifdef TEST_JIT
		extern int jit_trace; if (jit_trace) jit_log(J.pc, J.a, J.x, J.y, J.s, J.left);
#endif
		if (J.pc == pc) return;                     /* it did not start, or waits */
	}
}
int jit_init(void) {
	code = memalign(32, CODE); block = malloc(BLOCKS * sizeof *block); chain = malloc(BLOCKS * 2 * sizeof *chain); first = malloc(TABLE * 4); open_links = malloc(TABLE * 4); heat = calloc(0x10000, 1);
	if (!code || !block || !chain || !first || !open_links || !heat) return -1;
	code_end = code + CODE / 2; jit_flush(); jit_on = 1;
	return 0;
}
