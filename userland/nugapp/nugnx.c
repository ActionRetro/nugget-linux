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

/*
 * Drawn aside (nugnx_off_begin to _end, not Nano-X's): a part of a window,
 * its fills, text and bitmaps into a picture here, then put there in one go
 * (nug_bits: straight onto the screen if the desktop lets it, else one
 * message) -- not a message each, the desktop drawing them one by one where
 * they're seen (a page of a browser's text: a row's a dozen calls, and the
 * page was seen wiped down a row at a time). The fixed font: the desktop's
 * own (font6x13.h, nugdesk-fonts.sh's; build with -DNUGNX_OFFSCREEN -I/tmp).
 */
#ifdef NUGNX_OFFSCREEN
#include "font6x13.h"
#define OFH	13
static unsigned char *ob;		/* (rows of obw bytes; its top left the
					 * window's ox, oy -- ox on a byte) */
static int ob_size, ow_id, ox, oy, ow, oh, obw, odepth;
/*
 * (the color Macs: nug_colors 256) the picture a byte a pixel too, ob8 --
 * fills, letters and bitmaps in the color they're asked in, its nearest of
 * the palette's (nugpal8.h's: black and white as they are, the rest the
 * cube's) -- and that's what's put there, nug_pix8
 */
static unsigned char *ob8;
static int ob8_size, c8 = -1;

static unsigned char col8(GR_COLOR c)
{
	int r = c & 0xff, g = c >> 8 & 0xff, b = c >> 16 & 0xff;

	if (r == g && g == b && (r == 0 || r == 255))
		return r ? PAL8_WHITE : PAL8_BLACK;
	return PAL8_CUBE((r * 5 + 127) / 255, (g * 5 + 127) / 255, (b * 5 + 127) / 255);
}

static int white(GR_COLOR c);

/* (ob8's) a rectangle in color k, or inverted */
static void ob8_fill(int x, int y, int w, int h, int k, int inv)
{
	int x1 = x + w, y1 = y + h, r, c;

	x -= ox, x1 -= ox, y -= oy, y1 -= oy;
	if (x < 0) x = 0;
	if (y < 0) y = 0;
	if (x1 > ow) x1 = ow;
	if (y1 > oh) y1 = oh;
	for (r = y; r < y1; r++) {
		unsigned char *p = ob8 + r * ow;

		if (inv)
			for (c = x; c < x1; c++)
				p[c] ^= 0xff;
		else if (x < x1)
			memset(p + x, k, x1 - x);
	}
}

void nugnx_off_begin(GR_WINDOW_ID wid, int x, int y, int w, int h)
{
	int need;

	if (odepth++)			/* (within one already: its) */
		return;
	obw = ((w + 15) >> 4) * 2;
	need = obw * h;
	if (need > ob_size) {
		free(ob);
		ob = malloc(need);
		ob_size = ob ? need : 0;
	}
	ow_id = ob && sdk(wid) && w > 0 && h > 0 && !(x & 7) ? wid : 0;	/* (on a byte, or
										 * drawn as ever) */
	if (c8 < 0)
		c8 = nug_colors() == 256;
	if (c8 && ow_id && w * h > ob8_size) {
		free(ob8);
		ob8 = malloc(w * h);
		ob8_size = ob8 ? w * h : 0;
	}
	if (c8 && !ob8)
		ow_id = 0;
	ox = x, oy = y, ow = w, oh = h;
}

void nugnx_off_end(void)
{
	int w8, k = sdk(ow_id);

	if (!odepth || --odepth)
		return;
	if (!ow_id)
		return;
	if (c8) {			/* (in color: the bytes) */
		nug_pix8(k, ox, oy, ow, oh, ob8, ow);
		ow_id = 0;
		return;
	}
	/* (whole bytes: the SDK's quick copy, a row's bytes at once -- else a
	 * word at a time, shifted, slow enough to be watched; the few columns
	 * after them on their own) */
	w8 = ow & ~7;
	if (w8)
		nug_bits_stride(k, ox, oy, w8, oh, (const unsigned short *)ob, obw / 2, NUG_COPY);
	if (ow > w8) {
		unsigned short *col = malloc(oh * 2);
		int r;

		if (col) {
			for (r = 0; r < oh; r++)
				col[r] = ob[r * obw + (w8 >> 3)] << 8;
			nug_bits(k, ox + w8, oy, ow - w8, oh, col, NUG_COPY);
			free(col);
		}
	}
	ow_id = 0;
}

