/*
 * Doubles: the sliding-tile game (nugdesk's, desktop/nxdoubles.c's), as an
 * app of its own (nugapp.h), so on the Lisa it lives in the ProFile's Games
 * folder and costs no RAM until it's opened. The Plus's desktop keeps its
 * built-in one.
 *
 * Slide the tiles with the arrow keys, or a drag across the board: two
 * that meet with the same number become one, doubled. N or New Game starts
 * again; Command-Q and -W close.
 */
#include <string.h>
#include <stdlib.h>
#include <time.h>
#include <unistd.h>
#include "nugapp.h"

#define N	4
#define CELL	52
#define GAP	4
#define TOP	28
#define W	(N * CELL + (N + 1) * GAP)
#define BTNW	72
#define BTNX	(W - BTNW - GAP)

static int win, board[N][N], over, held, down, dx0, dy0;
static int joined, reached;	/* (a move's biggest join; 1024 made this game) */
static long score, best;
static int fh;

static void add_tile(void)
{
	int free_[N * N], n = 0, i, j;

	for (i = 0; i < N; i++)
		for (j = 0; j < N; j++)
			if (!board[i][j])
				free_[n++] = i * N + j;
	if (!n)
		return;
	i = free_[rand() % n];
	board[i / N][i % N] = (rand() % 10) ? 1 : 2;
}

static int slide(int *line[N])
{
	int v[N], out[N] = { 0 }, n = 0, k = 0, i, changed = 0;

	for (i = 0; i < N; i++)
		if (*line[i])
			v[n++] = *line[i];
	for (i = 0; i < n; i++) {
		if (i + 1 < n && v[i] == v[i + 1]) {
			out[k++] = v[i] * 2;
			score += v[i] * 2;
			if (v[i] * 2 > joined)
				joined = v[i] * 2;
			i++;
		} else
			out[k++] = v[i];
	}
	for (i = 0; i < N; i++) {
		if (*line[i] != out[i])
			changed = 1;
		*line[i] = out[i];
	}
	return changed;
}

/* dir: 0 left, 1 right, 2 up, 3 down */
static int move(int dir)
{
	int i, j, changed = 0;

	for (i = 0; i < N; i++) {
		int *line[N];

		for (j = 0; j < N; j++)
			switch (dir) {
			case 0: line[j] = &board[i][j]; break;
			case 1: line[j] = &board[i][N - 1 - j]; break;
			case 2: line[j] = &board[j][i]; break;
			default: line[j] = &board[N - 1 - j][i]; break;
			}
		changed |= slide(line);
	}
	return changed;
}

static int can_move(void)
{
	int i, j;

	for (i = 0; i < N; i++)
		for (j = 0; j < N; j++) {
			if (!board[i][j])
				return 1;
			if (j + 1 < N && board[i][j] == board[i][j + 1])
				return 1;
			if (i + 1 < N && board[i][j] == board[i + 1][j])
				return 1;
		}
	return 0;
}

static void new_game(void)
{
	memset(board, 0, sizeof(board));
	score = 0;
	over = 0;
	reached = 0;
	add_tile();
	add_tile();
}

/* (a number, as text, at the end of s) */
static char *put_num(char *s, long v)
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

static void text(int x, int y, const char *s, int color)
{
	nug_text(win, x, y, NUG_SYSTEM, color, s, strlen(s));
}

static void draw_top(void)
{
	char s[48];

	nug_fill(win, 0, 0, W, TOP, NUG_WHITE);
	if (over)
		put_num(strcpy(s, "No moves left: ") + 15, score);
	else
		put_num(strcpy(put_num(strcpy(s, "Score ") + 6, score), "   Best ") + 8, best);
	text(GAP + 2, (TOP - fh) / 2, s, NUG_TEXT_BLACK);
	nug_frame(win, BTNX, 4, BTNX + BTNW, TOP - 4);
	text(BTNX + (BTNW - nug_text_w(NUG_SYSTEM, "New Game", 8)) / 2, (TOP - fh) / 2,
	     "New Game", NUG_TEXT_BLACK);
	if (held)
		nug_fill(win, BTNX, 4, BTNX + BTNW, TOP - 4, NUG_INVERT);
}

static void draw_tile(int i, int j)
{
	int x0 = GAP + j * (CELL + GAP), y0 = TOP + GAP + i * (CELL + GAP);
	int x1 = x0 + CELL, y1 = y0 + CELL, v = board[i][j], tw;
	char s[12];

	nug_fill(win, x0, y0, x1, y1, NUG_WHITE);
	if (!v) {
		nug_frame(win, x0, y0, x1, y1);
		return;
	}
	put_num(s, v);
	tw = nug_text_w(NUG_SYSTEM, s, strlen(s));
	if (v >= 128)
		nug_fill(win, x0, y0, x1, y1, NUG_BLACK);
	else if (v >= 16) {
		int bx = x0 + (CELL - tw - 8) / 2, by = y0 + (CELL - fh - 6) / 2;

		nug_fill(win, x0, y0, x1, y1, NUG_GRAY);
		nug_fill(win, bx, by, bx + tw + 8, by + fh + 6, NUG_WHITE);
	}
	nug_frame(win, x0, y0, x1, y1);
	if (v < 128)
		nug_frame(win, x0 + 1, y0 + 1, x1 - 1, y1 - 1);
	text(x0 + (CELL - tw) / 2, y0 + (CELL - fh) / 2, s,
	     v >= 128 ? NUG_TEXT_WHITE : NUG_TEXT_BLACK);
}

