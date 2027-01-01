/*
 * nugapp.c: the desktop's SDK (nugapp.h), on the wire of nugproto.h.
 * No stdio or malloc: an app built with it can be a few KB.
 */
#include <string.h>
#include <unistd.h>
#include <fcntl.h>
#include <errno.h>
#include <sys/select.h>
#include <poll.h>
#include <sys/mman.h>
#include <linux/fb.h>
#include <linux/input.h>
#ifdef SE30
static void *se30_map(int fd, int *stride);
#endif
#include <sys/ioctl.h>
#include "nugapp.h"
#include "nugproto.h"

/*
 * malloc's sysconf (an app's that uses malloc): it asks for the page size
 * and nothing else, but uClibc's sysconf brings opendir, its config file's
 * parser and with it stdio -- 7 KB of the program for one number. Here,
 * that number; libc's never linked. (A program of its own that needs
 * more than the page size: not one built with this.)
 */
long sysconf(int name)
{
	return name == _SC_PAGESIZE ? 4096 : -1;
}
long __GI_sysconf(int name) __attribute__((alias("sysconf")));

int nug_screen_w, nug_screen_h;

/* (a page of their own, taken by nug_init, not bss: the desktop's own
 * binary has FrogSurf in it, whose bss every desktop process would carry) */
#define OUTSZ	1024
static unsigned char *out, *in;
static int nout, nin, gone;
static int sys_h = 11, sys_asc = 9, mono_w = 6, mono_h = 13, first = 32, count;
static unsigned char widths[224];
static unsigned char used[NP_MAXWIN + 1];

/*
 * Drawing on the screen itself (NUG_DIRECT): while the desktop leases the
 * window (NE_DIRECT 1), fills, patterns, frames and bitmaps go straight
 * into /dev/fb0 here, as the desktop would draw them (the same pixels: its
 * gray lined up with the screen), cut to the window's content. NE_DIRECT
 * 0 takes it back: answered at once (we're in nug_event, not drawing).
 */
static struct { int on, pend, x, y, w, h, noptr, moves, px, py, front; } dr[NP_MAXWIN + 1];
static unsigned lease_gen;		/* (each lease given: one more) */
				/* (front: the NeXT's lease, taken though not drawn in --
				 * the window in front, nothing over it, all the same) */
static void cap_answer(int win, int on, int x, int y);	/* (nug_capture's) */
static int cap_win, cap_early, cap_own;	/* (cap_own: cap_x, cap_y ours, read here) */
static int ptr_win, ptr_x, ptr_y, ptr_b;	/* (the pointer as the desktop last said: its
					 * window, where, the button -- where a capture starts) */
static unsigned char *scr;		/* (mapped at the first lease) */
/*
 * The Plus: the kernel draws the pointer (/dev/kcursor), over our window
 * too -- we only step it aside as we draw (its busy count, and off the
 * screen where we'll draw), and draw none ourselves. (Drawn here, it moved
 * only as fast as the desktop's messages came: over Solitaire it lagged,
 * its bottom half behind its top at the window's edge.)
 */
/* (the kernel's cursor, shared with it: the SDK image's copy, or the
 * project's kernel source) */
#ifdef SE30		/* (the screen as we map it: macfb's /dev/kcursor's struct shared) */
#define MPC_SCREEN(c)	scr
#endif
#if __has_include("macplus_cursor.h")
#include "macplus_cursor.h"
#else
#include "../../src/linux/arch/m68k/include/asm/macplus_cursor.h"
#endif
static struct macplus_cursor *skc;
/*
 * The Amiga (-DAMIGA): the pointer's a hardware sprite, moved by the kernel
 * and shown by the desktop over our windows too -- nothing to draw or to keep
 * off here, only read where it is. Its struct isn't the Plus's, so neither's
 * its device's name.
 */
#ifdef AMIGA
#include "../../src/linux/arch/m68k/include/asm/a500_pointer.h"
static struct a500_pointer *apt;
#endif
static int skc_held;
static int scr_stride;
/*
 * The color Macs' screen (the LC 575's, its desktop COLOR8): a byte a
 * pixel, the palette's index (nugpal8.h: 0 black, 255 white, XOR 0xFF
 * inverts) -- fills and bitmaps drawn so, their 1 bit a pixel made black
 * and white, the gray and dimming as the desktop's own. scr_stride its
 * rows' bytes then.
 */
#if __has_include("nugpal8.h")
#include "nugpal8.h"
#else
#include "../nugpal8.h"
#endif
static int scr8;
static unsigned char dim8[256];

int nug_direct(int win) { return win >= 1 && win <= NP_MAXWIN && dr[win].on; }
int nug_front(int win) { return win >= 1 && win <= NP_MAXWIN && (dr[win].on || dr[win].front); }
int nug_screen_x(int win) { return nug_direct(win) ? dr[win].x : 0; }

/*
 * The pointer, while a window's leased: the desktop doesn't draw it over
 * the window (we draw there), so we do, the part of it that's over the
 * window (the desktop draws the rest), from its moves (NE_MOVE, and the
 * button's events). Taken off before we draw where it is, and put back
 * as nug_event waits; taken off too when the desktop's to draw in the
 * window for us (text, a scroll), and put back once it has (NP_SYNC 3).
 */
static const unsigned short arrow_ink[16] = {
	0x0000, 0x4000, 0x6000, 0x7000, 0x7800, 0x7c00, 0x7e00, 0x7f00,
	0x7f80, 0x7fc0, 0x7c00, 0x6c00, 0x4600, 0x0600, 0x0300, 0x0000,
};
static const unsigned short arrow_mask[16] = {
	0xe000, 0xf000, 0xf800, 0xfc00, 0xfe00, 0xff00, 0xff80, 0xffc0,
	0xffe0, 0xffe0, 0xffe0, 0xff00, 0xff00, 0xef80, 0x0f80, 0x0780,
};
static int p_win, p_x, p_y;		/* (the window it's over, where: its terms) */
static int p_drawn, p_bx, p_sy;		/* (drawn: from byte p_bx, row p_sy) */
static int p_dirty, p_wait;		/* (the desktop to draw for us: not yet) */
/* (text and scrolls sent, not yet drawn: see pend_note) */
#define NPEND	16
static struct { short win, x0, y0, x1, y1; } tpend[NPEND];
static int ntpend, tpend_full;		/* (full: more than NPEND, any fill waits) */
static unsigned tseq, tseq_sent;
static int t6_out;
static void pend_clear(void);
static unsigned char p_under[16][3], p_m[16][3];

static void ptr_off(void)
{
	int r, b;

	if (!p_drawn)
		return;
	for (r = 0; r < 16; r++)
		for (b = 0; b < 3; b++)
			if (p_m[r][b]) {
				unsigned char *q = scr + (p_sy + r) * scr_stride + p_bx + b;

				*q = (*q & ~p_m[r][b]) | (p_under[r][b] & p_m[r][b]);
			}
	p_drawn = 0;
}

static void ptr_on(void)
{
	int w = p_win, x, y, r, b;

#ifdef AMIGA
	if (apt)
		return;
#endif
	if (skc) {			/* (the kernel's: back at its next blank) */
		if (skc_held) {
			skc_held = 0;
			mpc_done(skc);
		}
		return;
	}
	/* (none while the app reads the mouse itself: a card dragged is the
	 * pointer then -- drawn, it stayed where the drag began, put back each
	 * time the card's drawing took it off) */
	if (!w || !dr[w].on || dr[w].noptr || p_drawn || p_dirty || p_wait || !scr || cap_win == w)
		return;
	x = dr[w].x + p_x - 1;		/* (its hot spot: 1, 1) */
	y = dr[w].y + p_y - 1;
	p_bx = x >> 3;
	p_sy = y;
	for (r = 0; r < 16; r++) {
		unsigned int m = (unsigned int)arrow_mask[r] << 8 >> (x & 7);
		unsigned int v = (unsigned int)arrow_ink[r] << 8 >> (x & 7);

		for (b = 0; b < 3; b++) {
			int yy = y + r, bx = p_bx + b, lo = dr[w].x - 8 * bx, hi = lo + dr[w].w;
			unsigned char in, bm, bv, *q;

			p_m[r][b] = 0;
			if (yy < dr[w].y || yy >= dr[w].y + dr[w].h || bx < 0 || bx >= scr_stride ||
			    lo >= 8 || hi <= 0)
				continue;
			/* (only the pixels over the window: the desktop draws the rest) */
			in = (0xff >> (lo > 0 ? lo : 0)) & (0xff << (8 - (hi < 8 ? hi : 8)));
			bm = (m >> (16 - 8 * b)) & in;
			bv = v >> (16 - 8 * b);
			if (!bm)
				continue;
			q = scr + yy * scr_stride + bx;
			p_under[r][b] = *q;
			p_m[r][b] = bm;
			*q = (*q & ~bm) | (bv & bm);
		}
	}
	p_drawn = 1;
}

/*
 * The kernel's pointer, taken off for a drawing of ours, put back as soon
 * as it's done -- not left for the next blank after we next wait: a page
 * loading, drawn a piece at a time between its reads, the pointer was off
 * for most of it and blinked. Only when no one else is drawing on the
 * screen (busy ours alone: the desktop's drawing waits for its blank).
 */
static int skc_erased;

static void skc_back(void)
{
#ifdef SE30	/* (the Plus's not tried: there, the next blank, as before) */
	if (skc && skc_erased && skc_held && skc->busy == 1 && skc->on)
		mpc_update(skc);
#endif
	skc_erased = 0;
}

/* about to draw x0..x1, y0..y1 (the screen's) ourselves: the pointer off it */
static void ptr_guard(int x0, int y0, int x1, int y1)
{
	if (skc) {
		if (!skc_held) {
			mpc_busy(skc);
			skc_held = 1;
		}
		if (skc->drawn && x0 < skc->dx + 24 && x1 > skc->dx && y0 < skc->dy + skc->h &&
		    y1 > skc->dy) {
			mpc_erase(skc);
			skc_erased = 1;
		}
		return;
	}
	if (p_drawn && x0 < 8 * p_bx + 24 && x1 > 8 * p_bx && y0 < p_sy + 16 && y1 > p_sy)
		ptr_off();
}

/* the desktop's to draw in a leased window for us: the pointer off till it has */
static void ptr_desk(int win)
{
	if (nug_direct(win) && win == p_win) {
		ptr_off();
		p_dirty = 1;
	}
}

/* the pointer's at x, y in window win's terms */
static void ptr_at(int win, int x, int y)
{
	if (win != p_win || (x == p_x && y == p_y))
		return;
	ptr_off();
	p_x = x;
	p_y = y;
}

int nug_mods(void)
{
	static int fd = -2;
	char c = 6;			/* (TIOCLINUX 6: the shift state) */

	if (fd == -2)
		fd = open("/dev/tty0", O_RDONLY | O_NOCTTY);
	return fd >= 0 && ioctl(fd, TIOCLINUX, &c) == 0 ? (unsigned char)c : 0;
}

static void direct_answer(int win, int how);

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

/* ---- menus (the bar's while we're in front: nugproto.h's NP_MENUS) ---- */

#ifdef SE30	/* (room: VisualLua's own menus and its program's) */
#define NM_MENUS	10
#define NM_ITEMS	96
#else
#define NM_MENUS	6
#define NM_ITEMS	40
#endif
static char nm_title[NM_MENUS][16];
static int nm_menus;
static struct nm_item {
	short id;
	char key;
	unsigned char flags, menu, std;	/* (std: the standard ones, placed apart) */
	char label[22];
	char sends[4];			/* (nug_item_keys: chosen, these come as typed) */
} nm_items[NM_ITEMS];
static int nm_n, nm_dirty, nm_sent;
static int help_menu = -1;		/* (nug_help's Help menu) */
static char about_name[32];		/* (the app's name: the desktop's, with About) */
static void msg(int op, int win, const short *f, int nf, const void *data, int len);

static struct nm_item *nm_find(int id)
{
	int i;

	for (i = 0; i < nm_n; i++)
		if (nm_items[i].id == id && nm_items[i].label[0])
			return &nm_items[i];
	return NULL;
}

static void nm_add(int menu, const char *label, int id, char key, int flags, int std)
{
	struct nm_item *it;

	if (nm_n == NM_ITEMS || menu < 0 || menu >= nm_menus)
		return;
	it = &nm_items[nm_n++];
	it->menu = menu;
	it->std = std;
	if (!label || !strcmp(label, "-")) {	/* (a line between) */
		it->id = 0;
		it->key = 0;
		it->flags = 0;
		it->label[0] = 0;
	} else {
		it->id = id;
		it->key = key >= 'a' && key <= 'z' ? key - 32 : key;
		it->flags = flags;
		it->sends[0] = 0;
		strncpy(it->label, label, sizeof(it->label) - 1);
		it->label[sizeof(it->label) - 1] = 0;
	}
	nm_dirty = 1;
}

