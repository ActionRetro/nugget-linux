/*
 * Chuck-a Puck: air hockey against the computer, for the desktop
 * (nugapp.h): an app of its own, which on the Lisa lives in the ProFile's
 * Games folder.
 *
 * The table is seen from your end, in perspective: your paddle in the near
 * half, the opponent's in the far half (the same paddle, but yours inverts
 * what's under it, its black the table's lines in white), a goal in the
 * middle of each end. Your paddle follows the mouse, and how fast it's
 * moving when it meets the puck is how hard the puck goes. First to 7.
 * P (or Escape) pauses, N starts again, F shows the frames a second, A
 * has the computer play your paddle too, Command-Q and -W close.
 *
 * The game is a flat table, TW by TL units, in 1/256 units for the
 * physics; drawing goes through tables made once (each depth's screen row
 * and scale), so placing a thing is a few short multiplies. Each frame
 * only the boxes the things moved through are made again, in a bitmap
 * (the table's lines, then the things, far to near) sent at once. The
 * frame loop -- the clock, the screen drawn on
 * directly, the mouse read here in play -- is Bricks's (bricks.c).
 */
#include <string.h>
#include <stdlib.h>
#include <time.h>
#include <unistd.h>
#include <sched.h>
#include <fcntl.h>
#include <sys/ioctl.h>
#include <linux/fb.h>
#include "nugapp.h"

#define FRAME	40			/* ms a frame (the Lisa's tick) */
#define STEP	8			/* ms a physics step (a power of 2: shifts) */
#define STEP_SH	3
#define WIN_AT	7			/* the points that win */

/* the table, in units: x -TW/2..TW/2 across, y 0 (your end) to TL */
#define TW	400
#define TL	720
#define GOAL	70			/* a goal's half-width */
#define PUCK_R	16
#define PAD_R	32			/* (a sixth of the table across) */

static int win, fh;
static int ww, wh, fy;			/* the window, the status line's foot */
static int cx, yn, yf, hn, hf;		/* the table's middle, near and far rows, half-widths */

/* each depth (0..TL): its screen row, and x's scale (1/256 pixel a unit) */
static short row_z[TL + 1], xm_z[TL + 1];
/* each screen row: its depth (for the mouse), and the table's edges */
#define MAXH	400
static short z_row[MAXH], edge_l[MAXH], edge_r[MAXH];
static int yc;				/* the middle line's row */

/* 16 * 256 / (ry + 1): row dy's place in circ, by a multiply (a 68000's
 * divide is a library call, a few hundred cycles, and this was one a row) */
#define MAXRY	64
static unsigned short inv_ry[MAXRY];

/* ---- the game's state ---- */

struct thing {
	long x, y;			/* 1/256 unit */
	long vx, vy;			/* 1/256 unit a ms */
	int r;				/* radius, units */
	int kind;			/* 0 the puck, 1 yours, 2 theirs */
	int bx0, by0, bx1, by1;		/* (the box drawn; bx0 < 0: none) */
	int sx, sy, rx, ry;		/* (this frame: its middle, its half-sizes) */
	int h, krx, kry, kh;		/* (and its heights: the puck's side or a paddle's
					 * base; a paddle's knob's half-sizes and height) */
	int nx0, ny0, nx1, ny1;		/* (this frame's box) */
};
static struct thing puck, you, them;
static long you_tx, you_ty;		/* where the mouse puts your paddle */
static int you_score, them_score;
static int running, paused, over, started;
static long point_t;			/* (a goal: the next serve then) */
static int point_to;			/* (who served next: 1 you, 2 them) */
static const char *said;		/* (the status line's message) */

/* the opponent: their speed (1/256 unit a ms), reaction (ms), aim error (units) */
static const char *them_name = "Gus";
static int them_speed = 150, them_react = 150, them_err = 24;
static long them_tx, them_ty, them_t;

static int show_fps, fps, frames;
/* (F's numbers too, a second's: frames something was drawn in, the mouse's
 * moves, the ms each such frame's drawing took) */
static int f_drawn, f_moves, f_ms, n_drawn, n_moves, n_rend;
static long t_draw;
static int in_flight;			/* (through the desktop: a frame not yet drawn) */
static long flight_t;	/* (F: the time in each, a second) */
static int demo;			/* (A: it plays your paddle too) */
static long demo_t;
static long fps_t;

/* 16 by 16 bits, by the 68000's own instructions (gcc -Os calls a
 * library's 32-bit multiply for an int's, ~200 cycles, even when both are
 * small) */
static inline unsigned long mulu16(unsigned short a, unsigned short b)
{
	unsigned long r = a;

	__asm__("mulu.w %1,%0" : "+d" (r) : "dm" (b));
	return r;
}

static inline long muls16(short a, short b)
{
	long r = a;

	__asm__("muls.w %1,%0" : "+d" (r) : "dm" (b));
	return r;
}

/*
 * The time. On the Plus, from the screen's blanks (macplusfb's count, read
 * where the kernel keeps it: 16.6 ms each): the system's clock moves only
 * a tick at a time, 40 ms -- a frame between ticks saw no time pass, the
 * paddle not moved though the mouse had, then 40 ms at once: everything in
 * jumps, 25 a second, whatever the frames. Elsewhere (the Lisa), the
 * clock.
 */
#define MACPLUSFB_VBLADDR	_IOR('F', 0x95, unsigned long)
static volatile unsigned long *vblp;
static unsigned long vbl0;

static int fbfd = -1;
static unsigned long fb_base;		/* (the screen's first byte) */

static void clock_open(void)
{
	unsigned long a = 0;
	struct fb_fix_screeninfo fix;

	fbfd = open("/dev/fb0", O_RDWR);
	if (fbfd >= 0 && ioctl(fbfd, MACPLUSFB_VBLADDR, &a) == 0 && a) {
		vblp = (volatile unsigned long *)a;
		vbl0 = *vblp & 0x7fffffff;
	}
	if (fbfd >= 0 && ioctl(fbfd, FBIOGET_FSCREENINFO, &fix) == 0)
		fb_base = fix.smem_start;
}

/*
 * The beam: the Plus shows the screen top to bottom, 60 times a second,
 * as it's being drawn on -- a thing drawn while the beam goes over it is
 * seen half where it was, half where it is (torn), for a frame. So what's
 * drawn on the screen itself is drawn where the beam isn't: before it
 * gets there, or behind it (macplusfb's MACPLUSFB_BEAM says where it is,
 * to some 7 rows). Not had (the Lisa; the single disk's kernel): drawn
 * at once, as before.
 */
#define MACPLUSFB_BEAM		_IOR('F', 0x96, int)
static int beam_ok = 1;
static int row_cost = 256;		/* (beam rows a row of ours takes to draw, 8.8:
					 * measured as it's drawn) */

static int beam(void)
{
	int r;

	if (fbfd < 0 || !beam_ok || !fb_base || ioctl(fbfd, MACPLUSFB_BEAM, &r) != 0) {
		beam_ok = 0;
		return -1000;
	}
	return r;
}

/* the screen's rows a to c - 1 about to be drawn: first, the beam out of
 * the way -- it's past them; or it won't get to them before they're done;
 * or (drawn no faster than it goes) it's already started down them, ahead */
static void beam_clear(int a, int c)
{
	int b, d, n;

	if (!beam_ok || a >= c)
		return;
	d = ((c - a) * row_cost >> 8) + 2;
	for (n = 0; n < 400; n++) {
		if ((b = beam()) == -1000)
			return;
		if (b >= c + 8 || b + d + 8 <= a || (row_cost >= 256 && b >= a + 8 && b < 342))
			return;
	}
}

/* (rows drawn from beam b0 to now: how long a row takes, kept) */
static void beam_took(int b0, int rows)
{
	int b1 = beam();

	if (b0 > -1000 && b1 > b0 && rows > 4) {
		int c = ((b1 - b0) << 8) / rows;

		row_cost = (row_cost * 3 + c) >> 2;
	}
}

static int classic;			/* (C: your paddle a square that inverts what's under it,
					 * as Shufflepuck's) */

/* (bits x0 to x1 - 1 of a row inverted) */
static void invert_bits(unsigned char *row, int x0, int x1)
{
	int b0, b1, i;
	unsigned char m0, m1;

	if (x1 <= x0)
		return;
	b0 = x0 >> 3, b1 = (x1 - 1) >> 3;
	m0 = 0xff >> (x0 & 7), m1 = 0xff << (7 - ((x1 - 1) & 7));
	if (b0 == b1) {
		row[b0] ^= m0 & m1;
		return;
	}
	row[b0] ^= m0;
	for (i = b0 + 1; i < b1; i++)
		row[i] ^= 0xff;
	row[b1] ^= m1;
}

