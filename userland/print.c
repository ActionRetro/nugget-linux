// SPDX-License-Identifier: GPL-2.0
/*
 * print: a file on an ImageWriter or ImageWriter II plugged into the Mac, or
 * on an AirPrint printer on the network (airprint.c).
 *
 *   print [-d DEVICE] [-x] [-n COPIES] FILE      (or "-": what's piped in)
 *   print -p NAME [-n COPIES] FILE     a printer on the network, by its name
 *   print -a ADDRESS [-n COPIES] FILE  or where it is: 10.0.1.2, or with more
 *                                      than one there, as -l says
 *   print -l [ADDRESS]                 the printers there are
 *
 * FILE is a MacPaint document, a PBM (P4) or text. Text goes as characters,
 * in the printer's own letters: a page is 4 KB at most, seconds. Pictures go
 * a strip of 8 rows at a time, 72 dots an inch both ways, as the screen is:
 * a MacPaint page is 51,840 bytes, about a minute at the printer's 9600.
 *
 * Paper loaded as the printer's manual says, its edge under the paper bail,
 * starts an inch down the sheet: so no margin is added at the top, and text
 * ends half an inch above the bottom. (All this the ImageWriter on a port's.)
 *
 * The port is the printer port unless -d names another. The printer, with
 * its 2 KB of memory, says "wait" with its ready line (the Mac's handshake
 * input: CRTSCTS), as it's sold, or with XOFF, if its switches are set so:
 * we heed both, and nobody need know which. A port that can't watch the line
 * is refused; -x is for one, or a cable without it: XOFF alone, then.
 *
 * One at a time on a port: another waits its turn. Not on the port that's
 * the kernel's console: its messages would land in the page.
 *
 * As Nugget's other commands: no stdio, no malloc.
 */
#define _DEFAULT_SOURCE
#define _DARWIN_C_SOURCE
#include <string.h>
#include <fcntl.h>
#include <unistd.h>
#include <errno.h>
#include <signal.h>
#include <stddef.h>
#include <termios.h>
#include <poll.h>
#include <sys/ioctl.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/un.h>
#include "print.h"

#ifndef CONSOLES
#define CONSOLES	"/proc/consoles"
#endif

#define STRIPS	(ROWS / 8)	/* a page's: 10 inches (then a form feed) */
#define LINES	57		/* 9.5 inches: of the 66, the first 6 are above the head */
#define STALL	10		/* seconds of nothing taken before we say so */
#ifndef GIVE_UP
#define GIVE_UP	300		/* and before we stop, if there's nobody to say it to */
#endif

static int out = -1, stalled;
static int net;				/* a printer on the network, not the port */
volatile sig_atomic_t stop;		/* Control-C: once, the page is ended; twice, now */
const char *nag = "the printer isn't taking anything. Is it on, with SELECT lit?";

void say(const char *s) { if (write(2, s, strlen(s)) < 0) return; }

void second(void) { poll(0, 0, 1000); }

void die(const char *s)
{
	if (out >= 0)
		tcflush(out, TCOFLUSH);
	say("print: "), say(s), say("\n");
	_exit(1);
}

static void on_int(int sig) { (void)sig; stop++; }

/* ---- the port ---- */

/* a second gone by with nothing taken (t of them so far) */
void waited(int t)
{
	struct pollfd e = { 2, POLLOUT, 0 };

	if (stop > 1 || (stop && stalled))
		die("stopped");
	if (t >= GIVE_UP && poll(&e, 1, 0) > 0 && (e.revents & ~POLLOUT))
		die("stopped");		/* (its window closed, or its Chooser gone) */
	if (t == STALL) {
		stalled = 1;
		say("print: "), say(nag), say("\n");
	}
}

void moving(void)
{
	if (stalled)
		say("print: the printer is going again\n");
	stalled = 0;
}

static void put(const void *v, int n)
{
	const u8 *p = v;
	int t = 0;

	while (n > 0) {
		int k = write(out, p, n);

		if (k > 0) {
			p += k, n -= k;
			moving(), t = 0;
			continue;
		}
		if (k < 0 && errno != EAGAIN && errno != EINTR)
			die("can't write to the port");
		{
			struct pollfd w = { out, POLLOUT, 0 };

			if (poll(&w, 1, 1000) <= 0)
				t++;
			waited(t);
		}
	}
}

static void puts_(const char *s) { put(s, strlen(s)); }

