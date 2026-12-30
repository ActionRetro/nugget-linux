/*
 * DOOM on the 68030 Macs (mac030/: the SE/30), as an app of the desktop's:
 * id's own game, as doomgeneric (ozkl/doomgeneric, GPL: fetched at a fixed
 * commit by make-mac030.sh) has it portable, with this as its platform --
 *
 *  - the screen: the desktop lends it whole (nug_fullscreen); each frame,
 *    Doom's 320 x 200 of palette colors, is made gray by the palette as it
 *    is then (its red when hurt, its gold on a pickup), dithered 4 x 4 onto
 *    all 512 x 342, into one of the SDK's pages in memory, then shown after
 *    the next blank (nug_page_show: the changed longs, ahead of the beam)
 *  - the keys: the ADB keyboard's own (nug_keyboard, grabbed), as Doom's --
 *    the arrows, Control or Command fire, Option strafe, Shift run, Space
 *    use, comma and period step sideways, Escape the menu
 *  - the sound: its effects (8-bit, 11,025 a second) mixed here, eight at
 *    once, at the sound chip's 22,257, written a little ahead to /dev/pcm
 *    (nugsound.c) by a thread of their own, some 45 ms ahead, so a new one's
 *    heard at once. The music: nugmus.c's synthesizer, its
 *    MUS lumps played as plain waves, mixed in.
 *  - the WADs: in Nugget HD's Games/WADs (DOOM1.WAD, DOOM.WAD, DOOM2.WAD,
 *    or Freedoom's); saved games and settings in /root.
 */
#define _GNU_SOURCE	/* (fopencookie: the loading bar's stream) */
#include <stdio.h>
#include <stdlib.h>
#include <math.h>
#include <string.h>
#include <unistd.h>
#include <fcntl.h>
#include <time.h>
#include <dirent.h>
#include <strings.h>
#include <sys/ioctl.h>
#include <sys/sysinfo.h>
#include <pthread.h>

#include "doomgeneric.h"
#include "doomkeys.h"
#include "doomtype.h"
#include "i_video.h"
#include "i_system.h"
#include "i_sound.h"
#include "w_wad.h"
#include "z_zone.h"
#include "nugmus.h"
#include "nugapp.h"
#include "p_local.h"
#include "doomstat.h"
#include "r_main.h"
#include "r_state.h"

#define SW	512
#define SH	342
#define WADS	"/hd/Games/WADs"

/* ---- time ---- */

uint32_t DG_GetTicksMs(void)
{
	struct timespec t;

	clock_gettime(CLOCK_MONOTONIC, &t);
	return t.tv_sec * 1000 + t.tv_nsec / 1000000;
}

void DG_SleepMs(uint32_t ms)
{
	usleep(ms * 1000);
}

void DG_SetWindowTitle(const char *title)
{
	(void)title;
}

/* ---- the screen ---- */

static unsigned char *page[2];
/*
 * The color Macs (the LC 575's 640 x 480 at 8 bits: the Color Classic's):
 * Doom's own colors put in (nug_palette8: its palette as it is, gamma and
 * its red and gold flashes too -- the hardware's, so a flash is only the
 * palette), each frame's changed rows doubled onto 640 x 400 in the middle
 * of the screen (nug_screen8: drawn on as it's shown). The loading screen
 * still drawn in its 1-bit page (lpage), then made black and white there.
 */
static unsigned char *s8;
static int s8_w, s8_h, s8_st, c8;
static unsigned char lpage[SW * SH / 8];
static int show_fps;
static int loading;		/* (the loading screen up: till the first frame) */
static unsigned short ysrc[SH];		/* an output row's source row */
static unsigned short yfirst[200];	/* a Doom row's first output row */
static unsigned char ytwo[200];		/* (and whether it makes two) */
static unsigned char lum[256] __attribute__((aligned(16)));		/* a palette color's gray, 0 (black) to 16 */
static const unsigned char bayer[4][4] = {
	{ 0, 8, 2, 10 }, { 12, 4, 14, 6 }, { 3, 11, 1, 9 }, { 15, 7, 13, 5 }
};
/* per row of the 4, per pixel of a byte: the gray at or under which it's
 * black, per gray: the byte's mask of black -- by its column's 4 */
static unsigned char black[4][17][4];	/* [row & 3][gray][x & 3]: 1 black */

void DG_Init(void)
{
	int x, y, g;

	for (y = 0; y < SH; y++)
		ysrc[y] = y * 200 / SH;
	for (y = SH - 1; y >= 0; y--) {
		ytwo[ysrc[y]] = y + 1 < SH && ysrc[y + 1] == ysrc[y];
		yfirst[ysrc[y]] = y;
	}
	for (y = 0; y < 4; y++)
		for (g = 0; g <= 16; g++)
			for (x = 0; x < 4; x++)
				black[y][g][x] = g <= bayer[y][x];
}

/* the grays from the palette as it is now (Doom's gamma, F11, applied
 * there: 2 to start, as the Plus's, lighter), stretched: brightness 0.12
 * and under black, 0.69 and over white -- a step darker in the middle than
 * the 0.10 to 0.63 first picked (of six tried on three of a demo's frames,
 * dithered as here; on the SE/30's own screen, too light). The old 0.06 to
 * 0.62 at gamma 0 dark and mush, the Plus's 0.20 to 0.70 darker still */
#define LUM_LO	30			/* (0.12 of 255) */
#define LUM_HI	176			/* (0.69) */
static unsigned char level[256];	/* brightness 0..255 -> 0..16 */

/* the menus and the messages: drawn through menu_xlat (nug_xlat while they
 * draw: build-doom-030.sh puts its use in V_DrawPatch) -- each color as one
 * of the gray its brightness, made light: their text is red, a dark gray,
 * lost on Doom's dark scenes; black (the letters' edges) kept black */
unsigned char *nug_xlat;
static unsigned char menu_xlat[256];

void M_Drawer_c(void);
void HU_Drawer_c(void);
void M_Drawer(void) { nug_xlat = c8 ? NULL : menu_xlat; M_Drawer_c(); nug_xlat = NULL; }
void HU_Drawer(void) { nug_xlat = c8 ? NULL : menu_xlat; HU_Drawer_c(); nug_xlat = NULL; }	/* (c8: their red as it is) */

