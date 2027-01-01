// SPDX-License-Identifier: GPL-2.0
/*
 * airprint: print's way to a printer on the network, any that does AirPrint
 * (print.c reads the file, and says what's happening).
 *
 * Found by one question to the whole network (mDNS, from an ordinary port,
 * so each printer answers straight back to us: RFC 6762, 6.7). Asked of one
 * address instead it gets the same answer, so where a network doesn't pass
 * the first kind on, the printer's address does.
 *
 * The page goes by IPP, over HTTP, as AirPrint's own picture format (URF):
 * 8-bit gray, rows PackBits'd, a row that repeats sent once. The printer
 * says how many dots an inch it has and how big its paper is, and each of
 * our dots (72 an inch) is a whole number of its own both ways: patterns
 * stay even, as the LaserWriter's driver kept them, and the page comes out
 * 4% smaller at 300. Text is drawn here, in the terminal's letters.
 *
 * Nothing of the page is kept: it's sent as it's made. No stdio, no malloc.
 */
#define _DEFAULT_SOURCE
#define _DARWIN_C_SOURCE
#include <string.h>
#include <fcntl.h>
#include <unistd.h>
#include <errno.h>
#include <poll.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <netinet/in.h>
#include "print.h"
#include "font6x13.h"

#define OFF	"the network isn't connected (Settings, Network)"

struct where { u8 ip[4]; int port; char path[64]; };
static struct where at;

static char *num(char *p, long v)	/* v in decimal at p; its end */
{
	char b[12];
	int i = 0;

	do
		b[i++] = '0' + v % 10;
	while (v /= 10);
	while (i)
		*p++ = b[--i];
	*p = 0;
	return p;
}

static void gone(void)
{
	say("Stopped\n");
	_exit(1);
}

static int has(const char *s, const char *w)	/* w in s, either case */
{
	int i;

	for (; *s; s++) {
		for (i = 0; w[i] && (s[i] | 32) == (w[i] | 32); i++)
			;
		if (!w[i])
			return 1;
	}
	return !*w;
}

/* ---- the connection ---- */

static int sock = -1, hung;	/* hung: it won't take more (it may have said why) */
#define CHUNK	1440		/* with its size and its end, one full packet: each is dear here */
static u8 out[6 + CHUNK + 2];
static int outn;

static void ready(int ev)
{
	struct pollfd w = { sock, ev, 0 };
	int t = 0;

	while (poll(&w, 1, 1000) <= 0) {
		if (stop)
			gone();
		waited(++t);
	}
	moving();
}

static int dial(void)		/* 0, or -1: nothing there */
{
	struct sockaddr_in a;
	struct pollfd w;
	socklen_t n = sizeof(int);
	int e = 0, t = 0;

	memset(&a, 0, sizeof(a));
	a.sin_family = AF_INET;
	a.sin_port = htons(at.port);
	memcpy(&a.sin_addr, at.ip, 4);
	sock = socket(AF_INET, SOCK_STREAM, 0);
	if (sock < 0)
		die("there isn't enough memory to start");
	fcntl(sock, F_SETFL, O_NONBLOCK);
	hung = outn = 0;
	if (connect(sock, (struct sockaddr *)&a, sizeof(a)) == 0)
		return 0;
	if (errno == ENETUNREACH)
		die(OFF);
	if ((e = errno) == EINPROGRESS) {
		w.fd = sock, w.events = POLLOUT;
		while (poll(&w, 1, 1000) <= 0) {
			if (stop)
				gone();
			if (++t == 10)
				break;
		}
		e = ETIMEDOUT;
		if (t < 10)
			getsockopt(sock, SOL_SOCKET, SO_ERROR, &e, &n);
	}
	if (!e)
		return 0;
	close(sock);
	return -1;
}

static void raw(const void *v, int n)
{
	const u8 *p = v;

	while (n > 0 && !hung) {
		int k = write(sock, p, n);

		if (k > 0)
			p += k, n -= k;
		else if (k < 0 && errno != EAGAIN && errno != EINTR)
			hung = 1;
		else
			ready(POLLOUT);
	}
}

