/* Memory and payload layout shared by boot.S, stage2 and mkfloppy.py. */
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
#define ROM_STACK_LO	0x1F0000	/* the ROM's stack while it boots us: just under 0x200000 */
#define ROM_STACK_HI	0x210000	/* (MemTop / 2: 0x1FFBxx in MAME), kept clear */
#define HEAP_ADDR	0x3A0000	/* decompressor work area; compressed data ends here */
#define HEAP_END	0x3BF000
#define STAGE2_ADDR	0x3C0000	/* stage 2, 16 KB */
#define STAGE2_SIZE	0x4000		/* payload bytes [0, 16 KB) are stage 2 */
#define STACK_TOP	0x3E0000	/* stage 2 stack once interrupts are off */

/* Header at the start of stage 2 (= start of the disk 1 payload). */
#define S2_MAGIC	0		/* "MacPlusLinuxBoot", 16 bytes */
#define S2_INFO_OFF	16		/* filled in by boot.S: payload byte offset on disk 1 */
#define S2_INFO_LEN	20		/* ...payload length on disk 1 */
#define S2_INFO_DRIVE	24		/* ...boot drive number */
#define S2_INFO_REFNUM	26		/* ...its driver's refnum (BtDskRfn) */
#define S2_PART2_OFF	28		/* filled in by mkfloppy.py: disk 2 header offset on disk 2 */
#define S2_PART2_LEN	32		/* ...compressed bytes on disk 2 (0: single disk) */
#define S2_BUILD_ID	36		/* ...must match the disk 2 header */
#define S2_FLAGS	40		/* ...S2_RAW: the image stored unpacked */
#define S2_RAW		1
#define S2_ALT		2		/* ...a hard disk's second system (DOOM): part2_off its
					 * flag block, the image after it; part2_len its length */

/* The second system's flag block: armed, it's booted (once: stage 2 disarms
 * it) -- the desktop's "Boot into DOOM" arms it, then restarts. */
#define ALT_MAGIC	"MacPlusLinuxDOOM"
#define ALT_HDR_SIZE	512
#define ALT_ARMED_OFF	16		/* (a long: 1 armed) */
#define S2_ENTRY	48

/* Disk 2: a 512-byte header, then the rest of the compressed image. */
#define D2_MAGIC	"MacPlusLinuxDsk2"
#define D2_HDR_SIZE	512

#endif