static void grays(void)
{
	static struct color was[256] __attribute__((aligned(16)));
	static int made;
	int i;

	/* (the palette as it was: nothing to do -- each frame, 256 colors'
	 * brightness worked out again for the same answers) */
	if (made && !memcmp(was, colors, sizeof(was)))
		return;
	memcpy(was, colors, sizeof(was));
	made = 1;
	if (!level[255])
		for (i = 0; i < 256; i++) {
			int k = (i - LUM_LO) * 17 / (LUM_HI - LUM_LO + 1);

			level[i] = k < 0 ? 0 : k > 16 ? 16 : k;
		}
	int raw[256], pick[17], g;

	for (i = 0; i < 256; i++) {
		int l = colors[i].r * 77 + colors[i].g * 150 + colors[i].b * 29;	/* (0..65280) */

		raw[i] = l >> 8;
		lum[i] = level[l >> 8];
	}
	/* (a color of each gray: the nearest there is) */
	for (g = 0; g <= 16; g++)
		pick[g] = -1;
	for (i = 0; i < 256; i++)
		if (pick[lum[i]] < 0)
			pick[lum[i]] = i;
	for (g = 0; g <= 16; g++)
		if (pick[g] < 0) {
			int d, k = -1;

			for (d = 1; k < 0 && d <= 16; d++)
				k = g - d >= 0 && pick[g - d] >= 0 ? pick[g - d] : g + d <= 16 && pick[g + d] >= 0 ? pick[g + d] : -1;
			pick[g] = k < 0 ? 0 : k;
		}
	for (i = 0; i < 256; i++) {	/* (black kept; the rest, light: red's 77 white) */
		int t = raw[i] <= 8 ? 0 : 4 + raw[i] * 16 / 60;

		menu_xlat[i] = pick[t > 16 ? 16 : t];
	}
}

/*
 * 320 across to 512 is 5 to 8: each byte of the screen is 5 of Doom's
 * pixels, always as 2, 2, 1, 2 and 1 of its 8 -- and the dither's 4
 * columns line up with every byte. So a byte is five lookups, OR'd: for
 * each of the 5 places, each color, the bits it makes black there in each
 * of the dither's 4 rows -- a long, row 0 its first byte (made again when
 * the palette's grays change). A Doom row is looked up once, each byte's
 * long rotated to give its 1 or 2 screen rows' bytes (dither_rows) -- in
 * Low detail's view, by its pixels' pairs, 5 lookups for 2 bytes, not 10,
 * from tables of each row's phase, nothing rotated (dither_pairs).
 */
static unsigned long slot4[5][256];
/* (Low detail's: its columns drawn in pairs, so a byte's pixels too -- 2
 * screen bytes from 5 pairs: positions 0+1 and 2+3 of the first, the pair
 * across them, 1+2 and 3+4 of the second. For each of the dither's 4 rows,
 * a row's phase: a long a color, the 2 bytes in that row and in the next --
 * no rotating, a word stored each) */
static unsigned long pairt[4][5 * 256];
static unsigned char lum_was[256] __attribute__((aligned(16)));
static int slots_made;

/*
 * The tables depend only on a color's gray (17 of them): made for each
 * gray once, then each color's copied from its gray's as the palette
 * changes -- a damage or pickup flash changes it each tic as it fades, and
 * made bit by bit for 256 colors each time they were 2.5% of real play.
 */
static unsigned long g_slot4[5][17], g_pair[4][5][17];

static void make_grays(void)
{
	static const unsigned char first[5] = { 0, 2, 4, 5, 7 }, count[5] = { 2, 2, 1, 2, 1 };
	/* (the pairs' tables: their places in the first byte, then the second) */
	static const signed char pk[5][4] = {
		{ 0, 1, -1, -1 }, { 2, 3, -1, -1 }, { 4, -1, 0, -1 },
		{ -1, -1, 1, 2 }, { -1, -1, 3, 4 } };
	unsigned char s5[4][5][17];
	int ph, k, g, j, q;

	for (ph = 0; ph < 4; ph++)
		for (k = 0; k < 5; k++)
			for (g = 0; g <= 16; g++) {
				unsigned v = 0;

				for (j = first[k]; j < first[k] + count[k]; j++)
					if (black[ph][g][j & 3])
						v |= 0x80 >> j;
				s5[ph][k][g] = v;
			}
	for (k = 0; k < 5; k++)
		for (g = 0; g <= 16; g++)
			g_slot4[k][g] = (unsigned long)s5[0][k][g] << 24 | s5[1][k][g] << 16 |
					s5[2][k][g] << 8 | s5[3][k][g];
	for (ph = 0; ph < 4; ph++) {
		int nx = (ph + 1) & 3;

		for (q = 0; q < 5; q++)
			for (g = 0; g <= 16; g++) {
				unsigned b1 = 0, b2 = 0, n1 = 0, n2 = 0;

				for (j = 0; j < 2; j++) {
					if (pk[q][j] >= 0)
						b1 |= s5[ph][pk[q][j]][g], n1 |= s5[nx][pk[q][j]][g];
					if (pk[q][2 + j] >= 0)
						b2 |= s5[ph][pk[q][2 + j]][g], n2 |= s5[nx][pk[q][2 + j]][g];
				}
				g_pair[ph][q][g] = (unsigned long)b1 << 24 | b2 << 16 | n1 << 8 | n2;
			}
	}
}

static void make_slots(void)
{
	static int grays_made;
	int ph, k, q, c;

	if (!grays_made) {
		make_grays();
		grays_made = 1;
	}
	for (k = 0; k < 5; k++) {
		const unsigned long *g = g_slot4[k];
		unsigned long *t = slot4[k];

		for (c = 0; c < 256; c++)
			t[c] = g[lum[c]];
	}
	for (ph = 0; ph < 4; ph++)
		for (q = 0; q < 5; q++) {
			const unsigned long *g = g_pair[ph][q];
			unsigned long *t = pairt[ph] + q * 256;

			for (c = 0; c < 256; c++)
				t[c] = g[lum[c]];
		}
	memcpy(lum_was, lum, 256);
	slots_made = 1;
}

void dither_rows(const unsigned char *src, unsigned char *dst, int rot, int two,
		 const unsigned long *slots, int bytes);
void dither_pairs(const unsigned char *src, unsigned char *dst, int two,
		  const unsigned long *pt, int bytes);

/* the rows the menus and messages drew on this frame (V_DrawPatch's, through
 * nug_xlat: build-doom-030.sh puts the call there) -- their letters not in
 * pairs, dithered whole */
static unsigned char overlay[200];
extern int detailshift, scaledviewwidth;

void nug_overlay(int y, int h)
{
	for (; h > 0; y++, h--)
		if (y >= 0 && y < 200)
			overlay[y] = 1;
}

