/*
 * nxfiles: the Nugget Linux file manager, in the spirit of the classic Mac
 * desktop (our own design and icons).
 *
 * Desktop icons down the right edge: the Nugget disk (the read-only root),
 * the RAM disk (/tmp), a Mac (HFS) floppy in either drive under its volume
 * name, and the Trash. Double-click a disk or folder to open its window (an
 * icon view, scrolling), an application to run it, a text file to edit it
 * (NugEdit, which asks this program to read and write a floppy's files: see
 * "NugEdit's floppy requests"), a command-line program to run it in a
 * terminal.
 *
 * Drag an icon to another disk or folder to copy it there (text files get
 * Mac line endings and type TEXT on a Mac disk, Unix ones the other way),
 * within a disk to move it, to the Trash to delete it; drag a floppy to the
 * Trash to eject it. Command-O opens, Command-E ejects, Command-W closes.
 * A floppy that isn't a Mac disk can be initialized (double-click it).
 *
 * Floppies are read and written with libhfs (hfsutils) through /dev/fd0
 * (internal) and /dev/fd1 (external): no filesystem in the kernel. The
 * drives are checked for a disk every two seconds. SIGTERM (Quit Desktop)
 * unmounts the floppies and exits.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include <unistd.h>
#include <fcntl.h>
#include <errno.h>
#include <signal.h>
#include <dirent.h>
#include <time.h>
#include <sys/stat.h>
#include <sys/time.h>
#include <sys/wait.h>
#include <sys/ioctl.h>
#include <sys/reboot.h>
#include <sys/utsname.h>
#include <linux/fd.h>
#include <sys/socket.h>
#include <net/if.h>
#include "nano-X.h"
#include "romcursor.h"
#include "hfs.h"
#include "fsave.h"
#include "../../nanox/wmicons.h"	/* the programs' own icons, as their tiles */
#include <sys/select.h>

/* the Mac Plus floppy driver's: bit 0 a disk in, bit 1 locked */
#define MACFD_STATUS	_IOR(2, 0x60, int)

/* ---------- icons: 32x32, drawn from shapes at startup ---------- */

enum { I_FOLDER, I_DOC, I_TEXT, I_APP, I_FLOPPY, I_BADDISK, I_HD, I_RAM,
	I_TRASH, I_COUNT };

typedef struct {
	GR_BITMAP bits[64];	/* 32 rows of 2 words, MSB first */
	GR_BITMAP mask[64];
} Icon;

/* [I_COUNT], and wins below: allocated at the start (main), not static
 * data: its data, bss and a 16 KB stack must fit a 32 KB block */
static Icon *icons;

static void px(GR_BITMAP *b, int x, int y)
{
	if (x >= 0 && x < 32 && y >= 0 && y < 32)
		b[y * 2 + (x >> 4)] |= 0x8000 >> (x & 15);
}

/* (a word's worth of bits at a time: a pixel at a time, through px, the
 * icons took ~0.4 s to make at every desktop start, in MAME) */
static void hline(GR_BITMAP *b, int x1, int x2, int y)
{
	if (y < 0 || y >= 32)
		return;
	if (x1 < 0)
		x1 = 0;
	if (x2 > 31)
		x2 = 31;
	while (x1 <= x2) {
		int w = x1 >> 4, e = (w << 4) + 15 < x2 ? (w << 4) + 15 : x2;

		b[y * 2 + w] |= (0xffff >> (x1 & 15)) & (0xffff << (15 - (e & 15)));
		x1 = e + 1;
	}
}

static void vline(GR_BITMAP *b, int x, int y1, int y2)
{
	for (; y1 <= y2; y1++)
		px(b, x, y1);
}

static void box(GR_BITMAP *b, int x1, int y1, int x2, int y2)
{
	hline(b, x1, x2, y1);
	hline(b, x1, x2, y2);
	vline(b, x1, y1, y2);
	vline(b, x2, y1, y2);
}

static void fill(GR_BITMAP *b, int x1, int y1, int x2, int y2)
{
	for (; y1 <= y2; y1++)
		hline(b, x1, x2, y1);
}

/* a page with its top right corner folded over */
static void page(Icon *ic)
{
	int i;

	box(ic->bits, 6, 1, 25, 30);
	for (i = 0; i < 6; i++) {
		/* cut the corner off the outline and the mask */
		ic->bits[(1 + i) * 2 + 1] &= ~(0xffff >> (4 + i));
		px(ic->bits, 20 + i, 1 + i);		/* the diagonal */
	}
	vline(ic->bits, 19, 1, 7);			/* the fold */
	hline(ic->bits, 19, 25, 7);
	vline(ic->bits, 25, 7, 30);
	fill(ic->mask, 6, 1, 25, 30);
	for (i = 0; i < 6; i++)
		ic->mask[(1 + i) * 2 + 1] &= ~(0xffff >> (5 + i));
}

static void make_icons(void)
{
	Icon *ic;
	int i;

	memset(icons, 0, I_COUNT * sizeof(*icons));

	ic = &icons[I_FOLDER];		/* a folder, Lisa style: a plain body, a */
	box(ic->bits, 0, 9, 31, 27);	/* rounded tab on its top edge */
	hline(ic->bits, 4, 11, 6);	/* the tab's top */
	hline(ic->bits, 2, 3, 7);	/* stepping down to the body */
	hline(ic->bits, 12, 13, 7);
	hline(ic->bits, 1, 2, 8);
	hline(ic->bits, 13, 14, 8);
	fill(ic->mask, 0, 9, 31, 27);
	fill(ic->mask, 4, 6, 11, 6);
	fill(ic->mask, 2, 7, 13, 7);
	fill(ic->mask, 1, 8, 14, 8);

	page(&icons[I_DOC]);		/* a plain document */

	page(&icons[I_TEXT]);		/* a document with lines of text */
	for (i = 11; i <= 26; i += 3)
		hline(icons[I_TEXT].bits, 9, i == 26 ? 16 : 22, i);

	ic = &icons[I_APP];		/* a program: a little window */
	box(ic->bits, 2, 4, 29, 27);
	fill(ic->bits, 2, 4, 29, 9);
	hline(ic->bits, 6, 18, 14);
	hline(ic->bits, 6, 24, 17);
	hline(ic->bits, 6, 14, 20);
	fill(ic->bits, 6, 23, 8, 24);
	fill(ic->mask, 2, 4, 29, 27);

	ic = &icons[I_FLOPPY];		/* a 3.5" disk: shutter, label */
	box(ic->bits, 2, 2, 29, 29);
	box(ic->bits, 9, 2, 23, 12);
	fill(ic->bits, 18, 4, 20, 10);
	box(ic->bits, 6, 16, 25, 29);
	hline(ic->bits, 9, 22, 20);
	hline(ic->bits, 9, 19, 23);
	fill(ic->mask, 2, 2, 29, 29);

	icons[I_BADDISK] = icons[I_FLOPPY];	/* the same, a question mark */
	ic = &icons[I_BADDISK];
	fill(ic->bits, 7, 17, 24, 28);
	for (i = 17; i <= 28; i++) {		/* clear the label back out */
		int x;

		for (x = 7; x <= 24; x++)
			ic->bits[i * 2 + (x >> 4)] &= ~(0x8000 >> (x & 15));
	}
	hline(ic->bits, 14, 17, 18);
	px(ic->bits, 13, 19); px(ic->bits, 18, 19);
	px(ic->bits, 18, 20); px(ic->bits, 17, 21);
	px(ic->bits, 16, 22); vline(ic->bits, 15, 23, 24);
	px(ic->bits, 15, 27);

	ic = &icons[I_HD];		/* the system disk: a drive box */
	box(ic->bits, 1, 10, 30, 23);
	hline(ic->bits, 4, 20, 14);
	fill(ic->bits, 24, 18, 26, 19);
	hline(ic->bits, 2, 29, 24);
	fill(ic->mask, 1, 10, 30, 24);

	ic = &icons[I_RAM];		/* the RAM disk: a chip with pins */
	fill(ic->bits, 7, 7, 24, 24);
	for (i = 9; i <= 23; i += 3) {
		hline(ic->bits, 2, 6, i);
		hline(ic->bits, 25, 29, i);
	}
	fill(ic->mask, 7, 7, 24, 24);
	for (i = 9; i <= 23; i += 3) {
		hline(ic->mask, 2, 6, i);
		hline(ic->mask, 25, 29, i);
	}

	ic = &icons[I_TRASH];		/* a can: handle, lid, ribbed body */
	box(ic->bits, 13, 2, 18, 5);
	box(ic->bits, 6, 5, 25, 8);
	box(ic->bits, 8, 8, 23, 30);
	for (i = 12; i <= 20; i += 4)
		vline(ic->bits, i, 11, 27);
	fill(ic->mask, 13, 2, 18, 5);
	fill(ic->mask, 6, 5, 25, 8);
	fill(ic->mask, 8, 8, 23, 30);
}

/* the RAM chip: hollow out a label area (white) inside the black chip */
static void ram_label(void)
{
	Icon *ic = &icons[I_RAM];
	int y, x;

	for (y = 10; y <= 21; y++)
		for (x = 10; x <= 21; x++)
			ic->bits[y * 2 + (x >> 4)] &= ~(0x8000 >> (x & 15));
	box(ic->bits, 12, 12, 19, 19);
}

/* ---------- volumes, items, windows ---------- */

enum { V_UNIX, V_HFS };
enum { K_FOLDER, K_APP, K_TEXT, K_FILE, K_MACAPP };

typedef struct {
	char name[32];
	char label[16];		/* as shown: cut to fit the icon's cell */
	unsigned char kind;
	unsigned char sel;
	unsigned long size;
	char type[5], creator[5];	/* HFS files */
} Item;

#define NVOL	4		/* Nugget, RAM disk, two floppies */
enum { VS_EMPTY, VS_HFS, VS_OTHER, VS_NUGGET };

typedef struct {
	int type;		/* V_UNIX, V_HFS */
	int state;		/* floppies: VS_... */
	char name[32];		/* volume name (HFS), or as shown */
	const char *root;	/* V_UNIX: its directory */
	hfsvol *hv;		/* V_HFS */
	int drive;		/* floppies: 0 internal, 1 external */
	int icon;		/* I_... */
	int readonly;
	GR_WINDOW_ID wid;	/* its desktop icon, if shown */
	int sel;
	char why[64];		/* why it couldn't be read as a Mac disk */
} Vol;

static Vol vols[NVOL];
static GR_WINDOW_ID trash_wid;
static int trash_sel;

#define MAXWIN	8
#define CELLW	72
#define CELLH	54
#define SBW	16		/* scroll bar */

typedef struct {
	GR_WINDOW_ID wid;
	int vol;
	char path[200];		/* "/tmp/x", or "Disk:Folder" */
	Item *items;
	int n;
	int w, h;
	int scroll;		/* pixels */
	unsigned long order;	/* when last used: the front one is highest */
	int fresh;		/* drawn as it opened: its first exposure's done */
	/* to draw once the events that came together are in (mark_dirty) */
	int dirty, dclear, dx0, dy0, dx1, dy1;
} Win;

static Win *wins;		/* [MAXWIN] */
static unsigned long order_counter;

static GR_GC_ID gc;
static GR_GC_ID xor_gc;		/* outlines on the desktop: dragging, zooming */
static GR_FONT_ID font;
static int font_h, font_ascent;
static volatile sig_atomic_t quitting;

static void redraw_win(Win *w, int x, int y, int width, int height, int clear);
static void refresh_all(int vol);

/* ---------- small helpers ---------- */

static void child_path(char *out, size_t n, const Vol *v, const char *dir,
		       const char *name)
{
	if (v->type == V_HFS)
		snprintf(out, n, "%s%s%s", dir,
			 dir[strlen(dir) - 1] == ':' ? "" : ":", name);
	else
		snprintf(out, n, "%s%s%s", dir, strcmp(dir, "/") ? "/" : "", name);
}

static const char *last_part(const Vol *v, const char *path)
{
	const char *p;

	if (v->type == V_HFS) {
		size_t l = strlen(path);

		if (path[l - 1] == ':')
			return v->name;
		p = strrchr(path, ':');
		return p ? p + 1 : path;
	}
	if (!strcmp(path, v->root))
		return v->name;
	p = strrchr(path, '/');
	return p ? p + 1 : path;
}

static unsigned char char_w[256];	/* the label font's widths */

/* (from the font's own table: no round trip to the server per label) */
static int text_width(const char *s, int n)
{
	int w = 0;

	while (n-- > 0)
		w += char_w[(unsigned char)*s++];
	return w;
}

static void make_label(Item *it)
{
	int n = strlen(it->name);

	if (n > (int)sizeof(it->label) - 1)
		n = sizeof(it->label) - 1;
	while (n > 1 && text_width(it->name, n) > CELLW - 6)
		n--;
	memcpy(it->label, it->name, n);
	it->label[n] = 0;
	if (n < (int)strlen(it->name) && n > 2) {	/* cut: show it */
		it->label[n - 1] = '.';
		it->label[n - 2] = '.';
	}
}

static void set_fg(GR_COLOR c)
{
	GrSetGCForeground(gc, c);
}

/*
 * The desktop's 50% grey, in a window at an even x,y (x here even too):
 * as few bitmaps as fit a request (Nano-X's are at most 2 KB).
 */
static void grey(GR_WINDOW_ID wid, int x, int y, int w, int h)
{
	static GR_BITMAP pat[6 * 80];
	int words = (w + 15) / 16, rows, i, j;

	if (words > 6)
		words = 6, w = 96;
	rows = 80;
	GrSetGCUseBackground(gc, GR_TRUE);
	set_fg(BLACK);
	GrSetGCBackground(gc, WHITE);
	while (h > 0) {
		int n = h < rows ? h : rows;

		for (i = 0; i < n; i++)
			for (j = 0; j < words; j++)
				pat[i * words + j] = ((y + i) & 1) ? 0x5555 : 0xAAAA;
		GrBitmap(wid, gc, x, y, w, n, pat);
		y += n;
		h -= n;
	}
	GrSetGCUseBackground(gc, GR_FALSE);
}

/*
 * The desktop's pattern (the Wallpaper app chooses it; a Mac disk's
 * "Nugget Settings:Desktop" brings it back): the server paints the root
 * with it (GrSetDesktopPattern), and the desktop icons' windows are filled
 * with it here, lined up with the screen -- at sx, sy on it.
 */
static unsigned char desk_pat[8] = { 0xAA, 0x55, 0xAA, 0x55, 0xAA, 0x55, 0xAA, 0x55 };

static void desk_fill(GR_WINDOW_ID wid, int sx, int sy, int w, int h)
{
	static GR_BITMAP pat[6 * 80];
	int words = (w + 15) / 16, rows = 80, y = 0, i, j, rot = sx & 7;

	if (words > 6)
		words = 6, w = 96;
	GrSetGCUseBackground(gc, GR_TRUE);
	set_fg(BLACK);
	GrSetGCBackground(gc, WHITE);
	while (h > 0) {
		int n = h < rows ? h : rows;

		for (i = 0; i < n; i++) {
			unsigned b = desk_pat[(sy + y + i) & 7];

			b = (b << rot | b >> (8 - rot)) & 0xff;	/* (the window's x 0: sx's bit) */
			for (j = 0; j < words; j++)
				pat[i * words + j] = b << 8 | b;
		}
		GrBitmap(wid, gc, 0, y, w, n, pat);
		y += n;
		h -= n;
	}
	GrSetGCUseBackground(gc, GR_FALSE);
}

/* (on white already, unselected, the white of the icon's shape needn't
 * be drawn: one request fewer an icon) */
static int on_white;

/* (an icon from I_COUNT on is a program's own: wm_icons[icon - I_COUNT]) */
static void draw_icon(GR_WINDOW_ID wid, int x, int y, int icon, int sel)
{
	const GR_BITMAP *bits = icon < I_COUNT ? icons[icon].bits : wm_icons[icon - I_COUNT];
	const GR_BITMAP *mask = icon < I_COUNT ? icons[icon].mask : wm_masks[icon - I_COUNT];

	GrSetGCUseBackground(gc, GR_FALSE);
	if (sel || !on_white) {
		set_fg(sel ? BLACK : WHITE);
		GrBitmap(wid, gc, x, y, 32, 32, (GR_BITMAP *)mask);
	}
	set_fg(sel ? WHITE : BLACK);
	GrBitmap(wid, gc, x, y, 32, 32, (GR_BITMAP *)bits);
	set_fg(BLACK);
}

/* a label centred at cx, top y: white box (black when selected) */
static void draw_label(GR_WINDOW_ID wid, int cx, int y, const char *s, int sel)
{
	int n = strlen(s), w = text_width(s, n);

	if (sel || !on_white) {
		set_fg(sel ? BLACK : WHITE);
		GrFillRect(wid, gc, cx - w / 2 - 2, y, w + 4, font_h + 1);
	}
	set_fg(sel ? WHITE : BLACK);
	GrText(wid, gc, cx - w / 2, y, (void *)s, n, GR_TFASCII | GR_TFTOP);
	set_fg(BLACK);
}

/* ---------- alerts ---------- */

/*
 * A message with buttons ("OK", or "Cancel" and another): returns the
 * button chosen, 0 for the first. Other windows keep being redrawn.
 */
static Win *find_win(GR_WINDOW_ID wid);
static void redraw_desk_icon(GR_WINDOW_ID wid);

static int bar_event(GR_EVENT *ev);
static void serve_requests(void);

/* a button held down: inverted (again: as it was) */
static void invert_rect(GR_WINDOW_ID wid, int x, int y, int w, int h)
{
	GrSetGCMode(gc, GR_MODE_XOR);
	set_fg(BLACK);
	GrFillRect(wid, gc, x, y, w, h);
	GrSetGCMode(gc, GR_MODE_COPY);
}

