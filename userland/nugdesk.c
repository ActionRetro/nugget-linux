/*
 * nugdesk: the Nugget Linux desktop in one program, on the Mac Plus
 * (-DMACPLUS) and on the Lisa. It looks and works as the Plus's Nano-X
 * desktop (NADS: desktop/, nxfiles and nanowm), drawn straight to the
 * screen with no window server:
 *
 *   - the menu bar: the triangle (About, Settings, Restart, Shut Down,
 *     Quit Desktop), Apps, Disk, Edit, and the time
 *   - windows framed as on the Lisa: a white caption, the front window's
 *     title white in a black box between bars, a close box at the left, a
 *     grow strip under the ones that resize; an outline while one's
 *     dragged or sized, through the desktop's grey; double-click a title
 *     bar and the window's a tile at the bottom left (NeXTSTEP's
 *     miniwindows) until the tile's clicked
 *   - the desktop's icons down the right (Nugget, the RAM disk, the
 *     Trash) and folder windows of icons, with a scroll bar
 *   - alerts, and the Lisa's Wait box
 *   - apps: Terminal (the shell on a pty), NugMon, Eyes, About
 *
 * The system font is the Plus ROM's Chicago, read from the ROM (the Lisa
 * has none: the kernel's 6x11 there); the terminal's and NugMon's is
 * X's 6x13 (public domain), as the Plus desktop's. On the Plus the kernel
 * draws the pointer (/dev/kcursor, asm/macplus_cursor.h), as for Nano-X:
 * it moves while we're busy. On the Lisa, we draw it.
 *
 * There's no copy of what's under a window: what's uncovered is drawn
 * again (the desktop, then each window from the back). An open menu keeps
 * what's under it, and puts it back.
 *
 * The mouse is /dev/input/mice, the keys the console's (raw: they go to
 * the window in front; Option-N a new terminal, Option-W closes the front
 * window, Option-Q quits), and the console is in graphics mode while we
 * run.
 *
 * NUGDESK_SCRIPT=file: mouse and keys from a file instead, a line each,
 * for testing in MAME (whose mouse a script can't move):
 *   move X Y      the pointer to X, Y
 *   down / up     the button
 *   dbl           a double click
 *   key TEXT      typed (\n, \r, \e, \\ as in C)
 *   wait MS       before the next line
 */
#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <termios.h>
#include <time.h>
#include <unistd.h>
#include <linux/fb.h>
#include <linux/kd.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <sys/select.h>
#include <sys/time.h>
#include <sys/wait.h>
#include <sys/stat.h>
#include <sys/sysinfo.h>
#include <sys/utsname.h>
#include <dirent.h>
#include <stdarg.h>
#include <stdio.h>		/* (rename only) */
#include <linux/fd.h>

typedef unsigned char u8;
typedef unsigned short u16;
typedef unsigned short GR_BITMAP;

#include "font6x11.h"		/* (the build makes these: the kernel's 6x11, */
#include "font6x13.h"		/*  X's 6x13 from Microwindows) */
#include "aboutlogo.h"		/* (desktop/: the About box's logo, 64x64) */
#include "microwindows/src/nanox/wmicons.h"	/* the apps' icons */

#ifdef MACPLUS
#ifndef SINGLE
#define MACDISK	1		/* Mac floppies (hfsd: the set's, not the single disk's) */
#endif
#include "asm/macplus_cursor.h"	/* (the kernel's: the pointer it draws) */
#define SW	512
#define SH	342
#define STRIDE	64
#define MACHINE	"Macintosh"
#else
#define SW	720
#define SH	364
#define STRIDE	90
#define MACHINE	"Lisa"
#endif

static u8 *fb;

/* (no stdio: uClibc's printf and time zones are a good part of a program
 * here, and every KB of the root is RAM) */
static char *put_num(char *p, unsigned long n, int width)
{
	char t[12];
	int k = 0;

	do
		t[k++] = '0' + n % 10;
	while (n /= 10);
	while (width-- > k)
		*p++ = ' ';
	while (k)
		*p++ = t[--k];
	*p = 0;
	return p;
}

static char *put_str(char *p, const char *s)
{
	while (*s)
		*p++ = *s++;
	*p = 0;
	return p;
}

/* strings, one after another, into d (n long): the last NULL */
static void cat(char *d, int n, ...)
{
	va_list ap;
	const char *s;
	int k = strlen(d);

	va_start(ap, n);
	while ((s = va_arg(ap, const char *)))
		while (*s && k < n - 1)
			d[k++] = *s++;
	d[k] = 0;
	va_end(ap);
}

#define SET(buf, ...)	((buf)[0] = 0, cat(buf, sizeof(buf), __VA_ARGS__, (char *)0))
#define ADD(buf, ...)	cat(buf, sizeof(buf), __VA_ARGS__, (char *)0)

static void say(const char *s)
{
	write(2, s, strlen(s));
}

static long long now_ms(void)
{
	struct timeval tv;

	gettimeofday(&tv, NULL);
	return (long long)tv.tv_sec * 1000 + tv.tv_usec / 1000;
}

static int quit;

/* pipes from helpers, watched in the main loop: fd and what reads it */
#define NWATCH	4
static struct { int fd; void (*read)(void); } watch[NWATCH];

static void fd_watch(int fd, void (*rd)(void))
{
	int i;

	for (i = 0; i < NWATCH; i++)
		if (!watch[i].read) {
			watch[i].fd = fd;
			watch[i].read = rd;
			return;
		}
}

static void fd_unwatch(int fd)
{
	int i;

	for (i = 0; i < NWATCH; i++)
		if (watch[i].read && watch[i].fd == fd)
			watch[i].read = NULL;
}

/* ---- drawing, within clip ---- */

struct rect {
	int x0, y0, x1, y1;		/* x1, y1 past the edge */
};

static struct rect clip = { 0, 0, SW, SH };

enum { WHITE, BLACK, GRAY, INVERT, DIM };	/* DIM: half the pixels white */

static int max(int a, int b) { return a > b ? a : b; }
static int min(int a, int b) { return a < b ? a : b; }

static struct rect r_and(struct rect a, struct rect b)
{
	struct rect r = { max(a.x0, b.x0), max(a.y0, b.y0), min(a.x1, b.x1), min(a.y1, b.y1) };

	return r;
}

static int r_empty(struct rect r) { return r.x0 >= r.x1 || r.y0 >= r.y1; }

static struct rect R(int x0, int y0, int x1, int y1)
{
	struct rect r = { x0, y0, x1, y1 };

	return r;
}

static int r_in(struct rect r, int x, int y)
{
	return x >= r.x0 && x < r.x1 && y >= r.y0 && y < r.y1;
}

/* the desktop's pattern, lined up with the screen: the Mac's 50% grey */
static u8 desk_pat[8] = { 0xAA, 0x55, 0xAA, 0x55, 0xAA, 0x55, 0xAA, 0x55 };