static long now_ms(void)
{
	struct timespec t;

	if (vblp)
		return (long)((*vblp & 0x7fffffff) - vbl0) * 133 >> 3;
	clock_gettime(CLOCK_MONOTONIC, &t);
	return t.tv_sec * 1000L + t.tv_nsec / 1000000L;
}

/* ---- the table's picture ---- */

static void make_tables(void)
{
	/* s(z): the scale at depth z, 256 near, hf/hn far: 1 / (1 + a z / TL) */
	long a = (long)hn * 256 / hf - 256;	/* (a, 1/256) */
	long s_far = 256L * 256 / (256 + a);
	int z, y;

	for (z = 0; z <= TL; z++) {
		long s = 256L * 256 * TL / (256L * TL + a * z);

		row_z[z] = yn - (int)((long)(yn - yf) * (256 - s) / (256 - s_far));
		xm_z[z] = (int)(s * hn * 256 / ((TW / 2) * 256L));
	}
	for (y = 0; y < MAXH; y++)
		z_row[y] = -1, edge_l[y] = edge_r[y] = -1;
	for (z = TL; z >= 0; z--) {		/* (far to near: a row's nearest depth) */
		y = row_z[z];
		if (y >= 0 && y < MAXH) {
			int hw = (TW / 2) * xm_z[z] >> 8;

			z_row[y] = z;
			edge_l[y] = cx - hw - 2;
			edge_r[y] = cx + hw + 2;
		}
	}
	/* (rows a depth skipped: the one below's) */
	for (y = yn - 1; y >= yf; y--)
		if (z_row[y] < 0)
			z_row[y] = z_row[y + 1], edge_l[y] = edge_l[y + 1], edge_r[y] = edge_r[y + 1];
	yc = row_z[TL / 2];
	for (y = 0; y < MAXRY; y++)
		inv_ry[y] = 16 * 256 / (y + 1);
}

/*
 * Drawing: what changed is made in a bitmap -- white, the table's lines,
 * the things far to near -- and sent at once (nug_bits): no flicker, and
 * one copy where a row at a time took a few fills a row. A tile at a time,
 * TILE_W by TILE_H; lined up with the screen's bytes when drawn on directly
 * (a row a memcpy then).
 */
#define TILE_W	384
#define TILE_H	96
static unsigned short *tilebuf;	/* ([TILE_H * TILE_W / 16], allocated: see bg) */
static int t_x0, t_y0, t_w, t_h, t_stride;	/* (the tile: where, a row's bytes) */
static unsigned char *t_buf;		/* (tilebuf at the start: main) */
static unsigned char *cur_row;			/* (row cur_y's, in the tile) */
static int cur_y = -1;

/*
 * Each thing's rows as spans (from its middle: x0, x1, color, up to 4 a
 * row), worked out again only when its size changes -- a paddle moving
 * across at a depth keeps its spans, and a frame is only the spans put in
 * the tile (put records them, while rec_t is set).
 */
#define SPANS	4
#define SPR_H	64
struct spans {
	int key[7];			/* (the size they were made for) */
	int h;				/* (rows, from the thing's box's top: ny0 - sy) */
	signed char n[SPR_H];
	short x0[SPR_H][SPANS], x1[SPR_H][SPANS];
	unsigned char c[SPR_H][SPANS];
};
static struct spans spn[3];
static struct spans *rec_s;		/* (put: record, into this) */
static int rec_r, rec_sx;

/* bits a to b - 1 of row made pat's; a thing's spans in a row at once; a
 * row copied (puckspan.S: by hand) */
void span(unsigned char *row, long a, long b, long pat);
void row_spans(unsigned char *row, const short *x0, const short *x1, const unsigned char *c,
	       long n, long off, long w, long gray);
void row_copy(unsigned char *dst, const unsigned char *src, long n);
void sprite_put(unsigned char *dst, const unsigned char *im, const unsigned char *b, long n);
void paint_row(unsigned char *dst, const unsigned char *bg, const unsigned char *im,
	       const unsigned char *b, long n);

/* row y, x0 to x1, in the tile: black, white or gray (a checkerboard) */
static void put(int y, int x0, int x1, int color)
{
	unsigned char *row;

	if (rec_s) {				/* (recording a thing's spans) */
		int k = rec_s->n[rec_r];

		if (k < SPANS && x0 < x1) {
			rec_s->x0[rec_r][k] = x0 - rec_sx;
			rec_s->x1[rec_r][k] = x1 - rec_sx;
			rec_s->c[rec_r][k] = color;
			rec_s->n[rec_r] = k + 1;
		}
		return;
	}
	if (y == cur_y)
		row = cur_row;
	else if (y < t_y0 || y >= t_y0 + t_h)
		return;
	else
		row = t_buf + mulu16(y - t_y0, t_stride);
	if (x0 < t_x0)
		x0 = t_x0;
	if (x1 > t_x0 + t_w)
		x1 = t_x0 + t_w;
	if (x0 >= x1)
		return;
	span(row, x0 - t_x0, x1 - t_x0,
	     color == NUG_BLACK ? 0xff : color == NUG_WHITE ? 0 : ((t_x0 + y) & 1 ? 0x55 : 0xaa));
}

/* the table's black in row y, from x0 to x1 (the edges, the ends, the middle line) */
static void table_row(int y, int x0, int x1)
{
	int l, r;

	if (y < yf || y > yn + 1)
		return;
	l = edge_l[y < yn ? y : yn], r = edge_r[y < yn ? y : yn];
	if (y <= yf + 1 || y >= yn) {		/* (an end: the goal a gap in it) */
		int z = y <= yf + 1 ? TL : 0;
		int g = GOAL * xm_z[z] >> 8;
		int a = l > x0 ? l : x0, b = cx - g < x1 ? cx - g : x1;

		if (a < b)
			put(y, a, b, NUG_BLACK);
		a = cx + g > x0 ? cx + g : x0, b = r < x1 ? r : x1;
		if (a < b)
			put(y, a, b, NUG_BLACK);
		return;
	}
	if (y == yc) {				/* (the middle line, dashed: 4 on, 4 off) */
		int a = l > x0 ? l : x0, b = r < x1 ? r : x1, x;

		for (x = a & ~7; x < b; x += 8) {
			int d0 = x > a ? x : a, d1 = x + 4 < b ? x + 4 : b;

			if (d0 < d1)
				put(y, d0, d1, NUG_BLACK);
		}
	}
	/* (the sides: 2 pixels each) */
	if (l + 2 > x0 && l < x1)
		put(y, l > x0 ? l : x0, l + 2 < x1 ? l + 2 : x1, NUG_BLACK);
	if (r > x0 && r - 2 < x1)
		put(y, r - 2 > x0 ? r - 2 : x0, r < x1 ? r : x1, NUG_BLACK);
}

/* ---- the things on it ---- */

/* sqrt(1 - (k/16)^2), 1/256: an ellipse's half-width at row k/16 of its half-height */
static const unsigned char circ[17] = {
	255, 255, 254, 252, 250, 246, 242, 237, 230, 223, 214, 203, 190, 174, 154, 125, 0
};

/*
 * Where it is on the screen: its middle, and its half-sizes. Its size in
 * steps (each ZQ units of depth one size): moved nearer or further, each
 * size anew was its shape worked out again (your paddle's, its pictures
 * too) -- a frame or more each, and the paddle jumped as the mouse moved
 * up and down. So few sizes, each made once and kept; where it is, still
 * to the pixel.
 */
#define ZQ	40

static void place(const struct thing *t, int *sx, int *sy, int *rx, int *ry)
{
	int z = t->y >> 8, x = t->x >> 8, a, b, zs;

	if (z < 0)
		z = 0;
	if (z > TL)
		z = TL;
	*sx = cx + (muls16(x, xm_z[z]) >> 8);
	*sy = row_z[z];
	zs = z / ZQ * ZQ + ZQ / 2;		/* (the middle of its step) */
	if (zs > TL)
		zs = TL;
	*rx = mulu16(t->r, xm_z[zs]) >> 8;
	z = zs;
	a = z - t->r < 0 ? 0 : z - t->r;
	b = z + t->r > TL ? TL : z + t->r;
	*ry = (row_z[a] - row_z[b]) >> 1;
	if (*ry < 1)
		*ry = 1;
}

/* an ellipse's half-width in row dy of it */
static int half_w(int rx, int ry, int dy)
{
	int k;

	if (dy < 0)
		dy = -dy;
	if (ry >= MAXRY)
		ry = MAXRY - 1;
	k = mulu16(dy, inv_ry[ry]) >> 8;
	if (k > 16)
		k = 16;
	return mulu16(rx, circ[k]) >> 8;
}

