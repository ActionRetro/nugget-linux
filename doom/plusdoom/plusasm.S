/*
 * plusasm.S: the Mac Plus Doom's two inner loops, by hand for the 68000
 * (i_vplus.c's): a column of the view, and a row of the screen's blocks.
 * a5 not touched (-msep-data's).
 *
 * Copyright (C) 2026 the Nugget Linux port. GPL-2.0-or-later, as Doom64KB.
 */
#ifndef VW
#error VW (the view's width) wanted
#endif

	.text
	.even

/*
 * void plus_col(uint8_t *dest, const uint8_t *source, const uint8_t *colormap,
 *               uint32_t frac, uint32_t step, int count)
 *   count texels down a column: each source[(frac >> 16) & 127] through
 *   the colormap, into dest, VW apart; frac += step (frac and step: the
 *   C's 16-bit ones, 9 bits of fraction, shifted up 7 -- the texel the
 *   high word, no shifting a pixel)
 */
	.globl	plus_col
	.type	plus_col, @function
plus_col:
	movem.l	%d2-%d4/%a2-%a3,-(%sp)		/* (5: 20 bytes) */
	move.l	24(%sp),%a0			/* dest */
	move.l	28(%sp),%a1			/* source */
	move.l	32(%sp),%a2			/* colormap */
	move.l	36(%sp),%d0			/* frac */
	move.l	40(%sp),%d4			/* step */
	move.l	44(%sp),%d3			/* count (1 .. VH) */
	moveq	#0,%d2				/* (its high bytes: 0, for the colormap's index) */
	/* (unrolled: each texel at its row's offset, no pointer stepped, no
	 * count -- in at the count'th piece from the end, each 22 bytes;
	 * dest less VW * (VH + 1 - count), so the first in writes dest's own
	 * row and none's offset is 0, an instruction the shorter) */
	move.w	#VH+1,%d1
	sub.w	%d3,%d1
	mulu.w	#VW,%d1
	sub.l	%d1,%a0
	move.w	%d3,%d1
	mulu.w	#22,%d1
	lea	2f(%pc),%a3
	sub.l	%d1,%a3
	jmp	(%a3)
1:	.irp	k, 79,78,77,76,75,74,73,72,71,70,69,68,67,66,65,64,63,62,61,60,59,58,57,56,55,54,53,52,51,50,49,48,47,46,45,44,43,42,41,40,39,38,37,36,35,34,33,32,31,30,29,28,27,26,25,24,23,22,21,20,19,18,17,16,15,14,13,12,11,10,9,8,7,6,5,4,3,2,1,0
	swap	%d0
	move.w	%d0,%d1
	swap	%d0
	and.w	#127,%d1
	move.b	(%a1,%d1.w),%d2
	move.b	(%a2,%d2.w),VW*(VH-\k)(%a0)
	add.l	%d4,%d0
	.endr
2:	movem.l	(%sp)+,%d2-%d4/%a2-%a3
	rts

/*
 * void plus_blocks(uint8_t *fb, const uint8_t *view, const uint16_t *text,
 *                  uint32_t *was, int n, const uint16_t *lev, const uint8_t *pairs)
 *   n blocks of the screen across: each 8 x 8 (a byte, 8 rows 64 apart),
 *   2 x 2 of the view's pixels (VW a row). One with text in it: left to
 *   the C (its was marked, to be drawn again once the text's gone).
 *   Its pixels as they were (was): left. Else each pair of pixels
 *   (lev[2p] + lev[2q + 1]: an offset in pairs) its 4 rows' bytes.
 */
	.globl	plus_blocks
	.type	plus_blocks, @function
plus_blocks:
	movem.l	%d2-%d7/%a2-%a4/%a6,-(%sp)	/* (10: 40 bytes) */
	move.l	44(%sp),%a0			/* fb */
	move.l	48(%sp),%a1			/* view */
	move.l	52(%sp),%a2			/* text */
	move.l	56(%sp),%a3			/* was */
	move.l	60(%sp),%d7			/* n */
	move.l	64(%sp),%a4			/* lev */
	move.l	68(%sp),%a6			/* pairs */
	subq.l	#1,%d7
	bmi	9f
	moveq	#0,%d1
	moveq	#0,%d2
