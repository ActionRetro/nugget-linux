/*
 * actionguy.c: Super Action Guy -- a platformer, full screen, on the SDK
 * (nugapp.h). He runs and jumps through five levels: get every key, and the door opens;
 * coins for the count, hearts for lives; stomp the walkers, keep off the
 * fliers and the spikes, and don't fall.
 *
 * The art is Kenney's 1-Bit Platformer Pack (CC0, kenney.nl): agart.h,
 * its tiles (mkagart.py), white on black as the pack draws them, each
 * drawn twice its size (32 by 32: 16 tiles across, 10 down in sight).
 *
 * Drawing: the screen's two pages, one shown while the other's drawn
 * (macplusfb's). The view follows him, smoothly: across a byte (8 pixels)
 * at a time, up and down by any row. The level's picture is kept in ring,
 * all its rows and RC of its columns round the view, each column drawn as
 * it comes into the ring (one at a time as the view moves on) -- not the
 * whole view again. A page is the view copied from ring (20 KB: a frame's
 * work) when the view's moved since that page was drawn; else only where
 * the sprites were on it is put back, a few hundred bytes. A tile changed
 * (a coin taken, the door opened): into ring, and each page copied again.
 *
 * The game's own time: steps of 20 ms (50 a second), as many as the time
 * that's passed, whatever the frames.
 */
#include <string.h>
#include <stdlib.h>
#include <fcntl.h>
#include <unistd.h>
#include <time.h>
#include <sys/ioctl.h>
#include <sys/select.h>
#include <linux/input.h>
#include <linux/fb.h>
#include "nugapp.h"
#include "font6x13.h"	/* (the desktop's terminal font: the HUD's, the menu's) */
#include "agart.h"	/* the tiles (mkagart.py) */
#include "aglevels.h"	/* the levels (mkaglevels.py) */

#define MACPLUSFB_PAGE	_IOW('F', 0x90, int)		/* (macplusfb's: 0 main, 1 alternate) */
#define MACPLUSFB_VBLS	_IOR('F', 0x91, unsigned long)
#define MACPLUSFB_ALT	_IOR('F', 0x92, unsigned long)

#define HUDH	22			/* the status line's rows, at the top */
#define VROWS	20			/* the level's rows */
#define SROWS	10			/* its rows in sight (each tile drawn twice
					 * its size: 32 by 32) */
#define VCOLS	16			/* its columns in sight */
#define PFH	(SROWS * 32)		/* 320: the playfield's rows */
#define PF	(HUDH * 64)		/* (its first byte on a page) */
#define MAXW	128			/* (the widest level) */
#define STEP	20			/* ms a step of the game */

/* ---- the screen ---- */

static int win = -1, fbfd = -1, back, pfull[2] = { 1, 1 };
static int pcx[2] = { -1, -1 }, pcy[2];	/* (the view where each page was drawn) */
static unsigned char *page[2];
static unsigned long flip_vbl;
#define RC	18			/* the ring's columns (17 in sight at most) */
#define RB	(RC * 4)		/* (its bytes across: 4 a column) */
static unsigned char ring[VROWS * 32 * RB];	/* the level's picture round the view */
static int ring_lo = 0, ring_n = 0;	/* (the level's columns in it) */
static int kfd = -1, grabbed;
static unsigned char held[KEY_MAX / 8 + 1];
#define HELD(k)	(held[(k) >> 3] & (1 << ((k) & 7)))

/* what each page had drawn on it over the level: the sprites' boxes
 * (bytes x0 to x1, rows y0 to y1, the screen's) */
struct box { short x0, x1, y0, y1; };
#define NBOX	32
static struct box olds[2][NBOX];
static int nold[2];

static long now_ms(void)
{
	struct timespec t;

	clock_gettime(CLOCK_MONOTONIC, &t);
	return t.tv_sec * 1000 + t.tv_nsec / 1000000;
}

/* ---- the level ---- */

static char g[VROWS][MAXW + 1];		/* (its characters: aglevels.h's) */
static int lw, level;			/* (its columns) */
static int camx, camy;			/* the view's corner: the screen's pixels (2x) of
					 * the level, camx a multiple of 8 */
static int cam_fx, cam_fy, cam_ty;	/* (where it's easing, 1/16; its row's aim) */
static unsigned short dbl[256];		/* (a byte's bits each twice: drawn 2x) */
static int coins, coins_all, keys, keys_all, lives = 3;

#define SOLID(c)	((c) == '#' || (c) == 'B' || (c) == 'x')

static char at(int x, int y)
{
	if (x < 0 || x >= lw)
		return '#';		/* (the sides: walls) */
	if (y < 0 || y >= VROWS)
		return ' ';		/* (above: sky; below: a fall) */
	return g[y][x];
}

/* a ladder's top: stood on, as a platform (climbed down from) */
static int ladder_top(int x, int y)
{
	return at(x, y) == 'H' && at(x, y - 1) != 'H';
}

/* the tile drawn for the level's (x, y): its number, -1 none */
static int ground_tile(int x, int y, char c, int base)
{
	int l = at(x - 1, y) == c || x == 0, r = at(x + 1, y) == c || x == lw - 1;
	int u = y > 0 && at(x, y - 1) == c, d = y == VROWS - 1 || at(x, y + 1) == c;
	int col = !l && !r ? 3 : !l ? 0 : !r ? 2 : 1, row = !u && !d ? 3 : !u ? 0 : !d ? 2 : 1;

	return (5 + row) * 20 + base + col;
}

