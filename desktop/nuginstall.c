/*
 * NuggetInstall: the desktop's installer -- makes a new copy of Nugget
 * Linux on blank floppies, as the shell's nuggetinstall does, with a window
 * that says what to put in which drive.
 *
 * It looks at what is in each drive and works with that: disk 1 and disk 2
 * of the set may already be in the two drives, a blank disk may be in one
 * of them, and the disks may be put in either drive. With two drives a
 * disk is copied from one to the other; with one, a part at a time, the
 * disks swapped (each swap checked: the disk to copy is known again by its
 * first 4 KB, and told from the new copy by its last 4 KB, which isn't
 * copied till the end).
 *
 * The copy goes through memory as fdcopy.c's does (its buffers a page at a
 * time, the drives held open for the driver's track buffers), a 4 KB piece
 * at a time between the window's events. The file manager is asked to
 * leave the drives alone meanwhile (its U and M requests, as FloppySaver's).
 *
 * Each disk's header identifies it and its set. See floppy/layout.h.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <fcntl.h>
#include <unistd.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <sys/select.h>
#include <signal.h>
#include <time.h>
#include <dirent.h>
#include <linux/fd.h>
#include "nano-X.h"
#include "cmdkey.h"
#include "macfd.h"
#include "install-header.h"

#define CH	4096			/* a piece: a page */
#define NCH	(MACFD_HD_SIZE / CH)
#define RESERVE	8			/* pages left free for the desktop */
#define MINBUF	8			/* the least to copy with: 32 KB (one drive) */
#define MINBUF2	3			/* ...two drives: 12 KB, two track sides */
#define FM_FIFO	"/tmp/.nxfiles"

#define W	420
#define H	296
#define BW	104
#define BH	22
#define BY	(H - 36)
#define DY	166			/* the drives' pictures */
#define DW	172
#define DH	42
#define PY	(DY + DH + 22)		/* the progress bar */

enum { K_EMPTY, K_D1, K_D2, K_BLANK, K_MAC, K_OTHER, K_COPY };
enum { S_WELCOME, S_NEED_SRC, S_NEED_DST, S_CONFIRM, S_COPY, S_AGAIN_SRC,
       S_AGAIN_DST, S_DONE, S_FAILED, S_NODRIVE, S_LEAVING };

static struct drive {
	int dev, fd, kind, locked, has2, erase_ok;
	long bytes;
	unsigned char id[4];
	char name[28];
} dr[2];
static int ndrv;

static GR_WINDOW_ID win;
static GR_GC_ID gc;
static int fh = 13, st, held = -1, blink;
/* (allocated at the start: nxapps's programs share one static data
 * block, so what's here all of them would pay for) */
static struct ni_vars {
	char head[64], body[480], note[120];
} *V;
#define head	(V->head)
#define body	(V->body)
#define note	(V->note)

/* while it works: a Nugget Fact, a new one every FACT_SECS */
#define FACT_SECS	15
static const char *const facts[] = {
	"The chicken nugget was developed in the 1950s by Robert C. Baker.",
	"Most nuggets are made of chicken, but this one is made of Linux.",
	"Chicken nuggets were originally called \"Chicken Crispies\".",
	"Perdue Farms trademarked dinosaur-shaped nuggets in 1991.",
	"Chicken nuggets typically contain 40 to 50 calories per piece.",
	"Chicken nuggets were first developed in a Cornell University lab in 1963.",
	"McDonald's released their popular nuggets in the US in 1983.",
};
#define NFACTS	(int)(sizeof(facts) / sizeof(facts[0]))
static int fact = -1;
static time_t fact_at;

static int step = 1, ndisks;		/* which disk of the set; how many */
static int want = 2;			/* chosen: the two-disk set, or a single disk */
static unsigned char setid[4];
static int src, dst;			/* drives (indexes into dr) */

/* the copy */
static char **buf;			/* (NCH: on the heap, as nxapps' data is tight) */
static int nch, nbuf, parts, part, pa, pb, pos, writing, verifying, xfd = -1, done_ops;
static char *first, *blk;		/* disk's first 4 KB; a piece looked at */
static long srcsum, dstsum;		/* last pieces' sums, -1: unreadable */

