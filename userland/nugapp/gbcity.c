/*
 * Great Borrow Car 6: a city tileset's own city (bought: mkgbcity.py reads
 * it where it is, and neither it nor its header is ever in the repository;
 * the disks built from it have it), drawn as the tileset draws it -- a Game
 * Boy Color city, white on black, at its own size -- and every vehicle in
 * it yours to borrow. For the Plus, full screen. Once the first Great
 * Borrow Car 6's game (its view, gbcview.S; its frames, its traffic), the
 * city and its vehicles now the tileset's.
 *
 * You walk the city (the arrows). Beside any vehicle, Return borrows it:
 * its driver gets out (and runs), and it's yours. The vehicles go four
 * ways, as the tileset draws them: an arrow turns you that way, and goes;
 * the way you came, it brakes, then turns about. Space sounds the horn;
 * Return again and you get out. The traffic keeps to its lanes (on the
 * right), turns at the crossings, and stops for what's in front of it.
 *
 *   arrows: walk, or drive       Return: borrow (or leave)
 *   Space: the horn              Esc: pause (and quit)
 *
 * The city: 7 by 7 blocks, roads between them two lanes each, a sidewalk
 * round each block, and in each the tileset's buildings, a lot at a time
 * (mkgbcity.py's: a group of them as laid out in it), set out in rows.
 * Its tiles (16 x 16, each four of the tileset's 8 x 8 cells) are drawn
 * into a ring as they come into view, the ring copied to the screen
 * (gbcview.S), the people and the vehicles over it, and the page shown:
 * the Plus's two screens in turn.
 */
#include <string.h>
#include <stdlib.h>
#include <time.h>
#include <unistd.h>
#include <fcntl.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <linux/input.h>
#include <linux/fb.h>
#include "nugapp.h"
#include "gbcity_art.h"	/* (made by mkgbcity.py into the build's folder) */
#include "font6x13.h"	/* (the desktop's terminal font: the HUD's, the screens') */

#define MACPLUSFB_PAGE	_IOW('F', 0x90, int)		/* (macplusfb's: 0 main, 1 alternate) */
#ifdef SE30
#define PAGE_SHOW(n)	nug_page_show(n)	/* (the pages in memory: nugapp's) */
#else
#define PAGE_SHOW(n)	ioctl(fbfd, MACPLUSFB_PAGE, n)
#endif
#define MACPLUSFB_VBLS	_IOR('F', 0x91, unsigned long)
#define MACPLUSFB_ALT	_IOR('F', 0x92, unsigned long)
#define MACPLUSFB_WAITVBL _IOW('F', 0x93, unsigned long)	/* (a blank after that count) */
#define MACPLUSFB_VBLADDR _IOR('F', 0x95, unsigned long)	/* (the count's own address) */

#define SW	512		/* the screen */
#define SH	342
#define HUDH	16		/* the status line, at the top */
#define VH	(SH - HUDH)	/* the view's rows */
#define TS	16		/* a tile: four of the tileset's cells */
#define RW	3		/* a road's tiles across (two lanes, 24 pixels apart) */
#define IN	20		/* a block's inside: tiles across, down */
#define BLK	(RW + 1 + IN + 1)	/* a block: its road, sidewalk, inside, sidewalk */
#define NB	7		/* blocks across, down */
#define MW	(NB * BLK + RW)	/* the city's tiles across, down (the last road too) */
#define WPX	(MW * TS)	/* ... its pixels */
#define MC	(MW * 2)	/* ... its cells */
#define SB	((MC + 7) / 8)	/* (the solid map: bytes a row) */
#define SUB	16		/* positions: a sixteenth of a pixel */
#define STEP	20		/* ms: the game's clock, 50 a second */
#define RINGB	68		/* the ring: bytes a row, rows (the view and a tile round) */
#define RINGR	368
#define RCOLS	(RINGB / 2)	/* (its tiles across, down) */
#define RROWS	(RINGR / TS)

void gbc_view(unsigned char *d, const unsigned char *ring, long b0, long row0, long rows);
void gbc_rows(unsigned char *d, const unsigned char *v, const unsigned char *m, long wb, long rows);
void gbc_put(const unsigned short *o, unsigned char *pa, unsigned char *pb, long s);

static unsigned char *page[2];
static int back = 1, fbfd = -1, kfd = -1;
static unsigned long flip_vbl;
static unsigned long vbl0;		/* (the game's clock: the screen's blanks since this) */

static long vbl_ms(unsigned long v)	/* (a blank's time: 16.625 ms each) */
{
	return (long)(v - vbl0) * 133 >> 3;
}

/* (the blanks so far, read where the kernel keeps them: gbc.c's) */
static volatile unsigned long *vblp;

static unsigned long vbl_count(void)
{
	unsigned long v;

	if (vblp)
		return *vblp & 0x7fffffff;
	ioctl(fbfd, MACPLUSFB_VBLS, &v);
	return v & 0x7fffffff;
}

static void vbl_after(unsigned long n)
{
	if (!vblp || NUG_ON_NEXT)	/* (the NeXT: asleep) */
		ioctl(fbfd, MACPLUSFB_WAITVBL, n);
	else
		while (vbl_count() == n)
			;
}
static unsigned char held[KEY_MAX / 8 + 1];
#define HELD(k)	(held[(k) >> 3] & (1 << ((k) & 7)))

static long now_ms(void)
{
	struct timespec t;

	clock_gettime(CLOCK_MONOTONIC, &t);
	return t.tv_sec * 1000 + t.tv_nsec / 1000000;
}

static int no_traffic;		/* (a test's: /tmp/gbcnotraffic) */

/* (its own: the library's rand brings in a kilobyte for this) */
static unsigned long seed = 1;

static int rnd(int n)
{
	seed = seed * 1103515245 + 12345;
	return n > 0 ? (int)((seed >> 16) & 0x7fff) % n : 0;
}

static int isin(int a)			/* (a turn in 256ths: times 1024) */
{
	return gbc_sin[a & 255];
}

static int icos(int a)
{
	return gbc_sin[(a + 64) & 255];
}

/* (16 x 16 bits to 32: muls.w -- gcc's own calls __mulsi3) */
static inline __attribute__((always_inline)) long m16(short a, short b)
{
	long r = a;

#ifdef __mc68000__
	__asm__("muls.w %1,%0" : "+d" (r) : "dmi" (b));
#else
	r *= b;
#endif
	return r;
}
#define M16(a, b)	m16((a), (b))

/* (each its own piece, zeroed: mmap's) */
static void *zalloc(long n)
{
	void *p = mmap(NULL, n, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);

	return p == MAP_FAILED ? NULL : p;
}

/* pieces of 8 KB, carved: what's unpacked goes in them, none bigger --
 * each a block of its own that fits between what's there */
#define PIECE	8192
static unsigned char *carve_p;
static long carve_left;

static void *carve(long n)
{
	void *p;

	n = (n + 1) & ~1L;
	if (n > carve_left) {
		if (!(carve_p = zalloc(PIECE)))
			return NULL;
		carve_left = PIECE;
	}
	p = carve_p;
	carve_p += n, carve_left -= n;
	return p;
}

/* ---- the city ---- */

enum { T_ROAD, T_WALK, T_IN, T_OUT };

