/*
 * moofblit_c.c: moofblit.S in C, for the PowerPC card's build (moof.c) --
 * the same functions, the same results in memory.
 *
 *   lq_rows: rows of wb bytes: each byte of d, its m bits cleared, v's set
 *     (d's rows stride apart; v's and m's one after another)
 *   lq_copy: rows of words, from one picture to another (both even; their
 *     rows tstride and fstride apart)
 *
 * (Counts under 0x8000, as the callers' are: the .S's are 16-bit.)
 */
typedef unsigned short nug_u16a __attribute__((may_alias));

void lq_rows(unsigned char *d, const unsigned char *v, const unsigned char *m, long wb, long rows, long stride)
{
	long i;

	if (wb <= 0)
		return;
	for (; rows > 0; rows--, d += stride)
		for (i = 0; i < wb; i++, v++, m++)
			d[i] = (d[i] & ~*m) | *v;
}

void lq_copy(unsigned char *to, const unsigned char *from, long words, long rows, long tstride, long fstride)
{
	long i;

	if (words <= 0)
		return;
	for (; rows > 0; rows--, to += tstride, from += fstride) {
		nug_u16a *q = (nug_u16a *)to;
		const nug_u16a *p = (const nug_u16a *)from;

		for (i = 0; i < words; i++)
			q[i] = p[i];
	}
}
