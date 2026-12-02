/*
 * LisaQuest: a dungeon crawl for the desktop (nugapp.h): an app of its own,
 * which on the Lisa lives in the ProFile's Games folder.
 *
 * Ten levels down, each made new: rooms and the corridors between them.
 * The Golden Twiggy lies on the tenth, and a dragon keeps it. Walk into a
 * monster to fight it; things you walk onto are picked up (a better weapon
 * or armour is worn at once). Each move is a turn: the monsters move too.
 *
 *   arrows, W A S D, h j k l (and y u b n, the diagonals), or the number
 *   pad's 8 4 6 2 (7 9 1 3; 5 rests): move or fight
 *   a click: a step toward it (on yourself: rest, or down the stairs)
 *   . or space: rest a turn          > (or Return): down the stairs
 *   q: drink a potion                r: read a scroll
 *   x: explore (walks on by itself to what you haven't seen, then to the
 *      stairs; stops when a monster comes into view; a key stops it)
 *   N: a new game                    Command-Q, -W: close
 *
 * The pictures are 16 by 16, drawn here as text, and made at the start
 * for the screen: 16 by 11 on the Lisa (its pixels are tall), so they look
 * square. A creature or a thing is cut out over the floor by a mask (its
 * own pixels and one round them). Rooms are lit while you're in them;
 * what you've seen stays on the map, faded; the rest is dark. Only cells
 * that change are drawn again, on the screen itself when the desktop
 * lets it (NUG_DIRECT).
 */
#include <string.h>
#include <stdlib.h>
#include <time.h>
#include <unistd.h>
#include "nugapp.h"

/* ---- the pictures ---- */

enum {
	P_FLOOR, P_CORR, P_WALL, P_DOOR, P_STAIRS, P_HERO,
	P_RAT, P_BAT, P_SNAKE, P_GOBLIN, P_SLIME, P_SKELETON, P_ORC, P_GHOST, P_TROLL, P_DRAGON,
	P_POTION, P_SCROLL, P_WEAPON, P_ARMOR, P_GOLD, P_TWIGGY, NPICS
};

