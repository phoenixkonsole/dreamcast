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
	mov.l	@r0+,r8
	mov	#0,r0                ! what jit_video does with the memory of the VDP2
	jmp	@r1
	mov.l	r0,@-r15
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
	mov.l	@r15+,r1
	tst	r1,r1
	bf	2f
1:	mov	r13,r0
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
2:	bsr	video_changed
	nop
	bra	1b
	nop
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
! at the start of a loop that copies, r0: its CopySite. What it has copied comes off the time. Changes r0, r1 and T
	.align 2
	.global _jit_copy
_jit_copy:
	SAVE
	mov.l	r8,@-r15
	mov.l	c_copy,r1
	mov	r14,r4
	mov	r0,r5
	mov	r15,r6
	mov	r13,r7
	jsr	@r1
	add	#-J_REGS,r4
	sub	r0,r13
	mov.l	@r15+,r8
	RESTORE
	rts
	mov.l	@r15+,r2
	.align 2
c_copy:	.long	_jit_c_copy

! a jump to an address known only now, in r0, that is not where it went the last time: its line of the table goes into the long behind the call
	.align 5
	.global _jit_jump
_jit_jump:
	cmp/pl	r13
	bf/s	2f
	mov	r0,r1
	shll2	r1
	mov.l	c_hmask,r9
	and	r9,r1
	mov.l	c_hash,r9
	add	r9,r1
	mov.l	@r1,r9
	cmp/eq	r0,r9
	bf	2f
	sts	pr,r9
	add	#3,r9
	mov	#-4,r0
	and	r0,r9
	mov.l	r1,@r9
	mov.l	@(4,r1),r1
	jmp	@r1
	nop
2:	bra	_jit_leave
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

! r0: how many rounds of 65536 / r0 cycles there is still time for
	.global _jit_rounds
_jit_rounds:
	cmp/pl	r13
	bf	1f
	sts	macl,r1
	mul.l	r0,r13
	sts	macl,r0
	lds	r1,macl
	rts
	shlr16	r0
1:	rts
	mov	#0,r0

! the status register without T: r0. r1 and r9 change
	.global _jit_stc
_jit_stc:
	mov.l	@(J_SR,r14),r0
	mov.w	c_srmask,r1
	and	r1,r0
	stc	sr,r9
	mov.w	c_mq3,r1
	and	r1,r9
	rts
	or	r9,r0
c_srmask:	.word	0xFCFE
! r0 goes to the status register, T is right afterwards. This returns behind the next instruction,
! or to it with T = 1 when that is not for us. r0, r1 and r9 change
	.global _jit_ldc
_jit_ldc:
	mov.w	c_srbits,r1
	and	r0,r1
	mov.l	c_pending,r9
	mov.l	@r9,r0
	mov.l	@(r0,r14),r0
	tst	r0,r0
	bt	2f
	add	r0,r0                ! some wait: only when the level is not below that of the highest one
	mov.l	c_levels,r9          ! (House of the Dead goes there and back 500 times in a picture, while one waits that is not wanted)
	mov.l	@r9,r9
	add	r9,r0
	mov.b	@(r0,r14),r9
	mov	r1,r0
	shll2	r9
	and	#0xF0,r0
	shll2	r9
	cmp/hs	r9,r0
	bf	3f
2:	mov.l	r1,@(J_SR,r14)
	stc	sr,r0
	mov.w	c_nmq3,r9
	and	r9,r0
	mov.w	c_mq3,r9
	and	r1,r9
	or	r9,r0
	ldc	r0,sr
	sts	pr,r0
	add	#2,r0
	jmp	@r0
	shlr	r1
3:	rts
	sett
c_nmq3:	.word	0xFCFF
c_srbits:	.word	0x03F3
c_mq3:	.word	0x0300
	.align 2
c_pending:	.long	_jit_pending_at
c_levels:	.long	_jit_levels_at

! Memory outside of what was expected.  r0: address - 0x06000000, result in r0.  Only r0, r1 and T change.
! jit_pages has two words for each megabyte: where it is here, 0: no RAM, and the marks of translated code.
#define PAGE \
	mov	r0,r1 ;\
	shlr16	r1 ;\
	shlr2	r1 ;\
	shlr2	r1 ;\
	shll2	r1 ;\
	add	r1,r1 ;\
	add	r2,r1
#define LOAD(name, cname, access, last, other) \
	.align 5 ;\
	.global name ;\
name: ;\
	mov.l	r2,@-r15 ;\
	sub	r10,r0 ;\
	mov.l	2f,r2 ;\
	PAGE ;\
	mov.l	@r1,r1 ;\
	not	r11,r2 ;\
	tst	r1,r1 ;\
	bt	3f ;\
	and	r2,r0 ;\
	mov.l	@r15+,r2 ;\
	access ;\
	rts ;\
	last ;\
