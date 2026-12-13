/*
 * game.c: a full-screen game for the Macintosh Plus -- start here for one.
 *
 * Catch the ball: Left and Right (or A, D) move the paddle, Escape or Q
 * quits. Small, but it has the pieces a fast game on the Plus needs:
 *
 * - the whole screen from the desktop (nug_fullscreen), a window opened
 *   first (without one the desktop's "Opening..." box stays up);
 * - both of the Plus's screens: one drawn while the other's shown, then
 *   flipped at the vertical blank (macplusfb's ioctls) -- no tearing;
 * - the blanks counted by looking at the kernel's counter (no MMU: we can
 *   read it), not by sleeping in a system call;
 * - only what moved drawn again: each page remembers what it had on it
 *   (the page we draw on shows the frame before last);
 * - the keyboard read straight from the kernel (held keys, at once);
 * - sound, text in the terminal font.
 *
 * Build:   sdk/build.sh Catch sdk/template/game.c
 * Disk:    sdk/mkdisk.py catch.dsk --games Catch
 * The Plus only: the Lisa has one screen and no page flipping (there, use
 * a NUG_DIRECT window -- see the SDK's README, Animation).
 */
#include <fcntl.h>
#include <string.h>
#include <unistd.h>
#include <sys/ioctl.h>
#include <linux/fb.h>
#include <linux/input.h>
#include "nugapp.h"
#include "font6x13.h"		/* (the terminal's font: sdk/build.sh puts it in reach) */

#define MACPLUSFB_PAGE		_IOW('F', 0x90, int)		/* show page 0 or 1 */
#define MACPLUSFB_VBLS		_IOR('F', 0x91, unsigned long)	/* blanks so far */
#define MACPLUSFB_ALT		_IOR('F', 0x92, unsigned long)	/* the second page's address */
#define MACPLUSFB_WAITVBL	_IOW('F', 0x93, unsigned long)	/* sleep till a blank after n */
#define MACPLUSFB_VBLADDR	_IOR('F', 0x95, unsigned long)	/* the blank counter's address */

#define SW	512
#define SH	342
#define STRIDE	64		/* bytes a row; a bit a pixel, 1 black */

static unsigned char *page[2];
static int back = 1, fbfd = -1, kfd = -1;
static unsigned long flip_vbl;		/* the count when we last flipped */
static volatile unsigned long *vblp;	/* the kernel's blank counter */
static unsigned char held[KEY_MAX / 8 + 1];
#define HELD(k)	(held[(k) >> 3] & (1 << ((k) & 7)))

/* ---- the screen ---- */

static unsigned long vbl_count(void)
{
	unsigned long v;

	if (vblp)
		return *vblp & 0x7fffffff;
	ioctl(fbfd, MACPLUSFB_VBLS, &v);	/* (an older kernel) */
	return v & 0x7fffffff;
}

/* wait for a blank after count n: the page shown till then is free */
static void vbl_after(unsigned long n)
{
	if (!vblp)
		ioctl(fbfd, MACPLUSFB_WAITVBL, n);
	else
		while (vbl_count() == n)
			;		/* (a game could do useful work here) */
}

static int screen_open(void)
{
	struct fb_fix_screeninfo fix;
	unsigned long alt = 0, a = 0;

	fbfd = open("/dev/fb0", O_RDWR);
	if (fbfd < 0 || ioctl(fbfd, FBIOGET_FSCREENINFO, &fix) ||
	    ioctl(fbfd, MACPLUSFB_ALT, &alt) || !alt)
		return 0;		/* (not a Plus: no second page) */
	if (!nug_fullscreen(1))
		return 0;		/* (the desktop can't lend it now) */
	page[0] = (unsigned char *)fix.smem_start;
	page[1] = (unsigned char *)alt;
	if (ioctl(fbfd, MACPLUSFB_VBLADDR, &a) == 0 && a)
		vblp = (volatile unsigned long *)a;
	flip_vbl = vbl_count() - 1;	/* (page 1 isn't shown: draw on it at once) */
	memset(page[1], 0, STRIDE * SH);
	return 1;
}

/* show the page just drawn (from the next blank); draw on the other next */
static void flip(void)
{
	flip_vbl = ioctl(fbfd, MACPLUSFB_PAGE, back);
	back ^= 1;
}

/* ---- drawing (black on white: set bits; white: clear them) ---- */

/* rows y0..y1-1, pixels x0..x1-1, all black (v 1) or white (v 0) */
static void rect(unsigned char *p, int x0, int y0, int x1, int y1, int v)
{
	int y, b0 = x0 >> 3, b1 = (x1 - 1) >> 3;
	unsigned char lm = 0xff >> (x0 & 7), rm = 0xff << (7 - ((x1 - 1) & 7));

	if (y1 > SH)
		y1 = SH;		/* (never past the page: it's memory, unguarded) */
	if (x0 >= x1 || y0 >= y1)
		return;
	for (y = y0; y < y1; y++) {
		unsigned char *q = p + y * STRIDE;
		int b;

		if (b0 == b1) {
			q[b0] = v ? q[b0] | (lm & rm) : q[b0] & ~(lm & rm);
			continue;
		}
		q[b0] = v ? q[b0] | lm : q[b0] & ~lm;
		for (b = b0 + 1; b < b1; b++)
			q[b] = v ? 0xff : 0;
		q[b1] = v ? q[b1] | rm : q[b1] & ~rm;
	}
}

/* the ball: 16 x 16, its rows (1 black) drawn at any pixel x */
static const unsigned short ball[16] = {
	0x07e0, 0x1ff8, 0x3ffc, 0x7ffe, 0x7ffe, 0xfcff, 0xf87f, 0xf87f,
	0xf87f, 0xfcff, 0xfffe, 0x7ffe, 0x7ffe, 0x3ffc, 0x1ff8, 0x07e0,
};