int nug_menu(const char *title)
{
	if (nm_menus == NM_MENUS)
		return -1;
	strncpy(nm_title[nm_menus], title, sizeof(nm_title[0]) - 1);
	nm_dirty = 1;
	return nm_menus++;
}

void nug_item(int menu, const char *label, int id, char key)
{
	/* (a standard Edit item added by the app: it lays out Edit itself --
	 * the SDK's own Edit items out, the app's in its order) */
	if (menu == NUG_EDIT && id >= NPM_UNDO && id <= NPM_SELALL) {
		int i, j;

		for (i = j = 0; i < nm_n; i++)
			if (!(nm_items[i].std && nm_items[i].menu == NUG_EDIT))
				nm_items[j++] = nm_items[i];
		nm_n = j;
	}
	nm_add(menu, label, id, key, id >= NPM_UNDO && id <= NPM_SELALL ? 0 : NPM_ON, 0);
}

static void nm_flag(int id, int bit, int on)
{
	struct nm_item *it = nm_find(id);
	int f;

	if (!it)
		return;
	f = on ? it->flags | bit : it->flags & ~bit;
	if (f == it->flags)
		return;
	it->flags = f;
	if (nm_dirty || !nm_sent)
		return;			/* (the whole goes soon anyway) */
	{
		short fl[2] = { id, f };

		msg(NP_MENUITEM, 0, fl, 2, NULL, 0);
	}
}

/* an item that, chosen, comes as keys typed (a game's New Game: its N key) */
void nug_item_keys(int menu, const char *label, char key, const char *sends)
{
	static int next = 0x7e00;	/* (ids of their own) */

	nug_item(menu, label, next, key);
	if (nm_n && nm_items[nm_n - 1].id == next)
		strncpy(nm_items[nm_n - 1].sends, sends, sizeof(nm_items[0].sends) - 1);
	next++;
}

/* a menu of yours emptied, to be filled again (a list that changes) */
void nug_menu_clear(int menu)
{
	int i, j;

	if (menu < 2 || menu >= nm_menus)	/* (not File or Edit) */
		return;
	for (i = j = 0; i < nm_n; i++)
		if (nm_items[i].menu != menu)
			nm_items[j++] = nm_items[i];
	nm_n = j;
	nm_dirty = 1;
}

int nug_menus(void) { return nm_menus; }

void nug_menus_keep(int n)
{
	int i, j;

	if (n < 2)
		n = 2;
	if (n >= nm_menus)
		return;
	for (i = j = 0; i < nm_n; i++)
		if (nm_items[i].menu < n || nm_items[i].menu == help_menu)
			nm_items[j++] = nm_items[i];
	nm_n = j;
	if (help_menu >= n) {		/* (Help kept: in the first place free) */
		memcpy(nm_title[n], nm_title[help_menu], sizeof(nm_title[0]));
		for (i = 0; i < nm_n; i++)
			if (nm_items[i].menu == help_menu)
				nm_items[i].menu = n;
		help_menu = n++;
	}
	nm_menus = n;
	nm_dirty = 1;
}

void nug_menus_own(void)
{
	nm_n = 0;
	nm_menus = 2;
	help_menu = -1;
	nm_dirty = 1;
}

void nug_item_enable(int id, int on) { nm_flag(id, NPM_ON, on); }
void nug_item_check(int id, int on) { nm_flag(id, NPM_CHECK, on); }

/* File and Edit, with their standard items (nug_init) */
static void nm_defaults(void)
{
	nug_menu("File");
	nug_menu("Edit");
	nm_add(NUG_FILE, "Close", NPM_CLOSE, 'W', NPM_ON, 1);	/* (Quit's the desktop's,
							 * in the application menu) */
	nm_add(NUG_EDIT, "Undo", NPM_UNDO, 'Z', 0, 1);
	nm_add(NUG_EDIT, "-", 0, 0, 0, 1);
	nm_add(NUG_EDIT, "Cut", NPM_CUT, 'X', 0, 1);
	nm_add(NUG_EDIT, "Copy", NPM_COPY, 'C', 0, 1);
	nm_add(NUG_EDIT, "Paste", NPM_PASTE, 'V', 0, 1);
	nm_add(NUG_EDIT, "Clear", NPM_CLEAR, 0, 0, 1);
}

/* (all of them to the desktop: File's own items above Close, Edit's
 * below its standard ones) */
static void nm_send(void)
{
	static unsigned char b[NM_ITEMS * 26 + NM_MENUS * 18];
	int m, pass, i, n = 0, k;

	for (k = 0; k < nm_menus; k++) {
		int tl;

		/* (Help, nug_help's, the last) */
		m = help_menu < 0 || k < help_menu ? k : k < nm_menus - 1 ? k + 1 : help_menu;
		tl = strlen(nm_title[m]);

		if (n + 2 + tl > (int)sizeof(b) || n + 2 + tl > NP_MAX - 4)
			break;
		b[n++] = NPM_MENU;
		b[n++] = tl;
		memcpy(b + n, nm_title[m], tl);
		n += tl;
		for (pass = 0; pass < 2; pass++)
			for (i = 0; i < nm_n; i++) {
				struct nm_item *it = &nm_items[i];
				int l = strlen(it->label);

				if (it->menu != m || it->std != (m == NUG_FILE ? pass : !pass))
					continue;
				if (n + 5 + l > (int)sizeof(b) || n + 5 + l > NP_MAX - 4)
					break;	/* (a longer message isn't sent at all) */
				b[n++] = it->id >> 8;
				b[n++] = it->id;
				b[n++] = it->key;
				b[n++] = it->flags;
				b[n++] = l;
				memcpy(b + n, it->label, l);
				n += l;
			}
	}
	msg(NP_MENUS, 0, NULL, 0, b, n);
	nm_dirty = 0;
	nm_sent = 1;
}

void nug_show(void)
{
	/* (the flag down first: nm_send's msg may come back here with the
	 * buffer still full -- and sent the menus again, and again, till the
	 * stack ran into the data: FrogSurf on the Plus) */
	if (nm_dirty) {
		nm_dirty = 0;
		nm_send();
	}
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

static void game_mode(int on);

static int field(const unsigned char *m, int i)
{
	return (short)(m[4 + 2 * i] << 8 | m[5 + 2 * i]);
}

static int min_(int a, int b) { return a < b ? a : b; }
static int max_(int a, int b) { return a > b ? a : b; }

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
		if (len >= 20 + field(in, 7) + 8)	/* (a desktop that says its pattern) */
			memcpy(nug_desk_pat, in + 20 + field(in, 7), 8);
		e->type = -1;			/* (not the app's) */
		break;
	case NE_DOWN: e->type = NUG_DOWN; e->clicks = field(in, 2); ptr_b = 1; goto ptr;
	case NE_UP: e->type = NUG_UP; ptr_b = 0; goto ptr;
	case NE_MENU: {
		struct nm_item *it = nm_find(field(in, 0));

		e->type = NUG_MENU;
		e->x = field(in, 0);
		if (e->x == NPM_ABOUT && len > 6) {	/* (About: the app's name, the desktop's) */
			int n = len - 6 < (int)sizeof(about_name) - 1 ? len - 6 : (int)sizeof(about_name) - 1;

			memcpy(about_name, in + 6, n);
			about_name[n] = 0;
		}
		if (it && it->sends[0]) {	/* (nug_item_keys's: as typed) */
			e->type = NUG_KEY;
			e->n = strlen(it->sends);
			memcpy(e->key, it->sends, e->n);
		}
		break;
	}
	case NE_MOVE:
	case NE_DRAG:
		/* (the same window's next ones, already here: the last -- each
		 * would be a frame of a game's catching up) */
		while (nin >= len + 8) {
			unsigned char *n = in + len;
			int l = n[0] << 8 | n[1];

			if (l != 8 || n[2] != in[2] || n[3] != in[3])
				break;
			memmove(in, n, nin - len);
			nin -= len;
		}
		e->type = in[2] == NE_DRAG ? NUG_DRAG :
			  e->win >= 1 && e->win <= NP_MAXWIN && dr[e->win].moves ? NUG_MOVE : -1;
		ptr_b = in[2] == NE_DRAG;
	ptr:
		ptr_at(e->win, field(in, 0), field(in, 1));
		ptr_win = e->win, ptr_x = field(in, 0), ptr_y = field(in, 1);
		if (cap_win && e->win == cap_win) {	/* (the mouse read here: the desktop's
							 * own of it, till it's let us have it, late) */
			e->type = -1;
			break;
		}
		goto xy;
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
		/* (the same window's next ones, already here: one, around all of
		 * them -- each would be the app drawing it all again) */
		while (nin >= len + 12) {
			unsigned char *n = in + len;
			int l = n[0] << 8 | n[1];

			if (l != 12 || n[2] != NE_EXPOSE || n[3] != in[3])
				break;
			e->x = min_(e->x, (short)(n[4] << 8 | n[5]));
			e->y = min_(e->y, (short)(n[6] << 8 | n[7]));
			e->x1 = max_(e->x1, (short)(n[8] << 8 | n[9]));
			e->y1 = max_(e->y1, (short)(n[10] << 8 | n[11]));
			memmove(n, n + l, nin - len - l);
			nin -= l;
		}
		break;
	case NE_DONE:
		e->type = NUG_DONE;
		e->x = field(in, 0);
		if (e->x == 3) {		/* (ours: the desktop's drawn for us) */
			e->type = -1;
			if (p_wait)
				p_wait--;
		}
		if (e->x == 6) {		/* (ours: the text sent then's drawn) */
			e->type = -1;
			t6_out = 0;
			if (tseq_sent == tseq)
				pend_clear();
		}
		if (e->x == 5) {		/* (ours: a lease's start, see NE_DIRECT) */
			int w;

			e->type = -1;
			for (w = 1; w <= NP_MAXWIN; w++)
				if (dr[w].pend) {
					dr[w].pend = 0;
					dr[w].on = 1;
					lease_gen++;	/* (nug_pix8_diff's: the screen there maybe not ours since) */
					ptr_off();
					p_win = w;
					p_x = dr[w].px;
					p_y = dr[w].py;
				}
		}
		break;
	case NE_FULL:			/* (nug_fullscreen's: late, or given back) */
		e->type = -1;
		if (!field(in, 0))
			game_mode(0);
		break;
	case NE_CAPTURE:
		e->type = -1;			/* (the SDK's own) */
		cap_answer(e->win, field(in, 0), field(in, 1), field(in, 2));
		break;
	case NE_DIRECT:
		e->type = -1;			/* (the SDK's own) */
		if (e->win < 1 || e->win > NP_MAXWIN)
			break;
		if (!field(in, 0)) {
			if (e->win == p_win)
				ptr_off();
			dr[e->win].on = dr[e->win].pend = dr[e->win].front = 0;
			direct_answer(e->win, 0);
			break;
		}
		if (!scr) {
			int fd = open("/dev/fb0", O_RDWR);
			void *p;

			scr_stride = (nug_screen_w + 7) / 8;
#ifdef NEXT
			/* (the NeXT's screen isn't 1 bit a pixel: the desktop draws
			 * it all, from its own picture -- the lease kept only as
			 * word that the window's in front: nug_front) */
			(void)p;
			if (fd >= 0)
				close(fd);
			dr[e->win].front = 1;
			break;
#elif defined(SE30)
			/* (the SE/30's screen 0x40 into its page: mapped from the
			 * page, the screen that far in) */
			p = se30_map(fd, &scr_stride);
			{
				struct fb_var_screeninfo v;

				scr8 = fd >= 0 && !ioctl(fd, FBIOGET_VSCREENINFO, &v) && v.bits_per_pixel == 8;
				if (scr8)
					pal8_dim(dim8);
			}
#else
			p = fd < 0 ? MAP_FAILED : mmap(NULL, scr_stride * nug_screen_h,
						      PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
#endif
			if (fd >= 0)
				close(fd);
			if (p == MAP_FAILED) {	/* (not to be: through the desktop) */
				direct_answer(e->win, 2);
				break;
			}
			scr = p;
			{	/* (the kernel's pointer, if it's there) */
#ifdef SE30		/* (the SE/30's: its page mapped -- the desktop owns it) */
				int kf = open("/dev/kcursor", O_RDWR);

#ifndef __m68k__	/* (the PowerPC card's: the desktop's pointer, its page a file) */
				if (kf < 0)
					kf = open("/tmp/.kcursor", O_RDWR);
#endif
				if (kf >= 0) {
					void *km = mmap(NULL, 4096, PROT_READ | PROT_WRITE, MAP_SHARED, kf, 0);

					if (km != MAP_FAILED && ((struct macplus_cursor *)km)->on)
						skc = km;	/* (the desktop's on: it's drawing) */
					close(kf);
				}
#elif defined(AMIGA)
				int kf = open("/dev/pointer", O_RDONLY | O_CLOEXEC);
				struct a500_pointer *c;

				if (kf >= 0) {
					if (read(kf, &c, sizeof(c)) == sizeof(c))
						apt = c;
					close(kf);
				}
#else
				int kf = open("/dev/kcursor", O_RDONLY);
				struct macplus_cursor *c;

				if (kf >= 0) {
					if (read(kf, &c, sizeof(c)) == sizeof(c))
						skc = c;
					close(kf);
				}
#endif
			}
		}
		dr[e->win].x = field(in, 1);
		dr[e->win].y = field(in, 2);
		dr[e->win].w = field(in, 3);
		dr[e->win].h = field(in, 4);
		dr[e->win].px = len >= 4 + 14 ? field(in, 5) : -100;	/* (the pointer) */
		dr[e->win].py = len >= 4 + 14 ? field(in, 6) : -100;
		/* (drawn here only once the desktop has drawn what we sent it
		 * before: NE_DONE 5 -- else a fill still on its way there could
		 * land after ours, over it: a ball's old place drawn again) */
		dr[e->win].pend = 1;
		{
			short f[1] = { 5 };

			msg(NP_SYNC, 0, f, 1, NULL, 0);
			nug_show();
		}
		break;
	case NE_CLOSED:
		e->type = NUG_CLOSED;
		if (len >= 6 && field(in, 0) == 1)
			e->x = 1;		/* (NUG_ASK_CLOSE: asked, still open) */
		else if (e->win <= NP_MAXWIN) {
			used[e->win] = 0;
			if (e->win == p_win)
				p_win = 0, p_drawn = 0;
		}
		break;
	default:
		e->type = -1;
	}
	memmove(in, in + len, nin - len);
	nin -= len;
	return 1;
}