static unsigned char bmod[MW + 2];	/* (a tile's place in its block: tx % BLK, from -1 on) */
static unsigned char bdiv[MW];		/* (its block: tx / BLK -- no divide, a library call) */
static unsigned char bnear[MW + 2 * BLK];	/* (the road nearest a tile, from -BLK on) */
#define BMOD(t)	bmod[(t) + 1]

static inline __attribute__((always_inline)) int road_row(int t)		/* (a road's tiles: the first RW of each block) */
{
	return BMOD(t) < RW;
}

static inline __attribute__((always_inline)) int walk_row(int t)		/* (the sidewalks: either side of a block's inside) */
{
	return BMOD(t) == RW || BMOD(t) == BLK - 1;
}

static inline __attribute__((always_inline)) int tile_at(int tx, int ty)
{
	if ((unsigned)tx >= MW || (unsigned)ty >= MW)
		return T_OUT;
	return road_row(tx) || road_row(ty) ? T_ROAD : walk_row(tx) || walk_row(ty) ? T_WALK : T_IN;
}

/* the solid map: a bit a cell (8 pixels), 1 a building's */
static unsigned char *solid;

static inline __attribute__((always_inline)) int solid_px(long x, long y)	/* (pixels: a building's, or out of the city) */
{
	unsigned long cx = x >> 3, cy = y >> 3;		/* (one off the city's edge: a big number) */

	return cx >= MC || cy >= MC ? 1 : (solid[M16(cy, SB) + (cx >> 3)] >> (7 - (cx & 7))) & 1;
}

/* the tileset's buildings: its cells (8 rows each, 1 black), in pieces of
 * 1024; and each lot's cells (2 bytes each: its number, the top bit
 * solid) */
static unsigned char *cellp[(CELL_N + 1023) / 1024];
static unsigned char *lotp[LOT_N];

/* (mkraypack.py's packing, unpacked a byte at a time: into one piece
 * after another, each piece's start and length asked for as it's due) */
static unsigned char win[4096];

static int unpack_pieces(const unsigned char *z, long n, unsigned char *(*next)(long *len))
{
	long i = 0, left = 0;
	unsigned char *d = NULL;

	while (i < n) {
		int f = *z++, b;

		for (b = 0x80; b && i < n; b >>= 1) {
			unsigned back = 0;
			int m = 1;

			if (!(f & b)) {
				back = ((z[0] << 4) | (z[1] >> 4)) + 1;
				m = (z[1] & 15) + 3;
				z += 2;
			}
			while (m-- && i < n) {
				unsigned char c = back ? win[(i - back) & 4095] : *z++;

				if (!left && !(d = next(&left)))
					return 0;
				win[i & 4095] = c;
				*d++ = c;
				left--;
				i++;
			}
		}
	}
	return 1;
}

static int piece_k;

static unsigned char *next_cells(long *len)
{
	int k = piece_k++;
	long n = CELL_N * 8L - k * 8192L;

	if (n > 8192)
		n = 8192;
	*len = n;
	return cellp[k] = carve(n);
}

static unsigned char *next_lot(long *len)
{
	int k = piece_k++;

	*len = 2L * lot[k].w * lot[k].h;
	return lotp[k] = carve(*len);
}

static int city_unpack(void)
{
	piece_k = 0;
	carve_left = 0;			/* (the cells: 8 KB pieces of their own) */
	if (!unpack_pieces(cell_z, CELL_N * 8L, next_cells))
		return 0;
	piece_k = 0;
	carve_left = 0;
	return unpack_pieces(lotidx_z, LOTIDX_LEN, next_lot);
}

/* each block's lots: where (cells, from its inside's corner) */
#define NPL	8
static struct place { unsigned char lot, x, y; } plc[NB][NB][NPL];
static unsigned char nplc[NB][NB];
/* (and each tile of a block's inside: its lot's place there, plus 1 -- a
 * tile has one at most, 2 cells between them) */
static unsigned char *owner[NB];		/* (a row of blocks each: IN * IN a block) */

static void place_lot(int bx, int by, int l, int x, int y)
{
	struct place *p = &plc[by][bx][nplc[by][bx]++];
	int cx0 = (bx * BLK + RW + 1) * 2 + x, cy0 = (by * BLK + RW + 1) * 2 + y, i, j;

	p->lot = l, p->x = x, p->y = y;
	for (j = y >> 1; j <= (y + lot[l].h - 1) >> 1; j++)
		for (i = x >> 1; i <= (x + lot[l].w - 1) >> 1; i++)
			owner[by][M16(bx, IN * IN) + M16(j, IN) + i] = nplc[by][bx];
	for (j = 0; j < lot[l].h; j++)
		for (i = 0; i < lot[l].w; i++)
			if (lotp[l][2 * (j * lot[l].w + i)] & 0x80) {
				int cx = cx0 + i, cy = cy0 + j;

				solid[cy * SB + (cx >> 3)] |= 0x80 >> (cx & 7);
			}
}

/* a block's lots, set out in rows: the first of each its height, the rest
 * as they fit beside it (their feet on its line); 2 cells between */
static void build_block(int bx, int by)
{
	const int S = IN * 2;		/* (its inside: cells) */
	int y = 1;

	nplc[by][bx] = 0;
	while (y < S - 4 && nplc[by][bx] < NPL) {
		int l = -1, tries, x = 1, rh;

		for (tries = 0; tries < 40 && l < 0; tries++) {
			int k = rnd(LOT_N);

			if (lot[k].w <= S - 2 && lot[k].h <= S - 1 - y)
				l = k;
		}
		if (l < 0)
			break;
		rh = lot[l].h;
		/* (the row's lots: to its middle, the space left either side) */
		{
			int row[NPL], n = 0, w = 0, i;

			row[n++] = l, w = lot[l].w;
			for (tries = 0; tries < 30 && nplc[by][bx] + n < NPL; tries++) {
				int k = rnd(LOT_N);

				if (lot[k].h <= rh && lot[k].h * 2 >= rh && w + 2 + lot[k].w <= S - 2)
					row[n++] = k, w += 2 + lot[k].w;
			}
			x = (S - w) / 2;
			for (i = 0; i < n; i++) {
				place_lot(bx, by, row[i], x, y + rh - lot[row[i]].h);
				x += lot[row[i]].w + 2;
			}
		}
		y += rh + 2;
	}
}

static void make_city(void)
{
	int x, bx, by;

	for (x = -1; x <= MW; x++)
		BMOD(x) = (x + BLK) % BLK;
	for (x = -BLK; x < MW + BLK; x++) {	/* (a car's middle within: x + RW / 2 ...) */
		int n = (x - RW / 2 + BLK / 2 + BLK) / BLK - 1;

		bnear[x + BLK] = n < 0 ? 0 : n > NB ? NB : n;
	}
	for (x = 0; x < MW; x++)
		bdiv[x] = x / BLK;
	memset(solid, 0, (long)SB * MC);
	for (by = 0; by < NB; by++)
		memset(owner[by], 0, NB * IN * IN);
	for (by = 0; by < NB; by++)
		for (bx = 0; bx < NB; bx++)
			build_block(bx, by);
}

/* a tile's 16 rows (bits: 1 black) -- the tileset's look: white lines on
 * the black, the roads' dashes and crossings, the curbs round the blocks */
