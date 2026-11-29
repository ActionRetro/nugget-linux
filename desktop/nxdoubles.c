/*
 * nxdoubles: Doubles, a sliding-tile puzzle for the Nugget Linux desktop
 * (our own game and look).
 *
 * A 4x4 board of numbered tiles. Each move slides every tile as far as it
 * goes in one direction (the arrow keys, or drag the mouse that way); two
 * equal tiles that run into each other become one tile of their sum, once
 * a move. After each move a new 1 (or, now and then, a 2) appears in an
 * empty square. The score is the sum of the tiles made by merging; the game
 * ends when no move changes the board. N, or the New Game button, starts
 * again.
 *
 * The board is the desktop's grey, its squares white and outlined; tiles:
 * small numbers on white, larger on grey, the largest white on black.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include "nano-X.h"

#define N	4
#define CELL	52
#define GAP	4
#define TOP	28		/* the score line and the button above the board */
#define W	(N * CELL + (N + 1) * GAP)
#define H	(TOP + W)

static int board[N][N];
static long score, best;
static int over;
static GR_WINDOW_ID win;
static GR_GC_ID gc;
static int font_h;
static unsigned char char_w[256];

static int text_w(const char *s)
{
	int w = 0;

	while (*s)
		w += char_w[(unsigned char)*s++];
	return w;
}

static void add_tile(void)
{
	int free[N * N], n = 0, i, j;

	for (i = 0; i < N; i++)
		for (j = 0; j < N; j++)
			if (!board[i][j])
				free[n++] = i * N + j;
	if (!n)
		return;
	i = free[rand() % n];
	board[i / N][i % N] = (rand() % 10) ? 1 : 2;
}

/*
 * Slide one line of four, toward its start: returns 1 if it changed.
 * Equal neighbours (after closing the gaps) merge once.
 */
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
	add_tile();
	add_tile();
}

/* the desktop's 50% grey over a rectangle (even x and y), in bitmaps
 * that fit Nano-X's 2 KB requests */
static void grey(int x, int y, int w, int h)
{
	static GR_BITMAP *pat;	/* [900], when first needed (nxapps: no
				 * program keeps big buffers in static data) */
	int words = (w + 15) / 16, rows = 900 / words, i, j;

	if (!pat && !(pat = malloc(900 * sizeof(*pat))))
		return;

	GrSetGCUseBackground(gc, GR_TRUE);
	GrSetGCForeground(gc, BLACK);
	GrSetGCBackground(gc, WHITE);
	while (h > 0) {
		int n = h < rows ? h : rows;

		for (i = 0; i < n; i++)
			for (j = 0; j < words; j++)
				pat[i * words + j] = ((y + i) & 1) ? 0x5555 : 0xAAAA;
		GrBitmap(win, gc, x, y, w, n, pat);
		y += n;
		h -= n;
	}
	GrSetGCUseBackground(gc, GR_FALSE);
}

static void draw_tile(int i, int j)
{
	int x = GAP + j * (CELL + GAP), y = TOP + GAP + i * (CELL + GAP);
	int v = board[i][j];
	char s[12];

	GrSetGCForeground(gc, WHITE);
	GrFillRect(win, gc, x, y, CELL, CELL);
	if (!v) {			/* an empty square: white, outlined */
		GrSetGCForeground(gc, BLACK);
		GrRect(win, gc, x, y, CELL, CELL);
		return;
	}
	snprintf(s, sizeof(s), "%d", v);
	if (v >= 128) {			/* the big ones: white on black */
		GrSetGCForeground(gc, BLACK);
		GrFillRect(win, gc, x, y, CELL, CELL);
		GrSetGCForeground(gc, WHITE);
	} else if (v >= 16) {		/* middling: on grey, the number boxed */
		int tw = text_w(s) + 8;

		grey(x, y, CELL, CELL);
		GrSetGCForeground(gc, WHITE);
		GrFillRect(win, gc, x + (CELL - tw) / 2, y + (CELL - font_h - 6) / 2,
			   tw, font_h + 6);
		GrSetGCForeground(gc, BLACK);
	} else
		GrSetGCForeground(gc, BLACK);
	GrRect(win, gc, x, y, CELL, CELL);
	if (v < 128)
		GrRect(win, gc, x + 1, y + 1, CELL - 2, CELL - 2);
	GrText(win, gc, x + (CELL - text_w(s)) / 2, y + (CELL - font_h) / 2, s,
	       strlen(s), GR_TFASCII | GR_TFTOP);
	GrSetGCForeground(gc, BLACK);
}

#define BTN_W	72
#define BTN_X	(W - BTN_W - GAP)

