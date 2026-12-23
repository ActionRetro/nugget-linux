/* the harness at the 750's reset vector (QEMU's g3beige: -bios, an ELF in its ROM) */
ENTRY(_start)
SECTIONS
{
	. = 0xFFF00100;
	.text : { *(.text.start) *(.text .text.* .rodata .rodata.*) }
	/DISCARD/ : { *(.comment) *(.note*) *(.eh_frame*) *(.gnu.attributes) }
}
