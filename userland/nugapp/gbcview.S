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
/* (a row: its first part by a jump into one row of moves, its second by a
 * jump into another; each part a word longer when it's 2 bytes past longs:
 * so a pair of each, picked once) */
gbc_view:
	movem.l	%d2-%d7/%a2-%a4,-(%sp)	/* (9: 36 bytes) */
	move.l	40(%sp),%a1		/* d */
	move.l	44(%sp),%d4		/* ring */
	move.l	48(%sp),%d6		/* b0 */
	move.l	52(%sp),%d0		/* row0 */
	move.l	56(%sp),%d7		/* rows */
	mulu.w	#RB,%d0
	move.l	%d4,%a0
	add.l	%d0,%a0			/* (the row's start in the ring) */
	move.l	%d4,%d5
	add.l	#RB*RR,%d5		/* (the ring's end) */
	moveq	#RB,%d1			/* the first part: 68 - b0, at most 64 */
	sub.l	%d6,%d1
	moveq	#64,%d0
	cmp.l	%d0,%d1
	jle	1f
	move.l	%d0,%d1
1:	moveq	#64,%d2			/* (the second: the rest) */
	sub.l	%d1,%d2
	lea	a_end(%pc),%a3		/* (where to jump in: 2 bytes a long back from the end) */
	btst	#1,%d1
	jeq	2f
	lea	aw_end(%pc),%a3
2:	lsr.l	#2,%d1
	add.l	%d1,%d1
	sub.l	%d1,%a3
	lea	b_end(%pc),%a4
	btst	#1,%d2
	jeq	3f
	lea	bw_end(%pc),%a4
3:	lsr.l	#2,%d2
	add.l	%d2,%d2
	sub.l	%d2,%a4
	subq.l	#1,%d7
	jmi	9f
row:	lea	0(%a0,%d6.l),%a2
	jmp	(%a3)
	.rept	16
	move.l	(%a2)+,(%a1)+
	.endr
a_end:	move.l	%a0,%a2
	jmp	(%a4)
	.rept	16
	move.l	(%a2)+,(%a1)+
	.endr
aw_end:	move.w	(%a2)+,(%a1)+
	move.l	%a0,%a2
	jmp	(%a4)
	.rept	16
	move.l	(%a2)+,(%a1)+
	.endr
b_end:	jra	next
	.rept	16
	move.l	(%a2)+,(%a1)+
	.endr
bw_end:	move.w	(%a2)+,(%a1)+
next:	lea	RB(%a0),%a0		/* (the ring's next row, round) */
	cmp.l	%a0,%d5
	jhi	4f
	move.l	%d4,%a0
4:	dbra	%d7,row
9:	movem.l	(%sp)+,%d2-%d7/%a2-%a4
	rts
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