static void raws(const char *s) { raw(s, strlen(s)); }

static void flush(void)
{
	static const char hex[] = "0123456789abcdef";

	if (!outn)
		return;
	out[0] = '0';
	out[1] = hex[outn >> 8 & 15];
	out[2] = hex[outn >> 4 & 15];
	out[3] = hex[outn & 15];
	out[4] = '\r', out[5] = '\n';
	out[6 + outn] = '\r', out[7 + outn] = '\n';
	raw(out, outn + 8);
	outn = 0;
}

static void put(const void *v, int n)
{
	const u8 *p = v;

	while (n > 0) {
		int k = CHUNK - outn < n ? CHUNK - outn : n;

		memcpy(out + 6 + outn, p, k);
		outn += k, p += k, n -= k;
		if (outn == CHUNK)
			flush();
	}
}

static void put8(int v) { u8 b = v; put(&b, 1); }
static void put16(int v) { put8(v >> 8); put8(v); }
static void put32(long v) { put16(v >> 16 & 0xffff); put16(v & 0xffff); }

static u8 rb[256];
static int rn, ra;
static long left;		/* of this chunk of the answer; -1: it isn't in chunks */

static int rd(void)
{
	while (ra == rn) {
		int k = read(sock, rb, sizeof(rb));

		if (!k || (k < 0 && errno != EAGAIN && errno != EINTR))
			return -1;
		if (k < 0)
			ready(POLLIN);
		else
			rn = k, ra = 0;
	}
	return rb[ra++];
}

static int body(void)
{
	if (!left) {
		int c, d = 0;

		while ((c = rd()) == '\r' || c == '\n')
			;
		for (; c >= 0 && c != '\n'; c = rd()) {
			if (c == ';' || c == ' ')
				d = 1;		/* (an extension: not digits) */
			if (d || c == '\r' || left > 0xfffff)
				continue;
			left = left * 16 + (c <= '9' ? c - '0' : (c | 32) - 'a' + 10);
		}
		if (left <= 0) {
			left = 0;
			return -1;
		}
	}
	if (left > 0)
		left--;
	return rd();
}

/* ---- IPP ---- */

#define PRINT_JOB	2
#define GET_ATTRS	11
#define BUSY		0x507

/* what a printer says of itself */
static struct {
	int res, state;			/* dots an inch, the fewest; 3 idle, 4 at work, 5 stopped */
	long w, h, top;			/* its paper and what it can't reach there, 1/2540 inch */
	char says[64], info[64];
} pr;

static void attr(int tag, const char *name, const char *val)
{
	put8(tag);
	put16(strlen(name)), put(name, strlen(name));
	put16(strlen(val)), put(val, strlen(val));
}

static char *spell(char *s, const struct where *w)	/* 10.0.1.2:631/ipp/print */
{
	int i;

	for (i = 0; i < 4; i++)
		s = num(s, w->ip[i]), *s++ = i < 3 ? '.' : ':';
	s = num(s, w->port);
	*s++ = '/';
	return strcpy(s, w->path);
}

static void request(int op)		/* its start, to `out` (not sent: it's short) */
{
	char uri[6 + 24 + 64] = "ipp://";

	spell(uri + 6, &at);
	put16(0x0200), put16(op), put32(1);	/* IPP 2.0 */
	put8(1);
	attr(0x47, "attributes-charset", "utf-8");
	attr(0x48, "attributes-natural-language", "en-us");
	attr(0x45, "printer-uri", uri);
	attr(0x42, "requesting-user-name", "nugget");
}

static void post(int len)		/* HTTP's; len -1: in chunks */
{
	char w[24 + 64], *e;

	e = spell(w, &at) - 1;
	raws("POST "), raws(e), raws(" HTTP/1.1\r\nHost: ");
	raw(w, e - w);
	raws("\r\nContent-Type: application/ipp\r\nConnection: close\r\n");
	if (len < 0)
		raws("Transfer-Encoding: chunked\r\n\r\n");
	else
		raws("Content-Length: "), num(w, len), raws(w), raws("\r\n\r\n");
}