static int tile_of(int x, int y)
{
	char c = at(x, y);

	switch (c) {
	case '#': return ground_tile(x, y, c, 15);
	case 'B': return ground_tile(x, y, c, 10);
	case '=': return at(x - 1, y) != '=' && at(x + 1, y) == '=' ? 147 :
			 at(x + 1, y) != '=' && at(x - 1, y) == '=' ? 149 : 148;
	case 'H': return 80;
	case '^': return 122;
	case 'o': return 2;
	case 'k': return 96;
	case 'h': return 41;
	case 'D': return 56;
	case 'O': return 58;		/* (the door, open) */
	case 's': return 163;
	case 'x': return 10;
	case '"': return 38;
	case ',': return 16;
	case 'm': return 53;
	case '>': return 186;
	case '!': return 185;
	}
	return -1;
}

/* (a tile's row, its bits each twice: 32) */
static unsigned long dbl32(unsigned short v)
{
	return (unsigned long)dbl[v >> 8] << 16 | dbl[v & 0xff];
}

/* the level's column tc into the ring: its tiles, twice their size */
static void ring_col(int tc)
{
	int ty, i;
	unsigned char *q0 = ring + (tc % RC) * 4;

	for (ty = 0; ty < VROWS; ty++) {
		int t = tile_of(tc, ty);
		unsigned char *q = q0 + ty * 32 * RB;

		for (i = 0; i < 16; i++, q += 2 * RB) {
			unsigned long v = ~dbl32(t < 0 ? 0 : tiles[t][i]);

			q[0] = q[RB] = v >> 24;
			q[1] = q[RB + 1] = v >> 16;
			q[2] = q[RB + 2] = v >> 8;
			q[3] = q[RB + 3] = v;
		}
	}
}

/* the columns in sight in the ring (those come into it drawn; all, if
 * the view's jumped) */
static void ring_need(int all)
{
	int c0 = camx / 32, lo = c0, n = lw - c0 < RC ? lw - c0 : RC, c;

	if (!all && lo >= ring_lo && lo + n <= ring_lo + ring_n)
		return;
	for (c = lo; c < lo + n; c++)
		if (all || c < ring_lo || c >= ring_lo + ring_n)
			ring_col(c);
	ring_lo = lo;
	ring_n = n;
}

/* a tile of the level changed: in the ring, and each page drawn again */
static void set_at(int x, int y, char c)
{
	g[y][x] = c;
	if (x >= ring_lo && x < ring_lo + ring_n)
		ring_col(x);
	pfull[0] = pfull[1] = 1;
}

/* ---- the things that move: him, the foes ---- */

/* (positions in 1/16 of a pixel, the level's) */
#define PX(v)	((v) >> 4)
enum { M_BLOB, M_BEETLE, M_DRONE, M_BAT };
#define NMOB	24
static struct mob {
	char kind, dir, dead;		/* (dead: steps left squashed; -1 gone) */
	int x, y, vy, by;		/* (by: a flier's middle) */
	int t;
} mob[NMOB];
static int nmob;

/* He: the box he's in (10 by 12 pixels, its picture 3 left of it, 4
 * above), its speeds; on the ground, on a ladder; how long since it left
 * the ground and since Jump was pressed (a jump a moment late, or early,
 * still one) */
#define BW	10
#define BH	12
static int bx, by, bvx, bvy, on_ground, climbing, face, coyote, jbuf, jheld;
static int dying, won_t, walk_t, spring_x = -1, spring_y, spring_t, msg_t;
static const char *msg;
static int over;			/* (1 game over, 2 won: the title next) */

/* the steps' numbers, per step (1/16 pixel) */
#define ACC	4			/* running: faster */
#define AIRACC	3
#define FRIC	5			/* (let go: slower) */
#define MAXV	36			/* (2.25 pixels a step: 112 a second) */
#define GRAV	6
#define JUMPV	112			/* (nearly 4 tiles: 3 up, with room) */
#define CUTV	40			/* (Jump let go: no faster up than this) */
#define SPRINGV	160			/* (8 tiles) */
#define MAXFALL	90
#define CLIMBV	24

static void sfx(int hz, int hz2, int ms)
{
	struct nug_note n = { hz, hz2, ms, 200, NUG_FADE };

	nug_notes(&n, 1);
}

/*
 * The view: eased toward him (a little ahead, the way he faces); up and
 * down only once he's landed or is climbing -- not each jump -- or he's
 * near its top or foot. at once: there, no easing (a level's start).
 */
static void cam_follow(int at_once)
{
	int sy = PX(by) * 2 - camy, tx, mx = lw * 32 - 512, my = VROWS * 32 - PFH;

	if (dying)
		return;
	tx = PX(bx) * 2 + BW - 256 + face * 48;
	tx = tx < 0 ? 0 : tx > mx ? mx : tx;
	if (on_ground || climbing || sy < 72 || sy > PFH - 72)
		cam_ty = PX(by) * 2 - 200;
	cam_ty = cam_ty < 0 ? 0 : cam_ty > my ? my : cam_ty;
	if (at_once) {
		cam_fx = tx << 4;
		cam_fy = cam_ty << 4;
	} else {
		cam_fx += ((tx << 4) - cam_fx) / 6;
		cam_fy += ((cam_ty << 4) - cam_fy) / 6;
	}
	camx = (cam_fx >> 4) & ~7;
	camy = (cam_fy >> 4) & ~1;
	ring_need(0);
}

