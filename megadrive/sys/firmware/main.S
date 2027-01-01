| What stands in for the ROM of the Mega CD on the side of the main processor. Written from the public list of its calls,
| nothing of the original is in here. 0xA0nn asks cd_hle() in cdbios.c. (c) 2026 Pascal Papara, GPL v2 or later
	.text
	.org 0
	.long 0xFFFD00, start
	.long 0xFFFD7E, 0xFFFD7E, 0xFFFD7E, 0xFFFD84, 0xFFFD78, 0xFFFD8A, 0xFFFD7E, 0xFFFD7E, 0xFFFD7E, 0xFFFD7E
	.rept 12
	.long nothing
	.endr
	.long nothing, nothing, 0xFFFD12, nothing, 0xFFFD0C, nothing, 0xFFFD06, nothing
	.irp n, 0,1,2,3,4,5,6,7,8,9,10,11,12,13,14,15
	.long 0xFFFD18 + 6 * \n
	.endr
	.org 0x100
	.ascii "SEGA MEGA CD    (C) 2026 PAPARA "
	.org 0x1F0
	.ascii "JUE             "
	.org 0x200
nothing: rte
start:	move.w	#0x2700,%sr
	.short	0xA000                  | loads the first program, sets the stack and the vectors
	jmp	0xFF0000
vblank:	movem.l	%d0-%d7/%a0-%a6,-(%sp)
	.short	0xA001                  | tells the sub processor
2:	.short	0xA002                  | comm registers, colours, sprites, controllers
	beq.s	2b
	btst	#1,0xFFFFFE26.w
	beq.s	1f
	jsr	0xFFFFFDA8.w
1:	clr.b	0xFFFFFE26.w
	movem.l	(%sp)+,%d0-%d7/%a0-%a6
	rte
waitd:	move.b	#3,%d0
wait:	move.b	%d0,0xFFFFFE26.w
	move.w	#0x2000,%sr
1:	tst.b	0xFFFFFE26.w
	bne.s	1b
	.short	0xA04F                  | a random number
	rts
	.org 0x280                      | the table: four bytes for each call
	.macro CALL n
	.short	0xA020 + \n
	rts
	.endm
	bra.w	start                   | 280, 284: back to the menu of the console. Here the disc starts again
	bra.w	start
	.set i, 2
	.rept 2
	CALL i
	.set i, i + 1
	.endr
	bra.w	vblank                  | 290
	.set i, 5
	.rept 24
	CALL i
	.set i, i + 1
	.endr
	bra.w	things                  | 2F4
	.set i, 30
	.rept 3
	CALL i
	.set i, i + 1
	.endr
	bra.w	wait                    | 304
	bra.w	waitd                   | 308
	.set i, 35
	.rept 60
	CALL i
	.set i, i + 1
	.endr
	.org 0x400
things:	moveq	#0,%d6                  | A0: things, D0: how many less 1, D1: size of each, A1: list of sprites
1:	tst.w	(%a0)
	bpl.s	2f
	movem.l	%d0-%d1/%a0,-(%sp)
	move.w	(%a0),%d2
	and.w	#0x7FFF,%d2
	move.l	0xFFFFFE34.w,%a2        | their routines
	move.l	(%a2,%d2.w),%a2
	movem.l	%d6/%a1,-(%sp)
	jsr	(%a2)
	movem.l	(%sp)+,%d6/%a1
	move.l	8(%sp),%a0
	.short	0xA040                  | draws it
	movem.l	(%sp)+,%d0-%d1/%a0
2:	add.w	%d1,%a0
	dbra	%d0,1b
	tst.b	%d6
	beq.s	3f
	clr.b	-5(%a1)                 | the last one ends the list
	rts
3:	clr.l	(%a1)
	rts
	.balign 16
