/*
 * Facets: a match-three game for the desktop (nugapp.h): an app of its
 * own, which on the Lisa lives in the ProFile's Games folder.
 *
 * Swap two gems side by side (click one, then the other; or drag one onto
 * its neighbor) to make a row or column of three or more of a kind: they
 * go, those above fall, and new ones drop in -- and what falls may make
 * more (each chain worth more). A swap that makes none is undone. H (or
 * Hint) shows a move; when there's none, the gems are shuffled. N (or New
 * Game) starts again, A has it play itself (again: you play); Command-Q
 * and -W close.
 *
 * Black and white: seven gems, told apart by their shape and their fill
 * (solid, gray, outline), made from their shapes at the start for the
 * screen's pixels (the Lisa's are tall). Drawn on the screen itself when
 * the desktop lets it (NUG_DIRECT), else through it, a step at a time
 * (nug_sync).
 */
#include <string.h>
#include <stdlib.h>
#include <time.h>
#include <unistd.h>
#include "nugapp.h"

#define N	8			/* the board, N by N */
#define KINDS	7
#define EMPTY	-1

static signed char board[N][N];
static int win, fh, cw = 30, ch = 30, gw = 24, gh = 24, bx = 8, by = 8, px, pw = 110, ww, wh;
static int sel_r = -1, sel_c = -1, down_r = -1, down_c = -1, down_x, down_y, dragged;
static long score, best;
static int chain, quit_now, redraw, demo;
static unsigned short gem_bits[KINDS][24][2];	/* [kind][row][2 words] */

#define BTN_H	20
#define NEW_Y	8
#define HINT_Y	(NEW_Y + BTN_H + 8)
#define STAT_Y	(HINT_Y + BTN_H + 14)

/* ---- the gems, made from their shapes ---- */

/* in the shape of kind k? x, y from -1000 to 1000 across its box */
static int in_shape(int k, long x, long y)
{
	long ax = x < 0 ? -x : x, ay = y < 0 ? -y : y, r2 = x * x + y * y;

	switch (k) {
	case 0: return r2 <= 900L * 900;				/* a disc */
	case 1: return ax + ay <= 950;				/* a diamond */
	case 2: return ax <= 780 && ay <= 780;			/* a square */
	case 3: return y >= -900 && y <= 750 && ax * 2 <= (y + 900) * 1150 / 1000;	/* a triangle */
	case 4: return ax <= 900 && ay <= 900 && ax + ay <= 1250;	/* an octagon */
	case 5: return (ax <= 300 && ay <= 900) || (ay <= 300 && ax <= 900);	/* a cross */
	default: return r2 <= 920L * 920 && r2 >= 520L * 520;	/* a ring */
	}
}

/* each kind's fill: 0 solid, 1 gray inside a black edge, 2 an outline */
static const unsigned char fills[KINDS] = { 0, 1, 2, 0, 1, 0, 0 };	/* (the cross: too thin to outline) */

static void make_gems(void)
{
	static unsigned char in[24 + 4][24 + 4];	/* (two pixels round it: outside) */
	int k, r, c;

	for (k = 0; k < KINDS; k++) {
		memset(in, 0, sizeof(in));
		for (r = 0; r < gh; r++)
			for (c = 0; c < gw; c++) {
				long x = (2000L * c + 1000) / gw - 1000, y = (2000L * r + 1000) / gh - 1000;

				in[r + 2][c + 2] = in_shape(k, x, y);
			}
		for (r = 0; r < gh; r++) {
			gem_bits[k][r][0] = gem_bits[k][r][1] = 0;
			for (c = 0; c < gw; c++) {
				int y = r + 2, x = c + 2, on = in[y][x];
				int edge = !in[y - 1][x] || !in[y + 1][x] || !in[y][x - 1] || !in[y][x + 1];

				if (!on)
					continue;
				if (fills[k] == 1)	/* (gray: every other pixel, the edge black) */
					on = edge || ((r + c) & 1);
				else if (fills[k] == 2)	/* (an outline, two pixels across) */
					on = edge || !in[y - 2][x] || !in[y + 2][x] || !in[y][x - 2] || !in[y][x + 2];
				if (on)
					gem_bits[k][r][c >> 4] |= 0x8000 >> (c & 15);
			}
		}
	}
}

