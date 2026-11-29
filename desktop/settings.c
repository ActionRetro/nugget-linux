/*
 * Settings (the triangle menu): the date and time, and a way to the
 * network settings (Network...).
 *
 * The date and time follow the clock until one of their parts is changed:
 * click a part (it's inverted), then the arrows beside them, the Up and
 * Down keys, or digits; Tab (or Left, Right) goes from part to part. Set
 * Clock sets the system time and the Plus's clock chip (the kernel's
 * /proc/macplus_rtc), which keeps it while the Mac is off. Like Mac OS,
 * the chip keeps local time, and so does Nugget Linux (no time zones).
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>
#include <fcntl.h>
#include <sys/wait.h>
#include "nano-X.h"

#define W	264
#define H	140
#define ROW1	16		/* the date */
#define ROW2	42		/* the time */
#define PX	66		/* the parts' left */
#define AX	(W - 34)	/* the arrows */
#define BTN_W	96
#define BTN_H	20
#define BTN_Y	(H - 30)

enum { P_MON, P_DAY, P_YEAR, P_HOUR, P_MIN, P_AMPM, NP };
enum { B_NET, B_SET, NB, A_UP = NB, A_DOWN };
static const int bx[NB] = { 12, W - 12 - BTN_W };
static const char *const blab[NB] = { "Network...", "Set Clock" };

static GR_WINDOW_ID win;
static GR_GC_ID gc;
static int fh = 13;
static unsigned char cw[256];
static struct tm t;		/* what's shown */
static int sel = -1, edited, held = -1, typed;
static char msg[64];
static int px[NP], pw[NP];	/* where the parts are */

static int tw(const char *s)
{
	int w = 0;

	while (*s)
		w += cw[(unsigned char)*s++];
	return w;
}

static void text(int x, int y, const char *s)
{
	GrText(win, gc, x, y, (void *)s, strlen(s), GR_TFASCII | GR_TFTOP);
}

static void fill(int x, int y, int w, int h, GR_COLOR c)
{
	GrSetGCForeground(gc, c);
	GrFillRect(win, gc, x, y, w, h);
	GrSetGCForeground(gc, BLACK);
}

static void part(int i, char *s)
{
	int h = t.tm_hour % 12;

	switch (i) {
	case P_MON: sprintf(s, "%d", t.tm_mon + 1); break;
	case P_DAY: sprintf(s, "%d", t.tm_mday); break;
	case P_YEAR: sprintf(s, "%d", t.tm_year + 1900); break;
	case P_HOUR: sprintf(s, "%d", h ? h : 12); break;
	case P_MIN: sprintf(s, "%02d", t.tm_min); break;
	default: strcpy(s, t.tm_hour < 12 ? "AM" : "PM");
	}
}

/* a row of parts, with what's between them: "4 / 28 / 2026" */
static void draw_row(int y, int first, int last, const char *sep)
{
	char s[8];
	int x = PX, i;

	fill(PX - 4, y - 2, AX - PX - 4, fh + 4, WHITE);
	for (i = first; i <= last; i++) {
		part(i, s);
		px[i] = x - 2;
		pw[i] = tw(s) + 4;
		if (i == sel)
			fill(px[i], y - 1, pw[i], fh + 2, BLACK);
		if (i == sel)
			GrSetGCForeground(gc, WHITE);
		text(x, y, s);
		GrSetGCForeground(gc, BLACK);
		x += tw(s) + 2;
		if (i < last) {
			const char *p = i == P_MIN ? " " : sep;

			text(x + 2, y, p);
			x += tw(p) + 6;
		}
	}
}

/* the arrows: one up, one down, beside both rows */
static void draw_arrows(void)
{
	int i, y, up;

	for (up = 1; up >= 0; up--) {
		int by = up ? ROW1 - 4 : ROW1 + 19, on = held == (up ? A_UP : A_DOWN);

		fill(AX, by, 20, 21, on ? BLACK : WHITE);
		GrRect(win, gc, AX, by, 20, 21);
		if (on)
			GrSetGCForeground(gc, WHITE);
		for (i = 0; i < 5; i++) {
			y = up ? by + 7 + i : by + 13 - i;
			GrLine(win, gc, AX + 10 - i, y, AX + 10 + i, y);
		}
		GrSetGCForeground(gc, BLACK);
	}
}

static void draw_button(int i)
{
	int x = bx[i];

	fill(x, BTN_Y, BTN_W, BTN_H, i == held ? BLACK : WHITE);
	GrRect(win, gc, x, BTN_Y, BTN_W, BTN_H);
	if (i == B_SET) {	/* the default: a heavier box */
		GrRect(win, gc, x - 2, BTN_Y - 2, BTN_W + 4, BTN_H + 4);
		GrRect(win, gc, x - 3, BTN_Y - 3, BTN_W + 6, BTN_H + 6);
	}
	if (i == held)
		GrSetGCForeground(gc, WHITE);
	text(x + (BTN_W - tw(blab[i])) / 2, BTN_Y + (BTN_H - fh) / 2, blab[i]);
	GrSetGCForeground(gc, BLACK);
}

