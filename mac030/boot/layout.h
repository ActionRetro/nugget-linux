/*
 * The 68030 Macs' boot (8 MB as the ROM shows it, at least 6.5): where things go while the Mac ROM is
 * still running -- bb.S's, stage2's and mkdisk.py's. The ROM puts the boot
 * blocks and its stack at MemTop / 2 (4 MB here, as on the Plus): kept
 * clear. The kernel read in either side of it, then (the ROM done with)
 * put together at KERNEL_ADDR, its _stext; stage 2 above all that.
 */
#ifndef MAC030_LAYOUT_H
#define MAC030_LAYOUT_H

#define MIN_MEMTOP	0x680000	/* (bb.S stops, the screen inverted, with less:
					 * the Mac TV may keep some of its 8 MB) */
#define STAGE2_BELOW	0x40000		/* stage 2 (the payload's first 64 KB) this far
					 * below the ROM's stack, where bb.S finds it
					 * (MemTop / 2: 4 MB with 8, 64 with the BMOW
					 * ROM's 128 -- what's under the ROM's own boot
					 * blocks: free). A fixed 0x3C0000 was in the
					 * BMOW ROM's bigger system heap: overwritten. */
#define STAGE2_SIZE	0x10000
#define KSTAGE1		0x100000	/* the kernel, as read: from past the system
					 * heap (and this) to below stage 2, then from
					 * above the ROM's stack to KSTAGE2_END */
#define STACK_CLEAR	0x20000		/* (that much kept clear either side of it) */
#define KSTAGE2_END	0x500000	/* (nothing above this touched: the ROM's) */
#define KERNEL_ADDR	0x1000		/* where it runs: its _stext */


/* stage 2's header (the payload's first bytes) */
#define S2_MAGIC	0		/* "NuggetMac030Boot", 16 bytes */
#define S2_OFF		16		/* bb.S: the payload's byte offset on the volume */
#define S2_LEN		20		/* bb.S: its length */
#define S2_DRIVE	24		/* bb.S: the boot drive */
#define S2_REFNUM	26		/* bb.S: its driver's refnum */
#define S2_KOFF		28		/* mkdisk.py: the kernel's offset in the payload */
#define S2_KSIZE	32		/* mkdisk.py: its size */
#define S2_KSTEXT	36		/* mkdisk.py: its _stext */
#define S2_KEND		40		/* mkdisk.py: its _end */
#define S2_PKOFF	44		/* mkdisk.py: the PowerPC card's kernel's offset (0: none) */
#define S2_PKSIZE	48		/* mkdisk.py: its size */
#define S2_DUMPOFF	52		/* mkdisk.py: room for the card ROM's copy (ppc/NOTES.md), its offset (0: none) */
#define S2_DUMPSIZE	56		/* mkdisk.py: its size */
#define S2_ENTRY	64		/* the code */
#endif