/*
 * The frame: the rows whose Doom row (and grays) changed since the last,
 * dithered into the one page (the status bar, a menu, the title: not
 * again), then shown -- nug_page_show copies what differs from what's on
 * the screen, after the blank. Read from Doom's own screen (I_VideoBuffer:
 * i_video.c's copy of it into DG_ScreenBuffer not made); in a level, the
 * view's rows dithered without looking (drawn again every frame), the
 * rest compared.
 */
void I_FinishUpdate(void)
{
	DG_DrawFrame();
}

/* (c8) the frame: the palette put in if it's changed; each Doom row that's
 * new (the view's always) doubled across, 4 pixels a long, onto its two
 * screen rows */
static void frame8(void)
{
	static unsigned char was[320 * 200] __attribute__((aligned(16)));
	static struct color pal_was[256];
	static int started;
	const unsigned char *src = I_VideoBuffer;
	int y, x, all = 0, v0 = 0, v1 = 0;
	int ox = (s8_w - 640) / 2 & ~7, oy = (s8_h - 400) / 2;

	loading = 0;
	if (!started || memcmp(pal_was, colors, sizeof(pal_was))) {
		unsigned char rgb[768];
		int i;

		static unsigned char lift[256];

		/* (lighter: Doom's colors, its gamma too, dark on the Color
		 * Classic's screen -- each channel to the 0.7th, its blacks kept
		 * black, its lights near as they were) */
		if (!lift[255])
			for (i = 0; i < 256; i++) {
				double v = i / 255.0, l = v > 0 ? exp(0.7 * log(v)) : 0;

				lift[i] = (unsigned char)(l * 255 + 0.5);
			}
		memcpy(pal_was, colors, sizeof(pal_was));
		for (i = 0; i < 256; i++) {
			rgb[3 * i] = lift[colors[i].r];
			rgb[3 * i + 1] = lift[colors[i].g];
			rgb[3 * i + 2] = lift[colors[i].b];
		}
		nug_palette8(rgb, 0, 256);
	}
	if (!started) {			/* (the bars black: Doom's 0) */
		started = all = 1;
		for (y = 0; y < s8_h; y++)
			memset(s8 + (long)y * s8_st, 0, s8_w);
	}
	if (gamestate == GS_LEVEL) {
		v0 = viewwindowy, v1 = viewwindowy + viewheight;
		if (v0 < 0 || v1 > 200 || v0 > v1)
			v0 = v1 = 0;
	}
#ifdef __powerpc__
	/*
	 * On the PowerPC card: only what changed, and 8 bytes a store -- the
	 * screen past the card, on the 68040's bus, each store its own: 4 of
	 * Doom's pixels (a long of was) doubled to 8 bytes, put by stfd on
	 * both the rows, where they differ from the frame before. The view
	 * changes little from frame to frame standing, the status bar not.
	 * A sixteenth of the rows put whole each frame, in turn: anything
	 * drawn over the screen meanwhile (the volume's) gone soon after.
	 */
	static unsigned turn;

	turn++;
	for (y = 0; y < 200; y++) {
		const unsigned long *r = (const unsigned long *)(src + y * 320);
		unsigned long *w = (unsigned long *)(was + y * 320);
		static unsigned long dbl[2] __attribute__((aligned(8)));
		unsigned char *d0, *d1;
		int whole = all || !((y ^ turn) & 15);

		if (!whole && !memcmp(r, w, 320))
			continue;
		d0 = s8 + (long)(oy + 2 * y) * s8_st + ox;
		d1 = d0 + s8_st;
		for (x = 0; x < 80; x++, d0 += 8, d1 += 8) {
			unsigned long v = r[x];

			if (v == w[x] && !whole)
				continue;
			w[x] = v;
			dbl[0] = (v & 0xff000000) | (v >> 8 & 0x00ffff00) | (v >> 16 & 0xff);
			dbl[1] = (v << 16 & 0xff000000) | (v << 8 & 0x00ffff00) | (v & 0xff);
			__asm__ volatile ("lfd 0,0(%2)\n\tstfd 0,0(%0)\n\tstfd 0,0(%1)"
					  : : "b" (d0), "b" (d1), "b" (dbl) : "fr0", "memory");
		}
	}
	if (0)
#endif
	for (y = 0; y < 200; y++) {
		const unsigned char *r = src + y * 320;
		unsigned long *d0, *d1;

		if (!(y >= v0 && y < v1) && !all && !memcmp(r, was + y * 320, 320))
			continue;
		memcpy(was + y * 320, r, 320);
		d0 = (unsigned long *)(s8 + (long)(oy + 2 * y) * s8_st + ox);
		d1 = (unsigned long *)((unsigned char *)d0 + s8_st);
		for (x = 0; x < 320; x += 2) {
			unsigned long a = r[x], b = r[x + 1];
			unsigned long v = (a << 24) | (a << 16) | (b << 8) | b;

			*d0++ = v;
			*d1++ = v;
		}
	}
	nug_present();			/* (the IIfx's card: the frame shown whole, at a blank) */
	memset(overlay, 0, sizeof(overlay));
	if (show_fps) {			/* (a test's, DOOMFPS: the rate in doom.log) */
		static uint32_t t0;
		static int n;

		if (!n++)
			t0 = DG_GetTicksMs();
		else if (n == 51) {
			uint32_t t = DG_GetTicksMs() - t0;

			printf("fps: 50 frames in %u ms: %u.%02u (color)\n", t, 50000 / t, 5000000 / t % 100);
			n = 0;
		}
	}
}

/* (c8) the 1-bit page's rows y0..y1 on the screen, black and white (the
 * desktop's colors still: 0 black, 255 white), in the middle */
static void page8(int y0, int y1)
{
	int y, x, ox = (s8_w - SW) / 2, oy = (s8_h - SH) / 2;

	for (y = y0; y < y1; y++) {
		const unsigned char *b = page[0] + y * (SW / 8);
		unsigned char *d = s8 + (long)(oy + y) * s8_st + ox;

		for (x = 0; x < SW; x++)
			d[x] = b[x >> 3] & (0x80 >> (x & 7)) ? 0 : 255;
	}
}

static void sync_print(void);