3:	other ;\
name##_slow: ;\
	mov.l	@r15+,r2 ;\
	SAVE ;\
	mov.l	1f,r1 ;\
	mov	r14,r4 ;\
	mov	r0,r5 ;\
	mov	r15,r6 ;\
	mov	r13,r7 ;\
	jsr	@r1 ;\
	add	#-J_REGS,r4 ;\
	mov.l	4f,r1 ;\
	mov.l	@r1,r2 ;\
	sub	r2,r13 ;\
	mov	#0,r2 ;\
	mov.l	r2,@r1 ;\
	RESTORE ;\
	rts ;\
	mov.l	@r15+,r2 ;\
	.align 2 ;\
4:	.long	_jit_wait ;\
2:	.long	_jit_pages ;\
1:	.long	cname
! the value has been pushed, it is taken off; what the store costs beyond the instruction comes back
/* video memory: when it really changes, that is noted. r1: &jit_pages[].marks, there is what is needed: the memory here,
 * now, last, times, how many bits one of them stands for, times of the pages */
#define VIDEO(order, move) \
	mov.l	@r1,r1 ;\
	mov	r0,r2 ;\
	tst	r1,r1 ;\
	bt	3f ;\
	shll8	r2 ;\
	shll2	r2 ;\
	shll2	r2 ;\
	cmp/pz	r2 ;\
	bf	3f                   /* the frame buffer lies behind the memory of the VDP1 */ ;\
	mov.l	r3,@-r15 ;\
	mov.l	r4,@-r15 ;\
	not	r11,r3 ;\
	shlr	r3 ;\
	and	r3,r0 ;\
	mov.l	@r1+,r2 ;\
	mov.l	@(16,r15),r3 ;\
	add	r0,r2 ;\
	order ;\
	move	@r2,r4 ;\
	cmp/eq	r3,r4 ;\
	bt/s	7f ;\
	mov.l	@r1+,r4 ;\
	move	r3,@r2 ;\
	mov.w	@r4,r4 ;\
	mov.l	@r1+,r3 ;\
	mov.w	r4,@r3 ;\
	mov.l	@r1+,r3 ;\
	mov.l	@r1+,r2 ;\
	mov.l	@r1,r1 ;\
	shld	r2,r0 ;\
	add	r0,r0 ;\
	mov.w	r4,@(r0,r3) ;\
	mov	#-13,r3 ;\
	sub	r2,r3 ;\
	shld	r3,r0 ;\
	add	r0,r0 ;\
	mov.w	r4,@(r0,r1) ;\
7:	mov.l	@r15+,r4 ;\
	mov.l	@r15+,r3 ;\
	add	#4,r15 ;\
	mov.l	@r15+,r2 ;\
	rts ;\
	add	#4,r15
/* near code (8): what is there already, or a write known to hit no code (jit_harm), needs no help. as, get: the value as move
 * reads it, and that; bits: the size as in jit_harm */
#define STORE(name, cname, access, order, move, as, get, bits) \
	.align 5 ;\
	.global name ;\
name: ;\
	mov.l	r2,@-r15 ;\
	sub	r10,r0 ;\
name##_on: ;\
	mov.l	2f,r2 ;\
	mov.l	r0,@-r15 ;\
	PAGE ;\
	mov.l	@r1+,r2 ;\
	tst	r2,r2 ;\
	bt	6f ;\
	mov.l	@r1,r1 ;\
	shll8	r0 ;\
	shll2	r0 ;\
	shll2	r0 ;\
	shlr16	r0 ;\
	shlr2	r0 ;\
	shlr2	r0 ;\
	add	r1,r0 ;\
	mov.b	@r0,r1 ;\
	tst	r1,r1 ;\
	bt	4f ;\
	mov	#J_FINE >> 8,r1 ;\
	shll8	r1 ;\
	add	r1,r0 ;\
	mov.b	@r0,r1 ;\
	mov.l	@r15,r0 ;\
	shlr2	r0 ;\
	shlr2	r0 ;\
	shlr	r0 ;\
	and	#7,r0 ;\
	neg	r0,r0 ;\
	shld	r0,r1 ;\
	mov	r1,r0 ;\
	tst	#1,r0 ;\
	bf	8f ;\
4:	not	r11,r1 ;\
	mov.l	@r15+,r0 ;\
	and	r1,r0 ;\
	mov.l	@(4,r15),r1 ;\
	access ;\
	mov.l	@r15+,r2 ;\
	rts ;\
	add	#4,r15 ;\
8:	mov.l	r3,@-r15 ;\
	not	r11,r1 ;\
	mov.l	@(4,r15),r0 ;\
	and	r1,r0 ;\
	mov.l	@(12,r15),r1 ;\
	get ;\
	as ;\
	cmp/eq	r1,r3 ;\
	bt	9f ;\
	mov.l	@(4,r15),r0 ;\
	mov.l	93f,r1 ;\
	mov.l	92f,r3 ;\
	and	r0,r1 ;\
	shll2	r0 ;\
	and	r3,r0 ;\
	mov.l	94f,r3 ;\
	mov.l	@(r0,r3),r3 ;\
	mov.l	95f,r0 ;\
	or	r0,r1 ;\
	cmp/eq	r1,r3 ;\
	bf/s	3f ;\
	mov.l	@r15+,r3 ;\
	bra	4b ;\
	nop ;\
