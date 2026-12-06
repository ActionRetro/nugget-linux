/*
 * Settings: the date and time (nugdesk's, the Plus's desktop/settings.c),
 * as an app of its own (nugapp.h): on the Lisa it lives on the ProFile.
 *
 * The date and time follow the clock until one of their parts is changed:
 * click a part (it's inverted), then the arrows beside them, the Up and
 * Down keys, or digits; Tab (or Left, Right) goes from part to part.
 * Double-click the date or the time and it can be typed instead
 * ("11/28/2026", "10:29 PM" or "22:29"). Set Clock (or Return) sets the
 * system time and the machine's clock: the Lisa's (the COPS's, through
 * /proc/lisa_rtc) or the Plus's chip (/proc/macplus_rtc). Like Mac OS,
 * the clock keeps local time, and so does Nugget Linux (no time zones).
 * Command-W or -Q close.
 *
 * NUG_REDRAWS: the desktop keeps no picture of the window.
 */
#include <string.h>
#include <fcntl.h>
#include <unistd.h>
#include <time.h>
#include "nugapp.h"

#define ST_W	340
#define ST_H	120
#define ROW1	16
#define ROW2	42
#define PX	66
#define AX	(ST_W - 34)
#define SBTN_W	96
#define SBTN_H	20
#define SBTN_Y	(ST_H - 30)

enum { P_MON, P_DAY, P_YEAR, P_HOUR, P_MIN, P_AMPM, NP };
enum { B_NET, B_WALL, B_SET, NB, B_UP = NB, B_DOWN };
/* (the Plus's three; Network grayed: the Lisa has no network) */
static const int st_bx[NB] = { 12, 12 + SBTN_W + 10, ST_W - 12 - SBTN_W };
static const char *const st_blab[NB] = { "Network...", "Wallpaper...", "Set Clock" };
#define BTN_ON(i)	((i) != B_NET)
static const int mdays[12] = { 31, 29, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31 };

struct date { int year, mon, mday, hour, min; };	/* mon 0-11 */

static int win, fh;
static struct date t;			/* what's shown */
static int sel = -1, edited, held = -1, typed, tnum, editing;	/* editing: 1 the date, 2 the time */
static char ebuf[20], msg[64];
static int px[NP], pw[NP];

static char *put_num(char *p, unsigned long n, int min)
{
	char d[12];
	int k = 0;

	do
		d[k++] = '0' + n % 10;
	while (n /= 10);
	while (min-- > k)
		*p++ = '0';
	while (k)
		*p++ = d[--k];
	*p = 0;
	return p;
}

static char *put_str(char *p, const char *s)
{
	while (*s)
		*p++ = *s++;
	*p = 0;
	return p;
}

static int str_w(const char *s) { return nug_text_w(NUG_SYSTEM, s, strlen(s)); }

static void text(int x, int y, const char *s, int color)
{
	nug_text(win, x, y, NUG_SYSTEM, color, s, strlen(s));
}

/* the date and time of the seconds since 1970 (days to the civil date) */
static void date_of(long s, struct date *d)
{
	long z = s / 86400 + 719468, era, doe, yoe, doy, mp;

	era = (z >= 0 ? z : z - 146096) / 146097;
	doe = z - era * 146097;
	yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
	doy = doe - (365 * yoe + yoe / 4 - yoe / 100);
	mp = (5 * doy + 2) / 153;
	d->mday = doy - (153 * mp + 2) / 5 + 1;
	d->mon = mp < 10 ? mp + 2 : mp - 10;
	d->year = yoe + era * 400 + (d->mon <= 1);
	d->hour = s % 86400 / 3600;
	d->min = s % 3600 / 60;
}

static long secs_of(const struct date *c)
{
	long y = c->year, m = c->mon + 1, era, yoe, doy, doe;

	y -= m <= 2;
	era = y / 400;
	yoe = y - era * 400;
	doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + c->mday - 1;
	doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
	return ((era * 146097 + doe - 719468) * 24 + c->hour) * 3600L + c->min * 60L;
}

static void part(int i, char *o)
{
	int h = t.hour % 12;

	switch (i) {
	case P_MON: put_num(o, t.mon + 1, 0); break;
	case P_DAY: put_num(o, t.mday, 0); break;
	case P_YEAR: put_num(o, t.year, 0); break;
	case P_HOUR: put_num(o, h ? h : 12, 0); break;
	case P_MIN: put_num(o, t.min, 2); break;
	default: strcpy(o, t.hour < 12 ? "AM" : "PM");
	}
}

