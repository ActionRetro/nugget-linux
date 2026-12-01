/*
 * Scribble: the SDK's example app (nugapp.h). Draw with the mouse; type
 * and it's shown at the top; Return clears; a double click inverts.
 */
#include <string.h>
#include "nugapp.h"

static int win, w = 300, h = 180, lx, ly, nline;
static char line[60];

static const unsigned short pen[8] = {	/* a little pen */
	0x0300, 0x0480, 0x0900, 0x1200, 0x2400, 0x4800, 0xF000, 0xC000,
};

static void draw_top(void)
{
	int fh = nug_font_h(NUG_SYSTEM);

	nug_fill(win, 0, 0, w, fh + 6, NUG_WHITE);
	nug_bits(win, 4, 3, 16, 8, pen, NUG_OR);
	if (nline)
		nug_text(win, 24, 3, NUG_SYSTEM, NUG_TEXT_BLACK, line, nline);
	else
		nug_text(win, 24, 3, NUG_SYSTEM, NUG_TEXT_BLACK, "Draw here, or type.", 19);
	nug_fill(win, 0, fh + 6, w, fh + 7, NUG_BLACK);
}

static void draw_all(void)
{
	nug_fill(win, 0, 0, w, h, NUG_WHITE);
	draw_top();
	nug_text(win, 4, h - 16, NUG_MONO, NUG_CELLS, "nugapp SDK", 10);
}

/* a line, a dot at a time (fills of 1 by 1) */
static void line_to(int x, int y)
{
	int dx = x - lx, dy = y - ly, n = dx < 0 ? -dx : dx, i;

	if ((dy < 0 ? -dy : dy) > n)
		n = dy < 0 ? -dy : dy;
	for (i = 1; i <= n; i++) {
		int px = lx + dx * i / n, py = ly + dy * i / n;

		nug_fill(win, px, py, px + 2, py + 2, NUG_BLACK);
	}
	lx = x;
	ly = y;
}

int main(void)
{
	struct nug_event e;

	if (nug_init() < 0)
		return 1;
	if ((win = nug_window(w, h, NUG_GROW, "Scribble")) < 0)
		return 1;
	draw_all();
	while (nug_event(&e, -1) >= 0) {
		switch (e.type) {
		case NUG_DOWN:
			if (e.clicks == 2) {
				nug_fill(win, 0, nug_font_h(NUG_SYSTEM) + 7, w, h, NUG_INVERT);
				break;
			}
			lx = e.x;
			ly = e.y;
			nug_fill(win, lx, ly, lx + 2, ly + 2, NUG_BLACK);
			break;
		case NUG_DRAG:
			line_to(e.x, e.y);
			break;
		case NUG_KEY: {
			int i;

			for (i = 0; i < e.n; i++) {
				char c = e.key[i];

				if (c == '\r' || c == '\n') {
					nline = 0;
					draw_all();
				} else if ((c == 8 || c == 127) && nline)
					nline--;
				else if (c >= 32 && c < 127 && nline < (int)sizeof(line))
					line[nline++] = c;
			}
			draw_top();
			break;
		}
		case NUG_SIZE:
			w = e.x;
			h = e.y;
			draw_all();
			break;
		case NUG_CLOSED:
			return 0;
		}
	}
	return 0;
}