9:	mov.l	@r15+,r3 ;\
	add	#4,r15 ;\
	mov.l	@r15+,r2 ;\
	rts ;\
	add	#4,r15 ;\
6:	VIDEO(order, move) ;\
3:	mov.l	@r15+,r0 ;\
	mov.w	15f,r2 ;\
	mov	r0,r1 ;\
	shlr16	r1 ;\
	and	r2,r1 ;\
	mov.w	16f,r2 ;\
	cmp/eq	r1,r2 ;\
	bt	17f ;\
13:	mov	#-64,r1 ;\
	mov	#-32,r2 ;\
	shll16	r1 ;\
	shll16	r2 ;\
	shll8	r1 ;\
	shll8	r2 ;\
	add	r0,r1 ;\
	tst	r2,r1 ;\
	bf/s	5f ;\
	mov.l	@r15+,r2 ;\
	rts                          /* 0x40000000: only empties the cache */ ;\
	add	#4,r15 ;\
5:	mov.l	@r15+,r1 ;\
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
17:	mov.l	r3,@-r15             /* sound RAM: as SoundRamWrite...(), where no code of the 68000 is near */ ;\
	mov	r0,r3 ;\
	mov.l	20f,r1 ;\
	and	r1,r0 ;\
	mov	r0,r1 ;\
	shlr2	r1 ;\
	mov.l	21f,r2 ;\
	shlr2	r1 ;\
	add	r1,r2 ;\
	mov.b	@r2,r2 ;\
	tst	r2,r2 ;\
	bf	19f ;\
	mov	r1,r3 ;\
	mov.l	22f,r2 ;\
	mov.l	@(8,r15),r1 ;\
	mov.l	@r2,r2 ;\
	access ;\
	mov	#-6,r1 ;\
	mov	r3,r2 ;\
	shld	r1,r2 ;\
	mov.l	23f,r1 ;\
	add	r1,r2 ;\
	mov	#3,r1 ;\
	mov.b	r1,@r2 ;\
	mov.l	24f,r1               /* does the 68000 look there while it waits? */ ;\
	shlr2	r3 ;\
	mov.l	@r1+,r2 ;\
	shlr	r3 ;\
	tst	r2,r2 ;\
	bt/s	18f ;\
	add	r3,r1 ;\
	mov.b	@r1,r1 ;\
	tst	r1,r1 ;\
	bt	25f ;\
18:	mov.l	26f,r2 ;\
	mov.l	@r2,r1 ;\
	add	#1,r1 ;\
	mov.l	r1,@r2 ;\
25:	mov.l	@r15+,r3 ;\
	mov.l	@r15+,r2 ;\
	rts ;\
	add	#4,r15 ;\
19:	mov	r3,r0 ;\
	bra	13b ;\
	mov.l	@r15+,r3 ;\
15:	.word	0xDFF8 ;\
16:	.word	0x05A0 ;\
	.align 2 ;\
20:	.long	0x7FFFF ;\
21:	.long	_m68k_code ;\
22:	.long	_SoundRam ;\
23:	.long	_scsp_dirty ;\
24:	.long	_scsp_rest ;\
26:	.long	_scsp_touch ;\
2:	.long	_jit_pages ;\
92:	.long	0x1FFC ;\
93:	.long	0x07FFFFFF ;\
94:	.long	_jit_harm ;\
95:	.long	bits << 28 ;\
1:	.long	cname

	.macro ORDER_W
	swap.b	r3,r3
	exts.w	r3,r3
	.endm
	.macro ORDER_B
	exts.b	r3,r3
	.endm
	.macro ORDER_L
	swap.b	r3,r3
	swap.w	r3,r3
	swap.b	r3,r3
	.endm
#define CD_R bra cd_read ; mov r0,r2
#define READ_B bra read_b ; mov r0,r2
#define READ_L bra read_l ; mov r0,r2
#define BYTE_R xor #1,r0 ; mov.b @(r0,r1),r0
#define WORD_R mov.w @(r0,r1),r0
#define LONG_R mov.l @(r0,r1),r0
#define SWAP_R swap.w r0,r0
#define WORD_W mov.w r1,@(r0,r2)
#define BYTE_W xor #1,r0 ; mov.b r1,@(r0,r2)
#define LONG_W swap.w r1,r1 ; mov.l r1,@(r0,r2)
#define BYTE_G xor #1,r0 ; mov.b @(r0,r2),r3
#define WORD_G mov.w @(r0,r2),r3
#define LONG_G mov.l @(r0,r2),r3
#define AS_B exts.b r1,r1
#define AS_W exts.w r1,r1
#define AS_L swap.w r1,r1
	LOAD(_jit_rb, _jit_c_rb, BYTE_R, nop, READ_B)

! The memories of sound, VDP1 and VDP2: some programs keep the data of a film there, or unpack within it. Those of the VDP lie in
! the order of the Saturn. What comes from the sound takes its time, see scsp.c. r0, r2: the address; r2 is on the stack
#define READ(name, slow, sound, video, time) \
	.align 5 ;\
