! memset with 32 bytes a turn, for the tables of the recompiler; the one of newlib writes 4
	.text
	.align 5
	.globl _memset
_memset:
	mov	r4,r0
	mov	#64,r3
	cmp/hs	r3,r6
	bf	.Lbytes			! short
	extu.b	r5,r5
	mov	r5,r3
	shll8	r3
	or	r3,r5
	mov	r5,r3
	shll16	r3
	or	r3,r5
.Lhead:	mov	r4,r3			! up to a cache line
	mov	#31,r1
	and	r1,r3
	tst	r3,r3
	bt	.Lline
	mov.b	r5,@r4
	add	#-1,r6
	bra	.Lhead
	add	#1,r4
.Lline:	mov	r6,r3
	mov	#-5,r1
	shld	r1,r3
	tst	r3,r3
	bt	.Lbytes
	mov	r0,r2
	mov	r5,r0
	.align 2
.Lloop:	movca.l	r0,@r4			! the line does not have to be read before
	dt	r3
	mov.l	r5,@(4,r4)
	mov.l	r5,@(8,r4)
	mov.l	r5,@(12,r4)
	mov.l	r5,@(16,r4)
	mov.l	r5,@(20,r4)
	mov.l	r5,@(24,r4)
	mov.l	r5,@(28,r4)
	bf/s	.Lloop
	add	#32,r4
	mov	r2,r0
	mov	#31,r1
	and	r1,r6
.Lbytes: tst	r6,r6
	bt	.Lend
.Lb:	dt	r6
	mov.b	r5,@r4
	bf/s	.Lb
	add	#1,r4
.Lend:	rts
	nop
