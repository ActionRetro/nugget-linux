/* boot601, at PB_ADDR (mac030/boot/pb.h), one piece: stage 2 copies
 * its bytes there; _start clears its bss (the stack in it) */
ENTRY(_start)
SECTIONS
{
	. = 0x00400000;
	.text : { *(.text.start) *(.text .text.*) }
	.rodata : { *(.rodata .rodata.* .sdata2 .sdata2.*) }
	.data : { *(.data .data.* .sdata .sdata.*) }
	.bss : { __bss_start = .; *(.sbss .sbss.* .bss .bss.* COMMON) . = ALIGN(16); _end = .; }
	/DISCARD/ : { *(.comment) *(.note*) *(.eh_frame*) *(.gnu.attributes) }
}