1:	tst.b	1(%a2)				/* (text here: the C's) */
	bne	7f
	move.w	(%a1),%d0			/* (its four pixels: the top two, high) */
	swap	%d0
	move.w	VW(%a1),%d0
	cmp.l	(%a3),%d0
	beq	8f				/* (as they were) */
	move.l	%d0,(%a3)
	/* the bottom two (d0's low word): rows 4..7 */
	moveq	#0,%d1				/* (q: its byte alone) */
	move.b	%d0,%d1
	add.w	%d1,%d1
	add.w	%d1,%d1
	move.w	%d0,%d2
	lsr.w	#8,%d2				/* (p) */
	add.w	%d2,%d2
	add.w	%d2,%d2
	move.w	(%a4,%d2.w),%d3			/* (p's, as the left pixel) */
	add.w	2(%a4,%d1.w),%d3		/* (q's, as the right) */
	move.l	(%a6,%d3.w),%d4			/* (its rows: 0 high .. 3 low) */
	move.b	%d4,448(%a0)
	lsr.w	#8,%d4
	move.b	%d4,384(%a0)
	swap	%d4
	move.b	%d4,320(%a0)
	lsr.w	#8,%d4
	move.b	%d4,256(%a0)
	/* the top two: rows 0..3 */
	swap	%d0
	moveq	#0,%d1
	move.b	%d0,%d1
	add.w	%d1,%d1
	add.w	%d1,%d1
	move.w	%d0,%d2
	lsr.w	#8,%d2
	add.w	%d2,%d2
	add.w	%d2,%d2
	move.w	(%a4,%d2.w),%d3
	add.w	2(%a4,%d1.w),%d3
	move.l	(%a6,%d3.w),%d4
	move.b	%d4,192(%a0)
	lsr.w	#8,%d4
	move.b	%d4,128(%a0)
	swap	%d4
	move.b	%d4,64(%a0)
	lsr.w	#8,%d4
	move.b	%d4,(%a0)
	bra	8f
7:	moveq	#-2,%d0				/* (text: drawn again when it's gone) */
	move.l	%d0,(%a3)
8:	addq.l	#1,%a0
	addq.l	#2,%a1
	addq.l	#2,%a2
	addq.l	#4,%a3
	dbra	%d7,1b
9:	movem.l	(%sp)+,%d2-%d7/%a2-%a4/%a6
	rts

/*
 * void plus_blocks_lo(uint8_t *fb, const uint8_t *view, const uint16_t *text,
 *                     uint16_t *was, int n, const uint16_t *lev, const uint8_t *pats)
 *   the same in low detail (Doom's own: the view half as wide, each pixel
 *   twice as wide): a block a pixel across, two down -- the top one its
 *   rows 0..3, the other 4..7 (lev[p]: p's 4 rows' offset in pats)
 */
	.globl	plus_blocks_lo
	.type	plus_blocks_lo, @function
plus_blocks_lo:
	movem.l	%d2-%d7/%a2-%a4/%a6,-(%sp)	/* (10: 40 bytes) */
	move.l	44(%sp),%a0			/* fb */
	move.l	48(%sp),%a1			/* view */
	move.l	52(%sp),%a2			/* text */
	move.l	56(%sp),%a3			/* was */
	move.l	60(%sp),%d7			/* n */
	move.l	64(%sp),%a4			/* lev */
	move.l	68(%sp),%a6			/* pats */
	subq.l	#1,%d7
	bmi	9f
1:	tst.b	1(%a2)				/* (text here: the C's) */
	bne	7f
	moveq	#0,%d0				/* (its two pixels: the top one high) */
	move.b	(%a1),%d0
	lsl.w	#8,%d0
	move.b	VW(%a1),%d0
	cmp.w	(%a3),%d0
	beq	8f				/* (as they were) */
	move.w	%d0,(%a3)
	moveq	#0,%d1				/* the bottom: rows 4..7 */
	move.b	%d0,%d1
	add.w	%d1,%d1
	move.w	(%a4,%d1.w),%d3
	move.l	(%a6,%d3.w),%d4
	move.b	%d4,448(%a0)
	lsr.w	#8,%d4
	move.b	%d4,384(%a0)
	swap	%d4
	move.b	%d4,320(%a0)
	lsr.w	#8,%d4
	move.b	%d4,256(%a0)
	lsr.w	#8,%d0				/* the top: rows 0..3 */
	add.w	%d0,%d0
	move.w	(%a4,%d0.w),%d3
	move.l	(%a6,%d3.w),%d4
	move.b	%d4,192(%a0)
	lsr.w	#8,%d4
	move.b	%d4,128(%a0)
	swap	%d4
	move.b	%d4,64(%a0)
	lsr.w	#8,%d4
	move.b	%d4,(%a0)
	bra	8f