static int tile_bits(int tx, int ty, unsigned short *o)
{
	int t = tile_at(tx, ty), r;

	for (r = 0; r < 16; r++)
		o[r] = 0xffff;
	switch (t) {
	case T_OUT:
		return 1;
	case T_IN: {	/* (its lot's cells: the ground's black, where none) */
		int bx = bdiv[tx], by = bdiv[ty], lx = BMOD(tx) - (RW + 1), ly = BMOD(ty) - (RW + 1), q, pi;
		const struct place *p;
		unsigned char *ob = (unsigned char *)o;

		int any = 0;

		pi = owner[by][M16(bx, IN * IN) + M16(ly, IN) + lx];
		if (!pi)
			return 1;
		p = &plc[by][bx][pi - 1];
		for (q = 0; q < 4; q++) {
			int l = p->lot, cx = 2 * lx + (q & 1) - p->x, cy = 2 * ly + (q >> 1) - p->y, k;
			const unsigned char *c, *e;
			unsigned char *d = ob + (q >> 1) * 16 + (q & 1);

			if (cx < 0 || cy < 0 || cx >= lot[l].w || cy >= lot[l].h)
				continue;
			e = lotp[l] + 2 * (M16(cy, lot[l].w) + cx);
			k = (e[0] & 0x7f) << 8 | e[1];
			if (!k)			/* (the ground's) */
				continue;
			any = 1;
			c = cellp[k >> 10] + ((k & 1023) << 3);
			for (r = 0; r < 8; r++, d += 2)
				*d = c[r];
		}
		return !any;
	}
	case T_ROAD: {
		int any = 0;

		if (road_row(tx) && road_row(ty))	/* (a crossing: open) */
			return 1;
		/* (the lanes' dashes, down the road's middle: 8 on, 8 off) */
		if (road_row(ty) && BMOD(ty) == RW / 2)
			o[7] = o[8] = 0x00ff, any = 1;
		if (road_row(tx) && BMOD(tx) == RW / 2)
			for (r = 0, any = 1; r < 8; r++)
				o[r] = 0xfe7f;
		/* (beside a crossing: the zebra's stripes, across the road) */
		if (road_row(ty) && (road_row(tx - 1) || road_row(tx + 1)))
			for (r = 0, any = 1; r < 16; r++)
				o[r] = 0xcccc | (road_row(tx - 1) ? 0xc000 : 0x0003);
		if (road_row(tx) && (road_row(ty - 1) || road_row(ty + 1)))
			for (r = 0, any = 1; r < 16; r++)
				o[r] = (r & 3) < 2 && r > 1 && r < 14 ? 0x0000 : 0xffff;
		return !any;
	}
	case T_WALK: {
		/* the curb: a white line where it meets the road, round at
		 * the corners */
		int n = tile_at(tx, ty - 1) == T_ROAD, s = tile_at(tx, ty + 1) == T_ROAD,
		    w = tile_at(tx - 1, ty) == T_ROAD, e = tile_at(tx + 1, ty) == T_ROAD;

		if (n)
			o[1] &= 0x0000, o[2] &= 0x0000;
		if (s)
			o[13] &= 0x0000, o[14] &= 0x0000;
		for (r = 0; r < 16; r++) {
			if (w)
				o[r] &= 0x9fff;
			if (e)
				o[r] &= 0xfff9;
		}
		/* (the corners: rounded) */
		if (n && w)
			o[1] |= 0xe000, o[2] |= 0x8000, o[3] |= 0x8000, o[2] &= 0xdfff;
		if (n && e)
			o[1] |= 0x0007, o[2] |= 0x0001, o[3] |= 0x0001, o[2] &= 0xfffb;
		if (s && w)
			o[14] |= 0xe000, o[13] |= 0x8000, o[12] |= 0x8000, o[13] &= 0xdfff;
		if (s && e)
			o[14] |= 0x0007, o[13] |= 0x0001, o[12] |= 0x0001, o[13] &= 0xfffb;
		return !(n || s || w || e);
	}
	}
	return 0;
}

/* ---- the ring: the view's tiles, drawn as they come into it (gbc.c's) ---- */

static unsigned char *ring, *ring1;	/* (ring1: the same, a byte along) */

static short ring_tile[RROWS][RCOLS][2];	/* the tile each place holds (x, y), or -1 */

static void ring_put(int tx, int ty, int c, int rr)	/* (c, rr: its place in the ring) */
{
	unsigned short o[16];
	int r;
	long row = M16(rr, TS * RINGB);
	unsigned char *p = ring + row + c * 2, *p1 = ring1 + row;
	int b0 = c * 2, b1 = b0 - 1 < 0 ? RINGB - 1 : b0 - 1;

	/* (two rings, the view a byte at a time across -- gbc.c's four, for
	 * 4-pixel steps, wrote each tile twice over: half the work) */
	if (tile_bits(tx, ty, o)) {	/* (all black -- half the city: its bytes set, no more) */
		for (r = 0; r < TS; r++, p += RINGB, p1 += RINGB) {
			*(unsigned short *)p = 0xffff;
			p1[b1] = p1[b0] = 0xff;
		}
	} else if (c >= 1 && c < RCOLS - 1) {	/* (by hand: gbcview.S; the ring's edges below) */
		gbc_put(o, ring + row + b0 + 1, ring1 + row + b0 + 1, 8);
	} else
	for (r = 0; r < TS; r++, p += RINGB, p1 += RINGB) {
		unsigned int w = o[r];

		p[0] = w >> 8, p[1] = w;
		p1[b1] = w >> 8, p1[b0] = w;
	}
	ring_tile[rr][c][0] = tx, ring_tile[rr][c][1] = ty;
}

static int camx, camy;
static int camx_at;			/* (the view's x before it's put on a byte: you're drawn from that) */
static int ring_reset;

/* the tiles about to come into view, a few a frame, the side it's moving to */
static void ring_ahead(int tx0, int ty0, int nx, int ny)
{
	static int lcx, lcy, dx, dy, mx, my;
	int budget = 6, i, c, rr, tx, ty;

	mx += camx - lcx, my += camy - lcy;
	lcx = camx, lcy = camy;
	if (mx > TS)
		dx = 1, mx = TS;
	else if (mx < -TS)
		dx = -1, mx = -TS;
	if (my > TS)
		dy = 1, my = TS;
	else if (my < -TS)
		dy = -1, my = -TS;
	if (dx) {
		static int done_x = -9999, done_y0;

		tx = dx > 0 ? tx0 + nx : tx0 - 1;
		if (tx != done_x || ty0 != done_y0) {
			c = (tx % RCOLS + RCOLS) % RCOLS;
			rr = (ty0 % RROWS + RROWS) % RROWS;
			for (i = 0; i < ny && budget; i++, rr = rr + 1 == RROWS ? 0 : rr + 1)
				if (ring_tile[rr][c][0] != tx || ring_tile[rr][c][1] != ty0 + i)
					ring_put(tx, ty0 + i, c, rr), budget--;
			if (i == ny)
				done_x = tx, done_y0 = ty0;
		}
	}
	if (dy) {
		static int done_y = -9999, done_x0;

		ty = dy > 0 ? ty0 + ny : ty0 - 1;
		if (ty != done_y || tx0 != done_x0) {
			rr = (ty % RROWS + RROWS) % RROWS;
			c = (tx0 % RCOLS + RCOLS) % RCOLS;
			for (i = 0; i < nx && budget; i++, c = c + 1 == RCOLS ? 0 : c + 1)
				if (ring_tile[rr][c][0] != tx0 + i || ring_tile[rr][c][1] != ty)
					ring_put(tx0 + i, ty, c, rr), budget--;
			if (i == nx)
				done_y = ty, done_x0 = tx0;
		}
	}
}

