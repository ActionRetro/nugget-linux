/*
 * pb.h: stage 2's PowerPC boot (mac030/boot/stage2.c's ppc_boot) and its
 * native half (ppc/boot601: boot.c) -- where things go on the card, and
 * what stage 2 tells it. The 68k side, in the card ROM's emulator, reads
 * the PowerPC kernel (a raw image of vmlinux, _stext on) to PB_KADDR, puts
 * boot.c at PB_ADDR and goes in by the back door with r3 at a struct
 * pb_info. boot.c turns the 575's interrupts off, makes the device tree
 * at PB_FDT and enters the kernel there, the MMU off; it copies itself to
 * physical 0 (head_book3s_32.S's relocate_kernel).
 *
 * Memory, logical = physical on the card (the nanokernel's own map, seen
 * by the card test): the kernel read above the ROM's stack (between the
 * system heap and stage 2 the back door never opened); the tree in the first 24 MB, the 601's
 * kernel's first BATs (head_book3s_32.S's initial_bats), above the rest.
 */
#ifndef PB_H
#define PB_H

#define PB_ADDR		0x00400000	/* boot.c: 64 KB with its bss */
#define PB_KADDR	0x00800000	/* the kernel, as read: QEMU's harness (the card's above the ROM's stack, stage2.c's ppc_boot) */
#define PB_FDT		0x01700000	/* the device tree: 64 KB at most */
#define PB_MAGIC	0x4E504231	/* 'NPB1' */
#define PB_CARD		1		/* flags: on the card (else QEMU's harness) */

struct pb_info {
	unsigned int magic, flags;
	unsigned int kaddr, ksize;	/* the kernel's image, where it was read */
	unsigned int memsize;		/* RAM, from 0 */
	unsigned int scr, row, depth, w, h;	/* the screen, as the ROM left it */
	unsigned int fdt;		/* where to make the device tree */
	unsigned int cpu_hz, bus_hz;
	char cmdline[256];
	unsigned int font;		/* stage 2's font8x16 (0: no text, QEMU's harness) */
	unsigned int cy;		/* the next text line, stage 2's cells */
	unsigned int scc;		/* the SCC (low memory's SCCWr): channel B's control, A's at +2 */
};
#endif
