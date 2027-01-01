! Corners of strips, for the two ways in which programs usually write them. ge.c, "the quick way", has the same in C for all others.
! (c) 2026 Pascal Papara. GPL v3 or later.
!
! int corners_short(Corner *to, const u16 *index, int n, struct Fast *f)     u v: u16, colour: 8888, x y z: s16; 16 bytes
! int corners_float(...)                                                      u v: float, colour: 8888, x y z: float; 24 bytes
! The matrix of f is in XMTRX. The result: beyond which edges any is | beyond which all are << 8, or -1: one is behind the eye.
!
! struct Fast: 0 us vs uo vo, 16 fa fb scale near, 32 x0 x1 y0 y1, 48 vaddr, 52 the corners that are ready: 64 of them, with the address of
! their numbers where the flags will be, and the edges in the lowest bits of the last word
	.text
! int strips_short(Corner *to, const u16 *index, const u32 *words, struct Fast *f, int strips), strips_float(...): many strips in one go. Words
! are the commands that draw them, their number of corners is in the lower half. Those outside of the picture are left out, the others get
! their END. The result: how many are left, when one of them is behind the eye. 136 of Fast: the end of what was written
	.macro	CORNERS name, float, many
	.globl	\name
	.balign	32
\name:
	mov.l	r8,@-r15
	mov.l	r9,@-r15
	mov.l	r10,@-r15
	mov.l	r11,@-r15
	mov.l	r12,@-r15
	mov.l	r13,@-r15
	mov.l	r14,@-r15
	fmov.s	fr12,@-r15
	fmov.s	fr13,@-r15
	fmov.s	fr14,@-r15
	fmov.s	fr15,@-r15
	mov	r7,r14
	fmov.s	@r14+,fr12
	fmov.s	@r14+,fr13
	fmov.s	@r14+,fr14
	fmov.s	@r14+,fr15
	fmov.s	@r14+,fr9
	fmov.s	@r14+,fr10
	fmov.s	@r14+,fr8
	fmov.s	@r14+,fr11		! the nearest so far; r14: the edges
	mov.l	@(48,r7),r8
	mov.l	@(52,r7),r10
	mov.l	9f,r11
	mov	#-32,r9
	shll16	r9
	shll8	r9			! VERTEX
	mov	#15,r12
	.if	\many
	mov.l	@(44,r15),r1
	mov	r6,r13
	fmov.s	fr11,@-r15		! 8: the nearest of those that are seen
	mov.l	r7,@-r15
	mov.l	r1,@-r15		! 0: how many are left
11:	mov.l	@r13+,r6
	mov	#15,r12
	extu.w	r6,r6
	mov	r4,r7			! where this strip begins
	.else
	mov	#0,r13
	.endif
	.balign	4
1:	mov.w	@r5+,r1
	extu.w	r1,r1
	mov	#63,r0
	mov	r1,r2
	and	r0,r2
	shll2	r2
	shll2	r2
	shll	r2
	add	r10,r2
	.if	\float
	mov	r1,r0
	shll	r1
	add	r0,r1
	shll2	r1
	shll	r1
	.else
	shll2	r1
	shll2	r1
	.endif
	add	r8,r1
	mov.l	@r2,r0
	cmp/eq	r0,r1
	bf	5f
2:	mov.l	@(28,r2),r1
	mov	#15,r3
	and	r1,r3			! its edges
	and	r3,r12
	.if	\many
	.else
	or	r3,r13
	.endif
	xor	r3,r1			! the last word
	fschg
	fmov	@r2+,dr0
	fmov	@r2+,dr2
	fmov	@r2+,dr4
	fmov	@r2,dr6
	movca.l	r0,@r4
	add	#32,r4
	fmov	dr6,@-r4
	fmov	dr4,@-r4
	fmov	dr2,@-r4
	fmov	dr0,@-r4
	fschg
	mov.l	r9,@r4
	mov.l	r1,@(28,r4)
	fcmp/gt	fr11,fr3
	bf	3f
	fmov	fr3,fr11
3:	dt	r6
	bf/s	1b
	add	#32,r4
	.if	\many
	tst	r12,r12
	mov	r4,r1
	bf/s	12f
	mov	#-16,r0
	add	#-32,r1
	mov.b	r0,@(3,r1)		! END
	mov	#8,r0
	fmov.s	fr11,@(r0,r15)
13:	mov.l	@r15,r1
	dt	r1
	bf/s	11b
	mov.l	r1,@r15
14:	mov.l	@r15+,r0
	mov.l	@r15+,r7
	fmov.s	@r15+,fr11
	mov	r7,r3
	add	#124,r3
	mov.l	r4,@(12,r3)
	mov	r7,r3
	add	#32,r3
	bra	4f
	fmov.s	fr11,@-r3
