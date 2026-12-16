/*
 * Chooser: the printer, and the Print window, as an app of their own
 * (nugapp.h).
 *
 * Opened (the triangle menu's "Chooser..."), the Chooser: the printer at
 * the left (one kind so far), and the Mac's port it's plugged into at the
 * right. The modem port is shown, dimmed: it's the kernel's console, with a
 * shell on it, so a printer there would print its messages. With one of
 * each there's nothing to keep.
 *
 * Opened with a page ("FILE NAME": nug_print, or NugEdit in the desktop, by
 * way of the desktop's print_open), the Print window: how many copies, then
 * Print. /bin/print does the printing, from FILE as it was:
 * it's deleted once it's open here, so nothing is left behind, and the
 * document can be changed, or closed, meanwhile. What print says
 * (the printer not taking anything, another page before it) is shown
 * here. The window goes when the last of it has gone to the printer.
 * Cancel ends the page whole (print's way: the paper left at a page's
 * top), a second one stops at once.
 *
 * NUG_REDRAWS: the desktop keeps no picture of the window.
 */
#include <string.h>
#include <fcntl.h>
#include <signal.h>
#include <unistd.h>
#include <sys/wait.h>
#include "nugapp.h"
#include "chooserart.h"

#define BW	76		/* buttons */
#define BH	20

static int win, fh;
static char msg[100];

static int str_w(const char *s) { return nug_text_w(NUG_SYSTEM, s, strlen(s)); }

static void text(int x, int y, const char *s, int color)
{
	nug_text(win, x, y, NUG_SYSTEM, color, s, strlen(s));
}

static int in(int x, int y, int bx, int by, int bw, int bh)
{
	return x >= bx && x < bx + bw && y >= by && y < by + bh;
}

/* msg in x to x1, on two lines at most, over white */
static void draw_msg(int x, int y, int x1)
{
	const char *s = msg;
	int l;

	nug_fill(win, x, y, x1, y + 2 * fh, NUG_WHITE);
	for (l = 0; l < 2 && *s; l++, y += fh) {
		int n = strlen(s), k;

		if (!l && nug_text_w(NUG_SYSTEM, s, n) > x1 - x)	/* (back to a space) */
			for (k = n; k > 0; k--)
				if (s[k] == ' ' && nug_text_w(NUG_SYSTEM, s, k) <= x1 - x) {
					n = k;
					break;
				}
		nug_text(win, x, y, NUG_SYSTEM, NUG_TEXT_BLACK, s, n);
		s += n;
		while (*s == ' ')
			s++;
	}
}

/* ---- the Chooser ---- */

#define CW	348
#define CH	186
#define LX	12		/* the printers' box */
#define LY	12
#define LW	112
#define LH	(CH - 2 * LY)
#define RX	(LX + LW + 16)	/* the right side */
#define PY	34		/* the ports */
#define PW	76
#define MY	(CH - 12 - 2 * fh)

/* an icon and its name under it, centered in w from x; chosen: inverted */
static void pick(int x, int y, int w, const unsigned short *icon, const char *name, int chosen)
{
	int ix = x + (w - 32) / 2, tw = str_w(name), tx = x + (w - tw) / 2;

	nug_fill(win, ix - 2, y - 2, ix + 34, y + 34, chosen ? NUG_BLACK : NUG_WHITE);
	nug_bits(win, ix, y, 32, 32, icon, chosen ? NUG_CLEAR : NUG_OR);
	nug_fill(win, tx - 3, y + 37, tx + tw + 3, y + 37 + fh, chosen ? NUG_BLACK : NUG_WHITE);
	text(tx, y + 37, name, chosen ? NUG_TEXT_WHITE : NUG_TEXT_BLACK);
}

