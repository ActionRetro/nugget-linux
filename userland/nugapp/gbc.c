/*
 * Great Borrow Car 6: a city from above, its traffic going round it, and
 * every car in it yours to borrow. For the Plus, full screen.
 *
 * You walk the city (the arrows). Beside any car, Return borrows it: its
 * driver gets out (and runs), and it's yours to drive -- Up goes, Down
 * brakes (and backs up), Left and Right steer; Space sounds the horn.
 * Return again and you get out, and leave it where it is. The traffic
 * keeps to its lanes, turns at the crossings, and stops for what's in
 * front of it (mostly).
 *
 *   arrows: walk, or drive       Return: borrow a car (or leave it)
 *   Space: the horn              Esc: pause (and quit)
 *
 * The city: 8 by 8 blocks, roads between them two lanes each (they drive
 * on the right), sidewalks round each block; the blocks rooftops, parks,
 * or car parks. Its tiles (16 x 16) are drawn here as they come into view
 * into a ring (the view and a tile round it, its edges joined: as the
 * view moves, only what comes into it is drawn), and the ring copied to
 * the screen (gbcview.S) -- and a copy of it a byte along, for a view
 * that starts on an odd byte. Then the cars and the people, drawn over it,
 * and the page shown: the Plus's two screens in turn (macplusfb's), the
 * one drawn never the one shown.
 *
 * The cars are bk_cars1 (CC0), each turned to 16 headings, the people and
 * the trees drawn for it (gbc_art.h, mkgbcart.py).
 */
#include <string.h>
#include <stdlib.h>
#include <time.h>
#include <unistd.h>
#include <fcntl.h>
#include <sched.h>
#include <sys/ioctl.h>
#include <linux/input.h>
#include <linux/fb.h>
#include "nugapp.h"
#include "gbc_art.h"
#include "font6x13.h"	/* (the desktop's terminal font: the HUD's, the screens') */

#define MACPLUSFB_PAGE	_IOW('F', 0x90, int)		/* (macplusfb's: 0 main, 1 alternate) */
#define MACPLUSFB_VBLS	_IOR('F', 0x91, unsigned long)
#define MACPLUSFB_ALT	_IOR('F', 0x92, unsigned long)
#define MACPLUSFB_WAITVBL _IOW('F', 0x93, unsigned long)	/* (a blank after that count) */

#define SW	512		/* the screen */
#define SH	342
#define HUDH	16		/* the status line, at the top */
#define VH	(SH - HUDH)	/* the view's rows */
#define TS	16		/* a tile */
#define BLK	12		/* a block: its road (2), sidewalk, 8 inside, sidewalk */
#define NB	8		/* blocks across, down */
#define MW	(NB * BLK + 2)	/* the city's tiles across, down (the last road too) */
#define WPX	(MW * TS)	/* ... its pixels */
#define SUB	16		/* positions: a sixteenth of a pixel */
#define STEP	20		/* ms: the game's clock, 50 a second */
#define RINGB	68		/* the ring: bytes a row, rows (the view and a tile round) */
#define RINGR	352
#define RCOLS	(RINGB / 2)	/* (its tiles across, down) */
#define RROWS	(RINGR / TS)

void gbc_view(unsigned char *d, const unsigned char *ring, long b0, long row0, long rows);
void gbc_rows(unsigned char *d, const unsigned char *v, const unsigned char *m, long wb, long rows);

static unsigned char *page[2];
static int back = 1, fbfd = -1, kfd = -1;
static unsigned long flip_vbl;
static unsigned char held[KEY_MAX / 8 + 1];
#define HELD(k)	(held[(k) >> 3] & (1 << ((k) & 7)))

static long now_ms(void)
{
	struct timespec t;

	clock_gettime(CLOCK_MONOTONIC, &t);
	return t.tv_sec * 1000 + t.tv_nsec / 1000000;
}

static int no_traffic;		/* (a test's: /tmp/gbcnotraffic) */

static int rnd(int n)
{
	return n > 0 ? rand() % n : 0;
}

static int isin(int a)			/* (a turn in 256ths: times 1024) */
{
	return gbc_sin[a & 255];
}

static int icos(int a)
{
	return gbc_sin[(a + 64) & 255];
}

/* (16 bits by 16: one muls -- not the library's 32-bit multiply, a call) */
#define M16(a, b)	((long)(short)(a) * (short)(b))

/* the heading (256ths of a turn, 0 up, clockwise) toward dx, dy */
static int iatan2(long dx, long dy)
{
	/* (atan(i / 32), i 0..32, in 256ths: the first eighth of a turn) */
	static const unsigned char at[33] = {
		0, 1, 3, 4, 5, 6, 8, 9, 10, 11, 12, 14, 15, 16, 17, 18,
		19, 20, 21, 22, 23, 24, 25, 26, 27, 28, 29, 30, 30, 31, 32, 32, 32 };
	long ax = labs(dx), ay = labs(dy);
	int a;

	if (!ax && !ay)
		return 0;
	if (ax <= ay)		/* (nearer up or down) */
		a = at[(ax * 32) / ay];
	else
		a = 64 - at[(ay * 32) / ax];
	/* (a: from up toward the right; now its quadrant) */
	if (dx >= 0 && dy <= 0)
		return a;
	if (dx >= 0)
		return 128 - a;
	if (dy > 0)
		return 128 + a;
	return (256 - a) & 255;
}

/* ---- the city ---- */

enum { T_ROAD, T_WALK, T_ROOF, T_GRASS, T_TREE, T_LOT, T_OUT };
static unsigned char map[MW][MW];	/* T_..., and for a roof: its building (in the high bits) */
#define TT(v)	((v) & 7)
#define TB(v)	((v) >> 3)

static int tile_at(int tx, int ty)
{
	return tx < 0 || ty < 0 || tx >= MW || ty >= MW ? T_OUT : TT(map[ty][tx]);
}

static int solid_px(long x, long y)	/* (pixels: a building's, a tree's, out of the city) */
{
	int t = tile_at(x >> 4, y >> 4);

	return t == T_ROOF || t == T_TREE || t == T_OUT;
}

static int road_row(int ty)		/* (a horizontal road's tiles: rows 0, 1 of each 12) */
{
	return ty % BLK < 2;
}

