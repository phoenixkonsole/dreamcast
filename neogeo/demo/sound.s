; Sea Patrol: the sound program. A code of the 68000 is the number of a list of registers and values for the SSG.
; (c) 2027 Pascal Papara. GPL v2 or later.
	.area	PROGRAM (ABS)
	.org	0
	di
	jp	start
	.org	0x38
	reti
	.org	0x66
	push	af
	push	hl
	in	a, (0)
	out	(0x0C), a
	ld	l, a
	ld	h, #0
	add	hl, hl
	ld	a, h
	add	a, #2			; table of places at 0x200
	ld	h, a
	ld	a, (hl)
	inc	hl
	ld	h, (hl)
	ld	l, a
next:	ld	a, (hl)
	inc	a
	jr	z, done
	dec	a
	out	(4), a
	inc	hl
	push	hl
	pop	hl
	ld	a, (hl)
	out	(5), a
	inc	hl
	push	hl
	pop	hl
	jr	next
done:	pop	hl
	pop	af
	retn
start:	ld	sp, #0xFFFC
	im	1
	xor	a
	out	(0x0C), a
	out	(8), a			; lets the codes in
wait:	jr	wait
