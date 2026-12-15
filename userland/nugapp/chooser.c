/*
 * Chooser: the printer, and the Print window, as an app of their own
 * (nugapp.h).
 *
 * Opened (the triangle menu's "Chooser..."), the Chooser: the kinds of
 * printer at the left. An ImageWriter: at the right, the Mac's port it's
 * plugged into, and how it says it's full, as its switches are set:
 * "Hardware", the ready line, how it's sold; or XON/XOFF. The modem port
 * is shown, dimmed: it's the kernel's console, with a shell on it, so a
 * printer there would print its messages. AirPrint: the printers on the
 * network, as /bin/print finds them (its -l); one it can't find, by its
 * address. A choice holds at once: it's in /tmp/.printer, and on the apps
 * disk (NugPrefs:Printer) for the next start.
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
#include <stdio.h>		/* (rename) */
#include <unistd.h>
#include <sys/wait.h>
#include "nugapp.h"
#include "chooserart.h"

#define PREFS	"/tmp/.printer"

#define BW	76		/* buttons */
#define BH	20

static int win, fh;
static int xon;			/* the ImageWriter's handshake: XON/XOFF, not its ready line */
static int air;			/* the kind: one on the network */
static char who[64], at[92];	/* which, and where it was found ("10.0.1.2:631/ipp/print") */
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

/* ---- what's chosen ---- */

static char ans[100];

static void got(const char *line, void *ctx)
{
	(void)ctx;
	strncpy(ans, line, sizeof(ans) - 1);
}

static int ask(const char *req)
{
	ans[0] = 0;
	return nug_disk(req, got, NULL) >= 0 && !strncmp(ans + 1, "\tok", 3);
}

/* "@0" and the apps disk's name, at p: 0 if there's none */
static int disk_at(char *p)
{
	char *n;

	if (!ask("n\t@0") || !(n = strchr(ans + 2, '\t')) || strlen(n) > 32)
		return 0;
	strcpy(p, "@0");
	strcat(p, n + 1);
	return 1;
}

/* KEY's line of b, at s */
static void pref(const char *b, const char *key, char *s, int cap)
{
	const char *p = strstr(b, key);
	int n;

	s[0] = 0;
	if (!p)
		return;
	p += strlen(key);
	n = strcspn(p, "\n");
	if (n < cap) {
		memcpy(s, p, n);
		s[n] = 0;
	}
}

static int prefs_read(void)
{
	char b[300];
	int fd = open(PREFS, O_RDONLY), n;

	if (fd < 0)
		return 0;
	n = read(fd, b, sizeof(b) - 1);
	close(fd);
	b[n > 0 ? n : 0] = 0;
	xon = strstr(b, "handshake=xon") != NULL;
	pref(b, "\nname=", who, sizeof(who));
	pref(b, "\naddress=", at, sizeof(at));
	air = !strncmp(b, "printer=airprint\n", 17) && who[0] && at[0];
	return n > 0;
}

static void prefs_load(void)
{
	char req[100] = "c\t";

	if (prefs_read() || !disk_at(req + 2))
		return;
	strcat(req, ":NugPrefs:Printer\t" PREFS);
	if (ask(req))
		prefs_read();
	else
		unlink(PREFS);		/* (none kept: as a printer's sold) */
}

/* 1; 0, not on the disk; -1, not at all */
static int prefs_save(void)
{
	char f[300], disk[60], req[100];
	int fd, n, ok;

	strcpy(f, air ? "printer=airprint\n" : "printer=imagewriter\n");
	strcat(strcat(f, "port=printer\nhandshake="), xon ? "xon\n" : "hardware\n");
	if (who[0]) {			/* (kept, the other kind chosen too) */
		strcat(strcat(strcat(f, "name="), who), "\n");
		strcat(strcat(strcat(f, "address="), at), "\n");
	}
	n = strlen(f);
	fd = open(PREFS ".new", O_WRONLY | O_CREAT | O_TRUNC, 0644);
	ok = fd >= 0 && write(fd, f, n) == n;
	if (fd >= 0)
		close(fd);
	if (!ok || rename(PREFS ".new", PREFS) < 0) {
		unlink(PREFS ".new");
		return -1;
	}
	if (!disk_at(disk))
		return 0;
	/* (in order: the folder, made if it isn't there; the old one out; the
	 * new in; written out) */
	strcat(disk, ":NugPrefs");
	strcat(strcpy(req, "k\t"), disk);
	nug_disk(req, NULL, NULL);
	strcat(disk, ":Printer");
	strcat(strcpy(req, "x\t"), disk);
	nug_disk(req, NULL, NULL);
	strcat(strcpy(req, "c\t" PREFS "\t"), disk);
	ok = ask(req);
	nug_disk("f\t@0", NULL, NULL);
	return ok;
}