static void make_city(void)
{
	int x, y, bx, by, nbld = 1;

	for (y = 0; y < MW; y++)
		for (x = 0; x < MW; x++)
			map[y][x] = road_row(y) || road_row(x) ? T_ROAD : T_WALK;
	for (by = 0; by < NB; by++)
		for (bx = 0; bx < NB; bx++) {
			int x0 = bx * BLK + 3, y0 = by * BLK + 3, k = rnd(10), split = rnd(3);

			for (y = 0; y < 8; y++)
				for (x = 0; x < 8; x++) {
					int t = T_ROOF, b = nbld;

					if (k == 0 || k == 1) {		/* a park: grass, trees */
						t = T_GRASS;
						if ((x == 1 || x == 5) && (y == 1 || y == 5))
							t = T_TREE;
					} else if (k == 2)		/* a car park */
						t = T_LOT;
					else if (split == 1 && x == 4)	/* (two buildings, an alley) */
						t = T_WALK;
					else if (split == 2 && y == 4)
						t = T_WALK;
					else if ((split == 1 && x > 4) || (split == 2 && y > 4))
						b = nbld + 1;
					map[y0 + y][x0 + x] = t | (t == T_ROOF ? (b & 31) << 3 : 0);
				}
			nbld += 2;
		}
	/* (a tree takes four tiles: the other three marked too) */
	for (y = MW - 2; y >= 0; y--)
		for (x = MW - 2; x >= 0; x--)
			if (TT(map[y][x]) == T_TREE && TT(map[y + 1][x + 1]) != T_TREE) {
				map[y][x + 1] = T_TREE | 1 << 3;
				map[y + 1][x] = T_TREE | 2 << 3;
				map[y + 1][x + 1] = T_TREE | 3 << 3;
			}
}

/* a tile's 16 rows (bits: 1 black) */
static void tile_bits(int tx, int ty, unsigned short *o)
{
	int v = tx < 0 || ty < 0 || tx >= MW || ty >= MW ? T_OUT : map[ty][tx], t = TT(v), r;
	unsigned int h = (tx * 73 + ty * 151) & 255;	/* (a tile's own: its details) */

	for (r = 0; r < 16; r++)
		o[r] = 0;
	switch (t) {
	case T_OUT:
		for (r = 0; r < 16; r++)
			o[r] = 0xffff;
		return;
	case T_ROAD:
		for (r = 0; r < 16; r++)	/* (the asphalt: a few specks) */
			o[r] = (r & 3) == 1 ? ((h + r) & 4 ? 0x0820 : 0x2008) : 0;
		if (road_row(ty) && !road_row(tx) && ty % BLK == 0)	/* (the lanes' dashes) */
			o[15] = 0xff00;
		if (road_row(tx) && !road_row(ty) && tx % BLK == 0)
			for (r = 0; r < 8; r++)
				o[r] |= 0x0001;
		if (road_row(ty) && !road_row(tx) && ty % BLK == 1)
			o[0] = 0x00ff;
		if (road_row(tx) && !road_row(ty) && tx % BLK == 1)
			for (r = 8; r < 16; r++)
				o[r] |= 0x8000;
		/* (where a road crosses: the crossing's stripes, at its edges) */
		if (road_row(tx) && road_row(ty))
			break;
		if (road_row(ty) && (tile_at(tx - 1, ty) == T_ROAD && road_row(tx - 1)))
			for (r = 1; r < 15; r += 3)
				o[r] |= 0xf000, o[r + 1] |= 0xf000;
		if (road_row(ty) && (tile_at(tx + 1, ty) == T_ROAD && road_row(tx + 1)))
			for (r = 1; r < 15; r += 3)
				o[r] |= 0x000f, o[r + 1] |= 0x000f;
		if (road_row(tx) && (tile_at(tx, ty - 1) == T_ROAD && road_row(ty - 1)))
			o[0] |= 0x6666, o[1] |= 0x6666, o[2] |= 0x6666, o[3] |= 0x6666;
		if (road_row(tx) && (tile_at(tx, ty + 1) == T_ROAD && road_row(ty + 1)))
			o[12] |= 0x6666, o[13] |= 0x6666, o[14] |= 0x6666, o[15] |= 0x6666;
		break;
	case T_WALK:
	case T_LOT:
		if (t == T_WALK)		/* (the slabs) */
			for (r = 0; r < 16; r++)
				o[r] = (r & 7) == 0 ? 0xaaaa : (r & 1) ? 0 : 0x8080;
		else {				/* (a car park: its bays) */
			for (r = 0; r < 16; r++)
				o[r] = (r & 3) == 2 ? 0x0100 : 0;
			if (ty % BLK == 3 || ty % BLK == 7)
				o[0] = 0xffff;
			for (r = 0; r < 16; r++)
				o[r] |= 0x8000;
		}
		/* the curb: a black edge where it meets the road */
		if (tile_at(tx, ty - 1) == T_ROAD)
			o[0] = 0xffff, o[1] = 0xffff;
		if (tile_at(tx, ty + 1) == T_ROAD)
			o[14] = 0xffff, o[15] = 0xffff;
		if (tile_at(tx - 1, ty) == T_ROAD)
			for (r = 0; r < 16; r++)
				o[r] |= 0xc000;
		if (tile_at(tx + 1, ty) == T_ROAD)
			for (r = 0; r < 16; r++)
				o[r] |= 0x0003;
		if (t == T_WALK && h < 12 && tile_at(tx, ty - 1) == T_ROAD)	/* (a drain) */
			o[3] |= 0x0ff0, o[4] |= 0x0a50, o[5] |= 0x0ff0;
		break;
	case T_GRASS:
	case T_TREE:
		for (r = 0; r < 16; r++)	/* (grass: tufts) */
			o[r] = (r % 5 == 2) ? (((h + r * 7) & 8) ? 0x2004 : 0x0420) : (r % 5 == 3) ? (((h + r * 7) & 8) ? 0x5008 : 0x0a10) : 0;
		if (t == T_TREE) {		/* (the crown, over four tiles: this quarter) */
			const struct gbc_frame *f = &gbc_frame[F_TREE];
			const unsigned char *p = gbc_pix + f->off;
			int q = TB(v), wb = (f->w + 7) >> 3, x, y;
			/* (the crown's middle: the corner the four share; this tile's
			 * corner from it) */
			int dx0 = (q & 1) ? 0 : -16, dy0 = (q & 2) ? 0 : -16;

			for (y = 0; y < 16; y++)
				for (x = 0; x < 16; x++) {
					int fx = dx0 + x - f->ox, fy = dy0 + y - f->oy;

					if (fx < 0 || fy < 0 || fx >= f->w || fy >= f->h)
						continue;
					if ((p[f->h * wb + fy * wb + (fx >> 3)] >> (7 - (fx & 7))) & 1) {
						if ((p[fy * wb + (fx >> 3)] >> (7 - (fx & 7))) & 1)
							o[y] |= 0x8000 >> x;
						else
							o[y] &= ~(0x8000 >> x);
					}
				}
		}
		break;
	case T_ROOF: {
		int b = TB(v), pat = b % 3, x;

		for (r = 0; r < 16; r++)	/* (its roof: one of three looks) */
			o[r] = pat == 0 ? ((ty * 16 + r) & 1 ? 0x5555 : 0xaaaa) :
			       pat == 1 ? (((ty * 16 + r) & 3) == 0 ? 0x8888 : ((ty * 16 + r) & 3) == 2 ? 0x2222 : 0) :
			       (0x1111 << ((ty * 16 + r + tx) & 3));
		/* its edges: black where it ends, a white line in from them */
		{
			int n = tile_at(tx, ty - 1) != T_ROOF || TB(map[ty - 1][tx]) != b,
			    s = tile_at(tx, ty + 1) != T_ROOF || TB(map[ty + 1][tx]) != b,
			    w = tile_at(tx - 1, ty) != T_ROOF || TB(map[ty][tx - 1]) != b,
			    e = tile_at(tx + 1, ty) != T_ROOF || TB(map[ty][tx + 1]) != b;

			if (n)
				o[0] = o[1] = 0xffff, o[2] = 0, o[3] &= w ? 0x3fff : 0xffff;
			if (s)
				o[15] = o[14] = 0xffff, o[13] = 0;
			for (r = 0; r < 16; r++) {
				if (w)
					o[r] = (o[r] & 0x1fff) | 0xc000;
				if (e)
					o[r] = (o[r] & 0xfff8) | 0x0003;
			}
			if (n)
				o[0] = o[1] = 0xffff;
			if (s)
				o[14] = o[15] = 0xffff;
		}
		/* (now and then: a vent, an air conditioner) */
		if ((h & 15) == 3)
			for (r = 5; r < 11; r++)
				o[r] = (o[r] & ~0x07e0) | (r == 5 || r == 10 ? 0x07e0 : 0x0420);
		if ((h & 31) == 9)
			for (x = 0, r = 6; r < 10; r++)
				o[r] = (o[r] & ~0x03c0) | 0x03c0, (void)x;
		break;
	}
	}
}