/*
 * The things are short cylinders seen from above and in front: a top (an
 * ellipse) raised h rows over the base's, and the side between. The puck:
 * gray on top, black around. A paddle: a low black base and a knob standing
 * on it, white on top (yours the same, its black put in inverted: sprite_of).
 */
static void cyl_row(int y, int sx, int base, int rx, int ry, int h, int side, int top)
{
	int ct = base - h, w, dt;

	if (y < ct - ry || y > base + ry)
		return;
	if (y < ct)
		w = half_w(rx, ry, y - ct);
	else if (y <= base)
		w = rx;
	else
		w = half_w(rx, ry, y - base);
	put(y, sx - w, sx + w + 1, side);
	dt = y - ct;
	if (top != side && ry >= 2 && dt > -ry && dt < ry) {	/* (its top, inside a black rim) */
		w = half_w(rx, ry, dt) - 1;
		if (w > 0)
			put(y, sx - w, sx + w, top);
	}
}

/* a thing's heights: the puck's side, a paddle's base and knob */
static int puck_h(int rx) { return rx / 4 > 1 ? rx / 4 : 1; }
static int base_h(int rx) { return rx / 6 > 1 ? rx / 6 : 1; }
static int knob_h(int rx) { return rx / 2 > 2 ? rx / 2 : 2; }
static int knob_r(int r) { return r * 2 / 5 > 1 ? r * 2 / 5 : 1; }

/* its heights, this frame's (once a frame: they're divides), and its top row */
static int thing_top(struct thing *t, int sy, int rx, int ry)
{
	int a, b;

	if (t->kind == 0) {
		t->h = puck_h(rx);
		return sy - t->h - ry;
	}
	t->h = base_h(rx);
	t->krx = knob_r(rx);
	t->kry = knob_r(ry);
	t->kh = knob_h(rx);
	a = sy - t->h - ry;
	b = sy - t->h - t->kh - t->kry;
	return a < b ? a : b;
}

/* one row of a thing, in the tile */
static void draw_row(const struct thing *t, int y)
{
	int sx = t->sx, sy = t->sy, rx = t->rx, ry = t->ry, hb = t->h;

	if (t->kind == 0) {
		cyl_row(y, sx, sy, rx, ry, hb, NUG_BLACK, NUG_GRAY);
		return;
	}
	cyl_row(y, sx, sy, rx, ry, hb, NUG_BLACK, NUG_BLACK);
	cyl_row(y, sx, sy - hb, t->krx, t->kry, t->kh, NUG_BLACK, NUG_WHITE);
}

static int overlap(const int *a, const int *b)
{
	return a[0] < b[2] && b[0] < a[2] && a[1] < b[3] && b[1] < a[3];
}

static struct thing *order[3];		/* (this frame's, far to near) */


static void make_spans(struct thing *t, struct spans *sp)
{
	int key[7] = { t->kind, t->rx, t->ry, t->h, t->krx, t->kry, t->kh }, r;

	if (!memcmp(key, sp->key, sizeof(key)))
		return;
	memcpy(sp->key, key, sizeof(key));
	sp->h = t->ny1 - t->ny0 < SPR_H ? t->ny1 - t->ny0 : SPR_H;
	rec_s = sp;
	rec_sx = t->sx;
	for (r = 0; r < sp->h; r++) {
		rec_r = r;
		sp->n[r] = 0;
		draw_row(t, t->ny0 + r);
	}
	rec_s = NULL;
}

/*
 * Your paddle, as pictures: at each size (as it comes nearer or goes
 * further) its rows drawn once from its spans into a mask and its bits --
 * the mask only its white (and gray), what's under it put back; its black
 * not in the mask, so what's under it is kept and inverted (the bits, put
 * in with an exclusive or) --
 * twice, for the gray's two ways of lining up -- and kept (the last
 * NSPR sizes); a frame puts each row in with sprite_put, a call a row, not
 * a call a span (it's the biggest thing, and the one moved most).
 */
#define NSPR	9
struct sprite {
	int key[7];			/* (the spans' size it was made from) */
	int h, nb, left;		/* rows, bytes a row, its left from the middle */
	unsigned char *m, *b;		/* mask, then bits (gray one way, then the other) */
	unsigned char *sh[8];		/* (shifted right 0-7, made when first wanted: a
					 * row nb + 1 bytes; the mask inverted, then the
					 * two bits) */
	long used;
};
static struct sprite sprs[NSPR];
static struct sprite *you_spr;		/* (this frame's) */
static long spr_clock;

/* the picture of a size (as the spans' key), if it's been made */
static struct sprite *sprite_find(const int *key)
{
	int i;

	for (i = 0; i < NSPR; i++)
		if (sprs[i].m && !memcmp(sprs[i].key, key, sizeof(sprs[i].key))) {
			sprs[i].used = ++spr_clock;
			return &sprs[i];
		}
	return NULL;
}

static struct sprite *sprite_of(const struct spans *sp)
{
	struct sprite *s = sprite_find(sp->key);
	int i, r, k, left = 32767, right = -32767, sz;

	if (s)
		return s;
	for (i = 0; i < NSPR; i++)		/* (a free one, else the oldest) */
		if (!s || !sprs[i].m || (s->m && sprs[i].used < s->used))
			s = &sprs[i];
	free(s->m);
	s->m = NULL;
	for (i = 0; i < 8; i++) {
		free(s->sh[i]);
		s->sh[i] = NULL;
	}
	for (r = 0; r < sp->h; r++)
		for (k = 0; k < sp->n[r]; k++) {
			if (sp->x0[r][k] < left)
				left = sp->x0[r][k];
			if (sp->x1[r][k] > right)
				right = sp->x1[r][k];
		}
	if (left >= right)
		return NULL;
	s->h = sp->h;
	s->left = left;
	s->nb = (right - left + 7) >> 3;
	sz = s->h * s->nb;
	if (!(s->m = calloc(3, sz)))
		return NULL;
	s->b = s->m + sz;
	for (r = 0; r < s->h; r++)
		for (k = 0; k < sp->n[r]; k++) {
			int a = sp->x0[r][k] - left, e = sp->x1[r][k] - left, c = sp->c[r][k], v;

			if (a >= e)
				continue;
			span(s->m + r * s->nb, a, e, c == NUG_BLACK ? 0 : 0xff);
			for (v = 0; v < 2; v++)
				span(s->b + v * sz + r * s->nb, a, e,
				     c == NUG_BLACK ? 0xff : c == NUG_WHITE ? 0 : v ? 0x55 : 0xaa);
		}
	memcpy(s->key, sp->key, sizeof(s->key));
	s->used = ++spr_clock;
	return s;
}

/* its rows shifted right k bits (each a byte longer), once, kept */
static unsigned char *sprite_shift(struct sprite *s, int k)
{
	int sz = s->h * s->nb, nb1 = s->nb + 1, r, j, pl;
	unsigned char *d;

	if (s->sh[k])
		return s->sh[k];
	if (!(d = malloc(3 * s->h * nb1)))
		return NULL;
	for (pl = 0; pl < 3; pl++) {
		const unsigned char *src = s->m + pl * sz;
		unsigned char *o = d + pl * s->h * nb1;

		for (r = 0; r < s->h; r++, src += s->nb, o += nb1) {
			unsigned int carry = 0;

			for (j = 0; j < nb1; j++) {
				unsigned int v = j < s->nb ? src[j] : 0;

				o[j] = (carry << (8 - k)) | (v >> k);
				carry = v;
			}
			if (!pl)		/* (the mask: inverted, its 1s what's kept) */
				for (j = 0; j < nb1; j++)
					o[j] = ~o[j];
		}
	}
	return s->sh[k] = d;
}

/*
 * The table's own picture, its lines on white, made once (again if the
 * window moves: it's lined up with the screen's bytes, as the tiles are):
 * a tile's rows start as copies of it, and only the things go on top.
 */
#define BG_H	200
#define BG_B	72
static unsigned char *bg;		/* (BG_H * BG_B, allocated: in the program's data
					 * it took its block past 32 KB) */
static int bg_x0, bg_ox = -1, bg_stride;