/* ---- the rules ---- */

static int matched[N][N];

/* the runs of three or more marked: how many gems */
static int find_matches(void)
{
	int r, c, k, n = 0;

	memset(matched, 0, sizeof(matched));
	for (r = 0; r < N; r++)
		for (c = 0; c < N; c++) {
			int v = board[r][c];

			if (v == EMPTY)
				continue;
			if (c <= N - 3 && board[r][c + 1] == v && board[r][c + 2] == v)
				for (k = c; k < N && board[r][k] == v; k++)
					matched[r][k] = 1;
			if (r <= N - 3 && board[r + 1][c] == v && board[r + 2][c] == v)
				for (k = r; k < N && board[k][c] == v; k++)
					matched[k][c] = 1;
		}
	for (r = 0; r < N; r++)
		for (c = 0; c < N; c++)
			n += matched[r][c];
	return n;
}

static void swap(int r0, int c0, int r1, int c1)
{
	signed char t = board[r0][c0];

	board[r0][c0] = board[r1][c1];
	board[r1][c1] = t;
}

/* a swap that would make a match: 1, and where (hr, hc, hr2, hc2) */
static int find_move(int *hr, int *hc, int *hr2, int *hc2)
{
	int r, c, d;

	for (r = 0; r < N; r++)
		for (c = 0; c < N; c++)
			for (d = 0; d < 2; d++) {
				int r1 = r + d, c1 = c + !d, ok;

				if (r1 >= N || c1 >= N)
					continue;
				swap(r, c, r1, c1);
				ok = find_matches() > 0;
				swap(r, c, r1, c1);
				if (ok) {
					*hr = r, *hc = c, *hr2 = r1, *hc2 = c1;
					return 1;
				}
			}
	return 0;
}

/* a new board: no match on it, and a move to make */
static void deal(void)
{
	int r, c, a, b, d, e;

	do {
		for (r = 0; r < N; r++)
			for (c = 0; c < N; c++) {
				do
					board[r][c] = rand() % KINDS;
				while ((c >= 2 && board[r][c - 1] == board[r][c] && board[r][c - 2] == board[r][c]) ||
				       (r >= 2 && board[r - 1][c] == board[r][c] && board[r - 2][c] == board[r][c]));
			}
	} while (!find_move(&a, &b, &d, &e));
	find_matches();		/* (matched cleared) */
}

/* ---- drawing ---- */

static void text(int x, int y, const char *s, int color)
{
	nug_text(win, x, y, NUG_SYSTEM, color, s, strlen(s));
}

static void cell_xy(int r, int c, int *x, int *y)
{
	*x = bx + c * cw;
	*y = by + r * ch;
}

static void draw_cell(int r, int c)
{
	int x, y, v = board[r][c];

	cell_xy(r, c, &x, &y);
	nug_fill(win, x, y, x + cw, y + ch, NUG_WHITE);
	if (v != EMPTY)
		nug_bits(win, x + (cw - gw) / 2, y + (ch - gh) / 2, gw, gh, &gem_bits[v][0][0], NUG_OR);
	if (r == sel_r && c == sel_c) {		/* (the one picked: a thick frame) */
		nug_frame(win, x + 1, y + 1, x + cw - 1, y + ch - 1);
		nug_frame(win, x + 2, y + 2, x + cw - 2, y + ch - 2);
	}
}

