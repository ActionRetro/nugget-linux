/*
 * Solitaire: Klondike, dealt one card at a time, for the desktop (nugapp.h):
 * an app of its own, which on the Lisa lives in the ProFile's Games folder.
 *
 * Build the four foundations (top right) up by suit from Ace to King. In
 * the seven columns cards go down in rank, red on black and black on red;
 * an empty column takes a King. Drag a card (and those on it) to move it;
 * click the deck (top left) to turn a card over, and once it's used up,
 * to turn the pile over again. Double-click a card to send it to its
 * foundation. Command-Z undoes the last move, N (or Command-N) deals again,
 * Command-Q and -W close.
 *
 * Black and white: spades and clubs are drawn solid, hearts and diamonds
 * in outline. The suits are made from their shapes at the start, so they
 * look right on the Lisa's tall pixels as on the Plus's square ones.
 */
#include <string.h>
#include <stdlib.h>
#include <time.h>
#include <fcntl.h>
#include <unistd.h>
#include "nugapp.h"

/* ---- the cards ---- */

#define NCARDS	52
#define SUIT(c)	((c) / 13)		/* 0 spades, 1 hearts, 2 diamonds, 3 clubs */
#define RANK(c)	((c) % 13)		/* 0 Ace ... 12 King */
#define RED(c)	(SUIT(c) == 1 || SUIT(c) == 2)

/* piles: the deck, what's turned over, four foundations, seven columns */
#define STOCK	0
#define WASTE	1
#define FOUND	2			/* 2..5 */
#define TAB	6			/* 6..12 */
#define NPILES	13

struct game {
	unsigned char card[NPILES][NCARDS], n[NPILES];
	unsigned char up[NPILES];	/* a column's first card face up */
	int moves;
};
static struct game g, undo_g;
static int has_undo;

static void deal(void)
{
	unsigned char d[NCARDS];
	int i, j, k = 0;

	for (i = 0; i < NCARDS; i++)
		d[i] = i;
	for (i = NCARDS - 1; i > 0; i--) {
		unsigned char t;

		j = rand() % (i + 1);
		t = d[i], d[i] = d[j], d[j] = t;
	}
	memset(&g, 0, sizeof(g));
	for (i = 0; i < 7; i++) {
		for (j = 0; j <= i; j++)
			g.card[TAB + i][j] = d[k++];
		g.n[TAB + i] = i + 1;
		g.up[TAB + i] = i;
	}
	while (k < NCARDS)
		g.card[STOCK][g.n[STOCK]++] = d[k++];
	has_undo = 0;
}

static int top(int p) { return g.n[p] ? g.card[p][g.n[p] - 1] : -1; }

/* may card c (and what's on it) go onto pile p? */
static int fits(int c, int p, int count)
{
	int t = top(p);

	if (p >= FOUND && p < TAB)
		return count == 1 && (t < 0 ? RANK(c) == 0 : SUIT(t) == SUIT(c) && RANK(c) == RANK(t) + 1);
	if (p >= TAB)
		return t < 0 ? RANK(c) == 12 : RED(t) != RED(c) && RANK(c) + 1 == RANK(t);
	return 0;
}

/* a column's top card face down: turned up (turned: one was) */
static int turned;

static void turn_up(int p)
{
	if (p >= TAB && g.n[p] && g.up[p] >= g.n[p]) {
		g.up[p] = g.n[p] - 1;
		turned = 1;
	}
}

/* the cards from index k of pile s onto pile d */
static void move_cards(int s, int k, int d)
{
	int i;

	undo_g = g;
	has_undo = 1;
	for (i = k; i < g.n[s]; i++)
		g.card[d][g.n[d]++] = g.card[s][i];
	g.n[s] = k;
	if (s >= TAB && g.up[s] > k)
		g.up[s] = k;
	turn_up(s);
	g.moves++;
}

static int won(void)
{
	return g.n[FOUND] + g.n[FOUND + 1] + g.n[FOUND + 2] + g.n[FOUND + 3] == NCARDS;
}

/* ---- the sounds (plucked: each fades; queued, so nothing waits) ---- */

/* (Settings: Sound, on or off -- kept as NugPrefs:Solitaire on the apps
 * disk, a line: "sound=1") */
#define M_SOUND		1
#define PREFS_TMP	"/tmp/.solitaire"
static int sound_on = 1;

