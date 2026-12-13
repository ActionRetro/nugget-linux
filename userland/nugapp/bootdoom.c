/*
 * DOOM: the hard disk's other system (doom/: Doom64KB, the Plus's port),
 * booted from the desktop. A 4 MB Plus hasn't room for DOOM and the desktop
 * both: so "Boot into DOOM" restarts the machine into it (the desktop arms
 * the disk's flag -- NP_RESTART 1 -- and restarts; stage 2 boots DOOM once),
 * and DOOM's Quit restarts it back here.
 *
 *   Return: Boot into DOOM      Esc, Command-W: not now
 */
#include <string.h>
#include "nugapp.h"

#define W	300
#define H	118
#define BW	128		/* a button: wide, high */
#define BH	20
#define BY	(H - BH - 12)
#define BX_CANCEL	(W - 2 * BW - 24)
#define BX_BOOT		(W - BW - 12)

static int win;

static void button(int x, const char *label, int dflt, int down)
{
	int tw = nug_text_w(NUG_SYSTEM, label, strlen(label));

	nug_fill(win, x, BY, x + BW, BY + BH, down ? NUG_BLACK : NUG_WHITE);
	nug_frame(win, x, BY, x + BW, BY + BH);
	if (dflt) {			/* (the default: a heavier outline) */
		nug_frame(win, x - 3, BY - 3, x + BW + 3, BY + BH + 3);
		nug_frame(win, x - 2, BY - 2, x + BW + 2, BY + BH + 2);
	}
	nug_text(win, x + (BW - tw) / 2, BY + 4, NUG_SYSTEM, down ? NUG_TEXT_WHITE : NUG_TEXT_BLACK,
		 label, strlen(label));
}

static void draw(void)
{
	static const char *const lines[] = {
		"DOOM runs on its own: the Plus restarts into",
		"it, and Quit in DOOM restarts it back here.",
	};
	int i;

	nug_fill(win, 0, 0, W, H, NUG_WHITE);
	nug_text(win, 14, 12, NUG_SYSTEM, NUG_TEXT_BLACK, "DOOM", 4);
	for (i = 0; i < 2; i++)
		nug_text(win, 14, 36 + i * 16, NUG_MONO, NUG_TEXT_BLACK, lines[i], strlen(lines[i]));
	button(BX_CANCEL, "Not Now", 0, 0);
	button(BX_BOOT, "Boot into DOOM", 1, 0);
	nug_show();
}

static int in(int x, int y, int bx)
{
	return x >= bx && x < bx + BW && y >= BY && y < BY + BH;
}

int main(void)
{
	struct nug_event e;

	if (nug_init() < 0)
		return 1;
	nug_about("DOOM\nDoom64KB (GPL), on the Mac Plus: its own\nsystem on the hard disk.\nPart of Nugget Linux.");
	win = nug_window(W, H, 0, "DOOM");
	if (win < 0)
		return 1;
	draw();
	while (nug_event(&e, -1) > 0) {
		switch (e.type) {
		case NUG_CLOSED:
			return 0;
		case NUG_DOWN:
			if (in(e.x, e.y, BX_CANCEL))
				return 0;
			if (in(e.x, e.y, BX_BOOT)) {
				button(BX_BOOT, "Boot into DOOM", 1, 1);
				nug_show();
				nug_restart(1);		/* (no DOOM here: the desktop says so) */
				button(BX_BOOT, "Boot into DOOM", 1, 0);
				nug_show();
			}
			break;
		case NUG_KEY:
			if (e.n == 1 && (e.key[0] == '\r' || e.key[0] == '\n')) {
				button(BX_BOOT, "Boot into DOOM", 1, 1);
				nug_show();
				nug_restart(1);
				button(BX_BOOT, "Boot into DOOM", 1, 0);
				nug_show();
			} else if (e.n == 1 && e.key[0] == 033)
				return 0;
			break;
		case NUG_EXPOSE:
		case NUG_SIZE:
			draw();
			break;
		}
	}
	return 0;
}
