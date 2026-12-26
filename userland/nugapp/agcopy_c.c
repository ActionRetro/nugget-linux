/*
 * agcopy_c.c: agcopy.S in C, for the PowerPC card's build (actionguy.c) --
 * the same functions, the same results in memory. See agcopy.S for what
 * each is for; in short:
 *
 *   ag_copy2: n bytes (even; d and s even) to d, and to d + 64 (the next
 *     row)
 *   ag_rows: a band of the view's rows from the ring (rows RS = 84 bytes:
 *     80 and the first 4 again) onto the page, each onto two of its rows,
 *     the cells with white (nm) copied, those white before (pm) and not
 *     now made black; 7 cells or more: the row whole
 *   ag_plan_row: a row of 16 cells' spans planned, out as (cell, lo, hi)
 *     bytes; their number back
 */
#include <string.h>

typedef unsigned int nug_u32a __attribute__((may_alias, aligned(2)));

void ag_copy2(unsigned char *d, const unsigned char *s, long n)
{
	if (n <= 0)
		return;
	/* (the .S goes up both at once: where n > 64 the second copy's
	 * bytes are written over by the first's later ones -- so the second
	 * first, then the first) */
	memcpy(d + 64, s, n);
	memcpy(d, s, n);
}

static const unsigned char popc[256] = {
#define P4(h) h, h + 1, h + 1, h + 2
#define P16(h) P4(h), P4(h + 1), P4(h + 1), P4(h + 2)
#define P64(h) P16(h), P16(h + 1), P16(h + 1), P16(h + 2)
	P64(0), P64(1), P64(1), P64(2)
#undef P64
#undef P16
#undef P4
};

void ag_rows(unsigned char *d, const unsigned char *s, long sb, long n, const unsigned short *nmr,
	     long tr, unsigned short *pm, long all)
{
	for (; n > 0; n--, d += 128, s += 84, tr++) {
		unsigned nm = nmr[tr & 15], need = all ? 0xffff : (nm | *pm);

		*pm++ = nm;
		if (!need)
			continue;		/* (sky: nothing) */
		if (popc[need & 0xff] + popc[need >> 8] >= 7) {
			/* all of it: the ring's bytes sb to 80, then from 0 */
			long a = 80 - sb;

			if (a > 64)
				a = 64;
			memcpy(d, s + sb, a);
			memcpy(d + 64, s + sb, a);
			memcpy(d + a, s, 64 - a);
			memcpy(d + 64 + a, s, 64 - a);
		} else {
			/* some of it: cell by cell */
			unsigned char *q = d;
			long b = sb;

			for (; need; need >>= 1, nm >>= 1, q += 4) {
				if (need & 1) {
					unsigned v = nm & 1 ? *(const nug_u32a *)(s + b) : 0xffffffffu;

					*(nug_u32a *)q = v;
					*(nug_u32a *)(q + 64) = v;
				}
				b += 4;
				if (b >= 80)
					b -= 80;
			}
		}
	}
}

long ag_plan_row(const unsigned short *lv, long sub, unsigned char *pl, unsigned char *ph, long vlo, long vhi,
		 const unsigned char *rlo, const unsigned char *rhi, unsigned char *out)
{
	unsigned lo_lim = (unsigned short)vlo, hi_lim = (unsigned short)vhi;
	unsigned char *o = out;
	int c;

	for (c = 0; c < 16; c++, lv++, pl++, ph++) {
		unsigned t = sub ? (unsigned)(lv[0] | lv[1]) : lv[0];	/* (the cell's tiles' rows) */
		unsigned nlo, nhi, a, b, l, h;

		if (!t) {
			if (!*ph)
				continue;	/* (sky, and sky before) */
			nlo = nhi = 0;		/* (none now: its old span made black) */
		} else {
			l = t & 0xff, h = t >> 8;
			if (h) {
				nlo = l ? rlo[l] : (unsigned char)(rlo[h] + 8);
				nhi = (unsigned char)(rhi[h] + 8);
			} else {
				nhi = rhi[l];
				nlo = rlo[l];
			}
		}
		a = *pl, b = *ph;		/* (the old span) */
		*pl = nlo, *ph = nhi;		/* (the new one, for next time) */
		if (a >= b)
			a = nlo, b = nhi;	/* (no old one: the new) */
		else if (nlo < nhi) {		/* (an old one: and the new, if any) */
			if (a > nlo)
				a = nlo;
			if (b < nhi)
				b = nhi;
		}
		if (a < lo_lim)			/* (within vlo..vhi) */
			a = lo_lim;
		if (b > hi_lim)
			b = hi_lim;
		if (a < b) {
			o[0] = c, o[1] = a, o[2] = b;
			o += 3;
		}
	}
	return (o - out) / 3;
}
