/* Ways into translated code, out of it, and from block to block, see jit.c. (c) 2026 Pascal Papara. GPL v3 or later.
 * In translated code: r14 = register 1, r13 = register 17, r12 = instructions left; r0 to r3 are for anything. */
#include "jit.h"
#ifdef __linux__
#define S(x) x
	/* under Linux functions in C expect the FPU to calculate doubles */
#define TO_C mov #8,r1; shll16 r1; lds r1,fpscr
#define TO_JIT mov #0,r1; lds r1,fpscr
#else
#define S(x) _##x
#define TO_C
#define TO_JIT
#endif
	.text
	.align 5
	.globl S(jit_enter), S(jit_out), S(jit_unlinked), S(jit_jump), S(jit_call), S(jit_syscall), S(jit_divu), S(jit_divs), S(jit_step)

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
	mov.l a_low,r14
	mov.l a_left,r0
	mov r14,r13
	add #(C_HIGH-C_LOW),r13
	jmp @r4
	mov.l @r0,r12

/* r0: an exit of a block: where its code is, where it is in the program */
S(jit_out):
	mov.l @(4,r0),r0
leave:	mov.l a_pc,r1           /* r0: where the program goes on */
	mov.l r0,@r1
	mov.l r12,@(C_LEFT-C_PC,r1)
out:	TO_C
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

/* the same when it is not known yet where its code is */
S(jit_unlinked):
	TO_C
	mov.l a_link,r2
	jsr @r2
	mov r0,r4
go:	mov r0,r4
	TO_JIT
	jmp @r4
	nop

/* r0: a jump to anywhere */
	.align 5
S(jit_jump):
	cmp/pl r12
	mov r0,r1
	bf leave
	shll r1
	mov.l a_table,r2
	extu.w r1,r1            /* 13 bits of the address, times 8 */
	add r2,r1
	mov.l @r1+,r2
	cmp/eq r0,r2
	bf 1f
	mov.l @r1,r1
	jmp @r1
	nop
1:	TO_C
	mov.l a_find,r2
	jsr @r2
	mov r0,r4
	bra go
	nop

/* r4: number of the call. Everything is in memory, the program counter too */
S(jit_syscall):
	TO_C
	mov.l a_left,r0
	mov.l a_hle,r2
	jsr @r2
	mov.l r12,@r0
	TO_JIT
	mov.l a_pc,r1
	mov.l @(C_LEFT-C_PC,r1),r12
	bra S(jit_jump)
	mov.l @r1,r0

/* one instruction (or a jump and the one behind it) is interpreted. r0: where */
S(jit_step):
	mov.l a_pc,r1
	mov.l r0,@r1
	TO_C
	mov.l a_one,r2
	jsr @r2
	nop
	TO_JIT
	mov.l a_pc,r1
	bra S(jit_jump)
	mov.l @r1,r0

/* r2: a function in C, r4: what it gets */
S(jit_call):
	sts.l pr,@-r15
	TO_C
	jsr @r2
	nop
	TO_JIT
	lds.l @r15+,pr
	rts
	nop
/* one half of a word that lies anywhere. r0: the address, r2: the register as it is. The result in r0; r0 to r3 are used */
	.globl S(jit_lwl), S(jit_lwr), S(jit_swl), S(jit_swr)
S(jit_lwl):
	mov r0,r1
	mov #3,r3
	and r3,r1
	not r3,r3
	shll2 r1
	and r3,r0
	shll r1
	mov.l @r0,r0
	mov #24,r3
	sub r1,r3
	shll8 r2
	shld r3,r0
	shld r1,r2
	neg r1,r1
	shlr8 r2
	shld r1,r2
	rts
	or r2,r0
S(jit_lwr):
	mov r0,r1
	mov #3,r3
	and r3,r1
	not r3,r3
	shll2 r1
	and r3,r0
	shll r1
	mov.l @r0,r0
	neg r1,r1
	mov #-1,r3
	shld r1,r3
	shld r1,r0
	not r3,r3
	and r3,r2
	rts
	or r2,r0