void DG_DrawFrame(void)
{
	/* (on a long, as Doom's screen is: memcmp a byte at a time
	 * otherwise -- a buffer added elsewhere put this on an odd
	 * address, the frame's compares two and a half times as long) */
	static unsigned char was[320 * 200] __attribute__((aligned(16)));
	static unsigned char row_new[200];
	static int view_stale;		/* (was's view rows not kept up: the view's rows, + 1) */
	const unsigned char *src = I_VideoBuffer;
	unsigned char *p = page[0];
	int y, all = 0, v0 = 0, v1 = 0, pairs;
	uint32_t ta = show_fps ? DG_GetTicksMs() : 0, tb, tc;

	if (c8) {
		frame8();
		return;
	}
	if (!p)
		return;
	loading = 0;
	grays();
	if (!slots_made || memcmp(lum, lum_was, 256)) {
		make_slots();
		all = 1;
	}
	if (gamestate == GS_LEVEL) {
		v0 = viewwindowy, v1 = viewwindowy + viewheight;
		if (v0 < 0 || v1 > 200 || v0 > v1)
			v0 = v1 = 0;
		if (view_stale && view_stale != (v0 << 8 | v1) + 1)
			all = 1;	/* (the view's size changed) */
		view_stale = (v0 << 8 | v1) + 1;
	} else if (view_stale)
		all = 1, view_stale = 0;
	for (y = 0; y < 200; y++) {
		if (y >= v0 && y < v1) {
			row_new[y] = 1;
			continue;
		}
		row_new[y] = all || memcmp(src + y * 320, was + y * 320, 320);
		if (row_new[y])
			memcpy(was + y * 320, src + y * 320, 320);
	}
	/* (each Doom row straight onto its 1 or 2 rows of the screen; the view's
	 * in Low detail by its pairs -- not where a menu or a message drew, nor
	 * the automap's lines, the pause's word, a smaller view's border) */
	pairs = gamestate == GS_LEVEL && detailshift && !automapactive && !paused &&
		scaledviewwidth == 320;
	for (y = 0; y < 200; y++)
		if (row_new[y]) {
			int o = yfirst[y];

			if (pairs && y >= v0 && y < v1 && !overlay[y])
				dither_pairs(src + y * 320, p + o * (SW / 8), ytwo[y],
					     pairt[o & 3], SW / 8);
			else
				dither_rows(src + y * 320, p + o * (SW / 8), 8 * ((o & 3) + 1), ytwo[y],
					    slot4[0], SW / 8);
		}
	memset(overlay, 0, sizeof(overlay));
	tb = show_fps ? DG_GetTicksMs() : 0;
	if (show_fps && gamestate == GS_LEVEL) {	/* (a test's, DOOMSTOP=N: Nth frame in a level) */
		static int nf, stop = -1;
		static uint32_t t1;

		if (stop < 0)
			stop = getenv("DOOMSTOP") ? atoi(getenv("DOOMSTOP")) : 0;
		if (!nf++)
			t1 = DG_GetTicksMs();
		else if (stop && nf == stop + 1) {
			fprintf(stderr, "stop: %d frames in %u ms\n", stop, DG_GetTicksMs() - t1);
			sync_print();
			exit(0);
		}
	}
	nug_page_show(0);
	tc = show_fps ? DG_GetTicksMs() : 0;
	if (show_fps) {			/* (a test's, DOOMFPS: the rate in doom.log) */
		static uint32_t t0, td, ts;
		static int n;

		td += tb - ta, ts += tc - tb;

		if (!n++)
			t0 = DG_GetTicksMs();
		else if (n == 51) {
			uint32_t t = DG_GetTicksMs() - t0;

			printf("fps: 50 frames in %u ms: %u.%02u (dither %u ms, show %u ms)\n", t,
			       50000 / t, 5000000 / t % 100, td, ts);
			n = 0, td = ts = 0;
		}
	}
}

/* ---- the keys ---- */

static int kfd = -1;
static unsigned char kq[64][2];		/* (pressed, Doom's key) */
static int kq_h, kq_t;

/* a Linux key code (linux/input.h's: not included -- its KEY_ names are
 * Doom's too) as Doom's */
static int doom_key(int c)
{
	static const char row1[] = "1234567890";
	static const char qrow[] = "qwertyuiop[]";
	static const char arow[] = "asdfghjkl;'`";
	static const char zrow[] = "\\zxcvbnm,./";

	switch (c) {
	case 1: return KEY_ESCAPE;
	case 12: return KEY_MINUS;
	case 13: return KEY_EQUALS;
	case 14: return KEY_BACKSPACE;
	case 15: return KEY_TAB;
	case 28: case 96: return KEY_ENTER;
	case 29: case 97: return KEY_FIRE;		/* Control */
	case 42: case 54: return KEY_RSHIFT;
	case 56: case 125: case 126: return KEY_FIRE;	/* Command (Alt here), the Meta keys */
	case 100: return KEY_RALT;			/* Option (AltGr): strafe */
	case 57: return KEY_USE;			/* Space */
	case 51: return KEY_STRAFE_L;			/* , */
	case 52: return KEY_STRAFE_R;			/* . */
	case 103: return KEY_UPARROW;
	case 108: return KEY_DOWNARROW;
	case 105: return KEY_LEFTARROW;
	case 106: return KEY_RIGHTARROW;
	case 119: return KEY_PAUSE;
	case 87: return KEY_F11;
	case 88: return KEY_F12;
	}
	if (c >= 2 && c <= 11)
		return row1[c - 2];
	if (c >= 16 && c <= 27)
		return qrow[c - 16];
	if (c >= 30 && c <= 41)
		return arow[c - 30];
	if (c >= 43 && c <= 53)
		return zrow[c - 43];
	if (c >= 59 && c <= 68)
		return KEY_F1 + (c - 59);
	return 0;
}

static void keys_read(void)
{
	struct { long s, us; unsigned short type, code; int value; } ev[16];	/* (struct input_event, 32-bit) */
	int n, i;

	while (kfd >= 0 && (n = read(kfd, ev, sizeof(ev))) > 0)
		for (i = 0; i < n / (int)sizeof(ev[0]); i++) {
			int k;

			if (ev[i].type != 1 || ev[i].value == 2)	/* (EV_KEY; not repeats) */
				continue;
			{	/* (Command-Q: quit, as every app -- Command Left Alt
				 * here, or Control) */
				static int cmd;
				int c = ev[i].code;

				if (c == 29 || c == 97 || c == 56 || c == 125 || c == 126)
					cmd = ev[i].value != 0;
				else if (c == 16 && ev[i].value && cmd)
					I_Quit();
			}
			if (!(k = doom_key(ev[i].code)))
				continue;
			if ((kq_t + 1) % 64 == kq_h)
				continue;
			kq[kq_t][0] = ev[i].value != 0;
			kq[kq_t][1] = k;
			kq_t = (kq_t + 1) % 64;
		}
}

