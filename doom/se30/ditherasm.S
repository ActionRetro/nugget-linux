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
 * void dither_pairs(const unsigned char *src, unsigned char *dst, int two,
 *		     const unsigned long *pt, int bytes)
 * The same for a row whose pixels come in pairs (Low detail's view: each
 * column drawn twice) -- 2 screen bytes from 10 pixels, 5 pairs: 5 lookups,
 * not 10, and no rotating: pt the tables of the row's phase (its first
 * screen row's of the dither's 4), each long the 2 bytes in that row (its
 * high word) and the next (its low). 5 tables of 256: positions 0+1, 2+3
 * of the first byte; the pair across (4 of the first, 0 of the second);
 * 1+2, 3+4 of the second. bytes even.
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
	movel	%sp@(48),%d5		/* two */
	movel	%sp@(52),%a2		/* 0+1 */
	movel	%sp@(56),%d4		/* bytes */
	lea	%a2@(1024),%a3		/* 2+3 */
	lea	%a2@(2048),%a4		/* across */
	lea	%a2@(3072),%a5		/* 1+2 (the second byte) */
	lea	%a2@(4096),%a6		/* 3+4 */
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
	orl	%a4@(0,%d0:w:4),%d1
	moveb	%a0@(6),%d0
	orl	%a5@(0,%d0:w:4),%d1
	moveb	%a0@(8),%d0
	orl	%a6@(0,%d0:w:4),%d1
	lea	%a0@(10),%a0
	swap	%d1
	movew	%d1,%a1@+
	dbra	%d4,1b
	bra	9f
2:	moveb	%a0@,%d0		/* (two) */
	movel	%a2@(0,%d0:w:4),%d1
	moveb	%a0@(2),%d0
	orl	%a3@(0,%d0:w:4),%d1
	moveb	%a0@(4),%d0
	orl	%a4@(0,%d0:w:4),%d1
	moveb	%a0@(6),%d0
	orl	%a5@(0,%d0:w:4),%d1
	moveb	%a0@(8),%d0
	orl	%a6@(0,%d0:w:4),%d1
	lea	%a0@(10),%a0
	movew	%d1,%a1@(64)
	swap	%d1
	movew	%d1,%a1@+
	dbra	%d4,2b
9:	moveml	%sp@+,%d2-%d5/%a2-%a6
	rts
