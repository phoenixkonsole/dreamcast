/* The loops of alist.c that take the time. (c) 2026 Pascal Papara. GPL v3 or later. */
#ifdef __linux__
#define S(x) x
#else
#define S(x) _##x
#endif
	/* qemu-sh4 reads 32 bits for mac.w, so the tests do it without */
	.macro MACC a, b
#ifdef __linux__
	mov.l r8,@-r15
	mov.l r9,@-r15
	mov.l r10,@-r15
	sts macl,r10
	mov.w @\a+,r8
	mov.w @\b+,r9
	muls.w r8,r9
	sts macl,r8
	add r8,r10
	lds r10,macl
	mov.l @r15+,r10
	mov.l @r15+,r9
	mov.l @r15+,r8
#else
	mac.w @\a+,@\b+
#endif
	.endm
	/* and stores the sum of addv in the wrong register */
	.macro ADDO a, b
#ifdef __linux__
	mov.l r8,@-r15
	mov.l r9,@-r15
	mov \b,r8
	mov \a,r9
	add \a,\b
	addv r9,r8
	mov.l @r15+,r9
	mov.l @r15+,r8
#else
	addv \a,\b
#endif
	.endm
	.text

/* 8 samples: what came before and the 8 differences, a table with 3 to 10 factors for each, to */
	.align 5
	.globl S(al_unpack)
S(al_unpack):
	mov #-11,r3
	mov #0,r7
	mov r4,r1
	clrmac
	MACC r5,r1
	MACC r5,r1
	MACC r5,r1
	sts macl,r2
	shad r3,r2
	exts.w r2,r0
	cmp/eq r0,r2
	bf 20f
10:	mov.w r0,@r6
	add #2,r6
	mov r4,r1
	clrmac
	MACC r5,r1
	MACC r5,r1
	MACC r5,r1
	MACC r5,r1
	sts macl,r2
	shad r3,r2
	exts.w r2,r0
	cmp/eq r0,r2
	bf 21f
11:	mov.w r0,@r6
	add #2,r6
	mov r4,r1
	clrmac
	MACC r5,r1
	MACC r5,r1
	MACC r5,r1
	MACC r5,r1
	MACC r5,r1
	sts macl,r2
	shad r3,r2
	exts.w r2,r0
	cmp/eq r0,r2
	bf 22f
12:	mov.w r0,@r6
	add #2,r6
	mov r4,r1
	clrmac
	MACC r5,r1
	MACC r5,r1
	MACC r5,r1
	MACC r5,r1
	MACC r5,r1
	MACC r5,r1
	sts macl,r2
	shad r3,r2
	exts.w r2,r0
	cmp/eq r0,r2
	bf 23f
13:	mov.w r0,@r6
	add #2,r6
	mov r4,r1
	clrmac
	MACC r5,r1
	MACC r5,r1
	MACC r5,r1
	MACC r5,r1
	MACC r5,r1
	MACC r5,r1
	MACC r5,r1
	sts macl,r2
	shad r3,r2
	exts.w r2,r0
	cmp/eq r0,r2
	bf 24f
14:	mov.w r0,@r6
	add #2,r6
	mov r4,r1
	clrmac
	MACC r5,r1
	MACC r5,r1
	MACC r5,r1
	MACC r5,r1
	MACC r5,r1
	MACC r5,r1
	MACC r5,r1
	MACC r5,r1
	sts macl,r2
	shad r3,r2
	exts.w r2,r0
	cmp/eq r0,r2
	bf 25f
15:	mov.w r0,@r6
	add #2,r6
	mov r4,r1
	clrmac
	MACC r5,r1
	MACC r5,r1
	MACC r5,r1
	MACC r5,r1
	MACC r5,r1
	MACC r5,r1
	MACC r5,r1
	MACC r5,r1
	MACC r5,r1
	sts macl,r2
	shad r3,r2
	exts.w r2,r0
	cmp/eq r0,r2
	bf 26f
16:	mov.w r0,@r6
	add #2,r6
	mov r4,r1
	clrmac
	MACC r5,r1
	MACC r5,r1
	MACC r5,r1
	MACC r5,r1
	MACC r5,r1
	MACC r5,r1
	MACC r5,r1
	MACC r5,r1
	MACC r5,r1
	MACC r5,r1
	sts macl,r2
	shad r3,r2
	exts.w r2,r0
	cmp/eq r0,r2
	bf 27f
17:	mov.w r0,@r6
	rts
	add #2,r6
