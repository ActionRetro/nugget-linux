/*
 * NugEdit: the Nugget Linux desktop's text editor (our own design, in the
 * spirit of the classic Mac's small editors).
 *
 * One document in one window: File and Edit menus in a strip across the
 * top of the window (press on one and drag to an item, or click it open
 * and click an item), the text in the fixed-width font, wrapped at the
 * window's edge, and a scroll bar. Undo and Redo go back and forth through
 * the last changes (a run of typing or deleting is one), within a limit on
 * the memory they take. Cut, Copy and Paste go through /tmp/.clipboard, so
 * they work between NugEdits. Open and Save As list a disk's files (Drive
 * goes to the next disk): the RAM disk (/tmp), Mac floppies, and for
 * opening, the Nugget disk. The desktop's file manager reads and writes the
 * floppies for us (nxfiles.c, "NugEdit's floppy requests"): only it uses
 * them, or two programs would wreck a disk between them.
 *
 *   nugedit [FILE]     FILE: a path, or "fdN:Disk:Folder:Name" on a floppy
 *
 * Keys: Command is the Mac's Ctrl (Command-S arrives as ^S); Shift with
 * the arrows selects, Command with them goes to the line's ends or the
 * text's. (Nano-X says which of Shift and Command are down: the console's
 * shift state, drivers/kbd_tty.c.)
 *
 * The text is a gap buffer: one block, with a gap where the typing is.
 * What's drawn is kept a row at a time, and after a change only the rows
 * that differ are drawn again; a scroll copies the rows that stay.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <ctype.h>
#include <unistd.h>
#include <fcntl.h>
#include <errno.h>
#include <signal.h>
#include <dirent.h>
#include <sys/stat.h>
#include <sys/select.h>
#include <sys/time.h>
#include <time.h>
#include "nano-X.h"
#include "romcursor.h"

#define MAXR	27		/* rows and columns at most (the screen's) */
#define MAXC	86
#define MB	18		/* the menu strip, its line at the bottom */
#define SBW	16		/* scroll bars */
#define TY	(MB + 2)	/* the first row of text */
#define POOLMAX	16384		/* what Undo may keep of the text it changed */
#define MAXOPS	64
#define CLIP	"/tmp/.clipboard"
#define REQ_FIFO "/tmp/.nxfiles"
#define BASE_EVENTS (GR_EVENT_MASK_EXPOSURE | GR_EVENT_MASK_BUTTON_DOWN | \
	GR_EVENT_MASK_BUTTON_UP | GR_EVENT_MASK_KEY_DOWN | GR_EVENT_MASK_FOCUS_IN | \
	GR_EVENT_MASK_FOCUS_OUT | GR_EVENT_MASK_CLOSE_REQ | GR_EVENT_MASK_UPDATE_SIZE)

static GR_WINDOW_ID win, textwin;
static GR_GC_ID gc, tgc, xgc;	/* the system font; the text's; XOR */
static int FW = 6, FH = 13;	/* the text font's cell */
static int sfh;			/* the system font's height, widths */
/*
 * The bigger arrays, allocated at the start: nxapps's programs share one
 * static data block, so what's here all of them would pay for.
 */
static struct ed_vars {
	unsigned char sw[256];		/* the system font's widths */
	char doc_path[256];		/* "" for Untitled */
	int starts[MAXR + 1];		/* where each row starts, -1 past the end */
	int old_starts[MAXR + 1];
	char data_path[40], ans_path[40];
	char req_why[160];
	char fd_path[256];		/* the folder shown */
	char fd_labs[8][32];		/* the folder box's enclosing folders */
	char find_s[64];
} *V;
#define sw		(V->sw)
#define doc_path	(V->doc_path)
#define starts		(V->starts)
#define old_starts	(V->old_starts)
#define data_path	(V->data_path)
#define ans_path	(V->ans_path)
#define req_why		(V->req_why)
#define fd_path		(V->fd_path)
#define fd_labs		(V->fd_labs)
#define find_s		(V->find_s)
static int ww, wh;		/* the window */
static int tw, cols, rows;	/* the text area's width, in cells */
static int focused;

static void expose_main(int x, int y, int w, int h);
static void resized(int w, int h);

/* ---------- small things ---------- */

static int textw(const char *s, int n)
{
	int w = 0;

	while (n-- > 0 && *s)
		w += sw[(unsigned char)*s++];
	return w;
}

static void fg(GR_COLOR c)
{
	GrSetGCForeground(gc, c);
}

static void stext(GR_WINDOW_ID wid, int x, int y, const char *s, int n)
{
	GrText(wid, gc, x, y, (void *)s, n, GR_TFASCII | GR_TFTOP);
}

/* a 50% grey (c's dots on the other's: opaque; or c's dots alone) */
static void checker(GR_WINDOW_ID wid, int x, int y, int w, int h, GR_COLOR c, int opaque)
{
	static GR_BITMAP *pat;		/* [512], when first needed */
	int words = (w + 15) / 16, per, i, j, n;

	if (w <= 0 || h <= 0 || (!pat && !(pat = malloc(512 * sizeof(*pat)))))
		return;
	per = 512 / words;
	GrSetGCUseBackground(gc, opaque ? GR_TRUE : GR_FALSE);
	fg(c);
	GrSetGCBackground(gc, c == BLACK ? WHITE : BLACK);
	while (h > 0) {
		n = h < per ? h : per;
		for (i = 0; i < n; i++)
			for (j = 0; j < words; j++)
				pat[i * words + j] = ((x + y + i) & 1) ? 0x5555 : 0xAAAA;
		GrBitmap(wid, gc, x, y, w, n, pat);
		y += n;
		h -= n;
	}
	GrSetGCUseBackground(gc, GR_FALSE);
	GrSetGCBackground(gc, WHITE);
	fg(BLACK);
}

/* a rectangle with its corners rounded off */
static void rrect(GR_WINDOW_ID wid, int x, int y, int w, int h)
{
	GrLine(wid, gc, x + 2, y, x + w - 3, y);
	GrLine(wid, gc, x + 2, y + h - 1, x + w - 3, y + h - 1);
	GrLine(wid, gc, x, y + 2, x, y + h - 3);
	GrLine(wid, gc, x + w - 1, y + 2, x + w - 1, y + h - 3);
	GrPoint(wid, gc, x + 1, y + 1);
	GrPoint(wid, gc, x + w - 2, y + 1);
	GrPoint(wid, gc, x + 1, y + h - 2);
	GrPoint(wid, gc, x + w - 2, y + h - 2);
}

/* a whole small file, NUL-ended (free it), or NULL */
static char *slurp(const char *path, int *len)
{
	int fd = open(path, O_RDONLY), n = 0, got;
	struct stat st;
	char *b = NULL;

	if (fd < 0)
		return NULL;
	if (fstat(fd, &st) == 0 && (b = malloc(st.st_size + 1))) {
		while (n < st.st_size && (got = read(fd, b + n, st.st_size - n)) > 0)
			n += got;
		b[n] = 0;
		if (len)
			*len = n;
	}
	close(fd);
	return b;
}

static int write_all(int fd, const char *p, int n)
{
	int w;

	while (n > 0) {
		if ((w = write(fd, p, n)) <= 0)
			return -1;
		p += w;
		n -= w;
	}
	return 0;
}

/* ---------- the text: a gap buffer ---------- */

static char *buf;
static int g0, g1, cap;		/* the gap: buf[g0..g1) */
#define LEN	(cap - (g1 - g0))

static int at(int i)
{
	return (unsigned char)buf[i < g0 ? i : i + g1 - g0];
}

static void gap_to(int p)
{
	if (p < g0) {
		memmove(buf + g1 - (g0 - p), buf + p, g0 - p);
		g1 -= g0 - p;
		g0 = p;
	} else if (p > g0) {
		memmove(buf + g0, buf + g1, p - g0);
		g1 += p - g0;
		g0 = p;
	}
}

/* a gap of n at least: 0 if there isn't the memory */
static int room(int n)
{
	int nc, tail = cap - g1;
	char *nb;

	if (g1 - g0 >= n)
		return 1;
	nc = cap + n + 512 + LEN / 8;
	if (!(nb = realloc(buf, nc))) {
		nc = cap + n;
		if (!(nb = realloc(buf, nc)))
			return 0;
	}
	memmove(nb + nc - tail, nb + g1, tail);
	buf = nb;
	g1 = nc - tail;
	cap = nc;
	return 1;
}

/* changes with the text (for layout's memory, below) */
static unsigned text_gen;

static int raw_ins(int p, const char *s, int n)
{
	if (!room(n))
		return 0;
	gap_to(p);
	memcpy(buf + g0, s, n);
	g0 += n;
	text_gen++;
	return 1;
}

static void raw_del(int p, int n)
{
	gap_to(p);
	g1 += n;
	text_gen++;
}

static void copy_out(int p, int n, char *d)
{
	while (n-- > 0)
		*d++ = at(p++);
}

/* ---------- the document ---------- */

static int cur, anchor;		/* the insertion point, the selection's other end */
#define SEL0	(cur < anchor ? cur : anchor)
#define SEL1	(cur < anchor ? anchor : cur)
static int doc_drive = -1;	/* -1: doc_path is a path; else on that floppy */

/* ---------- Undo ---------- */

/*
 * The changes, oldest first: ops[0..curop) done, [curop..nops) undone (to
 * redo). Each holds the text it inserted or deleted, in pool, in order. A
 * group (one Undo) runs from an op with start set to the next.
 */
enum { C_NONE, C_TYPE, C_BACK, C_FWD };	/* how a change was made: runs merge */
typedef struct {
	int pos, len, off;
	unsigned char ins, start, kind;
} Op;
static Op *ops;			/* [MAXOPS], allocated in main (nxapps: no
					 * program keeps big buffers in static data) */
static int nops, curop, saved_at;	/* saved_at: curop when saved, -1 never */
static char *pool;
static int poolcap;
static int next_start = 1;		/* the next change begins a group */
static int last_kind;			/* the last change's, C_NONE after a move */
#define DIRTY	(curop != saved_at)

static int pool_end(void)
{
	return nops ? ops[nops - 1].off + ops[nops - 1].len : 0;
}

static void forget_all(void)
{
	nops = curop = 0;
	next_start = 1;
}

static void drop_oldest(void)
{
	int k = 1, n, i;

	while (k < nops && !ops[k].start)
		k++;
	n = k < nops ? ops[k].off : pool_end();
	memmove(pool, pool + n, pool_end() - n);
	memmove(ops, ops + k, (nops - k) * sizeof(Op));
	nops -= k;
	curop -= k;
	saved_at = saved_at >= k ? saved_at - k : -1;
	for (i = 0; i < nops; i++)
		ops[i].off -= n;
}

/* room in the pool for n more */
static int pool_room(int n)
{
	int want;

	while (nops && (pool_end() + n > POOLMAX || nops >= MAXOPS))
		drop_oldest();
	want = pool_end() + n;
	if (want > poolcap) {
		int nc = poolcap ? poolcap * 2 : 1024;
		char *np;

		while (nc < want)
			nc *= 2;
		if (nc > POOLMAX)
			nc = POOLMAX;
		if (!(np = realloc(pool, nc)))
			return 0;
		pool = np;
		poolcap = nc;
	}
	return 1;
}

/* note a change for Undo: n chars inserted at p (s), or about to be
 * deleted from p (s NULL: they're copied from the text) */
