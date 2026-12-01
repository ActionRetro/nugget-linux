/*
 * nugdesk: a small desktop for Nugget Linux on the Lisa, and on the Mac
 * Plus's single disk (-DMACPLUS: its screen, its words).
 *
 * One program, drawing straight to the screen (/dev/fb0; on the Lisa
 * through a window of its MMU): a menu bar, windows that move, come to the
 * front and close, and terminals (the shell on a pty) in them. There's no
 * window server and no copy of what's under a window: what's uncovered is
 * drawn again (the desktop, then each window from the back), which keeps it
 * in a few KB of RAM -- the Lisa has ~200 KB for programs, and the Plus's
 * single disk no room for a window server.
 *
 * The mouse is /dev/input/mice, the keys the console's (put in raw mode:
 * they go to the terminal in front; Option-N a new terminal, Option-W
 * closes the front window, Option-Q quits), and the console is in graphics
 * mode while it runs (its text isn't drawn over ours).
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

#include "font6x11.h"		/* (mkrootfs.sh: the kernel's 6x11 font) */

typedef unsigned char u8;
typedef unsigned short u16;

#ifdef MACPLUS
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
#define FW	6
#define FH	11

static u8 *fb;

/* (no stdio: uClibc's printf and time zones are a good part of a program
 * here, and every KB of the root is RAM) */
