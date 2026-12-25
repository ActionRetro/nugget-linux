/* boot601: stage 2 copies its bytes to PB_ADDR (mac030/boot/pb.h, 0x400000)
 * and enters there, at _start (.start): which copies the rest (.low) to
 * PB_LOW, in the LC 575's first 4 MB -- its soldered bank 0, the one
 * bank memc_64mbit leaves as it is -- clears its bss (the stack in it)
 * and runs it there */
ENTRY(_start)
SECTIONS
{
	. = 0x00400000;
	.start : { *(.text.start) . = ALIGN(32); }
	__load = .;
	.low 0x00380000 : AT(__load) {
		__low = .;
		*(.text .text.*)
		*(.rodata .rodata.* .sdata2 .sdata2.*)
		*(.data .data.* .sdata .sdata.*)
		. = ALIGN(32);
		__low_end = .;
	}
	.bss (NOLOAD) : { __bss_start = .; *(.sbss .sbss.* .bss .bss.* COMMON) . = ALIGN(16); _end = .; }
	/DISCARD/ : { *(.comment) *(.note*) *(.eh_frame*) *(.gnu.attributes) }
}