int DG_GetKey(int *pressed, unsigned char *key)
{
	struct nug_event e;

	while (nug_event(&e, 0) > 0)		/* (the desktop's: nothing for us) */
		;
	keys_read();
	if (kq_h == kq_t)
		return 0;
	*pressed = kq[kq_h][0];
	*key = kq[kq_h][1];
	kq_h = (kq_h + 1) % 64;
	return 1;
}

/* ---- the sound: effects and music mixed here, into /dev/pcm ---- */

/*
 * A thread of its own mixes it: woken each tick (20 ms at the 68030 Macs'
 * 50 Hz), it tops what's queued up to some 45 ms, each sample mixed once
 * -- the effects as they are then, the music (nugmus.c) rendered straight
 * in. Doom's frames come half a second apart and more: mixed in them, a
 * second or two had to be written ahead, thrown away and mixed again at
 * each new sound (or each new one added into it in the kernel), and a slow
 * frame still ran it out -- a gap.
 */
#define RATE	NUG_PCM_RATE
#define NCH	8
#define KEEP	(RATE * 45 / 1000)	/* (what's kept queued, at least) */
#define TICKS	(RATE / 50)		/* (a tick's: what's topped up past it) */
#define BLK	((RATE / 8) & ~3)	/* (the most mixed at once: a late wake catching up) */

struct chan {
	const unsigned char *d;		/* its samples (unsigned, 0x80 silence) */
	unsigned len;			/* how many */
	unsigned step;			/* its rate to ours, 16.16 */
	long long at;			/* the output sample it starts at */
	int vol;			/* 0..127 */
	sfxinfo_t *sfx;
	int vt_vol;			/* (the volume vt was made for: 0 at first, all 0) */
	int vt[256];			/* a sample at vol: (s - 128) * vol */
};
static struct chan ch[NCH];
static int pcm = -1;
static long long written;		/* (the thread's: output samples so far) */
static int m_on;			/* (a song playing) */
static pthread_mutex_t snd_lock = PTHREAD_MUTEX_INITIALIZER;
static pthread_t snd_thread;
static volatile int snd_run;
static unsigned short mixbuf[BLK / 2 + 2];	/* (pairs: words) */
static unsigned short clampw[2048];	/* (mixasm.S's mix_out2: acc >> 7, from
					 * -1024, clamped, its byte doubled) */
static short mbuf[BLK / 4 + 2];		/* (the music's, a block) */

#define PCM_HAVE	_IO('S', 2)	/* (nugsound.c: what's queued) */

void mix_add(int *acc, int count, const unsigned char *d, unsigned pos,
	     unsigned step, const int *vt);
void mix_out2(const int *acc, unsigned short *out, int count,
	      const unsigned short *clamp);
void mus_add(int *acc, const short *m, int count);

/* (a channel's samples at its volume: no multiply a sample) */
static void chan_vt(struct chan *h)
{
	if (h->vt_vol != h->vol) {
		int k;

		for (k = 0; k < 256; k++)
			h->vt[k] = (k - 128) * h->vol;
		h->vt_vol = h->vol;
	}
}

/* the channels done playing, freed */
static void chans_done(long long now)
{
	int c;

	for (c = 0; c < NCH; c++)
		if (ch[c].d && now - ch[c].at >= 0 &&
		    (((unsigned long long)(now - ch[c].at) * ch[c].step) >> 16) >= ch[c].len)
			ch[c].d = NULL;
}

/*
 * n output samples (a multiple of 4) mixed from what's written, written:
 * the effects at half the rate (Doom's are 11,025 a second: nothing lost),
 * the music at a quarter, each half sample clamped once and written twice
 * (mixasm.S). Locked: the channels, the music, as they are.
 */
static void mix_block(int n)
{
	static int acc[BLK / 2 + 2];
	long long hf = written >> 1;
	int nh = n / 2, c, w;

	memset(acc, 0, nh * sizeof(int));
	for (c = 0; c < NCH; c++) {
		struct chan *h = &ch[c];
		long long k0, k1;
		unsigned end;

		if (!h->d || !h->step)
			continue;
		chan_vt(h);
		/* (its half samples from k0 to k1 of these: where it starts,
		 * where it's played out) */
		end = (unsigned)(((unsigned long long)h->len << 16) / h->step);
		k0 = ((h->at + 1) >> 1) - hf;
		k1 = ((h->at + end + 1) >> 1) - hf;
		if (k0 < 0)
			k0 = 0;
		if (k1 > nh)
			k1 = nh;
		if (k0 >= k1)
			continue;
		mix_add(acc + k0, (int)(k1 - k0), h->d,
			(unsigned)(2 * (hf + k0) - h->at) * h->step,	/* (16.16) */
			2 * h->step, h->vt);
	}
	if (m_on && nmus_audible()) {	/* (each of its samples into two half ones) */
		nmus_render(mbuf, n / 4);
		mus_add(acc, mbuf, n / 4);
	}
	mix_out2(acc, mixbuf, nh, clampw);
	w = write(pcm, mixbuf, n);
	written += n;			/* (a short write's rest lost, not mixed again) */
	if (show_fps && w != n) {	/* (a test's) */
		static int told;

		if (told++ < 5)
			printf("sound: %d of %d written\n", w, n);
	}
	chans_done(written);
}

/* (anything to play: an effect, the music) */
static int snd_busy(void)
{
	int c;

	if (m_on && nmus_audible())
		return 1;
	for (c = 0; c < NCH; c++)
		if (ch[c].d)
			return 1;
	return 0;
}

static void *snd_loop(void *arg)
{
	(void)arg;
	/* (ahead of Doom's own work when it wakes -- as root; else as it is) */
	(void)!nice(-10);
	while (snd_run) {
		int have;

		pthread_mutex_lock(&snd_lock);
		have = snd_busy() ? ioctl(pcm, PCM_HAVE) : KEEP;
		if (have < 0)
			have = 0;
		if (have < KEEP) {
			int n = (KEEP + TICKS - have) & ~3;

			if (!have)	/* (ran out, or a new start: from now) */
				n = (KEEP + TICKS) & ~3;
			mix_block(n > BLK ? BLK : n);
		}
		pthread_mutex_unlock(&snd_lock);
		usleep(10000);		/* (to the next tick) */
	}
	return NULL;
}

