/*
 * Chuck-a-Puck's innermost drawing, by hand for the 68000 (Nugget Linux):
 * a span of a row of its tile (chuckapuck.c's put, which cuts it to the
 * tile first). In C this was ~60 instructions a span, a few hundred spans
 * a frame, most of the frame. Only d0, d1, a0, a1 and the saved ones
 * touched (not a5: -msep-data's). Branches to local labels only.
 */
	.text

/*
 * void span(unsigned char *row, long a, long b, long pat)
 * Bits a to b - 1 of row (0 <= a < b; bit 0 the first byte's top bit) made
 * pat's (its low byte: 0xff black, 0 white, a gray's 0xaa or 0x55).
 */
	.globl	span
	.type	span, @function
span:
	movem.l	%d2-%d4,-(%sp)		/* (the arguments now from 16(sp)) */
	move.l	16(%sp),%a0		/* row */
	move.l	20(%sp),%d0		/* a */
	move.l	24(%sp),%d1		/* b */
	move.l	28(%sp),%d2		/* pat */
	subq.l	#1,%d1			/* (b - 1: the last bit) */
	move.l	%d0,%d3
	lsr.l	#3,%d3			/* the first byte */
	lea	0(%a0,%d3.l),%a1
	move.l	%d1,%d4
	lsr.l	#3,%d4
	sub.l	%d3,%d4			/* bytes from the first to the last */
	and.w	#7,%d0			/* the first's mask: 0xff >> (a & 7) */
	moveq	#-1,%d3
	lsr.b	%d0,%d3
	and.w	#7,%d1			/* the last's: 0xff << (7 - ((b - 1) & 7)) */
	moveq	#7,%d0
	sub.w	%d1,%d0
	moveq	#-1,%d1
	lsl.b	%d0,%d1
	tst.l	%d4
	jne	1f
	and.b	%d1,%d3			/* (one byte: both masks) */
	jra	3f
1:	move.b	(%a1),%d0		/* the first byte: (b ^ pat) & m, back in */
	eor.b	%d2,%d0
	and.b	%d3,%d0
	eor.b	%d0,(%a1)+
	subq.l	#2,%d4			/* (those between, less one: dbra's) */
	jmi	2f
4:	move.b	%d2,(%a1)+
	dbra	%d4,4b
2:	move.b	%d1,%d3			/* the last */
3:	move.b	(%a1),%d0
	eor.b	%d2,%d0
	and.b	%d3,%d0
	eor.b	%d0,(%a1)
	movem.l	(%sp)+,%d2-%d4
	rts
	.size	span, . - span

/*
 * void row_spans(unsigned char *row, const short *x0, const short *x1,
 *                const unsigned char *c, long n, long off, long w, long gray)
 * A thing's n spans in a row of the tile at once (each its x0 + off to its
 * x1 + off, cut to 0..w; its color c: 1 black, 0 white, else the gray):
 * a call a span, and C's cutting for each, was most of a frame's time.
 */
	.globl	row_spans
	.type	row_spans, @function
row_spans:
	movem.l	%d2-%d7/%a2-%a4,-(%sp)	/* (the arguments now from 40(sp)) */
	move.l	40(%sp),%a0		/* row */
	move.l	44(%sp),%a2		/* x0 */
	move.l	48(%sp),%a3		/* x1 */
	move.l	52(%sp),%a4		/* c */
	move.l	56(%sp),%d7		/* n */
	move.l	60(%sp),%d5		/* off */
	move.l	64(%sp),%d6		/* w */
	subq.l	#1,%d7
	jmi	9f
1:	move.w	(%a2)+,%d0		/* a */
	ext.l	%d0
	add.l	%d5,%d0
	move.w	(%a3)+,%d1		/* b */
	ext.l	%d1
	add.l	%d5,%d1
	move.b	(%a4)+,%d2		/* its color */
	tst.l	%d0
	jpl	2f
	moveq	#0,%d0
2:	cmp.l	%d6,%d1
	jle	3f
	move.l	%d6,%d1
3:	cmp.l	%d1,%d0
	jge	8f			/* (nothing of it here) */
	cmp.b	#1,%d2			/* its pattern */
	jne	4f
	moveq	#-1,%d2
	jra	5f
4:	tst.b	%d2
	jeq	5f
	move.l	68(%sp),%d2