20:	shll r2
	mov.w 9f,r0
	bra 10b
	addc r7,r0
21:	shll r2
	mov.w 9f,r0
	bra 11b
	addc r7,r0
22:	shll r2
	mov.w 9f,r0
	bra 12b
	addc r7,r0
23:	shll r2
	mov.w 9f,r0
	bra 13b
	addc r7,r0
24:	shll r2
	mov.w 9f,r0
	bra 14b
	addc r7,r0
25:	shll r2
	mov.w 9f,r0
	bra 15b
	addc r7,r0
26:	shll r2
	mov.w 9f,r0
	bra 16b
	addc r7,r0
27:	shll r2
	mov.w 9f,r0
	bra 17b
	addc r7,r0
9:	.word 0x7FFF

/* n, to left, right, echo left, right, volume left, right, echo, from. The high halves are what counts */
	.align 5
	.globl S(al_wet)
S(al_wet):
	mov.l r8,@-r15
	mov.l r9,@-r15
	mov.l r10,@-r15
	mov.l r11,@-r15
	mov.l r12,@-r15
	mov.l @r4+,r12
	mov.l @r4+,r5
	mov.l @r4+,r6
	mov.l @r4+,r7
	mov.l @r4+,r8
	mov.l @r4+,r9
	mov.l @r4+,r10
	mov.l @r4+,r11
	mov.l @r4+,r4
	.align 2
1:	mov.w @r4+,r1
	mov.w @r5,r0
	mul.l r9,r1
	shll16 r0
	sts macl,r2
	mul.l r10,r1
	ADDO r2,r0
	bt 40f
30:	swap.w r0,r0
	mov.w r0,@r5
	add #2,r5
	swap.w r2,r2
	mov.w @r6,r0
	exts.w r2,r2
	sts macl,r3
	shll16 r0
	mul.l r11,r2
	ADDO r3,r0
	bt 41f
31:	swap.w r0,r0
	mov.w r0,@r6
	add #2,r6
	swap.w r3,r3
	mov.w @r7,r0
	exts.w r3,r3
	sts macl,r2
	shll16 r0
	mul.l r11,r3
	ADDO r2,r0
	bt 42f
32:	swap.w r0,r0
	mov.w r0,@r7
	add #2,r7
	mov.w @r8,r0
	sts macl,r3
	shll16 r0
	ADDO r3,r0
	bt 43f
33:	swap.w r0,r0
	mov.w r0,@r8
	add #2,r8
	dt r12
	bf 1b
	mov.l @r15+,r12
	mov.l @r15+,r11
	mov.l @r15+,r10
	mov.l @r15+,r9
	rts
	mov.l @r15+,r8
40:	cmp/pz r2
	mov.l 98f,r0
	bt 30b
	bra 30b
	shll16 r0
41:	cmp/pz r3
	mov.l 98f,r0
	bt 31b
	bra 31b
	shll16 r0
42:	cmp/pz r2
	mov.l 98f,r0
	bt 32b
	bra 32b
	shll16 r0
43:	cmp/pz r3
	mov.l 98f,r0
	bt 33b
	bra 33b
	shll16 r0
	.align 2
98:	.long 0x7FFF8000

/* the same without an echo */
	.align 5
	.globl S(al_dry)
S(al_dry):
	mov.l r8,@-r15
	mov.l r9,@-r15
	mov.l r10,@-r15
	mov.l r11,@-r15
	mov.l r12,@-r15
	mov.l @r4+,r12
	mov.l @r4+,r5
	mov.l @r4+,r6
	mov.l @r4+,r7
	mov.l @r4+,r8
	mov.l @r4+,r9
	mov.l @r4+,r10
	mov.l @r4+,r11
	mov.l @r4+,r4
	.align 2
1:	mov.w @r4+,r1
	mov.w @r5,r0
	mul.l r9,r1
	shll16 r0
	sts macl,r2
	mul.l r10,r1
	ADDO r2,r0
	bt 40f
30:	swap.w r0,r0
	mov.w r0,@r5
	add #2,r5
	mov.w @r6,r0
	sts macl,r3
	shll16 r0
	ADDO r3,r0
	bt 41f
31:	swap.w r0,r0
	mov.w r0,@r6
	add #2,r6
	dt r12
	bf 1b
	mov.l @r15+,r12
	mov.l @r15+,r11
	mov.l @r15+,r10
	mov.l @r15+,r9
	rts
	mov.l @r15+,r8