static snddevice_t snd_devices[] = { SNDDEVICE_SB, SNDDEVICE_PAS, SNDDEVICE_GUS,
				     SNDDEVICE_WAVEBLASTER, SNDDEVICE_SOUNDCANVAS, SNDDEVICE_AWE32 };

static boolean snd_init(boolean use_sfx_prefix)
{
	int c;

	(void)use_sfx_prefix;
	pcm = open("/dev/pcm", O_WRONLY | O_NONBLOCK);
	printf("sound: /dev/pcm %s\n", pcm >= 0 ? "open" : "not there");
	if (pcm < 0)
		return false;
	for (c = 0; c < 2048; c++) {
		int v = 128 + c - 1024;

		v = v < 0 ? 0 : v > 255 ? 255 : v;
		clampw[c] = v << 8 | v;
	}
	written = 0;
	snd_run = 1;
	if (pthread_create(&snd_thread, NULL, snd_loop, NULL)) {
		snd_run = 0;
		close(pcm);
		pcm = -1;
		return false;
	}
	return true;
}

static void snd_shutdown(void)
{
	if (snd_run) {
		snd_run = 0;
		pthread_join(snd_thread, NULL);
	}
	if (pcm >= 0) {
		ioctl(pcm, _IO('S', 1));
		close(pcm);
	}
	pcm = -1;
}

static int snd_lump(sfxinfo_t *s)
{
	char name[16];

	if (s->link)
		s = s->link;
	snprintf(name, sizeof(name), "ds%s", s->name);
	return W_GetNumForName(name);
}

static void snd_update(void)
{
	/* (the thread's) */
}

static void snd_params(int c, int vol, int sep)
{
	(void)sep;
	if (c >= 0 && c < NCH) {
		pthread_mutex_lock(&snd_lock);
		ch[c].vol = vol;
		pthread_mutex_unlock(&snd_lock);
	}
}

static int snd_start(sfxinfo_t *s, int c, int vol, int sep)
{
	const unsigned char *d;
	unsigned rate, len;

	if (pcm < 0 || c < 0 || c >= NCH)
		return -1;
	if (s->lumpnum < 0)
		s->lumpnum = snd_lump(s);
	d = W_CacheLumpNum(s->lumpnum, PU_STATIC);
	if (W_LumpLength(s->lumpnum) < 8 || d[0] != 3 || d[1] != 0)
		return -1;
	rate = d[2] | d[3] << 8;
	len = d[4] | d[5] << 8 | d[6] << 16 | (unsigned)d[7] << 24;
	if (len > (unsigned)W_LumpLength(s->lumpnum) - 8)
		len = W_LumpLength(s->lumpnum) - 8;
	if (len > 32) {			/* (DMX's 16 of padding, each end) */
		d += 16;
		len -= 32;
	}
	if (show_fps) {			/* (a test's) */
		static int told;

		if (told++ < 5)
			printf("sound: %s on %d, %u at %u Hz\n", s->name, c, len, rate);
	}
	(void)sep;
	pthread_mutex_lock(&snd_lock);
	ch[c].d = d + 8;
	ch[c].len = len;
	ch[c].step = (rate << 16) / RATE;
	ch[c].at = written;		/* (the next mixed: after what's queued, ~50 ms) */
	ch[c].vol = vol;
	ch[c].sfx = s;
	pthread_mutex_unlock(&snd_lock);
	return c;
}

static void snd_stop(int c)
{
	if (c >= 0 && c < NCH) {
		pthread_mutex_lock(&snd_lock);
		ch[c].d = NULL;
		pthread_mutex_unlock(&snd_lock);
	}
}

static boolean snd_playing(int c)
{
	return c >= 0 && c < NCH && ch[c].d != NULL;
}

static void snd_cache(sfxinfo_t *s, int n)
{
	(void)s, (void)n;
}

sound_module_t DG_sound_module = {
	snd_devices, sizeof(snd_devices) / sizeof(snd_devices[0]),
	snd_init, snd_shutdown, snd_lump, snd_update, snd_params,
	snd_start, snd_stop, snd_playing, snd_cache,
};

/* ---- the music: its module (nugmus.c plays it, the sound's thread mixes it) ---- */

struct song {
	const void *d;
	int len;
};

static boolean mus_init(void) { return true; }

static void mus_shutdown(void)
{
	pthread_mutex_lock(&snd_lock);
	nmus_stop();
	m_on = 0;
	pthread_mutex_unlock(&snd_lock);
}

/* (Doom says 0..127, its default 64 -- 8 of the menu's 15: that the music's
 * full; 0 none made at all) */
static void mus_vol(int v)
{
	pthread_mutex_lock(&snd_lock);
	nmus_volume(v * 2);
	pthread_mutex_unlock(&snd_lock);
}

static void mus_pause(void)
{
	pthread_mutex_lock(&snd_lock);
	nmus_pause(1);
	pthread_mutex_unlock(&snd_lock);
}

static void mus_resume(void)
{
	pthread_mutex_lock(&snd_lock);
	nmus_pause(0);
	pthread_mutex_unlock(&snd_lock);
}

static void *mus_reg(void *d, int n)
{
	struct song *g = malloc(sizeof(*g));

	if (g)
		g->d = d, g->len = n;
	return g;
}

static void mus_unreg(void *h) { free(h); }

static void mus_play(void *h, boolean l)
{
	struct song *g = h;

	if (!g || pcm < 0)
		return;
	pthread_mutex_lock(&snd_lock);
	m_on = nmus_play(g->d, g->len, l) == 0;
	pthread_mutex_unlock(&snd_lock);
}

/* (before Doom frees the song: the thread's done with it) */
static void mus_stop(void)
{
	pthread_mutex_lock(&snd_lock);
	nmus_stop();
	m_on = 0;
	pthread_mutex_unlock(&snd_lock);
}

static boolean mus_playing(void) { return nmus_playing(); }
static void mus_poll(void) { }

music_module_t DG_music_module = {
	snd_devices, sizeof(snd_devices) / sizeof(snd_devices[0]),
	mus_init, mus_shutdown, mus_vol, mus_pause, mus_resume, mus_reg, mus_unreg,
	mus_play, mus_stop, mus_playing, mus_poll,
};

int use_libsamplerate = 0;
float libsamplerate_scale = 0.65f;

/* ---- the start ---- */

/*
 * The loading screen: DOOM's startup reads most of its WAD (Freedoom's 28
 * MB: minutes, on the SE/30's SCSI) before its first frame -- the desktop
 * frozen meanwhile looked like nothing had happened. So at once a white
 * screen, LOADING DOOM in a little font of its own, and a bar that grows
 * with each line and dot of Doom's startup messages (stdout, doom.log's:
 * a stream of ours, counting as it writes).
 */
