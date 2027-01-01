| Sea Patrol: vectors, header and the calls of the system ROM. (c) 2027 Pascal Papara. GPL v2 or later.
	.section .start,"ax"
	.long	0x10F300, 0xC00402, 0xC00408, 0xC0040E, 0xC0040E, 0xC0040E, 0xC0040E, 0xC0040E
	.long	0xC00426, 0xC00426, 0xC0040E, 0xC0040E, 0xC0040E, 0xC0040E, 0xC0040E, 0xC0041A
	.fill	8, 4, 0xC0040E
	.long	0xC00432, vblank, ack2, ack1, 0xC00426, 0xC00426, 0xC00426, 0xC00426
	.fill	32, 4, 0xC0040E
	.ascii	"NEO-GEO"			| 0x100
	.byte	0
	.word	0x0193				| number of the game
	.long	0x80000, saved
	.word	0
	.byte	2, 0				| no picture of the system at the start
	.long	dips, dips, dips
	jmp	(entry).l
	jmp	(player_start).l
	jmp	(nothing).l
	jmp	(nothing).l
	.org	0x200
entry:	move.b	%d0, 0x300001
	lea	0x10F300, %sp
	move.w	#0, 0x3C0006
	move.w	#7, 0x3C000C
	move.w	#0x2000, %sr
	tst.b	0x10FDAE
	beq.s	back
	jsr	game
back:	move.b	%d0, 0x300001
	jmp	(0xC00444).l
player_start:
	move.b	0x10FDB4, called
nothing: rts
ack1:	move.w	#1, 0x3C000C
	rte
ack2:	move.w	#2, 0x3C000C
	rte
vblank:	btst	#7, 0x10FD80
	bne.s	1f
	jmp	0xC00438
1:	movem.l	%d0-%d7/%a0-%a6, -(%sp)
	move.w	#4, 0x3C000C
	move.b	%d0, 0x300001
	jsr	0xC0044A
	addq.w	#1, ticks
	movem.l	(%sp)+, %d0-%d7/%a0-%a6
	rte
dips:	.ascii	"SEA PATROL      "
	.word	0xFFFF, 0xFFFF
	.byte	0xFF, 0xFF
	.fill	10, 1, 0
	.even