/* (hand-drawn ones: '#' ink; short rows are white to the end) */
static const char *const art[NPICS][16] = {
	[P_DOOR] = {
		"################",
		"#..............#",
		"#.############.#",
		"#.#...#..#...#.#",
		"#.#...#..#...#.#",
		"#.#...#..#...#.#",
		"#.#...#..#...#.#",
		"#.#...#..#.###.#",
		"#.#...#..#.###.#",
		"#.#...#..#...#.#",
		"#.#...#..#...#.#",
		"#.#...#..#...#.#",
		"#.#...#..#...#.#",
		"#.############.#",
		"#..............#",
		"################" },
	[P_STAIRS] = {
		"",
		"##############",
		"#............##",
		"#.##########.#.#",
		"#.#........#.#.#",
		"#.#.######.#.#.#",
		"#.#.#....#.#.#.#",
		"#.#.#.##.#.#.#.#",
		"#.#.#.##.#.#.#.#",
		"#.#.#....#.#.#.#",
		"#.#.######.#.#.#",
		"#.#........#.#.#",
		"#.##########.#.#",
		"#............#.#",
		"################",
		"" },
	[P_HERO] = {
		"......####....#.",
		".....######..##.",
		".....#.##.#..#..",
		".....######..#..",
		"......####...#..",
		"..###.####.###..",
		".#####.##.####..",
		".#.#.######.#...",
		".###.######.....",
		".#.#.######.....",
		".#####.##.##....",
		"..###.##..##....",
		"......##..##....",
		"......##..##....",
		".....###..###...",
		"" },
	[P_RAT] = {
		"", "", "", "", "",
		"...........##...",
		"..........#..#..",
		".....#######.##.",
		"...##########..#",
		"..############..",
		".##.#########...",
		"#....##...##....",
		"#.....#....#....",
		".#..............",
		"", "" },
	[P_BAT] = {
		"", "",
		"#..............#",
		"##....#..#....##",
		"###...####...###",
		"####.######.####",
		"################",
		"#####.#..#.#####",
		"###...####...###",
		"##.....##.....##",
		"#..............#",
		"", "", "", "", "" },
	[P_SNAKE] = {
		"",
		".........####...",
		"........##.###..",
		"........######..",
		".........###.#.#",
		"..........##..#.",
		"...######.##....",
		"..##....####....",
		"..##............",
		"...#######......",
		"..........##....",
		"...........##...",
		"..#########.#...",
		".##.........#...",
		".###########....",
		"" },
	[P_GOBLIN] = {
		"",
		"#....####....#..",
		"##..######..##..",
		".##.#.##.#.##...",
		"..##########....",
		"...##.##.##.....",
		"....######...##.",
		"...########.##..",
		"..##.####.###...",
		"..#..####..#....",
		".....####.......",
		"....##..##......",
		"....##..##......",
		"...###..###.....",
		"", "" },
	[P_SLIME] = {
		"", "", "", "", "",
		"......####......",
		"....########....",
		"...##########...",
		"..###..##..###..",
		"..###..##..###..",
		".##############.",
		".###.######.###.",
		"################",
		".####.####.####.",
		"", "" },
	[P_SKELETON] = {
		"......####......",
		".....######.....",
		".....#..#..#....",
		".....######.....",
		"......#..#......",
		"...##########...",
		"..#.#.####.#.#..",
		"..#..######..#..",
		"..#.#.####.#.#..",
		"..#..######..#..",
		".......##.......",
		"......####......",
		".....##..##.....",
		".....#....#.....",
		"....##....##....",
		"" },
	[P_ORC] = {
		"..#..####..#....",
		"..##########..##",
		"...##.##.##..###",
		"...########.####",
		"....#.##.#...##.",
		"..##########.#..",
		".############...",
		".#.########.#...",
		".#.########.....",
		".#..######......",
		"....######......",
		"....##..##......",
		"...###..###.....",
		"..####..####....",
		"", "" },
	[P_GHOST] = {
		"",
		".....######.....",
		"....##....##....",
		"...##..#..#.#...",
		"...#..##..##.#..",
		"...#..........#.",
		"...#...####...#.",
		"...#..........#.",
		"...#..........#.",
		"...#..........#.",
		"...#..........#.",
		"...#.##.##.##.#.",
		"...##.##.##.###.",
		"", "", "" },
	[P_TROLL] = {
		"....######......",
		"...########.....",
		"...#..##..#.....",
		"...########.....",
		"....#....#......",
		".############...",
		"##############..",
		"##.########.##..",
		"##.########.##..",
		"#..########..#..",
		"...########.....",
		"...###..###.....",
		"..####..####....",
		"..####..####....",
		"", "" },
	[P_DRAGON] = {
		"..#.#...........",
		".#####......#...",
		"##.####....###..",
		"#######...#####.",
		"...####..#######",
		"..#########..###",
		".###########..##",
		"###########.....",
		"##.#######......",
		"#..##...##......",
		"...##...##...#..",
		"..###..###..##..",
		"............#...",
		"", "", "" },
	[P_POTION] = {
		"",
		"......####......",
		".......##.......",
		"......####......",
		".......##.......",
		"......#..#......",
		".....#....#.....",
		"....#......#....",
		"...#.######.#...",
		"...##########...",
		"...##########...",
		"...##########...",
		"....########....",
		".....######.....",
		"", "" },
	[P_SCROLL] = {
		"", "",
		"..############..",
		".#............#.",
		".#.##########.#.",
		"..#..........#..",
		"..#.########.#..",
		"..#..........#..",
		"..#.#######..#..",
		"..#..........#..",
		"..#.########.#..",
		".#............#.",
		".#.##########.#.",
		"..############..",
		"", "" },
	[P_WEAPON] = {
		"..............##",
		".............###",
		"............###.",
		"...........###..",
		"..........###...",
		".........###....",
		"........###.....",
		".......###......",
		"..##..###.......",
		"...#####........",
		"....###.........",
		"...#####........",
		"..##..##........",
		".##.............",
		"##..............",
		"" },
	[P_ARMOR] = {
		"",
		"..###......###..",
		".#####....#####.",
		".##############.",
		"..############..",
		"...##########...",
		"...##.####.##...",
		"...##########...",
		"...##.####.##...",
		"...##########...",
		"...##.####.##...",
		"...##########...",
		"....########....",
		"", "", "" },
	[P_GOLD] = {
		"", "", "", "", "",
		"......####......",
		".....#....#.....",
		"....#.####.#....",
		"....#.#..#.#....",
		"...####..#.#....",
		"..#....#####.#..",
		".#.####.#..##.#.",
		".#.#..#.#####.#.",
		".#.####.#....#..",
		"..#....#.####...",
		"" },
	[P_TWIGGY] = {
		"",
		".##############.",
		".#..#######...#.",
		".#..#######...#.",
		".#..##..###...#.",
		".#..##..###...#.",
		".#..#######...#.",
		".#............#.",
		".#.##########.#.",
		".#.#........#.#.",
		".#.#.######.#.#.",
		".#.#........#.#.",
		".#.#.#####..#.#.",
		".##############.",
		"#..#..#..#..#..#",
		"" },
};

static int tw = 16, th = 16;		/* a cell: 16 x 11 on the Lisa */
static unsigned short pic[NPICS][16], mask[NPICS][16];

/* the 16 x 16 picture (ink) for p, made: walls, floors by rule */
static int ink(int p, int r, int c)
{
	const char *row;

	switch (p) {
	case P_FLOOR:			/* (a few specks) */
		return (r == 4 && c == 3) || (r == 11 && c == 11) || (r == 8 && c == 13) || (r == 13 && c == 6);
	case P_CORR:			/* (a grey of specks) */
		return !(r & 1) && ((c + (r & 2)) & 3) == 0;
	case P_WALL:			/* (bricks: mortar, a speckle on each) */
		if (r == 0 || r == 8)
			return 1;
		if (r < 8 ? c == 0 : c == 8)
			return 1;
		return (r == 3 || r == 11) && (c == 4 || c == 12);
	}
	row = art[p][r];
	return row && c < (int)strlen(row) && row[c] == '#';
}

