/*
 * harness.c: Nugget's PowerPC boot (../boot.c and the Nugget kernel, its
 * G3 build) in QEMU's g3beige, as -bios: a stand-in for stage 2 (QEMU has
 * no 601 or card). The 750 starts here at 0xFFF00100, its MMU off; QEMU's
 * loader has put the kernel at PB_KADDR and boot.c at PB_ADDR. We fill in
 * a struct pb_info as stage 2 would -- 56 MB, a "screen" of 640 x 480 x 8
 * past it (RAM really: run.sh dumps it) -- and go to boot.c, r3 at it.
 */
#include "pb.h"

#define INFO	0x00300000
#define SCR	0x07800000	/* (run.sh dumps it from there) */

void hmain(void)
{
	struct pb_info *in = (struct pb_info *)INFO;
	const char *cl = "console=tty0";
	unsigned int *p, i;

	for (p = (unsigned int *)SCR; p < (unsigned int *)(SCR + 1024 * 480); p++)
		*p = 0;
	for (p = (unsigned int *)in; p < (unsigned int *)(in + 1); p++)
		*p = 0;
	in->magic = PB_MAGIC;
	in->flags = 0;
	in->kaddr = PB_KADDR;
	in->ksize = *(unsigned int *)0x007FFFF0;	/* (run.sh's: the image's size) */
	in->memsize = SCR;
	in->scr = SCR;
	in->row = 1024;
	in->depth = 8;
	in->w = 640;
	in->h = 480;
	in->fdt = SCR - 0x800000;	/* (not PB_FDT: inside a big test kernel) */
	in->cpu_hz = 400000000;
	in->bus_hz = 100000000;
	for (i = 0; cl[i]; i++)
		in->cmdline[i] = cl[i];
	__asm__ volatile("mr 3,%0\n\tmtctr %1\n\tbctr" : : "r"(in), "r"(PB_ADDR) : "r3");
}

__asm__(
	"	.section .text.start,\"ax\"\n"
	"	.globl _start\n"
	"_start:\n"
	"	lis 1,0x0010\n"
	"	li 0,0\n"
	"	stwu 0,-16(1)\n"
	"	bl hmain\n"
	"1:	b 1b\n"
	"	.text\n");
