! The recompiler for GPU and DSP: entrance, exits and the ways to memory. See rjit.h. (c) 2026 Pascal Papara, GPL v3 or later.
#include "rjit.h"
#ifdef __linux__
#define S(x) x
#else
#define S(x) _##x
#endif
	.text
	.align 5
! void rj_enter(Risc *p, void *code)
	.global S(rj_enter)
S(rj_enter):
	mov.l r8,@-r15
	mov.l r9,@-r15
	mov.l r10,@-r15
	mov.l r11,@-r15
	mov.l r12,@-r15
	mov.l r13,@-r15
	mov.l r14,@-r15
	sts.l pr,@-r15
	mov r4,r8
	mov.w 1f,r0
	mov r4,r13
	add r0,r8
	mov.l @(RJ_BANK,r8),r1
	shll2 r1
	add r1,r13
	mov r13,r14
	add #64,r14
	mov.l 2f,r9
	mov.l 3f,r10
	mov.l @r10,r10
	jmp @r5
	mov.l @r8,r11
1:	.word RJ_LEFT
	.align 2
2:	.long 0xFFE00003
3:	.long S(jag_ram)

! r0: the entry in the table of the place where it goes on, that is empty. The place follows from it.
	.global S(rj_miss)
	.global S(rj_leave)
S(rj_miss):
S(rj_leave):
	mov.l 4f,r3
	mov.l @(4,r3),r2            ! the table for this processor and bank
	mov.l @r3,r3                ! its base
	sub r2,r0
	shlr r0
	mov.w 5f,r2
	and r2,r0
	add r3,r0
	mov.l r0,@(RJ_PC,r8)
	.global S(rj_out)
S(rj_out):
	mov.l r11,@r8
	.global S(rj_out2)
S(rj_out2):
	lds.l @r15+,pr
	mov.l @r15+,r14
	mov.l @r15+,r13
	mov.l @r15+,r12
	mov.l @r15+,r11
	mov.l @r15+,r10
	mov.l @r15+,r9
	rts
	mov.l @r15+,r8
5:	.word 0x1FFE
	.align 2
4:	.long S(rj_now)

! a guess was wrong; p->pc is already right
	.align 2
	.global S(rj_deopt)
S(rj_deopt):
	mov.l 1f,r1
	mov #1,r2
	bra S(rj_out)
	mov.l r2,@r1
	.align 2
1:	.long S(rj_failed)

! p->pc is right: is this the loop that waits?
	.align 2
	.global S(rj_ask)
S(rj_ask):
	mov.l 1f,r1
	mov #2,r2
	bra S(rj_out)
	mov.l r2,@r1
	.align 2
1:	.long S(rj_failed)

! a loop that waits, r0 as above
	.global S(rj_wait)
S(rj_wait):
	mov #1,r1
	mov.l 1f,r2
	mov.l @r2,r2                ! where idle lies; spare follows
	mov.l r1,@r2
	cmp/pl r11
	bf S(rj_leave)
	mov.l r11,@(4,r2)
	bra S(rj_leave)
	mov #0,r11
	.align 2
1:	.long S(rj_idle)

! p->pc: on to wherever that is
	.align 2
	.global S(rj_go)
S(rj_go):
	cmp/pl r11
	bf S(rj_out)
	mov.l 1f,r3
	mov.l @(RJ_PC,r8),r0
	mov.l @r3,r1                ! base
	mov.l @(4,r3),r2            ! table
	sub r1,r0
	mov.l @(8,r3),r1            ! mask
	cmp/hi r1,r0
	bt S(rj_out)
	shll r0
	add r2,r0
	mov.l @r0,r3
	jmp @r3
	nop
	.align 2
1:	.long S(rj_now)

! ---- memory. Loads: r0 address, r0 value. Stores: r0 address, r1 value. They keep r4..r14
.macro SAVE
	mov.l r4,@-r15
	mov.l r5,@-r15
	mov.l r6,@-r15
	mov.l r7,@-r15
	sts.l pr,@-r15
	mov.l r11,@r8
.endm
.macro LOCAL size, slow
	mov.l 90f,r2
	mov r0,r1
	mov.w 92f,r3
	sub r2,r1
	cmp/hi r3,r1
	bt/s \slow
	mov #\size,r3
.endm
.macro LOCALLOAD size
	LOCAL \size, 80f
	mov.l 91f,r0
	mov #-4,r2
	and r2,r1
	mov.l @(r0,r1),r0
	rts
	swap.w r0,r0