/* each picture at the screen's size, and a mask for the cut-outs: its
 * ink, and a pixel round it */
static void make_pics(void)
{
	int p, r, c, sr;
	static unsigned char g[18][18];

	for (p = 0; p < NPICS; p++) {
		memset(g, 0, sizeof(g));
		for (r = 0; r < th; r++) {
			sr = (r * 16 + 8) / th;		/* (the rows kept: nearest) */
			for (c = 0; c < 16; c++)
				g[r + 1][c + 1] = ink(p, sr, c);
		}
		for (r = 0; r < th; r++) {
			pic[p][r] = mask[p][r] = 0;
			for (c = 0; c < 16; c++) {
				int i, j, near = 0;

				for (i = 0; i < 3; i++)
					for (j = 0; j < 3; j++)
						near |= g[r + i][c + j];
				if (g[r + 1][c + 1])
					pic[p][r] |= 0x8000 >> c;
				if (near)
					mask[p][r] |= 0x8000 >> c;
			}
		}
	}
}

/* ---- the dungeon ---- */

#define MW	40
#define MH	20
#define DEEPEST	10

enum { T_ROCK, T_WALL, T_FLOOR, T_CORR, T_DOOR, T_STAIRS };

static unsigned char map[MH][MW], seen[MH][MW], lit[MH][MW];
static unsigned char known[MH][MW];	/* (rock too: where exploring needn't go) */
static signed char room_of[MH][MW];

struct room { int x0, y0, x1, y1; };	/* its walls' corners */
static struct room rooms[9];
static int nrooms;

/* the creatures */
struct kind { const char *name; int hp, att, def, xp, lo, hi, pic; };
static const struct kind kinds[] = {
	{ "rat",      3, 1, 0,  1, 1, 3, P_RAT },
	{ "bat",      4, 2, 0,  2, 1, 4, P_BAT },
	{ "snake",    6, 2, 1,  3, 2, 5, P_SNAKE },
	{ "goblin",   8, 3, 1,  5, 2, 6, P_GOBLIN },
	{ "slime",   10, 3, 2,  6, 3, 7, P_SLIME },
	{ "skeleton",12, 4, 2,  8, 4, 8, P_SKELETON },
	{ "orc",     16, 5, 3, 12, 5, 9, P_ORC },
	{ "ghost",   14, 6, 3, 14, 6, 10, P_GHOST },
	{ "troll",   24, 7, 4, 20, 7, 10, P_TROLL },
	{ "dragon",  45, 9, 5, 60, 99, 99, P_DRAGON },	/* (the tenth's, only) */
};
#define NKINDS	(int)(sizeof(kinds) / sizeof(kinds[0]))
#define DRAGON	(NKINDS - 1)

#define MAXMON	24
static struct mon { int k, x, y, hp, awake; } mons[MAXMON];
static int nmons;

enum { I_NONE, I_POTION, I_SCROLL, I_WEAPON, I_ARMOR, I_GOLD, I_TWIGGY };
#define MAXITEM	16
static struct item { int t, x, y, v; } items[MAXITEM];
static int nitems;

/* the hero */
static int hx, hy, hp, maxhp, lvl, xp, gold, depth, weapon, armour, potions, scrolls;
static int dead, won;
static const char *const weapons[] = { "fists", "dagger", "sword", "axe" };
static const char *const armours[] = { "nothing", "leather", "chain mail", "plate" };

static int rnd(int n) { return n > 0 ? rand() % n : 0; }
static int att(void) { return 2 + weapon + lvl; }
static int def(void) { return armour + lvl / 2; }

static int walkable(int x, int y)
{
	return x >= 0 && y >= 0 && x < MW && y < MH && map[y][x] >= T_FLOOR;
}

static struct mon *mon_at(int x, int y)
{
	int i;

	for (i = 0; i < nmons; i++)
		if (mons[i].hp > 0 && mons[i].x == x && mons[i].y == y)
			return &mons[i];
	return NULL;
}

static struct item *item_at(int x, int y)
{
	int i;

	for (i = 0; i < nitems; i++)
		if (items[i].t != I_NONE && items[i].x == x && items[i].y == y)
			return &items[i];
	return NULL;
}

/* a floor cell of room r with nothing on it */
static void free_spot(int r, int *x, int *y)
{
	int tries = 0;

	do {
		*x = rooms[r].x0 + 1 + rnd(rooms[r].x1 - rooms[r].x0 - 1);
		*y = rooms[r].y0 + 1 + rnd(rooms[r].y1 - rooms[r].y0 - 1);
	} while (++tries < 50 && (map[*y][*x] != T_FLOOR || mon_at(*x, *y) || item_at(*x, *y) ||
				  (*x == hx && *y == hy)));
}