/* ---- the ring: the view's tiles, drawn as they come into it ---- */

static unsigned char *ring, *ring1;	/* (ring1: the same, a byte along) */
static short ring_tile[RROWS][RCOLS][2];	/* the tile each place holds (x, y), or -1 */

static void ring_put(int tx, int ty, int c, int rr)	/* (c, rr: its place in the ring) */
{
	unsigned short o[16];
	int r;
	unsigned char *p = ring + (long)rr * TS * RINGB + c * 2, *p1 = ring1 + (long)rr * TS * RINGB;
	int b1 = c * 2 - 1 < 0 ? RINGB - 1 : c * 2 - 1;

	tile_bits(tx, ty, o);
	for (r = 0; r < TS; r++, p += RINGB, p1 += RINGB) {
		p[0] = o[r] >> 8, p[1] = o[r];
		p1[b1] = o[r] >> 8, p1[c * 2] = o[r];	/* (ring1[i]: ring[i + 1]) */
	}
	ring_tile[rr][c][0] = tx, ring_tile[rr][c][1] = ty;
}

static int camx, camy;
static int ring_reset;			/* the view's corner in the city (pixels; camx on a byte) */

static void ring_view(void)
{
	static int was_x = -1, was_y = -1;

	if (ring_reset)
		was_x = was_y = -1, ring_reset = 0;
	int tx0 = camx >> 4, ty0 = camy >> 4, tx, ty, c0, rr;

	if (tx0 == was_x && ty0 == was_y)	/* (the same tiles in view: all there) */
		return;
	was_x = tx0, was_y = ty0;
	c0 = tx0 % RCOLS;			/* (once: then a step at a time, round) */
	rr = ty0 % RROWS;
	for (ty = ty0; ty <= ty0 + VH / TS + 1 && ty < ty0 + RROWS; ty++, rr = rr + 1 == RROWS ? 0 : rr + 1) {
		int c = c0;

		for (tx = tx0; tx <= tx0 + SW / TS && tx < tx0 + RCOLS; tx++, c = c + 1 == RCOLS ? 0 : c + 1)
			if (ring_tile[rr][c][0] != tx || ring_tile[rr][c][1] != ty)
				ring_put(tx, ty, c, rr);
	}
}

/* ---- the frames: shifted copies, made as they're wanted ---- */

#define POOL	(64 * 1024L)
static unsigned char *pool;
static long pool_used;
static unsigned short sh_off[GBC_NFRAMES][8];	/* (frame, shift: in the pool, in words + 1; 0 not made) */

static const unsigned char *shifted(int n, int k, int *wbo)
{
	const struct gbc_frame *f = &gbc_frame[n];
	int wb = (f->w + 7) >> 3, r, i;
	long need = (2L * (wb + 1) * f->h + 1) & ~1L;
	unsigned char *p;

	*wbo = wb + 1;
	if (sh_off[n][k])
		return pool + 2L * (sh_off[n][k] - 1);
	if (pool_used + need > POOL) {		/* (full: made again, as wanted) */
		memset(sh_off, 0, sizeof(sh_off));
		pool_used = 0;
	}
	p = pool + pool_used;
	sh_off[n][k] = pool_used / 2 + 1;
	pool_used += need;
	for (r = 0; r < 2 * f->h; r++) {
		const unsigned char *a = gbc_pix + f->off + r * wb;
		unsigned char *d = p + r * (wb + 1), c = 0;

		for (i = 0; i < wb; i++) {
			d[i] = c | a[i] >> k;
			c = a[i] << (8 - k);
		}
		d[i] = c;
	}
	return p;
}

/* frame n with its middle at the city's x, y, on page p */
static void draw(unsigned char *p, int n, int x, int y)
{
	const struct gbc_frame *f = &gbc_frame[n];
	int X = x - camx + f->ox, Y = y - camy + f->oy + HUDH, wb = (f->w + 7) >> 3, k, bx, r0, r1, i, r;
	const unsigned char *v, *m;
	unsigned char *row;

	if (X + f->w <= 0 || X >= SW || Y + f->h <= HUDH || Y >= SH)
		return;
	k = X & 7;
	bx = X >> 3;
	v = k ? shifted(n, k, &wb) : gbc_pix + f->off;
	m = v + wb * f->h;
	r0 = Y < HUDH ? HUDH - Y : 0;
	r1 = Y + f->h > SH ? SH - Y : f->h;
	v += r0 * wb, m += r0 * wb;
	row = p + (long)(Y + r0) * 64 + bx;
	if (bx >= 0 && bx + wb <= 64) {
		gbc_rows(row, v, m, wb, r1 - r0);
		return;
	}
	for (r = r0; r < r1; r++, row += 64, v += wb, m += wb)
		for (i = 0; i < wb; i++)
			if (bx + i >= 0 && bx + i < 64)
				row[i] = (row[i] & ~m[i]) | v[i];
}

/* ---- text ---- */

static void ptext(unsigned char *p, int x, int y, const char *s, int white)
{
	for (; *s && x + 6 <= SW; s++, x += 6) {
		const unsigned char *gl = font6x13 + 13 * (*s < 32 || *s > 126 ? 0 : *s - 32);
		unsigned char *q = p + y * 64 + (x >> 3);
		int r;

		for (r = 0; r < 13; r++, q += 64) {
			unsigned v = (unsigned)(gl[r] & 0xfc) << 8 >> (x & 7);

			if (white) {
				q[0] &= ~(v >> 8);
				if ((x >> 3) + 1 < 64)
					q[1] &= ~v;
			} else {
				q[0] |= v >> 8;
				if ((x >> 3) + 1 < 64)
					q[1] |= v;
			}
		}
	}
}