S(jit_swl):
	mov r2,r1
	shlr16 r1
	shlr8 r1
	mov.b r1,@r0
	tst #3,r0
	shll8 r2
	bf/s S(jit_swl)
	add #-1,r0
	rts
	nop
S(jit_swr):
	mov.b r2,@r0
	add #1,r0
	tst #3,r0
	bf/s S(jit_swr)
	shlr8 r2
	rts
	nop
	.align 2
a_low:	.long S(cpu)+C_LOW
a_left:	.long S(cpu)+C_LEFT
a_pc:	.long S(cpu)+C_PC
a_link:	.long S(jit_link)
a_find:	.long S(jit_find)
a_hle:	.long S(hle_call)
a_one:	.long S(jit_one)
a_table: .long S(jit_table)
#if J_HASH != 13
#error "jit_jump takes 16 bits"
#endif

/* r1 / r2: macl, the rest: mach. r0, r1, r3 are used */
	.align 2
S(jit_divu):
	tst r2,r2
	bt 2f
	mov r1,r0               /* both below 2^24: the FPU is exact, and three times as fast */
	or r2,r0
	shlr16 r0
	shlr8 r0
	tst r0,r0
	bf 5f
	lds r1,fpul
	float fpul,fr0
	lds r2,fpul
	float fpul,fr1
	fdiv fr1,fr0
	ftrc fr0,fpul
	sts fpul,r0
	mul.l r0,r2
	sts macl,r3
	sub r3,r1
	lds r0,macl
	rts
	lds r1,mach
5:	mov #0,r3
	div0u
	.rept 32
	rotcl r1
	div1 r2,r3
	.endr
	bt 1f
	add r2,r3
1:	rotcl r1
	lds r1,macl
	rts
	lds r3,mach
2:	lds r1,mach
	extu.w r1,r0
	cmp/eq r0,r1
	bt.s 3f
	mov #-1,r1
	extu.w r1,r1
	mov #-1,r1
3:	bf 4f
	extu.w r1,r1
4:	rts
	lds r1,macl

S(jit_divs):
	tst r2,r2
	bt 5f
	mov.l r4,@-r15
	mov.l r5,@-r15
	sts.l pr,@-r15
	mov r1,r4
	mov r1,r5
	xor r2,r5
	cmp/pz r1
	bt 1f
	neg r1,r1
1:	cmp/pz r2
	bt 2f
	neg r2,r2
2:	bsr S(jit_divu)
	nop
	cmp/pz r5
	bt 3f
	sts macl,r0
	neg r0,r0
	lds r0,macl
3:	cmp/pz r4
	bt 4f
	sts mach,r0
	neg r0,r0
	lds r0,mach
4:	lds.l @r15+,pr
	mov.l @r15+,r5
	rts
	mov.l @r15+,r4
5:	lds r1,mach
	cmp/pz r1
	bt.s 6f
	mov #-1,r0
	mov #1,r0
6:	rts
	lds r0,macl

/* Calculating with doubles, see native.c. r14 points to register 1. The chip wants the upper half in the first of two registers.
 * r0, r1, r2, r3 and fr0 to fr3 are used */
#define R(n) ((n)*4-4)
	.macro double_on        /* rounds to the nearest; numbers too small to be normal are 0 */
	sts fpscr,r3
	mov #0x0C,r0
	shll16 r0
	lds r0,fpscr
	.endm
	.macro take
	mov r14,r1
	add #R(4),r1
	double_on
	fmov.s @r1+,fr1
	fmov.s @r1+,fr0
	fmov.s @r1+,fr3
	fmov.s @r1+,fr2
	.endm
	.macro give
	mov r14,r1
	add #R(3)+4,r1
	lds r3,fpscr
	fmov.s fr0,@-r1
	rts
	fmov.s fr1,@-r1
	.endm
	.globl S(jit_word_from), S(jit_word_to)
/* r0: where a word lies, anywhere. It comes in r0 */
	.align 5
S(jit_word_from):
	tst #3,r0
	bf/s 1f
	mov r0,r1
	rts
	mov.l @r0,r0