/* a corridor from a to b: across, then down, then across (bent at mx) */
static void dig(int ax, int ay, int bx, int by, int horizontal)
{
	int x = ax, y = ay, m = horizontal ? ax + 1 + rnd(bx - ax - 1 > 0 ? bx - ax - 1 : 1) :
		ay + 1 + rnd(by - ay - 1 > 0 ? by - ay - 1 : 1);

	for (;;) {
		if (map[y][x] == T_ROCK)
			map[y][x] = T_CORR;
		if (x == bx && y == by)
			break;
		if (horizontal) {
			if (x != m && x != bx)
				x += x < bx ? 1 : -1;
			else if (y != by)
				y += y < by ? 1 : -1;
			else
				x += x < bx ? 1 : -1;
		} else {
			if (y != m && y != by)
				y += y < by ? 1 : -1;
			else if (x != bx)
				x += x < bx ? 1 : -1;
			else
				y += y < by ? 1 : -1;
		}
	}
}

static void connect(int a, int b, int horizontal)
{
	struct room *ra = &rooms[a], *rb = &rooms[b];
	int ax, ay, bx, by;

	if (horizontal) {		/* a's right wall to b's left */
		ax = ra->x1, ay = ra->y0 + 1 + rnd(ra->y1 - ra->y0 - 1);
		bx = rb->x0, by = rb->y0 + 1 + rnd(rb->y1 - rb->y0 - 1);
		map[ay][ax] = T_DOOR;
		map[by][bx] = T_DOOR;
		dig(ax + 1, ay, bx - 1, by, 1);
	} else {			/* a's floor to b's top */
		ax = ra->x0 + 1 + rnd(ra->x1 - ra->x0 - 1), ay = ra->y1;
		bx = rb->x0 + 1 + rnd(rb->x1 - rb->x0 - 1), by = rb->y0;
		map[ay][ax] = T_DOOR;
		map[by][bx] = T_DOOR;
		dig(ax, ay + 1, bx, by - 1, 0);
	}
}

static void add_item(int t, int v, int r)
{
	if (nitems == MAXITEM)
		return;
	items[nitems].t = t;
	items[nitems].v = v;
	free_spot(r, &items[nitems].x, &items[nitems].y);
	nitems++;
}

static void add_mon(int k, int r)
{
	if (nmons == MAXMON)
		return;
	mons[nmons].k = k;
	mons[nmons].hp = kinds[k].hp;
	mons[nmons].awake = 0;
	free_spot(r, &mons[nmons].x, &mons[nmons].y);
	nmons++;
}

/* a new level: nine rooms in a three by three, each joined to its
 * neighbours; the hero in one, the stairs (or the Twiggy) in another */
static void make_level(void)
{
	int i, j, r, start, n;

	memset(map, T_ROCK, sizeof(map));
	memset(seen, 0, sizeof(seen));
	memset(known, 0, sizeof(known));
	memset(room_of, -1, sizeof(room_of));
	nrooms = nmons = nitems = 0;
	for (j = 0; j < 3; j++)
		for (i = 0; i < 3; i++) {
			struct room *ro = &rooms[nrooms];
			int w = 6 + rnd(6), h = 3 + rnd(2), x, y;

			/* (in its sector, a row or column of rock to its neighbours) */
			ro->x0 = i * 13 + 1 + rnd(13 - w - 1);
			ro->y0 = j * 6 + 1 + rnd(6 - h - 1);
			ro->x1 = ro->x0 + w;
			ro->y1 = ro->y0 + h;
			for (y = ro->y0; y <= ro->y1; y++)
				for (x = ro->x0; x <= ro->x1; x++) {
					map[y][x] = y == ro->y0 || y == ro->y1 || x == ro->x0 || x == ro->x1 ?
						    T_WALL : T_FLOOR;
					room_of[y][x] = nrooms;
				}
			nrooms++;
		}
	for (j = 0; j < 3; j++)
		for (i = 0; i < 3; i++) {
			if (i < 2)
				connect(j * 3 + i, j * 3 + i + 1, 1);
			if (j < 2)
				connect(j * 3 + i, (j + 1) * 3 + i, 0);
		}
	start = rnd(nrooms);
	free_spot(start, &hx, &hy);
	r = (start + 1 + rnd(nrooms - 1)) % nrooms;
	if (depth < DEEPEST) {
		int x, y;

		free_spot(r, &x, &y);
		map[y][x] = T_STAIRS;
	} else {			/* the Twiggy, and its keeper */
		add_item(I_TWIGGY, 0, r);
		add_mon(DRAGON, r);
	}
	n = 3 + depth / 2 + rnd(3);
	while (n--) {
		int k, tries = 0;

		do
			k = rnd(NKINDS - 1);
		while (++tries < 40 && (depth < kinds[k].lo || depth > kinds[k].hi));
		r = rnd(nrooms);
		if (r != start)
			add_mon(k, r);
	}
	n = 3 + rnd(4);
	while (n--) {
		int t = rnd(10);

		r = rnd(nrooms);
		if (t < 3)
			add_item(I_GOLD, 5 + rnd(10 * depth), r);
		else if (t < 6)
			add_item(I_POTION, 0, r);
		else if (t < 8)
			add_item(I_SCROLL, 0, r);
		else if (t < 9)
			add_item(I_WEAPON, depth < 4 ? 1 : depth < 7 ? 2 : 3, r);
		else
			add_item(I_ARMOR, depth < 4 ? 1 : depth < 7 ? 2 : 3, r);
	}
}

