/*
 * DOOM on the 68030 Macs: the inner loops of the column and span drawing
 * (drawlow.c's R_DrawColumnLow, R_DrawSpanLow, R_DrawColumn and R_DrawSpan
 * set them up). Low
 * detail draws each pixel twice, side by side: a word from cmw, the
 * colormap's colors made words (each byte doubled), in one store.
 *
 * void col_low(unsigned char *dest, int frac, int step, int count,
 *		const unsigned char *src, const unsigned short *cmw)
 * count + 1 pixel pairs down the screen (320 a row); the texture's row
 * frac >> 16, of 128. frac is kept swapped (its row in the low word, its
 * fraction in the high): add.l steps the fraction, its carry in X, and
 * addx.w the row -- the row masked to 128 in place, as Doom's & 127.
 *
 * void span_low(unsigned char *dest, unsigned pos, unsigned step, int count,
 *		 const unsigned char *src, const unsigned short *cmw)
 * count + 1 pairs across; pos and step as R_DrawSpanLow's: x in the top 6
 * bits, y in bits 10-15 (of a flat's 64 x 64).
 *
 * High detail's, each pixel one byte, through the colormap itself:
 * void col_high(unsigned char *dest, int frac, int step, int count,
 *		 const unsigned char *src, const unsigned char *colormap)
 * void span_high(unsigned char *dest, unsigned pos, unsigned step, int count,
 *		  const unsigned char *src, const unsigned char *colormap)
 */
	.text
	.globl	col_low
col_low:
	moveml	%d2-%d5/%a2,%sp@-
	movel	%sp@(24),%a0		/* dest */
	movel	%sp@(28),%d1		/* frac */
	movel	%sp@(32),%d3		/* step */
	movel	%sp@(36),%d4		/* count */
	movel	%sp@(40),%a1		/* src */
	movel	%sp@(44),%a2		/* cmw */
	moveq	#0,%d2
	moveq	#127,%d5
	swap	%d1			/* frac: row.w, fraction high */
	movel	%d3,%d0
	swap	%d0			/* the step's rows: d0.w */
	swap	%d3
	clrw	%d3			/* the step's fraction: d3 high */
1:	andw	%d5,%d1
	moveb	%a1@(0,%d1:w),%d2
	movew	%a2@(0,%d2:w:2),%a0@
	lea	%a0@(320),%a0
	addl	%d3,%d1
	addxw	%d0,%d1
	dbra	%d4,1b
	moveml	%sp@+,%d2-%d5/%a2
	rts

	.globl	col_high
col_high:
	moveml	%d2-%d5/%a2,%sp@-
	movel	%sp@(24),%a0		/* dest */
	movel	%sp@(28),%d1		/* frac */
	movel	%sp@(32),%d3		/* step */
	movel	%sp@(36),%d4		/* count */
	movel	%sp@(40),%a1		/* src */
	movel	%sp@(44),%a2		/* colormap */
	moveq	#0,%d2
	moveq	#127,%d5
	swap	%d1
	movel	%d3,%d0
	swap	%d0
	swap	%d3
	clrw	%d3
1:	andw	%d5,%d1
	moveb	%a1@(0,%d1:w),%d2
	moveb	%a2@(0,%d2:w),%a0@
	lea	%a0@(320),%a0
	addl	%d3,%d1
	addxw	%d0,%d1
	dbra	%d4,1b
	moveml	%sp@+,%d2-%d5/%a2
	rts

	.globl	span_low
span_low:
	moveml	%d2-%d6/%a2,%sp@-
	movel	%sp@(28),%a0		/* dest */
	movel	%sp@(32),%d1		/* pos */
	movel	%sp@(36),%d3		/* step */
	movel	%sp@(40),%d4		/* count */
	movel	%sp@(44),%a1		/* src */
	movel	%sp@(48),%a2		/* cmw */
	moveq	#0,%d6
	movew	#0x0fc0,%d5
1:	movel	%d1,%d0
	lsrl	#4,%d0
	andw	%d5,%d0			/* y: (pos >> 4) & 0x0fc0 */
	movel	%d1,%d2
	roll	#6,%d2
	andiw	#63,%d2			/* x: pos >> 26 */
	orw	%d2,%d0
	moveb	%a1@(0,%d0:w),%d6
	movew	%a2@(0,%d6:w:2),%a0@+
	addl	%d3,%d1
	dbra	%d4,1b
	moveml	%sp@+,%d2-%d6/%a2
	rts

	.globl	span_high
span_high:
	moveml	%d2-%d6/%a2,%sp@-
	movel	%sp@(28),%a0		/* dest */
	movel	%sp@(32),%d1		/* pos */
	movel	%sp@(36),%d3		/* step */
	movel	%sp@(40),%d4		/* count */
	movel	%sp@(44),%a1		/* src */
	movel	%sp@(48),%a2		/* colormap */
	moveq	#0,%d6
	movew	#0x0fc0,%d5
1:	movel	%d1,%d0
	lsrl	#4,%d0
	andw	%d5,%d0			/* y: (pos >> 4) & 0x0fc0 */
	movel	%d1,%d2
	roll	#6,%d2
	andiw	#63,%d2			/* x: pos >> 26 */
	orw	%d2,%d0
	moveb	%a1@(0,%d0:w),%d6
	moveb	%a2@(0,%d6:w),%a0@+
	addl	%d3,%d1
	dbra	%d4,1b
	moveml	%sp@+,%d2-%d6/%a2
	rts