static void draw_row(int y, int first, int last, const char *sep)
{
	char p[8];
	int x = PX, i;

	for (i = first; i <= last; i++) {
		part(i, p);
		px[i] = x - 2;
		pw[i] = str_w(p) + 4;
		if (i == sel)
			nug_fill(win, px[i], y - 1, px[i] + pw[i], y - 1 + fh + 2, NUG_BLACK);
		text(x, y, p, i == sel ? NUG_TEXT_WHITE : NUG_TEXT_BLACK);
		x += str_w(p) + 2;
		if (i < last) {
			const char *q = i == P_MIN ? " " : sep;

			text(x + 2, y, q, NUG_TEXT_BLACK);
			x += str_w(q) + 6;
		}
	}
}

static void draw_all(void)
{
	int i, up;

	nug_fill(win, 0, 0, ST_W, ST_H, NUG_WHITE);
	text(12, ROW1, "Date:", NUG_TEXT_BLACK);
	text(12, ROW2, "Time:", NUG_TEXT_BLACK);
	for (i = 1; i <= 2; i++) {
		int y = i == 1 ? ROW1 : ROW2;

		if (editing == i) {		/* typed into, as a field */
			nug_frame(win, PX - 4, y - 3, AX - 12, y - 3 + fh + 6);
			text(PX, y, ebuf, NUG_TEXT_BLACK);
			nug_fill(win, PX + str_w(ebuf), y - 1, PX + str_w(ebuf) + 1, y - 1 + fh, NUG_BLACK);
		} else if (i == 1)
			draw_row(ROW1, P_MON, P_YEAR, "/");
		else
			draw_row(ROW2, P_HOUR, P_AMPM, ":");
	}
	for (up = 1; up >= 0; up--) {		/* the arrows: one up, one down */
		int by = up ? ROW1 - 4 : ROW1 + 19, on = held == (up ? B_UP : B_DOWN), k;

		nug_fill(win, AX, by, AX + 20, by + 21, on ? NUG_BLACK : NUG_WHITE);
		nug_frame(win, AX, by, AX + 20, by + 21);
		for (k = 0; k < 5; k++) {
			int y = up ? by + 7 + k : by + 13 - k;

			nug_fill(win, AX + 10 - k, y, AX + 11 + k, y + 1, on ? NUG_WHITE : NUG_BLACK);
		}
	}
	text(12, 68, msg, NUG_TEXT_BLACK);
	for (i = 0; i < NB; i++) {
		int x = st_bx[i], y = SBTN_Y;

		nug_fill(win, x, y, x + SBTN_W, y + SBTN_H, i == held ? NUG_BLACK : NUG_WHITE);
		nug_frame(win, x, y, x + SBTN_W, y + SBTN_H);
		if (i == B_SET) {
			nug_frame(win, x - 2, y - 2, x + SBTN_W + 2, y + SBTN_H + 2);
			nug_frame(win, x - 3, y - 3, x + SBTN_W + 3, y + SBTN_H + 3);
		}
		text(x + (SBTN_W - str_w(st_blab[i])) / 2, y + (SBTN_H - fh) / 2, st_blab[i],
		     i == held ? NUG_TEXT_WHITE : NUG_TEXT_BLACK);
		if (!BTN_ON(i))
			nug_fill(win, x + 1, y + 1, x + SBTN_W - 1, y + SBTN_H - 1, NUG_DIM);
	}
}

static void step(int d)
{
	if (sel < 0)
		sel = P_HOUR;
	switch (sel) {
	case P_MON: t.mon = (t.mon + 12 + d) % 12; break;
	case P_DAY: t.mday = (t.mday - 1 + mdays[t.mon] + d) % mdays[t.mon] + 1; break;
	case P_YEAR: t.year += d; if (t.year < 1970) t.year = 1970; break;
	case P_HOUR: t.hour = (t.hour / 12) * 12 + (t.hour % 12 + 12 + d) % 12; break;
	case P_MIN: t.min = (t.min + 60 + d) % 60; break;
	default: t.hour = (t.hour + 12) % 24;
	}
	if (t.mday > mdays[t.mon])
		t.mday = mdays[t.mon];
	edited = 1;
	typed = 0;
	msg[0] = 0;
}