/* what the hero sees: the room he's in, lit, and what's next to him */
static void look(void)
{
	int x, y, r = room_of[hy][hx];

	memset(lit, 0, sizeof(lit));
	if (r >= 0 && map[hy][hx] != T_DOOR)
		for (y = rooms[r].y0; y <= rooms[r].y1; y++)
			for (x = rooms[r].x0; x <= rooms[r].x1; x++)
				lit[y][x] = 1;
	for (y = hy - 1; y <= hy + 1; y++)
		for (x = hx - 1; x <= hx + 1; x++)
			if (x >= 0 && y >= 0 && x < MW && y < MH)
				lit[y][x] = 1;
	for (y = 0; y < MH; y++)
		for (x = 0; x < MW; x++)
			if (lit[y][x]) {
				known[y][x] = 1;
				if (map[y][x] != T_ROCK)
					seen[y][x] = 1;
			}
}

/*
 * Exploring: the first step of the shortest way (over what's been seen)
 * to the nearest cell next to the unknown -- or, with none, to the stairs.
 * 0 if there's nowhere to go.
 */
static int explore_step(int *dx, int *dy)
{
	/* (ints, not shorts: storing a cell's number in a short, gcc took it
	 * as a pointer's low word less a GOT slot's high one) */
	static int prev[MH * MW];
	static int q[MH * MW];
	int qh = 0, qt = 0, i, goal = -1, stairs_ok;

	for (stairs_ok = 0; stairs_ok < 2 && goal < 0; stairs_ok++) {
		for (i = 0; i < MH * MW; i++)
			prev[i] = -2;
		qh = qt = 0;
		q[qt++] = hy * MW + hx;
		prev[hy * MW + hx] = -1;
		while (qh < qt && goal < 0) {
			int c = q[qh++], x = c % MW, y = c / MW, ax, ay;

			if (c != hy * MW + hx) {
				if (stairs_ok ? map[y][x] == T_STAIRS :
				    ((x > 0 && !known[y][x - 1]) || (x < MW - 1 && !known[y][x + 1]) ||
				     (y > 0 && !known[y - 1][x]) || (y < MH - 1 && !known[y + 1][x]) ||
				     item_at(x, y))) {
					goal = c;
					break;
				}
			}
			for (ay = -1; ay <= 1; ay++)
				for (ax = -1; ax <= 1; ax++) {
					int nx = x + ax, ny = y + ay, n = ny * MW + nx;

					if ((!ax && !ay) || nx < 0 || ny < 0 || nx >= MW || ny >= MH)
						continue;
					if (prev[n] != -2 || !seen[ny][nx] || !walkable(nx, ny))
						continue;
					if (ax && ay && (map[ny][nx] == T_DOOR || map[y][x] == T_DOOR))
						continue;
					prev[n] = c;
					q[qt++] = n;
				}
		}
		if (stairs_ok && goal >= 0 && map[hy][hx] == T_STAIRS)
			goal = -1;
	}
	if (goal < 0)
		return 0;
	while (prev[goal] != hy * MW + hx)	/* (back to the first step) */
		goal = prev[goal];
	*dx = goal % MW - hx;
	*dy = goal / MW - hy;
	return 1;
}

/* ---- drawing ---- */

static int win, fh, ww, wh, mx0, my0, vw, vh, vx, vy;
static int shown[MH][MW];		/* (what each cell shows now: drawn when it changes) */
static char msg[80], shown_msg[80], shown_stat[100];

static int terrain_pic(int t)
{
	return t == T_WALL ? P_WALL : t == T_DOOR ? P_DOOR : t == T_STAIRS ? P_STAIRS :
	       t == T_CORR ? P_CORR : P_FLOOR;
}

static int item_pic(int t)
{
	return t == I_POTION ? P_POTION : t == I_SCROLL ? P_SCROLL : t == I_WEAPON ? P_WEAPON :
	       t == I_ARMOR ? P_ARMOR : t == I_GOLD ? P_GOLD : P_TWIGGY;
}

/* what a cell shows, as a number: drawn again when it changes */
static int cell_look(int x, int y)
{
	struct item *it;
	struct mon *m;
	int v;

	if (!seen[y][x])
		return 0;
	v = 1 + map[y][x];
	if (!lit[y][x])
		return v | 0x1000;	/* (remembered: faded, no creatures) */
	if ((it = item_at(x, y)))
		v |= (1 + it->t) << 4;
	if (x == hx && y == hy)
		v |= 0x800;
	else if ((m = mon_at(x, y)))
		v |= (1 + m->k) << 7;
	return v;
}

static void put(int p, int x, int y)	/* cut out over what's there */
{
	nug_bits(win, x, y, 16, th, mask[p], NUG_CLEAR);
	nug_bits(win, x, y, 16, th, pic[p], NUG_OR);
}

