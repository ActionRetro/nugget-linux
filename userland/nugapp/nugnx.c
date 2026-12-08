/*
 * nugnx.c: nugnx.h's part of Nano-X, on the SDK (nugapp.c).
 */
#include <string.h>
#include <stdlib.h>
#include <errno.h>
#include <sys/select.h>
#include "nugapp.h"
#include "nugproto.h"
#include "nugnx.h"

#define WID0	10			/* SDK window n is Nano-X's WID0 + n */
#define NFD	4
#define NQ	32

static struct {
	GR_EVENT_MASK mask;
} wins[NP_MAXWIN + 1];
static GR_COLOR fg = BLACK, bg = WHITE;
static int usebg, xor_mode;
static int fds[NFD], nfds;
static GR_EVENT *q;			/* [NQ] (malloc'd: GrOpen) */
static int qh, qt;

static int sdk(GR_DRAW_ID d)
{
	int n = d - WID0;

	return n >= 1 && n <= NP_MAXWIN ? n : 0;
}

static void push(const GR_EVENT *e)
{
	if (qt - qh < NQ)
		q[qt++ % NQ] = *e;
}

int nugnx_clicks;	/* (the last press's: 2 a double click, 3 a triple) */

int GrOpen(void)
{
	int r;

	if (!q && !(q = malloc(NQ * sizeof(*q))))
		return -1;
	r = nug_init();
	if (r >= 0) {		/* (the Edit menu's: as their Command-keys, below) */
		nug_item_enable(NUG_MCUT, 1);
		nug_item_enable(NUG_MCOPY, 1);
		nug_item_enable(NUG_MPASTE, 1);
		nug_item_enable(NUG_MSELALL, 1);
	}
	return r;
}

void GrClose(void) { nug_show(); }
void GrFlush(void) { nug_show(); }

GR_WINDOW_ID GrNewWindowEx(GR_WM_PROPS props, const char *title, GR_WINDOW_ID parent,
			   GR_COORD x, GR_COORD y, GR_SIZE w, GR_SIZE h, GR_COLOR b)
{
	int n;

	(void)parent; (void)x; (void)y; (void)b;
	if (props & GR_WM_PROPS_NODECORATE)
		return 0;
	/* (no picture kept by the desktop: it asks for exposures, as Nano-X
	 * does; GROWINSIDE: the program draws its size box) */
	n = nug_window(w, h, NUG_REDRAWS | (props & GR_WM_PROPS_NORESIZE ? 0 : NUG_GROW) |
		       (props & GR_WM_PROPS_GROWINSIDE ? NUG_OWN_GROW : 0), title ? title : "");
	if (n < 0)
		return 0;
	wins[n].mask = 0;
	return WID0 + n;
}

/* (the desktop shows it as it's opened, and asks for its first drawing
 * itself: NUG_EXPOSE) */
void GrMapWindow(GR_WINDOW_ID wid) { (void)wid; }

void GrDestroyWindow(GR_WINDOW_ID wid)
{
	int n = sdk(wid);

	if (n)
		nug_close(n);
}

void GrSelectEvents(GR_WINDOW_ID wid, GR_EVENT_MASK mask)
{
	int n = sdk(wid);

	if (n)
		wins[n].mask = mask;
}

void GrSetWindowTitle(GR_WINDOW_ID wid, const char *t)
{
	int n = sdk(wid);

	if (n)
		nug_title(n, t);
}

void GrSetFocus(GR_WINDOW_ID wid) { (void)wid; }

GR_CURSOR_ID GrNewCursor(GR_SIZE w, GR_SIZE h, GR_COORD hx, GR_COORD hy, GR_COLOR f,
			 GR_COLOR b, GR_BITMAP *fb, GR_BITMAP *bb)
{
	(void)w; (void)h; (void)hx; (void)hy; (void)f; (void)b; (void)fb; (void)bb;
	return 1;
}

void GrSetWindowCursor(GR_WINDOW_ID wid, GR_CURSOR_ID cid) { (void)wid; (void)cid; }

/* (not Nano-X's: the SDK's nug_pointer_areas -- the desktop changes the
 * pointer over them itself, the app not woken for each move) */
void nugnx_pointer_areas(GR_WINDOW_ID wid, const short *a, int n)
{
	int k = sdk(wid);

	if (k)
		nug_pointer_areas(k, a, n);
}

