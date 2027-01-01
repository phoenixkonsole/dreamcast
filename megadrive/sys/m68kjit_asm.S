#ifdef M68K_JIT
! The parts of the 68000 recompiler that are the same for every block. See m68kjit.h.
#include "m68kjit.h"
	.text
	.align 5
! int m68_enter(cycles, code, cpu, table for jumps)   returns the cycles left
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
	mov	r7,r12
	add	#64,r10
	mov	r10,r11
	jmp	@r5
	add	#L68_MAP,r11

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
	mov	r12,r2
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
c_pc:	.long	_m68_pc
c_why:	.long	_m68_why
c_record: .long	_m68_record

! reads: r0 address, r0 value; r1 waits on the stack
	.macro READ name
	.global _m68_\name
	.align 2
_m68_\name:
	mov.l	r3,@-r15
	mov.l	r4,@-r15
	mov.l	r5,@-r15
	mov.l	r2,@-r15
	mov.l	r6,@-r15
	mov.l	r7,@-r15
	mov.l	1f,r1
	sts.l	pr,@-r15
	mov.l	r13,@(L68_IO,r10)
	mov	r14,r5
	jsr	@r1
	mov	r0,r4
	mov.l	@(L68_IO,r10),r13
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
	.endm
	READ rb
	READ rw
	READ rl

! r2: the page of the address in r0
	.macro PAGE off
	mov	r0,r2
	shlr16	r2
	extu.b	r2,r2
	shll2	r2
	shll	r2
	add	r11,r2
	mov.l	@(\off,r2),r2
	tst	r2,r2
	.endm

! for movem: r0 address, r1 size (1, 2), value in r0. r2 is free.
	.global _m68_fl
	.align 2
_m68_fl:
	tst	#1,r0
	bf	2f
	PAGE 0
	bt	2f
	extu.w	r0,r0
	add	r0,r2
	mov	r1,r0
	cmp/eq	#2,r0
	bt	3f
	rts
	mov.w	@r2,r0
3:	mov.w	@r2+,r0
	mov.w	@r2,r2
	shll16	r0
	extu.w	r2,r2
	rts
	or	r2,r0
2:	mov	r0,r2
	mov	r1,r0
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
	mov.l	r13,@(L68_IO,r10)
	mov	r14,r6
	jsr	@r1
	mov	r0,r4
	mov.l	@(L68_IO,r10),r13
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
! in a page with translated programs: nothing to do when it is the same, else is this word one of them? r0: address, r2: page
	.macro CHECKED load, flip
	mov.l	r3,@-r15
	mov	r0,r3
	extu.w	r0,r0
	.if \flip
	xor	#1,r0
	.endif
	add	r0,r2
	mov	r3,r0			! mostly there is no program in these 16 bytes
	mov.l	9f,r3
	neg	r3,r3
	add	r2,r3
	shlr2	r3
	shlr2	r3
	mov.l	r0,@-r15
	mov.l	10f,r0
	mov.b	@(r0,r3),r0
	mov.l	@r15+,r3
	tst	r0,r0
	bt	6f
	\load	@r2,r0
	xor	r1,r0
	.if \flip
	extu.b	r0,r0
	.else
	extu.w	r0,r0
	.endif
	tst	r0,r0
	bt	8f
	mov.l	9f,r0
	mov.l	r2,@-r15
	sub	r0,r2			! place in md_memory
	mov	r2,r0
	shlr	r0
	and	#7,r0
	neg	r0,r0
	mov.l	r0,@-r15
	mov	#-4,r0
	shld	r0,r2
	mov.l	10f,r0
	mov.b	@(r0,r2),r2
	mov.l	@r15+,r0
	extu.b	r2,r2
	shld	r0,r2
	mov	r2,r0
	tst	#1,r0
	mov.l	@r15+,r2
	.endm
	.global _m68_wb
	.global _m68_ww
	.global _m68_wl
	.align 2
5:	mov	r0,r2			! 0: not into the picture of the 32X at 840000
	shlr16	r2
	shlr2	r2
	tst	r2,r2
	bt	4f
	extu.b	r2,r2
	shll2	r2
	extu.b	r2,r2
	add	#-0x42,r2
	add	#-0x42,r2
	tst	r2,r2
	bf	4f
	rts
	nop
_m68_wb:
	extu.b	r1,r2
	tst	r2,r2
	bt	5b
4:	PAGE 4
	bt	2f
	shlr	r2
	bt/s	3f
	shll	r2
	extu.w	r0,r0
	xor	#1,r0
	rts
	mov.b	r1,@(r0,r2)
3:	CHECKED mov.b, 1
	bf	7f
6:	mov.b	r1,@r2
8:	rts
	mov.l	@r15+,r3
7:	mov	r3,r0
	mov.l	@r15+,r3
2:	WRITE wb
	.align 2
9:	.long	_md_memory
10:	.long	_m68k_code
	.align 2
_m68_ww:
	tst	#1,r0
	bf	2f
	PAGE 4
	bt	2f
	shlr	r2
	bt/s	3f
	shll	r2
	extu.w	r0,r0
	rts
	mov.w	r1,@(r0,r2)
3:	CHECKED mov.w, 0
	bf	7f
6:	mov.w	r1,@r2
8:	rts
	mov.l	@r15+,r3
7:	mov	r3,r0
	mov.l	@r15+,r3
2:	mov.l	11f,r2
	mov.l	@r2,r2
	cmp/eq	r0,r2
	bf	4f
	mov.l	12f,r2
	mov.l	r3,@-r15
	mov.l	@(4,r2),r3
	tst	r3,r3
	bt	5f
	add	#-1,r3
	mov.l	r3,@(4,r2)
	mov.l	@r2,r3
	mov.w	r1,@r3
	add	#2,r3
	mov.l	r3,@r2
	rts
	mov.l	@r15+,r3
5:	mov.l	@r15+,r3
4:	WRITE ww
	.align 2
11:	.long	_m68k_port
12:	.long	_m68k_stream
	.align 2
9:	.long	_md_memory
10:	.long	_m68k_code
	.align 2
_m68_wl:
	tst	#1,r0
	bf	2f
	PAGE 4
	bt	2f
	shlr	r2
	bt/s	3f
	shll	r2
	extu.w	r0,r0
	add	#2,r0
	add	r0,r2
	mov.w	r1,@r2
	mov	r1,r0
	shlr16	r0
	rts
	mov.w	r0,@-r2
3:	mov.l	r3,@-r15		! both in 16 bytes without a program?
	mov.l	r0,@-r15
	mov	r0,r3
	and	#15,r0
	cmp/eq	#14,r0
	bt	5f
	extu.w	r3,r0
	add	r0,r2
	mov.l	9f,r0
	mov	r2,r3
	sub	r0,r3
	shlr2	r3
	shlr2	r3
	mov.l	10f,r0
	mov.b	@(r0,r3),r0
	tst	r0,r0
	bf	5f
	mov	r1,r3
	shlr16	r3
	mov.w	r3,@r2
	add	#2,r2
	mov.w	r1,@r2
	mov.l	@r15+,r0
	rts
	mov.l	@r15+,r3
	.align 2
9:	.long	_md_memory
10:	.long	_m68k_code
5:	mov.l	@r15+,r0
	mov.l	@r15+,r3
	sts.l	pr,@-r15		! two words
	mov.l	r0,@-r15
	mov.l	r1,@-r15
	bsr	_m68_ww
	shlr16	r1
	mov.l	@r15+,r1
	mov.l	@r15+,r0
	bsr	_m68_ww
	add	#2,r0
	lds.l	@r15+,pr
	rts
	nop
2:	WRITE wl
#endif
