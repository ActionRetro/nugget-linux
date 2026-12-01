/*
 * nugapp.c: the desktop's SDK (nugapp.h), on the wire of nugproto.h.
 * No stdio or malloc: an app built with it can be a few KB.
 */
#include <string.h>
#include <unistd.h>
#include <fcntl.h>
#include <errno.h>
#include <sys/select.h>
#include <sys/mman.h>
#include "nugapp.h"
#include "nugproto.h"

int nug_screen_w, nug_screen_h;

/* (a page of their own, taken by nug_init, not bss: the desktop's own
 * binary has FrogSurf in it, whose bss every desktop process would carry) */
#define OUTSZ	1024
static unsigned char *out, *in;
static int nout, nin, gone;
static int sys_h = 11, sys_asc = 9, mono_w = 6, mono_h = 13, first = 32, count;
static unsigned char widths[224];
static unsigned char used[NP_MAXWIN + 1];

int nug_fd(void) { return NP_FROM; }

static void put_out(const void *p, int len)
{
	int k = 0, n;

	while (k < len && !gone) {
		n = write(NP_TO, (const char *)p + k, len - k);
		if (n < 0 && errno == EINTR)
			continue;
		if (n <= 0) {
			gone = 1;
			break;
		}
		k += n;
	}
}

void nug_show(void)
{
	put_out(out, nout);
	nout = 0;
}

/* a message: op, window, nf fields, then len bytes of data */
static void msg(int op, int win, const short *f, int nf, const void *data, int len)
{
	int total = 4 + nf * 2 + len, i;
	unsigned char *p;

	if (total > NP_MAX)
		return;
	if (nout + total > OUTSZ)
		nug_show();
	if (total > OUTSZ) {		/* (a big bitmap: straight out) */
		p = out;
		*p++ = total >> 8;
		*p++ = total;
		*p++ = op;
		*p++ = win;
		for (i = 0; i < nf; i++) {
			*p++ = f[i] >> 8;
			*p++ = f[i];
		}
		nout = p - out;
		nug_show();
		put_out(data, len);
		return;
	}
	p = out + nout;
	*p++ = total >> 8;
	*p++ = total;
	*p++ = op;
	*p++ = win;
	for (i = 0; i < nf; i++) {
		*p++ = f[i] >> 8;
		*p++ = f[i];
	}
	memcpy(p, data, len);
	nout += total;
}

static int field(const unsigned char *m, int i)
{
	return (short)(m[4 + 2 * i] << 8 | m[5 + 2 * i]);
}

/* the messages read so far: the first whole one, into e (1), else 0 */
static int parse(struct nug_event *e)
{
	int len, n;

	if (nin < 4)
		return 0;
	len = in[0] << 8 | in[1];
	if (len < 4 || len > NP_MAX) {		/* (lost our place: start again) */
		nin = 0;
		return 0;
	}
	if (nin < len)
		return 0;
	memset(e, 0, sizeof(*e));
	e->win = in[3];
	switch (in[2]) {
	case NE_HELLO:
		nug_screen_w = field(in, 0);
		nug_screen_h = field(in, 1);
		sys_h = field(in, 2);
		sys_asc = field(in, 3);
		mono_w = field(in, 4);
		mono_h = field(in, 5);
		first = field(in, 6);
		count = field(in, 7);
		if (count > (int)sizeof(widths))
			count = sizeof(widths);
		memcpy(widths, in + 20, count);
		e->type = -1;			/* (not the app's) */
		break;
	case NE_DOWN: e->type = NUG_DOWN; e->clicks = field(in, 2); goto xy;
	case NE_UP: e->type = NUG_UP; goto xy;
	case NE_DRAG: e->type = NUG_DRAG; goto xy;
	case NE_SIZE: e->type = NUG_SIZE;
	xy:
		e->x = field(in, 0);
		e->y = field(in, 1);
		break;
	case NE_KEY:
		e->type = NUG_KEY;
		n = len - 4;
		if (n > (int)sizeof(e->key))
			n = sizeof(e->key);
		memcpy(e->key, in + 4, n);
		e->n = n;
		break;
	case NE_EXPOSE:
		e->type = NUG_EXPOSE;
		e->x = field(in, 0);
		e->y = field(in, 1);
		e->x1 = field(in, 2);
		e->y1 = field(in, 3);
		break;
	case NE_CLOSED:
		e->type = NUG_CLOSED;
		if (e->win <= NP_MAXWIN)
			used[e->win] = 0;
		break;
	default:
		e->type = -1;
	}
	memmove(in, in + len, nin - len);
	nin -= len;
	return 1;
}