static void make_bg(int ox)
{
	unsigned char *sb = t_buf;
	int sx0 = t_x0, sy0 = t_y0, sw = t_w, sh = t_h, ss = t_stride, y;

	bg_ox = ox;
	bg_x0 = (8 - (ox & 7)) & 7;		/* (on a screen byte) */
	bg_stride = ((ww - bg_x0 + 7) >> 3) + 2;
	if (bg_stride > BG_B)
		bg_stride = BG_B;
	t_buf = bg, t_x0 = bg_x0, t_y0 = yf, t_w = (bg_stride - 2) * 8, t_stride = bg_stride;
	t_h = yn + 2 - yf < BG_H ? yn + 2 - yf : BG_H;
	memset(bg, 0, BG_H * BG_B);
	for (y = yf; y < yf + t_h; y++) {
		cur_y = y;
		cur_row = bg + mulu16(y - yf, bg_stride);
		table_row(y, t_x0, t_x0 + t_w);
	}
	cur_y = -1;
	t_buf = sb, t_x0 = sx0, t_y0 = sy0, t_w = sw, t_h = sh, t_stride = ss;
}

static int win_row0 = -1;		/* (the window's top on the screen, drawn on directly) */

/* x0, y0 to x1, y1 made and sent, a tile at a time */
static void render(int x0, int y0, int x1, int y1)
{
	n_rend++;
	int ox = nug_screen_x(win), x, y, i, n;
	struct { struct spans *sp; struct sprite *spr; int y0, y1, off;
		 const unsigned char *im, *b; int first, j0, n, pl; } in[3];

	if (ox != bg_ox)
		make_bg(ox);

	if (y0 < fy)
		y0 = fy;
	if (y1 > wh)
		y1 = wh;
	if (x0 < 0)
		x0 = 0;
	if (x1 > ww)
		x1 = ww;
	if (x0 >= x1 || y0 >= y1)
		return;
	x0 = ((x0 + ox) & ~7) - ox;		/* (on a screen byte, as the table's picture) */
	if (x0 < bg_x0)
		x0 = bg_x0;
	for (t_y0 = y0; t_y0 < y1; t_y0 += TILE_H)
		for (x = x0; x < x1; x += TILE_W) {
			t_x0 = x;
			t_w = x1 - x < TILE_W ? x1 - x : TILE_W;
			t_w = (t_w + 7) & ~7;
			if (t_x0 + t_w > ww)
				t_w = ww - t_x0;
			t_h = y1 - t_y0 < TILE_H ? y1 - t_y0 : TILE_H;
			t_stride = ((t_w + 15) >> 4) << 1;
			t_buf = (unsigned char *)tilebuf;
			/* (each thing in this tile: its rows, its spans, where they go --
			 * looked up once, not each row: the globals each a load through
			 * the data's table here, -msep-data) */
			for (i = n = 0; i < 3; i++) {
				struct thing *t = order[i];

				if (t->nx1 <= t_x0 || t->nx0 >= t_x0 + t_w || (classic && t == &you))
					continue;
				in[n].sp = &spn[t->kind];
				in[n].spr = t == &you ? you_spr : NULL;
				in[n].y0 = t->ny0;
				in[n].y1 = t->ny0 + in[n].sp->h;
				in[n].off = t->sx - t_x0;
				if (in[n].spr) {
					struct sprite *p = in[n].spr;
					int o = in[n].off + p->left, nb1 = p->nb + 1, j1;
					const unsigned char *d = sprite_shift(p, o & 7);

					in[n].y1 = t->ny0 + p->h;
					in[n].off = o;		/* (its picture's left, in the tile) */
					in[n].first = o >> 3;	/* (its first byte there: maybe < 0) */
					in[n].j0 = in[n].first < 0 ? -in[n].first : 0;
					j1 = t_stride - in[n].first < nb1 ? t_stride - in[n].first : nb1;
					in[n].n = j1 - in[n].j0;
					in[n].pl = p->h * nb1;
					in[n].im = d;
					in[n].b = d + in[n].pl;
					if (!d)
						in[n].spr = NULL, in[n].off = t->sx - t_x0;
				}
				n++;
			}
			for (y = t_y0; y < t_y0 + t_h; y++) {
				unsigned char *row = t_buf + mulu16(y - t_y0, t_stride);
				long gray = (t_x0 + y) & 1 ? 0x55 : 0xaa;

				/* (the table's row, then each thing's spans on it) */
				if (y >= yf && y < yf + BG_H && y <= yn + 1)
					row_copy(row, bg + mulu16(y - yf, bg_stride) + ((t_x0 - bg_x0) >> 3), t_stride);
				else
					memset(row, 0, t_stride);
				for (i = 0; i < n; i++)
					if (y >= in[i].y0 && y < in[i].y1) {
						struct spans *sp = in[i].sp;
						struct sprite *p = in[i].spr;
						int r = y - in[i].y0;

						if (p) {	/* (the gray as the screen's: (x + y) even, black) */
							int o = mulu16(r, p->nb + 1) + in[i].j0;

							if (in[i].n > 0)
								sprite_put(row + in[i].first + in[i].j0, in[i].im + o,
									   in[i].b + ((t_x0 + in[i].off + y) & 1 ? in[i].pl : 0) + o,
									   in[i].n);
						} else
							row_spans(row, sp->x0[r], sp->x1[r], sp->c[r], sp->n[r],
								  in[i].off, t_w, gray);
					}
				if (classic && y >= you.ny0 && y < you.ny1)	/* (your square: over all) */
					invert_bits(row, you.nx0 - t_x0 < 0 ? 0 : you.nx0 - t_x0,
						    you.nx1 - t_x0 > t_w ? t_w : you.nx1 - t_x0);
			}
			if (win_row0 >= 0 && nug_direct(win)) {
				int b0;

				beam_clear(win_row0 + t_y0, win_row0 + t_y0 + t_h);
				b0 = beam();
				nug_bits(win, t_x0, t_y0, t_w, t_h, tilebuf, NUG_COPY);
				beam_took(b0, t_h);
			} else
				nug_bits(win, t_x0, t_y0, t_w, t_h, tilebuf, NUG_COPY);
		}
}

/*
 * Your paddle's pictures, every size it has in your half (ZQ's steps) and
 * every shift, made as the game opens: made as it first came to each,
 * mid-game, each was a pause of a frame or more -- the paddle jumped.
 */
static void sprites_all(void)
{
	struct thing t = you;
	int z;

	for (z = PAD_R; z <= TL / 2 - PAD_R + ZQ; z += ZQ) {
		struct sprite *p;
		int k;

		t.y = (long)(z < TL / 2 - PAD_R ? z : TL / 2 - PAD_R) << 8;
		place(&t, &t.sx, &t.sy, &t.rx, &t.ry);
		t.nx0 = t.sx - t.rx;
		t.ny0 = thing_top(&t, t.sy, t.rx, t.ry);
		t.nx1 = t.sx + t.rx + 1;
		t.ny1 = t.sy + t.ry + 1;
		make_spans(&t, &spn[1]);
		if (!(p = sprite_of(&spn[1])))
			continue;
		for (k = 0; k < 8; k++)
			sprite_shift(p, k);
	}
}

/*
 * Your paddle on the screen itself, as an old game's sprite: each row of
 * where it is now the table's row with its picture in (paint_row), and of
 * where it was only what that doesn't cover, the table put back -- one
 * pass, straight to the screen; not its boxes made in a tile, the table
 * and it, then copied (three times its bytes, twice when it went far).
 * Only when the puck and theirs are well away (they're drawn in turn, far
 * to near, by render); 0: not done, render's way then.
 */
static unsigned char zrow[BG_B];	/* (rows off the table: white) */

static const unsigned char *bg_row(int y)
{
	if (y >= yf && y < yf + BG_H && y <= yn + 1)
		return bg + mulu16(y - yf, bg_stride);
	return zrow;
}

static int apart(const int *a, int x0, int y0, int x1, int y1)
{
	return a[2] <= x0 || a[0] >= x1 || a[3] <= y0 || a[1] >= y1;
}

/*
 * (classic) your square, as paddle_direct: where it was, the table again;
 * where it is, the table inverted -- each row once, straight onto the
 * screen
 */
