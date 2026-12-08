/*
 * gbcview.S: Great Borrow Car 6's drawing (gbc.c), by hand for the 68000:
 * the city's view from the ring it's kept in, onto a page; and a frame's
 * rows onto it. Not a5 touched: -msep-data's.
 *
 *   void gbc_view(unsigned char *d, const unsigned char *ring, long b0,
 *                 long row0, long rows)
 *     rows of 64 bytes onto d (64 apart), each from the ring's row (68
 *     bytes, 352 of them, from row0 on and round): its bytes b0 to 68,
 *     then from 0 (b0 even)
 *
 *   void gbc_rows(unsigned char *d, const unsigned char *v,
 *                 const unsigned char *m, long wb, long rows)
 *     rows of wb bytes: each byte of d, its m bits cleared, v's set (d's
 *     rows 64 apart; v's and m's one after another)
 */
#define RB	68
#define RR	352

	.text
	.even
	.globl	gbc_view
	.type	gbc_view, @function
gbc_view:
	movem.l	%d2-%d7/%a2-%a4,-(%sp)	/* (9: 36 bytes) */
	move.l	40(%sp),%a1		/* d */
	move.l	44(%sp),%a4		/* ring */
	move.l	48(%sp),%d6		/* b0 */
	move.l	52(%sp),%d5		/* row0 */
	move.l	56(%sp),%d7		/* rows */
	moveq	#RB,%d4			/* the first part: 68 - b0, at most 64 */
	sub.l	%d6,%d4
	moveq	#64,%d0
	cmp.l	%d0,%d4
	jle	1f
	move.l	%d0,%d4
1:	moveq	#64,%d3			/* (the second: the rest, from 0) */
	sub.l	%d4,%d3
	lea	cp_end(%pc),%a3
	subq.l	#1,%d7
	jmi	9f
2:	move.l	%d5,%d0			/* the ring's row */
	mulu.w	#RB,%d0
	lea	0(%a4,%d0.l),%a0
	lea	0(%a0,%d6.l),%a2
	move.l	%d4,%d1
	jbsr	cp
	move.l	%a0,%a2
	move.l	%d3,%d1
	jbsr	cp
	addq.l	#1,%d5
	cmp.l	#RR,%d5
	jlt	3f
	moveq	#0,%d5
3:	dbra	%d7,2b
9:	movem.l	(%sp)+,%d2-%d7/%a2-%a4
	rts

/* (d1 bytes, even, from a2 to a1: longs, by a jump into the row of them,
 * then a word) */
cp:	move.l	%d1,%d2
	lsr.l	#2,%d2			/* (longs) */
	add.l	%d2,%d2			/* (2 bytes each move) */
	neg.l	%d2
	jmp	0(%a3,%d2.l)
	.rept	16
	move.l	(%a2)+,(%a1)+
	.endr
cp_end:	btst	#1,%d1
	jeq	4f
	move.w	(%a2)+,(%a1)+
4:	rts
	.size	gbc_view, . - gbc_view

	.even
	.globl	gbc_rows
	.type	gbc_rows, @function
gbc_rows:
	movem.l	%d2-%d4/%a2,-(%sp)	/* (4: 16 bytes) */
	move.l	20(%sp),%a2		/* d */
	move.l	24(%sp),%a0		/* v */
	move.l	28(%sp),%a1		/* m */
	move.l	32(%sp),%d2		/* wb */
	move.l	36(%sp),%d3		/* rows */
	moveq	#64,%d4
	sub.l	%d2,%d4			/* (a row's end to the next's start) */
	subq.w	#1,%d2
	jmi	9f
	subq.w	#1,%d3
	jmi	9f
1:	move.w	%d2,%d1
2:	move.b	(%a1)+,%d0
	not.b	%d0
	and.b	%d0,(%a2)
	move.b	(%a0)+,%d0
	or.b	%d0,(%a2)+
	dbra	%d1,2b
	add.l	%d4,%a2
	dbra	%d3,1b
9:	movem.l	(%sp)+,%d2-%d4/%a2
	rts
	.size	gbc_rows, . - gbc_rows

.section .note.GNU-stack,"",@progbits	/* (no executable stack: the linker asks) */
