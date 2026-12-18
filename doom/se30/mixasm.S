/*
 * DOOM on the 68030 Macs: the sound mixer's two loops (doomnug.c's mix_out
 * sets them up) -- gcc's were 13 instructions a sample adding and 16
 * writing (a channel's samples reloaded from the stack each time round, a
 * byte masked twice, the clamp by compares).
 *
 * void mix_add(int *acc, int count, const unsigned char *d, unsigned pos,
 *		unsigned step, const int *vt)
 * count of a channel's samples added into acc: d[pos >> 16] through vt (a
 * sample at its volume), pos stepping by step (16.16). pos kept swapped
 * (its sample in the low word, its fraction in the high): add.l steps the
 * fraction, its carry in X, and addx.w the sample -- bit 15 of it flipped
 * and d moved 32768 on, so a signed word index reaches all 65536.
 *
 * void mix_out2(const int *acc, unsigned short *out, int count, const
 *		 unsigned short *clamp)
 * count of acc's half samples written, each twice: clamp[acc >> 7], from
 * the table's middle (-1024..1023: 8 channels at most is +-1016), each its
 * byte doubled -- one word store a pair.
 */
	.text
	.globl	mix_add
mix_add:
	moveml	%d2-%d5/%a2,%sp@-
	movel	%sp@(24),%a1		/* acc */
	movel	%sp@(28),%d5		/* count */
	movel	%sp@(32),%a0		/* d */
	movel	%sp@(36),%d1		/* pos */
	movel	%sp@(40),%d3		/* step */
	movel	%sp@(44),%a2		/* vt */
	lea	%a0@(32767),%a0
	addql	#1,%a0			/* (d + 32768) */
	swap	%d1
	eoriw	#0x8000,%d1		/* (its sample, bit 15 flipped) */
	movel	%d3,%d0
	swap	%d0			/* the step's samples: d0.w */
	swap	%d3
	clrw	%d3			/* the step's fraction: d3 high */
	moveq	#0,%d2
	subql	#1,%d5
	bmi	9f
1:	moveb	%a0@(0,%d1:w),%d2
	movel	%a2@(0,%d2:w:4),%d4
	addl	%d4,%a1@+
	addl	%d3,%d1
	addxw	%d0,%d1
	dbra	%d5,1b		/* (count under 65536: a block, an
				 * eighth of a second at half the rate) */
9:	moveml	%sp@+,%d2-%d5/%a2
	rts

	.globl	mix_out2
mix_out2:
	movel	%a2,%sp@-
	movel	%sp@(8),%a0		/* acc */
	movel	%sp@(12),%a1		/* out */
	movel	%sp@(16),%d1		/* count */
	movel	%sp@(20),%a2		/* clamp */
	addaw	#2048,%a2		/* (its middle: 0) */
	subql	#1,%d1
	bmi	9f
1:	movel	%a0@+,%d0
	asrl	#7,%d0
	movew	%a2@(0,%d0:w:2),%a1@+
	dbra	%d1,1b
9:	movel	%sp@+,%a2
	rts

/*
 * unsigned mus_wave(short *o, int count, const short *tab, unsigned p,
 *		     unsigned sf, int si, int mask)
 * count of a music voice's samples added into o: tab[index], the index
 * stepping by si and its fraction by sf (in sf's high word) -- p kept
 * swapped, the index in its low word, masked to the table each time
 * (255, or the noise's 4,095), the fraction in its high: add.l steps the
 * fraction, its carry in X, and addx.w the index (col_low's way). Returns
 * where it's got to (nugmus.c's render_block: C took ~48 cycles a sample).
 */
	.globl	mus_wave
mus_wave:
	moveml	%d2-%d5,%sp@-
	movel	%sp@(20),%a1		/* o */
	movel	%sp@(24),%d4		/* count */
	movel	%sp@(28),%a0		/* tab */
	movel	%sp@(32),%d1		/* p */
	movel	%sp@(36),%d3		/* sf */
	movel	%sp@(40),%d0		/* si */
	movel	%sp@(44),%d5		/* mask */
	subql	#1,%d4
	bmi	9f
1:	andw	%d5,%d1
	movew	%a0@(0,%d1:w:2),%d2
	addw	%d2,%a1@+
	addl	%d3,%d1
	addxw	%d0,%d1
	dbra	%d4,1b
9:	movel	%d1,%d0
	moveml	%sp@+,%d2-%d5
	rts

/*
 * void mus_add(int *acc, const short *m, int count)
 * count of the music's quarter-rate samples added into acc, each into two
 * half samples (doomnug.c's mix_out).
 */
	.globl	mus_add
mus_add:
	movel	%sp@(4),%a1		/* acc */
	movel	%sp@(8),%a0		/* m */
	movel	%sp@(12),%d1		/* count */
	subql	#1,%d1
	bmi	9f
1:	movew	%a0@+,%d0
	extl	%d0
	addl	%d0,%a1@+
	addl	%d0,%a1@+
	dbra	%d1,1b
9:	rts
