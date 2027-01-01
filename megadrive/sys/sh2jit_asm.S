#ifdef SH2_JIT
! The parts of the SH-2 recompiler that are the same for every block, see sh2jit.h. (c) 2026 Pascal Papara, GPL v2 or later
#include "sh2jit.h"
	.text
	.align 5
! int sh2_enter(context, code, map)   returns why it came back
	.global _sh2_enter
_sh2_enter:
	mov.l	r8,@-r15
	mov.l	r9,@-r15
	mov.l	r10,@-r15
	mov.l	r11,@-r15
	mov.l	r12,@-r15
	mov.l	r13,@-r15
	mov.l	r14,@-r15
	sts.l	pr,@-r15
	mov	r6,r12
	mov	r4,r14
	add	#32,r14
	mov	r5,r1
	mov	r14,r0
	add	#JS_MACH,r0
	mov.l	@r0+,r2
	lds	r2,mach
	mov.l	@r0+,r2
	lds	r2,macl
	mov.l	@(JS_LEFT,r14),r13
#ifdef __linux__
	mov.l	@(JS_SR,r14),r0
	tst	#2,r0
	bt/s	1f
	.word	0x0048			! clrs, sets: what MAC does when it is too much
	.word	0x0058
1:	mov	r0,r2			! Q and M are out of reach here, but it is only their difference that counts
	shlr	r2
	xor	r0,r2
	shll16	r2
	shll2	r2
	shll2	r2
	shll2	r2
	shll	r2			! bit 9 ^ bit 8, now the sign
	mov	#0,r3
	div0s	r3,r2
	mov.l	@(JS_T,r14),r0
	shlr	r0
#else
	stc	sr,r0
	mov.l	c_keep,r2
	and	r2,r0
	mov.l	@(JS_SR,r14),r2
	mov.w	c_mq,r3
	and	r3,r2
	or	r2,r0
	mov.l	@(JS_T,r14),r2
	or	r2,r0
	ldc	r0,sr
#endif
	mov.l	@(0,r4),r2
	mov.l	@(4,r4),r3
	mov.l	@(12,r4),r5
	mov.l	@(16,r4),r6
	mov.l	@(20,r4),r7
	mov.l	@(24,r4),r8
	mov.l	@(28,r4),r9
	jmp	@r1
	mov.l	@(8,r4),r4

! r0: address to go on at, r1: why
	.global _sh2_leave
_sh2_leave:
	mov	r14,r10
	mov.l	r9,@-r10
	mov.l	r8,@-r10
	mov.l	r7,@-r10
	mov.l	r6,@-r10
	mov.l	r5,@-r10
	mov.l	r4,@-r10
	mov.l	r3,@-r10
	mov.l	r2,@-r10
	movt	r2
	mov.l	r2,@(JS_T,r14)
#ifdef __linux__
	.word	0x0048
	mov	#0,r2
	mov	#2,r3
	clrt
	div1	r3,r2			! -2: Q is M, 2: it is not
	mov.l	@(JS_SR,r14),r4
	mov.w	c_mq,r3
	not	r3,r3
	and	r3,r4
	cmp/pl	r2
	movt	r2
	shll8	r2
	or	r2,r4
	mov.l	r4,@(JS_SR,r14)
#else
	stc	sr,r2
	mov.w	c_mq,r3
	and	r3,r2
	mov.l	@(JS_SR,r14),r4
	not	r3,r3
	and	r3,r4
	or	r4,r2
	mov.l	r2,@(JS_SR,r14)
	clrs
#endif
	mov	r14,r3
	add	#JS_PC + 4,r3
	mov.l	r0,@-r3
	sts.l	macl,@-r3
	sts.l	mach,@-r3
	mov.l	r13,@(JS_LEFT,r14)
	mov	r1,r0
	lds.l	@r15+,pr
	mov.l	@r15+,r14
	mov.l	@r15+,r13
	mov.l	@r15+,r12
	mov.l	@r15+,r11
	mov.l	@r15+,r10
	mov.l	@r15+,r9
	rts
	mov.l	@r15+,r8
#ifdef __linux__
c_mq:	.word	0x300
#else
	.align 2
c_keep:	.long	~0x303
c_mq:	.word	0x302
#endif
	.align 2

! r0: the record behind the jump: what to call, the address
	.global _sh2_link
_sh2_link:
	bra	_sh2_leave
	mov	#JS_LINK,r1
	.global _sh2_time
_sh2_time:
	mov.l	@(4,r0),r0
	bra	_sh2_leave
	mov	#JS_TIME,r1