7:	move.w	#-2,(%a3)			/* (text: drawn again when it's gone) */
8:	addq.l	#1,%a0
	addq.l	#1,%a1
	addq.l	#2,%a2
	addq.l	#2,%a3
	dbra	%d7,1b
9:	movem.l	(%sp)+,%d2-%d7/%a2-%a4/%a6
	rts

/*
 * void plus_blocks_lo2(uint8_t *fb, const uint8_t *view, uint32_t *was,
 *                      int n, const uint16_t *lev, const uint8_t *pairs)
 *   low detail, a row with no text: two blocks at a time (n pairs) -- their
 *   four pixels read at once, as plus_blocks reads its, and each row a word
 *   (the pair of patterns: lev[2p] + lev[2q + 1], an offset in pairs)
 */
	.globl	plus_blocks_lo2
	.type	plus_blocks_lo2, @function
plus_blocks_lo2:
	movem.l	%d2-%d7/%a2-%a4/%a6,-(%sp)	/* (10: 40 bytes) */
	move.l	44(%sp),%a0			/* fb */
	move.l	48(%sp),%a1			/* view */
	move.l	52(%sp),%a3			/* was */
	move.l	56(%sp),%d7			/* n */
	move.l	60(%sp),%a4			/* lev */
	move.l	64(%sp),%a6			/* pairs (words: the patterns side by side) */
	subq.l	#1,%d7
	bmi	9f
1:	move.w	(%a1),%d0			/* (the four pixels: the top two, high) */
	swap	%d0
	move.w	VW(%a1),%d0
	cmp.l	(%a3),%d0
	beq	8f
	move.l	%d0,(%a3)
	moveq	#0,%d1				/* the bottom two: rows 4..7 */
	move.b	%d0,%d1
	add.w	%d1,%d1
	add.w	%d1,%d1
	move.w	%d0,%d2
	lsr.w	#8,%d2
	add.w	%d2,%d2
	add.w	%d2,%d2
	move.w	(%a4,%d2.w),%d3
	add.w	2(%a4,%d1.w),%d3
	lea	(%a6,%d3.w),%a2			/* (its 4 rows: words) */
	move.w	(%a2)+,256(%a0)
	move.w	(%a2)+,320(%a0)
	move.w	(%a2)+,384(%a0)
	move.w	(%a2),448(%a0)
	swap	%d0				/* the top two: rows 0..3 */
	moveq	#0,%d1
	move.b	%d0,%d1
	add.w	%d1,%d1
	add.w	%d1,%d1
	move.w	%d0,%d2
	lsr.w	#8,%d2
	add.w	%d2,%d2
	add.w	%d2,%d2
	move.w	(%a4,%d2.w),%d3
	add.w	2(%a4,%d1.w),%d3
	lea	(%a6,%d3.w),%a2
	move.w	(%a2)+,(%a0)
	move.w	(%a2)+,64(%a0)
	move.w	(%a2)+,128(%a0)
	move.w	(%a2),192(%a0)
8:	addq.l	#2,%a0
	addq.l	#2,%a1
	addq.l	#4,%a3
	dbra	%d7,1b
9:	movem.l	(%sp)+,%d2-%d7/%a2-%a4/%a6
	rts

/*
 * uint16_t plus_bspwalk(int32_t x, int32_t y, const mapnode_t *nodes, int nodenum)
 *   R_PointInSubsector's walk down the BSP tree from nodenum to a subsector
 *   (its number, NF_SUBSECTOR off): at each node r_draw.c's R_PointOnSide,
 *   exactly -- its sign test, then muls3216(y' >> 8, dx) >= muls3216(x' >>
 *   8, dy), each 32 x 16 mod 2^32 as the C's. A node: x, y, dx, dy (words
 *   at 0, 2, 4, 6), its children (words at 24, 26); 28 bytes.
 */
	.globl	plus_bspwalk
	.type	plus_bspwalk, @function
plus_bspwalk:
	movem.l	%d2-%d7,-(%sp)			/* (6: 24 bytes) */
	move.l	28(%sp),%d6			/* x */
	move.l	32(%sp),%d7			/* y */
	move.l	36(%sp),%a1			/* nodes */
	move.l	40(%sp),%d2			/* nodenum */
10:	tst.w	%d2
	bmi	19f				/* (NF_SUBSECTOR: there) */
	moveq	#0,%d0
	move.w	%d2,%d0
	mulu.w	#28,%d0
	lea	(%a1,%d0.l),%a0
	move.w	4(%a0),%d3			/* dx */
	move.w	6(%a0),%d4			/* dy */
	bne	12f
	tst.w	%d3
	bne	13f
