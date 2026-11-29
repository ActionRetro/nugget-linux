/*
 * NugMon: a small window of the Plus's vital signs for the
 * Nugget Linux desktop, to keep open beside other programs.
 *
 *   CPU  the share of the last 2 seconds spent working (not idle), and
 *        a graph of the last few minutes of it
 *   Free memory not in use (MemFree), as a bar of the whole
 *   Block the largest free piece of memory (/proc/buddyinfo): without an
 *        MMU a program needs its data in one piece, so this, not Free,
 *        says what can still start
 *
 * Minimized, its tile is live (GR_WM_PROPS_LIVETILE): the graph, small,
 * and the CPU's share under it, every 2 seconds, and nothing else drawn.
 *
 * It wakes every 2 seconds and draws what changed: the graph (one bitmap),
 * and a number or the bar only when it's not what's shown. It costs what
 * it measures, so it asks little: the CPU from /proc/uptime (its idle
 * time; /proc/stat makes the kernel total every interrupt), memory from
 * sysinfo() (no text to make), and only the block from a /proc file,
 * /proc/buddyinfo. No stdio: numbers are written by hand.
 */
#include <stdlib.h>
#include <string.h>
#include <fcntl.h>
#include <unistd.h>
#include <sys/sysinfo.h>
#include "nano-X.h"

#define W	80
#define GH	24		/* the graph's height */
#define GW	(W - 8)
#define TICK	2000		/* ms */

static GR_WINDOW_ID win;
static GR_GC_ID gc;
static GR_FONT_ID font;
static int fh = 13;
static unsigned char hist[GW];	/* CPU %, oldest first */
static int cpu, free_k, total_k, block_k;
static unsigned long last_up, last_idle;	/* /proc/uptime, in 10 ms */

#define BUFSZ	1024
static char *buf;		/* [BUFSZ], when first needed (nxapps: no
				 * program keeps big buffers in static data) */

static int slurp(const char *path)
{
	int fd, n = 0;

	if (!buf && !(buf = malloc(BUFSZ)))
		return 0;
	if ((fd = open(path, O_RDONLY)) >= 0) {
		n = read(fd, buf, BUFSZ - 1);
		close(fd);
	}
	buf[n > 0 ? n : 0] = 0;
	return n > 0;
}

static unsigned long num(const char **p)
{
	unsigned long v = 0;

	while (**p == ' ')
		(*p)++;
	while (**p >= '0' && **p <= '9')
		v = v * 10 + (*(*p)++ - '0');
	return v;
}

/* "12.34": in hundredths */
static unsigned long hundredths(const char **p)
{
	unsigned long v = num(p) * 100;

	if (**p == '.') {
		(*p)++;
		v += num(p);	/* (two digits) */
	}
	return v;
}

static void sample(void)
{
	struct sysinfo si;
	const char *p;
	unsigned long up, idle;
	int order, n;

	/* "UPTIME IDLE": the share of the time since that wasn't idle */
	if (slurp("/proc/uptime")) {
		p = buf;
		up = hundredths(&p);
		idle = hundredths(&p);
		if (last_up && up > last_up) {
			n = 100 - (int)((idle - last_idle) * 100 / (up - last_up));
			cpu = n < 0 ? 0 : n;
		}
		last_up = up;
		last_idle = idle;
	}
	if (!sysinfo(&si)) {
		total_k = si.totalram * si.mem_unit / 1024;
		free_k = si.freeram * si.mem_unit / 1024;
	}
	/* "Node 0, zone      DMA      1      3 ...": free blocks of 4K << order */
	block_k = 0;
	if (slurp("/proc/buddyinfo") && (p = strstr(buf, "DMA"))) {
		p += 3;
		for (order = 0; order < 11; order++) {
			n = num(&p);
			if (n)
				block_k = 4 << order;
		}
	}
	memmove(hist, hist + 1, GW - 1);
	hist[GW - 1] = cpu > 100 ? 100 : cpu;
}

static char *put(char *s, const char *t)
{
	while (*t)
		*s++ = *t++;
	return s;
}

static char *putn(char *s, unsigned long v)
{
	char t[12];
	int n = 0;

	do
		t[n++] = '0' + v % 10;
	while (v /= 10);
	while (n)
		*s++ = t[--n];
	return s;
}

static void line(int y, const char *label, int v, const char *unit)
{
	char s[24], *e = put(s, label);

	e = putn(e, v);
	e = put(e, unit);
	GrSetGCForeground(gc, WHITE);
	GrFillRect(win, gc, 4, y, W - 8, fh);
	GrSetGCForeground(gc, BLACK);
	GrText(win, gc, 4, y, s, e - s, GR_TFASCII | GR_TFTOP);
}

static void bar(int y, int part, int whole)
{
	int w = whole ? (long)(W - 10) * part / whole : 0;

	GrSetGCForeground(gc, WHITE);
	GrFillRect(win, gc, 5, y + 1, W - 10, 6);
	GrSetGCForeground(gc, BLACK);
	GrRect(win, gc, 4, y, W - 8, 8);
	GrFillRect(win, gc, 5, y + 1, w, 6);
}

/* the last w samples, h high, at x, y in wid */
static void graph_in(GR_WINDOW_ID wid, int x0, int y, int w, int h)
{
	static GR_BITMAP bits[GH * ((GW + 15) / 16)];
	int words = (w + 15) / 16, x, r, n;

	memset(bits, 0, sizeof(bits));
	for (x = 0; x < w; x++) {
		n = (hist[GW - w + x] * h + 50) / 100;
		for (r = h - n; r < h; r++)
			bits[r * words + x / 16] |= 0x8000 >> (x % 16);
	}
	GrSetGCUseBackground(gc, GR_TRUE);
	GrBitmap(wid, gc, x0, y, w, h, bits);
	GrSetGCUseBackground(gc, GR_FALSE);
}