static void start_level(int l)
{
	int x, y;

	level = l;
	lw = 0;
	for (y = 0; y < VROWS; y++) {
		int n = strlen(levels[l].row[y]);

		if (n > lw)
			lw = n;
	}
	if (lw > MAXW)
		lw = MAXW;
	coins = coins_all = keys = keys_all = 0;
	nmob = 0;
	for (y = 0; y < VROWS; y++) {
		memset(g[y], ' ', lw);
		memcpy(g[y], levels[l].row[y], strlen(levels[l].row[y]) < (size_t)lw ?
		       strlen(levels[l].row[y]) : (size_t)lw);
		g[y][lw] = 0;
		for (x = 0; x < lw; x++) {
			char c = g[y][x];
			int k = c == 'w' ? M_BLOB : c == 'b' ? M_BEETLE : c == 'f' ? M_DRONE :
				c == 'v' ? M_BAT : -1;

			if (c == 'o')
				coins_all++;
			if (c == 'k')
				keys_all++;
			if (c == 'P') {
				bx = (x * 16 + 3) << 4;
				by = (y * 16 + 4) << 4;
				g[y][x] = ' ';
			}
			if (k >= 0 && nmob < NMOB) {
				struct mob *m = &mob[nmob++];

				memset(m, 0, sizeof(*m));
				m->kind = k;
				m->x = (x * 16) << 4;
				m->y = m->by = (y * 16) << 4;
				m->dir = x & 1 ? 1 : -1;
				m->t = x * 5;
				g[y][x] = ' ';
			}
		}
	}
	bvx = bvy = 0;
	on_ground = climbing = dying = won_t = 0;
	coyote = jbuf = 0;
	face = 1;
	spring_x = -1;
	cam_ty = PX(by) * 2 - 200;
	cam_follow(1);
	ring_need(1);
	pfull[0] = pfull[1] = 1;
	msg = levels[l].name;
	msg_t = 120;
}

/* (a box's tiles, in pixels x0 to x1, y0 to y1 -- inclusive -- any so) */
static int box_solid(int x0, int y0, int x1, int y1)
{
	int x, y;

	for (y = y0 >> 4; y <= y1 >> 4; y++)
		for (x = x0 >> 4; x <= x1 >> 4; x++)
			if (SOLID(at(x, y)))
				return 1;
	return 0;
}

/* (the tile under a foot at pixel x, the row y: stood on?) */
static int floor_at(int x, int y)
{
	char c = at(x >> 4, y >> 4);

	return SOLID(c) || c == '=' || ladder_top(x >> 4, y >> 4);
}

/* (a row's top, at pixel y, under pixels x0 to x1: to stand on -- a
 * platform or a ladder's top only if not going down through it) */
static int standable(int x0, int x1, int y, int down)
{
	char a = at(x0 >> 4, y >> 4), b = at(x1 >> 4, y >> 4);

	if (SOLID(a) || SOLID(b))
		return 1;
	return !down && (floor_at(x0, y) || floor_at(x1, y));
}

/* ---- his step ---- */

static void die(void)
{
	if (dying || won_t)
		return;
	dying = 70;			/* (a hop, a fall off the screen, then again) */
	bvy = -70;
	bvx = 0;
	climbing = 0;
	sfx(330, 80, 500);
}

static void take(int x, int y)
{
	char c = at(x, y);
	int k;

	if (c == 'o') {
		set_at(x, y, ' ');
		coins++;
		nug_play("T300 V5 B6/32 E7/16");
	} else if (c == 'k') {
		set_at(x, y, ' ');
		if (++keys == keys_all) {
			for (k = 0; k < VROWS * lw; k++)	/* (every door: open) */
				if (g[k / lw][k % lw] == 'D')
					set_at(k % lw, k / lw, 'O');
			msg = "All the keys: the door's open!";
			nug_play("T200 V6 C6/16 E6/16 G6/16 C7/8");
		} else {
			msg = "A key!";
			nug_play("T200 V6 G5/16 C6/8");
		}
		msg_t = 100;
	} else if (c == 'h') {
		set_at(x, y, ' ');
		if (lives < 5)
			lives++;
		msg = "A life!";
		msg_t = 80;
		nug_play("T200 V6 E6/16 G6/16 E7/8");
	} else if (c == 'O' && !won_t) {
		won_t = 90;
		msg = level + 1 < NLEVEL ? "Out!" : "Super Action Guy wins!";
		msg_t = 90;
		nug_play("T180 V6 C6/16 E6/16 G6/16 C7/16 G6/16 C7/4");
	}
}