/*
 * Reading the desktop's messages: nb, without waiting. A look for events
 * without a wait was a poll and then a read, two system calls, each turn
 * of a game's loop; now the pipe's left non-blocking while the looks go
 * on (one fcntl when it changes, not each time) and the read alone looks.
 */
static int nb_on;

static int rd(int nb)
{
	int n;

	if (nb != nb_on) {
		fcntl(NP_FROM, F_SETFL, nb ? O_NONBLOCK : 0);
		nb_on = nb;
	}
	n = read(NP_FROM, in + nin, NP_MAX - nin);
	if (n < 0 && errno == EAGAIN)
		return -2;			/* (nothing there) */
	return n;
}

/*
 * The window's lease taken back, looked for in what's come (without
 * waiting) before a big bitmap's drawn on the screen itself: a game in a
 * long frame (all of its table again, a few tiles) read it only after, the
 * desktop had waited long enough and drawn there, and the frame's rest
 * went on top -- left there once the window closed. Answered at once; the
 * message passed over when it's reached (the rest kept, in order).
 */
#define NE_DONE_HERE	0xff		/* (not one of the desktop's) */

/* (the screen's blanks so far, macplusfb's count: 0 if it's not had, the Lisa) */
#define MACPLUSFB_VBLADDR_	_IOR('F', 0x95, unsigned long)

/* the kernel's totals of the mouse's moves (x, y: right, down) and its
 * button (bit 0 down, the rest its changes' count), at each blank, read in
 * place -- after the blanks' count, where the Plus's kernel has them (not
 * the Lisa's): nug_capture's mouse with no system call, and none of its
 * moves through the input layer meanwhile (game mode 3) */
static volatile long *kms;

/*
 * The count itself, where it's read: the Plus's kernel's own (no MMU: its
 * address, MACPLUSFB_VBLADDR); the NeXT's, a page of nextfb's mapped here,
 * read only (its offset NEXTFB_VBL_OFF). NULL: none (the Lisa).
 */
#define NEXTFB_VBL_OFF	0x01000000

volatile unsigned long *nug_vbl_counter(void)
{
	static volatile unsigned long *p;
	static int tried;

	if (!tried) {
		int fd = open("/dev/fb0", O_RDWR | O_CLOEXEC);
		unsigned long a = 0;

		tried = 1;
		if (fd >= 0) {
#if defined(NEXT) || defined(SE30)	/* (the SE/30's macfb: the same page) */
			void *m = mmap(NULL, 4096, PROT_READ, MAP_SHARED, fd, NEXTFB_VBL_OFF);

			(void)a;
			if (m != MAP_FAILED)
				p = m;
#else
			if (ioctl(fd, MACPLUSFB_VBLADDR_, &a) == 0 && a) {
				p = (volatile unsigned long *)a;
				if (p[3] == 0x4E4D5331)	/* ("NMS1": the mouse's totals after) */
					kms = (volatile long *)(p + 4);
			}
#endif
			close(fd);
		}
	}
	return p;
}

static int vbl_count(unsigned long *v)
{
	volatile unsigned long *p = nug_vbl_counter();

	if (!p)
		return 0;
	*v = *p & 0x7fffffff;		/* (its top bit a flag) */
	return 1;
}

static unsigned long rd_v = ~0UL;	/* (the blank the desktop's messages were last
					 * read in, by lease_peek or nug_event's look:
					 * a game's frame read them three or four
					 * times, a system call each, half a ms) */

static void lease_peek(void)
{
	unsigned long v;
	int p, len, n, fresh = 1;

	if (vbl_count(&v)) {		/* (read in this blank or the last -- the last
					 * three, while a game reads the mouse here:
					 * enough, the desktop waits LEASE_WAIT -- 300
					 * ms, the SE/30's 80 -- to see the lease's
					 * given back) */
		fresh = v - rd_v >= (cap_win ? 4 : 2);
		if (fresh)
			rd_v = v;
	}
	if (nin < NP_MAX && fresh) {
		n = rd(1);
		if (n > 0)
			nin += n;
		else if (n == 0)
			gone = 1;
	}
	for (p = 0; p + 6 <= nin; p += len) {
		len = in[p] << 8 | in[p + 1];
		if (len < 4 || p + len > nin)
			break;
		if (in[p + 2] == NE_DIRECT && len >= 6 && !field(in + p, 0) &&
		    in[p + 3] >= 1 && in[p + 3] <= NP_MAXWIN) {
			int w = in[p + 3];

			if (w == p_win)
				ptr_off();
			dr[w].on = dr[w].pend = dr[w].front = 0;
			direct_answer(w, 0);
			in[p + 2] = NE_DONE_HERE;
		}
	}
}

/*
 * The mouse read here (nug_capture): its PS/2 packets (mousedev's: the
 * button, dx, dy up), moved as the desktop moves its pointer (one for
 * one), kept inside the window; made the events the desktop would send,
 * a few at a time in cap_q (a button's change first where it was, then
 * the moves after it as one).
 */
static int cap_fd = -1, cap_want, cap_x, cap_y, cap_b, cap_n, cap_moved;
static long cap_tx, cap_ty, cap_tb;	/* (kms as last read) */
static unsigned char cap_pk[3];
static struct nug_event cap_q[6];
static int cap_qn;

/* (the blanks since the last read with moves in it, 1 to 4: macplusfb's
 * count; not had (the Lisa), 1) */
static unsigned long cap_vbl_last;

static int cap_blanks(void)
{
	unsigned long v;
	int n;

	if (!vbl_count(&v))
		return 1;
	if (!cap_vbl_last)
		cap_vbl_last = v - 1;
	n = (long)(v - cap_vbl_last);
	cap_vbl_last = v;
	return n < 1 ? 1 : n > 4 ? 4 : n;
}

static void cap_push(int type)
{
	struct nug_event *q;

	if (type == NUG_MOVE || type == NUG_DRAG) {	/* (one move: the last) */
		if (cap_qn && (cap_q[cap_qn - 1].type == NUG_MOVE || cap_q[cap_qn - 1].type == NUG_DRAG)) {
			cap_q[cap_qn - 1].x = cap_x, cap_q[cap_qn - 1].y = cap_y;
			return;
		}
	}
	if (cap_qn == (int)(sizeof(cap_q) / sizeof(cap_q[0])))
		return;
	q = &cap_q[cap_qn++];
	memset(q, 0, sizeof(*q));
	q->type = type;
	q->win = cap_win;
	q->x = cap_x, q->y = cap_y;
	q->clicks = type == NUG_DOWN;
}

/* (a move as the desktop's pointer makes it: Nano-X's acceleration, the
 * kernel's cursor's -- the mouse read here went no further than its raw
 * counts, slower than the pointer for the same hand. Over n blanks' worth
 * of moves at once (a frame missed: the kernel's reports of 2 blanks
 * merged), its threshold n times as far -- the speed's, not the batch's:
 * else a missed frame's move, two blanks' counts as one fast flick, went
 * more than twice as far, the paddle jumped) */
static int cap_accel(int d, int n)
{
	int a = d < 0 ? -d : d, t = 5 * n;

#ifdef AMIGA
	return d;			/* (its pointer moves as the mouse does) */
#endif
	if (a > t)
		a = t + (a - t) * 3;
	return d < 0 ? -a : a;
}

/* (what's come so far dropped: from here on, only what comes) */
static void cap_drain(void)
{
	unsigned char b[48];
	unsigned long v;

	if (vbl_count(&v) && kms) {
		cap_tx = kms[0], cap_ty = kms[1], cap_tb = kms[2];
		return;
	}
	while (read(cap_fd, b, sizeof(b)) > 0)
		;
}

static void cap_clamp(void)
{
	if (cap_x < 0)
		cap_x = 0;
	if (cap_x >= dr[cap_win].w)
		cap_x = dr[cap_win].w - 1;
	if (cap_y < 0)
		cap_y = 0;
	if (cap_y >= dr[cap_win].h)
		cap_y = dr[cap_win].h - 1;
}

/* (from the kernel's totals: the button first, where it was, then the
 * moves, as one) */
static void cap_read_kms(void)
{
	long dx = kms[0] - cap_tx, dy = kms[1] - cap_ty, b = kms[2];

	cap_tx += dx, cap_ty += dy;
	if (b != cap_tb) {
		int down = b & 1;

		if (down == cap_b) {	/* (down and up again, or up and down, between
					 * two looks: a click) */
			cap_push(cap_b ? NUG_UP : NUG_DOWN);
			cap_push(cap_b ? NUG_DOWN : NUG_UP);
		} else
			cap_push(down ? NUG_DOWN : NUG_UP);
		cap_b = down;
		cap_tb = b;
	}
	if (dx || dy) {
		int nb = cap_blanks();

		cap_x += cap_accel((int)dx, nb);
		cap_y += cap_accel((int)dy, nb);
		cap_clamp();
		cap_push(cap_b ? NUG_DRAG : NUG_MOVE);
	}
}

static void cap_read(void)
{
	unsigned char b[48];
	int n, i, nb = 0;

	if (!cap_win || cap_fd < 0)
		return;
	if (kms) {
		cap_read_kms();
		return;
	}
	while ((n = read(cap_fd, b, sizeof(b))) > 0) {
		for (i = 0; i < n; i++) {
			if (cap_n == 0 && !(b[i] & 8))
				continue;	/* (not a packet's start) */
			cap_pk[cap_n++] = b[i];
			if (cap_n < 3)
				continue;
			cap_n = 0;
			if ((cap_pk[0] & 1) != cap_b) {
				if (cap_moved)
					cap_push(cap_b ? NUG_DRAG : NUG_MOVE);
				cap_moved = 0;
				cap_b = cap_pk[0] & 1;
				cap_push(cap_b ? NUG_DOWN : NUG_UP);
			}
			if (!nb)
				nb = cap_blanks();
			cap_x += cap_accel((signed char)cap_pk[1], nb);
			cap_y -= cap_accel((signed char)cap_pk[2], nb);
			cap_clamp();
			cap_moved = 1;
		}
		if (n < (int)sizeof(b))
			break;
	}
	if (cap_moved)
		cap_push(cap_b ? NUG_DRAG : NUG_MOVE);
	cap_moved = 0;
}

static void cap_send(int win, int on)
{
	short f[3] = { on, cap_x, cap_y };

	msg(NP_CAPTURE, win, f, on ? 1 : 3, NULL, 0);
	nug_show();
}