/* (a rectangle of it: 0 white, 1 black, 2 inverted) */
static void ob_fill(int x, int y, int w, int h, int how)
{
	int x1 = x + w, y1 = y + h, r;

	x -= ox, x1 -= ox, y -= oy, y1 -= oy;
	if (x < 0) x = 0;
	if (y < 0) y = 0;
	if (x1 > ow) x1 = ow;
	if (y1 > oh) y1 = oh;
	if (x >= x1 || y >= y1)
		return;
	for (r = y; r < y1; r++) {
		unsigned char *p = ob + r * obw + (x >> 3);
		int b0 = x >> 3, b1 = (x1 - 1) >> 3, b;
		unsigned char m0 = 0xff >> (x & 7), m1 = 0xff << (7 - ((x1 - 1) & 7));

		for (b = b0; b <= b1; b++, p++) {
			unsigned char m = (b == b0 ? m0 : 0xff) & (b == b1 ? m1 : 0xff);

			*p = how == 0 ? *p & ~m : how == 1 ? *p | m : *p ^ m;
		}
	}
}

/* (n cells of the fixed font at x, y: black or white, opaque or not) */
static void ob_text(int x, int y, const unsigned char *s, int n, int white, int opaque)
{
	int i, r;

	if (c8) {			/* (in color: the letters fg's, the cells' white or black) */
		unsigned char k = col8(fg);

		if (opaque)
			ob8_fill(x, y, n * 6, OFH, white ? PAL8_BLACK : PAL8_WHITE, 0);
		x -= ox, y -= oy;
		for (i = 0; i < n; i++, x += 6) {
			unsigned c = s[i];
			const unsigned char *g;

			if (x < 0 || x + 6 > ow)
				continue;
			g = font6x13 + OFH * (c < 32 || c > 126 ? 0 : c - 32);
			for (r = 0; r < OFH; r++) {
				int yy = y + r, b;

				if (yy < 0 || yy >= oh || !g[r])
					continue;
				for (b = 0; b < 8; b++)
					if (g[r] & (0x80 >> b) && x + b < ow)
						ob8[yy * ow + x + b] = k;
			}
		}
		return;
	}
	if (opaque)
		ob_fill(x, y, n * 6, OFH, white ? 1 : 0);
	x -= ox, y -= oy;
	for (i = 0; i < n; i++, x += 6) {
		unsigned c = s[i];
		const unsigned char *g;

		if (x < 0 || x + 6 > ow)
			continue;
		g = font6x13 + OFH * (c < 32 || c > 126 ? 0 : c - 32);
		for (r = 0; r < OFH; r++) {
			unsigned v, yy = y + r;
			unsigned char *p;

			if (yy >= (unsigned)oh || !g[r])
				continue;
			v = (unsigned)g[r] << 8 >> (x & 7);
			p = ob + yy * obw + (x >> 3);
			if (white) {
				p[0] &= ~(v >> 8);
				if ((x >> 3) + 1 < obw)
					p[1] &= ~v;
			} else {
				p[0] |= v >> 8;
				if ((x >> 3) + 1 < obw)
					p[1] |= v;
			}
		}
	}
}

/* (a Nano-X bitmap: how as nug_bits's -- copied, or, cleared, inverted) */
static void ob_bitmap(int x, int y, int w, int h, const GR_BITMAP *bits, int how, int inv)
{
	int words = (w + 15) / 16, r, c;

	x -= ox, y -= oy;
	for (r = 0; r < h; r++) {
		if (y + r < 0 || y + r >= oh)
			continue;
		for (c = 0; c < w; c++) {
			int xx = x + c, on;
			unsigned char *p, m;

			if (xx < 0 || xx >= ow)
				continue;
			on = (bits[r * words + (c >> 4)] >> (15 - (c & 15))) & 1;
			if (c8) {	/* (in color: fg's for its ones, as how says) */
				unsigned char *q = ob8 + (y + r) * ow + xx;

				if (how == NUG_COPY)
					*q = (on ^ inv) ? (inv ? PAL8_BLACK : col8(fg)) : PAL8_WHITE;
				else if (on && how == NUG_OR)
					*q = col8(fg);
				else if (on && how == NUG_CLEAR)
					*q = PAL8_WHITE;
				else if (on && how == NUG_XOR)
					*q ^= 0xff;
				continue;
			}
			p = ob + (y + r) * obw + (xx >> 3);
			m = 0x80 >> (xx & 7);
			if (how == NUG_COPY)
				*p = (on ^ inv) ? *p | m : *p & ~m;
			else if (on && how == NUG_OR)
				*p |= m;
			else if (on && how == NUG_CLEAR)
				*p &= ~m;
			else if (on && how == NUG_XOR)
				*p ^= m;
		}
	}
}
#define OFF(d)	(ow_id && (d) == ow_id)
#else
void nugnx_off_begin(GR_WINDOW_ID wid, int x, int y, int w, int h)
{
	(void)wid; (void)x; (void)y; (void)w; (void)h;
}
void nugnx_off_end(void) { }
#define OFF(d)	0
#endif