/* all of it gone to the printer, however long it makes us wait */
static void drain(void)
{
	int n, was = -1, t = 0;

	for (;;) {
		if (ioctl(out, TIOCOUTQ, &n) < 0)
			die("the port stopped before the end of the page");
		if (n != was && was >= 0)
			moving();
		if (!n)
			break;
		t = n == was ? t + 1 : 0;
		was = n;
		second();
		waited(t);
	}
	while (tcdrain(out) < 0) {	/* (the last byte, in the chip) */
		if (errno != EINTR)
			die("the port stopped before the end of the page");
		waited(0);
	}
}

/* the tty's number, "4:65", whatever name it was opened by */
static void number(int fd, char *s)
{
	char *p = s + 12;
	int v[2], i;
#ifdef TIOCGDEV
	unsigned d;

	if (ioctl(fd, TIOCGDEV, &d) < 0)
		die("that isn't a serial port");
	v[0] = d >> 8 & 0xfff, v[1] = (d & 0xff) | (d >> 12 & 0xfff00);
#else
	struct stat st;			/* (not Linux: the tests) */

	fstat(fd, &st);
	v[0] = major(st.st_rdev), v[1] = minor(st.st_rdev);
#endif
	*p = 0;
	for (i = 1; i >= 0; i--) {
		do
			*--p = '0' + v[i] % 10;
		while (v[i] /= 10);
		if (i)
			*--p = ':';
	}
	memmove(s, p, strlen(p) + 1);
}

/* the kernel's console? (a line of it each: "ttyS0  -W- (E  p  )  4:64") */
static int console(const char *num)
{
	char s[256], m[16] = " ";
	int fd = open(CONSOLES, O_RDONLY), n;

	if (fd < 0)
		return 0;
	n = read(fd, s, sizeof(s) - 1);
	close(fd);
	s[n > 0 ? n : 0] = 0;
	strcat(strcat(m, num), "\n");
	return strstr(s, m) != 0;
}

/* the port ours, once whoever has it is done: a socket by its name, which
 * the kernel lets one have, and takes back however we end */
static void take(const char *num)
{
	struct sockaddr_un a;
	int s = socket(AF_UNIX, SOCK_DGRAM, 0), waits = 0;

	memset(&a, 0, sizeof(a));
	a.sun_family = AF_UNIX;
	strcat(strcpy(a.sun_path + 1, "print "), num);	/* (its first byte 0: no file) */
	while (bind(s, (struct sockaddr *)&a,
		    offsetof(struct sockaddr_un, sun_path) + 1 + strlen(a.sun_path + 1)) < 0) {
		if (errno != EADDRINUSE)
			die("there isn't enough memory to start");
		if (stop)
			die("stopped");
		if (!waits++)
			say("print: waiting for the page before it\n");
		second();
	}
	if (waits)
		say("print: its turn\n");
}

static void port(const char *dev, int noline)
{
	struct termios t;
	char num[16];
	int fd = open(dev, O_RDWR | O_NOCTTY | O_NONBLOCK), ld = 0;

	if (fd < 0)
		die(errno == EBUSY ? "the port is in use" : "can't open the port");
	if (tcgetattr(fd, &t) < 0)
		die("that isn't a serial port");
	number(fd, num);
	if (console(num))
		die("Nugget uses that port itself");
	take(num);
#ifdef TIOCGETD
	if (ioctl(fd, TIOCGETD, &ld) < 0 || ld != 0)
		die("the port is in use (SLIP?)");
#endif
	out = fd;			/* (ours: till now, not ours to flush) */
	t.c_iflag = IXON;
	t.c_oflag = 0;
	t.c_lflag = 0;
	t.c_cflag = CS8 | CREAD | CLOCAL | (noline ? 0 : CRTSCTS);
	t.c_cc[VMIN] = 1, t.c_cc[VTIME] = 0;
	t.c_cc[VSTART] = 0x11, t.c_cc[VSTOP] = 0x13;
	cfsetispeed(&t, B9600);
	cfsetospeed(&t, B9600);
	if (tcsetattr(out, TCSANOW, &t) < 0 || tcgetattr(out, &t) < 0)
		die("can't set the port up");
	if (!noline && !(t.c_cflag & CRTSCTS))
		die("this port can't tell when the printer is full.\n"
		    "Set the printer to XON/XOFF, and use print -x");
}

/* a page before this one cut off in the middle of a picture's strip leaves
 * the printer counting its bytes, and it would take ours for them: enough
 * of nothing to finish any strip, and Control-X, that line forgotten */