GR_GC_ID GrNewGC(void) { return 1; }
void GrSetGCForeground(GR_GC_ID gc, GR_COLOR c) { (void)gc; fg = c; }
void GrSetGCBackground(GR_GC_ID gc, GR_COLOR c) { (void)gc; bg = c; }
void GrSetGCUseBackground(GR_GC_ID gc, GR_BOOL on) { (void)gc; usebg = on; }
void GrSetGCMode(GR_GC_ID gc, int mode) { (void)gc; xor_mode = mode == GR_MODE_XOR; }
void GrSetGCFont(GR_GC_ID gc, GR_FONT_ID font) { (void)gc; (void)font; }

GR_FONT_ID GrCreateFontEx(const char *name, GR_COORD h, GR_COORD w, void *props)
{
	(void)name; (void)h; (void)w; (void)props;
	return 1;
}

void GrGetFontInfo(GR_FONT_ID font, GR_FONT_INFO *fi)
{
	(void)font;
	memset(fi, 0, sizeof(*fi));
	fi->maxwidth = nug_text_w(NUG_MONO, "m", 1);
	fi->height = nug_font_h(NUG_MONO);
	fi->baseline = fi->height - 2;
	fi->firstchar = 32;
	fi->lastchar = 126;
	fi->fixed = 1;
}

static int white(GR_COLOR c)
{
	return (c & 0xff) + (c >> 8 & 0xff) + (c >> 16 & 0xff) >= 3 * 192;
}

void GrFillRect(GR_DRAW_ID d, GR_GC_ID gc, GR_COORD x, GR_COORD y, GR_SIZE w, GR_SIZE h)
{
	int n = sdk(d);

	(void)gc;
	if (n && w > 0 && h > 0)
		nug_fill(n, x, y, x + w, y + h,
			 xor_mode ? NUG_INVERT : white(fg) ? NUG_WHITE : NUG_BLACK);
}

void GrRect(GR_DRAW_ID d, GR_GC_ID gc, GR_COORD x, GR_COORD y, GR_SIZE w, GR_SIZE h)
{
	if (w <= 0 || h <= 0)
		return;
	GrFillRect(d, gc, x, y, w, 1);
	GrFillRect(d, gc, x, y + h - 1, w, 1);
	GrFillRect(d, gc, x, y + 1, 1, h - 2);
	GrFillRect(d, gc, x + w - 1, y + 1, 1, h - 2);
}

void GrLine(GR_DRAW_ID d, GR_GC_ID gc, GR_COORD x1, GR_COORD y1, GR_COORD x2, GR_COORD y2)
{
	int dx, dy, n, i;

	if (y1 == y2) {
		GrFillRect(d, gc, x1 < x2 ? x1 : x2, y1, (x1 < x2 ? x2 - x1 : x1 - x2) + 1, 1);
		return;
	}
	if (x1 == x2) {
		GrFillRect(d, gc, x1, y1 < y2 ? y1 : y2, 1, (y1 < y2 ? y2 - y1 : y1 - y2) + 1);
		return;
	}
	dx = x2 - x1;				/* (any other: a dot at a time) */
	dy = y2 - y1;
	n = (dx < 0 ? -dx : dx) > (dy < 0 ? -dy : dy) ? (dx < 0 ? -dx : dx) : (dy < 0 ? -dy : dy);
	for (i = 0; i <= n; i++)
		GrFillRect(d, gc, x1 + dx * i / n, y1 + dy * i / n, 1, 1);
}

void GrText(GR_DRAW_ID d, GR_GC_ID gc, GR_COORD x, GR_COORD y, const void *s, int n, int flags)
{
	int k = sdk(d), col;

	(void)gc;
	if (!k || n <= 0)
		return;
	if (!(flags & GR_TFTOP))		/* (the baseline's the default) */
		y -= nug_font_h(NUG_MONO) - 2;
	if (usebg)
		col = white(fg) ? NUG_CELLS_INVERSE : NUG_CELLS;
	else
		col = white(fg) ? NUG_TEXT_WHITE : NUG_TEXT_BLACK;
	while (n > 0) {				/* (nug_text takes 200 at most) */
		int m = n > 200 ? 200 : n;

		nug_text(k, x, y, NUG_MONO, col, s, m);
		s = (const char *)s + m;
		x += m * nug_text_w(NUG_MONO, "m", 1);
		n -= m;
	}
}