static void ring_view(void)
{
	static int was_x, was_y, was_ok;
	int tx0 = camx >> 4, ty0 = camy >> 4, c0, rr, i, j;
	const int nx = SW / TS + 1, ny = VH / TS + 2;	/* (the tiles a view can touch) */

	if (ring_reset)
		was_ok = 0, ring_reset = 0;
	if (was_ok && tx0 == was_x && ty0 == was_y) {
		ring_ahead(tx0, ty0, nx, ny);
		return;
	}
	c0 = tx0 % RCOLS;
	rr = ty0 % RROWS;
	for (j = 0; j < ny; j++, rr = rr + 1 == RROWS ? 0 : rr + 1) {
		int ty = ty0 + j, a0 = 0, a1 = nx, c;

		if (was_ok && ty >= was_y && ty < was_y + ny) {
			if (tx0 > was_x)
				a0 = was_x + nx - tx0 > 0 ? was_x + nx - tx0 : 0;
			else if (tx0 < was_x)
				a1 = was_x - tx0 < nx ? was_x - tx0 : nx;
			else
				continue;
		}
		c = c0 + a0;
		if (c >= RCOLS)
			c -= RCOLS;
		for (i = a0; i < a1; i++, c = c + 1 == RCOLS ? 0 : c + 1) {
			short *t = ring_tile[rr][c];

			if (t[0] != tx0 + i || t[1] != ty)
				ring_put(tx0 + i, ty, c, rr);
		}
	}
	was_x = tx0, was_y = ty0, was_ok = 1;
	ring_ahead(tx0, ty0, nx, ny);
}

/* ---- the frames: shifted copies, made as they're wanted (gbc.c's) ---- */

#define POOL	(32 * 1024L)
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

static void ptext_big(unsigned char *p, int x, int y, const char *s, int k, int white)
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

							if (xx >= 0 && xx < SW && yy >= 0 && yy < SH) {
								if (white)
									p[yy * 64 + (xx >> 3)] &= ~(0x80 >> (xx & 7));
								else
									p[yy * 64 + (xx >> 3)] |= 0x80 >> (xx & 7);
							}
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

/* ---- the vehicles and the people ---- */

#define MAXC	22
#define MAXP	14
enum { DR_NONE, DR_AI, DR_YOU };
struct car {
	short on, kind, driver, ang, dir, ndir, lane, cross, stuck, borrowed;
	long x, y;			/* (SUBs: its middle) */
	long ox, oy;			/* (where it was a step ago: drawn between) */
	int speed;			/* (SUBs a step) */
};
static struct car cars[MAXC];
struct ped {
	short on, who, t, flee, step;
	long x, y, ox, oy;
	int vx, vy;
};
static struct ped peds[MAXP];
/* each step: where the vehicles and the people are, in pixels, and the
 * vehicles' half sizes across and down */
static short pcx[MAXC], pcy[MAXC], phx[MAXC], phy[MAXC], ppx[MAXP], ppy[MAXP];

/* a vehicle's frame, its heading's (0 up, 1 right, 2 down, 3 left) */
static int car_frame(int kind, int ang)
{
	return F_V0 + kind * 4 + (((ang + 32) >> 6) & 3);
}

/* (its half sizes, the frame's less its line round: a table, made at
 * the start -- asked for a lot, a call and a divide each, a tenth of the
 * game's time) */
static signed char kdim[GBC_NKINDS][4][2];
#define half_w(kind, ang)	kdim[kind][((ang) + 32) >> 6 & 3][0]
#define half_h(kind, ang)	kdim[kind][((ang) + 32) >> 6 & 3][1]

static void kdim_make(void)
{
	int k, d;

	for (k = 0; k < GBC_NKINDS; k++)
		for (d = 0; d < 4; d++) {
			kdim[k][d][0] = gbc_frame[F_V0 + k * 4 + d].w / 2 - 1;
			kdim[k][d][1] = gbc_frame[F_V0 + k * 4 + d].h / 2 - 1;
		}
}

/* the kinds: top speed, pickup (SUBs a step; a step's speed up) */
static int top_speed(int kind)
{
	return kind < 2 ? 56 : kind == 2 ? 46 : 38;
}

static int pickup(int kind)
{
	return kind < 2 ? 2 : 1;
}

static long view_cx(void)
{
	return camx + SW / 2;
}

static long view_cy(void)
{
	return camy + VH / 2;
}

static short nearl[MAXC + MAXP], nnear;

static void pos_cache(void)
{
	int i, vx = view_cx(), vy = view_cy();

	const struct car *a = cars;

	nnear = 0;
	for (i = 0; i < MAXC; i++, a++) {
		int x, y;

		if (!a->on) {
			pcx[i] = -9999;
			continue;
		}
		pcx[i] = x = a->x >> 4, pcy[i] = y = a->y >> 4;
		if (x - vx < 400 && vx - x < 400 && y - vy < 340 && vy - y < 340) {
			const signed char *k = kdim[a->kind][((a->ang + 32) >> 6) & 3];	/* (its size: only those near need it) */

			phx[i] = k[0], phy[i] = k[1];
			nearl[nnear++] = i;
		}
	}
	for (i = 0; i < MAXP; i++) {
		ppx[i] = peds[i].on ? peds[i].x >> 4 : -9999, ppy[i] = peds[i].y >> 4;
		if (ppx[i] - vx < 400 && vx - ppx[i] < 400 && ppy[i] - vy < 340 && vy - ppy[i] < 340)
			nearl[nnear++] = MAXC + i;
	}
}

static long hx, hy, hox, hoy;		/* you, on foot (SUBs; and a step ago) */
static int you_who, hstep, in_car = -1, borrowed, honk_t;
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

static long bang_at;

static void bang(int hz, int hz2, int ms)
{
	long t = now_ms();

	if (t - bang_at >= 0 && t - bang_at < 250)
		return;
	bang_at = t;
	sfx(hz, hz2, ms);
}

/* a vehicle's corners in buildings: how many (x, y its middle, SUBs) */
static int car_in_walls(long x, long y, int ang, int kind)
{
	int w = half_w(kind, ang), h = half_h(kind, ang), n = 0, j;
	unsigned X = x >> 4, Y = y >> 4;
	/* (its corners, and its sides' middles: the cells under them) */
	unsigned c0 = (X - w) >> 3, c1 = X >> 3, c2 = (X + w) >> 3;
	unsigned rr[3];

	rr[0] = (Y - h) >> 3, rr[1] = Y >> 3, rr[2] = (Y + h) >> 3;
	if (c0 >= MC || c2 >= MC || rr[0] >= MC || rr[2] >= MC)
		return 8;			/* (out of the city) */
	for (j = 0; j < 3; j++) {
		const unsigned char *row = solid + M16(rr[j], SB);

		n += (row[c0 >> 3] >> (7 - (c0 & 7))) & 1;
		n += (row[c2 >> 3] >> (7 - (c2 & 7))) & 1;
		if (j != 1)
			n += (row[c1 >> 3] >> (7 - (c1 & 7))) & 1;
	}
	return n;
}