5:	subq.l	#1,%d1			/* (as span, above) */
	move.l	%d0,%d3
	lsr.l	#3,%d3
	lea	0(%a0,%d3.l),%a1
	move.l	%d1,%d4
	lsr.l	#3,%d4
	sub.l	%d3,%d4
	and.w	#7,%d0
	moveq	#-1,%d3
	lsr.b	%d0,%d3
	and.w	#7,%d1
	moveq	#7,%d0
	sub.w	%d1,%d0
	moveq	#-1,%d1
	lsl.b	%d0,%d1
	tst.l	%d4
	jne	6f
	and.b	%d1,%d3
	jra	7f
6:	move.b	(%a1),%d0
	eor.b	%d2,%d0
	and.b	%d3,%d0
	eor.b	%d0,(%a1)+
	subq.l	#2,%d4
	jmi	10f
11:	move.b	%d2,(%a1)+
	dbra	%d4,11b
10:	move.b	%d1,%d3
7:	move.b	(%a1),%d0
	eor.b	%d2,%d0
	and.b	%d3,%d0
	eor.b	%d0,(%a1)
8:	dbra	%d7,1b
9:	movem.l	(%sp)+,%d2-%d7/%a2-%a4
	rts
	.size	row_spans, . - row_spans

/*
 * void row_copy(unsigned char *dst, const unsigned char *src, long n)
 * The table's row into the tile's: longs when both are even (the library's
 * memcpy, for these few bytes, cost as much as the row's drawing)
 */
	.globl	row_copy
	.type	row_copy, @function
row_copy:
	move.l	4(%sp),%a0
	move.l	8(%sp),%a1
	move.l	12(%sp),%d0
	move.l	%a0,%d1
	btst	#0,%d1
	jne	3f			/* (odd: a byte at a time) */
	move.l	%a1,%d1
	btst	#0,%d1
	jne	3f
	move.l	%d0,%d1
	lsr.l	#2,%d1
	subq.l	#1,%d1
	jmi	2f
1:	move.l	(%a1)+,(%a0)+
	dbra	%d1,1b
2:	and.l	#3,%d0
3:	subq.l	#1,%d0
	jmi	5f
4:	move.b	(%a1)+,(%a0)+
	dbra	%d0,4b
5:	rts
	.size	row_copy, . - row_copy

/*
 * void sprite_put(unsigned char *dst, const unsigned char *im,
 *                 const unsigned char *b, long n)
 * A row of a picture already shifted to where it goes: each of n bytes,
 * dst's kept where im (the mask, inverted) has 1s, b's exclusive-ored in
 * (its black inverting what's under it) -- your
 * paddle, a call a row (its shifting once, kept: chuckapuck.c's
 * sprite_shift).
 */
	.globl	sprite_put
	.type	sprite_put, @function
sprite_put:
	movem.l	%d2/%a2,-(%sp)		/* (the arguments now from 12(sp)) */
	move.l	12(%sp),%a0
	move.l	16(%sp),%a1
	move.l	20(%sp),%a2		/* b */
	move.l	24(%sp),%d1
	subq.l	#1,%d1
	jmi	2f
1:	move.b	(%a0),%d0
	and.b	(%a1)+,%d0
	move.b	(%a2)+,%d2
	eor.b	%d2,%d0
	move.b	%d0,(%a0)+
	dbra	%d1,1b
2:	movem.l	(%sp)+,%d2/%a2
	rts
	.size	sprite_put, . - sprite_put

/*
 * void paint_row(unsigned char *dst, const unsigned char *bg,
 *                const unsigned char *im, const unsigned char *b, long n)
 * Your paddle's row on the screen itself, in one pass: each of n bytes the
 * table's (bg), kept where im (the mask, inverted) has 1s, the paddle's
 * (b) exclusive-ored in -- the table under it and the paddle at once, no tile, no
 * copy of it after (chuckapuck.c's paddle_direct).
 */
	.globl	paint_row
	.type	paint_row, @function
paint_row:
	movem.l	%d2/%a2-%a3,-(%sp)	/* (the arguments now from 16(sp)) */
	move.l	16(%sp),%a0		/* dst */
	move.l	20(%sp),%a1		/* bg */
	move.l	24(%sp),%a2		/* im */
	move.l	28(%sp),%a3		/* b */
	move.l	32(%sp),%d1
	subq.l	#1,%d1
	jmi	2f
1:	move.b	(%a1)+,%d0
	and.b	(%a2)+,%d0
	move.b	(%a3)+,%d2
	eor.b	%d2,%d0
	move.b	%d0,(%a0)+
	dbra	%d1,1b
2:	movem.l	(%sp)+,%d2/%a2-%a3
	rts
	.size	paint_row, . - paint_row

	.section .note.GNU-stack,"",@progbits	/* (no executable stack: the linker asks) */
