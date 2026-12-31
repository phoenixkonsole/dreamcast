SECTIONS { . = 0x80010000; .text : { *(.start) *(.text*) *(.rodata*) *(.data*) *(.sdata*) } .bss : { *(.sbss*) *(.bss*) *(COMMON) } /DISCARD/ : { *(*) } }