static void note(int ins, int p, const char *s, int n, int kind)
{
	Op *o = curop ? &ops[curop - 1] : NULL;

	if (nops > curop) {		/* a change: what was undone goes */
		nops = curop;
		if (saved_at > curop)
			saved_at = -1;
	}
	if (n > POOLMAX) {		/* too big to keep: Undo starts over */
		forget_all();
		saved_at = -1;
		return;
	}
	/* a run of typing or deleting: onto the last op */
	if (o && !next_start && kind != C_NONE && o->kind == kind && saved_at != curop &&
	    pool_end() + n <= POOLMAX &&
	    ((kind == C_TYPE && p == o->pos + o->len) ||
	     (kind == C_BACK && p + n == o->pos) ||
	     (kind == C_FWD && p == o->pos))) {
		if (!pool_room(n) || o != &ops[curop - 1])
			goto fresh;
		if (kind == C_BACK) {
			memmove(pool + o->off + n, pool + o->off, o->len);
			copy_out(p, n, pool + o->off);
			o->pos = p;
		} else if (s)
			memcpy(pool + o->off + o->len, s, n);
		else
			copy_out(p, n, pool + o->off + o->len);
		o->len += n;
		return;
	}
fresh:
	if (!pool_room(n)) {
		forget_all();
		saved_at = -1;
		return;
	}
	o = &ops[nops++];
	curop = nops;
	o->pos = p;
	o->len = n;
	o->off = nops > 1 ? ops[nops - 2].off + ops[nops - 2].len : 0;
	o->ins = ins;
	o->kind = kind;
	o->start = next_start || nops == 1;
	next_start = 0;
	if (s)
		memcpy(pool + o->off, s, n);
	else
		copy_out(p, n, pool + o->off);
}

static void no_memory(void);

static int doc_ins(int p, const char *s, int n, int kind)
{
	if (!n)
		return 1;
	if (!raw_ins(p, s, n)) {
		no_memory();
		return 0;
	}
	note(1, p, s, n, kind);
	return 1;
}

static void doc_del(int p, int n, int kind)
{
	if (n <= 0)
		return;
	note(0, p, NULL, n, kind);
	raw_del(p, n);
}

static void undo(void)
{
	Op *o;

	if (!curop)
		return;
	do {
		o = &ops[curop - 1];
		if (o->ins) {
			raw_del(o->pos, o->len);
			cur = anchor = o->pos;
		} else {
			if (!raw_ins(o->pos, pool + o->off, o->len)) {
				no_memory();
				break;
			}
			anchor = o->pos;
			cur = o->pos + o->len;
		}
		curop--;
	} while (!o->start && curop);
	last_kind = C_NONE;
	next_start = 1;
}

static void redo(void)
{
	Op *o;

	if (curop >= nops)
		return;
	do {
		o = &ops[curop];
		if (o->ins) {
			if (!raw_ins(o->pos, pool + o->off, o->len)) {
				no_memory();
				break;
			}
			cur = anchor = o->pos + o->len;
		} else {
			raw_del(o->pos, o->len);
			cur = anchor = o->pos;
		}
		curop++;
	} while (curop < nops && !ops[curop].start);
	last_kind = C_NONE;
	next_start = 1;
}

/* ---------- lines on the screen ---------- */

/*
 * The text is cut into rows at the window's width: after the last space
 * that fits (a space at the edge hangs past it), or mid-word if a word is
 * wider than the window; and at each newline. Tabs go to every 8th column.
 */
static int next_line(int s)
{
	int i = s, col = 0, sp = -1, n = LEN, c, w;

	while (i < n) {
		c = at(i);
		if (c == '\n')
			return i + 1;
		w = c == '\t' ? 8 - col % 8 : 1;
		if (col + w > cols) {
			if (c == ' ' || c == '\t')
				return i + 1;
			if (sp >= 0)
				return sp + 1;
			return i > s ? i : i + 1;
		}
		if (c == ' ' || c == '\t')
			sp = i;
		col += w;
		i++;
	}
	return n;
}

/* the row after the one from s, or -1 if that was the last */
static int after(int s)
{
	int n;

	if (s < 0 || s >= LEN)
		return -1;
	n = next_line(s);
	return n < LEN || at(LEN - 1) == '\n' ? n : -1;
}

/* where the row holding p starts */
static int line_start_of(int p)
{
	int s = p, n, len = LEN;

	while (s > 0 && at(s - 1) != '\n')
		s--;
	for (;;) {
		n = next_line(s);
		if (n > p || n == s)
			return s;
		if (n == p && n == len && at(len - 1) != '\n')
			return s;
		s = n;
	}
}

/* where the row before the one at s starts (s > 0) */
static int prev_line(int s)
{
	int p = s - 1, t, n;

	while (p > 0 && at(p - 1) != '\n')
		p--;
	for (t = p; (n = next_line(t)) < s && n > t; t = n)
		;
	return t;
}

/* the last place on the row from a the insertion point can be */
static int row_limit(int a)
{
	int b = after(a);

	return b >= 0 ? b - 1 : LEN;
}

static int col_of(int a, int p)
{
	int col = 0;

	for (; a < p; a++)
		col += at(a) == '\t' ? 8 - col % 8 : 1;
	return col;
}

/* the place on the row from a nearest column c */
static int pos_at_col(int a, int c)
{
	int lim = row_limit(a), i = a, col = 0, w;

	while (i < lim) {
		w = at(i) == '\t' ? 8 - col % 8 : 1;
		if (col + w > c) {
			if (w > 1 && c - col > w / 2)
				i++;
			return i;
		}
		col += w;
		i++;
	}
	return i;
}

/* ---------- drawing the text ---------- */

static int top;			/* the first row shown */
static int shown_top = -1;
#define EDGE	1000		/* a selection on to the right edge */
static struct {
	char valid;
	short n, c0, c1;	/* cells; the selection's (c0 == c1: none) */
	char t[MAXC + 2];
} *shown;	/* [MAXR], allocated in main */
static int caret_on, caret_x, caret_y;
static int thumb_drawn = -2;

/*
 * The rows from top. Remembered: typing laid them out twice a key (to
 * keep the caret in view, then to draw), walking the text a character at
 * a time each time; the same top, text and size give the same rows.
 */
static int lay_top = -1, lay_cols, lay_rows;
static unsigned lay_gen;

static void layout(void)
{
	int r;

	if (top == lay_top && text_gen == lay_gen && cols == lay_cols && rows == lay_rows)
		return;
	starts[0] = top;
	for (r = 0; r < rows; r++)
		starts[r + 1] = after(starts[r]);
	lay_top = top;
	lay_gen = text_gen;
	lay_cols = cols;
	lay_rows = rows;
}

/* top, moved to the start of its row (already is, if layout just used it) */
static void fix_top(void)
{
	if (top == lay_top && text_gen == lay_gen && cols == lay_cols)
		return;
	top = line_start_of(top);
}

/* the row (on the screen) the insertion point p is on, or -1 */
static int row_of(int p)
{
	int r, b;

	for (r = 0; r < rows && starts[r] >= 0; r++) {
		b = starts[r + 1] >= 0 ? starts[r + 1] : LEN;
		if (p >= starts[r] && (p < b || (p == b && starts[r + 1] < 0)))
			return r;
	}
	return -1;
}

static void caret(int on)
{
	int r;

	if (on == caret_on)
		return;
	if (on) {
		if ((r = row_of(cur)) < 0)
			return;
		caret_x = (1 + col_of(starts[r], cur)) * FW - 1;
		caret_y = TY + r * FH;
	}
	GrLine(win, xgc, caret_x, caret_y, caret_x, caret_y + FH - 1);
	caret_on = on;
}

/* a row's cells: a blank (the margin, where the insertion point can be
 * before the first character), then the characters, tabs as spaces */
static int render(int a, int b, char *t)
{
	int n = 1, i, c;

	t[0] = ' ';
	for (i = a; i < b && n < MAXC + 1; i++) {
		c = at(i);
		if (c == '\n')
			break;
		if (c == '\t') {
			do
				t[n++] = ' ';
			while ((n - 1) % 8 && n < MAXC + 1);
		} else
			t[n++] = c < 32 || c == 127 ? '?' : c;
	}
	return n;
}

static void row_text(int x, int y, const char *t, int n, int inv)
{
	if (n <= 0)
		return;
	if (inv) {
		GrSetGCForeground(tgc, WHITE);
		GrSetGCBackground(tgc, BLACK);
	}
	GrText(win, tgc, x * FW, y, (void *)t, n, GR_TFASCII | GR_TFTOP);
	if (inv) {
		GrSetGCForeground(tgc, BLACK);
		GrSetGCBackground(tgc, WHITE);
	}
}

static void draw_row(int r)
{
	char t[MAXC + 2];
	int n = 0, c0 = 0, c1 = 0, a = starts[r], y = TY + r * FH, s0 = SEL0, s1 = SEL1;

	if (a >= 0) {
		int b = starts[r + 1] >= 0 ? starts[r + 1] : LEN;

		n = render(a, b, t);
		if (s0 != s1 && s0 < b && s1 > a) {
			c0 = 1 + col_of(a, s0 > a ? s0 : a);
			c1 = s1 >= b && starts[r + 1] >= 0 ? EDGE : 1 + col_of(a, s1 < b ? s1 : b);
			if (c0 > n)
				c0 = n;
			if (c1 != EDGE && c1 > n)
				c1 = n;
			if (c0 == c1)
				c0 = c1 = 0;
		}
	}
	if (shown[r].valid && shown[r].n == n && shown[r].c0 == c0 && shown[r].c1 == c1 &&
	    !memcmp(shown[r].t, t, n))
		return;
	/*
	 * No selection, now or before: draw from the first character that
	 * differs (typing at the end of a line changes one or two), and
	 * white only where the old text went further.
	 */
	if (shown[r].valid && !c0 && !c1 && !shown[r].c0 && !shown[r].c1) {
		int k = 0, m = shown[r].n < n ? shown[r].n : n;

		while (k < m && shown[r].t[k] == t[k])
			k++;
		row_text(k, y, t + k, n - k, 0);
		if (shown[r].n > n) {
			fg(WHITE);
			GrFillRect(win, gc, n * FW, y, (shown[r].n - n) * FW, FH);
			fg(BLACK);
		}
		shown[r].n = n;
		memcpy(shown[r].t + k, t + k, n - k);
		return;
	}
	if (c0 == c1) {
		row_text(0, y, t, n, 0);
	} else {
		int e = c1 < n ? c1 : n;

		row_text(0, y, t, c0, 0);
		row_text(c0, y, t + c0, e - c0, 1);
		if (c1 < n)
			row_text(c1, y, t + c1, n - c1, 0);
	}
	fg(c1 == EDGE ? BLACK : WHITE);
	GrFillRect(win, gc, n * FW, y, tw - n * FW, FH);
	fg(BLACK);
	shown[r].valid = 1;
	shown[r].n = n;
	shown[r].c0 = c0;
	shown[r].c1 = c1;
	memcpy(shown[r].t, t, n);
}

/* what's on the screen moved k rows down (k < 0: up) */
static void shift_rows(int k)
{
	int m = k > 0 ? k : -k, r;

	if (k > 0) {
		GrCopyArea(win, gc, 0, TY + m * FH, tw, (rows - m) * FH, win, 0, TY, MWROP_COPY);
		memmove(&shown[m], &shown[0], (rows - m) * sizeof(shown[0]));
		for (r = 0; r < m; r++)
			shown[r].valid = 0;
	} else {
		GrCopyArea(win, gc, 0, TY, tw, (rows - m) * FH, win, 0, TY + m * FH, MWROP_COPY);
		memmove(&shown[0], &shown[m], (rows - m) * sizeof(shown[0]));
		for (r = rows - m; r < rows; r++)
			shown[r].valid = 0;
	}
}

/* ---------- the scroll bars ---------- */

static const GR_BITMAP up_arrow[9] = {
	0x0400, 0x0A00, 0x1100, 0x2080, 0x4040, 0xF1E0, 0x1100, 0x1100, 0x1F00
};
static const GR_BITMAP down_arrow[9] = {
	0x1F00, 0x1100, 0x1100, 0xF1E0, 0x4040, 0x2080, 0x1100, 0x0A00, 0x0400
};

/* where the thumb is in a bar of h from y: pos of 0..range (-1: none) */
static int thumb_px(int y, int h, long pos, long range)
{
	int th = h - 2 * SBW;

	if (range <= 0 || th < SBW)
		return -1;
	if (pos > range)
		pos = range;
	return y + SBW + (int)((long)(th - SBW) * pos / range);
}