#define car_fits(x, y, ang, kind)	(!car_in_walls(x, y, ang, kind))

/* the lanes: a road's lane for a direction (0 north, 1 east, 2 south, 3
 * west), as the coordinate across it (pixels), for the road at index i --
 * on the right */
static int lane_at(int dir, int i)
{
	int base = M16(i, BLK * TS);

	return base + RW * TS / 2 + (dir == 0 || dir == 1 ? 12 : -12);
}

/* (the traffic: mostly cars, a van now and then, the odd truck) */
static int some_kind(void)
{
	int r = rnd(16);

	return r < 9 ? r & 1 : r < 12 ? 2 : 3 + rnd(GBC_NKINDS - 3);
}

static int spawn_car(long x, long y, int ang, int kind, int driver)
{
	int i;

	for (i = 0; i < MAXC; i++)
		if (!cars[i].on) {
			memset(&cars[i], 0, sizeof(cars[i]));
			cars[i].on = 1, cars[i].x = cars[i].ox = x, cars[i].y = cars[i].oy = y, cars[i].ang = ang;
			cars[i].kind = kind, cars[i].driver = driver, cars[i].cross = -1;
			cars[i].dir = cars[i].ndir = (ang >> 6) & 3;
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
			peds[i].on = 1, peds[i].x = peds[i].ox = x, peds[i].y = peds[i].oy = y;
			peds[i].who = rnd(GBC_NPEOPLE);
			return i;
		}
	return -1;
}

/* traffic: kept to some vehicles near the view, new ones on a lane out of it */
static void traffic_keep(void)
{
	int i, n = 0;

	for (i = 0; i < MAXC; i++)
		if (cars[i].on) {
			long dx = (cars[i].x >> 4) - view_cx(), dy = (cars[i].y >> 4) - view_cy();

			if (i != in_car && !cars[i].borrowed && (labs(dx) > 900 || labs(dy) > 800)) {
				cars[i].on = 0;		/* (far away: gone) */
				continue;
			}
			if (cars[i].driver == DR_AI)
				n++;
		}
	if (n < (no_traffic ? 0 : 12)) {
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
				if (cars[i].on && labs((cars[i].x >> 4) - x) < 48 && labs((cars[i].y >> 4) - y) < 48)
					break;
			if (i < MAXC)
				continue;
			i = spawn_car((long)x << 4, (long)y << 4, dir * 64, some_kind(), DR_AI);
			if (i >= 0)
				cars[i].lane = road, cars[i].speed = 16;
			break;
		}
	}
}

/* something in front of vehicle c, near: (pixels ahead of its front it looks) */
static int blocked_ahead(int c, int look)
{
	struct car *a = &cars[c];
	int d = (a->ang >> 6) & 3, i, ax = pcx[c], ay = pcy[c];
	int len = d & 1 ? phx[c] : phy[c], lim = len + look + 40;

	for (i = -1; i < nnear; i++) {
		int x, y, j = i < 0 ? -1 : nearl[i], f, l, ow = 4, ol = 4;

		if (j == -1) {			/* (you, on foot) */
			if (in_car >= 0)
				continue;
			x = (hx >> 4) - ax, y = (hy >> 4) - ay;
		} else if (j < MAXC) {
			if (j == c)
				continue;
			x = pcx[j] - ax, y = pcy[j] - ay;
			ow = d & 1 ? phy[j] : phx[j], ol = d & 1 ? phx[j] : phy[j];
		} else
			x = ppx[j - MAXC] - ax, y = ppy[j - MAXC] - ay;
		if (x > lim || x < -lim || y > lim || y < -lim)
			continue;
		/* (ahead, and to the side, by its heading) */
		f = d == 0 ? -y : d == 1 ? x : d == 2 ? y : -x;
		l = d & 1 ? y : x;
		if (f - ol > len - 2 && f - ol < len + look && l < 9 + ow && l > -9 - ow)
			return 1;
	}
	return 0;
}

static int sign(long v)
{
	return v > 0 ? 1 : v < 0 ? -1 : 0;
}

/* (two vehicles' boxes touching, i's at px, py) */
static inline __attribute__((always_inline)) int boxes_meet(int c, int i, int px, int py, int hw, int hh)
{
	int dx = pcx[i] - px, dy = pcy[i] - py;

	return dx < hw + phx[i] + 1 && -dx < hw + phx[i] + 1 && dy < hh + phy[i] + 1 && -dy < hh + phy[i] + 1;
}

