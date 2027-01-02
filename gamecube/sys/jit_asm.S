/* Ways into translated code, out of it, from block to block, and helpers, see jit.c. (c) 2027 Pascal Papara. GPL v3 or later.
 * In translated code: r14 = cpu, r13 = cpu + 64, GBR = cpu + G_BASE, r12 = instructions left, r3 = J_SHIFT << 24, r4-r11 and fr4-fr15
 * belong to the program; r0, r1, r2, fr0-fr3 are for anything. */
#include "jit.h"
#ifdef __linux__
#define S(x) x
#define C_MODE 8
#else
#define S(x) _##x
#define C_MODE 4
#endif
#define TO_C mov #C_MODE,r1; shll16 r1; lds r1,fpscr
#define TO_JIT mov #4,r1; shll16 r1; lds r1,fpscr
#define TO_DOUBLE mov #12,r1; shll16 r1; lds r1,fpscr
#define G_OF(x) @(x,gbr)
	.text
	.align 5
	.globl S(jit_enter), S(jit_leave), S(jit_unlinked), S(jit_jump), S(jit_back), S(jit_interp), S(jit_retag), S(jit_step1), S(jit_msr)
	.globl S(jit_get), S(jit_put), S(jit_put1), S(jit_put2), S(jit_put4), S(jit_line), S(jit_fifo4), S(jit_fifo2), S(jit_fifo1), S(jit_fifo_row), S(jit_divs), S(jit_divu), S(jit_clz), S(jit_mfcr), S(jit_time), S(jit_sraw), S(jit_fit1), S(jit_fault_entry), S(jit_try)

S(jit_enter):               /* r4: code */
	mov.l r8,@-r15
	mov.l r9,@-r15
	mov.l r10,@-r15
	mov.l r11,@-r15
	mov.l r12,@-r15
	mov.l r13,@-r15
	mov.l r14,@-r15
	sts.l pr,@-r15
	fmov.s fr12,@-r15
	fmov.s fr13,@-r15
	fmov.s fr14,@-r15
	fmov.s fr15,@-r15
	stc gbr,r0
	mov.l a_gbr,r1
	mov.l r0,@r1            /* C may have a use for it */
	TO_JIT
	mov.l a_cpu,r14
	mov r14,r13
	mov.l a_base,r0
	ldc r0,gbr
	add #64,r13
	mov.l G_OF(G_LEFT),r0
	mov r0,r12
	mov #J_SHIFT-256,r3
	shll16 r3
	jmp @r4
	shll8 r3

/* r0: where the program goes on; the rest is done in C */
S(jit_leave):
	mov.l r0,G_OF(G_PC)
	mov r12,r0
	mov.l r0,G_OF(G_LEFT)
out:
	mov.l a_gbr,r1
	mov.l @r1,r0
	ldc r0,gbr
	TO_C
	fmov.s @r15+,fr15
	fmov.s @r15+,fr14
	fmov.s @r15+,fr13
	fmov.s @r15+,fr12
	lds.l @r15+,pr
	mov.l @r15+,r14
	mov.l @r15+,r13
	mov.l @r15+,r12
	mov.l @r15+,r11
	mov.l @r15+,r10
	mov.l @r15+,r9
	rts
	mov.l @r15+,r8

/* To a function in C, with what has to be around it, for places where nothing of the program is in registers */
#define CALL_C(f) \
	mov r12,r0; mov.l r0,G_OF(G_LEFT); mov.l a_gbr,r1; mov.l @r1,r0; ldc r0,gbr; TO_C; mov.l f,r1; jsr @r1; nop; \
	mov.l a_base,r1; ldc r1,gbr; TO_JIT; mov r0,r1; mov.l G_OF(G_LEFT),r0; mov r0,r12; mov #J_SHIFT-256,r3; shll16 r3; shll8 r3

/* r0: this instruction is interpreted, then it goes on wherever that is */
S(jit_interp):
	mov.l r0,G_OF(G_PC)
	CALL_C(a_one)
	bra find
	nop
/* r0: the program has changed its state of the processor, and goes on here */
S(jit_msr):
	mov.l r0,G_OF(G_PC)
	CALL_C(a_state)
	bra find
	nop