static void draw_vsb(GR_WINDOW_ID wid, int x, int y, int h, int thumb)
{
	fg(WHITE);
	GrFillRect(wid, gc, x + 1, y + 1, SBW - 2, h - 2);
	fg(BLACK);
	GrRect(wid, gc, x, y, SBW, h);
	GrLine(wid, gc, x, y + SBW - 1, x + SBW - 1, y + SBW - 1);
	GrLine(wid, gc, x, y + h - SBW, x + SBW - 1, y + h - SBW);
	GrBitmap(wid, gc, x + 3, y + 3, 11, 9, (GR_BITMAP *)up_arrow);
	GrBitmap(wid, gc, x + 3, y + h - SBW + 3, 11, 9, (GR_BITMAP *)down_arrow);
	if (thumb >= 0) {
		checker(wid, x + 1, y + SBW, SBW - 2, h - 2 * SBW, BLACK, 1);
		fg(WHITE);
		GrFillRect(wid, gc, x + 1, thumb, SBW - 2, SBW);
		fg(BLACK);
		GrRect(wid, gc, x, thumb, SBW, SBW);
	}
}

static int main_thumb(void)
{
	if (top == 0 && starts[rows] < 0)
		return -1;		/* all of it is in view */
	return thumb_px(MB - 1, wh - MB + 1, top, LEN);
}

static void draw_sb(int thumb)
{
	draw_vsb(win, tw, MB - 1, wh - MB + 1, thumb);
	thumb_drawn = thumb;
}

/* the screen made to show the text as it is now */
static void refresh(void)
{
	int r, k;

	caret(0);
	if (top > LEN)
		top = LEN;
	fix_top();
	layout();
	if (shown_top >= 0 && top != shown_top) {
		for (k = 1; k < rows && starts[k] != shown_top; k++)
			;
		if (k < rows)
			shift_rows(k);
		else {
			for (k = 1; k < rows && old_starts[k] != top; k++)
				;
			if (k < rows)
				shift_rows(-k);
		}
	}
	shown_top = top;
	memcpy(old_starts, starts, sizeof(starts));
	for (r = 0; r < rows; r++)
		draw_row(r);
	if ((k = main_thumb()) != thumb_drawn) {
		if (k >= 0 && thumb_drawn >= 0) {
			/* only the thumb moves: grey where it was, it where it is */
			checker(win, tw + 1, thumb_drawn, SBW - 2, SBW, BLACK, 1);
			fg(WHITE);
			GrFillRect(win, gc, tw + 1, k, SBW - 2, SBW);
			fg(BLACK);
			GrRect(win, gc, tw, k, SBW, SBW);
			thumb_drawn = k;
		} else
			draw_sb(k);
	}
	if (focused && cur == anchor)
		caret(1);
}

/* the insertion point (or the moving end of the selection) brought into view */
static void ensure_visible(void)
{
	int L, r;

	if (top > LEN)
		top = LEN;
	fix_top();
	layout();
	if (row_of(cur) >= 0)
		return;
	L = line_start_of(cur);
	if (L < top)
		top = L;
	else {
		for (r = 0; r < rows - 1 && L > 0; r++)
			L = prev_line(L);
		top = L;
	}
	layout();
}

static void scroll_rows(int n)
{
	layout();
	while (n > 0 && starts[rows] >= 0) {
		memmove(starts, starts + 1, rows * sizeof(int));
		starts[rows] = after(starts[rows - 1]);
		n--;
	}
	while (n < 0 && starts[0] > 0) {
		memmove(starts + 1, starts, rows * sizeof(int));
		starts[0] = prev_line(starts[1]);
		n++;
	}
	top = starts[0];
	lay_top = -1;		/* (starts changed here, not by layout) */
	refresh();
}

/* ---------- the menu strip and menus ---------- */

static const char *const mtitles[2] = { "File", "Edit" };
static int mt_x[2], mt_w[2];

enum { F_NEW, F_OPEN, F_S1, F_SAVE, F_SAVEAS, F_S2, F_QUIT, F_N };
enum { E_UNDO, E_REDO, E_S1, E_CUT, E_COPY, E_PASTE, E_CLEAR, E_ALL, E_S2, E_FIND, E_AGAIN, E_N };
static const char *const file_items[F_N] = {
	"New", "Open...", "", "Save", "Save As...", "", "Quit"
};
static const char file_keys[F_N] = { 'N', 'O', 0, 'S', 0, 0, 'Q' };
static const char *const edit_items[E_N] = {
	"Undo", "Redo", "", "Cut", "Copy", "Paste", "Clear", "Select All", "",
	"Find...", "Find Again"
};
static const char edit_keys[E_N] = { 'Z', 'Y', 0, 'X', 'C', 'V', 0, 'A', 0, 'F', 'G' };

/* the Command key's cloverleaf */
static const GR_BITMAP cmd_glyph[9] = {
	0x6300, 0x9480, 0x9480, 0x7F00, 0x1400, 0x7F00, 0x9480, 0x9480, 0x6300
};

static void draw_strip(int inv)
{
	int t;

	fg(WHITE);
	GrFillRect(win, gc, 0, 0, ww, MB - 1);
	fg(BLACK);
	GrLine(win, gc, 0, MB - 1, ww - 1, MB - 1);
	for (t = 0; t < 2; t++) {
		if (t == inv) {
			GrFillRect(win, gc, mt_x[t], 0, mt_w[t], MB - 1);
			fg(WHITE);
		}
		stext(win, mt_x[t] + 8, (MB - 1 - sfh) / 2, mtitles[t], strlen(mtitles[t]));
		fg(BLACK);
	}
}

static int title_at(int x, int y)
{
	int t;

	if (y < 0 || y >= MB)
		return -1;
	for (t = 0; t < 2; t++)
		if (x >= mt_x[t] && x < mt_x[t] + mt_w[t])
			return t;
	return -1;
}

typedef struct {
	const char *const *lab;	/* "" a separator */
	const char *keys;	/* Command-keys, or NULL */
	char en[16];
	int n, x, y, w, h;
	GR_WINDOW_ID wid;
} Popup;

static int pitem_y(Popup *p, int i)
{
	int y = 2, k;

	for (k = 0; k < i; k++)
		y += p->lab[k][0] ? 16 : 8;
	return y;
}

static void draw_pitem(Popup *p, int i, int hot)
{
	int y = pitem_y(p, i);

	if (!p->lab[i][0]) {
		checker(p->wid, 1, y + 3, p->w - 4, 1, BLACK, 0);
		return;
	}
	fg(hot ? BLACK : WHITE);
	GrFillRect(p->wid, gc, 1, y, p->w - 4, 16);
	fg(hot ? WHITE : BLACK);
	stext(p->wid, 14, y + (16 - sfh) / 2, p->lab[i], strlen(p->lab[i]));
	if (p->keys && p->keys[i]) {
		GrBitmap(p->wid, gc, p->w - 32, y + 3, 9, 9, (GR_BITMAP *)cmd_glyph);
		stext(p->wid, p->w - 20, y + (16 - sfh) / 2, &p->keys[i], 1);
	}
	if (!p->en[i])
		checker(p->wid, 1, y, p->w - 4, 16, WHITE, 0);
	fg(BLACK);
}

static void draw_popup(Popup *p, int hot)
{
	int i, w = p->w, h = p->h;

	fg(WHITE);
	GrFillRect(p->wid, gc, 0, 0, w, h);
	fg(BLACK);
	GrRect(p->wid, gc, 0, 0, w - 2, h - 2);
	GrLine(p->wid, gc, w - 2, 2, w - 2, h - 1);	/* the shadow */
	GrLine(p->wid, gc, w - 1, 2, w - 1, h - 1);
	GrLine(p->wid, gc, 2, h - 2, w - 1, h - 2);
	GrLine(p->wid, gc, 2, h - 1, w - 1, h - 1);
	for (i = 0; i < p->n; i++)
		draw_pitem(p, i, i == hot);
}

static int popup_item(Popup *p, int rx, int ry)
{
	int i, y;

	rx -= p->x;
	ry -= p->y;
	if (rx < 1 || rx >= p->w - 3)
		return -1;
	for (i = 0; i < p->n; i++) {
		y = pitem_y(p, i);
		if (ry >= y && ry < y + (p->lab[i][0] ? 16 : 8))
			return p->lab[i][0] && p->en[i] ? i : -1;
	}
	return -1;
}

static void bg_event(GR_EVENT *ev);

/*
 * A menu at p->x, p->y on the screen, from a press (held: drag to an item
 * and let go) or a click (it stays: click an item, or elsewhere to close).
 * title >= 0: one of the strip's, ox, oy our window's place on the screen
 * (onto the other title: -2 - that title). Returns the item, or -1.
 * Under it a window over the whole screen takes the clicks (they'd be other
 * programs' else).
 */
static int run_popup(Popup *p, int title, int ox, int oy)
{
	GR_WINDOW_ID catcher;
	GR_EVENT ev;
	int i, w = 0, hot = -1, sticky = 0, ever = 0, res = -1, rx, ry, k, t;

	p->h = 6;
	for (i = 0; i < p->n; i++) {
		int tw2 = textw(p->lab[i], strlen(p->lab[i]));

		if (tw2 > w)
			w = tw2;
		p->h += p->lab[i][0] ? 16 : 8;
	}
	p->w = w + 30 + (p->keys ? 36 : 0);
	if (p->x + p->w > 512)
		p->x = 512 - p->w;
	if (p->y + p->h > 342)
		p->y = 342 - p->h;
	if (p->x < 0)
		p->x = 0;
	catcher = GrNewInputWindow(GR_ROOT_WINDOW_ID, 0, 0, 512, 342);
	GrSelectEvents(catcher, GR_EVENT_MASK_BUTTON_DOWN | GR_EVENT_MASK_BUTTON_UP |
		       GR_EVENT_MASK_MOUSE_POSITION);
	GrMapWindow(catcher);
	p->wid = GrNewWindowEx(GR_WM_PROPS_NODECORATE | GR_WM_PROPS_SAVEUNDER, "",
			       GR_ROOT_WINDOW_ID, p->x, p->y, p->w, p->h, WHITE);
	GrSelectEvents(p->wid, GR_EVENT_MASK_EXPOSURE | GR_EVENT_MASK_BUTTON_DOWN |
		       GR_EVENT_MASK_BUTTON_UP | GR_EVENT_MASK_MOUSE_POSITION);
	GrMapWindow(p->wid);
	for (;;) {
		GrGetNextEvent(&ev);
		switch (ev.type) {
		case GR_EVENT_TYPE_EXPOSURE:
			if (ev.exposure.wid == p->wid)
				draw_popup(p, hot);
			else
				bg_event(&ev);
			continue;
		case GR_EVENT_TYPE_MOUSE_POSITION:
			rx = ev.mouse.rootx;
			ry = ev.mouse.rooty;
			break;
		case GR_EVENT_TYPE_BUTTON_DOWN:
		case GR_EVENT_TYPE_BUTTON_UP:
			rx = ev.button.rootx;
			ry = ev.button.rooty;
			break;
		default:
			continue;
		}
		k = popup_item(p, rx, ry);
		if (title >= 0 && ev.type != GR_EVENT_TYPE_BUTTON_UP &&
		    (t = title_at(rx - ox, ry - oy)) >= 0 && t != title) {
			res = -2 - t;
			break;
		}
		if (k != hot) {
			if (hot >= 0)
				draw_pitem(p, hot, 0);
			hot = k;
			if (hot >= 0) {
				draw_pitem(p, hot, 1);
				ever = 1;
			}
		}
		if (ev.type == GR_EVENT_TYPE_BUTTON_UP) {
			if (hot >= 0) {
				res = hot;
				break;
			}
			if (!sticky && !ever) {
				sticky = 1;	/* a click: it stays open */
				continue;
			}
			break;
		}
		if (ev.type == GR_EVENT_TYPE_BUTTON_DOWN && sticky && k < 0)
			break;		/* a click elsewhere: closed */
	}
	GrDestroyWindow(p->wid);
	GrDestroyWindow(catcher);
	return res;
}

/* ---------- alerts and dialogs ---------- */

typedef struct {
	int x, y, w, h;
	const char *t;
	char def, en;
} Btn;

