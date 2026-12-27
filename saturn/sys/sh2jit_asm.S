! The parts of the SH-2 recompiler that are the same for every block. See sh2jit.h.
#include "sh2jit.h"
	.text
	.align 5

! int jit_enter(regs of the context + J_REGS, cycles, code, high work RAM)   returns the cycles left
	.global _jit_enter
_jit_enter:
	mov.l	r8,@-r15
	mov.l	r9,@-r15
	mov.l	r10,@-r15
	mov.l	r11,@-r15
	mov.l	r12,@-r15
	mov.l	r13,@-r15
	mov.l	r14,@-r15
	sts.l	pr,@-r15
	sts.l	mach,@-r15
	sts.l	macl,@-r15
	mov	r4,r14
	mov	r5,r13
	mov	r7,r12
	mov.l	c_ram,r10
	mov.l	c_mask,r11
	mov	#J_MACH,r0
	mov.l	@(r0,r14),r1
	lds	r1,mach
	mov	#J_MACL,r0
	mov.l	@(r0,r14),r1
	lds	r1,macl
	mov.l	@(J_SR,r14),r0       ! M and Q of the Saturn, the rest stays ours
	mov.w	c_mq,r1
	and	r1,r0
	stc	sr,r2
	mov.w	c_nmq,r1
	and	r1,r2
	or	r0,r2
	ldc	r2,sr
	mov	r6,r1
	mov	r14,r0
	add	#-28,r0
	mov.l	@r0+,r2
	mov.l	@r0+,r3
	mov.l	@r0+,r4
	mov.l	@r0+,r5
	mov.l	@r0+,r6
	mov.l	@r0+,r7
	jmp	@r1
	mov.l	@r0+,r8
c_mq:	.word	0x0300
c_nmq:	.word	0xFCFC
	.align 2
c_ram:	.long	-0x06000000
c_mask:	.long	0xFFF00000

! r0: address to go on at, r1: why, r9: information
	.global _jit_leave
_jit_leave:
	mov.l	r0,@(J_PC,r14)
	mov	#J_REASON,r0
	mov.l	r1,@(r0,r14)
	mov	#J_INFO,r0
	mov.l	r9,@(r0,r14)
	mov	r14,r0
	mov.l	r8,@-r0
	mov.l	r7,@-r0
	mov.l	r6,@-r0
	mov.l	r5,@-r0
	mov.l	r4,@-r0
	mov.l	r3,@-r0
	mov.l	r2,@-r0
	sts	mach,r1
	mov	#J_MACH,r0
	mov.l	r1,@(r0,r14)
	sts	macl,r1
	mov	#J_MACL,r0
	mov.l	r1,@(r0,r14)
	stc	sr,r0
	mov.w	c_mq2,r1
	and	r1,r0
	mov.l	@(J_SR,r14),r2
	mov.w	c_nmq2,r1
	and	r1,r2
	or	r0,r2
	mov.l	r2,@(J_SR,r14)
	mov	r13,r0
	lds.l	@r15+,macl
	lds.l	@r15+,mach
	lds.l	@r15+,pr
	mov.l	@r15+,r14
	mov.l	@r15+,r13
	mov.l	@r15+,r12
	mov.l	@r15+,r11
	mov.l	@r15+,r10
	mov.l	@r15+,r9
	rts
	mov.l	@r15+,r8
c_nmq2:	.word	0xFCFF
c_mq2:	.word	0x0300

	.global _jit_leave_time, _jit_leave_interp, _jit_leave_deopt
_jit_leave_time:
	bra	_jit_leave
	mov	#LEAVE_TIME,r1
_jit_leave_interp:
	bra	_jit_leave
	mov	#LEAVE_INTERP,r1
_jit_leave_deopt:
	bra	_jit_leave
	mov	#LEAVE_DEOPT,r1

! a jump to an address known only now, in r0
	.align 5
	.global _jit_jump