static void draw_msg(void)
{
	fill(12, 74, W - 24, fh + 2, WHITE);
	text(12, 74, msg);
}

static void draw_all(void)
{
	int i;

	text(12, ROW1, "Date:");
	text(12, ROW2, "Time:");
	draw_row(ROW1, P_MON, P_YEAR, "/");
	draw_row(ROW2, P_HOUR, P_AMPM, ":");
	draw_arrows();
	draw_msg();
	for (i = 0; i < NB; i++)
		draw_button(i);
}

/* (gmtime, and secs_of below, not localtime and mktime: there are no time
 * zones here, and those bring their code into nxapps) */
static void now(void)
{
	time_t s = time(NULL);

	t = *gmtime(&s);
}

/* the seconds since 1970 of a date and time (days from the civil date) */
static long secs_of(const struct tm *c)
{
	long y = c->tm_year + 1900, m = c->tm_mon + 1, era, yoe, doy, doe;

	y -= m <= 2;
	era = y / 400;
	yoe = y - era * 400;
	doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + c->tm_mday - 1;
	doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
	return ((era * 146097 + doe - 719468) * 24 + c->tm_hour) * 3600L + c->tm_min * 60L;
}

/* the selected part up (+1) or down (-1) */
static void step(int d)
{
	static const int mdays[12] = { 31, 29, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31 };

	if (sel < 0)
		sel = P_HOUR;
	switch (sel) {
	case P_MON: t.tm_mon = (t.tm_mon + 12 + d) % 12; break;
	case P_DAY: t.tm_mday = (t.tm_mday - 1 + mdays[t.tm_mon] + d) % mdays[t.tm_mon] + 1; break;
	case P_YEAR: t.tm_year += d; if (t.tm_year < 70) t.tm_year = 70; break;
	case P_HOUR: t.tm_hour = (t.tm_hour / 12) * 12 + (t.tm_hour % 12 + 12 + d) % 12; break;
	case P_MIN: t.tm_min = (t.tm_min + 60 + d) % 60; break;
	default: t.tm_hour = (t.tm_hour + 12) % 24;
	}
	if (t.tm_mday > mdays[t.tm_mon])
		t.tm_mday = mdays[t.tm_mon];
	edited = 1;
	typed = 0;
	msg[0] = 0;
}

/* a digit typed into the selected part: the second makes two digits */
static void digit(int c)
{
	int v, *p = NULL, lo = 0, hi = 0;

	if (sel < 0 || sel == P_AMPM)
		return;
	switch (sel) {
	case P_MON: v = t.tm_mon + 1; lo = 1; hi = 12; break;
	case P_DAY: v = t.tm_mday; p = &t.tm_mday; lo = 1; hi = 31; break;
	case P_YEAR: v = t.tm_year + 1900; lo = 1970; hi = 2100; break;
	case P_HOUR: v = t.tm_hour % 12 ? t.tm_hour % 12 : 12; lo = 1; hi = 12; break;
	default: v = t.tm_min; p = &t.tm_min; lo = 0; hi = 59;
	}
	v = typed ? (sel == P_YEAR ? (v * 10 + c) % 10000 : (v % 10) * 10 + c) : c;
	typed = 1;
	if (sel == P_YEAR && v < 1000)	/* (still being typed) */
		v = v;
	else if (v < lo || v > hi)
		v = c >= lo ? c : lo;
	switch (sel) {
	case P_MON: t.tm_mon = v - 1; break;
	case P_YEAR: if (v >= lo) t.tm_year = v - 1900; break;
	case P_HOUR: t.tm_hour = (t.tm_hour >= 12 ? 12 : 0) + v % 12; break;
	default: *p = v;
	}
	edited = 1;
	msg[0] = 0;
}

static void set_clock(void)
{
	char s[16];
	int fd, n;

	n = snprintf(s, sizeof(s), "%ld\n", secs_of(&t));
	fd = open("/proc/macplus_rtc", O_WRONLY);
	if (fd < 0 || write(fd, s, n) != n)
		snprintf(msg, sizeof(msg), "The clock couldn't be set.");
	else {
		snprintf(msg, sizeof(msg), "The clock is set.");
		edited = 0;
		sel = -1;
	}
	if (fd >= 0)
		close(fd);
}

static void open_network(void)
{
	pid_t p = vfork();

	if (p == 0) {
		execl("/bin/network", "network", (char *)NULL);
		_exit(127);
	}
}

static int in(int x, int y, int bx_, int by, int bw, int bh)
{
	return x >= bx_ && x < bx_ + bw && y >= by && y < by + bh;
}