void nug_capture(int win, int on)
{
	if (on) {
		if (cap_win == win || !nug_direct(win))
			return;
		if (cap_fd < 0)
			cap_fd = open("/dev/input/mice", O_RDONLY | O_NONBLOCK);
		if (cap_fd < 0)
			return;
		cap_want = win;
		ptr_off();		/* (ours off: the app's own mouse from now) */
		if (ptr_win == win) {	/* (read here at once, from where the desktop last
					 * had it, the button as it was: its answer comes a
					 * moment later -- a card dragged jumped meanwhile) */
			cap_drain();
			cap_win = win;
			cap_x = ptr_x, cap_y = ptr_y, cap_b = ptr_b;
			if (skc && skc->on) {	/* (where the pointer is now, the kernel's:
						 * the moves since the press -- the desktop's
						 * word of it a moment late -- not dropped, a
						 * card dragged left behind them, under where
						 * the pointer had gone) */
				cap_x = skc->x - dr[win].x, cap_y = skc->y - dr[win].y;
				cap_clamp();
			}
#ifdef AMIGA
			if (apt) {		/* (the same) */
				cap_x = apt->x - dr[win].x, cap_y = apt->y - dr[win].y;
				cap_clamp();
			}
#endif
			cap_n = cap_moved = cap_qn = 0;
			cap_early = cap_own = 1;
		}
		cap_send(win, 1);
		return;
	}
	cap_want = 0;
	if (cap_win == win) {
		cap_send(win, 0);
		cap_win = 0;
		cap_qn = 0;
	}
}

int nug_captured(int win) { return win && cap_win == win; }

#ifdef SE30
/*
 * (The SE/30: no kernel's totals of the mouse, as the Plus's macplusfb has
 * after its blanks' count -- kept here instead, as they'd be there, from
 * /dev/input/mice's packets: x, y, and the button's state in bit 0 with
 * its changes counted above it. The desktop doesn't read the mouse while a
 * game has the screen.)
 */
static long se_ms[3];
static int se_mfd = -2, se_n;
static unsigned char se_pk[3];

static void se30_mice(void)
{
	unsigned char b[48];
	int n, i;

	if (se_mfd == -2)
		se_mfd = open("/dev/input/mice", O_RDONLY | O_NONBLOCK | O_CLOEXEC);
	while (se_mfd >= 0 && (n = read(se_mfd, b, sizeof(b))) > 0)
		for (i = 0; i < n; i++) {
			int down;

			if (se_n == 0 && !(b[i] & 8))
				continue;	/* (not a packet's start) */
			se_pk[se_n++] = b[i];
			if (se_n < 3)
				continue;
			se_n = 0;
			se_ms[0] += (signed char)se_pk[1];
			se_ms[1] -= (signed char)se_pk[2];
			down = se_pk[0] & 1;
			if (down != (se_ms[2] & 1))
				se_ms[2] = (((se_ms[2] >> 1) + 1) << 1) | down;
		}
}
#endif

int nug_button(void)
{
	unsigned long v;

#ifdef SE30
	se30_mice();
	if (se_mfd >= 0)
		return se_ms[2] & 1;
#endif
	if (!vbl_count(&v) || !kms)
		return -1;
	return kms[2] & 1;
}

/* (asleep till then -- macplusfb's MACPLUSFB_WAITVBL: a look in a loop
 * till the count moved kept the processor, and the desktop, woken by the
 * mouse or by what we'd asked it, waited a scheduler's slice, 100 ms here,
 * for it: a card dragged in Solitaire moved only then. Its file kept open:
 * closed, it would end game mode) */
#define MACPLUSFB_WAITVBL_	_IOW('F', 0x93, unsigned long)

int nug_blank(void)
{
	static int bfd = -2;
	unsigned long v, w;

	if (!vbl_count(&v))
		return 0;
	if (bfd == -2)
		bfd = open("/dev/fb0", O_RDWR | O_CLOEXEC);
	if (bfd >= 0 && ioctl(bfd, MACPLUSFB_WAITVBL_, v) == 0) {
		vbl_count(&w);
		if (w != v)
			return 1;
	}
#if defined(NEXT) || defined(SE30)	/* (never a look in a loop here: asleep, WAITVBL) */
	return 1;
#endif
	do
		vbl_count(&w);
	while (w == v);
	return 1;
}

int nug_mouse(int *dx, int *dy, int *down, int *presses)
{
	static long lx, ly, lb;
	static int started;
	unsigned long v;
	long x, y, b, c;

	*dx = *dy = *down = *presses = 0;
#ifdef SE30
	se30_mice();
	if (se_mfd < 0)
		return 0;
	(void)v;
	x = se_ms[0], y = se_ms[1], b = se_ms[2];
#else
	if (!vbl_count(&v) || !kms)
		return 0;
	x = kms[0], y = kms[1], b = kms[2];
#endif
	if (!started) {
		started = 1;
		lx = x, ly = y, lb = b;
		*down = b & 1;
		return 1;
	}
	*dx = (int)(x - lx), *dy = (int)(y - ly);
	c = (b >> 1) - (lb >> 1);		/* (its changes since: down and up in turn) */
	if (c < 0)
		c = 0;
	*presses = (int)(lb & 1 ? c >> 1 : (c + 1) >> 1);
	*down = b & 1;
	lx = x, ly = y, lb = b;
	return 1;
}

int nug_pointer(int win, int *x, int *y)
{
#ifdef AMIGA
	if (!apt || !apt->on || !nug_direct(win))
		return 0;
	*x = apt->x - dr[win].x;
	*y = apt->y - dr[win].y;
	return 1;
#endif
	if (!skc || !skc->on || !nug_direct(win))
		return 0;
	*x = skc->x - dr[win].x;
	*y = skc->y - dr[win].y;
	return 1;
}

/*
 * Game mode, while the screen's ours: the system's tick half as often
 * (macplusfb's MACPLUSFB_GAME) -- some 5% more of the machine for the app.
 * Over when it's given back, or the app's gone (the kernel's, as the
 * screen's file closes).
 */
#define MACPLUSFB_GAME	_IOW('F', 0x94, int)
static int game_fd = -1;

static void game_mode(int on)
{
	if (on && game_fd < 0 && (game_fd = open("/dev/fb0", O_RDWR | O_CLOEXEC)) >= 0)
		ioctl(game_fd, MACPLUSFB_GAME, on);
	else if (!on && game_fd >= 0) {
		ioctl(game_fd, MACPLUSFB_GAME, 0);
		close(game_fd);
		game_fd = -1;
	}
}

/* (a game in a window, its mouse read here: the tick half as often meanwhile
 * as in full screen, the mouse's moves still every blank -- 2 to the
 * kernel. Not over a full screen's own) */
void nug_game(int on)
{
	unsigned long v;

	if (on && game_fd < 0)
		game_mode(cap_win && vbl_count(&v) && kms ? 3 : 2);	/* (3: none of the
								 * mouse's moves to the input
								 * layer: read from kms -- only
								 * with the mouse ours, else the
								 * desktop's pointer froze) */
	else if (!on && game_fd >= 0)
		game_mode(0);
}

/*
 * The whole screen, the app's (on), or given back: 1 if it's ours now. It
 * waits for the desktop's answer (NE_FULL), the events before it kept.
 */
#ifdef SE30
/* (the SE/30's screen, mapped: 0x40 into its page -- the page mapped, the
 * screen that far in; its rows' length to *stride) */