static void digit(int c)
{
	int v, lo, hi;

	if (sel < 0 || sel == P_AMPM)
		return;
	switch (sel) {
	case P_MON: v = t.mon + 1; lo = 1; hi = 12; break;
	case P_DAY: v = t.mday; lo = 1; hi = 31; break;
	case P_YEAR: v = t.year; lo = 1970; hi = 2100; break;
	case P_HOUR: v = t.hour % 12 ? t.hour % 12 : 12; lo = 1; hi = 12; break;
	default: v = t.min; lo = 0; hi = 59;
	}
	/* (the digits typed so far, apart: the part shown keeps its value
	 * until they make one that fits -- a year's 2, 20, 202 don't) */
	v = typed ? (sel == P_YEAR ? (tnum * 10 + c) % 10000 : (tnum % 10) * 10 + c) : c;
	tnum = v;
	typed = 1;
	if (!(sel == P_YEAR && v < 1000) && (v < lo || v > hi))
		v = c >= lo ? c : lo;
	switch (sel) {
	case P_MON: t.mon = v - 1; break;
	case P_DAY: t.mday = v; break;
	case P_YEAR: if (v >= lo) t.year = v; break;
	case P_HOUR: t.hour = (t.hour >= 12 ? 12 : 0) + v % 12; break;
	default: t.min = v;
	}
	edited = 1;
	msg[0] = 0;
}

static void set_clock(void)
{
	char b[16], *p = put_num(b, secs_of(&t), 0);
	int fd = open("/proc/lisa_rtc", O_WRONLY);

	if (fd < 0)
		fd = open("/proc/macplus_rtc", O_WRONLY);
	*p++ = '\n';
	if (fd < 0 || write(fd, b, p - b) != p - b)
		strcpy(msg, "The clock couldn't be set.");
	else {
		strcpy(msg, "The clock is set.");
		edited = 0;
		sel = -1;
	}
	if (fd >= 0)
		close(fd);
}

static int num(const char **p)
{
	int v = -1;

	while (**p == ' ')
		(*p)++;
	while (**p >= '0' && **p <= '9')
		v = (v < 0 ? 0 : v * 10) + *(*p)++ - '0';
	return v;
}

static int commit(void)
{
	const char *p = ebuf;
	int a, b, c;

	if (editing == 1) {
		a = num(&p);
		if (*p == '/' || *p == '-' || *p == '.')
			p++;
		b = num(&p);
		if (*p == '/' || *p == '-' || *p == '.')
			p++;
		c = num(&p);
		if (c >= 0 && c < 100)
			c += 2000;
		if (a < 1 || a > 12 || b < 1 || b > mdays[a - 1] || c < 1970 || c > 2100) {
			strcpy(msg, "A date as 11/28/2026, please.");
			return 0;
		}
		t.mon = a - 1;
		t.mday = b;
		t.year = c;
	} else {
		a = num(&p);
		if (*p == ':' || *p == '.')
			p++;
		b = num(&p);
		while (*p == ' ')
			p++;
		c = (*p | 0x20) == 'a' ? 1 : (*p | 0x20) == 'p' ? 2 : 0;
		if (b < 0)
			b = 0;
		if (a < 0 || b > 59 || (c && (a < 1 || a > 12)) || (!c && a > 23)) {
			strcpy(msg, "A time as 10:29 PM, or 22:29, please.");
			return 0;
		}
		t.hour = c ? a % 12 + (c == 2 ? 12 : 0) : a;
		t.min = b;
	}
	edited = 1;
	msg[0] = 0;
	return 1;
}

static void begin_edit(int row)
{
	char p[8], *q;

	editing = row;
	sel = -1;
	if (row == 1) {
		q = put_num(ebuf, t.mon + 1, 0);
		*q++ = '/';
		q = put_num(q, t.mday, 0);
		*q++ = '/';
		put_num(q, t.year, 0);
	} else {
		part(P_HOUR, p);
		q = put_str(ebuf, p);
		*q++ = ':';
		q = put_num(q, t.min, 2);
		put_str(q, t.hour < 12 ? " AM" : " PM");
	}
	edited = 1;
	msg[0] = 0;
}

static int in(int x, int y, int bx, int by, int bw, int bh)
{
	return x >= bx && x < bx + bw && y >= by && y < by + bh;
}

static void click(int x, int y, int clicks)
{
	int i, row = in(x, y, PX - 4, ROW1 - 3, AX - PX - 8, fh + 6) ? 1 :
		     in(x, y, PX - 4, ROW2 - 3, AX - PX - 8, fh + 6) ? 2 : 0;

	/* a double-click on the date or the time: typed */
	if (row && !editing && clicks == 2) {
		begin_edit(row);
		return;
	}
	for (i = 0; i < NB; i++)
		if (BTN_ON(i) && in(x, y, st_bx[i], SBTN_Y, SBTN_W, SBTN_H))
			held = i;
	if (in(x, y, AX, ROW1 - 4, 20, 21))
		held = B_UP;
	else if (in(x, y, AX, ROW1 + 19, 20, 21))
		held = B_DOWN;
	if (editing && !(held < 0 && row == editing)) {
		if (commit())	/* (a click elsewhere: what's typed is taken) */
			editing = 0;
		else
			return;
	}
	if (held < 0)
		for (i = 0; i < NP; i++)
			if (in(x, y, px[i], (i < P_HOUR ? ROW1 : ROW2) - 1, pw[i], fh + 2)) {
				sel = i;
				typed = 0;
				edited = 1;
			}
}