/* an alert with a title in its caption ("" for none) */
static int alert_t(const char *title, const char *msg, const char *b0, const char *b1)
{
	int W = 360, H = 110, nb = b1 ? 2 : 1, chosen = -1, i, lines = 0;
	int tx = 16;	/* the text's left */
	GR_WINDOW_ID wid;
	GR_EVENT ev;
	int bx[2], by, bw = 76, bh = 20, held = -1;
	GR_WINDOW_ID was = GrGetFocus();	/* active again after */
	const char *q;

	/* as big as the message needs: its lines, the widest, the buttons */
	for (q = msg; *q; lines++) {
		const char *e = strchr(q, '\n');
		int n = e ? e - q : (int)strlen(q);

		if (text_width(q, n) + tx + 16 > W)
			W = text_width(q, n) + tx + 16;
		q += n + (e != NULL);
	}
	if (W > 500)
		W = 500;
	if (14 + lines * (font_h + 2) + 46 > H)
		H = 14 + lines * (font_h + 2) + 46;
	by = H - 30;

	/* NOAUTOMOVE: where asked, centred (else the window manager would
	 * cascade it like a new document window) */
	wid = GrNewWindowEx(GR_WM_PROPS_APPWINDOW | GR_WM_PROPS_NORESIZE | GR_WM_PROPS_SAVEUNDER |
			    GR_WM_PROPS_NOMOVE | GR_WM_PROPS_NOAUTOMOVE, (char *)title, GR_ROOT_WINDOW_ID,
			    /* the frame goes there: a border round it, the
			     * caption (19) and its line above */
			    (512 - W - 2) / 2, (342 - H - 22) / 2, W, H, WHITE);
	GrSelectEvents(wid, GR_EVENT_MASK_EXPOSURE | GR_EVENT_MASK_BUTTON_DOWN |
		       GR_EVENT_MASK_BUTTON_UP | GR_EVENT_MASK_KEY_DOWN | GR_EVENT_MASK_CLOSE_REQ);
	GrMapWindow(wid);
	GrSetFocus(wid);
	bx[0] = W - 16 - bw;
	bx[1] = W - 16 - 2 * bw - 12;
	while (chosen < 0) {
		GrGetNextEvent(&ev);
		switch (ev.type) {
		case GR_EVENT_TYPE_EXPOSURE:
			if (ev.exposure.wid == wid) {
				const char *p = msg;
				int y = 14;

				while (*p) {	/* lines, at '\n' */
					const char *e = strchr(p, '\n');
					int n = e ? e - p : (int)strlen(p);

					GrText(wid, gc, tx, y, (void *)p, n,
					       GR_TFASCII | GR_TFTOP);
					y += font_h + 2;
					p += n + (e != NULL);
				}
				for (i = 0; i < nb; i++) {
					const char *t = i ? b0 : (b1 ? b1 : b0);

					GrRect(wid, gc, bx[i], by, bw, bh);
					if (i == 0)	/* the default: a heavier box */
						GrRect(wid, gc, bx[i] - 2, by - 2,
						       bw + 4, bh + 4);
					/* (2 down: Chicago's capitals centred, as on the Mac) */
					GrText(wid, gc, bx[i] + (bw - text_width(t, strlen(t))) / 2,
					       by + (bh - font_h) / 2, (void *)t, strlen(t),
					       GR_TFASCII | GR_TFTOP);
					if (i == held)
						invert_rect(wid, bx[i], by, bw, bh);
				}
			} else {
				Win *w = find_win(ev.exposure.wid);

				if (w)
					redraw_win(w, ev.exposure.x, ev.exposure.y,
						   ev.exposure.width, ev.exposure.height, 0);
				else if (!bar_event(&ev))
					redraw_desk_icon(ev.exposure.wid);
			}
			break;
		case GR_EVENT_TYPE_BUTTON_DOWN:	/* held: inverted till let go */
			if (ev.button.wid != wid)
				break;
			for (i = 0; i < nb; i++)
				if (ev.button.x >= bx[i] && ev.button.x < bx[i] + bw &&
				    ev.button.y >= by && ev.button.y < by + bh) {
					held = i;
					invert_rect(wid, bx[i], by, bw, bh);
				}
			break;
		case GR_EVENT_TYPE_BUTTON_UP:	/* chosen if let go on it */
			if (ev.button.wid != wid || held < 0)
				break;
			invert_rect(wid, bx[held], by, bw, bh);
			if (ev.button.x >= bx[held] && ev.button.x < bx[held] + bw &&
			    ev.button.y >= by && ev.button.y < by + bh)
				chosen = held;
			held = -1;
			break;
		case GR_EVENT_TYPE_KEY_DOWN:
			if (ev.keystroke.ch == '\r' || ev.keystroke.ch == '\n')
				chosen = 0;
			else if (ev.keystroke.ch == 27 && b1)
				chosen = 1;
			break;
		case GR_EVENT_TYPE_CLOSE_REQ:
			if (ev.general.wid == wid)
				chosen = b1 ? 1 : 0;
			break;
		case GR_EVENT_TYPE_FDINPUT:
			serve_requests();
			break;
		}
	}
	GrDestroyWindow(wid);
	if (was && was != GR_ROOT_WINDOW_ID) {
		GR_WINDOW_INFO wi;

		GrGetWindowInfo(was, &wi);	/* (still there? a bad id is fatal) */
		if (wi.wid == was && wi.mapped)
			GrSetFocus(was);
	}
	/* b1 given: button 0 is b1 (the action, default), 1 is b0 (Cancel) */
	return b1 ? (chosen == 0 ? 1 : 0) : 0;
}

/*
 * A "please wait" note while something slow happens (NULL takes it down),
 * in the Lisa's style: a black triangle, point down, "Wait" in it, and
 * the message beside it, in a double-bordered box.
 */
#define WAIT_W	300
#define WAIT_H	72
static GR_WINDOW_ID busy_wid;

static void busy(const char *msg)
{
	/* (60 by 50: room in it for "Wait" in Chicago, the ROM's font) */
	int y, tw = 60, th = 50, tx = 16, ty = (WAIT_H - 50) / 2;

	if (busy_wid) {
		GrDestroyWindow(busy_wid);
		busy_wid = 0;
	}
	if (!msg)
		return;
	busy_wid = GrNewWindowEx(GR_WM_PROPS_NODECORATE | GR_WM_PROPS_SAVEUNDER, "", GR_ROOT_WINDOW_ID,
				 (512 - WAIT_W) / 2, (342 - WAIT_H) / 2, WAIT_W, WAIT_H, WHITE);
	GrMapWindow(busy_wid);
	GrRect(busy_wid, gc, 0, 0, WAIT_W, WAIT_H);
	GrRect(busy_wid, gc, 3, 3, WAIT_W - 6, WAIT_H - 6);
	GrRect(busy_wid, gc, 4, 4, WAIT_W - 8, WAIT_H - 8);
	/* the triangle, in one bitmap: tw wide at the top, a point at the
	 * bottom */
	{
		static GR_BITMAP tri[50 * 4];	/* th rows of tw (60) bits */

		for (y = 0; y < th; y++) {
			int half = (tw / 2) * (th - 1 - y) / (th - 1), x;

			for (x = 0; x < 4; x++)
				tri[y * 4 + x] = 0;
			for (x = tw / 2 - half; x <= tw / 2 + half && x < tw; x++)
				tri[y * 4 + x / 16] |= 0x8000 >> (x % 16);
		}
		GrBitmap(busy_wid, gc, tx, ty, tw, th, tri);
	}
	GrSetGCForeground(gc, WHITE);
	GrText(busy_wid, gc, tx + (tw - text_width("Wait", 4)) / 2, ty + 3, "Wait", 4,
	       GR_TFASCII | GR_TFTOP);
	GrSetGCForeground(gc, BLACK);
	GrText(busy_wid, gc, tx + tw + 20, (WAIT_H - font_h) / 2, (void *)msg, strlen(msg),
	       GR_TFASCII | GR_TFTOP);
	GrFlush();
}

static int alert(const char *msg, const char *b0, const char *b1)
{
	return alert_t("", msg, b0, b1);
}

/* ---------- reading folders ---------- */

static int is_text_unix(const char *path, const struct stat *st)
{
	char buf[256];
	int fd, n, i;
	const char *dot = strrchr(path, '.');

	if (dot && (!strcmp(dot, ".txt") || !strcmp(dot, ".c") ||
		    !strcmp(dot, ".h") || !strcmp(dot, ".sh") || !strcmp(dot, ".md")))
		return 1;
	if (st->st_size == 0)
		return 1;
	if ((fd = open(path, O_RDONLY | O_NONBLOCK)) < 0)
		return 0;
	n = read(fd, buf, sizeof(buf));
	close(fd);
	for (i = 0; i < n; i++)
		if (!buf[i])
			return 0;
	return n >= 0;
}

static int cmp_items(const void *a, const void *b)
{
	return strcasecmp(((const Item *)a)->name, ((const Item *)b)->name);
}

static void add_item(Win *w, int *cap, const char *name, int kind,
		     unsigned long size, const char *type, const char *creator)
{
	Item *it;

	if (w->n == *cap) {
		int nc = *cap ? *cap * 2 : 32;
		Item *ni = realloc(w->items, nc * sizeof(Item));

		if (!ni)
			return;
		w->items = ni;
		*cap = nc;
	}
	it = &w->items[w->n++];
	memset(it, 0, sizeof(*it));
	strncpy(it->name, name, sizeof(it->name) - 1);
	it->kind = kind;
	it->size = size;
	if (type) {
		memcpy(it->type, type, 4);
		memcpy(it->creator, creator, 4);
	}
	make_label(it);
}

static void load_win(Win *w)
{
	Vol *v = &vols[w->vol];
	int cap = 0;

	free(w->items);
	w->items = NULL;
	w->n = 0;
	if (v->type == V_HFS) {
		hfsdir *d = v->hv ? hfs_opendir(v->hv, w->path) : NULL;
		hfsdirent e;

		if (!d)
			return;
		while (hfs_readdir(d, &e) == 0) {
			int kind;

			if (e.fdflags & HFS_FNDR_ISINVISIBLE)
				continue;
			if (e.flags & HFS_ISDIR)
				kind = K_FOLDER;
			else if (!strcmp(e.u.file.type, "TEXT"))
				kind = K_TEXT;
			else if (!strcmp(e.u.file.type, "APPL"))
				kind = K_MACAPP;
			else
				kind = K_FILE;
			add_item(w, &cap, e.name, kind,
				 (e.flags & HFS_ISDIR) ? 0 : e.u.file.dsize,
				 (e.flags & HFS_ISDIR) ? NULL : e.u.file.type,
				 e.u.file.creator);
		}
		hfs_closedir(d);
	} else {
		DIR *d = opendir(w->path);
		struct dirent *de;
		char p[260];
		struct stat st;

		if (!d)
			return;
		/* in a bin folder, the links are BusyBox's programs; in /apps,
		 * the desktop's (following each, to stat what it's a link to,
		 * was ~15 ms a link: most of opening /apps) */
		int bindir = !strcmp(w->path, "/bin") || !strcmp(w->path, "/sbin") ||
			     !strcmp(w->path, "/usr/bin") || !strcmp(w->path, "/usr/sbin") ||
			     !strcmp(w->path, "/apps");

		while ((de = readdir(d))) {
			int kind;

			if (de->d_name[0] == '.')
				continue;
			/*
			 * What the listing says, where that's enough: each stat
			 * makes the kernel search the folder for the name again
			 * (romfs looks names up one entry at a time), which made
			 * /bin, 300 entries, take seconds.
			 */
			if (de->d_type == DT_DIR) {
				add_item(w, &cap, de->d_name, K_FOLDER, 0, NULL, NULL);
				continue;
			}
			if (de->d_type == DT_LNK && bindir) {
				add_item(w, &cap, de->d_name, K_APP, 0, NULL, NULL);
				continue;
			}
			child_path(p, sizeof(p), v, w->path, de->d_name);
			if (stat(p, &st) < 0)
				continue;
			if (S_ISDIR(st.st_mode))
				kind = K_FOLDER;
			else if (!S_ISREG(st.st_mode))
				kind = K_FILE;
			else if (st.st_mode & 0111)
				kind = K_APP;
			else
				kind = is_text_unix(p, &st) ? K_TEXT : K_FILE;
			add_item(w, &cap, de->d_name, kind, st.st_size, NULL, NULL);
		}
		closedir(d);
	}
	qsort(w->items, w->n, sizeof(Item), cmp_items);
}

/* ---------- folder windows ---------- */

static int cols_of(Win *w)
{
	int c = (w->w - SBW) / CELLW;

	return c < 1 ? 1 : c;
}

static int content_h(Win *w)
{
	int c = cols_of(w);

	return ((w->n + c - 1) / c) * CELLH + 4;
}

static void clamp_scroll(Win *w)
{
	int max = content_h(w) - w->h;

	if (w->scroll > max)
		w->scroll = max;
	if (w->scroll < 0)
		w->scroll = 0;
}

static int item_kind_icon(const Item *it)
{
	unsigned i;

	switch (it->kind) {
	case K_FOLDER: return I_FOLDER;
	case K_APP:	/* one of ours: its own icon */
		for (i = 0; i < sizeof(wm_icon_names) / sizeof(wm_icon_names[0]); i++)
			if (!strcasecmp(it->name, wm_icon_names[i].name))
				return I_COUNT + wm_icon_names[i].icon;
		return I_APP;
	case K_MACAPP: return I_APP;
	case K_TEXT: return I_TEXT;
	default: return I_DOC;
	}
}

static void item_pos(Win *w, int i, int *x, int *y)
{
	int c = cols_of(w);

	*x = (i % c) * CELLW;
	*y = (i / c) * CELLH + 4 - w->scroll;
}

/* an item; cleared first unless its cell is known to be white already */
static void draw_item_on(Win *w, int i, int clear)
{
	int x, y;

	item_pos(w, i, &x, &y);
	if (y + CELLH <= 0 || y >= w->h)
		return;
	if (clear) {
		set_fg(WHITE);
		GrFillRect(w->wid, gc, x, y, CELLW, CELLH);
	}
	on_white = !w->items[i].sel;
	draw_icon(w->wid, x + (CELLW - 32) / 2, y, item_kind_icon(&w->items[i]),
		  w->items[i].sel);
	draw_label(w->wid, x + CELLW / 2, y + 34, w->items[i].label,
		   w->items[i].sel);
	on_white = 0;
}

static void draw_item(Win *w, int i)
{
	draw_item_on(w, i, 1);
}

static void draw_scrollbar(Win *w)
{
	int x = w->w - SBW, ch = content_h(w), track = w->h - 2 * SBW;
	int i;

	set_fg(WHITE);
	GrFillRect(w->wid, gc, x, 0, SBW, w->h);
	set_fg(BLACK);
	GrLine(w->wid, gc, x, 0, x, w->h - 1);
	GrLine(w->wid, gc, x, SBW - 1, w->w - 1, SBW - 1);
	GrLine(w->wid, gc, x, w->h - SBW, w->w - 1, w->h - SBW);
	for (i = 0; i < 5; i++) {	/* the arrows */
		GrLine(w->wid, gc, x + 8 - i, 4 + i, x + 8 + i, 4 + i);
		GrLine(w->wid, gc, x + 8 - i, w->h - 5 - i, x + 8 + i, w->h - 5 - i);
	}
	if (ch > w->h && track > SBW) {	/* scrollable: grey, and the thumb */
		int ty = SBW + (track - SBW) * w->scroll / (ch - w->h);

		grey(w->wid, x + 1, SBW, SBW - 1, track);
		set_fg(WHITE);
		GrFillRect(w->wid, gc, x + 1, ty, SBW - 1, SBW);
		set_fg(BLACK);
		GrRect(w->wid, gc, x, ty, SBW, SBW);
	}
}

/*
 * The area, or the whole window. For an exposure (clear 0) the server has
 * already cleared it to the window's white: filling it again cost as much
 * as drawing the icons.
 */
static void redraw_win(Win *w, int x, int y, int width, int height, int clear)
{
	int i;

	if (clear) {
		set_fg(WHITE);
		GrFillRect(w->wid, gc, x, y, width, height);
	}
	for (i = 0; i < w->n; i++) {
		int ix, iy;

		item_pos(w, i, &ix, &iy);
		if (ix < x + width && ix + CELLW > x && iy < y + height &&
		    iy + CELLH > y)
			draw_item_on(w, i, 0);	/* the area was just cleared */
	}
	if (x + width > w->w - SBW)
		draw_scrollbar(w);
}

/*
 * x, y, width, height of w to be redrawn (clear: cleared first), once the
 * events that came with this one are in: a resize's exposure and its new
 * size came together, and the window was drawn at its old size first.
 */
static void mark_dirty(Win *w, int x, int y, int width, int height, int clear)
{
	if (!w->dirty) {
		w->dx0 = x, w->dy0 = y, w->dx1 = x + width, w->dy1 = y + height;
		w->dclear = clear;
		w->dirty = 1;
		return;
	}
	if (x < w->dx0) w->dx0 = x;
	if (y < w->dy0) w->dy0 = y;
	if (x + width > w->dx1) w->dx1 = x + width;
	if (y + height > w->dy1) w->dy1 = y + height;
	w->dclear |= clear;
}

static void draw_dirty(void)
{
	int i;

	for (i = 0; i < MAXWIN; i++) {
		Win *w = &wins[i];

		if (w->wid && w->dirty) {
			w->dirty = 0;
			redraw_win(w, w->dx0, w->dy0, w->dx1 - w->dx0, w->dy1 - w->dy0, w->dclear);
		}
	}
}

static Win *find_win(GR_WINDOW_ID wid)
{
	int i;

	for (i = 0; i < MAXWIN; i++)
		if (wins[i].wid && wins[i].wid == wid)
			return &wins[i];
	return NULL;
}

