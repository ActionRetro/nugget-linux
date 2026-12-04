/*
 * drawtest: userland/draw68000.S's fill_rows and text_row (built in as
 * ufill_rows, utext_row) against the C nugdesk.c drew with before (copied
 * here), on two pretend screens (90 bytes a row, the Lisa's), compared
 * byte for byte: random rectangles, every pattern and way (put, invert,
 * dim), random strings of random glyphs at every bit offset, set and
 * cleared. Prints the failures and the counts (test/drawtest.sh).
 */
#include <stdio.h>
#include <string.h>

typedef unsigned char u8;
typedef unsigned short u16;
typedef unsigned int u32;

void ufill_rows(u8 *p, long stride, long h, long longs, long m0, long m1,
		const u32 *tab, long how);
void utext_row(u8 *row, const u16 *const *gp, const u8 *wid, long n, long nb,
	       long r2, long white);

#define STRIDE	90
#define ROWS	40
static u8 a[STRIDE * ROWS + 8], b[STRIDE * ROWS + 8], base[STRIDE * ROWS + 8];
static u32 seed = 12345;
static u32 rnd(void) { seed = seed * 1103515245 + 12345; return seed >> 8; }

enum { WHITE, BLACK, GRAY, INVERT, DIM, DESK, PAT };
static u8 desk_pat[8] = { 0x11, 0x22, 0x44, 0x88, 0x11, 0x22, 0x44, 0x88 };
static u8 patp[8] = { 0x81, 0x42, 0x24, 0x18, 0x18, 0x24, 0x42, 0x81 };
static int fill_ox = 3, fill_oy = 5;

static u8 pat_byte(int pat, int y)
{
	return pat == BLACK ? 0xff : pat == GRAY ? ((y & 1) ? 0x55 : 0xAA) :
	       pat == DIM ? ((y & 1) ? 0xAA : 0x55) : pat == DESK ? desk_pat[y & 7] :
	       pat == PAT ? (u8)(patp[(y - fill_oy) & 7] >> (fill_ox & 7) |
				 patp[(y - fill_oy) & 7] << (8 - (fill_ox & 7))) : 0;
}

/* nugdesk.c's fill as it was (its rows in C) */
static void fill_c(u8 *fb, int x0, int y0, int x1, int y1, int pat)
{
	int y;
	u8 *row;

	for (y = y0, row = fb + y0 * STRIDE; y < y1; y++, row += STRIDE) {
		u8 v = pat_byte(pat, y);
		int b0 = x0 >> 3, b1 = (x1 - 1) >> 3, bb;
		u8 m0 = 0xff >> (x0 & 7), m1 = 0xff << (7 - ((x1 - 1) & 7));

		if (b0 == b1)
			m0 &= m1;
		if (pat == INVERT || pat == DIM) {
			if (pat == INVERT) {
				row[b0] ^= m0;
				for (bb = b0 + 1; bb < b1; bb++)
					row[bb] ^= 0xff;
				if (b0 != b1)
					row[b1] ^= m1;
			} else {
				row[b0] &= ~(v & m0);
				for (bb = b0 + 1; bb < b1; bb++)
					row[bb] &= ~v;
				if (b0 != b1)
					row[b1] &= ~(v & m1);
			}
			continue;
		}
		row[b0] = (row[b0] & ~m0) | (v & m0);
		if (b0 != b1) {
			memset(row + b0 + 1, v, b1 - b0 - 1);
			row[b1] = (row[b1] & ~m1) | (v & m1);
		}
	}
}