static void draw_btn(GR_WINDOW_ID wid, Btn *b, int down)
{
	int tl = strlen(b->t);

	fg(down ? BLACK : WHITE);
	GrFillRect(wid, gc, b->x + 1, b->y + 1, b->w - 2, b->h - 2);
	fg(BLACK);
	rrect(wid, b->x, b->y, b->w, b->h);
	if (b->def) {
		rrect(wid, b->x - 3, b->y - 3, b->w + 6, b->h + 6);
		rrect(wid, b->x - 4, b->y - 4, b->w + 8, b->h + 8);
	}
	fg(down ? WHITE : BLACK);
	stext(wid, b->x + (b->w - textw(b->t, tl)) / 2, b->y + (b->h - sfh) / 2, b->t, tl);
	if (!b->en)
		checker(wid, b->x + 1, b->y + 1, b->w - 2, b->h - 2, WHITE, 0);
	fg(BLACK);
}

static int in_btn(Btn *b, int x, int y)
{
	return b->en && x >= b->x && x < b->x + b->w && y >= b->y && y < b->y + b->h;
}

/* a press on a button: lit while the pointer's on it; 1 if let go there */
static int track_btn(GR_WINDOW_ID wid, Btn *b)
{
	GR_EVENT ev;
	int in = 1, now;

	draw_btn(wid, b, 1);
	for (;;) {
		GrGetNextEvent(&ev);
		if (ev.type == GR_EVENT_TYPE_EXPOSURE) {
			bg_event(&ev);
			continue;
		}
		if (ev.type == GR_EVENT_TYPE_MOUSE_POSITION) {
			now = ev.mouse.wid == wid && in_btn(b, ev.mouse.x, ev.mouse.y);
			if (now != in)
				draw_btn(wid, b, in = now);
		} else if (ev.type == GR_EVENT_TYPE_BUTTON_UP)
			break;
	}
	draw_btn(wid, b, 0);
	return in;
}

static GR_WINDOW_ID new_dialog(const char *title, int w, int h)
{
	GR_WINDOW_ID d;

	d = GrNewWindowEx(GR_WM_PROPS_APPWINDOW | GR_WM_PROPS_NORESIZE | GR_WM_PROPS_NOMOVE |
			  GR_WM_PROPS_NOAUTOMOVE, (char *)title, GR_ROOT_WINDOW_ID,
			  (512 - w - 2) / 2, (342 - h - 22) / 2, w, h, WHITE);
	GrSelectEvents(d, GR_EVENT_MASK_EXPOSURE | GR_EVENT_MASK_BUTTON_DOWN |
		       GR_EVENT_MASK_BUTTON_UP | GR_EVENT_MASK_MOUSE_POSITION |
		       GR_EVENT_MASK_KEY_DOWN | GR_EVENT_MASK_CLOSE_REQ);
	GrMapWindow(d);
	GrSetFocus(d);
	return d;
}

static void end_dialog(GR_WINDOW_ID d)
{
	GrDestroyWindow(d);
	GrSetFocus(win);
}

/*
 * A message and buttons: b[0] the default, rightmost (Return), then b[1]
 * to its left, b[2] at the left (Mac style: Save, Cancel, Don't Save).
 * Command-` (Escape) or the close box: `cancel`. Returns the one chosen.
 */
static int alert(const char *msg, const char *b0, const char *b1, const char *b2, int cancel)
{
	const char *bt[3] = { b0, b1, b2 }, *q;
	Btn b[3];
	int W = 300, H, lines = 0, nb = 0, i, chosen = -1, x;
	GR_WINDOW_ID d;
	GR_EVENT ev;

	for (q = msg; *q; lines++) {
		const char *e = strchr(q, '\n');
		int n = e ? e - q : (int)strlen(q);

		if (textw(q, n) + 32 > W)
			W = textw(q, n) + 32;
		q += n + (e != NULL);
	}
	if (W > 490)
		W = 490;
	H = 16 + lines * (sfh + 2) + 48;
	x = W - 16;
	for (i = 0; i < 3 && bt[i]; i++, nb++) {
		b[i].t = bt[i];
		b[i].w = textw(bt[i], strlen(bt[i])) + 24;
		if (b[i].w < 70)
			b[i].w = 70;
		b[i].h = 20;
		b[i].y = H - 32;
		b[i].def = i == 0;
		b[i].en = 1;
		if (i == 2)
			b[i].x = 16;
		else {
			x -= b[i].w;
			b[i].x = x;
			x -= 14;
		}
	}
	d = new_dialog("", W, H);
	while (chosen < 0) {
		GrGetNextEvent(&ev);
		switch (ev.type) {
		case GR_EVENT_TYPE_EXPOSURE:
			if (ev.exposure.wid == d) {
				int y = 14;

				for (q = msg; *q; y += sfh + 2) {
					const char *e = strchr(q, '\n');
					int n = e ? e - q : (int)strlen(q);

					stext(d, 16, y, q, n);
					q += n + (e != NULL);
				}
				for (i = 0; i < nb; i++)
					draw_btn(d, &b[i], 0);
			} else
				bg_event(&ev);
			break;
		case GR_EVENT_TYPE_BUTTON_DOWN:
			if (ev.button.wid == d)
				for (i = 0; i < nb; i++)
					if (in_btn(&b[i], ev.button.x, ev.button.y) && track_btn(d, &b[i]))
						chosen = i;
			break;
		case GR_EVENT_TYPE_KEY_DOWN:
			if (ev.keystroke.ch == '\r' || ev.keystroke.ch == '\n')
				chosen = 0;
			else if (ev.keystroke.ch == 27 || ev.keystroke.ch == '.')
				chosen = cancel;
			else if (ev.keystroke.ch == 4 && nb == 3)	/* Command-D: Don't Save */
				chosen = 2;
			break;
		case GR_EVENT_TYPE_CLOSE_REQ:
			if (ev.general.wid == d)
				chosen = cancel;
			break;
		}
	}
	end_dialog(d);
	return chosen;
}

static void note_msg(const char *msg)
{
	alert(msg, "OK", NULL, NULL, 0);
}

static void no_memory(void)
{
	note_msg("There isn't enough memory for that.\n"
		 "Close a window or quit a program, then try again.");
}

/* a one-line text field */
typedef struct {
	int x, y, w, max;
	char s[64];
	int all;		/* all of it selected: typing replaces it */
} Field;

static void draw_field(GR_WINDOW_ID d, Field *f)
{
	const char *s = f->s;
	int n = strlen(s), tx = f->x + 4, ty = f->y + (20 - sfh) / 2, w;

	while (n && textw(s, n) > f->w - 10) {	/* the end, if it's long */
		s++;
		n--;
	}
	w = textw(s, n);
	fg(WHITE);
	GrFillRect(d, gc, f->x + 1, f->y + 1, f->w - 2, 18);
	fg(BLACK);
	GrRect(d, gc, f->x, f->y, f->w, 20);
	if (f->all && n) {
		GrFillRect(d, gc, tx, ty, w, sfh);
		fg(WHITE);
		stext(d, tx, ty, s, n);
		fg(BLACK);
	} else {
		stext(d, tx, ty, s, n);
		GrLine(d, gc, tx + w, ty, tx + w, ty + sfh - 1);
	}
}

/* a key for the field: 1 if it took it */
static int field_key(Field *f, int ch)
{
	int n = strlen(f->s);

	if (ch == 8 || ch == 127) {
		if (f->all)
			n = 0;
		else if (n)
			n--;
	} else if ((ch >= 32 && ch < 127) || (ch >= 160 && ch < 256)) {
		if (f->all)
			n = 0;
		if (n < f->max)
			f->s[n++] = ch;
	} else
		return 0;
	f->s[n] = 0;
	f->all = 0;
	return 1;
}

/* a line of text asked for (Find): 1 if given */
static int ask_text(const char *title, const char *prompt, const char *ok, char *s, int max)
{
	int W = 320, H = 100, done = -1;
	Btn b[2] = { { W - 16 - 76, H - 32, 76, 20, ok, 1, 1 },
		     { W - 16 - 76 - 14 - 76, H - 32, 76, 20, "Cancel", 0, 1 } };
	Field f;
	GR_WINDOW_ID d;
	GR_EVENT ev;

	memset(&f, 0, sizeof(f));
	f.x = 16;
	f.y = 34;
	f.w = W - 32;
	f.max = max < 63 ? max : 63;
	snprintf(f.s, sizeof(f.s), "%s", s);
	f.all = 1;
	d = new_dialog(title, W, H);
	while (done < 0) {
		GrGetNextEvent(&ev);
		switch (ev.type) {
		case GR_EVENT_TYPE_EXPOSURE:
			if (ev.exposure.wid == d) {
				stext(d, 16, 12, prompt, strlen(prompt));
				draw_field(d, &f);
				draw_btn(d, &b[0], 0);
				draw_btn(d, &b[1], 0);
			} else
				bg_event(&ev);
			break;
		case GR_EVENT_TYPE_BUTTON_DOWN:
			if (ev.button.wid != d)
				break;
			if (in_btn(&b[0], ev.button.x, ev.button.y) && track_btn(d, &b[0]))
				done = 1;
			else if (in_btn(&b[1], ev.button.x, ev.button.y) && track_btn(d, &b[1]))
				done = 0;
			break;
		case GR_EVENT_TYPE_KEY_DOWN:
			if (ev.keystroke.ch == '\r' || ev.keystroke.ch == '\n')
				done = f.s[0] != 0;
			else if (ev.keystroke.ch == 27)
				done = 0;
			else if (field_key(&f, ev.keystroke.ch))
				draw_field(d, &f);
			break;
		case GR_EVENT_TYPE_CLOSE_REQ:
			if (ev.general.wid == d)
				done = 0;
			break;
		}
	}
	end_dialog(d);
	if (done)
		snprintf(s, max + 1, "%s", f.s);
	return done;
}

/* ---------- the file manager, for floppies ---------- */

static int ans_fd = -1;

/*
 * Ask the file manager (see the top): 0 done, else req_why says why not.
 * It answers on our FIFO; a floppy can take a while.
 */
static int ask(char c, int drive, const char *path)
{
	char line[300], r[200];
	int fd, n, got = 0;

	if (ans_fd < 0) {
		unlink(ans_path);
		if (mkfifo(ans_path, 0600) == 0)
			ans_fd = open(ans_path, O_RDWR | O_NONBLOCK);
	}
	fd = open(REQ_FIFO, O_WRONLY | O_NONBLOCK);
	if (fd < 0 || ans_fd < 0) {
		if (fd >= 0)
			close(fd);
		snprintf(req_why, sizeof(req_why),
			 "Floppies can be used only with the desktop running.");
		return 1;
	}
	while (read(ans_fd, r, sizeof(r)) > 0)	/* (an old, late answer) */
		;
	if (path)
		n = snprintf(line, sizeof(line), "%c\t%d\t%d\t%s\n", c, (int)getpid(), drive, path);
	else
		n = snprintf(line, sizeof(line), "%c\t%d\n", c, (int)getpid());
	write(fd, line, n);
	close(fd);
	if (c == 'R' || c == 'C')
		return 0;
	for (;;) {
		fd_set s;
		struct timeval tv = { 120, 0 };

		FD_ZERO(&s);
		FD_SET(ans_fd, &s);
		if (select(ans_fd + 1, &s, NULL, NULL, &tv) <= 0) {
			snprintf(req_why, sizeof(req_why), "The file manager didn't answer.");
			return 1;
		}
		n = read(ans_fd, r + got, sizeof(r) - 1 - got);
		if (n > 0)
			got += n;
		r[got] = 0;
		if (strchr(r, '\n') || got >= (int)sizeof(r) - 1)
			break;
	}
	if (strchr(r, '\n'))
		*strchr(r, '\n') = 0;
	if (r[0] == '0')
		return 0;
	snprintf(req_why, sizeof(req_why), "%s", r + 1);
	{	/* its line breaks are "\n" written out */
		char *p;

		while ((p = strstr(req_why, "\\n"))) {
			*p = '\n';
			memmove(p + 1, p + 2, strlen(p + 2) + 1);
		}
	}
	return 1;
}

/* ---------- reading and saving ---------- */

static void remember_dir(int drive, const char *path);

static const char *base_name(void)
{
	const char *p, *q;

	if (!doc_path[0])
		return "Untitled";
	p = strrchr(doc_path, doc_drive < 0 ? '/' : ':');
	q = p ? p + 1 : doc_path;
	return *q ? q : doc_path;
}