static void open_win(int vol, const char *path)
{
	Win *w = NULL;
	int i;

	for (i = 0; i < MAXWIN; i++)	/* already open: to the front */
		if (wins[i].wid && wins[i].vol == vol && !strcmp(wins[i].path, path)) {
			GrRaiseWindow(wins[i].wid);
			GrSetFocus(wins[i].wid);
			wins[i].order = ++order_counter;
			return;
		}
	for (i = 0; i < MAXWIN && !w; i++)
		if (!wins[i].wid)
			w = &wins[i];
	if (!w) {
		alert("Too many windows are open.\nClose one first.", "OK", NULL);
		return;
	}
	memset(w, 0, sizeof(*w));
	w->vol = vol;
	strncpy(w->path, path, sizeof(w->path) - 1);
	/* (a note only for a floppy: putting it up and taking it down has the
	 * windows under it redrawn, which costs more than reading a RAM folder) */
	if (vols[vol].type == V_HFS)
		busy("Reading...");
	load_win(w);
	if (vols[vol].type == V_HFS)
		busy(NULL);
	w->w = 5 * CELLW + SBW;
	w->h = 3 * CELLH + 4;
	w->order = ++order_counter;
	w->wid = GrNewWindowEx(GR_WM_PROPS_APPWINDOW, (char *)last_part(&vols[vol], path),
			       GR_ROOT_WINDOW_ID, -1, -1, w->w, w->h, WHITE);
	GrSelectEvents(w->wid, GR_EVENT_MASK_EXPOSURE | GR_EVENT_MASK_BUTTON_DOWN |
		       GR_EVENT_MASK_BUTTON_UP | GR_EVENT_MASK_MOUSE_POSITION |
		       GR_EVENT_MASK_KEY_DOWN | GR_EVENT_MASK_CLOSE_REQ |
		       GR_EVENT_MASK_UPDATE_SIZE);
	GrMapWindow(w->wid);
	/* drawn now (the server's framed and cleared it, in order), not
	 * when its exposure comes back: that was a round trip later */
	redraw_win(w, 0, 0, w->w, w->h, 0);
	w->fresh = 1;
}

static void close_win(Win *w)
{
	GrDestroyWindow(w->wid);
	free(w->items);
	memset(w, 0, sizeof(*w));
}

/* close the windows of a volume (ejected) */
static void close_vol_wins(int vol)
{
	int i;

	for (i = 0; i < MAXWIN; i++)
		if (wins[i].wid && wins[i].vol == vol)
			close_win(&wins[i]);
}

static void refresh_all(int vol)
{
	int i;

	for (i = 0; i < MAXWIN; i++)
		if (wins[i].wid && (vol < 0 || wins[i].vol == vol)) {
			load_win(&wins[i]);
			clamp_scroll(&wins[i]);
			redraw_win(&wins[i], 0, 0, wins[i].w, wins[i].h, 1);
		}
}

/* the screen position of a window's top left */
static void win_origin(GR_WINDOW_ID wid, int *x, int *y)
{
	GR_WINDOW_INFO info;

	*x = *y = 0;
	while (wid && wid != GR_ROOT_WINDOW_ID) {
		GrGetWindowInfo(wid, &info);
		*x += info.x;
		*y += info.y;
		wid = info.parent;
	}
}

static int hit_item(Win *w, int x, int y)
{
	int c = cols_of(w), col = x / CELLW, row, i, ix, iy;

	if (x >= w->w - SBW || col >= c)
		return -1;
	row = (y + w->scroll - 4) / CELLH;
	i = row * c + col;
	if (i < 0 || i >= w->n || y + w->scroll - 4 < 0)
		return -1;
	item_pos(w, i, &ix, &iy);
	/* the icon, or the label under it */
	if ((y - iy < 33 && x - ix >= (CELLW - 32) / 2 && x - ix < (CELLW + 32) / 2) ||
	    (y - iy >= 33 && y - iy < 34 + font_h + 1))
		return i;
	return -1;
}

/*
 * Selected: item idx of window keep, or desktop icon kvol (-2 the Trash;
 * -1 none); everything else not. Only what changes is redrawn: a click on
 * a desktop icon redrew it twice (off, then on), four times a double-click.
 */
static void desk_sel_set(int v, int on);

static void select_with(Win *keep, int idx, int kvol)
{
	int i, j;

	for (i = 0; i < MAXWIN; i++) {
		Win *w = &wins[i];

		if (!w->wid)
			continue;
		for (j = 0; j < w->n; j++) {
			int want = (w == keep && j == idx);

			if (w->items[j].sel != want) {
				w->items[j].sel = want;
				draw_item(w, j);
			}
		}
	}
	for (i = 0; i < NVOL; i++)
		if (vols[i].sel != (i == kvol))
			desk_sel_set(i, i == kvol);
	if (trash_sel != (kvol == -2))
		desk_sel_set(-2, kvol == -2);
}

static void select_only(Win *keep, int idx)
{
	select_with(keep, idx, -1);
}

/* ---------- desktop icons ---------- */

#define DIW	72
#define DIH	50
#define DIX	(512 - DIW - 2)

#define TRASH_SLOT	5	/* the bottom of the screen */

static int desk_y(int slot)
{
	return slot == TRASH_SLOT ? 342 - DIH - 4 : 26 + slot * 58;
}

static void desk_icon(GR_WINDOW_ID wid, int full);

static void redraw_desk_icon(GR_WINDOW_ID wid)
{
	desk_icon(wid, 1);
}

/*
 * full: the grey behind it too; else (only the selection's changed) the
 * icon and label alone, which cover what they covered before: the grey
 * first erased the icon, which showed.
 */
static void desk_icon(GR_WINDOW_ID wid, int full)
{
	const char *label;
	int icon, sel, i, slot;

	if (!wid)
		return;
	if (wid == trash_wid) {
		label = "Trash";
		icon = I_TRASH;
		sel = trash_sel;
		slot = TRASH_SLOT;
	} else {
		for (i = 0; i < NVOL && vols[i].wid != wid; i++)
			;
		if (i == NVOL)
			return;
		label = vols[i].name;
		icon = vols[i].icon;
		sel = vols[i].sel;
		slot = i;
	}
	if (full)
		desk_fill(wid, DIX, desk_y(slot), DIW, DIH);
	draw_icon(wid, (DIW - 32) / 2, 0, icon, sel);
	{
		char l[16];
		int n = strlen(label);

		if (n > 15)
			n = 15;
		while (n > 1 && text_width(label, n) > DIW - 6)
			n--;
		memcpy(l, label, n);
		l[n] = 0;
		draw_label(wid, DIW / 2, 34, l, sel);
	}
}

static GR_WINDOW_ID new_desk_icon(int slot)
{
	GR_WINDOW_ID wid = GrNewWindowEx(GR_WM_PROPS_NODECORATE, "",
					 GR_ROOT_WINDOW_ID, DIX, desk_y(slot),
					 DIW, DIH, WHITE);

	GrSelectEvents(wid, GR_EVENT_MASK_EXPOSURE | GR_EVENT_MASK_BUTTON_DOWN |
		       GR_EVENT_MASK_BUTTON_UP | GR_EVENT_MASK_MOUSE_POSITION |
		       GR_EVENT_MASK_KEY_DOWN);
	GrMapWindow(wid);
	GrLowerWindow(wid);
	return wid;
}

static void show_vol(int i)
{
	if (!vols[i].wid)
		vols[i].wid = new_desk_icon(i);
	else
		redraw_desk_icon(vols[i].wid);
}

static void hide_vol(int i)
{
	if (vols[i].wid) {
		GrDestroyWindow(vols[i].wid);
		vols[i].wid = 0;
	}
	vols[i].sel = 0;
}

/* ---------- floppies ---------- */

static const char *dev_of(int drive)
{
	return drive ? "/dev/fd1" : "/dev/fd0";
}

/*
 * After a change to a Mac disk: libhfs's buffers out, then the floppy
 * driver's (it holds a track in RAM until it moves on, the drive is closed
 * or synced): so that switching off doesn't lose it.
 */
static void sync_vol(int i)
{
	Vol *v = &vols[i];
	int fd;

	if (v->type != V_HFS || !v->hv)
		return;
	hfs_flush(v->hv);
	fd = open(dev_of(v->drive), O_RDONLY);
	if (fd >= 0) {
		fsync(fd);
		close(fd);
	}
}

/* a disk just found in vols[i]'s drive: an HFS volume, or something else */
/* what went wrong, as libhfs and the system say it */
static void why(char *buf, size_t n)
{
	int e = errno;

	snprintf(buf, n, "%s%s%s", hfs_error ? hfs_error : "",
		 hfs_error && e ? ": " : "", e ? strerror(e) : "");
	hfs_error = NULL;
}

/* ---------- the network ---------- */

static int net_up(void);

/*
 * A Mac disk with network settings ("Nugget Settings:Network", the Network
 * applet's) and nothing connected: connect as they say, once a session
 * (network -auto, which asks us for the file; no window).
 */
/* a pattern as 16 hex digits into desk_pat: 0, or -1 if it isn't one */
static int desk_parse(const char *h)
{
	unsigned char p[8];
	int i;

	for (i = 0; i < 16; i++)
		if (!isxdigit((unsigned char)h[i]))
			return -1;
	for (i = 0; i < 8; i++) {
		char t[3] = { h[2 * i], h[2 * i + 1], 0 };

		p[i] = strtoul(t, NULL, 16);
	}
	memcpy(desk_pat, p, 8);
	return 0;
}

static void desk_apply(void)
{
	FILE *f;
	int i;

	GrSetDesktopPattern(desk_pat);
	desk_icon(trash_wid, 1);
	for (i = 0; i < NVOL; i++)
		desk_icon(vols[i].wid, 1);
	if ((f = fopen("/tmp/.desktop-pattern", "w"))) {	/* (for Wallpaper) */
		for (i = 0; i < 8; i++)
			fprintf(f, "%02X", desk_pat[i]);
		fputc('\n', f);
		fclose(f);
	}
}

/* a Mac disk with "Nugget Settings:Desktop" (pattern=16 hex digits): that
 * pattern on the desktop */
static void desk_auto(Vol *v)
{
	char buf[64], *p;
	hfsfile *h = hfs_open(v->hv, ":Nugget Settings:Desktop");
	long n;

	if (!h)
		return;
	n = hfs_read(h, buf, sizeof(buf) - 1);
	hfs_close(h);
	buf[n > 0 ? n : 0] = 0;
	if ((p = strstr(buf, "pattern=")) && !desk_parse(p + 8))
		desk_apply();
}

static void net_auto(Vol *v)
{
	static int tried;
	hfsdirent e;
	pid_t p;

	if (tried || net_up() || hfs_stat(v->hv, ":Nugget Settings:Network", &e))
		return;
	tried = 1;
	if ((p = vfork()) == 0) {
		execl("/bin/network", "network", "-auto", (char *)NULL);
		_exit(127);
	}
}

static void mount_floppy(int i)
{
	Vol *v = &vols[i];
	hfsvolent ve;

	hfs_error = NULL;
	errno = 0;
	v->hv = hfs_mount(dev_of(v->drive), 0, HFS_MODE_ANY);
	if (!v->hv)
		why(v->why, sizeof(v->why));
	if (v->hv && hfs_vstat(v->hv, &ve) == 0) {
		v->state = VS_HFS;
		v->type = V_HFS;
		strncpy(v->name, ve.name, sizeof(v->name) - 1);
		v->icon = I_FLOPPY;
		v->readonly = (ve.flags & HFS_ISLOCKED) != 0;
		desk_auto(v);
		net_auto(v);
	} else {
		char hdr[16];
		int fd = open(dev_of(v->drive), O_RDONLY);

		if (v->hv)
			hfs_umount(v->hv);
		v->hv = NULL;
		/* a Nugget Linux floppy: its loader's header at 0xA00 */
		if (fd >= 0 && lseek(fd, 0xA00, SEEK_SET) == 0xA00 &&
		    read(fd, hdr, 16) == 16 && !memcmp(hdr, "MacPlusLinux", 12)) {
			v->state = VS_NUGGET;
			v->icon = I_FLOPPY;
			strcpy(v->name, "Nugget disk");
		} else {
			v->state = VS_OTHER;
			v->icon = I_BADDISK;
			strcpy(v->name, "Unreadable");
		}
		if (fd >= 0)
			close(fd);
	}
	show_vol(i);
}

/* a drive floppysaver is using (its pid): left alone till it's done */
static pid_t held_by[2];

static void poll_floppies(void)
{
	int i;

	for (i = 2; i < NVOL; i++) {
		int fd, d = vols[i].drive;

		if (vols[i].state != VS_EMPTY)
			continue;
		if (held_by[d]) {
			if (kill(held_by[d], 0) == 0)
				continue;
			held_by[d] = 0;		/* it's gone without saying */
		}
		fd = open(dev_of(vols[i].drive), O_RDONLY);
		if (fd < 0)
			continue;	/* empty */
		close(fd);
		busy("Reading the disk...");
		mount_floppy(i);
		busy(NULL);
	}
}

static void eject(int i)
{
	Vol *v = &vols[i];
	int fd;

	if (i < 2)
		return;
	close_vol_wins(i);
	busy("Ejecting...");
	if (v->hv) {
		hfs_umount(v->hv);
		v->hv = NULL;
	}
	fd = open(dev_of(v->drive), O_RDONLY);
	if (fd >= 0) {
		ioctl(fd, FDEJECT, 0);
		close(fd);
	}
	busy(NULL);
	v->state = VS_EMPTY;
	hide_vol(i);
}

static void redraw_pending(void);

static void initialize(int i)
{
	Vol *v = &vols[i];
	char *zero;
	int fd, n, ok = 1;

	char msg[200];

	if (v->state == VS_HFS)
		snprintf(msg, sizeof(msg), "Erase the disk \"%.30s\"?\n"
			 "Everything on it will be lost.", v->name);
	else if (v->state == VS_NUGGET)
		snprintf(msg, sizeof(msg), "This is a Nugget Linux disk, not a Mac disk.\n"
			 "Initialize it as a Mac disk? Nugget Linux\n"
			 "on it will be erased.");
	else
		snprintf(msg, sizeof(msg), "This disk couldn't be read as a Mac disk\n"
			 "(%.60s).\n"
			 "Initialize it? Everything on it will be erased.", v->why);
	if (!alert(msg, "Cancel", v->state == VS_HFS ? "Erase" : "Initialize"))
		return;
	if (v->hv) {			/* a Mac disk: let it go first */
		close_vol_wins(i);
		hfs_umount(v->hv);
		v->hv = NULL;
	}
	/* a disk formatted before (an old Mac disk, a Nugget disk): just
	 * the empty volume, in seconds */
	busy("Initializing...");
	hfs_error = NULL;
	errno = 0;
	if (hfs_format(dev_of(v->drive), 0, 0, "Untitled", 0, NULL) == 0) {
		busy(NULL);
		mount_floppy(i);
		return;
	}
	redraw_pending();
	busy("Formatting the disk: a few minutes...");
	zero = calloc(1, 8192);
	errno = 0;
	fd = open(dev_of(v->drive), O_WRONLY);
	if (fd < 0 || !zero)
		ok = 0;
	/* every track written: the driver formats each as it goes */
	for (n = 0; ok && n < 819200 / 8192; n++)
		if (write(fd, zero, 8192) != 8192)
			ok = 0;
	free(zero);
	if (fd >= 0 && close(fd) < 0)
		ok = 0;
	if (ok && hfs_format(dev_of(v->drive), 0, 0, "Untitled", 0, NULL) < 0)
		ok = 0;
	busy(NULL);
	if (!ok) {
		char w[64];

		why(w, sizeof(w));
		snprintf(msg, sizeof(msg), "Initializing failed (%.60s%s).\n"
			 "If the disk is locked, unlock it and try again.",
			 w, n < 819200 / 8192 ? ", writing" : "");
		alert(msg, "OK", NULL);
		mount_floppy(i);	/* whatever is on it now */
		return;
	}
	mount_floppy(i);
}

/* before something long that draws nothing else: what's waiting to be
 * redrawn (a dialog just closed) drawn now */
static void redraw_pending(void)
{
	GR_EVENT ev;

	for (;;) {
		GrGetNextEventTimeout(&ev, 100);
		if (ev.type == GR_EVENT_TYPE_TIMEOUT)
			return;
		if (ev.type == GR_EVENT_TYPE_EXPOSURE) {
			Win *w = find_win(ev.exposure.wid);

			if (w && w->fresh)
				w->fresh = 0;	/* (drawn as it opened) */
			else if (w)
				redraw_win(w, ev.exposure.x, ev.exposure.y,
					   ev.exposure.width, ev.exposure.height, 0);
			else if (!bar_event(&ev))
				redraw_desk_icon(ev.exposure.wid);
		}
	}
}

/* NugEdit's and FloppySaver's requests come here (see the requests, below) */
#define REQ_FIFO	"/tmp/.nxfiles"
static int has_drive(int drive);
int floppysaver_main(int argc, char *argv[]);	/* /hfs/floppysaver.c */

/* ---------- FloppySaver, the app ---------- */

/*
 * FloppySaver (in Apps) is this program again, under that name: a link,
 * whose code runs in place from the ROM disk, so it costs no RAM until it
 * runs (a program of its own would hold a second libhfs in RAM, the root
 * being there). Its own window, and the desktop goes on meanwhile: the
 * file manager is asked to let go of the drive (the U and M requests, as
 * hfsutil's floppysaver does). The work is fsave.c's: every track written
 * (the driver formats and checks each), the bad sectors found and set
 * aside in the volume's bad-block file, then the HFS volume. 800K or 400K.
 */
#define SV_W	330
#define SV_H	218
#define SV_X	84		/* where the controls start */
#define SV_DRIVE_Y 52
#define SV_NAME_Y 76
#define SV_SIZE_Y 108
#define SV_STAT_Y 134
#define SV_BAR_Y 154
#define SV_BTN_Y (SV_H - 34)
#define SV_FMT_X (SV_W - 16 - 84)
#define SV_QUIT_X (SV_FMT_X - 14 - 84)

static GR_WINDOW_ID sv_wid;
static int sv_drive, sv_sides = 2, sv_busy, sv_track = -1, sv_have[2], sv_quit;
static char sv_name[28] = "Untitled", sv_msg[120], sv_how[80];