static void prefs_load(void)
{
	char b[32];
	int fd, n = 0;

	unlink(PREFS_TMP);
	if (nug_disk("c\t@0:NugPrefs:Solitaire\t" PREFS_TMP, NULL, NULL) < 0)
		return;
	if ((fd = open(PREFS_TMP, O_RDONLY)) >= 0) {
		n = read(fd, b, sizeof(b) - 1);
		close(fd);
	}
	unlink(PREFS_TMP);
	if (n >= 7 && !strncmp(b, "sound=", 6))
		sound_on = b[6] != '0';
}

static void prefs_save(void)
{
	int fd = open(PREFS_TMP, O_WRONLY | O_CREAT | O_TRUNC, 0600), ok;

	if (fd < 0)
		return;
	ok = write(fd, sound_on ? "sound=1\n" : "sound=0\n", 8) == 8;
	close(fd);
	if (ok) {
		/* (the folder, made if it isn't there; the old one out; the new in) */
		nug_disk("k\t@0:NugPrefs", NULL, NULL);
		nug_disk("x\t@0:NugPrefs:Solitaire", NULL, NULL);
		nug_disk("c\t" PREFS_TMP "\t@0:NugPrefs:Solitaire", NULL, NULL);
		nug_disk("f\t@0", NULL, NULL);		/* (written out) */
	}
	unlink(PREFS_TMP);
}

static void pluck(int hz, int ms, int vol)
{
	struct nug_note n = { hz, 0, ms, vol, NUG_FADE };

	if (sound_on)
		nug_notes(&n, 1);
}

/* a new deal: a quick riffle of quiet ticks */
static void deal_sound(void)
{
	static const struct nug_note r[] = {
		{ 1300, 0, 10, 90, NUG_FADE }, { 0, 0, 25, 0, 0 },
		{ 1150, 0, 10, 90, NUG_FADE }, { 0, 0, 25, 0, 0 },
		{ 1400, 0, 10, 90, NUG_FADE }, { 0, 0, 25, 0, 0 },
		{ 1200, 0, 10, 90, NUG_FADE }, { 0, 0, 25, 0, 0 },
		{ 1500, 0, 10, 90, NUG_FADE }, { 0, 0, 25, 0, 0 },
		{ 1300, 0, 10, 90, NUG_FADE }, { 0, 0, 40, 0, 0 },
		{ 784, 0, 60, 130, NUG_FADE }, { 1047, 0, 90, 130, NUG_FADE },
	};

	if (!sound_on)
		return;
	nug_sound_stop();
	nug_notes(r, sizeof(r) / sizeof(r[0]));
}

/* cards that may not go there: back where they were, two soft low notes */
static void no_sound(void)
{
	static const struct nug_note r[] = {
		{ 330, 0, 60, 120, NUG_FADE }, { 247, 0, 100, 120, NUG_FADE },
	};

	if (sound_on)
		nug_notes(r, 2);
}

/* ---- the layout ---- */

static int win, fh, cw = 44, chh = 60, dyd = 4, dyu = 14, ww, wh, tt, bar;
#define GAPX	8
#define TOPY	8
#define BAR_H	22
#define PX(col)	(GAPX + (col) * (cw + GAPX))

static int pile_col(int p)
{
	return p == STOCK ? 0 : p == WASTE ? 1 : p < TAB ? 3 + p - FOUND : p - TAB;
}

/* a column's step for its face-up cards: smaller when it's long, to fit */
static int col_dyu(int p)
{
	int downs = g.up[p] < g.n[p] ? g.up[p] : g.n[p], ups = g.n[p] - downs, room;

	if (ups < 2)
		return dyu;
	room = bar - 4 - tt - chh - downs * dyd;
	return room / (ups - 1) < dyu ? (room / (ups - 1) > 3 ? room / (ups - 1) : 3) : dyu;
}

/* where card k of pile p is drawn */
static int card_y(int p, int k)
{
	int y = p < TAB ? TOPY : tt, i, du;

	if (p < TAB)
		return y;
	du = col_dyu(p);
	for (i = 0; i < k; i++)
		y += i < g.up[p] ? dyd : du;
	return y;
}

/* ---- the suits, made from their shapes ---- */

/*
 * Each suit as a test of a point (x, y), both -1000 to 1000 across its box
 * (y down): in, or not. Integers only (floats would be a soft-float
 * library in the program).
 */