static void fill(int x0, int y0, int x1, int y1, int pat)
{
	struct rect r = r_and(R(x0, y0, x1, y1), clip);
	int y;

	if (r_empty(r))
		return;
	for (y = r.y0; y < r.y1; y++) {
		u8 *row = fb + y * STRIDE, v;
		int b0 = r.x0 >> 3, b1 = (r.x1 - 1) >> 3, b;
		u8 m0 = 0xff >> (r.x0 & 7), m1 = 0xff << (7 - ((r.x1 - 1) & 7));

		v = pat == BLACK ? 0xff : pat == GRAY ? desk_pat[y & 7] :
		    pat == DIM ? ((y & 1) ? 0xAA : 0x55) : 0;
		if (b0 == b1)
			m0 &= m1;
		if (pat == INVERT || pat == DIM) {
			if (pat == INVERT) {
				row[b0] ^= m0;
				for (b = b0 + 1; b < b1; b++)
					row[b] ^= 0xff;
				if (b0 != b1)
					row[b1] ^= m1;
			} else {
				row[b0] &= ~(v & m0);
				for (b = b0 + 1; b < b1; b++)
					row[b] &= ~v;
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

/* a rectangle's outline, w by h at x, y (as GrRect) */
static void rect(int x, int y, int w, int h, int pat)
{
	fill(x, y, x + w, y + 1, pat);
	fill(x, y + h - 1, x + w, y + h, pat);
	fill(x, y + 1, x + 1, y + h - 1, pat);
	fill(x + w - 1, y + 1, x + w, y + h - 1, pat);
}

/* the n first bits of v at x, y: how they're put */
enum { P_COPY, P_SET, P_CLR, P_XOR };

static void put_bits(int x, int y, u16 v, int n, int how)
{
	unsigned int vv, mm, allow = ~0u;
	int b, i;

	if (n <= 0 || y < clip.y0 || y >= clip.y1 || x >= clip.x1 || x + n <= clip.x0)
		return;
	if (x < clip.x0 || x + n > clip.x1) {
		allow = 0;
		for (i = 0; i < n; i++)
			if (x + i >= clip.x0 && x + i < clip.x1)
				allow |= 0x800000u >> ((x & 7) + i);
	}
	/* 24 bits: the first pixel at bit 23 - (x & 7) */
	vv = ((unsigned int)v << 8) >> (x & 7);
	mm = ((((0xffffu << (16 - n)) & 0xffff) << 8) >> (x & 7)) & allow;
	if (how != P_COPY)
		mm &= vv;
	for (b = 0; b < 3; b++) {
		int bx = (x >> 3) + b;
		u8 bm = mm >> (16 - 8 * b), bv = vv >> (16 - 8 * b), *p;

		if (!bm || bx < 0 || bx >= STRIDE)
			continue;
		p = fb + y * STRIDE + bx;
		switch (how) {
		case P_COPY: *p = (*p & ~bm) | (bv & bm); break;
		case P_SET: *p |= bm; break;
		case P_CLR: *p &= ~bm; break;
		case P_XOR: *p ^= bm; break;
		}
	}
}

/* a bitmap of w by h, rows of (w + 15) / 16 words */
static void blit(int x, int y, int w, int h, const u16 *bits, int how)
{
	int r, c, words = (w + 15) / 16;

	for (r = 0; r < h; r++)
		for (c = 0; c < words; c++)
			put_bits(x + 16 * c, y + r, bits[r * words + c], min(16, w - 16 * c), how);
}

static unsigned int isqrt(unsigned int v)
{
	unsigned int r = 0, b = 1u << 30;

	while (b > v)
		b >>= 2;
	while (b) {
		if (v >= r + b) {
			v -= r + b;
			r = (r >> 1) + b;
		} else
			r >>= 1;
		b >>= 2;
	}
	return r;
}

/* ---- fonts ---- */

/*
 * The system font (menus, titles, labels, dialogs): Chicago 12, the Plus
 * ROM's own (FONT 12 in its resources), its printable ASCII copied out as
 * the Plus desktop's server does (genfont.c); the kernel's 6x11 where
 * there's no such ROM (the Lisa).
 */
#define CH_FIRST	32
#define CH_COUNT	95
static u16 sf_bits[CH_COUNT * 16];
static u8 sf_w[CH_COUNT];
static int font_h = 11, font_asc = 9;

static void sysfont_6x11(void)
{
	int c, r;

	for (c = 0; c < CH_COUNT; c++) {
		sf_w[c] = 6;
		for (r = 0; r < 11; r++)
			sf_bits[c * 16 + r] = font6x11[(CH_FIRST + c) * 11 + r] << 8;
	}
	font_h = 11;
	font_asc = 9;
}

#ifdef MACPLUS
#define ROM_BASE	((const u8 *)0x400000)
#define ROM_SIZE	0x20000

static unsigned rd16(const u8 *p) { return p[0] << 8 | p[1]; }
static unsigned long rd32(const u8 *p) { return (unsigned long)rd16(p) << 16 | rd16(p + 2); }

/* FONT 12 in the ROM: its data, or NULL */
static const u8 *rom_font(void)
{
	const u8 *r = ROM_BASE, *map, *tl, *e;
	unsigned long m = rd32(r + 0x1a);	/* the resource map's offset */
	int nt, i, j;

	if (m < 0x100 || m + 4 + 32 > ROM_SIZE)
		return NULL;
	map = r + m + 4;
	tl = map + rd16(map + 24);		/* the type list */
	if (tl < r || tl + 2 > r + ROM_SIZE)
		return NULL;
	nt = rd16(tl) + 1;
	for (i = 0; i < nt && i < 64; i++) {
		const u8 *t = tl + 2 + 8 * i;

		if (t + 8 > r + ROM_SIZE || memcmp(t, "FONT", 4))
			continue;
		for (j = 0; j <= (int)rd16(t + 4); j++) {
			unsigned long d;

			e = tl + rd16(t + 6) + 12 * j;
			if (e + 8 > r + ROM_SIZE || rd16(e) != 12)
				continue;
			d = rd32(e + 4) & 0xffffff;
			return d + 26 < ROM_SIZE ? r + d : NULL;
		}
	}
	return NULL;
}

static int sysfont_chicago(void)
{
	const u8 *f = rom_font(), *bits, *loc, *ow;
	int fc, lc, h, rw, kern, c, y, x;

	if (!f)
		return 0;
	fc = rd16(f + 2);
	lc = rd16(f + 4);
	kern = (short)rd16(f + 8);
	h = rd16(f + 14);
	rw = rd16(f + 24);
	if (fc > CH_FIRST || lc < CH_FIRST + CH_COUNT - 1 || h > 16 || h < 8 || rw < 1)
		return 0;
	bits = f + 26;
	loc = bits + rw * 2 * h;
	ow = loc + 2 * (lc - fc + 3);
	if (ow + 2 * (lc - fc + 3) > ROM_BASE + ROM_SIZE)
		return 0;
	for (c = 0; c < CH_COUNT; c++) {
		int i = CH_FIRST + c - fc, owv, x0, x1, off, wid;

		if (rd16(ow + 2 * i) == 0xffff)
			i = lc - fc + 1;
		owv = rd16(ow + 2 * i);
		x0 = rd16(loc + 2 * i);
		x1 = rd16(loc + 2 * i + 2);
		off = (owv >> 8) + kern;
		wid = owv & 0xff;
		if (wid > 16)
			wid = 16;
		sf_w[c] = wid;
		for (y = 0; y < h; y++) {
			u16 v = 0;

			for (x = x0; x < x1; x++) {
				int px = off + x - x0;

				if (px >= 0 && px < 16 && (bits[y * rw * 2 + x / 8] >> (7 - x % 8) & 1))
					v |= 0x8000 >> px;
			}
			sf_bits[c * 16 + y] = v;
		}
	}
	font_h = h;
	font_asc = rd16(f + 18);
	return 1;
}
#endif

static int ch_index(u8 c)
{
	return c >= CH_FIRST && c < CH_FIRST + CH_COUNT ? c - CH_FIRST : '?' - CH_FIRST;
}

static int text_w(const char *s, int n)
{
	int w = 0;

	while (n-- > 0 && *s)
		w += sf_w[ch_index(*s++)];
	return w;
}

static int str_w(const char *s) { return text_w(s, strlen(s)); }

/* n characters of s at x, its top at y, in BLACK or WHITE (only the
 * glyphs' own pixels: the ground's what's there) */
static void text_n(int x, int y, const char *s, int n, int color)
{
	int w = text_w(s, n);

	/* all of it showing (nearly always): a row of the whole string at a
	 * time, the glyphs' bits gathered and put a byte at a time */
	if (x >= clip.x0 && x >= 0 && x + w + 16 <= SW && x + w <= clip.x1 &&
	    y >= clip.y0 && y + font_h <= clip.y1) {
		int r;

		for (r = 0; r < font_h; r++) {
			u8 *row = fb + (y + r) * STRIDE + (x >> 3);
			unsigned long acc = 0;
			int nb = x & 7, k;
			const char *p = s;

			for (k = n; k-- > 0 && *p; p++) {
				int c = ch_index(*p);

				acc |= ((unsigned long)sf_bits[c * 16 + r] << 16) >> nb;
				nb += sf_w[c];
				while (nb >= 8) {
					if (color == WHITE)
						*row++ &= ~(u8)(acc >> 24);
					else
						*row++ |= (u8)(acc >> 24);
					acc <<= 8;
					nb -= 8;
				}
			}
			/* (what's left: the last glyph's, past its advance too) */
			for (k = 0; k < 3 && acc; k++) {
				if (color == WHITE)
					*row++ &= ~(u8)(acc >> 24);
				else
					*row++ |= (u8)(acc >> 24);
				acc <<= 8;
			}
		}
		return;
	}
	for (; n-- > 0 && *s; s++) {
		int c = ch_index(*s), r;

		if (x < clip.x1 && x + sf_w[c] > clip.x0 && y < clip.y1 && y + font_h > clip.y0)
			for (r = 0; r < font_h; r++)
				put_bits(x, y + r, sf_bits[c * 16 + r], 16, color == WHITE ? P_CLR : P_SET);
		x += sf_w[c];
	}
}

static void text(int x, int y, const char *s, int color)
{
	text_n(x, y, s, strlen(s), color);
}

/* the fixed font (the terminal's, NugMon's, the tiles'): 6x13, a cell
 * painted (black on white, or inverted) */
#define FW	6
#define FH	13

static void glyph(int x, int y, u8 c, int inv)
{
	const u8 *g;
	int r;

	if (x >= clip.x1 || x + FW <= clip.x0 || y >= clip.y1 || y + FH <= clip.y0)
		return;
	if (c < 32 || c > 126)
		c = ' ';
	g = font6x13 + FH * (c - 32);
	for (r = 0; r < FH; r++)
		put_bits(x, y + r, (u16)(inv ? ~g[r] : g[r]) << 8, FW, P_COPY);
}

static void ftext(int x, int y, const char *s, int n)
{
	for (; n-- > 0 && *s; s++, x += FW)
		glyph(x, y, *s, 0);
}

/* ---- the pointer: a black arrow with a white halo (the Plus desktop's) ---- */

static const u16 arrow_ink[16] = {
	0x0000, 0x4000, 0x6000, 0x7000, 0x7800, 0x7c00, 0x7e00, 0x7f00,
	0x7f80, 0x7fc0, 0x7c00, 0x6c00, 0x4600, 0x0600, 0x0300, 0x0000,
};
static const u16 arrow_mask[16] = {
	0xe000, 0xf000, 0xf800, 0xfc00, 0xfe00, 0xff00, 0xff80, 0xffc0,
	0xffe0, 0xffe0, 0xffe0, 0xff00, 0xff00, 0xef80, 0x0f80, 0x0780,
};
#define HOTX	1
#define HOTY	1

static int mx = SW / 2, my = SH / 2;

#ifdef MACPLUS
/*
 * The kernel draws it, at each vertical blank, unless we're drawing (busy):
 * we set busy before drawing, and take it off the screen first if we'll
 * draw where it is; clear busy when done, and it's back within 16 ms.
 */
static struct macplus_cursor *kc;

static void kc_open(void)
{
	struct macplus_cursor *c;
	int fd = open("/dev/kcursor", O_RDONLY);

	if (fd < 0)
		return;
	if (read(fd, &c, sizeof(c)) != sizeof(c)) {
		close(fd);
		return;
	}
	fcntl(fd, F_SETFD, FD_CLOEXEC);		/* kept open: closed, it goes */
	mpc_busy(c);
	c->on = 0;
	c->drawn = 0;
	c->x = mx;
	c->y = my;
	c->minx = 0;
	c->miny = 0;
	c->maxx = SW - 1;
	c->maxy = SH - 1;
	c->thresh = 5;			/* (Nano-X's acceleration) */
	c->scale = 3;
	c->pitch = STRIDE;
	c->rows = SH;
	c->screen = fb;
	c->h = 16;
	c->hotx = HOTX;
	c->hoty = HOTY;
	memcpy(c->mask, arrow_mask, sizeof(c->mask));
	memcpy(c->ink, arrow_ink, sizeof(c->ink));
	mpc_preshift(c);
	c->on = 1;
	kc = c;
	mpc_done(c);
}
#endif

/* ours (no kernel cursor): drawn over the screen, what was under it kept */
static int ptr_on;
static u8 under[16][3];
static int under_x, under_y;

static void ptr_hide_r(struct rect r)
{
	int row, b;

#ifdef MACPLUS
	if (kc) {
		mpc_busy(kc);
		if (kc->drawn && !r_empty(r_and(r, R(kc->dx, kc->dy, kc->dx + 16, kc->dy + 16))))
			mpc_erase(kc);
		return;
	}
#endif
	if (!ptr_on || r_empty(r_and(r, R(under_x, under_y, under_x + 24, under_y + 16))))
		return;
	for (row = 0; row < 16 && under_y + row < SH; row++)
		for (b = 0; b < 3 && (under_x >> 3) + b < STRIDE; b++)
			if (under_y + row >= 0 && (under_x >> 3) + b >= 0)
				fb[(under_y + row) * STRIDE + (under_x >> 3) + b] = under[row][b];
	ptr_on = 0;
}

static void ptr_hide(void)
{
	ptr_hide_r(R(0, 0, SW, SH));
}

static void ptr_show(void)
{
	int row, b, x = mx - HOTX, y = my - HOTY;

#ifdef MACPLUS
	if (kc) {
		mpc_done(kc);		/* (the kernel puts it back) */
		return;
	}
#endif
	if (ptr_on && (under_x != (x & ~7) || under_y != y))
		ptr_hide();
	if (ptr_on)
		return;
	under_x = x & ~7;
	under_y = y;
	for (row = 0; row < 16; row++) {
		unsigned int m = (unsigned int)arrow_mask[row] << 8 >> (x & 7);
		unsigned int v = (unsigned int)arrow_ink[row] << 8 >> (x & 7);

		for (b = 0; b < 3; b++) {
			int yy = y + row, bx = (x >> 3) + b;
			u8 *p, bm = m >> (16 - 8 * b), bv = v >> (16 - 8 * b);

			if (yy < 0 || yy >= SH || bx < 0 || bx >= STRIDE)
				continue;
			p = fb + yy * STRIDE + bx;
			under[row][b] = *p;
			*p = (*p & ~bm) | (bv & bm);
		}
	}
	ptr_on = 1;
}

/* the pointer's moved to x, y (by a script, or our own reckoning) */
static void ptr_set(int x, int y)
{
	mx = min(SW - 1, max(0, x));
	my = min(SH - 1, max(0, y));
#ifdef MACPLUS
	if (kc) {
		kc->x = mx;
		kc->y = my;
	}
#endif
}

/* ---- icons: 32x32, a bitmap and its mask (nxfiles' shapes) ---- */

enum { I_FOLDER, I_DOC, I_TEXT, I_APP, I_FLOPPY, I_BADDISK, I_HD, I_RAM, I_TRASH, I_COUNT };

typedef struct {
	u16 bits[64];
	u16 mask[64];
} Icon;

static Icon *icons;		/* [I_COUNT], allocated */

static void ipx(u16 *b, int x, int y)
{
	if (x >= 0 && x < 32 && y >= 0 && y < 32)
		b[y * 2 + (x >> 4)] |= 0x8000 >> (x & 15);
}

static void ihline(u16 *b, int x1, int x2, int y)
{
	for (; x1 <= x2; x1++)
		ipx(b, x1, y);
}

static void ivline(u16 *b, int x, int y1, int y2)
{
	for (; y1 <= y2; y1++)
		ipx(b, x, y1);
}

static void ibox(u16 *b, int x1, int y1, int x2, int y2)
{
	ihline(b, x1, x2, y1);
	ihline(b, x1, x2, y2);
	ivline(b, x1, y1, y2);
	ivline(b, x2, y1, y2);
}

static void ifill(u16 *b, int x1, int y1, int x2, int y2)
{
	for (; y1 <= y2; y1++)
		ihline(b, x1, x2, y1);
}

static void page(Icon *ic)
{
	int i;

	ibox(ic->bits, 6, 1, 25, 30);
	for (i = 0; i < 6; i++) {
		ic->bits[(1 + i) * 2 + 1] &= ~(0xffff >> (4 + i));
		ipx(ic->bits, 20 + i, 1 + i);
	}
	ivline(ic->bits, 19, 1, 7);
	ihline(ic->bits, 19, 25, 7);
	ivline(ic->bits, 25, 7, 30);
	ifill(ic->mask, 6, 1, 25, 30);
	for (i = 0; i < 6; i++)
		ic->mask[(1 + i) * 2 + 1] &= ~(0xffff >> (5 + i));
}

static void make_icons(void)
{
	Icon *ic;
	int i, x, y;

	ic = &icons[I_FOLDER];
	ibox(ic->bits, 0, 9, 31, 27);
	ihline(ic->bits, 4, 11, 6);
	ihline(ic->bits, 2, 3, 7);
	ihline(ic->bits, 12, 13, 7);
	ihline(ic->bits, 1, 2, 8);
	ihline(ic->bits, 13, 14, 8);
	ifill(ic->mask, 0, 9, 31, 27);
	ifill(ic->mask, 4, 6, 11, 6);
	ifill(ic->mask, 2, 7, 13, 7);
	ifill(ic->mask, 1, 8, 14, 8);

	page(&icons[I_DOC]);
	page(&icons[I_TEXT]);
	for (i = 11; i <= 26; i += 3)
		ihline(icons[I_TEXT].bits, 9, i == 26 ? 16 : 22, i);

	ic = &icons[I_APP];
	ibox(ic->bits, 2, 4, 29, 27);
	ifill(ic->bits, 2, 4, 29, 9);
	ihline(ic->bits, 6, 18, 14);
	ihline(ic->bits, 6, 24, 17);
	ihline(ic->bits, 6, 14, 20);
	ifill(ic->bits, 6, 23, 8, 24);
	ifill(ic->mask, 2, 4, 29, 27);

	ic = &icons[I_FLOPPY];
	ibox(ic->bits, 2, 2, 29, 29);
	ibox(ic->bits, 9, 2, 23, 12);
	ifill(ic->bits, 18, 4, 20, 10);
	ibox(ic->bits, 6, 16, 25, 29);
	ihline(ic->bits, 9, 22, 20);
	ihline(ic->bits, 9, 19, 23);
	ifill(ic->mask, 2, 2, 29, 29);

	icons[I_BADDISK] = icons[I_FLOPPY];
	ic = &icons[I_BADDISK];
	for (y = 17; y <= 28; y++)
		for (x = 7; x <= 24; x++)
			ic->bits[y * 2 + (x >> 4)] &= ~(0x8000 >> (x & 15));
	ihline(ic->bits, 14, 17, 18);
	ipx(ic->bits, 13, 19); ipx(ic->bits, 18, 19);
	ipx(ic->bits, 18, 20); ipx(ic->bits, 17, 21);
	ipx(ic->bits, 16, 22); ivline(ic->bits, 15, 23, 24);
	ipx(ic->bits, 15, 27);

	ic = &icons[I_HD];
	ibox(ic->bits, 1, 10, 30, 23);
	ihline(ic->bits, 4, 20, 14);
	ifill(ic->bits, 24, 18, 26, 19);
	ihline(ic->bits, 2, 29, 24);
	ifill(ic->mask, 1, 10, 30, 24);

	ic = &icons[I_RAM];
	ifill(ic->bits, 7, 7, 24, 24);
	for (i = 9; i <= 23; i += 3) {
		ihline(ic->bits, 2, 6, i);
		ihline(ic->bits, 25, 29, i);
	}
	ifill(ic->mask, 7, 7, 24, 24);
	for (i = 9; i <= 23; i += 3) {
		ihline(ic->mask, 2, 6, i);
		ihline(ic->mask, 25, 29, i);
	}
	for (y = 10; y <= 21; y++)		/* its label: white, a square */
		for (x = 10; x <= 21; x++)
			ic->bits[y * 2 + (x >> 4)] &= ~(0x8000 >> (x & 15));
	ibox(ic->bits, 12, 12, 19, 19);

	ic = &icons[I_TRASH];
	ibox(ic->bits, 13, 2, 18, 5);
	ibox(ic->bits, 6, 5, 25, 8);
	ibox(ic->bits, 8, 8, 23, 30);
	for (i = 12; i <= 20; i += 4)
		ivline(ic->bits, i, 11, 27);
	ifill(ic->mask, 13, 2, 18, 5);
	ifill(ic->mask, 6, 5, 25, 8);
	ifill(ic->mask, 8, 8, 23, 30);
}

/* an icon (from I_COUNT on, an app's own: wm_icons[icon - I_COUNT]): on
 * white, its mask needn't be drawn unless it's selected */
static void draw_icon(int x, int y, int icon, int sel, int on_white)
{
	const u16 *bits = icon < I_COUNT ? icons[icon].bits : wm_icons[icon - I_COUNT];
	const u16 *mask = icon < I_COUNT ? icons[icon].mask : wm_masks[icon - I_COUNT];

	if (sel || !on_white)
		blit(x, y, 32, 32, mask, sel ? P_SET : P_CLR);
	blit(x, y, 32, 32, bits, sel ? P_CLR : P_SET);
}

/* a label centred at cx, its top at y: a white box (black, selected) */
static void draw_label(int cx, int y, const char *s, int sel)
{
	int w = str_w(s);

	fill(cx - w / 2 - 2, y, cx - w / 2 + w + 2, y + font_h + 1, sel ? BLACK : WHITE);
	text(cx - w / 2, y, s, sel ? WHITE : BLACK);
}

/* the app's icon for a name ("Terminal", "nugmon"), or -1 */
static int app_icon(const char *name)
{
	unsigned i;

	for (i = 0; i < sizeof(wm_icon_names) / sizeof(wm_icon_names[0]); i++)
		if (!strcasecmp(name, wm_icon_names[i].name))
			return I_COUNT + wm_icon_names[i].icon;
	return -1;
}

/* ---- windows ---- */

#define MBH		20	/* the menu bar */
#define CYCAPTION	19
#define CYTEXTBASE	13
#define TOP		(1 + CYCAPTION + 1)	/* the frame above the content */
#define CYGROW		11	/* the grow strip */
#define CXGROW		16
#define MAXWIN		10

enum { WF_GROW = 1, WF_NOMOVE = 2, WF_MODAL = 4, WF_LIVE = 8, WF_PLAIN = 16 };

struct win;
struct win_ops {
	void (*draw)(struct win *w, struct rect r);	/* content, within r */
	void (*key)(struct win *w, const char *s, int n);
	void (*close)(struct win *w);
	void (*click)(struct win *w, int x, int y, int dbl);	/* in the content */
	void (*tick)(struct win *w);		/* now and then (timers, the pointer) */
	void (*resized)(struct win *w);
	void (*up)(struct win *w, int x, int y);	/* the button let go */
	void (*tile)(struct win *w, int x, int y);	/* a live tile's inside */
};

struct win {
	int x, y, w, h;			/* the content */
	int minw, minh;
	char title[32];
	const struct win_ops *ops;
	void *data;
	int flags;
	int icon;			/* its tile's (I_ or an app's) */
	int tile;			/* minimized: its place + 1, else 0 */
};

static struct win *wins[MAXWIN];	/* from the back; the last is in front */
static int nwins;

static struct rect w_content(struct win *w) { return R(w->x, w->y, w->x + w->w, w->y + w->h); }

static int grow_h(struct win *w) { return (w->flags & WF_GROW) ? CYGROW + 1 : 0; }

/* all of it: the border, the caption, the grow strip */
static struct rect w_outer(struct win *w)
{
	if (w->flags & WF_PLAIN)		/* (no frame: the Wait box) */
		return R(w->x, w->y, w->x + w->w, w->y + w->h);
	return R(w->x - 1, w->y - TOP, w->x + w->w + 1, w->y + w->h + grow_h(w) + 1);
}

static struct win *front(void)
{
	int i;

	for (i = nwins - 1; i >= 0; i--)
		if (!wins[i]->tile)
			return wins[i];
	return NULL;
}

static struct win *modal(void)
{
	struct win *f = front();

	return f && (f->flags & WF_MODAL) ? f : NULL;
}

/* the bars beside a front window's title, as on the Lisa */
#define LISA_BARS_W	24

static void lisa_bars(int edge, int dir, int y)
{
	static const u8 width[] = { 4, 3, 2, 1, 1, 1 };
	int i, d = 1;

	for (i = 0; i < (int)sizeof(width); i++) {
		int x = dir > 0 ? edge + d : edge - d - width[i] + 1;

		fill(x, y, x + width[i], y + CYCAPTION, BLACK);
		d += width[i] + 1;
	}
}

/* the frame: as nanowm's (nxpaintnc.c, SCHEME_MAC) */
static void draw_frame(struct win *w)
{
	struct rect o = w_outer(w);
	int x = w->x, y = o.y0 + 1, cw = w->w, active = w == front();
	int left = x + 13 + 8, right = x + cw - 4;
	int tw = 0, tx = 0, box = 0, bars = 0, solid = 0, has = w->title[0] != 0;
	int n = 11, bx = o.x0 + 8, by = y + (CYCAPTION - n) / 2;

	rect(o.x0, o.y0, o.x1 - o.x0, o.y1 - o.y0, BLACK);
	if (has) {
		tw = str_w(w->title);
		box = tw + 12;
		bars = LISA_BARS_W;
		if (right - left < box + 2 * bars)
			bars = 0, solid = active;
		tx = x + (cw - box) / 2;
		if (tx - bars < left)
			tx = left + bars;
		if (tx + box + bars > right)
			tx = max(left + bars, right - bars - box);
	}
	if (active && has && !solid) {
		fill(x, y, x + cw, y + CYCAPTION, WHITE);
		fill(tx, y, tx + box, y + CYCAPTION, BLACK);
		if (bars) {
			lisa_bars(tx - 1, -1, y);
			lisa_bars(tx + box, 1, y);
		}
	} else
		fill(x, y, x + cw, y + CYCAPTION, solid ? BLACK : WHITE);
	/* the close box: a plain square; on black, an opening */
	if (solid)
		fill(bx + 1, by + 1, bx + n - 1, by + n - 1, WHITE);
	else
		rect(bx, by, n, n, BLACK);
	if (has)
		text(tx + 6, y + CYTEXTBASE - font_asc, w->title, active ? WHITE : BLACK);
	fill(x, y + CYCAPTION, x + cw, y + CYCAPTION + 1, BLACK);
	if (w->flags & WF_GROW) {
		/* the grow strip: a line, white, the grow box at the right */
		int sy = w->y + w->h + 1, gx = x + cw - CXGROW;

		fill(x, sy - 1, x + cw, sy, BLACK);
		fill(x, sy, x + cw, sy + CYGROW, WHITE);
		fill(gx, sy, gx + 1, sy + CYGROW, BLACK);
		rect(gx + 6, sy + 3, 7, 6, BLACK);
		rect(gx + 4, sy + 1, 5, 5, BLACK);
	}
}

/* ---- tiles: minimized windows, at the bottom left ---- */

#define TILE		52
#define TILE_GAP	4
#define NSLOTS		18

static int tile_held;			/* the tile held down: its place + 1 */

static struct rect tile_rect(int slot)
{
	int x = TILE_GAP + (slot % 9) * (TILE + TILE_GAP), y = SH - (TILE + TILE_GAP) * (1 + slot / 9);

	return R(x, y, x + TILE, y + TILE);
}

static void draw_tile(struct win *w)
{
	struct rect t = tile_rect(w->tile - 1);
	int n = strlen(w->title), lw;
	char lab[12];

	fill(t.x0, t.y0, t.x1, t.y1, WHITE);
	rect(t.x0, t.y0, TILE, TILE, BLACK);
	fill(t.x0 + TILE - 2, t.y0 + 1, t.x0 + TILE - 1, t.y0 + TILE - 1, BLACK);
	fill(t.x0 + 1, t.y0 + TILE - 2, t.x0 + TILE - 1, t.y0 + TILE - 1, BLACK);
	draw_icon(t.x0 + (TILE - 32) / 2, t.y0 + 3, w->icon, 0, 1);
	if (n > (TILE - 6) / FW)
		n = (TILE - 6) / FW;
	memcpy(lab, w->title, n);
	lw = n * FW;
	ftext(t.x0 + (TILE - 1 - lw) / 2, t.y0 + 36, lab, n);
	if ((w->flags & WF_LIVE) && w->ops->tile)
		w->ops->tile(w, t.x0, t.y0);
	if (tile_held == w->tile)
		fill(t.x0 + 1, t.y0 + 1, t.x0 + TILE - 2, t.y0 + TILE - 2, INVERT);
}

/* ---- the desktop's icons: the volumes, the Trash ---- */

#define DIW	72
#define DIH	50
#define DIX	(SW - DIW - 2)
#define NDICONS	5
#define TRASH	4

/* the volumes (a floppy in each drive: 2 internal, 3 external), the Trash */
enum { VS_EMPTY, VS_LOOK, VS_UNIX, VS_HFS, VS_NUGGET, VS_OTHER };

static struct dicon {
	char name[32];
	const char *path;		/* a Unix volume's folder */
	int icon, state, locked;
} dicons[NDICONS] = {
	{ "Nugget", "/", I_HD, VS_UNIX },
	{ "RAM Disk", "/tmp", I_RAM, VS_UNIX },
	{ "", NULL, I_FLOPPY, VS_EMPTY },
	{ "", NULL, I_FLOPPY, VS_EMPTY },
	{ "Trash", NULL, I_TRASH, VS_UNIX },
};
static int dsel = -1;

static int shown(int i) { return dicons[i].state != VS_EMPTY && dicons[i].state != VS_LOOK; }

static int desk_y(int i) { return i == TRASH ? SH - DIH - 4 : 26 + i * 58; }

/* a name cut to fit w (into out, 16 long) */
static void fit(char *out, const char *name, int w)
{
	int n = strlen(name);

	if (n > 15)
		n = 15;
	while (n > 1 && text_w(name, n) > w)
		n--;
	memcpy(out, name, n);
	out[n] = 0;
}

static int mac_ready(void);
static int drag_hl(void);

/* ---- the menu bar ---- */

#define MITEM_H		16
#define NMENUS		4
enum { A_NONE, A_ABOUT, A_SETTINGS, A_RESTART, A_SHUTDOWN, A_QUIT, A_APP, A_EJECT, A_INIT,
       A_COPY, A_PASTE };

struct mitem {
	char label[32];
	u8 action, arg, enabled;
};

static const char *const mtitles[NMENUS] = { NULL, "Apps", "Disk", "Edit" };	/* 0: the triangle */
static int mtitle_x[NMENUS], mtitle_w[NMENUS];
static struct mitem mitems[12];
static int menu_n, menu_x, menu_w, menu_h;
static int open_menu = -1, menu_hot = -1, menu_tracking, menu_sticky;
static u8 *menu_under;		/* what's under the open menu */
static int under_bx, under_bw;	/* its bytes: from, how many */

/* the apps (built in), as the Apps menu lists them, in order */
static void new_terminal(void);
static void nugmon(void);
static void eyes(void);
static void about(void);
#ifdef MACPLUS
static void nuginstall(void);
static void floppysaver(void);
#endif

static const struct app {
	const char *name;
	void (*run)(void);
} apps[] = {
	{ "Eyes", eyes },
#ifdef MACDISK
	{ "FloppySaver", floppysaver },
#endif
#ifdef MACPLUS
	{ "NuggetInstall", nuginstall },
#endif
	{ "NugMon", nugmon },
	{ "Terminal", new_terminal },
};
#define NAPPS	(int)(sizeof(apps) / sizeof(apps[0]))

static int mitem_h(const struct mitem *m)
{
	return m->label[0] ? MITEM_H : 8;	/* "" is a separator */
}

static void add_mitem(const char *label, int action, int arg, int enabled)
{
	struct mitem *m;

	if (menu_n >= (int)(sizeof(mitems) / sizeof(mitems[0])))
		return;
	m = &mitems[menu_n++];
	strncpy(m->label, label, sizeof(m->label) - 1);
	m->label[sizeof(m->label) - 1] = 0;
	m->action = action;
	m->arg = arg;
	m->enabled = enabled;
}

static void build_menu(int which)
{
	int i;

	menu_n = 0;
	if (which == 0) {
		add_mitem("About Nugget Linux...", A_ABOUT, 0, 1);
		add_mitem("Settings...", A_SETTINGS, 0, 0);
		add_mitem("", A_NONE, 0, 0);
		add_mitem("Restart", A_RESTART, 0, 1);
		add_mitem("Shut Down", A_SHUTDOWN, 0, 1);
		add_mitem("", A_NONE, 0, 0);
		add_mitem("Quit Desktop", A_QUIT, 0, 1);
	} else if (which == 1) {
		for (i = 0; i < NAPPS; i++)
			if (strcmp(apps[i].name, "FloppySaver") || !access("/bin/floppysaver", X_OK))
				add_mitem(apps[i].name, A_APP, i, 1);
	} else if (which == 2) {
		static const char *const dev[2] = { "/dev/fd0", "/dev/fd1" };
		static const char *const where[2] = { "Internal", "External" };
		char l[48];
		int d, sep = 0;

		/* a drive's items together, a separator between the drives */
		for (d = 0; d < 2; d++) {
			struct dicon *v = &dicons[2 + d];
			int in = shown(2 + d), mac = 0;

			mac = mac_ready();
			if (access(dev[d], F_OK))
				continue;
			if (sep++)
				add_mitem("", A_NONE, 0, 0);
			l[0] = 0;
			if (v->state == VS_HFS)
				cat(l, sizeof(l), "Eject \"", v->name, "\"", (char *)0);
			else
				cat(l, sizeof(l), "Eject ", where[d], " Disk", (char *)0);
			add_mitem(l, A_EJECT, 2 + d, mac && in);
			l[0] = 0;
			if (v->state == VS_HFS)
				cat(l, sizeof(l), "Erase \"", v->name, "\"...", (char *)0);
			else
				cat(l, sizeof(l), "Initialize ", where[d], " Disk...", (char *)0);
			add_mitem(l, A_INIT, 2 + d, mac && in);
		}
		if (!menu_n)
			add_mitem("No Disk Drives", A_NONE, 0, 0);
	} else {
		add_mitem("Copy", A_COPY, 0, 0);
		add_mitem("Paste", A_PASTE, 0, 0);
	}
}

static void layout_bar(void)
{
	int i, x = 8;

	for (i = 0; i < NMENUS; i++) {
		mtitle_x[i] = x;
		mtitle_w[i] = i ? str_w(mtitles[i]) + 16 : 28;
		x += mtitle_w[i];
	}
}

/* where the Mac has its apple: a triangle, point down */
static const u16 tri_bits[12] = {
	0xFFF8, 0x7FF0, 0x7FF0, 0x3FE0, 0x3FE0, 0x1FC0,
	0x1FC0, 0x0F80, 0x0F80, 0x0700, 0x0700, 0x0200
};

static void draw_title(int i, int inv)
{
	int x = mtitle_x[i], w = mtitle_w[i];

	fill(x, 1, x + w, MBH - 1, inv ? BLACK : WHITE);
	if (i == 0)
		blit(x + (w - 13) / 2, (MBH - 12) / 2, 13, 12, tri_bits, inv ? P_CLR : P_SET);
	else
		text(x + 8, (MBH - font_h) / 2, mtitles[i], inv ? WHITE : BLACK);
}

static char clock_text[12];

static void draw_menubar(void)
{
	int i;

	fill(0, 0, SW, MBH - 1, WHITE);
	fill(0, MBH - 1, SW, MBH, BLACK);
	for (i = 0; i < NMENUS; i++)
		draw_title(i, i == open_menu);
	text(SW - 14 - str_w(clock_text), (MBH - font_h) / 2, clock_text, BLACK);
}

/* ---- the desktop: its grey, its icons, the tiles ---- */

static struct rect dicon_rect(int i) { return R(DIX, desk_y(i), DIX + DIW, desk_y(i) + DIH); }

static void draw_desk_icon(int i)
{
	char l[16];

	fit(l, dicons[i].name, DIW - 6);
	int sel = i == dsel || i == drag_hl();

	draw_icon(DIX + (DIW - 32) / 2, desk_y(i), dicons[i].icon, sel, 0);
	draw_label(DIX + DIW / 2, desk_y(i) + 34, l, sel);
}

static void draw_desktop(void)
{
	int i;

	fill(0, MBH, SW, SH, GRAY);
	for (i = 0; i < NDICONS; i++)
		if (shown(i) && !r_empty(r_and(clip, dicon_rect(i))))
			draw_desk_icon(i);
	for (i = 0; i < nwins; i++)
		if (wins[i]->tile && !r_empty(r_and(clip, tile_rect(wins[i]->tile - 1))))
			draw_tile(wins[i]);
}

/* a window's part in r: its frame, and its content */
static void draw_win_part(struct win *w, struct rect r)
{
	struct rect c = r_and(r, w_content(w));

	clip = r;
	if (!(w->flags & WF_PLAIN))
		draw_frame(w);
	if (!r_empty(c)) {
		clip = c;
		w->ops->draw(w, c);
	}
}

/*
 * Everything in r drawn again, each pixel once: from the front window
 * back, each into what's left of r that the ones in front don't cover,
 * then the desktop and the menu bar into the rest.
 */
#define MAXR	64

static void repaint(struct rect r)
{
	struct rect left[MAXR], next[MAXR], old = clip;
	int n = 1, m, i, j;

	r = r_and(r, R(0, 0, SW, SH));
	if (r_empty(r))
		return;
	ptr_hide_r(r);
	left[0] = r;
	for (i = nwins - 1; i >= 0 && n; i--) {
		struct win *w = wins[i];
		struct rect o = w_outer(w);

		if (w->tile)
			continue;
		for (j = m = 0; j < n; j++) {
			struct rect L = left[j], a = r_and(L, o);
			int y0, y1;

			if (r_empty(a)) {
				next[m++] = L;
				continue;
			}
			if (m + 4 > MAXR)
				break;
			draw_win_part(w, a);
			y0 = max(L.y0, o.y0);
			y1 = min(L.y1, o.y1);
			if (L.y0 < o.y0)
				next[m++] = R(L.x0, L.y0, L.x1, o.y0);
			if (L.y1 > o.y1)
				next[m++] = R(L.x0, o.y1, L.x1, L.y1);
			if (L.x0 < o.x0)
				next[m++] = R(L.x0, y0, o.x0, y1);
			if (L.x1 > o.x1)
				next[m++] = R(o.x1, y0, L.x1, y1);
		}
		memcpy(left, next, m * sizeof(left[0]));
		n = m;
	}
	for (j = 0; j < n; j++) {
		clip = left[j];
		if (clip.y1 > MBH)
			draw_desktop();
		if (clip.y0 < MBH)
			draw_menubar();
	}
	clip = old;
}

/* the title bar (an activation changes it) */
static struct rect w_title(struct win *w)
{
	if (w->flags & WF_PLAIN)
		return R(0, 0, 0, 0);
	return R(w->x - 1, w->y - TOP, w->x + w->w + 1, w->y);
}

/* where a new window goes: as nanowm's, a step down and right from the
 * last, its content's left on a byte (copies and text are whole bytes) */
static void place(struct win *w)
{
	static int lastx, lasty;
	int width = w->w + 2, height = w->h + TOP + grow_h(w) + 1, x, y;

	x = lastx + 20;
	if (x + width > SW)
		x = 0;
	lastx = x;
	y = lasty + 20;
	if (y + height > SH)
		y = 0;
	if (y < MBH)
		y = MBH;
	lasty = y;
	w->x = ((x + 1 + 4) & ~7);
	w->y = y + TOP;
}

/* centred, as the desktop's dialogs */
static void centre(struct win *w)
{
	w->x = ((SW - w->w - 2) / 2 + 1 + 4) & ~7;
	w->y = (SH - w->h - 22) / 2 + TOP;
}

static void win_add(struct win *w)
{
	struct win *was = front();

	if (nwins == MAXWIN) {
		if (w->ops->close)
			w->ops->close(w);
		free(w);
		return;
	}
	if (!w->minw)
		w->minw = 80, w->minh = 40;
	wins[nwins++] = w;
	if (was)
		repaint(w_title(was));
	repaint(w_outer(w));
}

static int win_index(struct win *w)
{
	int i;

	for (i = 0; i < nwins && wins[i] != w; i++)
		;
	return i;
}

static void win_raise(struct win *w)
{
	struct win *was = front();
	int i = win_index(w);

	if (w == was || i == nwins)
		return;
	memmove(wins + i, wins + i + 1, (nwins - i - 1) * sizeof(wins[0]));
	wins[nwins - 1] = w;
	repaint(w_outer(w));
	if (was)
		repaint(w_title(was));
}

static void close_gaps(void);

static void win_close(struct win *w)
{
	struct rect r = w->tile ? tile_rect(w->tile - 1) : w_outer(w);
	int i = win_index(w);

	if (i == nwins)
		return;
	memmove(wins + i, wins + i + 1, (nwins - i - 1) * sizeof(wins[0]));
	nwins--;
	if (w->ops->close)
		w->ops->close(w);
	if (w->tile)
		close_gaps();
	repaint(r);
	if (front())
		repaint(w_title(front()));
	free(w);
}

/* minimized: a tile in the first free place */
static void minimize(struct win *w)
{
	int used[NSLOTS], i;
	struct rect r = w_outer(w);

	if (w->flags & (WF_NOMOVE | WF_MODAL))
		return;
	memset(used, 0, sizeof(used));
	for (i = 0; i < nwins; i++)
		if (wins[i]->tile)
			used[wins[i]->tile - 1] = 1;
	for (i = 0; i < NSLOTS && used[i]; i++)
		;
	if (i == NSLOTS)
		return;
	w->tile = i + 1;
	/* (behind the others: the desktop's) */
	repaint(r);
	repaint(tile_rect(i));
	if (front())
		repaint(w_title(front()));
}

/* the tiles after a gap move up into it */
static void close_gaps(void)
{
	int i, k, slot = 0;

	for (k = 0; k < NSLOTS; k++)
		for (i = 0; i < nwins; i++)
			if (wins[i]->tile == k + 1) {
				if (k != slot) {
					struct rect was = tile_rect(k);

					wins[i]->tile = slot + 1;
					repaint(was);
					repaint(tile_rect(slot));
				}
				slot++;
			}
}

static void restore_tile(struct win *w)
{
	struct rect t = tile_rect(w->tile - 1);
	int i = win_index(w);

	w->tile = 0;
	memmove(wins + i, wins + i + 1, (nwins - i - 1) * sizeof(wins[0]));
	wins[nwins - 1] = w;
	repaint(t);
	close_gaps();
	repaint(w_outer(w));
	for (i = 0; i < nwins - 1; i++)
		if (!wins[i]->tile)
			repaint(w_title(wins[i]));
}

/* a menu open, or an outline up: drawing waits */
static struct win *dragging, *sizing;

static int quiet(void)
{
	return open_menu >= 0 || dragging || sizing;
}

/* a window's content again (an app's, as it changes) */
static void win_redraw(struct win *w)
{
	if (quiet())
		return;
	if (w->tile) {
		if (w->flags & WF_LIVE)
			repaint(tile_rect(w->tile - 1));
		return;
	}
	repaint(w_content(w));
}

static struct win *new_win(int w, int h, const char *title, const struct win_ops *ops)
{
	struct win *n = calloc(1, sizeof(*n));

	if (!n)
		return NULL;
	n->w = w;
	n->h = h;
	strncpy(n->title, title, sizeof(n->title) - 1);
	n->ops = ops;
	n->icon = app_icon(title);
	if (n->icon < 0)
		n->icon = I_COUNT + WMI_GENERIC;
	return n;
}

static void plain_close(struct win *w)
{
	free(w->data);
}

/* ---- the outline: dragging and sizing, as the Mac's ---- */

/*
 * A 1-pixel rectangle inverted through the desktop's grey: solid over the
 * desktop, dotted over a window. Drawn twice, it's gone.
 */
static void outline(int x, int y, int w, int h)
{
	int x2 = x + w - 1, y2 = y + h - 1, yy;
	struct rect old = clip;

	if (w <= 0 || h <= 0)
		return;
	ptr_hide_r(R(x, y, x + w, y + h));
	clip = R(0, 0, SW, SH);
	for (yy = max(y, 0); yy <= y2 && yy < SH; yy++) {
		u8 pat = (yy & 1) ? 0x55 : 0xAA;

		if (yy == y || yy == y2) {
			int xx;

			for (xx = max(x, 0); xx <= x2 && xx < SW; xx++)
				if (pat & (0x80 >> (xx & 7)))
					fb[yy * STRIDE + (xx >> 3)] ^= 0x80 >> (xx & 7);
		} else {
			if (x >= 0 && x < SW)
				fb[yy * STRIDE + (x >> 3)] ^= pat & (0x80 >> (x & 7));
			if (x2 != x && x2 >= 0 && x2 < SW)
				fb[yy * STRIDE + (x2 >> 3)] ^= pat & (0x80 >> (x2 & 7));
		}
	}
	clip = old;
}

/* ---- the Wait box (the Lisa's): a black triangle, point down ---- */

#define WAIT_W	300
#define WAIT_H	72

static void wait_box(const char *msg)
{
	int bx = (SW - WAIT_W) / 2, by = (SH - WAIT_H) / 2, y, tw = 60, th = 50;
	int tx = bx + 16, ty = by + (WAIT_H - th) / 2;
	struct rect old = clip;

	ptr_hide();
	clip = R(0, 0, SW, SH);
	fill(bx, by, bx + WAIT_W, by + WAIT_H, WHITE);
	rect(bx, by, WAIT_W, WAIT_H, BLACK);
	rect(bx + 3, by + 3, WAIT_W - 6, WAIT_H - 6, BLACK);
	rect(bx + 4, by + 4, WAIT_W - 8, WAIT_H - 8, BLACK);
	for (y = 0; y < th; y++) {
		int half = (tw / 2) * (th - 1 - y) / (th - 1);

		fill(tx + tw / 2 - half, ty + y, min(tx + tw / 2 + half + 1, tx + tw), ty + y + 1, BLACK);
	}
	text(tx + (tw - str_w("Wait")) / 2, ty + 3, "Wait", WHITE);
	text(tx + tw + 20, by + (WAIT_H - font_h) / 2, msg, BLACK);
	clip = old;
}

/* ---- alerts: a message, and a button or two ---- */

#define BW	76
#define BH	20
#define ALERT_LINES	4

struct alert {
	char msg[ALERT_LINES][48];
	int lines;
	const char *b0, *b1;	/* b1: the action (the default), b0 Cancel */
	int held;		/* the button held down + 1 */
	void (*done)(int yes);
};

static int alert_bx(struct win *w, int i)
{
	return w->x + (i == 0 ? w->w - 16 - BW : w->w - 16 - 2 * BW - 12);
}

static void alert_draw(struct win *w, struct rect r)
{
	struct alert *a = w->data;
	int i, nb = a->b1 ? 2 : 1, by = w->y + w->h - 30;

	fill(r.x0, r.y0, r.x1, r.y1, WHITE);
	for (i = 0; i < a->lines; i++)
		text(w->x + 16, w->y + 14 + i * (font_h + 2), a->msg[i], BLACK);
	for (i = 0; i < nb; i++) {
		const char *t = i ? a->b0 : (a->b1 ? a->b1 : a->b0);
		int bx = alert_bx(w, i);

		rect(bx, by, BW, BH, BLACK);
		if (i == 0)
			rect(bx - 2, by - 2, BW + 4, BH + 4, BLACK);
		text(bx + (BW - str_w(t)) / 2, by + (BH - font_h) / 2, t, BLACK);
		if (a->held == i + 1)
			fill(bx, by, bx + BW, by + BH, INVERT);
	}
}

static int alert_hit(struct win *w, int x, int y)
{
	struct alert *a = w->data;
	int i, nb = a->b1 ? 2 : 1, by = w->h - 30;

	for (i = 0; i < nb; i++) {
		int bx = alert_bx(w, i) - w->x;

		if (x >= bx && x < bx + BW && y >= by && y < by + BH)
			return i + 1;
	}
	return 0;
}

static void alert_finish(struct win *w, int chosen)
{
	struct alert *a = w->data;
	void (*done)(int) = a->done;
	int yes = a->b1 && chosen == 0;

	win_close(w);
	if (done)
		done(yes);
}

static void alert_click(struct win *w, int x, int y, int dbl)
{
	struct alert *a = w->data;

	a->held = alert_hit(w, x, y);
	if (a->held)
		win_redraw(w);
}

static void alert_up(struct win *w, int x, int y)
{
	struct alert *a = w->data;
	int h = a->held;

	if (!h)
		return;
	a->held = 0;
	if (alert_hit(w, x - w->x, y - w->y) == h)
		alert_finish(w, h - 1);
	else
		win_redraw(w);
}

static void alert_key(struct win *w, const char *s, int n)
{
	struct alert *a = w->data;

	if (n == 1 && (s[0] == '\r' || s[0] == '\n'))
		alert_finish(w, 0);
	else if (n == 1 && s[0] == 033)
		alert_finish(w, a->b1 ? 1 : 0);
}

static void alert_close(struct win *w)
{
	free(w->data);
}

static const struct win_ops alert_ops = { alert_draw, alert_key, alert_close, alert_click,
					  NULL, NULL, alert_up };

/* msg: lines at '\n'; b1 NULL: only b0 (OK) */
static void alert(const char *msg, const char *b0, const char *b1, void (*done)(int yes))
{
	struct alert *a = calloc(1, sizeof(*a));
	struct win *w;
	int W = 360, H = 110, i;

	if (!a)
		return;
	while (*msg && a->lines < ALERT_LINES) {
		int n = strcspn(msg, "\n");

		if (n > 47)
			n = 47;
		memcpy(a->msg[a->lines], msg, n);
		if (str_w(a->msg[a->lines]) + 32 > W)
			W = str_w(a->msg[a->lines]) + 32;
		a->lines++;
		msg += n;
		if (*msg == '\n')
			msg++;
	}
	if (W > SW - 12)
		W = SW - 12;
	i = 14 + a->lines * (font_h + 2) + 46;
	if (i > H)
		H = i;
	a->b0 = b0;
	a->b1 = b1;
	a->done = done;
	w = new_win(W, H, "", &alert_ops);
	if (!w) {
		free(a);
		return;
	}
	w->data = a;
	w->flags = WF_NOMOVE | WF_MODAL;
	centre(w);
	win_add(w);
}

/* ---- terminals: the shell on a pty, a few VT100 codes ---- */

#define TCOLS	110
#define TROWS	28

struct term {
	int fd;				/* the pty's master */
	pid_t pid;
	int cols, rows;
	int cx, cy;			/* the cursor */
	int esc, par[4], npar;		/* in an escape sequence */
	int dirty0, dirty1;		/* rows to draw again */
	char cell[TROWS][TCOLS];
};

static void term_draw(struct win *w, struct rect r)
{
	struct term *t = w->data;
	int row0 = max(0, (r.y0 - w->y) / FH), row1 = min(t->rows, (r.y1 - w->y + FH - 1) / FH);
	int col0 = max(0, (r.x0 - w->x) / FW), col1 = min(t->cols, (r.x1 - w->x + FW - 1) / FW);
	int row, col;

	for (row = row0; row < row1; row++) {
		int y = w->y + row * FH;

		for (col = col0; col < col1; ) {
			int cur = row == t->cy && col == t->cx, end;

			if (t->cell[row][col] != ' ' || cur) {
				glyph(w->x + col * FW, y, t->cell[row][col], cur);
				col++;
				continue;
			}
			for (end = col; end < col1 && t->cell[row][end] == ' ' &&
			     !(row == t->cy && end == t->cx); end++)
				;
			fill(w->x + col * FW, y, w->x + end * FW, y + FH, WHITE);
			col = end;
		}
	}
	/* what's past the cells */
	fill(w->x + t->cols * FW, r.y0, r.x1, r.y1, WHITE);
	fill(r.x0, w->y + t->rows * FH, r.x1, r.y1, WHITE);
}

static void term_dirty(struct term *t, int row)
{
	if (row < t->dirty0)
		t->dirty0 = row;
	if (row + 1 > t->dirty1)
		t->dirty1 = row + 1;
}

/* is all of the window's content showing (none in front of it)? */
static int w_clear(struct win *w)
{
	struct rect c = w_content(w);
	int i;

	if (w->tile || c.x0 < 0 || c.y0 < MBH || c.x1 > SW || c.y1 > SH)
		return 0;
	for (i = win_index(w) + 1; i < nwins; i++)
		if (!wins[i]->tile && !r_empty(r_and(c, w_outer(wins[i]))))
			return 0;
	return 1;
}

/* the rows that changed, drawn: straight onto the screen if nothing's in
 * front of the window, else through repaint */
static void term_flush(struct win *w)
{
	struct term *t = w->data;
	struct rect r;

	if (t->dirty0 >= t->dirty1 || quiet() || w->tile)
		return;
	r = R(w->x, w->y + t->dirty0 * FH, w->x + w->w, w->y + min(t->dirty1 * FH, w->h));
	t->dirty0 = TROWS;
	t->dirty1 = 0;
	if (w_clear(w)) {
		struct rect old = clip;

		ptr_hide_r(r);
		clip = r;
		term_draw(w, clip);
		clip = old;
	} else
		repaint(r);
}

static void term_scroll(struct win *w)
{
	struct term *t = w->data;
	int y, r;

	for (r = 0; r < t->rows - 1; r++)
		memcpy(t->cell[r], t->cell[r + 1], TCOLS);
	memset(t->cell[t->rows - 1], ' ', TCOLS);
	/* showing whole: move the pixels up */
	if (!quiet() && w_clear(w) && t->rows * FH <= w->h) {
		int bytes = (t->cols * FW + 7) / 8;

		ptr_hide_r(w_content(w));
		for (y = w->y; y < w->y + (t->rows - 1) * FH; y++)
			memcpy(fb + y * STRIDE + (w->x >> 3), fb + (y + FH) * STRIDE + (w->x >> 3), bytes);
		term_dirty(t, t->rows - 1);
		term_dirty(t, t->rows - 2);	/* (the cursor was there) */
	} else {
		t->dirty0 = 0;
		t->dirty1 = t->rows;
	}
}

static void term_newline(struct win *w)
{
	struct term *t = w->data;

	term_dirty(t, t->cy);
	if (++t->cy == t->rows) {
		t->cy = t->rows - 1;
		term_scroll(w);
	}
	term_dirty(t, t->cy);
}

static void term_csi(struct win *w, char c)
{
	struct term *t = w->data;
	int n = t->npar ? t->par[0] : 0, n1 = n ? n : 1, i;

	term_dirty(t, t->cy);
	switch (c) {
	case 'A': t->cy = max(0, t->cy - n1); break;
	case 'B': t->cy = min(t->rows - 1, t->cy + n1); break;
	case 'C': t->cx = min(t->cols - 1, t->cx + n1); break;
	case 'D': t->cx = max(0, t->cx - n1); break;
	case 'H':
	case 'f':
		t->cy = min(t->rows - 1, max(0, n1 - 1));
		t->cx = min(t->cols - 1, max(0, (t->npar > 1 && t->par[1] ? t->par[1] : 1) - 1));
		break;
	case 'J':
		if (n == 2) {
			memset(t->cell, ' ', sizeof(t->cell));
			t->dirty0 = 0;
			t->dirty1 = t->rows;
		} else {
			memset(&t->cell[t->cy][t->cx], ' ', TCOLS - t->cx);
			for (i = t->cy + 1; i < t->rows; i++)
				memset(t->cell[i], ' ', TCOLS);
			t->dirty1 = t->rows;
		}
		break;
	case 'K':
		if (n == 0)
			memset(&t->cell[t->cy][t->cx], ' ', TCOLS - t->cx);
		else if (n == 1)
			memset(t->cell[t->cy], ' ', t->cx + 1);
		else
			memset(t->cell[t->cy], ' ', TCOLS);
		break;
	case 'n':
		if (n == 6) {
			char buf[16], *p = buf;

			*p++ = 033;
			*p++ = '[';
			p = put_num(p, t->cy + 1, 0);
			*p++ = ';';
			p = put_num(p, t->cx + 1, 0);
			*p++ = 'R';
			write(t->fd, buf, p - buf);
		}
		break;
	}
	term_dirty(t, t->cy);
}

static void term_put(struct win *w, u8 c)
{
	struct term *t = w->data;

	if (t->esc == 1) {
		t->esc = c == '[' ? 2 : 0;
		t->npar = 0;
		t->par[0] = t->par[1] = 0;
		return;
	}
	if (t->esc == 2) {
		if (c >= '0' && c <= '9') {
			if (!t->npar)
				t->npar = 1;
			t->par[t->npar - 1] = t->par[t->npar - 1] * 10 + c - '0';
		} else if (c == ';') {
			if (t->npar < 4)
				t->par[t->npar++] = 0;
			if (t->npar == 1)
				t->par[t->npar++] = 0;
		} else if (c != '?') {
			t->esc = 0;
			term_csi(w, c);
		}
		return;
	}
	switch (c) {
	case 033: t->esc = 1; return;
	case '\r': term_dirty(t, t->cy); t->cx = 0; return;
	case '\n': term_newline(w); return;
	case '\b': if (t->cx) t->cx--; term_dirty(t, t->cy); return;
	case '\t': t->cx = min(t->cols - 1, (t->cx + 8) & ~7); term_dirty(t, t->cy); return;
	case 7: return;
	}
	if (c < ' ')
		return;
	if (t->cx >= t->cols) {
		t->cx = 0;
		term_newline(w);
	}
	t->cell[t->cy][t->cx++] = c;
	term_dirty(t, t->cy);
	if (t->cx == t->cols)
		t->cx = t->cols - 1;
}

static void term_key(struct win *w, const char *s, int n)
{
	struct term *t = w->data;

	write(t->fd, s, n);
}

static void term_close(struct win *w)
{
	struct term *t = w->data;

	close(t->fd);
	if (t->pid > 0)
		kill(t->pid, SIGHUP);
	free(t);
}

/* sized: as many cells as fit, the pty told (and so the shell) */
static void term_resized(struct win *w)
{
	struct term *t = w->data;
	struct winsize ws;

	t->cols = min(TCOLS, w->w / FW);
	t->rows = min(TROWS, w->h / FH);
	if (t->cx >= t->cols)
		t->cx = t->cols - 1;
	if (t->cy >= t->rows)
		t->cy = t->rows - 1;
	ws.ws_row = t->rows;
	ws.ws_col = t->cols;
	ws.ws_xpixel = ws.ws_ypixel = 0;
	ioctl(t->fd, TIOCSWINSZ, &ws);
}

static const struct win_ops term_ops = { term_draw, term_key, term_close, NULL, NULL, term_resized };

#define NPTY	4

/* a terminal: the shell, or (cmd) a command, under title */
static void new_terminal_cmd(const char *cmd, const char *title)
{
	static const char *const pty[NPTY] = { "/dev/ptyp0", "/dev/ptyp1", "/dev/ptyp2", "/dev/ptyp3" };
	static const char *const tty[NPTY] = { "/dev/ttyp0", "/dev/ttyp1", "/dev/ttyp2", "/dev/ttyp3" };
	struct win *w;
	struct term *t;
	int i, fd = -1;

	for (i = 0; i < NPTY && fd < 0; i++)
		fd = open(pty[i], O_RDWR | O_NONBLOCK);
	if (fd < 0) {
		alert("No more terminals can be opened.\nClose one first.", "OK", NULL, NULL);
		return;
	}
	i--;
	/* 64 by 20 to start, as the Plus desktop's */
	w = new_win(64 * FW, 20 * FH, title ? title : "Terminal", &term_ops);
	t = calloc(1, sizeof(*t));
	if (!w || !t) {
		close(fd);
		free(w);
		free(t);
		return;
	}
	w->icon = I_COUNT + WMI_TERMINAL;
	memset(t->cell, ' ', sizeof(t->cell));
	t->fd = fd;
	t->dirty0 = TROWS;
	w->data = t;
	w->flags = WF_GROW;
	w->minw = 20 * FW;
	w->minh = 4 * FH;
	term_resized(w);
	t->pid = vfork();
	if (t->pid == 0) {
		int s;

		setsid();
		s = open(tty[i], O_RDWR);
		if (s >= 0) {
			ioctl(s, TIOCSCTTY, 0);
			dup2(s, 0);
			dup2(s, 1);
			dup2(s, 2);
			if (s > 2)
				close(s);
		}
		if (cmd)
			execl("/bin/sh", "sh", "-c", cmd, (char *)0);
		else
			execl("/bin/sh", "-sh", (char *)0);
		_exit(127);
	}
	place(w);
	win_add(w);
}

static void new_terminal(void)
{
	new_terminal_cmd(NULL, NULL);
}

/* a command run in a terminal, which waits for Return before it closes */
static void run_in_terminal(const char *what, const char *path, const char *title)
{
	char cmd[180];

	strcpy(cmd, what);
	strncat(cmd, path, 100);
	strcat(cmd, "; echo; echo '(press Return)'; read x");
	new_terminal_cmd(cmd, title);
}

/* a /proc file, into a buffer of its own */
static char pbuf[512];

static char *slurp(const char *path)
{
	int fd = open(path, O_RDONLY), n = 0;

	if (fd >= 0) {
		n = read(fd, pbuf, sizeof(pbuf) - 1);
		close(fd);
	}
	pbuf[n > 0 ? n : 0] = 0;
	return pbuf;
}

static unsigned long pnum(char **p)
{
	unsigned long n = 0;

	while (**p == ' ' || **p == '\t')
		(*p)++;
	while (**p >= '0' && **p <= '9')
		n = n * 10 + *(*p)++ - '0';
	return n;
}

#ifdef MACPLUS
static unsigned long hexnum(const char *p)
{
	unsigned long n = 0;

	for (;; p++) {
		int d = *p >= '0' && *p <= '9' ? *p - '0' : *p >= 'a' && *p <= 'f' ? *p - 'a' + 10 : -1;

		if (d < 0)
			return n;
		n = n * 16 + d;
	}
}
#endif

/* "123.45" as hundredths */
static unsigned long hundredths(char **p)
{
	unsigned long n = pnum(p) * 100;

	if (**p == '.') {
		(*p)++;
		if (**p >= '0' && **p <= '9')
			n += (*(*p)++ - '0') * 10;
		if (**p >= '0' && **p <= '9')
			n += *(*p)++ - '0';
	}
	return n;
}

/* ---- About Nugget Linux ---- */

#define ABOUT_LINES	9
#define ABOUT_TX	(16 + 64 + 18)

struct about {
	char lines[ABOUT_LINES][60];
	int held;
};

static void about_draw(struct win *w, struct rect r)
{
	struct about *a = w->data;
	int i, bx = w->x + w->w - 16 - BW, by = w->y + w->h - 30;

	fill(r.x0, r.y0, r.x1, r.y1, WHITE);
	blit(w->x + 16, w->y + 14, 64, 64, about_logo, P_SET);
	for (i = 0; i < ABOUT_LINES; i++)
		text(w->x + ABOUT_TX, w->y + 14 + i * (font_h + 2), a->lines[i], BLACK);
	if (a->held)
		fill(bx, by, bx + BW, by + BH, BLACK);
	else
		rect(bx, by, BW, BH, BLACK);
	rect(bx - 2, by - 2, BW + 4, BH + 4, BLACK);
	text(bx + (BW - str_w("OK")) / 2, by + (BH - font_h) / 2, "OK", a->held ? WHITE : BLACK);
}

static int about_on_ok(struct win *w, int x, int y)
{
	return x >= w->w - 16 - BW && x < w->w - 16 && y >= w->h - 30 && y < w->h - 30 + BH;
}

static void about_click(struct win *w, int x, int y, int dbl)
{
	struct about *a = w->data;

	if (about_on_ok(w, x, y)) {
		a->held = 1;
		win_redraw(w);
	}
}

static void about_up(struct win *w, int x, int y)
{
	struct about *a = w->data;

	if (!a->held)
		return;
	a->held = 0;
	if (about_on_ok(w, x - w->x, y - w->y))
		win_close(w);
	else
		win_redraw(w);
}

static void about_key(struct win *w, const char *s, int n)
{
	/* Return, Esc, Command-W, -Q */
	if (n == 1 && (s[0] == '\r' || s[0] == '\n' || s[0] == 033 || s[0] == 'W' - '@' ||
		       s[0] == 'Q' - '@'))
		win_close(w);
}

static const struct win_ops about_ops = { about_draw, about_key, plain_close, about_click,
					  NULL, NULL, about_up };

static void about(void)
{
	struct about *a = calloc(1, sizeof(*a));
	struct utsname u;
	struct sysinfo si;
	unsigned long total = 0, avail = 0, ram = 0, secs;
	struct win *w;
	char *p, *q;
	int i, W = 360;

	if (!a)
		return;
	p = slurp("/proc/meminfo");
	for (; *p; p++) {
		if (!strncmp(p, "MemTotal:", 9)) {
			p += 9;
			total = pnum(&p);
		} else if (!strncmp(p, "MemAvailable:", 13)) {
			p += 13;
			avail = pnum(&p);
		}
	}
#ifdef MACPLUS
	/* the RAM fitted: the screen is 0x5900 below its top on the Plus */
	p = strstr(slurp("/proc/iomem"), "macplusfb");
	if (p) {
		while (p > pbuf && p[-1] != '\n')
			p--;
		while (*p == ' ')
			p++;
		ram = (hexnum(p) + 0x5900) / 1024;
	}
	strcpy(a->lines[0], "Nugget Linux on the Macintosh Plus");
	strcpy(a->lines[3], "Computer: Macintosh Plus, Motorola 68000 at 7.83 MHz");
	strcpy(a->lines[4], "Screen: 512 x 342, black and white");
#else
	ram = 2048;
	strcpy(a->lines[0], "Nugget Linux on the Apple Lisa");
	strcpy(a->lines[3], "Computer: Apple Lisa 2/10, Motorola 68000 at 5 MHz");
	strcpy(a->lines[4], "Screen: 720 x 364, black and white");
#endif
	strcpy(a->lines[1], "Developed by Sean Malseed (Action Retro)");
	p = put_str(a->lines[5], "Memory: ");
	if (ram >= 1024) {
		p = put_num(p, ram / 1024, 0);
		p = put_str(p, ram % 1024 >= 512 ? ".5 MB, " : " MB, ");
	}
	p = put_num(p, total, 0);
	p = put_str(p, " KB for programs, ");
	p = put_num(p, avail, 0);
	put_str(p, " KB free");
	p = put_str(a->lines[6], "System: Linux ");
	if (!uname(&u)) {
		q = u.release;
		while (*q && *q != '-')
			*p++ = *q++;
		*p = 0;
	}
#ifdef MACPLUS
	put_str(p, " without an MMU, BusyBox");
#else
	put_str(p, " with the Lisa's MMU, BusyBox");
#endif
	strcpy(a->lines[7], "Desktop: Nugget Advanced Desktop System (NADS)");
	sysinfo(&si);
	secs = si.uptime;
	p = put_str(a->lines[8], "Running for ");
	if (secs < 60) {
		p = put_num(p, secs, 0);
		put_str(p, " seconds");
	} else if (secs < 3600) {
		p = put_num(p, secs / 60, 0);
		put_str(p, secs < 120 ? " minute" : " minutes");
	} else {
		p = put_num(p, secs / 3600, 0);
		p = put_str(p, secs < 7200 ? " hour, " : " hours, ");
		p = put_num(p, secs / 60 % 60, 0);
		put_str(p, secs / 60 % 60 == 1 ? " minute" : " minutes");
	}
	for (i = 0; i < ABOUT_LINES; i++)
		if (ABOUT_TX + str_w(a->lines[i]) + 16 > W)
			W = ABOUT_TX + str_w(a->lines[i]) + 16;
	if (W > 500)
		W = 500;
	w = new_win(W, 14 + ABOUT_LINES * (font_h + 2) + 46, "About", &about_ops);
	if (!w) {
		free(a);
		return;
	}
	w->data = a;
	centre(w);
	win_add(w);
}

/* ---- NugMon: the CPU, memory, the largest free piece ---- */

#define MON_W	80
#define GW	(MON_W - 8)
#define GH	24
#define MON_MS	2000

struct mon {
	u8 hist[GW];			/* CPU %, oldest first */
	int cpu;
	unsigned long free_k, total_k, block_k, swap_k;
	unsigned long last_up, last_idle;
	long long at;
};

static void mon_sample(struct mon *m)
{
	struct sysinfo si;
	char *p = slurp("/proc/uptime");
	unsigned long up = hundredths(&p), idle = hundredths(&p);
	int k;

	if (m->last_up && up > m->last_up) {
		unsigned long du = up - m->last_up, di = idle - m->last_idle;

		m->cpu = di >= du ? 0 : 100 - (int)(di * 100 / du);
	}
	memmove(m->hist, m->hist + 1, GW - 1);
	m->hist[GW - 1] = m->cpu;
	m->last_up = up;
	m->last_idle = idle;
	if (!sysinfo(&si)) {
		m->free_k = si.freeram * si.mem_unit / 1024;
		m->total_k = si.totalram * si.mem_unit / 1024;
	}
	m->block_k = 0;
	p = strstr(slurp("/proc/buddyinfo"), "DMA");
	if (p) {
		p += 3;
		for (k = 0; k < 11; k++)
			if (pnum(&p))
				m->block_k = 4UL << k;
	}
#ifndef MACPLUS
	p = slurp("/proc/lisaswap");	/* (KB out on the ProFile) */
	m->swap_k = pnum(&p);
#endif
}

/* the last w samples, h high, at x, y */
static void mon_graph(struct mon *m, int x, int y, int w, int h)
{
	int i;

	fill(x, y, x + w, y + h, WHITE);
	for (i = 0; i < w; i++) {
		int n = (m->hist[GW - w + i] * h + 50) / 100;

		if (n)
			fill(x + i, y + h - n, x + i + 1, y + h, BLACK);
	}
}

static void mon_line(int x, int y, const char *label, unsigned long v, const char *unit)
{
	char s[24], *p = put_str(s, label);

	p = put_num(p, v, 0);
	put_str(p, unit);
	fill(x, y, x + MON_W - 8, y + FH, WHITE);
	ftext(x, y, s, strlen(s));
}

static void mon_draw(struct win *w, struct rect r)
{
	struct mon *m = w->data;
	int x = w->x, y = w->y + 3, bw;

	fill(r.x0, r.y0, r.x1, r.y1, WHITE);
	mon_line(x + 4, y, "CPU ", m->cpu, "%");
	y += FH;
	rect(x + 3, y - 1, GW + 2, GH + 2, BLACK);
	mon_graph(m, x + 4, y, GW, GH);
	y += GH + 4;
	mon_line(x + 4, y, "Free ", m->free_k, "K");
	y += FH;
	bw = m->total_k ? (int)((long)(MON_W - 10) * (m->total_k - m->free_k) / m->total_k) : 0;
	rect(x + 4, y, MON_W - 8, 8, BLACK);
	fill(x + 5, y + 1, x + 5 + bw, y + 7, BLACK);
	y += 11;
	mon_line(x + 4, y, "Block ", m->block_k, "K");
#ifndef MACPLUS
	y += FH;
	mon_line(x + 4, y, "Swap ", m->swap_k, "K");
#endif
}

/* minimized: its tile's live, the graph and the CPU's share */
static void mon_tile(struct win *w, int x, int y)
{
	struct mon *m = w->data;
	char s[12], *p = put_num(put_str(s, "CPU "), m->cpu > 100 ? 100 : m->cpu, 0);
	int tw;

	*p++ = '%';
	*p = 0;
	fill(x + 1, y + 1, x + 50, y + 50, WHITE);
	rect(x + 5, y + 4, 42, 27, BLACK);
	mon_graph(m, x + 6, y + 5, 40, 25);
	tw = strlen(s) * FW;
	ftext(x + (51 - tw) / 2, y + 35, s, strlen(s));
}

static void mon_tick(struct win *w)
{
	struct mon *m = w->data;

	if (now_ms() - m->at < MON_MS)
		return;
	m->at = now_ms();
	mon_sample(m);
	win_redraw(w);
}

static const struct win_ops mon_ops = { mon_draw, NULL, plain_close, NULL, mon_tick,
					NULL, NULL, mon_tile };

static void nugmon(void)
{
#ifdef MACPLUS
	struct win *w = new_win(MON_W, 3 + FH + GH + 4 + FH + 11 + FH + 3, "NugMon", &mon_ops);
#else
	struct win *w = new_win(MON_W, 3 + FH + GH + 4 + FH + 11 + 2 * FH + 3, "NugMon", &mon_ops);
#endif
	struct mon *m = calloc(1, sizeof(*m));

	if (!w || !m) {
		free(w);
		free(m);
		return;
	}
	mon_sample(m);
	m->at = now_ms();
	w->data = m;
	w->flags = WF_LIVE;
	/* the top left, a little in from the corner */
	w->x = 8;
	w->y = MBH + 6 + TOP;
	win_add(w);
}

/* ---- Eyes: two eyes that follow the pointer ---- */

#define EYES_MS	150
#define EGAP	4
#define MAXEH	40

struct eyepair {
	int ew, eh, ring, pr;		/* an eye's size, its outline, the pupil */
	int x0, y0, gap;		/* the first eye from the corner, the gap */
	int px[2], py[2];		/* the pupils, from the eyes' centres */
	u16 white[MAXEH * 2];		/* an eye without its pupil */
};

struct eyes {
	struct eyepair big, small;
	int lmx, lmy;
	long long at;
};

static void eye_dot(u16 *b, int x, int y)
{
	b[y * 2 + (x >> 4)] |= 0x8000 >> (x & 15);
}

static int inside(long x2, long y2, long a2, long b2)
{
	return x2 * x2 * b2 * b2 + y2 * y2 * a2 * a2 <= a2 * a2 * b2 * b2;
}

static void make_eye(struct eyepair *e)
{
	int x, y;

	memset(e->white, 0, sizeof(e->white));
	for (y = 0; y < e->eh; y++)
		for (x = 0; x < e->ew; x++) {
			int x2 = 2 * x + 1 - e->ew, y2 = 2 * y + 1 - e->eh;

			if (inside(x2, y2, e->ew, e->eh) &&
			    !inside(x2, y2, e->ew - 2 * e->ring, e->eh - 2 * e->ring))
				eye_dot(e->white, x, y);
		}
	e->px[0] = e->px[1] = 99;
}

/* where eye i's pupil goes, the pair at sx, sy: toward the pointer */
static void aim(struct eyepair *e, int sx, int sy, int i, int *ox, int *oy)
{
	int cx = sx + e->x0 + i * (e->ew + e->gap) + e->ew / 2, cy = sy + e->y0 + e->eh / 2;
	long dx = mx - cx, dy = my - cy;
	long ra = e->ew / 2 - e->ring - e->pr - 1, rb = e->eh / 2 - e->ring - e->pr - 1;
	long k = dx * dx * rb * rb + dy * dy * ra * ra;

	if (k <= ra * ra * rb * rb) {
		*ox = dx;
		*oy = dy;
	} else {
		k = isqrt(k);
		*ox = dx * ra * rb / k;
		*oy = dy * ra * rb / k;
	}
}

static void draw_eyes(struct eyepair *e, int sx, int sy)
{
	u16 bits[MAXEH * 2];
	int i, x, y;

	for (i = 0; i < 2; i++) {
		int cx = e->ew / 2 + e->px[i], cy = e->eh / 2 + e->py[i];

		memcpy(bits, e->white, sizeof(bits));
		for (y = -e->pr; y <= e->pr; y++)
			for (x = -e->pr; x <= e->pr; x++)
				if (x * x + y * y <= e->pr * e->pr + 1 && cx + x >= 0 && cx + x < 32 &&
				    cy + y >= 0 && cy + y < e->eh)
					eye_dot(bits, cx + x, cy + y);
		blit(sx + e->x0 + i * (e->ew + e->gap), sy + e->y0, e->ew, e->eh, bits, P_COPY);
	}
}

/* the pupils aimed again: did they move? */
static int eyes_aim(struct eyepair *e, int sx, int sy)
{
	int i, nx, ny, moved = 0;

	for (i = 0; i < 2; i++) {
		aim(e, sx, sy, i, &nx, &ny);
		if (nx != e->px[i] || ny != e->py[i]) {
			e->px[i] = nx;
			e->py[i] = ny;
			moved = 1;
		}
	}
	return moved;
}

static void eyes_draw(struct win *w, struct rect r)
{
	struct eyes *e = w->data;

	fill(r.x0, r.y0, r.x1, r.y1, WHITE);
	eyes_aim(&e->big, w->x, w->y);
	draw_eyes(&e->big, w->x, w->y);
}

static void eyes_tile(struct win *w, int x, int y)
{
	struct eyes *e = w->data;

	fill(x + 1, y + 1, x + 50, y + 34, WHITE);
	eyes_aim(&e->small, x, y);
	draw_eyes(&e->small, x, y);
}

static void eyes_tick(struct win *w)
{
	struct eyes *e = w->data;
	struct rect t;

	if ((mx == e->lmx && my == e->lmy) || now_ms() - e->at < EYES_MS)
		return;
	e->lmx = mx;
	e->lmy = my;
	e->at = now_ms();
	if (w->tile) {
		t = tile_rect(w->tile - 1);
		if (eyes_aim(&e->small, t.x0, t.y0))
			win_redraw(w);
	} else if (eyes_aim(&e->big, w->x, w->y))
		win_redraw(w);
}

static const struct win_ops eyes_ops = { eyes_draw, NULL, plain_close, NULL, eyes_tick,
					 NULL, NULL, eyes_tile };

static void eyes(void)
{
	struct win *w = new_win(2 * 30 + 3 * EGAP, 40 + 2 * EGAP, "Eyes", &eyes_ops);
	struct eyes *e = calloc(1, sizeof(*e));
	static const struct eyepair big = { 30, 40, 2, 5, EGAP, EGAP, EGAP };
	static const struct eyepair small = { 15, 22, 1, 2, 10, 5, 2 };

	if (!w || !e) {
		free(w);
		free(e);
		return;
	}
	e->big = big;
	e->small = small;
	make_eye(&e->big);
	make_eye(&e->small);
	e->lmx = -1;
	w->data = e;
	w->flags = WF_LIVE;
	place(w);
	win_add(w);
}

/* ---- folders: a directory's files, as icons ---- */

#define CELLW	72
#define CELLH	54
#define SBW	16

enum { K_FOLDER, K_APP, K_TEXT, K_FILE, K_MACAPP };

struct item {
	char name[32];
	char label[16];			/* as shown: cut to fit its cell */
	u8 kind;
};

struct folder {
	int vol;			/* its disk: dicons[vol] */
	char path[120];			/* Unix "/tmp/x", or Mac "Disk:Folder" */
	struct item *items;
	int n, cap, scroll, sel;	/* scroll: in pixels */
	int serial, loading;		/* (a Mac folder's listing, as it comes) */
	int hl;				/* shown taking a drop */
};

static int is_mac(int vol) { return vol == 2 || vol == 3; }

static int is_text(const char *path, const struct stat *st)
{
	char buf[256];
	int fd, n, i;
	const char *dot = strrchr(path, '.');

	if (dot && (!strcmp(dot, ".txt") || !strcmp(dot, ".c") || !strcmp(dot, ".h") ||
		    !strcmp(dot, ".sh") || !strcmp(dot, ".md")))
		return 1;
	if (st->st_size == 0)
		return 1;
	if ((fd = open(path, O_RDONLY | O_NONBLOCK)) < 0)
		return 0;
	n = read(fd, buf, sizeof(buf));
	close(fd);
	for (i = 0; i < n; i++)
		if (!buf[i])
			return 0;
	return n >= 0;
}

static void make_label(struct item *it)
{
	int n = strlen(it->name);

	if (n > (int)sizeof(it->label) - 1)
		n = sizeof(it->label) - 1;
	while (n > 1 && text_w(it->name, n) > CELLW - 6)
		n--;
	memcpy(it->label, it->name, n);
	it->label[n] = 0;
	if (n < (int)strlen(it->name) && n > 2) {
		it->label[n - 1] = '.';
		it->label[n - 2] = '.';
	}
}

static void child(char *out, const char *dir, const char *name)
{
	strcpy(out, dir);
	if (strcmp(dir, "/"))
		strcat(out, "/");
	strncat(out, name, 60);
}

/* a name in a folder of volume vol: Unix's /, the Mac's : */
static void child_of(int vol, char *out, const char *dir, const char *name)
{
	int l;

	if (!is_mac(vol)) {
		child(out, dir, name);
		return;
	}
	strcpy(out, dir);
	l = strlen(out);
	if (l && out[l - 1] != ':')
		strcat(out, ":");
	strncat(out, name, 40);
}

static struct item *add_item(struct folder *f, const char *name, int kind)
{
	struct item *it;

	if (f->n == f->cap) {
		int nc = f->cap ? f->cap * 2 : 32;
		struct item *ni = realloc(f->items, nc * sizeof(*ni));

		if (!ni)
			return NULL;
		f->items = ni;
		f->cap = nc;
	}
	it = &f->items[f->n++];
	memset(it, 0, sizeof(*it));
	strncpy(it->name, name, sizeof(it->name) - 1);
	it->kind = kind;
	make_label(it);
	return it;
}

static void sort_items(struct folder *f)
{
	int i, j;

	for (i = 1; i < f->n; i++)		/* by name, as the Mac's */
		for (j = i; j > 0 && strcasecmp(f->items[j - 1].name, f->items[j].name) > 0; j--) {
			struct item t = f->items[j];

			f->items[j] = f->items[j - 1];
			f->items[j - 1] = t;
		}
}

static void mac_list(struct folder *f);

static void folder_load(struct folder *f)
{
	DIR *d;
	struct dirent *de;
	struct stat st;
	char full[170];
	int bindir = !strcmp(f->path, "/bin") || !strcmp(f->path, "/sbin") ||
		     !strcmp(f->path, "/usr/bin") || !strcmp(f->path, "/usr/sbin") ||
		     !strcmp(f->path, "/apps");

	f->n = 0;
	if (is_mac(f->vol)) {
		mac_list(f);
		return;
	}
	if (!(d = opendir(f->path)))
		return;
	while ((de = readdir(d))) {
		int kind;

		if (de->d_name[0] == '.')
			continue;
		if (de->d_type == DT_DIR)
			kind = K_FOLDER;
		else if (de->d_type == DT_LNK && bindir)
			kind = K_APP;
		else {
			child(full, f->path, de->d_name);
			if (stat(full, &st) < 0)
				continue;
			if (S_ISDIR(st.st_mode))
				kind = K_FOLDER;
			else if (!S_ISREG(st.st_mode))
				kind = K_FILE;
			else if (st.st_mode & 0111)
				kind = K_APP;
			else
				kind = is_text(full, &st) ? K_TEXT : K_FILE;
		}
		if (!add_item(f, de->d_name, kind))
			break;
	}
	closedir(d);
	sort_items(f);
}

static int cols_of(struct win *w)
{
	int c = (w->w - SBW) / CELLW;

	return c < 1 ? 1 : c;
}

static int content_h(struct win *w)
{
	struct folder *f = w->data;
	int c = cols_of(w);

	return ((f->n + c - 1) / c) * CELLH + 4;
}

static void clamp_scroll(struct win *w)
{
	struct folder *f = w->data;
	int m = content_h(w) - w->h;

	if (f->scroll > m)
		f->scroll = m;
	if (f->scroll < 0)
		f->scroll = 0;
}

static int item_icon(const struct item *it)
{
	int i;

	switch (it->kind) {
	case K_FOLDER: return I_FOLDER;
	case K_APP: return (i = app_icon(it->name)) >= 0 ? i : I_APP;
	case K_MACAPP: return I_APP;
	case K_TEXT: return I_TEXT;
	default: return I_DOC;
	}
}

static void item_pos(struct win *w, int i, int *x, int *y)
{
	struct folder *f = w->data;
	int c = cols_of(w);

	*x = w->x + (i % c) * CELLW;
	*y = w->y + (i / c) * CELLH + 4 - f->scroll;
}

static void draw_scrollbar(struct win *w)
{
	struct folder *f = w->data;
	int x = w->x + w->w - SBW, y = w->y, ch = content_h(w), track = w->h - 2 * SBW, i;

	fill(x, y, x + SBW, y + w->h, WHITE);
	fill(x, y, x + 1, y + w->h, BLACK);
	fill(x, y + SBW - 1, x + SBW, y + SBW, BLACK);
	fill(x, y + w->h - SBW, x + SBW, y + w->h - SBW + 1, BLACK);
	for (i = 0; i < 5; i++) {		/* the arrows */
		fill(x + 8 - i, y + 4 + i, x + 9 + i, y + 5 + i, BLACK);
		fill(x + 8 - i, y + w->h - 5 - i, x + 9 + i, y + w->h - 4 - i, BLACK);
	}
	if (ch > w->h && track > SBW) {		/* scrollable: grey, the thumb */
		int ty = y + SBW + (track - SBW) * f->scroll / (ch - w->h);

		fill(x + 1, y + SBW, x + SBW, y + SBW + track, GRAY);
		fill(x + 1, ty, x + SBW, ty + SBW, WHITE);
		rect(x, ty, SBW, SBW, BLACK);
	}
}

static void folder_draw(struct win *w, struct rect r)
{
	struct folder *f = w->data;
	int i;

	fill(r.x0, r.y0, r.x1, r.y1, WHITE);
	for (i = 0; i < f->n; i++) {
		int x, y, sel = i == f->sel || i == f->hl;

		item_pos(w, i, &x, &y);
		if (x >= r.x1 || x + CELLW <= r.x0 || y >= r.y1 || y + CELLH <= r.y0)
			continue;
		draw_icon(x + (CELLW - 32) / 2, y, item_icon(&f->items[i]), sel, 1);
		draw_label(x + CELLW / 2, y + 34, f->items[i].label, sel);
	}
	if (r.x1 > w->x + w->w - SBW)
		draw_scrollbar(w);
}

static void folder_cell_redraw(struct win *w, int i)
{
	int x, y;

	if (i < 0 || quiet())
		return;
	item_pos(w, i, &x, &y);
	repaint(r_and(R(x, y, x + CELLW, y + CELLH), w_content(w)));
}

/* the selection: item i of w (or desktop icon d), nothing else */
static void select_only(struct win *keep, int idx, int d)
{
	int i, was;

	for (i = 0; i < nwins; i++) {
		struct folder *f = wins[i]->data;

		if (wins[i]->ops->draw == folder_draw) {
			int want = wins[i] == keep ? idx : -1;

			if (f->sel != want) {
				was = f->sel;
				f->sel = want;
				folder_cell_redraw(wins[i], was);
				folder_cell_redraw(wins[i], want);
			}
		}
	}
	if (dsel != d) {
		was = dsel;
		dsel = d;
		if (was >= 0)
			repaint(dicon_rect(was));
		if (d >= 0)
			repaint(dicon_rect(d));
	}
}

static void folder_open(int vol, const char *path, const char *name);
static void drag_start(struct win *w, int item, int desk);
static void mac_open_file(struct folder *f, struct item *it);

static const struct app *builtin(const char *name)
{
	int i;

	for (i = 0; i < NAPPS; i++)
		if (!strcasecmp(name, apps[i].name))
			return &apps[i];
	if (!strcasecmp(name, "nugmon"))
		return builtin("NugMon");
	if (!strcasecmp(name, "xeyes"))
		return builtin("Eyes");
	if (!strcasecmp(name, "nuginstall"))
		return builtin("NuggetInstall");
	return NULL;
}

static void open_item(struct win *w, int i)
{
	struct folder *f = w->data;
	struct item *it = &f->items[i];
	const struct app *a;
	char full[170];

	child_of(f->vol, full, f->path, it->name);
	if (it->kind == K_FOLDER)
		folder_open(f->vol, full, it->name);
	else if (is_mac(f->vol))
		mac_open_file(f, it);
	else if (it->kind == K_APP) {
		if ((a = builtin(it->name)))
			a->run();
		else if (strcmp(it->name, "nugdesk") && strcmp(it->name, "desktop"))
			run_in_terminal("", full, it->name);
	} else if (it->kind == K_TEXT)
		run_in_terminal("more ", full, it->name);
}

static int hit_item(struct win *w, int x, int y)
{
	struct folder *f = w->data;
	int c = cols_of(w), col = x / CELLW, row, i, ix, iy;

	if (x >= w->w - SBW || col >= c)
		return -1;
	row = (y + f->scroll - 4) / CELLH;
	i = row * c + col;
	if (i < 0 || i >= f->n || y + f->scroll - 4 < 0)
		return -1;
	item_pos(w, i, &ix, &iy);
	ix -= w->x;
	iy -= w->y;
	if ((y - iy < 33 && x - ix >= (CELLW - 32) / 2 && x - ix < (CELLW + 32) / 2) ||
	    (y - iy >= 33 && y - iy < 34 + font_h + 1))
		return i;
	return -1;
}

static void folder_click(struct win *w, int x, int y, int dbl)
{
	struct folder *f = w->data;
	int i;

	if (x >= w->w - SBW) {			/* the scroll bar */
		int page = w->h - CELLH, was = f->scroll;

		if (y < SBW)
			f->scroll -= CELLH;
		else if (y >= w->h - SBW)
			f->scroll += CELLH;
		else {
			int track = w->h - 2 * SBW, ch = content_h(w);
			int ty = ch > w->h ? SBW + (track - SBW) * f->scroll / (ch - w->h) : SBW;

			f->scroll += y < ty ? -page : page;
		}
		clamp_scroll(w);
		if (f->scroll != was)
			win_redraw(w);
		return;
	}
	i = hit_item(w, x, y);
	if (dbl && i >= 0 && i == f->sel) {
		open_item(w, i);
		return;
	}
	select_only(w, i, -1);
	if (i >= 0)
		drag_start(w, i, -1);
}

static void folder_key(struct win *w, const char *s, int n)
{
	struct folder *f = w->data;

	if (n != 1)
		return;
	if (s[0] == 'W' - '@')			/* Command-W */
		win_close(w);
	else if (s[0] == 'O' - '@' && f->sel >= 0)	/* Command-O */
		open_item(w, f->sel);
}

static void folder_close(struct win *w)
{
	struct folder *f = w->data;

	free(f->items);
	free(f);
}

static void folder_resized(struct win *w)
{
	clamp_scroll(w);
}

static const struct win_ops folder_ops = { folder_draw, folder_key, folder_close, folder_click,
					   NULL, folder_resized };

static int folder_serial;

static void folder_open(int vol, const char *path, const char *name)
{
	struct win *w;
	struct folder *f;
	int i;

	for (i = 0; i < nwins; i++)		/* already open: to the front */
		if (wins[i]->ops == &folder_ops && ((struct folder *)wins[i]->data)->vol == vol &&
		    !strcmp(((struct folder *)wins[i]->data)->path, path)) {
			if (wins[i]->tile)
				restore_tile(wins[i]);
			else
				win_raise(wins[i]);
			return;
		}
	w = new_win(5 * CELLW + SBW, 3 * CELLH + 4, name, &folder_ops);
	f = calloc(1, sizeof(*f));
	if (!w || !f) {
		free(w);
		free(f);
		return;
	}
	strncpy(f->path, path, sizeof(f->path) - 1);
	f->vol = vol;
	f->sel = -1;
	f->hl = -1;
	f->serial = ++folder_serial;
	w->data = f;
	folder_load(f);
	w->flags = WF_GROW;
	w->icon = I_COUNT + WMI_FOLDER;
	w->minw = CELLW + SBW;
	w->minh = 3 * SBW + 8;
	place(w);
	win_add(w);
}

/* a folder window, by its serial number (it may have gone meanwhile) */
static struct win *folder_by_serial(int serial)
{
	int i;

	for (i = 0; i < nwins; i++)
		if (wins[i]->ops == &folder_ops && ((struct folder *)wins[i]->data)->serial == serial)
			return wins[i];
	return NULL;
}


/* ---- Mac floppies: hfsd (hfs/hfsd.c) does their work ---- */

/*
 * hfsd, an applet of the set's hfsutil, runs as long as we do (where it's
 * there: not on the single disk) and keeps each floppy's Mac volume
 * mounted. We ask it a line at a time and go on; its answers come back
 * through the main loop. The drives are looked at every 2 s (an ioctl on
 * each: is a disk in?); a disk put in is mounted, and shown on the desktop
 * under its name. NuggetInstall and Floppy Saver have the drives while
 * they're open (hold_drives).
 */
#ifdef MACDISK
#define MACFD_STATUS	_IOR(2, 0x60, int)	/* bit 0: a disk in, bit 1: locked */

struct hreq {
	char cmd[300];
	void (*k)(const char *ans, int ctx);	/* each line of the answer */
	int ctx;
};

static pid_t hd_pid;
static int hd_in = -1, hd_out = -1, hd_rn, hq_n, hq_sent, drives_held, have_drive[2];
static char hd_rbuf[320];
static struct hreq hq[12];
static long long floppy_at;

static void hd_send(void)
{
	if (hq_sent || !hq_n || hd_in < 0)
		return;
	write(hd_in, hq[0].cmd, strlen(hq[0].cmd));
	write(hd_in, "\n", 1);
	hq_sent = 1;
}

/* a request: fields joined by tabs (k: told each line of the answer) */
static void hfs_ask(void (*k)(const char *, int), int ctx, const char *a, const char *b,
		    const char *c)
{
	struct hreq *r;

	if (hd_in < 0 || hq_n == (int)(sizeof(hq) / sizeof(hq[0]))) {
		if (k)
			k("? err no Mac disk helper", ctx);
		return;
	}
	r = &hq[hq_n++];
	r->cmd[0] = 0;
	cat(r->cmd, sizeof(r->cmd), a, b ? "\t" : "", b ? b : "", c ? "\t" : "", c ? c : "",
	    (char *)0);
	r->k = k;
	r->ctx = ctx;
	hd_send();
}

static void hd_read(void)
{
	char b[128];
	int n = read(hd_out, b, sizeof(b)), i;

	if (n <= 0) {			/* gone: no more Mac disks */
		fd_unwatch(hd_out);
		close(hd_out);
		hd_out = -1;
		close(hd_in);
		hd_in = -1;
		return;
	}
	for (i = 0; i < n; i++) {
		struct hreq r;

		if (b[i] != '\n') {
			if (hd_rn < (int)sizeof(hd_rbuf) - 1)
				hd_rbuf[hd_rn++] = b[i];
			continue;
		}
		hd_rbuf[hd_rn] = 0;
		hd_rn = 0;
		if (!hq_n)
			continue;
		if (hd_rbuf[0] == 'e') {		/* a line of a listing */
			if (hq[0].k)
				hq[0].k(hd_rbuf, hq[0].ctx);
			continue;
		}
		r = hq[0];			/* done: the next one goes */
		memmove(hq, hq + 1, (--hq_n) * sizeof(hq[0]));
		hq_sent = 0;
		if (r.k)
			r.k(hd_rbuf, r.ctx);
		hd_send();
	}
}

/* field n of a tab-split answer, into out */
static const char *field(const char *a, int n, char *out, int len)
{
	int k = 0;

	while (n-- > 0 && (a = strchr(a, '\t')))
		a++;
	if (!a)
		a = "";
	while (*a && *a != '\t' && k < len - 1)
		out[k++] = *a++;
	out[k] = 0;
	return out;
}

static int ok(const char *a)
{
	return !strncmp(a + 1, "\tok", 3);
}

static int mac_ready(void)
{
	return hd_in >= 0 && !drives_held;
}

static void hfsd_start(void)
{
	int pin[2], pout[2];

	if (access("/bin/hfsd", X_OK) || pipe(pin) < 0)
		return;
	if (pipe(pout) < 0) {
		close(pin[0]);
		close(pin[1]);
		return;
	}
	hd_pid = vfork();
	if (hd_pid == 0) {
		dup2(pin[0], 0);
		dup2(pout[1], 1);
		close(pin[0]);
		close(pin[1]);
		close(pout[0]);
		close(pout[1]);
		execl("/bin/hfsd", "hfsd", (char *)0);
		_exit(127);
	}
	close(pin[0]);
	close(pout[1]);
	if (hd_pid < 0) {
		close(pin[1]);
		close(pout[0]);
		return;
	}
	hd_in = pin[1];
	hd_out = pout[0];
	fcntl(hd_in, F_SETFD, FD_CLOEXEC);
	fcntl(hd_out, F_SETFD, FD_CLOEXEC);
	fd_watch(hd_out, hd_read);
	have_drive[0] = !access("/dev/fd0", F_OK);
	have_drive[1] = !access("/dev/fd1", F_OK);
}

/* the floppies' changes out, hfsd gone (it unmounts them as it goes):
 * before a restart or shutdown, and when we quit */
static void hfsd_stop(void)
{
	if (hd_in < 0)
		return;
	close(hd_in);
	hd_in = -1;
	if (hd_pid > 0)
		waitpid(hd_pid, NULL, 0);
	hd_pid = 0;
}

static void icon_changed(int i)
{
	if (dsel == i && !shown(i))
		dsel = -1;
	repaint(dicon_rect(i));
}

static void close_vol_wins(int vol)
{
	int i;

	for (i = nwins - 1; i >= 0; i--)
		if (wins[i]->ops == &folder_ops && ((struct folder *)wins[i]->data)->vol == vol)
			win_close(wins[i]);
}

static void mounted(const char *a, int d)
{
	struct dicon *v = &dicons[2 + d];
	char t[32];

	if (ok(a)) {
		v->state = VS_HFS;
		field(a, 2, v->name, sizeof(v->name));
		v->locked = field(a, 3, t, sizeof(t))[0] == '1';
		v->icon = I_FLOPPY;
	} else if (!strncmp(a, "m\tnug", 5)) {
		v->state = VS_NUGGET;
		strcpy(v->name, "Nugget disk");
		v->icon = I_FLOPPY;
	} else {
		v->state = VS_OTHER;
		strcpy(v->name, "Unreadable");
		v->icon = I_BADDISK;
	}
	icon_changed(2 + d);
}

static void mount(int d)
{
	char n[2] = { '0' + d, 0 };

	dicons[2 + d].state = VS_LOOK;
	hfs_ask(mounted, d, "m", n, NULL);
}

/* every 2 s, while hfsd isn't busy: disks put in */
static void floppy_tick(void)
{
	static char dev[] = "/dev/fd0";
	int d, fd, st;

	if (hd_in < 0 || drives_held || hq_n || now_ms() - floppy_at < 2000)
		return;
	floppy_at = now_ms();
	for (d = 0; d < 2; d++) {
		if (!have_drive[d] || dicons[2 + d].state != VS_EMPTY)
			continue;
		dev[7] = '0' + d;
		st = 0;
		fd = open(dev, O_RDONLY | O_NONBLOCK);
		if (fd >= 0) {
			ioctl(fd, MACFD_STATUS, &st);
			close(fd);
		}
		if (st & 1)
			mount(d);
	}
}

static void ejected(const char *a, int d)
{
	dicons[2 + d].state = VS_EMPTY;
	icon_changed(2 + d);
}

static void eject(int i)
{
	char n[2] = { '0' + i - 2, 0 };

	if (!is_mac(i) || !shown(i))
		return;
	close_vol_wins(i);
	dicons[i].state = VS_LOOK;	/* (not looked at again till it's out) */
	icon_changed(i);
	hfs_ask(ejected, i - 2, "j", n, NULL);
}

/* NuggetInstall's, Floppy Saver's: the drives let go of, then back */
static void hold_drives(void)
{
	int d;

	if (drives_held++ || hd_in < 0)
		return;
	for (d = 0; d < 2; d++)
		if (dicons[2 + d].state != VS_EMPTY) {
			char n[2] = { '0' + d, 0 };

			close_vol_wins(2 + d);
			dicons[2 + d].state = VS_EMPTY;
			icon_changed(2 + d);
			hfs_ask(NULL, 0, "u", n, NULL);
		}
}

static void release_drives(void)
{
	if (drives_held)
		drives_held--;
	floppy_at = 0;
}

#endif

/* ---- the Wait box, as a window of its own (nothing else can be done) ---- */

static void waitw_draw(struct win *w, struct rect r)
{
	int y, tw = 60, th = 50, tx = w->x + 16, ty = w->y + (WAIT_H - th) / 2;

	fill(r.x0, r.y0, r.x1, r.y1, WHITE);
	rect(w->x, w->y, WAIT_W, WAIT_H, BLACK);
	rect(w->x + 3, w->y + 3, WAIT_W - 6, WAIT_H - 6, BLACK);
	rect(w->x + 4, w->y + 4, WAIT_W - 8, WAIT_H - 8, BLACK);
	for (y = 0; y < th; y++) {
		int half = (tw / 2) * (th - 1 - y) / (th - 1);

		fill(tx + tw / 2 - half, ty + y, min(tx + tw / 2 + half + 1, tx + tw), ty + y + 1, BLACK);
	}
	text(tx + (tw - str_w("Wait")) / 2, ty + 3, "Wait", WHITE);
	text(tx + tw + 20, w->y + (WAIT_H - font_h) / 2, w->title, BLACK);
}

static const struct win_ops waitw_ops = { waitw_draw };

static struct win *wait_open(const char *msg)
{
	struct win *w = new_win(WAIT_W, WAIT_H, msg, &waitw_ops);

	if (!w)
		return NULL;
	w->flags = WF_PLAIN | WF_MODAL | WF_NOMOVE;
	w->x = (SW - WAIT_W) / 2;
	w->y = (SH - WAIT_H) / 2;
	win_add(w);
	return w;
}

#ifdef MACDISK
static struct win *init_wait;

static void init_done(const char *a, int d)
{
	char w[100], m[160];

	if (init_wait)
		win_close(init_wait);
	init_wait = NULL;
	if (!ok(a)) {
		m[0] = 0;
		cat(m, sizeof(m), "Initializing failed (", field(a, 2, w, sizeof(w)),
		    ").\nIf the disk is locked, unlock it and try again.", (char *)0);
		alert(m, "OK", NULL, NULL);
	}
	mount(d);
}

static int init_drive;

static void init_ok(int yes)
{
	char n[2] = { '0' + init_drive, 0 };

	if (!yes)
		return;
	close_vol_wins(2 + init_drive);
	dicons[2 + init_drive].state = VS_LOOK;
	init_wait = wait_open("Initializing...");
	hfs_ask(init_done, init_drive, "v", n, "Untitled");
}

static void initialize(int i)
{
	struct dicon *v = &dicons[i];
	char m[200];

	if (!is_mac(i) || !shown(i))
		return;
	init_drive = i - 2;
	m[0] = 0;
	if (v->state == VS_HFS)
		cat(m, sizeof(m), "Erase the disk \"", v->name, "\"?\nEverything on it will be lost.",
		    (char *)0);
	else if (v->state == VS_NUGGET)
		cat(m, sizeof(m), "This is a Nugget Linux disk, not a Mac disk.\nInitialize it as a "
		    "Mac disk? Nugget Linux\non it will be erased.", (char *)0);
	else
		cat(m, sizeof(m), "This disk couldn't be read as a Mac disk.\nInitialize it? "
		    "Everything on it will be erased.", (char *)0);
	alert(m, "Cancel", v->state == VS_HFS ? "Erase" : "Initialize", init_ok);
}

/* a Mac folder's listing: an item a line ("e K TYPE CREATOR SIZE NAME") */
static void listed(const char *a, int serial)
{
	struct win *w = folder_by_serial(serial);
	struct folder *f;
	char k[4], name[40];

	if (!w)
		return;
	f = w->data;
	if (a[0] == 'e') {
		field(a, 1, k, sizeof(k));
		field(a, 5, name, sizeof(name));
		add_item(f, name, k[0] == 'd' ? K_FOLDER : k[0] == 't' ? K_TEXT :
			 k[0] == 'a' ? K_MACAPP : K_FILE);
		return;
	}
	f->loading = 0;
	sort_items(f);
	clamp_scroll(w);
	win_redraw(w);
}

static void mac_list(struct folder *f)
{
	char loc[130] = "@0";

	loc[1] = '0' + f->vol - 2;
	strncat(loc, f->path, sizeof(loc) - 3);
	f->loading = 1;
	hfs_ask(listed, f->serial, "l", loc, NULL);
}

/* a Mac disk's file opened: text, a copy in /tmp to read */
static char view_title[32];

static void viewed(const char *a, int ctx)
{
	char w[100], m[160];

	if (ok(a)) {
		run_in_terminal("more ", "/tmp/.view", view_title);
		return;
	}
	m[0] = 0;
	cat(m, sizeof(m), "The file couldn't be read (", field(a, 2, w, sizeof(w)), ").", (char *)0);
	alert(m, "OK", NULL, NULL);
}

static void mac_open_file(struct folder *f, struct item *it)
{
	char loc[170] = "@0", m[100];

	if (it->kind != K_TEXT) {
		m[0] = 0;
		cat(m, sizeof(m), "\"", it->name, "\" is a Mac file: Nugget Linux can't open it.",
		    (char *)0);
		alert(m, "OK", NULL, NULL);
		return;
	}
	loc[1] = '0' + f->vol - 2;
	child_of(f->vol, loc + 2, f->path, it->name);
	strncpy(view_title, it->name, sizeof(view_title) - 1);
	unlink("/tmp/.view");
	hfs_ask(viewed, 0, "c", loc, "/tmp/.view");
}
#else
static int ok(const char *a) { return 0; }
static void hold_drives(void) { }
static void release_drives(void) { }
static int mac_ready(void) { return 0; }
static void hfsd_stop(void) { }
static void mac_list(struct folder *f) { }
static void mac_open_file(struct folder *f, struct item *it) { }
#endif

/* ---- jobs: a command run, and what's done when it ends ---- */

#define NJOBS	2
static struct { pid_t pid; void (*k)(int ok); } jobs[NJOBS];

static int job_run(void (*k)(int ok), const char *prog, const char *a1, const char *a2,
		   const char *a3)
{
	int i;
	pid_t p;

	for (i = 0; i < NJOBS && jobs[i].pid; i++)
		;
	if (i == NJOBS)
		return -1;
	p = vfork();
	if (p == 0) {
		execl(prog, prog, a1, a2, a3, (char *)0);
		_exit(127);
	}
	if (p < 0)
		return -1;
	jobs[i].pid = p;
	jobs[i].k = k;
	return 0;
}

/* (the main loop: each child that's ended) */
static void job_reaped(pid_t p, int st)
{
	int i;

	for (i = 0; i < NJOBS; i++)
		if (jobs[i].pid == p) {
			void (*k)(int) = jobs[i].k;

			jobs[i].pid = 0;
			if (k)
				k(WIFEXITED(st) && WEXITSTATUS(st) == 0);
		}
}

/* a volume's windows read again (after a change) */
static void refresh_vol(int vol)
{
	int i;

	for (i = 0; i < nwins; i++)
		if (wins[i]->ops == &folder_ops && ((struct folder *)wins[i]->data)->vol == vol) {
			struct folder *f = wins[i]->data;

			f->n = 0;
			f->sel = -1;
			folder_load(f);
			clamp_scroll(wins[i]);
			win_redraw(wins[i]);
		}
}

/* a place, as hfsd takes it: a Unix path, or "@D" and a Mac path */
static void loc_of(int vol, const char *path, char *out)
{
	if (is_mac(vol)) {
		out[0] = '@';
		out[1] = '0' + vol - 2;
		strcpy(out + 2, path);
	} else
		strcpy(out, path);
}

static int writable(int vol)
{
	return vol == 1 || (is_mac(vol) && dicons[vol].state == VS_HFS && !dicons[vol].locked);
}

/* ---- dragging icons: copy, move, delete (the Trash), eject ---- */

static struct drag {
	int active, moving;		/* pressed on an icon; and moved off it */
	int serial, item;		/* a folder's item (serial: its window), */
	int desk;			/* or a desktop icon (-1: not) */
	int x0, y0, ox, oy, lx, ly;	/* where it started; the outline's offset, where it is */
	int hl_desk, hl_serial, hl_item;	/* what's shown taking it */
} drag = { 0 };

/* the drop being done (its steps answered one after another) */
static struct drop {
	int fvol, tvol, kind;
	char from[180], to[200], name[32];
	struct win *wait;
} dp;

static int drag_hl(void) { return drag.active ? drag.hl_desk : -1; }

static void drag_start(struct win *w, int item, int desk)
{
	drag.active = 1;
	drag.moving = 0;
	drag.serial = w ? ((struct folder *)w->data)->serial : 0;
	drag.item = item;
	drag.desk = desk;
	drag.x0 = mx;
	drag.y0 = my;
	drag.hl_desk = -1;
	drag.hl_serial = 0;
	drag.hl_item = -1;
	if (w) {
		int x, y;

		item_pos(w, item, &x, &y);
		drag.ox = x + (CELLW - 32) / 2 - mx;
		drag.oy = y - my;
	} else {
		drag.ox = DIX + (DIW - 32) / 2 - mx;
		drag.oy = desk_y(desk) - my;
	}
}

/* the front folder window under x, y (or NULL), and the desktop icon */
static struct win *drop_window(int x, int y, int *desk)
{
	int i;

	*desk = -1;
	for (i = nwins - 1; i >= 0; i--)
		if (!wins[i]->tile && r_in(w_outer(wins[i]), x, y))
			return wins[i]->ops == &folder_ops && r_in(w_content(wins[i]), x, y) ?
			       wins[i] : NULL;
	for (i = 0; i < NDICONS; i++)
		if (shown(i) && r_in(dicon_rect(i), x, y))
			*desk = i;
	return NULL;
}

static struct folder *drag_folder(void)
{
	struct win *w = drag.serial ? folder_by_serial(drag.serial) : NULL;

	return w ? w->data : NULL;
}

/* would the desktop icon take what's dragged? */
static int takes(int i)
{
	struct folder *f = drag_folder();

	if (i == TRASH)			/* deletes a file, ejects a floppy */
		return f ? f->vol != 0 && writable(f->vol) : is_mac(drag.desk);
	if (!f || i < 0)
		return 0;
	return writable(i) && i != drag.desk;
}

static void set_highlight(int desk, int serial, int item)
{
	struct win *w;

	if (desk != drag.hl_desk) {
		int was = drag.hl_desk;

		drag.hl_desk = desk;
		if (was >= 0)
			repaint(dicon_rect(was));
		if (desk >= 0)
			repaint(dicon_rect(desk));
	}
	if (serial != drag.hl_serial || item != drag.hl_item) {
		if (drag.hl_serial && (w = folder_by_serial(drag.hl_serial))) {
			((struct folder *)w->data)->hl = -1;
			folder_cell_redraw(w, drag.hl_item);
		}
		drag.hl_serial = serial;
		drag.hl_item = item;
		if (serial && (w = folder_by_serial(serial))) {
			((struct folder *)w->data)->hl = item;
			folder_cell_redraw(w, item);
		}
	}
}

static void drag_moved(void)
{
	struct win *w;
	int desk, i = -1, x, y;

	if (!drag.moving) {
		if (mx - drag.x0 < 4 && drag.x0 - mx < 4 && my - drag.y0 < 4 && drag.y0 - my < 4)
			return;
		drag.moving = 1;
	} else
		outline(drag.lx, drag.ly, 32, 32);	/* (erased) */
	/* what would take it, shown selected */
	w = drop_window(mx, my, &desk);
	if (w) {
		struct folder *f = w->data;

		i = hit_item(w, mx - w->x, my - w->y);
		if (i < 0 || f->items[i].kind != K_FOLDER || !drag.serial ||
		    (f->serial == drag.serial && i == drag.item) || !writable(f->vol))
			i = -1;
	} else if (!takes(desk))
		desk = -1;
	set_highlight(w ? -1 : desk, i >= 0 ? ((struct folder *)w->data)->serial : 0, i);
	x = mx + drag.ox;
	y = my + drag.oy;
	outline(x, y, 32, 32);
	drag.lx = x;
	drag.ly = y;
}

/* the steps of a drop, as the answers come */
static void drop_end(int ok_, const char *verb)
{
	char m[80];

	if (dp.wait)
		win_close(dp.wait);
	dp.wait = NULL;
	if (!ok_) {
		m[0] = 0;
		cat(m, sizeof(m), "It couldn't be ", verb, ".\nIs the disk full or locked?", (char *)0);
		alert(m, "OK", NULL, NULL);
	}
	refresh_vol(dp.tvol);
	if (dp.fvol != dp.tvol)
		refresh_vol(dp.fvol);
}

static void copied_job(int ok_) { drop_end(ok_, "copied"); }
static void copied(const char *a, int ctx)
{
#ifdef MACDISK
	if (is_mac(dp.tvol)) {		/* (written out) */
		char n[2] = { '0' + dp.tvol - 2, 0 };

		hfs_ask(NULL, 0, "f", n, NULL);
	}
#endif
	drop_end(ok(a), "copied");
}
static void moved(const char *a, int ctx) { drop_end(ok(a), "moved"); }

static void do_op(void)
{
	char lf[190], lt[210], m[60];

	loc_of(dp.fvol, dp.from, lf);
	loc_of(dp.tvol, dp.to, lt);
	if (dp.fvol == dp.tvol) {		/* within a disk: moved */
		if (!is_mac(dp.fvol)) {
			drop_end(rename(dp.from, dp.to) == 0, "moved");
			return;
		}
#ifdef MACDISK
		hfs_ask(moved, 0, "r", lf, lt);
#endif
		return;
	}
	m[0] = 0;
	cat(m, sizeof(m), "Copying ", dp.name, "...", (char *)0);
	dp.wait = wait_open(m);
#ifdef MACDISK
	if (mac_ready() || is_mac(dp.fvol) || is_mac(dp.tvol)) {
		hfs_ask(copied, 0, "c", lf, lt);
		return;
	}
#endif
	if (job_run(copied_job, "/bin/cp", "-R", dp.from, dp.to) < 0)
		drop_end(0, "copied");
}

static void deleted_end(int ok_)
{
	if (dp.wait)
		win_close(dp.wait);
	dp.wait = NULL;
	if (!ok_)
		alert("It couldn't all be deleted.", "OK", NULL, NULL);
	refresh_vol(dp.fvol);
}

static void deleted_job(int ok_) { deleted_end(ok_); }
static void deleted(const char *a, int ctx)
{
#ifdef MACDISK
	char n[2] = { '0' + dp.fvol - 2, 0 };

	hfs_ask(NULL, 0, "f", n, NULL);
#endif
	deleted_end(ok(a));
}

/* delete at (vol, path), then k */
static void delete_at(int vol, const char *path, void (*kj)(int), void (*kh)(const char *, int))
{
	char l[200];

	loc_of(vol, path, l);
#ifdef MACDISK
	if (is_mac(vol)) {
		hfs_ask(kh, 0, "x", l, NULL);
		return;
	}
#endif
	if (job_run(kj, "/bin/rm", "-rf", path, NULL) < 0)
		kj(0);
}

static void trash_ok(int yes)
{
	if (!yes)
		return;
	dp.wait = wait_open("Deleting...");
	delete_at(dp.fvol, dp.from, deleted_job, deleted);
}

/* the one there, deleted: now the copy or move */
static void replaced_job(int ok_)
{
	if (dp.wait)
		win_close(dp.wait);
	dp.wait = NULL;
	if (!ok_) {
		alert("The one there couldn't all be deleted.", "OK", NULL, NULL);
		refresh_vol(dp.tvol);
		return;
	}
	do_op();
}

static void replaced(const char *a, int ctx) { replaced_job(ok(a)); }

static void replace_ok(int yes)
{
	if (!yes)
		return;
	dp.wait = wait_open("Replacing...");
	delete_at(dp.tvol, dp.to, replaced_job, replaced);
}

/* is something already where it goes? */
static void there(int kind)
{
	char q[120];
	int n;

	if (!kind) {
		do_op();
		return;
	}
	if (dp.fvol == dp.tvol && !strcmp(dp.from, dp.to))
		return;			/* (itself) */
	n = strlen(dp.to);
	if (dp.fvol == dp.tvol && !strncmp(dp.from, dp.to, n) && (dp.from[n] == '/' || dp.from[n] == ':')) {
		alert("That folder holds what you're dragging:\nit can't be replaced by it.", "OK",
		      NULL, NULL);
		return;
	}
	q[0] = 0;
	cat(q, sizeof(q), "\"", dp.name, "\" is already there.\nReplace it?", (char *)0);
	alert(q, "Cancel", "Replace", replace_ok);
}

static void there_mac(const char *a, int ctx)
{
	there(a[2] == 'd' || a[2] == 'f');
}

static void do_drop(void)
{
	struct folder *f = drag_folder();
	struct win *w;
	int desk, n;
	struct stat st;
	char todir[180];
#ifdef MACDISK
	char l[200];
#endif

	w = drop_window(mx, my, &desk);
	if (!f) {			/* a floppy dragged: to the Trash, ejected */
#ifdef MACDISK
		if (desk == TRASH && is_mac(drag.desk))
			eject(drag.desk);
#endif
		return;
	}
	if (!w && desk < 0)
		return;
	memset(&dp, 0, sizeof(dp));
	dp.fvol = f->vol;
	strncpy(dp.name, f->items[drag.item].name, sizeof(dp.name) - 1);
	dp.kind = f->items[drag.item].kind;
	child_of(f->vol, dp.from, f->path, dp.name);
	if (!w && desk == TRASH) {
		dp.tvol = dp.fvol;
		if (!writable(dp.fvol)) {
			alert(dp.fvol == 0 ? "The Nugget disk can't be changed." :
			      "That disk is locked: nothing on it can be changed.", "OK", NULL, NULL);
			return;
		}
		if (dp.kind == K_FOLDER)
			alert("Delete this folder and everything in it?", "Cancel", "Delete", trash_ok);
		else
			trash_ok(1);
		return;
	}
	/* the folder it goes in: one in a window, the window's, or a disk's */
	if (w) {
		struct folder *tf = w->data;
		int i = hit_item(w, mx - w->x, my - w->y);

		dp.tvol = tf->vol;
		if (i >= 0 && tf->items[i].kind == K_FOLDER && !(tf == f && i == drag.item))
			child_of(tf->vol, todir, tf->path, tf->items[i].name);
		else
			strcpy(todir, tf->path);
	} else {
		dp.tvol = desk;
		if (desk == TRASH || (is_mac(desk) && dicons[desk].state != VS_HFS))
			return;
		if (is_mac(desk)) {
			strcpy(todir, dicons[desk].name);
			strcat(todir, ":");
		} else
			strcpy(todir, dicons[desk].path);
	}
	if (dp.tvol == dp.fvol && !strcmp(todir, f->path))
		return;			/* dropped where it was */
	if (!writable(dp.tvol)) {
		alert(dp.tvol == 0 ? "The Nugget disk can't be changed.\nUse the RAM disk or a floppy." :
		      "That disk is locked: nothing can be put on it.", "OK", NULL, NULL);
		return;
	}
	child_of(dp.tvol, dp.to, todir, dp.name);
	n = strlen(dp.to);
	if (dp.tvol == dp.fvol && !strncmp(dp.to, dp.from, strlen(dp.from)) &&
	    (dp.to[strlen(dp.from)] == '/' || dp.to[strlen(dp.from)] == ':')) {
		alert("A folder can't go inside itself.", "OK", NULL, NULL);
		return;
	}
	(void)n;
	if (is_mac(dp.tvol)) {
#ifdef MACDISK
		loc_of(dp.tvol, dp.to, l);
		hfs_ask(there_mac, 0, "s", l, NULL);
#endif
		return;
	}
	there(lstat(dp.to, &st) == 0);
}

static void drag_up(void)
{
	int was = drag.moving;

	drag.active = 0;
	if (!was)
		return;
	outline(drag.lx, drag.ly, 32, 32);
	set_highlight(-1, 0, -1);
	do_drop();
}

#ifdef MACPLUS
/* ---- NuggetInstall: Nugget Linux onto blank floppies ---- */

/*
 * As the Plus desktop's NuggetInstall (desktop/nuginstall.c): it looks at
 * what's in each drive and says what to put where; with two drives a disk
 * is copied from one to the other, with one a part at a time, the disks
 * swapped (each swap checked: the disk copied is known by its first 4 KB,
 * and told from the new copy by its last 4 KB, which is written last).
 *
 * The floppy work is a helper's, fdcopy -s (fdcopy.c): looking at a disk,
 * the sums, and the copy, through its buffers, a dot a piece back to us.
 * We only ask the drives if there's a disk in (an ioctl: no waiting), so
 * the desktop goes on while it works. Cancel (or closing it) kills the
 * helper, which gives its memory back.
 *
 * Disks: disk 1 has the loader's header at 0xA00 (floppy/layout.h), disk 2
 * its own there.
 */
#define MACFD_STATUS	_IOR(2, 0x60, int)	/* bit 0: a disk in, bit 1: locked */
#define NI_W	420
#define NI_H	296
#define NBW	104
#define NBH	22
#define NBY	(NI_H - 36)
#define NDY	166			/* the drives' pictures */
#define NDW	172
#define NDH	42
#define NPY	(NDY + NDH + 22)	/* the progress bar */
#define NCH	200			/* a disk: 800 KB in 4 KB pieces */
#define MINBUF	8			/* the least to copy with, one drive */
#define MINBUF2	3			/* ...two drives */
#define RESERVE	8
#define FACT_SECS 15

enum { D_EMPTY, D_D1, D_D2, D_BLANK, D_MAC, D_OTHER, D_COPY };
enum { NS_WELCOME, NS_NEED_SRC, NS_NEED_DST, NS_CONFIRM, NS_COPY, NS_AGAIN_SRC,
       NS_AGAIN_DST, NS_DONE, NS_FAILED, NS_NODRIVE, NS_LOOK };

static const char *const facts[] = {
	"The chicken nugget was developed in the 1950s by Robert C. Baker.",
	"Most nuggets are made of chicken, but this one is made of Linux.",
	"Chicken nuggets were originally called \"Chicken Crispies\".",
	"Perdue Farms trademarked dinosaur-shaped nuggets in 1991.",
	"Chicken nuggets typically contain 40 to 50 calories per piece.",
	"Chicken nuggets were first developed in a Cornell University lab in 1963.",
	"McDonald's released their popular nuggets in the US in 1983.",
};
#define NFACTS	(int)(sizeof(facts) / sizeof(facts[0]))

struct ni {
	struct drv {
		int dev, fd, kind, locked, has2, erase_ok, same;
		char id[9], name[28];
	} dr[2];
	int ndrv, st, held, blink, step, ndisks, want, src, dst;
	char setid[9];
	int parts, part, pa, pb, writing, done_ops;
	long srcsum, dstsum;
	int fact;
	long long fact_at, poll_at;
	char head[64], body[480], note[120];
	const char *blab[3];
	int cy;				/* the welcome's choice: its y */
	/* the helper: its pid, its pipes, the answer it's working on */
	pid_t hpid;
	int hin, hout, rn;
	char rbuf[96];
	void (*k)(const char *ans);
	int look;			/* the drive being looked at (i) */
};

static struct win *ni_win;
static struct ni *N;


static const char *dname(int i)
{
	return N->dr[i].dev ? "external drive" : "internal drive";
}

static const char *what(int k)
{
	if ((N->ndisks ? N->ndisks : N->want) == 1)
		return "the Nugget Linux Single Disk";
	return k == 1 ? "Nugget Linux Disk 1" : "Nugget Linux Disk 2";
}

static const char *contents(int i)
{
	static char s[34];
	struct drv *d = &N->dr[i];

	switch (d->kind) {
	case D_EMPTY:
		return "empty";
	case D_D1:
		return d->has2 ? "Nugget Linux Disk 1" : "Nugget Linux Single Disk";
	case D_D2:
		return "Nugget Linux Disk 2";
	case D_COPY:
		if ((N->ndisks ? N->ndisks : N->want) == 1)
			return "Nugget Linux Single Disk";
		return N->step == 1 ? "Nugget Linux Disk 1" : "Nugget Linux Disk 2";
	case D_MAC:
		SET(s, "\"", d->name, "\"");
		return s;
	case D_BLANK:
		return d->locked ? "Locked disk" : "Blank disk";
	}
	return d->locked ? "Locked disk" : "A disk";
}

static int wants_disk(int i)
{
	if (N->dr[i].kind != D_EMPTY)
		return 0;
	switch (N->st) {
	case NS_NEED_SRC:
	case NS_AGAIN_SRC:
	case NS_AGAIN_DST:
		return 1;
	case NS_NEED_DST:
		return N->ndrv == 1 || i == N->dst;
	}
	return 0;
}

static int box_x(int i)
{
	return N->ndrv == 1 ? (NI_W - NDW) / 2 : i == 0 ? NI_W / 2 - NDW - 22 : NI_W / 2 + 22;
}

static int nbx(int i)
{
	return NI_W - 20 - NBW - (i == 1 ? 0 : i == 0 ? NBW + 14 : 2 * (NBW + 14));
}

/* s, broken into lines at spaces to fit w ('\n' a new line): the y after */
static int wrap(int x, int y, int w, const char *s, int draw)
{
	while (*s) {
		int n = 0, fit = 0;

		while (s[n] && s[n] != '\n') {
			while (s[n] && s[n] != ' ' && s[n] != '\n')
				n++;
			if (text_w(s, n) > w && fit)
				break;
			fit = n;
			if (s[n] == ' ')
				n++;
		}
		if (!fit || s[fit] == '\n' || !s[fit])
			fit = n;
		if (draw)
			text_n(x, y, s, fit, BLACK);
		y += font_h + 1;
		s += fit;
		while (*s == ' ')
			s++;
		if (*s == '\n') {
			s++;
			y += 4;
		}
	}
	return y;
}

/* a circle of radius r at cx, cy: its outline, or filled */
static void circle(int cx, int cy, int r, int filled)
{
	int x, y;

	for (y = -r; y <= r; y++)
		for (x = -r; x <= r; x++) {
			int d = x * x + y * y;

			if (filled ? d <= r * r + 1 : d <= r * r + r && d > r * r - r)
				fill(cx + x, cy + y, cx + x + 1, cy + y + 1, BLACK);
		}
}

static const char *const choice[2] = { "Two-disk set (desktop)", "Single disk (shell only)" };

static int choice_x(int c)
{
	return c ? 16 + 16 + str_w(choice[0]) + 28 : 16;
}

static int prog_on(void)
{
	return N->st == NS_COPY || N->st == NS_AGAIN_SRC || N->st == NS_AGAIN_DST ||
	       ((N->st == NS_NEED_DST || N->st == NS_CONFIRM) && N->ndrv == 1 && N->done_ops);
}

/* the welcome's text, when it's long, where the drives go */
static int ni_wfull(void)
{
	int y;

	if (N->st != NS_WELCOME)
		return 0;
	y = wrap(16, 22 + font_h, NI_W - 32, N->body, 0);
	if (N->note[0])
		y = wrap(16, y + 4, NI_W - 32, N->note, 0);
	return y + 6 + font_h + 2 > NDY - 18;
}

static void ni_draw(struct win *w, struct rect r)
{
	int ox = w->x, oy = w->y, y, i, c, full = ni_wfull();

	fill(r.x0, r.y0, r.x1, r.y1, WHITE);
	/* the heading (bold: twice), a line, what to do, a note */
	text(ox + 16, oy + 12, N->head, BLACK);
	text(ox + 17, oy + 12, N->head, BLACK);
	fill(ox + 16, oy + 14 + font_h, ox + NI_W - 15, oy + 15 + font_h, BLACK);
	y = wrap(ox + 16, oy + 22 + font_h, NI_W - 32, N->body, 1);
	if (N->note[0])
		y = wrap(ox + 16, y + 4, NI_W - 32, N->note, 1);
	if (N->st == NS_WELCOME) {
		N->cy = y + 6 - oy;
		for (c = 0; c < 2; c++) {
			int x = ox + choice_x(c);

			circle(x + 5, y + 6 + 6, 5, 0);
			if ((c ? 1 : 2) == N->want)
				circle(x + 5, y + 6 + 6, 2, 1);
			text(x + 16, y + 6, choice[c], BLACK);
		}
		y += 6 + font_h + 2;
	}
	/* a Nugget Fact, if there's room above the drives */
	if (N->fact >= 0 && !full) {
		int bh = 3 * (font_h + 1), fy = oy + NDY - 30 - bh;

		if (fy < y + 8)
			fy = y + 8;
		if (fy + bh <= oy + NDY - 18) {
			text(ox + 16, fy, "Nugget Fact:", BLACK);
			text(ox + 17, fy, "Nugget Fact:", BLACK);
			wrap(ox + 16, fy + font_h + 1, NI_W - 32, facts[N->fact], 1);
		}
	}
	/* the drives: a box, its slot (a disk's edge in it), what's in it */
	for (i = 0; i < N->ndrv && !full; i++) {
		int x = ox + box_x(i), dy = oy + NDY, cx = x + NDW / 2, j;
		const char *cs = contents(i), *lab = N->dr[i].dev ? "External drive" : "Internal drive";

		rect(x, dy, NDW, NDH, BLACK);
		if (wants_disk(i)) {
			rect(x - 1, dy - 1, NDW + 2, NDH + 2, BLACK);
			rect(x - 2, dy - 2, NDW + 4, NDH + 4, BLACK);
			if (!N->blink) {	/* an arrow at it, blinking */
				fill(cx - 2, dy - 16, cx + 3, dy - 11, BLACK);
				for (j = 0; j < 7; j++)
					fill(cx - 7 + j, dy - 11 + j, cx + 8 - j, dy - 10 + j, BLACK);
			}
		}
		fill(cx - 40, dy + 9, cx + 41, dy + 14, BLACK);
		if (N->dr[i].kind != D_EMPTY)
			fill(cx - 36, dy + 10, cx + 37, dy + 13, WHITE);
		text(cx - str_w(cs) / 2, dy + 20, cs, BLACK);
		text(cx - str_w(lab) / 2, dy + NDH + 3, lab, BLACK);
	}
	/* from the drive copied to the one copied onto */
	if (N->ndrv == 2 && !full && N->st == NS_COPY) {
		int x0 = ox + box_x(0) + NDW + 4, x1 = ox + box_x(1) - 4, fy = oy + NDY + NDH / 2, j;

		fill(x0 + 2, fy - 1, x1 - 1, fy + 1, BLACK);
		for (j = 0; j < 6; j++)
			if (N->src == 0)
				fill(x1 - 2 - j, fy - j, x1 - 1 - j, fy + j, BLACK);
			else
				fill(x0 + 2 + j, fy - j, x0 + 3 + j, fy + j, BLACK);
	}
	if (prog_on()) {
		int pw = NI_W - 48;

		rect(ox + 24, oy + NPY, pw, 12, BLACK);
		fill(ox + 26, oy + NPY + 2, ox + 26 + (pw - 4) * N->done_ops / (2 * NCH), oy + NPY + 10, BLACK);
	}
	/* the buttons: [1] the default (heavier), [0] left of it, [2] left of that */
	for (i = 0; i < 3; i++) {
		int x = ox + nbx(i), by = oy + NBY;

		if (!N->blab[i])
			continue;
		fill(x, by, x + NBW, by + NBH, i == N->held ? BLACK : WHITE);
		rect(x, by, NBW, NBH, BLACK);
		if (i == 1) {
			rect(x - 2, by - 2, NBW + 4, NBH + 4, BLACK);
			rect(x - 3, by - 3, NBW + 6, NBH + 6, BLACK);
		}
		text(x + (NBW - str_w(N->blab[i])) / 2, by + (NBH - font_h) / 2, N->blab[i],
		     i == N->held ? WHITE : BLACK);
	}
}

/*
 * What was last drawn, a sum of each part: only what's changed is drawn
 * again (all of it, each time, made the window flash).
 */
static unsigned long sum_str(unsigned long h, const char *t)
{
	while (t && *t)
		h = (h ^ (u8)*t++) * 16777619UL;
	return h * 31 + 7;
}

static unsigned long ni_sum[8];		/* text, drives 2, flow, progress, buttons 3 */
static int ni_full_was = -1;

static void ni_part(int k, unsigned long v, struct rect r)
{
	if (ni_sum[k] == v)
		return;
	ni_sum[k] = v;
	repaint(r_and(R(ni_win->x + r.x0, ni_win->y + r.y0, ni_win->x + r.x1, ni_win->y + r.y1),
		      w_content(ni_win)));
}

static void ni_show(void)
{
	int i, full;

	if (quiet() || ni_win->tile)
		return;
	full = ni_wfull();
	if (full != ni_full_was) {		/* (the drives in, or out): all */
		ni_full_was = full;
		memset(ni_sum, 0, sizeof(ni_sum));
		repaint(w_content(ni_win));
	}
	ni_part(0, sum_str(sum_str(sum_str(2166136261UL, N->head), N->body), N->note) * 31 +
		(N->st == NS_WELCOME ? N->want : 0) * 7 + N->fact + 1,
		R(0, 0, NI_W, full ? NBY - 8 : NDY - 18));
	for (i = 0; i < N->ndrv && !full; i++)
		ni_part(1 + i, sum_str(N->dr[i].kind * 3 + wants_disk(i) + 1, contents(i)),
			R(box_x(i) - 8, NDY - 18, box_x(i) + NDW + 8, NDY + NDH + 5 + font_h));
	if (N->ndrv == 2 && !full)
		ni_part(3, (N->st == NS_COPY) * 5 + N->src + 1,
			R(box_x(0) + NDW + 8, NDY, box_x(1) - 8, NDY + NDH));
	ni_part(4, prog_on() * 1000 + N->done_ops + 1, R(24, NPY, NI_W - 24, NPY + 12));
	for (i = 0; i < 3; i++)
		ni_part(5 + i, sum_str(i == N->held ? 2 : 1, N->blab[i]),
			R(nbx(i) - 3, NBY - 3, nbx(i) + NBW + 3, NBY + NBH + 3));
}

static void ni_show(void);

static void ni_show_progress(void)
{
	ni_show();
}

static void buttons(const char *left, const char *right)
{
	N->blab[0] = left;
	N->blab[1] = right;
	N->blab[2] = NULL;
	N->held = -1;
}

static int free_pages(void)
{
	char *p = strstr(slurp("/proc/meminfo"), "MemFree:");

	if (!p)
		return 0;
	p += 8;
	return pnum(&p) / 4;
}

/* --- the helper --- */

static void helper(const char *cmd, void (*k)(const char *ans))
{
	N->k = k;
	N->rn = 0;
	write(N->hin, cmd, strlen(cmd));
	write(N->hin, "\n", 1);
}

/* a command: its letter, a drive, numbers */
static void hcmd(char c, int d, int a, int b, int l, int nargs, void (*k)(const char *))
{
	char s[40], *p = s;

	*p++ = c;
	*p++ = ' ';
	p = put_num(p, d, 0);
	if (nargs > 0)
		*p++ = ' ', p = put_num(p, a, 0);
	if (nargs > 1)
		*p++ = ' ', p = put_num(p, b, 0);
	if (nargs > 2)
		*p++ = ' ', p = put_num(p, l, 0);
	helper(s, k);
}

static long ans_num(const char *a)
{
	long v = 0;
	int neg = 0;

	a += 2;
	if (*a == '-')
		neg = 1, a++;
	while (*a >= '0' && *a <= '9')
		v = v * 10 + *a++ - '0';
	return neg ? -v : v;
}

/* what the helper's said: dots (a piece each), and an answer line */
static void ni_helper_read(void)
{
	char b[64];
	int n = read(N->hout, b, sizeof(b)), i;

	if (n <= 0) {			/* gone (killed?): nothing more from it */
		fd_unwatch(N->hout);
		close(N->hout);
		N->hout = -1;
		return;
	}
	for (i = 0; i < n; i++) {
		if (b[i] == '.' && N->rn == 0) {
			N->done_ops++;
			if (N->done_ops % 4 == 0)
				ni_show_progress();
			continue;
		}
		if (b[i] != '\n') {
			if (N->rn < (int)sizeof(N->rbuf) - 1)
				N->rbuf[N->rn++] = b[i];
			continue;
		}
		N->rbuf[N->rn] = 0;
		N->rn = 0;
		if (N->k) {
			void (*k)(const char *) = N->k;

			N->k = NULL;
			k(N->rbuf);
		}
	}
}

/* --- the drives --- */

static int disk_in(int i)
{
	int s = 0;

	if (ioctl(N->dr[i].fd, MACFD_STATUS, &s) < 0)
		return 0;
	N->dr[i].locked = (s & 2) != 0;
	return s & 1;
}

static void ni_eject(int i)
{
	ioctl(N->dr[i].fd, FDEJECT, 0);
	N->dr[i].kind = D_EMPTY;
	N->dr[i].erase_ok = 0;
}

static int nempty(void)
{
	int i, n = 0;

	for (i = 0; i < N->ndrv; i++)
		n += N->dr[i].kind == D_EMPTY;
	return n;
}

static int ours(int i)
{
	return (N->dr[i].kind == D_D1 || N->dr[i].kind == D_D2) && N->ndisks &&
	       !strcmp(N->dr[i].id, N->setid);
}

static int is_src(int i)
{
	if (N->step == 1)
		return N->dr[i].kind == D_D1 && (N->dr[i].has2 ? 2 : 1) == N->want;
	return N->dr[i].kind == D_D2 && ours(i);
}

static int could_target(int i)
{
	switch (N->dr[i].kind) {
	case D_BLANK:
	case D_MAC:
	case D_OTHER:
		return 1;
	case D_D1:
	case D_D2:
		return N->ndisks && !ours(i);
	}
	return 0;
}

static const char *where(void)
{
	static char s[32];
	int i;

	if (N->ndrv == 1)
		return "the drive";
	if (nempty() == 2)
		return "either drive";
	for (i = 0; i < N->ndrv; i++)
		if (N->dr[i].kind == D_EMPTY)
			break;
	SET(s, "the ", dname(i < N->ndrv ? i : 0));
	return s;
}

/* why drive i's disk isn't wanted where it is, into note; then it's ejected */
static void out(int i, int as_src)
{
	struct drv *d = &N->dr[i];

	if (d->kind == D_COPY)
		SET(N->note, "The new disk is out: label it \"", what(N->step), "\".");
	else if (as_src && d->kind == D_D1 && N->step == 1 && (d->has2 ? 2 : 1) != N->want)
		SET(N->note, d->has2 ? "That's Nugget Linux Disk 1 of the two-disk set, but the "
		    "single disk was chosen." : "That's the single disk, but the two-disk set was chosen.");
	else if (d->kind == D_D2 && N->step == 1)
		SET(N->note, "Nugget Linux Disk 2 is out for now: it's copied after Disk 1.");
	else if (d->kind == D_D1 && N->step == 2 && ours(i))
		SET(N->note, "That's Nugget Linux Disk 1, which is done. Disk 2 is next.");
	else if (!as_src && ours(i))
		SET(N->note, "That's Nugget Linux Disk ", d->kind == D_D1 ? "1" : "2",
		    " of this set: it can't be written on.");
	else if (!as_src && d->locked)
		SET(N->note, "That disk is locked. Slide its tab to unlock it, or use another disk.");
	else if (d->kind == D_D1 || d->kind == D_D2)
		SET(N->note, "That disk is from a different Nugget Linux.");
	else if (as_src && N->ndrv == 2)
		SET(N->note, "The disk in the ", dname(i), " is out, to make room.");
	else
		SET(N->note, "That isn't ", what(N->step), ".");
	ni_eject(i);
}

static void fail(const char *h, const char *b);
static void welcome(void);
static void start_copy(void);
static void begin_read(void);
static void begin_write(void);

/* drive t as the one to write on: 0 it's ready, else waiting */
static int target_ok(int t)
{
	struct drv *d = &N->dr[t];

	if (d->kind == D_EMPTY || (N->ndrv == 1 && is_src(t)) || !could_target(t) || d->locked) {
		if (d->kind != D_EMPTY) {
			if (N->ndrv == 1 && is_src(t)) {
				SET(N->note, "That's the disk being copied. Put in a blank disk now.");
				ni_eject(t);
			} else
				out(t, 0);
		}
		N->st = NS_NEED_DST;
		N->dst = t;
		SET(N->head, "Insert a blank disk");
		SET(N->body, "Put a blank 800K disk in the ", N->ndrv == 1 ? "drive" : dname(t), ": ",
		    what(N->step), " goes onto it. Everything on it will be erased.");
		buttons(NULL, "Cancel");
		return 1;
	}
	if (d->kind != D_BLANK && !d->erase_ok) {
		N->st = NS_CONFIRM;
		N->dst = t;
		SET(N->head, "Erase this disk?");
		if (d->kind == D_MAC)
			SET(N->body, "The disk in the ", dname(t), " is the Mac disk \"", d->name,
			    "\". Everything on it will be erased, to put ", what(N->step), " on it.");
		else if (d->kind == D_OTHER)
			SET(N->body, "The disk in the ", dname(t), " has something on it. It will be "
			    "erased, to put ", what(N->step), " on it.");
		else
			SET(N->body, "The disk in the ", dname(t), " has a different Nugget Linux on "
			    "it. It will be erased, to put ", what(N->step), " on it.");
		buttons("Eject", "Install");
		return 1;
	}
	N->dst = t;
	return 0;
}

/* what's next, from what's in the drives */
static void plan(void)
{
	int i, s = -1;

	for (i = 0; i < N->ndrv; i++)
		if (is_src(i))
			s = i;
	if (s < 0) {
		if (!nempty()) {
			int e = N->ndrv - 1;

			for (i = N->ndrv - 1; i >= 0; i--)
				if (!could_target(i))
					e = i;
			out(e, 1);
		} else if (N->ndrv == 2)
			for (i = 0; i < N->ndrv; i++)
				if (N->dr[i].kind != D_EMPTY && !could_target(i))
					out(i, 1);
		N->st = NS_NEED_SRC;
		SET(N->head, "Insert ", what(N->step));
		if (N->step == 1 && N->want == 1)
			SET(N->body, "Put the single Nugget Linux disk (the shell, on one disk) in ",
			    where(), ".");
		else if (N->step == 1)
			SET(N->body, "Put ", what(1), " in ", where(), ". It's the disk that starts "
			    "Nugget Linux.");
		else
			SET(N->body, "Put Nugget Linux Disk 2 in ", where(), ".");
		buttons(NULL, "Cancel");
		return;
	}
	N->src = s;
	if (N->step == 1) {
		strcpy(N->setid, N->dr[s].id);
		N->ndisks = N->dr[s].has2 ? 2 : 1;
		SET(N->head, "Insert ", what(N->step));
	}
	if (N->ndrv == 1 || !target_ok(1 - s))
		start_copy();
}

/* --- the copy --- */

static void copy_text(void)
{
	char pt[32] = "", a[8], b[8];

	if (N->parts > 1) {
		put_num(a, N->part, 0);
		put_num(b, N->parts, 0);
		SET(pt, " (part ", a, " of ", b, ")");
	}
	SET(N->head, "Copying ", what(N->step));
	if (N->writing)
		SET(N->body, "Writing the new disk", pt, "...");
	else
		SET(N->body, "Reading ", what(N->step), pt, "...");
	if (N->ndrv == 1)
		ADD(N->body, "\nLeave the disk in till NuggetInstall asks for the other one.");
	buttons(NULL, "Cancel");
}

static void read_done(const char *a);
static void write_done(const char *a);

static void begin_read(void)
{
	N->pa = NCH * (N->part - 1) / N->parts;
	N->pb = NCH * N->part / N->parts;
	N->writing = 0;
	N->st = NS_COPY;
	copy_text();
	ni_show();
	hcmd('r', N->dr[N->src].dev, N->pa, N->pb, 0, 2, read_done);
}

static void begin_write(void)
{
	N->writing = 1;
	N->dr[N->dst].kind = D_COPY;
	N->st = NS_COPY;
	copy_text();
	ni_show();
	hcmd('w', N->dr[N->dst].dev, N->pa, N->pb, N->part == N->parts, 3, write_done);
}

static void got_srcsum(const char *a)
{
	N->srcsum = ans_num(a);
	N->note[0] = 0;
	begin_read();
}

static void got_bufs(const char *a)
{
	long n = ans_num(a);

	if (!n) {
		fail("Not enough memory", "There isn't enough free memory to copy the disk. "
		     "Close some programs and try again, or close the desktop and copy from the "
		     "text screen (the desktop starts again afterwards).");
		N->blab[2] = "Quit";
		N->blab[0] = "Close Desktop";
		ni_show();
		return;
	}
	N->parts = (NCH + n - 1) / n;
	N->part = 1;
	N->done_ops = 0;
	if (N->ndrv == 1 && N->parts > 1) {
		SET(N->note, "Looking at the end of the disk...");
		ni_show();
		hcmd('s', N->dr[N->src].dev, NCH - 1, 0, 0, 1, got_srcsum);
		return;
	}
	begin_read();
}

static void got_first(const char *a)
{
	if (ans_num(a) < 0) {
		fail("The disk can't be read", NULL);
		return;
	}
	hcmd('a', N->ndrv == 2 ? MINBUF2 : MINBUF, 0, 0, 0, 0, got_bufs);
}

static void start_copy(void)
{
	N->note[0] = 0;
	N->writing = 0;
	N->st = NS_LOOK;
	SET(N->head, "Copying ", what(N->step));
	SET(N->body, "Getting ready...");
	buttons(NULL, "Cancel");
	ni_show();
	hcmd('f', N->dr[N->src].dev, 0, 0, 0, 0, got_first);
}

static void disk_done(void)
{
	if (N->ndrv == 2)
		ni_eject(N->src);
	ni_eject(N->dst);
	if (N->step < N->ndisks) {
		N->step++;
		plan();
		SET(N->note, "Disk 1 is done: label the new disk \"Nugget Linux Disk 1\".");
		if (N->st == NS_NEED_SRC && N->ndrv == 2 && nempty() == 2)
			SET(N->body, "Put Nugget Linux Disk 2 in either drive, and another blank "
			    "disk in the other.");
		return;
	}
	N->st = NS_DONE;
	SET(N->head, "Nugget Linux is installed");
	if (N->ndisks == 2)
		SET(N->body, "The new set is ready. Label the disks \"Nugget Linux Disk 1\" and "
		    "\"Nugget Linux Disk 2\". To start it, put Disk 1 in the internal drive and "
		    "turn the Mac on; it asks for Disk 2.");
	else
		SET(N->body, "The new disk is ready: label it \"Nugget Linux\". To start it, put "
		    "it in the internal drive and turn the Mac on.");
	N->note[0] = 0;
	buttons("Quit", "Make Another");
}

static void read_done(const char *a)
{
	if (ans_num(a) < 0) {
		fail("The disk can't be read", NULL);
		return;
	}
	if (N->ndrv == 2) {
		begin_write();
		return;
	}
	ni_eject(N->src);
	if (N->part == 1) {
		target_ok(0);
		SET(N->head, "Now insert a blank disk");
	} else {
		N->st = NS_AGAIN_DST;
		SET(N->head, "Insert the new disk again");
		SET(N->body, "Put the disk you're installing on (the new disk) back in the drive.");
		buttons(NULL, "Cancel");
	}
	ni_show();
}

static void write_done(const char *a)
{
	if (ans_num(a) < 0) {
		fail("The new disk can't be written", NULL);
		return;
	}
	if (N->part < N->parts) {
		N->part++;
		if (N->ndrv == 2) {
			begin_read();
			return;
		}
		ni_eject(N->dst);
		N->st = NS_AGAIN_SRC;
		SET(N->head, "Insert ", what(N->step), " again");
		SET(N->body, "Put ", what(N->step), " (the disk being copied) back in the drive.");
		buttons(NULL, "Cancel");
		ni_show();
		return;
	}
	N->dr[N->dst].kind = D_COPY;
	disk_done();
	ni_show();
}

static void got_dstsum(const char *a)
{
	N->dstsum = ans_num(a);
	N->note[0] = 0;
	begin_write();
}

/* the target, accepted: with one drive, its last piece first (to know it
 * from the disk copied when it comes back) */
static void target_ready(void)
{
	if (N->ndrv == 1) {
		if (N->parts > 1) {
			SET(N->note, "Looking at the new disk...");
			ni_show();
			hcmd('s', N->dr[N->dst].dev, NCH - 1, 0, 0, 1, got_dstsum);
			return;
		}
		begin_write();
	} else
		start_copy();
}

static void fail(const char *h, const char *b)
{
	N->st = NS_FAILED;
	SET(N->head, h);
	if (b)
		SET(N->body, b);
	else if (N->writing)
		SET(N->body, "Writing the new disk failed. If it's locked, unlock it (slide its "
		    "tab); otherwise try another disk.");
	else
		SET(N->body, what(N->step), " couldn't be read: it may be damaged, or dirty. "
		    "Try again, or copy it from another set.");
	N->note[0] = 0;
	N->done_ops = 0;
	buttons("Quit", "Try Again");
	ni_show();
}

/* --- disks coming in --- */

/* a disk put back (one drive, a swap): is it the one wanted? */
static void again_checked(int i, int same)
{
	if (same && N->st == NS_AGAIN_DST && N->dr[i].locked) {
		SET(N->note, "That disk is locked now. Unlock it (slide its tab), and put it in again.");
		same = 0;
	}
	if (!same) {
		ni_eject(i);
		ni_show();
		return;
	}
	N->note[0] = 0;
	if (N->st == NS_AGAIN_SRC)
		begin_read();
	else
		begin_write();
}

static void got_againsum(const char *a)
{
	long s = ans_num(a);
	int i = N->look;

	if (N->st == NS_AGAIN_SRC && s != N->srcsum) {
		SET(N->note, "That's the new disk. Put in ", what(N->step), ", the disk being copied.");
		again_checked(i, 0);
	} else if (N->st == NS_AGAIN_DST && s == N->srcsum) {
		SET(N->note, "That's ", what(N->step), ", the disk being copied. Put in the new disk.");
		again_checked(i, 0);
	} else
		again_checked(i, 1);
}

static void inserted(int i)
{
	switch (N->st) {
	case NS_NEED_SRC:
	case NS_NEED_DST:
		if (N->st == NS_NEED_DST && N->ndrv == 1) {
			if (!target_ok(i))
				target_ready();
			break;
		}
		N->note[0] = 0;
		plan();
		break;
	case NS_AGAIN_SRC:
	case NS_AGAIN_DST:
		/* the disk copied and the new one start the same; the new one's
		 * end isn't copied yet */
		if (N->dr[i].kind != D_EMPTY && N->dr[i].same && N->srcsum != N->dstsum) {
			N->look = i;
			hcmd('s', N->dr[i].dev, NCH - 1, 0, 0, 1, got_againsum);
			return;
		}
		if (!N->dr[i].same)
			SET(N->note, N->st == NS_AGAIN_SRC ? "That isn't " : "That isn't the disk "
			    "you're installing on.", N->st == NS_AGAIN_SRC ? what(N->step) : "",
			    N->st == NS_AGAIN_SRC ? "." : "");
		again_checked(i, N->dr[i].same);
		return;
	}
	ni_show();
}

/* the helper's look at a disk: "i K HAS2 ID SAME NAME" */
static void identified(const char *a)
{
	int i = N->look;
	struct drv *d = &N->dr[i];
	int st = N->st;

	d->kind = a[2] == '1' ? D_D1 : a[2] == '2' ? D_D2 : a[2] == 'm' ? D_MAC :
		  a[2] == 'x' ? D_OTHER : D_BLANK;
	d->erase_ok = 0;
	d->has2 = a[4] == '1';
	memcpy(d->id, a + 6, 8);
	d->id[8] = 0;
	d->same = a[15] == '1';
	strncpy(d->name, a + 17, sizeof(d->name) - 1);
	N->note[0] = 0;
	if (st == NS_WELCOME || st == NS_DONE || st == NS_FAILED || st == NS_CONFIRM) {
		if (st == NS_WELCOME && d->kind == D_D1) {
			N->want = d->has2 ? 2 : 1;
			welcome();
		}
		ni_show();
	} else
		inserted(i);
}

static void identify(int i)
{
	N->look = i;
	SET(N->note, "Looking at the disk in the ", dname(i), "...");
	ni_show();
	hcmd('i', N->dr[i].dev, 0, 0, 0, 0, identified);
}

/* now and then while waiting: disks in or out */
static void poll_drives(void)
{
	int i;

	if (N->k || N->hout < 0 || N->st == NS_NODRIVE)
		return;
	for (i = 0; i < N->ndrv; i++) {
		int in = disk_in(i);

		if (in && N->dr[i].kind == D_EMPTY) {
			identify(i);
			return;
		}
		if (!in && N->dr[i].kind != D_EMPTY) {
			N->dr[i].kind = D_EMPTY;
			N->dr[i].erase_ok = 0;
			if ((N->st == NS_NEED_SRC || N->st == NS_NEED_DST || N->st == NS_CONFIRM) &&
			    !(N->ndrv == 1 && N->done_ops))
				plan();
			ni_show();
		}
	}
}

static void welcome(void)
{
	int n = free_pages() - RESERVE, p;
	char k[8];

	N->st = NS_WELCOME;
	N->ndisks = 0;
	SET(N->head, "Welcome to NuggetInstall");
	SET(N->body, "NuggetInstall copies Nugget Linux onto blank 800K floppies (everything on "
	    "them is erased). You can do a single disk shell-only install, or a dual-disk "
	    "desktop set install.\n");
	if (N->ndrv == 2)
		ADD(N->body, "Each disk is copied from one drive to the other.");
	else {
		p = n >= MINBUF ? (NCH + n - 1) / n : 0;
		put_num(k, 2 * p - 1, 0);
		if (p == 1)
			ADD(N->body, "With one drive, you'll swap each disk for its new copy once.");
		else if (p && p <= 3)
			ADD(N->body, "With one drive, you'll swap disks about ", k, " times for each disk.");
		else {
			if (p)
				ADD(N->body, "With one drive and the desktop open, that's about ", k,
				    " swaps a disk. ");
			else
				ADD(N->body, "With one drive and the desktop open, there isn't memory "
				    "to copy through. ");
			ADD(N->body, "Close Desktop copies from the text screen instead, with far fewer.");
			N->note[0] = 0;
			buttons(p ? "Copy Here" : NULL, "Close Desktop");
			N->blab[2] = "Quit";
			return;
		}
	}
	N->note[0] = 0;
	buttons("Quit", "Begin");
}

/* Close Desktop: the shell's installer, then the desktop again */
static const char *after_quit;

static void ni_button(int b)
{
	const char *l = N->blab[b];

	if (!l)
		return;
	if (!strcmp(l, "Quit") || !strcmp(l, "Cancel")) {
		win_close(ni_win);
		return;
	}
	if (!strcmp(l, "Close Desktop")) {
		after_quit = "echo; nuggetinstall; echo 'Starting the desktop again...'; exec desktop";
		quit = 1;
	} else if (!strcmp(l, "Begin") || !strcmp(l, "Copy Here")) {
		N->step = 1;
		N->ndisks = 0;
		plan();
	} else if (!strcmp(l, "Make Another")) {
		N->step = 1;
		welcome();
	} else if (!strcmp(l, "Try Again")) {
		N->note[0] = 0;
		if (N->ndrv == 1)
			ni_eject(0);
		else if (N->writing)
			ni_eject(N->dst);
		plan();
	} else if (!strcmp(l, "Install")) {
		N->dr[N->dst].erase_ok = 1;
		if (N->ndrv == 1 && N->done_ops)
			target_ready();
		else
			plan();
	} else if (!strcmp(l, "Eject")) {
		ni_eject(N->dst);
		if (N->ndrv == 1 && N->done_ops)
			target_ok(N->dst);
		else
			plan();
	}
	ni_show();
}

static int ni_on_button(int x, int y)
{
	int i;

	for (i = 0; i < 3; i++)
		if (N->blab[i] && x >= nbx(i) && x < nbx(i) + NBW && y >= NBY && y < NBY + NBH)
			return i;
	return -1;
}

static void ni_click(struct win *w, int x, int y, int dbl)
{
	int c;

	if (N->st == NS_WELCOME && y >= N->cy - 2 && y <= N->cy + font_h + 2)
		for (c = 0; c < 2; c++)
			if (x >= choice_x(c) && x < choice_x(c) + 16 + str_w(choice[c])) {
				N->want = c ? 1 : 2;
				welcome();
				ni_show();
				return;
			}
	N->held = ni_on_button(x, y);
	if (N->held >= 0)
		ni_show();
}

static void ni_up(struct win *w, int x, int y)
{
	int b = N->held;

	if (b < 0)
		return;
	N->held = -1;
	ni_show();
	if (ni_on_button(x - w->x, y - w->y) == b)
		ni_button(b);
}

static void ni_key(struct win *w, const char *s, int n)
{
	if (n != 1)
		return;
	if (s[0] == '\r' || s[0] == '\n')
		ni_button(1);
	else if (s[0] == 033 || s[0] == 'Q' - '@' || s[0] == 'W' - '@')
		win_close(w);
}

static void ni_tick(struct win *w)
{
	long long t = now_ms();

	if (t - N->fact_at >= FACT_SECS * 1000) {
		int f;

		do
			f = rand() % NFACTS;
		while (f == N->fact);
		N->fact = f;
		N->fact_at = t;
		ni_show();
	}
	if (t - N->poll_at < 500)
		return;
	N->poll_at = t;
	N->blink = !N->blink;
	if (!quiet() && !w->tile) {
		int i;

		for (i = 0; i < N->ndrv; i++)
			if (wants_disk(i)) {
				int cx = w->x + box_x(i) + NDW / 2;

				repaint(R(cx - 8, w->y + NDY - 16, cx + 9, w->y + NDY - 4));
			}
	}
	poll_drives();
	ni_show();		/* (what changed while a menu was open, too) */
}

static void ni_close(struct win *w)
{
	int i;

	if (N->hpid > 0) {		/* (its buffers, its drives: given back) */
		kill(N->hpid, SIGKILL);
		waitpid(N->hpid, NULL, 0);
	}
	if (N->hin >= 0)
		close(N->hin);
	if (N->hout >= 0) {
		fd_unwatch(N->hout);
		close(N->hout);
	}
	for (i = 0; i < N->ndrv; i++)
		close(N->dr[i].fd);
	free(N);
	N = NULL;
	ni_win = NULL;
	release_drives();
}

static const struct win_ops ni_ops = { ni_draw, ni_key, ni_close, ni_click, ni_tick, NULL, ni_up };

static void nuginstall(void)
{
	static char dev[] = "/dev/fd0";
	struct win *w;
	int i, pin[2], pout[2];

	if (ni_win) {
		if (ni_win->tile)
			restore_tile(ni_win);
		else
			win_raise(ni_win);
		return;
	}
	hold_drives();
	N = calloc(1, sizeof(*N));
	w = new_win(NI_W, NI_H, "NuggetInstall", &ni_ops);
	if (!N || !w) {
		free(N);
		free(w);
		N = NULL;
		release_drives();
		return;
	}
	N->hin = N->hout = -1;
	N->fact = -1;
	N->held = -1;
	N->want = 2;
	N->step = 1;
	srand(time(NULL) ^ getpid());
	for (i = 0; i < 2; i++) {
		dev[7] = '0' + i;
		if (access(dev, F_OK))
			continue;
		N->dr[N->ndrv].dev = i;
		N->dr[N->ndrv].fd = open(dev, O_RDONLY | O_NONBLOCK);
		if (N->dr[N->ndrv].fd >= 0)
			N->ndrv++;
	}
	/* the helper, on two pipes */
	if (N->ndrv && pipe(pin) == 0) {
		if (pipe(pout) == 0) {
			N->hpid = vfork();
			if (N->hpid == 0) {
				dup2(pin[0], 0);
				dup2(pout[1], 1);
				close(pin[0]);
				close(pin[1]);
				close(pout[0]);
				close(pout[1]);
				execl("/bin/fdcopy", "fdcopy", "-s", (char *)0);
				_exit(127);
			}
			close(pout[1]);
			N->hout = pout[0];
			fcntl(N->hout, F_SETFD, FD_CLOEXEC);
			fd_watch(N->hout, ni_helper_read);
		}
		close(pin[0]);
		N->hin = pin[1];
		fcntl(N->hin, F_SETFD, FD_CLOEXEC);
	}
	if (!N->ndrv || N->hout < 0) {
		N->st = NS_NODRIVE;
		SET(N->head, "No floppy drives");
		SET(N->body, "NuggetInstall found no floppy drive to use.");
		buttons(NULL, "Quit");
	} else
		welcome();
	w->data = N;
	ni_win = w;
	ni_full_was = -1;
	w->x = ((SW - NI_W - 2) / 2 + 1 + 4) & ~7;
	w->y = MBH + (SH - MBH - NI_H - 22) / 2 + TOP;
	win_add(w);
}

#endif

#ifdef MACDISK
/* ---- Floppy Saver: format a floppy as a Mac disk, bad sectors set aside ---- */

/*
 * As the Plus desktop's FloppySaver (nxfiles.c, saver_app): the drive,
 * the disk's name and size, then Format (after an alert). The work is the
 * floppysaver command's (hfs/floppysaver.c, libhfs: on the set, not the
 * single disk), run as a helper with -m: it says how far it's got, a line
 * at a time, and we draw the bar for the 80 tracks.
 */
#define SV_W	330
#define SV_H	218
#define SV_X	84
#define SV_DRIVE_Y 52
#define SV_NAME_Y 76
#define SV_SIZE_Y 108
#define SV_STAT_Y 134
#define SV_BAR_Y 154
#define SV_BTN_Y (SV_H - 34)
#define SV_FMT_X (SV_W - 16 - 84)
#define SV_QUIT_X (SV_FMT_X - 14 - 84)

struct saver {
	int drive, sides, have[2], track, held;
	char name[28], msg[120], how[80];
	pid_t pid;			/* the helper, while it formats */
	int fd, rn, quit_after;
	char rbuf[128];
};

static struct win *sv_win;
static struct saver *SV;

static const u16 ring_bits[12] = { 0x0F00, 0x30C0, 0x4020, 0x4020, 0x8010, 0x8010,
	0x8010, 0x8010, 0x4020, 0x4020, 0x30C0, 0x0F00 };
static const u16 dot_bits[12] = { 0, 0, 0, 0x0F00, 0x1F80, 0x1F80, 0x1F80, 0x1F80,
	0x0F00, 0, 0, 0 };

/* a radio button: a ring, a dot in it when on (greyed: no such drive) */
static void radio(int x, int y, int on, const char *label, int en)
{
	fill(x, y, x + 90, y + 14, WHITE);
	blit(x, y + 1, 12, 12, ring_bits, P_SET);
	if (on)
		blit(x, y + 1, 12, 12, dot_bits, P_SET);
	text(x + 18, y + (14 - font_h) / 2, label, BLACK);
	if (!en)
		fill(x, y, x + 90, y + 14, DIM);
}

static void sv_button(int x0, int y0, int x, const char *t, int def)
{
	int held = SV->held == x;

	fill(x0 + x, y0 + SV_BTN_Y, x0 + x + 84, y0 + SV_BTN_Y + 20, held ? BLACK : WHITE);
	rect(x0 + x, y0 + SV_BTN_Y, 84, 20, BLACK);
	if (def) {
		rect(x0 + x - 2, y0 + SV_BTN_Y - 2, 88, 24, BLACK);
		rect(x0 + x - 3, y0 + SV_BTN_Y - 3, 90, 26, BLACK);
	}
	text(x0 + x + (84 - str_w(t)) / 2, y0 + SV_BTN_Y + (20 - font_h) / 2, t, held ? WHITE : BLACK);
}

static void sv_draw(struct win *w, struct rect r)
{
	int x0 = w->x, y0 = w->y, tw = str_w(SV->name), busy = SV->pid > 0, y, k, n;
	const char *m = SV->msg;

	fill(r.x0, r.y0, r.x1, r.y1, WHITE);
	text(x0 + 16, y0 + 10, "Formats a floppy, sets any bad sectors aside,", BLACK);
	text(x0 + 16, y0 + 10 + font_h + 2, "and makes it a Mac disk.", BLACK);
	text(x0 + 16, y0 + SV_DRIVE_Y + (14 - font_h) / 2, "Drive:", BLACK);
	text(x0 + 16, y0 + SV_NAME_Y + 3, "Name:", BLACK);
	text(x0 + 16, y0 + SV_SIZE_Y + (14 - font_h) / 2, "Size:", BLACK);
	radio(x0 + SV_X, y0 + SV_DRIVE_Y, SV->drive == 0, "Internal", SV->have[0]);
	radio(x0 + SV_X + 110, y0 + SV_DRIVE_Y, SV->drive == 1, "External", SV->have[1]);
	rect(x0 + SV_X, y0 + SV_NAME_Y, SV_W - SV_X - 16, 20, BLACK);
	text(x0 + SV_X + 4, y0 + SV_NAME_Y + 3, SV->name, BLACK);
	if (!busy)			/* the caret */
		fill(x0 + SV_X + 4 + tw, y0 + SV_NAME_Y + 3, x0 + SV_X + 5 + tw,
		     y0 + SV_NAME_Y + 3 + font_h, BLACK);
	radio(x0 + SV_X, y0 + SV_SIZE_Y, SV->sides == 2, "800K", 1);
	radio(x0 + SV_X + 110, y0 + SV_SIZE_Y, SV->sides == 1, "400K", 1);
	/* the message (two lines at most), then the bar or how it went */
	y = y0 + SV_STAT_Y;
	n = strlen(m);
	if (text_w(m, n) > SV_W - 32) {
		for (k = n; k > 0 && (m[k] != ' ' || text_w(m, k) > SV_W - 32); k--)
			;
		if (k > 0) {
			text_n(x0 + 16, y, m, k, BLACK);
			m += k + 1;
			y += font_h + 3;
		}
	}
	text(x0 + 16, y, m, BLACK);
	y += font_h + 3;
	if (SV->track >= 0) {
		rect(x0 + 16, y0 + SV_BAR_Y, SV_W - 32, 12, BLACK);
		fill(x0 + 18, y0 + SV_BAR_Y + 2, x0 + 18 + (SV_W - 36) * (SV->track + 1) / 80,
		     y0 + SV_BAR_Y + 10, BLACK);
	} else if (SV->how[0])
		text(x0 + 16, max(y, y0 + SV_BAR_Y), SV->how, BLACK);
	sv_button(x0, y0, SV_QUIT_X, "Quit", 0);
	sv_button(x0, y0, SV_FMT_X, "Format", 1);
}

/* the message and the bar only (each track: all of it was too slow) */
static void sv_status_area(void)
{
	if (quiet() || sv_win->tile)
		return;
	repaint(r_and(R(sv_win->x + 16, sv_win->y + SV_STAT_Y, sv_win->x + SV_W - 16,
			sv_win->y + SV_BTN_Y - 4), w_content(sv_win)));
}

static void sv_status(const char *m)
{
	strncpy(SV->msg, m, sizeof(SV->msg) - 1);
	SV->msg[sizeof(SV->msg) - 1] = 0;
	win_redraw(sv_win);
}

static void sv_done(void)
{
	close(SV->fd);
	fd_unwatch(SV->fd);
	SV->fd = -1;
	waitpid(SV->pid, NULL, 0);
	SV->pid = 0;
	SV->track = -1;
	if (SV->quit_after)
		win_close(sv_win);
	else
		win_redraw(sv_win);
}

/* a line from floppysaver -m */
static void sv_line(const char *l)
{
	char *p = (char *)l + 2, n[8];
	int v;

	switch (l[0]) {
	case 't':
		SV->track = pnum(&p);
		v = pnum(&p);
		put_num(n, SV->track + 1, 0);
		SET(SV->msg, "Formatting: track ", n, " of 80", v ? " (bad sectors found)" : "");
		sv_status_area();
		break;
	case 'm':
		SV->track = -1;
		sv_status("Making the Mac disk...");
		break;
	case 'h':
		strncpy(SV->how, p, sizeof(SV->how) - 1);
		break;
	case 'd':
		v = pnum(&p);
		put_num(n, v, 0);
		SET(SV->msg, "\"", SV->name, "\" is ready: ", SV->sides == 1 ? "400K" : "800K", ", ");
		if (v)
			ADD(SV->msg, n, v == 1 ? " bad sector set aside." : " bad sectors set aside.");
		else
			ADD(SV->msg, "no bad sectors.");
		break;
	case 'e':
		SET(SV->msg, p);
		break;
	}
}

static void sv_read(void)
{
	char b[64];
	int n = read(SV->fd, b, sizeof(b)), i;

	if (n <= 0) {			/* it's finished */
		sv_done();
		return;
	}
	for (i = 0; i < n; i++) {
		if (b[i] != '\n') {
			if (SV->rn < (int)sizeof(SV->rbuf) - 1)
				SV->rbuf[SV->rn++] = b[i];
			continue;
		}
		SV->rbuf[SV->rn] = 0;
		SV->rn = 0;
		sv_line(SV->rbuf);
	}
}

static int sv_disk_in(void)
{
	char dev[] = "/dev/fd0";
	int fd, st = 0;

	dev[7] = '0' + SV->drive;
	fd = open(dev, O_RDONLY | O_NONBLOCK);
	if (fd >= 0) {
		ioctl(fd, MACFD_STATUS, &st);
		close(fd);
	}
	return st & 1;
}

static void sv_erase_ok(int yes)
{
	int p[2];
	char d[2] = { '0', 0 };

	if (!SV)
		return;
	if (!yes) {
		sv_status("");
		return;
	}
	if (pipe(p) < 0)
		return;
	d[0] = '0' + SV->drive;
	SV->how[0] = 0;
	SV->rn = 0;
	SV->pid = vfork();
	if (SV->pid == 0) {
		dup2(p[1], 1);
		dup2(p[1], 2);
		close(p[0]);
		close(p[1]);
		execl("/bin/floppysaver", "floppysaver", "-m", SV->sides == 1 ? "-4" : "-8", "-n",
		      SV->name, d, (char *)0);
		_exit(127);
	}
	close(p[1]);
	if (SV->pid < 0) {
		close(p[0]);
		SV->pid = 0;
		return;
	}
	SV->fd = p[0];
	fcntl(SV->fd, F_SETFD, FD_CLOEXEC);
	fd_watch(SV->fd, sv_read);
	SV->track = 0;
	sv_status("Formatting...");
}

static void sv_format(void)
{
	int n = strlen(SV->name);

	if (SV->pid > 0)
		return;
	if (!n || n > 27 || strchr(SV->name, ':')) {
		sv_status("Give the disk a name (at most 27 characters).");
		return;
	}
	if (!sv_disk_in()) {
		sv_status(SV->drive ? "Insert a disk in the external drive." :
			  "Insert a disk in the internal drive.");
		return;
	}
	alert(SV->drive ? "Erase the disk in the external drive, and everything on it?" :
	      "Erase the disk in the internal drive, and everything on it?", "Cancel", "Erase",
	      sv_erase_ok);
}

static void sv_quit(struct win *w)
{
	if (SV->pid > 0) {		/* (when the disk's done) */
		SV->quit_after = 1;
		sv_status("Floppy Saver quits when the disk is done.");
		return;
	}
	win_close(w);
}

static void sv_click(struct win *w, int x, int y, int dbl)
{
	int k;

	if (SV->pid > 0) {
		if (y >= SV_BTN_Y && y < SV_BTN_Y + 20 && x >= SV_QUIT_X && x < SV_QUIT_X + 84)
			SV->held = SV_QUIT_X;
		win_redraw(w);
		return;
	}
	for (k = 0; k < 2; k++) {
		int rx = SV_X + 110 * k;

		if (x < rx || x >= rx + 90)
			continue;
		if (y >= SV_DRIVE_Y && y < SV_DRIVE_Y + 14 && SV->have[k])
			SV->drive = k;
		if (y >= SV_SIZE_Y && y < SV_SIZE_Y + 14)
			SV->sides = 2 - k;
	}
	if (y >= SV_BTN_Y && y < SV_BTN_Y + 20) {
		if (x >= SV_FMT_X && x < SV_FMT_X + 84)
			SV->held = SV_FMT_X;
		else if (x >= SV_QUIT_X && x < SV_QUIT_X + 84)
			SV->held = SV_QUIT_X;
	}
	win_redraw(w);
}

static void sv_up(struct win *w, int x, int y)
{
	int b = SV->held;

	if (!b)
		return;
	SV->held = 0;
	win_redraw(w);
	x -= w->x;
	y -= w->y;
	if (y >= SV_BTN_Y && y < SV_BTN_Y + 20 && x >= b && x < b + 84) {
		if (b == SV_FMT_X)
			sv_format();
		else
			sv_quit(w);
	}
}

static void sv_key(struct win *w, const char *s, int n)
{
	int k = strlen(SV->name);

	if (n != 1)
		return;
	if (s[0] == '\r' || s[0] == '\n')
		sv_format();
	else if (s[0] == 'Q' - '@' || s[0] == 'W' - '@')
		sv_quit(w);
	else if (SV->pid > 0)
		return;
	else if (s[0] == 8 || s[0] == 127) {
		if (k)
			SV->name[k - 1] = 0;
	} else if ((u8)s[0] >= 32 && s[0] < 127 && s[0] != ':' && k < 27) {
		SV->name[k] = s[0];
		SV->name[k + 1] = 0;
	}
	win_redraw(w);
}

static void sv_close(struct win *w)
{
	if (SV->pid > 0) {		/* (closed from the menu: let it finish) */
		fd_unwatch(SV->fd);
		close(SV->fd);
	}
	free(SV);
	SV = NULL;
	sv_win = NULL;
	release_drives();
}

static const struct win_ops sv_ops = { sv_draw, sv_key, sv_close, sv_click, NULL, NULL, sv_up };

static void floppysaver(void)
{
	struct win *w;
	int i;

	if (sv_win) {
		if (sv_win->tile)
			restore_tile(sv_win);
		else
			win_raise(sv_win);
		return;
	}
	hold_drives();
	SV = calloc(1, sizeof(*SV));
	w = new_win(SV_W, SV_H, "FloppySaver", &sv_ops);
	if (!SV || !w) {
		free(SV);
		free(w);
		SV = NULL;
		release_drives();
		return;
	}
	for (i = 0; i < 2; i++)
		SV->have[i] = !access(i ? "/dev/fd1" : "/dev/fd0", F_OK);
	SV->drive = SV->have[0] ? 0 : 1;
	SV->sides = 2;
	SV->track = -1;
	SV->fd = -1;
	strcpy(SV->name, "Untitled");
	w->data = SV;
	sv_win = w;
	place(w);
	win_add(w);
}

#endif

/* ---- the desktop's icons: a click, a double click ---- */

static void desk_click(int dbl)
{
	int i;

	for (i = 0; i < NDICONS; i++) {
		struct rect r = dicon_rect(i);
		int ix = DIX + (DIW - 32) / 2, cx = DIX + DIW / 2, lw;
		char l[16];

		if (!shown(i))
			continue;
		fit(l, dicons[i].name, DIW - 6);
		lw = str_w(l);

		/* the icon, or its label */
		if ((r_in(R(ix, r.y0, ix + 32, r.y0 + 33), mx, my)) ||
		    r_in(R(cx - lw / 2 - 2, r.y0 + 34, cx - lw / 2 + lw + 2, r.y0 + 35 + font_h), mx, my))
			break;
	}
	if (i == NDICONS)
		i = -1;
	if (dbl && i >= 0 && i == dsel) {
		if (dicons[i].path)
			folder_open(i, dicons[i].path, dicons[i].name);
#ifdef MACDISK
		else if (dicons[i].state == VS_HFS) {
			char root[40];

			strcpy(root, dicons[i].name);
			strcat(root, ":");
			folder_open(i, root, dicons[i].name);
		} else if (i == 2 || i == 3)
			initialize(i);
#endif
		return;
	}
	select_only(NULL, -1, i);
	if (is_mac(i))
		drag_start(NULL, 0, i);
}

/* ---- the menus ---- */

static struct rect menu_rect(void)
{
	return R(menu_x, MBH - 1, menu_x + menu_w, MBH - 1 + menu_h);
}

static int mitem_y(int i)
{
	int y = MBH - 1 + 2, k;

	for (k = 0; k < i; k++)
		y += mitem_h(&mitems[k]);
	return y;
}

static void draw_mitem(int i, int hot)
{
	struct mitem *m = &mitems[i];
	int y = mitem_y(i), x;

	if (!m->label[0]) {			/* a dotted separator */
		for (x = 1; x < menu_w - 3; x += 2)
			fill(menu_x + x, y + 3, menu_x + x + 1, y + 4, BLACK);
		return;
	}
	fill(menu_x + 1, y, menu_x + menu_w - 3, y + MITEM_H, hot ? BLACK : WHITE);
	text(menu_x + 14, y + (MITEM_H - font_h) / 2, m->label, hot ? WHITE : BLACK);
	if (!m->enabled)			/* greyed: half its pixels out */
		fill(menu_x + 1, y, menu_x + menu_w - 3, y + MITEM_H, DIM);
}

static void draw_menu(void)
{
	int i, x = menu_x, y = MBH - 1, w = menu_w, h = menu_h;
	struct rect old = clip;

	clip = R(0, 0, SW, SH);
	fill(x, y, x + w, y + h, WHITE);
	rect(x, y, w - 2, h - 2, BLACK);
	fill(x + w - 2, y + 2, x + w, y + h, BLACK);	/* the shadow */
	fill(x + 2, y + h - 2, x + w, y + h, BLACK);
	for (i = 0; i < menu_n; i++)
		draw_mitem(i, i == menu_hot);
	clip = old;
}

static void close_menu(void)
{
	struct rect b;
	int y;

	if (open_menu < 0)
		return;
	b = menu_rect();
	ptr_hide_r(R(0, 0, SW, b.y1));
	if (menu_under) {			/* put back what was under it */
		for (y = b.y0; y < b.y1 && y < SH; y++)
			memcpy(fb + y * STRIDE + under_bx, menu_under + (y - b.y0) * under_bw, under_bw);
		free(menu_under);
		menu_under = NULL;
	}
	clip = R(0, 0, SW, SH);
	draw_title(open_menu, 0);
	open_menu = menu_hot = -1;
	menu_tracking = menu_sticky = 0;
	if (!under_bw)
		repaint(b);
	under_bw = 0;
}

static void open_menu_n(int which)
{
	struct rect b;
	int i, w = 0, y;

	close_menu();
	build_menu(which);
	for (i = 0; i < menu_n; i++)
		w = max(w, str_w(mitems[i].label));
	menu_w = w + 28 + 2;
	menu_h = 2 + 2 + 2;
	for (i = 0; i < menu_n; i++)
		menu_h += mitem_h(&mitems[i]);
	menu_x = mtitle_x[which];
	if (menu_x + menu_w > SW)
		menu_x = SW - menu_w;
	open_menu = which;
	menu_hot = -1;
	b = menu_rect();
	ptr_hide_r(R(0, 0, SW, b.y1));
	/* what's under it kept (none: it's drawn again when it closes) */
	under_bx = b.x0 >> 3;
	under_bw = ((b.x1 + 7) >> 3) - under_bx;
	menu_under = malloc(under_bw * (b.y1 - b.y0));
	if (menu_under)
		for (y = b.y0; y < b.y1; y++)
			memcpy(menu_under + (y - b.y0) * under_bw, fb + y * STRIDE + under_bx, under_bw);
	else
		under_bw = 0;
	clip = R(0, 0, SW, SH);
	draw_title(which, 1);
	draw_menu();
}

static int mitem_at(int x, int y)
{
	int i;

	if (open_menu < 0 || x < menu_x + 1 || x >= menu_x + menu_w - 3)
		return -1;
	for (i = 0; i < menu_n; i++) {
		int iy = mitem_y(i);

		if (y >= iy && y < iy + mitem_h(&mitems[i]))
			return mitems[i].label[0] && mitems[i].enabled ? i : -1;
	}
	return -1;
}

static int mtitle_at(int x, int y)
{
	int i;

	if (y < 0 || y >= MBH)
		return -1;
	for (i = 0; i < NMENUS; i++)
		if (x >= mtitle_x[i] && x < mtitle_x[i] + mtitle_w[i])
			return i;
	return -1;
}

static void hfsd_stop(void);

static void restart_ok(int yes)
{
	if (yes)
		hfsd_stop(), kill(1, SIGTERM);	/* (as reboot: init's) */
}

static void shutdown_ok(int yes)
{
	if (yes)
		hfsd_stop(), kill(1, SIGUSR2);	/* (as poweroff) */
}

static void do_mitem(int i)
{
	struct mitem m = mitems[i];

	close_menu();
	switch (m.action) {
	case A_ABOUT:
		about();
		break;
	case A_RESTART:
		alert("Restart the " MACHINE "?", "Cancel", "Restart", restart_ok);
		break;
	case A_SHUTDOWN:
		alert("Shut down the " MACHINE "?", "Cancel", "Shut Down", shutdown_ok);
		break;
	case A_QUIT:
		quit = 1;
		break;
	case A_APP:
		apps[m.arg].run();
		break;
#ifdef MACDISK
	case A_EJECT:
		eject(m.arg);
		break;
	case A_INIT:
		initialize(m.arg);
		break;
#endif
	}
}

/* ---- the mouse ---- */

static int drag_dx, drag_dy, drag_x, drag_y;	/* the outline: where */
static int size_w, size_h;			/* sizing: the outline's size */
static struct win *closing;			/* its close box held */
static int click_dbl;

static struct rect closebox(struct win *w)
{
	struct rect o = w_outer(w);

	return R(o.x0 + 7, o.y0 + 3, o.x0 + 7 + 13, o.y0 + 3 + 13);
}

static void invert_closebox(struct win *w)
{
	struct rect o = w_outer(w), old = clip;

	ptr_hide_r(o);
	clip = R(0, 0, SW, SH);
	fill(o.x0 + 8, o.y0 + 6, o.x0 + 8 + 9, o.y0 + 6 + 9, INVERT);
	clip = old;
}

static struct rect grow_box(struct win *w)
{
	struct rect o = w_outer(w);

	return R(o.x1 - 1 - CXGROW, o.y1 - 1 - CYGROW, o.x1 - 1, o.y1 - 1);
}

/* a second click soon after one, at the same place, on the same thing */
static int double_click(void *on, int ms)
{
	static long long at;
	static int x, y;
	static void *in;
	long long t = now_ms();
	int dbl = t - at < ms && in == on && mx - x < 5 && x - mx < 5 && my - y < 5 && y - my < 5;

	at = dbl ? 0 : t;
	x = mx;
	y = my;
	in = on;
	return dbl;
}

static void mouse_down(void)
{
	struct win *m = modal();
	int i, t;

	t = mtitle_at(mx, my);
	if (!m && t >= 0) {
		if (open_menu == t && menu_sticky)
			close_menu();
		else
			open_menu_n(t);
		menu_tracking = 1;
		return;
	}
	if (open_menu >= 0) {
		if (r_in(menu_rect(), mx, my))
			menu_tracking = 1;
		else
			close_menu();		/* a click elsewhere: only that */
		return;
	}
	for (i = nwins - 1; i >= 0; i--) {
		struct win *w = wins[i];
		struct rect o = w_outer(w);

		if (w->tile || !r_in(o, mx, my))
			continue;
		if (m && w != m)
			return;			/* an alert waits */
		win_raise(w);
		if (w->flags & WF_PLAIN)
			return;
		if (r_in(w_content(w), mx, my)) {
			click_dbl = double_click(w, 600);
			if (w->ops->click)
				w->ops->click(w, mx - w->x, my - w->y, click_dbl);
			return;
		}
		if (r_in(closebox(w), mx, my)) {
			closing = w;
			invert_closebox(w);
			return;
		}
		if ((w->flags & WF_GROW) && r_in(grow_box(w), mx, my)) {
			sizing = w;
			drag_x = o.x0;
			drag_y = o.y0;
			size_w = o.x1 - o.x0;
			size_h = o.y1 - o.y0;
			drag_dx = mx;
			drag_dy = my;
			outline(drag_x, drag_y, size_w, size_h);
			return;
		}
		if (my < w->y) {			/* the caption */
			if (double_click(&w->title, 500)) {
				minimize(w);
				return;
			}
			if (w->flags & WF_NOMOVE)
				return;
			dragging = w;
			drag_dx = mx - o.x0;
			drag_dy = my - o.y0;
			drag_x = o.x0;
			drag_y = o.y0;
			outline(drag_x, drag_y, o.x1 - o.x0, o.y1 - o.y0);
		}
		return;
	}
	if (m)
		return;
	for (i = 0; i < nwins; i++)		/* a tile: held, inverted */
		if (wins[i]->tile && r_in(tile_rect(wins[i]->tile - 1), mx, my)) {
			tile_held = wins[i]->tile;
			repaint(tile_rect(tile_held - 1));
			return;
		}
	desk_click(double_click(NULL, 700));
}

static void mouse_moved(void)
{
	if (open_menu >= 0) {
		int t = mtitle_at(mx, my), it;

		if (t >= 0 && t != open_menu && menu_tracking) {
			open_menu_n(t);
			menu_tracking = 1;
			return;
		}
		if (!menu_tracking && !menu_sticky)
			return;
		it = mitem_at(mx, my);
		if (it != menu_hot) {
			struct rect old = clip;

			ptr_hide_r(menu_rect());
			clip = R(0, 0, SW, SH);
			if (menu_hot >= 0)
				draw_mitem(menu_hot, 0);
			menu_hot = it;
			if (it >= 0)
				draw_mitem(it, 1);
			clip = old;
		}
	} else if (dragging) {
		struct rect o = w_outer(dragging);
		int x = mx - drag_dx, y = max(MBH, my - drag_dy);

		if (x != drag_x || y != drag_y) {
			outline(drag_x, drag_y, o.x1 - o.x0, o.y1 - o.y0);
			drag_x = x;
			drag_y = y;
			outline(drag_x, drag_y, o.x1 - o.x0, o.y1 - o.y0);
		}
	} else if (drag.active) {
		drag_moved();
	} else if (sizing) {
		struct rect o = w_outer(sizing);
		int w = max(mx - o.x0, 1), h = max(my - o.y0, 1);

		if (w != size_w || h != size_h) {
			outline(drag_x, drag_y, size_w, size_h);
			size_w = w;
			size_h = h;
			outline(drag_x, drag_y, size_w, size_h);
		}
	}
}

static void mouse_up(void)
{
	int i;

	if (open_menu >= 0) {
		int it = mitem_at(mx, my);

		menu_tracking = 0;
		if (it >= 0)
			do_mitem(it);
		else if (mtitle_at(mx, my) == open_menu && !menu_sticky)
			menu_sticky = 1;	/* clicked: stays open for a click */
		else
			close_menu();
	} else if (dragging) {
		struct win *w = dragging;
		struct rect was = w_outer(w);

		outline(drag_x, drag_y, was.x1 - was.x0, was.y1 - was.y0);
		dragging = NULL;
		/* its content's left on a byte */
		drag_x = ((drag_x + 1 + 4) & ~7) - 1;
		if (drag_x != was.x0 || drag_y != was.y0) {
			w->x = drag_x + 1;
			w->y = drag_y + TOP;
			repaint(was);
			repaint(w_outer(w));
		} else
			repaint(was);
	} else if (sizing) {
		struct win *w = sizing;
		struct rect was = w_outer(w);
		int nw = w->w + (mx - drag_dx), nh = w->h + (my - drag_dy);

		outline(drag_x, drag_y, size_w, size_h);
		sizing = NULL;
		nw = max(nw, w->minw);
		nh = max(nh, w->minh);
		if (nw != w->w || nh != w->h) {
			w->w = nw;
			w->h = nh;
			if (w->ops->resized)
				w->ops->resized(w);
			repaint(was);
			repaint(w_outer(w));
		} else
			repaint(was);
	} else if (closing) {
		struct win *w = closing;

		closing = NULL;
		invert_closebox(w);
		if (r_in(closebox(w), mx, my)) {
			if (w->ops == &alert_ops)
				alert_finish(w, ((struct alert *)w->data)->b1 ? 1 : 0);
			else
				win_close(w);
		}
	} else if (drag.active) {
		drag_up();
	} else if (tile_held) {
		for (i = 0; i < nwins && wins[i]->tile != tile_held; i++)
			;
		tile_held = 0;
		if (i < nwins) {
			struct rect t = tile_rect(wins[i]->tile - 1);

			if (r_in(t, mx, my))
				restore_tile(wins[i]);
			else
				repaint(t);
		}
	} else if (front() && front()->ops->up && r_in(w_outer(front()), mx, my))
		front()->ops->up(front(), mx, my);
	else if (front() && front()->ops->up)
		front()->ops->up(front(), -1, -1);
}

static int button;

static void pointer_to(int x, int y, int b)
{
	if (x != mx || y != my) {
		ptr_set(x, y);
		mouse_moved();
	}
	if (b && !button) {
		button = b;
		mouse_down();
	} else if (!b && button) {
		button = b;
		mouse_up();
	}
}

/* ---- the test script ---- */

static char script_buf[2048], *script;	/* the next line, NULL: none */
static long long script_at;	/* ms: when its next line is due */

static int num(char **p)
{
	int n = 0;

	while (**p == ' ')
		(*p)++;
	while (**p >= '0' && **p <= '9')
		n = n * 10 + *(*p)++ - '0';
	return n;
}

static void script_load(const char *file)
{
	int fd = open(file, O_RDONLY), n;

	if (fd < 0)
		return;
	n = read(fd, script_buf, sizeof(script_buf) - 1);
	close(fd);
	if (n > 0) {
		script_buf[n] = 0;
		script = script_buf;
	}
}

static void keys_to_front(const char *s, int n);

static void script_step(void)
{
	char out[128], *line, *p;
	int n = 0, x;

	if (script && !*script)
		script = NULL;
	while (script && *script && now_ms() >= script_at) {
		line = script;
		script += strcspn(script, "\n");
		if (*script)
			*script++ = 0;
		p = line + 5;
		if (!strncmp(line, "move ", 5)) {
			x = num(&p);
			pointer_to(x, num(&p), button);
		} else if (!strcmp(line, "down"))
			pointer_to(mx, my, 1);
		else if (!strcmp(line, "up"))
			pointer_to(mx, my, 0);
		else if (!strcmp(line, "dbl")) {
			pointer_to(mx, my, 1);
			pointer_to(mx, my, 0);
			pointer_to(mx, my, 1);
			pointer_to(mx, my, 0);
		} else if (!strncmp(line, "wait ", 5))
			script_at = now_ms() + num(&p);
		else if (!strncmp(line, "key ", 4)) {
			for (p = line + 4, n = 0; *p && n < (int)sizeof(out); p++) {
				if (*p == '\\' && p[1]) {
					p++;
					out[n++] = *p == 'n' ? '\n' : *p == 'r' ? '\r' : *p == 'e' ? 033 : *p;
				} else
					out[n++] = *p;
			}
			keys_to_front(out, n);
		}
	}
}

/* ---- the clock in the menu bar: 12-hour, as the Mac's ---- */

static void clock_tick(void)
{
	unsigned int m = (unsigned int)(time(NULL) % 86400) / 60, h = m / 60 % 12;
	char s[12], *p;

	p = put_num(s, h ? h : 12, 0);
	*p++ = ':';
	*p++ = '0' + m % 60 / 10;
	*p++ = '0' + m % 10;
	put_str(p, m / 60 < 12 ? " AM" : " PM");
	if (strcmp(s, clock_text)) {
		strcpy(clock_text, s);
		repaint(R(SW - 90, 0, SW, MBH - 1));
	}
}

/* ---- going down (init's TERM: a restart or shutdown) ---- */

static volatile sig_atomic_t going_down;

static void on_term(int sig)
{
	going_down = 1;
}

static void shutdown_notice(void)
{
	char *what = slurp("/tmp/.shutdown");

	wait_box(!strncmp(what, "reboot", 6) ? "Restarting..." :
		 !strncmp(what, "halt", 4) ? "Stopping..." : "Shutting down...");
	for (;;)
		pause();
}

static struct termios saved;
static int vt = -1;		/* the console in front (graphics mode while we run) */

static void restore(void)
{
#ifdef MACPLUS
	if (kc) {
		mpc_busy(kc);
		mpc_erase(kc);
		kc->on = 0;
	}
#endif
	ioctl(vt, KDSETMODE, KD_TEXT);
	tcsetattr(0, TCSANOW, &saved);
	write(1, "\033[H\033[J", 6);
}

static void keys_to_front(const char *s, int n)
{
	struct win *f = front();

	if (open_menu >= 0)
		return;
	/* Option-N, -W, -Q (the console's Escape and the key) */
	if (!modal() && n == 2 && s[0] == 033 && (s[1] == 'n' || s[1] == 'N'))
		new_terminal();
	else if (n == 2 && s[0] == 033 && (s[1] == 'w' || s[1] == 'W')) {
		if (f && !(f->flags & WF_MODAL))
			win_close(f);
	} else if (!modal() && n == 2 && s[0] == 033 && (s[1] == 'q' || s[1] == 'Q'))
		quit = 1;
#ifdef MACDISK
	else if (!modal() && n == 1 && s[0] == 'E' - '@' && is_mac(dsel))	/* Command-E */
		eject(dsel);
#endif
	else if (f && f->ops->key)
		f->ops->key(f, s, n);
}

int main(void)
{
	struct fb_fix_screeninfo fix;
	struct termios raw;
	int fbfd, mice, i, keys = 1;
	u8 mbuf[3];
	int mn = 0;
	char *sc = getenv("NUGDESK_SCRIPT");

	fbfd = open("/dev/fb0", O_RDWR);
	if (fbfd < 0 || ioctl(fbfd, FBIOGET_FSCREENINFO, &fix)) {
		say("nugdesk: no screen (/dev/fb0)\n");
		return 1;
	}
	fb = mmap(0, fix.smem_len, PROT_READ | PROT_WRITE, MAP_SHARED, fbfd, 0);
	if (fb == MAP_FAILED) {
		say("nugdesk: can't map the screen\n");
		return 1;
	}
	icons = calloc(I_COUNT, sizeof(*icons));
	if (!icons) {
		say("nugdesk: no memory\n");
		return 1;
	}
	make_icons();
#ifdef MACPLUS
	if (!sysfont_chicago())
#endif
		sysfont_6x11();
	layout_bar();
	mice = open("/dev/input/mice", O_RDONLY | O_NONBLOCK);
	if (sc)
		script_load(sc);
	tcgetattr(0, &saved);
	raw = saved;
	cfmakeraw(&raw);
	tcsetattr(0, TCSANOW, &raw);
	vt = open("/dev/tty0", O_RDWR);
	ioctl(vt, KDSETMODE, KD_GRAPHICS);
	signal(SIGPIPE, SIG_IGN);
	{
		struct sigaction sa;

		memset(&sa, 0, sizeof(sa));
		sa.sa_handler = on_term;	/* (no SA_RESTART: select returns) */
		sigaction(SIGTERM, &sa, NULL);
	}
#ifdef MACPLUS
	kc_open();
#endif
#ifdef MACDISK
	hfsd_start();
#endif
	clock_tick();
	repaint(R(0, 0, SW, SH));
	ptr_show();
	script_at = now_ms();

	while (!quit) {
		fd_set rd;
		struct timeval tv = { 1, 0 };
		int maxfd = 0, n;
		char buf[256];

		FD_ZERO(&rd);
		if (keys)
			FD_SET(0, &rd);
		if (mice >= 0) {
			FD_SET(mice, &rd);
			maxfd = mice;
		}
		for (i = 0; i < nwins; i++)
			if (wins[i]->ops == &term_ops) {
				struct term *t = wins[i]->data;

				FD_SET(t->fd, &rd);
				maxfd = max(maxfd, t->fd);
			}
		for (i = 0; i < NWATCH; i++)
			if (watch[i].read) {
				FD_SET(watch[i].fd, &rd);
				maxfd = max(maxfd, watch[i].fd);
			}
		for (i = 0; i < nwins; i++)
			if (wins[i]->ops->tick) {
				tv.tv_sec = 0;
				tv.tv_usec = EYES_MS * 1000;
			}
		if (script) {
			long long d = script_at - now_ms();

			if (d < 0)
				d = 0;
			if (d < 1000) {
				tv.tv_sec = 0;
				tv.tv_usec = d * 1000;
			}
		}
		n = select(maxfd + 1, &rd, NULL, NULL, &tv);
		if (going_down)
			shutdown_notice();
		if (n < 0 && errno != EINTR)
			break;
		if (n > 0 && mice >= 0 && FD_ISSET(mice, &rd)) {
			u8 c;

			/* PS/2 packets: buttons, dx, dy (up) */
			while (read(mice, &c, 1) == 1) {
				if (mn == 0 && !(c & 8))
					continue;
				mbuf[mn++] = c;
				if (mn == 3) {
					int x = mx + (signed char)mbuf[1], y = my - (signed char)mbuf[2];

					mn = 0;
#ifdef MACPLUS
					if (kc)		/* (the kernel's moved it already) */
						x = kc->x, y = kc->y;
#endif
					pointer_to(x, y, mbuf[0] & 1);
				}
			}
		}
		for (i = 0; n > 0 && i < NWATCH; i++)
			if (watch[i].read && FD_ISSET(watch[i].fd, &rd))
				watch[i].read();
		if (n > 0 && keys && FD_ISSET(0, &rd)) {
			int k = read(0, buf, sizeof(buf));

			if (k == 0)
				keys = 0;	/* (no keyboard: /dev/null, a test) */
			else if (k > 0)
				keys_to_front(buf, k);
		}
		for (i = 0; n > 0 && i < nwins; i++) {
			struct win *w = wins[i];
			struct term *t = w->data;
			int k, j;

			if (w->ops != &term_ops || !FD_ISSET(t->fd, &rd))
				continue;
			k = read(t->fd, buf, sizeof(buf));
			if (k <= 0 && errno != EAGAIN) {	/* its shell is gone */
				t->pid = 0;
				win_close(w);
				break;
			}
			for (j = 0; j < k; j++)
				term_put(w, buf[j]);
		}
		for (i = 0; i < nwins; i++)
			if (wins[i]->ops == &term_ops)
				term_flush(wins[i]);
		{
			pid_t p;
			int st;

			while ((p = waitpid(-1, &st, WNOHANG)) > 0)
				job_reaped(p, st);
		}
		for (i = 0; i < nwins; i++)
			if (wins[i]->ops->tick)
				wins[i]->ops->tick(wins[i]);
		script_step();
		clock_tick();
#ifdef MACDISK
		floppy_tick();
#endif
		ptr_show();
	}
	while (nwins)
		win_close(wins[nwins - 1]);
#ifdef MACDISK
	hfsd_stop();		/* (the floppies' changes out) */
#endif
	restore();
#ifdef MACPLUS
	if (after_quit)		/* (Close Desktop, in NuggetInstall) */
		execl("/bin/sh", "sh", "-c", after_quit, (char *)0);
#endif
	return 0;
}
