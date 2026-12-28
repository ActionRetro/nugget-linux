/*
 * nugpal8.h: the 8-bit color Macs' palette (the LC 575's DAFB) -- the
 * desktop's (nugdesk.c, COLOR8), the SDK's (nugapp.c, an 8-bit lease) and
 * stage 2's (mac030/boot/stage2.c: set through the ROM before Linux).
 *
 * Each entry's inverse at 255 less its index (XOR 0xFF inverts, as on a
 * 1-bit screen: 0 black, 255 white): 0-15 the console's 16 colors, as the
 * kernel sets them (fbcmap.c's); 16-19 four dark grays; 20-235 a 6 x 6 x 6
 * cube in 0x33 steps, as the Mac's (20 + 36r + 6g + b; symmetric: 20 + n's
 * inverse 235 - n); 236-255 the inverses of 0-19.
 */
#ifndef NUGPAL8_H
#define NUGPAL8_H

#ifndef PAL8_CUBE		/* (nugapp.h has them too) */
#define PAL8_BLACK	0
#define PAL8_WHITE	255
#define PAL8_GRAY	236	/* (0x88: the Mac's 50% gray) */
#define PAL8_CUBE(r, g, b)	(20 + 36 * (r) + 6 * (g) + (b))	/* (each 0-5) */
#endif

static void pal8(int i, int *r, int *g, int *b)
{
	static const unsigned char lo[4] = { 0x11, 0x22, 0x44, 0x77 };	/* (16-19's grays) */
	int j = i < 128 ? i : 255 - i, v;

	if (j < 16) {
		int k = j & 8 ? 0x55 : 0, h = j & 8 ? 0xFF : 0xAA;

		*r = j & 4 ? h : k;
		*g = j & 2 ? h : k;
		*b = j & 1 ? h : k;
		if (j == 6)	/* (brown) */
			*g = 0x55;
	} else if (j < 20) {
		*r = *g = *b = lo[j - 16];
	} else {
		v = j - 20;
		*r = v / 36 * 51, *g = v / 6 % 6 * 51, *b = v % 6 * 51;
	}
	if (i != j)
		*r = 255 - *r, *g = 255 - *g, *b = 255 - *b;
}

/* the entries' colors, worked out once (pal8's divides: pal8_near tried
 * all 256 for each color it was asked -- ~1,300 at the desktop's start,
 * 5 s of the IIfx's 68030) */
static unsigned char pal8_rgb[256][3];
static int pal8_made;

static void pal8_make(void)
{
	int i, r, g, b;

	for (i = 0; i < 256; i++) {
		pal8(i, &r, &g, &b);
		pal8_rgb[i][0] = r, pal8_rgb[i][1] = g, pal8_rgb[i][2] = b;
	}
	pal8_made = 1;
}

/* the entry nearest r, g, b (0-255: its weights as the eye's, roughly).
 * The cube's nearest by each part's nearest step (the distance a sum of
 * the parts', no part ever halfway), then the 40 others round it -- in
 * the entries' order, as when all were tried: the first of equals. */
static int pal8_near(int r, int g, int b)
{
	int i, best = 0, bd = 1 << 30, c;

	if (!pal8_made)
		pal8_make();
	if (r < 0) r = 0; else if (r > 255) r = 255;
	if (g < 0) g = 0; else if (g > 255) g = 255;
	if (b < 0) b = 0; else if (b > 255) b = 255;
	c = 20 + 36 * ((r + 25) / 51) + 6 * ((g + 25) / 51) + (b + 25) / 51;
	for (i = 0; i < 256; i++) {
		const unsigned char *e;
		int d;

		if (i == 20)
			i = c;			/* (the cube: its one) */
		else if (i == c + 1)
			i = 236;
		e = pal8_rgb[i];
		d = (r - e[0]) * (r - e[0]) * 3 + (g - e[1]) * (g - e[1]) * 4 + (b - e[2]) * (b - e[2]) * 2;
		if (d < bd)
			bd = d, best = i;
	}
	return best;
}

/* DIM's: each entry halfway to white, its nearest */
static void pal8_dim(unsigned char *dim)
{
	int i, r, g, b;

	for (i = 0; i < 256; i++) {
		pal8(i, &r, &g, &b);
		dim[i] = pal8_near((255 + r) / 2, (255 + g) / 2, (255 + b) / 2);
	}
	dim[PAL8_WHITE] = PAL8_WHITE;
}

#endif