name: ;\
	mov.w	5f,r1 ;\
	shlr16	r2 ;\
	and	r1,r2 ;\
	mov.w	6f,r1 ;\
	cmp/eq	r1,r2 ;\
	bt/s	1f ;\
	add	#0x20,r1 ;\
	cmp/eq	r1,r2 ;\
	bt/s	2f ;\
	add	#0x20,r1 ;\
	cmp/eq	r1,r2 ;\
	bt	3f ;\
	bra	slow ;\
	nop ;\
1:	mov.l	7f,r1 ;\
	mov.l	14f,r2 ;\
	and	r1,r0 ;\
	mov.l	@r2,r1 ;\
	sound ;\
	mov.l	@r15+,r2 ;\
	rts ;\
	add	#-time,r13 ;\
2:	mov.l	8f,r2 ;\
	bra	4f ;\
	mov.l	7f,r1 ;\
3:	mov.l	9f,r2 ;\
	mov.l	7f,r1 ;\
4:	and	r1,r0 ;\
	mov.l	@r2,r1 ;\
	video ;\
	rts ;\
	mov.l	@r15+,r2 ;\
5:	.word	0x1FF8       /* 05A0..05A7, 05C0..05C7, 05E0..05E7 and the same from 25A0 on */ ;\
6:	.word	0x05A0 ;\
	.align 2 ;\
7:	.long	0x7FFFF ;\
14:	.long	_SoundRam ;\
8:	.long	_Vdp1Ram ;\
9:	.long	_Vdp2Ram
#define VDP_B mov.b @(r0,r1),r0
#define VDP_W mov.w @(r0,r1),r0 ; swap.b r0,r0 ; exts.w r0,r0
#define VDP_L mov.l @(r0,r1),r0 ; swap.b r0,r0 ; swap.w r0,r0 ; swap.b r0,r0
#define SOUND_L LONG_R ; SWAP_R
	READ(read_b, _jit_rb_slow, BYTE_R, VDP_B, 20)
	READ(read_w, _jit_rw_slow, WORD_R, VDP_W, 20)
	READ(read_l, _jit_rl_slow, SOUND_L, VDP_L, 40)
	LOAD(_jit_rw, _jit_c_rw, WORD_R, nop, CD_R)

! The state of the CD block, as Cs2ReadWord: films ask for it some 100000 times a second. Such a read crosses the A-bus, which takes
! its time: 8 cycles more. r2 is on the stack and has the address, too
	.align 5
cd_read:
	shlr16	r2
	mov.w	c_cdbits,r1
	and	r1,r2
	mov.w	c_cdpage,r1
	cmp/eq	r1,r2
	bf	9f
	extu.w	r0,r2
	mov	#-3,r1
	and	r1,r2
	mov	#8,r1
	cmp/eq	r1,r2
	bt	3f
	mov	#0x18,r1             ! CR1, CR2, CR3 at 0x18, 0x1C, 0x20
	cmp/hs	r1,r2
	bf	9f
	mov	#0x20,r1
	cmp/hi	r1,r2
	bt	9f
	mov.l	c_cd,r1
	shlr	r2
	mov.l	@r1,r1
	add	#CD_CR1-0x0C,r2
	add	r2,r1
	mov.w	@r1,r0
	mov.l	@r15+,r2
	rts
	add	#-8,r13
9:	bra	read_w
	mov	r0,r2
3:	mov.l	c_cd,r1              ! HIRQ, with three bits as they are now
	mov.l	@r1,r1
	mov.l	c_cdflags,r2
	add	r1,r2
	mov.w	@(CD_HIRQ,r1),r0
	mov	#~0x2C,r1
	and	r1,r0
	mov.l	@r2+,r1
	tst	r1,r1
	bt	4f
	or	#4,r0
4:	mov.l	@r2+,r1
	tst	r1,r1
	bt	5f
	or	#0x20,r0
5:	mov.l	@r2,r1
	tst	r1,r1
	bt	6f
	or	#8,r0
6:	mov.l	c_cd,r1
	mov.l	@r1,r1
	add	#-8,r13
	mov.w	r0,@(CD_HIRQ,r1)
	/* The drive answers between two slices, never within one. Who asks for the fifth time, each time within 40 cycles of the
	 * time before, waits: the rest of the slice is let pass (Sonic R sends command after command while it loads) */
	mov.l	c_asked,r1
	mov.l	@r1,r2
	mov.l	r13,@r1
	sub	r13,r2               ! a new slice: below zero, so far more than 40
	mov	#40,r1
	cmp/hi	r1,r2
	mov.l	c_asked,r1
	bt.s	7f
	mov	#0,r2
	mov.l	@(4,r1),r2
	add	#1,r2
7:	mov.l	r2,@(4,r1)
	mov	#4,r1
	cmp/ge	r1,r2
	bf	8f
	mov	#1,r1
	cmp/gt	r1,r13
	bf	8f
	mov	#1,r13
8:	rts
	mov.l	@r15+,r2
c_cdbits:	.word	0x1FFF
c_cdpage:	.word	0x0589
	.align 2
c_cd:	.long	_Cs2Area
c_cdflags:	.long	CD_FLAGS
c_asked:	.long	asked
	.data
	.align 2