static void *se30_map(int fd, int *stride)
{
	struct fb_fix_screeninfo fx;
	unsigned long off = 0;
	void *p;

	if (fd >= 0 && !ioctl(fd, FBIOGET_FSCREENINFO, &fx)) {
		off = fx.smem_start & 0xFFF;
		*stride = fx.line_length;
	}
	p = fd < 0 ? MAP_FAILED : mmap(NULL, *stride * nug_screen_h + off,
				      PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
	return p == MAP_FAILED ? p : (char *)p + off;
}

/*
 * Full screen's two pages, as the Plus's (its main and alternate screens,
 * flipped): the SE/30's screen is one, so both are here in memory, and a
 * page shown is copied to the screen -- only the longs that differ from
 * what's there (a copy of it kept: what the screen shows), so nothing
 * that's the same is drawn again. On a color screen (8 bits a pixel, 640 x
 * 480: the Color Classic's, the PowerPC card's) the pages are still the
 * Plus's 1-bit 512 x 342, each changed long drawn there as 32 pixels,
 * black or white, in the middle, black round it.
 */
static unsigned long pg_buf[3][NUG_PAGE / 4];	/* the two pages; what's on the screen */
static unsigned long *pg_mem[3];
static volatile unsigned long *pg_scr;
static int pg_fd = -1, pg_full;
static int pg_s8, pg_h8;			/* (8 bits: the screen's rows' bytes, its height) */
static long pg_off8;				/* (and where the page's corner is in it) */

/* (a long of the page, its 32 pixels: a nibble's four bytes at a time) */
static void pg_long8(unsigned char *d, unsigned long v)
{
	static const unsigned char px[2] = { PAL8_WHITE, PAL8_BLACK };
	static unsigned long nib[16];
	static int made;
	int i;

	if (!made && (made = 1))
		for (i = 0; i < 16; i++)
			nib[i] = (unsigned long)px[i >> 3 & 1] << 24 | (unsigned long)px[i >> 2 & 1] << 16 |
				 (unsigned long)px[i >> 1 & 1] << 8 | px[i & 1];
	for (i = 28; i >= 0; i -= 4, d += 4) {
		unsigned long w = nib[v >> i & 15];

		memcpy(d, &w, 4);		/* (big-endian, both CPUs: the bytes in order) */
	}
}

int nug_pages(unsigned char **p0, unsigned char **p1)
{
	int i, stride = 64;

	if (!pg_scr) {
		void *p;

		if (pg_fd < 0)
			pg_fd = open("/dev/fb0", O_RDWR);
		p = se30_map(pg_fd, &stride);
		if (p == MAP_FAILED)
			return 0;
		if (stride != 64) {	/* (a color screen's: 8 bits, room for the page) */
			struct fb_var_screeninfo v;

			if (ioctl(pg_fd, FBIOGET_VSCREENINFO, &v) || v.bits_per_pixel != 8 ||
			    v.xres < 512 || v.yres < 342 || (int)v.yres > nug_screen_h) {
				munmap(p, stride * nug_screen_h);
				return 0;
			}
			pg_s8 = stride;
			pg_h8 = v.yres;
			pg_off8 = (long)(v.yres - 342) / 2 * stride + (v.xres - 512) / 2;
		}
		pg_scr = p;
	}
	for (i = 0; i < 3; i++)
		pg_mem[i] = pg_buf[i];
	pg_full = 1;			/* (the first shown: all of it) */
	*p0 = (unsigned char *)pg_mem[0];
	*p1 = (unsigned char *)pg_mem[1];
	return 1;
}

/*
 * (page n shown, as MACPLUSFB_PAGE: the Plus's from the next blank, the
 * game waiting for it before it draws in the other. Here the copy waits
 * for the blank instead -- the SE/30's own, its beam at the top, the copy
 * ahead of it all the way down: no tear -- and answers the count before
 * it, so the game's own wait is over at once.)
 */
int nug_present(void)
{
	static int no;
	int r;

	if (no)
		return -1;
	if (pg_fd < 0)
		pg_fd = open("/dev/fb0", O_RDWR);
	r = pg_fd < 0 ? -1 : ioctl(pg_fd, _IO('F', 0x95));	/* (MACFB_PRESENT) */
	if (r < 0)
		no = 1;
	return r;
}

unsigned long nug_page_show(int n)
{
	unsigned long *a = pg_mem[n & 1], *c = pg_mem[2], v = 0;
	volatile unsigned long *s = pg_scr;
	static int flips = -1;		/* (the card flips its pages itself: nug_present) */
	int i;

	if (!s || !a)
		return 0;
	if (flips < 0)
		flips = pg_s8 && nug_present() == 1;
	if (!flips && ioctl(pg_fd, _IOR('F', 0x91, unsigned long), &v) == 0)	/* (MACPLUSFB_VBLS) */
		ioctl(pg_fd, _IOW('F', 0x93, unsigned long), v);	/* (MACPLUSFB_WAITVBL) */
	if (pg_s8) {			/* (8 bits: each long 32 pixels) */
		unsigned char *s8 = (unsigned char *)s;

		if (pg_full)		/* (the first: black round the page) */
			for (i = 0; i < pg_h8; i++)
				memset(s8 + (long)i * pg_s8, PAL8_BLACK, pg_s8);
		for (i = 0; i < NUG_PAGE / 4; i++)
			if (pg_full || a[i] != c[i])
				pg_long8(s8 + pg_off8 + (long)(i >> 4) * pg_s8 + (i & 15) * 32, c[i] = a[i]);
		pg_full = 0;
		if (flips)		/* (copied to the RAM screen: shown whole at the blank) */
			nug_present();
	} else if (pg_full) {
		pg_full = 0;
		for (i = 0; i < NUG_PAGE / 4; i++)
			s[i] = c[i] = a[i];
	} else
		for (i = 0; i < NUG_PAGE / 4; i++)
			if (a[i] != c[i])
				s[i] = c[i] = a[i];
	ioctl(pg_fd, _IOR('F', 0x91, unsigned long), &v);	/* (MACPLUSFB_VBLS) */
	return (v - 1) & 0x7fffffff;
}

/*
 * The color Macs' screen, whole, for a game in full screen (nug_fullscreen
 * after): 8 bits a pixel, mapped, its size and rows' bytes -- NULL if it
 * isn't 8 bits (the SE/30's: nug_pages). nug_palette8 puts the game's own
 * colors in (DOOM's: its palette as it is), r, g, b a byte each; the
 * desktop puts its own back as it takes the screen back.
 */
static unsigned char *s8_scr;
static int s8_w, s8_h, s8_stride;

unsigned char *nug_screen8(int *w, int *h, int *stride)
{
	if (!s8_scr) {
		struct fb_var_screeninfo v;
		void *p;

		if (pg_fd < 0)
			pg_fd = open("/dev/fb0", O_RDWR);
		if (pg_fd < 0 || ioctl(pg_fd, FBIOGET_VSCREENINFO, &v) || v.bits_per_pixel != 8)
			return NULL;
		p = se30_map(pg_fd, &s8_stride);
		if (p == MAP_FAILED)
			return NULL;
		s8_scr = p;
		s8_w = v.xres, s8_h = v.yres;
	}
	*w = s8_w, *h = s8_h, *stride = s8_stride;
	return s8_scr;
}

int nug_palette8(const unsigned char *rgb, int first, int n)
{
	unsigned short r[256], g[256], b[256];
	struct fb_cmap cm = { first, n, r, g, b, NULL };
	int i;

	if (pg_fd < 0 || first < 0 || n <= 0 || first + n > 256)
		return 0;
	for (i = 0; i < n; i++) {
		r[i] = rgb[3 * i] * 257;
		g[i] = rgb[3 * i + 1] * 257;
		b[i] = rgb[3 * i + 2] * 257;
	}
	return !ioctl(pg_fd, FBIOPUTCMAP, &cm);
}

/* (the screen itself: drawn on as it's shown -- GB Emu's) */
unsigned char *nug_page_screen(void)
{
	int stride = 64;

	if (!pg_scr) {
		void *p;

		if (pg_fd < 0)
			pg_fd = open("/dev/fb0", O_RDWR);
		p = se30_map(pg_fd, &stride);
		if (p == MAP_FAILED || stride != 64)
			return NULL;
		pg_scr = p;
	}
	return (unsigned char *)pg_scr;
}
#endif

/* the keyboard's events (a game's keys held, grabbed): /dev/input/event0 --
 * the SE/30's, whichever has letter keys (its ADB mouse one too) */
int nug_keyboard(void)
{
#ifdef SE30
	int i;

	for (i = 0; i < 8; i++) {
		char d[24] = "/dev/input/event0";
		unsigned long b[KEY_MAX / (8 * sizeof(long)) + 1];
		int fd;

		d[16] = '0' + i;
		if ((fd = open(d, O_RDONLY | O_NONBLOCK)) < 0)
			continue;
		memset(b, 0, sizeof(b));
		if (ioctl(fd, EVIOCGBIT(EV_KEY, sizeof(b)), b) >= 0 &&
		    (b[KEY_A / (8 * sizeof(long))] >> (KEY_A % (8 * sizeof(long))) & 1))
			return fd;
		close(fd);
	}
#endif
	return open("/dev/input/event0", O_RDONLY | O_NONBLOCK);
}

int nug_fullscreen(int on)
{
	short f[1] = { on ? 1 : 0 };

	msg(NP_FULL, 0, f, 1, NULL, 0);
	nug_show();
	if (!on) {
		game_mode(0);
		return 0;
	}
	for (;;) {
		int p = 0, n;

		while (p + 4 <= nin) {
			int len = in[p] << 8 | in[p + 1];

			if (len < 4 || len > NP_MAX) {	/* (lost our place) */
				nin = 0;
				return 0;
			}
			if (p + len > nin)
				break;
			if (in[p + 2] == NE_FULL) {
				int r = len >= 6 ? field(in + p, 0) : 0;

				memmove(in + p, in + p + len, nin - p - len);
				nin -= len;
				game_mode(r);
				return r;
			}
			p += len;
		}
		if (gone || nin == NP_MAX)
			return 0;
		n = rd(0);
		if (n < 0 && errno == EINTR)
			continue;
		if (n <= 0) {
			gone = 1;
			return 0;
		}
		nin += n;
	}
}

/* NE_CAPTURE: given (from x, y), or not, or taken back */
static void cap_answer(int win, int on, int x, int y)
{
	if (!on) {			/* (not given, or taken back) */
		if (cap_win == win)
			cap_win = 0, cap_qn = 0;
		cap_early = cap_own = 0;
		return;
	}
	if (cap_want != win) {		/* (not wanted by now: back at once -- the
					 * pointer where we had it, if we'd read it) */
		if (!cap_own)
			cap_x = x, cap_y = y;
		cap_win = cap_early = cap_own = 0;
		cap_send(win, 0);
		return;
	}
	if (cap_early && cap_win == win) {	/* (read here already: as we have it) */
		cap_early = cap_own = 0;
		return;
	}
	cap_drain();			/* (the reports before it) */
	cap_win = win;
	ptr_off();			/* (drawn again meanwhile: off now it's ours) */
	cap_x = x, cap_y = y;
	cap_b = ptr_b;			/* (the button as it is: down, a drag's -- 0 made
					 * its next report a second press) */
	cap_n = cap_moved = cap_qn = 0;
}

/* 1: another event's waiting (a whole message here, or more to read): a
 * drag can be passed over for the next, as a slow app keeps up */
int nug_queued(void)
{
	int n;

	if (nin >= 4 && nin >= (in[0] << 8 | in[1]))
		return 1;
	if (cap_qn)
		return 1;
	if (nin >= NP_MAX)
		return 0;
	n = rd(1);			/* (what's there, read now: kept) */
	if (n > 0)
		nin += n;
	else if (n == 0)
		gone = 1;
	return n > 0;
}

/* ---- Help and About: nug_help's menu, and a window of ours for each ---- */

static const char *help_text, *about_text;
static char help_name[40], about_dflt[80];
static const char *info_text;		/* (the one open: help's, or about's) */
static int help_win, help_w, help_h, help_bx, help_by;
static int help_gap = 2;		/* (between lines: 0 for a long text, to fit) */
#define HELP_BW	64

void nug_help(const char *name, const char *text)
{
	char l[40];

	help_text = text;
	strncpy(help_name, name, 30);
	help_name[30] = 0;
	if (help_menu < 0)
		help_menu = nug_menu("Help");
	strcpy(l, help_name);
	strcat(l, " Help...");
	nug_item(help_menu, l, NUG_MHELP, 0);
}

void nug_about(const char *text) { about_text = text; }

static void help_draw(void)
{
	const char *p = info_text, *q;
	int fh = nug_font_h(NUG_SYSTEM), y = 12, first = 1;

	nug_fill(help_win, 0, 0, help_w, help_h, NUG_WHITE);
	for (; *p; p = *q ? q + 1 : q, first = 0) {
		q = strchr(p, '\n');
		if (!q)
			q = p + strlen(p);
		nug_text(help_win, 16, y, NUG_SYSTEM, NUG_TEXT_BLACK, p, q - p);
		if (first)		/* (the heading: bold) */
			nug_text(help_win, 17, y, NUG_SYSTEM, NUG_TEXT_BLACK, p, q - p);
		y += q == p ? fh / 2 + 1 : fh + help_gap;	/* (an empty line: half) */
		if (first)
			y += fh / 2;
	}
	/* OK, the default: ringed (the color desktop's own button there) */
	if (nug_push_button(help_win, help_bx, help_by, HELP_BW, fh + 8, "OK", 1, 0, 1))
		return;
	nug_frame(help_win, help_bx, help_by, help_bx + HELP_BW, help_by + fh + 8);
	nug_frame(help_win, help_bx - 4, help_by - 3, help_bx + HELP_BW + 4, help_by + fh + 11);
	nug_frame(help_win, help_bx - 3, help_by - 2, help_bx + HELP_BW + 3, help_by + fh + 10);
	nug_text(help_win, help_bx + (HELP_BW - nug_text_w(NUG_SYSTEM, "OK", 2)) / 2, help_by + 4,
		 NUG_SYSTEM, NUG_TEXT_BLACK, "OK", 2);
}

static void help_close(void)
{
	nug_close(help_win);
	help_win = 0;
}

/* the window, sized to the text; drawn when the desktop exposes it (once:
 * drawn here too, it came twice) */
static void info_open(const char *title, const char *text)
{
	const char *p, *q;
	int fh = nug_font_h(NUG_SYSTEM), w, h, t;

	if (help_win)
		help_close();
	if (!text)
		return;
	info_text = text;
	/* (measured with the usual space between lines; again with none if
	 * that's taller than the screen, OK and all) */
	for (help_gap = 2;; help_gap = 0) {
		w = 200, h = 12 + fh / 2;
		for (p = text; *p; p = *q ? q + 1 : q) {
			q = strchr(p, '\n');
			if (!q)
				q = p + strlen(p);
			if ((t = nug_text_w(NUG_SYSTEM, p, q - p) + 1) > w)
				w = t;
			h += q == p ? fh / 2 + 1 : fh + help_gap;
		}
		if (!help_gap || h + 10 + fh + 22 <= nug_screen_h - 48)
			break;
	}
	help_w = w + 32;
	help_bx = help_w - 16 - HELP_BW;
	help_by = h + 10;
	help_h = help_by + fh + 8 + 14;
	if ((help_win = nug_window(help_w, help_h, NUG_REDRAWS, title)) < 0)
		help_win = 0;
}

static void help_open(void)
{
	char title[48];

	strcpy(title, help_name);
	strcat(title, " Help");
	info_open(title, help_text);
}

static void about_open(void)
{
	char title[48] = "About ";

	strcat(title, about_name);
	if (!about_text) {
		strcpy(about_dflt, about_name);
		strcat(about_dflt, "\nAn app for Nugget Linux.");
	}
	info_open(title, about_text ? about_text : about_dflt);
}

/* 1: the window's (taken care of here, not the app's) */
static int help_event(struct nug_event *e)
{
	if (e->type == NUG_MENU) {
		if (e->x == NUG_MHELP)
			help_open();	/* (and the app's: a game pauses) */
		else if (e->x == NUG_MABOUT)
			about_open();
		return 0;
	}
	if (!help_win || e->win != help_win)
		return 0;
	switch (e->type) {
	case NUG_EXPOSE:
		nug_clip(help_win, e->x, e->y, e->x1, e->y1);
		help_draw();
		nug_clip_off();
		break;
	case NUG_DOWN:
		if (e->x >= help_bx && e->x < help_bx + HELP_BW && e->y >= help_by &&
		    e->y < help_by + nug_font_h(NUG_SYSTEM) + 8)
			help_close();
		break;
	case NUG_KEY:
		if (e->n >= 1 && (e->key[0] == '\r' || e->key[0] == '\n' || e->key[0] == ' ' ||
				  (e->key[0] == 033 && e->n == 1)))
			help_close();
		break;
	case NUG_CLOSED:
		help_win = 0;
		break;
	}
	return 1;
}

/* (before a wait of the app's own -- nugnx's select: what nug_event does
 * before it waits) the pointer back where it was taken off for drawing
 * on the screen, the drawing sent */
void nug_wait_ready(void)
{
	if (p_dirty) {
		short f[1] = { 3 };

		msg(NP_SYNC, 0, f, 1, NULL, 0);
		p_dirty = 0;
		p_wait++;
	}
	ptr_on();
	nug_show();
}

int nug_event(struct nug_event *e, int timeout_ms)
{
	for (;;) {
		int n;

		while (parse(e))
			if (e->type >= 0 && !help_event(e))
				return 1;
		if (cap_qn) {			/* (the mouse, read here: nug_capture) */
			*e = cap_q[0];
			memmove(cap_q, cap_q + 1, --cap_qn * sizeof(cap_q[0]));
			return 1;
		}
		if ((ntpend || tpend_full) && !t6_out) {	/* (the text pending: told when drawn) */
			short f6[1] = { 6 };

			msg(NP_SYNC, 0, f6, 1, NULL, 0);
			t6_out = 1;
			tseq_sent = tseq;
		}
		if (p_dirty) {			/* (told when the desktop's drawn it) */
			short f[1] = { 3 };

			msg(NP_SYNC, 0, f, 1, NULL, 0);
			p_dirty = 0;
			p_wait++;
		}
		ptr_on();
		nug_show();
		if (gone)
			return -1;
		/* (no timeout: the read itself waits -- a select or poll first
		 * is another system call each time; with one, poll: lighter than
		 * select. A round trip on the Lisa: 42 ms through select, 37
		 * through poll, 33 through a read alone, lisa/test/rtt.sh) */
		if (timeout_ms == 0) {		/* (a look: the read alone -- once a
						 * blank at most, each: a game's frame
						 * looked again and again, after each
						 * move, a system call each time, some
						 * 0.3 ms; the mouse's moves come at the
						 * blank, the desktop's answers keep) */
			static unsigned long cap_seen = ~0UL;
			unsigned long v;
			int have = vbl_count(&v);

			if (!have || v != cap_seen) {
				cap_seen = v;
				cap_read();
				if (cap_qn)
					continue;
			}
			if (have && v - rd_v < (cap_win ? 4 : 1)) {	/* (a game reading the
									 * mouse here: its keys
									 * a few blanks late) */
				e->type = NUG_NONE;
				return 0;
			}
			rd_v = v;
			n = rd(1);
			if (n == -2) {
				e->type = NUG_NONE;
				return 0;
			}
			if (n < 0 && errno == EINTR)
				continue;
			if (n <= 0) {
				gone = 1;
				return -1;
			}
			nin += n;
			continue;
		}
		if (timeout_ms > 0 || cap_win) {	/* (the mouse too, when it's ours) */
			struct pollfd p[2] = { { NP_FROM, POLLIN, 0 }, { cap_fd, POLLIN, 0 } };

			n = poll(p, cap_win ? 2 : 1, timeout_ms);
			if (n < 0 && errno == EINTR)
				continue;
			if (n == 0) {
				e->type = NUG_NONE;
				return 0;
			}
			if (cap_win && (p[1].revents & POLLIN)) {
				if (kms) {	/* (the moves read from the kernel's totals:
						 * what the device has, dropped -- left there,
						 * it was ready for good, and the poll came
						 * back at once, round and round, the machine
						 * all ours while a card was dragged) */
					unsigned char b[48];

					while (read(cap_fd, b, sizeof(b)) == (int)sizeof(b))
						;
				}
				cap_read();
				if (!(p[0].revents & POLLIN))
					continue;
			}
		}
		/* (after a poll's yes, as the pipe is: something's there) */
		n = rd(timeout_ms > 0 || cap_win ? nb_on : 0);
		if (n == -2)			/* (nothing after all) */
			continue;
		if (n <= 0 && !(n < 0 && errno == EINTR)) {
			gone = 1;
			return -1;
		}
		if (n > 0)
			nin += n;
	}
}

/*
 * A request for the desktop's disk helper: k gets each line of the answer
 * (a listing's "e" lines, then the last). It waits; the desktop's other
 * messages meanwhile stay, in order, for nug_event. 0, or -1 if the
 * desktop's gone.
 */
int nug_disk(const char *req, void (*k)(const char *line, void *ctx), void *ctx)
{
	msg(NP_DISK, 0, NULL, 0, req, strlen(req));
	nug_show();
	for (;;) {
		int p = 0, n;

		while (p + 4 <= nin) {
			int len = in[p] << 8 | in[p + 1];

			if (len < 4 || len > NP_MAX) {	/* (lost our place) */
				nin = 0;
				return -1;
			}
			if (p + len > nin)
				break;
			if (in[p + 2] == NE_DISK) {
				char line[256];
				int l = len - 4 < 255 ? len - 4 : 255;

				memcpy(line, in + p + 4, l);
				line[l] = 0;
				memmove(in + p, in + p + len, nin - p - len);
				nin -= len;
				if (k)
					k(line, ctx);
				if (line[0] != 'e')
					return 0;
				continue;
			}
			p += len;
		}
		if (gone || nin == NP_MAX)
			return -1;
		n = rd(0);
		if (n < 0 && errno == EINTR)
			continue;
		if (n <= 0) {
			gone = 1;
			return -1;
		}
		nin += n;
	}
}

/* NE_DONE code: waited for, the others meanwhile kept, in order */
static void wait_done(int code)
{
	for (;;) {
		int p = 0, n;

		while (p + 4 <= nin) {
			int len = in[p] << 8 | in[p + 1];

			if (len < 4 || len > NP_MAX) {
				nin = 0;
				return;
			}
			if (p + len > nin)
				break;
			if (in[p + 2] == NE_DONE && len >= 6 && (in[p + 4] << 8 | in[p + 5]) == code) {
				memmove(in + p, in + p + len, nin - p - len);
				nin -= len;
				return;
			}
			p += len;
		}
		if (gone || nin == NP_MAX)
			return;
		n = rd(0);
		if (n < 0 && errno == EINTR)
			continue;
		if (n <= 0) {
			gone = 1;
			return;
		}
		nin += n;
	}
}

void nug_restart(int into)
{
	short f[1] = { into };

	msg(NP_RESTART, 0, f, 1, NULL, 0);
	nug_show();
}

void nug_room(void)
{
	short f[1] = { 4 };

	msg(NP_ROOM, 0, NULL, 0, NULL, 0);
	msg(NP_SYNC, 0, f, 1, NULL, 0);	/* (NE_DONE 4 once it's done) */
	nug_show();
	wait_done(4);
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
		n = rd(0);
		if (n <= 0)
			return -1;
		nin += n;
	}
	nm_defaults();			/* (File and Edit: sent with what's next) */
	return 0;
}

