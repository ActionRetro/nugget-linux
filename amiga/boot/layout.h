/* Memory shared by boot.S, stage2.c and mkadf.py (chip RAM, while loading). */
#ifndef LAYOUT_H
#define LAYOUT_H

#define STAGE2_ADDR	0x50000		/* stage 2, at most STAGE2_MAX */
#define STAGE2_MAX	0x6000
#define S2_BSS_END	0x58000
#define HEAP_BYTES	0x18000		/* the unpacker's (exec's to give) */
#define STACK_TOP	0x68000
#define TRACK_ADDR	0x68000		/* trackdisk reads here (chip RAM: 1.3's must) */
#define TRACK_BYTES	(11 * 512)
#define S2_COPPER	0x6A000
#define S2_SCREEN	0x6B000		/* 640 x 200, a bit a pixel */
#define S2_MEM_END	0x6F000

#define KERNEL_ADDR	0x220000	/* CONFIG_KERNELBASE (a ROM driver's memory may be below) */

#define STAGE2_SECTOR	2		/* on the disk, after the boot block */
#endif
