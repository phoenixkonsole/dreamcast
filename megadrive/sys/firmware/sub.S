| The same for the sub processor: vectors, start and the calls below 0x6000. (c) 2026 Pascal Papara, GPL v2 or later
	.text
	.org 0
	.long 0x5E80, start
	.long 0x5F40, 0x5F40, 0x5F46, 0x5F4C, 0x5F52, 0x5F58, 0x5F5E, 0x5F64, 0x5F6A, 0x5F70
	.rept 12
	.long nothing
	.endr
	.long nothing, 0x5F76, 0x5F7C, 0x5F82, 0x5F88, 0x5F8E, 0x5F94, 0x5F9A
	.irp n, 0,1,2,3,4,5,6,7,8,9,10,11,12,13,14,15
	.long 0x5FA0 + 6 * \n
	.endr
	.org 0x200
nothing: rte
start:	move.w	#0x2700,%sr
	.short	0xA080                  | the program of the disc gets its entries
	jsr	0x5F28.w
	move.w	#0x2000,%sr
1:	jsr	0x5F2E.w
	bra.s	1b
int2:	movem.l	%d0-%d7/%a0-%a6,-(%sp)
	.short	0xA081
	jsr	0x5F34.w
	clr.b	0x5EA4.w
	movem.l	(%sp)+,%d0-%d7/%a0-%a6
	rte
wait:	move.b	#1,0x5EA4.w
1:	tst.b	0x5EA4.w
	bne.s	1b
	rts
done:	rts
	.org 0x5F0A
	.short	0xA082                  | SETJMPTBL
	rts
	.short	0
	jmp	wait.l                  | 5F10
	.short	0xA083                  | 5F16 BURAM
	rts
	.short	0
	.short	0xA084                  | 5F1C CDBOOT
	rts
	.short	0
	.short	0xA085                  | 5F22 CDBIOS
	rts
	.short	0
	.rept 4
	jmp	done.l                  | 5F28: what the program gives
	.endr
	.rept 9
	jmp	nothing.l               | 5F40: errors
	.endr
	jmp	nothing.l               | 5F76 level 1
	jmp	int2.l
	.rept 5
	jmp	nothing.l
	.endr
	.rept 16
	jmp	nothing.l
	.endr