int nug_window_at(int w, int h, int flags, const char *title, int x, int y)
{
	int i;

	for (i = 1; i <= NP_MAXWIN && used[i]; i++)
		;
	if (i <= NP_MAXWIN) {		/* (its place first: it opens there) */
		short f[2] = { x, y };

		msg(NP_PLACE, i, f, 2, NULL, 0);
	}
	return nug_window(w, h, flags, title);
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
	dr[i].noptr = (flags & NUG_NOPOINTER) != 0;
	dr[i].moves = (flags & NUG_MOVES) != 0;
	f[0] = w;
	f[1] = h;
	f[2] = flags;
	msg(NP_OPEN, i, f, 3, title, strlen(title));
	return i;
}

void nug_pointer_areas(int win, const short *a, int n)
{
	if (n > (NP_MAX - 4) / 10)
		n = (NP_MAX - 4) / 10;	/* (the most a message holds) */
	msg(NP_HOT, win, a, 5 * (n > 0 ? n : 0), NULL, 0);
}

void nug_title(int win, const char *title)
{
	msg(NP_TITLE, win, NULL, 0, title, strlen(title));
}

void nug_moves(int win, int on)
{
	short f[1] = { on != 0 };

	if (win < 1 || win > NP_MAXWIN)
		return;
	dr[win].moves = on != 0;
	msg(NP_MOVES, win, f, 1, NULL, 0);
}

void nug_place(int win, int x, int y)
{
	short f[2] = { x, y };

	msg(NP_PLACE, win, f, 2, NULL, 0);
}

void nug_min_size(int win, int w, int h)
{
	short f[2] = { w, h };

	msg(NP_MINSIZE, win, f, 2, NULL, 0);
}

void nug_close(int win)
{
	if (win < 1 || win > NP_MAXWIN)
		return;
	used[win] = 0;
	if (win == p_win) {
		ptr_off();
		p_win = 0;
	}
	dr[win].on = dr[win].front = 0;
	msg(NP_CLOSE, win, NULL, 0, NULL, 0);
}

/*
 * The clip (nug_clip): drawing outside it isn't sent -- a part drawn
 * again (an expose's) costs that part's commands, not the window's. Fills
 * are cut to it (a window's white wipe would else wipe what isn't drawn
 * again); text, frames and bitmaps that meet it are sent whole.
 */
static int clip_on, cwin, cx0, cy0, cx1, cy1;

void nug_clip(int win, int x0, int y0, int x1, int y1)
{
	clip_on = 1;
	cwin = win;
	cx0 = x0;
	cy0 = y0;
	cx1 = x1;
	cy1 = y1;
}

void nug_clip_off(void) { clip_on = 0; }

static int outside(int win, int x0, int y0, int x1, int y1)
{
	return clip_on && win == cwin && (x1 <= cx0 || x0 >= cx1 || y1 <= cy0 || y0 >= cy1);
}

/* (a fill cut to the clip: 0 if nothing's left) */
/*
 * Leased, fills and bitmaps go to the screen at once, while text and
 * scrolls go through the desktop, a moment later: a fill over text not yet
 * drawn went first, and the text landed on top of what replaced it (two
 * button labels on one button). So what's sent is noted till the desktop
 * says it's drawn (NP_SYNC 6, sent as nug_event waits), and a fill over any
 * of it first waits for that (NP_SYNC 7: a round trip, only then).
 */

static void pend_note(int win, int x0, int y0, int x1, int y1)
{
	if (!nug_direct(win))
		return;
	tseq++;
	if (ntpend == NPEND) {
		tpend_full = 1;
		return;
	}
	tpend[ntpend].win = win;
	tpend[ntpend].x0 = x0, tpend[ntpend].y0 = y0;
	tpend[ntpend].x1 = x1, tpend[ntpend].y1 = y1;
	ntpend++;
}

static void pend_clear(void)
{
	ntpend = 0;
	tpend_full = 0;
}

/* a direct drawing at x0, y0 to x1, y1: after what's pending under it */
static void pend_wait(int win, int x0, int y0, int x1, int y1)
{
	int i, hit = tpend_full;
	short f[1] = { 7 };

	for (i = 0; i < ntpend && !hit; i++)
		hit = tpend[i].win == win && x0 < tpend[i].x1 && tpend[i].x0 < x1 &&
		      y0 < tpend[i].y1 && tpend[i].y0 < y1;
	if (!hit)
		return;
	msg(NP_SYNC, 0, f, 1, NULL, 0);
	nug_show();
	wait_done(7);
	pend_clear();
}

static int cut(int win, int *x0, int *y0, int *x1, int *y1)
{
	if (clip_on && win == cwin) {
		*x0 = max_(*x0, cx0);
		*y0 = max_(*y0, cy0);
		*x1 = min_(*x1, cx1);
		*y1 = min_(*y1, cy1);
	}
	return *x0 < *x1 && *y0 < *y1;
}

static void direct_answer(int win, int how)
{
	short f[1] = { how };

	msg(NP_DIRECT, win, f, 1, NULL, 0);
	nug_show();
}

/* (x0..x1, y0..y1 in the window's terms) cut to its content, made the
 * screen's: 0 if nothing's left */
static int scr_cut(int win, int *x0, int *y0, int *x1, int *y1)
{
	*x0 = max_(*x0, 0) + dr[win].x;
	*y0 = max_(*y0, 0) + dr[win].y;
	*x1 = min_(*x1, dr[win].w) + dr[win].x;
	*y1 = min_(*y1, dr[win].h) + dr[win].y;
	return *x0 < *x1 && *y0 < *y1;
}

/* pat: NUG_WHITE ... NUG_DIM, or 5 with p (its corner at px, py: screen) */
static void scr_fill(int x0, int y0, int x1, int y1, int pat, const unsigned char *p, int px, int py)
{
	unsigned char *row = scr + y0 * scr_stride;

	ptr_guard(x0, y0, x1, y1);
	if (scr8) {			/* (a byte a pixel) */
		unsigned char *d = scr + y0 * scr_stride + x0;
		int y, x, w = x1 - x0;

		for (y = y0; y < y1; y++, d += scr_stride) {
			if (pat == NUG_WHITE || pat == NUG_BLACK || pat == NUG_GRAY)
				memset(d, pat == NUG_WHITE ? PAL8_WHITE : pat == NUG_BLACK ? PAL8_BLACK : PAL8_GRAY, w);
			else if (pat == NUG_INVERT)
				for (x = 0; x < w; x++)
					d[x] ^= 0xff;
			else if (pat == NUG_DIM)
				for (x = 0; x < w; x++)
					d[x] = dim8[d[x]];
			else {		/* (a pattern's dots: its corner at px, py) */
				unsigned char v = p[(y - py) & 7];

				for (x = 0; x < w; x++)
					d[x] = v & (0x80 >> ((x0 + x - px) & 7)) ? PAL8_BLACK : PAL8_WHITE;
			}
		}
		skc_back();
		return;
	}
	int y, b0 = x0 >> 3, b1 = (x1 - 1) >> 3, b;
	unsigned char m0 = 0xff >> (x0 & 7), m1 = 0xff << (7 - ((x1 - 1) & 7));

	if (b0 == b1)
		m0 &= m1;
	for (y = y0; y < y1; y++, row += scr_stride) {
		unsigned char v = pat == NUG_BLACK ? 0xff : pat == NUG_GRAY ? ((y & 1) ? 0x55 : 0xaa) :
				  pat == NUG_DIM ? ((y & 1) ? 0xaa : 0x55) :
				  pat == 5 ? (unsigned char)(p[(y - py) & 7] >> (px & 7) |
							     p[(y - py) & 7] << (8 - (px & 7))) : 0;

		if (pat == NUG_INVERT) {
			row[b0] ^= m0;
			for (b = b0 + 1; b < b1; b++)
				row[b] ^= 0xff;
			if (b0 != b1)
				row[b1] ^= m1;
		} else if (pat == NUG_DIM) {
			row[b0] &= ~(v & m0);
			for (b = b0 + 1; b < b1; b++)
				row[b] &= ~v;
			if (b0 != b1)
				row[b1] &= ~(v & m1);
		} else {
			row[b0] = (row[b0] & ~m0) | (v & m0);
			if (b0 != b1) {
				memset(row + b0 + 1, v, b1 - b0 - 1);
				row[b1] = (row[b1] & ~m1) | (v & m1);
			}
		}
	}
	skc_back();			/* (the pointer back at once, if it was taken off) */
}

