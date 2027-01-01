| the second processor: asks the drive. (c) 2026 Pascal Papara, GPL v2 or later
	.set	CALL, 0x5F22
	.text
head:	.ascii	"MAIN       \0"
	.word	0x0100, 0
	.long	0, 0, list - head, 0
list:	.word	init - list, main - list, int2 - list, user - list, 0
init:	lea	tracks(%pc),%a0
	move.w	#0x10,%d0
	jsr	CALL
int2:
user:	rts
main:	clr.w	0xFF8022
again:	bsr	state                   | until there is a disc
	and.w	#0xF000,%d0
	bne.s	again
	lea	tracks(%pc),%a0
	move.w	#0x10,%d0
	jsr	CALL
1:	bsr	state
	and.w	#0xF000,%d0
	bne.s	1b
	move.w	#0x89,%d0               | stop the decoder, read a sector
	jsr	CALL
	lea	sector(%pc),%a0
	move.w	#0x20,%d0
	jsr	CALL
2:	bsr	state
	and.w	#0xF000,%d0
	bne.s	again
	move.w	#0x8A,%d0
	jsr	CALL
	bcs.s	2b
	move.b	#3,0xFF8004             | for this processor
	move.w	#0x8B,%d0
	jsr	CALL
	bcs.s	2b
	lea	0x20000,%a0
	lea	0x21000,%a1
	move.w	#0x8C,%d0
	jsr	CALL
	bcs.s	2b
	move.w	#0x8D,%d0
	jsr	CALL
	move.l	0x20000,0xFF8028
	move.l	0x20004,0xFF802C
	lea	music(%pc),%a0
	move.w	#0x13,%d0               | track 2 again and again
	jsr	CALL
3:	bsr	state
	move.w	0x5E88,0xFF8024         | minute and second
	moveq	#0,%d1
	move.b	0x5E87,%d1
	move.w	%d1,0xFF8026
	and.w	#0xF000,%d0
	beq.s	3b
	clr.l	0xFF8028
	clr.l	0xFF802C
	addq.w	#1,0xFF8022
	bra	again
state:	move.w	#0x81,%d0
	jsr	CALL
	move.w	(%a0),%d0
	move.w	%d0,0xFF8020
	rts
sector:	.long	16, 1
music:	.word	2
tracks:	.byte	1, 0xFF