/* a vehicle moved a step: by its heading and speed; walls and others stop it */
static int car_move(int c, int mul)
{
	struct car *a = &cars[c];
	long nx = a->x + (M16(isin(a->ang), a->speed * mul) >> 10), ny = a->y - (M16(icos(a->ang), a->speed * mul) >> 10);
	int i, k = 0, hw = half_w(a->kind, a->ang), hh = half_h(a->kind, a->ang);

	int nw = car_in_walls(nx, ny, a->ang, a->kind);

	/* (into a wall: stopped -- one already in one may go any way that
	 * takes it out of some) */
	if (nw && nw >= car_in_walls(a->x, a->y, a->ang, a->kind)) {
		if (labs(a->speed) > 16 && c == in_car)
			bang(90, 50, 120);
		a->speed = -a->speed / 4;
		return 0;
	}
	if (c != in_car && (pcx[c] - view_cx() > 360 || view_cx() - pcx[c] > 360 ||
			    pcy[c] - view_cy() > 300 || view_cy() - pcy[c] > 300))
		goto moved;			/* (far out of sight: the buildings alone) */
	{
		int px = nx >> 4, py = ny >> 4;

		for (k = 0; k < nnear && (i = nearl[k]) < MAXC; k++)
			if (i != c && boxes_meet(c, i, px, py, hw, hh) &&
			    !boxes_meet(c, i, pcx[c], pcy[c], hw, hh)) {
				if (labs(a->speed) > 16 && (c == in_car || i == in_car))
					bang(110, 60, 120);
				if (cars[i].driver != DR_YOU && c == in_car && labs(a->speed) > 24) {	/* (a shove: away) */
					long sx = cars[i].x + (nx - a->x) * 2, sy = cars[i].y + (ny - a->y) * 2;

					if (car_fits(sx, sy, cars[i].ang, cars[i].kind))
						cars[i].x = sx, cars[i].y = sy, pcx[i] = sx >> 4, pcy[i] = sy >> 4;
				}
				a->speed = -a->speed / 4;
				return 0;
			}
		if (in_car < 0 && c != in_car) {	/* (you, on foot: in its way) */
			long dx = ((hx - nx) >> 4), dy = ((hy - ny) >> 4);

			if (dx < hw + 5 && -dx < hw + 5 && dy < hh + 5 && -dy < hh + 5) {
				a->speed = 0;
				return 0;
			}
		}
		for (; k < nnear; k++) {		/* (people: they jump aside) */
			int j = nearl[k] - MAXC, dx = ppx[j] - px, dy = ppy[j] - py;

			if (dx < hw + 5 && -dx < hw + 5 && dy < hh + 5 && -dy < hh + 5) {
				if (c == in_car && labs(a->speed) > 8) {
					int d = (a->ang >> 6) & 1;	/* (aside: across its way) */

					peds[j].vx = d ? 0 : (dx >= 0 ? 48 : -48), peds[j].vy = d ? (dy >= 0 ? 48 : -48) : 0;
					peds[j].flee = 25;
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

/* traffic's step (each every other one: twice the way): along its lane;
 * at a crossing a way on (not back), turned to as it reaches that lane */
static void ai_step(int c)
{
	struct car *a = &cars[c];
	long x = a->x >> 4, y = a->y >> 4;
	int target, far, d = a->dir;

	{
		int cx = bnear[(x >> 4) + BLK], cy = bnear[(y >> 4) + BLK];
		long mx = M16(cx, BLK * TS) + RW * TS / 2, my = M16(cy, BLK * TS) + RW * TS / 2;
		int id = (cy << 4) + cx;

		if (labs(x - mx) < 20 && labs(y - my) < 20 && a->cross != id) {
			int tries, nd;

			a->cross = id;
			for (tries = 0; tries < 8; tries++) {
				int r = rnd(4);

				nd = r < 2 ? d : r == 2 ? (d + 1) & 3 : (d + 3) & 3;
				if ((nd == 0 && cy == 0) || (nd == 2 && cy == NB) || (nd == 3 && cx == 0) ||
				    (nd == 1 && cx == NB))
					continue;
				break;
			}
			if (tries == 8)
				nd = (d + 2) & 3;
			a->ndir = nd;
			a->cross = id;
			/* (its new lane's road) */
			if (nd != d)
				a->lane = nd == 0 || nd == 2 ? cx : cy;
		}
		/* the turn: as it comes to the new lane's line, onto it */
		if (a->ndir != d) {
			int nd = a->ndir;

			if ((nd & 1) != (d & 1)) {
				long at = lane_at(nd, a->lane);

				if ((d == 0 && y <= at) || (d == 2 && y >= at) || (d == 1 && x >= at) || (d == 3 && x <= at)) {
					int na = nd * 64;

					if (d & 1)
						x = at;
					else
						y = at;
					if (car_fits((long)x << 4, (long)y << 4, na, a->kind) || labs(x - view_cx()) > 340 ||
					    labs(y - view_cy()) > 280) {
						a->x = (long)x << 4, a->y = (long)y << 4;
						a->dir = d = nd, a->ang = na;
						a->speed = a->speed * 2 / 3;
					}
				}
			} else {		/* (back the way it came: the lane over) */
				a->dir = d = nd, a->ang = nd * 64;
				if (d & 1)
					a->y = (long)lane_at(d, a->lane) << 4;
				else
					a->x = (long)lane_at(d, a->lane) << 4;
			}
		}
	}
	/* (on its lane: drawn back to it if a shove moved it) */
	{
		long want = (long)lane_at(d, a->lane) << 4, *p = d & 1 ? &a->y : &a->x;

		*p += *p < want - 16 ? 16 : *p > want + 16 ? -16 : want - *p;
	}
	target = a->ndir != d ? 18 : top_speed(a->kind) / 2;
	far = x - view_cx() > 340 || view_cx() - x > 340 || y - view_cy() > 280 || view_cy() - y > 280;
	if (far) {				/* (out of sight: along its lane, no more) */
		a->speed = target;
		a->x += M16(isin(a->ang), 2 * a->speed) >> 10;
		a->y -= M16(icos(a->ang), 2 * a->speed) >> 10;
		pcx[c] = a->x >> 4, pcy[c] = a->y >> 4;
		return;
	}
	if (blocked_ahead(c, 22))
		target = 0;
	a->speed += a->speed < target ? pickup(a->kind) * 2 : a->speed > target ? -6 : 0;
	if (a->speed < 0)
		a->speed = 0;
	{
		int ok = car_move(c, 2);	/* (and the step it skipped: one move, twice the way) */
		if (!ok || (a->speed == 0 && target > 0)) {
			if (++a->stuck > 125)	/* (stuck a while: gone) */
				a->on = 0;
		} else
			a->stuck = 0;
	}
}

/* the way the arrows say (0 up, 1 right, 2 down, 3 left; -1 none): a
 * turn's way first, the one just pressed (last_dir) */
static int last_dir = -1;

static int arrows(int cur)
{
	static const int k1[4] = { KEY_UP, KEY_RIGHT, KEY_DOWN, KEY_LEFT };
	static const int k2[4] = { KEY_W, KEY_D, KEY_S, KEY_A };
	int d, any = -1;

	if (last_dir >= 0 && (HELD(k1[last_dir]) || HELD(k2[last_dir])))
		return last_dir;
	for (d = 0; d < 4; d++)
		if (HELD(k1[d]) || HELD(k2[d])) {
			if (d != cur)
				return d;
			any = d;
		}
	return any;
}

static void you_drive(void)
{
	struct car *a = &cars[in_car];
	int cur = (a->ang >> 6) & 3, want = arrows(cur), top = top_speed(a->kind);

	if (want == cur)
		a->speed += a->speed < top ? pickup(a->kind) : 0;
	else if (want == ((cur + 2) & 3)) {	/* (the way it came: braked, then turned about) */
		if (a->speed > 0)
			a->speed -= 4;
		if (a->speed <= 0) {
			int na = want * 64;

			a->speed = 0;
			if (car_in_walls(a->x, a->y, na, a->kind) <= car_in_walls(a->x, a->y, a->ang, a->kind))
				a->ang = na;
		}
	} else if (want >= 0) {			/* (a turn: if it fits there) */
		int na = want * 64;

		if (car_in_walls(a->x, a->y, na, a->kind) <= car_in_walls(a->x, a->y, a->ang, a->kind)) {
			a->ang = na;
			a->speed -= a->speed >> 2;
		} else
			a->speed -= sign(a->speed);
	} else
		a->speed -= sign(a->speed);
	if (a->speed > top)
		a->speed = top;
	if (a->speed < 0)
		a->speed = 0;
	car_move(in_car, 1);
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
	hstep++;
	for (i = 0; i < 2; i++) {		/* (across, then down: slides along walls) */
		nx = hx + (i == 0 ? dx * sp : 0), ny = hy + (i == 1 ? dy * sp : 0);
		if (solid_px((nx >> 4) - 4, (ny >> 4)) || solid_px((nx >> 4) + 4, (ny >> 4)) ||
		    solid_px((nx >> 4) - 4, (ny >> 4) + 5) || solid_px((nx >> 4) + 4, (ny >> 4) + 5))
			continue;
		{
			int k;

			for (k = 0; k < MAXC; k++)	/* (not through a vehicle) */
				if (cars[k].on) {
					long ddx = (cars[k].x - nx) >> 4, ddy = (cars[k].y - ny) >> 4;
					int w = half_w(cars[k].kind, cars[k].ang) + 4, h = half_h(cars[k].kind, cars[k].ang) + 4;

					if (ddx < w && -ddx < w && ddy < h && -ddy < h)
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
	long bd = 40L * 40;

	if (in_car >= 0) {			/* out: beside it, if there's room */
		struct car *a = &cars[in_car];
		int side, w = half_w(a->kind, a->ang) + 9, h = half_h(a->kind, a->ang) + 9;

		if (labs(a->speed) > 12) {
			say("Not at this speed!");
			return;
		}
		for (side = 0; side < 4; side++) {
			long x = a->x + (long)(side == 1 ? w : side == 3 ? -w : 0) * SUB,
			     y = a->y + (long)(side == 2 ? h : side == 0 ? -h : 0) * SUB;

			/* (its sides first: across its heading) */
			if (((a->ang >> 6) & 1) == (side & 1))
				continue;
			if (!solid_px((x >> 4) - 4, y >> 4) && !solid_px((x >> 4) + 4, (y >> 4) + 5)) {
				hx = hox = x, hy = hoy = y;
				a->driver = DR_NONE, a->speed = 0;
				in_car = -1;
				say("You leave it. Someone else can borrow it now.");
				return;
			}
		}
		say("No room to get out here.");
		return;
	}
	for (i = 0; i < MAXC; i++)		/* in: the nearest one */
		if (cars[i].on) {
			long dx = (cars[i].x - hx) >> 4, dy = (cars[i].y - hy) >> 4;

			if (labs(dx) < 40 && labs(dy) < 40 && M16(dx, dx) + M16(dy, dy) < bd)
				bd = M16(dx, dx) + M16(dy, dy), best = i;
		}
	if (best < 0) {
		say("Nothing near enough to borrow.");
		return;
	}
	if (cars[best].driver == DR_AI) {	/* (its driver: out, and away) */
		int p = spawn_ped(cars[best].x, cars[best].y), d = (cars[best].ang >> 6) & 1;

		if (p >= 0) {
			peds[p].flee = 120;
			peds[p].vx = d ? 0 : 24, peds[p].vy = d ? 24 : 0;
		}
	}
	in_car = best;
	cars[best].driver = DR_YOU;
	cars[best].speed = 0;
	if (!cars[best].borrowed) {
		char b[80];

		cars[best].borrowed = 1;
		borrowed++;
		strcpy(b, gbc_kind_name[cars[best].kind]);
		strcat(b, ". ");
		strcat(b, quips[rnd(sizeof(quips) / sizeof(quips[0]))]);
		say(b);
		nug_play("T300 V5 C5/16 E5/16 G5/8");
	} else
		say(gbc_kind_name[cars[best].kind]);
}

static void ped_step(struct ped *p)
{
	long nx, ny;
	int t;

	p->t++;
	if (p->flee) {				/* (running: as it was sent) */
		p->flee--;
	} else if ((p->t & 63) == 1) {		/* (walking about: along the sidewalk) */
		static const signed char d[4][2] = { { 0, -1 }, { 1, 0 }, { 0, 1 }, { -1, 0 } };
		int k = rnd(5);

		p->vx = k < 4 ? d[k][0] * 10 : 0, p->vy = k < 4 ? d[k][1] * 10 : 0;
	}
	nx = p->x + p->vx, ny = p->y + p->vy;
	t = tile_at(nx >> 8, ny >> 8);
	if (solid_px(nx >> 4, ny >> 4) || solid_px(nx >> 4, (ny >> 4) + 5) || (!p->flee && t == T_ROAD)) {
		p->vx = -p->vx, p->vy = -p->vy;	/* (a wall, a road: back) */
		return;
	}
	p->x = nx, p->y = ny;
	if (p->vx || p->vy)
		p->step++;
	if (labs((p->x >> 4) - view_cx()) > 700 || labs((p->y >> 4) - view_cy()) > 600)
		p->on = 0;
}

static void peds_keep(void)
{
	int i, n = 0;

	for (i = 0; i < MAXP; i++)
		n += peds[i].on;
	if (n < 10) {				/* (someone on a sidewalk, out of sight) */
		int x = rnd(WPX), y = rnd(WPX);

		if (tile_at(x >> 4, y >> 4) == T_WALK && !solid_px(x, y) &&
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
	for (i = 0; i < MAXC; i++)
		cars[i].ox = cars[i].x, cars[i].oy = cars[i].y;
	for (i = 0; i < MAXP; i++)
		peds[i].ox = peds[i].x, peds[i].oy = peds[i].y;
	hox = hx, hoy = hy;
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
			cars[i].speed -= sign(cars[i].speed), car_move(i, 1);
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

	strcpy(q, "GREAT BORROW CAR CITY   Borrowed: "), q += strlen(q);
	q = num(q, borrowed);
	strcpy(q, "   "), q += 3;
	if (in_car >= 0) {
		strcpy(q, gbc_kind_name[cars[in_car].kind]), q += strlen(q);
		strcpy(q, ", "), q += 2;
		q = num(q, (labs(cars[in_car].speed) * 5 / 4 + 2) / 5 * 5);	/* (in 5s: the line not drawn again each frame) */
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

static long between(long o, long c, int a)
{
	long d = c - o;

	return d > 2048 || d < -2048 ? c : o + (M16(d, a) >> 4);
}

/* the frame: things drawn a (sixteenths of a step) on from the last; shown
 * at the blank show_at, or as soon after as it's done. Its answer: the
 * blanks' count when it was done */
static unsigned long frame(int a, unsigned long show_at)
{
	unsigned char *p = page[back];
	long fx, fy;
	int i;
	unsigned long now, done;

	/* the view: on you, or what you drive -- no looking ahead, no easing
	 * (they only moved it more) */
	if (in_car >= 0) {
		struct car *c = &cars[in_car];

		fx = between(c->ox, c->x, a) >> 4, fy = between(c->oy, c->y, a) >> 4;
	} else
		fx = between(hox, hx, a) >> 4, fy = between(hoy, hy, a) >> 4;
	camx = fx - SW / 2, camy = fy - VH / 2;
	if (camx < 0)
		camx = 0;
	if (camy < 0)
		camy = 0;
	if (camx > WPX - SW)
		camx = WPX - SW;
	if (camy > WPX - VH)
		camy = WPX - VH;
	camx_at = camx;
	camx &= ~7;			/* (a byte at a time across: the rings' steps) */
	ring_view();
	vbl_after(flip_vbl);		/* (this page: shown no longer) */
	{
		int b = ((camx >> 3) % RINGB + RINGB) % RINGB;
		const unsigned char *r = b & 1 ? ring1 : ring;

		gbc_view(p + HUDH * 64, r, b & ~1, ((camy % RINGR) + RINGR) % RINGR, VH);
	}
	/* the people, then the vehicles (the lower ones over: nearer), then you */
	for (i = 0; i < MAXP; i++)
		if (peds[i].on)
			draw(p, F_P0 + peds[i].who * 2 + ((peds[i].step >> 3) & 1),
			     between(peds[i].ox, peds[i].x, a) >> 4, between(peds[i].oy, peds[i].y, a) >> 4);
	{
		short ord[MAXC];
		int n = 0, j;

		for (i = 0; i < MAXC; i++)
			if (cars[i].on) {
				for (j = n; j > 0 && cars[ord[j - 1]].y > cars[i].y; j--)
					ord[j] = ord[j - 1];
				ord[j] = i, n++;
			}
		for (j = 0; j < n; j++) {
			i = ord[j];
			draw(p, car_frame(cars[i].kind, cars[i].ang),
			     (between(cars[i].ox, cars[i].x, a) >> 4) - (i == in_car ? camx_at - camx : 0),
			     between(cars[i].oy, cars[i].y, a) >> 4);
		}
	}
	if (in_car < 0)
		draw(p, F_P0 + you_who * 2 + ((hstep >> 3) & 1), (between(hox, hx, a) >> 4) - (camx_at - camx),
		     between(hoy, hy, a) >> 4);
	hud(p);
	done = now = vbl_count();
	while ((long)((show_at - 1) - now) > 0) {
		vbl_after(now);
		now = vbl_count();
	}
	flip_vbl = PAGE_SHOW(back);
	back ^= 1;
	return done;
}

/* ---- the screens ---- */

static void screen(const char *const *lines)
{
	unsigned char *p = page[back];
	int i, y = 60;

	vbl_after(flip_vbl);
	memset(p, 0xff, 64 * SH);		/* (the tileset's black) */
	for (i = 0; lines[i]; i++) {
		if (i == 0) {
			ptext_big(p, (SW - 6 * 3 * (int)strlen(lines[i])) / 2, y, lines[i], 3, 1);
			y += 13 * 3 + 20;
		} else {
			ptext(p, (SW - 6 * (int)strlen(lines[i])) / 2, y, lines[i], 1);
			y += 17;
		}
	}
	flip_vbl = PAGE_SHOW(back);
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
			if (k == KEY_Q && (HELD(KEY_LEFTCTRL) || HELD(KEY_RIGHTCTRL) || (NUG_CMD_ALT && HELD(KEY_LEFTALT))))
				return -1;
			*pressed = k;
			last_dir = k == KEY_UP || k == KEY_W ? 0 : k == KEY_RIGHT || k == KEY_D ? 1 :
				   k == KEY_DOWN || k == KEY_S ? 2 : k == KEY_LEFT || k == KEY_A ? 3 : last_dir;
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

static int demo;		/* (a test's, /tmp/gbctest: it borrows the car beside it, drives) */

static void demo_keys(long t)
{
	static const int ks[4] = { KEY_UP, KEY_LEFT, KEY_DOWN, KEY_RIGHT };
	int i;

	for (i = 0; i < 4; i++)
		held[ks[i] >> 3] &= ~(1 << (ks[i] & 7));
	if (in_car < 0) {
		static long last;

		if (t - last > 300) {
			last = t;
			borrow_or_leave();
		}
		held[KEY_RIGHT >> 3] |= 1 << (KEY_RIGHT & 7);
		return;
	}
	i = (t / 2500) % 4;			/* (round the blocks: up, right, down, left) */
	held[(i == 0 ? KEY_UP : i == 1 ? KEY_RIGHT : i == 2 ? KEY_DOWN : KEY_LEFT) >> 3] |=
		1 << ((i == 0 ? KEY_UP : i == 1 ? KEY_RIGHT : i == 2 ? KEY_DOWN : KEY_LEFT) & 7);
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
	hx = ((long)(3 * BLK + RW) * TS + 8) << 4, hy = ((long)(3 * BLK + 6) * TS) << 4;
	you_who = rnd(GBC_NPEOPLE - 1);
	in_car = -1, borrowed = 0;
	spawn_car((long)lane_at(0, 3) << 4, ((long)(3 * BLK + 8) * TS) << 4, 0, rnd(2), DR_NONE);
	camx = (hx >> 4) - SW / 2, camy = (hy >> 4) - VH / 2;
	for (i = 0; i < 40; i++)
		traffic_keep();
	say("Great Borrow Car 6. Return beside anything to borrow it.");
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
	nug_about("Great Borrow Car 6\nEvery vehicle in town is yours to borrow.\n"
		  "The city: a tileset of our own copy (not for sharing).\nPart of Nugget Linux.");
	nug_help("Great Borrow Car 6",
		 "Great Borrow Car 6\n"
		 "A city from above, its traffic going round, and\n"
		 "every vehicle in it yours to borrow.\n"
		 "\n"
		 "Arrows (or W A S D): walk; in a vehicle, an arrow\n"
		 "turns that way and goes; back the way you came\n"
		 "brakes, then turns about.\n"
		 "Return: borrow what's beside you (or get out).\n"
		 "Space: the horn. Esc: pause. Command-Q: quit.");
	if (nug_window(320, 60, NUG_REDRAWS | NUG_DIRECT | NUG_NOPOINTER, "Great Borrow Car 6") < 0)
		return 1;
#ifdef SE30		/* (nug_pages: the Plus's pages, in the middle of a bigger screen) */
	if (nug_screen_w < SW || nug_screen_h < SH) {
#else
	if (nug_screen_w != SW || nug_screen_h != SH) {
#endif
		nug_beep();
		return 1;
	}
	fbfd = open("/dev/fb0", O_RDWR);
#ifdef SE30
	(void)fix, (void)alt;
	if (fbfd < 0 || !nug_pages(&page[0], &page[1]))	/* (the pages in memory) */
		return 1;
#else
	if (fbfd < 0 || ioctl(fbfd, FBIOGET_FSCREENINFO, &fix) || ioctl(fbfd, MACPLUSFB_ALT, &alt) || !alt)
		return 1;
#endif
	ring = zalloc(RINGB * RINGR);
	ring1 = zalloc(RINGB * RINGR);
	pool = zalloc(POOL);
	solid = zalloc((long)SB * MC);
	if (!ring || !ring1 || !pool || !solid || !city_unpack())
		return 1;
	kdim_make();
	{
		int i;

		carve_left = 0;
		for (i = 0; i < NB; i++)
			if (!(owner[i] = carve(NB * IN * IN)))
				return 1;
	}
	if (!nug_fullscreen(1)) {
		nug_beep();
		return 1;
	}
#ifndef SE30
	page[0] = (unsigned char *)fix.smem_start;
	page[1] = (unsigned char *)alt;
#endif
	back = 1;
	{
		unsigned long a = 0;

		if (nug_vbladdr(fbfd, &a) == 0 && a)
			vblp = (volatile unsigned long *)a;
	}
	ioctl(fbfd, MACPLUSFB_VBLS, &flip_vbl);
	flip_vbl--;
	seed = time(NULL) ^ getpid();
	kfd = nug_keyboard();
	if (kfd >= 0)
		ioctl(kfd, EVIOCGRAB, 1);
	demo = access("/tmp/gbctest", F_OK) == 0;
	no_traffic = access("/tmp/gbcnotraffic", F_OK) == 0;
	if (demo)
		seed = 1;			/* (the test the same each run) */
again:
	if (!demo) {
		static const char *const l[] = { "GREAT BORROW CAR CITY", "Every vehicle in town is yours to borrow.",
						 "(Some returns may be late.)", "",
						 "Arrows: walk -- or, in a vehicle, drive.",
						 "Return: borrow what's beside you, or get out.",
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
	vbl0 = vbl_count();
	last = vbl_ms(vbl0 + 1);
	for (;;) {
		static int look;
		int steps;
		static long cost16 = 64;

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
			vbl0 = vbl_count();
			last = vbl_ms(vbl0 + 1);
		}
		t = now_ms();
		if (demo)
			demo_keys(t);
		{
			unsigned long vb, show;
			long at;

			vb = vbl_count();
			show = vb + ((cost16 + 8) >> 4);	/* (the nearest blank: none waited for) */
			if ((long)(show - (flip_vbl + 2)) < 0)
				show = flip_vbl + 2;
			at = vbl_ms(show);
			for (steps = 0; at - last >= STEP && steps < 8; steps++, last += STEP)
				step();
			if (at - last > STEP)
				last = at;
			cost16 += ((long)(frame((int)((at - last) * 13) >> 4, show) - vb) * 16 - cost16) >> 2;
			if (cost16 < 16)
				cost16 = 16;
		}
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