/* a radio button: a circle, filled in when on (greyed: no such drive) */
static void draw_radio(GR_WINDOW_ID wid, int x, int y, int on, const char *label, int en)
{
	static const GR_BITMAP ring[12] = { 0x0F00, 0x30C0, 0x4020, 0x4020, 0x8010, 0x8010,
		0x8010, 0x8010, 0x4020, 0x4020, 0x30C0, 0x0F00 };
	static const GR_BITMAP dot[12] = { 0, 0, 0, 0x0F00, 0x1F80, 0x1F80, 0x1F80, 0x1F80,
		0x0F00, 0, 0, 0 };

	set_fg(WHITE);
	GrFillRect(wid, gc, x, y, 90, 14);
	set_fg(BLACK);
	GrBitmap(wid, gc, x, y + 1, 12, 12, (GR_BITMAP *)ring);
	if (on)
		GrBitmap(wid, gc, x, y + 1, 12, 12, (GR_BITMAP *)dot);
	GrText(wid, gc, x + 18, y + (14 - font_h) / 2, (void *)label, strlen(label),
	       GR_TFASCII | GR_TFTOP);
	if (!en) {			/* greyed: every other dot cleared */
		static GR_BITMAP thin[14 * 6];
		int r, k;

		for (r = 0; r < 14; r++)
			for (k = 0; k < 6; k++)
				thin[r * 6 + k] = (y + r) & 1 ? 0x5555 : 0xAAAA;
		set_fg(WHITE);
		GrBitmap(wid, gc, x, y, 90, 14, thin);
		set_fg(BLACK);
	}
}

static int sv_held;		/* the button held down (its x), 0 none */

static void sv_button(int x, const char *t, int def)
{
	set_fg(WHITE);
	GrFillRect(sv_wid, gc, x + 1, SV_BTN_Y + 1, 82, 18);
	set_fg(BLACK);
	GrRect(sv_wid, gc, x, SV_BTN_Y, 84, 20);
	if (def) {
		GrRect(sv_wid, gc, x - 2, SV_BTN_Y - 2, 88, 24);
		GrRect(sv_wid, gc, x - 3, SV_BTN_Y - 3, 90, 26);
	}
	GrText(sv_wid, gc, x + (84 - text_width(t, strlen(t))) / 2, SV_BTN_Y + (20 - font_h) / 2, (void *)t,
	       strlen(t), GR_TFASCII | GR_TFTOP);
}

static void sv_draw_controls(void)
{
	int n = strlen(sv_name), tw = text_width(sv_name, n);

	draw_radio(sv_wid, SV_X, SV_DRIVE_Y, sv_drive == 0, "Internal", sv_have[0]);
	draw_radio(sv_wid, SV_X + 110, SV_DRIVE_Y, sv_drive == 1, "External", sv_have[1]);
	set_fg(WHITE);
	GrFillRect(sv_wid, gc, SV_X + 1, SV_NAME_Y + 1, SV_W - SV_X - 18, 18);
	set_fg(BLACK);
	GrRect(sv_wid, gc, SV_X, SV_NAME_Y, SV_W - SV_X - 16, 20);
	GrText(sv_wid, gc, SV_X + 4, SV_NAME_Y + 3, sv_name, n, GR_TFASCII | GR_TFTOP);
	if (!sv_busy)
		GrLine(sv_wid, gc, SV_X + 4 + tw, SV_NAME_Y + 3, SV_X + 4 + tw,
		       SV_NAME_Y + 3 + font_h - 1);
	draw_radio(sv_wid, SV_X, SV_SIZE_Y, sv_sides == 2, "800K", 1);
	draw_radio(sv_wid, SV_X + 110, SV_SIZE_Y, sv_sides == 1, "400K", 1);
}

/* the message (wrapped at a space, two lines at most), then while
 * formatting a bar for the tracks, after it the time and retries */
static void sv_draw_status(void)
{
	const char *m = sv_msg;
	int n = strlen(m), y = SV_STAT_Y, k;

	set_fg(WHITE);
	GrFillRect(sv_wid, gc, 16, SV_STAT_Y, SV_W - 32, SV_BTN_Y - 4 - SV_STAT_Y);
	set_fg(BLACK);
	if (text_width(m, n) > SV_W - 32) {
		for (k = n; k > 0 && (m[k] != ' ' || text_width(m, k) > SV_W - 32); k--)
			;
		if (k > 0) {
			GrText(sv_wid, gc, 16, y, (void *)m, k, GR_TFASCII | GR_TFTOP);
			m += k + 1;
			n -= k + 1;
			y += font_h + 3;
		}
	}
	GrText(sv_wid, gc, 16, y, (void *)m, n, GR_TFASCII | GR_TFTOP);
	y += font_h + 3;
	if (sv_track >= 0) {
		GrRect(sv_wid, gc, 16, SV_BAR_Y, SV_W - 32, 12);
		GrFillRect(sv_wid, gc, 18, SV_BAR_Y + 2,
			   (SV_W - 36) * (sv_track + 1) / FSAVE_TRACKS, 8);
	} else if (sv_how[0])
		GrText(sv_wid, gc, 16, y < SV_BAR_Y ? SV_BAR_Y : y, sv_how, strlen(sv_how),
		       GR_TFASCII | GR_TFTOP);
}

static void sv_draw_all(void)
{
	GrText(sv_wid, gc, 16, 10, "Formats a floppy, sets any bad sectors aside,", 45,
	       GR_TFASCII | GR_TFTOP);
	GrText(sv_wid, gc, 16, 10 + font_h + 2, "and makes it a Mac disk.", 24,
	       GR_TFASCII | GR_TFTOP);
	GrText(sv_wid, gc, 16, SV_DRIVE_Y + (14 - font_h) / 2, "Drive:", 6, GR_TFASCII | GR_TFTOP);
	GrText(sv_wid, gc, 16, SV_NAME_Y + 3, "Name:", 5, GR_TFASCII | GR_TFTOP);
	GrText(sv_wid, gc, 16, SV_SIZE_Y + (14 - font_h) / 2, "Size:", 5, GR_TFASCII | GR_TFTOP);
	sv_draw_controls();
	sv_draw_status();
	sv_button(SV_QUIT_X, "Quit", 0);
	sv_button(SV_FMT_X, "Format", 1);
}

static void sv_status(const char *m)
{
	snprintf(sv_msg, sizeof(sv_msg), "%s", m);
	sv_draw_status();
}

/* the desktop's file manager: let go of the drive (U), look again (M) */
static void sv_tell_desktop(char c)
{
	char line[40], ans[40], r[64];
	int fd = open(REQ_FIFO, O_WRONLY | O_NONBLOCK), afd = -1, n;

	if (fd < 0)
		return;
	snprintf(ans, sizeof(ans), "/tmp/.nugedit-%d.r", (int)getpid());
	if (c == 'U') {
		unlink(ans);
		if (mkfifo(ans, 0600) == 0)
			afd = open(ans, O_RDWR | O_NONBLOCK);
	}
	n = snprintf(line, sizeof(line), "%c\t%d\t%d\n", c, (int)getpid(), sv_drive);
	write(fd, line, n);
	close(fd);
	if (afd >= 0) {			/* its answer: the disk is let go */
		fd_set set;
		struct timeval tv = { 30, 0 };

		FD_ZERO(&set);
		FD_SET(afd, &set);
		if (select(afd + 1, &set, NULL, NULL, &tv) > 0)
			read(afd, r, sizeof(r));
		close(afd);
		unlink(ans);
	}
}

/* each track: the bar on, and the window kept drawn (it's us formatting) */
static void sv_progress(struct fsave *f, int t)
{
	GR_EVENT ev;

	sv_track = t;
	snprintf(sv_msg, sizeof(sv_msg), "Formatting: track %d of %d%s", t + 1, FSAVE_TRACKS,
		 f->nbad ? " (bad sectors found)" : "");
	sv_draw_status();
	for (;;) {
		GrGetNextEventTimeout(&ev, GR_TIMEOUT_POLL);
		if (ev.type == GR_EVENT_TYPE_TIMEOUT || ev.type == GR_EVENT_TYPE_NONE)
			break;
		if (ev.type == GR_EVENT_TYPE_EXPOSURE && ev.exposure.wid == sv_wid)
			sv_draw_all();
		else if (ev.type == GR_EVENT_TYPE_CLOSE_REQ)
			sv_quit = 1;	/* when it's done */
	}
}

static int sv_disk_in(void)
{
	int fd = open(dev_of(sv_drive), O_RDONLY | O_NONBLOCK), st = 0;

	if (fd >= 0) {
		ioctl(fd, MACFD_STATUS, &st);
		close(fd);
	}
	return st & 1;
}

static void sv_format(void)
{
	struct fsave fs;
	int r;

	if (!fsave_name_ok(sv_name)) {
		sv_status("Give the disk a name (at most 27 characters).");
		return;
	}
	if (!sv_disk_in()) {
		sv_status(sv_drive ? "Insert a disk in the external drive." :
			  "Insert a disk in the internal drive.");
		return;
	}
	snprintf(sv_msg, sizeof(sv_msg), "Erase the disk in the %s drive, and everything on it?",
		 sv_drive ? "external" : "internal");
	if (!alert(sv_msg, "Cancel", "Erase")) {
		sv_status("");
		return;
	}
	sv_busy = 1;
	sv_how[0] = 0;
	sv_draw_controls();
	sv_status("Formatting...");
	GrFlush();
	sv_tell_desktop('U');
	memset(&fs, 0, sizeof(fs));
	fs.sides = sv_sides;
	fs.progress = sv_progress;
	r = fsave_format(&fs, dev_of(sv_drive));
	if (r == 0) {
		sv_status("Making the Mac disk...");
		GrFlush();
		r = fsave_make(&fs, dev_of(sv_drive), sv_name);
	}
	fsave_how(&fs, dev_of(sv_drive), sv_how, sizeof(sv_how));
	sv_tell_desktop('M');
	sv_track = -1;
	sv_busy = 0;
	if (r)
		snprintf(sv_msg, sizeof(sv_msg), "%s", fs.why);
	else if (fs.nbad)
		snprintf(sv_msg, sizeof(sv_msg), "\"%s\" is ready: %s, %d bad sector%s set aside.",
			 sv_name, sv_sides == 1 ? "400K" : "800K", fs.nbad, fs.nbad == 1 ? "" : "s");
	else
		snprintf(sv_msg, sizeof(sv_msg), "\"%s\" is ready: %s, no bad sectors.", sv_name,
			 sv_sides == 1 ? "400K" : "800K");
	sv_draw_controls();
	sv_draw_status();
}

static int saver_app(void)
{
	GR_EVENT ev;
	GR_FONT_INFO fi;
	int i;

	if (GrOpen() < 0) {
		fprintf(stderr, "FloppySaver: no Nano-X server\n");
		return 1;
	}
	gc = GrNewGC();
	font = GrCreateFontEx(GR_FONT_SYSTEM_VAR, 0, 0, NULL);
	GrSetGCFont(gc, font);
	GrGetFontInfo(font, &fi);
	font_h = fi.height;
	for (i = 0; i < 256; i++)
		char_w[i] = fi.fixed ? fi.maxwidth : fi.widths[i];
	GrSetGCForeground(gc, BLACK);
	GrSetGCBackground(gc, WHITE);
	GrSetGCUseBackground(gc, GR_FALSE);
	for (i = 0; i < 2; i++)
		sv_have[i] = has_drive(i);
	sv_drive = sv_have[0] ? 0 : 1;

	sv_wid = GrNewWindowEx(GR_WM_PROPS_APPWINDOW | GR_WM_PROPS_NORESIZE, "FloppySaver",
			       GR_ROOT_WINDOW_ID, 60, 60, SV_W, SV_H, WHITE);
	GrSelectEvents(sv_wid, GR_EVENT_MASK_EXPOSURE | GR_EVENT_MASK_BUTTON_DOWN |
		       GR_EVENT_MASK_BUTTON_UP | GR_EVENT_MASK_KEY_DOWN | GR_EVENT_MASK_CLOSE_REQ);
	GrMapWindow(sv_wid);
	while (!sv_quit) {
		GrGetNextEvent(&ev);
		switch (ev.type) {
		case GR_EVENT_TYPE_EXPOSURE:
			if (ev.exposure.wid == sv_wid)
				sv_draw_all();
			break;
		case GR_EVENT_TYPE_CLOSE_REQ:
			sv_quit = 1;
			break;
		case GR_EVENT_TYPE_BUTTON_DOWN: {
			int x = ev.button.x, y = ev.button.y, k;

			if (ev.button.wid != sv_wid)
				break;
			for (k = 0; k < 2; k++) {
				int rx = SV_X + 110 * k;

				if (x < rx || x >= rx + 90)
					continue;
				if (y >= SV_DRIVE_Y && y < SV_DRIVE_Y + 14 && sv_have[k])
					sv_drive = k;
				if (y >= SV_SIZE_Y && y < SV_SIZE_Y + 14)
					sv_sides = 2 - k;
				sv_draw_controls();
			}
			/* a button held: inverted, done if let go on it */
			if (y >= SV_BTN_Y && y < SV_BTN_Y + 20) {
				if (x >= SV_FMT_X && x < SV_FMT_X + 84)
					sv_held = SV_FMT_X;
				else if (x >= SV_QUIT_X && x < SV_QUIT_X + 84)
					sv_held = SV_QUIT_X;
				if (sv_held)
					invert_rect(sv_wid, sv_held, SV_BTN_Y, 84, 20);
			}
			break;
		}
		case GR_EVENT_TYPE_KEY_DOWN: {
			int ch = ev.keystroke.ch, n = strlen(sv_name);

			if (ch == '\r' || ch == '\n')
				sv_format();
			else if (ch == 17 || ch == 23)	/* Command-Q, Command-W */
				sv_quit = 1;
			else if (ch == 8 || ch == 127) {
				if (n)
					sv_name[n - 1] = 0;
			} else if (ch >= 32 && ch < 127 && ch != ':' && n < 27) {
				sv_name[n] = ch;
				sv_name[n + 1] = 0;
			}
			sv_draw_controls();
			break;
		}
		case GR_EVENT_TYPE_BUTTON_UP: {
			int x = ev.button.x, y = ev.button.y, b = sv_held;

			if (!b)
				break;
			sv_held = 0;
			invert_rect(sv_wid, b, SV_BTN_Y, 84, 20);
			if (y >= SV_BTN_Y && y < SV_BTN_Y + 20 && x >= b && x < b + 84) {
				if (b == SV_FMT_X)
					sv_format();
				else
					sv_quit = 1;
			}
			break;
		}
		}
	}
	GrClose();
	return 0;
}

/* ---------- copying, moving, deleting ---------- */

/* where things are: a volume and a path on it */
typedef struct {
	int vol;
	char path[200];
} Loc;

static int copy_tree(const Loc *from, int kind, const Item *it,
		     const Loc *todir, const char *name);

static int is_textish(const char *name)
{
	const char *dot = strrchr(name, '.');

	return dot && (!strcmp(dot, ".txt") || !strcmp(dot, ".c") ||
		       !strcmp(dot, ".h") || !strcmp(dot, ".sh") || !strcmp(dot, ".md"));
}

/* copy a file's data; line endings: 1 LF to CR, 2 CR to LF, 0 none */
static int copy_file(const Loc *from, const Item *it, const Loc *to,
		     const char *type, const char *creator, int conv)
{
	Vol *fv = &vols[from->vol], *tv = &vols[to->vol];
	char *buf = malloc(4096);	/* (not static: run as FloppySaver, our
					 * data has to fit in one piece) */
	int ifd = -1, ofd = -1, ok = buf != NULL;
	hfsfile *ih = NULL, *oh = NULL;
	long n;

	if (fv->type == V_HFS)
		ih = hfs_open(fv->hv, from->path);
	else
		ifd = open(from->path, O_RDONLY);
	if (tv->type == V_HFS)
		oh = hfs_create(tv->hv, to->path, type, creator);
	else
		ofd = open(to->path, O_WRONLY | O_CREAT | O_TRUNC, 0644);
	if ((!ih && ifd < 0) || (!oh && ofd < 0))
		ok = 0;
	while (ok) {
		int i;

		n = ih ? (long)hfs_read(ih, buf, 4096) : read(ifd, buf, 4096);
		if (n <= 0) {
			ok = n == 0;
			break;
		}
		for (i = 0; conv && i < n; i++)
			if (conv == 1 && buf[i] == '\n')
				buf[i] = '\r';
			else if (conv == 2 && buf[i] == '\r')
				buf[i] = '\n';
		if ((oh ? (long)hfs_write(oh, buf, n) : write(ofd, buf, n)) != n)
			ok = 0;
	}
	/* Mac to Mac: the resource fork too */
	if (ok && ih && oh) {
		hfs_setfork(ih, 1);
		hfs_setfork(oh, 1);
		while ((n = hfs_read(ih, buf, 4096)) > 0)
			if ((long)hfs_write(oh, buf, n) != n) {
				ok = 0;
				break;
			}
	}
	if (ih)
		hfs_close(ih);
	if (ifd >= 0)
		close(ifd);
	if (oh && hfs_close(oh) < 0)
		ok = 0;
	if (ofd >= 0 && close(ofd) < 0)
		ok = 0;
	free(buf);
	return ok;
}

static int copy_tree(const Loc *from, int kind, const Item *it,
		     const Loc *todir, const char *name)
{
	Vol *fv = &vols[from->vol], *tv = &vols[todir->vol];
	Loc to;

	to.vol = todir->vol;
	child_path(to.path, sizeof(to.path), tv, todir->path, name);
	if (kind == K_FOLDER) {
		Win tmp;	/* list it with the window code */
		int i, ok = 1;

		if (tv->type == V_HFS ? hfs_mkdir(tv->hv, to.path) < 0 :
		    mkdir(to.path, 0755) < 0)
			return 0;
		memset(&tmp, 0, sizeof(tmp));
		tmp.vol = from->vol;
		strcpy(tmp.path, from->path);
		load_win(&tmp);
		for (i = 0; ok && i < tmp.n; i++) {
			Loc sub;

			sub.vol = from->vol;
			child_path(sub.path, sizeof(sub.path), fv, from->path,
				   tmp.items[i].name);
			ok = copy_tree(&sub, tmp.items[i].kind, &tmp.items[i], &to,
				       tmp.items[i].name);
		}
		free(tmp.items);
		return ok;
	}
	if (fv->type == V_HFS && tv->type == V_HFS)
		return copy_file(from, it, &to, it->type, it->creator, 0);
	if (tv->type == V_HFS) {	/* to a Mac disk */
		int text = kind == K_TEXT || is_textish(name), l = strlen(name);

		if (l > 5 && !strcasecmp(name + l - 5, ".pntg"))	/* FrogSurf's */
			return copy_file(from, it, &to, "PNTG", "MPNT", 0);
		return copy_file(from, it, &to, text ? "TEXT" : "????",
				 text ? "ttxt" : "????", text ? 1 : 0);
	}
	if (fv->type == V_HFS)		/* from a Mac disk */
		return copy_file(from, it, &to, NULL, NULL,
				 !strcmp(it->type, "TEXT") ? 2 : 0);
	{				/* Unix to Unix */
		int ok = copy_file(from, it, &to, NULL, NULL, 0);
		struct stat st;

		if (ok && stat(from->path, &st) == 0)
			chmod(to.path, st.st_mode & 0777);
		return ok;
	}
}

