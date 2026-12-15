/*
 * The Macintosh TV's boot (8 MB): where things go while the Mac ROM is
 * still running -- bb.S's, stage2's and mkdisk.py's. The ROM puts the boot
 * blocks and its stack at MemTop / 2 (4 MB here, as on the Plus): kept
 * clear. The kernel read in either side of it, then (the ROM done with)
 * put together at KERNEL_ADDR, its _stext; stage 2 above all that.
 */
#ifndef MACTV_LAYOUT_H
#define MACTV_LAYOUT_H

#define MIN_MEMTOP	0x680000	/* (bb.S stops, the screen inverted, with less:
					 * the Mac TV may keep some of its 8 MB) */
#define STAGE2_ADDR	0x3C0000	/* stage 2: the payload's first 64 KB, where the
					 * Plus's goes (above where the kernel will run,
					 * below the ROM's stack) */
#define STAGE2_SIZE	0x10000
#define KSTAGE1		0x100000	/* the kernel, as read: from here to below the
					 * ROM's stack, then from above it to stage 2
					 * (stage2.c: by where the stack is) */
#define STACK_CLEAR	0x20000		/* (that much kept clear either side of it) */
#define KSTAGE2_END	0x500000	/* (nothing above this touched: the ROM's) */
#define KERNEL_ADDR	0x1000		/* where it runs: its _stext */
#define KERNEL_LIMIT	STAGE2_ADDR	/* its _end and the bootinfo below this */

/* bb.S's and stage 2's progress, before there's any text: a black block at
 * the screen's top left, MARK_W bytes apart, one for each step reached */
#define MARK_W		16

/* stage 2's header (the payload's first bytes) */
#define S2_MAGIC	0		/* "NuggetMacTVBoot!", 16 bytes */
#define S2_OFF		16		/* bb.S: the payload's byte offset on the volume */
#define S2_LEN		20		/* bb.S: its length */
#define S2_DRIVE	24		/* bb.S: the boot drive */
#define S2_REFNUM	26		/* bb.S: its driver's refnum */
#define S2_KOFF		28		/* mkdisk.py: the kernel's offset in the payload */
#define S2_KSIZE	32		/* mkdisk.py: its size */
#define S2_KSTEXT	36		/* mkdisk.py: its _stext */
#define S2_KEND		40		/* mkdisk.py: its _end */
#define S2_ENTRY	64		/* the code */
#endif
