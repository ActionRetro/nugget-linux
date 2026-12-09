/*
 * hello.c: a small Nugget desktop app -- start here.
 *
 * A window with a counter: click in it (or press Space) to count, Command-R
 * (or Counter > Reset) to start again. It shows the pieces most apps need:
 * a window, drawing, the mouse and keys, a menu of its own, About and Help,
 * and redrawing only what changed (no flashing).
 *
 * Build:   sdk/build.sh Hello sdk/template/hello.c
 * Disk:    sdk/mkdisk.py hello.dsk Hello
 */
#include "nugapp.h"

#define W	220
#define H	110

enum { M_RESET = 1, M_BEEP };		/* (our menu items' ids: 1 and up) */

static int win, count;

/* (a number as text: the SDK has no stdio -- it keeps apps small) */
static int num(char *s, int v)
{
	char d[12];
	int n = 0, k = 0;

	do
		d[n++] = '0' + v % 10;
	while ((v /= 10) && n < 11);
	while (n)
		s[k++] = d[--n];
	return k;
}

/* the count, cleared and drawn as one batch (no white flash between) */
static void draw_count(void)
{
	char s[16];
	int n = num(s, count), w = nug_text_w(NUG_SYSTEM, s, n);

	nug_fill(win, 20, 44, W - 20, 70, NUG_WHITE);
	nug_text(win, (W - w) / 2, 50, NUG_SYSTEM, NUG_TEXT_BLACK, s, n);
}

/* the whole window: once, at the start (the desktop keeps its picture) */
static void draw_all(void)
{
	static const char hint[] = "Click, or press Space.";

	nug_fill(win, 0, 0, W, H, NUG_WHITE);
	nug_frame(win, 10, 36, W - 10, 78);
	nug_text(win, (W - nug_text_w(NUG_SYSTEM, hint, sizeof(hint) - 1)) / 2, 12,
		 NUG_SYSTEM, NUG_TEXT_BLACK, hint, sizeof(hint) - 1);
	draw_count();
}

int main(void)
{
	struct nug_event e;
	int m;

	if (nug_init() < 0)
		return 1;		/* (not started by the desktop) */
	nug_about("Hello\nA counter: the Nugget SDK's first example.");
	nug_help("Hello", "Hello\nClick in the window, or press Space, to count.\n"
		 "Command-R starts again.");
	m = nug_menu("Counter");
	nug_item(m, "Reset", M_RESET, 'R');
	nug_item(m, "-", 0, 0);
	nug_item(m, "Beep", M_BEEP, 0);
	win = nug_window(W, H, 0, "Hello");
	if (win < 0)
		return 1;
	draw_all();
	while (nug_event(&e, -1) > 0) {
		switch (e.type) {
		case NUG_DOWN:
			count++;
			draw_count();
			break;
		case NUG_KEY:
			if (e.n == 1 && e.key[0] == ' ') {
				count++;
				draw_count();
			}
			break;
		case NUG_MENU:
			if (e.x == M_RESET) {
				count = 0;
				draw_count();
			} else if (e.x == M_BEEP)
				nug_play("T200 V5 C5/16 E5/16 G5/8");
			break;
		case NUG_CLOSED:
			return 0;	/* (its close box, Command-W, or Quit) */
		}
	}
	return 0;			/* (the desktop's gone) */
}