static void ptext_big(unsigned char *p, int x, int y, const char *s, int k)
{
	int r, c, i, j;

	for (; *s; s++, x += 6 * k) {
		const unsigned char *gl = font6x13 + 13 * (*s < 32 || *s > 126 ? 0 : *s - 32);

		for (r = 0; r < 13; r++)
			for (c = 0; c < 6; c++)
				if (gl[r] & 0x80 >> c)
					for (j = 0; j < k; j++)
						for (i = 0; i < k; i++) {
							int xx = x + c * k + i, yy = y + r * k + j;

							if (xx >= 0 && xx < SW && yy >= 0 && yy < SH)
								p[yy * 64 + (xx >> 3)] |= 0x80 >> (xx & 7);
						}
	}
}

static char *num(char *s, int v)
{
	char d[8];
	int k = 0;

	if (v < 0)
		*s++ = '-', v = -v;
	do
		d[k++] = '0' + v % 10;
	while ((v /= 10) && k < 7);
	while (k)
		*s++ = d[--k];
	*s = 0;
	return s;
}

/* ---- the cars and the people ---- */

#define MAXC	22
#define MAXP	14
enum { DR_NONE, DR_AI, DR_YOU };
struct car {
	short on, kind, driver, ang, dir, lane, cross, stuck, borrowed;
	long x, y;			/* (SUBs: its middle) */
	int speed;			/* (SUBs a step; less than 0 backing) */
};
static struct car cars[MAXC];
struct ped {
	short on, dir, t, flee, step;
	long x, y;
	int vx, vy;
};
static struct ped peds[MAXP];
/* each step: where the cars and the people are, in pixels (16 bits: the
 * nearness tests cheap -- they were most of the time) */
static short pcx[MAXC], pcy[MAXC], ppx[MAXP], ppy[MAXP];

/* the view's middle, in the city (pixels) */
static long view_cx(void)
{
	return camx + SW / 2;
}

static long view_cy(void)
{
	return camy + VH / 2;
}


/* and those near the view (cars: their index; people: MAXC + theirs): only
 * they can meet what's in it */
static short nearl[MAXC + MAXP], nnear;

static void pos_cache(void)
{
	int i, vx = view_cx(), vy = view_cy();

	nnear = 0;
	for (i = 0; i < MAXC; i++) {
		pcx[i] = cars[i].on ? cars[i].x >> 4 : -9999, pcy[i] = cars[i].y >> 4;
		if (pcx[i] - vx < 400 && vx - pcx[i] < 400 && pcy[i] - vy < 340 && vy - pcy[i] < 340)
			nearl[nnear++] = i;
	}
	for (i = 0; i < MAXP; i++) {
		ppx[i] = peds[i].on ? peds[i].x >> 4 : -9999, ppy[i] = peds[i].y >> 4;
		if (ppx[i] - vx < 400 && vx - ppx[i] < 400 && ppy[i] - vy < 340 && vy - ppy[i] < 340)
			nearl[nnear++] = MAXC + i;
	}
}

static long hx, hy;			/* you, on foot (SUBs) */
static int hdir = 4, hstep, in_car = -1, borrowed, honk_t;
static char msg[80];
static long msg_until;

static void say(const char *s)
{
	strncpy(msg, s, sizeof(msg) - 1);
	msg[sizeof(msg) - 1] = 0;
	msg_until = now_ms() + 3000;
}

static void sfx(int hz, int hz2, int ms)
{
	struct nug_note n = { hz, hz2, ms, 200, NUG_FADE };

	nug_notes(&n, 1);
}

/* a car's corners clear of buildings? (x, y its middle, SUBs) */
static int car_fits(long x, long y, int ang, int kind)
{
	int s = isin(ang), c = icos(ang), k;
	int hl = (kind == 15 || kind == 16 ? 18 : 12), hw = 6;	/* (half its length, width: px) */
	static const signed char cx[4] = { -1, 1, -1, 1 }, cy[4] = { -1, -1, 1, 1 };

	for (k = 0; k < 4; k++) {
		long px = (x >> 4) + ((M16(cx[k] * hw, c) - M16(cy[k] * hl, s)) >> 10),
		     py = (y >> 4) + ((M16(cx[k] * hw, s) + M16(cy[k] * hl, c)) >> 10);

		if (solid_px(px, py))
			return 0;
	}
	return 1;
}

/* the lanes: a road's lane for a direction (0 north, 1 east, 2 south, 3
 * west), as the coordinate across it (pixels), for the road at index i */
static int lane_at(int dir, int i)
{
	int base = i * BLK * TS;

	switch (dir) {
	case 0: return base + TS + 8;	/* (north: the east lane) */
	case 2: return base + 8;	/* (south: the west) */
	case 1: return base + TS + 8;	/* (east: the south lane) */
	default: return base + 8;	/* (west: the north) */
	}
}

static int spawn_car(long x, long y, int ang, int kind, int driver)
{
	int i;

	for (i = 0; i < MAXC; i++)
		if (!cars[i].on) {
			memset(&cars[i], 0, sizeof(cars[i]));
			cars[i].on = 1, cars[i].x = x, cars[i].y = y, cars[i].ang = ang;
			cars[i].kind = kind, cars[i].driver = driver, cars[i].cross = -1;
			return i;
		}
	return -1;
}

static int spawn_ped(long x, long y)
{
	int i;

	for (i = 0; i < MAXP; i++)
		if (!peds[i].on) {
			memset(&peds[i], 0, sizeof(peds[i]));
			peds[i].on = 1, peds[i].x = x, peds[i].y = y, peds[i].dir = rnd(8);
			return i;
		}
	return -1;
}

/* traffic: kept to some cars near the view, new ones on a lane out of it */
static void traffic_keep(void)
{
	int i, n = 0;

	for (i = 0; i < MAXC; i++)
		if (cars[i].on) {
			long dx = (cars[i].x >> 4) - view_cx(), dy = (cars[i].y >> 4) - view_cy();

			if (i != in_car && (labs(dx) > 900 || labs(dy) > 800)) {
				cars[i].on = 0;		/* (far away: gone) */
				continue;
			}
			if (cars[i].driver == DR_AI)
				n++;
		}
	if (n < (no_traffic ? 0 : 10)) {
		int dir = rnd(4), road = rnd(NB + 1), x, y, tries;

		for (tries = 0; tries < 8; tries++) {
			int along = rnd(WPX - 64) + 32;

			if (dir == 0 || dir == 2)
				x = lane_at(dir, road), y = along;
			else
				y = lane_at(dir, road), x = along;
			if (labs(x - view_cx()) < SW / 2 + 40 && labs(y - view_cy()) < VH / 2 + 40)
				continue;		/* (not in sight) */
			if (labs(x - view_cx()) > 700 || labs(y - view_cy()) > 600)
				continue;
			for (i = 0; i < MAXC; i++)
				if (cars[i].on && labs((cars[i].x >> 4) - x) < 40 && labs((cars[i].y >> 4) - y) < 40)
					break;
			if (i < MAXC)
				continue;
			i = spawn_car((long)x << 4, (long)y << 4, dir * 64, rnd(GBC_NCARS), DR_AI);
			if (i >= 0)
				cars[i].dir = dir, cars[i].lane = road, cars[i].speed = 16;
			break;
		}
	}
}