static void invert_cell(int r, int c)
{
	int x, y;

	cell_xy(r, c, &x, &y);
	nug_fill(win, x + 1, y + 1, x + cw - 1, y + ch - 1, NUG_INVERT);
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

static int held;

static void button(int y, const char *t, int on)
{
	nug_fill(win, px, y, px + pw, y + BTN_H, on ? NUG_BLACK : NUG_WHITE);
	nug_frame(win, px, y, px + pw, y + BTN_H);
	text(px + (pw - nug_text_w(NUG_SYSTEM, t, strlen(t))) / 2, y + (BTN_H - fh) / 2, t,
	     on ? NUG_TEXT_WHITE : NUG_TEXT_BLACK);
}

static const char *note = "";

static void draw_buttons(void)
{
	button(NEW_Y, "New Game", held == 1);
	button(HINT_Y, "Hint", held == 2);
}

/*
 * The score and the rest: a line drawn only when it changes (while the
 * window draws on the screen itself, its text still goes through the
 * desktop, a moment later: the whole panel wiped each time flickered).
 */
static char shown[4][40];

static void draw_stats(int all)
{
	char s[4][40];
	int i;

	num(strcpy(s[0], "Score ") + 6, score);
	num(strcpy(s[1], "Best ") + 5, best);
	if (chain > 1)
		num(strcpy(s[2], "Chain x") + 7, chain);
	else
		s[2][0] = 0;
	strcpy(s[3], note);
	for (i = 0; i < 4; i++) {
		int y = STAT_Y + (i < 3 ? i : 4) * (fh + 3);

		if (!all && !strcmp(s[i], shown[i]))
			continue;
		nug_fill(win, px, y, ww, y + fh + 1, NUG_WHITE);
		if (s[i][0])
			text(px, y, s[i], NUG_TEXT_BLACK);
		strcpy(shown[i], s[i]);
	}
}

static void draw_all(void)
{
	int r, c;

	nug_fill(win, 0, 0, px, wh, NUG_WHITE);
	nug_frame(win, bx - 2, by - 2, bx + N * cw + 2, by + N * ch + 2);
	for (r = 0; r < N; r++)
		for (c = 0; c < N; c++)
			draw_cell(r, c);
	nug_fill(win, px, 0, ww, wh, NUG_WHITE);
	draw_buttons();
	draw_stats(1);
}

/* ---- the pace: a step of an animation on the screen, then a pause ---- */

static int in_flight;

/* events while animating: an expose drawn after, a close kept, the rest
 * (clicks) let go */
static void take(struct nug_event *e)
{
	if (e->type == NUG_EXPOSE)
		redraw = 1;
	else if (e->type == NUG_CLOSED)
		quit_now = 1;
	else if (e->type == NUG_DONE && e->x == 2)
		in_flight = 0;
}

/* what's drawn shown, and ms gone by (through the desktop: once it's on
 * the screen, nug_sync) */
static void step(int ms)
{
	struct nug_event e;
	long waited = 0;

	if (!nug_direct(win)) {
		nug_sync();
		in_flight = 1;
		while (in_flight && !quit_now && nug_event(&e, 500) > 0)
			take(&e);
		in_flight = 0;
	}
	nug_show();
	while (waited < ms && !quit_now) {	/* (whole ticks: 40 ms each) */
		if (nug_event(&e, ms - waited) > 0)
			take(&e);
		waited += 40;
	}
}

/* ---- sounds (on events only; queued, nothing waits) ---- */

static void pluck(int hz, int ms, int vol)
{
	struct nug_note n;

	n.hz = hz, n.hz2 = 0, n.ms = ms;
	n.vol = vol, n.flags = NUG_FADE;
	nug_notes(&n, 1);
}

/* C major from C5: each link of a chain a step up */
static const unsigned short scale[] = { 523, 587, 659, 698, 784, 880, 988, 1047, 1175, 1319 };

/* ---- playing ---- */

static void clear_and_fall(void)
{
	int r, c, k, any, i;

	chain = 0;
	while (!quit_now && (k = find_matches()) > 0) {
		chain++;
		/* (a pluck, up the scale each link; four or more: a fifth above too) */
		i = chain - 1 < 9 ? chain - 1 : 9;
		pluck(scale[i], 70, 160);
		if (k >= 4)
			pluck(scale[i] * 3 / 2, 90, 140);
		/* they flash, then go */
		for (any = 0; any < 2; any++) {
			for (r = 0; r < N; r++)
				for (c = 0; c < N; c++)
					if (matched[r][c])
						invert_cell(r, c);
			step(80);
		}
		score += (long)k * 10 * chain;
		if (score > best)
			best = score;
		for (r = 0; r < N; r++)
			for (c = 0; c < N; c++)
				if (matched[r][c]) {
					board[r][c] = EMPTY;
					draw_cell(r, c);
				}
		draw_stats(0);
		step(40);
		/* they fall a row at a time; new ones in at the top */
		do {
			any = 0;
			for (c = 0; c < N; c++) {
				for (r = N - 1; r > 0; r--)
					if (board[r][c] == EMPTY && board[r - 1][c] != EMPTY) {
						board[r][c] = board[r - 1][c];
						board[r - 1][c] = EMPTY;
						draw_cell(r, c);
						draw_cell(r - 1, c);
						any = 1;
						r--;
					}
				if (board[0][c] == EMPTY) {
					board[0][c] = rand() % KINDS;
					draw_cell(0, c);
					any = 1;
				}
			}
			if (any)
				step(40);
		} while (any && !quit_now);
	}
	if (chain >= 3)				/* (a long chain: a little flourish) */
		nug_play("T200 V5 G5/16 C6/16 E6/8");
	draw_stats(0);
}

static void after_moves(void)
{
	int a, b, d, e;

	if (find_move(&a, &b, &d, &e)) {
		note = "";
		return;
	}
	note = "No moves: shuffled";
	nug_play("T180 V5 G5/16 E5/16 C5/16 R/16 C5/16 G5/8");	/* (down, and a new deal) */
	deal();
	draw_all();
	step(40);
}

/* the gems at r0, c0 and r1, c1 swapped, if side by side: kept if it
 * makes a match, else back */
static void try_swap(int r0, int c0, int r1, int c1)
{
	int sr = sel_r, sc = sel_c;

	if (abs(r0 - r1) + abs(c0 - c1) != 1)	/* (side by side only) */
		return;
	sel_r = sel_c = -1;
	if (sr >= 0)
		draw_cell(sr, sc);
	swap(r0, c0, r1, c1);
	draw_cell(r0, c0);
	draw_cell(r1, c1);
	nug_sound_stop();
	pluck(880, 20, 110);			/* (the swap: a tick) */
	step(120);
	if (!find_matches()) {			/* (no match: back, two low notes) */
		pluck(392, 70, 130);
		pluck(311, 110, 130);
		swap(r0, c0, r1, c1);
		draw_cell(r0, c0);
		draw_cell(r1, c1);
		step(40);
		return;
	}
	clear_and_fall();
	after_moves();
	draw_stats(0);
}

static void hint(void)
{
	int a, b, d, e, i;

	if (!find_move(&a, &b, &d, &e))
		return;
	for (i = 0; i < 4 && !quit_now; i++) {
		invert_cell(a, b);
		invert_cell(d, e);
		step(160);
	}
}

static int cell_at(int x, int y, int *r, int *c)
{
	if (x < bx || y < by || x >= bx + N * cw || y >= by + N * ch)
		return 0;
	*r = (y - by) / ch;
	*c = (x - bx) / cw;
	return 1;
}

static int button_at(int x, int y)
{
	if (x < px || x >= px + pw)
		return 0;
	return y >= NEW_Y && y < NEW_Y + BTN_H ? 1 : y >= HINT_Y && y < HINT_Y + BTN_H ? 2 : 0;
}

static void new_game(void)
{
	score = 0;
	chain = 0;
	sel_r = sel_c = -1;
	note = "";
	deal();
	draw_all();
	nug_sound_stop();
	nug_play("T200 V5 C5/16 E5/16 G5/8");
}

static void click(int r, int c)
{
	int sr = sel_r, sc = sel_c;

	if (sr == r && sc == c) {		/* (again: let go) */
		sel_r = sel_c = -1;
		draw_cell(r, c);
		return;
	}
	if (sr >= 0 && ((sr == r && (sc - c == 1 || c - sc == 1)) || (sc == c && (sr - r == 1 || r - sr == 1)))) {
		try_swap(sr, sc, r, c);
		return;
	}
	sel_r = r, sel_c = c;
	if (sr >= 0)
		draw_cell(sr, sc);
	draw_cell(r, c);
}

int main(void)
{
	struct nug_event e;
	int i, r, c;

	if (nug_init() < 0)
		return 1;
	/* (the application menu's About) */
	nug_about("Facets\n"
		  "Swap gems to line up three of a kind.\n"
		  "Part of Nugget Linux.");
	fh = nug_font_h(NUG_SYSTEM);
	if (nug_screen_h < nug_screen_w / 2 + 40) {	/* (the Lisa: tall pixels) */
		ch = 20;
		gh = 16;
	}
	px = bx + N * cw + 14;
	ww = px + pw + 8;
	wh = by + N * ch + 10;
	if (wh < STAT_Y + 6 * (fh + 3))
		wh = STAT_Y + 6 * (fh + 3);
	make_gems();
	srand(time(NULL) ^ getpid());
	deal();
	/* (the menu bar's File: New Game, its N key) */
	nug_item_keys(NUG_FILE, "New Game", 'N', "N");
	nug_item(NUG_FILE, "-", 0, 0);
	/* (the Help menu: a quick guide, in a window the SDK keeps) */
	nug_help("Facets",
		 "Facets\n"
		 "Swap two gems side by side to line up three or more of a kind\n"
		 "in a row or a column: click a gem, then its neighbor, or drag\n"
		 "one onto its neighbor. The line goes, the gems above fall,\n"
		 "and new ones drop in. A fall that makes another line is a\n"
		 "chain, worth more. A swap that makes no line is undone.\n"
		 "When no move is left, the gems are shuffled.\n"
		 "\n"
		 "H shows a hint. N starts a new game.\n"
		 "A lets it play by itself (A again: you play).");
	if ((win = nug_window(ww, wh, NUG_REDRAWS | NUG_DIRECT, "Facets")) < 0)
		return 1;
	while (!quit_now && (i = nug_event(&e, demo ? 800 : -1)) >= 0) {
		if (i == 0 && demo) {		/* (it plays itself: the hint's move) */
			int a, b, d, f;

			if (find_move(&a, &b, &d, &f)) {
				sel_r = a, sel_c = b;
				draw_cell(a, b);
				step(200);
				try_swap(a, b, d, f);
			}
			continue;
		}
		switch (e.type) {
		case NUG_DOWN:
			if ((held = button_at(e.x, e.y)))
				draw_buttons();
			else if (cell_at(e.x, e.y, &r, &c)) {
				down_r = r, down_c = c, down_x = e.x, down_y = e.y, dragged = 0;
				click(r, c);
			}
			break;
		case NUG_DRAG:			/* (dragged half a gem: onto its neighbor) */
			if (down_r >= 0 && !dragged) {
				int dx = e.x - down_x, dy = e.y - down_y;

				if (dx > cw / 2 || dx < -cw / 2 || dy > ch / 2 || dy < -ch / 2) {
					int r1 = down_r, c1 = down_c;

					if ((dx < 0 ? -dx : dx) * ch > (dy < 0 ? -dy : dy) * cw)
						c1 += dx > 0 ? 1 : -1;
					else
						r1 += dy > 0 ? 1 : -1;
					dragged = 1;
					if (r1 >= 0 && r1 < N && c1 >= 0 && c1 < N) {
						sel_r = down_r, sel_c = down_c;
						try_swap(down_r, down_c, r1, c1);
					}
				}
			}
			break;
		case NUG_UP:
			down_r = -1;
			if (held) {
				int h = held;

				held = 0;
				draw_buttons();
				if (button_at(e.x, e.y) == h) {
					if (h == 1)
						new_game();
					else
						hint();
				}
			}
			break;
		case NUG_KEY:
			for (i = 0; i < e.n; i++) {
				char k = e.key[i];

				if (k == 033 && i + 2 < e.n && e.key[i + 1] == '[')
					i += 2;
				else if (k == 'n' || k == 'N')
					new_game();
				else if (k == 'h' || k == 'H')
					hint();
				else if (k == 'a' || k == 'A') {
					demo = !demo;
					nug_sound_stop();
					pluck(demo ? 523 : 784, 40, 120);	/* (up: it plays; down: you) */
					pluck(demo ? 784 : 523, 60, 120);
				}
				else if (k == 'Q' - '@' || k == 'W' - '@')
					return 0;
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
		if (redraw) {
			redraw = 0;
			draw_all();
		}
	}
	return 0;
}