void nug_fill(int win, int x0, int y0, int x1, int y1, int pat)
{
	short f[5];

	if (!cut(win, &x0, &y0, &x1, &y1))
		return;
	if (nug_direct(win))
		lease_peek();		/* (still ours? see nug_bits_stride) */
	if (nug_direct(win)) {
		pend_wait(win, x0, y0, x1, y1);
		if (scr_cut(win, &x0, &y0, &x1, &y1))
			scr_fill(x0, y0, x1, y1, pat, NULL, 0, 0);
		return;
	}
	f[0] = x0;
	f[1] = y0;
	f[2] = x1;
	f[3] = y1;
	f[4] = pat;
	msg(NP_FILL, win, f, 5, NULL, 0);
}

void nug_fill_pat(int win, int x0, int y0, int x1, int y1, const unsigned char pat[8])
{
	int ox = x0, oy = y0, dx, dy, i;
	unsigned char p[8];
	short f[5];

	if (!cut(win, &x0, &y0, &x1, &y1))
		return;
	if (nug_direct(win))
		lease_peek();
	if (nug_direct(win)) {		/* (its corner where it was: the screen's) */
		pend_wait(win, x0, y0, x1, y1);
		int px = ox + dr[win].x, py = oy + dr[win].y;

		if (scr_cut(win, &x0, &y0, &x1, &y1))
			scr_fill(x0, y0, x1, y1, 5, pat, px, py);
		return;
	}
	/* (cut: the pattern turned to start where the fill now does) */
	dx = (x0 - ox) & 7;
	dy = (y0 - oy) & 7;
	for (i = 0; i < 8; i++) {
		unsigned char b = pat[(i + dy) & 7];

		p[i] = dx ? (unsigned char)(b << dx | b >> (8 - dx)) : b;
	}
	f[0] = x0;
	f[1] = y0;
	f[2] = x1;
	f[3] = y1;
	f[4] = 5;			/* (5: the pattern that follows) */
	msg(NP_FILL, win, f, 5, p, 8);
}

void nug_frame(int win, int x0, int y0, int x1, int y1)
{
	short f[4] = { x0, y0, x1, y1 };

	if (x0 >= x1 || y0 >= y1 || outside(win, x0, y0, x1, y1))
		return;
	if (nug_direct(win))
		lease_peek();
	if (nug_direct(win)) {		/* (as the desktop: four lines) */
		pend_wait(win, x0, y0, x1, y1);
		int s0, s1, s2, s3;

		s0 = x0, s1 = y0, s2 = x1, s3 = y0 + 1;
		if (scr_cut(win, &s0, &s1, &s2, &s3))
			scr_fill(s0, s1, s2, s3, NUG_BLACK, NULL, 0, 0);
		s0 = x0, s1 = y1 - 1, s2 = x1, s3 = y1;
		if (scr_cut(win, &s0, &s1, &s2, &s3))
			scr_fill(s0, s1, s2, s3, NUG_BLACK, NULL, 0, 0);
		s0 = x0, s1 = y0 + 1, s2 = x0 + 1, s3 = y1 - 1;
		if (scr_cut(win, &s0, &s1, &s2, &s3))
			scr_fill(s0, s1, s2, s3, NUG_BLACK, NULL, 0, 0);
		s0 = x1 - 1, s1 = y0 + 1, s2 = x1, s3 = y1 - 1;
		if (scr_cut(win, &s0, &s1, &s2, &s3))
			scr_fill(s0, s1, s2, s3, NUG_BLACK, NULL, 0, 0);
		return;
	}
	msg(NP_FRAME, win, f, 4, NULL, 0);
}

void nug_text(int win, int x, int y, int font, int color, const char *s, int n)
{
	short f[4] = { x, y, font, color };

	if (n > 200)
		n = 200;
	if (clip_on && outside(win, x, y, x + nug_text_w(font, s, n), y + nug_font_h(font)))
		return;
	ptr_desk(win);
	pend_note(win, x, y, x + nug_text_w(font, s, n), y + nug_font_h(font));
	msg(NP_TEXT, win, f, 4, s, n);
}

/* (in strips that fit a message) */
unsigned char *nug_screen_at(int win, int x0, int y0, int x1, int y1, int *stride)
{
	if (!nug_direct(win))
		return NULL;
	lease_peek();			/* (still ours?) */
	if (!nug_direct(win) || (dr[win].x & 7) || scr8)	/* (scr8: its bytes not 8 pixels --
						 * nug_screen_at8's, or nug_bits) */
		return NULL;
	pend_wait(win, x0, y0, x1, y1);
	ptr_guard(x0 + dr[win].x, y0 + dr[win].y, x1 + dr[win].x, y1 + dr[win].y);
	*stride = scr_stride;
	return scr + dr[win].y * scr_stride + (dr[win].x >> 3);
}

/* the leased window's screen at 8 bits a pixel (the color Macs': nugpal8.h's
 * colors), its content's top left -- NULL if it's not leased, or not 8 bits */
unsigned char *nug_screen_at8(int win, int x0, int y0, int x1, int y1, int *stride)
{
	if (!nug_direct(win))
		return NULL;
	lease_peek();
	if (!nug_direct(win) || !scr8)
		return NULL;
	pend_wait(win, x0, y0, x1, y1);
	ptr_guard(x0 + dr[win].x, y0 + dr[win].y, x1 + dr[win].x, y1 + dr[win].y);
	*stride = scr_stride;
	return scr + dr[win].y * scr_stride + dr[win].x;
}

/*
 * Color (the color Macs: nugpal8.h's 256): 256 if the screen has them,
 * else 2 -- an app's color art drawn only then. A fill in one of them; a
 * picture a byte a pixel (stride its rows' bytes): on the screen itself
 * when it's leased, else through the desktop (black and white, by how
 * bright, on a 1-bit one).
 */
int nug_colors(void)
{
	static int n;

	if (!n) {
		struct fb_var_screeninfo v;
		int fd = open("/dev/fb0", O_RDONLY | O_CLOEXEC);

		n = fd >= 0 && !ioctl(fd, FBIOGET_VSCREENINFO, &v) && v.bits_per_pixel == 8 ? 256 : 2;
		if (fd >= 0)
			close(fd);
	}
	return n;
}

void nug_fill_c(int win, int x0, int y0, int x1, int y1, int color)
{
	short f[5];
	unsigned char c = color;

	if (!cut(win, &x0, &y0, &x1, &y1))
		return;
	if (nug_direct(win))
		lease_peek();
	if (nug_direct(win) && scr8) {
		pend_wait(win, x0, y0, x1, y1);
		if (scr_cut(win, &x0, &y0, &x1, &y1)) {
			unsigned char *d = scr + y0 * scr_stride + x0;
			int y;

			ptr_guard(x0, y0, x1, y1);
			for (y = y0; y < y1; y++, d += scr_stride)
				memset(d, c, x1 - x0);
			skc_back();
		}
		return;
	}
	f[0] = x0;
	f[1] = y0;
	f[2] = x1;
	f[3] = y1;
	f[4] = 6;			/* (6: the color that follows) */
	msg(NP_FILL, win, f, 5, &c, 1);
}

int nug_push_button(int win, int x, int y, int w, int h, const char *label, int def, int down, int en)
{
	short f[5] = { x, y, w, h, (def ? 1 : 0) | (down ? 2 : 0) | (en ? 4 : 0) };
	int n = strlen(label);

	if (nug_colors() <= 2)
		return 0;
	if (n > 100)
		n = 100;
	if (clip_on && outside(win, x - 4, y - 4, x + w + 4, y + h + 4))
		return 1;
	ptr_desk(win);
	pend_note(win, x - 4, y - 4, x + w + 4, y + h + 4);
	msg(NP_BUTTON, win, f, 5, label, n);
	return 1;
}

void nug_pix8(int win, int x, int y, int w, int h, const unsigned char *px, int stride)
{
	int rows, r;

	if (w <= 0 || h <= 0 || outside(win, x, y, x + w, y + h))
		return;
	if (nug_direct(win))
		lease_peek();
	if (nug_direct(win) && scr8) {
		int c0 = x < 0 ? -x : 0, c1 = x + w > dr[win].w ? dr[win].w - x : w;

		pend_wait(win, x, y, x + w, y + h);
		ptr_guard(x + dr[win].x, y + dr[win].y, x + w + dr[win].x, y + h + dr[win].y);
		if (clip_on && win == cwin) {
			c0 = max_(c0, cx0 - x);
			c1 = min_(c1, cx1 - x);
		}
		for (r = 0; r < h && c1 > c0; r++) {
			int wy = y + r;

			if (wy < 0 || wy >= dr[win].h || (clip_on && win == cwin && (wy < cy0 || wy >= cy1)))
				continue;
			memcpy(scr + (wy + dr[win].y) * scr_stride + x + dr[win].x + c0, px + r * stride + c0, c1 - c0);
		}
		skc_back();
		return;
	}
	rows = (NP_MAX - 4 - 8) / w;
	if (rows < 1)
		return;
	for (r = 0; r < h; r += rows) {
		static unsigned char t[NP_MAX];
		int k = h - r < rows ? h - r : rows, i;
		short f[4] = { x, y + r, w, k };

		for (i = 0; i < k; i++)
			memcpy(t + i * w, px + (r + i) * stride, w);
		msg(NP_PIX8, win, f, 4, t, k * w);
	}
}

/* (8 bytes to the screen at d, 8-aligned: one store on the PowerPC -- a
 * 64-bit transfer, half the trips of two words', as Mac OS's BlockMove) */
static inline void put8(unsigned char *d, const unsigned char *s)
{
#if defined(__powerpc__) && !defined(_SOFT_FLOAT)
	unsigned long t[2] __attribute__((aligned(8)));

	memcpy(t, s, 8);
	__asm__ volatile ("lfd 0,0(%1)\n\tstfd 0,0(%0)" : : "b" (d), "b" (t) : "fr0", "memory");
#else
	memcpy(d, s, 8);
#endif
}

void nug_pix8_diff(int win, int x, int y, int w, int h, const unsigned char *px, int stride,
		   unsigned char *prev)
{
	static unsigned seen = ~0u;
	static const unsigned char *seen_prev;
	int r, full;

	if (w <= 0 || h <= 0 || outside(win, x, y, x + w, y + h))
		return;
	if (nug_direct(win))
		lease_peek();
	if (!nug_direct(win) || !scr8 || (clip_on && win == cwin) || x < 0 || y < 0 ||
	    x + w > dr[win].w || y + h > dr[win].h) {
		seen = ~0u;		/* (not so: all of it, the next time it is) */
		nug_pix8(win, x, y, w, h, px, stride);
		for (r = 0; r < h; r++)
			memcpy(prev + (long)r * stride, px + (long)r * stride, w);
		return;
	}
	full = seen != lease_gen || seen_prev != prev;
	seen = lease_gen, seen_prev = prev;
	pend_wait(win, x, y, x + w, y + h);
	ptr_guard(x + dr[win].x, y + dr[win].y, x + w + dr[win].x, y + h + dr[win].y);
	for (r = 0; r < h; r++) {
		unsigned char *d = scr + (long)(y + r + dr[win].y) * scr_stride + x + dr[win].x;
		const unsigned char *s = px + (long)r * stride;
		unsigned char *p = prev + (long)r * stride;
		int i = 0, head = (int)(-(unsigned long)d & 7);

		if (full) {
			memcpy(p, s, w);
			for (; i < head && i < w; i++)
				d[i] = s[i];
			for (; i + 8 <= w; i += 8)
				put8(d + i, s + i);
			for (; i < w; i++)
				d[i] = s[i];
			continue;
		}
		for (; i < head && i < w; i++)
			if (p[i] != s[i])
				d[i] = p[i] = s[i];
		for (; i + 8 <= w; i += 8) {
			unsigned long a0, a1, b0, b1;

			memcpy(&a0, s + i, 4), memcpy(&a1, s + i + 4, 4);
			memcpy(&b0, p + i, 4), memcpy(&b1, p + i + 4, 4);
			if (a0 != b0 || a1 != b1) {
				put8(d + i, s + i);
				memcpy(p + i, s + i, 8);
			}
		}
		for (; i < w; i++)
			if (p[i] != s[i])
				d[i] = p[i] = s[i];
	}
	skc_back();
}