/* something in front of car c, near: (pixels ahead it looks) */
static int blocked_ahead(int c, int look)
{
	struct car *a = &cars[c];
	int s = isin(a->ang), co = icos(a->ang), i, ax = pcx[c], ay = pcy[c], lim = look + 20;

	for (i = -1; i < nnear; i++) {
		int x, y, j = i < 0 ? -1 : nearl[i];
		long f, l;

		if (j == -1) {			/* (you, on foot) */
			if (in_car >= 0)
				continue;
			x = (hx >> 4) - ax, y = (hy >> 4) - ay;
		} else if (j < MAXC) {
			if (j == c)
				continue;
			x = pcx[j] - ax, y = pcy[j] - ay;
		} else
			x = ppx[j - MAXC] - ax, y = ppy[j - MAXC] - ay;
		if (x > lim || x < -lim || y > lim || y < -lim)
			continue;
		f = (M16(x, s) - M16(y, co)) >> 10;	/* (ahead) */
		l = (M16(x, co) + M16(y, s)) >> 10;	/* (to the side) */
		if (f > 4 && f < look && l < 11 && l > -11)
			return 1;
	}
	return 0;
}

static int sign(long v)
{
	return v > 0 ? 1 : v < 0 ? -1 : 0;
}

/* a car moved a step: by its heading and speed; walls and cars stop it */
static int car_move(int c)
{
	struct car *a = &cars[c];
	long nx = a->x + (M16(isin(a->ang), a->speed) >> 10), ny = a->y - (M16(icos(a->ang), a->speed) >> 10);
	int i, k = 0;

	if (!car_fits(nx, ny, a->ang, a->kind)) {
		if (labs(a->speed) > 24 && c == in_car)
			sfx(90, 50, 120);
		a->speed = -a->speed / 3;
		return 0;
	}
	if (c != in_car && (pcx[c] - view_cx() > 360 || view_cx() - pcx[c] > 360 ||
			    pcy[c] - view_cy() > 300 || view_cy() - pcy[c] > 300))
		goto moved;			/* (far out of sight: the buildings alone) */
	{
		int px = nx >> 4, py = ny >> 4;

	for (k = 0; k < nnear && (i = nearl[k]) < MAXC; k++)	/* (other cars: as circles, a little apart) */
		if (i != c) {
			int dx = pcx[i] - px, dy = pcy[i] - py;

			if (dx < 22 && dx > -22 && dy < 22 && dy > -22 && M16(dx, dx) + M16(dy, dy) < 18 * 18) {
				if (labs(a->speed) > 24 && (c == in_car || i == in_car))
					sfx(110, 60, 120);
				if (cars[i].driver != DR_YOU && c == in_car)	/* (a shove) */
					cars[i].x -= dx * 4, cars[i].y -= dy * 4;
				a->speed = -a->speed / 3;
				return 0;
			}
		}
	if (in_car < 0 && c != in_car) {	/* (you, on foot: in its way) */
		long dx = (hx - nx) >> 4, dy = (hy - ny) >> 4;

		if (labs(dx) < 12 && labs(dy) < 12 && M16(dx, dx) + M16(dy, dy) < 12 * 12) {
			a->speed = 0;
			return 0;
		}
	}
	for (; k < nnear; k++)			/* (people: they jump aside) */
		{
			int i = nearl[k] - MAXC, dx = ppx[i] - px, dy = ppy[i] - py;

			if (dx < 12 && dx > -12 && dy < 12 && dy > -12 && M16(dx, dx) + M16(dy, dy) < 12 * 12) {
				if (c == in_car && labs(a->speed) > 8) {
					peds[i].vx = sign(dx) * 48, peds[i].vy = sign(dy) * 48;
					peds[i].flee = 25;
				} else {
					a->speed = 0;
					return 0;
				}
			}
		}
	}
moved:
	a->x = nx, a->y = ny;
	pcx[c] = nx >> 4, pcy[c] = ny >> 4;
	return 1;
}

/* traffic's step (each car every other one: twice the way): to its
 * lane's point ahead, a turn at each crossing */
static void ai_step(int c)
{
	struct car *a = &cars[c];
	long x = a->x >> 4, y = a->y >> 4, tx, ty;
	int want, diff, target, far;

	/* at a crossing (its middle): a way on, not back */
	{
		int cx = (int)((x + BLK * TS / 2) / (BLK * TS)), cy = (int)((y + BLK * TS / 2) / (BLK * TS));
		long mx = (long)cx * BLK * TS + TS, my = (long)cy * BLK * TS + TS;
		int id = cy * (NB + 1) + cx;

		if (labs(x - mx) < 12 && labs(y - my) < 12 && a->cross != id) {
			int tries, nd;

			a->cross = id;
			for (tries = 0; tries < 8; tries++) {
				int r = rnd(4);

				nd = r < 2 ? a->dir : r == 2 ? (a->dir + 1) & 3 : (a->dir + 3) & 3;
				if ((nd == 0 && cy == 0) || (nd == 2 && cy == NB) || (nd == 3 && cx == 0) ||
				    (nd == 1 && cx == NB))
					continue;
				break;
			}
			if (tries == 8)
				nd = (a->dir + 2) & 3;
			a->dir = nd;
			a->lane = nd == 0 || nd == 2 ? cx : cy;
		}
	}
	/* the point ahead on its lane */
	if (a->dir == 0 || a->dir == 2)
		tx = lane_at(a->dir, a->lane), ty = y + (a->dir == 0 ? -28 : 28);
	else
		ty = lane_at(a->dir, a->lane), tx = x + (a->dir == 1 ? 28 : -28);
	/* its heading toward it (256ths): by the bigger of across and down */
	want = iatan2(tx - x, ty - y);
	diff = ((want - a->ang + 128) & 255) - 128;
	a->ang = (a->ang + (diff > 10 ? 10 : diff < -10 ? -10 : diff)) & 255;
	target = labs(diff) > 24 ? 14 : 28;
	far = x - view_cx() > 340 || view_cx() - x > 340 || y - view_cy() > 280 || view_cy() - y > 280;
	if (far) {				/* (out of sight: along its lane, no more) */
		a->speed = target;
		a->x += M16(isin(a->ang), 2 * a->speed) >> 10;
		a->y -= M16(icos(a->ang), 2 * a->speed) >> 10;
		pcx[c] = a->x >> 4, pcy[c] = a->y >> 4;
		return;
	}
	if (blocked_ahead(c, 34))
		target = 0;
	a->speed += a->speed < target ? 2 : a->speed > target ? -6 : 0;
	if (a->speed < 0)
		a->speed = 0;
	{
		int ok = car_move(c);

		ok = ok && car_move(c);		/* (the step it skipped) */
		if (!ok || (a->speed == 0 && target > 0)) {
			if (++a->stuck > 125)	/* (stuck a while: gone) */
				a->on = 0;
		} else
			a->stuck = 0;
	}
}