static void draw_chooser(void)
{
	nug_fill(win, 0, 0, CW, CH, NUG_WHITE);
	nug_frame(win, LX, LY, LX + LW, LY + LH);
	pick(LX, LY + 12, LW, imagewriter, "ImageWriter", 1);
	text(RX, LY, "Select a printer port:", NUG_TEXT_BLACK);
	pick(RX, PY, PW, printer_port, "Printer", 1);
	pick(RX + PW + 16, PY, PW, modem_port, "Modem", 0);
	nug_fill(win, RX + PW + 16, PY - 2, RX + 2 * PW + 16, PY + 37 + fh, NUG_DIM);
	draw_msg(RX, MY, CW - 8);
}

static void say(const char *s)
{
	strcpy(msg, s);
	draw_msg(RX, MY, CW - 8);
	nug_show();
}

static void chooser_click(int x, int y)
{
	if (in(x, y, RX + PW + 16, PY, PW, 37 + fh))
		say("Nugget uses the modem port itself.");
	else if (msg[0])
		say("");
}

/* ---- the Print window ---- */

#define DW	348
#define DH	150
#define CY	56		/* copies */
#define FX	(16 + 64)
#define FW	32
#define DMY	80
#define BY	(DH - 32)

static int doc = -1;		/* the page */
static char name[40];
static char copies[3] = "1";
static int fresh = 1;		/* (copies all selected: a digit takes its place) */
static int held = -1;		/* a button: 0 Print, 1 Cancel */
static int kid, from = -1, canceled;	/* print, while it runs; what it says */
static char said[100];		/* (the line of it so far) */

static int bx(int i) { return i ? DW - 16 - 2 * BW - 14 : DW - 16 - BW; }
static int can_print(void) { return doc >= 0 && !kid; }

static void draw_button(int i)
{
	static const char *const lab[2] = { "Print", "Cancel" };
	int x = bx(i), on = i == held;

	nug_fill(win, x, BY, x + BW, BY + BH, on ? NUG_BLACK : NUG_WHITE);
	nug_frame(win, x, BY, x + BW, BY + BH);
	if (!i) {
		nug_frame(win, x - 2, BY - 2, x + BW + 2, BY + BH + 2);
		nug_frame(win, x - 3, BY - 3, x + BW + 3, BY + BH + 3);
	}
	text(x + (BW - str_w(lab[i])) / 2, BY + (BH - fh) / 2, lab[i], on ? NUG_TEXT_WHITE : NUG_TEXT_BLACK);
	if (!i && !can_print())
		nug_fill(win, x + 1, BY + 1, x + BW - 1, BY + BH - 1, NUG_DIM);
}

static void draw_copies(void)
{
	int w = str_w(copies), sel = fresh && !kid;

	nug_fill(win, FX, CY - 3, FX + FW, CY + fh + 3, NUG_WHITE);
	nug_frame(win, FX, CY - 3, FX + FW, CY + fh + 3);
	if (sel)
		nug_fill(win, FX + 5, CY - 1, FX + 7 + w, CY + fh + 1, NUG_BLACK);
	text(FX + 6, CY, copies, sel ? NUG_TEXT_WHITE : NUG_TEXT_BLACK);
	if (!sel && !kid)
		nug_fill(win, FX + 6 + w, CY - 1, FX + 7 + w, CY + fh + 1, NUG_BLACK);
	if (kid)
		nug_fill(win, FX + 1, CY - 2, FX + FW - 1, CY + fh + 2, NUG_DIM);
}

static void draw_print(void)
{
	int n = strlen(name), x = 16;

	nug_fill(win, 0, 0, DW, DH, NUG_WHITE);
	text(x, 12, "Print \"", NUG_TEXT_BLACK);
	x += str_w("Print \"");
	if (x + nug_text_w(NUG_SYSTEM, name, n) + 8 > DW - 16) {	/* (a long name: its end left off) */
		while (n && x + nug_text_w(NUG_SYSTEM, name, n) + str_w("...\"") > DW - 16)
			n--;
		nug_text(win, x, 12, NUG_SYSTEM, NUG_TEXT_BLACK, name, n);
		text(x + nug_text_w(NUG_SYSTEM, name, n), 12, "...\"", NUG_TEXT_BLACK);
	} else {
		text(x, 12, name, NUG_TEXT_BLACK);
		text(x + str_w(name), 12, "\"", NUG_TEXT_BLACK);
	}
	text(16, 30, "ImageWriter, on the printer port", NUG_TEXT_BLACK);
	text(16, CY, "Copies:", NUG_TEXT_BLACK);
	draw_copies();
	draw_msg(16, DMY, DW - 16);
	draw_button(0);
	draw_button(1);
}

