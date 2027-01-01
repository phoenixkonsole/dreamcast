! The parts of the 68000 recompiler that are the same for every block. See m68kjit.h.
#include "m68kjit.h"
#ifdef DREAMCAST
#define S(x) _##x
#else
#define S(x) x
#endif
#define IO 52                    /* &C68K.CycleIO - &C68K.flag_C */
	.text
	.align 5
! int m68_enter(cycles, code, &C68K, memory)   returns the cycles left
	.global S(m68_enter)
S(m68_enter):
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
	.global S(m68_leave)
S(m68_leave):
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
	.global S(m68_link)
S(m68_link):
	sts	pr,r1
	add	#3,r1
	mov	#-4,r0
	and	r0,r1
	mov.l	c_record,r2
	mov.l	r1,@r2
	mov.l	@(4,r1),r0
	bra	S(m68_leave)
	mov	#L68_LINK,r1

! r0: where to go
	.global S(m68_jump)
S(m68_jump):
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
1:	bra	S(m68_leave)
	mov	#L68_TIME,r1
c_hmask: .word	(1 << H68) - 1
	.align 2
c_mask:	.long	0xFFE00000
c_pc:	.long	S(m68_pc)
c_why:	.long	S(m68_why)
c_record: .long	S(m68_record)
c_hash:	.long	S(m68_hash)

! reads: r0 address, r0 value; r1 waits on the stack. The module is looked at first.
	.macro READ name, size
	.global S(m68_\name)
	.align 2
S(m68_\name):
	mov.l	r2,@-r15
	mov	#-128,r1
	extu.b	r1,r1
	shll16	r1
	mov	r0,r2
	sub	r1,r2
	mov.l	2f,r1
	mov.l	@r1,r1
	cmp/hs	r1,r2
	bt	9f
	.if \size
	tst	#1,r0
	bf	9f
	mov.l	3f,r1
	mov.l	@r1,r1
	add	r2,r1
	.if \size == 2
	mov.w	@r1+,r0
	mov.w	@r1,r1
	mov.l	@r15+,r2
	shll16	r0
	extu.w	r1,r1
	or	r1,r0
	.else
	mov.w	@r1,r0
	mov.l	@r15+,r2
	.endif
	.else
	mov	r2,r0
	mov.l	3f,r1
	mov.l	@r1,r1
	xor	#1,r0
	mov.b	@(r0,r1),r0
	mov.l	@r15+,r2
	.endif
	rts
	mov.l	@r15+,r1
9:	mov.l	r3,@-r15
	mov.l	r4,@-r15
	mov.l	r5,@-r15
	mov.l	r6,@-r15
	mov.l	r7,@-r15
	mov.l	1f,r1
	sts.l	pr,@-r15
	mov.l	r13,@(IO,r10)
	jsr	@r1
	mov	r0,r4
	mov.l	@(IO,r10),r13
	lds.l	@r15+,pr
	mov.l	@r15+,r7
	mov.l	@r15+,r6
	mov.l	@r15+,r5
	mov.l	@r15+,r4
	mov.l	@r15+,r3
	mov.l	@r15+,r2
	rts
	mov.l	@r15+,r1
	.align 2
1:	.long	S(m68_c_\name)
2:	.long	S(jag_rom_size)
3:	.long	S(jag_rom)
	.endm
	READ rb, 0
	READ rw, 1
	READ rl, 2

! for movem: r0 address, r1 size (1, 2), value in r0. r2 is free.
	.global S(m68_fl)
	.align 2
S(m68_fl):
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
	bt/s	4f
	mov.l	r1,@-r15
	bra	S(m68_rw)
	nop
4:	bra	S(m68_rl)
	nop

! writes: r0 address, r1 value. r0 and r2 are free. The page of the address may hold translated code.
	.macro WRITE name
2:	mov.l	r1,@-r15
	mov.l	r3,@-r15
	mov.l	r4,@-r15
	mov.l	r5,@-r15
	mov	r1,r5
	mov.l	r6,@-r15
	mov.l	r7,@-r15
	mov.l	1f,r1
	sts.l	pr,@-r15
	mov.l	r13,@(IO,r10)
	jsr	@r1
	mov	r0,r4
	mov.l	@(IO,r10),r13
	lds.l	@r15+,pr
	mov.l	@r15+,r7
	mov.l	@r15+,r6
	mov.l	@r15+,r5
	mov.l	@r15+,r4
	mov.l	@r15+,r3
	rts
	mov.l	@r15+,r1
	.align 2
1:	.long	S(m68_c_\name)
3:	.long	S(cpu_code)
	.endm
	.macro PAGE
	mov.l	r0,@-r15
	shlr8	r0
	mov.l	3f,r2
	mov.b	@(r0,r2),r2
	mov.l	@r15+,r0
	tst	r2,r2
	bf	2f
	.endm
	.global S(m68_wb)
	.global S(m68_ww)
	.global S(m68_wl)
	.align 2
S(m68_wb):
	tst	r11,r0
	bf	2f
	PAGE
	xor	#1,r0
	rts
	mov.b	r1,@(r0,r12)
	WRITE wb
	.align 2
S(m68_ww):
	tst	r11,r0
	bf	2f
	tst	#1,r0
	bf	2f
	PAGE
	rts
	mov.w	r1,@(r0,r12)
	WRITE ww
	.align 2
S(m68_wl):
	tst	r11,r0
	bf	2f
	tst	#1,r0
	bf	2f
	PAGE
	tst	#2,r0
	bt	4f
	extu.b	r0,r2			! both words are on this page?
	add	#2,r2
	extu.b	r2,r2
	tst	r2,r2
	bt	2f
	swap.w	r1,r2
	mov.w	r2,@(r0,r12)
	add	#2,r0
	rts
	mov.w	r1,@(r0,r12)
4:	swap.w	r1,r2
	rts
	mov.l	r2,@(r0,r12)
	.align 2
	WRITE wl

! r0, r1: arguments for the function r3; the result is in r0. r2 is free.
	.global S(m68_fn)
	.align 2
S(m68_fn):
	mov.l	r4,@-r15
	mov.l	r5,@-r15
	mov.l	r6,@-r15
	mov.l	r7,@-r15
	sts.l	pr,@-r15
	mov	r1,r5
	jsr	@r3
	mov	r0,r4
	lds.l	@r15+,pr
	mov.l	@r15+,r7
	mov.l	@r15+,r6
	mov.l	@r15+,r5
	rts
	mov.l	@r15+,r4