static void sync_(void)
{
	static const u8 nul[128];
	int i;

	for (i = 0; i < 1280; i += sizeof(nul))
		put(nul, sizeof(nul));
	put("\030", 1);
}

/* ---- the file ---- */

static int in = -1, inn, inat, ended;
static int cut;			/* a picture that ends early, or makes no sense */
static int unread;		/* a disk error */
static u8 ibuf[512];

/* more of it, after the n there are: how much there is now */
static int fill(int n)
{
	int k;

	do
		k = ended || stop > 1 ? 0 : read(in, ibuf + n, sizeof(ibuf) - n);
	while (k < 0 && errno == EINTR && !stop);
	if (k <= 0)
		ended = 1;
	if (k < 0 && errno != EINTR)
		unread = 1;
	return n + (k > 0 ? k : 0);
}

static int get(void)
{
	if (inat == inn) {
		inat = 0;
		if (!(inn = fill(0)))
			return -1;
	}
	return ibuf[inat++];
}

/* ---- pictures ---- */

static u8 strip[8][RB], cols[DOTS];
static int nrow, owed, nstrip;	/* owed: line feeds not sent yet */

/* a strip's rows, turned into its 576 columns (the top row bit 0); the dots
 * to send, the white at its right left off */
static int turn(void)
{
	int x, r, n = 0;

	memset(cols, 0, sizeof(cols));
	for (r = 0; r < nrow; r++) {
		const u8 *s = strip[r];
		u8 *c = cols, bit = 1 << r;

		for (x = 0; x < RB; x++, c += 8) {
			u8 v = *s++;

			if (!v)
				continue;
			if (v & 0x80) c[0] |= bit;
			if (v & 0x40) c[1] |= bit;
			if (v & 0x20) c[2] |= bit;
			if (v & 0x10) c[3] |= bit;
			if (v & 0x08) c[4] |= bit;
			if (v & 0x04) c[5] |= bit;
			if (v & 0x02) c[6] |= bit;
			if (v & 0x01) c[7] |= bit;
			if (8 * x + 8 > n)
				n = 8 * x + 8;
		}
	}
	while (n && !cols[n - 1])
		n--;
	return n;
}

static void pic_start(void)
{
	if (get() < 0)
		die("there's no picture in that file");
	inat--;				/* (a look at it) */
	nrow = owed = nstrip = 0;
	if (net)
		return;
	puts_("\033c\033n\033T16");	/* as switched on; 72 dots an inch; a line feed, 8 dots */
}

static void strip_out(void)
{
	char h[6] = "\033G";
	int n;

	if (!nrow)
		return;
	if (nstrip == STRIPS) {
		put("\f", 1);
		nstrip = owed = 0;
	}
	if ((n = turn())) {
		while (owed)		/* (only now: none after the last strip) */
			put("\n", 1), owed--;
		h[2] = '0', h[3] = '0' + n / 100, h[4] = '0' + n / 10 % 10, h[5] = '0' + n % 10;
		put(h, 6);
		put(cols, n);
		put("\r", 1);
	}
	owed++, nstrip++;
	nrow = 0;
}

static void row_done(void)
{
	if (net)
		air_row(strip[0]), nstrip = 1;
	else if (++nrow == 8)
		strip_out();
}

static void pic_end(void)
{
	strip_out();
	if (nstrip && net)
		air_page();
	else if (nstrip)		/* (not one row: no sheet) */
		put("\f", 1);
}

static void macpaint(void)		/* 576 x 720, PackBits'd by rows after 512 bytes */
{
	int y, i, k, c, n;

	for (i = 0; i < 512; i++)
		get();
	pic_start();
	for (y = 0; y < 720 && !stop && !cut; y++) {
		u8 *r = strip[nrow];

		for (i = 0; i < RB; i += n) {
			c = get();
			n = c < 128 ? c + 1 : c > 128 ? 257 - c : 0;
			if (c < 0 || n > RB - i) {
				cut = 1;
				memset(r + i, 0, RB - i);
				break;
			}
			if (c > 128) {
				if ((c = get()) < 0)
					c = 0, cut = 1;
				memset(r + i, c, n);
			} else
				for (k = 0; k < n; k++) {
					if ((c = get()) < 0)
						c = 0, cut = 1;
					r[i + k] = c;
				}
		}
		if (!cut || i)
			row_done();
	}
	pic_end();
}

static int white(int c) { return c == ' ' || (c >= '\t' && c <= '\r'); }

/* the file's start, a PBM's (P4, width, height, one space): its length,
 * and the two; else 0 */