/* r0: the place of a block whose registers of the FPU are not of the kind it was made for */
S(jit_retag):
	mov.l r0,G_OF(G_PC)
	CALL_C(a_fit)
	bra go
	nop

/* r0: an exit that is not joined yet: two words, where it jumps to and the address in the program */
S(jit_unlinked):
	mov r0,r4
	mov.l @(4,r0),r0
	mov.l r0,G_OF(G_PC)
	CALL_C(a_link)
go:	tst r1,r1
	bt out
	jmp @r1
	nop

/* r0: a jump to anywhere, r1: the place that remembers where it went the last time */
S(jit_back):
	mov.l r0,@-r15
	mov r1,r4
	mov r0,r5
	CALL_C(a_learn)
	mov.l @r15+,r0
/* r0: a jump to anywhere */
S(jit_jump):				/* nothing is in the registers of the program any more: r4 is free */
	mov.l a_table,r2
	mov r0,r1
	mov.l a_mask,r4
	shll r1
	mov.l @r2,r2
	and r4,r1
	add r2,r1
	mov.l @r1+,r4
	cmp/eq r0,r4
	bf miss
	mov.l @r1,r1
	jmp @r1
	nop
miss:
	mov.l r0,G_OF(G_PC)
find:
	CALL_C(a_find)
	bra go
	nop
	.align 2
a_gbr:	.long jit_gbr
a_cpu:	.long S(cpu)
a_base:	.long S(cpu)+G_BASE
a_link:	.long S(jit_link)
a_find:	.long S(jit_find)
a_one:	.long S(jit_one)
a_fit:	.long S(jit_fit)
a_learn: .long S(jit_learn)
a_state: .long S(jit_state)
a_table: .long S(jit_table)
a_mask:	.long ((1<<J_HASH)-1)<<3

/* Within a block: r0: address of one instruction that is interpreted. The block has nothing in registers */
S(jit_step1):
	sts.l pr,@-r15
	mov.l r0,G_OF(G_PC)
	mov r12,r0
	mov.l r0,G_OF(G_LEFT)
	mov.l b_gbr,r1
	mov.l @r1,r0
	ldc r0,gbr
	TO_C
	mov.l b_one,r1
	jsr @r1
	nop
back_in:
	mov.l b_base,r1
	ldc r1,gbr
	TO_JIT
	mov.l G_OF(G_LEFT),r0
	mov r0,r12
	mov #J_SHIFT-256,r3
	shll16 r3
	lds.l @r15+,pr
	rts
	shll8 r3
	.align 2
b_gbr:	.long jit_gbr
b_base:	.long S(cpu)+G_BASE
b_one:	.long S(jit_one)

/* at the beginning of a block. r1: a function of ours that may take the place of one of the program; r0: it did */
S(jit_try):
	sts.l pr,@-r15
	mov r12,r0
	mov.l r0,G_OF(G_LEFT)
	mov r1,r2
	mov.l n_gbr,r1
	mov.l @r1,r0
	ldc r0,gbr
	TO_C
	jsr @r2
	nop
	mov.l n_base,r1
	ldc r1,gbr
	TO_JIT
	mov r0,r1
	mov.l G_OF(G_LEFT),r0
	mov r0,r12
	mov r1,r0
	mov #J_SHIFT-256,r3
	shll16 r3
	lds.l @r15+,pr
	rts
	shll8 r3
	.align 2
n_gbr:	.long jit_gbr
n_base:	.long S(cpu)+G_BASE

/* Accesses that are done in C while the block has its registers: only r0, r1, r2 and fr0-fr3 change */
#define KEEP \
	sts.l pr,@-r15; mov.l r4,@-r15; mov.l r5,@-r15; mov.l r6,@-r15; mov.l r7,@-r15; mov #0,r2; \
	fmov.s fr4,@-r15; fmov.s fr5,@-r15; fmov.s fr6,@-r15; fmov.s fr7,@-r15; fmov.s fr8,@-r15; fmov.s fr9,@-r15; fmov.s fr10,@-r15; fmov.s fr11,@-r15
