/* Ways into translated code, out of it, and from block to block, see jit.c. (c) 2026 Pascal Papara. GPL v3 or later.
 * In translated code: r14 = cpu, r13 = cpu + 64, r12 = cycles left; r0 to r3 are for anything. */
#include "jit.h"
#ifdef __linux__
#define S(x) x
#else
#define S(x) _##x
#endif
	.text
	.align 5
	.globl S(jit_enter), S(jit_leave), S(jit_out), S(jit_unlinked), S(jit_jump), S(jit_slow), S(jit_clz), S(jit_fault_entry), S(jit_mrs), S(jit_msr), S(jit_msr_slow), S(jit_carry), S(jit_may)

S(jit_enter):               /* r4: cpu, r5: code */
	mov.l r8,@-r15
	mov.l r9,@-r15
	mov.l r10,@-r15
	mov.l r11,@-r15
	mov.l r12,@-r15
	mov.l r13,@-r15
	mov.l r14,@-r15
	sts.l pr,@-r15
	mov r4,r14
	mov r4,r13
	add #64,r13
	jmp @r5
	mov.l @(C_LEFT,r13),r12

	.align 5
S(jit_leave):               /* r0: where the program goes on, bit 0: in Thumb */
	mov.l r12,@(C_LEFT,r13)
	mov r0,r1
	and #1,r0
	mov.l r0,@(C_THUMB,r13)
	xor r1,r0
	mov.l r0,@(60,r14)
S(jit_out):                 /* all is in its place already */
	lds.l @r15+,pr
	mov.l @r15+,r14
	mov.l @r15+,r13
	mov.l @r15+,r12
	mov.l @r15+,r11
	mov.l @r15+,r10
	mov.l @r15+,r9
	rts
	mov.l @r15+,r8

/* r0: an exit that is not joined yet: two words, where it jumps to and the address in the program */
	.align 2
S(jit_unlinked):
	mov.l r12,@(C_LEFT,r13)
	mov r0,r5
	mov.l a_link,r1
	jsr @r1
	mov r14,r4
	tst r0,r0
	bt S(jit_out)
	jmp @r0
	nop

/* r0: a jump to anywhere, with bit 0 for Thumb */
	.align 5
S(jit_jump):
	mov.l a_mask,r2
	mov r0,r1
	shll2 r1
	mov.l a_tables,r3
	and r2,r1
	mov.l @(C_NINE,r13),r2
	tst r2,r2
	bt 1f
	mov.l a_half,r2
	add r2,r3
1:	add r3,r1
	mov.l @r1+,r2
	cmp/eq r0,r2
	bf 2f
	mov.l @r1,r1
	jmp @r1
	nop
2:	mov.l r12,@(C_LEFT,r13)
	mov r0,r5
	mov.l a_find,r1
	jsr @r1
	mov r14,r4
	tst r0,r0
	bt S(jit_out)
	jmp @r0
	nop

/* An access to a device: the way to it is found by where the call came from. r0 and r1 belong to the address */
	.align 5
S(jit_slow):
	sts pr,r3
	mov.l r1,@-r15
	mov.l r2,@-r15
	mov r3,r1
	mov.l a_smask,r2
	shll2 r3
	and r2,r3
	mov.l a_slow,r2
	add r3,r2
3:	mov.l @r2+,r3
	cmp/eq r1,r3
	bf/s 3b
	add #4,r2
	add #-4,r2
	mov.l @r2,r3
	mov.l @r15+,r2
	jmp @r3
	mov.l @r15+,r1

/* r0: the CPSR */
	.align 5
S(jit_mrs):
	mov.l @(C_FN,r13),r1
	shll r1
	movt r0
	mov.l @(C_FZ,r13),r1
	tst r1,r1
	rotcl r0
	mov.l @(C_FC,r13),r1
	shlr r1
	rotcl r0
	mov.l @(C_FV,r13),r1
	shlr r1
	rotcl r0
	mov.l @(C_Q,r13),r1
	shlr r1
	rotcl r0
	shll16 r0
	shll8 r0
	mov.l @(C_IRQOFF,r13),r1
	shll2 r0
	shll r0
	shll8 r1
	mov.l @(C_MODE,r13),r2
	shlr r1
	or r2,r0
	rts
	or r1,r0

/* r0: for the lower byte of the CPSR. T: done, as the mode stays and no interrupt waits */
	.align 5
S(jit_msr):
	mov.l @(C_MODE,r13),r1
	mov #16,r3
	cmp/eq r3,r1
	bt/s 6f
	mov r0,r2
	xor r1,r2
	mov #31,r3
	tst r3,r2
	bf/s 7f
	mov r0,r2
	mov #-7,r3
	shld r3,r2
	mov #1,r3
	and r3,r2
	tst r3,r2
	bf/s 5f                 /* off: always */
	mov r13,r1
	add #64,r1              /* cpu->ie, iff */
	mov.l @r1+,r3
	mov.l @r1,r1
	tst r3,r1
	bf 7f
