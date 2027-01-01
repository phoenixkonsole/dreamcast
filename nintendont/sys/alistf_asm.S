/* The loops of alistf.c. Groups of four floats go through fipr and ftrv. (c) 2026 Pascal Papara. GPL v3 or later. */
#ifdef __linux__
#define S(x) x
#define A 4
	.macro IN			/* single precision, as on the Dreamcast */
	sts fpscr,r3
	mov.l r3,@-r15
	mov.l 9f,r3
	bra 8f
	lds r3,fpscr
	.align 2
9:	.long 0x40001
8:
	.endm
	.macro OUT
	mov.l @r15+,r3
	lds r3,fpscr
	.endm
	.macro TIMES			/* qemu-sh4 gets ftrv and fipr wrong: with single instructions there */
	mov.l r1,@-r15
	mov.l r2,@-r15
	sts fpscr,r1
	mov.l r1,@-r15
	mov #4,r2
	shll16 r2
	add #1,r2
	lds r2,fpscr
	.irp r, 4, 5, 6, 7, 8, 9, 10, 11
	fmov.s fr\r,@-r15
	.endr
	frchg
	.irp r, 15, 14, 13, 12, 11, 10, 9, 8, 7, 6, 5, 4, 3, 2, 1, 0
	fmov.s fr\r,@-r15
	.endr
	frchg
	fmov fr0,fr8
	fmov fr1,fr9
	fmov fr2,fr10
	fmov fr3,fr11
	fldi0 fr4
	fldi0 fr5
	fldi0 fr6
	fldi0 fr7
	.irp v, 8, 9, 10, 11
	.irp o, 4, 5, 6, 7
	fmov.s @r15+,fr0
	fmul fr\v,fr0
	fadd fr0,fr\o
	.endr
	.endr
	fmov fr4,fr0
	fmov fr5,fr1
	fmov fr6,fr2
	fmov fr7,fr3
	.irp r, 11, 10, 9, 8, 7, 6, 5, 4
	fmov.s @r15+,fr\r
	.endr
	mov.l @r15+,r1
	lds r1,fpscr
	mov.l @r15+,r2
	mov.l @r15+,r1
	.endm
	.macro PAIRS			/* and turns pairs of single ones round */
	.endm
	.macro LOAD2 r, a, b
	fmov.s @\r+,fr\a
	fmov.s @\r+,fr\b
	.endm
	.macro STORE2 r, a, b
	fmov.s fr\b,@-\r
	fmov.s fr\a,@-\r
	.endm
	.macro MOVE2 a, b, c, d		/* a and b to c and d */
	fmov fr\a,fr\c
	fmov fr\b,fr\d
	.endm
	.macro ALONG
	fmul fr3,fr7
	fmul fr0,fr4
	fmul fr1,fr5
	fmul fr2,fr6
	fadd fr4,fr7
	fadd fr5,fr7
	fadd fr6,fr7
	.endm
#else
#define S(x) _##x
#define A 0
	.macro IN
	.endm
	.macro OUT
	.endm
	.macro TIMES
	ftrv xmtrx,fv0
	.endm
	.macro PAIRS
	fschg
	.endm
	.macro LOAD2 r, a, b
	fmov.d @\r+,dr\a
	.endm
	.macro STORE2 r, a, b
	fmov.d dr\a,@-\r
	.endm
	.macro MOVE2 a, b, c, d
	fmov dr\a,dr\c
	.endm
	.macro ALONG
	fipr fv0,fv4
	.endm
#endif
	.text
	.macro MATRIX r
	frchg
	LOAD2 \r, 0, 1
	LOAD2 \r, 2, 3
	LOAD2 \r, 4, 5
	LOAD2 \r, 6, 7
	LOAD2 \r, 8, 9
	LOAD2 \r, 10, 11
	LOAD2 \r, 12, 13
	LOAD2 \r, 14, 15
	frchg
	.endm
/* to, from, how many times 32 bytes: both at multiples of 8 */
	.align 5
	.globl S(af_copy)
S(af_copy):
	IN
	PAIRS
	add #32,r4
	.align 2