static int http(void)			/* its status, the body next; -1 none */
{
	char l[64];
	int n, c, st;

	ra = rn = 0;
	do {
		for (st = 0, left = -1;;) {
			for (n = 0; (c = rd()) >= 0 && c != '\n'; )
				if (c != '\r' && n < 63)
					l[n++] = c;
			l[n] = 0;
			if (c < 0)
				return -1;
			if (!st) {
				if (strncmp(l, "HTTP/1.", 7) || n < 12)
					return -1;
				st = (l[9] - '0') * 100 + (l[10] - '0') * 10 + l[11] - '0';
			} else if (!n)
				break;
			else if (has(l, "transfer-encoding:") && has(l, "chunked"))
				left = 0;
		}
	} while (st == 100);
	return st;
}

static int two(void) { int a = body(), b = body(); return b < 0 ? -1 : a << 8 | b; }

/* the answer: its IPP status, what it says of the printer in pr; below 0,
 * none (-1) or HTTP's, negative */
static int reply(void)
{
	char name[28] = "", mem[28] = "", v[64], *to;
	int st = http(), tag, n, i, k, c, dflt;

	if (st != 200)
		return -(st < 0 ? 1 : st);
	two();
	st = two();
	two(), two();
	if (st < 0)
		return -1;
	while ((tag = body()) >= 0 && tag != 3) {
		if (tag < 16)
			continue;
		for (k = 0; k < 2; k++) {	/* its name (none: another value of the last), its value */
			if ((n = two()) < 0)
				return -1;
			to = k ? v : name;
			c = k ? sizeof(v) - 1 : sizeof(name) - 1;
			if (!k && !n)
				continue;
			for (i = 0; i < n; i++) {
				int b = body();

				if (b < 0)
					return -1;
				if (i < c)
					to[i] = b;
			}
			to[n < c ? n : c] = 0;
			if (!k)
				mem[0] = 0;
		}
		if (tag == 0x4a) {		/* (a name inside a collection) */
			strncpy(mem, v, sizeof(mem) - 1);
			continue;
		}
		dflt = !strcmp(name, "media-col-default");
		if (tag == 0x21 || tag == 0x23) {
			long x = (long)(u8)v[0] << 24 | (long)(u8)v[1] << 16 | (u8)v[2] << 8 | (u8)v[3];

			if (!strcmp(name, "printer-state"))
				pr.state = x;
			else if (dflt && !strcmp(mem, "x-dimension"))
				pr.w = x;
			else if (dflt && !strcmp(mem, "y-dimension"))
				pr.h = x;
			else if (dflt && !strcmp(mem, "media-top-margin"))
				pr.top = x;
		} else if (!strcmp(name, "urf-supported") && v[0] == 'R' && v[1] == 'S') {
			for (n = 0, i = 2; v[i] >= '0' && v[i] <= '9' && n < 10000; i++)
				n = n * 10 + v[i] - '0';
			pr.res = n;
		} else if (!strcmp(name, "printer-state-message"))
			strcpy(pr.says, v);
		else if (!strcmp(name, "printer-info"))
			strcpy(pr.info, v);
	}
	return st;
}

/* the printer asked about itself: 0, or as reply; -2, nothing there */
static int ask(void)
{
	int st, n;

	if (dial() < 0)
		return -2;
	memset(&pr, 0, sizeof(pr));
	request(GET_ATTRS);
	attr(0x44, "requested-attributes", "urf-supported");
	attr(0x44, "", "media-col-default");
	attr(0x44, "", "printer-state");
	attr(0x44, "", "printer-state-message");
	attr(0x44, "", "printer-info");
	put8(3);
	n = outn, outn = 0;
	post(n);
	raw(out + 6, n);
	st = reply();
	close(sock);
	return st < 0x100 && st > 0 ? 0 : st;
}

