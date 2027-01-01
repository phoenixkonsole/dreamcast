/* Ways into translated code, out of it, and from block to block, see jit.c. (c) 2026 Pascal Papara. GPL v3 or later.
 * In translated code: r14 = cpu, r13 = cpu + 64, r12 = cycles left, r3 = J_SHIFT << 24; r0, r1, r2 are for anything. */
#include "jit.h"
#ifdef __linux__
#define S(x) x
#else
#define S(x) _##x
#endif
	/* under Linux functions in C expect the FPU to calculate doubles */
#ifdef __linux__
#define TO_C mov #8,r1; shll16 r1; lds r1,fpscr
#define TO_JIT mov #0,r1; shll16 r1; lds r1,fpscr
#else
#define TO_C
#define TO_JIT
#endif
	.text
	.align 5
	.globl S(jit_enter), S(jit_leave), S(jit_unlinked), S(jit_jump), S(jit_call), S(jit_fault_entry), S(jit_interp), S(jit_miss), S(jit_again), S(jit_back), S(jit_quick), S(jit_get8), S(jit_get16), S(jit_get32), S(jit_put8), S(jit_put16), S(jit_put32), S(jit_sdiv), S(jit_udiv), S(jit_near), S(jit_up), S(jit_down), S(jit_round)

S(jit_enter):               /* r4: code */
	mov.l r8,@-r15
	mov.l r9,@-r15
	mov.l r10,@-r15
	mov.l r11,@-r15
	mov.l r12,@-r15
	mov.l r13,@-r15
	mov.l r14,@-r15
	sts.l pr,@-r15
	fmov.s fr12,@-r15
	fmov.s fr13,@-r15
	fmov.s fr14,@-r15
	fmov.s fr15,@-r15
	TO_JIT
	mov.l a_cpu,r14
	mov r14,r13
	mov.l a_left,r0
	add #64,r13
	mov.l @r0,r12
	mov #J_SHIFT-256,r3
	shll16 r3
	jmp @r4
	shll8 r3

/* r0: where the program goes on; the rest is done in C */
S(jit_leave):
	mov.l a_pc,r1
	mov.l r0,@r1
	add #4,r0
	mov.l r0,@(4,r1)
	mov.l r12,@(8,r1)
out:
	TO_C
	fmov.s @r15+,fr15
	fmov.s @r15+,fr14
	fmov.s @r15+,fr13
	fmov.s @r15+,fr12
	lds.l @r15+,pr
	mov.l @r15+,r14
	mov.l @r15+,r13
	mov.l @r15+,r12
	mov.l @r15+,r11
	mov.l @r15+,r10
	mov.l @r15+,r9
	rts
	mov.l @r15+,r8

/* the same, and one instruction is interpreted */
S(jit_interp):
	mov.l a_pc,r1
	mov.l r0,@r1
	add #4,r0
	mov.l r0,@(4,r1)
	mov.l r12,@(8,r1)
	TO_C
	mov.l a_one,r2
	jsr @r2
	nop
	bra again
	nop

/* r0: an exit that is not joined yet: two words, where it jumps to and the address in the program */
S(jit_unlinked):
	mov.l a_pc,r1
	mov.l @(4,r0),r2
	mov.l r2,@r1
	add #4,r2
	mov.l r2,@(4,r1)
	mov.l r12,@(8,r1)
	TO_C
	mov.l a_link,r2
	jsr @r2
	mov r0,r4
go:	tst r0,r0
	bt out
	TO_JIT
	mov.l a_left,r1
	mov.l @r1,r12
	mov #J_SHIFT-256,r3
	shll16 r3
	jmp @r0
	shll8 r3

/* r0: a jump to anywhere, r1: the place that remembers where it went the last time */
S(jit_back):
	mov.l r0,@-r15
	mov r1,r4
	mov r0,r5
	TO_C
	mov.l a_learn,r2
	jsr @r2
	nop
	TO_JIT
	mov.l @r15+,r0
	mov #J_SHIFT-256,r3
	shll16 r3
	bra S(jit_jump)
	shll8 r3
	.align 2
a_learn: .long S(jit_learn)

/* r0: a jump to anywhere */
	.align 5
S(jit_jump):				/* nothing is in the registers of the program any more: r4 is free, r3 stays */
	mov.l a_table,r2
	mov r0,r1
	mov.l a_mask,r4
	shll r1
	mov.l @r2,r2
	and r4,r1
	add r2,r1
	mov.l @r1+,r4
	cmp/eq r0,r4
	bf miss
	mov.l @r1,r1
	jmp @r1
	nop
S(jit_miss):
miss:
	mov.l a_pc,r1
	mov.l r0,@r1
	add #4,r0
	mov.l r0,@(4,r1)
	mov.l r12,@(8,r1)
