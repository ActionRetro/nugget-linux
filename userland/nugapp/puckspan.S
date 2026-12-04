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

	.section .note.GNU-stack,"",@progbits	/* (no executable stack: the linker asks) */
