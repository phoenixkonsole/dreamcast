! The start of the test program, loaded to 0x06004000 by the machine.
	.section .text.start,"ax"
	.global _start
_start:
	mov.l	1f,r15
	mov.l	2f,r0
	jsr	@r0
	nop
0:	bra	0b
	nop
	.align 2
1:	.long	0x06002000
2:	.long	_main