static void draw_ball(unsigned char *p, int x, int y)
{
	int r, sh = x & 7;

	for (r = 0; r < 16 && y + r < SH; r++) {
		unsigned char *q = p + (y + r) * STRIDE + (x >> 3);
		unsigned long v = (unsigned long)ball[r] << 8 >> sh;	/* (24 bits) */

		q[0] |= v >> 16;
		q[1] |= v >> 8;
		if ((x >> 3) + 2 < STRIDE)
			q[2] |= v;
	}
}

/* text, black, in the 6 x 13 font */
static void text(unsigned char *p, int x, int y, const char *s)
{
	for (; *s && x + 6 <= SW; s++, x += 6) {
		const unsigned char *g = font6x13 + 13 * (*s < 32 || *s > 126 ? 0 : *s - 32);
		unsigned char *q = p + y * STRIDE + (x >> 3);
		int r;

		for (r = 0; r < 13; r++, q += STRIDE) {
			unsigned v = (unsigned)(g[r] & 0xfc) << 8 >> (x & 7);

			q[0] |= v >> 8;
			if ((x >> 3) + 1 < STRIDE)
				q[1] |= v;
		}
	}
}

/* ---- the game ---- */

#define PW	64		/* the paddle */
#define PH	8
#define PY	(SH - 24)

/* what each page has on it, to clear next time it's drawn on */
struct was { int bx, by, px, score; } was[2];

int main(void)
{
	struct nug_event e;
	int bx = 100, by = 60, dx = 2, dy = 2, px = (SW - PW) / 2, score = 0, look = 0, k;
	unsigned long last;

	if (nug_init() < 0)
		return 1;
	nug_about("Catch\nThe Nugget SDK's full-screen example.");
	/* (a window first: the desktop's "Opening..." box goes then) */
	if (nug_window(240, 40, NUG_REDRAWS | NUG_DIRECT | NUG_NOPOINTER, "Catch") < 0)
		return 1;
	if (!screen_open())
		return 1;
	kfd = open("/dev/input/event0", O_RDONLY | O_NONBLOCK);
	if (kfd >= 0)
		ioctl(kfd, EVIOCGRAB, 1);	/* (the keys ours, not the desktop's) */
	for (k = 0; k < 2; k++) {		/* (both pages: white, the line at the foot) */
		memset(page[k], 0, STRIDE * SH);
		rect(page[k], 0, SH - 4, SW, SH, 1);
		was[k].score = -1;
	}
	last = vbl_count();
	for (;;) {
		struct input_event ev[16];
		int n, i;
		unsigned long now;

		/* the keys: held or not */
		while (kfd >= 0 && (n = read(kfd, ev, sizeof(ev))) > 0)
			for (i = 0; i < n / (int)sizeof(ev[0]); i++)
				if (ev[i].type == EV_KEY && ev[i].code < KEY_MAX) {
					if (ev[i].value)
						held[ev[i].code >> 3] |= 1 << (ev[i].code & 7);
					else
						held[ev[i].code >> 3] &= ~(1 << (ev[i].code & 7));
				}
		if (HELD(KEY_ESC) || HELD(KEY_Q))
			break;
		/* the desktop's events, now and then (a quit from its menu) */
		if (!(++look & 7))
			while ((n = nug_event(&e, 0)) > 0)
				if (e.type == NUG_CLOSED)
					goto out;
		/* a step for each blank since the last: the same speed whatever
		 * the frame rate */
		now = vbl_count();
		for (; last != now; last++) {
			if (HELD(KEY_LEFT) || HELD(KEY_A))
				px -= 4;
			if (HELD(KEY_RIGHT) || HELD(KEY_D))
				px += 4;
			px = px < 0 ? 0 : px > SW - PW ? SW - PW : px;
			bx += dx, by += dy;
			if (bx <= 0 || bx >= SW - 16)
				dx = -dx, bx += dx;
			if (by <= 20)
				dy = -dy, by += dy;
			if (dy > 0 && by + 16 >= PY && by + 16 < PY + PH && bx + 16 > px && bx < px + PW) {
				dy = -dy;
				score++;
				nug_tone(880, 40);	/* (short: sound costs the CPU) */
			}
			if (by + 16 >= SH - 4) {	/* (missed: again from the top -- before
						 * the line at the foot, or its erasing
						 * would take bits of the line too) */
				bx = 100, by = 60, dy = 2;
				score = 0;
				nug_glide(400, 100, 300);
			}
		}
		/* draw on the page not shown: wait till it's free, clear what it
		 * had, draw what's there now */
		vbl_after(flip_vbl);
		{
			unsigned char *p = page[back];
			struct was *w = &was[back];

			rect(p, w->bx, w->by, w->bx + 16, w->by + 16, 0);
			rect(p, w->px, PY, w->px + PW, PY + PH, 0);
			draw_ball(p, bx, by);
			rect(p, px, PY, px + PW, PY + PH, 1);
			if (w->score != score) {
				char s[24] = "Score: ", *q = s + 7;
				int v = score, d = 1000;

				for (; d; d /= 10)
					*q++ = '0' + (v / d) % 10;
				*q = 0;
				rect(p, 8, 4, 8 + 6 * 11, 17, 0);
				text(p, 8, 4, s);
				w->score = score;
			}
			w->bx = bx, w->by = by, w->px = px;
		}
		flip();
	}
out:
	if (kfd >= 0)
		ioctl(kfd, EVIOCGRAB, 0);
	nug_fullscreen(0);
	return 0;
}
