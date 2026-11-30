/* Memory and disk layout shared by boot.S, stage2.c and mklisa.py. */
#ifndef LISA_LAYOUT_H
#define LISA_LAYOUT_H

/*
 * A 2 MB Lisa while booting: the boot ROM's variables and stack sit in the
 * first 2 KB, it loads the boot block at 0x20000, and the screen is the
 * last 32 KB (0x1F8000). Stage 2 reads the compressed image so that it
 * ends at HEAP_ADDR; the kernel decompresses to KERNEL_ADDR, growing up
 * towards (never past) the start of the compressed data.
 */
#define KERNEL_ADDR	0x1000		/* CONFIG_KERNELBASE */
#define HEAP_ADDR	0x1C0000	/* decompressor work area; compressed data ends here */
#define HEAP_END	0x1DF000
#define STAGE2_ADDR	0x1E0000	/* stage 2, 16 KB */
#define STAGE2_SIZE	0x4000
#define STACK_TOP	0x1F0000	/* stage 2's stack */
#define SCREEN		0x1F8000	/* 720 x 364, 90 bytes a row */

/* On the floppy (400K, 512-byte sectors in order), and the same on the
 * ProFile (its 532-byte blocks: 20 tag bytes, then 512 of data): */
#define BOOT_SECTOR	0		/* the boot block, tagged $AAAA */
#define S2_SECTOR	1		/* stage 2: 32 sectors */
#define S2_SECTORS	(STAGE2_SIZE / 512)
#define PAYLOAD_SECTOR	(S2_SECTOR + S2_SECTORS)

/* Header at the start of stage 2 */
#define S2_MAGIC	0		/* "NuggetLisaBoot\0\0", 16 bytes */
#define S2_PAYLOAD_LEN	16		/* filled in by mklisa.py: compressed bytes */
#define S2_DRIVE	20		/* filled in by the boot block: the floppy drive
				   ($00/$80), or S2_DEV_PROFILE */
#define S2_DEV_PROFILE	0x02
#define S2_PART2_LEN	24		/* by mklisa.py: compressed bytes on disk 2 (0: none) */
#define S2_BUILD_ID	28		/* ...must match disk 2's */
#define S2_FLAGS	32		/* by mklisa.py: */
#define S2_RAW		1		/*   the image as is (not gzip): read it in place */

/* Disk 2: sector 0 a header, then the rest of the image from sector 1 */
#define D2_MAGIC	"NuggetLisaDisk2"	/* 16 bytes with its 0 */
#define D2_BUILD_ID	16
#define D2_LEN		20
#define S2_ENTRY	48

/* The I/O board's shared memory (the floppy controller), odd bytes only */
#define FDC_BASE	0xFCC001
#define FDC_VIA_IRQ	0xFCDD81	/* bit 4: the floppy controller wants us */
#define BOOT_DRIVE_VAR	0x535		/* where the boot ROM keeps the drive */

#endif