static int pbm_head(int *v)
{
	int i = 2, k, was;

	if (inn < 3 || ibuf[0] != 'P' || ibuf[1] != '4')
		return 0;
	for (k = 0; k < 2; k++) {
		for (was = i; i < inn && (white(ibuf[i]) || ibuf[i] == '#'); )
			if (ibuf[i++] == '#')
				while (i < inn && ibuf[i] != '\n')
					i++;
		if (i == was)
			break;
		for (was = i, v[k] = 0; i < inn && ibuf[i] >= '0' && ibuf[i] <= '9'; i++)
			if (v[k] < 100000)
				v[k] = v[k] * 10 + ibuf[i] - '0';
		if (i == was)
			break;
	}
	if (i == (int)sizeof(ibuf))	/* (a long comment: not text, though) */
		die("not a picture I can read");
	return k == 2 && i < inn && white(ibuf[i]) ? i + 1 : 0;
}

static void pbm(int start, int w, int h)
{
	int i, c;

	inat = start;
	if (w <= 0 || h <= 0 || w >= 100000 || h >= 100000)
		die("not a picture I can read");
	if (w > DOTS)
		say("print: wider than 8 inches: its right edge is left off\n");
	pic_start();
	while (h-- && !stop && !cut) {
		u8 *r = strip[nrow];

		memset(r, 0, RB);
		for (i = 0; i < (w + 7) >> 3; i++)
			if ((c = get()) < 0) {
				cut = 1;
				break;
			} else if (i < RB)
				r[i] = c;
		if (w < DOTS && (w & 7))
			r[w >> 3] &= 0xff << (8 - (w & 7));
		if (!cut || i)
			row_done();
	}
	pic_end();
}

/* ---- text ---- */

/* a Mac's own characters, as near as the printer's have */
static int plain(int c)
{
	switch (c) {
	case 0xd2: case 0xd3: return '"';
	case 0xd4: case 0xd5: return '\'';
	case 0xd0: case 0xd1: return '-';
	case 0xa5: return '*';
	case 0xca: return ' ';
	}
	return c >= 32 && c < 127 ? c : '?';
}

/* the next line, its length: -1 the end, -2 a new page (one too long goes on
 * at a word, on the next) */
static int line(char *s)
{
	static char rest[COLS];		/* (that word, as far as it's read) */
	static int held = -1, nrest;
	int n = nrest, c, k, spaces = 0;

	nrest = 0;
	if (!s) {			/* (the file from its start again) */
		held = -1;
		return 0;
	}
	memcpy(s, rest, n);
	for (;;) {
		if (held >= 0)
			c = held, held = -1;
		else
			c = get();
		if (c < 0)
			return n ? n : -1;
		if (c == '\f') {
			if (!n)
				return -2;
			held = c;
			return n;
		}
		if (c == '\r') {	/* (a Mac's line end, or CR LF) */
			if ((c = get()) != '\n')
				held = c;
			return n;
		}
		if (c == '\n')
			return n;
		if (n == COLS) {
			if (c == ' ' || c == '\t') {
				spaces = 1;
				continue;
			}
			held = c;
			for (k = n; k && s[k - 1] != ' '; k--)
				;
			c = n - k;
			while (k && s[k - 1] == ' ')
				k--;
			if (spaces || !k)	/* (it ends here anyway; or it's all one word) */
				return n;
			memcpy(rest, s + n - c, nrest = c);
			return k;
		}
		if (c == '\t')
			do s[n++] = ' '; while ((n & 7) && n < COLS);
		else
			s[n++] = plain(c);
	}
}

static void text(void)
{
	char s[COLS + 2];
	int n = line(0), l, full = 1, lines = net ? AIR_LINES : LINES;

	while (n != -1 && !stop) {
		for (l = 0; l < lines && !stop; l++) {
			if ((n = line(s)) < 0)
				break;
			if (!l && !net)	/* (no page until there's a line for it) */
				puts_("\033c\033N\033A");	/* 10 letters, 6 lines an inch */
			while (n && s[n - 1] == ' ')
				n--;
			if (net) {
				air_text(s, n);
				continue;
			}
			s[n++] = '\r', s[n++] = '\n';
			put(s, n);
		}
		/* (a new page asked for at the top of one: a blank one, but not
		 * at the file's start, or where a full page has just ended) */
		if ((l || (n == -2 && !full)) && net)
			air_page();
		else if (l || (n == -2 && !full))
			put("\f", 1);
		full = l == lines;
	}
}