static int paddle_classic(void)
{
	int ox = nug_screen_x(win), x0, y0, x1, y1, y, i, stride, wb, b0, b1, bt;
	unsigned char *scr;

	if (you.bx0 < 0)
		return 0;
	if (ox != bg_ox)
		make_bg(ox);
	if (bg_x0)
		return 0;			/* (the window not on a byte) */
	x0 = (you.nx0 < you.bx0 ? you.nx0 : you.bx0) - 8;
	x1 = (you.nx1 > you.bx1 ? you.nx1 : you.bx1) + 8;
	y0 = you.ny0 < you.by0 ? you.ny0 : you.by0;
	y1 = you.ny1 > you.by1 ? you.ny1 : you.by1;
	for (i = 0; i < 2; i++) {		/* (the puck's and theirs, old and new: apart) */
		struct thing *t = i ? &puck : &them;
		int a[4] = { t->nx0, t->ny0, t->nx1, t->ny1 }, b[4] = { t->bx0, t->by0, t->bx1, t->by1 };

		if (!apart(a, x0, y0, x1, y1) || (t->bx0 >= 0 && !apart(b, x0, y0, x1, y1)))
			return 0;
	}
	if (y0 < fy)
		y0 = fy;
	if (y1 > wh)
		y1 = wh;
	if (x0 < 0)
		x0 = 0;
	if (x1 > ww)
		x1 = ww;
	if (!(scr = nug_screen_at(win, x0, y0, x1, y1, &stride)))
		return 0;
	wb = (ww - bg_x0) >> 3;
	b0 = (x0 - bg_x0) >> 3;
	b1 = (x1 - bg_x0 + 7) >> 3;
	if (b1 > wb)
		b1 = wb;
	win_row0 = ((unsigned long)scr - fb_base) / stride;
	beam_clear(win_row0 + y0, win_row0 + y1);
	bt = beam();
	for (y = y0; y < y1; y++) {
		unsigned char *row = scr + mulu16(y, stride);
		const unsigned char *g = bg_row(y);

		if (y >= you.ny0 && y < you.ny1) {
			/* (its rows: the table and it inverted, each byte written
			 * once -- the table first, then inverted, the beam saw some
			 * rows between: white lines through the square) */
			int ix0 = you.nx0 < 0 ? 0 : you.nx0, ix1 = you.nx1 > ww ? ww : you.nx1, i;

			for (i = b0; i < b1; i++) {
				int p0 = i * 8;
				unsigned char m = 0;

				if (ix1 > p0 && ix0 < p0 + 8) {
					int a = ix0 > p0 ? ix0 - p0 : 0, e = ix1 < p0 + 8 ? ix1 - p0 : 8;

					m = (unsigned char)((0xff >> a) & (0xff << (8 - e)));
				}
				row[i] = g[i] ^ m;
			}
		} else
			row_copy(row + b0, g + b0, b1 - b0);
	}
	beam_took(bt, y1 - y0);
	return 1;
}

static int paddle_direct(void)
{
	struct sprite *p = you_spr;
	int ox = nug_screen_x(win), L, off, first, nb1, wb, ob0, ob1, x0, y0, x1, y1, y, i, stride, bt;
	const unsigned char *d;
	unsigned char *scr;

	if (classic)
		return paddle_classic();
	if (!p || you.bx0 < 0)
		return 0;
	if (ox != bg_ox)
		make_bg(ox);
	if (bg_x0)
		return 0;			/* (the window not on a byte) */
	L = you.sx + p->left;
	off = L - bg_x0;
	first = off >> 3;
	nb1 = p->nb + 1;
	/* (all it touches, the old box and the new picture, and a byte more) */
	x0 = (first < ((you.bx0 - bg_x0) >> 3) ? first * 8 : you.bx0) - 8;
	x1 = ((first + nb1) * 8 > you.bx1 ? (first + nb1) * 8 : you.bx1) + 8;
	y0 = you.ny0 < you.by0 ? you.ny0 : you.by0;
	y1 = you.ny0 + p->h > you.by1 ? you.ny0 + p->h : you.by1;
	for (i = 0; i < 2; i++) {		/* (the puck's and theirs, old and new) */
		struct thing *t = i ? &puck : &them;
		int a[4] = { t->nx0, t->ny0, t->nx1, t->ny1 }, b[4] = { t->bx0, t->by0, t->bx1, t->by1 };

		if (!apart(a, x0, y0, x1, y1) || (t->bx0 >= 0 && !apart(b, x0, y0, x1, y1)))
			return 0;
	}
	if (!(d = sprite_shift(p, off & 7)))
		return 0;
	if (y0 < fy)
		y0 = fy;
	if (y1 > wh)
		y1 = wh;
	if (x0 < 0)
		x0 = 0;
	if (x1 > ww)
		x1 = ww;
	if (!(scr = nug_screen_at(win, x0, y0, x1, y1, &stride)))
		return 0;
	wb = (ww - bg_x0) >> 3;
	ob0 = (you.bx0 - bg_x0) >> 3;
	ob1 = (you.bx1 - bg_x0 + 7) >> 3;
	if (ob0 < 0)
		ob0 = 0;
	if (ob1 > wb)
		ob1 = wb;
	win_row0 = ((unsigned long)scr - fb_base) / stride;
	beam_clear(win_row0 + y0, win_row0 + y1);
	bt = beam();
	for (y = y0; y < y1; y++) {
		unsigned char *row = scr + mulu16(y, stride);
		const unsigned char *g = bg_row(y);
		int a = 0, e = 0;

		if (y >= you.ny0 && y < you.ny0 + p->h) {	/* (where it is: the table, it in) */
			int o;

			a = first < 0 ? 0 : first;
			e = first + nb1 < wb ? first + nb1 : wb;
			o = mulu16(y - you.ny0, nb1) + a - first;
			if (a < e)
				paint_row(row + a, g + a, d + o,
					  d + ((L + y) & 1 ? 2 : 1) * p->h * nb1 + o, e - a);
		}
		if (y >= you.by0 && y < you.by1) {	/* (where it was, not under it now) */
			if (a >= e)
				row_copy(row + ob0, g + ob0, ob1 - ob0);
			else {
				if (ob0 < a)
					row_copy(row + ob0, g + ob0, (ob1 < a ? ob1 : a) - ob0);
				if (ob1 > e && (ob0 > e ? ob0 : e) < ob1)
					row_copy(row + (ob0 > e ? ob0 : e), g + (ob0 > e ? ob0 : e),
						 ob1 - (ob0 > e ? ob0 : e));
			}
		}
	}
	beam_took(bt, y1 - y0);
	return 1;
}

/*
 * A frame: each thing where it is now. Each that moved: its box where it
 * was and where it is, made again (with whatever else is in them); boxes
 * that overlap, as one.
 */
static void draw_things(int all)
{
	struct thing *th[3] = { &them, &puck, &you };
	int r[6][4], n = 0, i, j, k;

	/* far to near: theirs, the puck, yours -- the puck by where it is */
	order[0] = &them, order[1] = &puck, order[2] = &you;
	if (puck.y > them.y)
		order[0] = &puck, order[1] = &them;
	else if (puck.y < you.y)
		order[1] = &you, order[2] = &puck;
	for (i = 0; i < 3; i++) {
		struct thing *t = th[i];

		place(t, &t->sx, &t->sy, &t->rx, &t->ry);
		t->nx0 = t->sx - t->rx;
		t->ny0 = thing_top(t, t->sy, t->rx, t->ry);
		t->nx1 = t->sx + t->rx + 1;
		t->ny1 = t->sy + t->ry + 1;
		if (t == &you) {	/* (its picture made already: its spans not needed) */
			int key[7] = { t->kind, t->rx, t->ry, t->h, t->krx, t->kry, t->kh };

			if ((you_spr = sprite_find(key)))
				continue;
		}
		make_spans(t, &spn[t->kind]);
		if (t == &you)
			you_spr = sprite_of(&spn[1]);
	}
	if (nug_direct(win)) {			/* (the window's top on the screen: for the beam) */
		int st;
		unsigned char *sp = nug_screen_at(win, 0, fy, 8, fy + 1, &st);

		win_row0 = sp && fb_base ? (int)(((unsigned long)sp - fb_base) / st) : -1;
	} else
		win_row0 = -1;
	if (all)
		render(0, fy, ww, wh);
	else {
		int fast = (you.bx0 != you.nx0 || you.by0 != you.ny0 || you.bx1 != you.nx1 ||
			    you.by1 != you.ny1) && paddle_direct();

		for (i = 0; i < 3; i++) {
			struct thing *t = th[i];
			int *q = r[n];

			if (t->bx0 == t->nx0 && t->by0 == t->ny0 && t->bx1 == t->nx1 && t->by1 == t->ny1)
				continue;
			if (t == &you && fast) {	/* (drawn already, on the screen itself) */
				n_rend++;
				continue;
			}
			/* (where it was and where it is, apart: as one, a box across
			 * the whole way it went -- the slower a frame, the bigger,
			 * and the next slower still) */
			q[0] = t->nx0, q[1] = t->ny0, q[2] = t->nx1, q[3] = t->ny1;
			n++;
			if (t->bx0 >= 0) {
				q = r[n++];
				q[0] = t->bx0, q[1] = t->by0, q[2] = t->bx1, q[3] = t->by1;
			}
		}
		for (i = 0; i < n; i++)		/* (overlapping: one) */
			for (j = i + 1; j < n; j++)
				if (overlap(r[i], r[j])) {
					for (k = 0; k < 2; k++)
						if (r[j][k] < r[i][k])
							r[i][k] = r[j][k];
					for (k = 2; k < 4; k++)
						if (r[j][k] > r[i][k])
							r[i][k] = r[j][k];
					r[j][0] = r[n - 1][0], r[j][1] = r[n - 1][1];
					r[j][2] = r[n - 1][2], r[j][3] = r[n - 1][3];
					n--;
					j = i;		/* (looked at again) */
				}
		for (i = 0; i < n; i++)
			render(r[i][0], r[i][1], r[i][2], r[i][3]);
	}
	for (i = 0; i < 3; i++) {
		struct thing *t = th[i];

		t->bx0 = t->nx0, t->by0 = t->ny0, t->bx1 = t->nx1, t->by1 = t->ny1;
	}
}