asked:	.long	0, 0             ! the time left at the last look, and how many came close together
	.text

	LOAD(_jit_rl, _jit_l_rl, LONG_R, SWAP_R, READ_L)
	STORE(_jit_wb, _jit_c_wb, BYTE_W, ORDER_B, mov.b, AS_B, BYTE_G, 1)
	STORE(_jit_ww, _jit_c_ww, WORD_W, ORDER_W, mov.w, AS_W, WORD_G, 2)
	STORE(_jit_wl_any, _jit_c_wl, LONG_W, ORDER_L, mov.l, AS_L, LONG_G, 4)

! High work RAM where code is in the same 256 bytes: programs often have their variables there. The bits of each 32 bytes tell. r0 is the
! offset, r12 the memory, the value has been pushed
#define NEAR(name, full, move...) \
	.align 5 ;\
	.global name ;\
name: ;\
	mov.l	r2,@-r15 ;\
	mov	r0,r1 ;\
	mov.l	c_fine,r2 ;\
	shlr8	r1 ;\
	add	r14,r1 ;\
	mov.l	r0,@-r15 ;\
	add	r2,r1 ;\
	mov.b	@r1,r1 ;\
	shlr2	r0 ;\
	shlr2	r0 ;\
	shlr	r0 ;\
	and	#7,r0 ;\
	neg	r0,r0 ;\
	shad	r0,r1 ;\
	mov	r1,r0 ;\
	tst	#1,r0 ;\
	mov.l	@r15+,r0 ;\
	bf	3f ;\
	mov.l	@(4,r15),r1 ;\
	mov.l	@r15+,r2 ;\
	move ;\
	rts ;\
	add	#4,r15 ;\
