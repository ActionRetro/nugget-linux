/*
 * gbcview.S: Great Borrow Car 6's drawing (gbcity.c), by hand for the 68000:
 * the city's view from the ring it's kept in, onto a page; a frame's rows
 * onto it; and a tile into the ring (and its copies along). Not a5
 * touched: -msep-data's.
 *
 *   void gbc_view(unsigned char *d, const unsigned char *ring, long b0,
 *                 long row0, long rows)
 *     rows of 64 bytes onto d (64 apart), each from the ring's row (68
 *     bytes, 368 of them, from row0 on and round): its bytes b0 to 68,
 *     then from 0 (b0 even)
 *
 *   void gbc_rows(unsigned char *d, const unsigned char *v,
 *                 const unsigned char *m, long wb, long rows)
 *     rows of wb bytes: each byte of d, its m bits cleared, v's set (d's
 *     rows 64 apart; v's and m's one after another)
 */
#define RB	68
#define RR	368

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

/*
 *   void gbc_put(const unsigned short *o, unsigned char *pa,
 *                unsigned char *pb, long s)
 *     a tile's 16 rows (o) into a ring s pixels along and that ring a byte
 *     along: each row over three bytes, the outer two shared with the
 *     tiles beside it -- pa[-1] its top s bits (the rest kept), pa[0] the
 *     next 8, pa[1] the rest (its low 8 - s kept); pb the same a byte
 *     back (pb[-2], pb[-1], pb[0]). s 2, 4, 6, or 8 (the ring itself: pa
 *     its b0 + 1). Rows RB apart. (In C: ~1300 cycles a row, its bytes
 *     reached through the rings' indexes; here and.b and or.b straight to
 *     them, ~220.)
 */
	.even
	.globl	gbc_put
	.type	gbc_put, @function
gbc_put:
	movem.l	%d2-%d7/%a2,-(%sp)	/* (7: 28 bytes) */
	move.l	32(%sp),%a0		/* o */
	move.l	36(%sp),%a1		/* pa */
	move.l	40(%sp),%a2		/* pb */
	move.l	44(%sp),%d3		/* s */
	moveq	#8,%d5
	sub.l	%d3,%d5			/* 8 - s */
	moveq	#1,%d6			/* the left byte's kept: ~((1 << s) - 1) */
	lsl.l	%d3,%d6
	subq.l	#1,%d6
	not.l	%d6
	move.l	#0xff,%d7		/* the right byte's kept: 0xff >> (8 - s) */
	lsr.l	%d5,%d7
	moveq	#15,%d4
1:	move.w	(%a0)+,%d0		/* w */
	move.w	%d0,%d1
	lsr.w	#8,%d1
	lsr.w	%d5,%d1			/* w >> (16 - s) */
	move.w	%d0,%d2
	lsr.w	%d5,%d2			/* w >> (8 - s) */
	lsl.w	%d3,%d0			/* w << s */
	and.b	%d6,-1(%a1)
	or.b	%d1,-1(%a1)
	move.b	%d2,(%a1)
	and.b	%d7,1(%a1)
	or.b	%d0,1(%a1)
	and.b	%d6,-2(%a2)
	or.b	%d1,-2(%a2)
	move.b	%d2,-1(%a2)
	and.b	%d7,(%a2)
	or.b	%d0,(%a2)
	lea	RB(%a1),%a1
	lea	RB(%a2),%a2
	dbra	%d4,1b
	movem.l	(%sp)+,%d2-%d7/%a2
	rts
	.size	gbc_put, . - gbc_put

.section .note.GNU-stack,"",@progbits	/* (no executable stack: the linker asks) */
