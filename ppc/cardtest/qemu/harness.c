/*
 * harness.c: the card test (../cardtest.c) in QEMU's g3beige, as -bios: a
 * stand-in for the card's ROM and nanokernel (QEMU has no 601; this tests
 * the rest -- the entry, the drawing, the registers, the page table walk,
 * the vectors and the probes, on a 750's DBATs). The 750 starts here at
 * 0xFFF00100, its MMU off; we set the MMU as the nanokernel might -- the
 * first 32 MB through BAT 0, a "screen" (640 x 480 x 8, really RAM at
 * SCR_PA) at 0x30000000 through the hashed page table -- and the struct
 * ct_info stage 2 would, and rfi to the test with r3 at it. run.sh
 * photographs the screen (QEMU's pmemsave) to a PNG.
 */
#include "ct.h"

typedef unsigned int u32;

#define HTAB	0x00200000	/* 64 KB: SDR1's mask 0 */
#define INFO	0x00300000
#define FONT	0x00310000	/* (run.sh: QEMU's loader puts font8x16 there) */
#define SCR_PA	0x01000000
#define SCR_EA	0x30000000
#define SCR_W	640
#define SCR_H	480

static void pte(u32 ea, u32 pa)
{
	u32 vsid = ea >> 28, pi = (ea >> 12) & 0xFFFF;
	u32 hash = ((vsid & 0x7FFFF) ^ pi) & 0x7FFFF;
	u32 *g = (u32 *)(HTAB | ((hash & 0x3FF) << 6));
	int i;

	for (i = 0; i < 8; i++)
		if (!(g[i * 2] & 0x80000000)) {
			g[i * 2 + 1] = (pa & 0xFFFFF000) | 0x180 | 0x20 | 2;	/* R C, I, PP rw */
			g[i * 2] = 0x80000000 | (vsid << 7) | (pi >> 10);
			return;
		}
	for (;;)
		;		/* (a full PTEG: not with these few) */
}

void hmain(void)
{
	struct ct_info *in = (struct ct_info *)INFO;
	u32 a, *p;
	int i;

	for (p = (u32 *)HTAB; p < (u32 *)(HTAB + 0x10000); p++)
		*p = 0;
	for (p = (u32 *)SCR_PA; p < (u32 *)(SCR_PA + SCR_W * SCR_H); p++)
		*p = 0;		/* (white) */
	for (a = 0; a < SCR_W * SCR_H; a += 4096)
		pte(SCR_EA + a, SCR_PA + a);
	for (i = 0; i < 16; i++)
		__asm__ volatile("mtsrin %0,%1" : : "r"(i), "r"(i << 28));	/* VSID i, Ks Kp 0 */
	__asm__ volatile("mtsdr1 %0" : : "r"(HTAB));
	/* BAT 0, I and D: 0-32 MB, the same addresses (BL 0xFF, Vs; PP rw) */
	__asm__ volatile("mtspr 528,%0\n\tmtspr 529,%1\n\tmtspr 536,%0\n\tmtspr 537,%1\n\tisync"
			 : : "r"(0 | 0xFF << 2 | 2), "r"(2));
	in->scr = SCR_EA;
	in->row = SCR_W;
	in->depth = 8;
	in->w = SCR_W;
	in->h = SCR_H;
	in->cy = 1;
	in->font = FONT;
	in->rombase = 0xFFC00000;
	in->memtop = 0x02000000;
	/* in, MMU on (IR DR), ME; IP as the reset left it (on) */
	__asm__ volatile("mtsrr0 %0\n\tmtsrr1 %1\n\tmr 3,%2\n\tsync\n\trfi"
			 : : "r"(CT_ADDR), "r"(0x1000 | 0x40 | 0x30), "r"(INFO) : "r3");
}

__asm__(
	"	.section .text.start,\"ax\"\n"
	"	.globl _start\n"
	"_start:\n"
	"	lis 1,0x0010\n"		/* (a stack under 1 MB) */
	"	li 0,0\n"
	"	stwu 0,-16(1)\n"
	"	bl hmain\n"
	"1:	b 1b\n"
	"	.text\n");