static int delete_tree(const Loc *at, int kind)
{
	Vol *v = &vols[at->vol];

	if (kind == K_FOLDER) {
		Win tmp;
		int i, ok = 1;

		memset(&tmp, 0, sizeof(tmp));
		tmp.vol = at->vol;
		strcpy(tmp.path, at->path);
		load_win(&tmp);
		for (i = 0; ok && i < tmp.n; i++) {
			Loc sub;

			sub.vol = at->vol;
			child_path(sub.path, sizeof(sub.path), v, at->path,
				   tmp.items[i].name);
			ok = delete_tree(&sub, tmp.items[i].kind);
		}
		free(tmp.items);
		if (!ok)
			return 0;
		return v->type == V_HFS ? hfs_rmdir(v->hv, at->path) == 0 :
		       rmdir(at->path) == 0;
	}
	return v->type == V_HFS ? hfs_delete(v->hv, at->path) == 0 :
	       unlink(at->path) == 0;
}

/* what's at l: -1 nothing, K_FOLDER, or K_FILE (anything else) */
static int exists_kind(const Loc *l)
{
	Vol *v = &vols[l->vol];
	struct stat st;
	hfsdirent e;

	if (v->type == V_HFS)
		return hfs_stat(v->hv, l->path, &e) ? -1 : (e.flags & HFS_ISDIR) ? K_FOLDER : K_FILE;
	return lstat(l->path, &st) ? -1 : S_ISDIR(st.st_mode) ? K_FOLDER : K_FILE;
}

static int exists(const Loc *l)
{
	Vol *v = &vols[l->vol];
	struct stat st;
	hfsdirent e;

	return v->type == V_HFS ? hfs_stat(v->hv, l->path, &e) == 0 :
	       lstat(l->path, &st) == 0;
}

/* ---------- opening things ---------- */

/*
 * Why the last spawn's exec failed (0: it didn't): the child sets it, in
 * the memory it shares with us until it execs or exits (vfork); we go on
 * only after that.
 */
static int spawn_err;
static void reap(void);

static pid_t spawn(const char *prog, const char *arg)
{
	pid_t pid;

	spawn_err = 0;
	pid = vfork();
	if (pid == 0) {
		execl(prog, prog, arg, (char *)NULL);
		spawn_err = errno ? errno : ENOEXEC;
		_exit(127);
	}
	if (pid < 0)
		spawn_err = errno;
	return pid;
}

/*
 * The programs opened from the desktop, so that when one fails to start
 * or is stopped, the user hears why: on the Mac Plus, nearly always that
 * memory ran out (the kernel stops the newest program then, silently).
 */
static struct {
	pid_t pid;
	int err;		/* spawn_err: its exec failed */
	char name[40];
} opened[8];

static void opened_add(pid_t pid, const char *prog, const char *arg)
{
	const char *n = arg ? arg : prog, *b = strrchr(n, '/');
	int k;

	if (!b)
		b = strrchr(n, ':');

	for (k = 0; k < 8; k++)
		if (!opened[k].pid) {
			opened[k].pid = pid;
			opened[k].err = spawn_err;
			snprintf(opened[k].name, sizeof(opened[k].name), "%s", b ? b + 1 : n);
			return;
		}
}

static const char no_memory[] = "Close a window or quit a program,\nthen try again.";

/* a desktop program has gone: say why, if it didn't just quit */
static void opened_gone(int k, int st, int starting)
{
	char msg[200];
	const char *name = opened[k].name;

	msg[0] = 0;
	if (WIFSIGNALED(st) && WTERMSIG(st) == SIGKILL)	/* the out-of-memory killer */
		snprintf(msg, sizeof(msg), starting ?
			 "There isn't enough memory to open %s.\n%s" :
			 "%s was stopped: memory ran out.\n%s", name, no_memory);
	/* (a program that can't get the memory for its data once loading it
	 * has begun can't be told: the kernel stops it, as a segfault) */
	else if (WIFSIGNALED(st) && WTERMSIG(st) == SIGSEGV)
		snprintf(msg, sizeof(msg), starting ?
			 "There isn't enough memory to open %s.\n%s" :
			 "%s quit unexpectedly.", name, no_memory);
	else if (WIFEXITED(st) && WEXITSTATUS(st) == 127 && opened[k].err) {
		if (opened[k].err == ENOMEM || opened[k].err == EAGAIN)
			snprintf(msg, sizeof(msg), "There isn't enough memory to open %s.\n%s",
				 name, no_memory);
		else
			snprintf(msg, sizeof(msg), "%s couldn't be opened:\n%s.", name,
				 strerror(opened[k].err));
	} else if (starting && WIFEXITED(st) && WEXITSTATUS(st))
		snprintf(msg, sizeof(msg), "%s couldn't start. There may not be\n"
			 "enough memory: %s", name, no_memory);
	opened[k].pid = 0;
	if (msg[0])
		alert(msg, "OK", NULL);
}

/*
 * Starting a program, as the Finder did: the wristwatch at once, until its
 * window is up (loading it takes a second or two) -- an invisible window
 * over everything, with the watch for its cursor (clicks meanwhile go
 * nowhere). It has the focus, and loses it to the program's window (the
 * window manager gives a new window the focus); or the program's gone, or
 * it's taken too long. (A zoom out from where it was opened, as the
 * Finder's, cost more time than it gave.)
 */
static GR_WINDOW_ID watch_wid;
static int watch_left;
static pid_t watch_pid;

static const char *const watch_pic[16] = {	/* # black, . white */
	"    #######     ",
	"    #.....#     ",
	"    #######     ",
	"   #########    ",
	"  #.........#   ",
	" #.....#.....#  ",
	" #.....#.....#  ",
	" #.....###...## ",
	" #...........#  ",
	" #...........#  ",
	"  #.........#   ",
	"   #########    ",
	"    #######     ",
	"    #.....#     ",
	"    #######     ",
	"                ",
};

/* (the watch's window: made once, then shown and hidden -- making one
 * was a round trip, every launch) */
static GR_WINDOW_ID watch_win;

static void watch_end(void)
{
	if (watch_wid)
		GrUnmapWindow(watch_wid);
	watch_wid = 0;
}

/* opened from x, y, w, h on the screen (for a zoom: not done) */
static void launch(const char *prog, const char *arg, int x, int y, int w, int h)
{
	static GR_CURSOR_ID watch_cid;
	char real[64];
	const char *base;
	ssize_t rl = readlink(prog, real, sizeof(real) - 1);

	real[rl > 0 ? rl : 0] = 0;
	base = strrchr(rl > 0 ? real : prog, '/');
	base = base ? base + 1 : (rl > 0 ? real : prog);
	if (!arg) {
		/* Quit Desktop (Apps): done here, as from the triangle menu
		 * (the script mightn't get the memory to start) */
		if (!strcmp(base, "quitdesktop")) {
			quitting = 1;
			return;
		}
		/* desktop programs run as they are, others in a terminal: ours
		 * are links to nxapps (/apps/Eyes -> /bin/eyes -> nxapps) */
		char in_bin[40], to[16];
		ssize_t tl;

		snprintf(in_bin, sizeof(in_bin), "/bin/%s", base);
		tl = readlink(in_bin, to, sizeof(to) - 1);
		to[tl > 0 ? tl : 0] = 0;
		if (strcmp(to, "nxapps") && strncmp(base, "nx", 2) && strcmp(base, "nugedit") &&
		    strcmp(base, "FloppySaver") && strcmp(base, "frogsurf") &&
		    strcmp(base, "nugmon") && strcmp(base, "eyes")) {
			arg = prog;
			prog = "/bin/nxterm";
		}
	}

	watch_end();
	if (!watch_cid)		/* the ROM's own wristwatch, or ours */
		watch_cid = rom_cursor(ROMC_WATCH);
	if (!watch_cid) {
		GR_BITMAP ink[16], mask[16];
		int r, c;

		GR_BITMAP shape[16];

		for (r = 0; r < 16; r++) {
			ink[r] = shape[r] = 0;
			for (c = 0; c < 16; c++) {
				if (watch_pic[r][c] == '#')
					ink[r] |= 0x8000 >> c;
				if (watch_pic[r][c] != ' ')
					shape[r] |= 0x8000 >> c;
			}
		}
		/* a white halo round it (as the arrow has): clear on the grey */
		for (r = 0; r < 16; r++) {
			GR_BITMAP m = shape[r] | shape[r] << 1 | shape[r] >> 1;

			if (r > 0)
				m |= shape[r - 1];
			if (r < 15)
				m |= shape[r + 1];
			mask[r] = m;
		}
		watch_cid = GrNewCursor(16, 16, 7, 7, WHITE, BLACK, ink, mask);
	}
	if (!watch_win) {
		watch_win = GrNewInputWindow(GR_ROOT_WINDOW_ID, 0, 0, 512, 342);
		GrSetWindowCursor(watch_win, watch_cid);
		GrSelectEvents(watch_win, GR_EVENT_MASK_FOCUS_OUT);
	}
	watch_wid = watch_win;
	GrMapWindow(watch_wid);
	GrRaiseWindow(watch_wid);
	GrSetFocus(watch_wid);
	GrFlush();			/* the watch first: loading takes a while */
	watch_left = 5;			/* idle timeouts (2 s): 10 seconds */
	watch_pid = spawn(prog, arg);
	if (watch_pid > 0)
		opened_add(watch_pid, prog, arg);
	else {
		const char *b = strrchr(arg ? arg : prog, '/');
		char msg[200];

		watch_end();
		snprintf(msg, sizeof(msg), "There isn't enough memory to open %s.\n%s",
			 b ? b + 1 : (arg ? arg : prog), no_memory);
		alert(msg, "OK", NULL);
	}
}

/* nothing's happened for a while: gone, or taking too long? */
static void watch_check(void)
{
	if (watch_wid && --watch_left <= 0)
		watch_end();
	reap();			/* gone? (and why) */
}

static void open_item(Win *w, int i)
{
	Vol *v = &vols[w->vol];
	Item *it = &w->items[i];
	char p[260];

	int ix, iy, wx, wy;

	child_path(p, sizeof(p), v, w->path, it->name);
	win_origin(w->wid, &wx, &wy);
	item_pos(w, i, &ix, &iy);
	ix += wx + (CELLW - 32) / 2;
	iy += wy;
	switch (it->kind) {
	case K_FOLDER:
		open_win(w->vol, p);
		break;
	case K_MACAPP:
		alert("This is a Macintosh application:\nit runs on Mac OS, "
		      "not on Nugget Linux.", "OK", NULL);
		break;
	case K_APP: {
		launch(p, NULL, ix, iy, 32, 32);	/* (in a terminal, or not) */
		break;
	}
	case K_TEXT:
	case K_FILE:
		if (v->type == V_UNIX) {
			launch("/bin/nugedit", p, ix, iy, 32, 32);
		} else {
			/* a floppy's: "fdN:Disk:Folder:Name", which NugEdit reads
			 * and saves through us */
			char a[280];

			snprintf(a, sizeof(a), "fd%d:%s", v->drive, p);
			launch("/bin/nugedit", a, ix, iy, 32, 32);
		}
		break;
	}
}

static void reap(void)
{
	pid_t pid;
	int st, k;

	while ((pid = waitpid(-1, &st, WNOHANG)) > 0) {
		for (k = 0; k < 8; k++)
			if (opened[k].pid == pid) {
				int starting = watch_wid && pid == watch_pid;

				if (starting)
					watch_end();
				opened_gone(k, st, starting);
			}
	}
}

static const char *static_path_hfs(Vol *v)
{
	static char p[40];

	snprintf(p, sizeof(p), "%s:", v->name);
	return p;
}

static void open_vol(int i)
{
	Vol *v = &vols[i];

	if (v->state == VS_OTHER || v->state == VS_NUGGET) {
		initialize(i);
		return;
	}
	open_win(i, v->type == V_HFS ? (static_path_hfs(v)) : v->root);
}

/* desktop icon v (-2 the Trash) selected or not, redrawn lightly */
static void desk_sel_set(int v, int on)
{
	if (v == -2) {
		trash_sel = on;
		desk_icon(trash_wid, 0);
	} else if (v >= 0) {
		vols[v].sel = on;
		desk_icon(vols[v].wid, 0);
	}
}

/* ---------- mouse: clicks, double-clicks, drags ---------- */

static struct {
	int active;		/* button down on something */
	int dragging;
	GR_WINDOW_ID wid;	/* where it started */
	Win *win;
	int item;		/* in win, or -1 */
	int vol;		/* a desktop icon: its volume, -2 the Trash */
	int x0, y0;		/* root position of the press */
	int ox, oy;		/* the outline's offset from the pointer */
	int lx, ly;		/* the outline as drawn */
} drag;

static long last_click;
static GR_WINDOW_ID last_click_wid;
static int last_click_item;

static void outline(int x, int y)
{
	GrRect(GR_ROOT_WINDOW_ID, xor_gc, x, y, 32, 32);
}

/*
 * Where each window is, kept while dragging: finding what's under the
 * pointer, on every move, would otherwise ask the server (two round
 * trips a window). Windows don't move during a drag.
 */
static int org_x[MAXWIN], org_y[MAXWIN], org_kept;

static void keep_origins(int on)
{
	int i;

	org_kept = 0;
	if (on)
		for (i = 0; i < MAXWIN; i++)
			if (wins[i].wid)
				win_origin(wins[i].wid, &org_x[i], &org_y[i]);
	org_kept = on;
}

static void origin_of(int i, int *x, int *y)
{
	if (org_kept) {
		*x = org_x[i];
		*y = org_y[i];
	} else
		win_origin(wins[i].wid, x, y);
}

/* what's under a root position: a desktop icon (-2 Trash, or a volume)
 * or a window (the frontmost, by our own count), else nothing */
static int drop_target(int rx, int ry, Win **wp, int *slotvol)
{
	int i, best = -1;
	unsigned long border = 0;

	*wp = NULL;
	*slotvol = -1;
	for (i = 0; i < MAXWIN; i++) {
		int x, y;

		if (!wins[i].wid)
			continue;
		origin_of(i, &x, &y);
		if (rx >= x && rx < x + wins[i].w && ry >= y && ry < y + wins[i].h &&
		    wins[i].order > border) {
			best = i;
			border = wins[i].order;
		}
	}
	if (best >= 0) {
		*wp = &wins[best];
		return 1;
	}
	if (rx >= DIX && rx < DIX + DIW) {
		for (i = 0; i < NVOL; i++)
			if (vols[i].wid && ry >= desk_y(i) && ry < desk_y(i) + DIH) {
				*slotvol = i;
				return 1;
			}
		if (ry >= desk_y(TRASH_SLOT) && ry < desk_y(TRASH_SLOT) + DIH) {
			*slotvol = -2;
			return 1;
		}
	}
	return 0;
}

static void do_drop(int rx, int ry)
{
	Win *tw;
	int tvol, ok = 1;
	Loc from, todir;
	Item it;
	const char *verb = "copied";

	if (!drop_target(rx, ry, &tw, &tvol))
		return;

	/* a disk icon dragged: to the Trash, it's ejected */
	if (!drag.win) {
		if (drag.vol >= 2 && tvol == -2)
			eject(drag.vol);
		return;
	}
	it = drag.win->items[drag.item];
	from.vol = drag.win->vol;
	child_path(from.path, sizeof(from.path), &vols[from.vol], drag.win->path, it.name);

	if (tvol == -2) {			/* the Trash */
		if (vols[from.vol].readonly || from.vol == 0) {
			alert("The Nugget disk can't be changed.", "OK", NULL);
			return;
		}
		if (it.kind == K_FOLDER &&
		    !alert("Delete this folder and everything in it?",
			   "Cancel", "Delete"))
			return;
		busy("Deleting...");
		ok = delete_tree(&from, it.kind);
		sync_vol(from.vol);
		busy(NULL);
		if (!ok)
			alert("It couldn't all be deleted.", "OK", NULL);
		refresh_all(from.vol);
		return;
	}

	/* the destination folder */
	if (tw) {
		int i;
		int wx, wy;

		origin_of(tw - wins, &wx, &wy);
		i = hit_item(tw, rx - wx, ry - wy);
		todir.vol = tw->vol;
		if (i >= 0 && tw->items[i].kind == K_FOLDER &&
		    !(tw == drag.win && i == drag.item))
			child_path(todir.path, sizeof(todir.path), &vols[tw->vol],
				   tw->path, tw->items[i].name);
		else
			strcpy(todir.path, tw->path);
	} else {
		Vol *v = &vols[tvol];

		if (v->state == VS_OTHER || v->state == VS_NUGGET)
			return;
		todir.vol = tvol;
		if (v->type == V_HFS)
			snprintf(todir.path, sizeof(todir.path), "%s:", v->name);
		else
			strcpy(todir.path, v->root);
	}
	if (todir.vol == from.vol && !strcmp(todir.path, drag.win->path))
		return;			/* dropped where it was */
	if (todir.vol == 0 || vols[todir.vol].readonly) {
		alert("The Nugget disk can't be changed.\n"
		      "Use the RAM disk or a floppy.", "OK", NULL);
		return;
	}
	{
		Loc to;

		int k, n;

		to.vol = todir.vol;
		child_path(to.path, sizeof(to.path), &vols[to.vol], todir.path, it.name);
		if ((k = exists_kind(&to)) >= 0) {
			char q[120];

			if (to.vol == from.vol && !strcmp(to.path, from.path))
				return;		/* (itself) */
			/* a folder holding what's dragged: replacing it would
			 * delete that too */
			n = strlen(to.path);
			if (to.vol == from.vol && !strncmp(from.path, to.path, n) &&
			    (from.path[n] == '/' || from.path[n] == ':')) {
				alert("That folder holds what you're dragging:\n"
				      "it can't be replaced by it.", "OK", NULL);
				return;
			}
			snprintf(q, sizeof(q), "\"%.40s\" is already there.\nReplace it?",
				 it.name);
			if (!alert(q, "Cancel", "Replace"))
				return;
			busy("Replacing...");
			n = delete_tree(&to, k);
			sync_vol(to.vol);
			busy(NULL);
			if (!n) {
				alert("The one there couldn't all be deleted.", "OK", NULL);
				refresh_all(to.vol);
				return;
			}
		}
		if (todir.vol == from.vol) {	/* within a disk: move */
			Vol *v = &vols[from.vol];

			ok = v->type == V_HFS ? hfs_rename(v->hv, from.path, to.path) == 0 :
			     rename(from.path, to.path) == 0;
			sync_vol(from.vol);
			verb = "moved";
		} else {
			char msg[64];

			snprintf(msg, sizeof(msg), "Copying %.40s...", it.name);
			busy(msg);
			ok = copy_tree(&from, it.kind, &it, &todir, it.name);
			sync_vol(todir.vol);
			busy(NULL);
		}
	}
	if (!ok) {
		char msg[80];

		snprintf(msg, sizeof(msg), "It couldn't be %s.\nIs the disk full or locked?",
			 verb);
		alert(msg, "OK", NULL);
	}
	refresh_all(todir.vol);
	if (from.vol != todir.vol)
		refresh_all(from.vol);
}