static void guy_step(void)
{
	int left = HELD(KEY_LEFT) || HELD(KEY_A), right = HELD(KEY_RIGHT) || HELD(KEY_D);
	int up = HELD(KEY_UP) || HELD(KEY_W), down = HELD(KEY_DOWN) || HELD(KEY_S);
	int jump = HELD(KEY_SPACE) || HELD(KEY_UP) || HELD(KEY_W) || HELD(KEY_Z);
	int cx, ny, nx, x0, x1, y, oy;

	if (dying) {			/* (falling, through everything) */
		bvy += GRAV;
		by += bvy;
		if (--dying == 0) {
			if (--lives <= 0) {
				over = 1;
				return;
			}
			start_level(level);
		}
		return;
	}
	if (won_t) {
		if (--won_t == 0) {
			if (level + 1 < NLEVEL)
				start_level(level + 1);
			else
				over = 2;
		}
		return;
	}
	if (jump && !jheld)
		jbuf = 6;			/* (pressed: a jump for the next 6 steps) */
	else if (jbuf)
		jbuf--;
	cx = PX(bx) + BW / 2;
	/* the ladder: Up or Down at one (Down: from the top of one too) */
	if (!climbing && ((up && at(cx >> 4, (PX(by) + BH / 2) >> 4) == 'H') ||
			  (down && on_ground && ladder_top(cx >> 4, (PX(by) + BH) >> 4)))) {
		climbing = 1;
		bx = (((cx >> 4) * 16 + 8 - BW / 2)) << 4;	/* (on it, in the middle) */
		bvx = 0;
		jbuf = 0;
	}
	if (climbing) {
		bvy = up ? -CLIMBV : down ? CLIMBV : 0;
		ny = by + bvy;
		/* (off its top: standing on it; off its foot: let go) */
		if (at(cx >> 4, (PX(ny) + BH - 1) >> 4) != 'H' && at(cx >> 4, (PX(ny) + BH / 2) >> 4) != 'H') {
			climbing = 0;
			if (bvy < 0)		/* (up off the top: onto it) */
				ny = (((PX(ny) + BH) >> 4) * 16 + 16 - BH) << 4;
		}
		if (down && floor_at(cx, PX(ny) + BH) && !ladder_top(cx >> 4, (PX(ny) + BH) >> 4) &&
		    at(cx >> 4, (PX(ny) + BH) >> 4) != 'H')
			climbing = 0;	/* (down onto the ground) */
		by = ny;
		if (jbuf && (left || right)) {	/* (a jump off it, sideways) */
			climbing = 0;
			bvy = -JUMPV * 3 / 4;
			jbuf = 0;
		}
		walk_t += bvy != 0;
		jheld = jump;
		goto hits;
	}
	/* running */
	if (left && !right) {
		bvx -= on_ground ? ACC : AIRACC;
		face = -1;
	} else if (right && !left) {
		bvx += on_ground ? ACC : AIRACC;
		face = 1;
	} else if (bvx > 0)
		bvx = bvx > FRIC ? bvx - FRIC : 0;
	else if (bvx < 0)
		bvx = bvx < -FRIC ? bvx + FRIC : 0;
	if (bvx > MAXV)
		bvx = MAXV;
	if (bvx < -MAXV)
		bvx = -MAXV;
	/* jumping: from the ground, or just off it */
	coyote = on_ground ? 6 : coyote ? coyote - 1 : 0;
	if (jbuf && coyote) {
		bvy = -JUMPV;
		jbuf = coyote = 0;
		on_ground = 0;
		sfx(380, 760, 70);
	}
	if (!jump && bvy < -CUTV)		/* (let go early: a smaller jump) */
		bvy = -CUTV;
	jheld = jump;
	bvy += GRAV;
	if (bvy > MAXFALL)
		bvy = MAXFALL;
	/* across, then up or down: stopped by blocks */
	nx = bx + bvx;
	if (box_solid(PX(nx), PX(by), PX(nx) + BW - 1, PX(by) + BH - 1)) {
		nx = bvx > 0 ? ((((PX(nx) + BW - 1) >> 4) * 16 - BW) << 4) : ((((PX(nx) >> 4) + 1) * 16) << 4);
		bvx = 0;
	}
	bx = nx;
	x0 = PX(bx);
	x1 = x0 + BW - 1;
	oy = PX(by) + BH;			/* (just under the feet, before) */
	ny = by + bvy;
	if (bvy > 0) {				/* (each row's top passed: stood on?) */
		for (y = (oy + 15) & ~15; y <= PX(ny) + BH; y += 16)
			if (standable(x0, x1, y, down)) {
				ny = (y - BH) << 4;
				bvy = 0;
				break;
			}
	} else if (bvy < 0 && box_solid(x0, PX(ny), x1, PX(ny))) {
		ny = (((PX(ny) >> 4) + 1) * 16) << 4;	/* (a head bumped) */
		bvy = 0;
	}
	by = ny;
	on_ground = bvy >= 0 && !((PX(by) + BH) & 15) && standable(x0, x1, PX(by) + BH, down);
	if (on_ground) {
		bvy = 0;
		by = PX(by) << 4;		/* (on it exactly: no creeping down) */
		walk_t += bvx != 0;
	}
	/* a spring under it: up, high */
	if (on_ground && at(cx >> 4, (PX(by) + BH) >> 4) == 's') {
		bvy = -SPRINGV;
		on_ground = 0;
		spring_x = cx >> 4;
		spring_y = (PX(by) + BH) >> 4;
		spring_t = 12;
		nug_play("T400 V6 C5/32 G5/32 C6/32 G6/16");
	}
hits:
	if (PX(by) > VROWS * 16 + 8) {		/* (fell) */
		die();
		return;
	}
	/* what it's touching: taken; spikes (their lower half) */
	{
		int tx, ty, yy0 = PX(by), yy1 = PX(by) + BH - 1;

		for (ty = yy0 >> 4; ty <= yy1 >> 4; ty++)
			for (tx = PX(bx) >> 4; tx <= (PX(bx) + BW - 1) >> 4; tx++) {
				if (at(tx, ty) == '^' && yy1 >= ty * 16 + 8)
					die();
				take(tx, ty);
			}
	}
	cam_follow(0);
	if (spring_t)
		spring_t--;
}

/* ---- the foes' step ---- */

static const signed char wave[16] = { 0, 6, 11, 15, 16, 15, 11, 6, 0, -6, -11, -15, -16, -15, -11, -6 };