static void set_title(void)
{
	GrSetWindowTitle(win, (char *)base_name());
}

/* the document: the file at path (a Unix one), whole */
static int load_file(const char *path, const char *name)
{
	int fd = open(path, O_RDONLY), n = 0, got, size, nc;
	struct stat st;
	char *nb, msg[200];

	if (fd < 0 || fstat(fd, &st) < 0 || !S_ISREG(st.st_mode)) {
		snprintf(msg, sizeof(msg), "\"%s\" couldn't be opened:\n%s.", name,
			 fd < 0 ? strerror(errno) : "it isn't a file");
		if (fd >= 0)
			close(fd);
		note_msg(msg);
		return 0;
	}
	size = st.st_size;
	nc = size + 1024;
	if (!(nb = malloc(nc))) {
		close(fd);
		snprintf(msg, sizeof(msg), "There isn't enough memory to open \"%s\"\n"
			 "(%d KB). Close a window or quit a program,\nthen try again.",
			 name, (size + 1023) / 1024);
		note_msg(msg);
		return 0;
	}
	while (n < size && (got = read(fd, nb + n, size - n)) > 0)
		n += got;
	close(fd);
	free(buf);
	buf = nb;
	cap = nc;
	g0 = n;
	g1 = cap;
	text_gen++;
	cur = anchor = top = 0;
	forget_all();
	saved_at = 0;
	last_kind = C_NONE;
	return 1;
}

static int open_doc(int drive, const char *path)
{
	const char *name = strrchr(path, drive < 0 ? '/' : ':');
	int ok;

	name = name ? name + 1 : path;
	if (drive < 0)
		ok = load_file(path, name);
	else {
		if (ask('G', drive, path)) {
			note_msg(req_why);
			return 0;
		}
		ok = load_file(data_path, name);
		unlink(data_path);
	}
	if (ok) {
		doc_drive = drive;
		snprintf(doc_path, sizeof(doc_path), "%s", path);
		set_title();
		remember_dir(drive, path);
	}
	return ok;
}

static int save_to(int drive, const char *path)
{
	const char *f = drive < 0 ? path : data_path;
	int fd = open(f, O_WRONLY | O_CREAT | O_TRUNC, 0644), ok;
	char msg[200];

	ok = fd >= 0 && write_all(fd, buf, g0) == 0 && write_all(fd, buf + g1, cap - g1) == 0;
	if (fd >= 0 && close(fd) < 0)
		ok = 0;
	if (!ok) {
		int e = errno;

		if (fd >= 0 && drive < 0)
			unlink(f);	/* (not half a file) */
		if (e == EROFS)
			snprintf(msg, sizeof(msg), "The Nugget disk can't be changed:\n"
				 "save on the RAM disk or a floppy.");
		else if (e == ENOSPC)
			snprintf(msg, sizeof(msg), "The RAM disk is full.");
		else
			snprintf(msg, sizeof(msg), "It couldn't be saved:\n%s.", strerror(e));
		if (drive >= 0)
			unlink(data_path);
		note_msg(msg);
		return 0;
	}
	if (drive >= 0) {
		ok = ask('P', drive, path) == 0;
		unlink(data_path);
		if (!ok) {
			note_msg(req_why);
			return 0;
		}
	} else
		ask('R', 0, NULL);	/* the desktop's windows: redrawn */
	doc_drive = drive;
	if (path != doc_path)
		snprintf(doc_path, sizeof(doc_path), "%s", path);
	saved_at = curop;
	next_start = 1;
	set_title();
	remember_dir(drive, doc_path);
	return 1;
}

/* ---------- Open and Save As ---------- */

typedef struct {
	char name[32];
	int drive;		/* -1: under root */
	const char *root;
	int locked;
} DVol;

typedef struct {
	char name[32];
	char dir;
} Ent;

static DVol *dv;		/* [4] */
static int ndv, fd_vol;
static Ent *ents;
static int nents, lsel, ltop;
static int last_drive = -1;	/* where the last dialog was */
static char last_dir[256] = "/tmp";

#define NL	9		/* the list: rows, their height, where */
#define LH	15
#define LX	12
#define LY	34
#define LW	214
#define LHT	(NL * LH + 2)
#define RX	(LX + LW + 16)	/* the buttons' column */

static const GR_BITMAP folder_glyph[8] = {
	0x7000, 0x8FF0, 0x8010, 0x8010, 0x8010, 0x8010, 0x8010, 0xFFF0
};
static const GR_BITMAP doc_glyph[11] = {
	0xFC00, 0x8600, 0x8500, 0x8780, 0x8080, 0x8080, 0x8080, 0x8080, 0x8080, 0x8080, 0xFF80
};

/* the dialogs start where the document is */
static void remember_dir(int drive, const char *path)
{
	char *s;

	last_drive = drive;
	snprintf(last_dir, sizeof(last_dir), "%s", path);
	s = strrchr(last_dir, drive < 0 ? '/' : ':');
	if (!s)
		return;
	if (drive >= 0 && s == strchr(last_dir, ':'))
		s[1] = 0;		/* "Disk:" */
	else if (s == last_dir)
		s[1] = 0;		/* "/" */
	else
		*s = 0;
}

static void get_vols(int save)
{
	char *b, *l, *e;

	ndv = 0;
	strcpy(dv[0].name, "RAM Disk");
	dv[0].drive = -1;
	dv[0].root = "/tmp";
	dv[0].locked = 0;
	ndv = 1;
	if (ask('V', 0, NULL) == 0 && (b = slurp(data_path, NULL))) {
		for (l = b; ndv < 3 && (e = strchr(l, '\n')); l = e + 1) {
			*e = 0;
			if (strlen(l) < 5)
				continue;
			dv[ndv].drive = atoi(l);
			dv[ndv].locked = l[2] == '1';
			snprintf(dv[ndv].name, sizeof(dv[ndv].name), "%s", l + 4);
			dv[ndv].root = NULL;
			ndv++;
		}
		free(b);
	}
	unlink(data_path);
	if (!save) {
		strcpy(dv[ndv].name, "Nugget");
		dv[ndv].drive = -1;
		dv[ndv].root = "/";
		dv[ndv].locked = 1;
		ndv++;
	}
}

static int ent_cmp(const void *a, const void *b)
{
	return strcasecmp(((const Ent *)a)->name, ((const Ent *)b)->name);
}

static void add_ent(const char *name, int dir, int *capp)
{
	if (strlen(name) > 31)
		return;
	if (nents >= *capp) {
		Ent *n = realloc(ents, (*capp + 32) * sizeof(Ent));

		if (!n)
			return;
		ents = n;
		*capp += 32;
	}
	strcpy(ents[nents].name, name);
	ents[nents++].dir = dir;
}

static void load_ents(void)
{
	DVol *v = &dv[fd_vol];
	int capn = 0;

	free(ents);
	ents = NULL;
	nents = 0;
	lsel = -1;
	ltop = 0;
	if (v->drive < 0) {
		DIR *d = opendir(fd_path);
		struct dirent *de;
		char p[300];
		struct stat st;

		if (!d)
			return;
		while ((de = readdir(d))) {
			int dir = de->d_type == DT_DIR;

			if (de->d_name[0] == '.')
				continue;
			if (de->d_type == DT_UNKNOWN || de->d_type == DT_LNK) {
				snprintf(p, sizeof(p), "%s/%s", strcmp(fd_path, "/") ? fd_path : "",
					 de->d_name);
				dir = stat(p, &st) == 0 && S_ISDIR(st.st_mode);
			}
			add_ent(de->d_name, dir, &capn);
		}
		closedir(d);
	} else {
		char *b, *l, *e;

		if (ask('L', v->drive, fd_path) == 0 && (b = slurp(data_path, NULL))) {
			for (l = b; (e = strchr(l, '\n')); l = e + 1) {
				*e = 0;
				if (l[0] && l[1] == '\t')
					add_ent(l + 2, l[0] == 'D', &capn);
			}
			free(b);
		}
		unlink(data_path);
	}
	if (nents)
		qsort(ents, nents, sizeof(Ent), ent_cmp);
}

static void set_vol(int i)
{
	fd_vol = i;
	if (dv[i].drive < 0)
		snprintf(fd_path, sizeof(fd_path), "%s", dv[i].root);
	else
		snprintf(fd_path, sizeof(fd_path), "%s:", dv[i].name);
	load_ents();
}

/* the folder's name, as shown */
static const char *dir_name(const char *p)
{
	DVol *v = &dv[fd_vol];

	if (v->drive < 0)
		return !strcmp(p, v->root) ? v->name : strrchr(p, '/') + 1;
	return p[strlen(p) - 1] == ':' ? v->name : strrchr(p, ':') + 1;
}

/* p up a folder: 0 if it's the disk's top */
static int dir_up(char *p)
{
	DVol *v = &dv[fd_vol];
	char *s;

	if (v->drive < 0) {
		if (!strcmp(p, v->root))
			return 0;
		s = strrchr(p, '/');
		if (s == p)
			s[1] = 0;
		else
			*s = 0;
		if (strlen(p) < strlen(v->root))
			strcpy(p, v->root);
		return 1;
	}
	if (p[strlen(p) - 1] == ':')
		return 0;
	s = strrchr(p, ':');
	if (s == strchr(p, ':'))
		s[1] = 0;
	else
		*s = 0;
	return 1;
}

static void join(char *out, size_t n, const char *dir, const char *name)
{
	if (dv[fd_vol].drive < 0)
		snprintf(out, n, "%s%s%s", dir, strcmp(dir, "/") ? "/" : "", name);
	else
		snprintf(out, n, "%s%s%s", dir, dir[strlen(dir) - 1] == ':' ? "" : ":", name);
}

static void draw_folder_box(GR_WINDOW_ID d)
{
	const char *n = dir_name(fd_path);
	int l = strlen(n);
	static const GR_BITMAP tri[4] = { 0xFE00, 0x7C00, 0x3800, 0x1000 };

	while (l > 1 && textw(n, l) > LW - 40)
		l--;
	fg(WHITE);
	GrFillRect(d, gc, LX + 1, 9, LW - 2, 18);
	fg(BLACK);
	GrRect(d, gc, LX, 8, LW, 20);
	GrLine(d, gc, LX + 2, 28, LX + LW - 1, 28);	/* a shadow: it pops up */
	GrLine(d, gc, LX + LW, 10, LX + LW, 28);
	GrBitmap(d, gc, LX + 6, 11, 12, 8, (GR_BITMAP *)folder_glyph);
	stext(d, LX + 24, 8 + (20 - sfh) / 2, n, l);
	GrBitmap(d, gc, LX + LW - 16, 16, 7, 4, (GR_BITMAP *)tri);
}

static void draw_list(GR_WINDOW_ID d, int save)
{
	int r, i, y, l;

	GrRect(d, gc, LX, LY, LW - SBW + 1, LHT);
	for (r = 0; r < NL; r++) {
		i = ltop + r;
		y = LY + 1 + r * LH;
		fg(i == lsel && i < nents ? BLACK : WHITE);
		GrFillRect(d, gc, LX + 1, y, LW - SBW - 1, LH);
		if (i >= nents)
			continue;
		fg(i == lsel ? WHITE : BLACK);
		if (ents[i].dir)
			GrBitmap(d, gc, LX + 5, y + 3, 12, 8, (GR_BITMAP *)folder_glyph);
		else
			GrBitmap(d, gc, LX + 6, y + 2, 9, 11, (GR_BITMAP *)doc_glyph);
		l = strlen(ents[i].name);
		while (l > 1 && textw(ents[i].name, l) > LW - SBW - 28)
			l--;
		stext(d, LX + 22, y + (LH - sfh) / 2, ents[i].name, l);
		if (save && !ents[i].dir)	/* files: shown, not chosen */
			checker(d, LX + 1, y, LW - SBW - 1, LH, WHITE, 0);
	}
	fg(BLACK);
	draw_vsb(d, LX + LW - SBW, LY, LHT,
		 thumb_px(LY, LHT, ltop, nents > NL ? nents - NL : 0));
}

