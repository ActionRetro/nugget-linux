/*
 * DOOM on the Color Classic's PowerPC card: the C version of drawasm.S,
 * ditherasm.S and mixasm.S, for the PowerPC card's build -- the same ten
 * functions, the same prototypes, and the same bytes written and values
 * returned as the 68030's (checked against them, under qemu-m68k, for the
 * callers' inputs and more).
 *
 * What the 68000's instructions did that C has to say:
 *  - dbra counts in a word: a loop of count + 1 goes ((count & 0xffff) + 1)
 *    times; those first testing "count - 1 < 0" (subq.l, bmi) leave at once
 *    for count <= 0, then go (((count - 1) & 0xffff) + 1) times
 *  - the swapped 16.16 positions (add.l the fractions, addx.w the whole
 *    part) are plain 32-bit adds where the whole part is masked anyway (the
 *    column's 128 rows, the sample's 65,536); mus_wave's isn't (its index
 *    masked before the add, the whole part kept in a word: returned), so
 *    it's done as the 68000 did it
 *  - roll by a register rotates by its count mod 64: 32 is no rotation
 *  - a word index (d0:w) is signed: mix_out2's acc >> 7 and mus_wave's
 *    masked index taken as shorts
 *  - word stores at any address: the bytes stored big-endian, by memcpy
 *    (the same on the PowerPC, also big-endian)
 */
#include <string.h>

typedef unsigned char byte;

/* (dbra's iterations: count + 1, in a word) */
#define DB_N(c)		(((unsigned)(c) & 0xffff) + 1)
/* (subq.l #1, bmi, then dbra: 0 for count <= 0) */
#define DB_N1(c)	((int)((unsigned)(c) - 1) < 0 ? 0 : (((unsigned)(c) - 1) & 0xffff) + 1)

static inline void put16(byte *d, unsigned short w)
{
	memcpy(d, &w, 2);
}

/* ---- drawasm.S: the columns and spans ---- */

void col_low(byte *dest, int frac, int step, int count, const byte *src,
	     const unsigned short *cmw)
{
	unsigned n = DB_N(count), f = (unsigned)frac, s = (unsigned)step;

	do {
		put16(dest, cmw[src[(f >> 16) & 127]]);
		dest += 320;
		f += s;
	} while (--n);
}

void col_high(byte *dest, int frac, int step, int count, const byte *src,
	      const byte *colormap)
{
	unsigned n = DB_N(count), f = (unsigned)frac, s = (unsigned)step;

	do {
		*dest = colormap[src[(f >> 16) & 127]];
		dest += 320;
		f += s;
	} while (--n);
}

/* (pos: x in the top 6 bits, y in bits 10-15, of a flat's 64 x 64) */
void span_low(byte *dest, unsigned pos, unsigned step, int count, const byte *src,
	      const unsigned short *cmw)
{
	unsigned n = DB_N(count);

	do {
		put16(dest, cmw[src[((pos >> 4) & 0x0fc0) | (pos >> 26)]]);
		dest += 2;
		pos += step;
	} while (--n);
}

void span_high(byte *dest, unsigned pos, unsigned step, int count, const byte *src,
	       const byte *colormap)
{
	unsigned n = DB_N(count);

	do {
		*dest++ = colormap[src[((pos >> 4) & 0x0fc0) | (pos >> 26)]];
		pos += step;
	} while (--n);
}

/* ---- ditherasm.S: the screen dithered ---- */

void dither_rows(const unsigned char *src, unsigned char *dst, int rot, int two,
		 const unsigned long *slots, int bytes)
{
	const unsigned long *t0 = slots, *t1 = slots + 256, *t2 = slots + 512,
			    *t3 = slots + 768, *t4 = slots + 1024;
	unsigned n = DB_N1(bytes), r = (unsigned)rot & 31;

	if (!n)
		return;
	if (!two)
		do {
			unsigned v = t0[src[0]] | t1[src[1]] | t2[src[2]] | t3[src[3]] |
				     t4[src[4]];

			src += 5;
			v = (v << r) | (v >> ((32 - r) & 31));
			*dst++ = (byte)v;
		} while (--n);
	else
		do {
			unsigned v = t0[src[0]] | t1[src[1]] | t2[src[2]] | t3[src[3]] |
				     t4[src[4]];

			src += 5;
			v = (v << r) | (v >> ((32 - r) & 31));
			dst[0] = (byte)v;
			dst[64] = (byte)(v >> 24);	/* (rotated 8 more: its low byte) */
			dst++;
		} while (--n);
}

void dither_pairs(const unsigned char *src, unsigned char *dst, int two,
		  const unsigned long *pt, int bytes)
{
	const unsigned long *t0 = pt, *t1 = pt + 256, *t2 = pt + 512, *t3 = pt + 768,
			    *t4 = pt + 1024;
	unsigned n = DB_N1((unsigned)bytes >> 1);

	if (!n)
		return;
	if (!two)
		do {
			unsigned v = t0[src[0]] | t1[src[2]] | t2[src[4]] | t3[src[6]] |
				     t4[src[8]];

			src += 10;
			put16(dst, (unsigned short)(v >> 16));
			dst += 2;
		} while (--n);
	else
		do {
			unsigned v = t0[src[0]] | t1[src[2]] | t2[src[4]] | t3[src[6]] |
				     t4[src[8]];

			src += 10;
			put16(dst + 64, (unsigned short)v);
			put16(dst, (unsigned short)(v >> 16));
			dst += 2;
		} while (--n);
}

/* ---- mixasm.S: the sound mixer and the music's voices ---- */

void mix_add(int *acc, int count, const unsigned char *d, unsigned pos, unsigned step,
	     const int *vt)
{
	unsigned n = DB_N1(count);

	if (!n)
		return;
	do {
		*acc = (int)((unsigned)*acc + (unsigned)vt[d[pos >> 16]]);
		acc++;
		pos += step;
	} while (--n);
}

void mix_out2(const int *acc, unsigned short *out, int count, const unsigned short *clamp)
{
	unsigned n = DB_N1(count);

	if (!n)
		return;
	clamp += 1024;			/* (its middle: 0) */
	do
		*out++ = clamp[(short)(*acc++ >> 7)];
	while (--n);
}

void mus_add(int *acc, const short *m, int count)
{
	unsigned n = DB_N1(count);

	if (!n)
		return;
	do {
		unsigned v = (unsigned)(int)*m++;

		acc[0] = (int)((unsigned)acc[0] + v);
		acc[1] = (int)((unsigned)acc[1] + v);
		acc += 2;
	} while (--n);
}

/* (p swapped: the index in its low word, masked each time; the fraction in
 * its high, sf's high word added to it -- its carry into the index, the
 * index's own carry lost: a word. Returns p, as it's got to.) */
unsigned mus_wave(short *o, int count, const short *tab, unsigned p, unsigned sf, int si,
		  int mask)
{
	unsigned n = DB_N1(count), m = (unsigned)mask & 0xffff, w = (unsigned)si;

	if (!n)
		return p;
	do {
		unsigned s;

		p &= 0xffff0000 | m;
		*o = (short)(*o + tab[(short)p]);
		o++;
		s = p + sf;
		p = (s & 0xffff0000) | ((s + w + (s < p)) & 0xffff);
	} while (--n);
	return p;
}