static void you_drive(void)
{
	struct car *a = &cars[in_car];
	int up = HELD(KEY_UP) || HELD(KEY_W), down = HELD(KEY_DOWN) || HELD(KEY_S);
	int left = HELD(KEY_LEFT) || HELD(KEY_A), right = HELD(KEY_RIGHT) || HELD(KEY_D);

	if (up)
		a->speed += a->speed < 0 ? 3 : 1;
	else if (down)
		a->speed -= a->speed > 0 ? 3 : 1;
	else
		a->speed -= sign(a->speed);
	if (a->speed > 56)
		a->speed = 56;
	if (a->speed < -18)
		a->speed = -18;
	if (a->speed) {			/* (it steers as it goes, the faster the more) */
		int t = labs(a->speed) < 16 ? 2 : 4;

		if (left)
			a->ang = (a->ang - t * sign(a->speed)) & 255;
		if (right)
			a->ang = (a->ang + t * sign(a->speed)) & 255;
	}
	car_move(in_car);
}

static void you_walk(void)
{
	int dx = 0, dy = 0, sp = 20;
	long nx, ny;
	int i;

	if (HELD(KEY_LEFT) || HELD(KEY_A))
		dx = -1;
	if (HELD(KEY_RIGHT) || HELD(KEY_D))
		dx = 1;
	if (HELD(KEY_UP) || HELD(KEY_W))
		dy = -1;
	if (HELD(KEY_DOWN) || HELD(KEY_S))
		dy = 1;
	if (!dx && !dy) {
		hstep = 0;
		return;
	}
	if (dx && dy)
		sp = 14;
	{
		static const signed char d8[3][3] = { { 7, 0, 1 }, { 6, -1, 2 }, { 5, 4, 3 } };

		hdir = d8[dy + 1][dx + 1];
	}
	hstep++;
	for (i = 0; i < 2; i++) {		/* (across, then down: slides along walls) */
		nx = hx + (i == 0 ? dx * sp : 0), ny = hy + (i == 1 ? dy * sp : 0);
		if (solid_px((nx >> 4) - 4, (ny >> 4) - 3) || solid_px((nx >> 4) + 4, (ny >> 4) - 3) ||
		    solid_px((nx >> 4) - 4, (ny >> 4) + 4) || solid_px((nx >> 4) + 4, (ny >> 4) + 4))
			continue;
		{
			int k;

			for (k = 0; k < MAXC; k++)	/* (not through a car) */
				if (cars[k].on) {
					long ddx = (cars[k].x - nx) >> 4, ddy = (cars[k].y - ny) >> 4;

					if (labs(ddx) < 12 && labs(ddy) < 12 && M16(ddx, ddx) + M16(ddy, ddy) < 12 * 12)
						break;
				}
			if (k < MAXC)
				continue;
		}
		hx = nx, hy = ny;
	}
}

static const char *const quips[] = {
	"Borrowed! Due back: never.",
	"The owner said it was fine. (They didn't.)",
	"Borrowing is caring.",
	"Late fees may apply.",
	"Just a quick spin round the block.",
	"Finders keepers, borrowers... borrowers.",
	"It was unlocked. Practically an invitation.",
	"You'll bring it back. Probably.",
};

static void borrow_or_leave(void)
{
	int i, best = -1;
	long bd = 30L * 30;

	if (in_car >= 0) {			/* out: beside it, if there's room */
		struct car *a = &cars[in_car];
		int side;

		if (labs(a->speed) > 12) {
			say("Not at this speed!");
			return;
		}
		for (side = -1; side <= 1; side += 2) {
			long x = a->x + (M16(icos(a->ang), 16 * side) * SUB >> 10),
			     y = a->y + (M16(isin(a->ang), 16 * side) * SUB >> 10);

			if (!solid_px(x >> 4, y >> 4)) {
				hx = x, hy = y;
				a->driver = DR_NONE, a->speed = 0;
				in_car = -1;
				say("You leave it. Someone else can borrow it now.");
				return;
			}
		}
		say("No room to get out here.");
		return;
	}
	for (i = 0; i < MAXC; i++)		/* in: the nearest car */
		if (cars[i].on) {
			long dx = (cars[i].x - hx) >> 4, dy = (cars[i].y - hy) >> 4;

			if (labs(dx) < 30 && labs(dy) < 30 && M16(dx, dx) + M16(dy, dy) < bd)
				bd = M16(dx, dx) + M16(dy, dy), best = i;
		}
	if (best < 0) {
		say("No car near enough to borrow.");
		return;
	}
	if (cars[best].driver == DR_AI) {	/* (its driver: out, and away) */
		int p = spawn_ped(cars[best].x - (M16(icos(cars[best].ang), 14) * SUB >> 10),
				  cars[best].y - (M16(isin(cars[best].ang), 14) * SUB >> 10));

		if (p >= 0) {
			peds[p].flee = 120;
			peds[p].vx = -icos(cars[best].ang) / 32, peds[p].vy = -isin(cars[best].ang) / 32;
		}
	}
	in_car = best;
	cars[best].driver = DR_YOU;
	cars[best].speed = 0;
	if (!cars[best].borrowed) {
		char b[80], *q;

		cars[best].borrowed = 1;
		borrowed++;
		q = b;
		strcpy(q, gbc_car_name[cars[best].kind]);
		q += strlen(q);
		strcpy(q, ". ");
		strcat(b, quips[rnd(sizeof(quips) / sizeof(quips[0]))]);
		say(b);
		nug_play("T300 V5 C5/16 E5/16 G5/8");
	} else
		say(gbc_car_name[cars[best].kind]);
}