1:	LOAD2 r5,0,1
	dt r6
	LOAD2 r5,2,3
	LOAD2 r5,4,5
	LOAD2 r5,6,7
	STORE2 r4,6,7
	STORE2 r4,4,5
	STORE2 r4,2,3
	STORE2 r4,0,1
	bf.s 1b
	add #64,r4
	PAIRS
	OUT
	rts
	nop

/* 16 samples: bytes (at address ^ 3), to, the matrix of the predictor, what the 16 values of 4 bits mean. Two samples and the
 * two before them are a vector, and what comes out are the next two, twice: see find_two(). Returns the sum of the fourth
 * powers of every second one */
	.align 5
	.globl S(af_decode)
S(af_decode):
	IN
	PAIRS
	MATRIX r6
	PAIRS
	add #-8,r5
	fldi0 fr4
	fmov.s @r5+,fr3
	mov #8,r2
	fmov.s @r5+,fr2
	mov r5,r6
	add #4,r6
	mov r4,r0
	xor #3,r0
	mov.b @r0,r1
	add #1,r4
	mov r1,r0
	and #0xF0,r0
	shlr2 r0
	.align 2
1:	fmov.s @(r0,r7),fr0
	mov r1,r0
	and #15,r0
	shll2 r0
	fmov.s @(r0,r7),fr1
	mov r4,r0
	TIMES
	xor #3,r0
	mov.b @r0,r1
	add #1,r4
	dt r2
	mov r1,r0
	and #0xF0,r0
	fmov.s fr0,@r5
	shlr2 r0
	fmul fr0,fr0
	fmov.s fr1,@r6
	add #8,r5
	fmac fr0,fr0,fr4
	bf/s 1b
	add #8,r6
	fmov fr4,fr0
	OUT
	rts
	nop

/* from, to, position, step, n in 4, curve. From the first to the last: they may be written over those that were read */
	.macro ONE
	fmov.s @r1+,fr0
	fmov.s @r2+,fr4
	fmov.s @r1+,fr1
	fmov.s @r2+,fr5
	fmov.s @r1+,fr2
	fmov.s @r2+,fr6
	fmov.s @r1,fr3
	mov r6,r1
	fmov.s fr7,@r5
	shlr16 r1
	fmov.s @r2,fr7
	add #4,r5
	mov r6,r2
	shll2 r1
	shld r3,r2
	add r4,r1
	and r10,r2
	add r7,r6
	ALONG
	add r9,r2
	.endm
	.align 5
	.globl S(af_rate)
S(af_rate):
	IN
	mov.l r8,@-r15
	mov.l r9,@-r15
	mov.l r10,@-r15
	mov.l @(12+A,r15),r8
	mov.l @(16+A,r15),r9
	mov.w 7f,r10
	shlr2 r8
	tst r8,r8
	bt 2f
	add #-4,r5
	fmov.s @r5,fr7			/* the loop writes the one before first */
	mov #-6,r3
	mov r6,r1
	mov r6,r2
	shlr16 r1
	shld r3,r2
	shll2 r1
	and r10,r2
	add r4,r1
	add r9,r2
	add r7,r6
	.align 2
1:	ONE
	ONE
	dt r8
	ONE
	ONE
	bf 1b
	fmov.s fr7,@r5
2:	mov.l @r15+,r10
	mov.l @r15+,r9
	mov.l @r15+,r8
	OUT
	rts
	nop
7:	.word 0x3F0

/* matrix (16 floats, a column after the other), from, to, n in 4: to = matrix * from, all at whole 8 bytes */

	.align 5
	.globl S(af_four)
S(af_four):
	IN
	PAIRS
	MATRIX r4
	.align 2
1:	LOAD2 r5, 0, 1
	LOAD2 r5, 2, 3
	dt r7
	TIMES
	add #16,r6
	STORE2 r6, 2, 3
	STORE2 r6, 0, 1
	bf/s 1b
	add #16,r6
	PAIRS
	OUT
	rts
	nop
/* the same, added to what is there */
	.align 5
	.globl S(af_four_more)
S(af_four_more):
	IN
	PAIRS
	MATRIX r4
	.align 2
