! int sh4_persp(const s16 *v, const u32 *cp2c, s32 *out, int n)
!
! The perspective transformation of RTPS and RTPT for n vectors, exactly as the C code computes it, with the flags as its result. It returns -1
! if a sum does not fit into 32 bits, and the C code does it all. out: SXY and SZ of every vector, then MAC1, MAC2, MAC3, the
! quotient, IR1 and IR2 of the last one.
!
! Copyright (C) 2026 Pascal Papara, GPL v2 or later.

	.text
	.align	5
	.globl	_sh4_persp
	.type	_sh4_persp,%function
_sh4_persp:
	mov.l	r8,@-r15
	mov	#96,r0
	mov.l	r9,@-r15
	mov	#-12,r3
	mov.l	r10,@-r15
	mov.l	r11,@-r15
	mov.l	r12,@-r15
	mov.l	r13,@-r15
	mov	#0,r13			! what does not fit
	mov.l	r14,@-r15
	mov	#0,r14			! the flags
	add	#-32,r15		! OFX, OFY, H, n, MAC1, MAC2, MAC3, cp2c
	mov.l	@(r0,r5),r1		! OFX
	add	#4,r0
	mov.l	r7,@(12,r15)
	mov	r5,r7
	mov.l	r5,@(28,r15)
	mov.l	@(r0,r5),r2		! OFY
	add	#4,r0
	mov.l	r1,@(0,r15)
	mov.l	@(r0,r5),r1		! H
	mov.l	r2,@(4,r15)
	extu.w	r1,r1
	mov.l	.Lclz,r11
	mov.l	r1,@(8,r15)
	mov.l	.Ltab,r12
	.align	3
.Lvector:
	mov	r7,r5
	clrmac
	mac.w	@r5+,@r4+
	mac.w	@r5+,@r4+
	mac.w	@r5+,@r4+
	add	#-6,r4
	sts	macl,r8
	sts	mach,r1
	clrmac
	mac.w	@r5+,@r4+
	mov	r8,r0
	mac.w	@r5+,@r4+
	shll	r0
	mac.w	@r5+,@r4+
	subc	r0,r0			! the sign: MACH must be nothing else
	add	#-6,r4
	xor	r1,r0
	sts	macl,r9
	sts	mach,r2
	clrmac
	mac.w	@r5+,@r4+
	or	r0,r13
	mov.l	@(20,r7),r3
	mac.w	@r5+,@r4+
	mov	#-12,r1
	shad	r1,r8
	mov	r9,r0
	mac.w	@r5+,@r4+
	shll	r0
	add	r3,r8			! MAC1 = TRX + sum / 4096
	subc	r0,r0
	mov.l	@(24,r7),r3
	xor	r2,r0
	sts	macl,r10
	mov	#-12,r5
	or	r0,r13
	sts	mach,r1
	shad	r5,r9
	mov	r10,r0
	add	r3,r9
	shll	r0
	mov.l	@(28,r7),r3
	subc	r0,r0
	shad	r5,r10
	xor	r1,r0
	add	r3,r10
	or	r0,r13
	tst	r13,r13
	bf	.Lslow
	exts.w	r8,r0
	mov.l	r8,@(16,r15)
	exts.w	r9,r1
	mov.l	r9,@(20,r15)
	cmp/eq	r0,r8
	bf	.Lir1
.Lir1_ok:
	cmp/eq	r1,r9
	mov.l	r10,@(24,r15)
	bf	.Lir2
.Lir2_ok:
	mov	r10,r0
	mov	#-15,r1
	shld	r1,r0
	tst	r0,r0
	mov.l	@(8,r15),r3
	add	#2,r4
	bf	.Lsz
.Lsz_ok:
	mov	r10,r0
	add	r0,r0
	cmp/hi	r3,r0			! H < 2 * SZ
	bf	.Lnear

	mov	r10,r0
	shlr8	r0
	tst	r0,r0
	bt	.Lsmall
	mov.b	@(r0,r11),r2
.Lshift:
	mov	r10,r1
	shld	r2,r1			! the denominator from 0x8000 to 0xFFFF
	mov	r1,r0
	shld	r2,r3
	add	#64,r0
	mov	#-7,r2
	shld	r2,r0
	mov.b	@(r0,r12),r0
	mov.w	.L101,r2
	extu.b	r0,r0
	add	r2,r0
	mul.l	r0,r1
	mov.l	.L1ffff,r2
	sts	macl,r1
	neg	r1,r1
	add	#64,r1
	add	#64,r1
	shlr8	r1
	and	r2,r1
	mul.l	r1,r0
	sts	macl,r0
	add	#64,r0
	add	#64,r0
	shlr8	r0			! the reciprocal
	dmulu.l	r0,r3
	mov.l	.L8000,r3
	clrt
	sts	macl,r1
	addc	r3,r1
	sts	mach,r0
	movt	r3
	add	r3,r0
	xtrct	r0,r1
	cmp/gt	r2,r1
	bf	.Lq
	mov	r2,r1