static void refused(int st)
{
	die(st == -2 ? "there's no printer at that address" :
	    st == -1 ? "the printer hung up" :
	    st == -404 || st == 0x406 ? "there's no printer by that name at that address" :
	    st == -401 || st == -403 || (st >= 0x401 && st <= 0x403) ? "the printer wants a password" :
	    st == -426 || (st <= -300 && st > -400) ? "the printer wants a secure connection, which Nugget can't make" :
	    st == 0x506 ? "the printer isn't taking any pages now" :
	    st == 0x40a ? "the printer doesn't do AirPrint" : "the printer refused the page");
}

/* ---- finding printers ---- */

struct printer { char name[64]; struct where at; int air; };
static char seen[12][64];
static int nseen;

/* (a printer's found before a page is made: the same memory) */
static union {
	struct {
		u8 pkt[1500];
		struct printer got[8];	/* (those in one answer) */
	} f;
	u8 row[2][DOTS * 2 + 256];	/* a row as it's sent: this one, and the last (256: a wide sheet's left) */
} both;
#define pkt	both.f.pkt
#define got	both.f.got
#define row	both.row

static void clean(char *s)		/* a name as Nugget can show it: UTF-8 out */
{
	const u8 *p = (const u8 *)s;

	while (*p) {
		int c = *p++;

		if (c >= 0x80) {
			c = c == 0xe2 && p[0] == 0x80 && (p[1] & 0xfe) == 0x98 ? '\'' : '?';
			while ((*p & 0xc0) == 0x80)
				p++;
		}
		*s++ = c < ' ' ? ' ' : c;
	}
	*s = 0;
}

static int dname(int o, int n, char *s, int cap)	/* a name as text; the offset after it, or -1 */
{
	int after = -1, k = 0, hops = 0;

	while (o < n && pkt[o]) {
		int l = pkt[o];

		if (l >= 0xc0) {
			if (o + 1 >= n || ++hops > 16)
				return -1;
			if (after < 0)
				after = o + 2;
			o = (l & 0x3f) << 8 | pkt[o + 1];
			continue;
		}
		if (l > 63 || o + 1 + l > n)
			return -1;
		for (o++; l--; o++)
			if (k < cap - 2)
				s[k++] = pkt[o];
		if (k < cap - 1)
			s[k++] = '.';
	}
	s[k] = 0;
	return o >= n ? -1 : after < 0 ? o + 1 : after;
}

/* an answer's printers, into got: how many */
static int answer(int n, const u8 *from)
{
	static char name[160];
	u8 ip[4];
	int o = 12, q, rr, t, l, i, k, ng = 0, as = 0;

	if (n < 12 || !(pkt[2] & 0x80))
		return 0;
	memset(got, 0, 8 * sizeof(*got));
	memcpy(ip, from, 4);
	for (q = pkt[4] << 8 | pkt[5]; q--; o += 4)
		if ((o = dname(o, n, name, sizeof(name))) < 0)
			return 0;
	for (rr = (pkt[6] << 8 | pkt[7]) + (pkt[8] << 8 | pkt[9]) + (pkt[10] << 8 | pkt[11]); rr--; o += l) {
		char *e;

		if ((o = dname(o, n, name, sizeof(name))) < 0 || o + 10 > n)
			break;
		t = pkt[o] << 8 | pkt[o + 1];
		l = pkt[o + 8] << 8 | pkt[o + 9];
		o += 10;
		if (o + l > n)
			break;
		if (t == 1 && l == 4) {		/* (where it says it is, if it's not where that came from) */
			if (!memcmp(pkt + o, from, 4))
				memcpy(ip, from, 4), as = 1;
			else if (!as++)
				memcpy(ip, pkt + o, 4);
		}
		if ((t != 33 && t != 16) || !(e = strstr(name, "._ipp._tcp.")))
			continue;
		*e = 0;
		name[63] = 0;
		clean(name);
		for (i = 0; i < ng && strcmp(got[i].name, name); i++)
			;
		if (i == 8)
			continue;
		if (i == ng)
			strcpy(got[ng++].name, name);
		if (t == 33 && l > 6)
			got[i].at.port = pkt[o + 4] << 8 | pkt[o + 5];
		for (k = o; t == 16 && k < o + l; k += 1 + pkt[k]) {
			const char *s = (const char *)pkt + k + 1;
			int m = pkt[k];

			if (k + 1 + m > o + l)
				break;
			if (m > 4 && !strncmp(s, "URF=", 4) && strncmp(s + 4, "none", 4))
				got[i].air = 1;
			if (m > 3 && m - 3 < (int)sizeof(got[i].at.path) && !strncmp(s, "rp=", 3)) {
				memcpy(got[i].at.path, s + 3, m - 3);
				got[i].at.path[m - 3] = 0;
			}
		}
	}
	for (i = k = 0; i < ng; i++)
		if (got[i].at.port && got[i].air) {
			got[k] = got[i];
			memcpy(got[k].at.ip, ip, 4);
			if (!got[k].at.path[0])
				strcpy(got[k].at.path, "ipp/print");
			k++;
		}
	return k;
}