static void up(int x, int y)
{
	int b = held;

	if (b < 0)
		return;
	held = -1;
	if (b == B_UP && in(x, y, AX, ROW1 - 4, 20, 21))
		step(1);
	else if (b == B_DOWN && in(x, y, AX, ROW1 + 19, 20, 21))
		step(-1);
	else if (b < NB && in(x, y, st_bx[b], SBTN_Y, SBTN_W, SBTN_H)) {
		if (b == B_SET)
			set_clock();
		else if (b == B_WALL)
			nug_launch("Wallpaper");	/* (the ProFile's: the desktop opens it) */
	}
}

/* a key, or an arrow's ESC [ A-D (1001-1004); 1 to quit */
static int key(int ch)
{
	if (editing && !(ch > 0 && ch < 32 && ch != '\r' && ch != '\n' && ch != '\t' && ch != 8 &&
			 ch != 27)) {
		int l = strlen(ebuf);

		if (ch == '\r' || ch == '\n') {
			if (commit())
				editing = 0;
		} else if (ch == '\t') {
			if (commit())
				begin_edit(3 - editing);
		} else if (ch == 033) {
			editing = 0;
			msg[0] = 0;
		} else if ((ch == 8 || ch == 127) && l)
			ebuf[l - 1] = 0;
		else if (ch >= ' ' && ch < 127 && l < (int)sizeof(ebuf) - 1) {
			ebuf[l] = ch;
			ebuf[l + 1] = 0;
		}
		return 0;
	}
	if (ch == 'W' - '@' || ch == 'Q' - '@')
		return 1;
	if (ch == '\r' || ch == '\n')
		set_clock();
	else if ((ch == '\t' && !(nug_mods() & NUG_MOD_SHIFT)) || ch == 1003)
		sel = (sel + 1) % NP, typed = 0;
	else if (ch == '\t' || ch == 1004)	/* (Shift-Tab: back) */
		sel = (sel + NP - 1) % NP, typed = 0;
	else if (ch == 1001)
		step(1);
	else if (ch == 1002)
		step(-1);
	else if (ch == 'a' || ch == 'A' || ch == 'p' || ch == 'P') {
		if ((ch | 0x20) == 'a' ? t.hour >= 12 : t.hour < 12)
			t.hour = (t.hour + 12) % 24;
		edited = 1;
	} else if (ch >= '0' && ch <= '9')
		digit(ch - '0');
	return 0;
}

int main(void)
{
	struct nug_event e;
	int r, i;

	if (nug_init() < 0)
		return 1;
	/* (the application menu's About) */
	nug_about("Settings\n"
		  "The date and time, and the Lisa's clock.\n"
		  "Part of Nugget Linux.");
	fh = nug_font_h(NUG_SYSTEM);
	date_of(time(NULL), &t);
	if ((win = nug_window(ST_W, ST_H, NUG_REDRAWS, "Settings")) < 0)
		return 1;
	/* (drawn when the desktop's first expose comes) */
	/* (every 5 s: following the clock, till something's changed) */
	while ((r = nug_event(&e, 5000)) >= 0) {
		if (r == 0) {
			if (!edited) {
				int m = t.min;

				date_of(time(NULL), &t);
				if (t.min != m)
					draw_all();
			}
			continue;
		}
		switch (e.type) {
		case NUG_DOWN:
			click(e.x, e.y, e.clicks);
			draw_all();
			break;
		case NUG_UP:
			if (held >= 0) {
				up(e.x, e.y);
				draw_all();
			}
			break;
		case NUG_KEY:
			for (i = 0; i < e.n; i++) {
				int ch = (unsigned char)e.key[i];

				if (ch == 033 && i + 2 < e.n && e.key[i + 1] == '[') {
					ch = e.key[i + 2] == 'A' ? 1001 : e.key[i + 2] == 'B' ? 1002 :
					     e.key[i + 2] == 'C' ? 1003 : e.key[i + 2] == 'D' ? 1004 : 0;
					i += 2;
				}
				if (ch && key(ch))
					return 0;
			}
			draw_all();
			break;
		case NUG_EXPOSE:	/* (only what's in the part to draw is sent) */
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