static void push(const GR_EVENT *e)
{
	if (qt - qh < NQ)
		q[qt++ % NQ] = *e;
}

int nugnx_clicks;	/* (the last press's: 2 a double click, 3 a triple) */
int nugnx_direct;	/* (set before a window's made: NUG_DIRECT -- its bitmaps, fills
			 * straight onto the screen while it's in front) */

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
	n = nug_window(w, h, NUG_REDRAWS | (nugnx_direct ? NUG_DIRECT : 0) |
		       (props & GR_WM_PROPS_NORESIZE ? 0 : NUG_GROW) |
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
#ifdef NUGNX_OFFSCREEN
	if (OFF(d)) {
		if (w > 0 && h > 0 && c8)
			ob8_fill(x, y, w, h, col8(fg), xor_mode);
		else if (w > 0 && h > 0)
			ob_fill(x, y, w, h, xor_mode ? 2 : white(fg) ? 0 : 1);
		return;
	}
#endif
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
#ifdef NUGNX_OFFSCREEN
	if (OFF(d)) {
		ob_text(x, y, s, n, white(fg), usebg);
		return;
	}
#endif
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
#ifdef NUGNX_OFFSCREEN
	if (OFF(d)) {
		ob_bitmap(x, y, w, h, bits, xor_mode ? NUG_XOR : !usebg ? (white(fg) ? NUG_CLEAR : NUG_OR) :
			  NUG_COPY, usebg && white(fg));
		return;
	}
#endif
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
		/* (what the SDK's read already -- while drawing, to see if the
		 * window's lease is still ours -- the pipe empty, select won't
		 * say: FrogSurf's scroll bar held went on scrolling, its let go
		 * read that way, till the mouse moved) */
		if (nug_queued()) {
			struct nug_event ne;

			while (nug_queued() && nug_event(&ne, 0) > 0)
				take(&ne);
			continue;
		}
		nug_wait_ready();	/* (the pointer back, if it was taken off to draw) */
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
	if (nug_queued())		/* (read already: see GrGetNextEventTimeout) */
		return 1;
	FD_ZERO(&rd);
	FD_SET(nug_fd(), &rd);
	return select(nug_fd() + 1, &rd, NULL, NULL, &tv) > 0;
}

/*
 * (not Nano-X's) a picture a byte a pixel, the color Macs' palette's
 * (nugpal8.h: FrogFind's FSM8), w x h at x, y, its rows stride apart: into
 * the picture drawn aside (nugnx_off_begin), else the SDK's nug_pix8 -- a
 * 1-bit screen's desktop makes it black and white
 */
void nugnx_pix8(GR_WINDOW_ID wid, int x, int y, int w, int h, const unsigned char *px, int stride)
{
	int k = sdk(wid);

	if (!k || w <= 0 || h <= 0)
		return;
#ifdef NUGNX_OFFSCREEN
	if (OFF(wid) && c8) {
		int r, c0 = x - ox < 0 ? ox - x : 0, c1 = x - ox + w > ow ? ow - (x - ox) : w;

		for (r = 0; r < h && c1 > c0; r++) {
			int yy = y - oy + r;

			if (yy >= 0 && yy < oh)
				memcpy(ob8 + yy * ow + x - ox + c0, px + r * stride + c0, c1 - c0);
		}
		return;
	}
#endif
	nug_pix8(k, x, y, w, h, px, stride);
}