static void graph(int y)
{
	graph_in(win, 4, y, GW, GH);
}

/* the live tile (52 square: its frame the window manager's) */
static GR_WINDOW_ID tile;
static GR_FONT_ID tile_font;

/*
 * (all: as it's made, or uncovered.) Otherwise nothing is cleared first:
 * the graph is one opaque bitmap over the last, the label's drawn with its
 * background, and only what's either side of it is filled -- clearing the
 * tile and drawing it again flickered every 2 seconds.
 */
static void draw_tile(int all)
{
	char s[12], *e;
	GR_SIZE w, h, b;
	int x;

	if (all) {
		GrSetGCForeground(gc, WHITE);
		GrFillRect(tile, gc, 1, 1, 49, 49);
		GrSetGCForeground(gc, BLACK);
		GrRect(tile, gc, 5, 4, 42, 27);
	}
	graph_in(tile, 6, 5, 40, 25);
	e = putn(put(s, "CPU "), cpu > 100 ? 100 : cpu);
	*e++ = '%';
	GrSetGCFont(gc, tile_font);
	GrGetGCTextSize(gc, s, e - s, GR_TFASCII, &w, &h, &b);
	x = (51 - w) / 2;
	GrSetGCForeground(gc, WHITE);
	GrFillRect(tile, gc, 1, 35, x - 1, h);
	GrFillRect(tile, gc, x + w, 35, 50 - x - w, h);
	GrSetGCForeground(gc, BLACK);
	GrSetGCUseBackground(gc, GR_TRUE);
	GrText(tile, gc, x, 35, s, e - s, GR_TFASCII | GR_TFTOP);
	GrSetGCUseBackground(gc, GR_FALSE);
	GrSetGCFont(gc, font);
}

/* (all: as it opens, or uncovered; otherwise what changed) */
static void draw(int all)
{
	static int shown_cpu = -1, shown_free = -1, shown_block = -1, shown_bar = -1;
	int y = 3, w = total_k ? (int)((long)(W - 10) * (total_k - free_k) / total_k) : 0;

	if (all)
		shown_cpu = shown_free = shown_block = shown_bar = -1;
	if (cpu != shown_cpu)
		line(y, "CPU ", shown_cpu = cpu, "%");
	y += fh;
	graph(y);
	if (all)
		GrRect(win, gc, 3, y - 1, GW + 2, GH + 2);
	y += GH + 4;
	if (free_k != shown_free)
		line(y, "Free ", shown_free = free_k, "K");
	y += fh;
	if (w != shown_bar) {
		shown_bar = w;
		bar(y, total_k - free_k, total_k);
	}
	y += 11;
	if (block_k != shown_block)
		line(y, "Block ", shown_block = block_k, "K");
}

int main(void)
{
	GR_EVENT ev;
	GR_FONT_INFO fi;
	int h, fresh;

	if (GrOpen() < 0)
		return 1;
	font = GrCreateFontEx(GR_FONT_SYSTEM_FIXED, 0, 0, NULL);
	GrGetFontInfo(font, &fi);
	fh = fi.height;
	gc = GrNewGC();
	GrSetGCFont(gc, font);
	GrSetGCForeground(gc, BLACK);
	GrSetGCBackground(gc, WHITE);
	GrSetGCUseBackground(gc, GR_FALSE);
	sample();
	h = 3 + fh + GH + 4 + fh + 11 + fh + 3;
	/* the top left of the screen, a little in from the corner (the menu
	 * bar is 20 high) */
	win = GrNewWindowEx(GR_WM_PROPS_APPWINDOW | GR_WM_PROPS_NORESIZE |
			    GR_WM_PROPS_NOAUTOMOVE | GR_WM_PROPS_LIVETILE, "NugMon",
			    GR_ROOT_WINDOW_ID, 6, 20 + 6, W, h, WHITE);
	GrSelectEvents(win, GR_EVENT_MASK_EXPOSURE | GR_EVENT_MASK_CLOSE_REQ |
		       GR_EVENT_MASK_UPDATE);
	GrMapWindow(win);
	draw(1);		/* now, not at its exposure (a round trip later) */
	fresh = 1;
	for (;;) {
		GrGetNextEventTimeout(&ev, TICK);
		switch (ev.type) {
		case GR_EVENT_TYPE_TIMEOUT:
			sample();
			if (tile)
				draw_tile(0);
			else
				draw(0);
			break;
		case GR_EVENT_TYPE_UPDATE:	/* minimized (to its tile), back */
			if (ev.update.utype == GR_UPDATE_TILE) {
				tile = ev.update.subwid;
				if (!tile_font)	/* (fixed: Chicago is too wide for it) */
					tile_font = GrCreateFontEx(GR_FONT_SYSTEM_FIXED, 0, 0, NULL);
				draw_tile(1);
			} else if (ev.update.utype == GR_UPDATE_UNTILE)
				tile = 0;
			break;
		case GR_EVENT_TYPE_EXPOSURE:
			if (tile && ev.exposure.wid == tile)
				draw_tile(1);
			else if (ev.exposure.wid != win)
				break;
			else if (fresh)
				fresh = 0;	/* (drawn as it opened) */
			else
				draw(1);
			break;
		case GR_EVENT_TYPE_CLOSE_REQ:
			GrClose();
			return 0;
		}
	}
}