static void tell(const char *s)
{
	strncpy(msg, s, sizeof(msg) - 1);
	draw_msg(16, DMY, DW - 16);
}

static void start(void)
{
	const char *a[8];
	int p[2], n = 0;

	if (!can_print())
		return;
	if (!copies[0] || !strcmp(copies, "0") || !strcmp(copies, "00")) {
		strcpy(copies, "1");
		fresh = 1;
		draw_copies();
		tell("How many copies? 1 to 99.");
		nug_beep();
		return;
	}
	lseek(doc, 0, SEEK_SET);
	if (pipe(p) < 0) {
		tell("There isn't enough memory to print.");
		return;
	}
	a[n++] = "print";
	a[n++] = "-n";
	a[n++] = copies;
	a[n++] = "-";
	a[n] = NULL;
	canceled = said[0] = 0;
	kid = vfork();
	if (!kid) {
		dup2(doc, 0);
		dup2(p[1], 2);
		close(3);		/* (the desktop's pipes: not its) */
		close(4);
		close(p[0]);
		close(p[1]);
		execv("/bin/print", (char *const *)a);
		_exit(127);
	}
	close(p[1]);
	if (kid < 0) {
		close(p[0]);
		kid = 0;
		tell("There isn't enough memory to print.");
		return;
	}
	from = p[0];
	fcntl(from, F_SETFL, O_NONBLOCK);
	fcntl(from, F_SETFD, FD_CLOEXEC);
	tell("Printing...");
	draw_copies();
	draw_button(0);
}

/* a line of print's */
static void heard(char *s)
{
	if (!strncmp(s, "print: ", 7))
		s += 7;
	else if (!strcmp(s, "Printed") || !strcmp(s, "Stopped"))
		return;
	if (canceled)
		return;
	if (!strcmp(s, "its turn") || strstr(s, "going again")) {
		tell("Printing...");
		return;
	}
	if (*s >= 'a' && *s <= 'z')
		*s -= 32;
	if (s[0] && !strchr(".?!", s[strlen(s) - 1]) && strlen(s) < sizeof(said) - 2)
		strcat(s, ".");
	tell(s);
}

/* what print has said, and whether it's done: 1, all's printed (or it was
 * canceled): the window may go */
static int look(void)
{
	char b[80];
	int n, i, st, l = strlen(said), over = waitpid(kid, &st, WNOHANG) == kid;

	while ((n = read(from, b, sizeof(b))) > 0)
		for (i = 0; i < n; i++)
			if (b[i] == '\n') {
				said[l] = 0;
				heard(said);
				said[l = 0] = 0;
			} else if (l < (int)sizeof(said) - 3)
				said[l++] = b[i], said[l] = 0;
	if (!over)			/* (asked first: its last words are all in by then) */
		return 0;
	kid = 0;
	close(from);
	if (canceled || st == 0)
		return 1;
	if (!WIFEXITED(st) || WEXITSTATUS(st) == 127)
		tell("It couldn't start. There may not be enough memory.");
	else if (!strcmp(msg, "Printing..."))
		tell("It couldn't be printed.");
	draw_copies();
	draw_button(0);
	nug_beep();
	return 0;
}

/* Cancel: 1, the window may go now */
static int cancel(void)
{
	if (!kid)
		return 1;
	kill(kid, SIGTERM);
	tell(canceled++ ? "Stopping now..." : "Stopping at the end of what's been sent...");
	return 0;
}

