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
 * It wakes every 2 seconds, reads /proc/stat, /proc/meminfo and
 * /proc/buddyinfo, and draws the window in a handful of requests (the
 * graph is one bitmap). No stdio: numbers are written by hand.
 */
#include <string.h>
#include <fcntl.h>
#include <unistd.h>
#include "nano-X.h"

#define W	80		/* beside FrogSurf (which ends at x 428) */
#define GH	24		/* the graph's height */
#define GW	(W - 8)
#define TICK	2000		/* ms */

static GR_WINDOW_ID win;
static GR_GC_ID gc;
static int fh = 13;
static unsigned char hist[GW];	/* CPU %, oldest first */
static int cpu, free_k, total_k, block_k;
static unsigned long last_busy, last_all;

static char buf[1024];

static int slurp(const char *path)
{
	int fd = open(path, O_RDONLY), n = 0;

	if (fd >= 0) {
		n = read(fd, buf, sizeof(buf) - 1);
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

static int field(const char *name)
{
	const char *p = strstr(buf, name);

	if (!p)
		return 0;
	p += strlen(name);
	return num(&p);
}

static void sample(void)
{
	const char *p;
	unsigned long v[8], all = 0, busy;
	int i, order, n;

	/* cpu  user nice system idle iowait irq softirq steal */
	if (slurp("/proc/stat") && !strncmp(buf, "cpu ", 4)) {
		p = buf + 4;
		for (i = 0; i < 8; i++)
			all += v[i] = num(&p);
		busy = all - v[3] - v[4];
		if (last_all && all > last_all)
			cpu = (busy - last_busy) * 100 / (all - last_all);
		last_busy = busy;
		last_all = all;
	}
	if (slurp("/proc/meminfo")) {
		total_k = field("MemTotal:");
		free_k = field("MemFree:");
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

static void graph(int y)
{
	static GR_BITMAP bits[GH * ((GW + 15) / 16)];
	int words = (GW + 15) / 16, x, r, h;

	memset(bits, 0, sizeof(bits));
	for (x = 0; x < GW; x++) {
		h = (hist[x] * GH + 50) / 100;
		for (r = GH - h; r < GH; r++)
			bits[r * words + x / 16] |= 0x8000 >> (x % 16);
	}
	GrSetGCUseBackground(gc, GR_TRUE);
	GrBitmap(win, gc, 4, y, GW, GH, bits);
	GrSetGCUseBackground(gc, GR_FALSE);
}

static void draw(void)
{
	int y = 3;

	line(y, "CPU ", cpu, "%");
	y += fh;
	graph(y);
	GrRect(win, gc, 3, y - 1, GW + 2, GH + 2);
	y += GH + 4;
	line(y, "Free ", free_k, "K");
	y += fh;
	bar(y, total_k - free_k, total_k);
	y += 11;
	line(y, "Block ", block_k, "K");
}

int main(void)
{
	GR_EVENT ev;
	GR_FONT_INFO fi;
	GR_FONT_ID font;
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
	/* the right of the screen, between the RAM Disk and the Trash */
	win = GrNewWindowEx(GR_WM_PROPS_APPWINDOW | GR_WM_PROPS_NORESIZE |
			    GR_WM_PROPS_NOAUTOMOVE, "NugMon",
			    GR_ROOT_WINDOW_ID, 512 - W - 3, 150, W, h, WHITE);
	GrSelectEvents(win, GR_EVENT_MASK_EXPOSURE | GR_EVENT_MASK_CLOSE_REQ);
	GrMapWindow(win);
	draw();			/* now, not at its exposure (a round trip later) */
	fresh = 1;
	for (;;) {
		GrGetNextEventTimeout(&ev, TICK);
		switch (ev.type) {
		case GR_EVENT_TYPE_TIMEOUT:
			sample();
			draw();
			break;
		case GR_EVENT_TYPE_EXPOSURE:
			if (fresh)
				fresh = 0;	/* (drawn as it opened) */
			else
				draw();
			break;
		case GR_EVENT_TYPE_CLOSE_REQ:
			GrClose();
			return 0;
		}
	}
}