12:	mov	#8,r0			! nobody can see it
	fmov.s	@(r0,r15),fr11
	bra	13b
	mov	r7,r4
	.else
	mov	r7,r0
	add	#32,r0
	fmov.s	fr11,@-r0
	shll8	r12
	mov	r13,r0
	or	r12,r0
	.endif
4:	fmov.s	@r15+,fr15
	fmov.s	@r15+,fr14
	fmov.s	@r15+,fr13
	fmov.s	@r15+,fr12
	mov.l	@r15+,r14
	mov.l	@r15+,r13
	mov.l	@r15+,r12
	mov.l	@r15+,r11
	mov.l	@r15+,r10
	mov.l	@r15+,r9
	rts
	mov.l	@r15+,r8

	.balign	4
5:	! it has to be calculated. r1: its numbers, r2: where it goes
	.if	\float
	mov	r1,r3
	fmov.s	@r3+,fr4
	fmov.s	@r3+,fr5
	mov.l	@r3+,r0
	fmov.s	@r3+,fr0
	fmov.s	@r3+,fr1
	fmov.s	@r3+,fr2
	fldi1	fr3
	.else
	mov.w	@(8,r1),r0
	lds	r0,fpul
	mov.w	@(10,r1),r0
	float	fpul,fr0
	lds	r0,fpul
	mov.w	@(12,r1),r0
	float	fpul,fr1
	lds	r0,fpul
	mov.w	@r1,r0
	float	fpul,fr2
	extu.w	r0,r0
	lds	r0,fpul
	mov.w	@(2,r1),r0
	float	fpul,fr4
	extu.w	r0,r0
	lds	r0,fpul
	fldi1	fr3
	float	fpul,fr5
	mov.l	@(4,r1),r0
	.endif
	ftrv	xmtrx,fv0
	fmul	fr12,fr4
	mov	r0,r3
	fmul	fr13,fr5
	and	r11,r3
	fldi1	fr6
	xor	r3,r0
	fldi0	fr7
	swap.w	r0,r0
	fadd	fr14,fr4
	or	r3,r0			! the colour
	fcmp/gt	fr2,fr7
	bt	8f
	fcmp/gt	fr7,fr3
	bf	8f
	fdiv	fr3,fr6
	fadd	fr15,fr5
	mov.l	r0,@(24,r2)
	fmul	fr9,fr3
	fadd	fr10,fr3
	ftrc	fr3,fpul
	sts	fpul,r0			! the fog
	cmp/pz	r0
	bt	6f
	mov	#0,r0
6:	extu.b	r0,r3
	cmp/eq	r0,r3
	bt	7f
	mov	#-1,r0
7:	shll16	r0
	shll8	r0
	fmul	fr6,fr0
	fmul	fr6,fr1
	fmul	fr8,fr6
	mov.l	r1,@r2
	mov	#0,r3
	add	#24,r2
	fmov.s	@r14+,fr2
	fmov.s	@r14+,fr7
	fmov.s	fr5,@-r2
	fcmp/gt	fr0,fr2			! x0 > x
	fmov.s	fr4,@-r2
	rotcl	r3
	fmov.s	fr6,@-r2
	fcmp/gt	fr7,fr0			! x > x1
	fmov.s	@r14+,fr2
	rotcl	r3
	fmov.s	@r14+,fr7
	fcmp/gt	fr1,fr2
	fmov.s	fr1,@-r2
	rotcl	r3
	fcmp/gt	fr7,fr1
	fmov.s	fr0,@-r2
	rotcl	r3
	add	#-16,r14
	or	r3,r0
	add	#-4,r2
	bra	2b
	mov.l	r0,@(28,r2)
	.if	\many
8:	bra	14b
	mov	r7,r4
	.else
8:	bra	4b
	mov	#-1,r0
	.endif
	.balign	4
9:	.long	0xFF00FF00
	.endm

	CORNERS	_corners_short, 0, 0
	CORNERS	_corners_float, 1, 0
	CORNERS	_strips_short, 0, 1
	CORNERS	_strips_float, 1, 1

! Corners that stand one behind the other, two for each line or three for each triangle. Those of which nobody can see anything are left out.
! int corners_row(Corner *to, struct Row *r, int groups, struct Fast *f)     how many are left when one is behind the eye, or 0
! struct Row: 0 u v (float), 4 from behind them to the next, 8 the colour (8888), 12 from behind it to x y z (float), 16 from there to the next
! colour, 20 corners in a group, 24 gets the end of what was written
	.globl	_corners_row
	.balign	32