S(jit_again):
	mov.l a_pc,r1
	mov.l r12,@(8,r1)
again:
	TO_C
	mov.l a_find,r2
	jsr @r2
	nop
	bra go
	nop

/* r2: a function in C, r4.. what it gets */
S(jit_call):
	sts.l pr,@-r15
	TO_C
	mov.l a_left,r0
	jsr @r2
	mov.l r12,@r0
	TO_JIT
	mov.l a_left,r1
	lds.l @r15+,pr
	mov.l @r1,r12
	mov #J_SHIFT-256,r3
	shll16 r3
	rts
	shll8 r3
	.align 2
a_cpu:	.long S(cpu)+C_LO
a_left:	.long S(cpu)+C_LO+C_LEFT
a_pc:	.long S(cpu)+C_LO+C_PC
a_link:	.long S(jit_link)
a_find:	.long S(jit_find)
a_one:	.long S(jit_step)
a_table: .long S(jit_table)
a_mask:	.long ((1<<J_HASH)-1)<<3

/* A number to a whole one: fr0 to fpul, rounded as the control register of the FPU says, to the nearest, up, down. r1 and
 * r4 to r7 stay. The largest ones do not go beyond the end */
	.align 2
S(jit_round):
	mov.l a_fcr,r0
	mov.l @r0,r0
	and #3,r0
	cmp/eq #1,r0
	bt 7f
	cmp/eq #2,r0
	bt S(jit_up)
	cmp/eq #3,r0
	bt S(jit_down)
S(jit_near):
	ftrc fr0,fpul
	sts fpul,r2
	float fpul,fr1
	fsub fr1,fr0
	fldi1 fr1
	fadd fr0,fr0            /* twice what is left, against 1 */
	fcmp/gt fr1,fr0
	bt 5f
	fcmp/eq fr1,fr0
	bt 3f
	fneg fr1
	fcmp/gt fr0,fr1
	bt 6f
	fcmp/eq fr0,fr1
	bf 8f
	mov r2,r0
	tst #1,r0
	bf 6f
8:	rts
	nop
3:	mov r2,r0
	tst #1,r0
	bt 8b
5:	mov r2,r0
	add #1,r0
	cmp/gt r2,r0
	bf 8b
	rts
	lds r0,fpul
S(jit_up):
	ftrc fr0,fpul
	sts fpul,r2
	float fpul,fr1
	fcmp/gt fr1,fr0
	bt 5b
	rts
	nop
S(jit_down):
	ftrc fr0,fpul
	sts fpul,r2
	float fpul,fr1
	fcmp/gt fr0,fr1
	bf 8b
6:	mov r2,r0
	add #-1,r0
	cmp/gt r0,r2
	bf 8b
	rts
	lds r0,fpul
7:	rts
	ftrc fr0,fpul
	.align 2
a_fcr:	.long S(cpu)+C_LO+C_FCR

/* Reads r5 (0, 1, 2: 1, 2, 4 bytes) at the address r4 of the N64: r0. Memory, and pages that were translated last, are done
 * here, everything else in C. r4-r7 are free, as for functions in C */
	.align 2
S(jit_quick):
	cmp/pz r4
	bt.s 1f
	mov r4,r0
	shll r0                 /* 0x80000000 to 0xBFFFFFFF */
	cmp/pz r0
	bf 9f
	shll2 r0
	shlr2 r0
	bra 2f
	shlr r0
1:	mov #-12,r1
	shld r1,r0
	mov r0,r7               /* the page */
	shlr8 r0                /* MEM_SEEN */
	xor r7,r0
	and #63,r0
	shll2 r0
	mov.l q_seen,r2
	shll2 r0
	add r0,r2
	mov.l @r2,r0
	not r7,r7
	cmp/eq r0,r7
	bf.s 9f
	mov r4,r0
	mov.w q_4095,r1
	and r1,r0
	mov.l @(12,r2),r1
	or r1,r0
2:	mov.l q_size,r1
	mov.l @r1,r1
	cmp/hs r1,r0
	bt.s 9f
	mov r5,r7
	mov.l q_rdram,r1
	mov.l @r1,r1
	add r1,r0
	tst r7,r7
	bt.s 3f
	dt r7
	bf 4f
	tst #1,r0
	bf 9f
	xor #2,r0
	rts
	mov.w @r0,r0
3:	xor #3,r0
	rts
	mov.b @r0,r0
4:	tst #3,r0
	bf 9f
	rts
	mov.l @r0,r0
9:	mov.l q_load,r2
	bra S(jit_call)
	nop
q_4095:	.word 4095
	.align 2
q_seen:	.long S(mem_seen)
q_size:	.long S(rdram_size)
q_rdram: .long S(rdram)
q_load:	.long S(jit_load)