1:	LOAD2 r5, 0, 1
	LOAD2 r5, 2, 3
	LOAD2 r6, 4, 5
	TIMES
	LOAD2 r6, 6, 7
	dt r7
	fadd fr4,fr0
	fadd fr5,fr1
	fadd fr6,fr2
	fadd fr7,fr3
	STORE2 r6, 2, 3
	STORE2 r6, 0, 1
	bf/s 1b
	add #16,r6
	PAIRS
	OUT
	rts
	nop

/* n, four to, four from, the matrix */
	.macro BUS fa, fb, r
	fmov.s @\r,\fb
	fadd \fa,\fb
	fmov.s \fb,@\r
	.endm
	.align 5
	.globl S(af_mix4)
S(af_mix4):
	IN
	mov.l r8,@-r15
	mov.l r9,@-r15
	mov.l r10,@-r15
	mov.l r11,@-r15
	PAIRS
	MATRIX r7
	PAIRS
	mov.l @r5+,r8
	mov.l @r5+,r9
	mov.l @r5+,r10
	mov.l @r5+,r11
	mov.l @r6+,r1
	mov.l @r6+,r2
	mov.l @r6+,r3
	mov.l @r6+,r7
	.align 2
1:	fmov.s @r1+,fr0
	fmov.s @r2+,fr1
	fmov.s @r3+,fr2
	fmov.s @r7+,fr3
	dt r4
	TIMES
	fmov.s @r8,fr4
	fmov.s @r9,fr5
	fadd fr0,fr4
	fmov.s @r10,fr6
	fadd fr1,fr5
	fmov.s @r11,fr7
	fadd fr2,fr6
	fmov.s fr4,@r8
	fadd fr3,fr7
	fmov.s fr5,@r9
	add #4,r8
	fmov.s fr6,@r10
	add #4,r9
	fmov.s fr7,@r11
	add #4,r10
	bf/s 1b
	add #4,r11
	mov.l @r15+,r11
	mov.l @r15+,r10
	mov.l @r15+,r9
	mov.l @r15+,r8
	OUT
	rts
	nop

/* n in 8, factor, from, to: at whole 8 bytes */
	.align 5
	.globl S(af_add)
S(af_add):
	IN
	fmov.s @r5,fr0
	mov #-3,r1
	shld r1,r4
	PAIRS
	.align 2
1:	LOAD2 r6, 2, 3
	LOAD2 r7, 4, 5
	LOAD2 r6, 6, 7
	fmac fr0,fr2,fr4
	LOAD2 r7, 8, 9
	fmac fr0,fr3,fr5
	fmac fr0,fr6,fr8
	fmac fr0,fr7,fr9
	STORE2 r7, 8, 9
	dt r4
	STORE2 r7, 4, 5
	add #16,r7
	LOAD2 r6, 2, 3
	LOAD2 r7, 4, 5
	LOAD2 r6, 6, 7
	fmac fr0,fr2,fr4
	LOAD2 r7, 8, 9
	fmac fr0,fr3,fr5
	fmac fr0,fr6,fr8
	fmac fr0,fr7,fr9
	STORE2 r7, 8, 9
	STORE2 r7, 4, 5
	bf/s 1b
	add #16,r7
	PAIRS
	OUT
	rts
	nop

/* from the memory, to, n in 2: the first sample is the upper half of a word */
	.align 5
	.globl S(af_float)
S(af_float):
	IN
	mov r5,r0			/* eight at once when they go to a multiple of 8 */
	tst #7,r0
	mov r6,r7
	bf/s 3f
	shlr2 r7
	shlr r7
	tst r7,r7
	bt 3f
	PAIRS
	mov r6,r0
	and #7,r0
	mov r0,r6
	add #32,r5
	.align 2
2:	mov.w @(14,r4),r0
	dt r7
	lds r0,fpul
	mov.w @(12,r4),r0
	float fpul,fr6
	lds r0,fpul
	mov.w @(10,r4),r0
	float fpul,fr7
	lds r0,fpul
	mov.w @(8,r4),r0
	float fpul,fr4
	STORE2 r5,6,7
	lds r0,fpul
	mov.w @(6,r4),r0
	float fpul,fr5
	lds r0,fpul
	mov.w @(4,r4),r0
	float fpul,fr2
	STORE2 r5,4,5
	lds r0,fpul
	mov.w @(2,r4),r0
	float fpul,fr3
	lds r0,fpul
	mov.w @r4,r0
	float fpul,fr0
	STORE2 r5,2,3
	lds r0,fpul
	add #16,r4
	float fpul,fr1
	STORE2 r5,0,1
	bf/s 2b
	add #64,r5
	PAIRS
	tst r6,r6
	bt/s 4f
	add #-32,r5