.Lq:
	dmuls.l	r8,r1
	mov.l	@(0,r15),r3
	mov	#-26,r13
	sts	macl,r0
	mov	r0,r5
	sts	mach,r2
	shll	r5
	subc	r5,r5
	cmp/eq	r2,r5
	bf	.Lsx
	addv	r3,r0
	bt	.Lsx
	mov	r0,r5
	mov	#1,r2
	shad	r13,r5
	add	r2,r5
	cmp/hi	r2,r5			! not from -1024 to 1023
	bt	.Lsx
.Lsx_ok:
	dmuls.l	r9,r1
	mov.l	@(4,r15),r3
	sts	macl,r2
	mov	r2,r5
	sts	mach,r7
	shll	r5
	subc	r5,r5
	cmp/eq	r7,r5
	mov.l	@(28,r15),r7
	bf	.Lsy
	addv	r3,r2
	bt	.Lsy
	mov	r2,r5
	mov	#1,r3
	shad	r13,r5
	add	r3,r5
	cmp/hi	r3,r5
	bt	.Lsy
.Lsy_ok:
	shlr16	r2
	mov	#0,r13
	xtrct	r2,r0
	mov.l	@(12,r15),r3
	mov.l	r10,@(4,r6)
	dt	r3
	mov.l	r0,@r6
	mov.l	r3,@(12,r15)
	bf/s	.Lvector
	add	#8,r6

	mov.l	@(16,r15),r0
	mov.l	@(20,r15),r2
	mov.l	@(24,r15),r3
	mov.l	r0,@(0,r6)
	mov.l	r2,@(4,r6)
	mov.l	r3,@(8,r6)
	mov.l	r1,@(12,r6)
	mov	r14,r0
	mov.l	r8,@(16,r6)
	mov.l	r9,@(20,r6)
.Lend:
	add	#32,r15
	mov.l	@r15+,r14
	mov.l	@r15+,r13
	mov.l	@r15+,r12
	mov.l	@r15+,r11
	mov.l	@r15+,r10
	mov.l	@r15+,r9
	rts
	mov.l	@r15+,r8
.Lslow:
	bra	.Lend
	mov	#-1,r0

! from here on what has to be limited, with its flag
.macro	flag	bit
	mov	#1,r0
	mov	#\bit,r13
	shld	r13,r0
	or	r0,r14
.endm
.Lir1:	flag	24
	mov.w	.L7fff,r2
	mov	r8,r0
	shll	r0
	subc	r0,r0
	mov	#0,r13
	xor	r0,r2
	bra	.Lir1_ok
	mov	r2,r8
.Lir2:	flag	23
	mov.w	.L7fff,r2
	mov	r9,r0
	shll	r0
	subc	r0,r0
	mov	#0,r13
	xor	r0,r2
	bra	.Lir2_ok
	mov	r2,r9
.Lsz:	cmp/pz	r10
	bt	.Lfar
	exts.w	r10,r0
	cmp/eq	r0,r10
	bt	1f
	flag	22
1:	flag	18
	mov	#0,r10
	bra	.Lsz_ok
	mov	#0,r13
.Lfar:	flag	22
	mov.l	.Lffff,r2
	mov	#0,r13
	cmp/hi	r2,r10
	bf	.Lsz_ok
	mov	r2,r10
	flag	18
	bra	.Lsz_ok
	mov	#0,r13
.Lnear:	flag	17
	mov.l	.L1ffff,r1
	bra	.Lq
	mov	#0,r13

! the whole sum in 64 bits: ir * r1 + r3, limited to -1024 to 1023, in the upper half of \to
.macro	limit	ir, to, bit, tmp
	dmuls.l	\ir,r1
	mov	r3,r5
	shll	r5
	subc	r5,r5
	sts	macl,\to
	clrt
	sts	mach,r13
	addc	r3,\to
	addc	r5,r13
	mov	\to,r5
	shll	r5
	subc	r5,r5
	cmp/eq	r5,r13
	bt	2f
	mov	#1,r5			! does not fit into MAC0
	shll16	r5
	cmp/pz	r13
	bt	1f
	shlr	r5
1:	or	r5,r14
2:	shlr16	\to
	shll16	r13
	or	r13,\to
	mov.w	.L400,r5
	cmp/ge	r5,\to
	bt	3f
	neg	r5,r5
	cmp/ge	r5,\to
	bt	4f
	bra	5f
	mov	r5,\to
3:	mov	r5,\to
	add	#-1,\to
5:	mov	#1,r5
	mov	#\bit,r13
	shld	r13,r5
	or	r5,r14
4:	shll16	\to
	mov	#-26,r13
.endm
.Lsx:	limit	r8, r0, 14
	bra	.Lsx_ok
	nop
.Lsy:	mov.l	@(4,r15),r3
	limit	r9, r2, 13
	bra	.Lsy_ok
	nop
.Lsmall:
	mov	r10,r0
	mov.b	@(r0,r11),r2
	bra	.Lshift
	add	#8,r2
.L101:	.word	0x101
.L7fff:	.word	0x7fff
.L400:	.word	0x400
	.align	2
.Lclz:	.long	_gte_clz_tab
.Ltab:	.long	_gte_divider_tab - 256
.L1ffff: .long	0x1ffff
.L8000:	.long	0x8000
.Lffff:	.long	0xffff
	.size	_sh4_persp,.-_sh4_persp
