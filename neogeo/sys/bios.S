| What programs call at 0xC00000. The work is done by bios.c: writing a number to PORT calls it at once. Only what jumps
| into the program of the game is here. "make bios" turns this into bios_code.h (needs m68k-linux-gnu-as).
|
| (c) 2026 Pascal Papara. GPL v2 or later.
	.macro HLE n
	move.w	#\n,0xCFFFF0
	.endm
	.macro CALL n
	HLE	\n
	rts
	.endm
	.macro SLOT to
	jmp	\to\().l
	.endm
	.text
	.org	0
	.long	0x10F300,start,crash,crash,crash,crash,crash,crash,crash,crash,crash,crash
	.org	0x64
	.long	int1,int2
	.org	0x400
	.byte	0x00,0x02
	.rept	9
	SLOT	start
	.endr
	.org	0x438
	SLOT	int1
	SLOT	int2
	SLOT	return
	SLOT	system_io
	SLOT	credit_check		| 450
	SLOT	credit_down
	SLOT	calendar
	SLOT	calendar_set
	SLOT	card
	SLOT	card_error
	SLOT	how_to_play		| 474
	SLOT	nothing
	.rept	11
	SLOT	nothing
	.endr
	SLOT	fix_clear		| 4C2
	SLOT	lsp_1st
	SLOT	mess_out
	SLOT	controller_setup
	SLOT	int2			| 4DA, only the disc console has these
	.rept	4
	SLOT	int_other		| 4E0
	.endr
	.org	0x4F8
	.rept	7
	SLOT	nothing
	.endr
	.org	0x522
	.rept	6
	SLOT	int_other
	.endr
	.org	0x546
	SLOT	upload
	SLOT	nothing
	SLOT	load_file		| 552
	SLOT	nothing
	SLOT	start			| 55E, the player for music discs
	SLOT	load_file		| 564
	SLOT	cdda
	SLOT	video_enable		| 570
	SLOT	push_cd
	SLOT	cdda_mode
	SLOT	start			| 582, RESETGAME
	.rept	63
	SLOT	nothing
	.endr
	.org	0x800
nothing:	rts
crash:	HLE	63
1:	bra	1b
start:	move.w	#0x2700,%sr
	lea	0x10F300,%sp
	move.w	#7,0x3C000C
	HLE	0
	bra	user
return:	move.w	#0x2700,%sr
	lea	0x10F300,%sp
	move.w	#7,0x3C000C
	HLE	1
user:	move.w	#0x2000,%sr
	jsr	0x122
	bra	return
int1:	movem.l	%d0-%d7/%a0-%a6,-(%sp)
	move.w	#4,0x3C000C
	move.b	%d0,0x300001
	tst.b	0x10FEE3
	bne	1f
	jsr	mess_out.l
	jsr	system_io.l
1:	movem.l	(%sp)+,%d0-%d7/%a0-%a6
	rte
int2:	move.w	#2,0x3C000C
	rte
int_other:	rte
system_io:	HLE	2
	tst.b	0x10FEE0		| shall the game be told that somebody wants to play?
	beq	1f
	clr.b	0x10FEE0
	jsr	0x128
	HLE	3
1:	rts
credit_check:	CALL	4
credit_down:	CALL	5
calendar:	CALL	6
calendar_set:	CALL	7
card:	CALL	8
card_error:	CALL	9
how_to_play:	CALL	10
fix_clear:	CALL	11
lsp_1st:	CALL	12
mess_out:	CALL	13
controller_setup:	CALL	14
upload:	CALL	16
load_file:	move.w	%sr,-(%sp)
	HLE	17
	tst.b	0x10FEE0
	bne	crash
	move.w	(%sp)+,%sr
	rts
cdda:	CALL	18
video_enable:	CALL	19
push_cd:	CALL	20
cdda_mode:	CALL	21
	.align	2