static void draw_all(void)
{
	int i, j;

	draw_top();
	/* the board: gray between its squares */
	nug_fill(win, 0, TOP, W, TOP + W, NUG_GRAY);
	for (i = 0; i < N; i++)
		for (j = 0; j < N; j++)
			draw_tile(i, j);
}

/* a pluck (it fades; queued, so nothing waits) */
static void pluck(int hz, int ms, int vol)
{
	struct nug_note n = { hz, 0, ms, vol, NUG_FADE };

	nug_notes(&n, 1);
}

/* a new game: two quick ticks, the two tiles */
static void new_sound(void)
{
	static const struct nug_note r[] = {
		{ 880, 0, 30, 120, NUG_FADE }, { 1175, 0, 50, 120, NUG_FADE },
	};

	nug_sound_stop();
	nug_notes(r, 2);
}

/* the sound of a move: a soft tick; a join, two bright notes (higher as
 * the number grows); 1024 made, a jingle; no move left, two soft low ones */
static void move_sound(void)
{
	int lg = 0, v;

	if (joined >= 1024 && !reached) {
		reached = 1;
		nug_sound_stop();
		nug_play("T160 V6 C5/16 E5/16 G5/16 C6/8 R/16 G5/16 C6/4");
		return;
	}
	if (joined) {
		for (v = joined; v > 1; v >>= 1)
			lg++;
		{
			struct nug_note r[2] = {
				{ 520 + lg * 50, 0, 40, 150, NUG_FADE },
				{ (520 + lg * 50) * 3 / 2, 0, 80, 150, NUG_FADE },
			};

			nug_notes(r, 2);
		}
	} else
		pluck(900, 12, 100);
	if (over) {
		static const struct nug_note r[] = {
			{ 0, 0, 60, 0, 0 },
			{ 330, 0, 80, 120, NUG_FADE }, { 247, 0, 140, 120, NUG_FADE },
		};

		nug_notes(r, 3);
	}
}

static void play(int dir)
{
	int before[N][N], i, j;

	if (over)
		return;
	memcpy(before, board, sizeof(before));
	joined = 0;
	if (!move(dir)) {		/* (nothing can go that way: a soft low note) */
		static int last;
		int now = time(NULL);

		if (now != last)	/* (once a second at most, if keys repeat) */
			pluck(220, 60, 100);
		last = now;
		return;
	}
	add_tile();
	if (score > best)
		best = score;
	if (!can_move())
		over = 1;
	move_sound();
	for (i = 0; i < N; i++)		/* only the squares that changed */
		for (j = 0; j < N; j++)
			if (board[i][j] != before[i][j])
				draw_tile(i, j);
	draw_top();
}

static int on_button(int x, int y)
{
	return y >= 4 && y < TOP - 4 && x >= BTNX && x < BTNX + BTNW;
}

int main(void)
{
	struct nug_event e;
	int i;

	if (nug_init() < 0)
		return 1;
	/* (the application menu's About) */
	nug_about("Doubles\n"
		  "Slide the tiles; two the same join, doubled.\n"
		  "Part of Nugget Linux.");
	fh = nug_font_h(NUG_SYSTEM);
	srand(time(NULL) ^ getpid());
	new_game();
	/* (the menu bar's File: New Game, its N key) */
	nug_item_keys(NUG_FILE, "New Game", 'N', "N");
	nug_item(NUG_FILE, "-", 0, 0);
	/* (the Help menu: a quick guide, in a window the SDK keeps) */
	nug_help("Doubles",
		 "Doubles\n"
		 "Slide the tiles with the arrow keys, or drag across the board.\n"
		 "Every tile moves as far as it can that way. Two that meet\n"
		 "with the same number become one, doubled, and add to your\n"
		 "score. A new tile appears after each move.\n"
		 "\n"
		 "The game ends when no move is left. How high can you go?\n"
		 "\n"
		 "N starts a new game.");
	if ((win = nug_window(W, TOP + W, NUG_REDRAWS, "Doubles")) < 0)
		return 1;
	while (nug_event(&e, -1) >= 0) {
		switch (e.type) {
		case NUG_DOWN:
			if (on_button(e.x, e.y)) {
				held = 1;
				draw_top();
			} else if (e.y >= TOP) {
				down = 1;
				dx0 = e.x;
				dy0 = e.y;
			}
			break;
		case NUG_UP:
			if (held) {
				held = 0;
				if (on_button(e.x, e.y)) {
					new_game();
					new_sound();
					draw_all();
				} else
					draw_top();
			} else if (down) {
				int dx = e.x - dx0, dy = e.y - dy0;

				down = 0;
				if (dx < 12 && dx > -12 && dy < 12 && dy > -12)
					break;
				if ((dx < 0 ? -dx : dx) > (dy < 0 ? -dy : dy))
					play(dx < 0 ? 0 : 1);
				else
					play(dy < 0 ? 2 : 3);
			}
			break;
		case NUG_KEY:
			for (i = 0; i < e.n; i++) {
				char c = e.key[i];

				if (c == 033 && i + 2 < e.n && e.key[i + 1] == '[') {
					c = e.key[i + 2];
					i += 2;
					if (c >= 'A' && c <= 'D')
						play(c == 'D' ? 0 : c == 'C' ? 1 : c == 'A' ? 2 : 3);
				} else if (c == 'n' || c == 'N') {
					new_game();
					new_sound();
					draw_all();
				} else if (c == 'Q' - '@' || c == 'W' - '@')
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
	}
	return 0;
}