void GrBitmap(GR_DRAW_ID d, GR_GC_ID gc, GR_COORD x, GR_COORD y, GR_SIZE w, GR_SIZE h,
	      const GR_BITMAP *bits)
{
	int k = sdk(d), how;

	(void)gc;
	if (!k || w <= 0 || h <= 0)
		return;
	if (xor_mode)
		how = NUG_XOR;
	else if (!usebg)
		how = white(fg) ? NUG_CLEAR : NUG_OR;
	else if (!white(fg))
		how = NUG_COPY;
	else {					/* white on black: inverted, copied */
		unsigned short row[64];
		int words = (w + 15) / 16, r, i;

		if (words > 64)
			return;
		for (r = 0; r < h; r++) {
			for (i = 0; i < words; i++)
				row[i] = ~bits[r * words + i];
			nug_bits(k, x, y + r, w, 1, row, NUG_COPY);
		}
		return;
	}
	nug_bits(k, x, y, w, h, bits, how);
}

void GrCopyArea(GR_DRAW_ID d, GR_GC_ID gc, GR_COORD x, GR_COORD y, GR_SIZE w, GR_SIZE h,
		GR_DRAW_ID src, GR_COORD sx, GR_COORD sy, int op)
{
	int k = sdk(d);

	(void)gc; (void)op;
	if (!k || src != d || w <= 0 || h <= 0)
		return;
	/* the rectangle both are in, its content moved from (sx, sy) to (x, y) */
	nug_scroll(k, x < sx ? x : sx, y < sy ? y : sy,
		   (x > sx ? x : sx) + w, (y > sy ? y : sy) + h, x - sx, y - sy);
}

void GrRegisterInput(int fd)
{
	if (nfds < NFD)
		fds[nfds++] = fd;
}

void GrUnregisterInput(int fd)
{
	int i;

	for (i = 0; i < nfds; i++)
		if (fds[i] == fd) {
			fds[i] = fds[--nfds];
			return;
		}
}

/* the keys typed (as a terminal gets them), as Nano-X's keystrokes */
static void keys(int wid, const unsigned char *k, int n)
{
	GR_EVENT e;
	int i = 0;

	memset(&e, 0, sizeof(e));
	e.keystroke.type = GR_EVENT_TYPE_KEY_DOWN;
	e.keystroke.wid = wid;
	while (i < n) {
		unsigned c = k[i++];

		e.keystroke.modifiers = 0;
		if (c == 27 && i + 1 < n && k[i] == '[') {
			unsigned f = k[i + 1];

			i += 2;
			if (f >= '0' && f <= '9' && i < n && k[i] == '~')
				i++;
			c = f == 'A' ? MWKEY_UP : f == 'B' ? MWKEY_DOWN : f == 'C' ? MWKEY_RIGHT :
			    f == 'D' ? MWKEY_LEFT : f == 'H' || f == '1' ? MWKEY_HOME :
			    f == 'F' || f == '4' ? MWKEY_END : f == '5' ? MWKEY_PAGEUP :
			    f == '6' ? MWKEY_PAGEDOWN : f == '3' ? MWKEY_DELETE : 0;
			if (!c)
				continue;
		} else if (c < 27 && c != 8 && c != 9 && c != 10 && c != 13)
			e.keystroke.modifiers = MWKMOD_LCTRL;	/* (Command is Control) */
		else if (c == 10)
			c = MWKEY_ENTER;
		else if (c >= 'A' && c <= 'Z')
			e.keystroke.modifiers = MWKMOD_LSHIFT;
		e.keystroke.ch = c;
		push(&e);
	}
}

