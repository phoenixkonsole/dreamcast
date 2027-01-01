OUTPUT_ARCH(m68k)
SECTIONS {
	. = 0; .text : { *(.start) *(.text*) *(.rodata*) }
	. = 0x100000; .bss (NOLOAD) : { *(.bss*) *(COMMON) }
	/DISCARD/ : { *(.comment) *(.note*) *(.eh_frame*) *(.gnu*) }
	ASSERT(SIZEOF(.data) == 0, "no changeable data with a start value")
}