static int in_circle(long x, long y, long cx, long cy, long r)
{
	return (x - cx) * (x - cx) + (y - cy) * (y - cy) <= r * r;
}

static int in_suit(int s, long x, long y)
{
	long ax = x < 0 ? -x : x;

	switch (s) {
	case 2:				/* diamond */
		return ax * 1000 / 780 + (y < 0 ? -y : y) <= 1000;
	case 1:				/* heart: two lobes (a dip between), a point below */
		if (in_circle(x, y, -480, -420, 500) || in_circle(x, y, 480, -420, 500))
			return 1;
		return y >= -420 && ax * 1420 <= (1000 - y) * 980;
	case 0:				/* spade: a heart upside down (in the top
					 * three quarters), a stem */
		if (y <= 500 && in_suit(1, x, -(y + 250) * 4 / 3))
			return 1;
		if (ax < 130 && y > 200)
			return 1;
		return y > 550 && ax * 1000 <= (y - 550) * 1100;
	default:			/* club: three balls, a stem */
		if (in_circle(x, y, 0, -480, 400) || in_circle(x, y, -470, 170, 400) ||
		    in_circle(x, y, 470, 170, 400))
			return 1;
		if (ax < 150 && y > -200 && y < 600)
			return 1;
		return y > 450 && ax * 1000 <= (y - 450) * 1000;
	}
}

#define SMALL	0
#define BIG	1
static unsigned short suit_bits[4][2][16];	/* [suit][size][row] */
static int sw[2], sh[2];

static void make_suit(int s, int z)
{
	unsigned short fill[16];
	int r, c, w = sw[z], h = sh[z];

	for (r = 0; r < h; r++) {
		fill[r] = 0;
		for (c = 0; c < w; c++) {
			long x = (2000L * c + 1000) / w - 1000, y = (2000L * r + 1000) / h - 1000;

			if (in_suit(s, x, y))
				fill[r] |= 0x8000 >> c;
		}
	}
	for (r = 0; r < h; r++) {
		unsigned short in = fill[r];

		if (s == 1 || s == 2) {		/* red: its outline only */
			unsigned short up = r ? fill[r - 1] : 0, dn = r + 1 < h ? fill[r + 1] : 0;

			in = fill[r] & ~(fill[r] & up & dn & (fill[r] << 1) & (fill[r] >> 1));
		}
		suit_bits[s][z][r] = in;
	}
}

/* ---- drawing ---- */

static void text(int x, int y, const char *s, int color)
{
	nug_text(win, x, y, NUG_SYSTEM, color, s, strlen(s));
}

static const char *const ranks[13] = { "A", "2", "3", "4", "5", "6", "7", "8", "9", "10",
					"J", "Q", "K" };

/* (a card's corners rounded: the corner pixels white) */
static void corners(int x, int y)
{
	nug_fill(win, x, y, x + 1, y + 1, NUG_WHITE);
	nug_fill(win, x + cw - 1, y, x + cw, y + 1, NUG_WHITE);
	nug_fill(win, x, y + chh - 1, x + 1, y + chh, NUG_WHITE);
	nug_fill(win, x + cw - 1, y + chh - 1, x + cw, y + chh, NUG_WHITE);
}

static void draw_card(int x, int y, int c, int face)
{
	static const unsigned char back[8] = { 0x88, 0x55, 0x22, 0x55, 0x88, 0x55, 0x22, 0x55 };

	nug_fill(win, x, y, x + cw, y + chh, NUG_WHITE);
	nug_frame(win, x, y, x + cw, y + chh);
	if (!face) {
		nug_fill_pat(win, x + 3, y + 3, x + cw - 3, y + chh - 3, back);
		corners(x, y);
		return;
	}
	{
		const char *r = ranks[RANK(c)];
		int tw = nug_text_w(NUG_SYSTEM, r, strlen(r));

		text(x + 3, y + 2, r, NUG_TEXT_BLACK);
		nug_bits(win, x + 4 + tw, y + 2 + (fh - sh[SMALL]) / 2, sw[SMALL], sh[SMALL],
			 suit_bits[SUIT(c)][SMALL], NUG_OR);
		nug_bits(win, x + (cw - sw[BIG]) / 2, y + fh + 2 + (chh - fh - 2 - sh[BIG]) / 2,
			 sw[BIG], sh[BIG], suit_bits[SUIT(c)][BIG], NUG_OR);
	}
	corners(x, y);
}