static void mob_step(struct mob *m)
{
	int speed = m->kind == M_BLOB ? 12 : m->kind == M_BEETLE ? 20 : 14, nx, x0, y1;

	m->t++;
	if (m->dead) {
		if (m->dead > 0)
			m->dead--;
		if (!m->dead)
			m->dead = -1;
		return;
	}
	if (m->kind == M_BAT) {
		m->y = m->by + wave[(m->t / 4) & 15] * 24;
		return;
	}
	nx = m->x + m->dir * speed;
	x0 = PX(nx) + 2;
	if (m->kind == M_DRONE) {
		if (box_solid(x0, PX(m->y) + 3, x0 + 11, PX(m->y) + 12))
			m->dir = -m->dir;
		else
			m->x = nx;
		m->y = m->by + wave[(m->t / 3) & 15] * 3;
		return;
	}
	/* walkers: stand, or fall; walk, turn at a wall or an edge */
	y1 = PX(m->y) + 16;			/* (just under its feet) */
	if (!(y1 & 15) && (floor_at(PX(m->x) + 3, y1) || floor_at(PX(m->x) + 12, y1)))
		m->vy = 0;
	else {
		int y;

		m->vy += GRAV;
		if (m->vy > MAXFALL)
			m->vy = MAXFALL;
		m->y += m->vy;
		for (y = (y1 + 15) & ~15; y <= PX(m->y) + 16; y += 16)
			if (floor_at(PX(m->x) + 3, y) || floor_at(PX(m->x) + 12, y)) {
				m->y = (y - 16) << 4;
				m->vy = 0;
				break;
			}
		if (PX(m->y) > VROWS * 16 + 16) {
			m->dead = -1;
			return;
		}
	}
	if (m->vy == 0) {
		int fx = m->dir > 0 ? x0 + 12 : x0 - 1;

		if (box_solid(x0, PX(m->y) + 4, x0 + 11, PX(m->y) + 15) || !floor_at(fx, PX(m->y) + 16))
			m->dir = -m->dir;
		else
			m->x = nx;
	}
}

/* He against the foes: on top of a walker, a stomp; else hurt */
static void mob_hits(void)
{
	int i, ax0 = PX(bx), ay0 = PX(by), ax1 = ax0 + BW, ay1 = ay0 + BH;

	if (dying || won_t)
		return;
	for (i = 0; i < nmob; i++) {
		struct mob *m = &mob[i];
		int x0 = PX(m->x) + 2, x1 = x0 + 12, y0 = PX(m->y) + (m->kind <= M_BEETLE ? 5 : 3), y1 = y0 + 10;

		if (m->dead || ax1 <= x0 || ax0 >= x1 || ay1 <= y0 || ay0 >= y1)
			continue;
		if (bvy > 0 && ay1 - PX(bvy) <= y0 + 4 && m->kind <= M_BEETLE) {
			m->dead = 25;		/* (squashed a moment, then gone) */
			bvy = jheld ? -JUMPV : -64;
			sfx(240, 120, 90);
		} else
			die();
	}
}

/* ---- drawing ---- */

static unsigned short rev16(unsigned short v)
{
	v = (v >> 1 & 0x5555) | (v & 0x5555) << 1;
	v = (v >> 2 & 0x3333) | (v & 0x3333) << 2;
	v = (v >> 4 & 0x0f0f) | (v & 0x0f0f) << 4;
	return v >> 8 | v << 8;
}

/* a tile drawn as a sprite on page p at pixel x, the playfield's row y:
 * its white, and black round it (a pixel's outline, so it stands out on
 * the tiles); flipped across for -1. Where it went: olds. */
static unsigned short smask[400][16];
static unsigned char smask_ok[400 / 8];

static void sprite(unsigned char *p, int x, int y, int t, int flip)
{
	int r, b, bx0, sh, k = back;

	if (!(smask_ok[t >> 3] & 1 << (t & 7))) {	/* (its outline: the white, grown by one) */
		for (r = 0; r < 16; r++) {
			unsigned short w = tiles[t][r], m = w | w << 1 | w >> 1;

			if (r)
				m |= tiles[t][r - 1];
			if (r < 15)
				m |= tiles[t][r + 1];
			smask[t][r] = m;
		}
		smask_ok[t >> 3] |= 1 << (t & 7);
	}
	/* (the level's pixels to the screen's: twice, from the view's corner) */
	x = x * 2 - camx;
	y = y * 2 - camy;
	if (x <= -32 || x >= 512 || y <= -32 || y >= PFH)
		return;
	bx0 = x >> 3;
	sh = x & 7;
	for (r = 0; r < 16; r++) {
		unsigned short w = tiles[t][r], mm = smask[t][r];
		unsigned long m, v;
		unsigned char mb[5], vb[5];
		int yy, h;

		if (!mm)
			continue;
		if (flip)
			w = rev16(w), mm = rev16(mm);
		m = dbl32(mm);
		v = dbl32(mm & ~w);		/* (black: within, not white) */
		for (b = 0; b < 4; b++) {	/* (its 4 bytes, shifted into 5) */
			mb[b] = m >> (24 - 8 * b);
			vb[b] = v >> (24 - 8 * b);
		}
		mb[4] = vb[4] = 0;
		if (sh)
			for (b = 4; b >= 0; b--) {
				mb[b] = mb[b] >> sh | (b ? mb[b - 1] << (8 - sh) : 0);
				vb[b] = vb[b] >> sh | (b ? vb[b - 1] << (8 - sh) : 0);
			}
		for (h = 0; h < 2; h++) {
			unsigned char *q;

			yy = y + 2 * r + h;
			if (yy < 0 || yy >= PFH)
				continue;
			q = p + PF + yy * 64;
			for (b = 0; b < 5; b++)
				if (mb[b] && bx0 + b >= 0 && bx0 + b < 64)
					q[bx0 + b] = (q[bx0 + b] & ~mb[b]) | (vb[b] & mb[b]);
		}
	}
	if (nold[k] < NBOX) {
		struct box *o = &olds[k][nold[k]++];

		o->x0 = bx0 < 0 ? 0 : bx0;
		o->x1 = bx0 + 5 > 64 ? 64 : bx0 + 5;
		o->y0 = y < 0 ? 0 : y;
		o->y1 = y + 32 > PFH ? PFH : y + 32;
	} else
		pfull[k] = 1;
}