static void button_down(GR_EVENT_BUTTON *ev)
{
	Win *w = find_win(ev->wid);
	int item = -1, vol = -1;
	long t = ev->time;	/* when it happened: the server's ms count */
	int dbl;

	if (w) {
		w->order = ++order_counter;
		/* the scroll bar */
		if (ev->x >= w->w - SBW) {
			int page = w->h - CELLH;

			if (ev->y < SBW)
				w->scroll -= CELLH;
			else if (ev->y >= w->h - SBW)
				w->scroll += CELLH;
			else {
				int track = w->h - 2 * SBW, ch = content_h(w);
				int ty = ch > w->h ? SBW + (track - SBW) * w->scroll / (ch - w->h) : SBW;

				w->scroll += ev->y < ty ? -page : page;
			}
			clamp_scroll(w);
			redraw_win(w, 0, 0, w->w, w->h, 1);
			return;
		}
		item = hit_item(w, ev->x, ev->y);
		select_only(w, item);
	} else {
		int i;

		GrSetFocus(ev->wid);
		if (ev->wid == trash_wid)
			vol = -2;
		else
			for (i = 0; i < NVOL; i++)
				if (vols[i].wid == ev->wid)
					vol = i;
		select_with(NULL, -1, vol);
	}

	dbl = ev->wid == last_click_wid && (w ? item == last_click_item : 1) &&
	      t - last_click < 700 && (item >= 0 || !w);
	last_click = t;
	last_click_wid = ev->wid;
	last_click_item = item;
	if (dbl) {
		last_click = 0;
		if (w && item >= 0)
			open_item(w, item);
		else if (!w && vol >= 0)
			open_vol(vol);
		return;
	}
	if ((w && item >= 0) || (!w && vol >= 2)) {
		int ix, iy, wx, wy;

		drag.active = 1;
		drag.dragging = 0;
		drag.wid = ev->wid;
		drag.win = w;
		drag.item = item;
		drag.vol = vol;
		drag.x0 = ev->rootx;
		drag.y0 = ev->rooty;
		win_origin(ev->wid, &wx, &wy);
		if (w)
			item_pos(w, item, &ix, &iy), ix += (CELLW - 32) / 2;
		else
			ix = (DIW - 32) / 2, iy = 0;
		drag.ox = wx + ix - ev->rootx;
		drag.oy = wy + iy - ev->rooty;
	}
}

/*
 * While dragging: the desktop icon under the pointer is shown selected
 * (inverted) if it would take the drop -- a disk that can be written, or
 * the Trash. -1 none.
 */
static int drag_hl = -1;

static void desk_sel(int v, int on)
{
	desk_sel_set(v, on);
}

static int takes_drop(int v)
{
	if (v == -2)		/* the Trash: deletes a file, ejects a floppy */
		return drag.win ? drag.win->vol != 0 && !vols[drag.win->vol].readonly :
		       drag.vol >= 2;
	if (!drag.win || v < 0 || v == drag.vol)
		return 0;
	return v != 0 && !vols[v].readonly && vols[v].state != VS_OTHER &&
	       vols[v].state != VS_NUGGET;
}

/* a folder in a window, shown selected while dragging over it */
static Win *hl_win;
static int hl_item = -1;

static void folder_sel(Win *w, int i, int on)
{
	if (w && w->wid && i >= 0 && i < w->n) {
		w->items[i].sel = on;
		draw_item(w, i);
	}
}

/* (with the outline erased: it's XOR, over the icon) */
static void drag_highlight(int rx, int ry)
{
	Win *w = NULL;
	int v = -1, i = -1, wx, wy;

	if (drop_target(rx, ry, &w, &v)) {
		if (w) {
			/* a folder that would take it: not the one dragged, on a
			 * disk that can be written */
			origin_of(w - wins, &wx, &wy);
			i = hit_item(w, rx - wx, ry - wy);
			if (i < 0 || w->items[i].kind != K_FOLDER || !drag.win ||
			    (w == drag.win && i == drag.item) || w->vol == 0 ||
			    vols[w->vol].readonly)
				i = -1;
			v = -1;
		} else if (!takes_drop(v))
			v = -1;
	}
	if (v != drag_hl) {
		desk_sel(drag_hl, 0);
		desk_sel(v, 1);
		drag_hl = v;
	}
	if (i < 0)
		w = NULL;
	if (w != hl_win || i != hl_item) {
		folder_sel(hl_win, hl_item, 0);
		folder_sel(w, i, 1);
		hl_win = w;
		hl_item = i;
	}
}

static void mouse_moved(GR_EVENT_MOUSE *ev)
{
	int x, y;

	if (!drag.active || !(ev->buttons & GR_BUTTON_L))
		return;
	if (!drag.dragging) {
		if (abs(ev->rootx - drag.x0) < 4 && abs(ev->rooty - drag.y0) < 4)
			return;
		drag.dragging = 1;
		keep_origins(1);
	} else
		outline(drag.lx, drag.ly);	/* erase */
	drag_highlight(ev->rootx, ev->rooty);
	x = ev->rootx + drag.ox;
	y = ev->rooty + drag.oy;
	outline(x, y);
	drag.lx = x;
	drag.ly = y;
}

static void button_up(GR_EVENT_BUTTON *ev)
{
	if (!drag.active)
		return;
	drag.active = 0;
	if (!drag.dragging)
		return;
	outline(drag.lx, drag.ly);
	desk_sel(drag_hl, 0);
	drag_hl = -1;
	folder_sel(hl_win, hl_item, 0);
	hl_win = NULL;
	hl_item = -1;
	do_drop(ev->rootx, ev->rooty);
	keep_origins(0);
}

/* ---------- keys ---------- */

static void key(GR_EVENT_KEYSTROKE *ev)
{
	Win *w = find_win(ev->wid);
	int i, ch = ev->ch;

	if (ch == 15 || ch == '\r') {			/* Command-O, Return: open */
		if (w) {
			for (i = 0; i < w->n; i++)
				if (w->items[i].sel) {
					open_item(w, i);
					return;
				}
		} else
			for (i = 0; i < NVOL; i++)
				if (vols[i].sel)
					open_vol(i);
	} else if (ch == 5) {				/* Command-E: eject */
		if (w && w->vol >= 2)
			eject(w->vol);
		else
			for (i = 2; i < NVOL; i++)
				if (vols[i].sel)
					eject(i);
	} else if (ch == 23 && w) {			/* Command-W: close */
		close_win(w);
	} else if (w && (ch == MWKEY_DOWN || ch == MWKEY_UP)) {
		w->scroll += ch == MWKEY_DOWN ? CELLH : -CELLH;
		clamp_scroll(w);
		redraw_win(w, 0, 0, w->w, w->h, 1);
	}
}


/* ---------- NugEdit's floppy requests ---------- */

/*
 * Only this program reads and writes the Mac floppies (libhfs keeps its own
 * idea of what's on a disk: two programs at it would wreck it), so NugEdit's
 * Open and Save on a floppy are done here. It asks through a FIFO,
 * /tmp/.nxfiles, a line at a time (short: a write that size isn't split):
 * "C\tPID[\tDRIVE\tPATH]". The data goes through the file /tmp/.nugedit-PID,
 * and the answer to its FIFO /tmp/.nugedit-PID.r: "0", or "1" and why.
 *   V  the Mac disks in the drives: lines "DRIVE\tLOCKED\tNAME"
 *   L  the folder PATH ("Disk:" or "Disk:Folder"): "D\tNAME" for folders,
 *      "F\tNAME" for files
 *   G  the file PATH (a TEXT file's line ends made Unix ones)
 *   P  the data file written to PATH: replacing a file keeps its type and
 *      creator, a new one is TEXT (Mac line ends)
 *   R  a file on the RAM disk changed: redraw (no answer)
 *   C  it was asked to close (close_editors) and the user chose Cancel
 *   D  the folder PATH made, if it isn't there (FrogSurf's, for bookmarks)
 *      (P can have a fifth field: the file's type and creator, as
 *      "PNTGMPNT": FrogSurf's pictures)
 * (FrogSurf asks too, for its bookmarks: G, P, V, D, under its own PID.)
 * And from floppysaver, "C\tPID\tDRIVE":
 *   U  let go of the drive (unmounted, not looked at) while it formats
 *   M  done: look at the drive again (no answer)
 *   K  the desktop's pattern: PATH is 16 hex digits, its 8 rows (Wallpaper)
 */
static int req_fd = -1;
static int editor_kept;		/* a NugEdit said no to closing (C) */

static void req_open(void)
{
	unlink(REQ_FIFO);
	if (mkfifo(REQ_FIFO, 0600) == 0)
		req_fd = open(REQ_FIFO, O_RDWR | O_NONBLOCK);
	if (req_fd >= 0)
		GrRegisterInput(req_fd);
}

/* the volume for DRIVE, if PATH ("Disk:...") is on the disk in it */
static int req_vol(const char *drive, const char *path, char *why, size_t n)
{
	int i = 2 + atoi(drive);
	const char *c = strchr(path, ':');
	size_t l = c ? (size_t)(c - path) : strlen(path);

	if (i < 2 || i >= NVOL || vols[i].state != VS_HFS || !vols[i].hv ||
	    strlen(vols[i].name) != l || strncmp(vols[i].name, path, l)) {
		snprintf(why, n, "The disk \"%.*s\" isn't in the drive.", (int)l, path);
		return -1;
	}
	return i;
}

static void req_one(char *line)
{
	char *f[5], why[120], data[40], *p = line;
	int nf = 0, vi = -1, fd, n, i;

	while (nf < 5) {
		f[nf++] = p;
		if (!(p = strchr(p, '\t')))
			break;
		*p++ = 0;
	}
	if (nf < 2)
		return;
	why[0] = 0;
	snprintf(data, sizeof(data), "/tmp/.nugedit-%d", atoi(f[1]));
	if (f[0][0] == 'R') {
		refresh_all(1);
		return;
	}
	if (f[0][0] == 'C') {
		editor_kept = 1;	/* see close_editors */
		return;
	}
	/* K pid 0 HEX: the desktop's pattern (Wallpaper), 16 hex digits */
	if (f[0][0] == 'K' && nf >= 4) {
		if (desk_parse(f[3]))
			snprintf(why, sizeof(why), "That isn't a pattern.");
		else
			desk_apply();
		goto answer;
	}
	if ((f[0][0] == 'U' || f[0][0] == 'M') && nf >= 3) {
		int d = atoi(f[2]) ? 1 : 0, i = 2 + d;

		if (f[0][0] == 'M') {
			held_by[d] = 0;
			poll_floppies();
			return;
		}
		if (vols[i].hv) {
			close_vol_wins(i);
			hfs_umount(vols[i].hv);	/* (its changes out first) */
			vols[i].hv = NULL;
		}
		vols[i].state = VS_EMPTY;
		hide_vol(i);
		held_by[d] = atoi(f[1]);
		goto answer;
	}
	if (f[0][0] != 'V' && (nf < 4 || (vi = req_vol(f[2], f[3], why, sizeof(why))) < 0))
		goto answer;
	switch (f[0][0]) {
	case 'V':
	case 'L': {
		char l[64];
		hfsdir *d = NULL;
		hfsdirent e;

		fd = open(data, O_WRONLY | O_CREAT | O_TRUNC, 0600);
		if (fd < 0) {
			snprintf(why, sizeof(why), "The RAM disk is full.");
			break;
		}
		if (f[0][0] == 'V') {
			for (i = 2; i < NVOL; i++)
				if (vols[i].state == VS_HFS) {
					n = snprintf(l, sizeof(l), "%d\t%d\t%s\n", vols[i].drive,
						     vols[i].readonly, vols[i].name);
					write(fd, l, n);
				}
		} else if ((d = hfs_opendir(vols[vi].hv, f[3]))) {
			while (hfs_readdir(d, &e) == 0)
				if (!(e.fdflags & HFS_FNDR_ISINVISIBLE)) {
					n = snprintf(l, sizeof(l), "%c\t%s\n",
						     e.flags & HFS_ISDIR ? 'D' : 'F', e.name);
					write(fd, l, n);
				}
			hfs_closedir(d);
		} else
			snprintf(why, sizeof(why), "The folder couldn't be read.");
		close(fd);
		break;
	}
	case 'D': {
		hfsdirent e;

		if (hfs_stat(vols[vi].hv, f[3], &e) == 0) {
			if (!(e.flags & HFS_ISDIR))
				snprintf(why, sizeof(why), "\"%s\" is a file, not a folder.", f[3]);
			break;
		}
		if (vols[vi].readonly) {
			snprintf(why, sizeof(why), "The disk \"%s\" is locked.", vols[vi].name);
			break;
		}
		if (hfs_mkdir(vols[vi].hv, f[3]) < 0)
			snprintf(why, sizeof(why), "The folder couldn't be made: the disk may be full.");
		sync_vol(vi);
		refresh_all(vi);
		break;
	}
	case 'G':
	case 'P': {
		Loc disk, ram;
		Item it;
		hfsdirent e;
		int there = hfs_stat(vols[vi].hv, f[3], &e) == 0 && !(e.flags & HFS_ISDIR);
		const char *name = strrchr(f[3], ':') + 1;

		memset(&it, 0, sizeof(it));
		disk.vol = vi;
		snprintf(disk.path, sizeof(disk.path), "%s", f[3]);
		ram.vol = 1;
		snprintf(ram.path, sizeof(ram.path), "%s", data);
		if (f[0][0] == 'G') {
			if (!there) {
				snprintf(why, sizeof(why), "\"%s\" isn't on the disk any more.", name);
				break;
			}
			busy("Reading...");
			if (!copy_file(&disk, &it, &ram, NULL, NULL,
				       !strcmp(e.u.file.type, "TEXT") || is_textish(name) ? 2 : 0))
				snprintf(why, sizeof(why), "\"%s\" couldn't be read.", name);
			busy(NULL);
		} else {
			char type[5] = "TEXT", creator[5] = "ttxt";

			if (vols[vi].readonly) {
				snprintf(why, sizeof(why), "The disk \"%s\" is locked.", vols[vi].name);
				break;
			}
			if (nf >= 5 && strlen(f[4]) == 8) {	/* asked for */
				memcpy(type, f[4], 4);
				memcpy(creator, f[4] + 4, 4);
			} else if (there) {
				memcpy(type, e.u.file.type, 5);
				memcpy(creator, e.u.file.creator, 5);
			}
			busy("Saving to the disk...");
			if (there)
				hfs_delete(vols[vi].hv, f[3]);
			if (!copy_file(&ram, &it, &disk, type, creator, !strcmp(type, "TEXT")))
				snprintf(why, sizeof(why), "\"%s\" couldn't be saved:\nthe disk may be full.", name);
			sync_vol(vi);
			busy(NULL);
			refresh_all(vi);
		}
		break;
	}
	}
answer:
	snprintf(data, sizeof(data), "/tmp/.nugedit-%d.r", atoi(f[1]));
	fd = open(data, O_WRONLY | O_NONBLOCK);
	if (fd >= 0) {
		char r[200], *q;

		/* one line: its line breaks as a backslash and an n */
		n = snprintf(r, sizeof(r), "%s", why[0] ? "1" : "0");
		for (q = why; *q && n < (int)sizeof(r) - 3; q++)
			if (*q == '\n') {
				r[n++] = '\\';
				r[n++] = 'n';
			} else
				r[n++] = *q;
		r[n++] = '\n';
		write(fd, r, n);
		close(fd);
	}
}

static void serve_requests(void)
{
	static char buf[600];
	static int n;
	int got;

	if (req_fd < 0)
		return;
	while ((got = read(req_fd, buf + n, sizeof(buf) - 1 - n)) > 0) {
		char *s = buf, *e;

		n += got;
		buf[n] = 0;
		while ((e = strchr(s, '\n'))) {
			*e = 0;
			req_one(s);
			s = e + 1;
		}
		n -= s - buf;
		memmove(buf, s, n);
		if (n >= (int)sizeof(buf) - 1)
			n = 0;		/* (no line: nonsense) */
	}
}


/*
 * The NugEdits running (ours or not, but not ones that have ended), by
 * their /proc/PID/stat: "PID (nugedit) S ...".
 */
