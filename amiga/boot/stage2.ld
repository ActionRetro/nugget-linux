SECTIONS
{
	. = 0x50000;
	.entry : { KEEP(*(.entry)) }
	.text : { *(.text*) }
	.rodata : { *(.rodata*) }
	.data : { *(.data*) }
	. = ALIGN(4);
	_data_end = .;
	.bss : { *(.bss*) *(COMMON) }
	_end = .;
	/DISCARD/ : { *(.comment) *(.note*) *(.eh_frame*) }
}