static void draw_vol_name(GR_WINDOW_ID d)
{
	const char *n = dv[fd_vol].name;
	int l = strlen(n);

	while (l > 1 && textw(n, l) > 96)
		l--;
	fg(WHITE);
	GrFillRect(d, gc, RX, LY, 100, sfh + 2);
	fg(BLACK);
	stext(d, RX, LY, n, l);
}

/* the selection moved in the list: in view */
static void list_show(void)
{
	if (lsel >= 0 && lsel < ltop)
		ltop = lsel;
	if (lsel >= ltop + NL)
		ltop = lsel - NL + 1;
}

/*
 * Open (save 0) or Save As (save 1: name given, default defname): where
 * the file is, in *drive and path. 1 if chosen.
 */
static int file_dialog(int save, int *drive, char *path, size_t pn, const char *defname)
{
	int W = RX + 100 + 12, H = save ? 226 : 186, done = -1, i, by = LY + LHT - 20;
	Btn b[3] = {
		{ RX, by, 96, 20, save ? "Save" : "Open", 1, 1 },
		{ RX, by - 34, 96, 20, "Cancel", 0, 1 },
		{ RX, LY + 22, 96, 20, "Drive", 0, 1 },
	};
	Field f;
	GR_WINDOW_ID d;
	GR_EVENT ev;
	long last_click = -1000;
	int last_i = -1;

	memset(&f, 0, sizeof(f));
	f.x = LX;
	f.y = LY + LHT + 26;
	f.w = LW;
	f.max = 31;
	snprintf(f.s, sizeof(f.s), "%s", defname ? defname : "");
	f.all = 1;

	get_vols(save);
	fd_vol = -1;		/* where the last one was, if that's here */
	for (i = 0; i < ndv && fd_vol < 0; i++) {
		DVol *v = &dv[i];
		size_t l = strlen(v->name);

		if (v->drive != last_drive)
			continue;
		if (v->drive >= 0) {
			if (!strncmp(last_dir, v->name, l) && last_dir[l] == ':')
				fd_vol = i;
		} else if (!strcmp(v->root, "/tmp")) {
			if (!strncmp(last_dir, "/tmp", 4) && (last_dir[4] == '/' || !last_dir[4]))
				fd_vol = i;
		} else
			fd_vol = i;	/* the Nugget disk: anywhere else */
	}
	if (fd_vol >= 0) {
		snprintf(fd_path, sizeof(fd_path), "%s", last_dir);
		if (dv[fd_vol].drive < 0 && access(fd_path, F_OK))
			set_vol(fd_vol);
		else
			load_ents();
	} else
		set_vol(0);
	b[2].en = ndv > 1;
	b[0].en = save ? f.s[0] != 0 : 0;

	d = new_dialog(save ? "Save As" : "Open", W, H);
	while (done < 0) {
		int x, y, act = 0;

		GrGetNextEvent(&ev);
		switch (ev.type) {
		case GR_EVENT_TYPE_EXPOSURE:
			if (ev.exposure.wid != d) {
				bg_event(&ev);
				break;
			}
			draw_folder_box(d);
			draw_list(d, save);
			draw_vol_name(d);
			for (i = 0; i < 3; i++)
				draw_btn(d, &b[i], 0);
			if (save) {
				stext(d, LX, f.y - sfh - 4, "Save as:", 8);
				draw_field(d, &f);
			}
			break;
		case GR_EVENT_TYPE_CLOSE_REQ:
			if (ev.general.wid == d)
				done = 0;
			break;
		case GR_EVENT_TYPE_BUTTON_DOWN:
			if (ev.button.wid != d)
				break;
			x = ev.button.x;
			y = ev.button.y;
			if (y >= 8 && y < 28 && x >= LX && x < LX + LW) {
				/* the folder box: up to an enclosing folder */
				const char *lp[8];
				char p[256];
				Popup pp;
				int n = 0, k;

				snprintf(p, sizeof(p), "%s", fd_path);
				do {
					snprintf(fd_labs[n], 32, "%s", dir_name(p));
					lp[n] = fd_labs[n];
					n++;
				} while (n < 8 && dir_up(p));
				memset(&pp, 0, sizeof(pp));
				pp.lab = lp;
				pp.n = n;
				memset(pp.en, 1, sizeof(pp.en));
				pp.x = ev.button.rootx - x + LX;
				pp.y = ev.button.rooty - y + 28;
				k = run_popup(&pp, -1, 0, 0);
				if (k > 0) {
					while (k--)
						dir_up(fd_path);
					load_ents();
					draw_folder_box(d);
					draw_list(d, save);
				}
			} else if (x >= LX && x < LX + LW - SBW && y > LY && y < LY + LHT - 1) {
				i = ltop + (y - LY - 1) / LH;
				if (i >= nents || (save && !ents[i].dir))
					break;
				if (i == last_i && (long)ev.button.time - last_click < 500)
					act = 1;	/* a double-click */
				last_click = ev.button.time;
				last_i = i;
				lsel = i;
				draw_list(d, save);
				if (!save && !b[0].en) {
					b[0].en = 1;
					draw_btn(d, &b[0], 0);
				}
			} else if (x >= LX + LW - SBW && x < LX + LW && y >= LY && y < LY + LHT) {
				int maxtop = nents > NL ? nents - NL : 0;

				if (y < LY + SBW)
					ltop--;
				else if (y >= LY + LHT - SBW)
					ltop++;
				else if (y < thumb_px(LY, LHT, ltop, maxtop))
					ltop -= NL - 1;
				else
					ltop += NL - 1;
				if (ltop > maxtop)
					ltop = maxtop;
				if (ltop < 0)
					ltop = 0;
				draw_list(d, save);
			} else {
				for (i = 0; i < 3; i++)
					if (in_btn(&b[i], x, y) && track_btn(d, &b[i]))
						break;
				if (i == 0)
					act = 1;
				else if (i == 1)
					done = 0;
				else if (i == 2) {
					set_vol((fd_vol + 1) % ndv);
					draw_folder_box(d);
					draw_list(d, save);
					draw_vol_name(d);
					if (!save) {
						b[0].en = 0;
						draw_btn(d, &b[0], 0);
					}
				}
			}
			break;
		case GR_EVENT_TYPE_KEY_DOWN: {
			int ch = ev.keystroke.ch;

			if (ch == '\r' || ch == '\n') {
				if (b[0].en)
					act = 1;
			} else if (ch == 27) {
				done = 0;
			} else if (ch == MWKEY_UP || ch == MWKEY_DOWN) {
				int k = lsel, step = ch == MWKEY_UP ? -1 : 1;

				do
					k += step;
				while (k >= 0 && k < nents && save && !ents[k].dir);
				if (k >= 0 && k < nents) {
					lsel = k;
					list_show();
					draw_list(d, save);
					if (!save && !b[0].en) {
						b[0].en = 1;
						draw_btn(d, &b[0], 0);
					}
				}
			} else if (save) {
				if (field_key(&f, ch)) {
					draw_field(d, &f);
					if (b[0].en != (f.s[0] != 0)) {
						b[0].en = f.s[0] != 0;
						draw_btn(d, &b[0], 0);
					}
				}
			} else if (ch > ' ' && ch < 127) {
				/* a letter: the first name from it on */
				for (i = 0; i < nents && tolower((unsigned char)ents[i].name[0]) < tolower(ch); i++)
					;
				if (i < nents) {
					lsel = i;
					list_show();
					draw_list(d, save);
					if (!b[0].en) {
						b[0].en = 1;
						draw_btn(d, &b[0], 0);
					}
				}
			}
			break;
		}
		}
		if (!act)
			continue;
		/* Open, Save, or a double-click */
		if (save && (lsel < 0 || ev.type != GR_EVENT_TYPE_BUTTON_DOWN ||
			     ev.button.x >= LX + LW)) {
			/* Save: the name in the field, here */
			const char *bad = dv[fd_vol].drive < 0 ? "/" : ":";
			char msg[160];

			if (!f.s[0])
				continue;
			if (strpbrk(f.s, bad)) {
				snprintf(msg, sizeof(msg), "A name can't have \"%s\" in it.", bad);
				note_msg(msg);
				continue;
			}
			if (dv[fd_vol].locked) {
				snprintf(msg, sizeof(msg), "The disk \"%s\" is locked.", dv[fd_vol].name);
				note_msg(msg);
				continue;
			}
			for (i = 0; i < nents; i++)
				if (dv[fd_vol].drive < 0 ? !strcmp(ents[i].name, f.s) :
				    !strcasecmp(ents[i].name, f.s))
					break;
			if (i < nents && ents[i].dir) {
				note_msg("There's a folder with that name here.");
				continue;
			}
			if (i < nents) {
				snprintf(msg, sizeof(msg), "Replace the file \"%s\"?", f.s);
				if (alert(msg, "Replace", "Cancel", NULL, 1) != 0)
					continue;
			}
			join(path, pn, fd_path, f.s);
			done = 1;
			continue;
		}
		if (lsel < 0 || lsel >= nents)
			continue;
		if (ents[lsel].dir) {
			char p[256];

			join(p, sizeof(p), fd_path, ents[lsel].name);
			snprintf(fd_path, sizeof(fd_path), "%s", p);
			load_ents();
			draw_folder_box(d);
			draw_list(d, save);
			if (!save) {
				b[0].en = 0;
				draw_btn(d, &b[0], 0);
			}
			continue;
		}
		join(path, pn, fd_path, ents[lsel].name);
		done = 1;
	}
	end_dialog(d);
	if (done) {
		*drive = dv[fd_vol].drive;
		last_drive = *drive;
		snprintf(last_dir, sizeof(last_dir), "%s", fd_path);
	}
	free(ents);
	ents = NULL;
	nents = 0;
	return done;
}

/* ---------- commands ---------- */


static int save_as(void)
{
	char path[256];
	int drive;

	if (!file_dialog(1, &drive, path, sizeof(path), doc_path[0] ? base_name() : "Untitled"))
		return 0;
	return save_to(drive, path);
}

static int save(void)
{
	if (!doc_path[0])
		return save_as();
	return save_to(doc_drive, doc_path);
}

/* changes not saved: may they go? (Save, Don't Save, or Cancel) */
static int may_close(void)
{
	char msg[160];

	if (!DIRTY)
		return 1;
	snprintf(msg, sizeof(msg), "Save changes to \"%s\" before closing?", base_name());
	switch (alert(msg, "Save", "Cancel", "Don't Save", 1)) {
	case 0:
		return save();
	case 2:
		return 1;
	}
	return 0;
}

static void new_doc(void)
{
	free(buf);
	buf = malloc(cap = 1024);
	g0 = 0;
	g1 = cap;
	text_gen++;
	cur = anchor = top = 0;
	forget_all();
	saved_at = 0;
	last_kind = C_NONE;
	doc_drive = -1;
	doc_path[0] = 0;
	set_title();
}

static void quit(void)
{
	if (ans_fd >= 0)
		unlink(ans_path);
	unlink(data_path);
	GrClose();
	exit(0);
}

static void copy_sel(void)
{
	int fd = open(CLIP, O_WRONLY | O_CREAT | O_TRUNC, 0644), s0 = SEL0, s1 = SEL1, ok;

	gap_to(s1);		/* (so the selection is in one piece) */
	ok = fd >= 0 && write_all(fd, buf + s0, s1 - s0) == 0;
	if (fd >= 0 && close(fd) < 0)
		ok = 0;
	if (!ok) {
		unlink(CLIP);
		note_msg("It couldn't be copied: the RAM disk is full.");
	}
}

/* the selection replaced by s (typed or pasted) */
static void put_text(const char *s, int n, int kind)
{
	int s0 = SEL0, s1 = SEL1;

	if (kind != C_TYPE || last_kind != C_TYPE || s0 != s1)
		next_start = 1;
	if (s0 != s1)
		doc_del(s0, s1 - s0, C_NONE);
	cur = anchor = s0;
	if (doc_ins(s0, s, n, kind))
		cur = anchor = s0 + n;
	last_kind = kind;
}

static void delete_sel(void)
{
	if (cur == anchor)
		return;
	next_start = 1;
	doc_del(SEL0, SEL1 - SEL0, C_NONE);
	cur = anchor = SEL0;
	last_kind = C_NONE;
}