static void click(int x, int y)
{
	int i;

	for (i = 0; i < NB; i++)
		if (in(x, y, bx[i], BTN_Y, BTN_W, BTN_H))
			held = i;
	if (in(x, y, AX, ROW1 - 4, 20, 21))
		held = A_UP;
	else if (in(x, y, AX, ROW1 + 19, 20, 21))
		held = A_DOWN;
	if (held >= 0) {	/* inverted till let go (release) */
		draw_all();
		return;
	}
	for (i = 0; i < NP; i++)
		if (in(x, y, px[i], i < P_HOUR ? ROW1 - 1 : ROW2 - 1, pw[i], fh + 2)) {
			sel = i;
			typed = 0;
			if (!edited)
				edited = 1;	/* (stop following the clock) */
		}
	draw_all();
}

static void release(int x, int y)
{
	int b = held;

	if (b < 0)
		return;
	held = -1;
	if (b == A_UP && in(x, y, AX, ROW1 - 4, 20, 21))
		step(1);
	else if (b == A_DOWN && in(x, y, AX, ROW1 + 19, 20, 21))
		step(-1);
	else if (b < NB && in(x, y, bx[b], BTN_Y, BTN_W, BTN_H)) {
		if (b == B_SET)
			set_clock();
		else
			open_network();
	}
	draw_all();
}

static void key(GR_EVENT_KEYSTROKE *k)
{
	int ch = k->ch;

	if ((k->modifiers & MWKMOD_CTRL) && (ch == 'w' || ch == 'q')) {
		GrClose();
		exit(0);
	}
	if (ch == '\r' || ch == '\n')
		set_clock();
	else if (ch == '\t' || ch == MWKEY_RIGHT)
		sel = (sel + 1) % NP, typed = 0;
	else if (ch == MWKEY_LEFT)
		sel = (sel + NP - 1) % NP, typed = 0;
	else if (ch == MWKEY_UP)
		step(1);
	else if (ch == MWKEY_DOWN)
		step(-1);
	else if (ch == 'a' || ch == 'A' || ch == 'p' || ch == 'P') {
		if ((ch | 0x20) == 'a' ? t.tm_hour >= 12 : t.tm_hour < 12)
			t.tm_hour = (t.tm_hour + 12) % 24;
		edited = 1;
	} else if (ch >= '0' && ch <= '9')
		digit(ch - '0');
	else
		return;
	draw_all();
}

int main(void)
{
	GR_EVENT ev;
	GR_FONT_INFO fi;
	GR_FONT_ID font;
	int i;

	if (GrOpen() < 0)
		return 1;
	font = GrCreateFontEx(GR_FONT_SYSTEM_VAR, 0, 0, NULL);
	GrGetFontInfo(font, &fi);
	fh = fi.height;
	for (i = 0; i < 256; i++)
		cw[i] = fi.fixed ? fi.maxwidth : fi.widths[i];
	gc = GrNewGC();
	GrSetGCFont(gc, font);
	GrSetGCForeground(gc, BLACK);
	GrSetGCBackground(gc, WHITE);
	GrSetGCUseBackground(gc, GR_FALSE);
	now();
	win = GrNewWindowEx(GR_WM_PROPS_APPWINDOW | GR_WM_PROPS_NORESIZE, "Settings",
			    GR_ROOT_WINDOW_ID, -1, -1, W, H, WHITE);
	GrSelectEvents(win, GR_EVENT_MASK_EXPOSURE | GR_EVENT_MASK_BUTTON_DOWN |
		       GR_EVENT_MASK_BUTTON_UP | GR_EVENT_MASK_KEY_DOWN | GR_EVENT_MASK_CLOSE_REQ);
	GrMapWindow(win);
	GrSetFocus(win);
	for (;;) {
		/* (the reaped Network: it's ours, a child) */
		while (waitpid(-1, NULL, WNOHANG) > 0)
			;
		GrGetNextEventTimeout(&ev, 5000);
		switch (ev.type) {
		case GR_EVENT_TYPE_TIMEOUT:	/* following the clock */
			if (!edited) {
				int m = t.tm_min;

				now();
				if (t.tm_min != m)
					draw_all();
			}
			break;
		case GR_EVENT_TYPE_EXPOSURE:
			draw_all();
			break;
		case GR_EVENT_TYPE_BUTTON_DOWN:
			click(ev.button.x, ev.button.y);
			break;
		case GR_EVENT_TYPE_BUTTON_UP:
			release(ev.button.x, ev.button.y);
			break;
		case GR_EVENT_TYPE_KEY_DOWN:
			key(&ev.keystroke);
			break;
		case GR_EVENT_TYPE_CLOSE_REQ:
			GrClose();
			return 0;
		}
	}
}
