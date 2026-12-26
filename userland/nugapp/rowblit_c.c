/*
 * rowblit_c.c: rowblit.S in C, for the PowerPC card's build (doubles.c,
 * solitaire.c) -- the same functions, the same results in memory.
 *
 *   db_rows: rows of words each, s to d (strides in bytes; d and s even),
 *     a long at a time and a word over
 *   db_tile: a kept tile's rows (5 words each, one after another) into d:
 *     each word d = (d & nm[k]) | s (nm: where the tile isn't)
 *
 * (Counts as the callers pass them: under 65536, as the .S's dbra wants.)
 */
typedef unsigned int nug_u32a __attribute__((may_alias, aligned(2)));
typedef unsigned short nug_u16a __attribute__((may_alias));

void db_rows(unsigned short *d, long dstride, const unsigned short *s, long sstride, long words, long rows)
{
	unsigned long longs = (unsigned long)words >> 1;

	for (; rows > 0; rows--) {
		nug_u32a *q = (nug_u32a *)d;
		const nug_u32a *p = (const nug_u32a *)s;
		unsigned long k;

		for (k = longs; k; k--)
			*q++ = *p++;
		if (words & 1)
			*(nug_u16a *)q = *(const nug_u16a *)p;
		d = (unsigned short *)((char *)d + dstride);
		s = (const unsigned short *)((const char *)s + sstride);
	}
}

void db_tile(unsigned short *d, long dstride, const unsigned short *s, const unsigned short *nm, long rows)
{
	unsigned short m0 = nm[0], m1 = nm[1], m2 = nm[2], m3 = nm[3], m4 = nm[4];

	for (; rows > 0; rows--, s += 5) {
		d[0] = (d[0] & m0) | s[0];
		d[1] = (d[1] & m1) | s[1];
		d[2] = (d[2] & m2) | s[2];
		d[3] = (d[3] & m3) | s[3];
		d[4] = (d[4] & m4) | s[4];
		d = (unsigned short *)((char *)d + dstride);
	}
}
