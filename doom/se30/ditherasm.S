/*
 * DOOM on the 68030 Macs: the screen dithered (doomnug.c's DG_DrawFrame).
 * Each screen byte is 5 of Doom's pixels, each looked up in its place's
 * table (slot4: 5 of 256 longs, one after the other) and OR'd: a long of
 * that byte in each of the dither's 4 rows. The tables in address
 * registers, the index register's upper bytes clear once (a byte moved in
 * leaves them).
 */
	.text
/*
 * void dither_rows(const unsigned char *src, unsigned char *dst, int rot,
 *		    int two, const unsigned long *slots, int bytes)
 * A Doom row straight onto its 1 or 2 screen rows (two: dst and dst + 64),
 * no longs in between: each byte's 5 lookups OR'd (its 4 dither rows, a
 * long), rotated left by rot (8 x (the row's phase + 1)) so its row's byte
 * is the low one -- and 8 more for the next row's.
 *
 * void dither_pairs(const unsigned char *src, unsigned char *dst, int rot,
 *		     int two, const unsigned long *pt, int bytes)
 * The same for a row whose pixels come in pairs (Low detail's view: each
 * column drawn twice) -- 2 screen bytes from 10 pixels, 5 pairs: 6 lookups,
 * not 10. pt: 4 tables of the pairs (positions 0+1, 2+3 of the first byte;
 * 1+2, 3+4 of the second), then the pair across them, 8 bytes a color (its
 * last position in the first byte, its first in the second). bytes even.
 */
	.globl	dither_rows
dither_rows:
	moveml	%d2-%d5/%a2-%a6,%sp@-
	movel	%sp@(40),%a0		/* src */
	movel	%sp@(44),%a1		/* dst */
	movel	%sp@(48),%d3		/* rot */
	movel	%sp@(52),%d5		/* two */
	movel	%sp@(56),%a2		/* the 5 tables */
	movel	%sp@(60),%d4		/* bytes */
	lea	%a2@(1024),%a3
	lea	%a2@(2048),%a4
	lea	%a2@(3072),%a5
	lea	%a2@(4096),%a6
	moveq	#0,%d0
	subql	#1,%d4
	bmi	9f
	tstl	%d5
	bne	2f
1:	moveb	%a0@+,%d0		/* (one row) */
	movel	%a2@(0,%d0:w:4),%d1
	moveb	%a0@+,%d0
	orl	%a3@(0,%d0:w:4),%d1
	moveb	%a0@+,%d0
	orl	%a4@(0,%d0:w:4),%d1
	moveb	%a0@+,%d0
	orl	%a5@(0,%d0:w:4),%d1
	moveb	%a0@+,%d0
	orl	%a6@(0,%d0:w:4),%d1
	roll	%d3,%d1
	moveb	%d1,%a1@+
	dbra	%d4,1b
	bra	9f
2:	moveb	%a0@+,%d0		/* (two) */
	movel	%a2@(0,%d0:w:4),%d1
	moveb	%a0@+,%d0
	orl	%a3@(0,%d0:w:4),%d1
	moveb	%a0@+,%d0
	orl	%a4@(0,%d0:w:4),%d1
	moveb	%a0@+,%d0
	orl	%a5@(0,%d0:w:4),%d1
	moveb	%a0@+,%d0
	orl	%a6@(0,%d0:w:4),%d1
	roll	%d3,%d1
	moveb	%d1,%a1@
	roll	#8,%d1
	moveb	%d1,%a1@(64)
	addql	#1,%a1
	dbra	%d4,2b
9:	moveml	%sp@+,%d2-%d5/%a2-%a6
	rts

	.globl	dither_pairs
dither_pairs:
	moveml	%d2-%d5/%a2-%a6,%sp@-
	movel	%sp@(40),%a0		/* src */
	movel	%sp@(44),%a1		/* dst */
	movel	%sp@(48),%d3		/* rot */
	movel	%sp@(52),%d5		/* two */
	movel	%sp@(56),%a2		/* 0+1 */
	movel	%sp@(60),%d4		/* bytes */
	lea	%a2@(1024),%a3		/* 2+3 */
	lea	%a2@(2048),%a4		/* 1+2 (the second byte) */
	lea	%a2@(3072),%a5		/* 3+4 */
	lea	%a2@(4096),%a6		/* across: 8 bytes a color */
	moveq	#0,%d0
	lsrl	#1,%d4
	subql	#1,%d4
	bmi	9f
	tstl	%d5
	bne	2f
1:	moveb	%a0@,%d0		/* (one row) */
	movel	%a2@(0,%d0:w:4),%d1
	moveb	%a0@(2),%d0
	orl	%a3@(0,%d0:w:4),%d1
	moveb	%a0@(4),%d0
	orl	%a6@(0,%d0:w:8),%d1
	movel	%a6@(4,%d0:w:8),%d2
	moveb	%a0@(6),%d0
	orl	%a4@(0,%d0:w:4),%d2
	moveb	%a0@(8),%d0
	orl	%a5@(0,%d0:w:4),%d2
	lea	%a0@(10),%a0
	roll	%d3,%d1
	moveb	%d1,%a1@+
	roll	%d3,%d2
	moveb	%d2,%a1@+
	dbra	%d4,1b
	bra	9f
2:	moveb	%a0@,%d0		/* (two) */
	movel	%a2@(0,%d0:w:4),%d1
	moveb	%a0@(2),%d0
	orl	%a3@(0,%d0:w:4),%d1
	moveb	%a0@(4),%d0
	orl	%a6@(0,%d0:w:8),%d1
	movel	%a6@(4,%d0:w:8),%d2
	moveb	%a0@(6),%d0
	orl	%a4@(0,%d0:w:4),%d2
	moveb	%a0@(8),%d0
	orl	%a5@(0,%d0:w:4),%d2
	lea	%a0@(10),%a0
	roll	%d3,%d1
	moveb	%d1,%a1@
	roll	#8,%d1
	moveb	%d1,%a1@(64)
	roll	%d3,%d2
	moveb	%d2,%a1@(1)
	roll	#8,%d2
	moveb	%d2,%a1@(65)
	addql	#2,%a1
	dbra	%d4,2b
9:	moveml	%sp@+,%d2-%d5/%a2-%a6
	rts
