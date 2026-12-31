! The parts of the 68000 recompiler that are the same for every block. See m68kjit.h.
#include "m68kjit.h"
	.text
	.align 5
! int m68_enter(cycles, code, &C68K, memory)   returns the cycles left
	.global _m68_enter
_m68_enter:
	mov.l	r8,@-r15
	mov.l	r9,@-r15
	mov.l	r10,@-r15
	mov.l	r11,@-r15
	mov.l	r12,@-r15
	mov.l	r13,@-r15
	mov.l	r14,@-r15
	sts.l	pr,@-r15
	mov	r4,r13
	mov	r6,r14
	mov	r6,r10
	mov.l	c_mask,r11
	mov	r7,r12
	jmp	@r5
	add	#64,r10

! r0: address to go on at, r1: why
	.global _m68_leave
_m68_leave:
	mov.l	c_pc,r2
	mov.l	r0,@r2
	mov.l	c_why,r2
	mov.l	r1,@r2
	mov	r13,r0
	lds.l	@r15+,pr
	mov.l	@r15+,r14
	mov.l	@r15+,r13
	mov.l	@r15+,r12
	mov.l	@r15+,r11
	mov.l	@r15+,r10
	mov.l	@r15+,r9
	rts
	mov.l	@r15+,r8

! a jump whose target has no code yet; behind the call: what to call, target
	.global _m68_link
_m68_link:
	sts	pr,r1
	add	#3,r1
	mov	#-4,r0
	and	r0,r1
	mov.l	c_record,r2
	mov.l	r1,@r2
	mov.l	@(4,r1),r0
	bra	_m68_leave
	mov	#L68_LINK,r1

! r0: where to go
	.global _m68_jump
_m68_jump:
	mov.l	c_hash,r2
	mov	r0,r1
	mov.w	c_hmask,r3
	shlr	r1
	and	r3,r1
	shll2	r1
	shll	r1
	add	r1,r2
	mov.l	@r2+,r3
	cmp/eq	r3,r0
	bf	1f
	mov.l	@r2,r3
	jmp	@r3
	nop
1:	bra	_m68_leave
	mov	#L68_TIME,r1
c_hmask: .word	(1 << H68) - 1
	.align 2
c_mask:	.long	0xFFE00000
c_pc:	.long	_m68_pc
c_why:	.long	_m68_why
c_record: .long	_m68_record
c_hash:	.long	_m68_hash

! reads: r0 address, r0 value; r1 waits on the stack
	.macro READ name
	.global _m68_\name
	.align 2
_m68_\name:
	mov	r0,r1
	shlr16	r1
	shlr2	r1
	shlr2	r1
	add	#-2,r1
	tst	r1,r1
	bf	3f
	.ifnc	\name,rb
	tst	#1,r0
	bf	3f
	.endif
	mov.l	2f,r1			! the program beyond the first MB
	mov.l	@r1,r1
	.ifc	\name,rb
	xor	#1,r0
	mov.b	@(r0,r1),r0
	.endif
	.ifc	\name,rw
	mov.w	@(r0,r1),r0
	.endif
	.ifc	\name,rl
	add	r0,r1
	mov.w	@r1+,r0
	mov.w	@r1,r1
	shll16	r0
	extu.w	r1,r1
	or	r1,r0
	.endif
	rts
	mov.l	@r15+,r1
3:
	mov.l	r3,@-r15
	mov.l	r4,@-r15
	mov.l	r5,@-r15
	mov.l	r2,@-r15
	mov.l	r6,@-r15
	mov.l	r7,@-r15
	mov.l	1f,r1
	sts.l	pr,@-r15
	jsr	@r1
	mov	r0,r4
	lds.l	@r15+,pr
	mov.l	@r15+,r7
	mov.l	@r15+,r6
	mov.l	@r15+,r2
	mov.l	@r15+,r5
	mov.l	@r15+,r4
	mov.l	@r15+,r3
	rts
	mov.l	@r15+,r1
	.align 2
1:	.long	_m68_c_\name
2:	.long	_m68_prog
	.endm
	READ rb
	READ rw
	READ rl

! for movem: r0 address, r1 size (1, 2), value in r0. r2 is free.
	.global _m68_fl
	.align 2
_m68_fl:
	tst	r11,r0
	bf/s	2f
	mov	r0,r2
	mov	r1,r0
	cmp/eq	#2,r0
	mov	r2,r0
	bt/s	3f
	tst	#1,r0
	bf	2f
	rts
	mov.w	@(r0,r12),r0
3:	bf	2f			! T is from the tst
	mov.w	@(r0,r12),r2
	add	#2,r0
	mov.w	@(r0,r12),r0
	shll16	r2
	extu.w	r0,r0
	rts
	or	r2,r0
2:	mov	r1,r0
	cmp/eq	#2,r0
	mov	r2,r0
	bt/s	_m68_rl
	mov.l	r1,@-r15
	bra	_m68_rw
	nop

! writes: r0 address, r1 value. r0 and r2 are free.
	.macro WRITE name
	mov.l	r1,@-r15
	mov.l	r3,@-r15
	mov.l	r4,@-r15
	mov.l	r5,@-r15
	mov	r1,r5
	mov.l	r6,@-r15
	mov.l	r7,@-r15
	mov.l	1f,r1
	sts.l	pr,@-r15
	jsr	@r1
	mov	r0,r4
	sub	r0,r13
	lds.l	@r15+,pr
	mov.l	@r15+,r7
	mov.l	@r15+,r6
	mov.l	@r15+,r5
	mov.l	@r15+,r4
	mov.l	@r15+,r3
	rts
	mov.l	@r15+,r1
	.align 2
1:	.long	_m68_c_\name
	.endm
	.global _m68_wb
	.global _m68_ww
	.global _m68_wl
	.align 2
_m68_wb:
	tst	r11,r0
	bf	2f
	mov.l	r3,@-r15
	mov	r0,r2
	mov.l	c_page,r3
	shlr8	r2
	add	r2,r3
	mov.b	@r3,r2
	mov.l	@r15+,r3
	tst	r2,r2
	bf	2f
	xor	#1,r0
	rts
	mov.b	r1,@(r0,r12)
2:	WRITE wb
	.align 2
_m68_ww:
	tst	r11,r0
	bf	2f
	tst	#1,r0
	bf	2f
	mov.l	r3,@-r15
	mov	r0,r2
	mov.l	c_page,r3
	shlr8	r2
	add	r2,r3
	mov.b	@r3,r2
	mov.l	@r15+,r3
	tst	r2,r2
	bf	2f
	rts
	mov.w	r1,@(r0,r12)
2:	WRITE ww
	.align 2
c_page:	.long	_m68_page
_m68_wl:
	tst	r11,r0
	bf	2f
	tst	#1,r0
	bf	2f
	mov.l	r3,@-r15
	mov	r0,r2
	mov.l	c_page2,r3
	add	#2,r2			! may reach into the next 256
	shlr8	r2
	add	r3,r2
	mov.b	@r2,r2
	tst	r2,r2
	mov	r0,r2
	bf/s	3f
	shlr8	r2
	add	r3,r2
	mov.b	@r2,r2
	tst	r2,r2
	bf	3f
	mov.l	@r15+,r3
	mov	r1,r2
	shlr16	r2
	mov.w	r2,@(r0,r12)
	add	#2,r0
	rts
	mov.w	r1,@(r0,r12)
3:	mov.l	@r15+,r3
2:	WRITE wl
	.align 2
c_page2: .long	_m68_page
