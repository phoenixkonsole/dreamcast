/* The letters of EX_GETFNT: Shinonome fonts, public domain, see ../tests/fonts.py */
#ifdef __sh__
#define NAME(x) _##x
#else
#define NAME(x) x
	.section .note.GNU-stack,"",%progbits
#endif
	.section .rodata
	.global NAME(font16)
	.global NAME(font12)
NAME(font16):
	.incbin "font16.jis"
NAME(font12):
	.incbin "font12.jis"
