/*
 * agcopy.S: Super Action Guy's view copy (actionguy.c's view_copy) -- a
 * row of the level's picture onto two of the screen's (its rows drawn
 * twice their height): read once, written twice. 32 bytes at a time with
 * movem (registers saved only then: most runs are short -- a platform, a
 * coin -- and the saving cost more than their copying), then longs two at
 * a time, then a word.
 *
 *   void ag_copy2(unsigned char *d, const unsigned char *s, long n)
 *     n bytes, even (d and s even): to d, and to d + 64 (the next row)
 */
	.text
	.even
	.globl	ag_copy2
ag_copy2:
	move.l	4(%sp),%a1		/* d */
	move.l	8(%sp),%a0		/* s */
	move.l	12(%sp),%d0		/* n */
	moveq	#32,%d1
	cmp.l	%d1,%d0
	jlt	2f
	movem.l	%d2-%d7/%a2,-(%sp)	/* (32 or more: movem) */
1:	movem.l	(%a0)+,%d1-%d7/%a2	/* 8 longs */
	movem.l	%d1-%d7/%a2,(%a1)
	movem.l	%d1-%d7/%a2,64(%a1)
	lea	32(%a1),%a1
	moveq	#32,%d1
	sub.l	%d1,%d0
	cmp.l	%d1,%d0
	jge	1b
	movem.l	(%sp)+,%d2-%d7/%a2
2:	moveq	#8,%d1			/* (two longs at a time) */
	cmp.l	%d1,%d0
	jlt	3f
	move.l	(%a0)+,%d1
	move.l	%d1,64(%a1)
	move.l	%d1,(%a1)+
	move.l	(%a0)+,%d1
	move.l	%d1,64(%a1)
	move.l	%d1,(%a1)+
	subq.l	#8,%d0
	jra	2b
3:	subq.l	#4,%d0			/* (a long) */
	jlt	4f
	move.l	(%a0)+,%d1
	move.l	%d1,64(%a1)
	move.l	%d1,(%a1)+
	jra	3b
4:	addq.l	#4,%d0			/* (a word) */
	jeq	5f
	move.w	(%a0),%d1
	move.w	%d1,(%a1)
	move.w	%d1,64(%a1)
5:	rts

/*
 * The view's rows, a band of them (a tile's rows of the level), from the
 * ring onto the page: each ring row onto two of the screen's, and only
 * where there's something -- its 16 cells (4 bytes each, a 32-pixel tile's
 * width) copied if they have white in them now (nm), made black if the
 * page had white there before (in pm) and hasn't now; nothing else written.
 * A row with 7 cells or more to draw: copied whole with movem (the cells
 * between as the ring has them -- black, as the page has them already;
 * about as quick as six cells one by one).
 *
 *   void ag_rows(u8 *d, const u8 *s, long sb, long n, const u16 *nmr,
 *                long tr, u16 *pm, long all)
 *     d: the page's first row of them (even); s: the ring's row (its rows
 *     RS = 84 bytes: 80 and, again, the first 4 -- a cell's long read
 *     across the end in one); sb: the view's first byte in it (even, under
 *     80); n: row pairs; nmr: each of the tile's 16 rows' cells with white;
 *     tr: the first of those; pm: the page's cells as drawn (n of them,
 *     made nm's); all: every cell drawn
 */
	.even
	.globl	ag_rows
ag_rows:
	movem.l	%d2-%d7/%a2-%a6,-(%sp)	/* (11: 44 bytes) */
	move.l	48(%sp),%a1		/* d */
	move.l	52(%sp),%a0		/* s */
	move.l	56(%sp),%d7		/* sb */
	move.l	60(%sp),%d6		/* n */
	move.l	64(%sp),%a2		/* nmr */
	move.l	68(%sp),%d5		/* tr */
	move.l	72(%sp),%a3		/* pm */
	move.l	76(%sp),%a5		/* all */
	tst.l	%d6
	jle	9f