static int find_from(int from)
{
	int n = strlen(find_s), len = LEN, i, j;

	for (i = from; i + n <= len; i++) {
		for (j = 0; j < n && tolower(at(i + j)) == tolower((unsigned char)find_s[j]); j++)
			;
		if (j == n)
			return i;
	}
	return -1;
}

static void find_again(void)
{
	int p;

	if (!find_s[0])
		return;
	if ((p = find_from(SEL1)) < 0 && (p = find_from(0)) < 0) {
		GrBell();
		return;
	}
	anchor = p;
	cur = p + strlen(find_s);
	last_kind = C_NONE;
}

static int clip_size(void)
{
	struct stat st;

	return stat(CLIP, &st) == 0 ? (int)st.st_size : 0;
}

static void do_cmd(int menu, int item)
{
	if (menu == 0) {
		switch (item) {
		case F_NEW:
			if (may_close())
				new_doc();
			break;
		case F_OPEN: {
			char path[256];
			int drive;

			if (may_close() && file_dialog(0, &drive, path, sizeof(path), NULL))
				open_doc(drive, path);
			break;
		}
		case F_SAVE:
			save();
			break;
		case F_SAVEAS:
			save_as();
			break;
		case F_QUIT:
			if (may_close())
				quit();
			break;
		}
	} else {
		switch (item) {
		case E_UNDO:
			undo();
			break;
		case E_REDO:
			redo();
			break;
		case E_CUT:
			copy_sel();
			delete_sel();
			break;
		case E_COPY:
			copy_sel();
			break;
		case E_PASTE: {
			int n;
			char *s = slurp(CLIP, &n);

			if (s) {
				put_text(s, n, C_NONE);
				free(s);
			} else if (clip_size())
				no_memory();
			break;
		}
		case E_CLEAR:
			delete_sel();
			break;
		case E_ALL:
			anchor = 0;
			cur = LEN;
			last_kind = C_NONE;
			refresh();
			return;
		case E_FIND:
			if (!ask_text("Find", "Find what:", "Find", find_s, sizeof(find_s) - 1))
				return;
			find_again();
			break;
		case E_AGAIN:
			find_again();
			break;
		}
	}
	ensure_visible();
	refresh();
}

static void menu_strip(GR_EVENT_BUTTON *b)
{
	int t = title_at(b->x, b->y), r, ox = b->rootx - b->x, oy = b->rooty - b->y;
	Popup p;

	while (t >= 0) {
		memset(&p, 0, sizeof(p));
		if (t == 0) {
			p.lab = file_items;
			p.keys = file_keys;
			p.n = F_N;
			memset(p.en, 1, sizeof(p.en));
		} else {
			int sel = cur != anchor;

			p.lab = edit_items;
			p.keys = edit_keys;
			p.n = E_N;
			memset(p.en, 1, sizeof(p.en));
			p.en[E_UNDO] = curop > 0;
			p.en[E_REDO] = curop < nops;
			p.en[E_CUT] = p.en[E_COPY] = p.en[E_CLEAR] = sel;
			p.en[E_PASTE] = clip_size() > 0;
			p.en[E_ALL] = LEN > 0;
			p.en[E_AGAIN] = find_s[0] != 0;
		}
		p.x = ox + mt_x[t];
		p.y = oy + MB - 1;
		draw_strip(t);
		r = run_popup(&p, t, ox, oy);
		draw_strip(-1);
		if (r <= -2) {
			t = -2 - r;
			continue;
		}
		if (r >= 0)
			do_cmd(t, r);
		break;
	}
}

/* ---------- keys ---------- */

static int goal = -1;		/* the column Up and Down keep to */

static void move_key(int k, int shift, int cmd)
{
	int s0 = SEL0, s1 = SEL1, p = cur, L, n;
	int vertical = k == MWKEY_UP || k == MWKEY_DOWN;

	if (!shift && s0 != s1 && !cmd) {
		if (k == MWKEY_LEFT || k == MWKEY_UP)
			p = s0;
		else
			p = s1;
		if (!vertical)
			goto done;
	}
	L = line_start_of(p);
	if (vertical && !cmd && goal < 0)
		goal = col_of(L, p);
	switch (k) {
	case MWKEY_LEFT:
		p = cmd ? L : p > 0 ? p - 1 : 0;
		break;
	case MWKEY_RIGHT:
		p = cmd ? row_limit(L) : p < LEN ? p + 1 : LEN;
		break;
	case MWKEY_UP:
		p = cmd ? 0 : L == 0 ? 0 : pos_at_col(prev_line(L), goal);
		break;
	case MWKEY_DOWN:
		if (cmd)
			p = LEN;
		else if ((n = after(L)) >= 0 && n > L)
			p = pos_at_col(n, goal);
		else
			p = LEN;
		break;
	}
done:
	if (!vertical || cmd)
		goal = -1;
	cur = p;
	if (!shift)
		anchor = p;
	last_kind = C_NONE;
	ensure_visible();
	refresh();
}

/*
 * Typed, not yet drawn: the drawing waits till the keys that came with
 * this one (the server sends a burst together) are in, then shows them
 * all at once (main loop).
 */
static int typed;

static void key(GR_EVENT_KEYSTROKE *k)
{
	int ch = k->ch, shift = (k->modifiers & MWKMOD_SHIFT) != 0,
	    cmd = (k->modifiers & MWKMOD_CTRL) != 0, i;
	char c;

	/* anything but more typing works on what's shown: show it first */
	if (typed && !(ch == 127 || ch == 8 || ch == MWKEY_DELETE || ch == '\r' ||
		       ch == '\n' || ch == '\t' || (ch >= 32 && ch < 256))) {
		typed = 0;
		ensure_visible();
		refresh();
	}

	switch (ch) {
	case MWKEY_LEFT:
	case MWKEY_RIGHT:
	case MWKEY_UP:
	case MWKEY_DOWN:
		move_key(ch, shift, cmd);
		return;
	case MWKEY_HOME:
		move_key(MWKEY_UP, shift, 1);
		return;
	case MWKEY_END:
		move_key(MWKEY_DOWN, shift, 1);
		return;
	case MWKEY_PAGEUP:
	case MWKEY_PAGEDOWN:
		scroll_rows(ch == MWKEY_PAGEUP ? -(rows - 1) : rows - 1);
		return;
	}
	goal = -1;
	if (ch == 127 || ch == 8 || ch == MWKEY_DELETE) {
		if (cur != anchor)
			delete_sel();
		else if (ch == MWKEY_DELETE) {
			if (cur < LEN) {
				if (last_kind != C_FWD)
					next_start = 1;
				doc_del(cur, 1, C_FWD);
				last_kind = C_FWD;
			}
		} else if (cur > 0) {
			if (last_kind != C_BACK)
				next_start = 1;
			doc_del(cur - 1, 1, C_BACK);
			cur = anchor = cur - 1;
			last_kind = C_BACK;
		}
		typed = 1;
		return;
	}
	if (ch == '\r' || ch == '\n' || ch == '\t' || (ch >= 32 && ch < 256 && ch != 127)) {
		c = ch == '\r' ? '\n' : ch;
		put_text(&c, 1, C_TYPE);
		typed = 1;
		return;
	}
	if (ch > 0 && ch < 32) {	/* Command-letter */
		c = ch + '@';
		if (c == 'Z' && shift)
			c = 'Y';	/* Shift-Command-Z: Redo */
		if (c == 'W') {		/* Command-W: close (and so quit) */
			if (may_close())
				quit();
			return;
		}
		for (i = 0; i < F_N; i++)
			if (file_keys[i] == c) {
				do_cmd(0, i);
				return;
			}
		for (i = 0; i < E_N; i++)
			if (edit_keys[i] == c) {
				if ((i == E_CUT || i == E_COPY) && cur == anchor)
					return;
				do_cmd(1, i);
				return;
			}
	}
}

/*
 * Testing (MAME has no Mac keyboard for us): NUGEDIT_KEYS in the
 * environment is typed, a key every 100 ms. "~" starts a special one: ~S
 * and ~C Shift and Command with the next, ~L ~R ~U ~D the arrows, ~n
 * Return, ~b Delete (backspace), ~^X Command-X, ~w a second's wait, ~~ ~.
 */
static const char *test_keys;
static int test_wait;
static int keytimes = -1;		/* NUGEDIT_KEYTIMES */


static void test_key(void)
{
	GR_EVENT_KEYSTROKE k;
	int c;

	memset(&k, 0, sizeof(k));
	for (;;) {
		if (!*test_keys) {
			test_keys = NULL;
			return;
		}
		c = (unsigned char)*test_keys++;
		if (c != '~' || !*test_keys)
			break;
		c = (unsigned char)*test_keys++;
		if (c == 'S') {
			k.modifiers |= MWKMOD_LSHIFT;
			continue;
		}
		if (c == 'C') {
			k.modifiers |= MWKMOD_LCTRL;
			continue;
		}
		if (c == 'w') {
			test_wait = 10;
			return;
		}
		c = c == 'L' ? MWKEY_LEFT : c == 'R' ? MWKEY_RIGHT : c == 'U' ? MWKEY_UP :
		    c == 'D' ? MWKEY_DOWN : c == 'n' ? '\r' : c == 'b' ? 127 :
		    c == '^' && *test_keys ? (*test_keys++ & 0x1f) : c;
		break;
	}
	k.ch = c;
	key(&k);
}

/* ---------- the mouse ---------- */

static int pos_at_xy(int x, int y)
{
	int r = y < TY ? 0 : (y - TY) / FH, c = (x + 1 + FW / 2) / FW - 1;

	if (r >= rows)
		r = rows - 1;
	if (starts[r] < 0)
		return LEN;
	return pos_at_col(starts[r], c < 0 ? 0 : c);
}

static int is_word(int c)
{
	return isalnum(c) || c == '_' || c >= 128;
}

static int word_start(int p)
{
	while (p > 0 && is_word(at(p - 1)))
		p--;
	return p;
}

static int word_end(int p)
{
	while (p < LEN && is_word(at(p)))
		p++;
	return p;
}

static void text_click(GR_EVENT_BUTTON *b)
{
	static long last_time = -1000;
	static int last_pos = -1, clicks;
	int p = pos_at_xy(b->x, b->y), a0, a1, mx = b->x, my = b->y, q;
	GR_EVENT ev;

	if ((long)b->time - last_time < 450 && p == last_pos)
		clicks = clicks % 3 + 1;
	else
		clicks = 1;
	last_time = b->time;
	last_pos = p;
	goal = -1;
	last_kind = C_NONE;
	if (b->modifiers & MWKMOD_SHIFT)
		clicks = 1;
	else
		anchor = p;
	cur = p;
	a0 = a1 = p;			/* what the first click took in */
	if (clicks == 2) {
		a0 = word_start(p);
		a1 = word_end(p);
		if (a0 == a1 && p < LEN)
			a1 = p + 1;
	} else if (clicks == 3) {
		a0 = p;
		while (a0 > 0 && at(a0 - 1) != '\n')
			a0--;
		a1 = p;
		while (a1 < LEN && at(a1) != '\n')
			a1++;
		if (a1 < LEN)
			a1++;
	}
	if (clicks > 1) {
		anchor = a0;
		cur = a1;
	}
	refresh();
	/* dragging: the selection follows, the text scrolls at the edges */
	for (;;) {
		GrGetNextEventTimeout(&ev, 80);
		if (ev.type == GR_EVENT_TYPE_BUTTON_UP)
			break;
		if (ev.type == GR_EVENT_TYPE_EXPOSURE) {
			bg_event(&ev);
			continue;
		}
		if (ev.type == GR_EVENT_TYPE_MOUSE_POSITION) {
			mx = ev.mouse.x;
			my = ev.mouse.y;
		} else if (ev.type == GR_EVENT_TYPE_TIMEOUT) {
			if (my < TY && top > 0)
				scroll_rows(-1);
			else if (my >= TY + rows * FH && starts[rows] >= 0)
				scroll_rows(1);
			else
				continue;
		} else
			continue;
		q = pos_at_xy(mx, my);
		if (my < TY && top == 0)
			q = 0;
		if (clicks == 1)
			cur = q;
		else if (q < a0) {
			anchor = a1;
			cur = clicks == 2 ? word_start(q) : q;
		} else {
			anchor = a0;
			cur = clicks == 2 ? word_end(q) : q > a1 ? q : a1;
		}
		refresh();
	}
}