3:	shlr r6
	.align 2
1:	mov.l @r4+,r1
	mov r1,r2
	shlr16 r2
	exts.w r1,r1
	exts.w r2,r2
	lds r2,fpul
	float fpul,fr0
	lds r1,fpul
	dt r6
	float fpul,fr1
	fmov.s fr0,@r5
	add #4,r5
	fmov.s fr1,@r5
	bf/s 1b
	add #4,r5
4:	OUT
	rts
	nop
/* and back, no further than 16 bits go */
	.align 5
	.globl S(af_int)
S(af_int):
	IN
	mov r4,r0			/* eight at once when they come from a multiple of 8: times 65536 it is ftrc that goes no further */
	tst #7,r0
	mov r6,r7
	bf/s 8f
	shlr2 r7
	shlr r7
	tst r7,r7
	bt 8f
	mov.l 6f,r1
	mov #0x47,r2
	lds r1,fpul
	shll16 r2
	fsts fpul,fr0
	shll8 r2
	lds r2,fpul
	mov r6,r0
	fsts fpul,fr8			/* half of one, to round */
	and #7,r0
	fsts fpul,fr9
	mov r0,r6
	PAIRS
	.align 2
9:	LOAD2 r4,2,3
	MOVE2 8,9,4,5
	LOAD2 r4,6,7
	MOVE2 8,9,10,11
	fmac fr0,fr2,fr4
	fmac fr0,fr3,fr5
	fmac fr0,fr6,fr10
	fmac fr0,fr7,fr11
	ftrc fr4,fpul
	sts fpul,r1
	ftrc fr5,fpul
	sts fpul,r2
	swap.w r1,r1
	ftrc fr10,fpul
	xtrct r1,r2
	sts fpul,r1
	ftrc fr11,fpul
	mov.l r2,@r5
	sts fpul,r2
	swap.w r1,r1
	LOAD2 r4,2,3
	xtrct r1,r2
	MOVE2 8,9,4,5
	mov.l r2,@(4,r5)
	LOAD2 r4,6,7
	MOVE2 8,9,10,11
	fmac fr0,fr2,fr4
	fmac fr0,fr3,fr5
	fmac fr0,fr6,fr10
	fmac fr0,fr7,fr11
	ftrc fr4,fpul
	sts fpul,r1
	ftrc fr5,fpul
	sts fpul,r2
	swap.w r1,r1
	ftrc fr10,fpul
	xtrct r1,r2
	sts fpul,r1
	ftrc fr11,fpul
	mov.l r2,@(8,r5)
	sts fpul,r2
	swap.w r1,r1
	dt r7
	xtrct r1,r2
	mov.l r2,@(12,r5)
	bf/s 9b
	add #16,r5
	PAIRS
	tst r6,r6
	bt 5f
8:	shlr r6
	.align 2
1:	fmov.s @r4+,fr0
	fmov.s @r4+,fr1
	ftrc fr0,fpul
	sts fpul,r1
	ftrc fr1,fpul
	exts.w r1,r0
	sts fpul,r2
	cmp/eq r0,r1
	exts.w r2,r0
	bf 3f
7:	cmp/eq r0,r2
	bf 4f
2:	shll16 r1
	extu.w r2,r2
	or r2,r1
	dt r6
	mov.l r1,@r5
	bf/s 1b
	add #4,r5
5:	OUT
	rts
	nop
	.align 2
6:	.long 0x47800000
3:	shll r1				/* T: below 0 */
	mov.w 7f,r1
	mov #0,r3
	bra 7b
	addc r3,r1
4:	shll r2
	mov.w 7f,r2
	mov #0,r3
	bra 2b
	addc r3,r2
7:	.word 0x7FFF