/* ---- the status line ---- */

static char *num(char *s, long v)
{
	char t[12];
	int k = 0;

	if (!v)
		t[k++] = '0';
	for (; v; v /= 10)
		t[k++] = '0' + v % 10;
	while (k)
		*s++ = t[--k];
	*s = 0;
	return s;
}

static char shown_l[48], shown_r[160];

static void draw_status(void)
{
	char s[48], r[160], *p;
	int y = (fy - fh) / 2, rx = ww / 2;

	p = num(strcpy(s, "You ") + 4, you_score);
	strcpy(p, "   ");
	p = strcpy(p + 3, them_name) + strlen(them_name);
	*p++ = ' ';
	num(p, them_score);
	if (paused)
		strcpy(r, "Paused: P goes on");
	else if (show_fps) {		/* (F: what's slow, said) */
		p = strcpy(num(r, fps), " fps, ") + 6;
		p = strcpy(num(p, f_drawn), " drawn, ") + 8;
		p = strcpy(num(p, f_moves), " moves, ") + 8;
		p = strcpy(num(p, f_ms), " ms");
		if (!nug_direct(win))
			strcpy(p + 3, " (desktop draws)");
		else if (running && !nug_captured(win))
			strcpy(p + 3, " (desktop's mouse)");
	} else if (said)
		strcpy(r, said);
	else
		r[0] = 0;
	if (strcmp(s, shown_l)) {
		nug_fill(win, 0, 0, rx, fy - 1, NUG_WHITE);
		nug_text(win, 8, y, NUG_SYSTEM, NUG_TEXT_BLACK, s, strlen(s));
		strcpy(shown_l, s);
	}
	if (strcmp(r, shown_r)) {
		nug_fill(win, 8 + nug_text_w(NUG_SYSTEM, s, strlen(s)) + 8, 0, ww, fy - 1, NUG_WHITE);
		if (r[0])
			nug_text(win, ww - 8 - nug_text_w(NUG_SYSTEM, r, strlen(r)), y, NUG_SYSTEM,
				 NUG_TEXT_BLACK, r, strlen(r));
		strcpy(shown_r, r);
	}
}

static void draw_all(void)
{
	nug_fill(win, 0, 0, ww, fy - 1, NUG_WHITE);	/* (the table's part: the tiles) */
	nug_fill(win, 0, fy - 1, ww, fy, NUG_BLACK);
	shown_l[0] = shown_r[0] = 1;
	draw_status();
	draw_things(1);
}

static void say(const char *s)
{
	said = s;
	draw_status();
}

/* ---- the game ---- */

/* ---- sound ---- */

/* (a bounce's blip wanted this frame: the most important one played, once
 * the frame's steps are done -- a puck pushed along a wall: not a buzz) */
static int snd_hz, snd_ms, snd_vol, snd_pri;
static long snd_t;

static void sfx(int pri, int hz, int ms, int vol)
{
	if (pri > snd_pri)
		snd_hz = hz, snd_ms = ms, snd_vol = vol, snd_pri = pri;
}

static void sfx_flush(long t)
{
	struct nug_note n;

	if (!snd_pri)
		return;
	if (t - snd_t >= 50 || t < snd_t) {	/* (at most one each 50 ms) */
		n.hz = snd_hz, n.hz2 = 0, n.ms = snd_ms;
		n.vol = snd_vol, n.flags = NUG_FADE;
		nug_notes(&n, 1);
		snd_t = t;
	}
	snd_pri = 0;
}

/* the puck at rest in a half (1: yours, 2: theirs) */
static void serve(int to)
{
	puck.x = 0;
	puck.y = (long)(to == 1 ? TL / 4 : TL * 3 / 4) << 8;
	puck.vx = puck.vy = 0;
	running = 1;
	say(NULL);
}

static void new_game(void)
{
	you_score = them_score = 0;
	over = paused = 0;
	you.x = 0, you.y = (long)(TL / 8) << 8;
	you.vx = you.vy = 0;
	you_tx = you.x, you_ty = you.y;
	them.x = 0, them.y = (long)(TL - TL / 8) << 8;
	them.vx = them.vy = 0;
	them_tx = them.x, them_ty = them.y;
	serve(1);
}

static void goal(int by)		/* 1: you scored */
{
	/* (scored on: a soft fall) */
	static const struct nug_note theirs = { 660, 330, 300, 140, NUG_FADE };

	if (by == 1)
		you_score++;
	else
		them_score++;
	running = 0;
	snd_pri = 0;
	nug_sound_stop();
	if (you_score >= WIN_AT || them_score >= WIN_AT) {
		over = 1;
		if (you_score > them_score)
			nug_play("T160 V6 C5/8 E5/8 G5/8 C6/4");
		else
			nug_play("T130 V5 E5/8 D5/8 C5/8 A4/4");
		say(you_score > them_score ? "You win! N to play again" : "You lose. N to play again");
		return;
	}
	if (by == 1)
		nug_play("T200 V6 G5/16 C6/16 E6/8");
	else
		nug_notes(&theirs, 1);
	say(by == 1 ? "Goal!" : "Their goal");
	point_t = now_ms() + 1200;
	point_to = by == 1 ? 2 : 1;	/* (the one scored on gets it) */
	puck.vx = puck.vy = 0;
}

static int isqrt(int n)
{
	int d = 0;

	while ((short)(d + 1) * (short)(d + 1) <= n)
		d++;
	return d;
}

/* the puck against a paddle (moving at ux, uy); 1: struck (not pushed) */
static int hit(struct thing *p)
{
	int dx = (puck.x - p->x) >> 8, dy = (puck.y - p->y) >> 8, rr = PUCK_R + PAD_R;
	int d2, d, nx, ny;
	long rvx, rvy, dot;

	if (dx >= rr || dx <= -rr || dy >= rr || dy <= -rr)	/* (nowhere near: most steps) */
		return 0;
	d2 = (short)dx * (short)dx + (short)dy * (short)dy;
	if (d2 >= rr * rr)
		return 0;
	d = isqrt(d2);
	if (!d)
		d = 1, dx = 0, dy = p->kind == 1 ? 1 : -1;
	nx = dx * 256 / d;
	ny = dy * 256 / d;
	/* (out of it, touching) */
	puck.x = p->x + (long)nx * rr;
	puck.y = p->y + (long)ny * rr;
	rvx = puck.vx - p->vx;
	rvy = puck.vy - p->vy;
	dot = (rvx * nx + rvy * ny) >> 8;
	if (dot < 0) {				/* (coming together: bounced, 0.9) */
		rvx -= dot * nx * 486 >> 16;
		rvy -= dot * ny * 486 >> 16;
		puck.vx = rvx + p->vx;
		puck.vy = rvy + p->vy;
	}
	return dot < -24;
}

/*
 * Your paddle where the mouse puts it, each frame: not after it at a top
 * speed (it lagged, and a fast move was a jump of a frame or two). Between
 * frames the physics' steps take it there in equal parts (glide, from
 * the main loop), each a few short moves at most G_MAX apart, the puck
 * looked at after each -- a fast swipe can't pass through it. Its speed
 * (how hard it strikes) is how far it went a step.
 */
#define G_MAX	(20L << 8)		/* (units, 1/256: under the puck's and
					 * paddle's radii together) */
static long g_dx, g_dy;			/* each step's share of the way */

/* (x, y) kept in your half, inside the sides */
static void you_keep(long *x, long *y)
{
	long lo = (long)PAD_R << 8, hi = (long)(TL / 2 - PAD_R) << 8;
	long side = (long)(TW / 2 - PAD_R) << 8;

	if (*x < -side)
		*x = -side;
	if (*x > side)
		*x = side;
	if (*y < lo)
		*y = lo;
	if (*y > hi)
		*y = hi;
}