#define KEPT \
	fmov.s @r15+,fr11; fmov.s @r15+,fr10; fmov.s @r15+,fr9; fmov.s @r15+,fr8; fmov.s @r15+,fr7; fmov.s @r15+,fr6; fmov.s @r15+,fr5; fmov.s @r15+,fr4; \
	mov.l @r15+,r7; mov.l @r15+,r6; mov.l @r15+,r5; mov.l @r15+,r4; lds.l @r15+,pr
#define OUT_IN(f) \
	mov r12,r0; mov.l r0,G_OF(G_LEFT); mov.l c_gbr,r1; mov.l @r1,r0; ldc r0,gbr; TO_C; mov.l f,r1; jsr @r1; nop; \
	mov.l c_base,r1; ldc r1,gbr; TO_JIT; mov r0,r1; mov.l G_OF(G_LEFT),r0; mov r0,r12; mov r1,r0; mov #J_SHIFT-256,r3; shll16 r3; shll8 r3
/* r0 = what is at r0, r1: 1, 2, 4 bytes */
S(jit_get):
	KEEP
	mov r0,r4
	mov r1,r5
	OUT_IN(c_read)
	KEPT
	rts
	nop
/* r0 = the time, r0: the upper half? */
S(jit_time):
	KEEP
	mov r0,r4
	OUT_IN(c_time)
	KEPT
	rts
	nop
/* r1 to r0; r2: 1, 2, 4 bytes */
S(jit_put1):
	bra S(jit_put)
	mov #1,r2
S(jit_put2):
	bra S(jit_put)
	mov #2,r2
S(jit_put4):
	mov #4,r2
S(jit_put):
	sts.l pr,@-r15; mov.l r4,@-r15; mov.l r5,@-r15; mov.l r6,@-r15; mov.l r7,@-r15
	fmov.s fr4,@-r15; fmov.s fr5,@-r15; fmov.s fr6,@-r15; fmov.s fr7,@-r15; fmov.s fr8,@-r15; fmov.s fr9,@-r15; fmov.s fr10,@-r15; fmov.s fr11,@-r15
	mov r0,r4
	mov r1,r5
	mov r2,r6
	OUT_IN(c_write)
	KEPT
	rts
	nop
/* r1: what to do with 32 bytes at r0: 0 written out, 1 zeros, 2 new program */
S(jit_line):
	tst r1,r1               /* written out of the cache: as tex_flushed() does it */
	bf 1f
	shll2 r0
	shlr8 r0
	shlr2 r0
	shlr2 r0
	mov.w w_kb,r1
	cmp/hs r1,r0
	bt 2f
	mov.l c_lines,r1
	shll r0
	mov.l c_gen,r2
	mov.l @r2,r2
	rts
	mov.w r2,@(r0,r1)
2:	rts
	nop
w_kb:	.short 24576
	.align 2
c_lines: .long S(tex_lines)
c_gen:	.long S(tex_gen)
1:	KEEP
	mov r0,r4
	mov r1,r5
	OUT_IN(c_line)
	KEPT
	rts
	nop
/* To the graphics chip: r0, 4, 2 or 1 bytes. The words in the buffer are in our order, so a word in an odd place is put together
 * of two. r1, r2 change */
	.align 2
S(jit_fifo4):              /* the usual case: linked, not full, a place for a whole word */
	mov.l f_state,r1
	mov.l @r1,r2
	add #4,r2
	mov.l @(4,r1),r1        /* 0 if it is not linked */
	cmp/ge r1,r2
	bt 7f
	mov.l f_state,r1
	mov.l r2,@r1
	mov.l f_four,r1
	add r2,r1
	shlr r2
	bt 5f
	shlr r2
	bt 6f
	rts
	mov.l r0,@r1
6:	add #4,r1               /* two bytes of the word are there: r1 was at n */
	mov.w r0,@r1
	shlr16 r0
	add #-6,r1
	rts
	mov.w r0,@r1
5:	shlr r2
	bt 4f
	add #6,r1               /* one: 2, 1, 0 and 7 */
	mov.b r0,@r1
	shlr8 r0
	add #-7,r1
	mov.w r0,@r1
	shlr16 r0
	rts
	mov.b r0,@(2,r1)
4:	add #2,r1               /* three: 0 and 7, 6, 5 */
	mov.b r0,@r1
	shlr8 r0
	add #1,r1
	mov.w r0,@r1
	shlr16 r0
	add #-6,r1
	rts
	mov.b r0,@r1
	.align 2