/* an empty place: a gray outline */
static void empty_place(int x, int y)
{
	nug_fill(win, x, y, x + cw, y + 1, NUG_GRAY);
	nug_fill(win, x, y + chh - 1, x + cw, y + chh, NUG_GRAY);
	nug_fill(win, x, y, x + 1, y + chh, NUG_GRAY);
	nug_fill(win, x + cw - 1, y, x + cw, y + chh, NUG_GRAY);
}

static void draw_pile(int p)
{
	int x = PX(pile_col(p)), k;

	if (p < TAB) {
		nug_fill(win, x, TOPY, x + cw, TOPY + chh, NUG_WHITE);
		if (!g.n[p]) {
			empty_place(x, TOPY);
			if (p == STOCK && g.n[WASTE])	/* (a ring: click to turn it over) */
				nug_frame(win, x + cw / 2 - 6, TOPY + chh / 2 - 4, x + cw / 2 + 6,
					  TOPY + chh / 2 + 4);
			return;
		}
		draw_card(x, TOPY, top(p), p != STOCK);
		return;
	}
	nug_fill(win, x, tt, x + cw + 1, bar, NUG_WHITE);
	if (!g.n[p]) {
		empty_place(x, tt);
		return;
	}
	for (k = 0; k < g.n[p]; k++)
		draw_card(x, card_y(p, k), g.card[p][k], k >= g.up[p]);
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

#define BTNW	80
static int held;

static void draw_bar(void)
{
	char s[48];
	int bx = ww - GAPX - BTNW, y = bar + (BAR_H - fh) / 2;

	nug_fill(win, 0, bar, ww, wh, NUG_WHITE);
	nug_fill(win, 0, bar, ww, bar + 1, NUG_BLACK);
	if (won())
		strcpy(s, "You won! N deals again.");
	else
		num(strcpy(s, "Moves: ") + 7, g.moves);
	text(GAPX, y, s, NUG_TEXT_BLACK);
	nug_fill(win, bx, bar + 3, bx + BTNW, wh - 2, held ? NUG_BLACK : NUG_WHITE);
	nug_frame(win, bx, bar + 3, bx + BTNW, wh - 2);
	text(bx + (BTNW - nug_text_w(NUG_SYSTEM, "New Game", 8)) / 2, y, "New Game",
	     held ? NUG_TEXT_WHITE : NUG_TEXT_BLACK);
}

static void draw_all(void)
{
	int p;

	nug_fill(win, 0, 0, ww, bar, NUG_WHITE);
	for (p = 0; p < NPILES; p++)
		draw_pile(p);
	draw_bar();
}

/* ---- the mouse ---- */

/* the pile and card at x, y (a column's card on top of those it covers) */
static int hit(int x, int y, int *kp)
{
	int col = (x - GAPX) / (cw + GAPX), k, p;

	if (x < GAPX || (x - GAPX) % (cw + GAPX) >= cw || col > 6)
		return -1;
	if (y >= TOPY && y < TOPY + chh) {
		p = col == 0 ? STOCK : col == 1 ? WASTE : col >= 3 ? FOUND + col - 3 : -1;
		if (p >= 0)
			*kp = g.n[p] - 1;
		return p;
	}
	p = TAB + col;
	for (k = g.n[p] - 1; k >= 0; k--) {
		int cy = card_y(p, k);

		if (y >= cy && y < cy + chh) {
			*kp = k;
			return p;
		}
	}
	*kp = -1;
	return y >= tt && y < tt + chh ? p : -1;
}

/* the drag: an outline of what's carried (inverted: drawn twice, gone) */
static int drag_p = -1, drag_k, drag_dx, drag_dy, ox, oy, oh, out_on;

static void outline(int x, int y, int h)
{
	nug_fill(win, x, y, x + cw, y + 1, NUG_INVERT);
	nug_fill(win, x, y + h - 1, x + cw, y + h, NUG_INVERT);
	nug_fill(win, x, y + 1, x + 1, y + h - 1, NUG_INVERT);
	nug_fill(win, x + cw - 1, y + 1, x + cw, y + h - 1, NUG_INVERT);
}

static void outline_off(void)
{
	if (out_on)
		outline(ox, oy, oh);
	out_on = 0;
}

static void outline_at(int x, int y)
{
	outline_off();
	ox = x, oy = y;
	outline(ox, oy, oh);
	out_on = 1;
}

/* the pile what's dragged is over, and would go to: -1 none (x, y where
 * the pointer is) */
static int drop_at(int x, int y)
{
	int cx = x - drag_dx + cw / 2, col = (cx - GAPX / 2) / (cw + GAPX);	/* (its middle) */

	if (cx < GAPX / 2 || col < 0 || col > 6)
		return -1;
	if (y - drag_dy + chh / 2 < tt - 4)
		return col >= 3 ? FOUND + col - 3 : -1;
	return TAB + col;
}

/* that pile's top card (or place) lit, inverted, if the cards may go there */
static int lit_p = -1;

static void lit_toggle(int d)
{
	int x = PX(pile_col(d)), y = card_y(d, g.n[d] ? g.n[d] - 1 : 0);

	nug_fill(win, x + 1, y + 1, x + cw - 1, y + chh - 1, NUG_INVERT);
}

static void lit_off(void)
{
	if (lit_p >= 0)
		lit_toggle(lit_p);
	lit_p = -1;
}

static void moved(int s, int d)
{
	if (won()) {			/* (the last card home: a rising jingle) */
		if (sound_on) {
			nug_sound_stop();
			nug_play("T160 V6 C5/16 E5/16 G5/16 C6/8 R/16 G5/16 C6/4");
		}
	} else {
		if (d >= FOUND && d < TAB)	/* (home: brighter as the rank goes up) */
			pluck(600 + RANK(top(d)) * 55, 90, 160);
		else
			pluck(650, 20, 130);
		if (turned)		/* (a card turned up: a tiny tick after) */
			pluck(1600, 8, 90);
	}
	turned = 0;
	draw_pile(s);
	draw_pile(d);
	if (s == WASTE || d == WASTE || s == STOCK)
		draw_pile(STOCK);
	draw_bar();
}

/* card k of pile p to its foundation, if it can go (a double-click) */
static int to_foundation(int p, int k)
{
	int f;

	if (k < 0 || k != g.n[p] - 1 || p == STOCK || (p >= FOUND && p < TAB))
		return 0;
	for (f = FOUND; f < TAB; f++)
		if (fits(g.card[p][k], f, 1)) {
			move_cards(p, k, f);
			moved(p, f);
			return 1;
		}
	return 0;
}

static void down(int x, int y, int clicks)
{
	int k, p = hit(x, y, &k);

	if (p < 0)
		return;
	if (p == STOCK) {		/* a card turned over, or the pile again */
		undo_g = g;
		has_undo = 1;
		if (g.n[STOCK]) {
			g.card[WASTE][g.n[WASTE]++] = g.card[STOCK][--g.n[STOCK]];
			pluck(1200, 12, 110);
		} else if (g.n[WASTE]) {	/* (the pile over: a soft swish down) */
			struct nug_note n = { 900, 500, 70, 100, NUG_FADE };

			if (sound_on)
				nug_notes(&n, 1);
			while (g.n[WASTE])
				g.card[STOCK][g.n[STOCK]++] = g.card[WASTE][--g.n[WASTE]];
		}
		draw_pile(STOCK);
		draw_pile(WASTE);
		return;
	}
	if (k < 0 || (p >= TAB && k < g.up[p]))
		return;
	if (clicks == 2 && to_foundation(p, k))
		return;
	drag_p = p;
	drag_k = k;
	drag_dx = x - PX(pile_col(p));
	drag_dy = y - card_y(p, k);
	oh = card_y(p, g.n[p] - 1) - card_y(p, k) + chh;
}

static void drag(int x, int y)
{
	int d;

	if (drag_p < 0)
		return;
	d = drop_at(x, y);
	if (d == drag_p || (d >= 0 && !fits(g.card[drag_p][drag_k], d, g.n[drag_p] - drag_k)))
		d = -1;
	if (d != lit_p) {		/* (over the pile it may go to: lit) */
		lit_off();
		if (d >= 0)
			lit_toggle(d);
		lit_p = d;
	}
	outline_at(x - drag_dx, y - drag_dy);
}

static void up(int x, int y)
{
	int s = drag_p, d;

	drag_p = -1;
	if (s < 0)
		return;
	if (!out_on)			/* (a click, not a drag) */
		return;
	outline_off();
	lit_off();
	d = drop_at(x, y);
	if (d == s)			/* (put back: nothing to say) */
		return;
	if (d < 0 || !fits(g.card[s][drag_k], d, g.n[s] - drag_k)) {
		no_sound();
		return;
	}
	move_cards(s, drag_k, d);
	moved(s, d);
}

/* ---- the app ---- */

int main(void)
{
	struct nug_event e;
	int i, s, z;

	if (nug_init() < 0)
		return 1;
	/* (the application menu's About) */
	nug_about("Solitaire\n"
		  "Klondike, dealt one card at a time.\n"
		  "Part of Nugget Linux.");
	fh = nug_font_h(NUG_SYSTEM);
	if (nug_screen_h < nug_screen_w / 2 + 40) {	/* (the Lisa: tall pixels) */
		chh = 42;
		dyd = 3;
		dyu = 10;
	}
	sw[SMALL] = 7, sh[SMALL] = chh > 50 ? 7 : 6;
	sw[BIG] = 14, sh[BIG] = chh > 50 ? 14 : 10;
	for (s = 0; s < 4; s++)
		for (z = 0; z < 2; z++)
			make_suit(s, z);
	ww = PX(7);
	tt = TOPY + chh + 10;
	wh = chh > 50 ? 300 : 266;
	if (wh > nug_screen_h - 52)	/* (the menu bar and its title: the Plus's) */
		wh = nug_screen_h - 52;
	bar = wh - BAR_H;
	srand(time(NULL) ^ getpid());
	deal();
	/* (the menu bar's File: New Game, its N key) */
	nug_item_keys(NUG_FILE, "New Game", 'N', "N");
	nug_item(NUG_FILE, "-", 0, 0);
	/* (Settings: Sound, checked while on) */
	prefs_load();
	nug_item(nug_menu("Settings"), "Sound", M_SOUND, 0);
	nug_item_check(M_SOUND, sound_on);
	/* (the Help menu: a quick guide, in a window the SDK keeps) */
	nug_help("Solitaire",
		 "Solitaire\n"
		 "Build the four foundations (top right) up by suit, from Ace\n"
		 "to King. In the seven columns, cards go down in rank, red on\n"
		 "black and black on red. An empty column takes a King.\n"
		 "\n"
		 "Drag a card (and those on it) to move it. Click the deck (top\n"
		 "left) to turn a card over; once it's used up, click it again\n"
		 "to turn the pile back over. Double-click a card to send it to\n"
		 "its foundation.\n"
		 "\n"
		 "Spades and clubs are solid; hearts and diamonds are outlined.\n"
		 "Command-Z undoes the last move. N deals again. Settings:\n"
		 "Sound turns the sounds on or off.");
	if ((win = nug_window(ww, wh, NUG_REDRAWS | NUG_DIRECT, "Solitaire")) < 0)
		return 1;
	while (nug_event(&e, -1) >= 0) {
		switch (e.type) {
		case NUG_DOWN:
			if (e.y >= bar && e.x >= ww - GAPX - BTNW) {
				held = 1;
				draw_bar();
			} else
				down(e.x, e.y, e.clicks);
			break;
		case NUG_DRAG:
			drag(e.x, e.y);
			break;
		case NUG_UP:
			if (held) {
				held = 0;
				if (e.y >= bar && e.x >= ww - GAPX - BTNW) {
					deal();
					deal_sound();
					draw_all();
				} else
					draw_bar();
			} else
				up(e.x, e.y);
			break;
		case NUG_KEY:
			for (i = 0; i < e.n; i++) {
				char c = e.key[i];

				if (c == 033 && i + 2 < e.n && e.key[i + 1] == '[')
					i += 2;
				else if (c == 'n' || c == 'N' || c == 'N' - '@') {
					deal();
					deal_sound();
					draw_all();
				} else if (c == 'Z' - '@' && has_undo) {
					g = undo_g;
					has_undo = 0;
					draw_all();
				} else if (c == 'Q' - '@' || c == 'W' - '@')
					return 0;
			}
			break;
		case NUG_EXPOSE:
			out_on = 0;		/* (what's drawn again has none) */
			lit_p = -1;
			nug_clip(win, e.x, e.y, e.x1, e.y1);
			draw_all();
			nug_clip_off();
			break;
		case NUG_MENU:
			if (e.x == M_SOUND) {
				sound_on = !sound_on;
				if (!sound_on)
					nug_sound_stop();
				nug_item_check(M_SOUND, sound_on);
				prefs_save();
			}
			break;
		case NUG_CLOSED:
			return 0;
		}
	}
	return 0;
}