40:	cmp/pz r2
	mov.l 98f,r0
	bt 30b
	bra 30b
	shll16 r0
41:	cmp/pz r3
	mov.l 98f,r0
	bt 31b
	bra 31b
	shll16 r0
	.align 2
98:	.long 0x7FFF8000

/* from, to, position, step, n, curve; gives the position back */
	.align 5
	.globl S(al_rate)
S(al_rate):
	mov.l r8,@-r15
	mov.l r9,@-r15
	mov.l r10,@-r15
	mov.l r11,@-r15
	mov.l @(16,r15),r8		/* how many */
	mov.l @(20,r15),r9		/* the curve */
	mov.w 97f,r10			/* 63 rows of 8 bytes */
	mov.w 96f,r11			/* a half */
	mov #-7,r3
	.align 2
1:	mov r6,r1
	mov r6,r2
	shlr16 r1
	shld r3,r2
	add r1,r1
	and r10,r2
	add r4,r1
	add r9,r2
	lds r11,macl
	MACC r1,r2
	MACC r1,r2
	MACC r1,r2
	MACC r1,r2
	add r7,r6
	sts macl,r0
	ADDO r0,r0
	bt 40f
30:	swap.w r0,r0
	dt r8
	mov.w r0,@r5
	bf/s 1b
	add #2,r5
	mov.l @r15+,r11
	mov.l @r15+,r10
	mov.l @r15+,r9
	mov.l @r15+,r8
	rts
	mov r6,r0
40:	cmp/pz r0			/* turned round by the overflow */
	mov.l 98f,r0
	bf 30b
	bra 30b
	shll16 r0
96:	.word 0x4000
97:	.word 0x1F8
	.align 2
98:	.long 0x7FFF8000

/* n, gain, from, to */
	.align 5
	.globl S(al_mix)
S(al_mix):
	.align 2
1:	mov.w @r6+,r1
	mov.w @r7,r0
	mul.l r5,r1
	shll16 r0
	sts macl,r2
	add r2,r2
	ADDO r2,r0
	bt 40f
30:	swap.w r0,r0
	mov.w r0,@r7
	add #2,r7
	dt r4
	bf 1b
	rts
	nop
40:	cmp/pz r2
	mov.l 98f,r0
	bt 30b
	bra 30b
	shll16 r0
	.align 2
98:	.long 0x7FFF8000

/* the same with a step of one sample: always the same row of the curve. From, to, row, n */
	.align 5
	.globl S(al_same)
S(al_same):
	mov.w 96f,r3			/* a half */
	.align 2
1:	mov r6,r2
	lds r3,macl
	MACC r4,r2
	MACC r4,r2
	MACC r4,r2
	MACC r4,r2
	add #-6,r4
	sts macl,r0
	ADDO r0,r0
	bt 40f
30:	swap.w r0,r0
	dt r7
	mov.w r0,@r5
	bf/s 1b
	add #2,r5
	rts
	nop
40:	cmp/pz r0
	mov.l 98f,r0
	bf 30b
	bra 30b
	shll16 r0
96:	.word 0x4000
	.align 2
98:	.long 0x7FFF8000

/* n, from, to: simply added */
	.align 5
	.globl S(al_add)
S(al_add):
	.align 2
1:	mov.w @r5+,r1
	mov.w @r6,r0
	add r1,r0
	exts.w r0,r2
	cmp/eq r0,r2
	bf 40f
30:	dt r4
	mov.w r0,@r6
	bf/s 1b
	add #2,r6
	rts
	nop
40:	shll r0
	mov.w 97f,r0
	mov #0,r2
	bra 30b
	addc r2,r0
97:	.word 0x7FFF

/* 8 factors for each sample. From, to, factors, n */
	.align 5
	.globl S(al_filter)
S(al_filter):
	mov.w 96f,r3			/* a half */
	.align 2
1:	mov r4,r1
	mov r6,r2
	lds r3,macl
	MACC r1,r2
	MACC r1,r2
	MACC r1,r2
	MACC r1,r2
	MACC r1,r2
	MACC r1,r2
	MACC r1,r2
	MACC r1,r2
	add #2,r4
	sts macl,r0
	ADDO r0,r0
	bt 40f
30:	swap.w r0,r0
	dt r7
	mov.w r0,@r5
	bf/s 1b
	add #2,r5
	rts
	nop
40:	cmp/pz r0
	mov.l 98f,r0
	bf 30b
	bra 30b
	shll16 r0
96:	.word 0x4000
	.align 2
98:	.long 0x7FFF8000
