/* The SH-4 wants to know where a page of the PSP's memory is: it is looked up in a table, and the program goes on after some 25
 * instructions. The handler of KallistiOS, which keeps all registers, is only for pages that are not there. (c) 2026 Pascal Papara.
 * GPL v3 or later. Runs with the other set of r0 to r7, which belongs to exceptions. */
	.text
	.align 5
	.globl _tlb_fill, _tlb_gate
_tlb_fill:
	mov.l a_ccn,r0
	mov.l @(12,r0),r1       /* the address */
	mov.w not_ours,r2
	shlr16 r1
	tst r2,r1               /* 0xxxxxxx or 4xxxxxxx */
	bf 1f
	mov.w pages,r2
	and r2,r1
	mov.l a_used,r3
	add r1,r3
	mov.l a_table,r2
	shll2 r1
	add r2,r1
	mov.l @r1,r1
	tst r1,r1
	bt 1f
	mov.l r1,@(4,r0)
	nop
	ldtlb
	mov #1,r1
	mov.b r1,@r3            /* it is in use: see pages.c */
	rte
	nop
1:	mov.l a_rest,r0
	mov.l @r0,r0
	jmp @r0
	mov #2,r4
not_ours: .word 0xB000
pages:	.word 0x0FFF
	.align 2
a_ccn:	.long 0xFF000000
a_table: .long _tlb_table
a_used:	.long _tlb_used
a_rest:	.long _tlb_rest
	.align 2
_tlb_gate:                  /* is put at the place where the SH-4 begins */
	mov.l 2f,r0
	nop
	jmp @r0
	nop
	.align 2
2:	.long _tlb_fill
