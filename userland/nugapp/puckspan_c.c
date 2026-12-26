/*
 * The C version of puckspan.S (Chuck-a-Puck's innermost drawing), for the
 * PowerPC card's build: the same functions, the same memory results. See
 * puckspan.S for what each does; bit 0 is a byte's top bit (big-endian).
 */
#include <string.h>
#include <stdint.h>

typedef uint16_t __attribute__((may_alias)) u16a;
typedef uint32_t __attribute__((may_alias)) u32a;

/* bits a to b - 1 of row (0 <= a < b) made pat's (its low byte) */
static inline void span1(unsigned char *row, unsigned long a, unsigned long b, unsigned char pat)
{
	unsigned char *p = row + (a >> 3);
	unsigned long last = b - 1, nb = (last >> 3) - (a >> 3);
	unsigned char m0 = (unsigned char)(0xff >> (a & 7));
	unsigned char m1 = (unsigned char)(0xff << (7 - (last & 7)));

	if (nb == 0)
		m1 &= m0;
	else {
		*p ^= (*p ^ pat) & m0;
		p++;
		while (--nb)
			*p++ = pat;
	}
	*p ^= (*p ^ pat) & m1;
}

void span(unsigned char *row, long a, long b, long pat)
{
	span1(row, a, b, (unsigned char)pat);
}

void row_spans(unsigned char *row, const short *x0, const short *x1, const unsigned char *c,
	       long n, long off, long w, long gray)
{
	long i;

	for (i = 0; i < n; i++) {
		long a = x0[i] + off, b = x1[i] + off;
		unsigned char k = c[i];

		if (a < 0)
			a = 0;
		if (b > w)
			b = w;
		if (a >= b)
			continue;
		span1(row, a, b, k == 1 ? 0xff : k == 0 ? 0 : (unsigned char)gray);
	}
}

void row_copy(unsigned char *dst, const unsigned char *src, long n)
{
	if (n > 0)
		memcpy(dst, src, n);
}

void sprite_put(unsigned char *dst, const unsigned char *im, const unsigned char *b, long n)
{
	long i;

	for (i = 0; i < n; i++)
		dst[i] = (dst[i] & im[i]) ^ b[i];
}

void spr_rows(unsigned char *dst, long dstride, const unsigned char *bg, long bgstride,
	      const unsigned char *im, const unsigned char *b, const unsigned char *b2,
	      long sstride, long nw, long rows)
{
	long r, i;

	for (r = 0; r < rows; r++) {
		const unsigned char *g = bg ? bg : dst;
		const unsigned char *s = r & 1 ? b2 : b;

		/* (a long at a time when all four are on longs, else a word) */
		if (!(((uintptr_t)dst | (uintptr_t)g | (uintptr_t)im | (uintptr_t)s) & 3)) {
			u32a *d = (u32a *)dst;
			const u32a *gg = (const u32a *)g, *m = (const u32a *)im, *ss = (const u32a *)s;
			long nl = nw >> 1;

			for (i = 0; i < nl; i++)
				d[i] = (gg[i] & m[i]) ^ ss[i];
			if (nw & 1)
				((u16a *)d)[nl * 2] = (((const u16a *)gg)[nl * 2] & ((const u16a *)m)[nl * 2])
						      ^ ((const u16a *)ss)[nl * 2];
		} else {
			u16a *d = (u16a *)dst;
			const u16a *gg = (const u16a *)g, *m = (const u16a *)im, *ss = (const u16a *)s;

			for (i = 0; i < nw; i++)
				d[i] = (gg[i] & m[i]) ^ ss[i];
		}
		dst += dstride;
		if (bg)
			bg += bgstride;
		im += sstride;			/* (row r: b's if even, b2's if odd) */
		b += sstride;
		b2 += sstride;
	}
}

void rows_copy(unsigned char *dst, long dstride, const unsigned char *src, long sstride,
	       long n, long rows)
{
	long r;

	if (n <= 0)
		return;
	for (r = 0; r < rows; r++) {
		memcpy(dst, src, n);
		dst += dstride;
		src += sstride;
	}
}