static void draw_cell(int x, int y)
{
	int sx = mx0 + (x - vx) * tw, sy = my0 + (y - vy) * th, v = cell_look(x, y);
	struct item *it;
	struct mon *m;

	shown[y][x] = v;
	if (!v) {
		nug_fill(win, sx, sy, sx + tw, sy + th, NUG_BLACK);
		return;
	}
	nug_bits(win, sx, sy, 16, th, pic[terrain_pic(map[y][x])], NUG_COPY);
	if (v & 0x1000) {		/* (remembered: faded) */
		nug_fill(win, sx, sy, sx + tw, sy + th, NUG_DIM);
		return;
	}
	if ((it = item_at(x, y)))
		put(item_pic(it->t), sx, sy);
	if (x == hx && y == hy)
		put(P_HERO, sx, sy);
	else if ((m = mon_at(x, y)))
		put(kinds[m->k].pic, sx, sy);
}

static void text(int x, int y, const char *s)
{
	nug_text(win, x, y, NUG_SYSTEM, NUG_TEXT_BLACK, s, strlen(s));
}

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

static void say(const char *a, const char *b, const char *c)
{
	msg[0] = 0;
	strcat(msg, a);
	if (b)
		strcat(msg, b);
	if (c)
		strcat(msg, c);
}

static void draw_text_lines(int all)
{
	char s[100], *p;

	if (all || strcmp(msg, shown_msg)) {
		nug_fill(win, 0, 0, ww, my0 - 1, NUG_WHITE);
		text(mx0, (my0 - 1 - fh) / 2, msg);
		strcpy(shown_msg, msg);
	}
	p = num(strcpy(s, "Depth ") + 6, depth);
	p = num(strcpy(p, "   HP ") + 6, hp > 0 ? hp : 0);
	p = num(strcpy(p, "/") + 1, maxhp);
	p = num(strcpy(p, "   Level ") + 9, lvl);
	p = num(strcpy(p, "   Gold ") + 8, gold);
	p = num(strcpy(p, "   Potions ") + 11, potions);
	p = num(strcpy(p, "   Scrolls ") + 11, scrolls);
	strcpy(strcpy(p, "   ") + 3, weapons[weapon]);
	if (all || strcmp(s, shown_stat)) {
		int y = my0 + vh * th + 1;

		nug_fill(win, 0, y, ww, wh, NUG_WHITE);
		text(mx0, y + (wh - y - fh) / 2, s);
		strcpy(shown_stat, s);
	}
}

/* the view moved to keep the hero in it (the Plus's smaller screen) */
static int scroll_view(void)
{
	int ox = vx, oy = vy;

	if (hx < vx + 3 || hx >= vx + vw - 3)
		vx = hx - vw / 2;
	if (hy < vy + 2 || hy >= vy + vh - 2)
		vy = hy - vh / 2;
	if (vx > MW - vw)
		vx = MW - vw;
	if (vy > MH - vh)
		vy = MH - vh;
	if (vx < 0)
		vx = 0;
	if (vy < 0)
		vy = 0;
	return ox != vx || oy != vy;
}

static void draw_map(int all)
{
	int x, y;

	if (scroll_view())
		all = 1;
	for (y = vy; y < vy + vh; y++)
		for (x = vx; x < vx + vw; x++)
			if (all || cell_look(x, y) != shown[y][x])
				draw_cell(x, y);
	draw_text_lines(all);
}

static void draw_all(void)
{
	nug_fill(win, 0, 0, ww, wh, NUG_WHITE);
	nug_fill(win, mx0 - 1, my0 - 1, mx0 + vw * tw + 1, my0 + vh * th + 1, NUG_BLACK);
	draw_map(1);
}

/* ---- playing ---- */

static void new_game(void)
{
	depth = 1;
	lvl = 1;
	xp = 0;
	maxhp = hp = 15;
	gold = weapon = armour = 0;
	potions = 1;
	scrolls = 0;
	dead = won = 0;
	make_level();
	look();
	say("You enter the dungeon. Find the Golden Twiggy, ten levels down.", NULL, NULL);
}

static int hits(int a, int d)
{
	int chance = 60 + 5 * (a - d);

	if (chance < 10)
		chance = 10;
	if (chance > 95)
		chance = 95;
	return rnd(100) < chance;
}

static void gain(int n)
{
	xp += n;
	while (xp >= lvl * lvl * 10) {
		lvl++;
		maxhp += 5;
		hp = maxhp;
		say("You feel stronger: level ", NULL, NULL);
		num(msg + strlen(msg), lvl);
		strcat(msg, ".");
	}
}

static void fight(struct mon *m)
{
	const struct kind *k = &kinds[m->k];

	m->awake = 1;
	if (!hits(att(), k->def)) {
		say("You miss the ", k->name, ".");
		return;
	}
	m->hp -= 1 + rnd(att());
	if (m->hp > 0) {
		say("You hit the ", k->name, ".");
		return;
	}
	say("You kill the ", k->name, "!");
	gain(k->xp);
}