_jit_jump:
	cmp/pl	r13
	bf/s	1f
	mov	r0,r1
	shll2	r1
	mov.l	c_hmask,r9
	and	r9,r1
	mov.l	c_hash,r9
	add	r9,r1
	mov.l	@r1+,r9
	cmp/eq	r0,r9
	bf	1f
	mov.l	@r1,r1
	jmp	@r1
	nop
1:	bra	_jit_leave
	mov	#LEAVE_TIME,r1
	.align 2
c_hmask:	.long	((1 << J_HASH) - 1) << 3
c_hash:	.long	_jit_hash

! a jump that has not been linked: its record follows the call
	.global _jit_link
_jit_link:
	sts	pr,r9
	add	#3,r9
	mov	#-4,r0
	and	r0,r9
	mov	r9,r0
	mov.l	@(4,r0),r0
	bra	_jit_leave
	mov	#LEAVE_LINK,r1

! Memory outside of high work RAM.  r0: address - 0x06000000, result in r0.  Only r0, r1 and T change.
#define SAVE \
	mov.l	r2,@-r15 ;\
	mov.l	r3,@-r15 ;\
	mov.l	r4,@-r15 ;\
	mov.l	r5,@-r15 ;\
	mov.l	r6,@-r15 ;\
	mov.l	r7,@-r15 ;\
	stc	sr,r2 ;\
	mov.l	r2,@-r15 ;\
	sts.l	mach,@-r15 ;\
	sts.l	macl,@-r15 ;\
	sts.l	pr,@-r15
#define RESTORE \
	lds.l	@r15+,pr ;\
	lds.l	@r15+,macl ;\
	lds.l	@r15+,mach ;\
	mov.l	@r15+,r2 ;\
	ldc	r2,sr ;\
	mov.l	@r15+,r7 ;\
	mov.l	@r15+,r6 ;\
	mov.l	@r15+,r5 ;\
	mov.l	@r15+,r4 ;\
	mov.l	@r15+,r3
#define LOAD(name, cname) \
	.align 5 ;\
	.global name ;\
name: ;\
	sub	r10,r0 ;\
	SAVE ;\
	mov.l	1f,r1 ;\
	mov	r14,r4 ;\
	mov	r0,r5 ;\
	jsr	@r1 ;\
	add	#-J_REGS,r4 ;\
	RESTORE ;\
	rts ;\
	mov.l	@r15+,r2 ;\
	.align 2 ;\
1:	.long	cname
! the value has been pushed, it is taken off; what the store costs beyond the instruction comes back
#define STORE(name, cname) \
	.align 5 ;\
	.global name ;\
name: ;\
	mov.l	@r15+,r1 ;\
	sub	r10,r0 ;\
	SAVE ;\
	mov	r1,r6 ;\
	mov.l	1f,r1 ;\
	mov	r14,r4 ;\
	mov	r0,r5 ;\
	jsr	@r1 ;\
	add	#-J_REGS,r4 ;\
	sub	r0,r13 ;\
	RESTORE ;\
	rts ;\
	mov.l	@r15+,r2 ;\
	.align 2 ;\
1:	.long	cname

	LOAD(_jit_rb, _jit_c_rb)
	LOAD(_jit_rw, _jit_c_rw)
	LOAD(_jit_rl, _jit_c_rl)
	STORE(_jit_wb, _jit_c_wb)
	STORE(_jit_ww, _jit_c_ww)
	STORE(_jit_wl, _jit_c_wl)

! host address for a base register: r9, and T = 1 when it is in RAM.  r1: 1 when it is for writing
	.align 5
	.global _jit_ptr
_jit_ptr:
	sub	r10,r0
	SAVE
	mov	r0,r4
	mov	r1,r5
	mov.l	1f,r1
	jsr	@r1
	nop
	mov	r0,r9
	mov	r0,r1
	RESTORE
	mov.l	@r15+,r2
	tst	r1,r1
	movt	r0
	rts
	tst	r0,r0
	.align 2
1:	.long	_jit_c_ptr