/* the screen's bits a pixel, as the last lease found it (1 till then) */
int nug_screen_depth(void)
{
	return scr8 ? 8 : 1;
}

void nug_bits(int win, int x, int y, int w, int h, const unsigned short *bits, int how)
{
	nug_bits_stride(win, x, y, w, h, bits, (w + 15) / 16, how);
}

static void bits_stride(int win, int x, int y, int w, int h, const unsigned short *bits, int stride, int how);

void nug_bits_stride(int win, int x, int y, int w, int h, const unsigned short *bits, int stride, int how)
{
	bits_stride(win, x, y, w, h, bits, stride, how);
	skc_back();			/* (the pointer back at once, if it was taken off) */
}

static void bits_stride(int win, int x, int y, int w, int h, const unsigned short *bits, int stride, int how)
{
	int words = (w + 15) / 16, rows, r;

	if (words <= 0 || h <= 0 || outside(win, x, y, x + w, y + h))
		return;
	/* (the lease still ours? -- each time, not only for a big one: an app
	 * busy drawing a picture a row at a time, its events unread (FrogSurf
	 * loading), drew on after the desktop had taken the window back and
	 * drew there itself, the pointer too: a trail of pointers. It's a read
	 * once in two blanks at most) */
	if (nug_direct(win))
		lease_peek();
	if (nug_direct(win)) {		/* (a word of 16 at a time, cut to the window) */
		pend_wait(win, x, y, x + w, y + h);
		int r, c;

		ptr_guard(x + dr[win].x, y + dr[win].y, x + w + dr[win].x, y + h + dr[win].y);
		if (scr8) {		/* (each pixel a byte: black, white -- cut to the window) */
			int c0 = x < 0 ? -x : 0, c1 = x + w > dr[win].w ? dr[win].w - x : w;

			for (r = 0; r < h; r++) {
				const unsigned short *b = bits + r * stride;
				unsigned char *d;
				int wy = y + r, i;

				if (wy < 0 || wy >= dr[win].h)
					continue;
				d = scr + (wy + dr[win].y) * scr_stride + x + dr[win].x;
				for (i = c0; i < c1; i++) {
					int on = b[i >> 4] & (0x8000 >> (i & 15));

					if (how == NUG_COPY)
						d[i] = on ? PAL8_BLACK : PAL8_WHITE;
					else if (!on)
						continue;
					else if (how == NUG_OR)
						d[i] = PAL8_BLACK;
					else if (how == NUG_CLEAR)
						d[i] = PAL8_WHITE;
					else
						d[i] ^= 0xff;
				}
			}
			return;
		}
		/* a copy that starts on a byte and is all inside: a row at a time
		 * (a game's map, a row of its cells at once) */
		if (how == NUG_COPY && !((x + dr[win].x) & 7) && !(w & 7) && x >= 0 && y >= 0 &&
		    x + w <= dr[win].w && y + h <= dr[win].h) {
			unsigned char *d = scr + (y + dr[win].y) * scr_stride + ((x + dr[win].x) >> 3);
			int nb = w >> 3, k;

			/* (a game's rows are short: the library's memcpy, for a
			 * dozen bytes, cost more than the copying -- words when
			 * both are even, as the screen and a bitmap's rows are) */
			for (r = 0; r < h; r++, d += scr_stride) {
				const unsigned char *b = (const unsigned char *)(bits + r * stride);

				if (!((long)d & 1) && !(nb & 1)) {
					unsigned short *dw = (unsigned short *)d;
					const unsigned short *bw = (const unsigned short *)b;

					/* (longs: on the 68000 any even
					 * address takes one; a dbra loop,
					 * 15 cycles a word -- C's took 30) */
					if (nb >= 4) {
						unsigned long *dl = (unsigned long *)dw;
						const unsigned long *bl = (const unsigned long *)bw;
						long n = (nb >> 2) - 1;

#ifdef __mc68000__
						__asm__ volatile ("1: move.l (%1)+,(%0)+\n\tdbra %2,1b"
								  : "+a" (dl), "+a" (bl), "+d" (n) : : "memory");
#else
						do
							*dl++ = *bl++;
						while (--n >= 0);
#endif
						dw = (unsigned short *)dl, bw = (const unsigned short *)bl;
					}
					if (nb & 2)
						*dw = *bw;
				} else
					for (k = 0; k < nb; k++)
						d[k] = b[k];
			}
			return;
		}
		/* any other all inside: its rows straight, a word shifted once,
		 * without the checks for the window's edge below (a game's
		 * pieces, a mask and a picture each) */
		if (x >= 0 && y >= 0 && x + w <= dr[win].w && y + h <= dr[win].h) {
			int sx = x + dr[win].x, sh = sx & 7, b;
			unsigned char *row = scr + (y + dr[win].y) * scr_stride + (sx >> 3);

			for (r = 0; r < h; r++, row += scr_stride) {
				unsigned char *q = row;

				for (c = 0; c < words; c++, q += 2) {
					int n = w - 16 * c;
					unsigned int v = ((unsigned int)bits[r * stride + c] << 8) >> sh;
					unsigned int m = ((n >= 16 ? 0xffffu : (0xffffu << (16 - n)) & 0xffff) << 8) >> sh;

					if (how != NUG_COPY)
						m &= v;
					for (b = 0; b < 3; b++) {
						unsigned char bm = m >> (16 - 8 * b), bv = v >> (16 - 8 * b);

						if (!bm)
							continue;
						if (how == NUG_COPY)
							q[b] = (q[b] & ~bm) | (bv & bm);
						else if (how == NUG_OR)
							q[b] |= bm;
						else if (how == NUG_CLEAR)
							q[b] &= ~bm;
						else
							q[b] ^= bm;
					}
				}
			}
			return;
		}
		for (r = 0; r < h; r++) {
			int wy = y + r;

			if (wy < 0 || wy >= dr[win].h)
				continue;
			for (c = 0; c < words; c++) {
				int wx = x + 16 * c, n = w - 16 * c > 16 ? 16 : w - 16 * c, sx, b;
				unsigned int v, m;

				/* (the window's edge: the pixels outside it masked off) */
				m = n >= 16 ? 0xffff : (0xffff << (16 - n)) & 0xffff;
				if (wx < 0)
					m &= 0xffff >> (-wx > 16 ? 16 : -wx);
				if (wx + 16 > dr[win].w)
					m &= wx >= dr[win].w ? 0 : (0xffff << (16 - (dr[win].w - wx))) & 0xffff;
				if (!m)
					continue;
				v = bits[r * stride + c];
				sx = wx + dr[win].x;
				/* 24 bits: the first pixel at bit 23 - (sx & 7) */
				v = (v << 8) >> (sx & 7);
				m = (m << 8) >> (sx & 7);
				if (how != NUG_COPY)
					m &= v;
				for (b = 0; b < 3; b++) {
					unsigned char bm = m >> (16 - 8 * b), bv = v >> (16 - 8 * b), *q;

					if (!bm)
						continue;
					q = scr + (wy + dr[win].y) * scr_stride + (sx >> 3) + b;
					if (how == NUG_COPY)
						*q = (*q & ~bm) | (bv & bm);
					else if (how == NUG_OR)
						*q |= bm;
					else if (how == NUG_CLEAR)
						*q &= ~bm;
					else
						*q ^= bm;
				}
			}
		}
		return;
	}
	rows = (NP_MAX - 4 - 10) / (words * 2);
	if (rows < 1)
		return;			/* (wider than any screen) */
	for (r = 0; r < h; r += rows) {
		int k = h - r < rows ? h - r : rows;
		short f[5] = { x, y + r, w, k, how };

		if (stride == words)
			msg(NP_BITS, win, f, 5, bits + r * words, k * words * 2);
		else {			/* (its rows put together) */
			static unsigned short t[NP_MAX / 2];
			int i, j;

			for (i = 0; i < k; i++)
				for (j = 0; j < words; j++)
					t[i * words + j] = bits[(r + i) * stride + j];
			msg(NP_BITS, win, f, 5, t, k * words * 2);
		}
	}
}

void nug_scroll(int win, int x0, int y0, int x1, int y1, int dx, int dy)
{
	short f[6] = { x0, y0, x1, y1, dx, dy };

	ptr_desk(win);
	pend_note(win, x0, y0, x1, y1);
	msg(NP_SCROLL, win, f, 6, NULL, 0);
}

void nug_beep(void) { msg(NP_BEEP, 0, NULL, 0, NULL, 0); }

/* ---- sound: notes to /dev/sound (the kernel's queue) ---- */

static int snd_fd = -2;

void nug_notes(const struct nug_note *n, int count)
{
	if (snd_fd == -2)
		snd_fd = open("/dev/sound", O_WRONLY | O_NONBLOCK);
	if (snd_fd >= 0 && count > 0)
		(void)!write(snd_fd, n, count * sizeof(*n));
}

void nug_tone(int hz, int ms)
{
	struct nug_note n = { hz, 0, ms, 180, 0 };

	nug_notes(&n, 1);
}

void nug_glide(int hz, int hz2, int ms)
{
	struct nug_note n = { hz, hz2, ms, 180, 0 };

	nug_notes(&n, 1);
}

void nug_sound_stop(void)
{
	struct nug_note n = { 0xffff, 0, 0, 0, 0 };

	nug_notes(&n, 1);
}

/* sampled sound (the 68030 Macs' /dev/pcm: 8-bit unsigned, 0x80 silence,
 * 22,257 a second, mixed with the notes): n samples played, after what's
 * playing or (cut) in its place; -1 if there's no /dev/pcm (the Plus) */
static int pcm_fd = -2;

int nug_pcm(const unsigned char *s, int n, int cut)
{
	if (pcm_fd == -2)
		pcm_fd = open("/dev/pcm", O_WRONLY | O_NONBLOCK);
	if (pcm_fd < 0)
		return -1;
	if (cut)
		ioctl(pcm_fd, _IO('S', 1));
	return n > 0 ? write(pcm_fd, s, n) : 0;
}

/* octave 4's notes, in hundredths of a hertz, from C */
static const unsigned int oct4[12] = { 26163, 27718, 29366, 31113, 32963, 34923, 36999,
				       39200, 41530, 44000, 46616, 49388 };

void nug_play(const char *t)
{
	struct nug_note n[32];
	int k = 0, tempo = 120, vol = 160, oct = 4, len = 4;

	while (*t && k < 32) {
		char c = *t++ & ~32;		/* (upper case) */
		int semi = -1, ms;

		if (c == 'T' || c == 'V') {
			int v = 0;

			while (*t >= '0' && *t <= '9')
				v = v * 10 + *t++ - '0';
			if (c == 'T' && v >= 20)
				tempo = v;
			else if (c == 'V' && v >= 1 && v <= 9)
				vol = v * 28;
			continue;
		}
		if (c >= 'A' && c <= 'G')
			semi = "\x09\x0b\x00\x02\x04\x05\x07"[c - 'A'];
		else if (c != 'R')
			continue;		/* (spaces, commas) */
		if (*t == '#')
			semi++, t++;
		else if (*t == 'b')
			semi--, t++;
		if (*t >= '0' && *t <= '8')
			oct = *t++ - '0';
		if (*t == '/') {
			int l = 0;

			t++;
			while (*t >= '0' && *t <= '9')
				l = l * 10 + *t++ - '0';
			if (l >= 1 && l <= 64)
				len = l;
		}
		ms = 240000 / tempo / len;	/* (a whole note: four beats) */
		if (*t == '.')
			ms += ms / 2, t++;
		n[k].hz2 = 0;
		n[k].ms = ms;
		n[k].vol = vol;
		n[k].flags = NUG_FADE;
		if (c == 'R')
			n[k].hz = 0;
		else {
			int o = oct;
			unsigned int h;

			if (semi < 0)
				semi += 12, o--;
			if (semi > 11)
				semi -= 12, o++;
			h = oct4[semi];
			h = o >= 4 ? h << (o - 4) : h >> (4 - o);
			n[k].hz = (h + 50) / 100;
		}
		k++;
	}
	nug_notes(n, k);
}

void nug_sync(void)
{
	msg(NP_SYNC, 0, NULL, 0, NULL, 0);
	nug_show();
}

void nug_launch(const char *name) { msg(NP_LAUNCH, 0, NULL, 0, name, strlen(name)); }

unsigned char nug_desk_pat[8] = { 0xAA, 0x55, 0xAA, 0x55, 0xAA, 0x55, 0xAA, 0x55 };

void nug_desk_pattern(const unsigned char pat[8], int save)
{
	short f[1] = { save };

	memcpy(nug_desk_pat, pat, 8);
	msg(NP_DESKPAT, 0, f, 1, pat, 8);
}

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

/* (the text boxes' editing: every app has it) */
#include "nugfield.c"