static long ms(void)
{
	struct timeval t;

	gettimeofday(&t, 0);
	return (t.tv_sec & 0xfffff) * 1000L + t.tv_usec / 1000;
}

static void list(const char *name, const struct where *w)
{
	char s[64 + 24 + 64];

	strcat(strcpy(s, name), "\t");
	spell(s + strlen(s), w);
	strcat(s, "\n");
	if (write(1, s, strlen(s)) < 0)
		_exit(1);
}

/* who's there, asked of them all or of one address: each listed on stdout,
 * or, with a name, the one called that (or near it) into `at`. How many */
static int find(const u8 *ip, const char *name)
{
	static const u8 q[] = "\x4e\x55\0\0\0\1\0\0\0\0\0\0\4_ipp\4_tcp\5local\0\0\x0c\0\1";
	static const u8 all[4] = { 224, 0, 0, 251 };
	struct sockaddr_in a;
	struct pollfd w;
	struct printer *p;
	int i, j, n, near = 0;
	long t;

	memset(&a, 0, sizeof(a));
	a.sin_family = AF_INET;
	a.sin_port = htons(5353);
	memcpy(&a.sin_addr, ip ? ip : all, 4);
	if ((w.fd = socket(AF_INET, SOCK_DGRAM, 0)) < 0)
		die("there isn't enough memory to start");
	w.events = POLLIN;
	for (i = 0; i < 3 && !(ip && nseen); i++) {	/* (it can be lost: asked three times, a second each) */
		if (sendto(w.fd, q, sizeof(q) - 1, 0, (struct sockaddr *)&a, sizeof(a)) < 0) {
			if (errno == ENETUNREACH || errno == ENETDOWN)
				die(OFF);
			break;
		}
		for (t = ms(); ms() - t >= 0 && ms() - t < 1000 && !stop; ) {
			struct sockaddr_in f;
			socklen_t fl = sizeof(f);

			if (poll(&w, 1, 1000 - (ms() - t)) <= 0)
				continue;
			if ((n = recvfrom(w.fd, pkt, sizeof(pkt), 0, (struct sockaddr *)&f, &fl)) < 0)
				break;		/* (no one there, it says) */
			n = answer(n, (u8 *)&f.sin_addr);
			for (p = got; n-- > 0; p++) {
				for (j = 0; j < nseen && strcmp(seen[j], p->name); j++)
					;
				if (j < nseen || nseen == 12)
					continue;
				strcpy(seen[nseen++], p->name);
				if (!name)
					list(p->name, &p->at);
				else if (!strcmp(p->name, name)) {
					at = p->at;
					close(w.fd);
					return 1;
				} else if (!near && has(p->name, name))
					at = p->at, near = 1;
			}
		}
		if (stop)
			gone();
		if (near)
			break;
	}
	close(w.fd);
	return name ? near : nseen;
}

/* "10.0.1.2", and perhaps ":631", and "/ipp/print": 1 if it says which
 * printer there, 0 if not (the usual one, then) */