/* The same where many addresses go through the TLB. r0: address and what was read, r2: what is written; only r0 to r2 change, in C as
 * well. mem_seen has the page; otherwise it may be memory without the TLB */
	.macro PAGE field
	cmp/pz r0
	bf 9f
2:	mov r0,r1
	mov.l r4,@-r15
	shlr8 r1
	mov r0,r4
	shlr2 r1
	shlr2 r1                /* the page */
	mov r1,r2
	shlr8 r2
	mov r1,r0
	xor r2,r0
	and #63,r0
	mov.l 7f,r2
	shll2 r0
	shll2 r0
	not r1,r1
	add r0,r2
	mov.l @(\field,r2),r0
	cmp/eq r0,r1
	bf 8f
	mov.l @(8,r2),r0
	.endm
	.macro DIRECT                   /* r0: where 0x80000000 to 0xBFFFFFFF is */
9:	mov r0,r1
	shll r1
	shll r1
	mov.l 5f,r2
	bt 2b
	shll r1
	mov.l @r2,r2
	shlr2 r1
	shlr r1
	cmp/hs r2,r1
	mov.l 6f,r2
	bt 2b
	mov.l @r2,r0
	add r1,r0
	.endm
	.macro POOL
	.align 2
7:	.long S(mem_seen)
5:	.long S(rdram_size)
6:	.long S(rdram)
	.endm
	.align 5
S(jit_get32):
	PAGE 0
	mov.l @(r0,r4),r0
	rts
	mov.l @r15+,r4
	DIRECT
	rts
	mov.l @r0,r0
8:	bra slow_get
	mov #2,r1
	POOL
	.align 5
S(jit_put32):
	lds r2,fpul
	PAGE 4
	sts fpul,r1
	mov.l r1,@(r0,r4)
	rts
	mov.l @r15+,r4
	DIRECT
	sts fpul,r1
	rts
	mov.l r1,@r0
8:	bra slow_put
	mov #2,r1
	POOL
	.align 5
S(jit_get8):
	PAGE 0
	add r4,r0
	xor #3,r0
	mov.b @r0,r0
	rts
	mov.l @r15+,r4
	DIRECT
	xor #3,r0
	rts
	mov.b @r0,r0
8:	bra slow_get
	mov #0,r1
	POOL
	.align 5
S(jit_get16):
	PAGE 0
	add r4,r0
	xor #2,r0
	mov.w @r0,r0
	rts
	mov.l @r15+,r4
	DIRECT
	xor #2,r0
	rts
	mov.w @r0,r0
8:	bra slow_get
	mov #1,r1
	POOL
	.align 5
S(jit_put8):
	lds r2,fpul
	PAGE 4
	add r4,r0
	sts fpul,r1
	xor #3,r0
	mov.b r1,@r0
	rts
	mov.l @r15+,r4
	DIRECT
	sts fpul,r1
	xor #3,r0
	rts
	mov.b r1,@r0
8:	bra slow_put
	mov #0,r1
	POOL
	.align 5
S(jit_put16):
	lds r2,fpul
	PAGE 4
	add r4,r0
	sts fpul,r1
	xor #2,r0
	mov.w r1,@r0
	rts
	mov.l @r15+,r4
	DIRECT
	sts fpul,r1
	xor #2,r0
	rts
	mov.w r1,@r0
8:	bra slow_put
	mov #1,r1
	POOL
/* r2 / r0: LO to macl, HI to mach; r0 to r2, fpul, fr0 and fr1 change. Nearly all numbers that are divided have 16 bits: the FPU is quick
 * and exact then. -65536 to 65535, or 0 to 65535 without a sign */
	.align 5
S(jit_sdiv):
	swap.w r2,r1
	exts.w r1,r1
	add #1,r1
	shlr r1
	tst r1,r1
	bf div_slow
1:	lds r2,fpul
	tst r0,r0
	float fpul,fr0
	bt div_slow
	lds r0,fpul
	float fpul,fr1
	fdiv fr1,fr0
	ftrc fr0,fpul
	sts fpul,r1
	mul.l r0,r1
	sts macl,r0
	sub r0,r2
	lds r2,mach
	rts
	lds r1,macl
S(jit_udiv):
	swap.w r2,r1
	extu.w r1,r1
	tst r1,r1
	bf 3f
	cmp/pz r0
	bt 1b
3:	mov.l g_divu,r1
	bra 2f
	nop
div_slow:                       /* a is not 0 in its upper half, or b is 0: both ways get here only from jit_sdiv, or with b 0 */
	mov.l g_div,r1