static const unsigned char glyph5x7[][7] = {	/* (rows, 5 bits: the letters needed) */
	{ 0x10, 0x10, 0x10, 0x10, 0x10, 0x10, 0x1F },	/* L */
	{ 0x0E, 0x11, 0x11, 0x11, 0x11, 0x11, 0x0E },	/* O */
	{ 0x0E, 0x11, 0x11, 0x1F, 0x11, 0x11, 0x11 },	/* A */
	{ 0x1E, 0x11, 0x11, 0x11, 0x11, 0x11, 0x1E },	/* D */
	{ 0x0E, 0x04, 0x04, 0x04, 0x04, 0x04, 0x0E },	/* I */
	{ 0x11, 0x19, 0x15, 0x13, 0x11, 0x11, 0x11 },	/* N */
	{ 0x0E, 0x11, 0x10, 0x17, 0x11, 0x11, 0x0F },	/* G */
	{ 0x11, 0x1B, 0x15, 0x15, 0x11, 0x11, 0x11 },	/* M */
};
#define LOAD_STEPS	90		/* (about how many lines and dots there are) */
#define BAR_X	128
#define BAR_Y	190
#define BAR_W	256
static FILE *log_real;
static int load_n, load_shown = -1;

static void px_black(int x, int y)
{
	page[0][y * (SW / 8) + (x >> 3)] |= 0x80 >> (x & 7);
}

static void load_draw(void)
{
	int w = load_n * (BAR_W - 4) / LOAD_STEPS, x, y;

	if (w > BAR_W - 4)
		w = BAR_W - 4;
	if (w == load_shown)
		return;
	load_shown = w;
	for (y = BAR_Y + 2; y < BAR_Y + 10; y++)
		for (x = BAR_X + 2; x < BAR_X + 2 + w; x++)
			px_black(x, y);
	if (c8)
		page8(BAR_Y, BAR_Y + 12);
	else
		nug_page_show(0);
}

static void load_screen(void)
{
	static const char text[] = "LOADING DOOM", map[] = "LOADINGM";
	int i, r, c, x = (SW - 12 * 18) / 2, y;

	memset(page[0], 0, SW * SH / 8);
	for (i = 0; text[i]; i++, x += 18) {
		const char *g = strchr(map, text[i]);

		if (text[i] == ' ' || !g)
			continue;
		for (r = 0; r < 7; r++)
			for (c = 0; c < 5; c++)
				if (glyph5x7[g - map][r] & (0x10 >> c))
					for (y = 0; y < 9; y++)	/* (each dot 3 x 3) */
						px_black(x + c * 3 + y % 3, 150 + r * 3 + y / 3);
	}
	for (x = BAR_X; x < BAR_X + BAR_W; x++)
		px_black(x, BAR_Y), px_black(x, BAR_Y + 11);
	for (y = BAR_Y; y < BAR_Y + 12; y++)
		px_black(BAR_X, y), px_black(BAR_X + BAR_W - 1, y);
	loading = 1;
	if (c8) {			/* (the screen white, all of it, first) */
		for (y = 0; y < s8_h; y++)
			memset(s8 + (long)y * s8_st, 255, s8_w);
		page8(0, SH);
	}
	load_draw();
}

static ssize_t log_write(void *c, const char *b, size_t n)
{
	size_t i;

	(void)c;
	if (loading) {
		for (i = 0; i < n; i++)
			if (b[i] == '\n' || b[i] == '.')
				load_n++;
		load_draw();
	}
	return log_real ? (ssize_t)fwrite(b, 1, n, log_real) : (ssize_t)n;
}

/* a message in a window of its own, till it's closed */
static void tell(const char *l1, const char *l2)
{
	struct nug_event e;
	int w = nug_window(360, 56, NUG_REDRAWS, "DOOM");

	if (w < 0)
		return;
	for (;;) {
		int r = nug_event(&e, -1);

		if (r < 0 || (r > 0 && e.type == NUG_CLOSED))
			return;
		if (r > 0 && e.type == NUG_EXPOSE) {
			nug_fill(w, 0, 0, 360, 56, NUG_WHITE);
			nug_text(w, 12, 20, NUG_SYSTEM, NUG_TEXT_BLACK, l1, strlen(l1));
			nug_text(w, 12, 40, NUG_SYSTEM, NUG_TEXT_BLACK, l2, strlen(l2));
		}
	}
}

/* Doom's I_Error (build-doom-030.sh puts the call in): the screen and the
 * keyboard given back, and why it stopped said in a window of its own */
void nug_doom_error(const char *msg)
{
	char a[64], b[64];
	int n = strlen(msg), cut = n;

	if (kfd >= 0)
		ioctl(kfd, _IOW('E', 0x90, int), 0);	/* (EVIOCGRAB: the desktop's again) */
	nug_fullscreen(0);
	/* (two lines, the window's 360 pixels: broken at a space) */
	if (n > 34) {
		for (cut = 34; cut > 12 && msg[cut] != ' '; cut--)
			;
		if (cut <= 12)
			cut = 34;
	}
	snprintf(a, sizeof(a), "DOOM stopped: %.*s", cut, msg);
	snprintf(b, sizeof(b), "%.48s", msg + cut + (msg[cut] == ' '));
	tell(a, b);
}

/* (a WAD this Doom can play: an IWAD with a status bar -- STBAR, or the
 * 1.1 shareware's in halves, STMBARL: oldwad.py's) */
static int wad_ok(const char *path)
{
	unsigned char h[12], *dir;
	long n, off, i;
	int ok = 0;
	FILE *f = fopen(path, "rb");

	if (!f)
		return 0;
	if (fread(h, 1, 12, f) == 12 && !memcmp(h + 1, "WAD", 3)) {
		n = h[4] | h[5] << 8 | h[6] << 16 | (long)h[7] << 24;
		off = h[8] | h[9] << 8 | h[10] << 16 | (long)h[11] << 24;
		if (n > 0 && n < 100000 && (dir = malloc(n * 16))) {
			if (!fseek(f, off, SEEK_SET) && fread(dir, 16, n, f) == (size_t)n)
				for (i = 0; i < n && !ok; i++)
					ok = !strncmp((char *)dir + i * 16 + 8, "STBAR", 8) ||
					     !strncmp((char *)dir + i * 16 + 8, "STMBARL", 8);
			free(dir);
		}
	}
	fclose(f);
	return ok;
}

