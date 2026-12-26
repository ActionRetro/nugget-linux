/*
 * gbcview_c.c: gbcview.S in C, for the PowerPC card's build -- Great Borrow
 * Car 6's view from its ring onto a page, a frame's rows, a tile into the
 * ring. The same bytes as the 68000's (see gbcview.S for what each does).
 */
#include <string.h>

#define RB	68		/* a ring row's bytes */
#define RR	368		/* its rows */

void gbc_view(unsigned char *d, const unsigned char *ring, long b0, long row0, long rows)
{
	const unsigned char *a = ring + row0 * RB, *end = ring + RB * RR;
	long n1 = RB - b0 > 64 ? 64 : RB - b0, n2 = 64 - n1;

	for (; rows > 0; rows--) {
		memcpy(d, a + b0, n1);
		memcpy(d + n1, a, n2);
		d += 64;
		a += RB;
		if (a >= end)		/* (round) */
			a = ring;
	}
}

void gbc_rows(unsigned char *d, const unsigned char *v, const unsigned char *m, long wb, long rows)
{
	long i;

	if (wb <= 0)
		return;
	for (; rows > 0; rows--, d += 64)
		for (i = 0; i < wb; i++)
			d[i] = (d[i] & ~*m++) | *v++;
}

void gbc_put(const unsigned short *o, unsigned char *pa, unsigned char *pb, long s)
{
	unsigned char keepl = ~((1u << s) - 1), keepr = 0xff >> (8 - s);
	int r;

	for (r = 0; r < 16; r++, pa += RB, pb += RB) {
		unsigned w = *o++;
		unsigned char hi = (unsigned short)w >> (16 - s), mid = (unsigned short)w >> (8 - s),
			      lo = (unsigned short)(w << s);

		pa[-1] = (pa[-1] & keepl) | hi;
		pa[0] = mid;
		pa[1] = (pa[1] & keepr) | lo;
		pb[-2] = (pb[-2] & keepl) | hi;
		pb[-1] = mid;
		pb[0] = (pb[0] & keepr) | lo;
	}
}
