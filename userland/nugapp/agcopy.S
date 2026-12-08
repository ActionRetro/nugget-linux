/*
 * agcopy.S: Super Action Guy's view copy (actionguy.c's view_copy) -- a
 * row of the level's picture onto two of the screen's (its rows drawn
 * twice their height), 32 bytes at a time with movem: read once, written
 * twice. The 68000's fastest copy; C's long-at-a-time loop took twice as
 * long, and a byte-at-a-time copy (an odd address) four times.
 *
 *   void ag_copy2(unsigned char *d, const unsigned char *s, long n)
 *     n bytes, even (d and s even): to d, and to d + 64 (the next row)
 */
	.text
	.even
	.globl	ag_copy2
ag_copy2:
	movem.l	%d2-%d7/%a2,-(%sp)	/* (7 saved: 28 bytes) */
	move.l	32(%sp),%a1		/* d */
	move.l	36(%sp),%a0		/* s */
	move.l	40(%sp),%d0		/* n */
1:	moveq	#32,%d1
	cmp.l	%d1,%d0
	jlt	2f
	movem.l	(%a0)+,%d1-%d7/%a2	/* 8 longs */
	movem.l	%d1-%d7/%a2,(%a1)
	movem.l	%d1-%d7/%a2,64(%a1)
	lea	32(%a1),%a1
	moveq	#32,%d1
	sub.l	%d1,%d0
	jra	1b
2:	moveq	#4,%d1
	cmp.l	%d1,%d0
	jlt	3f
	move.l	(%a0)+,%d1
	move.l	%d1,64(%a1)
	move.l	%d1,(%a1)+
	subq.l	#4,%d0
	jra	2b
3:	tst.l	%d0
	jeq	4f
	move.w	(%a0),%d1
	move.w	%d1,(%a1)
	move.w	%d1,64(%a1)
4:	movem.l	(%sp)+,%d2-%d7/%a2
	rts