static void draw_top(void)
{
	char s[48];

	GrSetGCForeground(gc, WHITE);
	GrFillRect(win, gc, 0, 0, W, TOP);
	GrSetGCForeground(gc, BLACK);
	if (over)
		snprintf(s, sizeof(s), "No moves left: %ld", score);
	else
		snprintf(s, sizeof(s), "Score %ld   Best %ld", score, best);
	GrText(win, gc, GAP + 2, (TOP - font_h) / 2, s, strlen(s),
	       GR_TFASCII | GR_TFTOP);
	GrRect(win, gc, BTN_X, 4, BTN_W, TOP - 8);
	GrText(win, gc, BTN_X + (BTN_W - text_w("New Game")) / 2, (TOP - font_h) / 2,
	       "New Game", 8, GR_TFASCII | GR_TFTOP);
}

static void draw_all(void)
{
	int i, j;

	draw_top();
	grey(0, TOP, W, W);		/* the board: grey between the squares */
	for (i = 0; i < N; i++)
		for (j = 0; j < N; j++)
			draw_tile(i, j);
}

static void play(int dir)
{
	int before[N][N], i, j;

	if (over)
		return;
	memcpy(before, board, sizeof(board));
	if (!move(dir))
		return;
	add_tile();
	if (score > best)
		best = score;
	if (!can_move())
		over = 1;
	/* only the squares that changed */
	for (i = 0; i < N; i++)
		for (j = 0; j < N; j++)
			if (board[i][j] != before[i][j])
				draw_tile(i, j);
	draw_top();
}

/* New Game held down: inverted (again: as it was) */
static int held;

static void invert_button(void)
{
	GrSetGCForeground(gc, BLACK);
	GrSetGCMode(gc, GR_MODE_XOR);
	GrFillRect(win, gc, BTN_X, 4, BTN_W, TOP - 8);
	GrSetGCMode(gc, GR_MODE_COPY);
}

int main(int argc, char **argv)
{
	GR_EVENT ev;
	GR_FONT_INFO fi;
	GR_FONT_ID font;
	int i, down = 0, dx0 = 0, dy0 = 0, fresh;

	if (GrOpen() < 0)
		return 1;
	srand(time(NULL));
	gc = GrNewGC();
	font = GrCreateFontEx(GR_FONT_SYSTEM_VAR, 0, 0, NULL);
	GrSetGCFont(gc, font);
	GrGetFontInfo(font, &fi);
	font_h = fi.height;
	for (i = 0; i < 256; i++)
		char_w[i] = fi.fixed ? fi.maxwidth : fi.widths[i];
	GrSetGCUseBackground(gc, GR_FALSE);

	win = GrNewWindowEx(GR_WM_PROPS_APPWINDOW | GR_WM_PROPS_NORESIZE, "Doubles",
			    GR_ROOT_WINDOW_ID, -1, -1, W, H, WHITE);
	GrSelectEvents(win, GR_EVENT_MASK_EXPOSURE | GR_EVENT_MASK_KEY_DOWN |
		       GR_EVENT_MASK_BUTTON_DOWN | GR_EVENT_MASK_BUTTON_UP |
		       GR_EVENT_MASK_CLOSE_REQ);
	new_game();
	GrMapWindow(win);
	/* drawn now, not at its exposure (a round trip later) */
	draw_all();
	fresh = 1;

	for (;;) {
		GrGetNextEvent(&ev);
		switch (ev.type) {
		case GR_EVENT_TYPE_EXPOSURE:
			if (fresh)
				fresh = 0;	/* (drawn as it opened) */
			else
				draw_all();
			break;
		case GR_EVENT_TYPE_KEY_DOWN:
			switch (ev.keystroke.ch) {
			case MWKEY_LEFT: play(0); break;
			case MWKEY_RIGHT: play(1); break;
			case MWKEY_UP: play(2); break;
			case MWKEY_DOWN: play(3); break;
			case 'n': case 'N':
				new_game();
				draw_all();
				break;
			}
			break;
		case GR_EVENT_TYPE_BUTTON_DOWN:
			if (ev.button.y < TOP) {	/* New Game: inverted while held */
				if (ev.button.x >= BTN_X && ev.button.x < BTN_X + BTN_W) {
					held = 1;
					invert_button();
				}
				break;
			}
			down = 1;
			dx0 = ev.button.x;
			dy0 = ev.button.y;
			break;
		case GR_EVENT_TYPE_BUTTON_UP: {
			/* a drag on the board: its main direction is the move */
			int dx = ev.button.x - dx0, dy = ev.button.y - dy0;

			if (held) {	/* New Game, if let go on it */
				held = 0;
				invert_button();
				if (ev.button.y >= 4 && ev.button.y < TOP - 4 &&
				    ev.button.x >= BTN_X && ev.button.x < BTN_X + BTN_W) {
					new_game();
					draw_all();
				}
				break;
			}
			if (!down)
				break;
			down = 0;
			if (abs(dx) < 12 && abs(dy) < 12)
				break;
			if (abs(dx) > abs(dy))
				play(dx < 0 ? 0 : 1);
			else
				play(dy < 0 ? 2 : 3);
			break;
		}
		case GR_EVENT_TYPE_CLOSE_REQ:
			GrClose();
			return 0;
		}
	}
}