/* the file from its start: -1 nothing there, 0 text, 1 MacPaint, else a
 * PBM whose picture starts there */
static int start(int *size)
{
	inn = inat = ended = 0;
	while (!ended && inn < (int)sizeof(ibuf))	/* (a pipe's comes in bits) */
		inn = fill(inn);
	return !inn ? -1 : !ibuf[0] ? 1 : pbm_head(size);
}

/* it, COPIES times, from where it's just been looked at (kind: start's) */
static void run(int kind, int *size, int copies)
{
	for (;;) {
		if (kind > 1)
			pbm(kind, size[0], size[1]);
		else if (kind)
			macpaint();
		else
			text();
		if (stop || cut || unread || !--copies)
			return;
		lseek(in, 0, SEEK_SET);
		if ((kind = start(size)) < 0) {
			unread = 1;
			return;
		}
	}
}

/* its pages, which a printer on the network is told first; 0, not known */
static long pages(int kind, int *size)
{
	long n;

	if (kind)
		return kind == 1 ? 1 : ((long)size[1] + ROWS - 1) / ROWS;
	if (lseek(in, 0, SEEK_CUR) < 0)
		return 0;
	air_count(1);
	text();
	n = air_count(0);
	lseek(in, 0, SEEK_SET);
	start(size);
	return n;
}

static void over(const char *done)
{
	say(stop ? "Stopped\n" :
	    unread ? "print: the file couldn't be read to its end: only part of it was printed\n" :
	    cut ? "print: the picture is damaged: only part of it was printed\n" : done);
	_exit(stop || cut || unread);
}

int main(int argc, char **argv)
{
	const char *dev = "/dev/ttyS1", *file = 0, *where = 0, *who = 0, *base;
	struct sigaction sa;
	int i, noline = 0, copies = 1, size[2] = { 0, 0 }, list = 0;
	long n;

	while ((i = open("/dev/null", O_RDWR)) >= 0 && i < 3)
		;			/* (0 to 2 taken: the port mustn't be where we talk) */
	close(i);
	for (i = 1; i < argc; i++)
		if (!strcmp(argv[i], "-x"))
			noline = 1;
		else if (!strcmp(argv[i], "-l"))
			list = 1;
		else if (!strcmp(argv[i], "-d") && i + 1 < argc)
			dev = argv[++i];
		else if (!strcmp(argv[i], "-p") && i + 1 < argc)
			who = argv[++i];
		else if (!strcmp(argv[i], "-a") && i + 1 < argc)
			where = argv[++i];
		else if (!strcmp(argv[i], "-n") && i + 1 < argc) {
			const char *p = argv[++i];

			for (copies = 0; *p >= '0' && *p <= '9' && copies < 100; p++)
				copies = copies * 10 + *p - '0';
			if (*p || copies < 1 || copies > 99)
				die("copies: 1 to 99");
		} else
			file = argv[i];

	memset(&sa, 0, sizeof(sa));
	sa.sa_handler = on_int;
	sigaction(SIGINT, &sa, 0);
	sigaction(SIGTERM, &sa, 0);
	sa.sa_handler = SIG_IGN;
	sigaction(SIGPIPE, &sa, 0);
	net = list || who || where;
	if (net)
		nag = "the printer isn't answering. Is it on?";
	if (list) {
		air_list(file);
		_exit(0);
	}
	if (!file)
		die("usage: print [-n COPIES] [-d DEVICE] [-x] FILE\n"
		    "       print [-n COPIES] -p NAME | -a ADDRESS FILE\n"
		    "       print -l [ADDRESS]");
	in = strcmp(file, "-") ? open(file, O_RDONLY) : 0;
	if (in < 0 || (i = start(size)) < 0)
		die("can't read the file, or nothing is in it");
	if (copies > 1 && lseek(in, 0, SEEK_CUR) < 0)
		die("what's piped in can be printed only once");
	if (!net) {
		port(dev, noline);
		sync_();
		run(i, size, copies);
		drain();
		over("Printed\n");
	}
	air_to(where, who);
	base = strrchr(file, '/') ? strrchr(file, '/') + 1 : file;
	n = pages(i, size);
	for (;;) {
		air_start(n * copies, strcmp(base, "-") ? base : "Nugget");
		run(i, size, copies);
		if (!air_end())
			break;
		if (lseek(in, 0, SEEK_SET) < 0 || (i = start(size)) < 0)	/* (it was busy) */
			die("the printer is busy: try again in a minute");
	}
	over("Sent\n");
}