.endm
.macro HELPERS n, base, mask, ram, p
	.align 5
	.global S(rj_ld32_\n)
S(rj_ld32_\n):
	tst r9,r0
	bf 1f
	mov.l @(r0,r10),r0
	add #-COST_LOAD,r11
	rts
	swap.w r0,r0
1:	LOCALLOAD 4
	.align 2
	.global S(rj_ld16_\n)
S(rj_ld16_\n):
	mov.l 93f,r2
	tst r2,r0
	bf 1f
	mov #-2,r2
	and r2,r0
	mov.w @(r0,r10),r0
	add #-COST_LOAD,r11
	rts
	extu.w r0,r0
1:	LOCALLOAD 2
	.align 2
	.global S(rj_ld8_\n)
S(rj_ld8_\n):
	mov.l 93f,r2
	tst r2,r0
	bf 1f
	xor #1,r0
	mov.b @(r0,r10),r0
	add #-COST_LOAD,r11
	rts
	extu.b r0,r0
1:	LOCALLOAD 1
	.align 2
92:	.word \mask
	.align 2
90:	.long \base
91:	.long S(\ram)
93:	.long 0xFFE00000
80:	SAVE                        ! the slow way: r3 bytes
	mov.l 94f,r4
	mov r3,r6
	mov.l 95f,r3
	jsr @r3
	mov r0,r5
	bra S(rj_back)
	nop
	.align 2
94:	.long S(\p)
95:	.long S(rj_c_load)

	! hidata and r0 from the eight bytes at r0
	.align 2
	.global S(rj_ldp_\n)
S(rj_ldp_\n):
	mov.l 93f,r2
	mov #-8,r1
	tst r2,r0
	and r1,r0
	bf 1f
	add r10,r0
	mov.l @r0,r1
	swap.w r1,r1
	mov.l r1,@(RJ_HI,r8)
	mov.l @(4,r0),r0
	add #-COST_LOAD,r11
	rts
	swap.w r0,r0
1:	bra 80b
	mov #8,r3

	.align 2
	.global S(rj_st32_\n)
S(rj_st32_\n):
	tst r9,r0
	bf 1f
	swap.w r1,r1
	mov.l r1,@(r0,r10)
2:	mov.l 96f,r2
	mov r0,r1
	shlr8 r0
	mov.b @(r0,r2),r3
	add #-COST_STORE,r11
	tst r3,r3
	bf 3f
	rts
	nop
3:	SAVE                        ! a program of the 68000 may stand there
	mov r1,r4
	mov #4,r5
	mov.l 98f,r3
	jsr @r3
	nop
	bra S(rj_back)
	nop
1:	mov.l 90f,r2
	mov r0,r3
	sub r2,r3
	mov.w 92f,r2
	cmp/hi r2,r3
	bt 6f
	mov #-4,r2
	and r2,r3
	mov r3,r0
	shlr2 r0
	mov.l 99f,r2
	mov.b @(r0,r2),r2           ! translated code there?
	mov r3,r0
	tst r2,r2
	bf 4f
	mov.l 91f,r2
	swap.w r1,r1
	rts
	mov.l r1,@(r0,r2)
4:	mov.l 90f,r2
	add r2,r0
	bra 81f
	mov #4,r2
.ifc \n,g
6:	mov.l 97f,r3                ! registers of the blitter but the one that starts it, without the double names for colours and depths
	mov r0,r2
	sub r3,r2
	mov #0x7C,r3
	cmp/hs r3,r2
	bt 7f
	mov r0,r3
	tst #3,r0
	bf 8f
	mov r2,r0
	cmp/eq #0x38,r0
	bt 8f
	add #-0x40,r0
	cmp/pz r0
	bf 5f
	mov #0x30,r3
	cmp/hs r3,r0
	bt 5f
	xor #4,r0
5:	add #0x40,r0
	mov.l 89f,r3
	add #-COST_STORE,r11
	rts
	mov.l r1,@(r0,r3)
8:	mov r3,r0
	bra 81f
	mov #4,r2
7:	mov.l 88f,r3                ! the colours beside the picture, F00058
	cmp/eq r3,r0
	bf 7f
	mov.l 87f,r3
	swap.w r1,r1
	add #-COST_STORE,r11
	rts
	mov.l r1,@r3
7:	mov.l 86f,r3                ! the two registers of the sound
	mov r0,r2
	sub r3,r2
	mov #-5,r3
	tst r3,r2
	bf/s 81f
	mov #4,r2
	mov.l 86f,r3
	sub r3,r0
	mov.l 85f,r3
	add #-COST_STORE,r11
	rts
	mov.w r1,@(r0,r3)
	.align 2
