| A disc for testing what the drive does: shows the state of the drive, the name in sector 16 and the place in the music, also after
| another disc was put in. Main processor. (c) 2026 Pascal Papara, GPL v2 or later
	.text
	jmp	0xFF0600                | the first sector ends up at FF0000, the rest at FF0600
	.org	0x600
	move.w	#0x2700,%sr
	lea	0xC00004,%a5
	lea	0xC00000,%a6
	move.w	#0x8F02,(%a5)
	move.l	#0x44000000,(%a5)       | letters from tile 32
	lea	font(%pc),%a0
	move.w	#96*8-1,%d7
1:	move.b	(%a0)+,%d0
	moveq	#7,%d6
	moveq	#0,%d1
2:	lsl.l	#4,%d1
	add.b	%d0,%d0
	bcc.s	3f
	addq.b	#1,%d1
3:	dbf	%d6,2b
	move.l	%d1,(%a6)
	dbf	%d7,1b
	move.l	#0xC0000000,(%a5)
	move.l	#0x04000EEE,(%a6)
	lea	title(%pc),%a0
	moveq	#4,%d0
	bsr	line
	lea	names(%pc),%a4
	moveq	#8,%d5
4:	move.l	%a4,%a0
	move.w	%d5,%d0
	bsr	line
	lea	16(%a4),%a4
	addq.w	#2,%d5
	cmp.w	#18,%d5
	bne.s	4b
frame:	move.w	(%a5),%d0
	btst	#3,%d0
	bne.s	frame
5:	move.w	(%a5),%d0
	btst	#3,%d0
	beq.s	5b
	move.b	#1,0xA12000             | the other processor's interrupt 2
	move.w	0xA12020,%d1            | state
	moveq	#8,%d0
	bsr	number
	move.w	0xA12022,%d1            | changes
	moveq	#10,%d0
	bsr	number
	move.w	0xA12024,%d1            | place in the music
	moveq	#14,%d0
	bsr	number
	move.w	0xA12026,%d1            | track
	moveq	#16,%d0
	bsr	number
	lea	0xA12028,%a0            | name
	lea	0xFF8000,%a1
	move.l	(%a0)+,(%a1)+
	move.l	(%a0)+,(%a1)+
	clr.b	(%a1)
	lea	0xFF8000,%a0
	moveq	#12,%d0
	moveq	#20,%d3
	bsr	text
	bra	frame
| text A0 in line D0, column 2 or D3
line:	moveq	#2,%d3
text:	bsr	place
1:	moveq	#0,%d1
	move.b	(%a0)+,%d1
	beq.s	2f
	move.w	%d1,(%a6)
	bra.s	1b
2:	rts
place:	lsl.w	#6,%d0
	add.w	%d3,%d0
	add.w	%d0,%d0
	move.w	#0x4000,%d2
	add.w	%d0,%d2
	move.w	%d2,(%a5)
	move.w	#3,(%a5)                | plane A at C000
	rts
number:	moveq	#20,%d3
	bsr	place
	moveq	#3,%d2
1:	rol.w	#4,%d1
	move.w	%d1,%d4
	and.w	#15,%d4
	add.w	#48,%d4
	cmp.w	#58,%d4
	blt.s	2f
	addq.w	#7,%d4
2:	move.w	%d4,(%a6)
	dbf	%d2,1b
	rts
title:	.asciz	"DISC CHANGE TEST"
	.even
names:	.ascii	"STATE\0          CHANGES\0        NAME\0           MUSIC AT\0       TRACK\0          "
	.even
font:	.include "font.inc"