2:	sts.l pr,@-r15
	mov.l r4,@-r15
	mov r2,r4
	lds r0,fpul
	bsr slow
	mov r1,r2
	lds.l @r15+,pr
	mov.l g_mlo,r0
	lds.l @r0+,macl
	rts
	lds.l @r0+,mach
slow_put:
	mov.l g_put,r2
	bra slow
	nop
slow_get:
	mov.l g_get,r2
slow:	sts.l pr,@-r15
	mov.l r5,@-r15
	mov.l r6,@-r15
	mov.l r7,@-r15
	sts.l mach,@-r15
	sts.l macl,@-r15
	fmov.s fr4,@-r15
	fmov.s fr5,@-r15
	fmov.s fr6,@-r15
	fmov.s fr7,@-r15
	fmov.s fr8,@-r15
	fmov.s fr9,@-r15
	fmov.s fr10,@-r15
	fmov.s fr11,@-r15
	mov r1,r5               /* jit_load(at, size), or jit_store(at, value, size) */
	mov.l g_get,r0
	cmp/eq r0,r2
	bt 3f
	mov r1,r6
	sts fpul,r5
3:	bsr S(jit_call)
	nop
	fmov.s @r15+,fr11
	fmov.s @r15+,fr10
	fmov.s @r15+,fr9
	fmov.s @r15+,fr8
	fmov.s @r15+,fr7
	fmov.s @r15+,fr6
	fmov.s @r15+,fr5
	fmov.s @r15+,fr4
	lds.l @r15+,macl
	lds.l @r15+,mach
	mov.l @r15+,r7
	mov.l @r15+,r6
	mov.l @r15+,r5
	lds.l @r15+,pr
	rts
	mov.l @r15+,r4
	.align 2
g_get:	.long S(jit_load)
g_put:	.long S(jit_store)
g_div:	.long S(jit_div)
g_divu:	.long S(jit_divu)
g_mlo:	.long S(cpu)+C_LO+C_MISC

/* An access to memory that is not there. The handler of the exception has set the program counter to here and has
 * left everything as it was. The access is done in C, then it goes on behind it. */
S(jit_fault_entry):
	mov.l r2,@-r15
	add #-4,r15             /* where it goes on */
	mov.l r0,@-r15
	mov.l r1,@-r15
	mov.l r3,@-r15
	mov.l r4,@-r15
	mov.l r5,@-r15
	mov.l r6,@-r15
	mov.l r7,@-r15
	mov.l r8,@-r15
	mov.l r9,@-r15
	mov.l r10,@-r15
	mov.l r11,@-r15
	mov.l r12,@-r15
	movt r0
	mov.l r0,@-r15
	sts.l pr,@-r15
	sts.l mach,@-r15
	sts.l macl,@-r15
	sts.l fpul,@-r15
	fmov.s fr15,@-r15
	fmov.s fr14,@-r15
	fmov.s fr13,@-r15
	fmov.s fr12,@-r15
	fmov.s fr11,@-r15
	fmov.s fr10,@-r15
	fmov.s fr9,@-r15
	fmov.s fr8,@-r15
	fmov.s fr7,@-r15
	fmov.s fr6,@-r15
	fmov.s fr5,@-r15
	fmov.s fr4,@-r15
	fmov.s fr3,@-r15
	fmov.s fr2,@-r15
	fmov.s fr1,@-r15
	fmov.s fr0,@-r15
	TO_C
	mov.l f_c,r0
	jsr @r0
	mov r15,r4
	TO_JIT
	fmov.s @r15+,fr0
	fmov.s @r15+,fr1
	fmov.s @r15+,fr2
	fmov.s @r15+,fr3
	fmov.s @r15+,fr4
	fmov.s @r15+,fr5
	fmov.s @r15+,fr6
	fmov.s @r15+,fr7
	fmov.s @r15+,fr8
	fmov.s @r15+,fr9
	fmov.s @r15+,fr10
	fmov.s @r15+,fr11
	fmov.s @r15+,fr12
	fmov.s @r15+,fr13
	fmov.s @r15+,fr14
	fmov.s @r15+,fr15
	lds.l @r15+,fpul
	lds.l @r15+,macl
	lds.l @r15+,mach
	lds.l @r15+,pr
	mov.l @r15+,r0
	shlr r0
	mov.l @r15+,r12
	mov.l @r15+,r11
	mov.l @r15+,r10
	mov.l @r15+,r9
	mov.l @r15+,r8
	mov.l @r15+,r7
	mov.l @r15+,r6
	mov.l @r15+,r5
	mov.l @r15+,r4
	mov.l @r15+,r3
	mov.l @r15+,r1
	mov.l @r15+,r0
	mov.l @r15+,r2
	jmp @r2
	mov.l @r15+,r2
	.align 2
f_c:	.long S(jit_fault)