static void pick_up(void)
{
	struct item *it = item_at(hx, hy);
	char n[12];

	if (!it)
		return;
	switch (it->t) {
	case I_GOLD:
		gold += it->v;
		num(n, it->v);
		say("You find ", n, " gold pieces.");
		break;
	case I_POTION:
		potions++;
		say("You find a potion (q to drink it).", NULL, NULL);
		break;
	case I_SCROLL:
		scrolls++;
		say("You find a scroll (r to read it).", NULL, NULL);
		break;
	case I_WEAPON:
		if (it->v > weapon) {
			weapon = it->v;
			say("You take up the ", weapons[weapon], ".");
		} else {
			say("A ", weapons[it->v], ": no better than yours.");
			return;
		}
		break;
	case I_ARMOR:
		if (it->v > armour) {
			armour = it->v;
			say("You put on the ", armours[armour], ".");
		} else {
			say("Some ", armours[it->v], ": no better than yours.");
			return;
		}
		break;
	case I_TWIGGY:
		won = 1;
		say("You hold the Golden Twiggy! You win. (N for a new game)", NULL, NULL);
		break;
	}
	it->t = I_NONE;
}

/* the monsters' turn: those that see the hero (or have) come at him */
static void monsters(void)
{
	int i;

	for (i = 0; i < nmons; i++) {
		struct mon *m = &mons[i];
		const struct kind *k = &kinds[m->k];
		int dx, dy, nx, ny, d, best, bx, by, ax, ay;

		if (m->hp <= 0 || dead)
			continue;
		if (lit[m->y][m->x])
			m->awake = 1;
		if (!m->awake) {
			if (rnd(3))
				continue;	/* (asleep, or idle: now and then a step) */
		}
		dx = hx - m->x;
		dy = hy - m->y;
		if (m->awake && dx >= -1 && dx <= 1 && dy >= -1 && dy <= 1) {
			if (hits(k->att, def())) {
				hp -= 1 + rnd(k->att);
				say("The ", k->name, " hits you.");
				if (hp <= 0) {
					dead = 1;
					say("The ", k->name, " kills you. (N for a new game)");
				}
			} else
				say("The ", k->name, " misses.");
			continue;
		}
		/* a step: toward the hero if awake, else anywhere */
		best = 1000, bx = m->x, by = m->y;
		for (ay = -1; ay <= 1; ay++)
			for (ax = -1; ax <= 1; ax++) {
				nx = m->x + ax, ny = m->y + ay;
				if ((!ax && !ay) || !walkable(nx, ny) || mon_at(nx, ny) || (nx == hx && ny == hy))
					continue;
				if (ax && ay && (map[ny][nx] == T_DOOR || map[m->y][m->x] == T_DOOR))
					continue;
				d = m->awake ? (abs(hx - nx) > abs(hy - ny) ? abs(hx - nx) : abs(hy - ny)) :
					rnd(100);
				if (d < best)
					best = d, bx = nx, by = ny;
			}
		m->x = bx, m->y = by;
	}
}

static int monster_in_view(void)
{
	int i;

	for (i = 0; i < nmons; i++)
		if (mons[i].hp > 0 && lit[mons[i].y][mons[i].x])
			return 1;
	return 0;
}

static void turn(void)
{
	monsters();
	look();
	if (hp > 0 && hp < maxhp && rnd(8) == 0)
		hp++;			/* (rest mends) */
}

static void step_to(int dx, int dy)
{
	int nx = hx + dx, ny = hy + dy;
	struct mon *m;

	if (dead || won)
		return;
	if ((m = mon_at(nx, ny))) {
		fight(m);
		turn();
		return;
	}
	if (!walkable(nx, ny))
		return;
	if (dx && dy && (map[ny][nx] == T_DOOR || map[hy][hx] == T_DOOR))
		return;			/* (no slipping through a door's corner) */
	hx = nx, hy = ny;
	msg[0] = 0;
	if (map[hy][hx] == T_STAIRS)
		say("Stairs down (> to take them).", NULL, NULL);
	pick_up();
	turn();
}

static void descend(void)
{
	if (dead || won || map[hy][hx] != T_STAIRS) {
		say("There are no stairs here.", NULL, NULL);
		return;
	}
	depth++;
	make_level();
	look();
	say(depth == DEEPEST ? "The air is hot here. Something guards the Twiggy." :
	    "You go down the stairs.", NULL, NULL);
	memset(shown, -1, sizeof(shown));
	draw_all();
}

static void drink(void)
{
	if (!potions) {
		say("You have no potions.", NULL, NULL);
		return;
	}
	potions--;
	hp += 10 + 2 * lvl;
	if (hp > maxhp)
		hp = maxhp;
	say("You drink a potion. You feel better.", NULL, NULL);
	turn();
}

static void read_scroll(void)
{
	int x, y;

	if (!scrolls) {
		say("You have no scrolls.", NULL, NULL);
		return;
	}
	scrolls--;
	if (rnd(2)) {
		for (y = 0; y < MH; y++)
			for (x = 0; x < MW; x++)
				if (map[y][x] != T_ROCK)
					seen[y][x] = 1;
		say("A map of this level appears in your mind.", NULL, NULL);
	} else {
		free_spot(rnd(nrooms), &hx, &hy);
		say("You are somewhere else.", NULL, NULL);
	}
	turn();
}