1:	and #3,r0
	sub r0,r1
	shll2 r0
	add r0,r0
	neg r0,r2
	mov.l @r1+,r3
	mov.l @r1,r0
	shld r2,r3
	add #32,r2
	shld r2,r0
	rts
	or r3,r0
/* r2 goes to r0 */
	.align 5
S(jit_word_to):
	tst #3,r0
	bf 1f
	rts
	mov.l r2,@r0
1:	tst #1,r0
	bf/s 2f
	mov #2,r1
	mov.w r2,@r0
	shlr16 r2
	rts
	mov.w r2,@(r0,r1)
2:	mov.b r2,@r0
	shlr8 r2
	add #1,r0
	mov.w r2,@r0
	shlr16 r2
	rts
	mov.b r2,@(r0,r1)
	.globl S(jit_add), S(jit_sub), S(jit_mul), S(jit_div), S(jit_cmp), S(jit_cmpg), S(jit_extend), S(jit_trunc), S(jit_fromint), S(jit_toint), S(jit_touint)
	.align 5
S(jit_add):
	take
	fadd dr2,dr0
	give
	.align 5
S(jit_sub):
	take
	fsub dr2,dr0
	give
	.align 5
S(jit_mul):
	take
	fmul dr2,dr0
	give
	.align 5
S(jit_div):
	take
	fdiv dr2,dr0
	give
	.align 5
S(jit_cmp):                 /* what is no number: 1 */
	take
	mov #0,r2
	fcmp/eq dr2,dr0
	bt 1f
	fcmp/gt dr0,dr2
	bt.s 1f
	mov #-1,r2
	mov #1,r2
1:	lds r3,fpscr
	rts
	mov.l r2,@(R(2),r14)
	.align 5
S(jit_cmpg):                /* what is no number: -1 */
	take
	mov #0,r2
	fcmp/eq dr2,dr0
	bt 1f
	fcmp/gt dr2,dr0
	bt.s 1f
	mov #1,r2
	mov #-1,r2
1:	lds r3,fpscr
	rts
	mov.l r2,@(R(2),r14)
	.align 5
S(jit_extend):              /* f12 */
	mov r14,r1
	add #-(C_LOW-48),r1
	double_on
	mov.l @r1,r0
	lds r0,fpul
	fcnvsd fpul,dr0
	give
	.align 5
S(jit_trunc):               /* to f0 */
	mov r14,r1
	add #R(4),r1
	double_on
	fmov.s @r1+,fr1
	fmov.s @r1+,fr0
	fcnvds dr0,fpul
	lds r3,fpscr
	mov r14,r1
	add #-(C_LOW-64),r1
	add #-64,r1
	sts fpul,r0
	rts
	mov.l r0,@r1
	.align 5
S(jit_fromint):
	mov.l @(R(4),r14),r1
	double_on
	lds r1,fpul
	float fpul,dr0
	give
	.align 5
S(jit_toint):
	mov r14,r1
	add #R(4),r1
	double_on
	fmov.s @r1+,fr1
	fmov.s @r1+,fr0
	ftrc dr0,fpul
	lds r3,fpscr
	sts fpul,r0
	rts
	mov.l r0,@(R(2),r14)
	.align 5
S(jit_touint):                  /* without a sign: what ftrc gives from 2^31 on is not the same everywhere */
	mov.l a_two31,r0
	lds r0,fpul
	fsts fpul,fr2
	fldi0 fr3
	mov r14,r1
	add #R(4),r1
	double_on
	fmov.s @r1+,fr1
	fmov.s @r1+,fr0
	mov #0,r1
	fcmp/gt dr0,dr2
	bt 1f
	fsub dr2,dr0
	mov #1,r1
	rotr r1
1:	ftrc dr0,fpul
	sts fpul,r0
	add r1,r0
	lds r3,fpscr
	rts
	mov.l r0,@(R(2),r14)
	.align 2
a_two31: .long 0x41E00000       /* the upper half of 2^31 */