static int address(const char *s)
{
	int i, v, d;

	if (!strncmp(s, "ipp://", 6))
		s += 6;
	at.port = 631;
	for (i = 0; i < 5; i++) {
		for (v = d = 0; *s >= '0' && *s <= '9' && v < 65536; s++, d = 1)
			v = v * 10 + *s - '0';
		if (!d || v > (i < 4 ? 255 : 65535)) {
			i = 0;
			break;
		}
		if (i < 4)
			at.ip[i] = v;
		else
			at.port = v;
		if (*s != (i < 3 ? '.' : ':') || i == 4) {
			i++;
			break;
		}
		s++;
	}
	if (i < 4 || (*s && *s != '/') || strlen(s) > sizeof(at.path))
		die("an address is like 10.0.1.2");
	strcpy(at.path, *s && s[1] ? s + 1 : "ipp/print");
	return *s && s[1];
}

void air_list(const char *where)
{
	int st;

	if (!where) {
		if (!find(0, 0))
			die("no printers answered");
		return;
	}
	if (!address(where) && find(at.ip, 0))
		return;
	if ((st = ask()))
		refused(st);
	if (!pr.res)
		die("the printer there doesn't do AirPrint");
	clean(pr.info);
	if (!pr.info[0])
		strcpy(pr.info, "Printer");
	list(pr.info, &at);
}

/* ---- the page ---- */

static int k, lm, tm, pw, ph;	/* its dots to one of ours; our left and top, its size, in its */

void air_to(const char *where, const char *name)
{
	int st = -2, t;

	if (where)
		address(where), st = ask();
	if (name && (st == -2 || st == -404 || st == 0x406)) {	/* (moved, perhaps) */
		if (!find(0, name))
			die(where ? "the printer isn't answering. Is it on?" : "no printer by that name answered");
		st = ask();
	}
	if (st)
		refused(st);
	if (!pr.res || pr.res > 2400)
		die("the printer doesn't do AirPrint");
	if (pr.w <= 0 || pr.h <= 0 || pr.w > 45000 || pr.h > 60000)
		pr.w = 21590, pr.h = 27940;	/* (it doesn't say, or a roll: Letter) */
	pw = (pr.w * pr.res + 1270) / 2540;
	ph = (pr.h * pr.res + 1270) / 2540;
	for (k = (pr.res + 36) / 72; k && ((long)DOTS * k > pw || (long)ROWS * k > ph); k--)
		;
	if (!k)
		die("the printer's paper is too small");
	lm = (pw - DOTS * k) / 2;
	tm = (ph - ROWS * k) / 2;
	if (pr.top > 0 && pr.top < pr.h && tm < pr.top * pr.res / 2540)
		tm = pr.top * pr.res / 2540;
	if (tm > ph - ROWS * k)
		tm = ph - ROWS * k;
	for (t = 0; pr.state == 5 && t < 30; t++) {	/* (half a minute to put it right; then it's the printer's) */
		if (!t) {
			clean(pr.says);
			say("print: the printer isn't ready"), say(pr.says[0] ? ": " : ""), say(pr.says), say("\n");
		}
		second();
		if (stop)
			gone();
		if (t % 5 == 4)
			ask();
	}
	if (t)
		say(pr.state == 5 ? "print: sending it anyway\n" : "print: the printer is going again\n");
}

static int cur, len[2], rep;		/* of row: this one; how often the last has come, not sent yet */
static int o, lit, litat;
static int nrow = -1;			/* this page's, -1 none begun */
static int counting, counted;
static long total;

static void dots(int black, int n)	/* PackBits, a pixel a byte: n alike, singles side by side */
{
	u8 *r = row[cur], v = black ? 0 : 0xff;

	if (n == 1 && lit && lit < 128) {
		r[o++] = v;
		r[litat] = 257 - ++lit;
		return;
	}
	lit = n == 1;
	litat = o;
	for (; n > 128; n -= 128)
		r[o++] = 127, r[o++] = v;
	r[o++] = n - 1, r[o++] = v;
}

static void rows_out(void)
{
	for (; rep > 0; rep -= 256) {
		put8(rep > 256 ? 255 : rep - 1);
		put(row[!cur], len[!cur]);
	}
	rep = 0;
}

static void row_is(int n, int times)	/* the one just made, n long */
{
	if (!times)
		return;
	if (!rep || n != len[!cur] || memcmp(row[0], row[1], n)) {
		rows_out();
		len[cur] = n;
		cur = !cur;
	}
	rep += times;
}

