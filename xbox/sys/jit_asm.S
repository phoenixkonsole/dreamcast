/* Ways into translated code and out of it, see jit.c. (c) 2026 Pascal Papara. GPL v3 or later.
 * In translated code: r8 EAX, r9 ECX, r10 EDX, r11 EBX, r12 ESP, r13 EBP, r4 ESI, r5 EDI, r6 the mask of addresses, r14 cpu; r0-r3, r7 are for anything. */
#include "jit.h"
#ifdef __linux__
#define S(x) x
	/* functions in C expect doubles there */
#define TO_C mov #8,r1; shll16 r1; lds r1,fpscr
#define TO_JIT mov #4,r1; shll16 r1; lds r1,fpscr
#else
#define S(x) _##x
#define TO_C
#define TO_JIT
#endif
#define SAVE mov.l r8,@r14; mov.l r9,@(4,r14); mov.l r10,@(8,r14); mov.l r11,@(12,r14); mov.l r12,@(16,r14); mov.l r13,@(20,r14); mov.l r4,@(24,r14); mov.l r5,@(28,r14)
#define LOAD_(m) mov.l @r14,r8; mov.l @(4,r14),r9; mov.l @(8,r14),r10; mov.l @(12,r14),r11; mov.l @(16,r14),r12; mov.l @(20,r14),r13; mov.l @(24,r14),r4; mov.l @(28,r14),r5; mov.l m,r6
#define LOAD LOAD_(a_mask)
	.text
	.align 5
	.globl S(jit_enter), S(jit_link_asm), S(jit_jump), S(jit_leave), S(jit_step), S(jit_cond), S(jit_carry), S(jit_hle_asm), S(jit_load), S(jit_store), S(jit_call0), S(jit_x87_asm)
S(jit_enter):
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
	mov.l n_cpu,r14
	LOAD_(n_mask)
	TO_JIT
	mov.l @(32,r14),r0
	bra S(jit_jump)
	nop

/* r0: the address in the program where it goes on, and nothing else happens now */
S(jit_leave):
	mov.l r0,@(32,r14)
	SAVE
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
	.align 2
n_cpu: .long S(cpu)
n_mask: .long 0x07FFFFFF

/* r0: a jump to anywhere */
	.align 5
S(jit_jump):
	mov.l @(C_LOOK,r14),r1
	mov.l m_tmask,r2
	tst r1,r1
	mov.l m_table,r3
	bf S(jit_leave)
	mov r0,r1
	shll2 r1
	shll r1
	and r2,r1
	add r3,r1
	mov.l @r1+,r2
	cmp/eq r0,r2
	bf 1f
	mov.l @r1,r1
	jmp @r1
	nop
1:	mov.l r0,@(32,r14)
	SAVE
	TO_C
	mov.l m_find,r1
	jsr @r1
	mov r0,r4
	mov.l r0,@-r15
	LOAD_(m_mask)
	TO_JIT
	mov.l @r15+,r0
	jmp @r0
	nop

/* an exit that is not joined with the next block yet; pr tells which */
	.align 2
S(jit_link_asm):
	SAVE
	sts pr,r4
	TO_C
	mov.l m_link,r1
	jsr @r1
	nop
	mov.l r0,@-r15
	LOAD_(m_mask)
	TO_JIT
	mov.l @r15+,r0
	jmp @r0
	nop
	.align 2
m_mask: .long 0x07FFFFFF
m_tmask: .long (TABLE-1)*8
m_table: .long S(jit_table)
m_find: .long S(jit_find)
m_link: .long S(jit_link)

/* r0: an instruction for the interpreter */
	.align 2
S(jit_step):
	sts.l pr,@-r15
	SAVE
	mov r0,r4
	mov.l @(24,r4),r0
	mov.l r0,@(32,r14)
	TO_C
	mov.l a_do,r1
	jsr @r1
	nop
	TO_JIT
	LOAD
	mov.l a_bad,r0
	lds.l @r15+,pr
	mov.l @r0,r0
	tst r0,r0
	bt 1f
	bra S(jit_leave)
	mov.l @(32,r14),r0
1:	rts
	nop

/* r1 = the carry as the flags are now. r0, r2 are lost */
	.align 2
S(jit_carry):
	mov.l @(36,r14),r0
	mov #0x42,r2
	tst r0,r0
	bt 1f
	cmp/eq r2,r0
	bt 2f
	and #15,r0
	cmp/eq #4,r0
	bt 3f
	cmp/eq #5,r0
	bt 3f
	cmp/eq #3,r0
	bt 4f
	sts.l pr,@-r15
	bsr S(jit_cond)
	mov #2,r0
	lds.l @r15+,pr
	rts
	movt r1
4:	rts
	mov #0,r1
1:	mov.l @(52,r14),r0
	bra 5f
	nop