/* ---- /bin/print, while it runs ---- */

static int kid, from = -1;	/* it; what it says */
static char said[160];		/* (the line of it so far) */

/* a's, with the page in on its stdin (-1: none): 0, or -1 no memory */
static int spawn(const char *const *a, int in)
{
	int p[2];

	if (pipe(p) < 0)
		return -1;
	said[0] = 0;
	kid = vfork();
	if (!kid) {
		if (in >= 0)
			dup2(in, 0);
		else
			dup2(p[1], 1);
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
		return -1;
	}
	from = p[0];
	fcntl(from, F_SETFL, O_NONBLOCK);
	fcntl(from, F_SETFD, FD_CLOEXEC);
	return 0;
}

/* each line it's said since, to heard; 1 once it's done (how in *st) */
static int listen_(void (*heard)(char *), int *st)
{
	char b[80];
	int n, i, l = strlen(said), over = waitpid(kid, st, WNOHANG) == kid;

	while ((n = read(from, b, sizeof(b))) > 0)
		for (i = 0; i < n; i++)
			if (b[i] == '\n') {
				said[l] = 0;
				heard(said);
				said[l = 0] = 0;
			} else if (l < (int)sizeof(said) - 3)
				said[l++] = b[i], said[l] = 0;
	if (over) {			/* (asked first: its last words are all in by then) */
		kid = 0;
		close(from);
	}
	return over;
}