/* (page p's rows y0 to y1 of bytes x0 to x1, the view's, from the ring:
 * a row in one copy, or two where it wraps round) */
static void restore(unsigned char *p, int x0, int x1, int y0, int y1)
{
	int sb = (camx / 8 + x0) % RB, n = x1 - x0, a = n < RB - sb ? n : RB - sb;
	const unsigned char *s = ring + (camy + y0) * RB;
	unsigned char *d = p + PF + y0 * 64 + x0;

	for (; y0 < y1; y0++, s += RB, d += 64) {
		memcpy(d, s + sb, a);
		if (n > a)
			memcpy(d + a, s, n - a);
	}
}

/* (text in the fixed font, white, on page p at x, y) */
static void ptext(unsigned char *p, int x, int y, const char *s)
{
	for (; *s && x + 6 <= 512; s++, x += 6) {
		const unsigned char *gl = font6x13 + 13 * (*s < 32 || *s > 126 ? 0 : *s - 32);
		unsigned char *q = p + y * 64 + (x >> 3);
		int r;

		for (r = 0; r < 13; r++, q += 64) {
			unsigned v = (unsigned)(gl[r] & 0xfc) << 8 >> (x & 7);

			q[0] &= ~(v >> 8);
			if ((x >> 3) + 1 < 64)
				q[1] &= ~v;
		}
	}
}

/* (big text: the font's pixels k by k, white) */
static void ptext_big(unsigned char *p, int x, int y, const char *s, int k)
{
	int r, c, i;

	for (; *s; s++, x += 6 * k) {
		const unsigned char *gl = font6x13 + 13 * (*s < 32 || *s > 126 ? 0 : *s - 32);

		for (r = 0; r < 13; r++)
			for (c = 0; c < 6; c++)
				if (gl[r] & 0x80 >> c)
					for (i = 0; i < k; i++) {
						int xx = x + c * k, yy = y + r * k + i, j;

						for (j = 0; j < k; j++)
							p[yy * 64 + ((xx + j) >> 3)] &= ~(0x80 >> ((xx + j) & 7));
					}
	}
}

/* (a tile, opaque, on page p at x (a multiple of 8), y) */
static void ptile(unsigned char *p, int x, int y, int t)
{
	int r;

	for (r = 0; r < 16; r++) {
		unsigned v = (unsigned short)~tiles[t][r];

		p[(y + r) * 64 + (x >> 3)] = v >> 8;
		p[(y + r) * 64 + (x >> 3) + 1] = v;
	}
}

/* (a tile, opaque, twice its size, on page p at x (a multiple of 8), y --
 * cut at the screen's foot) */
static void ptile2(unsigned char *p, int x, int y, int t)
{
	int r, h, b;

	for (r = 0; r < 16; r++) {
		unsigned long v = ~dbl32(tiles[t][r]);

		for (h = 0; h < 2; h++)
			if (y + 2 * r + h < 342)
				for (b = 0; b < 4; b++)
					p[(y + 2 * r + h) * 64 + (x >> 3) + b] = v >> (24 - 8 * b);
	}
}

static char *num(char *s, int v)
{
	char d[8];
	int k = 0;

	do
		d[k++] = '0' + v % 10;
	while ((v /= 10) && k < 7);
	while (k)
		*s++ = d[--k];
	*s = 0;
	return s;
}

/* the status line: lives, coins, keys, the level -- or a message (each
 * page's as last drawn: only again when it's changed) */
static char hud_was[2][80];

static void hud(unsigned char *p)
{
	char line[80], *q = line;
	int i;

	*q++ = '0' + lives;
	*q++ = '|';
	q = num(q, coins);
	*q++ = '/';
	q = num(q, coins_all);
	*q++ = '|';
	q = num(q, keys);
	*q++ = '/';
	q = num(q, keys_all);
	*q++ = '|';
	strcpy(q, msg && msg_t ? msg : levels[level].name);
	if (!strcmp(line, hud_was[back]))
		return;
	strcpy(hud_was[back], line);
	memset(p, 0xff, HUDH * 64);		/* (black) */
	for (i = 0; i < lives && i < 5; i++)
		ptile(p, 8 + i * 16, 3, 40);
	ptile(p, 104, 3, 2);
	q = line;
	q = num(q, coins);
	*q++ = '/';
	q = num(q, coins_all);
	ptext(p, 124, 5, line);
	ptile(p, 184, 3, 96);
	q = num(line, keys);
	*q++ = '/';
	num(q, keys_all);
	ptext(p, 204, 5, line);
	{
		const char *m = msg && msg_t ? msg : levels[level].name;
		char lv[48];

		if (!(msg && msg_t)) {
			q = num(strcpy(lv, "Level ") + 6, level + 1);
			*q++ = ':';
			*q++ = ' ';
			strcpy(q, m);
			m = lv;
		}
		ptext(p, 504 - 6 * (int)strlen(m), 5, m);
	}
	for (i = 0; i < 64; i++)		/* (a line under it) */
		p[(HUDH - 1) * 64 + i] = 0;
}

/* the page to draw into: once it's no longer shown */
static void page_wait(void)
{
	unsigned long n = flip_vbl;

	ioctl(fbfd, MACPLUSFB_VBLS, &n);
	if (n == flip_vbl)
		ioctl(fbfd, FBIO_WAITFORVSYNC, 0);
}

static void flip(void)
{
	ioctl(fbfd, MACPLUSFB_PAGE, back);
	ioctl(fbfd, MACPLUSFB_VBLS, &flip_vbl);
	back ^= 1;
}