/* the first WAD there is in WADS, as -iwad (NULL: none) */
static const char *find_wad(void)
{
	static const char *const pref[] = { "doom.wad", "doom2.wad", "doom1.wad", "plutonia.wad",
					     "tnt.wad", "freedoom2.wad", "freedoom1.wad", NULL };
	static char path[300];
	int i;

	for (i = 0; pref[i]; i++) {
		DIR *d = opendir(WADS);
		struct dirent *e;

		if (!d)
			return NULL;
		while ((e = readdir(d)))
			if (!strcasecmp(e->d_name, pref[i])) {
				snprintf(path, sizeof(path), WADS "/%s", e->d_name);
				if (wad_ok(path)) {
					closedir(d);
					return path;
				}
			}
		closedir(d);
	}
	return NULL;
}

/* (a test's, DOOMFPS: at the end, a fingerprint of the game's state --
 * the random index, the tic, every thing's place and health -- for checking
 * that a change to the math plays a demo just as before) */
static void sync_print(void)
{
	extern int prndindex, detailshift;
	unsigned h = 0, n = 0;
	thinker_t *t;

	for (t = thinkercap.next; t && t != &thinkercap; t = t->next) {
		mobj_t *m = (mobj_t *)t;

		if (t->function.acp1 != (actionf_p1)P_MobjThinker)
			continue;
		h = h * 31 + m->x, h = h * 31 + m->y, h = h * 31 + m->z;
		h = h * 31 + m->health, h = h * 31 + m->angle, n++;
	}
	fprintf(stderr, "sync: tic %d rnd %d things %u hash %08x (detail %d)\n", gametic, prndindex, n, h,
		detailshift);
}

int main(int argc, char **argv)
{
	const char *wad;
	char *av[16];
	int ac = 0, i;

	if (nug_init() < 0)
		return 1;
	nug_about("DOOM\nid Software's, 1993, as doomgeneric has it\n(ozkl, GPL), on Nugget Linux's SE/30.\nPart of Nugget Linux.");
	nug_help("DOOM",
		 "DOOM\n"
		 "The arrows: move and turn. Control or Command:\n"
		 "fire. Space: open doors, press switches.\n"
		 "Shift: run. Option and an arrow: step aside\n"
		 "(or comma and period). 1 to 7: weapons.\n"
		 "Tab: the map. Escape: the menu (Quit Game\n"
		 "there).\n"
		 "\n"
		 "Its WAD is in Nugget HD, Games, WADs: DOOM1.WAD\n"
		 "(the shareware), DOOM.WAD, DOOM2.WAD or\n"
		 "Freedoom's.");
	if (!(wad = find_wad())) {
		tell("DOOM needs its game data: put DOOM1.WAD (or DOOM.WAD,",
		     "DOOM2.WAD, freedoom1.wad) in Nugget HD, Games, WADs.");
		return 1;
	}
	{	/* (the screen: asked for again for 5 s -- not given while a
		 * menu's open or the mouse is still down from the double click
		 * that opened us, a drag to the desktop) */
		int t, got;

		if ((s8 = nug_screen8(&s8_w, &s8_h, &s8_st)) && s8_w >= 640 && s8_h >= 400) {
			c8 = 1;		/* (the color Macs': in color) */
			page[0] = lpage;
			got = nug_fullscreen(1);
		} else
			got = nug_pages(&page[0], &page[1]) && nug_fullscreen(1);

		for (t = 0; !got && page[0] && t < 50; t++) {
			usleep(100000);
			got = nug_fullscreen(1);
		}
		if (!got) {
			tell("DOOM needs the whole screen, and it isn't free now:",
			     "close any menu, then open DOOM again.");
			return 1;
		}
	}
	if ((kfd = nug_keyboard()) >= 0) {
		fcntl(kfd, F_SETFL, O_NONBLOCK);
		ioctl(kfd, _IOW('E', 0x90, int), 1);	/* (EVIOCGRAB: ours) */
	}
	setenv("HOME", "/root", 1);
	if (chdir("/root"))		/* (saved games, settings) */
		(void)!chdir("/tmp");
	/* (what it says as it starts, and why if it stops: doom.log there --
	 * stdout a stream of ours, the loading bar counting it; stderr the
	 * file itself) */
	if ((log_real = fopen("doom.log", "w"))) {
		cookie_io_functions_t io = { NULL, log_write, NULL, NULL };
		FILE *f = fopencookie(NULL, "w", io);

		setvbuf(log_real, NULL, _IOLBF, 0);
		dup2(fileno(log_real), 2);
		if (f) {
			stdout = f;
			setvbuf(stdout, NULL, _IONBF, 0);
		}
	}
	load_screen();
	av[ac++] = argv[0];
	av[ac++] = "-iwad";
	av[ac++] = (char *)wad;
	{			/* (its zone: a quarter of the memory, 8 to 48 MB -- the 6
				 * it takes else drops lumps, read again from the disk) */
		static char mb[8];
		struct sysinfo si;
		unsigned long m = 4;

		if (sysinfo(&si) == 0)
			m = (unsigned long long)si.totalram * si.mem_unit / 4 >> 20;
		snprintf(mb, sizeof(mb), "%lu", m < 4 ? 4 : m > 48 ? 48 : m);	/* (4: the shareware's enough) */
		av[ac++] = "-mb";
		av[ac++] = mb;
	}
	for (i = 1; i < argc && ac < 15; i++)
		av[ac++] = argv[i];
	{			/* (a test's: DOOMARGS, more of Doom's own, -timedemo demo1) */
		static char ab[128];
		char *t, *a = getenv("DOOMARGS");

		if (a) {
			strncpy(ab, a, sizeof(ab) - 1);
			for (t = strtok(ab, " "); t && ac < 15; t = strtok(NULL, " "))
				av[ac++] = t;
		}
	}
	av[ac] = NULL;
	show_fps = getenv("DOOMFPS") != NULL;
	if (getenv("DOOMHIGH")) {	/* (a test's: High detail -- doomgeneric reads no config) */
		extern int detailLevel;

		detailLevel = 0;
	}
	if (show_fps)
		I_AtExit(sync_print, true);
	doomgeneric_Create(ac, av);
	if (getenv("DOOMMENU")) {	/* (a test's: the menu open, MAME's keys not reaching Doom) */
		extern void M_StartControlPanel(void);

		M_StartControlPanel();
	}
	for (;;)
		doomgeneric_Tick();
}