/* a line of its, as ours to show */
static char *sentence(char *s)
{
	if (!strncmp(s, "print: ", 7))
		s += 7;
	if (*s >= 'a' && *s <= 'z')
		*s -= 32;
	if (s[0] && !strchr(".?!)", s[strlen(s) - 1]) && strlen(s) < sizeof(msg) - 2)
		strcat(s, ".");
	return s;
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
#define HY	102		/* the handshake */
#define MY	(CH - 12 - 2 * fh)
#define KY(i)	(LY + 12 + 64 * (i))	/* the kinds */
#define VIS	5		/* the printers found: so many of them in sight */
#define TY	(LY + fh + 4)
#define TH	(VIS * fh + 2)
#define SBW	16		/* their scroll bar */
#define TX1	(CW - 12)
#define AY	(TY + TH + 5)	/* the address */
#define AX	(RX + 66)

static const unsigned short ring[11] = { 0x1F00, 0x6080, 0x4040, 0x8020, 0x8020, 0x8020, 0x8020,
					 0x8020, 0x4040, 0x6080, 0x1F00 };
static const unsigned short dot[11] = { 0, 0, 0x0E00, 0x1F00, 0x3F80, 0x3F80, 0x3F80, 0x1F00, 0x0E00, 0, 0 };

/* an icon and its name under it, centered in w from x; chosen: inverted */
static void pick(int x, int y, int w, const unsigned short *icon, const char *name, int chosen)
{
	int ix = x + (w - 32) / 2, tw = str_w(name), tx = x + (w - tw) / 2;

	nug_fill(win, ix - 2, y - 2, ix + 34, y + 34, chosen ? NUG_BLACK : NUG_WHITE);
	nug_bits(win, ix, y, 32, 32, icon, chosen ? NUG_CLEAR : NUG_OR);
	nug_fill(win, tx - 3, y + 37, tx + tw + 3, y + 37 + fh, chosen ? NUG_BLACK : NUG_WHITE);
	text(tx, y + 37, name, chosen ? NUG_TEXT_WHITE : NUG_TEXT_BLACK);
}

static int hand_x(void) { return RX + str_w("Handshake:") + 12; }

static void draw_hand(void)
{
	static const char *const name[2] = { "Hardware", "XON/XOFF" };
	int i, x = hand_x();

	for (i = 0; i < 2; i++) {
		int y = HY + i * (fh + 2);

		nug_fill(win, x, y, x + 12, y + 12, NUG_WHITE);
		nug_bits(win, x, y + 1, 11, 11, ring, NUG_OR);
		if (i == xon)
			nug_bits(win, x, y + 1, 11, 11, dot, NUG_OR);
		text(x + 16, y, name[i], NUG_TEXT_BLACK);
	}
}

static struct { char name[64], at[92]; } pr[12];	/* the printers found */
static int npr, top, show;	/* show: the kind shown, AirPrint's (chosen once a printer is) */
static char addr[24];		/* typed */

static void draw_kinds(void)
{
	pick(LX, KY(0), LW, imagewriter, "ImageWriter", !show);
	pick(LX, KY(1), LW, airprint, "AirPrint", show);
}

static void draw_list(void)
{
	int i, x = TX1 - SBW, y1 = TY + TH, t;

	for (i = 0; i < VIS; i++) {
		int y = TY + 1 + i * fh, on, n;
		const char *s;

		nug_fill(win, RX + 1, y, x, y + fh, NUG_WHITE);
		if (top + i >= npr)
			continue;
		s = pr[top + i].name;
		on = air && !strcmp(s, who);
		if (on)
			nug_fill(win, RX + 1, y, x, y + fh, NUG_BLACK);
		for (n = strlen(s); n && nug_text_w(NUG_SYSTEM, s, n) > x - RX - 8; n--)
			;
		nug_text(win, RX + 5, y, NUG_SYSTEM, on ? NUG_TEXT_WHITE : NUG_TEXT_BLACK, s, n);
	}
	nug_fill(win, x + 1, TY + SBW, TX1 - 1, y1 - SBW, npr > VIS ? NUG_GRAY : NUG_WHITE);
	if (npr > VIS) {
		t = TY + SBW + (y1 - TY - 3 * SBW) * top / (npr - VIS);
		nug_fill(win, x, t, TX1, t + SBW, NUG_WHITE);
		nug_frame(win, x, t, TX1, t + SBW);
	}
}

static void draw_addr(void)
{
	int n = strlen(addr), w;
	const char *s = addr;

	while (nug_text_w(NUG_SYSTEM, s, n) > TX1 - AX - 10)	/* (its end, where it's typed) */
		s++, n--;
	w = nug_text_w(NUG_SYSTEM, s, n);
	nug_fill(win, AX, AY, TX1, AY + fh + 5, NUG_WHITE);
	nug_frame(win, AX, AY, TX1, AY + fh + 5);
	nug_text(win, AX + 5, AY + 3, NUG_SYSTEM, NUG_TEXT_BLACK, s, n);
	nug_fill(win, AX + 5 + w, AY + 2, AX + 6 + w, AY + fh + 3, NUG_BLACK);
}

static void draw_air(void)
{
	int i, x = TX1 - SBW;

	text(RX, LY, "Select a printer:", NUG_TEXT_BLACK);
	nug_frame(win, RX, TY, x + 1, TY + TH);
	nug_frame(win, x, TY, TX1, TY + TH);
	nug_fill(win, x, TY + SBW - 1, TX1, TY + SBW, NUG_BLACK);
	nug_fill(win, x, TY + TH - SBW, TX1, TY + TH - SBW + 1, NUG_BLACK);
	for (i = 0; i < 5; i++) {
		nug_fill(win, x + 7 - i, TY + 5 + i, x + 8 + i, TY + 6 + i, NUG_BLACK);
		nug_fill(win, x + 7 - i, TY + TH - 6 - i, x + 8 + i, TY + TH - 5 - i, NUG_BLACK);
	}
	draw_list();
	text(RX, AY + 3, "Address:", NUG_TEXT_BLACK);
	draw_addr();
}

static void draw_chooser(void)
{
	nug_fill(win, 0, 0, CW, CH, NUG_WHITE);
	nug_frame(win, LX, LY, LX + LW, LY + LH);
	draw_kinds();
	draw_msg(RX, MY, CW - 8);
	if (show) {
		draw_air();
		return;
	}
	text(RX, LY, "Select a printer port:", NUG_TEXT_BLACK);
	pick(RX, PY, PW, printer_port, "Printer", 1);
	pick(RX + PW + 16, PY, PW, modem_port, "Modem", 0);
	nug_fill(win, RX + PW + 16, PY - 2, RX + 2 * PW + 16, PY + 37 + fh, NUG_DIM);
	text(RX, HY, "Handshake:", NUG_TEXT_BLACK);
	draw_hand();
}

static void say(const char *s)
{
	strncpy(msg, s, sizeof(msg) - 1);
	draw_msg(RX, MY, CW - 8);
	nug_show();
}

/* what's chosen, kept: 0 if it couldn't be (to put back as it was) */
static int keep(void)
{
	int r = prefs_save();

	say(r > 0 ? "" : r ? "It couldn't be changed: the RAM disk is full." :
	    "Not kept on the disk: it holds until you restart.");
	return r >= 0;
}

static void set_hand(int x)
{
	if (x == xon)
		return;
	xon = x;
	draw_hand();
	if (!keep()) {
		xon = !x;
		draw_hand();
	}
}

/* a printer of the list's chosen (in sight) */
static void set_printer(int i)
{
	char name[sizeof(who)], was[sizeof(at)];
	int a = air;

	if (i < 0 || i >= npr)
		return;
	if (i < top)
		top = i;
	if (i >= top + VIS)
		top = i - VIS + 1;
	if (a && !strcmp(who, pr[i].name) && !strcmp(at, pr[i].at)) {
		draw_list();
		return;
	}
	strcpy(name, who);
	strcpy(was, at);
	strcpy(who, pr[i].name);
	strcpy(at, pr[i].at);
	air = 1;
	draw_list();
	if (!keep()) {
		strcpy(who, name);
		strcpy(at, was);
		air = a;
		draw_list();
	}
}

static int chosen(void)
{
	int i;

	for (i = npr; i-- && strcmp(pr[i].name, who); )
		;
	return air ? i : -1;
}

/* ---- the printers on the network ---- */

static int asked, nfound;	/* (by an address); how many answered, this time */

static int add(const char *name, const char *where)	/* its place in the list, or -1 */
{
	int i;

	for (i = 0; i < npr && strcmp(pr[i].name, name); i++)
		;
	if (i == 12 || strlen(name) >= sizeof(pr[0].name) || strlen(where) >= sizeof(pr[0].at))
		return -1;
	if (i == npr)
		npr++;
	strcpy(pr[i].name, name);
	strcpy(pr[i].at, where);
	return i;
}

static void found(char *s)
{
	char *t = strchr(s, '\t');
	int i;

	if (!t) {
		s = sentence(s);
		say(strncmp(s, "No printers", 11) ? s : "No printers answered. If you know its address, type it.");
		return;
	}
	*t++ = 0;
	i = add(s, t);
	if (i < 0)
		return;
	if (!nfound++)
		say("");
	if (asked && nfound == 1)	/* (typed: the first there is the one meant) */
		set_printer(i);
	else if (i == chosen() && strcmp(pr[i].at, at))
		set_printer(i);		/* (it's moved) */
	else
		draw_list();
	nug_show();
}

static void hush(void)		/* what's being looked for, not any more */
{
	if (!kid)
		return;
	kill(kid, SIGKILL);
	waitpid(kid, NULL, 0);
	close(from);
	kid = 0;
}

static void look_for(const char *where)
{
	const char *a[4] = { "print", "-l", where, NULL };

	hush();
	asked = where != NULL;
	nfound = 0;
	say(spawn(a, -1) < 0 ? "There isn't enough memory to look." :
	    where ? "Looking there..." : "Looking for printers...");
}

static void looked(void)
{
	int st;

	if (!listen_(found, &st))
		return;
	if (!WIFEXITED(st) || WEXITSTATUS(st) == 127)
		say("It couldn't look. There may not be enough memory.");
}

static void set_kind(int k)
{
	int chg;

	if (k == show)
		return;
	show = k;
	hush();
	msg[0] = 0;
	nug_fill(win, RX, 0, CW, CH, NUG_WHITE);
	if (k && who[0])		/* (the last one, on or not) */
		add(who, at);
	chg = air != k && (!k || who[0]);
	if (chg)
		air = k;
	draw_chooser();
	nug_show();			/* (the disk takes a moment) */
	if (chg && !keep()) {
		air = !k;
		if (k)
			draw_list();
	}
	if (k)
		look_for(NULL);
}

static void air_click(int x, int y)
{
	int n = npr > VIS ? npr - VIS : 0, was = top;

	if (in(x, y, RX, TY + 1, TX1 - SBW - RX, VIS * fh))
		set_printer(top + (y - TY - 1) / fh);
	else if (in(x, y, TX1 - SBW, TY, SBW, TH)) {
		top += y < TY + SBW ? -1 : y >= TY + TH - SBW ? 1 : y < TY + TH / 2 ? -VIS : VIS;
		top = top < 0 ? 0 : top > n ? n : top;
		if (top != was)
			draw_list();
	}
}

/* a key, AirPrint's side shown: the address typed; an arrow, the list's */
static void air_key(const char *k, int n)
{
	int i, l = strlen(addr);

	for (i = 0; i < n; i++)
		if (k[i] == 033 && i + 2 < n && k[i + 1] == '[') {
			if (k[i + 2] == 'A' || k[i + 2] == 'B')
				set_printer(chosen() < 0 ? 0 : chosen() + (k[i + 2] == 'A' ? -1 : 1));
			i += 2;
		} else if (k[i] == '\r' || k[i] == '\n')
			look_for(l ? addr : NULL);
		else if (k[i] == 8 || k[i] == 127)
			addr[l ? --l : 0] = 0;
		else if (k[i] > ' ' && k[i] < 127 && l < (int)sizeof(addr) - 1)
			addr[l++] = k[i], addr[l] = 0;
	draw_addr();
}

static void chooser_click(int x, int y)
{
	int i;

	for (i = 0; i < 2; i++)
		if (in(x, y, LX + 8, KY(i) - 2, LW - 16, 39 + fh)) {
			set_kind(i);
			return;
		}
	if (show) {
		air_click(x, y);
		return;
	}
	if (in(x, y, RX + PW + 16, PY, PW, 37 + fh)) {
		say("Nugget uses the modem port itself.");
		return;
	}
	if (msg[0])
		say("");
	for (i = 0; i < 2; i++)
		if (in(x, y, hand_x(), HY + i * (fh + 2), 16 + 76, fh + 2))
			set_hand(i);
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
static int canceled;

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

static void draw_where(void)	/* the printer */
{
	static const char net[] = ", on the network";
	int n = strlen(who), w;

	nug_fill(win, 16, 30, DW, 30 + fh, NUG_WHITE);
	if (!air) {
		text(16, 30, "ImageWriter, on the printer port", NUG_TEXT_BLACK);
		return;
	}
	while ((w = nug_text_w(NUG_SYSTEM, who, n)) > DW - 32 - str_w(net))
		n--;
	nug_text(win, 16, 30, NUG_SYSTEM, NUG_TEXT_BLACK, who, n);
	text(16 + w, 30, net, NUG_TEXT_BLACK);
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
	draw_where();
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
	const char *a[10];
	int n = 0;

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
	prefs_read();			/* (chosen meanwhile, in the Chooser) */
	draw_where();
	lseek(doc, 0, SEEK_SET);
	a[n++] = "print";
	a[n++] = "-n";
	a[n++] = copies;
	if (air) {
		a[n++] = "-a";
		a[n++] = at;
		a[n++] = "-p";		/* (looked for, if it isn't there any more) */
		a[n++] = who;
	} else if (xon)
		a[n++] = "-x";
	a[n++] = "-";
	a[n] = NULL;
	canceled = 0;
	if (spawn(a, doc) < 0) {
		tell("There isn't enough memory to print.");
		return;
	}
	tell("Printing...");
	draw_copies();
	draw_button(0);
}

/* a line of print's */
static void heard(char *s)
{
	if (canceled || !strcmp(s, "Printed") || !strcmp(s, "Sent") || !strcmp(s, "Stopped"))
		return;
	tell(strstr(s, "its turn") || strstr(s, "going again") ? "Printing..." : sentence(s));
}

/* what print has said, and whether it's done: 1, all's printed (or it was
 * canceled): the window may go */
static int look(void)
{
	int st;

	if (!listen_(heard, &st))
		return 0;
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
	tell(canceled++ || air ? "Stopping now..." : "Stopping at the end of what's been sent...");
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
	prefs_load();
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
	prefs_load();
	if ((show = air))
		add(who, at);
	while ((i = nug_event(&e, kid ? 400 : -1)) >= 0) {
		if (kid)
			looked();
		if (!i)
			continue;
		switch (e.type) {
		case NUG_DOWN:
			chooser_click(e.x, e.y);
			break;
		case NUG_KEY:
			for (i = 0; i < e.n; i++)
				if (e.key[i] == 'W' - '@' || e.key[i] == 'Q' - '@') {
					hush();
					return 0;
				}
			if (show)
				air_key(e.key, e.n);
			break;
		case NUG_EXPOSE:
			nug_clip(win, e.x, e.y, e.x1, e.y1);
			draw_chooser();
			nug_clip_off();
			if (show && !asked && !nfound && !kid && !msg[0])
				look_for(NULL);		/* (opened with it: once it's drawn) */
			break;
		case NUG_CLOSED:
			hush();
			return 0;
		}
	}
	return 0;
}