3:	bra	full ;\
	mov.l	@r15+,r2
	NEAR(_jit_wb_near, _jit_wb, xor #1,r0 ; mov.b r1,@(r0,r12))
	NEAR(_jit_ww_near, _jit_ww, mov.w r1,@(r0,r12))
	NEAR(_jit_wl_near, _jit_wl_any, swap.w r1,r1 ; mov.l r1,@(r0,r12))
	.align 2
c_fine:	.long	J_FLAGS + J_FINE

! Films write their dots to the memory of the VDP2, or of the VDP1, one after the other. When a value is there already nothing is to do, and when these
! 32 bytes are known to have changed in this picture nothing but to write. The 32 bytes of the last one are remembered: the next one is
! mostly there, too. jit_line: their address as it comes in r0 (0x7FFFFFE0: none), where they are, and if they have changed in this picture
	.align 5
	.global _jit_wl
_jit_wl:
	mov.l	r2,@-r15
	mov.l	v_line,r1
	sub	r1,r0
	mov	#-32,r2
	tst	r2,r0
	bf	6f
	mov.l	v_host,r2
	mov.l	@(4,r15),r1
	add	r0,r2
	swap.b	r1,r1
	mov.l	@r2,r0
	swap.w	r1,r1
	swap.b	r1,r1
	cmp/eq	r0,r1                ! the same again, more than half of what a film writes
	bt	1f
	mov.l	v_new,r0
	tst	r0,r0
	bt	4f
	mov.l	r1,@r2
1:	mov.l	@r15+,r2
	rts
	add	#4,r15
	.align 2
	.global _jit_line
_jit_line:
v_line:	.long	0x7FFFFFE0
v_host:	.long	0
v_new:	.long	0
4:	mov.l	c_line,r1
	mov	r2,r0
	mov.l	@(4,r1),r2
	sub	r2,r0
	mov.l	@r1,r1
6:	add	r1,r0
	mov	r0,r2
	sub	r10,r0
	mov.w	c_vmask,r1
	mov.l	r0,@-r15
	shlr16	r0
	and	r1,r0
	mov.w	c_vdp2,r1
	cmp/eq	r1,r0
	bt/s	2f
	add	#-0x20,r1
	cmp/eq	r1,r0
	bt/s	3f
	mov.l	@r15+,r0
	bra	_jit_wl_any_on
	nop
/* shift: what r3 becomes an offset in `time` with. The same in the memory of the VDP1, where it is 128 bytes that have changed or not */
#define LINE(time, ram, shift) \
	mov.l	r3,@-r15 ;\
	mov	#-32,r3 ;\
	and	r3,r2 ;\
	mov.l	c_line,r1 ;\
	mov.l	r2,@r1 ;\
	not	r11,r2 ;\
	shlr	r2 ;\
	and	r2,r0 ;\
	and	r0,r3 ;\
	mov.l	ram,r2 ;\
	mov.l	@r2,r2 ;\
	add	r2,r3 ;\
	mov.l	r3,@(4,r1) ;\
	mov	#0,r3 ;\
	mov.l	r3,@(8,r1) ;\
	mov	r0,r3 ;\
	add	r0,r2                /* where it is */ ;\
	shift ;\
	mov.l	time,r1 ;\
	add	r3,r3 ;\
	add	r1,r3 ;\
	mov.l	c_vnow,r1 ;\
	mov.w	@r3,r3 ;\
	mov.w	@r1,r1 ;\
	cmp/eq	r1,r3 ;\
	mov.l	@(8,r15),r1 ;\
	swap.b	r1,r1 ;\
	mov.l	@r2,r3 ;\
	swap.w	r1,r1 ;\
	bf/s	5f ;\
	swap.b	r1,r1 ;\
	mov.l	r1,@r2 ;\
	mov.l	c_line,r1 ;\
	mov	#1,r3 ;\
	bra	7f ;\
	mov.l	r3,@(8,r1) ;\
5:	cmp/eq	r1,r3
2:	mov.l	@r15+,r0
	LINE(c_vtime, c_vram, shlr2 r3 ; shlr2 r3 ; shlr r3)
	bt	7f
	mov.l	c_vbase,r1
9:	mov.l	@r15+,r3
	add	r1,r0
	bra	_jit_wl_any_on
	nop
7:	mov.l	@r15+,r3
	mov.l	@r15+,r2
	rts
	add	#4,r15
3:	LINE(c_vtime1, c_vram1, shlr2 r3 ; shlr2 r3 ; shlr2 r3 ; shlr r3)
	bt	6f
	mov.l	c_vbase1,r1
	bra	9b
	nop
7:
6:	mov.l	@r15+,r3
	mov.l	@r15+,r2
	rts
	add	#4,r15
c_vmask:	.word	0xDFF8       /* 05E0..05E7 and 25E0..25E7 */
c_vdp2:	.word	0x05E0
	.align 2
c_line:	.long	_jit_line
c_vtime:	.long	_vdp2_time
c_vtime1:	.long	_vdp1_time
c_vnow:	.long	_video_now
c_vram:	.long	_Vdp2Ram
c_vram1:	.long	_Vdp1Ram
c_vbase:	.long	0x05E00000
c_vbase1:	.long	0x05C00000

! A group of long words for the memory of the VDP2 comes, at most 32 bytes from r0 on. r9: where that is in our memory, T = 1. T = 0: it is
! somewhere else. What the group before has changed (its r9 is on the stack then) is told to video.c. r0, r1 change
	.align 5
	.global _jit_video
_jit_video:
	mov.l	@r15,r1
	tst	r1,r1
	bf	2f
1:	tst	#3,r0
	bf	3f
	mov	r0,r9
	mov.w	c_vmask2,r1
	shlr16	r9
	and	r1,r9
	mov.w	c_vdp22,r1
	cmp/eq	r1,r9
	bf	4f
	mov.l	c_vlast,r1
	not	r11,r9
	shlr	r9
	and	r9,r0                ! the memory is there twice
	cmp/hs	r0,r1
	mov.l	c_vram2,r9
	mov.l	@r9,r9
	rts
	add	r0,r9
2:	sts.l	pr,@-r15
	mov.l	r2,@-r15
	mov.l	r3,@-r15
	mov.l	r0,@-r15
	bsr	video_changed
	nop
	mov.l	@r15+,r0
	mov.l	@r15+,r3
	mov.l	@r15+,r2
	lds.l	@r15+,pr
	mov	#0,r1
	bra	1b
	mov.l	r1,@r15
3:	clrt
4:	rts
	nop
! the 32 bytes from r1 on have changed. r0..r3 change
video_changed:
	mov.l	c_vram2,r0
	mov.l	@r0,r0
	sub	r0,r1
	mov.l	c_vnow2,r0
	mov.w	@r0,r2
	mov.l	c_vdp2last,r0
	mov.w	r2,@r0
	mov	#1,r3
1:	mov.l	c_vtime2,r0
	mov	r1,r9
	shlr2	r9
	shlr2	r9
	shlr	r9
	add	r9,r9
	mov.w	r2,@(r0,r9)
	mov	r1,r9
	mov.l	c_vpage,r0
	shlr8	r9
	shlr2	r9
	shlr2	r9
	add	r9,r9
	mov.w	r2,@(r0,r9)
	dt	r3
	bt/s	1b
	add	#28,r1               ! the end can be in the next 32 bytes
	rts
	nop
c_vmask2:	.word	0xDFF8
c_vdp22:	.word	0x05E0
	.align 2
c_vlast:	.long	0x7FFE0
c_vram2:	.long	_Vdp2Ram
c_vtime2:	.long	_vdp2_time
c_vnow2:	.long	_video_now
c_vdp2last:	.long	_vdp2_last
c_vpage:	.long	_vdp2_page

! the divider of the SH7604, as jit_rl and jit_wl
	.align 5
	.global _jit_div_r
_jit_div_r:
	mov.l	c_div0,r1
	sub	r1,r0
	mov	#64,r1
	cmp/hs	r1,r0
	bt	9f
	and	#0x1C,r0
	cmp/eq	#4,r0
	bf	1f
	mov	#0x14,r0
1:	mov.l	c_dvsr0,r1
	add	r14,r1
	rts
	mov.l	@(r0,r1),r0
9:	mov.l	c_div0,r1
	bra	_jit_rl
	add	r1,r0
	.align 2
c_div0:	.long	-0x100 - 0x06000000
c_dvsr0:	.long	J_DVSR

	.align 5
	.global _jit_div_w
_jit_div_w:
	mov.l	c_div,r1
	sub	r1,r0
	mov	#64,r1
	cmp/hs	r1,r0
	bt	9f
	and	#0x1C,r0
	tst	#4,r0
	bf	2f
	tst	#8,r0
	bf	9f
	mov.l	c_dvsr,r1
	add	r14,r1
	add	r0,r1
	mov.l	@r15+,r0
	rts
	mov.l	r0,@r1
2:	tst	#8,r0
	bt	3f
9:	mov.l	c_div,r1
	bra	_jit_wl
	add	r1,r0
	.align 2
c_div:	.long	-0x100 - 0x06000000
c_dvsr:	.long	J_DVSR
	.global _jit_div_go          ! r0: 4 or 0x14, on the stack what is written there
_jit_div_go:
3:	mov.l	r2,@-r15             ! a division. The FPU does the usual ones, sign and all: a dividend of up to 48 bits is exact in it
	mov.l	r3,@-r15
	sts.l	macl,@-r15
	mov.l	c_dvsr2,r3
	add	r14,r3
	mov.l	@(12,r15),r1
	cmp/eq	#4,r0
	bt/s	6f
	mov.l	@r3,r2
	mov.l	@(16,r3),r0          ! 64 bits by 32
	mov.l	c_2p32,r3
	lds	r3,fpul
	fsts	fpul,fr6
	exts.w	r0,r3
	cmp/eq	r3,r0
	bf/s	5f
	fldi0	fr7
	lds	r2,fpul
	mov.l	c_double,r2
	sts	fpscr,r3
	or	r3,r2
	lds	r2,fpscr
	float	fpul,dr2
	sts	fpul,r2
	cmp/pz	r1                   ! the lower half is taken with a sign
	bt/s	1f
	lds	r0,fpul
	add	#1,r0
	lds	r0,fpul
	add	#-1,r0
1:	float	fpul,dr4
	fmul	dr6,dr4
	lds	r1,fpul
	float	fpul,dr0
	fadd	dr4,dr0
	fdiv	dr2,dr0
	ftrc	dr0,fpul
	lds	r3,fpscr
	sts	fpul,r3
	lds	r0,fpul
	mov	r3,r0
	addv	r0,r0                ! too big, or by 0?
	bt/s	5f
	mul.l	r2,r3
	sts	macl,r0
	sub	r0,r1
	tst	r1,r1                ! has it been rounded up to the next one? Then the rest has the wrong sign
	bt/s	4f
	sts	fpul,r0
	xor	r1,r0
	shll	r0
	bt	5f
4:	mov.l	c_dvsr2,r2
	lds.l	@r15+,macl
	add	r14,r2
	mov.l	r1,@(16,r2)
	mov.l	r3,@(20,r2)
	mov.l	r1,@(24,r2)
	mov.l	r3,@(28,r2)
	mov.l	@r15+,r3
	mov.l	@r15+,r2
	rts
	add	#4,r15
5:	lds.l	@r15+,macl
	mov	#0x14,r0
	mov.l	@r15+,r3
	bra	10f
	mov.l	@r15+,r2
6:	lds	r2,fpul              ! 32 by 32
	mov.l	c_double,r2
	sts	fpscr,r3
	or	r3,r2
	lds	r2,fpscr
	float	fpul,dr2
	sts	fpul,r2
	lds	r1,fpul
	float	fpul,dr0
	fdiv	dr2,dr0
	ftrc	dr0,fpul
	lds	r3,fpscr
	sts	fpul,r3
	mov	r3,r0
	addv	r0,r0
	bt/s	7f
	mul.l	r2,r3
	mov	r1,r2
	sts	macl,r0
	sub	r0,r1
	tst	r1,r1
	bt/s	4b
	xor	r1,r2
	shll	r2
	bf	4b
7:	lds.l	@r15+,macl
	mov	#4,r0
	mov.l	@r15+,r3
	mov.l	@r15+,r2
10:	mov.l	r0,@-r15             ! the others, with a result that fits
	mov.l	r2,@-r15
	mov.l	r3,@-r15
	mov.l	r4,@-r15
	mov.l	r5,@-r15
	stc.l	sr,@-r15
	mov.l	c_dvsr2,r3
	add	r14,r3
	mov.l	@r3,r2
	mov.l	@(24,r15),r1
	cmp/eq	#4,r0
	bf/s	1f
	mov.l	@(16,r3),r0
	mov	r1,r0                ! 32 bits by 32
	shll	r0
	subc	r0,r0
1:	mov	r0,r5
	mov	r0,r4
	xor	r2,r4
	cmp/pz	r0
	bt	1f
	clrt
	negc	r1,r1
	negc	r0,r0
1:	cmp/pz	r2
	bt	1f
	neg	r2,r2
1:	cmp/hs	r2,r0
	bt	8f
	cmp/pz	r2
	bf	8f
	mov	r1,r3                ! 31 bits at most in the result?
	shll	r3
	mov	r0,r3
	rotcl	r3
	cmp/hs	r2,r3
	bt	8f
	mov.l	c_big,r3             ! the FPU divides, with 53 bits. The rest shows whether the last one is right
	cmp/hs	r3,r2
	bt	7f
	mov.l	c_2p32,r3
	lds	r3,fpul
	fsts	fpul,fr4
	fldi0	fr5
	sts.l	macl,@-r15
	sts	fpscr,r3
	mov.l	r4,@-r15
	mov.l	c_double,r4
	or	r3,r4
	lds	r4,fpscr
	lds	r2,fpul
	float	fpul,dr2
	lds	r1,fpul
	float	fpul,dr0
	mov	r0,r4
	shll	r1                   ! the lower half has been taken with a sign
	bf/s	1f
	rotcr	r1
	add	#1,r4
1:	tst	r4,r4
	bt	1f
	lds	r4,fpul
	float	fpul,dr6
	fmul	dr4,dr6
	fadd	dr6,dr0
1:	fdiv	dr2,dr0
	ftrc	dr0,fpul
	lds	r3,fpscr
	sts	fpul,r3
	mul.l	r2,r3
	mov.l	@r15+,r4
	mov	r1,r0
	sts	macl,r1
	sub	r1,r0
	lds.l	@r15+,macl
	cmp/pz	r0
	bt/s	2f
	mov	r3,r1
	add	#-1,r1
	bra	1f
	add	r2,r0
2:	cmp/hs	r2,r0
	bf	1f
	add	#1,r1
	bra	1f
	sub	r2,r0
	.align 2
c_big:	.long	0x40000000
c_2p32:	.long	0x41F00000
c_double:	.long	0x80000
7:	div0u
	.rept	32
	rotcl	r1
	div1	r2,r0
	.endr
	rotcl	r1
	mov	r1,r3                ! the last step went too far?
	shlr	r3
	bt	1f
	add	r2,r0
1:	mov.l	c_dvsr2,r3
	add	r14,r3
	cmp/pz	r4
	bt	1f
	neg	r1,r1
1:	cmp/pz	r5
	bt	1f
	neg	r0,r0
1:	mov.l	r0,@(16,r3)
	mov.l	r1,@(20,r3)
	mov.l	r0,@(24,r3)
	mov.l	r1,@(28,r3)
	ldc.l	@r15+,sr
	mov.l	@r15+,r5
	mov.l	@r15+,r4
	mov.l	@r15+,r3
	mov.l	@r15+,r2
	rts
	add	#8,r15
8:	ldc.l	@r15+,sr
	mov.l	@r15+,r5
	mov.l	@r15+,r4
	mov.l	@r15+,r3
	mov.l	@r15+,r2
	bra	9b
	mov.l	@r15+,r0

! the timer's flags, as jit_rb
	.align 5
	.global _jit_frt_r
_jit_frt_r:
	mov.l	c_frt,r1
	sub	r1,r0
	mov	#2,r1
	cmp/hs	r1,r0
	bt	9f
	mov.l	c_tier,r1
	add	r14,r1
	rts
	mov.b	@(r0,r1),r0
9:	mov.l	c_frt,r1
	bra	_jit_rb
	add	r1,r0
	.align 2
c_frt:	.long	-0x1F0 - 0x06000000
c_tier:	.long	J_TIER
c_dvsr2:	.long	J_DVSR

! host address for a base register: r9, and T = 1 when it is in RAM.  r1: 1 when it is for writing
	.align 5
	.global _jit_ptr
_jit_ptr:
	tst	r11,r0                  ! high work RAM
	bf	4f
	tst	r1,r1
	mov	r0,r9
	bt	7f                      ! to read it does not matter what is there
	mov.l	c_near,r1
	shlr2	r0
	shlr2	r0
	shlr	r0
	mov.b	@(r0,r1),r1
	tst	r1,r1
	bf	6f
	rts
	add	r12,r9
7:	rts
	add	r12,r9
4:	tst	r1,r1                   ! to read in low work RAM: the tables of Gekitotsu Koshien, 2200 times in a picture
	bf	5f
	sub	r10,r0
	mov	r0,r9
	mov	#-20,r1
	shld	r1,r9
	mov.w	c_not200,r1
	and	r1,r9
	mov	#2,r1
	cmp/eq	r1,r9
	bf/s	3f
	mov	#0,r1
	mov.l	c_low,r9
	mov.l	c_meg,r1
	mov.l	@r9,r9
	and	r1,r0
	add	r0,r9
	rts
	cmp/eq	r0,r0
6:	mov	r9,r0
	mov	#1,r1
5:	sub	r10,r0
3:	SAVE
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
c_near:	.long	_jit_near
c_low:	.long	_LowWram
c_meg:	.long	0xFFFFF
c_not200:
	.word	0xFDFF
	.align 2

! a counter in memory: r0 its address, r9 how, the number of rounds has been pushed and stays there
	.align 5
	.global _jit_count
_jit_count:
	mov.l	@r15,r1
	SAVE
	mov	r0,r4
	mov	r1,r5
	mov.l	1f,r1
	jsr	@r1
	mov	r9,r6
	RESTORE
	rts
	mov.l	@r15+,r2
	.align 2
1:	.long	_jit_c_count