/* this frame's n steps: each one's share of the way to the mouse */
static void glide(int n)
{
	long tx = you_tx, ty = you_ty;

	you_keep(&tx, &ty);
	if (n < 1)
		n = 1;
	g_dx = (tx - you.x) / n;
	g_dy = (ty - you.y) / n;
}

static int hit(struct thing *p);

/* a step's share, in moves of at most G_MAX; 1: the puck struck */
static int you_step(void)
{
	long ax = g_dx < 0 ? -g_dx : g_dx, ay = g_dy < 0 ? -g_dy : g_dy, m = ax > ay ? ax : ay;
	int k = 1, i, struck = 0;

	while (m > (long)k * G_MAX)
		k++;
	you.vx = g_dx >> STEP_SH;
	you.vy = g_dy >> STEP_SH;
	for (i = 0; i < k; i++) {
		you.x += g_dx / k;
		you.y += g_dy / k;
		struck |= hit(&you);
	}
	you_keep(&you.x, &you.y);
	return struck;
}

/* a paddle toward (tx, ty), at most v a ms, kept in its half */
static void steer(struct thing *p, long tx, long ty, long v, int ms)
{
	long dx = tx - p->x, dy = ty - p->y, m = ms == STEP ? v << STEP_SH : v * ms;

	long lo = (long)(p->kind == 1 ? PAD_R : TL / 2 + PAD_R) << 8;
	long hi = (long)(p->kind == 1 ? TL / 2 - PAD_R : TL - PAD_R) << 8;
	long ox = p->x, oy = p->y;

	if (dx > m)
		dx = m;
	if (dx < -m)
		dx = -m;
	if (dy > m)
		dy = m;
	if (dy < -m)
		dy = -m;
	p->x += dx;
	p->y += dy;
	if (p->x < (long)(-TW / 2 + PAD_R) << 8)
		p->x = (long)(-TW / 2 + PAD_R) << 8;
	if (p->x > (long)(TW / 2 - PAD_R) << 8)
		p->x = (long)(TW / 2 - PAD_R) << 8;
	if (p->y < lo)
		p->y = lo;
	if (p->y > hi)
		p->y = hi;
	if (ms == STEP) {			/* (the usual: no divide, a library call here) */
		p->vx = (p->x - ox) >> STEP_SH;
		p->vy = (p->y - oy) >> STEP_SH;
	} else {
		p->vx = (p->x - ox) / ms;
		p->vy = (p->y - oy) / ms;
	}
}

/*
 * A computer player's mind (the opponent's, and yours with A): where to go,
 * looked at again each reaction time. Its end: far (theirs) or near.
 */
static void think(struct thing *p, long *tx, long *ty, long *tt, long t, int react, int err_max, int far)
{
	long px = puck.x, py = far ? puck.y : ((long)TL << 8) - puck.y;	/* (seen from its end) */
	long me = far ? p->y : ((long)TL << 8) - p->y, vy = far ? puck.vy : -puck.vy;
	long home = (long)(TL - 70) << 8, ay;
	int err;

	if (t - *tt < react)
		return;
	*tt = t;
	err = err_max ? (rand() % (2 * err_max + 1)) - err_max : 0;
	if (py > (long)(TL - PAD_R - PUCK_R - 6) << 8) {
		/* (against its own end, where it can't get behind it: struck from
		 * the side toward the middle, then backed off -- pushed slowly, it
		 * was pinned in a corner for good) */
		long rr = (long)(PUCK_R + PAD_R) << 8, sx = px > 0 ? 1 : -1;
		long ddx = p->x - px, ddy = me - py;

		if (ddx < 0)
			ddx = -ddx;
		if (ddy < 0)
			ddy = -ddy;
		if (ddx < rr + (6L << 8) && ddy < rr + (6L << 8)) {
			*tx = px - sx * rr;		/* (touching: off, toward the middle) */
			ay = py - rr - (30L << 8);
		} else {
			*tx = px - sx * (rr * 2 / 3);
			ay = py - rr * 2 / 3;
		}
	} else if (py > (long)(TL / 2) << 8) {
		/* (in its half: from behind it, toward the other goal -- unless
		 * it's coming at its goal fast: in front of the goal, then) */
		if (vy > 60 && py > me - (40L << 8)) {
			*tx = px / 2 + ((long)err << 8);
			ay = home;
		} else {
			*tx = px + ((long)err << 8) + (px > 0 ? (6L << 8) : -(6L << 8));
			ay = py + ((long)(PUCK_R + PAD_R - 4) << 8);
		}
	} else {				/* (the other half: back home, shadowing it) */
		*tx = px / 2 + ((long)err << 8);
		ay = home;
	}
	*ty = far ? ay : ((long)TL << 8) - ay;
}

#define MAXV	420			/* the puck's top speed, 1/256 unit a ms */

/* STEP ms of everything */
static void step(long t)
{
	long minx = (long)(-TW / 2 + PUCK_R) << 8, maxx = (long)(TW / 2 - PUCK_R) << 8;
	int gx;

	if (demo) {
		think(&you, &you_tx, &you_ty, &demo_t, t, 120, 16, 0);
		steer(&you, you_tx, you_ty, 200, STEP);
	}
	think(&them, &them_tx, &them_ty, &them_t, t, them_react, them_err, 1);
	steer(&them, them_tx, them_ty, them_speed, STEP);

	puck.x += puck.vx << STEP_SH;
	puck.y += puck.vy << STEP_SH;
	puck.vx -= (puck.vx >> 9) + (puck.vx >> 11);	/* (the air's little drag: 5/2048 a
							 * step, its speed half in some 2.2 s --
							 * 1/256 was 1.4: it stopped too soon) */
	puck.vy -= (puck.vy >> 9) + (puck.vy >> 11);
	/* (the paddles first: a hit pushes the puck out of one, maybe past a
	 * wall, which then puts it back) */
	/* (a strike: a blip, yours a little higher; a wall: a quiet tick, if
	 * it's moving) */
	if (demo ? hit(&you) : you_step())
		sfx(2, 740, 45, 160);
	if (hit(&them))
		sfx(2, 590, 45, 150);
	if (puck.x < minx) {
		if (puck.vx < -24)
			sfx(1, 1200, 15, 70);
		puck.x = minx, puck.vx = -puck.vx * 15 / 16;
	}
	if (puck.x > maxx) {
		if (puck.vx > 24)
			sfx(1, 1200, 15, 70);
		puck.x = maxx, puck.vx = -puck.vx * 15 / 16;
	}
	/* (the ends: through the goal's mouth, else bounced) */
	gx = (puck.x < 0 ? -puck.x : puck.x) >> 8;
	if (gx < GOAL - PUCK_R / 2) {
		if (puck.y < -((long)PUCK_R << 8)) {
			goal(2);
			return;
		}
		if (puck.y > (long)(TL + PUCK_R) << 8) {
			goal(1);
			return;
		}
	} else {
		if (puck.y < (long)PUCK_R << 8) {
			if (puck.vy < -24)
				sfx(1, 1200, 15, 70);
			puck.y = (long)PUCK_R << 8, puck.vy = -puck.vy * 15 / 16;
		}
		if (puck.y > (long)(TL - PUCK_R) << 8) {
			if (puck.vy > 24)
				sfx(1, 1200, 15, 70);
			puck.y = (long)(TL - PUCK_R) << 8, puck.vy = -puck.vy * 15 / 16;
		}
	}
	if (puck.vx > MAXV)
		puck.vx = MAXV;
	if (puck.vx < -MAXV)
		puck.vx = -MAXV;
	if (puck.vy > MAXV)
		puck.vy = MAXV;
	if (puck.vy < -MAXV)
		puck.vy = -MAXV;
}

/* the mouse at x, y: where your paddle's to go */
static void aim(int x, int y)
{
	int z;

	if (y > yn)
		y = yn;
	if (y < yf)
		y = yf;
	z = z_row[y];
	if (z < 0)
		z = 0;
	you_ty = (long)z << 8;
	/* (the x at that depth: back through its scale) */
	you_tx = ((long)(x - cx) << 16) / xm_z[z];
}

/* ---- the app ---- */