5:	mov.l r2,@(C_IRQOFF,r13)
	rts
	sett
6:	clrt
7:	rts
	nop

/* T: no interrupt waits. r1 to r3 are lost */
	.align 5
S(jit_may):
	mov r13,r1
	add #60,r1              /* cpu->ime, ie, iff */
	mov.l @r1+,r2
	tst r2,r2
	bt 1f
	mov.l @r1+,r3
	mov.l @r1,r1
	tst r3,r1
1:	rts
	nop

/* r0: for the CPSR, r2: where it goes on */
	.align 2
S(jit_msr_slow):
	mov.l r12,@(C_LEFT,r13)
	mov #0,r1
	mov.l r1,@(C_THUMB,r13)
	mov.l r2,@(60,r14)
	mov r0,r5
	mov.l a_cpsr,r1
	jsr @r1
	mov r14,r4
	bra S(jit_out)
	nop
	.align 2
a_cpsr:	.long S(jit_cpsr)

/* the carry of a shift by a register. r0: which, 0 left, 1 right, 2 with the sign; r1: the number, r2: how far, both stay */
	.align 5
S(jit_carry):
	tst r2,r2
	bt 9f
	mov #32,r3
	cmp/hi r3,r2
	bt 8f
	tst r0,r0
	mov r2,r3
	bt/s 7f
	add #-32,r3
	mov #1,r3
	sub r2,r3
7:	mov r1,r0
	shld r3,r0
	and #1,r0
	rts
	mov.l r0,@(C_FC,r13)
8:	cmp/eq #2,r0
	bf/s 7f
	mov #0,r0
	mov r1,r3
	shll r3
	movt r0
7:	mov.l r0,@(C_FC,r13)
9:	rts
	nop

/* r1: a number; r0: how many zeros it begins with. r2 is lost */
	.align 2
S(jit_clz):
	tst r1,r1
	bf/s 4f
	mov #0,r0
	rts
	mov #32,r0
4:	extu.w r1,r2
	cmp/eq r1,r2
	bf 5f
	shll16 r1
	add #16,r0
5:	mov r1,r2
	shlr16 r2
	shlr8 r2
	tst r2,r2
	bf 6f
	shll8 r1
	add #8,r0
6:	shll r1
	bt 7f
	bra 6b
	add #1,r0
7:	rts
	nop

	.align 2
a_link:	.long S(jit_link)
a_find:	.long S(jit_find)
a_mask:	.long ((1<<J_HASH)-1)<<3
a_tables: .long S(jit_tables)
a_half:	.long 8<<J_HASH
a_smask: .long ((1<<J_SLOW)-1)<<3
a_slow:	.long S(jit_slows)

/* The exception goes on here. All registers are kept; the access is done in C, which also says where the program goes on */
S(jit_fault_entry):
	mov.l r2,@-r15
	add #-4,r15             /* where it goes on */
	mov.l r15,@-r15
	mov.l r14,@-r15
	mov.l r13,@-r15
	mov.l r12,@-r15
	mov.l r11,@-r15
	mov.l r10,@-r15
	mov.l r9,@-r15
	mov.l r8,@-r15
	mov.l r7,@-r15
	mov.l r6,@-r15
	mov.l r5,@-r15
	mov.l r4,@-r15
	mov.l r3,@-r15
	mov.l r2,@-r15
	mov.l r1,@-r15
	mov.l r0,@-r15
	sts.l pr,@-r15
	sts.l mach,@-r15
	sts.l macl,@-r15
	movt r0
	mov.l r0,@-r15
	mov.l a_fault,r0
	jsr @r0
	mov r15,r4
	mov.l @r15+,r0
	shlr r0
	lds.l @r15+,macl
	lds.l @r15+,mach
	lds.l @r15+,pr
	mov.l @r15+,r0
	mov.l @r15+,r1
	add #4,r15              /* r2 comes last */
	mov.l @r15+,r3
	mov.l @r15+,r4
	mov.l @r15+,r5
	mov.l @r15+,r6
	mov.l @r15+,r7
	mov.l @r15+,r8
	mov.l @r15+,r9
	mov.l @r15+,r10
	mov.l @r15+,r11
	mov.l @r15+,r12
	mov.l @r15+,r13
	mov.l @r15+,r14
	add #4,r15
	mov.l @r15+,r2
	jmp @r2
	mov.l @r15+,r2
	.align 2
a_fault: .long S(jit_fault)