static void white(int times)
{
	row[cur][0] = 0x80;		/* (the rest of the row) */
	row_is(1, times);
}

static void begin(void)
{
	nrow = 0;
	counted++;
	if (counting)
		return;
	if (total >= 0) {		/* (the first) */
		put("UNIRAST", 8), put32(total);
		total = -1;
	}
	put8(8), put8(0), put8(1), put8(0);	/* 8 bits, gray, one side */
	put32(1), put32(0);
	put32(pw), put32(ph), put32(pr.res);
	put32(0), put32(0);
	white(tm);
}

void air_row(const u8 *r)
{
	int x, n = lm, c = 0, end = RB;

	if (nrow == ROWS)
		air_page();
	if (nrow < 0)
		begin();
	nrow++;
	if (counting)
		return;
	if (stop)
		gone();
	while (end && !r[end - 1])
		end--;
	if (!end) {
		white(k);
		return;
	}
	for (o = lit = x = 0; x < end; x++) {
		u8 v = r[x], w = ~v, bit;

		if (!v || v == 0xff) {
			if (c == (v & 1))
				n += 8 * k;
			else {
				if (n)
					dots(c, n);
				c = v & 1, n = 8 * k;
			}
			continue;
		}
		if (k == 1 && (v & (v + 1)) && (w & (w + 1))) {	/* (a dither: its 8 dots at once) */
			u8 *p;

			if (n)
				dots(c, n);
			if (!lit || lit > 120)
				lit = 0, litat = o++;
			for (p = row[cur] + o, bit = 0x80; bit; bit >>= 1)
				*p++ = v & bit ? 0 : 0xff;
			o += 8;
			row[cur][litat] = 257 - (lit += 8);
			n = 0;			/* (c: whichever, none of it yet) */
			continue;
		}
		for (bit = 0x80; bit; bit >>= 1)
			if (c == !!(v & bit))
				n += k;
			else {
				if (n)
					dots(c, n);
				c = !c, n = k;
			}
	}
	if (c && n)
		dots(c, n);
	if ((!c && n) || lm + 8 * k * end < pw)
		row[cur][o++] = 0x80;
	row_is(o, k);
}

void air_page(void)
{
	if (nrow < 0)
		begin();		/* (a blank one) */
	if (!counting) {
		white(ph - tm - nrow * k);
		rows_out();
	}
	nrow = -1;
}

void air_text(const char *s, int n)
{
	u8 r[RB];
	int y, i;

	for (y = 0; y < 13; y++) {
		memset(r, 0, sizeof(r));
		for (i = 0; i < n && !counting; i++) {
			int v = font6x13[13 * (s[i] - 32) + y] & 0xfc, x = (DOTS - 6 * COLS) / 2 + 6 * i;

			r[x >> 3] |= v >> (x & 7);
			if ((x & 7) > 2)
				r[(x >> 3) + 1] |= v << (8 - (x & 7));
		}
		air_row(r);
	}
}

int air_count(int on)
{
	int n = counted;

	counting = on;
	counted = 0;
	return n;
}

/* ---- the job ---- */

void air_start(long pages, const char *job)
{
	if (dial() < 0)
		die("the printer isn't answering. Is it on?");
	total = pages;
	nrow = -1, rep = 0;
	post(-1);
	request(PRINT_JOB);
	attr(0x42, "job-name", job);
	attr(0x49, "document-format", "image/urf");
	put8(3);
}

int air_end(void)
{
	int st, t;

	if (total >= 0)
		die("there's nothing in the file to print");
	flush();
	raws("0\r\n\r\n");
	st = reply();
	close(sock);
	if (st == BUSY) {
		say("print: the printer is busy: waiting for it\n");
		do
			for (t = 0; t < 5; t++) {
				second();
				if (stop)
					gone();
			}
		while (!ask() && pr.state == 4);
		say("print: its turn\n");
		return 1;
	}
	if (st < 0 || st >= 0x100)
		refused(st);
	return 0;
}