97:	.long 0xF02200
89:	.long S(blreg)
88:	.long 0xF00058
87:	.long S(tom)+0x58
86:	.long 0xF1A148
85:	.long S(jer)+0xA14A
.else
6:	mov.l 97f,r3                ! the two registers of the sound, twice for every sample
	mov r0,r2
	sub r3,r2
	mov #-5,r3
	tst r3,r2
	bf/s 81f
	mov #4,r2
	mov.l 97f,r3
	sub r3,r0
	mov.l 89f,r3
	add #-COST_STORE,r11
	rts
	mov.w r1,@(r0,r3)
	.align 2
97:	.long 0xF1A148
89:	.long S(jer)+0xA14A
.endif
	.align 2
	.global S(rj_st16_\n)
S(rj_st16_\n):
	mov.l 93f,r2
	tst r2,r0
	bf 5f
	mov #-2,r2
	and r2,r0
	bra 2b
	mov.w r1,@(r0,r10)
5:	bra 81f
	mov #2,r2
	.align 2
	.global S(rj_st8_\n)
S(rj_st8_\n):
	mov.l 93f,r2
	tst r2,r0
	bf 5f
	xor #1,r0
	bra 2b
	mov.b r1,@(r0,r10)
5:	bra 81f
	mov #1,r2
	.align 2
92:	.word \mask
	.align 2
90:	.long \base
91:	.long S(\ram)
93:	.long 0xFFE00000
96:	.long S(cpu_code)
98:	.long S(cpu_code_changed)
99:	.long S(rj_words_\n)
	.global S(rj_stp_\n)
S(rj_stp_\n):                 ! hidata and r1
	mov #8,r2
81:	SAVE                        ! the slow way: r2 bytes; what is stored may send us elsewhere
	mov r1,r6
	mov r2,r7
	mov.l 94f,r4
	mov.l @r15,r1
	mov.l 95f,r3
	mov.l 93f,r2
	mov.l r1,@r2
	jsr @r3
	mov r0,r5
	add #4,r15
	bra S(rj_back)
	mov.l r0,@-r15
	.align 2
93:	.long S(rj_ret)
94:	.long S(\p)
95:	.long S(rj_c_store)
.endm
	HELPERS g, 0xF03000, 0xFFF, gpu_ram, gpu
	HELPERS d, 0xF1B000, 0x1FFF, dsp_ram, dsp

	.align 2
	.global S(rj_back)
S(rj_back):
	lds.l @r15+,pr
	mov.l @r15+,r7
	mov.l @r15+,r6
	mov.l @r15+,r5
	mov.l @r15+,r4
	rts
	mov.l @r8,r11

! r0 = r0 / r1 as the Jaguar does it, whole or 16.16; what remains, not put right, goes to p->remain
	.align 5
	.global S(rj_divide)
S(rj_divide):
	mov.l @(RJ_DIVC,r8),r2
	shlr r2
	bt/s 1f
	mov #0,r3
	tst r1,r1
	bt 9f
2:	div0u
	.rept 32
	rotcl r0
	div1 r1,r3
	.endr
	rotcl r0
	rts
	mov.l r3,@(RJ_REMAIN,r8)
1:	mov r0,r3
	shlr16 r3
	cmp/hs r1,r3
	bf/s 2b
	shll16 r0
	shlr16 r0
	mov r3,r2
	shll16 r2
	or r2,r0
9:	SAVE
	mov r8,r4
	mov.w 7f,r2
	sub r2,r4
	mov r1,r6
	mov.l 8f,r3
	jsr @r3
	mov r0,r5
	bra S(rj_back)
	nop
7:	.word RJ_LEFT
	.align 2
8:	.long S(rj_c_divide)

! void rj_c_do(u32 op): the interpreter does one
	.align 2
	.global S(rj_do_g)
	.global S(rj_do_d)
S(rj_do_g):
	SAVE
	mov.l 1f,r4
	mov.l 3f,r3
	jsr @r3
	mov r0,r5
	bra S(rj_back)
	nop
S(rj_do_d):
	SAVE
	mov.l 2f,r4
	mov.l 3f,r3
	jsr @r3
	mov r0,r5
	bra S(rj_back)
	nop
	.align 2
1:	.long S(gpu)
2:	.long S(dsp)
3:	.long S(rj_c_do)