static void copies_key(int c)
{
	int l = strlen(copies);

	if (kid)
		return;
	if (c >= '0' && c <= '9') {
		if (fresh)
			l = 0;
		if (l == 2) {
			nug_beep();
			return;
		}
		copies[l] = c;
		copies[l + 1] = 0;
	} else if (c == 8 || c == 127) {
		if (fresh)
			l = 1;
		copies[l ? l - 1 : 0] = 0;
	} else
		return;
	fresh = 0;
	draw_copies();
}

static int print_window(char *arg)
{
	struct nug_event e;
	char *t = strchr(arg, ' ');
	int i, r, shown = 0;

	if (t)
		*t++ = 0;
	strncpy(name, t && *t ? t : "Untitled", sizeof(name) - 1);
	doc = open(arg, O_RDONLY);
	if (doc < 0)
		strcpy(msg, "There's no room for the page: the RAM disk is full.");
	else
		fcntl(doc, F_SETFD, FD_CLOEXEC);
	if ((win = nug_window(DW, DH, NUG_REDRAWS | NUG_ASK_CLOSE, "Print")) < 0)
		return 1;
	while ((r = nug_event(&e, kid ? 400 : -1)) >= 0) {
		if (kid && look())
			return 0;
		if (!r)
			continue;
		switch (e.type) {
		case NUG_DOWN:
			for (i = 0; i < 2; i++)
				if (in(e.x, e.y, bx(i), BY, BW, BH) && (i || can_print())) {
					held = i;
					draw_button(i);
				}
			if (in(e.x, e.y, FX, CY - 3, FW, fh + 6) && !kid) {
				fresh = e.clicks > 1;
				draw_copies();
			}
			break;
		case NUG_UP:
			if ((i = held) < 0)
				break;
			held = -1;
			draw_button(i);
			if (!in(e.x, e.y, bx(i), BY, BW, BH))
				break;
			if (!i)
				start();
			else if (cancel())
				return 0;
			break;
		case NUG_KEY:
			for (i = 0; i < e.n; i++) {
				int c = (unsigned char)e.key[i];

				if (c == 033 && i + 2 < e.n && e.key[i + 1] == '[')
					i += 2;		/* (an arrow) */
				else if (c == '\r' || c == '\n')
					start();
				else if (c == 033 || c == 'W' - '@' || c == 'Q' - '@' || e.key[i] == '.' - '@') {
					if (cancel())
						return 0;
				} else
					copies_key(c);
			}
			break;
		case NUG_EXPOSE:	/* (only what's in the part to draw is sent) */
			if (!shown++)
				unlink(arg);	/* (till now the desktop may try again) */
			nug_clip(win, e.x, e.y, e.x1, e.y1);
			draw_print();
			nug_clip_off();
			break;
		case NUG_CLOSED:
			if (!shown)
				return 1;	/* (no room for the window) */
			if (e.x != 1 || cancel())
				return 0;
			break;
		}
	}
	return 0;
}

int main(int argc, char **argv)
{
	struct nug_event e;
	int i;

	if (nug_init() < 0)
		return 1;
	/* (the application menu's About) */
	nug_about("Chooser\n"
		  "The printer, and printing.\n"
		  "Part of Nugget Linux.");
	fh = nug_font_h(NUG_SYSTEM);
	if (argc > 1)
		return print_window(argv[1]);
	if ((win = nug_window(CW, CH, NUG_REDRAWS, "Chooser")) < 0)
		return 1;
	while (nug_event(&e, -1) >= 0)
		switch (e.type) {
		case NUG_DOWN:
			chooser_click(e.x, e.y);
			break;
		case NUG_KEY:
			for (i = 0; i < e.n; i++)
				if (e.key[i] == 'W' - '@' || e.key[i] == 'Q' - '@')
					return 0;
			break;
		case NUG_EXPOSE:
			nug_clip(win, e.x, e.y, e.x1, e.y1);
			draw_chooser();
			nug_clip_off();
			break;
		case NUG_CLOSED:
			return 0;
		}
	return 0;
}