/* --- the file manager: leave drive d alone (U) or have it back (M) --- */
static void tell_desktop(char c, int d)
{
	char line[40], ans[40], r[64];
	int fd = open(FM_FIFO, O_WRONLY | O_NONBLOCK), afd = -1, n;

	if (fd < 0)
		return;
	snprintf(ans, sizeof(ans), "/tmp/.nugedit-%d.r", (int)getpid());
	if (c == 'U') {
		unlink(ans);
		if (mkfifo(ans, 0600) == 0)
			afd = open(ans, O_RDWR | O_NONBLOCK);
	}
	n = snprintf(line, sizeof(line), "%c\t%d\t%d\n", c, (int)getpid(), d);
	write(fd, line, n);
	close(fd);
	if (afd >= 0) {			/* its answer: it's let the disk go */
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

/* --- drawing --- */
static int tw(const char *s, int n)
{
	GR_SIZE w, h, b;

	GrGetGCTextSize(gc, (char *)s, n, GR_TFASCII, &w, &h, &b);
	return w;
}

static void text(int x, int y, const char *s)
{
	GrText(win, gc, x, y, (char *)s, -1, GR_TFASCII | GR_TFTOP);
}

static void fill(int x, int y, int w, int h, GR_COLOR c)
{
	GrSetGCForeground(gc, c);
	GrFillRect(win, gc, x, y, w, h);
	GrSetGCForeground(gc, BLACK);
}

/* s, broken into lines at spaces to fit w ('\n': a new line): the y after */
static int measuring;		/* wrap only says how far down it would go */

static int wrap(int x, int y, int w, const char *s)
{
	while (*s) {
		int n = 0, fit = 0;

		while (s[n] && s[n] != '\n') {
			while (s[n] && s[n] != ' ' && s[n] != '\n')
				n++;
			if (tw(s, n) > w && fit)
				break;
			fit = n;
			if (s[n] == ' ')
				n++;
		}
		if (!fit || s[fit] == '\n' || !s[fit])
			fit = n;
		if (!measuring)
			GrText(win, gc, x, y, (char *)s, fit, GR_TFASCII | GR_TFTOP);
		y += fh + 1;
		s += fit;
		while (*s == ' ')
			s++;
		if (*s == '\n') {
			s++;
			y += 4;
		}
	}
	return y;
}

/* more of body (never past its end) */
static void add(const char *t)
{
	int n = strlen(body);

	snprintf(body + n, sizeof(body) - n, "%s", t);
}

static const char *dname(int i)
{
	return dr[i].dev ? "external drive" : "internal drive";
}

static const char *what(int k)
{
	if ((ndisks ? ndisks : want) == 1)
		return "the Nugget Linux Single Disk";
	return k == 1 ? "Nugget Linux Disk 1" : "Nugget Linux Disk 2";
}

static const char *contents(int i)
{
	static char s[32];

	switch (dr[i].kind) {
	case K_EMPTY:
		return "empty";
	case K_D1:		/* (by name always, whichever set it's of) */
		return dr[i].has2 ? "Nugget Linux Disk 1" : "Nugget Linux Single Disk";
	case K_D2:
		return "Nugget Linux Disk 2";
	case K_COPY:		/* (the one being written: named as it'll be) */
		if ((ndisks ? ndisks : want) == 1)
			return "Nugget Linux Single Disk";
		snprintf(s, sizeof(s), "Nugget Linux Disk %d", step);
		return s;
	case K_MAC:
		snprintf(s, sizeof(s), "\"%.18s\"", dr[i].name);
		return s;
	case K_BLANK:
		return dr[i].locked ? "Locked disk" : "Blank disk";
	}
	return dr[i].locked ? "Locked disk" : "A disk";
}

/* does drive i want a disk put in (its box drawn heavier, an arrow at it)? */
static int wants_disk(int i)
{
	if (dr[i].kind != K_EMPTY)
		return 0;
	switch (st) {
	case S_NEED_SRC:
		return 1;
	case S_NEED_DST:
		return ndrv == 1 || i == dst;
	case S_AGAIN_SRC:
	case S_AGAIN_DST:
		return 1;
	}
	return 0;
}

static int box_x(int i)
{
	return ndrv == 1 ? (W - DW) / 2 : i == 0 ? W / 2 - DW - 22 : W / 2 + 22;
}

static void draw_arrow_down(int cx, int y, int on)
{
	int j;

	fill(cx - 8, y, 17, 12, WHITE);
	if (!on)
		return;
	GrSetGCForeground(gc, BLACK);
	GrFillRect(win, gc, cx - 2, y, 5, 5);
	for (j = 0; j < 7; j++)
		GrLine(win, gc, cx - 7 + j, y + 5 + j, cx + 7 - j, y + 5 + j);
}

static int wfull;		/* the welcome's text where the drives go */

static void draw_drive(int i)
{
	int x = box_x(i), y = DY, cx = x + DW / 2;
	const char *c = contents(i);
	char lab[20];

	if (wfull)
		return;
	fill(x - 3, y - 3, DW + 6, DH + 6, WHITE);
	GrRect(win, gc, x, y, DW, DH);
	if (wants_disk(i)) {
		GrRect(win, gc, x - 1, y - 1, DW + 2, DH + 2);
		GrRect(win, gc, x - 2, y - 2, DW + 4, DH + 4);
	}
	/* the slot, and a disk's edge in it when there's one */
	GrFillRect(win, gc, cx - 40, y + 9, 81, 5);
	if (dr[i].kind != K_EMPTY)
		fill(cx - 36, y + 10, 73, 3, WHITE);
	GrText(win, gc, cx - tw(c, -1) / 2, y + 20, (char *)c, -1, GR_TFASCII | GR_TFTOP);
	snprintf(lab, sizeof(lab), "%s", dr[i].dev ? "External drive" : "Internal drive");
	fill(x, y + DH + 3, DW, fh + 2, WHITE);
	text(cx - tw(lab, -1) / 2, y + DH + 3, lab);
	draw_arrow_down(cx, DY - 16, wants_disk(i) && !blink);
}

/* from the drive copied to the one copied onto */
static void draw_flow(void)
{
	int x0 = box_x(0) + DW + 4, x1 = box_x(1) - 4, y = DY + DH / 2, j;

	if (ndrv < 2 || wfull)
		return;
	fill(x0, y - 7, x1 - x0 + 1, 15, WHITE);
	if (st != S_COPY)
		return;
	GrLine(win, gc, x0 + 2, y, x1 - 2, y);
	GrLine(win, gc, x0 + 2, y - 1, x1 - 2, y - 1);
	for (j = 0; j < 6; j++)
		if (src == 0)
			GrLine(win, gc, x1 - 2 - j, y - j, x1 - 2 - j, y + j - 1);
		else
			GrLine(win, gc, x0 + 2 + j, y - j, x0 + 2 + j, y + j - 1);
}

static void draw_drives(void)
{
	int i;

	for (i = 0; i < ndrv; i++)
		draw_drive(i);
	draw_flow();
}

static int prog_on(void);

static void draw_progress(void)
{
	int w = W - 48, n;

	fill(24, PY, w, 12, WHITE);
	if (!prog_on())
		return;
	GrRect(win, gc, 24, PY, w, 12);
	n = (w - 4) * done_ops / (2 * nch);
	GrFillRect(win, gc, 26, PY + 2, n, 8);
}

/* buttons: [1] the default, at the right; [0] left of it; [2] left of that */
static const char *blab[3];

static int bx(int i)
{
	return W - 20 - BW - (i == 1 ? 0 : i == 0 ? BW + 14 : 2 * (BW + 14));
}

static void draw_button(int i)
{
	int x = bx(i);

	fill(x - 3, BY - 3, BW + 6, BH + 6, WHITE);
	if (!blab[i])
		return;
	fill(x, BY, BW, BH, i == held ? BLACK : WHITE);
	GrRect(win, gc, x, BY, BW, BH);
	if (i == 1) {
		GrRect(win, gc, x - 2, BY - 2, BW + 4, BH + 4);
		GrRect(win, gc, x - 3, BY - 3, BW + 6, BH + 6);
	}
	if (i == held)
		GrSetGCForeground(gc, WHITE);
	text(x + (BW - tw(blab[i], -1)) / 2, BY + (BH - fh) / 2, blab[i]);
	GrSetGCForeground(gc, BLACK);
}

/* the welcome's choice: the two-disk set or a single disk */
static int CY = DY - 38;		/* (just under the text: draw_text) */
static const char *const choice[2] = { "Two-disk set", "Single disk" };

static int choice_x(int c)
{
	return c ? 16 + 16 + tw(choice[0], -1) + 28 : 16;
}

static void draw_choice(void)
{
	int c, x;

	for (c = 0; c < 2; c++) {
		x = choice_x(c);
		fill(x, CY, 12, 12, WHITE);
		GrEllipse(win, gc, x + 5, CY + 6, 5, 5);
		if ((c ? 1 : 2) == want)
			GrFillEllipse(win, gc, x + 5, CY + 6, 2, 2);
		text(x + 16, CY, choice[c]);
	}
}

static int on_choice(int x, int y)
{
	int c;

	if (st != S_WELCOME || y < CY - 2 || y > CY + fh + 2)
		return 0;
	for (c = 0; c < 2; c++)
		if (x >= choice_x(c) && x < choice_x(c) + 16 + tw(choice[c], -1))
			return c ? 1 : 2;
	return 0;
}

/* the text above the drives: heading, what to do, a note, the welcome's
 * choice (all below what's above them), and a Nugget Fact if there's room */
/* (wfull: the welcome's text where the drives go, above draw_drive) */

static void draw_text(void)
{
	int y;

	/* the welcome, when its text and choice need more room than there is
	 * above the drives (one drive: the swaps explained): the drives left
	 * off it, the text down to the buttons */
	wfull = 0;
	if (st == S_WELCOME) {
		measuring = 1;
		y = wrap(16, 22 + fh, W - 32, body);
		if (note[0])
			y = wrap(16, y + 4, W - 32, note);
		measuring = 0;
		wfull = y + 6 + fh + 2 > DY - 18;
	}
	fill(0, 0, W, wfull ? BY - 8 : DY - 18, WHITE);
	text(16, 12, head);		/* the heading: drawn twice, bold */
	text(17, 12, head);
	GrLine(win, gc, 16, 14 + fh, W - 16, 14 + fh);
	y = wrap(16, 22 + fh, W - 32, body);
	if (note[0])
		y = wrap(16, y + 4, W - 32, note);
	if (st == S_WELCOME) {
		CY = y + 6;
		draw_choice();
		y = CY + fh + 2;
	}
	/* "Nugget Fact:" on a line of its own, the fact under it (room for
	 * it on two): a little above the drives, or lower if the text above
	 * runs long, or not at all if there's no room */
	if (fact >= 0) {
		int bh = 3 * (fh + 1), fy = DY - 30 - bh;

		if (fy < y + 8)
			fy = y + 8;
		if (fy + bh <= DY - 18) {
			text(16, fy, "Nugget Fact:");
			text(17, fy, "Nugget Fact:");
			wrap(16, fy + fh + 1, W - 32, facts[fact]);
		}
	}
}

/* what was last drawn (a sum of it), to draw again only what's changed:
 * drawing all for every change made the window flash */
static unsigned long sum_text, sum_drive[2], sum_btn[3], sum_prog;

static unsigned long sum_str(unsigned long h, const char *s)
{
	while (s && *s)
		h = (h ^ (unsigned char)*s++) * 16777619UL;
	return h * 31 + 7;
}

static unsigned long text_sum(void)
{
	unsigned long h = sum_str(sum_str(sum_str(2166136261UL, head), body), note);

	return h * 31 + (st == S_WELCOME ? want : 0) * 7 + fact;
}

static unsigned long drive_sum(int i)
{
	return sum_str(dr[i].kind * 3 + wants_disk(i), contents(i)) * 31 +
	       (st == S_COPY) * 5 + src;
}

static unsigned long btn_sum(int i)
{
	return sum_str(i == held, blab[i]);
}

static int prog_on(void)
{
	return st == S_COPY || st == S_AGAIN_SRC || st == S_AGAIN_DST ||
	       ((st == S_NEED_DST || st == S_CONFIRM) && ndrv == 1 && done_ops);
}

static void draw_all(void)
{
	int i;

	fill(0, 0, W, H, WHITE);
	draw_text();
	draw_drives();
	draw_progress();
	for (i = 0; i < 3; i++)
		draw_button(i);
	sum_text = text_sum();
	for (i = 0; i < ndrv; i++)
		sum_drive[i] = drive_sum(i);
	for (i = 0; i < 3; i++)
		sum_btn[i] = btn_sum(i);
	sum_prog = prog_on() * 1000 + done_ops;
}

static void buttons(const char *left, const char *right)
{
	blab[0] = left;
	blab[1] = right;
	blab[2] = NULL;
	held = -1;
}

static int exposed;		/* the window's been drawn whole */

static void show(void)
{
	unsigned long t;
	int i, d = 0;

	if (!exposed)	/* (drawn whole then) */
		return;
	if ((t = text_sum()) != sum_text) {
		int was = wfull;

		sum_text = t;
		draw_text();
		if (wfull != was) {	/* (the drives in, or out) */
			draw_all();
			GrFlush();
			return;
		}
	}
	for (i = 0; i < ndrv; i++)
		if ((t = drive_sum(i)) != sum_drive[i]) {
			sum_drive[i] = t;
			draw_drive(i);
			d = 1;
		}
	if (d)
		draw_flow();
	for (i = 0; i < 3; i++)
		if ((t = btn_sum(i)) != sum_btn[i]) {
			sum_btn[i] = t;
			draw_button(i);
		}
	if ((t = prog_on() * 1000 + done_ops) != sum_prog) {
		sum_prog = t;
		draw_progress();
	}
	GrFlush();
}

/* a new Nugget Fact, now and then (not the one shown last) */
static void next_fact(void)
{
	int f;

	if (fact >= 0 && time(NULL) - fact_at < FACT_SECS)
		return;
	do
		f = rand() % NFACTS;
	while (f == fact);
	fact = f;
	fact_at = time(NULL);
}

/* --- the drives --- */
static int disk_in(int i)
{
	int s = 0;

	if (ioctl(dr[i].fd, MACFD_STATUS, &s) < 0)
		return 0;
	dr[i].locked = (s & 2) != 0;
	return s & 1;
}

static void eject(int i)
{
	ioctl(dr[i].fd, FDEJECT, 0);
	dr[i].kind = K_EMPTY;
	dr[i].erase_ok = 0;
}

static char devname[] = "/dev/fd0";

static const char *dev(int i)
{
	devname[7] = '0' + dr[i].dev;
	return devname;
}

/* a sum of piece p of the disk in drive i, -1 if it can't be read */
static long piece_sum(int i, int p)
{
	int fd = open(dev(i), O_RDONLY), ok;
	unsigned long s = 0;
	int j;

	ok = fd >= 0 && lseek(fd, (long)p * CH, SEEK_SET) >= 0 && read(fd, blk, CH) == CH;
	if (fd >= 0)
		close(fd);
	if (!ok)
		return -1;
	for (j = 0; j < CH; j++)
		s = (s << 3 | s >> 29) + (unsigned char)blk[j];
	return s & 0x7fffffff;
}

/* what is in drive i: its first 4 KB left in blk */
static void identify(int i)
{
	struct drive *d = &dr[i];
	unsigned char hdr[40];
	int fd;

	d->bytes = 0;
	if (!disk_in(i)) {
		d->kind = K_EMPTY;
		return;
	}
	snprintf(note, sizeof(note), "Looking at the disk in the %s...", dname(i));
	show();
	note[0] = 0;
	d->kind = K_BLANK;
	d->erase_ok = 0;
	fd = open(dev(i), O_RDONLY);
	memset(blk, 0, CH);	/* (unread: not like any disk's start) */
	if (fd < 0)
		return;
	d->bytes = macfd_size(fd);
	if (read(fd, blk, CH) == CH) {
		memset(hdr, 0, sizeof(hdr));
		nugget_header(fd, (unsigned char *)blk, hdr, d->bytes);
		if (!memcmp(hdr, NUGGET_BOOT_MAGIC, 16)) {
			d->kind = K_D1;
			memcpy(d->id, hdr + 36, 4);
			d->has2 = hdr[32] || hdr[33] || hdr[34] || hdr[35];
		} else if (!memcmp(hdr, NUGGET_DISK2_MAGIC, 16)) {
			d->kind = K_D2;
			memcpy(d->id, hdr + 16, 4);
		} else if (blk[1024] == 'B' && blk[1025] == 'D') {
			int n = (unsigned char)blk[1024 + 36];

			d->kind = K_MAC;	/* an HFS disk: its name */
			if (n > 27)
				n = 27;
			memcpy(d->name, blk + 1024 + 37, n);
			d->name[n] = 0;
		} else {
			int j = 0;

			while (j < CH && !blk[j])
				j++;
			d->kind = j < CH ? K_OTHER : K_BLANK;	/* (all zeros: blank) */
		}
	}
	close(fd);
}

static int nempty(void)
{
	int i, n = 0;

	for (i = 0; i < ndrv; i++)
		n += dr[i].kind == K_EMPTY;
	return n;
}

/* this set's own disks (once disk 1 has told which set that is) */
static int ours(int i)
{
	return (dr[i].kind == K_D1 || dr[i].kind == K_D2) && ndisks &&
	       !memcmp(dr[i].id, setid, 4);
}

static int is_src(int i)
{
	if (step == 1)		/* (the kind chosen) */
		return dr[i].kind == K_D1 && (dr[i].has2 ? 2 : 1) == want;
	return dr[i].kind == K_D2 && ours(i);
}

/* could be written on (once it's said it may be erased) */
static int could_target(int i)
{
	switch (dr[i].kind) {
	case K_BLANK:
	case K_MAC:
	case K_OTHER:
		return 1;
	case K_D1:
	case K_D2:
		return ndisks && !ours(i);
	}
	return 0;
}

/* where to put a disk: "the internal drive", "either drive" */
static const char *where(void)
{
	static char s[32];
	int i;

	if (ndrv == 1)
		return "the drive";
	if (nempty() == 2)
		return "either drive";
	for (i = 0; i < ndrv; i++)
		if (dr[i].kind == K_EMPTY)
			break;
	snprintf(s, sizeof(s), "the %s", dname(i < ndrv ? i : 0));
	return s;
}

/* why drive i's disk isn't wanted where it is, into note; then it's ejected */
static void out(int i, int as_src)
{
	struct drive *d = &dr[i];

	if (d->kind == K_COPY)
		snprintf(note, sizeof(note), "The new disk is out: label it \"%s\".", what(step));
	else if (as_src && d->kind == K_D1 && step == 1 && (d->has2 ? 2 : 1) != want)
		snprintf(note, sizeof(note), d->has2 ? "That's Nugget Linux Disk 1 of the two-disk set, but "
			 "the single disk was chosen." : "That's the single disk, but the two-disk "
			 "set was chosen.");
	else if (d->kind == K_D2 && step == 1)
		snprintf(note, sizeof(note), "Nugget Linux Disk 2 is out for now: it's copied after Disk 1.");
	else if (d->kind == K_D1 && step == 2 && ours(i))
		snprintf(note, sizeof(note), "That's Nugget Linux Disk 1, which is done. Disk 2 is next.");
	else if (!as_src && ours(i))
		snprintf(note, sizeof(note), "That's Nugget Linux Disk %d of this set: it can't "
			 "be written on.", d->kind == K_D1 ? 1 : 2);
	else if (!as_src && d->locked)
		snprintf(note, sizeof(note), "That disk is locked. Slide its tab to unlock it, "
			 "or use another disk.");
	else if (d->kind == K_D1 || d->kind == K_D2)
		snprintf(note, sizeof(note), "That disk is from a different Nugget Linux.");
	else if (as_src && ndrv == 2)	/* (both drives full of blanks) */
		snprintf(note, sizeof(note), "The disk in the %s is out, to make room.", dname(i));
	else
		snprintf(note, sizeof(note), "That isn't %s.", what(step));
	eject(i);
}

static void fail(const char *h, const char *b);
static void welcome(void);
static void start_copy(void);
static void begin_write(void);

/* drive t as the one to write on: 0 it's ready, else waiting (the texts
 * set: for a disk put in, or to say it may be erased) */
static int target_ok(int t)
{
	struct drive *d = &dr[t];
	long source_bytes = ndrv == 1 ? (long)nch * CH : dr[src].bytes;

	if (d->bytes > 0 && source_bytes > 0 && d->bytes != source_bytes) {
		snprintf(note, sizeof(note), "Use a disk with the same capacity as the source.");
		eject(t);
	}
	if (d->kind == K_EMPTY || (ndrv == 1 && is_src(t)) ||
	    (d->kind != K_EMPTY && !could_target(t)) || d->locked) {
		if (d->kind != K_EMPTY) {
			if (ndrv == 1 && is_src(t)) {
				snprintf(note, sizeof(note), "That's the disk being copied. "
					 "Put in a blank disk now.");
				eject(t);
			} else
				out(t, 0);
		}
		st = S_NEED_DST;
		dst = t;
		snprintf(head, sizeof(head), "Insert a blank disk");
		snprintf(body, sizeof(body), "Put a blank disk of the same capacity in the %s: %s goes onto it. "
			 "Everything on it will be erased.", ndrv == 1 ? "drive" : dname(t), what(step));
		buttons(NULL, "Cancel");
		return 1;
	}
	if (d->kind != K_BLANK && !d->erase_ok) {
		st = S_CONFIRM;
		dst = t;
		snprintf(head, sizeof(head), "Erase this disk?");
		if (d->kind == K_MAC)
			snprintf(body, sizeof(body), "The disk in the %s is the Mac disk \"%s\". "
				 "Everything on it will be erased, to put %s on it.",
				 dname(t), d->name, what(step));
		else if (d->kind == K_OTHER)
			snprintf(body, sizeof(body), "The disk in the %s has something on it. "
				 "It will be erased, to put %s on it.", dname(t), what(step));
		else
			snprintf(body, sizeof(body), "The disk in the %s has a different Nugget Linux "
				 "on it. It will be erased, to put %s on it.", dname(t), what(step));
		buttons("Eject", "Install");
		return 1;
	}
	dst = t;
	return 0;
}

/* what's next, from what's in the drives */
static void plan(void)
{
	int i, s = -1;

	for (i = 0; i < ndrv; i++)
		if (is_src(i))
			s = i;
	if (s < 0) {
		/* make room for it: out with what can't be used */
		if (!nempty()) {
			int e = ndrv - 1;

			for (i = ndrv - 1; i >= 0; i--)
				if (!could_target(i))
					e = i;
			out(e, 1);
		} else if (ndrv == 1 || nempty() == 0)
			;
		else			/* a disk that can't be used, in the way */
			for (i = 0; i < ndrv; i++)
				if (dr[i].kind != K_EMPTY && !could_target(i))
					out(i, 1);
		st = S_NEED_SRC;
		snprintf(head, sizeof(head), "Insert %s", what(step));
		if (step == 1 && want == 1)
			snprintf(body, sizeof(body), "Put the single Nugget Linux disk (the shell, "
				 "on one disk) in %s.", where());
		else if (step == 1)
			snprintf(body, sizeof(body), "Put %s in %s. It's the disk that "
				 "starts Nugget Linux.", what(1), where());
		else
			snprintf(body, sizeof(body), "Put Nugget Linux Disk 2 in %s.", where());
		buttons(NULL, "Cancel");
		return;
	}
	src = s;
	if (step == 1) {
		memcpy(setid, dr[s].id, 4);
		ndisks = dr[s].has2 ? 2 : 1;
		snprintf(head, sizeof(head), "Insert %s", what(step));	/* (its name now) */
	}
	if (ndrv == 1 || !target_ok(1 - s))
		start_copy();
}

/* --- the copy --- */
static int free_pages(void)
{
	char m[512], *p;
	int fd = open("/proc/meminfo", O_RDONLY), n = 0;

	if (fd >= 0) {
		n = read(fd, m, sizeof(m) - 1);
		close(fd);
	}
	m[n > 0 ? n : 0] = 0;
	p = strstr(m, "MemFree:");
	return p ? atoi(p + 8) / 4 : 0;
}

static void free_bufs(void)
{
	while (nbuf)
		munmap(buf[--nbuf], CH);
}

static void copy_text(void)
{
	char pt[32] = "";

	if (parts > 1)
		snprintf(pt, sizeof(pt), " (part %d of %d)", part, parts);
	snprintf(head, sizeof(head), "Copying %s", what(step));
	if (verifying)
		snprintf(body, sizeof(body), "Verifying the new disk%s...", pt);
	else if (writing)
		snprintf(body, sizeof(body), "Writing the new disk%s...", pt);
	else
		snprintf(body, sizeof(body), "Reading %s%s...", what(step), pt);
	if (ndrv == 1)
		snprintf(body + strlen(body), sizeof(body) - strlen(body),
			 "\nLeave the disk in till NuggetInstall asks for the other one.");
	buttons(NULL, "Cancel");
}

static void begin_read(void)
{
	pa = nch * (part - 1) / parts;
	pb = nch * part / parts;
	writing = verifying = 0;
	st = S_COPY;
	copy_text();
	show();
	xfd = open(dev(src), O_RDONLY);
	if (xfd < 0 || macfd_size(xfd) != (long)nch * CH ||
	    lseek(xfd, (long)pa * CH, SEEK_SET) < 0)
		fail("The disk can't be read", NULL);
	pos = pa;
}

static void begin_write(void)
{
	writing = 1;
	verifying = 0;
	dr[dst].kind = K_COPY;		/* (shown as the new disk from now) */
	st = S_COPY;
	copy_text();
	show();
	xfd = open(dev(dst), O_RDWR);
	if (xfd < 0)
		fail("The new disk can't be written", NULL);
	else if (macfd_size(xfd) != (long)nch * CH)
		fail("The new disk has the wrong capacity",
		     "Use a disk of the same capacity as the disk being copied.");
	else if (macfd_copy_edge(xfd, (long)nch * CH, (long)pb * CH) < 0 ||
	         lseek(xfd, (long)pa * CH, SEEK_SET) < 0)
		fail("The new disk can't be written", NULL);
	pos = pa;
}

static void start_copy(void)
{
	int want = free_pages() - RESERVE, fd;

	note[0] = 0;
	writing = 0;
	/* the driver's buffers first (the first read takes them), then ours */
	fd = open(dev(src), O_RDONLY);
	if (fd < 0 || (nch = macfd_size(fd) / CH) <= 0 || nch > NCH ||
	    read(fd, first, CH) != CH) {
		if (fd >= 0)
			close(fd);
		fail("The disk can't be read", NULL);
		return;
	}
	close(fd);
	while (nbuf < nch && nbuf < want) {
		buf[nbuf] = mmap(NULL, CH, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
		if (buf[nbuf] == MAP_FAILED)
			break;
		nbuf++;
	}
	if (nbuf < (ndrv == 2 ? MINBUF2 : MINBUF)) {
		free_bufs();
		fail("Not enough memory", "There isn't enough free memory to copy the disk. "
		     "Close some programs and try again, or close the desktop and copy from the "
		     "text screen (the desktop starts again afterwards).");
		blab[2] = "Quit";
		blab[0] = "Close Desktop";
		show();
		return;
	}
	parts = (nch + nbuf - 1) / nbuf;
	part = 1;
	done_ops = 0;
	if (ndrv == 1 && parts > 1) {
		snprintf(note, sizeof(note), "Looking at the end of the disk...");
		show();
		note[0] = 0;
		srcsum = piece_sum(src, nch - 1);
	}
	begin_read();
}

static void disk_done(void)
{
	int i;

	free_bufs();
	if (ndrv == 2)
		eject(src);
	eject(dst);
	for (i = 0; i < ndrv; i++)
		draw_drive(i);
	if (step < ndisks) {
		step++;
		plan();
		snprintf(note, sizeof(note), "Disk 1 is done: label the new disk \"Nugget Linux "
			 "Disk 1\".");
		if (st == S_NEED_SRC && ndrv == 2 && nempty() == 2)
			snprintf(body, sizeof(body), "Put Nugget Linux Disk 2 in either drive, "
				 "and another blank disk in the other.");
		return;
	}
	st = S_DONE;
	snprintf(head, sizeof(head), "Nugget Linux is installed");
	if (ndisks == 2)
		snprintf(body, sizeof(body), "The new set is ready. Label the disks \"Nugget Linux "
			 "Disk 1\" and \"Nugget Linux Disk 2\". To start it, put Disk 1 in the "
			 "internal drive and turn the Mac on; it asks for Disk 2.");
	else
		snprintf(body, sizeof(body), "The new disk is ready: label it \"Nugget Linux\". "
			 "To start it, put it in the internal drive and turn the Mac on.");
	note[0] = 0;
	buttons("Quit", "Make Another");
}

/* one piece of the copy */
static void copy_piece(void)
{
	int n;

	if (verifying) {
		if (read(xfd, blk, CH) != CH || memcmp(blk, buf[pos - pa], CH)) {
			fail("The new disk did not verify", NULL);
			return;
		}
	} else {
		n = writing ? write(xfd, buf[pos - pa], CH) : read(xfd, buf[pos - pa], CH);
		if (n != CH) {
			fail(writing ? "The new disk can't be written" : "The disk can't be read", NULL);
			return;
		}
		done_ops++;
		if (done_ops % 4 == 0)
			draw_progress();
	}
	if (++pos < pb)
		return;
	if (writing && !verifying) {
		if (ioctl(xfd, FDFLUSH, 0) < 0) {
			fail("The new disk can't be written", NULL);
			return;
		}
		/* HD tracks are independently verified in the driver. */
		if (nch * CH != MACFD_HD_SIZE) {
			if (lseek(xfd, (long)pa * CH, SEEK_SET) < 0) {
				fail("The new disk can't be read", NULL);
				return;
			}
			pos = pa;
			verifying = 1;
			copy_text();
			show();
			return;
		}
	}
	if (writing && ndrv == 1 && part < parts)
		dstsum = piece_sum(dst, nch - 1);
	close(xfd);
	xfd = -1;
	draw_progress();
	if (!writing) {
		if (ndrv == 2) {
			begin_write();
			return;
		}
		eject(src);
		if (part == 1) {		/* (target_ok checks the disk) */
			target_ok(0);
			snprintf(head, sizeof(head), "Now insert a blank disk");
		} else {
			st = S_AGAIN_DST;
			snprintf(head, sizeof(head), "Insert the new disk again");
			snprintf(body, sizeof(body), "Put the disk you're installing on (the new "
				 "disk) back in the drive.");
			buttons(NULL, "Cancel");
		}
		show();
		return;
	}
	if (part < parts) {
		part++;
		if (ndrv == 2) {
			begin_read();
			return;
		}
		eject(dst);
		st = S_AGAIN_SRC;
		snprintf(head, sizeof(head), "Insert %s again", what(step));
		snprintf(body, sizeof(body), "Put %s (the disk being copied) back in the drive.",
			 what(step));
		buttons(NULL, "Cancel");
		show();
		return;
	}
	dr[dst].kind = K_COPY;
	disk_done();
	show();
}

/* the target, accepted: with one drive, its last piece first (to know it
 * from the disk copied when it comes back) */
static void target_ready(void)
{
	if (ndrv == 1) {
		if (parts > 1) {
			snprintf(note, sizeof(note), "Looking at the new disk...");
			show();
			note[0] = 0;
			dstsum = piece_sum(dst, nch - 1);
			if (dstsum == srcsum) {
				fail("The two disks are too similar",
				     "Insert a different target disk for a one-drive copy.");
				return;
			}
		}
		begin_write();
	} else
		start_copy();
}

static void fail(const char *h, const char *b)
{
	if (xfd >= 0)
		close(xfd);
	xfd = -1;
	free_bufs();
	st = S_FAILED;
	snprintf(head, sizeof(head), "%s", h);
	if (b)
		snprintf(body, sizeof(body), "%s", b);
	else if (writing)
		snprintf(body, sizeof(body), "Writing the new disk failed. If it's locked, unlock "
			 "it (slide its tab); otherwise try another disk.");
	else
		snprintf(body, sizeof(body), "%s couldn't be read: it may be damaged, or dirty. "
			 "Try again, or copy it from another set.", what(step));
	note[0] = 0;
	done_ops = 0;
	buttons("Quit", "Try Again");
	show();
}

/* --- disks coming in --- */
static void inserted(int i)
{
	int same;

	identify(i);
	switch (st) {
	case S_NEED_SRC:
	case S_NEED_DST:
		if (st == S_NEED_DST && ndrv == 1) {
			if (!target_ok(i))
				target_ready();
			break;
		}
		note[0] = 0;
		plan();
		break;
	case S_CONFIRM:
		break;
	case S_AGAIN_SRC:
	case S_AGAIN_DST:
		/* the disk copied and the new one start the same; the new one's
		 * end isn't copied yet */
		same = dr[i].kind != K_EMPTY && dr[i].bytes == (long)nch * CH &&
		       !memcmp(blk, first, CH);
		if (same && srcsum != dstsum) {
			long s = piece_sum(i, nch - 1);

			if (st == S_AGAIN_SRC && s != srcsum) {
				snprintf(note, sizeof(note), "That's the new disk. Put in %s, the disk "
					 "being copied.", what(step));
				same = 0;
			} else if (st == S_AGAIN_DST && s != dstsum) {
				snprintf(note, sizeof(note), "That's %s, the disk being copied. Put in "
					 "the new disk.", what(step));
				same = 0;
			}
		} else if (!same)
			snprintf(note, sizeof(note), st == S_AGAIN_SRC ? "That isn't %s." :
				 "That isn't the disk you're installing on.", what(step));
		if (same && st == S_AGAIN_DST && dr[i].locked) {
			snprintf(note, sizeof(note), "That disk is locked now. Unlock it (slide its "
				 "tab), and put it in again.");
			same = 0;
		}
		if (!same) {
			eject(i);
			break;
		}
		note[0] = 0;
		if (st == S_AGAIN_SRC)
			begin_read();
		else
			begin_write();
		break;
	}
}

/* every half second while waiting: disks in or out */
static void poll_drives(void)
{
	int i;

	for (i = 0; i < ndrv; i++) {
		int in = disk_in(i);

		if (in && dr[i].kind == K_EMPTY) {
			if (st == S_WELCOME || st == S_DONE || st == S_FAILED || st == S_CONFIRM) {
				identify(i);
				if (st == S_WELCOME && dr[i].kind == K_D1) {
					want = dr[i].has2 ? 2 : 1;
					welcome();
				}
			}
			else
				inserted(i);
			show();
		} else if (!in && dr[i].kind != K_EMPTY) {
			dr[i].kind = K_EMPTY;
			dr[i].erase_ok = 0;
			if ((st == S_NEED_SRC || st == S_NEED_DST || st == S_CONFIRM) &&
			    !(ndrv == 1 && done_ops))
				plan();
			show();
		}
	}
}

static void welcome(void)
{
	int n = free_pages() - RESERVE, p, i;

	st = S_WELCOME;
	ndisks = 0;
	snprintf(head, sizeof(head), "Welcome to NuggetInstall");
	snprintf(body, sizeof(body), "NuggetInstall copies Nugget Linux onto blank 800K or 1.44 MB "
		 "floppies (everything on them is erased). You can copy a single disk "
		 "or a two-disk set.\n");
	if (ndrv == 2)
		add("Each disk is copied from one drive to the other.");
	else {
		p = n >= MINBUF ? (MACFD_DD_SIZE / CH + n - 1) / n : 0;
		if (p == 1)
			add("With one drive, you'll swap each disk for its new copy once.");
		else if (p && p <= 3)
			snprintf(body + strlen(body), sizeof(body) - strlen(body),
				 "With one drive, you'll swap disks about %d times for each disk.",
				 2 * p - 1);
		else {
			/* the desktop leaves too little to copy through: the shell's
			 * installer, with it closed (nxfiles runs it, then it again) */
			if (p)
				snprintf(body + strlen(body), sizeof(body) - strlen(body),
					 "With one drive and the desktop open, that's about %d "
					 "swaps a disk. ", 2 * p - 1);
			else
				add("With one drive and the desktop open, there isn't "
				       "memory to copy through. ");
			add("Close Desktop copies from the text screen instead, with "
			       "far fewer.");
			note[0] = 0;
			buttons(p ? "Copy Here" : NULL, "Close Desktop");
			blab[2] = "Quit";
			return;
		}
	}
	note[0] = 0;
	buttons("Quit", "Begin");
}

static void bye(int code)
{
	int i;

	free_bufs();
	for (i = 0; i < ndrv; i++) {
		close(dr[i].fd);
		tell_desktop('M', dr[i].dev);
	}
	GrClose();
	exit(code);
}

/* the shell's installer in the desktop's place: the file manager runs
 * /tmp/.after-desktop once it's quit (and the server with it, and us) */
static time_t leaving;

static void leave_desktop(void)
{
	static const char cmd[] = "echo; nuggetinstall; echo 'Starting the desktop again...'; "
				  "exec desktop\n";
	DIR *d;
	struct dirent *de;
	int fd = open("/tmp/.after-desktop", O_WRONLY | O_CREAT | O_TRUNC, 0600);
	char path[32], comm[16];

	if (fd < 0)
		return;
	write(fd, cmd, sizeof(cmd) - 1);
	close(fd);
	free_bufs();
	st = S_LEAVING;
	snprintf(head, sizeof(head), "Closing the desktop");
	snprintf(body, sizeof(body), "Nugget Linux's installer starts on the text screen when "
		 "the desktop has closed. Type its answers there; the desktop comes back "
		 "when it's done.");
	note[0] = 0;
	buttons(NULL, NULL);
	show();
	leaving = time(NULL);
	/* Quit Desktop, as quitdesktop does (without a shell to run it) */
	if ((d = opendir("/proc"))) {
		while ((de = readdir(d)))
			if (de->d_name[0] >= '1' && de->d_name[0] <= '9') {
				snprintf(path, sizeof(path), "/proc/%s/comm", de->d_name);
				fd = open(path, O_RDONLY);
				if (fd < 0)
					continue;
				comm[read(fd, comm, sizeof(comm) - 1) & 15] = 0;
				close(fd);
				if (!strcmp(comm, "nxfiles\n"))
					kill(atoi(de->d_name), SIGTERM);
			}
		closedir(d);
	}
}

static void click(int b)
{
	const char *l = blab[b];

	if (!l)
		return;
	if (!strcmp(l, "Quit") || !strcmp(l, "Cancel"))
		bye(0);
	if (!strcmp(l, "Close Desktop")) {
		leave_desktop();
	} else if (!strcmp(l, "Begin") || !strcmp(l, "Copy Here")) {
		step = 1;
		ndisks = 0;
		plan();
	} else if (!strcmp(l, "Make Another")) {	/* (the choice again) */
		step = 1;
		welcome();
	} else if (!strcmp(l, "Try Again")) {
		note[0] = 0;
		if (ndrv == 1) {
			eject(0);
			plan();
		} else {
			if (writing)
				eject(dst);
			plan();
		}
	} else if (!strcmp(l, "Install")) {	/* (onto the disk shown: erased) */
		dr[dst].erase_ok = 1;
		if (ndrv == 1 && done_ops)
			target_ready();
		else
			plan();
	} else if (!strcmp(l, "Eject")) {
		eject(dst);
		if (ndrv == 1 && done_ops)
			target_ok(dst);
		else
			plan();
	}
	show();
}

static int on_button(int x, int y)
{
	int i;

	for (i = 0; i < 3; i++)
		if (blab[i] && x >= bx(i) && x < bx(i) + BW && y >= BY && y < BY + BH)
			return i;
	return -1;
}

int main(int argc, char **argv)
{
	GR_EVENT ev;
	GR_FONT_INFO fi;
	GR_FONT_ID font;
	int i, ch;
	struct stat sb;

	(void)argc;
	(void)argv;
	if (!(V = calloc(1, sizeof(*V))))
		return 1;
	/* (pages: malloc's header would make each take two) */
	first = mmap(NULL, CH, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
	blk = mmap(NULL, CH, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
	buf = malloc(NCH * sizeof(*buf));
	if (first == MAP_FAILED || blk == MAP_FAILED || !buf || GrOpen() < 0)
		return 1;
	font = GrCreateFontEx(GR_FONT_SYSTEM_VAR, 0, 0, NULL);
	GrGetFontInfo(font, &fi);
	fh = fi.height;
	gc = GrNewGC();
	GrSetGCFont(gc, font);
	GrSetGCUseBackground(gc, GR_FALSE);
	srand(time(NULL) ^ getpid());
	next_fact();
	/* the drives there are (fd1 only with an external drive), left to us */
	for (i = 0; i < 2; i++) {
		devname[7] = '0' + i;
		if (stat(devname, &sb) < 0)
			continue;
		tell_desktop('U', i);
		dr[ndrv].dev = i;
		dr[ndrv].fd = open(devname, O_RDONLY | O_NONBLOCK);
		if (dr[ndrv].fd < 0) {
			tell_desktop('M', i);
			continue;
		}
		ndrv++;
	}
	if (!ndrv) {
		st = S_NODRIVE;
		snprintf(head, sizeof(head), "No floppy drives");
		snprintf(body, sizeof(body), "NuggetInstall found no floppy drive to use.");
		buttons(NULL, "Quit");
	} else {
		for (i = 0; i < ndrv; i++) {
			identify(i);
			if (dr[i].kind == K_D1)	/* (what's in the drive, chosen) */
				want = dr[i].has2 ? 2 : 1;
		}
		welcome();
	}
	/* the window once there's what to show in it: drawn as it's exposed */
	win = GrNewWindowEx(GR_WM_PROPS_APPWINDOW | GR_WM_PROPS_NORESIZE, "NuggetInstall",
			    GR_ROOT_WINDOW_ID, (512 - W - 2) / 2, 20 + (342 - 20 - H - 22) / 2,
			    W, H, WHITE);
	GrSelectEvents(win, GR_EVENT_MASK_EXPOSURE | GR_EVENT_MASK_BUTTON_DOWN |
		       GR_EVENT_MASK_BUTTON_UP | GR_EVENT_MASK_KEY_DOWN | GR_EVENT_MASK_CLOSE_REQ);
	GrMapWindow(win);
	GrSetFocus(win);
	for (;;) {
		if (st == S_COPY) {		/* (a piece between events) */
			GrGetNextEventTimeout(&ev, GR_TIMEOUT_POLL);
			if (ev.type == GR_EVENT_TYPE_TIMEOUT || ev.type == GR_EVENT_TYPE_NONE) {
				int f = fact;

				copy_piece();
				next_fact();
				if (f != fact)
					show();
				continue;
			}
		} else
			GrGetNextEventTimeout(&ev, 500);
		switch (ev.type) {
		case GR_EVENT_TYPE_TIMEOUT:
			if (st == S_NODRIVE)
				break;
			{
				int f = fact;

				next_fact();
				if (f != fact)
					show();
			}
			if (st == S_LEAVING) {
				if (time(NULL) - leaving > 90) {
					unlink("/tmp/.after-desktop");
					welcome();
					snprintf(note, sizeof(note), "The desktop didn't close "
						 "(a document still open?).");
					show();
				}
				break;
			}
			blink = !blink;
			poll_drives();
			for (i = 0; i < ndrv && exposed; i++)
				if (wants_disk(i))
					draw_arrow_down(box_x(i) + DW / 2, DY - 16, !blink);
			GrFlush();
			break;
		case GR_EVENT_TYPE_EXPOSURE:
			if (ev.exposure.wid == win) {
				exposed = 1;
				draw_all();
			}
			break;
		case GR_EVENT_TYPE_BUTTON_DOWN:
			if ((i = on_choice(ev.button.x, ev.button.y))) {
				want = i;
				welcome();
				show();
				break;
			}
			held = on_button(ev.button.x, ev.button.y);
			if (held >= 0)
				draw_button(held);
			break;
		case GR_EVENT_TYPE_BUTTON_UP:
			if (held >= 0) {
				int b = held;

				held = -1;
				draw_button(b);
				if (on_button(ev.button.x, ev.button.y) == b)
					click(b);
			}
			break;
		case GR_EVENT_TYPE_KEY_DOWN:
			ch = ev.keystroke.ch;
			if (ch == '\r' || ch == '\n')
				click(1);
			else if (ch == 27 || ((ev.keystroke.modifiers & MWKMOD_CTRL) &&
				 (cmd_letter(ch) == 'q' || cmd_letter(ch) == 'w')))
				bye(0);
			break;
		case GR_EVENT_TYPE_CLOSE_REQ:
			bye(0);
		}
	}
}