int nug_event(struct nug_event *e, int timeout_ms)
{
	for (;;) {
		fd_set rd;
		struct timeval tv;
		int n;

		while (parse(e))
			if (e->type >= 0)
				return 1;
		nug_show();
		if (gone)
			return -1;
		FD_ZERO(&rd);
		FD_SET(NP_FROM, &rd);
		tv.tv_sec = timeout_ms / 1000;
		tv.tv_usec = (timeout_ms % 1000) * 1000;
		n = select(NP_FROM + 1, &rd, NULL, NULL, timeout_ms < 0 ? NULL : &tv);
		if (n < 0 && errno == EINTR)
			continue;
		if (n == 0) {
			e->type = NUG_NONE;
			return 0;
		}
		n = read(NP_FROM, in + nin, NP_MAX - nin);
		if (n <= 0 && !(n < 0 && errno == EINTR)) {
			gone = 1;
			return -1;
		}
		if (n > 0)
			nin += n;
	}
}

int nug_init(void)
{
	struct nug_event e;

	if (fcntl(NP_FROM, F_GETFD) < 0 || fcntl(NP_TO, F_GETFD) < 0)
		return -1;
	if (!in) {
		void *p = mmap(NULL, NP_MAX + OUTSZ, PROT_READ | PROT_WRITE,
			       MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);

		if (p == MAP_FAILED)
			return -1;
		in = p;
		out = in + NP_MAX;
	}
	/* the hello first (nugdesk sends it as it starts us) */
	while (!count) {
		int n;

		if (parse(&e))
			continue;
		n = read(NP_FROM, in + nin, NP_MAX - nin);
		if (n <= 0)
			return -1;
		nin += n;
	}
	return 0;
}

int nug_window(int w, int h, int flags, const char *title)
{
	short f[3];
	int i;

	for (i = 1; i <= NP_MAXWIN && used[i]; i++)
		;
	if (i > NP_MAXWIN)
		return -1;
	used[i] = 1;
	f[0] = w;
	f[1] = h;
	f[2] = flags;
	msg(NP_OPEN, i, f, 3, title, strlen(title));
	return i;
}

void nug_title(int win, const char *title)
{
	msg(NP_TITLE, win, NULL, 0, title, strlen(title));
}

void nug_close(int win)
{
	if (win < 1 || win > NP_MAXWIN)
		return;
	used[win] = 0;
	msg(NP_CLOSE, win, NULL, 0, NULL, 0);
}

void nug_fill(int win, int x0, int y0, int x1, int y1, int pat)
{
	short f[5] = { x0, y0, x1, y1, pat };

	msg(NP_FILL, win, f, 5, NULL, 0);
}

void nug_frame(int win, int x0, int y0, int x1, int y1)
{
	nug_fill(win, x0, y0, x1, y0 + 1, NUG_BLACK);
	nug_fill(win, x0, y1 - 1, x1, y1, NUG_BLACK);
	nug_fill(win, x0, y0 + 1, x0 + 1, y1 - 1, NUG_BLACK);
	nug_fill(win, x1 - 1, y0 + 1, x1, y1 - 1, NUG_BLACK);
}

void nug_text(int win, int x, int y, int font, int color, const char *s, int n)
{
	short f[4] = { x, y, font, color };

	if (n > 200)
		n = 200;
	msg(NP_TEXT, win, f, 4, s, n);
}

/* (in strips that fit a message) */
void nug_bits(int win, int x, int y, int w, int h, const unsigned short *bits, int how)
{
	int words = (w + 15) / 16, rows, r;

	if (words <= 0 || h <= 0)
		return;
	rows = (NP_MAX - 4 - 10) / (words * 2);
	if (rows < 1)
		return;			/* (wider than any screen) */
	for (r = 0; r < h; r += rows) {
		int k = h - r < rows ? h - r : rows;
		short f[5] = { x, y + r, w, k, how };

		msg(NP_BITS, win, f, 5, bits + r * words, k * words * 2);
	}
}

void nug_scroll(int win, int x0, int y0, int x1, int y1, int dx, int dy)
{
	short f[6] = { x0, y0, x1, y1, dx, dy };

	msg(NP_SCROLL, win, f, 6, NULL, 0);
}

void nug_beep(void) { msg(NP_BEEP, 0, NULL, 0, NULL, 0); }

int nug_font_h(int font) { return font == NUG_MONO ? mono_h : sys_h; }
int nug_font_ascent(int font) { return font == NUG_MONO ? mono_h - 3 : sys_asc; }

int nug_text_w(int font, const char *s, int n)
{
	int w = 0;

	if (font == NUG_MONO)
		return n * mono_w;
	for (; n-- > 0 && *s; s++) {
		int c = (unsigned char)*s - first;

		w += c >= 0 && c < count ? widths[c] : widths['?' - first];
	}
	return w;
}