static int find_editors(pid_t *p, int max)
{
	DIR *d = opendir("/proc");
	struct dirent *de;
	int n = 0;

	if (!d)
		return 0;
	while (n < max && (de = readdir(d))) {
		char path[32], st[64];
		int fd, len;

		if (de->d_name[0] < '1' || de->d_name[0] > '9')
			continue;
		snprintf(path, sizeof(path), "/proc/%s/stat", de->d_name);
		if ((fd = open(path, O_RDONLY)) < 0)
			continue;
		len = read(fd, st, sizeof(st) - 1);
		close(fd);
		st[len > 0 ? len : 0] = 0;
		if (strstr(st, " (nugedit) ") && !strstr(st, ") Z"))
			p[n++] = atoi(st);
	}
	closedir(d);
	return n;
}

/*
 * Before the desktop ends: each NugEdit asked to close, which asks about
 * unsaved changes (its Save may need us, for a floppy: we go on serving).
 * 1 when they've all gone, 0 if one was kept open (then nothing ends).
 */
static int close_editors(void)
{
	pid_t p[8];
	time_t last = 0;
	GR_EVENT ev;
	int n, k;

	editor_kept = 0;
	for (;;) {
		reap();
		if (!(n = find_editors(p, 8)))
			return 1;
		if (editor_kept)
			return 0;
		if (time(NULL) - last >= 2) {
			for (k = 0; k < n; k++)
				kill(p[k], SIGUSR1);
			last = time(NULL);
		}
		GrGetNextEventTimeout(&ev, 500);
		if (ev.type == GR_EVENT_TYPE_FDINPUT)
			serve_requests();
		else if (ev.type == GR_EVENT_TYPE_EXPOSURE) {
			Win *w = find_win(ev.exposure.wid);

			if (w && w->fresh)
				w->fresh = 0;	/* (drawn as it opened) */
			else if (w)
				redraw_win(w, ev.exposure.x, ev.exposure.y,
					   ev.exposure.width, ev.exposure.height, 0);
			else if (!bar_event(&ev))
				redraw_desk_icon(ev.exposure.wid);
		}
	}
}


/* ---------- the menu bar ---------- */

/*
 * Across the top, Mac style: a triangle (the system menu: About, Restart,
 * Shut Down, Quit Desktop), Apps (the apps folder) and Disk (eject and
 * initialize, a drive at a time), and the time on the right (from the
 * clock chip, which the kernel reads at boot). Press on a title and drag
 * to an item, or click a title and then an item.
 */
#define MBH		20		/* the bar's height (nanowm keeps windows below) */
#define MITEM_H		16
enum { A_NONE, A_ABOUT, A_SETTINGS, A_RESTART, A_SHUTDOWN, A_QUIT, A_APP, A_EJECT, A_INIT,
       A_COPY, A_PASTE };

typedef struct {
	char label[40];
	int action, arg, enabled;	/* arg: a volume, or an index in app_paths */
} MItem;

#define NMENUS	4
static const char *mtitles[NMENUS] = { NULL, "Apps", "Disk", "Edit" };	/* 0: the triangle */
static int mtitle_x[NMENUS], mtitle_w[NMENUS];
static GR_WINDOW_ID bar_wid, menu_wid;	/* menu_wid: the open menu's, or 0 */
/*
 * The menus' window: made once, then moved, sized and shown for each menu
 * (and hidden, not destroyed). Making one was a round trip (~80 ms in
 * MAME), and drawing waited for its exposure (~120 ms more).
 */
static GR_WINDOW_ID menu_win;
static int menu_open = -1, menu_hot = -1, menu_n, menu_w, menu_h, menu_x;
static int menu_tracking, menu_sticky;
static int menu_fresh;		/* drawn as it opened: its exposure's done */
static MItem mitems[16];
static char app_paths[12][48];
static int clock_min = -1;

static int mitem_h(const MItem *m)
{
	return m->label[0] ? MITEM_H : 8;	/* "" is a separator */
}

static void add_mitem(const char *label, int action, int arg, int enabled)
{
	MItem *m;

	if (menu_n >= (int)(sizeof(mitems) / sizeof(mitems[0])))
		return;
	m = &mitems[menu_n++];
	snprintf(m->label, sizeof(m->label), "%s", label);
	m->action = action;
	m->arg = arg;
	m->enabled = enabled;
}

static int has_drive(int drive)
{
	return access(dev_of(drive), F_OK) == 0;
}

/*
 * Edit: Copy and Paste for the program in front -- the window that had the
 * keys as the menu opened. They're sent to it as Command-Shift-C and -V
 * (as the keyboard sends them: control characters), which every program
 * with a clipboard takes (the Terminal only those: its Command-C is ^C),
 * and the keys go back to it.
 */
static GR_WINDOW_ID edit_to;

static void edit_send(int ch)
{
	GrInjectKeyboardEvent(edit_to, ch, MWKMOD_LCTRL | MWKMOD_LSHIFT, 0, GR_TRUE);
	GrInjectKeyboardEvent(edit_to, ch, MWKMOD_LCTRL | MWKMOD_LSHIFT, 0, GR_FALSE);
	GrSetFocus(edit_to);
}

static void build_menu(int which)
{
	int i;

	menu_n = 0;
	if (which == 0) {
		add_mitem("About Nugget Linux...", A_ABOUT, 0, 1);
		add_mitem("Settings...", A_SETTINGS, 0, 1);
		add_mitem("", A_NONE, 0, 0);
		add_mitem("Restart", A_RESTART, 0, 1);
		add_mitem("Shut Down", A_SHUTDOWN, 0, 1);
		add_mitem("", A_NONE, 0, 0);
		add_mitem("Quit Desktop", A_QUIT, 0, 1);
	} else if (which == 3) {	/* Edit: the program in front's (edit_to) */
		GR_WINDOW_INFO info;
		struct stat st;
		int other;

		edit_to = GrGetFocus();
		GrGetWindowInfo(edit_to, &info);
		other = edit_to > GR_ROOT_WINDOW_ID && info.wid && info.processid != getpid();
		add_mitem("Copy", A_COPY, 0, other);
		add_mitem("Paste", A_PASTE, 0, other && stat("/tmp/.clipboard", &st) == 0 &&
			  st.st_size > 0);
	} else if (which == 1) {
		static int n = -1;	/* /apps, read once: it's on the Nugget disk */
		DIR *d;
		struct dirent *de;

		if (n >= 0)
			goto apps;
		n = 0;
		d = opendir("/apps");
		while (d && (de = readdir(d)) && n < 12) {
			if (de->d_name[0] == '.' || !strcmp(de->d_name, "Quit Desktop"))
				continue;
			snprintf(app_paths[n], sizeof(app_paths[n]), "/apps/%s", de->d_name);
			n++;
		}
		if (d)
			closedir(d);
		/* in order (few: a simple sort) */
		for (i = 1; i < n; i++) {
			int j;

			for (j = i; j > 0 && strcasecmp(app_paths[j - 1], app_paths[j]) > 0; j--) {
				char t[48];

				strcpy(t, app_paths[j]);
				strcpy(app_paths[j], app_paths[j - 1]);
				strcpy(app_paths[j - 1], t);
			}
		}
apps:
		for (i = 0; i < n; i++)
			add_mitem(app_paths[i] + 6, A_APP, i, 1);
	} else {
		static const char *where[2] = { "Internal", "External" };
		char l[40];
		int d, sep = 0;

		/* a drive's items together, a separator between the drives */
		for (d = 0; d < 2; d++) {
			Vol *v = &vols[2 + d];

			if (!has_drive(d))
				continue;
			if (sep++)
				add_mitem("", A_NONE, 0, 0);
			if (v->state == VS_HFS)
				snprintf(l, sizeof(l), "Eject \"%.24s\"", v->name);
			else
				snprintf(l, sizeof(l), "Eject %s Disk", where[d]);
			add_mitem(l, A_EJECT, 2 + d, v->state != VS_EMPTY);
			if (v->state == VS_HFS)
				snprintf(l, sizeof(l), "Erase \"%.24s\"...", v->name);
			else
				snprintf(l, sizeof(l), "Initialize %s Disk...", where[d]);
			add_mitem(l, A_INIT, 2 + d, v->state != VS_EMPTY);
		}
	}
}

/* where the Mac has its apple: a triangle, point down, as in the Wait box */
static void draw_sysicon(GR_WINDOW_ID wid, int x, int y, int inv)
{
	static const GR_BITMAP tri[12] = {
		0xFFF8, 0x7FF0, 0x7FF0, 0x3FE0, 0x3FE0, 0x1FC0,
		0x1FC0, 0x0F80, 0x0F80, 0x0700, 0x0700, 0x0200
	};

	set_fg(inv ? WHITE : BLACK);
	GrBitmap(wid, gc, x, y, 13, 12, (GR_BITMAP *)tri);
	set_fg(BLACK);
}

static void draw_title(int i, int inv)
{
	int x = mtitle_x[i], w = mtitle_w[i];

	set_fg(inv ? BLACK : WHITE);
	GrFillRect(bar_wid, gc, x, 1, w, MBH - 2);
	if (i == 0)
		draw_sysicon(bar_wid, x + (w - 13) / 2, (MBH - 12) / 2, inv);
	else {
		set_fg(inv ? WHITE : BLACK);
		GrText(bar_wid, gc, x + 8, (MBH - font_h) / 2, (void *)mtitles[i],
		       strlen(mtitles[i]), GR_TFASCII | GR_TFTOP);
	}
	set_fg(BLACK);
}

static void draw_clock(void)
{
	time_t t = time(NULL);
	struct tm *tm = localtime(&t);
	char s[16];
	int h = tm->tm_hour % 12, w;

	snprintf(s, sizeof(s), "%d:%02d %s", h ? h : 12, tm->tm_min,
		 tm->tm_hour < 12 ? "AM" : "PM");
	w = text_width(s, strlen(s));
	set_fg(WHITE);
	GrFillRect(bar_wid, gc, 512 - 90, 1, 90, MBH - 2);
	set_fg(BLACK);
	GrText(bar_wid, gc, 512 - 14 - w, (MBH - font_h) / 2, s, strlen(s),
	       GR_TFASCII | GR_TFTOP);
	clock_min = tm->tm_min;
}

/*
 * The network icon, left of the clock: an Ethernet socket (solid), grey when
 * nothing's connected (eth0 or sl0 up). Checked every 2 s while idle
 * (tray_check), with the floppies; a click opens Network.
 */
#define TRAY_X	(512 - 90 - 22)
#define TRAY_W	16
static int tray_shown = -1;

static int net_up(void)
{
	static int s = -1;
	static const char *const ifs[] = { "eth0", "sl0" };
	struct ifreq r;
	unsigned i;

	if (s < 0 && (s = socket(AF_INET, SOCK_DGRAM, 0)) < 0)
		return 0;
	for (i = 0; i < 2; i++) {
		memset(&r, 0, sizeof(r));
		strcpy(r.ifr_name, ifs[i]);
		if (ioctl(s, SIOCGIFFLAGS, &r) == 0 && (r.ifr_flags & IFF_UP))
			return 1;
	}
	return 0;
}

static void draw_tray(void)
{
	/* up and down arrows: ../icons/network-topbar.png (16x12) */
	static const GR_BITMAP jack[12] = {
		0x0000, 0x0000, 0x0838, 0x1C38, 0x3E38, 0x7F38, 0x1CFE, 0x1C7C, 0x1C38, 0x1C10, 0x0000, 0x0000 };
	GR_BITMAP b[12];
	int i, on = tray_shown = net_up();

	for (i = 0; i < 12; i++)
		b[i] = on ? jack[i] : jack[i] & (i & 1 ? 0x5555 : 0xAAAA);
	set_fg(WHITE);
	GrFillRect(bar_wid, gc, TRAY_X, 1, TRAY_W, MBH - 2);
	set_fg(BLACK);
	GrSetGCUseBackground(gc, GR_FALSE);
	GrBitmap(bar_wid, gc, TRAY_X, (MBH - 12) / 2, 16, 12, b);
}

static void tray_check(void)
{
	if (net_up() != tray_shown)
		draw_tray();
}

static void redraw_bar(void)
{
	int i;

	set_fg(WHITE);
	GrFillRect(bar_wid, gc, 0, 0, 512, MBH - 1);
	set_fg(BLACK);
	GrLine(bar_wid, gc, 0, MBH - 1, 511, MBH - 1);
	for (i = 0; i < NMENUS; i++)
		draw_title(i, i == menu_open);
	draw_clock();
	draw_tray();
}

static void draw_mitem(int i, int hot)
{
	MItem *m = &mitems[i];
	int y = 2, k;

	for (k = 0; k < i; k++)
		y += mitem_h(&mitems[k]);
	if (!m->label[0]) {		/* a dotted separator */
		static GR_BITMAP dots[16] = { 0xAAAA, 0xAAAA, 0xAAAA, 0xAAAA,
			0xAAAA, 0xAAAA, 0xAAAA, 0xAAAA, 0xAAAA, 0xAAAA, 0xAAAA,
			0xAAAA, 0xAAAA, 0xAAAA, 0xAAAA, 0xAAAA };
		int x;

		set_fg(BLACK);
		for (x = 1; x < menu_w - 3; x += 256)
			GrBitmap(menu_wid, gc, x, y + 3, menu_w - 4 - x < 256 ? menu_w - 4 - x : 256,
				 1, dots);
		return;
	}
	set_fg(hot ? BLACK : WHITE);
	GrFillRect(menu_wid, gc, 1, y, menu_w - 4, MITEM_H);
	set_fg(hot ? WHITE : BLACK);
	GrText(menu_wid, gc, 14, y + (MITEM_H - font_h) / 2, m->label,
	       strlen(m->label), GR_TFASCII | GR_TFTOP);
	if (!m->enabled) {
		/* greyed: half its pixels taken back out, through the pattern */
		/* (one bitmap for the item, not one a row: MITEM_H requests;
		 * on the stack: this program's data must stay under 32 KB) */
		GR_BITMAP pat[MITEM_H * 16];
		int r, x, k, w, words;

		set_fg(WHITE);
		for (x = 1; x < menu_w - 3; x += 256) {
			w = menu_w - 4 - x < 256 ? menu_w - 4 - x : 256;
			words = (w + 15) / 16;
			for (r = 0; r < MITEM_H; r++)
				for (k = 0; k < words; k++)
					pat[r * words + k] = (y + r) & 1 ? 0x5555 : 0xAAAA;
			GrBitmap(menu_wid, gc, x, y, w, MITEM_H, pat);
		}
	}
	set_fg(BLACK);
}

static void redraw_menu(void)
{
	int i;

	set_fg(WHITE);
	GrFillRect(menu_wid, gc, 0, 0, menu_w, menu_h);
	set_fg(BLACK);
	GrRect(menu_wid, gc, 0, 0, menu_w - 2, menu_h - 2);
	/* the shadow, right and below */
	GrLine(menu_wid, gc, menu_w - 2, 2, menu_w - 2, menu_h - 1);
	GrLine(menu_wid, gc, menu_w - 1, 2, menu_w - 1, menu_h - 1);
	GrLine(menu_wid, gc, 2, menu_h - 2, menu_w - 1, menu_h - 2);
	GrLine(menu_wid, gc, 2, menu_h - 1, menu_w - 1, menu_h - 1);
	for (i = 0; i < menu_n; i++)
		draw_mitem(i, i == menu_hot);
}

/*
 * While a menu's open, an invisible window over everything else (below
 * the menu bar and the menu): a click anywhere but on them -- the desktop,
 * a program's window -- closes the menu and does nothing else, as on the
 * Mac. It takes only presses: the mouse's moves go on to the root, where
 * the menu bar watches them (to go from menu to menu).
 */
static GR_WINDOW_ID menu_catch;

static void close_menu(void)
{
	if (menu_wid) {
		GrUnmapWindow(menu_wid);
		GrSelectEvents(GR_ROOT_WINDOW_ID, 0);
	}
	if (menu_catch)
		GrUnmapWindow(menu_catch);
	menu_wid = 0;
	if (menu_open >= 0)
		draw_title(menu_open, 0);
	menu_open = menu_hot = -1;
	menu_tracking = menu_sticky = 0;
}

static void open_menu(int which)
{
	int i, w = 0;

	close_menu();
	build_menu(which);
	for (i = 0; i < menu_n; i++) {
		int tw = text_width(mitems[i].label, strlen(mitems[i].label));

		if (tw > w)
			w = tw;
	}
	menu_w = w + 28 + 2;
	menu_h = 2 + 2 + 2;
	for (i = 0; i < menu_n; i++)
		menu_h += mitem_h(&mitems[i]);
	menu_x = mtitle_x[which];
	if (menu_x + menu_w > 512)
		menu_x = 512 - menu_w;
	menu_open = which;
	menu_hot = -1;
	draw_title(which, 1);
	/* the pointer over the desktop, too, while it's open */
	GrSelectEvents(GR_ROOT_WINDOW_ID, GR_EVENT_MASK_MOUSE_POSITION);
	/* (SAVEUNDER: the server keeps what's under it, so closing it costs
	 * no redrawing) */
	if (!menu_win) {
		menu_win = GrNewWindowEx(GR_WM_PROPS_NODECORATE | GR_WM_PROPS_SAVEUNDER, "",
					 GR_ROOT_WINDOW_ID, menu_x, MBH - 1, menu_w, menu_h, WHITE);
		GrSelectEvents(menu_win, GR_EVENT_MASK_BUTTON_DOWN | GR_EVENT_MASK_BUTTON_UP |
			       GR_EVENT_MASK_MOUSE_POSITION | GR_EVENT_MASK_EXPOSURE);
	} else {
		GrMoveWindow(menu_win, menu_x, MBH - 1);
		GrResizeWindow(menu_win, menu_w, menu_h);
	}
	menu_wid = menu_win;
	if (!menu_catch) {
		menu_catch = GrNewInputWindow(GR_ROOT_WINDOW_ID, 0, 0, 512, 342);
		GrSelectEvents(menu_catch, GR_EVENT_MASK_BUTTON_DOWN);
	}
	GrMapWindow(menu_catch);
	GrRaiseWindow(menu_catch);
	GrRaiseWindow(bar_wid);
	GrMapWindow(menu_wid);
	GrRaiseWindow(menu_wid);
	/* drawn now, not on its exposure (which comes too: menu_fresh) */
	redraw_menu();
	menu_fresh = 1;
}