/* the SDK's events, as Nano-X's (those the window asked for) */
static void take(const struct nug_event *ne)
{
	GR_EVENT e;
	int wid = WID0 + ne->win;
	GR_EVENT_MASK m = ne->win <= NP_MAXWIN ? wins[ne->win].mask : 0;

	memset(&e, 0, sizeof(e));
	e.general.wid = wid;
	switch (ne->type) {
	case NUG_MENU:			/* (Cut, Copy, Paste, Select All: Command-X, C, V, A) */
		if (ne->x == NUG_MCUT || ne->x == NUG_MCOPY || ne->x == NUG_MPASTE || ne->x == NUG_MSELALL) {
			unsigned char k = ne->x == NUG_MCUT ? 'X' - '@' : ne->x == NUG_MCOPY ? 'C' - '@' :
					  ne->x == NUG_MPASTE ? 'V' - '@' : 'A' - '@';

			if (m & GR_EVENT_MASK_KEY_DOWN)
				keys(wid, &k, 1);
		}
		return;
	case NUG_DOWN:
		nugnx_clicks = ne->clicks;
		/* fall through */
	case NUG_UP:
	case NUG_DRAG:
		e.type = ne->type == NUG_DOWN ? GR_EVENT_TYPE_BUTTON_DOWN :
			 ne->type == NUG_UP ? GR_EVENT_TYPE_BUTTON_UP : GR_EVENT_TYPE_MOUSE_POSITION;
		e.button.wid = wid;
		e.button.x = e.button.rootx = ne->x;
		e.button.y = e.button.rooty = ne->y;
		e.button.buttons = ne->type == NUG_UP ? 0 : GR_BUTTON_L;
		e.button.changebuttons = ne->type == NUG_DRAG ? 0 : GR_BUTTON_L;
		break;
	case NUG_KEY:
		if (m & GR_EVENT_MASK_KEY_DOWN)
			keys(wid, (const unsigned char *)ne->key, ne->n);
		return;
	case NUG_SIZE:
		e.update.type = GR_EVENT_TYPE_UPDATE;
		e.update.wid = wid;
		e.update.width = ne->x;
		e.update.height = ne->y;
		e.update.utype = GR_UPDATE_SIZE;
		if (m & GR_EVENT_MASK_UPDATE)
			push(&e);
		memset(&e, 0, sizeof(e));
		e.exposure.type = GR_EVENT_TYPE_EXPOSURE;	/* (its picture's white) */
		e.exposure.wid = wid;
		e.exposure.width = ne->x;
		e.exposure.height = ne->y;
		break;
	case NUG_CLOSED:
		e.type = GR_EVENT_TYPE_CLOSE_REQ;
		break;
	case NUG_EXPOSE:
		e.exposure.type = GR_EVENT_TYPE_EXPOSURE;
		e.exposure.wid = wid;
		e.exposure.x = ne->x;
		e.exposure.y = ne->y;
		e.exposure.width = ne->x1 - ne->x;
		e.exposure.height = ne->y1 - ne->y;
		break;
	default:
		return;
	}
	if (m & GR_EVENTMASK(e.type))
		push(&e);
}

void GrGetNextEventTimeout(GR_EVENT *ev, GR_TIMEOUT ms)
{
	for (;;) {
		struct nug_event ne;
		struct timeval tv;
		fd_set rd;
		int i, top, r;

		if (qh != qt) {
			*ev = q[qh++ % NQ];
			return;
		}
		nug_show();
		FD_ZERO(&rd);
		FD_SET(nug_fd(), &rd);
		top = nug_fd();
		for (i = 0; i < nfds; i++) {
			FD_SET(fds[i], &rd);
			if (fds[i] > top)
				top = fds[i];
		}
		tv.tv_sec = ms / 1000;
		tv.tv_usec = ms % 1000 * 1000;
		r = select(top + 1, &rd, NULL, NULL, ms ? &tv : NULL);
		if (r < 0 && errno == EINTR)
			continue;
		if (r <= 0) {
			memset(ev, 0, sizeof(*ev));
			ev->type = GR_EVENT_TYPE_TIMEOUT;
			return;
		}
		for (i = 0; i < nfds; i++)
			if (FD_ISSET(fds[i], &rd)) {
				memset(ev, 0, sizeof(*ev));
				ev->fdinput.type = GR_EVENT_TYPE_FDINPUT;
				ev->fdinput.fd = fds[i];
				return;
			}
		if (FD_ISSET(nug_fd(), &rd)) {
			r = nug_event(&ne, 0);
			if (r < 0) {			/* the desktop's gone */
				memset(ev, 0, sizeof(*ev));
				ev->type = GR_EVENT_TYPE_CLOSE_REQ;
				ev->general.wid = WID0 + 1;
				return;
			}
			/* (and all it read with it: select won't say so again) */
			while (r > 0) {
				take(&ne);
				r = nug_event(&ne, 0);
			}
		}
	}
}

void GrGetNextEvent(GR_EVENT *ev)
{
	GrGetNextEventTimeout(ev, 0);
}

int GrQueueLength(void)
{
	fd_set rd;
	struct timeval tv = { 0, 0 };

	if (qh != qt)
		return qt - qh;
	FD_ZERO(&rd);
	FD_SET(nug_fd(), &rd);
	return select(nug_fd() + 1, &rd, NULL, NULL, &tv) > 0;
}