static void draw(long t)
{
	unsigned char *p = page[back];
	int i, k = back;

	page_wait();
	if (pfull[k] || camx != pcx[k] || camy != pcy[k]) {	/* (the view: all of it) */
		restore(p, 0, 64, 0, PFH);
		pfull[k] = 0;
		pcx[k] = camx;
		pcy[k] = camy;
	} else
		for (i = 0; i < nold[k]; i++)
			restore(p, olds[k][i].x0, olds[k][i].x1, olds[k][i].y0, olds[k][i].y1);
	nold[k] = 0;
	if (spring_t)
		sprite(p, spring_x * 16, spring_y * 16, 165, 0);
	for (i = 0; i < nmob; i++) {
		struct mob *m = &mob[i];
		int f, base = m->kind == M_BLOB ? 320 : m->kind == M_BEETLE ? 360 : m->kind == M_DRONE ? 380 : 383;

		if (m->dead < 0)
			continue;
		f = m->dead ? (m->kind <= M_BEETLE ? base + 4 : base) :
		    m->kind <= M_BEETLE ? base + ((m->t / 6) & 3) : base + ((m->t / 4) & 1);
		sprite(p, PX(m->x), PX(m->y), f, m->dir > 0);
	}
	{
		int f = dying ? 266 : climbing ? 262 + ((walk_t / 6) & 1) :
			!on_ground ? (bvy < 0 ? 264 : 265) : bvx ? 260 + ((walk_t / 5) & 1) : 260;

		sprite(p, PX(bx) - 3, PX(by) - 4, f, face < 0);
	}
	hud(p);
	flip();
	(void)t;
}

/* ---- the menus ---- */

enum { K_NONE, K_UP, K_DOWN, K_OK, K_BACK, K_QUIT };

static void grab_check(void)
{
	if (kfd >= 0 && !grabbed) {
		grabbed = 1;
		ioctl(kfd, EVIOCGRAB, 1);
		memset(held, 0, sizeof(held));
	}
}

static int menu_key(void)
{
	for (;;) {
		struct nug_event e;
		struct input_event ev[8];
		fd_set rd;
		int n, i, top = nug_fd();

		grab_check();
		while ((n = nug_event(&e, 0)) > 0) {
			if (e.type == NUG_CLOSED)
				return K_QUIT;
			if (e.type != NUG_KEY || !e.n)
				continue;
			if (e.key[0] == 033 && e.n >= 3 && e.key[1] == '[')
				return e.key[2] == 'A' ? K_UP : e.key[2] == 'B' ? K_DOWN : K_NONE;
			if (e.key[0] == '\r' || e.key[0] == ' ')
				return K_OK;
			if (e.key[0] == 033)
				return K_BACK;
		}
		if (n < 0)
			return K_QUIT;
		while (kfd >= 0 && (n = read(kfd, ev, sizeof(ev))) > 0)
			for (i = 0; i < n / (int)sizeof(ev[0]); i++) {
				int k = ev[i].code;

				if (ev[i].type != EV_KEY)
					continue;
				if (ev[i].value)
					held[k >> 3] |= 1 << (k & 7);
				else
					held[k >> 3] &= ~(1 << (k & 7));
				if (ev[i].value != 1)
					continue;
				if (k == KEY_Q && (HELD(KEY_LEFTCTRL) || HELD(KEY_RIGHTCTRL)))
					return K_QUIT;
				if (k == KEY_UP || k == KEY_W)
					return K_UP;
				if (k == KEY_DOWN || k == KEY_S)
					return K_DOWN;
				if (k == KEY_ENTER || k == KEY_KPENTER || k == KEY_SPACE)
					return K_OK;
				if (k == KEY_ESC)
					return K_BACK;
			}
		FD_ZERO(&rd);
		FD_SET(top, &rd);
		if (kfd >= 0) {
			FD_SET(kfd, &rd);
			if (kfd > top)
				top = kfd;
		}
		select(top + 1, &rd, NULL, NULL, NULL);
	}
}

static void menu_draw(const char *const *line, int n, int sel, const char *head)
{
	unsigned char *p = page[back];
	int i, x;

	page_wait();
	memset(p, 0xff, 64 * 342);		/* (black) */
	ptext_big(p, (512 - 5 * 6 * 5) / 2, 14, "SUPER", 5);
	ptext_big(p, (512 - 10 * 6 * 5) / 2, 80, "ACTION GUY", 5);
	ptext(p, (512 - (int)strlen(head) * 6) / 2, 140, head);
	for (i = 0; i < n; i++) {
		int y = 176 + i * 24;

		ptext(p, (512 - (int)strlen(line[i]) * 6) / 2, y, line[i]);
		if (i == sel) {
			int r, c;

			for (r = y - 5; r < y + 17; r++)
				for (c = 22; c < 42; c++)
					p[r * 64 + c] ^= 0xff;
		}
	}
	for (x = 0; x < 512; x += 32) {		/* (a bit of ground, him on it) */
		ptile2(p, x, 310, 116);
	}
	ptile2(p, 232, 278, 260);
	ptile2(p, 312, 278, 56);
	ptext(p, (512 - 50 * 6) / 2, 270, "Arrows: run. Space or Up: jump. Up, Down: ladders.");
	flip();
	pfull[0] = pfull[1] = 1;
	hud_was[0][0] = hud_was[1][0] = 0;
}