static char *put_num(char *p, unsigned int n, int width)
{
	char t[10];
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

static void say(const char *s)
{
	write(2, s, strlen(s));
}

/* ---- drawing, within clip ---- */

struct rect {
	int x0, y0, x1, y1;		/* x1, y1 past the edge */
};

static struct rect clip = { 0, 0, SW, SH };

enum { WHITE, BLACK, GRAY, INVERT };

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

		v = pat == BLACK ? 0xff : pat == GRAY ? ((y & 1) ? 0xaa : 0x55) : 0;
		if (b0 == b1)
			m0 &= m1;
		if (pat == INVERT) {
			row[b0] ^= m0;
			if (b0 != b1) {
				for (b = b0 + 1; b < b1; b++)
					row[b] ^= 0xff;
				row[b1] ^= m1;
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

static void frame(int x0, int y0, int x1, int y1, int pat)
{
	fill(x0, y0, x1, y0 + 1, pat);
	fill(x0, y1 - 1, x1, y1, pat);
	fill(x0, y0 + 1, x0 + 1, y1 - 1, pat);
	fill(x1 - 1, y0 + 1, x1, y1 - 1, pat);
}

/* one character, its cell (6x11) painted: black on white, or inverted */
static void glyph(int x, int y, u8 c, int inv)
{
	const u8 *g = font6x11 + FH * c;
	u16 cell = 0xfc00 >> (x & 7), allow = 0xffff;
	int r, i;

	if (x >= clip.x1 || x + FW <= clip.x0 || y >= clip.y1 || y + FH <= clip.y0)
		return;
	if (x < clip.x0 || x + FW > clip.x1) {		/* partly: pixel by pixel */
		allow = 0;
		for (i = 0; i < FW; i++)
			if (x + i >= clip.x0 && x + i < clip.x1)
				allow |= 0x8000 >> ((x & 7) + i);
	}
	cell &= allow;
	for (r = 0; r < FH; r++) {
		u8 *p = fb + (y + r) * STRIDE + (x >> 3);
		u16 v = (u16)(inv ? ~g[r] : g[r]) << 8 >> (x & 7);

		if (y + r < clip.y0 || y + r >= clip.y1)
			continue;
		p[0] = (p[0] & ~(cell >> 8)) | (v >> 8 & cell >> 8);
		if (cell & 0xff)
			p[1] = (p[1] & ~cell) | (v & cell);
	}
}

static void text(int x, int y, const char *s, int inv)
{
	for (; *s; s++, x += FW)
		glyph(x, y, *s, inv);
}

/* the n first bits of v at x, y: 1 black, 0 white */
static void bits16(int x, int y, u16 v, int n)
{
	unsigned int vv, mm, allow = ~0u;
	int b, i;

	if (y < clip.y0 || y >= clip.y1 || x >= clip.x1 || x + n <= clip.x0)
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
	for (b = 0; b < 3 && (x >> 3) + b < STRIDE; b++) {
		u8 *p = fb + y * STRIDE + (x >> 3) + b;
		u8 bm = mm >> (16 - 8 * b), bv = vv >> (16 - 8 * b);

		if (bm)
			*p = (*p & ~bm) | (bv & bm);
	}
}

/* a bitmap of w (a multiple of 16) by h, a row of words at a time */
static void blit(int x, int y, int w, int h, const u16 *bits)
{
	int r, c;

	for (r = 0; r < h; r++)
		for (c = 0; c < w / 16; c++)
			bits16(x + 16 * c, y + r, bits[r * (w / 16) + c], 16);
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

/* ---- the pointer: drawn over the screen, what was under it kept ---- */

static const u16 arrow_bits[16] = {
	0x0000, 0x4000, 0x6000, 0x7000, 0x7800, 0x7c00, 0x7e00, 0x7f00,
	0x7f80, 0x7c00, 0x6c00, 0x4600, 0x0600, 0x0300, 0x0300, 0x0000,
};
static const u16 arrow_mask[16] = {
	0xc000, 0xe000, 0xf000, 0xf800, 0xfc00, 0xfe00, 0xff00, 0xff80,
	0xffc0, 0xffe0, 0xfe00, 0xef00, 0xcf00, 0x0780, 0x0780, 0x0380,
};
static int mx = SW / 2, my = SH / 2, ptr_on;
static u8 under[16][3];
static int under_x, under_y;

static void ptr_hide(void)
{
	int r, b;

	if (!ptr_on)
		return;
	for (r = 0; r < 16 && under_y + r < SH; r++)
		for (b = 0; b < 3 && (under_x >> 3) + b < STRIDE; b++)
			fb[(under_y + r) * STRIDE + (under_x >> 3) + b] = under[r][b];
	ptr_on = 0;
}

static void ptr_show(void)
{
	int r, b;

	if (ptr_on)
		return;
	under_x = mx;
	under_y = my;
	for (r = 0; r < 16 && my + r < SH; r++) {
		unsigned int m = (unsigned int)arrow_mask[r] << 8 >> (mx & 7);
		unsigned int v = (unsigned int)arrow_bits[r] << 8 >> (mx & 7);

		for (b = 0; b < 3 && (mx >> 3) + b < STRIDE; b++) {
			u8 *p = fb + (my + r) * STRIDE + (mx >> 3) + b;
			u8 bm = m >> (16 - 8 * b), bv = v >> (16 - 8 * b);

			under[r][b] = *p;
			*p = (*p & ~bm) | (bv & bm);
		}
	}
	ptr_on = 1;
}

/* ---- windows ---- */

#define MENU_H	14		/* the menu bar */
#define TITLE_H	14
#define MAXWIN	6

struct win;
struct win_ops {
	void (*draw)(struct win *w, struct rect r);	/* content, within r */
	void (*key)(struct win *w, const char *s, int n);
	void (*close)(struct win *w);
	void (*click)(struct win *w, int x, int y, int dbl);	/* in the content */
	void (*tick)(struct win *w);		/* now and then (timers, the pointer) */
};

struct win {
	int x, y, w, h;			/* the content */
	char title[40];
	const struct win_ops *ops;
	void *data;
};

static struct win *wins[MAXWIN];	/* from the back; the last is in front */
static int nwins;

static struct rect w_content(struct win *w) { return R(w->x, w->y, w->x + w->w, w->y + w->h); }

/* all of it: the frame, the title bar above, the shadow */
static struct rect w_outer(struct win *w)
{
	return R(w->x - 1, w->y - TITLE_H - 1, w->x + w->w + 2, w->y + w->h + 2);
}

static struct win *front(void) { return nwins ? wins[nwins - 1] : NULL; }

static void draw_frame(struct win *w)
{
	int x0 = w->x - 1, y0 = w->y - TITLE_H - 1, x1 = w->x + w->w + 1, y1 = w->y + w->h + 1;
	int tw = strlen(w->title) * FW + 12, tx = w->x + (w->w - tw) / 2, y;

	frame(x0, y0, x1, y1, BLACK);
	fill(x1, y0 + 2, x1 + 1, y1 + 1, BLACK);		/* the shadow */
	fill(x0 + 2, y1, x1 + 1, y1 + 1, BLACK);
	fill(x1, y0, x1 + 1, y0 + 2, GRAY);		/* (its corners: desktop) */
	fill(x0, y1, x0 + 2, y1 + 1, GRAY);
	fill(x0 + 1, w->y - 1, x1 - 1, w->y, BLACK);		/* under the title bar */
	fill(x0 + 1, y0 + 1, x1 - 1, w->y - 1, WHITE);
	if (w == front())					/* stripes: it's in front */
		for (y = y0 + 3; y < w->y - 2; y += 2)
			fill(x0 + 2, y, x1 - 2, y + 1, BLACK);
	fill(tx, y0 + 1, tx + tw, w->y - 1, WHITE);
	text(tx + 6, y0 + 2, w->title, 0);
	fill(x0 + 7, y0 + 3, x0 + 17, y0 + 12, WHITE);	/* the close box */
	frame(x0 + 8, y0 + 3, x0 + 17, y0 + 12, BLACK);
}

/* ---- the menu bar ---- */

struct menu {
	const char *title;
	const char *items[6];
	int x, w;			/* where its title is, its items' width */
};

static struct menu menus[] = {
	{ "Nugget", { "About Nugget Linux", "Restart", "Shut Down", "Quit Desktop" } },
	{ "New", { "Terminal", "NugMon", "Eyes" } },
};
#define NMENUS	(int)(sizeof(menus) / sizeof(menus[0]))

static char clock_text[8];

static void draw_menubar(void)
{
	int i, x = 12;

	fill(0, 0, SW, MENU_H - 1, WHITE);
	fill(0, MENU_H - 1, SW, MENU_H, BLACK);
	for (i = 0; i < NMENUS; i++) {
		menus[i].x = x;
		text(x, 1, menus[i].title, 0);
		x += (strlen(menus[i].title) + 3) * FW;
	}
	text(SW - 12 - FW * (int)strlen(clock_text), 1, clock_text, 0);
}

static void draw_desk_icons(void);

/* a window's part in r: its frame, and its content */
static void draw_win_part(struct win *w, struct rect r)
{
	struct rect c = r_and(r, w_content(w));

	clip = r;
	draw_frame(w);
	if (!r_empty(c)) {
		clip = c;
		w->ops->draw(w, c);
	}
}

/*
 * Everything in r drawn again, each pixel once (nothing drawn to be drawn
 * over): from the front window back, each into what's left of r that the
 * ones in front don't cover, then the desktop and the menu bar into the
 * rest.
 */
#define MAXR	64

static void repaint(struct rect r)
{
	struct rect left[MAXR], next[MAXR], old = clip;
	int n = 1, m, i, j;

	r = r_and(r, R(0, 0, SW, SH));
	if (r_empty(r))
		return;
	ptr_hide();
	left[0] = r;
	for (i = nwins - 1; i >= 0 && n; i--) {
		struct win *w = wins[i];
		struct rect o = w_outer(w);

		for (j = m = 0; j < n; j++) {
			struct rect L = left[j], a = r_and(L, o);
			int y0, y1;

			if (r_empty(a)) {
				next[m++] = L;
				continue;
			}
			if (m + 4 > MAXR)	/* (never, with a few windows) */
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
		if (clip.y1 > MENU_H) {
			fill(0, MENU_H, SW, SH, GRAY);
			draw_desk_icons();
		}
		if (clip.y0 < MENU_H)
			draw_menubar();
	}
	clip = old;
}

/* the title bar (its stripes say which window is in front) */
static struct rect w_title(struct win *w)
{
	return R(w->x - 1, w->y - TITLE_H - 1, w->x + w->w + 2, w->y);
}

static void win_add(struct win *w)
{
	struct win *was = front();

	if (nwins == MAXWIN)
		return;
	wins[nwins++] = w;
	if (was)
		repaint(w_title(was));		/* (its stripes off) */
	repaint(w_outer(w));
}

static void win_raise(struct win *w)
{
	struct win *was = front();
	int i;

	if (w == was)
		return;
	for (i = 0; wins[i] != w; i++)
		;
	memmove(wins + i, wins + i + 1, (nwins - i - 1) * sizeof(wins[0]));
	wins[nwins - 1] = w;
	repaint(w_outer(w));		/* (in front now: all of it, once) */
	repaint(w_title(was));
}

static void win_close(struct win *w)
{
	struct rect r = w_outer(w);
	int i;

	for (i = 0; i < nwins && wins[i] != w; i++)
		;
	if (i == nwins)
		return;
	memmove(wins + i, wins + i + 1, (nwins - i - 1) * sizeof(wins[0]));
	nwins--;
	if (w->ops->close)
		w->ops->close(w);
	repaint(r);
	if (front())
		repaint(w_title(front()));
	free(w);
}

/* is all of the window's content showing (none in front of it)? */
static int w_clear(struct win *w)
{
	return w == front();
}

/* a menu open, or a window's outline being dragged: drawing waits */
static int open_menu = -1, menu_item = -1;
static struct win *dragging;

/* ---- terminals: the shell on a pty, a few VT100 codes ---- */

#define COLS	80
#define ROWS	24

struct term {
	int fd;				/* the pty's master */
	pid_t pid;
	int cx, cy;			/* the cursor */
	int esc, par[4], npar;		/* in an escape sequence */
	int dirty0, dirty1;		/* rows to draw again */
	char cell[ROWS][COLS];
};

static void term_draw(struct win *w, struct rect r)
{
	struct term *t = w->data;
	int row0 = max(0, (r.y0 - w->y) / FH), row1 = min(ROWS, (r.y1 - w->y + FH - 1) / FH);
	int col0 = max(0, (r.x0 - w->x) / FW), col1 = min(COLS, (r.x1 - w->x + FW - 1) / FW);
	int row, col;

	for (row = row0; row < row1; row++) {
		int y = w->y + row * FH;

		for (col = col0; col < col1; ) {
			int cur = row == t->cy && col == t->cx && w == front(), end;

			if (t->cell[row][col] != ' ' || cur) {
				glyph(w->x + col * FW, y, t->cell[row][col], cur);
				col++;
				continue;
			}
			/* a run of blanks: one fill (most of a terminal) */
			for (end = col; end < col1 && t->cell[row][end] == ' ' &&
			     !(row == t->cy && end == t->cx && w == front()); end++)
				;
			fill(w->x + col * FW, y, w->x + end * FW, y + FH, WHITE);
			col = end;
		}
	}
	/* what's past the cells (the content is a little wider) */
	fill(w->x + COLS * FW, w->y, w->x + w->w, w->y + w->h, WHITE);
	fill(w->x, w->y + ROWS * FH, w->x + w->w, w->y + w->h, WHITE);
}

static void term_dirty(struct term *t, int row)
{
	if (row < t->dirty0)
		t->dirty0 = row;
	if (row + 1 > t->dirty1)
		t->dirty1 = row + 1;
}

/* the rows that changed, drawn: straight onto the screen if nothing's in
 * front of the window, else through repaint */
static void term_flush(struct win *w)
{
	struct term *t = w->data;
	struct rect r;

	if (t->dirty0 >= t->dirty1 || open_menu >= 0 || dragging)
		return;
	r = R(w->x, w->y + t->dirty0 * FH, w->x + w->w, w->y + t->dirty1 * FH);
	t->dirty0 = ROWS;
	t->dirty1 = 0;
	if (w_clear(w)) {
		struct rect old = clip;

		ptr_hide();
		clip = r_and(r, R(0, MENU_H, SW, SH));
		term_draw(w, clip);
		clip = old;
	} else
		repaint(r);
}

static void term_scroll(struct win *w)
{
	struct term *t = w->data;
	int y;

	memmove(t->cell[0], t->cell[1], (ROWS - 1) * COLS);
	memset(t->cell[ROWS - 1], ' ', COLS);
	/* in front, and on the screen whole: move the pixels up */
	if (w_clear(w) && open_menu < 0 && !dragging && w->y >= MENU_H && w->y + w->h <= SH && w->x >= 0 &&
	    w->x + w->w <= SW && !(w->x & 7)) {
		int bytes = (COLS * FW + 7) / 8;

		ptr_hide();
		for (y = w->y; y < w->y + (ROWS - 1) * FH; y++)
			memcpy(fb + y * STRIDE + (w->x >> 3),
			       fb + (y + FH) * STRIDE + (w->x >> 3), bytes);
		term_dirty(t, ROWS - 1);
		term_dirty(t, ROWS - 2);	/* (the cursor was there) */
	} else {
		t->dirty0 = 0;
		t->dirty1 = ROWS;
	}
}

static void term_newline(struct win *w)
{
	struct term *t = w->data;

	term_dirty(t, t->cy);
	if (++t->cy == ROWS) {
		t->cy = ROWS - 1;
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
	case 'B': t->cy = min(ROWS - 1, t->cy + n1); break;
	case 'C': t->cx = min(COLS - 1, t->cx + n1); break;
	case 'D': t->cx = max(0, t->cx - n1); break;
	case 'H':
	case 'f':
		t->cy = min(ROWS - 1, max(0, n1 - 1));
		t->cx = min(COLS - 1, max(0, (t->npar > 1 && t->par[1] ? t->par[1] : 1) - 1));
		break;
	case 'J':
		if (n == 2) {
			memset(t->cell, ' ', sizeof(t->cell));
			t->dirty0 = 0;
			t->dirty1 = ROWS;
		} else {			/* from the cursor on */
			memset(&t->cell[t->cy][t->cx], ' ', COLS - t->cx);
			for (i = t->cy + 1; i < ROWS; i++)
				memset(t->cell[i], ' ', COLS);
			t->dirty1 = ROWS;
		}
		break;
	case 'K':
		if (n == 0)
			memset(&t->cell[t->cy][t->cx], ' ', COLS - t->cx);
		else if (n == 1)
			memset(t->cell[t->cy], ' ', t->cx + 1);
		else
			memset(t->cell[t->cy], ' ', COLS);
		break;
	case 'n':			/* where's the cursor? */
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
	case '\t': t->cx = min(COLS - 1, (t->cx + 8) & ~7); term_dirty(t, t->cy); return;
	case 7: return;
	}
	if (c < ' ')
		return;
	if (t->cx == COLS) {
		t->cx = 0;
		term_newline(w);
	}
	t->cell[t->cy][t->cx++] = c;
	term_dirty(t, t->cy);
	if (t->cx == COLS)
		t->cx = COLS - 1;	/* (stays on the last column) */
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

static const struct win_ops term_ops = { term_draw, term_key, term_close };

static int nterms;

/*
 * A terminal: the shell, or (cmd) a command and then "press Return" (a
 * program or a file opened from a folder), under title.
 */
#define NPTY	4

static void new_terminal_cmd(const char *cmd, const char *title)
{
	static const char *const pty[NPTY] = { "/dev/ptyp0", "/dev/ptyp1", "/dev/ptyp2", "/dev/ptyp3" };
	static const char *const tty[NPTY] = { "/dev/ttyp0", "/dev/ttyp1", "/dev/ttyp2", "/dev/ttyp3" };
	struct win *w;
	struct term *t;
	struct winsize ws = { ROWS, COLS, 0, 0 };
	int i, fd = -1;

	for (i = 0; i < NPTY && fd < 0; i++)
		fd = open(pty[i], O_RDWR | O_NONBLOCK);
	if (fd < 0)
		return;
	i--;
	w = calloc(1, sizeof(*w));
	t = calloc(1, sizeof(*t));
	if (!w || !t) {
		close(fd);
		free(w);
		free(t);
		return;
	}
	memset(t->cell, ' ', sizeof(t->cell));
	t->fd = fd;
	t->dirty0 = ROWS;
	ioctl(fd, TIOCSWINSZ, &ws);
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
	/* byte aligned (scrolling moves whole bytes), the two apart (the
	 * Plus's screen is little wider than a terminal: all of it on it) */
#ifdef MACPLUS
	w->x = 8 + 8 * nterms;
	w->y = MENU_H + TITLE_H + 6 + 20 * nterms;
#else
	w->x = 64 + 96 * nterms;
	w->y = MENU_H + TITLE_H + 12 + 24 * nterms;
#endif
	w->w = COLS * FW + 4;
	w->h = ROWS * FH;
	if (title) {
		strncpy(w->title, title, sizeof(w->title) - 1);
	} else {
		strcpy(w->title, "Terminal ");
		put_num(w->title + 9, i + 1, 0);
	}
	w->ops = &term_ops;
	w->data = t;
	nterms = (nterms + 1) % 3;
	win_add(w);
}

static void new_terminal(void)
{
	new_terminal_cmd(NULL, NULL);
}

/* a command run in a terminal, which waits for Return before it closes */
static void run_in_terminal(const char *what, const char *path, const char *title)
{
	char cmd[160];

	strcpy(cmd, what);
	strncat(cmd, path, 100);
	strcat(cmd, "; echo; echo '(press Return)'; read x");
	new_terminal_cmd(cmd, title);
}

/* ---- a window's content again (an app's, as it changes) ---- */

static void win_redraw(struct win *w)
{
	if (open_menu < 0 && !dragging)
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
	return n;
}

static void plain_close(struct win *w)
{
	free(w->data);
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

/* "Free 120K" and the like */
static void kb_line(char *s, const char *label, unsigned long kb)
{
	char *p;

	strcpy(s, label);
	p = put_num(s + strlen(s), kb, 0);
	strcpy(p, "K");
}

/* ---- About Nugget Linux ---- */

typedef unsigned short GR_BITMAP;
#include "aboutlogo.h"		/* (desktop/: the Plus desktop's, 64x64) */

#define ABOUT_LINES	8

struct about {
	char lines[ABOUT_LINES][64];
};

static void about_draw(struct win *w, struct rect r)
{
	struct about *a = w->data;
	int i, bx = w->x + w->w - 16 - 60, by = w->y + w->h - 26;

	fill(r.x0, r.y0, r.x1, r.y1, WHITE);
	blit(w->x + 16, w->y + 14, 64, 64, about_logo);
	for (i = 0; i < ABOUT_LINES; i++)
		text(w->x + 96, w->y + 12 + 14 * i, a->lines[i], 0);
	frame(bx, by, bx + 60, by + 18, BLACK);		/* OK, the default */
	frame(bx - 2, by - 2, bx + 62, by + 20, BLACK);
	text(bx + 24, by + 4, "OK", 0);
}

static void about_click(struct win *w, int x, int y, int dbl)
{
	if (x >= w->w - 78 && x < w->w - 14 && y >= w->h - 28)
		win_close(w);
}

static const struct win_ops about_ops = { about_draw, NULL, plain_close, about_click, NULL };

static void about(void)
{
	struct win *w = new_win(432, 140, "About Nugget Linux", &about_ops);
	struct about *a = calloc(1, sizeof(*a));
	struct utsname u;
	struct sysinfo si;
	unsigned long total = 0, avail = 0, up;
	char *p;

	if (!w || !a) {
		free(w);
		free(a);
		return;
	}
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
	strcpy(a->lines[0], "Nugget Linux on the Macintosh Plus");
	strcpy(a->lines[3], "Computer: Macintosh Plus, 68000 at 7.8 MHz");
	strcpy(a->lines[4], "Memory: 4 MB, ");
#else
	strcpy(a->lines[0], "Nugget Linux on the Apple Lisa");
	strcpy(a->lines[3], "Computer: Apple Lisa 2/10, 68000 at 5 MHz");
	strcpy(a->lines[4], "Memory: 2 MB, ");
#endif
	strcpy(a->lines[1], "Developed by Sean Malseed (Action Retro)");
	p = put_num(a->lines[4] + 14, total, 0);
	strcpy(p, " KB for programs, ");
	p = put_num(p + 18, avail, 0);
	strcpy(p, " KB free");
	strcpy(a->lines[5], "System: Linux ");
	if (!uname(&u)) {
		u.release[strcspn(u.release, "-")] = 0;
		strncat(a->lines[5], u.release, 12);
	}
#ifdef MACPLUS
	strcat(a->lines[5], ", BusyBox");
#else
	strcat(a->lines[5], " with the Lisa's MMU, BusyBox");
#endif
	strcpy(a->lines[6], "Desktop: nugdesk");
	sysinfo(&si);
	up = si.uptime;
	strcpy(a->lines[7], "Running for ");
	p = a->lines[7] + 12;
	if (up >= 3600) {
		p = put_num(p, up / 3600, 0);
		strcpy(p, " h ");
		p += 3;
	}
	p = put_num(p, up / 60 % 60, 0);
	strcpy(p, " min");
	w->data = a;
	w->x = (SW - w->w) / 2 & ~7;
	w->y = 90;
	win_add(w);
}

/* ---- NugMon: the CPU, memory, the largest free piece, swap ---- */

#define MON_W	112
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

static long long now_ms(void);

static void mon_sample(struct mon *m)
{
	struct sysinfo si;
	char *p = slurp("/proc/uptime");
	unsigned long up = hundredths(&p), idle = hundredths(&p);
	int k;

	if (m->last_up && up > m->last_up) {
		unsigned long du = up - m->last_up, di = idle - m->last_idle;

		m->cpu = di >= du ? 0 : 100 - (int)(di * 100 / du);
		memmove(m->hist, m->hist + 1, GW - 1);
		m->hist[GW - 1] = m->cpu;
	}
	m->last_up = up;
	m->last_idle = idle;
	if (!sysinfo(&si)) {
		m->free_k = si.freeram * si.mem_unit / 1024;
		m->total_k = si.totalram * si.mem_unit / 1024;
	}
	/* the largest free block: the highest order with one (buddyinfo) */
	m->block_k = 0;
	p = strstr(slurp("/proc/buddyinfo"), "DMA");
	if (p) {
		p += 3;
		for (k = 0; k < 11; k++)
			if (pnum(&p))
				m->block_k = 4UL << k;
	}
#ifndef MACPLUS
	p = slurp("/proc/lisaswap");	/* (KB out on the ProFile, KB there) */
	m->swap_k = pnum(&p);
#endif
}

static void mon_draw(struct win *w, struct rect r)
{
	struct mon *m = w->data;
	int x = w->x + 4, y = w->y + 3, i, bw;
	char s[24], *p;

	fill(r.x0, r.y0, r.x1, r.y1, WHITE);
	strcpy(s, "CPU ");
	p = put_num(s + 4, m->cpu, 3);
	strcpy(p, "%");
	text(x, y, s, 0);
	y += FH + 2;
	frame(x - 1, y - 1, x + GW + 1, y + GH + 1, BLACK);
	for (i = 0; i < GW; i++) {
		int h = m->hist[i] * GH / 100;

		if (h)
			fill(x + i, y + GH - h, x + i + 1, y + GH, BLACK);
	}
	y += GH + 4;
	kb_line(s, "Free ", m->free_k);
	text(x, y, s, 0);
	y += FH + 2;
	frame(x - 1, y - 1, x + GW + 1, y + 7, BLACK);
	bw = m->total_k ? (int)((m->total_k - m->free_k) * GW / m->total_k) : 0;
	fill(x, y, x + bw, y + 6, GRAY);		/* (in use) */
	y += 11;
	kb_line(s, "Block ", m->block_k);
	text(x, y, s, 0);
#ifndef MACPLUS
	y += FH + 2;
	kb_line(s, "Swap ", m->swap_k);
	text(x, y, s, 0);
#endif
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

static const struct win_ops mon_ops = { mon_draw, NULL, plain_close, NULL, mon_tick };

static void nugmon(void)
{
#ifdef MACPLUS
	struct win *w = new_win(MON_W, 3 + 2 * (FH + 2) + GH + 4 + 11 + (FH + 2) + 2, "NugMon", &mon_ops);
#else
	struct win *w = new_win(MON_W, 3 + 2 * (FH + 2) + GH + 4 + 11 + 2 * (FH + 2) + 2, "NugMon", &mon_ops);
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
	w->x = SW - MON_W - 96;
	w->y = SH - w->h - 12;
	win_add(w);
}

/* ---- Eyes: two eyes that follow the pointer ---- */

#define EA	15		/* an eye's radii */
#define EB	20
#define PR	5		/* its pupil's */
#define EYES_MS	150

#define EYES_W	(4 * EA + 12)
#define EYES_H	(2 * EB + 8)
#define EYES_WORDS	((EYES_W + 15) / 16)

struct eyes {
	int px[2], py[2];		/* the pupils, from the eyes' centres */
	int lmx, lmy;
	long long at;
	u16 img[EYES_H][EYES_WORDS];	/* the picture, made off the screen and
					 * then copied: no flicker */
};

static int eye_cx(struct win *w, int i) { return w->x + 4 + EA + i * (2 * EA + 4); }
static int eye_cy(struct win *w) { return w->y + 4 + EB; }

/* pixels x0..x1 of a row of the picture: 1 black, 0 white */
static void img_span(u16 *row, int x0, int x1, int black)
{
	int x;

	for (x = x0 < 0 ? 0 : x0; x <= x1 && x < EYES_WORDS * 16; x++)
		if (black)
			row[x >> 4] |= 0x8000 >> (x & 15);
		else
			row[x >> 4] &= ~(0x8000 >> (x & 15));
}

static int half_width(int a, int b, int dy)
{
	return a * (int)isqrt((unsigned int)(b * b - dy * dy) * 256) / (b * 16);
}

/* each eye: its black ring, its white, its pupil */
static void eyes_render(struct eyes *e)
{
	int y, i;

	memset(e->img, 0, sizeof(e->img));
	for (y = 0; y < EYES_H; y++) {
		u16 *row = e->img[y];

		for (i = 0; i < 2; i++) {
			int cx = 4 + EA + i * (2 * EA + 4), dy = y - (4 + EB), pdy = dy - e->py[i];

			if (dy < -EB || dy > EB)
				continue;
			img_span(row, cx - half_width(EA, EB, dy), cx + half_width(EA, EB, dy), 1);
			if (dy >= -(EB - 2) && dy <= EB - 2)
				img_span(row, cx - half_width(EA - 2, EB - 2, dy),
					 cx + half_width(EA - 2, EB - 2, dy), 0);
			if (pdy >= -PR && pdy <= PR)
				img_span(row, cx + e->px[i] - half_width(PR, PR, pdy),
					 cx + e->px[i] + half_width(PR, PR, pdy), 1);
		}
	}
}

static void eyes_draw(struct win *w, struct rect r)
{
	struct eyes *e = w->data;

	(void)r;			/* (clip is r already) */
	blit(w->x, w->y, EYES_WORDS * 16, EYES_H, &e->img[0][0]);
}

/* where a pupil goes: towards the pointer, kept inside its eye */
static void aim(struct win *w, int i, int *px, int *py)
{
	int dx = mx - eye_cx(w, i), dy = my - eye_cy(w);
	unsigned int A = EA - PR - 3, B = EB - PR - 3;
	unsigned int q = (unsigned int)(dx * dx) * B * B + (unsigned int)(dy * dy) * A * A;
	unsigned int lim = A * A * B * B;

	if (q > lim) {
		unsigned int sq = isqrt(q), sl = isqrt(lim);

		dx = dx * (int)sl / (int)sq;
		dy = dy * (int)sl / (int)sq;
	}
	*px = dx;
	*py = dy;
}

static void eyes_tick(struct win *w)
{
	struct eyes *e = w->data;
	int i, moved = 0;

	if ((mx == e->lmx && my == e->lmy) || now_ms() - e->at < EYES_MS)
		return;
	e->lmx = mx;
	e->lmy = my;
	e->at = now_ms();
	for (i = 0; i < 2; i++) {
		int px, py;

		aim(w, i, &px, &py);
		if (px != e->px[i] || py != e->py[i]) {
			e->px[i] = px;
			e->py[i] = py;
			moved = 1;
		}
	}
	if (moved) {
		eyes_render(e);
		win_redraw(w);		/* (a copy, through what shows of it) */
	}
}

static const struct win_ops eyes_ops = { eyes_draw, NULL, plain_close, NULL, eyes_tick };

static void eyes(void)
{
	struct win *w = new_win(EYES_W, EYES_H, "Eyes", &eyes_ops);
	struct eyes *e = calloc(1, sizeof(*e));

	if (!w || !e) {
		free(w);
		free(e);
		return;
	}
	e->lmx = -1;
	eyes_render(e);
	w->data = e;
	w->x = SW - w->w - 96;
	w->y = MENU_H + TITLE_H + 12;
	win_add(w);
}

/* ---- icons, 32 by 26, drawn from shapes ---- */

enum { K_DIR, K_APP, K_DOC, K_DEV, K_DISK, K_RAM };
#define IW	32
#define IH	26

static void icon(int kind, int x, int y)
{
	int i;

	switch (kind) {
	case K_DIR:				/* a folder: its tab, its body */
		fill(x + 2, y + 4, x + 14, y + 8, WHITE);
		frame(x + 2, y + 4, x + 14, y + 9, BLACK);
		fill(x + 2, y + 8, x + 30, y + 24, WHITE);
		frame(x + 2, y + 8, x + 30, y + 24, BLACK);
		break;
	case K_DOC:				/* a page, its corner folded */
		fill(x + 8, y + 1, x + 24, y + 25, WHITE);
		frame(x + 8, y + 1, x + 24, y + 25, BLACK);
		for (i = 0; i < 5; i++)
			fill(x + 19 + i, y + 1 + i, x + 24, y + 2 + i, i == 0 ? WHITE : WHITE);
		for (i = 0; i < 6; i++)
			fill(x + 18 + i, y + 1 + i, x + 19 + i, y + 2 + i, BLACK);
		fill(x + 18, y + 1, x + 19, y + 7, BLACK);
		fill(x + 18, y + 6, x + 24, y + 7, BLACK);
		for (i = 0; i < 4; i++)
			fill(x + 11, y + 11 + 4 * i, x + 21, y + 12 + 4 * i, GRAY);
		break;
	case K_APP:				/* a little Lisa: its screen */
		fill(x + 3, y + 2, x + 29, y + 22, WHITE);
		frame(x + 3, y + 2, x + 29, y + 22, BLACK);
		fill(x + 6, y + 5, x + 22, y + 17, BLACK);
		fill(x + 24, y + 6, x + 27, y + 16, GRAY);
		fill(x + 1, y + 22, x + 31, y + 25, BLACK);
		break;
	case K_DEV:				/* a plug */
		fill(x + 8, y + 6, x + 24, y + 20, BLACK);
		fill(x + 11, y + 1, x + 14, y + 6, BLACK);
		fill(x + 18, y + 1, x + 21, y + 6, BLACK);
		fill(x + 14, y + 20, x + 18, y + 25, BLACK);
		break;
	case K_DISK:				/* a ProFile */
		fill(x, y + 6, x + 32, y + 22, WHITE);
		frame(x, y + 6, x + 32, y + 22, BLACK);
		fill(x + 4, y + 10, x + 22, y + 12, BLACK);
		fill(x + 25, y + 15, x + 29, y + 18, BLACK);
		fill(x + 2, y + 22, x + 30, y + 24, BLACK);
		break;
	case K_RAM:				/* a chip, its legs */
		fill(x + 4, y + 6, x + 28, y + 20, BLACK);
		fill(x + 8, y + 10, x + 24, y + 16, WHITE);
		for (i = 0; i < 6; i++) {
			fill(x + 6 + 4 * i, y + 2, x + 8 + 4 * i, y + 6, BLACK);
			fill(x + 6 + 4 * i, y + 20, x + 8 + 4 * i, y + 24, BLACK);
		}
		break;
	}
}

/* an icon and its name under it, centred in a cell cw wide; selected:
 * both inverted */
static void icon_cell(int kind, const char *name, int x, int y, int cw, int sel)
{
	char lab[14];
	int n = strlen(name), lx;

	if (n > 12) {
		memcpy(lab, name, 11);
		lab[11] = '.';
		lab[12] = 0;
		n = 12;
	} else
		strcpy(lab, name);
	icon(kind, x + (cw - IW) / 2, y);
	lx = x + (cw - n * FW) / 2;
	fill(lx - 2, y + IH + 1, lx + n * FW + 2, y + IH + 2 + FH, sel ? BLACK : WHITE);
	text(lx, y + IH + 1, lab, sel);
	if (sel)
		fill(x + (cw - IW) / 2, y, x + (cw - IW) / 2 + IW, y + IH, INVERT);
}

/* ---- folders: a directory's files, as icons ---- */

#define MAXENT	160
#define FCW	80		/* a cell */
#define FCH	44
#ifdef MACPLUS
#define FCOLS	4		/* (clear of the desktop's icons, on 512) */
#else
#define FCOLS	5
#endif
#define FROWS	5
#define SBW	15		/* the scroll bar */

struct ent {
	char name[24];
	u8 kind;
};

struct folder {
	char path[96];
	struct ent *e;
	int n, top, sel;	/* top: the first shown (a row's first) */
};

static void folder_load(struct folder *f)
{
	DIR *d = opendir(f->path);
	struct dirent *de;
	struct stat st;
	char full[128];
	int i, j;

	f->n = 0;
	if (!d)
		return;
	while ((de = readdir(d)) && f->n < MAXENT) {
		struct ent *e = &f->e[f->n];

		if (de->d_name[0] == '.')
			continue;
		strncpy(e->name, de->d_name, sizeof(e->name) - 1);
		e->name[sizeof(e->name) - 1] = 0;
		strcpy(full, f->path);
		if (full[strlen(full) - 1] != '/')
			strcat(full, "/");
		strncat(full, de->d_name, 60);
		if (stat(full, &st))
			e->kind = K_DOC;
		else if (S_ISDIR(st.st_mode))
			e->kind = K_DIR;
		else if (S_ISCHR(st.st_mode) || S_ISBLK(st.st_mode))
			e->kind = K_DEV;
		else if (S_ISREG(st.st_mode) && (st.st_mode & 0111))
			e->kind = K_APP;
		else
			e->kind = K_DOC;
		f->n++;
	}
	closedir(d);
	for (i = 1; i < f->n; i++)		/* by name */
		for (j = i; j > 0 && strcmp(f->e[j - 1].name, f->e[j].name) > 0; j--) {
			struct ent t = f->e[j];

			f->e[j] = f->e[j - 1];
			f->e[j - 1] = t;
		}
}

static void folder_draw(struct win *w, struct rect r)
{
	struct folder *f = w->data;
	int i, sx = w->x + FCOLS * FCW, rows = (f->n + FCOLS - 1) / FCOLS, th, ty;

	fill(r.x0, r.y0, r.x1, r.y1, WHITE);
	for (i = 0; i < FCOLS * FROWS && f->top + i < f->n; i++) {
		struct ent *e = &f->e[f->top + i];

		icon_cell(e->kind, e->name, w->x + i % FCOLS * FCW, w->y + 4 + i / FCOLS * FCH,
			  FCW, f->top + i == f->sel);
	}
	/* the scroll bar: arrows at its ends, and where we are in between */
	fill(sx, w->y, sx + 1, w->y + w->h, BLACK);
	fill(sx + 1, w->y + SBW, sx + SBW, w->y + w->h - SBW, GRAY);
	fill(sx + 1, w->y + SBW - 1, sx + SBW, w->y + SBW, BLACK);
	fill(sx + 1, w->y + w->h - SBW, sx + SBW, w->y + w->h - SBW + 1, BLACK);
	for (i = 0; i < 5; i++) {
		fill(sx + 7 - i, w->y + 4 + i, sx + 9 + i, w->y + 5 + i, BLACK);
		fill(sx + 7 - i, w->y + w->h - 5 - i, sx + 9 + i, w->y + w->h - 4 - i, BLACK);
	}
	if (rows > FROWS) {
		int track = w->h - 2 * SBW;

		th = track * FROWS / rows;
		ty = w->y + SBW + track * (f->top / FCOLS) / rows;
		fill(sx + 2, ty, sx + SBW - 1, ty + th, WHITE);
		frame(sx + 2, ty, sx + SBW - 1, ty + th, BLACK);
	}
}

static void folder_open(struct win *from, const char *path, const char *name);

static void folder_cell_redraw(struct win *w, int i)
{
	struct folder *f = w->data;
	int k = i - f->top;

	if (i < 0 || k < 0 || k >= FCOLS * FROWS || open_menu >= 0 || dragging)
		return;
	repaint(R(w->x + k % FCOLS * FCW, w->y + 4 + k / FCOLS * FCH,
		  w->x + k % FCOLS * FCW + FCW, w->y + 4 + k / FCOLS * FCH + FCH));
}

static void folder_click(struct win *w, int x, int y, int dbl)
{
	struct folder *f = w->data;
	int rows = (f->n + FCOLS - 1) / FCOLS, top = f->top, i;
	char full[128];

	if (x >= FCOLS * FCW) {			/* the scroll bar */
		if (y < SBW)
			top -= FCOLS;
		else if (y >= w->h - SBW)
			top += FCOLS;
		else if (y < w->h / 2)
			top -= FCOLS * FROWS;
		else
			top += FCOLS * FROWS;
		if (top > (rows - FROWS) * FCOLS)
			top = (rows - FROWS) * FCOLS;
		if (top < 0)
			top = 0;
		if (top != f->top) {
			f->top = top;
			win_redraw(w);
		}
		return;
	}
	i = f->top + (y - 4) / FCH * FCOLS + x / FCW;
	if (y < 4 || (y - 4) / FCH >= FROWS || i >= f->n)
		i = -1;
	if (dbl && i >= 0 && i == f->sel) {
		struct ent *e = &f->e[i];

		strcpy(full, f->path);
		if (full[strlen(full) - 1] != '/')
			strcat(full, "/");
		strncat(full, e->name, 60);
		if (e->kind == K_DIR)
			folder_open(w, full, e->name);
		else if (e->kind == K_APP && strcmp(e->name, "nugdesk"))
			run_in_terminal("", full, e->name);
		else if (e->kind == K_DOC)
			run_in_terminal("more ", full, e->name);
		return;
	}
	if (i != f->sel) {		/* just the two cells (quick: a double
					 * click's second is read soon) */
		int was = f->sel;

		f->sel = i;
		folder_cell_redraw(w, was);
		folder_cell_redraw(w, i);
	}
}

static void folder_close(struct win *w)
{
	struct folder *f = w->data;

	free(f->e);
	free(f);
}

static const struct win_ops folder_ops = { folder_draw, NULL, folder_close, folder_click, NULL };

static int nfolders;

static void folder_open(struct win *from, const char *path, const char *name)
{
	struct win *w = new_win(FCOLS * FCW + SBW, FROWS * FCH + 6, name, &folder_ops);
	struct folder *f = calloc(1, sizeof(*f));

	if (!w || !f || !(f->e = malloc(MAXENT * sizeof(struct ent)))) {
		free(w);
		if (f)
			free(f->e);
		free(f);
		return;
	}
	strncpy(f->path, path, sizeof(f->path) - 1);
	f->sel = -1;
	folder_load(f);
	w->data = f;
	w->x = (from ? from->x + 24 : 40 + 24 * nfolders) & ~7;
	w->y = (from ? from->y + 20 : MENU_H + TITLE_H + 20 + 20 * nfolders);
	if (w->x + w->w + 2 > SW - 72)
		w->x = 40;
	if (w->y + w->h + 2 > SH)
		w->y = MENU_H + TITLE_H + 20;
	nfolders = (nfolders + 1) % 4;
	win_add(w);
}

/* ---- the desktop's icons, down its right edge ---- */

static const struct {
	const char *name, *path;
	int kind;
} dicons[] = {
	{ "Nugget", "/", K_DISK },
	{ "RAM Disk", "/tmp", K_RAM },
};
#define NDICONS	(int)(sizeof(dicons) / sizeof(dicons[0]))
#define DIX	(SW - 76)
static int dsel = -1;

static int dicon_y(int i) { return MENU_H + 14 + 56 * i; }

static void draw_desk_icons(void)
{
	int i;

	for (i = 0; i < NDICONS; i++)
		icon_cell(dicons[i].kind, dicons[i].name, DIX, dicon_y(i), 72, i == dsel);
}

static void desk_click(int dbl)
{
	int i, was = dsel;

	for (i = 0; i < NDICONS; i++)
		if (mx >= DIX && mx < DIX + 72 && my >= dicon_y(i) && my < dicon_y(i) + IH + FH + 2)
			break;
	if (i == NDICONS)
		i = -1;
	if (dbl && i >= 0 && i == was) {
		folder_open(NULL, dicons[i].path, dicons[i].name);
		return;
	}
	dsel = i;
	if (was >= 0)
		repaint(R(DIX, dicon_y(was), DIX + 72, dicon_y(was) + IH + FH + 3));
	if (i >= 0)
		repaint(R(DIX, dicon_y(i), DIX + 72, dicon_y(i) + IH + FH + 3));
}

/* ---- the mouse: menus, dragging, the front window ---- */

static int quit;
static int drag_dx, drag_dy, drag_x, drag_y;	/* where its outline is */

static struct rect menu_box(int m)
{
	int n = 0, i, wid = 0;

	while (n < 6 && menus[m].items[n])
		n++;
	for (i = 0; i < n; i++)
		wid = max(wid, strlen(menus[m].items[i]));
	return R(menus[m].x - 6, MENU_H - 1, menus[m].x - 6 + (wid + 4) * FW, MENU_H + n * 14 + 1);
}

static void draw_menu(int m)
{
	struct rect b = menu_box(m), old = clip;
	int i;

	ptr_hide();
	clip = R(0, 0, SW, SH);
	fill(b.x0, b.y0, b.x1, b.y1, WHITE);
	frame(b.x0, b.y0, b.x1, b.y1, BLACK);
	fill(b.x1, b.y0 + 2, b.x1 + 1, b.y1 + 1, BLACK);
	fill(b.x0 + 2, b.y1, b.x1 + 1, b.y1 + 1, BLACK);
	for (i = 0; i < 6 && menus[m].items[i]; i++) {
		int y = MENU_H + i * 14;

		if (i == menu_item)
			fill(b.x0 + 1, y, b.x1 - 1, y + 14, BLACK);
		text(b.x0 + 2 * FW, y + 2, menus[m].items[i], i == menu_item);
	}
	fill(menus[m].x - 6, 0, menus[m].x + (int)strlen(menus[m].title) * FW + 6, MENU_H - 1, INVERT);
	clip = old;
}

static void close_menu(void)
{
	struct rect b = menu_box(open_menu);

	open_menu = -1;
	repaint(R(b.x0, 0, b.x1 + 1, b.y1 + 1));
}

static void menu_choose(int m, int item)
{
	if (m == 0 && item == 0)
		about();
	else if (m == 0 && item == 1)
		kill(1, SIGTERM);	/* (as reboot: init's) */
	else if (m == 0 && item == 2)
		kill(1, SIGUSR2);	/* (as poweroff) */
	else if (m == 0 && item == 3)
		quit = 1;
	else if (m == 1 && item == 0)
		new_terminal();
	else if (m == 1 && item == 1)
		nugmon();
	else if (m == 1 && item == 2)
		eyes();
}

static void outline(int x, int y, struct win *w)
{
	struct rect old = clip;

	ptr_hide();
	clip = R(0, 0, SW, SH);
	frame(x - 1, y - TITLE_H - 1, x + w->w + 1, y + w->h + 1, INVERT);
	clip = old;
}

/* a second click soon after one, at the same place in the same window */
static int double_click(struct win *w)
{
	static long long at;
	static int x, y;
	static struct win *in;
	long long t = now_ms();
	int dbl = t - at < 600 && in == w && mx - x < 5 && x - mx < 5 && my - y < 5 && y - my < 5;

	at = dbl ? 0 : t;
	x = mx;
	y = my;
	in = w;
	return dbl;
}

static void mouse_down(void)
{
	int i;

	if (my < MENU_H) {
		for (i = NMENUS - 1; i >= 0; i--)
			if (mx >= menus[i].x - 6 &&
			    mx < menus[i].x + (int)strlen(menus[i].title) * FW + 6)
				break;
		if (i >= 0) {
			open_menu = i;
			menu_item = -1;
			draw_menu(i);
		}
		return;
	}
	for (i = nwins - 1; i >= 0; i--) {
		struct win *w = wins[i];
		struct rect o = w_outer(w);

		if (mx < o.x0 || mx >= o.x1 || my < o.y0 || my >= o.y1)
			continue;
		win_raise(w);
		if (my >= w->y && my < w->y + w->h && mx >= w->x && mx < w->x + w->w) {
			if (w->ops->click)
				w->ops->click(w, mx - w->x, my - w->y, double_click(w));
			return;
		}
		if (my < w->y) {			/* the title bar */
			if (mx >= w->x + 6 && mx < w->x + 18 && my < w->y - 2) {
				win_close(w);
				return;
			}
			dragging = w;
			drag_dx = mx - w->x;
			drag_dy = my - w->y;
			drag_x = w->x;
			drag_y = w->y;
			outline(drag_x, drag_y, w);
		}
		return;
	}
	desk_click(double_click(NULL));		/* the desktop */
}

static void mouse_moved(void)
{
	if (open_menu >= 0) {
		struct rect b = menu_box(open_menu);
		int item = -1;

		if (mx >= b.x0 && mx < b.x1 && my >= MENU_H && my < b.y1 - 1)
			item = (my - MENU_H) / 14;
		if (item != menu_item) {
			menu_item = item;
			draw_menu(open_menu);
		}
	} else if (dragging) {
		int x = (mx - drag_dx) & ~7, y = max(MENU_H + TITLE_H + 1, my - drag_dy);

		if (x != drag_x || y != drag_y) {
			outline(drag_x, drag_y, dragging);
			drag_x = x;
			drag_y = y;
			outline(drag_x, drag_y, dragging);
		}
	}
}

static void mouse_up(void)
{
	if (open_menu >= 0) {
		int m = open_menu, item = menu_item;

		close_menu();
		if (item >= 0)
			menu_choose(m, item);
	} else if (dragging) {
		struct win *w = dragging;
		struct rect was = w_outer(w);


		outline(drag_x, drag_y, w);
		dragging = NULL;
		if (drag_x != w->x || drag_y != w->y) {
			w->x = drag_x;
			w->y = drag_y;
			repaint(was);
			repaint(w_outer(w));
		}
	}
}

static int button;

static void pointer_to(int x, int y, int b)
{
	x = min(SW - 1, max(0, x));
	y = min(SH - 1, max(0, y));
	if (x != mx || y != my) {
		ptr_hide();
		mx = x;
		my = y;
		mouse_moved();
	}
	if (b && !button)
		mouse_down();
	else if (!b && button)
		mouse_up();
	button = b;
}

/* ---- the test script ---- */

static char script_buf[2048], *script;	/* the next line, NULL: none */
static long long script_at;	/* ms: when its next line is due */

static long long now_ms(void)
{
	struct timeval tv;

	gettimeofday(&tv, NULL);
	return (long long)tv.tv_sec * 1000 + tv.tv_usec / 1000;
}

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

static void script_step(void)
{
	char out[128], *line, *p;
	int n = 0, x;

	if (script && !*script)
		script = NULL;			/* (done: no more waking for it) */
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
		else if (!strcmp(line, "dbl")) {	/* a double click, at once */
			pointer_to(mx, my, 1);
			pointer_to(mx, my, 0);
			pointer_to(mx, my, 1);
			pointer_to(mx, my, 0);
		}
		else if (!strncmp(line, "wait ", 5))
			script_at = now_ms() + num(&p);
		else if (!strncmp(line, "key ", 4) && front() && front()->ops->key) {
			for (p = line + 4, n = 0; *p && n < (int)sizeof(out); p++) {
				if (*p == '\\' && p[1]) {
					p++;
					out[n++] = *p == 'n' ? '\n' : *p == 'r' ? '\r' : *p == 'e' ? 033 : *p;
				} else
					out[n++] = *p;
			}
			front()->ops->key(front(), out, n);
		}
		ptr_show();
	}
}

/* ---- the clock in the menu bar ---- */

static void clock_tick(void)
{
	unsigned int m = (unsigned int)(time(NULL) % 86400) / 60;	/* (UTC) */
	char s[8], *p;

	p = put_num(s, m / 60, 2);
	*p++ = ':';
	*p++ = '0' + m % 60 / 10;
	*p++ = '0' + m % 10;
	*p = 0;
	if (strcmp(s, clock_text)) {
		strcpy(clock_text, s);
		repaint(R(SW - 80, 0, SW, MENU_H));
	}
}

/* ---- the loop ---- */

/* ---- going down (the power key: init's TERM) ---- */

static volatile sig_atomic_t going_down;

static void on_term(int sig)
{
	going_down = 1;
}

/* a notice in the middle of the screen, until the power goes (or init's
 * KILL, for a restart) */
static void shutdown_notice(void)
{
	char *what = slurp("/tmp/.shutdown");
#ifdef MACPLUS
	const char *l1 = "The Macintosh is shutting down.", *l2 = "";
#else
	const char *l1 = "The Lisa is shutting down.", *l2 = "It will switch itself off.";
#endif
	int bw = 300, bh = 64, bx = (SW - bw) / 2, by = (SH - bh) / 2, i;

	if (!strncmp(what, "reboot", 6)) {
		l1 = "The " MACHINE " is restarting.";
		l2 = "";
	} else if (!strncmp(what, "halt", 4)) {
		l1 = "The " MACHINE " is stopping.";
		l2 = "";
	}
	ptr_hide();
	clip = R(0, 0, SW, SH);
	fill(bx, by, bx + bw, by + bh, WHITE);
	frame(bx, by, bx + bw, by + bh, BLACK);
	frame(bx + 3, by + 3, bx + bw - 3, by + bh - 3, BLACK);
	/* the Lisa's Wait: a black triangle, its point down */
	for (i = 0; i < 12; i++)
		fill(bx + 20 + i, by + 18 + i, bx + 44 - i, by + 19 + i, BLACK);
	text(bx + 60, by + 18, l1, 0);
	text(bx + 60, by + 34, l2, 0);
	for (;;)
		pause();
}

static struct termios saved;
static int vt = -1;		/* the console in front (graphics mode while we run) */

static void restore(void)
{
	ioctl(vt, KDSETMODE, KD_TEXT);
	tcsetattr(0, TCSANOW, &saved);
	write(1, "\033[H\033[J", 6);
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
	mice = open("/dev/input/mice", O_RDONLY | O_NONBLOCK);
	if (sc)
		script_load(sc);
	tcgetattr(0, &saved);
	raw = saved;
	cfmakeraw(&raw);
	tcsetattr(0, TCSANOW, &raw);
	/* the console in front, not ours alone: its text and the kernel's
	 * messages not drawn while the desktop is there */
	vt = open("/dev/tty0", O_RDWR);
	ioctl(vt, KDSETMODE, KD_GRAPHICS);
	signal(SIGPIPE, SIG_IGN);
	{
		struct sigaction sa;

		memset(&sa, 0, sizeof(sa));
		sa.sa_handler = on_term;	/* (no SA_RESTART: select returns) */
		sigaction(SIGTERM, &sa, NULL);
	}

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
		for (i = 0; i < nwins; i++)
			if (wins[i]->ops->tick) {	/* (NugMon, Eyes) */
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
					continue;		/* (not a first byte) */
				mbuf[mn++] = c;
				if (mn == 3) {
					mn = 0;
					pointer_to(mx + (signed char)mbuf[1],
						   my - (signed char)mbuf[2], mbuf[0] & 1);
				}
			}
		}
		if (n > 0 && keys && FD_ISSET(0, &rd)) {
			int k = read(0, buf, sizeof(buf));

			if (k == 0)
				keys = 0;	/* (no keyboard: /dev/null, a test) */

			/* Option-N, -W, -Q (the console's Escape and the key):
			 * a terminal, close, quit -- without the mouse too */
			if (k == 2 && buf[0] == 033 && (buf[1] == 'n' || buf[1] == 'N'))
				new_terminal();
			else if (k == 2 && buf[0] == 033 && (buf[1] == 'w' || buf[1] == 'W')) {
				if (front())
					win_close(front());
			} else if (k == 2 && buf[0] == 033 && (buf[1] == 'q' || buf[1] == 'Q'))
				quit = 1;
			else if (k > 0 && front() && front()->ops->key)
				front()->ops->key(front(), buf, k);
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
		for (i = 0; i < nwins; i++)		/* (what waited, too) */
			if (wins[i]->ops == &term_ops)
				term_flush(wins[i]);
		while (waitpid(-1, NULL, WNOHANG) > 0)
			;
		for (i = 0; i < nwins; i++)
			if (wins[i]->ops->tick)
				wins[i]->ops->tick(wins[i]);
		script_step();
		clock_tick();
		ptr_show();
	}
	while (nwins)
		win_close(wins[nwins - 1]);
	restore();
	return 0;
}