3:	mov.l @(44,r14),r0
5:	and #1,r0
	rts
	mov r0,r1
2:	mov.l @(40,r14),r1
	mov.l @(44,r14),r2
	cmp/hi r1,r2
	rts
	movt r1

/* r0: a condition; T: it holds. r0-r2 are lost */
	.align 2
S(jit_cond):
	sts.l pr,@-r15
	mov.l r3,@-r15
	mov.l r4,@-r15
	mov.l r5,@-r15
	mov.l r7,@-r15
	TO_C
	mov.l a_cond,r1
	jsr @r1
	mov r0,r4
	TO_JIT
	mov #1,r1
	cmp/eq r1,r0
	mov.l @r15+,r7
	mov.l @r15+,r5
	mov.l @r15+,r4
	mov.l @r15+,r3
	lds.l @r15+,pr
	rts
	mov.l a_mask,r6

/* r1: a function of C without arguments that looks at the registers of the program */
	.align 2
S(jit_call0):
	sts.l pr,@-r15
	SAVE
	mov r1,r2
	TO_C
	jsr @r2
	nop
	TO_JIT
	LOAD
	lds.l @r15+,pr
	rts
	nop

/* r0: an instruction of the x87 that only works with its registers and always succeeds */
	.align 2
S(jit_x87_asm):
	sts.l pr,@-r15
	SAVE
	mov r0,r4
	TO_C
	mov.l a_x87,r1
	jsr @r1
	nop
	TO_JIT
	LOAD
	lds.l @r15+,pr
	rts
	nop

/* r0: a function of the kernel was called */
	.align 2
S(jit_hle_asm):
	mov.l r0,@(32,r14)
	SAVE
	TO_C
	mov.l a_hle,r1
	jsr @r1
	mov r0,r4
	TO_JIT
	LOAD
	bra S(jit_jump)
	mov.l @(32,r14),r0

/* 32 bits at any address. r0: where, masked; then the value. r1, r2 are lost */
	.align 2
S(jit_load):
	mov.l	l_io,r2
	cmp/hs	r2,r0
	bt	io_load4
	tst #3,r0
	bf 1f
	mov.l @r0,r0             /* never in a delay slot, it may fail */
	rts
	nop
1:	mov.b @r0+,r1
	mov.b @r0+,r2
	extu.b r1,r1
	extu.b r2,r2
	shll8 r2
	or r2,r1
	mov.b @r0+,r2
	mov.b @r0,r0
	extu.b r2,r2
	shll16 r2
	or r2,r1
	shll8 r0
	shll16 r0
	rts
	or r1,r0
/* r0: where, r1: what */
	.align 2
S(jit_store):
	mov.l	l_io,r2
	cmp/hs	r2,r0
	bt	io_store4
	tst #3,r0
	bf 1f
	mov.l r1,@r0
	rts
	nop
1:	mov.b r1,@r0
	mov r1,r2
	shlr8 r2
	add #1,r0
	mov.b r2,@r0
	shlr8 r2
	add #1,r0
	mov.b r2,@r0
	shlr8 r2
	add #1,r0
	mov.b r2,@r0
	rts
	nop
/* the same with 16 bits; what was read gets its sign */
	.globl S(jit_end), S(jit_load2), S(jit_store2)
	.align 2
S(jit_load2):
	mov.l	l_io,r2
	cmp/hs	r2,r0
	bt	io_load2
	tst #1,r0
	bf 1f
	mov.w @r0,r0
	rts
	nop
1:	mov.b @r0+,r1
	mov.b @r0,r0
	extu.b r1,r1
	shll8 r0
	rts
	or r1,r0
	.align 2
S(jit_store2):
	mov.l	l_io,r2
	cmp/hs	r2,r0
	bt	io_store2
	tst #1,r0
	bf 1f
	mov.w r1,@r0
	rts
	nop
1:	mov.b r1,@r0
	mov r1,r2
	shlr8 r2
	add #1,r0
	mov.b r2,@r0
	rts
	nop
/* a chip of the Xbox: a function in C, and it must not cost any register */
io_load4:
	bra io
	mov #4,r2
io_load2:
	sts.l pr,@-r15
	bsr io
	mov #2,r2
	lds.l @r15+,pr
	rts
	exts.w r0,r0
io_store4:
	bra io
	mov #-4,r2
io_store2:
	mov #-2,r2