/* 0 quit, 1 play (or go on), 2 the level again */
static int menu(int playing, const char *head)
{
	const char *top[3];
	int n = 0, sel = 0, k, it[3];

	if (playing) {
		top[n] = "Resume", it[n++] = 1;
		top[n] = "Restart Level", it[n++] = 2;
	} else
		top[n] = "Start Game", it[n++] = 1;
	top[n] = "Quit", it[n++] = 0;
	for (;;) {
		menu_draw(top, n, sel, head);
		k = menu_key();
		if (k == K_QUIT)
			return 0;
		if (k == K_UP)
			sel = (sel + n - 1) % n;
		else if (k == K_DOWN)
			sel = (sel + 1) % n;
		else if (k == K_BACK && playing)
			return 1;
		else if (k == K_OK)
			return it[sel];
	}
}

/* ---- the screen, the game ---- */

static int set_full(void)
{
	struct fb_fix_screeninfo fix;
	unsigned long alt = 0;

	fbfd = open("/dev/fb0", O_RDWR);
	if (fbfd < 0 || ioctl(fbfd, FBIOGET_FSCREENINFO, &fix) || ioctl(fbfd, MACPLUSFB_ALT, &alt) || !alt)
		return 0;
	if (!nug_fullscreen(1))
		return 0;
	page[0] = (unsigned char *)fix.smem_start;
	page[1] = (unsigned char *)alt;
	back = 1;			/* (the alternate first: the main one's the desktop's, shown) */
	ioctl(fbfd, MACPLUSFB_VBLS, &flip_vbl);
	flip_vbl--;
	return 1;
}

/* a test's (/tmp/agtest): no menu, the level in /tmp/aglevel; he runs
 * right and jumps (/tmp/agdemo) */
static int test_level(void)
{
	int fd = open("/tmp/aglevel", O_RDONLY), l = 0;
	char nb[4] = { 0 };

	if (fd >= 0) {
		if (read(fd, nb, 3) > 0)
			l = atoi(nb) - 1;
		close(fd);
	}
	return l >= 0 && l < NLEVEL ? l : 0;
}

int main(void)
{
	struct nug_event e;
	int r, test, demo;
	long t, last;
	const char *head = "Get every key; the door opens. Stomp the walkers.";

	if (nug_init() < 0)
		return 1;
	nug_about("Super Action Guy\nA platformer: five levels, keys and a door.\nThe art: Kenney's 1-Bit Platformer Pack (kenney.nl, CC0).\nPart of Nugget Linux.");
	nug_help("Super Action Guy",
		 "Super Action Guy\n"
		 "Get every key in the level and the door opens:\n"
		 "go through it. Coins for the count, hearts for a\n"
		 "life. Land on a walker to squash it; keep clear of\n"
		 "the fliers, the spikes, and the gaps.\n"
		 "\n"
		 "Left, Right (or A, D): run.\n"
		 "Space, Up (or W): jump -- hold it for higher.\n"
		 "Up, Down at a ladder: climb. Down on a platform:\n"
		 "through it.\n"
		 "Escape: the menu. Command-Q: quit.");
	win = nug_window(320, 60, NUG_REDRAWS | NUG_DIRECT | NUG_NOPOINTER, "Super Action Guy");
	for (r = 0; r < 256; r++) {		/* (each bit twice: the 2x drawing's) */
		int b;

		for (dbl[r] = 0, b = 0; b < 8; b++)
			if (r & 0x80 >> b)
				dbl[r] |= 0xc000 >> (2 * b);
	}
	if (win < 0)
		return 1;
	if (!set_full()) {
		nug_fill(win, 0, 0, 320, 60, NUG_WHITE);
		nug_text(win, 10, 20, NUG_SYSTEM, NUG_TEXT_BLACK, "It needs the whole screen: not free now.", 40);
		nug_show();
		while (nug_event(&e, -1) > 0 && e.type != NUG_CLOSED)
			;
		return 0;
	}
	srand(time(NULL) ^ getpid());
	kfd = open("/dev/input/event0", O_RDONLY | O_NONBLOCK);
	test = access("/tmp/agtest", F_OK) == 0;
	demo = access("/tmp/agdemo", F_OK) == 0;
	for (;;) {				/* (a game: from the title) */
		if (!test && !menu(0, head))
			return 0;
		lives = 3;
		start_level(test ? test_level() : 0);
		test = 0;
		last = now_ms();
		for (;;) {
			struct input_event ev[16];
			int n, i, k, steps = 0;

			while ((r = nug_event(&e, 0)) > 0)
				if (e.type == NUG_CLOSED)
					return 0;
			if (r < 0)
				return 0;
			grab_check();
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
						return 0;
					if (k == KEY_ESC) {
						int m = menu(1, levels[level].name);

						if (!m)
							return 0;
						if (m == 2)
							start_level(level);
						memset(held, 0, sizeof(held));
						last = now_ms();
					}
				}
			if (demo) {		/* (the test's: right, a jump each second) */
				held[KEY_RIGHT >> 3] |= 1 << (KEY_RIGHT & 7);
				if ((now_ms() / 500) & 1)
					held[KEY_SPACE >> 3] |= 1 << (KEY_SPACE & 7);
				else
					held[KEY_SPACE >> 3] &= ~(1 << (KEY_SPACE & 7));
			}
			t = now_ms();
			while (t - last >= STEP && steps < 5) {
				guy_step();
				for (i = 0; i < nmob; i++)
					mob_step(&mob[i]);
				mob_hits();
				if (msg_t)
					msg_t--;
				last += STEP;
				steps++;
			}
			if (t - last > 100)	/* (far behind: caught up, not run on) */
				last = t;
			if (over) {		/* (game over, or won: the title) */
				int o = over;

				over = 0;
				if (!menu(0, o == 2 ? "All five done. Super!" : "Game over."))
					return 0;
				lives = 3;
				start_level(0);
				last = now_ms();
				continue;
			}
			draw(t);
		}
	}
}