f_state: .long S(fifo_state)
f_four:	.long S(fifo)-4
7:
	mov.l c_linked,r1
	mov.l @r1,r1
	tst r1,r1
	bt fifo4_c
	mov.l c_fifo_n,r1
	mov.l r4,@-r15
	mov.l @r1,r2            /* so many bytes are there */
	mov r2,r4
	add #4,r4
	mov.l r4,@r1
	mov.l c_fifo,r1
	mov #3,r4
	and r2,r4
	add r2,r1
	sub r4,r1               /* the word */
	tst r4,r4
	bf 1f
	mov.l r0,@r1
	bra 2f
	mov.l @r15+,r4
1:	shll2 r4
	shll r4
	neg r4,r4               /* -8, -16, -24 */
	mov.l r5,@-r15
	mov r0,r5
	shld r4,r5
	mov.l r6,@-r15
	mov.l @r1,r6
	add #32,r4              /* 24, 16, 8: bits that are free in this word */
	neg r4,r4
	shld r4,r6
	neg r4,r4
	shld r4,r6
	or r5,r6
	mov.l r6,@r1
	shld r4,r0
	mov.l r0,@(4,r1)
	mov.l @r15+,r6
	mov.l @r15+,r5
	mov.l @r15+,r4
2:	mov.l c_most,r1
	cmp/ge r1,r2
	bt fifo_go
	rts
	nop
fifo4_c:
	mov r0,r1
	mov.l c_port,r0
	bra S(jit_put)
	mov #4,r2
fifo_go:                    /* it is full */
	KEEP
	OUT_IN(c_run)
	KEPT
	rts
	nop
row_slow:
	KEEP
	mov r0,r4
	mov r1,r5
	OUT_IN(c_row)
	KEPT
	rts
	nop
	.align 2
c_row:	.long S(jit_row_slow)
c_port:	.long 0xCC008000
c_gbr:	.long jit_gbr
c_base:	.long S(cpu)+G_BASE
c_read:	.long S(mem_read)
c_time:	.long S(jit_time_c)
c_write: .long S(mem_write)
c_line:	.long S(jit_line_c)
c_run:	.long S(gx_run)
c_linked: .long S(cp_linked)
c_fifo_n: .long S(fifo_state)
c_fifo:	.long S(fifo)
c_most:	.long 65536-64
S(jit_fifo2):
	mov.l g_state,r1
	mov.l @r1,r2
	add #2,r2
	mov.l @(4,r1),r1
	cmp/ge r1,r2
	bt 7f
	mov.l g_state,r1
	mov.l r2,@r1
	mov.l g_fifo,r1
	add r2,r1
	shlr r2
	bt 6f
	shlr r2
	bt 5f                   /* the upper half comes first, which is at + 2 */
	add #-4,r1
5:	rts
	mov.w r0,@r1
6:	shlr r2
	bt 4f
	mov.b r0,@(2,r1)        /* three bytes are there: 0 and 7 */
	shlr8 r0
	add #-5,r1
	rts
	mov.b r0,@r1
4:	add #-2,r1              /* one: 2, 1 */
	mov.b r0,@r1
	shlr8 r0
	rts
	mov.b r0,@(1,r1)
	.align 2
g_state: .long S(fifo_state)
g_fifo:	.long S(fifo)
7:
	mov.l d_linked,r1
	mov.l @r1,r1
	tst r1,r1
	bt 9f
	mov.l r4,@-r15
	mov.l d_fifo_n,r1
	mov.l @r1,r2
	mov r2,r4
	add #2,r4
	mov.l r4,@r1
	mov.l d_fifo,r1
	mov r2,r4
	shlr r4
	bf 1f
	mov r0,r4               /* an odd place: two bytes */
	mov.l r5,@-r15
	add r2,r1
	mov r1,r5
	mov #3,r2
	xor r2,r5
	shlr8 r4
	mov.b r4,@r5
	add #1,r1
	xor r2,r1
	mov.b r0,@r1
	mov.l @r15+,r5
	bra 2f
	mov.l @r15+,r4
1:	mov #2,r4
	xor r4,r2
	mov.l @r15+,r4
	add r2,r1
	mov.w r0,@r1