_corners_row:
	mov.l	r8,@-r15
	mov.l	r9,@-r15
	mov.l	r10,@-r15
	mov.l	r11,@-r15
	mov.l	r12,@-r15
	mov.l	r13,@-r15
	mov.l	r14,@-r15
	fmov.s	fr12,@-r15
	fmov.s	fr13,@-r15
	fmov.s	fr14,@-r15
	fmov.s	fr15,@-r15
	mov	r7,r14
	fmov.s	@r14+,fr12
	fmov.s	@r14+,fr13
	fmov.s	@r14+,fr14
	fmov.s	@r14+,fr15
	fmov.s	@r14+,fr9
	fmov.s	@r14+,fr10
	fmov.s	@r14+,fr8
	fmov.s	@r14+,fr11
	mov.l	r5,@-r15
	mov.l	@(20,r5),r1
	mov.l	r1,@-r15
	mov.l	@(0,r5),r8
	mov.l	@(4,r5),r9
	mov.l	@(8,r5),r10
	mov.l	@(12,r5),r11
	mov.l	@(16,r5),r12
	mov.l	9f,r7
1:	mov.l	@r15,r13
	mov	#15,r5
2:	fmov.s	@r8+,fr4
	mov.l	@r10+,r1
	fmov.s	@r8+,fr5
	add	r11,r10
	fmov.s	@r10+,fr0
	add	r9,r8
	fmov.s	@r10+,fr1
	fldi1	fr3
	fmov.s	@r10+,fr2
	mov	r1,r2
	ftrv	xmtrx,fv0
	add	r12,r10
	and	r7,r2
	fmul	fr12,fr4
	xor	r2,r1
	fmul	fr13,fr5
	swap.w	r1,r1
	fldi0	fr7
	or	r2,r1
	fldi1	fr6
	mov	#-32,r0
	fadd	fr14,fr4
	shll16	r0
	fcmp/gt	fr2,fr7
	shll8	r0
	bt	8f
	fcmp/gt	fr7,fr3
	bf	8f
	fdiv	fr3,fr6
	fadd	fr15,fr5
	movca.l	r0,@r4
	fmul	fr9,fr3
	mov.l	r1,@(24,r4)
	fadd	fr10,fr3
	ftrc	fr3,fpul
	sts	fpul,r0
	cmp/pz	r0
	bt	6f
	mov	#0,r0
6:	extu.b	r0,r2
	cmp/eq	r0,r2
	bt	7f
	mov	#-1,r0
7:	shll16	r0
	shll8	r0
	mov.l	r0,@(28,r4)
	fmul	fr6,fr0
	mov	#0,r3
	fmov.s	@r14+,fr2
	fmul	fr6,fr1
	fmov.s	@r14+,fr7
	fmul	fr8,fr6
	add	#24,r4
	fcmp/gt	fr0,fr2
	fmov.s	@r14+,fr2
	rotcl	r3
	fcmp/gt	fr7,fr0
	fmov.s	@r14+,fr7
	rotcl	r3
	fcmp/gt	fr1,fr2
	fmov.s	fr5,@-r4
	rotcl	r3
	fcmp/gt	fr7,fr1
	fmov.s	fr4,@-r4
	rotcl	r3
	fcmp/gt	fr11,fr6
	fmov.s	fr6,@-r4
	and	r3,r5
	bf	3f
	fmov	fr6,fr11
3:	fmov.s	fr1,@-r4
	add	#-16,r14
	dt	r13
	fmov.s	fr0,@-r4
	bf/s	2b
	add	#28,r4
	tst	r5,r5
	bf	5f
	mov	r4,r1
	mov	#-16,r0
	shll16	r0
	add	#-32,r1
	shll8	r0
	mov.l	r0,@r1
4:	dt	r6
	bf	1b
	bra	0f
	nop
5:	mov.l	@r15,r0
	shll2	r0
	shll2	r0
	shll	r0
	bra	4b
	sub	r0,r4
8:	mov.l	@r15,r0
	sub	r13,r0
	shll2	r0
	shll2	r0
	shll	r0
	sub	r0,r4
0:	add	#4,r15
	mov.l	@r15+,r1
	add	#-4,r14
	mov.l	r4,@(24,r1)
	mov	r6,r0
	fmov.s	fr11,@r14
	fmov.s	@r15+,fr15
	fmov.s	@r15+,fr14
	fmov.s	@r15+,fr13
	fmov.s	@r15+,fr12
	mov.l	@r15+,r14
	mov.l	@r15+,r13
	mov.l	@r15+,r12
	mov.l	@r15+,r11
	mov.l	@r15+,r10
	mov.l	@r15+,r9
	rts
	mov.l	@r15+,r8
	.balign	4
9:	.long	0xFF00FF00
