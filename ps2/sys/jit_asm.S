/* Ways into translated code, out of it, and from block to block, see jit.c. (c) 2027 Pascal Papara. GPL v3 or later.
 * In translated code: r14 and gbr = cpu.lo, r13 = r14 + 64, r12 = instructions left; r0, r1, r2 are for anything, r3 is an address. */
#include "jit.h"
#ifdef __linux__
#define S(x) x
	/* under Linux functions in C expect the FPU to calculate doubles */
#define TO_C mov.l m_gbr,r1; mov.l @r1,r1; ldc r1,gbr; mov #8,r1; shll16 r1; lds r1,fpscr
#define TO_JIT ldc r14,gbr; mov #4,r1; shll16 r1; lds r1,fpscr
#else
#define S(x) _##x
#define TO_C mov.l m_gbr,r1; mov.l @r1,r1; ldc r1,gbr
#define TO_JIT ldc r14,gbr
#endif
	.text
	.align 5
	.globl S(jit_enter), S(jit_leave), S(jit_unlinked), S(jit_jump), S(jit_call), S(jit_fault_entry), S(jit_again), S(jit_back), S(jit_in_c), S(jit_widen_at)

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
	mov.l m_gbr,r1
	stc gbr,r0
	mov.l r0,@r1
	mov.l a_cpu,r14
	mov r14,r13
	add #64,r13
	TO_JIT
	mov.l @(C_LEFT,gbr),r0
	jmp @r4
	mov r0,r12

/* r0: where the program goes on; the rest is done in C */
S(jit_leave):
	mov.l r0,@(C_PC,gbr)
	mov r12,r0
	mov.l r0,@(C_LEFT,gbr)
	TO_C
out:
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

/* r0: where the program goes on, after the function r2 in C, which gets r4 */
S(jit_in_c):
	mov.l r0,@(C_PC,gbr)
	mov r12,r0
	mov.l r0,@(C_LEFT,gbr)
	TO_C
	jsr @r2
	nop
	bra again
	nop

/* the same where registers need 64 bits from now on: r4 says which ones do not have them in memory yet */
S(jit_widen_at):
	mov.l a_widen,r2
	bra S(jit_in_c)
	nop
	.align 2
a_widen: .long S(jit_widen)

/* r0: an exit that is not joined yet: two words, where it jumps to and the address in the program */
S(jit_unlinked):
	mov r0,r4
	mov.l @(4,r0),r0
	mov.l r0,@(C_PC,gbr)
	mov r12,r0
	mov.l r0,@(C_LEFT,gbr)
	TO_C
	mov.l a_link,r2
	jsr @r2
	nop
go:	tst r0,r0
	bt out
	mov r0,r4
	TO_JIT
	mov.l @(C_LEFT,gbr),r0
	jmp @r4
	mov r0,r12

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
	bra S(jit_jump)
	mov.l @r15+,r0
	.align 2
a_learn: .long S(jit_learn)

/* r0: a jump to anywhere */
	.align 5
S(jit_jump):
	mov.l a_table,r2
	mov r0,r1
	mov.l a_mask,r4
	shll r1
	mov.l @r2,r2
	and r4,r1
	add r2,r1
	mov.l @r1+,r4
	cmp/eq r0,r4
	bf S(jit_again)
	mov.l @r1,r1
	jmp @r1
	nop
/* r0: where the program goes on, which has no translation, or whose place in the table another one has taken */
S(jit_again):
	mov.l r0,@(C_PC,gbr)
	mov r12,r0
	mov.l r0,@(C_LEFT,gbr)
	TO_C
again:
	mov.l a_find,r2
	jsr @r2
	nop
	bra go
	nop

/* r2: a function in C, r4.. what it gets */
S(jit_call):
	sts.l pr,@-r15
	mov r12,r0
	mov.l r0,@(C_LEFT,gbr)
	TO_C
	jsr @r2
	nop
	TO_JIT
	lds.l @r15+,pr
	mov.l @(C_LEFT,gbr),r0
	rts
	mov r0,r12
	.align 2
a_cpu:	.long S(cpu)+128
m_gbr:	.long S(jit_gbr)
a_link:	.long S(jit_link)
a_find:	.long S(jit_find)
a_table: .long S(jit_table)
a_mask:	.long ((1<<J_HASH)-1)<<3

/* An access to memory that is not there. The handler of the exception has set the program counter to here and has
 * left everything as it was. The access is done in C, then it goes on behind it. */
	.align 2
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
	mov.l f_gbr,r1
	mov.l @r1,r1
	ldc r1,gbr
#ifdef __linux__
	mov #8,r1
	shll16 r1
	lds r1,fpscr
#endif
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
f_gbr:	.long S(jit_gbr)
f_c:	.long S(jit_fault)
#ifdef __linux__
.section .note.GNU-stack,"",%progbits
#endif

	.text
/* ---- programs of the vector units, see vujit.c. r4: code, r5: the registers, r6: VuX, r7: data */
	.globl S(vu_enter), S(vu_leave), S(vu_call)
	.align 5
S(vu_enter):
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
#ifdef __linux__
	mov #4,r1
	shll16 r1
	lds r1,fpscr
#endif
	mov r4,r0
	mov r5,r14
	add #64,r14
	add #64,r14             /* registers 0 to 15 */
	mov r14,r13
	add #127,r13
	add #127,r13
	add #2,r13              /* 16 to 31 */
	mov r6,r12
	jmp @r0
	mov r7,r11
S(vu_leave):
#ifdef __linux__
	mov #8,r1
	shll16 r1
	lds r1,fpscr
#endif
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
/* r2: a function in C */
S(vu_call):
#ifdef __linux__
	sts.l pr,@-r15
	mov #8,r1
	shll16 r1
	lds r1,fpscr
	jsr @r2
	nop
	mov #4,r1
	shll16 r1
	lds r1,fpscr
	lds.l @r15+,pr
	rts
	nop
#else
	jmp @r2
	nop
#endif