2:	mov.l d_fifo_n,r1       /* is it full? */
	mov.l @r1,r2
	mov.l d_most,r1
	cmp/ge r1,r2
	bt 3f
	rts
	nop
3:	mov.l d_go,r1
	jmp @r1
	nop
9:	mov r0,r1
	mov.l d_port,r0
	bra S(jit_put)
	mov #2,r2
S(jit_fifo1):
	mov.l h_state,r1
	mov.l @r1,r2
	add #1,r2
	mov.l @(4,r1),r1
	cmp/ge r1,r2
	bt 7f
	mov.l h_state,r1
	mov.l r2,@r1
	add #-1,r2
	lds r0,fpul
	mov #3,r0
	xor r0,r2
	mov.l h_fifo,r1
	add r2,r1
	sts fpul,r0
	rts
	mov.b r0,@r1
	.align 2
h_state: .long S(fifo_state)
h_fifo:	.long S(fifo)
7:
	mov.l d_linked,r1
	mov.l @r1,r1
	tst r1,r1
	bt 9f
	mov.l d_fifo_n,r1
	mov.l @r1,r2
	add #1,r2
	mov.l r2,@r1
	add #-1,r2
	mov.l r4,@-r15
	mov #3,r4
	xor r4,r2
	mov.l d_fifo,r1
	add r2,r1
	mov.l @r15+,r4
	bra 2b
	mov.b r0,@r1
9:	mov r0,r1
	mov.l d_port,r0
	bra S(jit_put)
	mov #1,r2
	.align 2
d_linked: .long S(cp_linked)
d_fifo_n: .long S(fifo_state)
d_fifo:	.long S(fifo)
d_port:	.long 0xCC008000
d_most:	.long 65536-64
d_go:	.long fifo_go

/* A row of numbers, which are in jit_row, to r0, probably the door of the graphics chip; r1: a Row, which begins with its size in bytes */
	.align 2
S(jit_fifo_row):
	mov.l r4,@-r15
	mov.l i_port,r2
	mov.l r5,@-r15
	cmp/eq r2,r0
	mov.l i_state,r4
	bf 8f
	mov.l @(4,r4),r5        /* 0 if it is not linked */
	mov.l @r4,r0            /* so much is there */
	mov.l @r1,r2
	add r0,r2
	cmp/ge r5,r2
	bt 7f
	mov.l r2,@r4
	mov.l i_fifo,r4
	mov r0,r5
	mov.l @r1,r1
	and #3,r0
	mov.l i_row,r2
	sub r0,r5
	add r5,r4               /* where the word is that is not full */
	add r2,r1               /* the end of what there is to copy */
	tst r0,r0
	bf 2f
1:	mov.l @r2+,r0
	cmp/hs r1,r2
	mov.l r0,@r4
	bf/s 1b
	add #4,r4
	mov.l @r15+,r5
	rts
	mov.l @r15+,r4
2:	shll2 r0                /* not in step: each word is put together of two */
	mov.l r6,@-r15
	shll r0
	mov.l r7,@-r15
	neg r0,r5               /* right by this */
	add #-32,r0
	mov.l @r4,r6
	shld r0,r6
	neg r0,r0               /* left by this */
	shld r0,r6
3:	mov.l @r2+,r7
	lds r7,fpul
	shld r5,r7
	or r7,r6
	mov.l r6,@r4
	sts fpul,r6
	cmp/hs r1,r2
	shld r0,r6
	bf/s 3b
	add #4,r4
	mov.l r6,@r4
	mov.l @r15+,r7
	mov.l @r15+,r6
	mov.l @r15+,r5
	rts
	mov.l @r15+,r4
7:	mov.l i_port,r0
8:	mov.l @r15+,r5
	mov.l i_go,r2
	jmp @r2
	mov.l @r15+,r4
	.align 2
i_port:	.long 0xCC008000
i_state: .long S(fifo_state)
i_fifo:	.long S(fifo)
i_row:	.long S(jit_row)
i_go:	.long row_slow