int main(void)
{
	struct nug_event e;
	long last, next = 0, carry = 0, t, el, drawn_t = 0, cap_t = -1000, status_t = 0;
	int i, r, smooth, skip_poll = 0, ne, tall, was_direct = 0;

	if (nug_init() < 0 || !(bg = calloc(BG_H, BG_B)) || !(tilebuf = calloc(TILE_H * TILE_W / 16, 2)))
		return 1;
	t_buf = (unsigned char *)tilebuf;
	clock_open();
	nug_about("Chuck-a Puck\n"
		  "Air hockey against the computer.\n"
		  "Part of Nugget Linux.");
	fh = nug_font_h(NUG_SYSTEM);
	tall = nug_screen_h < nug_screen_w / 2 + 40;	/* (the Lisa's tall pixels) */
	fy = fh + 10;
	/* (seen from low down, close to your end: the far end under a third
	 * of the near one's width, and the table the lower part of the
	 * window, the opponent's room above it) */
	if (tall) {
		ww = 520, hn = 245, hf = 74;
		yf = fy + 92, yn = yf + 176;
	} else {
		ww = 470, hn = 220, hf = 66;
		yf = fy + 100, yn = yf + 170;
	}
	wh = yn + 14;
	/* (room for the menu bar and the window's title: the Plus's 342
	 * lines take a table a little shorter) */
	if (wh > nug_screen_h - 52) {
		yn -= wh - (nug_screen_h - 52);
		wh = nug_screen_h - 52;
	}
	cx = ww / 2;
	make_tables();
	puck.r = PUCK_R, puck.kind = 0;
	you.r = PAD_R, you.kind = 1;
	them.r = PAD_R, them.kind = 2;
	sprites_all();
	srand(time(NULL) ^ getpid());
	new_game();
	running = 0;
	said = "Click to start";
	nug_item_keys(NUG_FILE, "New Game", 'N', "N");
	nug_item(NUG_FILE, "-", 0, 0);
	nug_help("Chuck-a Puck",
		 "Chuck-a Puck\n"
		 "Air hockey against the computer. Get the puck into the\n"
		 "far goal, and keep it out of yours. First to 7 wins.\n"
		 "\n"
		 "Your paddle (the near one) follows the mouse, in your\n"
		 "half of the table. The faster it's moving when it meets\n"
		 "the puck, the harder the puck goes.\n"
		 "Click to start.\n"
		 "\n"
		 "P or Escape pauses (and gives the pointer back).\n"
		 "N starts a new game. F shows the frame rate.\n"
		 "C: your paddle a square that inverts what's under it.\n"
		 "A lets the computer play your paddle too (A again: you play).");
	if ((win = nug_window(ww, wh, NUG_REDRAWS | NUG_DIRECT | NUG_MOVES | NUG_NOPOINTER,
			      "Chuck-a Puck")) < 0)
		return 1;
	last = now_ms();
	t = last;
	for (;;) {
		long w = next - t;

		if (w < 0 || w > FRAME) {
			w = 0;
			if (!(running && !paused && nug_direct(win)))
				sched_yield();
		}
		/* (nothing moving: wait for an event) */
		if ((!running && !point_t) || paused || over)
			w = !paused && (you.x != you_tx || you.y != you_ty) ? FRAME : -1;	/* (your paddle on its way: drawn there) */
		smooth = running && !paused && nug_direct(win);
		if (smooth)
			w = 0;
		/* (in play, on the screen itself: the mouse read here) */
		if (nug_direct(win) && running && !paused && !demo) {
			if (!nug_captured(win) && (t - cap_t >= 1000 || t < cap_t)) {
				cap_t = t;
				nug_capture(win, 1);
			}
		} else
			nug_capture(win, 0);
		/* (the mouse read here: looked at each time round, and all that's
		 * waiting taken -- one event each third time round, the paddle
		 * went to where the mouse was a while before, in jumps) */
		ne = 0;
		if (smooth && !nug_captured(win) && ++skip_poll < 3) {
			r = 0;
			e.type = NUG_NONE;
		} else {
			skip_poll = 0;
	again:
			r = nug_event(&e, w);
		}
		if (r < 0)
			break;
		if (r > 0)
			switch (e.type) {
			case NUG_DOWN:
				if (!demo)
					aim(e.x, e.y);
				if (!started && !over) {
					started = 1;
					serve(1);
				}
				break;
			case NUG_DRAG:
			case NUG_MOVE:
				n_moves++;
				if (!demo)
					aim(e.x, e.y);
				break;
			case NUG_KEY:
				for (i = 0; i < e.n; i++) {
					char c = e.key[i];

					if (c == 'p' || c == 'P') {
						if (!over && started)
							paused = !paused;
						draw_status();
					} else if (c == 033) {
						if (running && !paused) {
							paused = 1;
							draw_status();
						}
						i = e.n;	/* (an arrow's ESC [ x: all of it) */
					} else if (c == 'n' || c == 'N') {
						nug_sound_stop();
						new_game();
						started = 1;
						draw_all();
					} else if (c == 'a' || c == 'A') {
						demo = !demo;
						if (!started && !over) {
							started = 1;
							serve(1);
						}
					} else if (c == 'c' || c == 'C') {
						classic = !classic;	/* (your paddle: the square, or the paddle) */
						draw_all();
					} else if (c == 'f' || c == 'F') {
						show_fps = !show_fps;
						draw_status();
					} else if (c == 'Q' - '@' || c == 'W' - '@')
						return 0;
				}
				break;
			case NUG_EXPOSE:
				nug_clip(win, e.x, e.y, e.x1, e.y1);
				draw_all();
				nug_clip_off();
				break;
			case NUG_MENU:
				if ((e.x == NUG_MHELP || e.x == NUG_MABOUT) && running && !paused) {
					paused = 1;
					draw_status();
				}
				break;
			case NUG_DONE:
				if (e.x == 2)	/* (the last frame's drawn) */
					in_flight = 0;
				break;
			case NUG_CLOSED:
				return 0;
			}
		if (r > 0 && smooth && ++ne < 8) {	/* (and the next, if one's there) */
			w = 0;
			goto again;
		}
		t = now_ms();
		if (w < 0)
			last = t;
		if (t >= next)
			next = t + FRAME;
		el = t - last;
		last = t;
		if (point_t && t >= point_t && !paused) {	/* (after a goal: the next serve) */
			point_t = 0;
			serve(point_to);
		}
		if (running && !paused) {
			long n = el + carry;

			if (n > 200)
				n = 200;
			glide(n / STEP);		/* (your paddle: to the mouse, over these steps) */
			for (; n >= STEP && running; n -= STEP)
				step(t);
			carry = n;
			sfx_flush(t);
		} else if (!paused) {			/* (between points: the paddles still move) */
			if (demo)
				steer(&you, you_tx, you_ty, 520, el > 0 ? (el > 200 ? 200 : el) : 1);
			else {
				long x = you_tx, y = you_ty;	/* (where the mouse is) */

				you_keep(&x, &y);
				you.x = x, you.y = y;
				you.vx = you.vy = 0;
			}
		}
		if (t - fps_t >= 1000) {
			fps = frames * 1000 / (t - fps_t);
			frames = 0;
			f_drawn = n_drawn;
			f_moves = n_moves;

			f_ms = n_drawn ? t_draw / n_drawn : 0;
			n_drawn = n_moves = 0;
			t_draw = 0;
			fps_t = t;

			if (show_fps && running && t - status_t >= 1000)
				draw_status(), status_t = t;
		}
		if (!smooth && t - drawn_t < FRAME * 3 / 4)
			continue;
		/*
		 * Drawn on the screen itself: at once. Through the desktop: a
		 * frame, then nothing more till it says it's drawn it (NUG_DONE
		 * 2) -- unpaced, frames queued there, and drawn after the ones
		 * made on the screen itself once that was ours again: old
		 * pucks and paddles left about. Ours again: all of it, once.
		 */
		if (in_flight && t - flight_t > 500)
			in_flight = 0;		/* (given up on: lost) */
		if (in_flight)
			continue;
		if (smooth && vblp) {	/* (a frame a blank: the mouse's moves and the steps
					 * first, then the blank, then drawn -- the beam at the
					 * top, above all of it, nothing to wait for. The
					 * blank first, the steps after, the beam was down
					 * among the paddles by then: a wait for it to pass,
					 * a blank missed, the paddle behind the mouse) */
			static unsigned long seen;
			unsigned long v;

			while ((v = *vblp) == seen)
				;
			seen = v;
		}
		drawn_t = t;
		if (nug_direct(win) && !was_direct)
			draw_all();
		else {
			long d0 = show_fps ? now_ms() : 0;

			n_rend = 0;
			draw_things(0);
			if (n_rend) {
				n_drawn++;
				if (show_fps)
					t_draw += now_ms() - d0;
			}
		}
		was_direct = nug_direct(win);
		if (!was_direct) {
			nug_sync();
			in_flight = 1;
			flight_t = t;
		}
		frames++;
	}
	return 0;
}