io:	sts.l pr,@-r15
	mov.l r3,@-r15
	mov.l r4,@-r15
	mov.l r5,@-r15
	mov.l r7,@-r15
	sts.l fpscr,@-r15
	mov r0,r4
	mov #4,r0
	shll16 r0
	lds r0,fpscr
	fmov.s fr0,@-r15
	fmov.s fr1,@-r15
	fmov.s fr2,@-r15
	fmov.s fr3,@-r15
	fmov.s fr4,@-r15
	fmov.s fr5,@-r15
	fmov.s fr6,@-r15
	fmov.s fr7,@-r15
	fmov.s fr8,@-r15
	fmov.s fr9,@-r15
	fmov.s fr10,@-r15
	fmov.s fr11,@-r15
	mov #-8,r0
	shll16 r0
	shll8 r0
	or r0,r4
	mov r2,r5
	mov r1,r3
	TO_C
	cmp/pz r5
	bf/s 1f
	mov r3,r0
	mov.l l_read,r1
	jsr @r1
	nop
	bra 2f
	nop
1:	neg r5,r6
	mov.l l_write,r1
	jsr @r1
	mov r0,r5
2:	mov #4,r1
	shll16 r1
	lds r1,fpscr
	fmov.s @r15+,fr11
	fmov.s @r15+,fr10
	fmov.s @r15+,fr9
	fmov.s @r15+,fr8
	fmov.s @r15+,fr7
	fmov.s @r15+,fr6
	fmov.s @r15+,fr5
	fmov.s @r15+,fr4
	fmov.s @r15+,fr3
	fmov.s @r15+,fr2
	fmov.s @r15+,fr1
	fmov.s @r15+,fr0
	lds.l @r15+,fpscr
	mov.l @r15+,r7
	mov.l @r15+,r5
	mov.l @r15+,r4
	mov.l @r15+,r3
	lds.l @r15+,pr
	mov.l l_mask,r6
	rts
	nop
	.align 2
l_io: .long 0x05000000
l_read: .long S(io_read)
l_write: .long S(io_write)
l_mask: .long 0x07FFFFFF
S(jit_end):

/* r0: the address of an instruction of the x87 that found another depth of the stack */
	.align 2
	.globl S(jit_top_asm), S(jit_fist_asm)
S(jit_top_asm):
	mov.l r0,@(32,r14)
	SAVE
	TO_C
	mov.l a_top,r1
	jsr @r1
	mov r0,r4
	mov.l r0,@-r15
	LOAD
	TO_JIT
	mov.l @r15+,r0
	jmp @r0
	nop
/* r1: a function of C for MMX or SSE, r0 and r2: what it gets. r0 to r3, r7 and all fr are lost */
	.align 2
	.globl S(jit_two)
S(jit_two):
	sts.l pr,@-r15
	mov.l r4,@-r15
	mov.l r5,@-r15
	mov r1,r3
	mov r0,r4
	mov r2,r5
	TO_C
	jsr @r3
	nop
	TO_JIT
	mov.l @r15+,r5
	mov.l @r15+,r4
	lds.l @r15+,pr
	rts
	mov.l a_mask,r6
/* r2: see x86_fist; r2, r1: the whole number. fpscr is for double numbers, and all other registers stay */
	.align 2
S(jit_fist_asm):
	sts.l pr,@-r15
	mov.l r3,@-r15
	mov.l r4,@-r15
	mov.l r5,@-r15
	mov.l r7,@-r15
	fmov.s fr0,@-r15
	fmov.s fr1,@-r15
	fmov.s fr2,@-r15
	fmov.s fr3,@-r15
	fmov.s fr4,@-r15
	fmov.s fr5,@-r15
	fmov.s fr6,@-r15
	fmov.s fr7,@-r15
	fmov.s fr8,@-r15
	fmov.s fr9,@-r15
	fmov.s fr10,@-r15
	fmov.s fr11,@-r15
	mov #4,r1
	shll16 r1
	lds r1,fpscr
	TO_C
	mov.l a_fist,r1
	jsr @r1
	mov r2,r4
	mov r0,r2
	mov #12,r0
	shll16 r0
	lds r0,fpscr
	fmov.s @r15+,fr11
	fmov.s @r15+,fr10
	fmov.s @r15+,fr9
	fmov.s @r15+,fr8
	fmov.s @r15+,fr7
	fmov.s @r15+,fr6
	fmov.s @r15+,fr5
	fmov.s @r15+,fr4
	fmov.s @r15+,fr3
	fmov.s @r15+,fr2
	fmov.s @r15+,fr1
	fmov.s @r15+,fr0
	mov.l @r15+,r7
	mov.l @r15+,r5
	mov.l @r15+,r4
	mov.l @r15+,r3
	lds.l @r15+,pr
	mov.l a_mask,r6
	rts
	nop

	.align 2
a_x87: .long S(x86_x87)
a_top: .long S(jit_top)
a_fist: .long S(x86_fist)
a_mask: .long 0x07FFFFFF
a_do: .long S(jit_one)
a_bad: .long S(x86_bad)
a_cond: .long S(x86_cond)
a_hle: .long S(jit_hle)
#ifdef __linux__
	.section .note.GNU-stack,"",%progbits
#endif
