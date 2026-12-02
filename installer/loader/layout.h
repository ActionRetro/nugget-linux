/* Memory and payload layout of the hard disk loader: the floppy loader's
 * (floppy/layout.h), whose stage 2 header it keeps. */
#ifndef LAYOUT_H
#define LAYOUT_H

/*
 * 4 MB Plus during boot: Mac OS low memory and the system heap sit at the
 * bottom, the ROM puts the boot blocks at 0x200000, its stack and the
 * screen sit just below 0x400000. Stage 2 reads the compressed image so
 * that it ends at HEAP_ADDR, then the kernel decompresses to KERNEL_ADDR,
 * growing up towards (and never past) the start of the compressed data.
 */
#define KERNEL_ADDR	0x1000		/* CONFIG_KERNELBASE: above the Mac OS low-memory globals */
#define COMP_FLOOR	0x40000		/* compressed data never goes below this (Mac OS heap) */
#define HEAP_ADDR	0x3A0000	/* decompressor work area; compressed data ends here */
#define HEAP_END	0x3BF000
#define STAGE2_ADDR	0x3C0000	/* stage 2, 16 KB */
#define STAGE2_SIZE	0x4000		/* payload bytes [0, 16 KB) are stage 2 */
#define STACK_TOP	0x3E0000	/* stage 2 stack once interrupts are off */

/* Header at the start of stage 2. */
#define S2_MAGIC	0		/* "MacPlusLinuxBoot", 16 bytes */
#define S2_INFO_DRIVE	24		/* filled in by sysentry.S: the boot drive number */
#define S2_PART2_LEN	32		/* from disk 1's stage 2 (installer): compressed bytes in the longest "Linux 2" (0: one disk) */
#define S2_BUILD_ID	36		/* ...must match the disk 2 header */
#define S2_ENTRY	48

/* "Linux 2" (from disk 2): a 512-byte header, then the rest of the compressed image. */
#define D2_MAGIC	"MacPlusLinuxDsk2"
#define D2_HDR_SIZE	512

#endif
