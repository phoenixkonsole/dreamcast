/* A page that is not in the TLB: takes its entry from the tables of main.c. This goes where KallistiOS has its own answer, which would save all
 * registers first. (c) 2027 Pascal Papara. GPL v3 or later. */
	.text
	.align 5
	.globl _tlb_code, _tlb_end, _tlb_other
_tlb_code:
	mov.l 1f,r0
	mov.l @(12,r0),r1       /* the address */
	mov.l 2f,r2
	shlr16 r1
	extu.b r1,r3
	shlr8 r1
	shll2 r1
	add r1,r2
	mov.l @r2,r2
	shll2 r3
	add r3,r2
	mov.l @r2,r3
	mov #1,r1
	shll8 r1
	tst r1,r3               /* is there memory? */
	bt 3f
	mov.w 4f,r1             /* without the mark */
	and r3,r1
	mov.l r1,@(4,r0)
	mov.w 5f,r1
	ldtlb
	or r1,r3                /* it is in use: see pages.c */
	mov.l r3,@r2
	nop
#ifdef STATS
	mov.l 6f,r0
	mov.l @r0,r1
	add #1,r1
	mov.l r1,@r0
#endif
	rte
	nop
4:	.word 0xFDFF
5:	.word 0x0200
3:	mov.l _tlb_other,r0
	jmp @r0
	mov #2,r4
	.align 2
1:	.long 0xFF000000
2:	.long _page_top
_tlb_other: .long 0
#ifdef STATS
6:	.long _tlb_count
#endif
_tlb_end:
#ifdef STATS
	.data
	.align 2
	.globl _tlb_count
_tlb_count: .long 0
#endif