/* the menu item at a root position, or -1 */
static int mitem_at(int rx, int ry)
{
	int y = MBH - 1 + 2, i;

	if (!menu_wid || rx < menu_x + 1 || rx >= menu_x + menu_w - 3)
		return -1;
	for (i = 0; i < menu_n; i++) {
		int h = mitem_h(&mitems[i]);

		if (ry >= y && ry < y + h)
			return mitems[i].label[0] && mitems[i].enabled ? i : -1;
		y += h;
	}
	return -1;
}

static int mtitle_at(int rx, int ry)
{
	int i;

	if (ry < 0 || ry >= MBH)
		return -1;
	for (i = 0; i < NMENUS; i++)
		if (rx >= mtitle_x[i] && rx < mtitle_x[i] + mtitle_w[i])
			return i;
	return -1;
}

/* Quit Desktop, Restart, Shut Down: the floppies' last changes out */
static void quit_shell(void)
{
	int i;

	for (i = 2; i < NVOL; i++)
		if (vols[i].hv) {
			hfs_umount(vols[i].hv);
			vols[i].hv = NULL;
		}
}

/*
 * About Nugget Linux: who made it, the machine, the system, and how it's
 * doing (memory, time since starting).
 */
static void do_mitem(int i)
{
	MItem m = mitems[i];
	int ix = menu_x, iy = MBH + i * MITEM_H, iw = menu_w;	/* where it was */

	close_menu();
	GrFlush();		/* gone now, not after what it chose is done */
	switch (m.action) {
	case A_ABOUT:		/* a program of its own (about.c, in nxapps) */
		launch("/bin/about", NULL, ix, iy, iw, MITEM_H);
		break;
	case A_SETTINGS:
		launch("/bin/settings", NULL, ix, iy, iw, MITEM_H);
		break;
	case A_RESTART:
	case A_SHUTDOWN:
		if (!alert(m.action == A_RESTART ? "Restart the Macintosh?" :
			   "Shut down the Macintosh?", "Cancel",
			   m.action == A_RESTART ? "Restart" : "Shut Down"))
			break;
		if (!close_editors())
			break;
		quit_shell();		/* the floppies' changes out */
		sync();
		reboot(m.action == A_RESTART ? RB_AUTOBOOT : RB_HALT_SYSTEM);
		break;
	case A_QUIT:
		quitting = 1;
		break;
	case A_APP:
		launch(app_paths[m.arg], NULL, ix, iy, iw, MITEM_H);
		break;
	case A_EJECT:
		eject(m.arg);
		break;
	case A_INIT:
		initialize(m.arg);
		break;
	case A_COPY:
		edit_send('C' - '@');	/* ^C */
		break;
	case A_PASTE:
		edit_send('V' - '@');	/* ^V */
		break;
	}
}

static void make_bar(void)
{
	int i, x = 8;

	for (i = 0; i < NMENUS; i++) {
		mtitle_x[i] = x;
		mtitle_w[i] = i ? text_width(mtitles[i], strlen(mtitles[i])) + 16 : 28;
		x += mtitle_w[i];
	}
	bar_wid = GrNewWindowEx(GR_WM_PROPS_NODECORATE, "", GR_ROOT_WINDOW_ID,
				0, 0, 512, MBH, WHITE);
	GrSelectEvents(bar_wid, GR_EVENT_MASK_EXPOSURE | GR_EVENT_MASK_BUTTON_DOWN |
		       GR_EVENT_MASK_BUTTON_UP | GR_EVENT_MASK_MOUSE_POSITION);
	GrMapWindow(bar_wid);
}

/* bar and menu events; returns 1 if it was one of theirs */
static int bar_event(GR_EVENT *ev)
{
	switch (ev->type) {
	case GR_EVENT_TYPE_EXPOSURE:
		if (ev->exposure.wid == bar_wid) {
			redraw_bar();
			return 1;
		}
		if (menu_wid && ev->exposure.wid == menu_wid) {
			if (menu_fresh)
				menu_fresh = 0;	/* (drawn already, as it opened) */
			else
				redraw_menu();
			return 1;
		}
		if (ev->exposure.wid == menu_win)
			return 1;		/* (hidden since) */
		return 0;
	case GR_EVENT_TYPE_BUTTON_DOWN: {
		GR_EVENT_BUTTON *b = &ev->button;
		int t;

		if (menu_catch && b->wid == menu_catch) {	/* outside it */
			close_menu();
			return 1;
		}
		if (b->wid != bar_wid && (!menu_wid || b->wid != menu_wid)) {
			if (menu_open >= 0)
				close_menu();	/* a click elsewhere */
			return 0;
		}
		if (b->wid == bar_wid && menu_open < 0 && b->x >= TRAY_X - 2 &&
		    b->x < TRAY_X + TRAY_W + 2) {
			launch("/bin/network", NULL, TRAY_X, 0, TRAY_W, MBH);
			return 1;
		}
		t = mtitle_at(b->rootx, b->rooty);
		if (t >= 0) {
			if (menu_open == t && menu_sticky)
				close_menu();	/* its title again: closed */
			else
				open_menu(t);
			menu_tracking = 1;
			return 1;
		}
		if (menu_open >= 0)
			menu_tracking = 1;	/* in an open menu */
		return 1;
	}
	case GR_EVENT_TYPE_MOUSE_POSITION: {
		GR_EVENT_MOUSE *m = &ev->mouse;
		int t, it;

		/* (while a menu's open, wherever the pointer is: off the menu,
		 * the events are the window's under it, and the item lit goes) */
		if (menu_open < 0 || !(menu_tracking || menu_sticky))
			return m->wid == bar_wid || (menu_wid && m->wid == menu_wid);
		t = mtitle_at(m->rootx, m->rooty);
		if (t >= 0 && t != menu_open && menu_tracking) {
			open_menu(t);
			menu_tracking = 1;
			return 1;
		}
		it = mitem_at(m->rootx, m->rooty);
		if (it != menu_hot) {
			if (menu_hot >= 0)
				draw_mitem(menu_hot, 0);
			menu_hot = it;
			if (it >= 0)
				draw_mitem(it, 1);
		}
		return 1;
	}
	case GR_EVENT_TYPE_BUTTON_UP: {
		GR_EVENT_BUTTON *b = &ev->button;
		int it;

		if (b->wid != bar_wid && (!menu_wid || b->wid != menu_wid))
			return 0;
		if (menu_open < 0)
			return 1;
		menu_tracking = 0;
		it = mitem_at(b->rootx, b->rooty);
		if (it >= 0)
			do_mitem(it);
		else if (mtitle_at(b->rootx, b->rooty) == menu_open && !menu_sticky)
			menu_sticky = 1;	/* clicked: stays open for a click */
		else
			close_menu();
		return 1;
	}
	}
	return 0;
}

/* each wake: the time, when the minute has changed */
static void tick_clock(void)
{
	static time_t last;
	time_t t = time(NULL);

	/* (localtime is slow, so only when a minute's begun: zones are
	 * whole minutes off) */
	if (t / 60 == last / 60)
		return;
	last = t;
	if (localtime(&t)->tm_min != clock_min)
		draw_clock();
}

/* ---------- main ---------- */

static void on_term(int sig)
{
	quitting = 1;
}

/*
 * A benchmark (testing, e.g. under a profiler): NXFILES_BENCH=N in the
 * environment opens the Nugget window (or NXFILES_BENCH_DIR's), waits
 * until all is drawn, closes it, and again, N times, giving on stderr how
 * long each took to draw.
 * Drawn: after each event the window gets, a round trip (the server
 * answers once it has done all that came before) gives the time; when no
 * event has come for BENCH_IDLE ms (once it has had its exposure: the
 * window manager framing it can take longer), the last such time is when
 * it was.
 * With the kernel's profiler (PROF=1), start it (echo 1 > /proc/pcprof;
 * echo 0 > /proc/pcprof) and it gathers samples only while the windows
 * draw (and the BENCH_IDLE waits: the idle task's samples).
 */
#define BENCH_IDLE	100
static int bench_n;
static const char *bench_dir;	/* NXFILES_BENCH_DIR, or the top */
static const char *test_prog;	/* NXFILES_TEST_LAUNCH */
static time_t test_at;
static GR_WINDOW_ID bench_wid;
static long bench_t0, bench_last;
static int bench_evs[32];	/* the events while it drew, by type */

/* the kernel's profiler (a PROF=1 build), if there is one: '2' runs it
 * (without clearing), '0' pauses it -- so it sees only the drawing */
static void bench_prof(char c)
{
	int fd = open("/proc/pcprof", O_WRONLY);

	if (fd >= 0) {
		write(fd, &c, 1);
		close(fd);
	}
}

static long bench_ms(void)
{
	struct timespec t;

	clock_gettime(CLOCK_MONOTONIC, &t);
	return t.tv_sec * 1000 + t.tv_nsec / 1000000;
}

/* the main loop timed out: the window is drawn, or it's time for the next */
static void bench_step(void)
{
	int i;

	if (bench_wid) {
		Win *w = find_win(bench_wid);

		/* not yet exposed: the window manager is still framing it */
		if (!bench_evs[GR_EVENT_TYPE_EXPOSURE] && bench_ms() - bench_t0 < 3000)
			return;

		bench_prof('0');
		fprintf(stderr, "bench: drawn in %ld ms; events", bench_last - bench_t0);
		for (i = 0; i < 32; i++)
			if (bench_evs[i])
				fprintf(stderr, " %d:%d", i, bench_evs[i]);
		fprintf(stderr, "\n");
		memset(bench_evs, 0, sizeof(bench_evs));
		if (w)
			close_win(w);
		bench_wid = 0;
		return;
	}
	if (bench_n <= 0)
		return;
	bench_n--;
	GrGetFocus();		/* the last close all redrawn */
	bench_t0 = bench_ms();
	bench_prof('2');
	open_win(0, bench_dir);
	for (i = 0; i < MAXWIN; i++)
		if (wins[i].wid && wins[i].vol == 0 && !strcmp(wins[i].path, bench_dir))
			bench_wid = wins[i].wid;
}

/*
 * desktop starts the server, then becomes us (exec: no shell kept waiting
 * the whole session, 40 KB or so): we stop the server when we're done.
 */
static pid_t server_pid;

static void stop_server(void)
{
	if (server_pid > 0) {
		kill(server_pid, SIGTERM);
		waitpid(server_pid, NULL, 0);
	}
}

int main(int argc, char **argv)
{
	GR_EVENT ev;
	GR_FONT_INFO fi;
	int i;

	icons = calloc(I_COUNT, sizeof(*icons));
	wins = calloc(MAXWIN, sizeof(*wins));
	if (!icons || !wins)
		return 1;
	/* run as FloppySaver (a link to us): that app, not the desktop; as
	 * floppysaver, the command (/hfs/floppysaver.c) */
	if (strstr(argv[0], "FloppySaver"))
		return saver_app();
	if (strstr(argv[0], "floppysaver"))
		return floppysaver_main(argc, argv);

	/* (no server needed: done while it starts) */
	make_icons();
	ram_label();
	/*
	 * desktop starts the server and us together (NANOX_PID: the server):
	 * wait for its socket here, looking every 50 ms -- the script's
	 * "sleep 1" between looks cost up to a second.
	 */
	if (getenv("NANOX_PID")) {
		int n;

		server_pid = atoi(getenv("NANOX_PID"));
		for (n = 0; access("/tmp/.nano-X", F_OK) != 0; n++) {
			if (n > 30 * 20 || kill(server_pid, 0) != 0) {
				fprintf(stderr, "desktop: the Nano-X server didn't start\n");
				stop_server();
				return 1;
			}
			usleep(50000);
		}
	}
	if (GrOpen() < 0) {
		fprintf(stderr, "nxfiles: no Nano-X server\n");
		stop_server();
		return 1;
	}
	{
		/* (sigaction: uClibc's signal() resets the handler after one,
		 * and a quit can now be cancelled and asked for again) */
		struct sigaction sa;

		memset(&sa, 0, sizeof(sa));
		sa.sa_handler = on_term;
		sigaction(SIGTERM, &sa, NULL);
	}
	signal(SIGPIPE, SIG_IGN);
	gc = GrNewGC();
	font = GrCreateFontEx(GR_FONT_SYSTEM_VAR, 0, 0, NULL);
	GrSetGCFont(gc, font);
	GrGetFontInfo(font, &fi);
	font_h = fi.height;
	for (i = 0; i < 256; i++)
		char_w[i] = fi.fixed ? fi.maxwidth : fi.widths[i];
	font_ascent = fi.baseline;
	GrSetGCForeground(gc, BLACK);
	GrSetGCBackground(gc, WHITE);
	GrSetGCUseBackground(gc, GR_FALSE);
	xor_gc = GrNewGC();
	GrSetGCMode(xor_gc, GR_MODE_XOR | GR_MODE_EXCLUDECHILDREN);
	GrSetGCForeground(xor_gc, BLACK);

	vols[0].type = V_UNIX;
	vols[0].root = "/";
	strcpy(vols[0].name, "Nugget");
	vols[0].icon = I_HD;
	vols[0].readonly = 1;
	vols[1].type = V_UNIX;
	vols[1].root = "/tmp";
	strcpy(vols[1].name, "RAM Disk");
	vols[1].icon = I_RAM;
	for (i = 2; i < NVOL; i++) {
		vols[i].drive = i - 2;
		vols[i].state = VS_EMPTY;
	}
	make_bar();
	show_vol(0);
	show_vol(1);
	trash_wid = new_desk_icon(TRASH_SLOT);
	poll_floppies();
	req_open();

	/* testing: NXFILES_TEST_LAUNCH="SECS:PATH" opens PATH as from the
	 * desktop, SECS in (to see what happens when memory has run out) */
	if (getenv("NXFILES_TEST_LAUNCH")) {
		test_at = time(NULL) + atoi(getenv("NXFILES_TEST_LAUNCH"));
		test_prog = strchr(getenv("NXFILES_TEST_LAUNCH"), ':');
	}
	if (getenv("NXFILES_BENCH"))
		bench_n = atoi(getenv("NXFILES_BENCH"));
	bench_dir = getenv("NXFILES_BENCH_DIR") ? getenv("NXFILES_BENCH_DIR") : vols[0].root;
	for (;;) {
		if (quitting) {		/* Quit Desktop: the editors first */
			if (close_editors())
				break;
			quitting = 0;
		}
		if (!GrQueueLength())
			draw_dirty();
		if (bench_wid) {	/* all asked for so far is drawn: when? */
			GrGetFocus();
			bench_last = bench_ms();
		}
		GrGetNextEventTimeout(&ev, bench_n || bench_wid ? BENCH_IDLE : 2000);
		if (test_prog && time(NULL) >= test_at) {
			launch(test_prog + 1, NULL, 0, 0, 0, 0);
			test_prog = NULL;
		}
		if ((bench_n || bench_wid) && ev.type == GR_EVENT_TYPE_TIMEOUT) {
			bench_step();
			continue;
		}
		if (bench_wid && ev.type >= 0 && ev.type < 32)
			bench_evs[ev.type]++;

		tick_clock();
		if (bar_event(&ev)) {
			reap();
			continue;
		}
		switch (ev.type) {
		case GR_EVENT_TYPE_EXPOSURE: {
			Win *w = find_win(ev.exposure.wid);

			if (w && w->fresh)
				w->fresh = 0;	/* (drawn as it opened) */
			else if (w)
				mark_dirty(w, ev.exposure.x, ev.exposure.y,
					   ev.exposure.width, ev.exposure.height, 0);
			else
				redraw_desk_icon(ev.exposure.wid);
			break;
		}
		case GR_EVENT_TYPE_BUTTON_DOWN:
			if (ev.button.changebuttons & GR_BUTTON_L)
				button_down(&ev.button);
			break;
		case GR_EVENT_TYPE_BUTTON_UP:
			if (ev.button.changebuttons & GR_BUTTON_L)
				button_up(&ev.button);
			break;
		case GR_EVENT_TYPE_MOUSE_POSITION:
			mouse_moved(&ev.mouse);
			break;
		case GR_EVENT_TYPE_KEY_DOWN:
			key(&ev.keystroke);
			break;
		case GR_EVENT_TYPE_UPDATE: {
			Win *w = find_win(ev.update.wid);

			if (w && ev.update.utype == GR_UPDATE_SIZE) {
				w->w = ev.update.width;
				w->h = ev.update.height;
				clamp_scroll(w);
				mark_dirty(w, 0, 0, w->w, w->h, 1);
			}
			break;
		}
		case GR_EVENT_TYPE_CLOSE_REQ: {
			Win *w = find_win(ev.general.wid);

			if (w)
				close_win(w);
			break;
		}
		case GR_EVENT_TYPE_TIMEOUT:
			if (watch_wid)
				watch_check();
			else
				poll_floppies();
			tray_check();
			break;
		case GR_EVENT_TYPE_FOCUS_OUT:
			if (watch_wid && ev.general.wid == watch_wid)
				watch_end();	/* the program's window is up */
			break;
		case GR_EVENT_TYPE_FDINPUT:
			serve_requests();
			break;
		}
		reap();
	}
	quit_shell();
	unlink(REQ_FIFO);
	GrClose();
	stop_server();
	/* something to run with the desktop gone, in its place (NuggetInstall:
	 * the shell's installer, with the memory the desktop had, then the
	 * desktop again): /tmp/.after-desktop, a shell command */
	{
		char cmd[160];
		int fd = open("/tmp/.after-desktop", O_RDONLY), n = 0;

		if (fd >= 0) {
			n = read(fd, cmd, sizeof(cmd) - 1);
			close(fd);
			unlink("/tmp/.after-desktop");
		}
		if (n > 0) {
			cmd[n] = 0;
			execl("/bin/sh", "sh", "-c", cmd, (char *)NULL);
		}
	}
	return 0;
}
