/*
 * ct.h: stage 2 (stage2.c's ppc_card) to the PowerPC card test
 * (ppc/cardtest): where the test goes, and what it's told.
 */
#ifndef CT_H
#define CT_H

#define CT_ADDR		0x400000	/* the test's code, linked there (ppc/cardtest/ct.ld) */
#define CT_TX0		24		/* the text's corner: stage2.c's TX0, TY0 */
#define CT_TY0		24

#ifndef __ASSEMBLER__
struct ct_info {			/* (big-endian u32s, the same both sides) */
	unsigned int scr, row, depth, w, h;	/* the screen, as the ROM left it */
	unsigned int cy;		/* the next text line */
	unsigned int font;		/* font8x16, 256 glyphs of 16 rows */
	unsigned int rombase, memtop;
};
#endif
#endif