/* nugdesk.c's new fill: the setup, then the rows by hand */
static void fill_a(u8 *fb, int x0, int y0, int x1, int y1, int pat)
{
	int b0 = x0 >> 3, b1 = (x1 - 1) >> 3, mid = b1 - b0 - 1, i,
	    n = y1 - y0 < 8 ? y1 - y0 : 8;
	long how = pat == INVERT ? 1 : pat == DIM ? 2 : 0, longs = 0;
	u8 m0 = 0xff >> (x0 & 7), m1 = 0xff << (7 - ((x1 - 1) & 7)), *row;
	u32 tab[8];

	if (pat == WHITE || pat == BLACK || pat == INVERT) {
		u32 v = pat == WHITE ? 0 : 0xffffffffu;

		for (i = 0; i < 8; i++)
			tab[i] = v;
	} else
		for (i = 0; i < n; i++) {
			u8 v = pat_byte(pat, y0 + i);

			tab[i] = (pat == DIM ? (u8)~v : v) * 0x01010101u;
		}
	row = fb + y0 * STRIDE + b0;
	if (b0 == b1)
		m0 &= m1;
	else {
		how |= 0x800;
		if (mid > 0) {
			if ((long)(row + 1) & 1) {
				how |= 0x100;
				mid--;
			}
			longs = mid >> 2;
			if (mid & 2)
				how |= 0x200;
			if (mid & 1)
				how |= 0x400;
		}
	}
	ufill_rows(row, STRIDE, y1 - y0, longs, m0, m1, tab, how);
}

static u16 gl[95 * 16];
static u8 gw[95];

/* nugdesk.c's text row as it was */
static void text_c(u8 *row, const int *idx, int n, int nb, int r, int white)
{
	unsigned long acc = 0;
	int k;

	for (k = 0; k < n; k++) {
		int c = idx[k];

		acc |= ((unsigned long)gl[c * 16 + r] << 16) >> nb;
		nb += gw[c];
		while (nb >= 8) {
			if (white)
				*row++ &= ~(u8)(acc >> 24);
			else
				*row++ |= (u8)(acc >> 24);
			acc <<= 8;
			nb -= 8;
		}
	}
	for (k = 0; k < 3 && acc; k++) {
		if (white)
			*row++ &= ~(u8)(acc >> 24);
		else
			*row++ |= (u8)(acc >> 24);
		acc <<= 8;
	}
}

int main(void)
{
	int i, t, fails = 0, fills = 0, texts = 0;

	for (i = 0; i < 95 * 16; i++)		/* glyphs: random, their widths 1-16 */
		gl[i] = rnd();
	for (i = 0; i < 95; i++) {
		gw[i] = 1 + rnd() % 16;
		for (t = 0; t < 16; t++)	/* (no bits past its width + 2: as a font) */
			gl[i * 16 + t] &= (u16)(0xffff << (16 - (gw[i] + 2 > 16 ? 16 : gw[i] + 2)));
	}
	for (i = 0; i < (int)sizeof(base); i++)	/* (the screens' start: copied in) */
		base[i] = rnd();
	for (t = 0; t < 2500; t++) {		/* fills */
		int x0 = rnd() % 720, x1 = x0 + 1 + rnd() % (720 - x0), y0 = rnd() % ROWS,
		    y1 = y0 + 1 + rnd() % (ROWS - y0), pat = rnd() % 7;

		memcpy(a, base, sizeof(a));
		memcpy(b, base, sizeof(b));
		fill_c(a, x0, y0, x1, y1, pat);
		fill_a(b, x0, y0, x1, y1, pat);
		if (memcmp(a, b, sizeof(a)) && fails++ < 10)
			printf("FAIL fill %d,%d-%d,%d pat %d\n", x0, y0, x1, y1, pat);
		fills++;
	}
	for (t = 0; t < 2000; t++) {		/* text rows */
		int n = 1 + rnd() % 40, nb = rnd() % 8, r = rnd() % 16, white = rnd() & 1, idx[64], k;
		const u16 *gp[64];

		for (k = 0; k < n; k++) {
			idx[k] = rnd() % 95;
			gp[k] = gl + idx[k] * 16;
		}
		memcpy(a, base, sizeof(a));
		memcpy(b, base, sizeof(b));
		{
			u8 wd[64];

			for (k = 0; k < n; k++)
				wd[k] = gw[idx[k]];
			text_c(a + 100, idx, n, nb, r, white);
			utext_row(b + 100, gp, wd, n, nb, r * 2, white);
		}
		if (memcmp(a, b, sizeof(a)) && fails++ < 10)
			printf("FAIL text n %d nb %d r %d white %d\n", n, nb, r, white);
		texts++;
	}
	printf("drawtest: %d fills, %d text rows, %d failed\n", fills, texts, fails);
	return fails != 0;
}