! r0: where to go, r13: with the cycles taken
	.global _sh2_jump
_sh2_jump:
	movt	r11
	cmp/pl	r13
	bf/s	1f
	mov	r0,r1
	mov.l	@(JS_HASH,r14),r10
	shll2	r1
	extu.w	r1,r1
	add	r1,r10
	mov.l	@r10+,r1
	cmp/eq	r1,r0
	bf	1f
	mov.l	@r10,r1
	jmp	@r1
	shlr	r11
1:	shlr	r11
	bra	_sh2_leave
	mov	#JS_TIME,r1

! what C may change and the block needs: r2..r7, MACH, MACL, T, M, Q
	.macro KEEP
	sts.l	pr,@-r15
	mov.l	r2,@-r15
	mov.l	r3,@-r15
	mov.l	r4,@-r15
	mov.l	r5,@-r15
	mov.l	r6,@-r15
	mov.l	r7,@-r15
	sts.l	macl,@-r15
	sts.l	mach,@-r15
#ifdef __linux__
	movt	r2
	mov.l	r2,@-r15
#else
	stc.l	sr,@-r15
#endif
	mov.l	r13,@(JS_LEFT,r14)
	mov	r14,r4
	add	#-32,r4
	mov	r0,r5
	.endm
	.macro BACK
	mov.l	@(JS_LEFT,r14),r13
#ifdef __linux__
	mov.l	@r15+,r2
	shlr	r2
#else
	ldc.l	@r15+,sr
#endif
	lds.l	@r15+,mach
	lds.l	@r15+,macl
	mov.l	@r15+,r7
	mov.l	@r15+,r6
	mov.l	@r15+,r5
	mov.l	@r15+,r4
	mov.l	@r15+,r3
	mov.l	@r15+,r2
	lds.l	@r15+,pr
	rts
	nop
	.endm
! the registers for talking are only memory, and some programs look at them thousands of times for a picture.
! the registers for talking are only memory, and some programs look at them thousands of times for a picture
	.macro READ name, to, op, size
	.global _\name
	.align 2
_\name:
	mov.l	r2,@-r15
	mov.l	r3,@-r15
	movt	r2
	mov.l	2f,r1
	and	r0,r1
	mov.w	4f,r3
	cmp/eq	r3,r1
	bf	5f
	mov	#(16-\size),r1
	and	r0,r1
	.if \size == 1
	mov	#1,r3
	xor	r3,r1
	.endif
	mov.l	3f,r3
	add	r3,r1
	\op	@r1,r0
	add	#-4,r13
	.if \size == 4
	swap.w	r0,r0
	.endif
	shlr	r2
	mov.l	@r15+,r3
	rts
	mov.l	@r15+,r2
4:	.word	0x4020
	.align 2
2:	.long	0xDFFFFFF0
3:	.long	_mars_comm
5:	shlr	r2
	mov.l	@r15+,r3
	mov.l	@r15+,r2
	KEEP
	mov.l	1f,r1
	jsr	@r1
	nop
	BACK
	.align 2
1:	.long	_\to
	.endm
	READ	sh2_rb, sh2_jr8, mov.b, 1
	READ	sh2_rw, sh2_jr16, mov.w, 2
	READ	sh2_rl, sh2_jr32, mov.l, 4

! a write to a page that holds programs, too: look whether there is one just there. r0: address, r1: value
! r1: what goes into SR. Gives r0 above 0 if the block has to end after it: an interrupt may come now
	.align 2
	.global _sh2_setsr
_sh2_setsr:
	mov.l	r2,@-r15
	mov	r1,r2
	shlr	r2
	shll	r2
	mov.l	r2,@(JS_SR,r14)
#ifdef __linux__
	mov	r1,r0
	tst	#2,r0
	bt/s	2f
	.word	0x0048
	.word	0x0058
2:	mov	r1,r2
	shlr	r2
#else
	stc	sr,r2
	mov.l	1f,r0
	and	r0,r2
	not	r0,r0
	and	r1,r0
	or	r0,r2
	ldc	r2,sr
#endif
	mov	#0,r2
	mov	r1,r0
	shlr2	r0
	shlr2	r0
	and	#15,r0
	sub	r0,r2
	mov	#JS_LEVEL,r0
	mov.l	@(r0,r14),r0
	add	r2,r0
	rts
	mov.l	@r15+,r2
	.align 2
