/*
 * DOOM on the 68030 Macs: a row of the screen dithered (doomnug.c's
 * DG_DrawFrame) -- each byte of it 5 of Doom's pixels looked up in their
 * 5 tables (slot5[row & 3]: 5 of 256 bytes, one after the other) and OR'd.
 * The tables in address registers, the index registers' upper bytes clear
 * once (a byte moved in leaves them): 11 instructions a byte, gcc's 18.
 *
 * void dither_row(const unsigned char *src, unsigned char *dst,
 *		   const unsigned char *slots, int bytes)
 */
	.text
	.globl	dither_row
dither_row:
	moveml	%d2-%d3/%a2-%a6,%sp@-
	movel	%sp@(32),%a0		/* src */
	movel	%sp@(36),%a1		/* dst */
	movel	%sp@(40),%a2		/* the 5 tables */
	movel	%sp@(44),%d2		/* bytes */
	lea	%a2@(256),%a3
	lea	%a2@(512),%a4
	lea	%a2@(768),%a5
	lea	%a2@(1024),%a6
	moveq	#0,%d0
	subql	#1,%d2
	bmi	2f
1:	moveb	%a0@+,%d0
	moveb	%a2@(0,%d0:w),%d1
	moveb	%a0@+,%d0
	orb	%a3@(0,%d0:w),%d1
	moveb	%a0@+,%d0
	orb	%a4@(0,%d0:w),%d1
	moveb	%a0@+,%d0
	orb	%a5@(0,%d0:w),%d1
	moveb	%a0@+,%d0
	orb	%a6@(0,%d0:w),%d1
	moveb	%d1,%a1@+
	dbra	%d2,1b
2:	moveml	%sp@+,%d2-%d3/%a2-%a6
	rts
