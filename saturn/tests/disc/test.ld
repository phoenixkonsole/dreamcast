OUTPUT_ARCH(sh)
SECTIONS {
	. = 0x06004000;
	.text : { *(.text.start) *(.text*) *(.rodata*) }
	.data : { *(.data*) }
	.bss : { __bss = .; *(.bss*) *(COMMON) . = ALIGN(4); __bss_end = .; }
}