1:	move.w	%d5,%d0			/* nm: this tile row's cells */
	and.w	#15,%d0
	add.w	%d0,%d0
	move.w	0(%a2,%d0.w),%d3
	move.w	%d3,%d2			/* need: now's, and the page's before */
	or.w	(%a3),%d2
	cmp.w	#0,%a5
	jeq	2f
	moveq	#-1,%d2
2:	move.w	%d3,(%a3)+
	tst.w	%d2
	jeq	8f			/* (sky: nothing) */
	moveq	#0,%d0			/* (its cells to draw: counted) */
	move.b	%d2,%d0
	lea	popc(%pc),%a4
	move.b	0(%a4,%d0.w),%d1
	move.w	%d2,%d0
	lsr.w	#8,%d0
	add.b	0(%a4,%d0.w),%d1
	cmp.b	#7,%d1
	jcs	5f
	/* all of it: the ring's bytes sb to 80, then from 0 -- movem */
	movem.l	%d4-%d7/%a2-%a3,-(%sp)
	move.l	%a1,%a4
	lea	0(%a0,%d7.w),%a6
	moveq	#80,%d1
	sub.w	%d7,%d1			/* (the first part's length) */
	cmp.w	#64,%d1
	jle	3f
	moveq	#64,%d1
3:	move.w	%d1,-(%sp)
	jbsr	20f
	move.w	(%sp)+,%d1
	move.l	%a0,%a6
	neg.w	%d1
	add.w	#64,%d1			/* (what's left, from the ring's start) */
	jbsr	20f
	movem.l	(%sp)+,%d4-%d7/%a2-%a3
	jra	8f
	/* some of it: cell by cell */
5:	move.l	%a1,%a4
	move.w	%d7,%d1
6:	btst	#0,%d2
	jeq	7f
	btst	#0,%d3
	jeq	61f
	move.l	0(%a0,%d1.w),%d0
	jra	62f
61:	moveq	#-1,%d0			/* (black) */
62:	move.l	%d0,(%a4)
	move.l	%d0,64(%a4)
7:	addq.l	#4,%a4
	addq.w	#4,%d1
	cmp.w	#80,%d1
	jlt	71f
	sub.w	#80,%d1
71:	lsr.w	#1,%d3
	lsr.w	#1,%d2
	jne	6b
8:	lea	128(%a1),%a1		/* the next row pair */
	lea	84(%a0),%a0
	addq.l	#1,%d5
	subq.l	#1,%d6
	jne	1b
9:	movem.l	(%sp)+,%d2-%d7/%a2-%a6
	rts

/* (each byte's bits set) */
popc:	.irp	h,0,1,1,2,1,2,2,3,1,2,2,3,2,3,3,4
	.irp	l,0,1,1,2,1,2,2,3,1,2,2,3,2,3,3,4
	.byte	\h+\l
	.endr
	.endr
	.even

/* (d1 bytes, even, from a6 to a4 and a4 + 64: movem, longs, a word) */
20:	cmp.w	#32,%d1
	jlt	21f
	movem.l	(%a6)+,%d0/%d2-%d7/%a2
	movem.l	%d0/%d2-%d7/%a2,(%a4)
	movem.l	%d0/%d2-%d7/%a2,64(%a4)
	lea	32(%a4),%a4
	sub.w	#32,%d1
	jra	20b
21:	cmp.w	#4,%d1
	jlt	22f
	move.l	(%a6)+,%d0
	move.l	%d0,64(%a4)
	move.l	%d0,(%a4)+
	subq.w	#4,%d1
	jra	21b
22:	tst.w	%d1
	jeq	23f
	move.w	(%a6)+,%d0		/* (a4 past it too: the wrap's second part */
	move.w	%d0,64(%a4)		/* goes on from there) */
	move.w	%d0,(%a4)+
23:	rts