static void ped_step(struct ped *p)
{
	long nx, ny;

	p->t++;
	if (p->flee) {				/* (running: as it was sent) */
		p->flee--;
	} else if (p->t % 60 == 1) {		/* (walking about) */
		static const signed char d[8][2] = { { 0, -1 }, { 1, -1 }, { 1, 0 }, { 1, 1 }, { 0, 1 }, { -1, 1 }, { -1, 0 }, { -1, -1 } };
		int k = rnd(4) * 2;

		p->vx = d[k][0] * 10, p->vy = d[k][1] * 10;
	}
	nx = p->x + p->vx, ny = p->y + p->vy;
	if (solid_px(nx >> 4, ny >> 4) || (!p->flee && tile_at(nx >> 8, ny >> 8) == T_ROAD)) {
		p->vx = -p->vx, p->vy = -p->vy;	/* (a wall, a road: back) */
		return;
	}
	p->x = nx, p->y = ny;
	if (p->vx || p->vy) {
		static const signed char d8[3][3] = { { 7, 0, 1 }, { 6, -1, 2 }, { 5, 4, 3 } };

		p->dir = d8[sign(p->vy) + 1][sign(p->vx) + 1];
		p->step++;
	}
	if (labs((p->x >> 4) - view_cx()) > 700 || labs((p->y >> 4) - view_cy()) > 600)
		p->on = 0;
}

static void peds_keep(void)
{
	int i, n = 0;

	for (i = 0; i < MAXP; i++)
		n += peds[i].on;
	if (n < 8) {				/* (someone on a sidewalk, out of sight) */
		int x = rnd(WPX), y = rnd(WPX);

		if (tile_at(x >> 4, y >> 4) == T_WALK &&
		    (labs(x - view_cx()) > SW / 2 + 20 || labs(y - view_cy()) > VH / 2 + 20) &&
		    labs(x - view_cx()) < 600 && labs(y - view_cy()) < 500)
			spawn_ped((long)x << 4, (long)y << 4);
	}
}

static int step_n;

static void step(void)
{
	int i;

	step_n++;
	pos_cache();
	if (in_car >= 0)
		you_drive();
	else
		you_walk();
	for (i = 0; i < MAXC; i++)
		if (cars[i].on && cars[i].driver == DR_AI) {
			if (((i ^ step_n) & 1) == 0)	/* (half of them this step) */
				ai_step(i);
		}
		else if (cars[i].on && cars[i].driver == DR_NONE && cars[i].speed)
			cars[i].speed -= sign(cars[i].speed), car_move(i);
	for (i = 0; i < MAXP; i++)
		if (peds[i].on)
			ped_step(&peds[i]);
	if (!(step_n & 15)) {
		traffic_keep();
		peds_keep();
	}
	if (honk_t)
		honk_t--;
}

/* ---- a frame ---- */

static char hud_was[2][128];

static void hud(unsigned char *p)
{
	char b[128], *q = b;

	strcpy(q, "GREAT BORROW CAR 6   Borrowed: "), q += strlen(q);
	q = num(q, borrowed);
	strcpy(q, "   "), q += 3;
	if (in_car >= 0) {
		strcpy(q, gbc_car_name[cars[in_car].kind]), q += strlen(q);
		strcpy(q, ", "), q += 2;
		q = num(q, labs(cars[in_car].speed) * 5 / 4);
		strcpy(q, " mph");
	} else
		strcpy(q, "On foot");
	if (msg[0] && now_ms() < msg_until)
		strcpy(b, msg);
	if (!strcmp(b, hud_was[back]))
		return;
	strcpy(hud_was[back], b);
	memset(p, 0, HUDH * 64);
	ptext(p, 4, 1, b, 0);
	memset(p + (HUDH - 1) * 64, 0xff, 64);
}

static void frame(void)
{
	unsigned char *p = page[back];
	long fx, fy;
	int i, f;

	/* the view: on you (and ahead, driving) */
	if (in_car >= 0) {
		struct car *a = &cars[in_car];

		fx = (a->x >> 4) + (M16(isin(a->ang), a->speed) >> 9);
		fy = (a->y >> 4) - (M16(icos(a->ang), a->speed) >> 9);
	} else
		fx = hx >> 4, fy = hy >> 4;
	camx = fx - SW / 2, camy = fy - VH / 2;
	if (camx < 0)
		camx = 0;
	if (camy < 0)
		camy = 0;
	if (camx > WPX - SW)
		camx = WPX - SW;
	if (camy > WPX - VH)
		camy = WPX - VH;
	camx &= ~7;
	ring_view();
	ioctl(fbfd, MACPLUSFB_WAITVBL, flip_vbl);	/* (this page: shown no longer) */
	{
		int b = ((camx >> 3) % RINGB + RINGB) % RINGB;
		const unsigned char *r = b & 1 ? ring1 : ring;

		gbc_view(p + HUDH * 64, r, b & ~1, ((camy % RINGR) + RINGR) % RINGR, VH);
	}
	/* the people, then the cars, then you */
	for (i = 0; i < MAXP; i++)
		if (peds[i].on)
			draw(p, F_PED0_0 + peds[i].dir * 2 + ((peds[i].step >> 3) & 1), peds[i].x >> 4, peds[i].y >> 4);
	for (i = 0; i < MAXC; i++)
		if (cars[i].on) {
			f = F_CAR0_0 + cars[i].kind * 16 + (((cars[i].ang + 8) >> 4) & 15);
			draw(p, f, cars[i].x >> 4, cars[i].y >> 4);
		}
	if (in_car < 0)
		draw(p, F_HERO0_0 + hdir * 2 + ((hstep >> 3) & 1), hx >> 4, hy >> 4);
	hud(p);
	flip_vbl = ioctl(fbfd, MACPLUSFB_PAGE, back);
	back ^= 1;
}

/* ---- the screens ---- */

static void screen(const char *const *lines)
{
	unsigned char *p = page[back];
	int i, y = 60;

	ioctl(fbfd, MACPLUSFB_WAITVBL, flip_vbl);
	memset(p, 0, 64 * SH);
	for (i = 0; lines[i]; i++) {
		if (i == 0) {
			ptext_big(p, (SW - 6 * 3 * (int)strlen(lines[i])) / 2, y, lines[i], 3);
			y += 13 * 3 + 20;
		} else {
			ptext(p, (SW - 6 * (int)strlen(lines[i])) / 2, y, lines[i], 0);
			y += 17;
		}
	}
	flip_vbl = ioctl(fbfd, MACPLUSFB_PAGE, back);
	back ^= 1;
	hud_was[0][0] = hud_was[1][0] = 1;
}

static int read_keys(int *pressed)
{
	struct input_event ev[16];
	int n, i, k;

	*pressed = 0;
	for (n = sizeof(ev); kfd >= 0 && n == (int)sizeof(ev) && (n = read(kfd, ev, sizeof(ev))) > 0;)
		for (i = 0; i < n / (int)sizeof(ev[0]); i++) {
			if (ev[i].type != EV_KEY || ev[i].code >= KEY_MAX)
				continue;
			k = ev[i].code;
			if (ev[i].value)
				held[k >> 3] |= 1 << (k & 7);
			else
				held[k >> 3] &= ~(1 << (k & 7));
			if (ev[i].value != 1)
				continue;
			if (k == KEY_Q && (HELD(KEY_LEFTCTRL) || HELD(KEY_RIGHTCTRL)))
				return -1;
			*pressed = k;
			if (k == KEY_ENTER || k == KEY_KPENTER)
				borrow_or_leave();
			if (k == KEY_SPACE && in_car >= 0 && !honk_t) {
				struct nug_note n2[2] = { { 440, 0, 120, 200, 0 }, { 554, 0, 160, 200, 0 } };

				nug_notes(n2, 2);
				honk_t = 20;
			}
		}
	return 0;
}