11:	/* dx 0: ix <= node.x ? dy > 0 : dy < 0 */
	move.l	%d6,%d0
	swap	%d0
	cmp.w	(%a0),%d0
	bgt	1f
	tst.w	%d4
	sgt	%d1
	bra	18f
1:	tst.w	%d4
	smi	%d1
	bra	18f
12:	tst.w	%d3
	beq	11b
	bra	14f
13:	/* dy 0 (dx not): iy <= node.y ? dx < 0 : dx > 0 */
	move.l	%d7,%d0
	swap	%d0
	cmp.w	2(%a0),%d0
	bgt	1f
	tst.w	%d3
	smi	%d1
	bra	18f
1:	tst.w	%d3
	sgt	%d1
	bra	18f
14:	/* x' = x - node.x << 16, y' likewise */
	move.w	(%a0),%d0
	swap	%d0
	clr.w	%d0
	move.l	%d6,%d5
	sub.l	%d0,%d5				/* x' */
	move.w	2(%a0),%d0
	swap	%d0
	clr.w	%d0
	move.l	%d7,%d1
	sub.l	%d0,%d1				/* y' */
	/* (dy ^ dx ^ ix ^ iy) < 0: by the signs, (dy ^ ix) < 0 */
	move.l	%d5,%d0
	swap	%d0				/* ix */
	move.l	%d1,%d2
	swap	%d2				/* iy */
	eor.w	%d0,%d2
	eor.w	%d3,%d2
	eor.w	%d4,%d2
	bpl	15f
	eor.w	%d4,%d0
	smi	%d1
	bra	18f
15:	/* P1 = muls3216(y' >> 8, dx): in d0 */
	asr.l	#8,%d1
	move.w	%d1,%d0
	mulu.w	%d3,%d0
	tst.w	%d3
	bpl	1f
	move.w	%d1,%d2
	swap	%d2
	clr.w	%d2
	sub.l	%d2,%d0
1:	swap	%d1
	muls.w	%d3,%d1
	swap	%d1
	clr.w	%d1
	add.l	%d1,%d0
	/* P2 = muls3216(x' >> 8, dy): in d2 */
	asr.l	#8,%d5
	move.w	%d5,%d2
	mulu.w	%d4,%d2
	tst.w	%d4
	bpl	1f
	move.w	%d5,%d1
	swap	%d1
	clr.w	%d1
	sub.l	%d1,%d2
1:	swap	%d5
	muls.w	%d4,%d5
	swap	%d5
	clr.w	%d5
	add.l	%d5,%d2
	cmp.l	%d2,%d0
	sge	%d1
18:	/* the side (0 or 1): its child */
	andi.w	#1,%d1
	add.w	%d1,%d1
	move.w	24(%a0,%d1.w),%d2
	bra	10b
19:	moveq	#0,%d0
	move.w	%d2,%d0
	andi.w	#0x7fff,%d0
	movem.l	(%sp)+,%d2-%d7
	rts

/*
 * void plus_flat(uint8_t *dest, int color, int count)
 *   a column of one color (a floor's, a ceiling's: FLAT_SPAN), count
 *   (1 .. VH) down from dest, VW apart: four a turn
 */
	.globl	plus_flat
	.type	plus_flat, @function
plus_flat:
	move.l	4(%sp),%a0			/* dest */
	move.l	8(%sp),%d0			/* color */
	move.l	12(%sp),%d1			/* count */
	subq.w	#1,%d1
	bmi	9f
	btst	#0,%d1				/* (count odd .. even: the odd ones first) */
	bne	2f
	move.b	%d0,(%a0)
	lea	VW(%a0),%a0
	subq.w	#1,%d1
	bmi	9f
2:	/* (an even count left, d1 + 1: by twos, then fours) */
	btst	#1,%d1
	bne	3f
	move.b	%d0,(%a0)
	move.b	%d0,VW(%a0)
	lea	2*VW(%a0),%a0
	subq.w	#2,%d1
	bmi	9f
3:	lsr.w	#2,%d1				/* (fours: d1 + 1 of them) */
4:	move.b	%d0,(%a0)
	move.b	%d0,VW(%a0)
	move.b	%d0,2*VW(%a0)
	move.b	%d0,3*VW(%a0)
	lea	4*VW(%a0),%a0
	dbra	%d1,4b
9:	rts