/* r0 = r0 / r1, by the FPU, which has all 32 bits in a double */
S(jit_divs):
	tst r1,r1
	bt 8f
	lds r0,fpul
	mov r1,r2
	TO_DOUBLE
	float fpul,dr0
	lds r2,fpul
	float fpul,dr2
	fdiv dr2,dr0
	ftrc dr0,fpul
	TO_JIT
	rts
	sts fpul,r0
8:	shll r0
	rts
	subc r0,r0
S(jit_divu):
	tst r1,r1
	bt 7f
	mov r0,r2
	or r1,r2
	cmp/pz r2
	bt S(jit_divs)          /* none has the upper bit */
	cmp/hs r1,r0
	bf 7f
	cmp/pz r1
	bf 6f                   /* the divisor has it: the result is 1 */
	mov r0,r2               /* (r0 / 2) / r1 * 2, and then the rest */
	shlr r2
	lds r2,fpul
	mov.l r3,@-r15
	mov r1,r3
	TO_DOUBLE
	float fpul,dr0
	lds r3,fpul
	float fpul,dr2
	fdiv dr2,dr0
	ftrc dr0,fpul
	TO_JIT
	sts fpul,r2
	shll r2
	mul.l r2,r3
	sts macl,r1
	sub r1,r0
	cmp/hs r3,r0
	bf 5f
	add #1,r2
5:	mov r2,r0
	rts
	mov.l @r15+,r3
6:	rts
	mov #1,r0
7:	rts
	mov #0,r0
/* r0 = zeros before the first one of r0 */
	.align 2
/* r0 = the condition register: eight bytes become the eight digits of a number */
S(jit_mfcr):
	mov.l m_digits,r2
	mov.l G_OF(G_CR),r0
	swap.b r0,r0
	swap.w r0,r0
	swap.b r0,r0            /* 0a0b0c0d */
	mov r0,r1
	shlr2 r1
	shlr2 r1
	or r1,r0
	and r2,r0               /* 00ab00cd */
	mov r0,r1
	shlr8 r1
	or r0,r1                /* ..abcd in the lower half */
	shll16 r1
	mov.l r1,@-r15
	mov.l G_OF(G_CR+4),r0
	swap.b r0,r0
	swap.w r0,r0
	swap.b r0,r0
	mov r0,r1
	shlr2 r1
	shlr2 r1
	or r1,r0
	and r2,r0
	mov r0,r1
	shlr8 r1
	or r1,r0
	extu.w r0,r0
	mov.l @r15+,r1
	rts
	or r1,r0
	.align 2
m_digits: .long 0x00FF00FF
/* r0 = r0 >> r1 with the sign, and the carry: was it negative and lost something? */
S(jit_sraw):
	mov r0,r2
	mov #63,r0
	and r0,r1
	mov #31,r0
	cmp/gt r0,r1
	bf 1f
	shll r2
	subc r2,r2
	mov r2,r0
	and #1,r0
	mov.l r0,G_OF(G_CA)
	rts
	mov r2,r0
1:	neg r1,r1
	mov r2,r0
	shad r1,r0
	mov.l r0,@-r15
	neg r1,r1
	shad r1,r0
	cmp/eq r2,r0
	movt r0
	xor #1,r0
	shll r2
	subc r2,r2
	and r2,r0
	mov.l r0,G_OF(G_CA)
	rts
	mov.l @r15+,r0
S(jit_clz):
	tst r0,r0
	bt 4f
	mov #0,r1
	extu.w r0,r2
	cmp/eq r0,r2
	bf 1f
	shll16 r0
	mov #16,r1
1:	mov r0,r2
	shlr16 r2
	shlr8 r2
	tst r2,r2
	bf 2f
	shll8 r0
	add #8,r1
2:	mov r0,r2
3:	shll r2
	bt 5f
	bra 3b
	add #1,r1
4:	rts
	mov #32,r0
5:	rts
	mov r1,r0

/* A double that was only put away for a while is a float again, if it loses nothing. r0: high, r1: low word, r2: its bit in cpu.single;
 * fr0 gets the float. T: it was one */
