/*
 * DOOM on the 68030 Macs: the screen dithered (doomnug.c's DG_DrawFrame).
 *
 * void dither_src(const unsigned char *src, unsigned long *g,
 *		   const unsigned long *slots, int bytes)
 * A Doom row looked up: each screen byte's 5 of Doom's pixels in their 5
 * tables (slot4: 5 of 256 longs, one after the other) and OR'd, a long of
 * that byte in each of the dither's 4 rows. The tables in address
 * registers, the index register's upper bytes clear once (a byte moved in
 * leaves them).
 *
 * void dither_out(const unsigned char *g, unsigned char *dst, int bytes)
 * A screen row from them: every 4th byte of g (g + its row of the 4).
 * bytes a multiple of 4.
 */
	.text
	.globl	dither_src
dither_src:
	moveml	%d2/%a2-%a6,%sp@-
	movel	%sp@(28),%a0		/* src */
	movel	%sp@(32),%a1		/* g */
	movel	%sp@(36),%a2		/* the 5 tables */
	movel	%sp@(40),%d2		/* bytes */
	lea	%a2@(1024),%a3
	lea	%a2@(2048),%a4
	lea	%a2@(3072),%a5
	lea	%a2@(4096),%a6
	moveq	#0,%d0
	subql	#1,%d2
	bmi	2f
1:	moveb	%a0@+,%d0
	movel	%a2@(0,%d0:w:4),%d1
	moveb	%a0@+,%d0
	orl	%a3@(0,%d0:w:4),%d1
	moveb	%a0@+,%d0
	orl	%a4@(0,%d0:w:4),%d1
	moveb	%a0@+,%d0
	orl	%a5@(0,%d0:w:4),%d1
	moveb	%a0@+,%d0
	orl	%a6@(0,%d0:w:4),%d1
	movel	%d1,%a1@+
	dbra	%d2,1b
2:	moveml	%sp@+,%d2/%a2-%a6
	rts

	.globl	dither_out
dither_out:
	movel	%sp@(4),%a0		/* g + row */
	movel	%sp@(8),%a1		/* dst */
	movel	%sp@(12),%d0		/* bytes */
	lsrl	#2,%d0
	subql	#1,%d0
	bmi	2f
1:	moveb	%a0@,%a1@+
	moveb	%a0@(4),%a1@+
	moveb	%a0@(8),%a1@+
	moveb	%a0@(12),%a1@+
	lea	%a0@(16),%a0
	dbra	%d0,1b
2:	rts