/* a click: a step toward it */
static void click(int x, int y)
{
	int cx, cy, dx, dy;

	if (x < mx0 || y < my0)
		return;
	cx = vx + (x - mx0) / tw;
	cy = vy + (y - my0) / th;
	if (cx >= MW || cy >= MH)
		return;
	if (cx == hx && cy == hy) {
		if (map[hy][hx] == T_STAIRS)
			descend();
		else {
			msg[0] = 0;
			turn();
		}
		return;
	}
	dx = cx > hx ? 1 : cx < hx ? -1 : 0;
	dy = cy > hy ? 1 : cy < hy ? -1 : 0;
	if (dx && dy && !walkable(hx + dx, hy + dy) && !mon_at(hx + dx, hy + dy)) {
		/* (a corner in the way: along the longer of the two) */
		if (abs(cx - hx) >= abs(cy - hy))
			dy = 0;
		else
			dx = 0;
	}
	step_to(dx, dy);
}

static void draw_map(int all);

/* x: steps by itself until there's something to see to (a key stops it) */
static void explore(void)
{
	struct nug_event e;
	int dx, dy, n = 0;

	if (dead || won)
		return;
	if (monster_in_view()) {
		say("Not with a monster in view.", NULL, NULL);
		return;
	}
	while (n++ < 300 && !dead && !won && explore_step(&dx, &dy)) {
		step_to(dx, dy);
		draw_map(0);
		if (monster_in_view() || hp * 3 < maxhp || map[hy][hx] == T_STAIRS)
			return;
		if (nug_event(&e, 60) > 0) {	/* (a key or a click: stop) */
			if (e.type == NUG_KEY || e.type == NUG_DOWN)
				return;
			if (e.type == NUG_EXPOSE)
				draw_map(1);
			if (e.type == NUG_CLOSED)
				exit(0);
		}
	}
	if (n == 1)
		say("Nothing more to explore here.", NULL, NULL);
}

int main(void)
{
	struct nug_event e;
	int i;

	if (nug_init() < 0)
		return 1;
	fh = nug_font_h(NUG_SYSTEM);
	if (nug_screen_h < nug_screen_w / 2 + 40)	/* (the Lisa: tall pixels) */
		th = 11;
	vw = (nug_screen_w - 40) / tw;
	vh = (nug_screen_h - 60 - 2 * (fh + 8)) / th;
	if (vw > MW)
		vw = MW;
	if (vh > MH)
		vh = MH;
	mx0 = 8;
	my0 = fh + 8;
	ww = mx0 + vw * tw + 8;
	wh = my0 + vh * th + fh + 9;
	make_pics();
	srand(time(NULL) ^ getpid());
	new_game();
	memset(shown, -1, sizeof(shown));
	if ((win = nug_window(ww, wh, NUG_REDRAWS | NUG_DIRECT, "LisaQuest")) < 0)
		return 1;
	while (nug_event(&e, -1) >= 0) {
		int acted = 0;

		switch (e.type) {
		case NUG_DOWN:
			click(e.x, e.y);
			acted = 1;
			break;
		case NUG_KEY:
			for (i = 0; i < e.n; i++) {
				char k = e.key[i];

				acted = 1;
				if (k == 033 && i + 2 < e.n && e.key[i + 1] == '[') {
					k = e.key[i + 2];
					i += 2;
					step_to(k == 'C' ? 1 : k == 'D' ? -1 : 0, k == 'B' ? 1 : k == 'A' ? -1 : 0);
					continue;
				}
				switch (k) {
				case 'h': case 'a': case '4': step_to(-1, 0); break;
				case 'l': case 'd': case '6': step_to(1, 0); break;
				case 'k': case 'w': case '8': step_to(0, -1); break;
				case 'j': case 's': case '2': step_to(0, 1); break;
				case 'y': case '7': step_to(-1, -1); break;
				case 'u': case '9': step_to(1, -1); break;
				case 'b': case '1': step_to(-1, 1); break;
				case 'n': case '3': step_to(1, 1); break;
				case '.': case ' ': case '5':
					if (!dead && !won) {
						msg[0] = 0;
						turn();
					}
					break;
				case '>': case '\r': descend(); break;
				case 'x':
					explore();
					break;
				case 'q': if (!dead && !won) drink(); break;
				case 'r': if (!dead && !won) read_scroll(); break;
				case 'N':
					new_game();
					memset(shown, -1, sizeof(shown));
					draw_all();
					break;
				case 'Q' - '@': case 'W' - '@':
					return 0;
				}
			}
			break;
		case NUG_EXPOSE:
			nug_clip(win, e.x, e.y, e.x1, e.y1);
			draw_all();
			nug_clip_off();
			break;
		case NUG_CLOSED:
			return 0;
		}
		if (acted)
			draw_map(0);
	}
	return 0;
}