static int wait_key(void)
{
	struct nug_event e;
	int r, k;

	for (;;) {
		while ((r = nug_event(&e, 0)) > 0)
			if (e.type == NUG_CLOSED)
				return -1;
		if (r < 0)
			return -1;
		if (read_keys(&k) < 0)
			return -1;
		if (k)
			return k;
		usleep(30000);
	}
}

static int demo;		/* (a test's, /tmp/gbctest: it walks to a car, borrows it, drives) */

static void demo_keys(long t)
{
	static const int ks[4] = { KEY_UP, KEY_LEFT, KEY_DOWN, KEY_RIGHT };
	int i;

	for (i = 0; i < 4; i++)
		held[ks[i] >> 3] &= ~(1 << (ks[i] & 7));
	if (in_car < 0) {
		static long last;

		if (t - last > 3000) {
			last = t;
			borrow_or_leave();
		}
		held[KEY_DOWN >> 3] |= 1 << (KEY_DOWN & 7);
		return;
	}
	held[KEY_UP >> 3] |= 1 << (KEY_UP & 7);
	if ((t / 1500) % 3 == 1)
		held[KEY_RIGHT >> 3] |= 1 << (KEY_RIGHT & 7);
}

static void new_game(void)
{
	int i;

	memset(cars, 0, sizeof(cars));
	memset(peds, 0, sizeof(peds));
	make_city();
	memset(ring_tile, 0xff, sizeof(ring_tile));
	ring_reset = 1;
	/* you: on a sidewalk near the middle, a parked car beside you */
	hx = ((long)(4 * BLK + 2) * TS + 8) << 4, hy = ((long)(4 * BLK + 6) * TS) << 4;
	in_car = -1, borrowed = 0;
	spawn_car(((long)(4 * BLK + 1) * TS + 8) << 4, ((long)(4 * BLK + 8) * TS) << 4, 0, 6, DR_NONE);
	camx = (hx >> 4) - SW / 2, camy = (hy >> 4) - VH / 2;
	for (i = 0; i < 40; i++)
		traffic_keep();
	say("Great Borrow Car 6. Return beside any car to borrow it.");
}

int main(void)
{
	struct nug_event e;
	struct fb_fix_screeninfo fix;
	unsigned long alt = 0;
	long last, t;
	int r, k;

	if (nug_init() < 0)
		return 1;
	nug_about("Great Borrow Car 6\nEvery car in town is yours to borrow.\n"
		  "The cars: bk_cars1 (CC0).\nPart of Nugget Linux.");
	nug_help("Great Borrow Car 6",
		 "Great Borrow Car 6\n"
		 "A city from above, its traffic going round, and\n"
		 "every car in it yours to borrow.\n"
		 "\n"
		 "Arrows (or W A S D): walk; in a car, Up goes, Down\n"
		 "brakes and backs up, Left and Right steer.\n"
		 "Return: borrow the car beside you (or get out).\n"
		 "Space: the horn. Esc: pause. Command-Q: quit.");
	if (nug_window(320, 60, NUG_REDRAWS | NUG_DIRECT | NUG_NOPOINTER, "Great Borrow Car 6") < 0)
		return 1;
	if (nug_screen_w != SW || nug_screen_h != SH) {
		nug_beep();
		return 1;
	}
	fbfd = open("/dev/fb0", O_RDWR);
	if (fbfd < 0 || ioctl(fbfd, FBIOGET_FSCREENINFO, &fix) || ioctl(fbfd, MACPLUSFB_ALT, &alt) || !alt)
		return 1;
	ring = malloc(RINGB * RINGR);
	ring1 = malloc(RINGB * RINGR);
	pool = malloc(POOL);
	if (!ring || !ring1 || !pool)
		return 1;
	if (!nug_fullscreen(1)) {
		nug_beep();
		return 1;
	}
	page[0] = (unsigned char *)fix.smem_start;
	page[1] = (unsigned char *)alt;
	back = 1;
	ioctl(fbfd, MACPLUSFB_VBLS, &flip_vbl);
	flip_vbl--;
	srand(time(NULL) ^ getpid());
	kfd = open("/dev/input/event0", O_RDONLY | O_NONBLOCK);
	if (kfd >= 0)
		ioctl(kfd, EVIOCGRAB, 1);
	demo = access("/tmp/gbctest", F_OK) == 0;
	no_traffic = access("/tmp/gbcnotraffic", F_OK) == 0;
again:
	if (!demo) {
		static const char *const l[] = { "GREAT BORROW CAR 6", "Every car in town is yours to borrow.",
						 "(Some returns may be late.)", "",
						 "Arrows: walk -- or, in a car, drive.",
						 "Return: borrow the car beside you, or get out.",
						 "Space: the horn.    Esc: pause.", "",
						 "Press Return to start.", NULL };

		screen(l);
		do
			k = wait_key();
		while (k > 0 && k != KEY_ENTER && k != KEY_SPACE && k != KEY_KPENTER);
		if (k < 0)
			goto out;
	}
	new_game();
	last = now_ms();
	for (;;) {
		static int look;
		int steps;

		if (!(look++ & 3))
			while ((r = nug_event(&e, 0)) > 0)
				if (e.type == NUG_CLOSED)
					goto out;
		if (read_keys(&k) < 0)
			goto out;
		if (k == KEY_ESC) {
			static const char *const l[] = { "PAUSED", "Esc: go on.    Q: quit.    N: a new city.", NULL };

			screen(l);
			for (;;) {
				k = wait_key();
				if (k < 0 || k == KEY_Q)
					goto out;
				if (k == KEY_N)
					goto again;
				if (k == KEY_ESC)
					break;
			}
			memset(held, 0, sizeof(held));
			last = now_ms();
		}
		t = now_ms();
		if (demo)
			demo_keys(t);
		for (steps = 0; t - last >= STEP && steps < 4; steps++, last += STEP)
			step();
		if (t - last > 200)
			last = t;
		frame();
		if (demo) {		/* (a test's: the frames a second) */
			static long f0;
			static int nf;

			if (++nf && t - f0 >= 2000) {
				char b[32];

				strcpy(num(b, nf * 1000 / (t - f0)), " fps");
				say(b);
				nf = 0, f0 = t;
			}
		}
	}
out:
	if (kfd >= 0)
		ioctl(kfd, EVIOCGRAB, 0);
	nug_fullscreen(0);
	return 0;
}
