/* Stage 2 is loaded at STAGE2_ADDR (layout.h); header first, entry at S2_ENTRY (48). */
SECTIONS
{
	. = 0x1E0000;
	.header : { KEEP(*(.header)) }
	. = 0x1E0000 + 48;
	.entry : { KEEP(*(.entry)) }
	.text : { *(.text*) }
	.rodata : { *(.rodata*) }
	.data : { *(.data*) }
	.bss : { *(.bss*) *(COMMON) }
	_end = .;
	/DISCARD/ : { *(.comment) *(.note*) *(.eh_frame*) }
}