static void sb_click(GR_EVENT_BUTTON *b)
{
	int y = b->y, part, th0 = MB - 1 + SBW, th = wh - MB + 1 - 2 * SBW;
	GR_EVENT ev;

	if (thumb_drawn < 0 && top == 0 && starts[rows] < 0)
		return;
	if (y < th0)
		part = -1;
	else if (y >= wh - SBW)
		part = 1;
	else if (thumb_drawn >= 0 && y >= thumb_drawn && y < thumb_drawn + SBW) {
		/* the thumb, dragged */
		int grab = y - thumb_drawn, ty = thumb_drawn;

		for (;;) {
			GrGetNextEvent(&ev);
			if (ev.type == GR_EVENT_TYPE_BUTTON_UP)
				break;
			if (ev.type == GR_EVENT_TYPE_EXPOSURE) {
				bg_event(&ev);
				continue;
			}
			if (ev.type != GR_EVENT_TYPE_MOUSE_POSITION)
				continue;
			ty = ev.mouse.y - grab;
			if (ty < th0)
				ty = th0;
			if (ty > th0 + th - SBW)
				ty = th0 + th - SBW;
			if (ty != thumb_drawn)
				draw_sb(ty);
		}
		if (ty >= th0 + th - SBW) {	/* the bottom: the end in view */
			int L = line_start_of(LEN), r;

			for (r = 0; r < rows - 1 && L > 0; r++)
				L = prev_line(L);
			top = L;
		} else
			top = line_start_of((int)((long)LEN * (ty - th0) / (th - SBW)));
		thumb_drawn = -2;
		refresh();
		return;
	} else
		part = y < thumb_drawn ? -2 : 2;
	/* arrows, a line; the grey, a window's worth: again while held */
	ev.type = GR_EVENT_TYPE_NONE;
	for (;;) {
		scroll_rows(part == -1 || part == 1 ? part : part / 2 * (rows - 1));
		do {
			GrGetNextEventTimeout(&ev, ev.type == GR_EVENT_TYPE_TIMEOUT ? 50 : 350);
			if (ev.type == GR_EVENT_TYPE_BUTTON_UP)
				return;
			if (ev.type == GR_EVENT_TYPE_EXPOSURE)
				bg_event(&ev);
		} while (ev.type != GR_EVENT_TYPE_TIMEOUT);
	}
}

/* ---------- the window ---------- */

static void geometry(int w, int h)
{
	ww = w;
	wh = h;
	tw = ww - SBW;
	cols = tw / FW - 2;
	if (cols > MAXC - 1)
		cols = MAXC - 1;
	if (cols < 4)
		cols = 4;
	rows = (wh - TY - 2) / FH;
	if (rows > MAXR)
		rows = MAXR;
	if (rows < 1)
		rows = 1;
}

static void invalidate(void)
{
	int r;

	for (r = 0; r < MAXR; r++)
		shown[r].valid = 0;
	shown_top = -1;
	thumb_drawn = -2;
	caret_on = 0;
}

static void resized(int w, int h)
{
	if (w == ww && h == wh)
		return;
	geometry(w, h);
	GrResizeWindow(textwin, tw, rows * FH);
	invalidate();
	GrClearWindow(win, GR_FALSE);
	draw_strip(-1);
	refresh();		/* (the same place in view, rewrapped) */
}

static void expose_main(int x, int y, int w, int h)
{
	int r;

	if (y < MB)
		draw_strip(-1);
	if (x + w > tw)
		thumb_drawn = -2;
	for (r = 0; r < rows; r++)
		if (TY + (r + 1) * FH > y && TY + r * FH < y + h)
			shown[r].valid = 0;
	refresh();
}

/* events for the main window while a menu or dialog is up */
static void bg_event(GR_EVENT *ev)
{
	if (ev->type == GR_EVENT_TYPE_EXPOSURE && ev->exposure.wid == win)
		expose_main(ev->exposure.x, ev->exposure.y, ev->exposure.width,
			    ev->exposure.height);
}

/*
 * The desktop ending (Quit Desktop, Restart, Shut Down): the file manager
 * asks us to close with SIGUSR1, again every 2 s until we've gone or said
 * no (a C request). The signal ends Nano-X's wait with an empty event.
 */
static volatile sig_atomic_t close_asked;
static time_t close_cancelled;

static void on_usr1(int sig)
{
	close_asked = 1;
}

static void check_close(void)
{
	if (!close_asked)
		return;
	close_asked = 0;
	if (time(NULL) - close_cancelled < 4)
		return;			/* (a repeat of the one just answered) */
	if (may_close())
		quit();
	close_cancelled = time(NULL);
	ask('C', 0, NULL);		/* kept open: the desktop stays */
}

static GR_CURSOR_ID ibeam(void)
{
	GR_BITMAP ink[16], mask[16];
	GR_CURSOR_ID c = rom_cursor(ROMC_IBEAM);	/* the ROM's own */
	int r;

	if (c)
		return c;
	for (r = 0; r < 16; r++) {
		ink[r] = r == 1 || r == 15 ? 0x3600 : r > 1 && r < 15 ? 0x0800 : 0;
		mask[r] = r <= 1 || r == 15 ? 0x7F00 : 0x1C00;
	}
	return GrNewCursor(16, 16, 4, 8, WHITE, BLACK, ink, mask);
}

int main(int argc, char **argv)
{
	GR_EVENT ev;
	GR_FONT_INFO fi;
	GR_FONT_ID sfont, tfont;
	int i;

	ops = calloc(MAXOPS, sizeof(*ops));
	shown = calloc(MAXR, sizeof(*shown));
	V = calloc(1, sizeof(*V));
	dv = calloc(4, sizeof(*dv));
	if (!ops || !shown || !V || !dv) {
		fprintf(stderr, "nugedit: not enough memory\n");
		return 1;
	}
	if (GrOpen() < 0) {
		fprintf(stderr, "nugedit: no Nano-X server\n");
		return 1;
	}
	signal(SIGPIPE, SIG_IGN);
	{
		/* (not signal(): uClibc's resets the handler after one, and the
		 * file manager asks again every 2 s) */
		struct sigaction sa;

		memset(&sa, 0, sizeof(sa));
		sa.sa_handler = on_usr1;
		sigaction(SIGUSR1, &sa, NULL);
	}
	snprintf(data_path, sizeof(data_path), "/tmp/.nugedit-%d", (int)getpid());
	snprintf(ans_path, sizeof(ans_path), "/tmp/.nugedit-%d.r", (int)getpid());

	sfont = GrCreateFontEx(GR_FONT_SYSTEM_VAR, 0, 0, NULL);
	GrGetFontInfo(sfont, &fi);
	sfh = fi.height;
	for (i = 0; i < 256; i++)
		sw[i] = fi.fixed ? fi.maxwidth : fi.widths[i];
	tfont = GrCreateFontEx(GR_FONT_SYSTEM_FIXED, 0, 0, NULL);
	GrGetFontInfo(tfont, &fi);
	FW = fi.maxwidth;
	FH = fi.height;

	gc = GrNewGC();
	GrSetGCFont(gc, sfont);
	GrSetGCForeground(gc, BLACK);
	GrSetGCBackground(gc, WHITE);
	GrSetGCUseBackground(gc, GR_FALSE);
	tgc = GrNewGC();
	GrSetGCFont(tgc, tfont);
	GrSetGCForeground(tgc, BLACK);
	GrSetGCBackground(tgc, WHITE);
	GrSetGCUseBackground(tgc, GR_TRUE);
	xgc = GrNewGC();
	GrSetGCMode(xgc, GR_MODE_XOR);
	GrSetGCForeground(xgc, BLACK);

	for (i = 0; i < 2; i++) {
		mt_x[i] = i ? mt_x[i - 1] + mt_w[i - 1] : 4;
		mt_w[i] = textw(mtitles[i], strlen(mtitles[i])) + 16;
	}

	buf = malloc(cap = 1024);
	g0 = 0;
	g1 = cap;
	text_gen++;
	saved_at = 0;

	/* 64 columns by 20 rows to start with */
	geometry((64 + 2) * FW + SBW, TY + 20 * FH + 3);
	win = GrNewWindowEx(GR_WM_PROPS_APPWINDOW, "Untitled", GR_ROOT_WINDOW_ID,
			    20, 30, ww, wh, WHITE);
	textwin = GrNewInputWindow(win, 0, TY, tw, rows * FH);
	GrSetWindowCursor(textwin, ibeam());
	GrMapWindow(textwin);
	GrSelectEvents(win, BASE_EVENTS);
	if (argc > 1) {
		const char *a = argv[1];

		if (!strncmp(a, "fd", 2) && (a[2] == '0' || a[2] == '1') && a[3] == ':') {
			doc_drive = a[2] - '0';
			snprintf(doc_path, sizeof(doc_path), "%s", a + 4);
		} else
			snprintf(doc_path, sizeof(doc_path), "%s", a);
	}
	set_title();
	GrMapWindow(win);
	GrSetFocus(win);
	if (doc_path[0]) {
		char p[256];

		remember_dir(doc_drive, doc_path);	/* where Save As starts */
		/* a file that isn't there yet: new, under that name */
		if ((doc_drive >= 0 || access(doc_path, F_OK) == 0) &&
		    !open_doc(doc_drive, strcpy(p, doc_path))) {
			doc_path[0] = 0;
			doc_drive = -1;
			set_title();
		}
	}

	test_keys = getenv("NUGEDIT_KEYS");
	/* NUGEDIT_KEYTIMES=FILE: when each key arrives, in ms (for timing) */
	if (getenv("NUGEDIT_KEYTIMES"))
		keytimes = open(getenv("NUGEDIT_KEYTIMES"), O_WRONLY | O_CREAT | O_TRUNC, 0644);
	for (;;) {
		check_close();
		if (typed && !GrQueueLength()) {
			typed = 0;
			ensure_visible();
			refresh();
		}
		GrGetNextEventTimeout(&ev, test_keys ? 100 : focused && cur == anchor ? 530 : 0);
		switch (ev.type) {
		case GR_EVENT_TYPE_TIMEOUT:
			if (test_keys) {
				if (test_wait)
					test_wait--;
				else
					test_key();
			} else if (focused && cur == anchor) {
				layout();
				caret(!caret_on);
			}
			break;
		case GR_EVENT_TYPE_EXPOSURE:
			if (ev.exposure.wid == win)
				expose_main(ev.exposure.x, ev.exposure.y, ev.exposure.width,
					    ev.exposure.height);
			break;
		case GR_EVENT_TYPE_UPDATE:
			if (ev.update.wid == win && ev.update.utype == GR_UPDATE_SIZE)
				resized(ev.update.width, ev.update.height);
			break;
		case GR_EVENT_TYPE_FOCUS_IN:
			focused = 1;
			refresh();
			break;
		case GR_EVENT_TYPE_FOCUS_OUT:
			focused = 0;
			caret(0);
			break;
		case GR_EVENT_TYPE_CLOSE_REQ:
			if (may_close())
				quit();
			break;
		case GR_EVENT_TYPE_KEY_DOWN:
			if (keytimes >= 0) {
				struct timespec ts;
				char t[16];
				int ms;

				clock_gettime(CLOCK_MONOTONIC, &ts);
				ms = (int)(ts.tv_sec % 10000) * 1000 + (int)(ts.tv_nsec / 1000000);
				write(keytimes, t, snprintf(t, sizeof(t), "%d\n", ms));
			}
			key(&ev.keystroke);
			break;
		case GR_EVENT_TYPE_BUTTON_DOWN:
			if (!(ev.button.changebuttons & GR_BUTTON_L))
				break;
			/* while it's held: where the pointer goes */
			GrSelectEvents(win, BASE_EVENTS | GR_EVENT_MASK_MOUSE_POSITION);
			if (ev.button.y < MB - 1)
				menu_strip(&ev.button);
			else if (ev.button.x >= tw)
				sb_click(&ev.button);
			else
				text_click(&ev.button);
			GrSelectEvents(win, BASE_EVENTS);
			break;
		}
	}
	return 0;
}