S(jit_fit1):
	mov.l r4,@-r15
	mov.l r5,@-r15
	mov #31,r4              /* the lower 29 bits have to be zeros */
	and r1,r4
	mov r1,r5
	shll2 r5
	shll r5
	tst r5,r5
	bf 9f
	mov r0,r4
	shll r4
	tst r4,r4
	bt 7f                   /* zero */
	shlr r4
	mov.l e_low,r5
	cmp/ge r5,r4
	bf 9f
	mov.l e_high,r5
	cmp/ge r5,r4
	bt 9f
	mov.l e_low0,r5
	sub r5,r4               /* the exponent */
	shll2 r4
	shll r4
	mov #-29,r5
	shld r5,r1
	or r1,r4
	shll r0
	mov #0,r0
	rotcr r0
	bra 8f
	or r4,r0
7:	tst r1,r1
	bf 9f
8:	lds r0,fpul
	fsts fpul,fr0
	mov.l @r15+,r5
	mov.l @r15+,r4
	rts
	sett
9:	mov.l @r15+,r5
	mov.l @r15+,r4
	rts
	clrt
	.align 2
e_low:	.long 0x38100000
e_low0:	.long 0x38000000
e_high:	.long 0x47F00000

/* An access to memory that is not there. The handler of the exception has set the program counter to here and has
 * left everything as it was. The access is done in C, then it goes on behind it. */
S(jit_fault_entry):
	mov.l r2,@-r15
	add #-4,r15             /* where it goes on */
	mov.l r0,@-r15
	mov.l r1,@-r15
	mov.l r3,@-r15
	mov.l r4,@-r15
	mov.l r5,@-r15
	mov.l r6,@-r15
	mov.l r7,@-r15
	mov.l r8,@-r15
	mov.l r9,@-r15
	mov.l r10,@-r15
	mov.l r11,@-r15
	mov.l r12,@-r15
	movt r0
	mov.l r0,@-r15
	sts.l pr,@-r15
	sts.l mach,@-r15
	sts.l macl,@-r15
	sts.l fpul,@-r15
	sts.l fpscr,@-r15
	TO_JIT
	fmov.s fr15,@-r15
	fmov.s fr14,@-r15
	fmov.s fr13,@-r15
	fmov.s fr12,@-r15
	fmov.s fr11,@-r15
	fmov.s fr10,@-r15
	fmov.s fr9,@-r15
	fmov.s fr8,@-r15
	fmov.s fr7,@-r15
	fmov.s fr6,@-r15
	fmov.s fr5,@-r15
	fmov.s fr4,@-r15
	fmov.s fr3,@-r15
	fmov.s fr2,@-r15
	fmov.s fr1,@-r15
	fmov.s fr0,@-r15
	mov r12,r0
	mov.l r0,G_OF(G_LEFT)
	mov.l f_gbr,r1
	mov.l @r1,r0
	ldc r0,gbr
	TO_C
	mov.l f_c,r0
	jsr @r0
	mov r15,r4
	mov.l f_base,r1
	ldc r1,gbr
	TO_JIT
	fmov.s @r15+,fr0
	fmov.s @r15+,fr1
	fmov.s @r15+,fr2
	fmov.s @r15+,fr3
	fmov.s @r15+,fr4
	fmov.s @r15+,fr5
	fmov.s @r15+,fr6
	fmov.s @r15+,fr7
	fmov.s @r15+,fr8
	fmov.s @r15+,fr9
	fmov.s @r15+,fr10
	fmov.s @r15+,fr11
	fmov.s @r15+,fr12
	fmov.s @r15+,fr13
	fmov.s @r15+,fr14
	fmov.s @r15+,fr15
	lds.l @r15+,fpscr
	lds.l @r15+,fpul
	lds.l @r15+,macl
	lds.l @r15+,mach
	lds.l @r15+,pr
	mov.l @r15+,r0
	shlr r0
	mov.l @r15+,r12
	mov.l @r15+,r11
	mov.l @r15+,r10
	mov.l @r15+,r9
	mov.l @r15+,r8
	mov.l @r15+,r7
	mov.l @r15+,r6
	mov.l @r15+,r5
	mov.l @r15+,r4
	mov.l @r15+,r3
	mov.l @r15+,r1
	mov.l @r15+,r0
	mov.l @r15+,r2
	jmp @r2
	mov.l @r15+,r2
	.align 2
f_c:	.long S(jit_fault)
f_gbr:	.long jit_gbr
f_base:	.long S(cpu)+G_BASE
	.data
	.align 2
jit_gbr: .long 0