1:	.long	~0x303

	.macro OVER v
	mov	\v,r5
	shlr8	r5
	extu.b	r5,r5
	tst	r5,r5
	bt	21f
	add	#1,r2
	mov.b	r5,@r2
	add	#-1,r2
21:	extu.b	\v,r5
	tst	r5,r5
	bt	22f
	mov.b	\v,@r2
22:
	.endm

	.macro WRITE name, to, op, flip
	.global _\name
	.align 2
_\name:
	mov.l	r2,@-r15
	mov.l	r3,@-r15
	mov.l	r4,@-r15
	mov.l	r5,@-r15
	movt	r4
	mov	r0,r2
	shlr16	r2
	shll2	r2
	shll	r2
	add	r12,r2
	mov.l	@r2,r2
	tst	r2,r2
	bt	9f
	add	r0,r2
	mov.l	1f,r5
	mov.l	@r5,r5
	mov	r2,r3
	sub	r5,r3
	mov.l	2f,r5
	cmp/hs	r5,r3
	bt	5f
	shlr2	r3
	shlr2	r3
	mov.l	3f,r5
	add	r5,r3
	mov.b	@r3,r3
	tst	r3,r3
	bt	7f
	mov.l	r0,@-r15
	shlr	r0
	and	#7,r0
	neg	r0,r0
	extu.b	r3,r3
	shld	r0,r3
	mov	r3,r0
	.if \flip == 2
	tst	#3,r0
	.else
	tst	#1,r0
	.endif
	bf/s	9f
	mov.l	@r15+,r0
7:
	.if \flip == 1
	mov	#1,r3
	xor	r3,r2
	.endif
	.if \flip == 2
	swap.w	r1,r3
	mov.l	r3,@r2
	.else
	\op	r1,@r2
	.endif
	shlr	r4
	mov.l	@r15+,r5
	mov.l	@r15+,r4
	mov.l	@r15+,r3
	rts
	mov.l	@r15+,r2
! the overwrite image of the frame buffer: bytes of 0 are left out
5:	mov	r0,r3
	shll2	r3
	shll	r3
	shlr16	r3
	shlr2	r3
	shlr2	r3
	mov.w	6f,r5
	cmp/eq	r5,r3
	bf	9f
	.if \flip == 1
	extu.b	r1,r5
	tst	r5,r5
	bt	8f
	mov	#1,r3
	xor	r3,r2
	mov.b	r1,@r2
	.else
	.if \flip == 2
	swap.w	r1,r3
	OVER	r3
	add	#2,r2
	.endif
	OVER	r1
	.endif
8:	shlr	r4
	mov.l	@r15+,r5
	mov.l	@r15+,r4
	mov.l	@r15+,r3
	rts
	mov.l	@r15+,r2
6:	.word	0x201
	.align 2
9:	mov.l	32f,r2
	and	r0,r2
	mov.w	34f,r3
	cmp/eq	r3,r2
	bf	35f
	.if \flip == 1
	mov	#15,r2
	.elseif \flip == 2
	mov	#12,r2
	.else
	mov	#14,r2
	.endif
	and	r0,r2
	add	#-2,r13
	mov.l	33f,r3
	bra	7b
	add	r3,r2
34:	.word	0x4020
	.align 2
32:	.long	0xDFFFFFF0
33:	.long	_mars_comm
35:	shlr	r4
	mov.l	@r15+,r5
	mov.l	@r15+,r4
	mov.l	@r15+,r3
	mov.l	@r15+,r2
	KEEP
	mov	r1,r6
	mov.l	4f,r1
	jsr	@r1
	nop
	BACK
	.align 2
1:	.long	_sh2_memory
2:	.long	0x60000
3:	.long	_sh2_code
4:	.long	_\to
	.endm
	WRITE	sh2_wb, sh2_jw8, mov.b, 1
	WRITE	sh2_ww, sh2_jw16, mov.w, 0
	WRITE	sh2_wl, sh2_jw32, mov.l, 2

! a byte of 0: written, but not into the memory of the picture. r0: address, r10 or r11: what to add
	.macro ZERO name, page
	.global _\name
	.align 2
_\name:
	mov.l	r2,@-r15
	movt	r2
	mov	r0,r1
	shll2	r1
	shll	r1
	shlr16	r1
	shlr8	r1
	add	#-32,r1
	tst	r1,r1
	bt	1f
	xor	#1,r0
	mov	#0,r1
	mov.b	r1,@(r0,\page)
1:	shlr	r2
	rts
	mov.l	@r15+,r2
	.endm
	ZERO	sh2_zero10, r10
	ZERO	sh2_zero11, r11
#endif
