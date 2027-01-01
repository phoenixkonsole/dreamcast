! see dspjit.c, where the order in D is
#define PC_ 0
#define TABLE 4
	.text
	.align 5
	.global _dsp_enter, _dsp_leave, _dsp_go, _dsp_dma
#define LOAD \
	mov	r14,r1 ;\
	add	#40,r1 ;\
	mov.l	@r1+,r3 ;\
	mov.l	@r1+,r4 ;\
	mov.l	@r1+,r5 ;\
	mov.l	@r1+,r6 ;\
	mov.l	@r1+,r7 ;\
	mov.l	@r1+,r8 ;\
	mov.l	@r1+,r9 ;\
	mov.l	@r1+,r10 ;\
	mov.l	@r1+,r11 ;\
	mov.l	@r1+,r12 ;\
	mov.l	@r1+,r13
#define STORE \
	mov	r14,r1 ;\
	add	#84,r1 ;\
	mov.l	r13,@-r1 ;\
	mov.l	r12,@-r1 ;\
	mov.l	r11,@-r1 ;\
	mov.l	r10,@-r1 ;\
	mov.l	r9,@-r1 ;\
	mov.l	r8,@-r1 ;\
	mov.l	r7,@-r1 ;\
	mov.l	r6,@-r1 ;\
	mov.l	r5,@-r1 ;\
	mov.l	r4,@-r1 ;\
	mov.l	r3,@-r1
! dsp_enter(D, code, banks)
_dsp_enter:
	mov.l	r8,@-r15
	mov.l	r9,@-r15
	mov.l	r10,@-r15
	mov.l	r11,@-r15
	mov.l	r12,@-r15
	mov.l	r13,@-r15
	mov.l	r14,@-r15
	sts.l	pr,@-r15
	stc.l	gbr,@-r15
	ldc	r6,gbr
	mov	r4,r14
	mov	r5,r0
	LOAD
	jmp	@r0
	nop
_dsp_leave:
	STORE
	ldc.l	@r15+,gbr
	lds.l	@r15+,pr
	mov.l	@r15+,r14
	mov.l	@r15+,r13
	mov.l	@r15+,r12
	mov.l	@r15+,r11
	mov.l	@r15+,r10
	mov.l	@r15+,r9
	rts
	mov.l	@r15+,r8
! r0: where the program goes on
	.align 5
_dsp_go:
	extu.b	r0,r0
	cmp/pl	r13
	mov.l	r0,@(PC_,r14)
	bf	_dsp_leave
	mov.l	@(TABLE,r14),r1
	shll2	r0
	mov.l	@(r0,r1),r0
	jmp	@r0
	nop
! r0: the instruction
	.align 5
_dsp_dma:
	STORE
	sts.l	pr,@-r15
	mov.l	1f,r1
	jsr	@r1
	mov	r0,r4
	lds.l	@r15+,pr
	LOAD
	rts
	nop
	.align 2
1:	.long	_dsp_c_dma
