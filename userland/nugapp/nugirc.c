/*
 * NugIRC: an IRC client for the Nugget Linux desktop (the SDK's, nugapp.h).
 *
 * The window: a status line (the channel, the network, your nickname), the
 * talk, the channel's users at the right (a click: a private talk), and a
 * line to type in. The Servers menu connects to one of a few networks that
 * still take plain connections on port 6667 (the Plus has no SSL); the
 * Channel menu has Find Channels (a window of its own: the busiest, or a
 * search, a click to join) and the channels and talks open, Command-1 to 9.
 * What's typed goes to the channel in front, or is a command: /join /part
 * /msg /me /nick /topic /names /list /query /close /server /quit.
 * Your nickname and the last server are kept on the apps disk
 * (NugPrefs:IRC); at the next start it connects there again.
 *
 * Drawing: the fixed font's cells, painted whole (NUG_CELLS), a row at a
 * time; a new line moves the talk up (nug_scroll) and draws only the rows
 * that came in -- each change one batch, so nothing flashes.
 */
#define _GNU_SOURCE		/* (strcasestr) */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdarg.h>
#include <unistd.h>
#include <errno.h>
#include <fcntl.h>
#include <time.h>
#include <netdb.h>
#include <sys/types.h>
#include <sys/socket.h>
#include <sys/select.h>
#include <sys/time.h>
#include <netinet/in.h>
#include <arpa/inet.h>
#include "nugapp.h"

#define COLS	80		/* the window's width in cells */
#define TCOLS	63		/* the talk's */
#define UCOLS	15		/* the users' */
#define TROWS	17		/* rows of talk */
#define MX	4		/* the left margin */
#define MAXB	10		/* the server's, and channels and talks */
#define MAXL	150		/* lines kept a buffer */
#define MAXMEM	2000		/* users kept a channel */
#define INMAX	400

static int FW = 6, FH = 13;
static int win = -1, W, H, ty0, iny, ux;	/* the talk's top, the input's, the users' left */

static const struct { const char *name, *host; int port; } servers[] = {
	{ "Libera.Chat", "irc.libera.chat", 6667 },
	{ "OFTC", "irc.oftc.net", 6667 },
	{ "EFnet", "irc.efnet.org", 6667 },
	{ "Undernet", "irc.undernet.org", 6667 },
	{ "IRCnet", "open.ircnet.net", 6667 },
	{ "Rizon", "irc.rizon.net", 6667 },
};
#define NSERV	(int)(sizeof(servers) / sizeof(servers[0]))

/* ---- buffers: the server's (0), channels, private talks ---- */

struct buf {
	char name[48];
	char *ln[MAXL];
	int n, head;		/* lines, the oldest's slot */
	int sb;			/* rows scrolled back from the bottom */
	int unread;
	char **mem;		/* its users ("@nick", "+nick", "nick") */
	int nmem, cmem, mtop;	/* how many, room for, the first shown */
	int names_done;		/* (a 366 came: the next 353 starts again) */
	int mdirty;		/* (to sort, and draw) */
};
static struct buf bufs[MAXB];
static int nbufs = 1, cur;

static char nick[32], net[32] = "", host[64];
static int sock = -1, state;	/* 0 none, 1 connecting, 2 registering, 3 on */
static int looking, port_to, tries;	/* (state 1, sock the name server's: a lookup) */
static unsigned short dns_id;
static long long conn_t0;
static char ibuf[1024];
static int ilen;
static char in[INMAX + 1];
static int inlen;

static long long now_ms(void)
{
	struct timeval tv;

	gettimeofday(&tv, NULL);
	return (long long)tv.tv_sec * 1000 + tv.tv_usec / 1000;
}

static int is_chan(const char *s)
{
	return s[0] == '#' || s[0] == '&';
}

/* ---- wrapping: a line's rows, broken at spaces (the rows after its
 * first indented) ---- */

#define INDENT	6
#define MAXR	16

/* where each row of s starts (st[]): how many rows */
static int breaks(const char *s, int *st)
{
	int n = strlen(s), a = 0, k = 1, w = TCOLS, j;

	st[0] = 0;
	while (n - a > w && k < MAXR) {
		for (j = a + w; j > a && s[j] != ' '; j--)
			;
		a = j > a ? j + 1 : a + w;	/* (no space: cut where it ends) */
		st[k++] = a;
		w = TCOLS - INDENT;
	}
	return k;
}

static int nrows(const char *s)
{
	int st[MAXR];

	return breaks(s, st);
}

/* row r of s, as TCOLS cells (blanks after) */
static void row_of(const char *s, int r, char *out)
{
	int st[MAXR], k = breaks(s, st), a = st[r], e = r + 1 < k ? st[r + 1] : (int)strlen(s);
	int i = r ? INDENT : 0;

	memset(out, ' ', TCOLS);
	while (e > a && s[e - 1] == ' ')
		e--;
	if (e - a > TCOLS - i)
		e = a + TCOLS - i;
	if (e > a)
		memcpy(out + i, s + a, e - a);
}

static const char *line_at(struct buf *b, int i)	/* i: 0 the oldest */
{
	return b->ln[(b->head + i) % MAXL];
}

/* the row k rows up from the bottom of b's talk (0: the last); 0: none */
static int row_up(struct buf *b, int k, char *out)
{
	int i, r;

	for (i = b->n - 1; i >= 0; i--) {
		r = nrows(line_at(b, i));
		if (k < r) {
			row_of(line_at(b, i), r - 1 - k, out);
			return 1;
		}
		k -= r;
	}
	return 0;
}

static int total_rows(struct buf *b)
{
	int i, t = 0;

	for (i = 0; i < b->n; i++)
		t += nrows(line_at(b, i));
	return t;
}

/* ---- a channel's users ---- */

static const char *bare(const char *m)		/* the nick, its @ or + off */
{
	while (*m == '@' || *m == '+' || *m == '%' || *m == '~' || *m == '&')
		m++;
	return m;
}

static int rank(const char *m)
{
	return *m == '~' || *m == '&' || *m == '@' ? 0 : *m == '%' ? 1 : *m == '+' ? 2 : 3;
}

static int mem_cmp(const void *a, const void *b)
{
	const char *x = *(char *const *)a, *y = *(char *const *)b;
	int d = rank(x) - rank(y);

	return d ? d : strcasecmp(bare(x), bare(y));
}

static int mem_find(struct buf *b, const char *nk)
{
	int i;

	for (i = 0; i < b->nmem; i++)
		if (!strcasecmp(bare(b->mem[i]), nk))
			return i;
	return -1;
}

static void mem_add(struct buf *b, const char *m)
{
	int i = mem_find(b, bare(m));
	char *s;

	if (i >= 0) {				/* (there: its prefix as now) */
		if (strcmp(b->mem[i], m) && (s = strdup(m))) {
			free(b->mem[i]);
			b->mem[i] = s;
			b->mdirty = 1;
		}
		return;
	}
	if (b->nmem == MAXMEM)
		return;
	if (b->nmem == b->cmem) {
		int c = b->cmem ? b->cmem * 2 : 64;
		char **nm = realloc(b->mem, c * sizeof(*nm));

		if (!nm)
			return;
		b->mem = nm;
		b->cmem = c;
	}
	if (!(s = strdup(m)))
		return;
	b->mem[b->nmem++] = s;
	b->mdirty = 1;
}

static int mem_del(struct buf *b, const char *nk)
{
	int i = mem_find(b, nk);

	if (i < 0)
		return 0;
	free(b->mem[i]);
	b->mem[i] = b->mem[--b->nmem];
	b->mdirty = 1;
	return 1;
}

static void mem_clear(struct buf *b)
{
	while (b->nmem)
		free(b->mem[--b->nmem]);
	b->mtop = 0;
	b->mdirty = 1;
}

/* a nick's mark in b (+o: '@', +v: '+'), on or off */
static void mem_mode(struct buf *b, const char *nk, char mark, int on)
{
	int i = mem_find(b, nk);
	char s[64];

	if (i < 0)
		return;
	if (on)
		snprintf(s, sizeof(s), "%c%s", mark, nk);
	else if (*b->mem[i] == mark)
		snprintf(s, sizeof(s), "%s", nk);
	else
		return;
	mem_add(b, s);
}

/* ---- drawing ---- */

static void cells(int x, int y, const char *s, int n, int inv)
{
	if (win < 0)
		return;
	nug_text(win, x, y, NUG_MONO, inv ? NUG_CELLS_INVERSE : NUG_CELLS, s, n);
}

/* talk row r (0 the top) of the buffer in front */
static void draw_trow(int r)
{
	char row[TCOLS];

	if (!row_up(&bufs[cur], bufs[cur].sb + TROWS - 1 - r, row))
		memset(row, ' ', TCOLS);
	cells(MX, ty0 + r * FH, row, TCOLS, 0);
}

/* what the users' column lists: a channel's users; else what's open */
static int ulist_n(void)
{
	return is_chan(bufs[cur].name) ? bufs[cur].nmem : nbufs;
}

static const char *ulist_at(int i)
{
	return is_chan(bufs[cur].name) ? bufs[cur].mem[i] : bufs[i].name;
}

#define UROWS	(TROWS - 2)	/* a heading, the names, a row of arrows */

static void draw_users(void)
{
	struct buf *B = &bufs[cur];
	char s[UCOLS + 1];
	int r, n, top;

	if (B->mdirty && B->nmem) {
		qsort(B->mem, B->nmem, sizeof(B->mem[0]), mem_cmp);
		B->mdirty = 0;
	}
	n = ulist_n();
	top = is_chan(B->name) ? B->mtop : 0;
	if (is_chan(B->name))
		snprintf(s, sizeof(s), " %d user%s", n, n == 1 ? "" : "s");
	else
		snprintf(s, sizeof(s), " Open");
	memset(s + strlen(s), ' ', UCOLS - strlen(s));
	cells(ux, ty0, s, UCOLS, 1);
	for (r = 0; r < UROWS; r++) {
		int i = top + r;

		memset(s, ' ', UCOLS);
		if (i < n) {
			const char *m = ulist_at(i);
			int k = strlen(m);

			memcpy(s + 1, m, k < UCOLS - 1 ? k : UCOLS - 1);
		}
		cells(ux, ty0 + (r + 1) * FH, s, UCOLS, !is_chan(B->name) && i == cur);
	}
	memset(s, ' ', UCOLS);
	if (top > 0)
		memcpy(s + 2, "^ up", 4);
	if (top + UROWS < n)
		memcpy(s + 9, "dn v", 4);
	cells(ux, ty0 + (TROWS - 1) * FH, s, UCOLS, 0);
}

static void draw_status(void)
{
	char s[COLS + 1], act[24] = "";
	int i, k = 0;

	for (i = 0; i < nbufs; i++)
		if (bufs[i].unread && i != cur && k < 16)
			k += snprintf(act + k, sizeof(act) - k, "%s%d", k ? "," : " [", i + 1);
	if (k)
		snprintf(act + k, sizeof(act) - k, "]");
	snprintf(s, sizeof(s), " %s%s%s  %s%s%s", bufs[cur].name,
		 net[0] ? " on " : "", net, nick,
		 state == 3 ? "" : looking ? "  (looking up)" : state ? "  (connecting)" :
		 "  (not connected)",
		 bufs[cur].sb ? "  -- more --" : act);
	memset(s + strlen(s), ' ', COLS - strlen(s));
	cells(MX, 1, s, COLS, 1);
}

/* the line typed in, its end showing, and a block where the next goes */
static void draw_input(void)
{
	char s[COLS];
	int vis = COLS - 3, a = inlen > vis ? inlen - vis : 0, n = inlen - a;

	memset(s, ' ', COLS);
	s[0] = '>';
	memcpy(s + 2, in + a, n);
	cells(MX, iny, s, COLS, 0);
	cells(MX + (2 + n) * FW, iny, " ", 1, 1);
}

static void draw_talk(void)
{
	int r;

	for (r = 0; r < TROWS; r++)
		draw_trow(r);
	draw_users();
	draw_status();
}

static void draw_all(void)
{
	if (win < 0)
		return;
	nug_fill(win, 0, 0, W, H, NUG_WHITE);
	nug_fill(win, 0, iny - 3, W, iny - 2, NUG_BLACK);
	nug_fill(win, ux - 4, ty0, ux - 3, iny - 3, NUG_BLACK);
	draw_talk();
	draw_input();
}

/* ---- the Channel menu: the buffers open ---- */

static int m_serv, m_chan;
enum { ID_DISC = 90, ID_SERV = 100, ID_FIND = 189, ID_JOIN, ID_LEAVE, ID_BUF = 200 };

static void chan_menu(void)
{
	int i;

	nug_menu_clear(m_chan);
	nug_item(m_chan, "Find Channels...", ID_FIND, 'F');
	nug_item(m_chan, "Join Channel...", ID_JOIN, 'J');
	nug_item(m_chan, "Leave", ID_LEAVE, 0);
	nug_item(m_chan, "-", 0, 0);
	for (i = 0; i < nbufs; i++) {
		char l[22];

		snprintf(l, sizeof(l), "%s", bufs[i].name);
		nug_item(m_chan, l, ID_BUF + i, i < 9 ? '1' + i : 0);
		nug_item_check(ID_BUF + i, i == cur);
	}
	nug_item_enable(ID_LEAVE, cur > 0);
	nug_item_enable(ID_DISC, sock >= 0);
}

static void switch_to(int i)
{
	if (i < 0 || i >= nbufs)
		return;
	cur = i;
	bufs[i].unread = 0;
	chan_menu();
	draw_talk();
}

/* ---- lines in ---- */

/* the ASCII the font has: IRC's colors and bold out, UTF-8 a '?' each */
static void clean(const char *s, char *d, int max)
{
	int n = 0;

	while (*s && n < max - 1) {
		unsigned char c = *s++;

		if (c == 3) {			/* a color: ^C, up to 2 digits, ,2 more */
			if (*s >= '0' && *s <= '9') s++;
			if (*s >= '0' && *s <= '9') s++;
			if (*s == ',' && s[1] >= '0' && s[1] <= '9') {
				s += 2;
				if (*s >= '0' && *s <= '9') s++;
			}
		} else if (c >= 0xc0) {		/* a character UTF-8's: one '?' */
			d[n++] = '?';
			while ((unsigned char)*s >= 0x80 && (unsigned char)*s < 0xc0)
				s++;
		} else if (c >= 0x80) {
			d[n++] = '?';
		} else if (c == '\t') {
			d[n++] = ' ';
		} else if (c >= 32 && c < 127)
			d[n++] = c;
	}
	d[n] = 0;
}

static int find_buf(const char *name)
{
	int i;

	for (i = 0; i < nbufs; i++)
		if (!strcasecmp(bufs[i].name, name))
			return i;
	return -1;
}

static int open_buf(const char *name)
{
	int i = find_buf(name);

	if (i >= 0)
		return i;
	if (nbufs == MAXB)
		return 0;		/* (the server's, then) */
	i = nbufs++;
	memset(&bufs[i], 0, sizeof(bufs[i]));
	snprintf(bufs[i].name, sizeof(bufs[i].name), "%s", name);
	chan_menu();
	if (!is_chan(bufs[cur].name))	/* (the list of what's open: longer) */
		draw_users();
	return i;
}

static void close_buf(int i)
{
	int k;

	if (i <= 0 || i >= nbufs)
		return;
	for (k = 0; k < bufs[i].n; k++)
		free(bufs[i].ln[(bufs[i].head + k) % MAXL]);
	mem_clear(&bufs[i]);
	free(bufs[i].mem);
	memmove(&bufs[i], &bufs[i + 1], (nbufs - i - 1) * sizeof(bufs[0]));
	nbufs--;
	if (cur >= i)
		cur = cur > 0 ? cur - 1 : 0;
	chan_menu();
	draw_talk();
}

/* a line into buffer b: the time first; the talk moved up for it */
static void add(int b, const char *fmt, ...)
{
	struct buf *B = &bufs[b];
	char raw[600], txt[600], *l;
	time_t t = time(NULL);
	struct tm *tm = localtime(&t);
	va_list ap;
	int k, r;

	va_start(ap, fmt);
	vsnprintf(raw, sizeof(raw), fmt, ap);
	va_end(ap);
	clean(raw, txt, sizeof(txt));
	l = malloc(strlen(txt) + 7);
	if (!l)
		return;
	sprintf(l, "%02d:%02d %s", tm->tm_hour, tm->tm_min, txt);
	if (B->n == MAXL) {
		free(B->ln[B->head]);
		B->head = (B->head + 1) % MAXL;
		B->n--;
	}
	B->ln[(B->head + B->n++) % MAXL] = l;
	k = nrows(l);
	if (b != cur) {
		if (!B->unread) {
			B->unread = 1;
			draw_status();
		}
		return;
	}
	if (B->sb) {			/* (scrolled back: kept where it is) */
		B->sb += k;
		draw_status();
		return;
	}
	if (k >= TROWS) {
		draw_talk();
		return;
	}
	if (win >= 0)
		nug_scroll(win, MX, ty0, MX + TCOLS * FW, ty0 + TROWS * FH, 0, -k * FH);
	for (r = TROWS - k; r < TROWS; r++)
		draw_trow(r);
}

/* ---- the server ---- */

static void send_line(const char *fmt, ...)
{
	char s[600];
	int n, off = 0;
	va_list ap;

	if (sock < 0 || state < 2)
		return;
	va_start(ap, fmt);
	n = vsnprintf(s, sizeof(s) - 2, fmt, ap);
	va_end(ap);
	if (n > (int)sizeof(s) - 3)
		n = sizeof(s) - 3;
	s[n++] = '\r';
	s[n++] = '\n';
	while (off < n) {
		int k = write(sock, s + off, n - off);

		if (k < 0 && (errno == EAGAIN || errno == EINTR)) {
			fd_set w;
			struct timeval tv = { 2, 0 };

			FD_ZERO(&w);
			FD_SET(sock, &w);
			if (select(sock + 1, NULL, &w, NULL, &tv) <= 0)
				break;
			continue;
		}
		if (k <= 0)
			break;
		off += k;
	}
}

static void list_status(const char *msg);

static void disconnect(const char *why)
{
	int i;

	if (sock < 0)
		return;
	if (state >= 2)
		send_line("QUIT :%s", why ? why : "NugIRC on a Macintosh Plus");
	close(sock);
	sock = -1;
	state = looking = 0;
	ilen = 0;
	for (i = 1; i < nbufs; i++)
		mem_clear(&bufs[i]);
	add(0, "-- Disconnected.");
	chan_menu();
	draw_users();
	draw_status();
	list_status("Not connected.");
}

/* ---- the nickname and last server, kept as NugPrefs:IRC on the apps disk ---- */

#define PREFS_TMP	"/tmp/.nugirc"
static char saved_nick[32], saved_serv[80];
static char asked[32];		/* (a /nick sent: kept once it's yours) */

static void prefs_load(void)
{
	char b[160], *p, *e;
	int fd, n = 0;

	unlink(PREFS_TMP);
	if (nug_disk("c\t@0:NugPrefs:IRC\t" PREFS_TMP, NULL, NULL) < 0)
		return;
	if ((fd = open(PREFS_TMP, O_RDONLY)) >= 0) {
		n = read(fd, b, sizeof(b) - 1);
		close(fd);
	}
	unlink(PREFS_TMP);
	b[n > 0 ? n : 0] = 0;
	for (p = b; *p; p = *e ? e + 1 : e) {
		e = p + strcspn(p, "\r\n");
		if (!strncmp(p, "nick=", 5) && e - p > 5 && e - p - 5 < (int)sizeof(saved_nick))
			snprintf(saved_nick, e - p - 4, "%s", p + 5);
		else if (!strncmp(p, "server=", 7) && e - p > 7 && e - p - 7 < (int)sizeof(saved_serv))
			snprintf(saved_serv, e - p - 6, "%s", p + 7);
	}
}

/* what's changed, onto the disk (if it can't be, it's just not kept) */
static void prefs_save(const char *n, const char *s)
{
	char b[160];
	int fd, l;

	if (n)
		snprintf(saved_nick, sizeof(saved_nick), "%s", n);
	if (s)
		snprintf(saved_serv, sizeof(saved_serv), "%s", s);
	l = snprintf(b, sizeof(b), "nick=%s\nserver=%s\n", saved_nick, saved_serv);
	fd = open(PREFS_TMP, O_WRONLY | O_CREAT | O_TRUNC, 0644);
	if (fd < 0)
		return;
	l = write(fd, b, l) == l;
	close(fd);
	if (l) {
		/* (the folder, made if it isn't there; the old one out; the new in) */
		nug_disk("k\t@0:NugPrefs", NULL, NULL);
		nug_disk("x\t@0:NugPrefs:IRC", NULL, NULL);
		nug_disk("c\t" PREFS_TMP "\t@0:NugPrefs:IRC", NULL, NULL);
		nug_disk("f\t@0", NULL, NULL);		/* (written out) */
	}
	unlink(PREFS_TMP);
}

/* a nickname chosen (not one with _ added because it was taken) */
static void nick_chosen(const char *n)
{
	if (strcmp(n, saved_nick))
		prefs_save(n, NULL);
}

/* the connection to a, started (the loop waits for it) */
static void connect_addr(struct in_addr a)
{
	struct sockaddr_in sa;

	memset(&sa, 0, sizeof(sa));
	sa.sin_family = AF_INET;
	sa.sin_port = htons(port_to);
	sa.sin_addr = a;
	sock = socket(AF_INET, SOCK_STREAM, 0);
	if (sock < 0) {
		add(0, "-- No socket: %s", strerror(errno));
		return;
	}
	fcntl(sock, F_SETFL, fcntl(sock, F_GETFL) | O_NONBLOCK);
	if (connect(sock, (struct sockaddr *)&sa, sizeof(sa)) < 0 && errno != EINPROGRESS) {
		add(0, "-- Couldn't connect: %s", strerror(errno));
		close(sock);
		sock = -1;
		state = 0;
		chan_menu();
		draw_status();
		return;
	}
	state = 1;
	conn_t0 = now_ms();
	add(0, "-- Connecting to %s (%s), port %d...", host, inet_ntoa(a), port_to);
	chan_menu();
	draw_status();
}

/*
 * The host's address, asked of the name server ourselves (a DNS query over
 * UDP, answered in the loop): gethostbyname waited, the window still, for
 * as long as the resolver's retries took when there was no answer.
 */
static void dns_send(void)
{
	unsigned char q[300];
	const char *p = host;
	int n = 12;

	memset(q, 0, 12);
	q[0] = dns_id >> 8;
	q[1] = dns_id;
	q[2] = 1;			/* (recursion wanted) */
	q[5] = 1;			/* one question */
	while (*p && n < 260) {		/* the name as labels */
		int l = strcspn(p, ".");

		q[n++] = l;
		memcpy(q + n, p, l);
		n += l;
		p += l + (p[l] == '.');
	}
	q[n++] = 0;
	q[n++] = 0, q[n++] = 1;		/* A */
	q[n++] = 0, q[n++] = 1;		/* IN */
	send(sock, q, n, 0);
	conn_t0 = now_ms();
}

/* a name in a DNS message at *o, skipped */
static int dns_skip(const unsigned char *m, int n, int o)
{
	while (o < n && m[o]) {
		if ((m[o] & 0xc0) == 0xc0)
			return o + 2;
		o += m[o] + 1;
	}
	return o + 1;
}

static void dns_answer(void)
{
	unsigned char m[512];
	int n = recv(sock, m, sizeof(m), 0), o, k, an;

	if (n < 12 || (m[0] << 8 | m[1]) != dns_id)
		return;			/* (not ours) */
	close(sock);
	sock = -1;
	looking = 0;
	an = m[6] << 8 | m[7];
	o = dns_skip(m, n, 12) + 4;
	for (k = 0; (m[3] & 15) == 0 && k < an && o + 10 <= n; k++) {
		int type = m[o = dns_skip(m, n, o)] << 8 | m[o + 1], len = m[o + 8] << 8 | m[o + 9];

		o += 10;
		if (type == 1 && len == 4 && o + 4 <= n) {
			struct in_addr a;

			memcpy(&a, m + o, 4);
			connect_addr(a);
			return;
		}
		o += len;
	}
	add(0, "-- There's no %s.", host);
	state = 0;
	chan_menu();
	draw_status();
}

/* the name server, from /tmp/resolv.conf */
static int name_server(struct in_addr *a)
{
	char b[200], *p;
	int fd = open("/tmp/resolv.conf", O_RDONLY), n = 0;

	if (fd >= 0) {
		n = read(fd, b, sizeof(b) - 1);
		close(fd);
	}
	b[n > 0 ? n : 0] = 0;
	if (!(p = strstr(b, "nameserver")))
		return 0;
	p += 10;
	p[strcspn(p, "\r\n")] = 0;
	return inet_aton(p + strspn(p, " \t"), a);
}

static void connect_to(const char *name, const char *h, int port)
{
	struct sockaddr_in sa;
	struct in_addr a;
	char s[80];

	disconnect(NULL);
	if (strcmp(name, h))		/* (one of the menu's: its name) */
		snprintf(s, sizeof(s), "%s", name);
	else
		snprintf(s, sizeof(s), port == 6667 ? "%s" : "%s:%d", h, port);
	if (strcmp(s, saved_serv))
		prefs_save(NULL, s);
	snprintf(net, sizeof(net), "%s", name);
	snprintf(host, sizeof(host), "%s", h);
	port_to = port;
	switch_to(0);
	if (inet_aton(h, &a)) {		/* (an address: nothing to look up) */
		connect_addr(a);
		return;
	}
	if (!name_server(&a)) {
		add(0, "-- No name server: is the network up (the Network panel)?");
		net[0] = 0;
		draw_status();
		return;
	}
	memset(&sa, 0, sizeof(sa));
	sa.sin_family = AF_INET;
	sa.sin_port = htons(53);
	sa.sin_addr = a;
	sock = socket(AF_INET, SOCK_DGRAM, 0);
	if (sock < 0 || connect(sock, (struct sockaddr *)&sa, sizeof(sa)) < 0) {
		add(0, "-- No socket: %s", strerror(errno));
		if (sock >= 0)
			close(sock);
		sock = -1;
		return;
	}
	fcntl(sock, F_SETFL, fcntl(sock, F_GETFL) | O_NONBLOCK);
	state = 1;
	looking = 1;
	tries = 1;
	dns_id = rand();
	add(0, "-- Looking up %s...", h);
	dns_send();
	chan_menu();
	draw_status();
}

/* the connection's made (or not) */
static void connected(void)
{
	int err = 0;
	socklen_t l = sizeof(err);

	getsockopt(sock, SOL_SOCKET, SO_ERROR, &err, &l);
	if (err) {
		add(0, "-- Couldn't connect: %s", strerror(err));
		close(sock);
		sock = -1;
		state = 0;
		draw_status();
		return;
	}
	state = 2;
	add(0, "-- Connected. Logging in as %s...", nick);
	send_line("NICK %s", nick);
	send_line("USER %s 0 * :NugIRC user", nick);
	draw_status();
}

/* ---- Find Channels: a window of its own ---- */

#define LROWS	(TROWS + 1)
#define LMAX	300
#define LY0	(2 * FH + 8)	/* the results' first row */

static int lwin = -1, lwait;		/* the window; a LIST under way */
static char lq[40];			/* what's searched for */
static int lqn;
static struct lres { char name[40], topic[64]; int users; } *lres;
static int nlres, ltop;
static char lmsg[COLS + 1] = " Return: the busiest channels. Or type part of a name.";

/* drawing in the Find Channels window (cells() draws in win) */
#define IN_LWIN(x) do { int w0_ = win; win = lwin; x; win = w0_; } while (0)

static void list_row(int r)
{
	char s[COLS + 1];
	int i = ltop + r;

	memset(s, ' ', COLS);
	if (i < nlres) {
		int n = snprintf(s, sizeof(s), " %-22.22s %5d  %s", lres[i].name, lres[i].users,
				 lres[i].topic);

		if (n < COLS)
			s[n] = ' ';
	}
	cells(MX, LY0 + r * FH, s, COLS, 0);
}

static void list_draw_rows(void)
{
	int r;

	for (r = 0; r < LROWS; r++)
		list_row(r);
}

static void list_top(void)
{
	char s[COLS];
	int n = lqn > 40 ? 40 : lqn;

	memset(s, ' ', COLS);
	memcpy(s, " Find: ", 7);
	memcpy(s + 7, lq, n);
	cells(MX, 2, s, COLS, 0);
	cells(MX + (7 + n) * FW, 2, " ", 1, 1);
	memset(s, ' ', COLS);
	memcpy(s, lmsg, strlen(lmsg));
	cells(MX, FH + 4, s, COLS, 1);
}

static void list_status(const char *msg)
{
	if (lwin < 0)
		return;
	snprintf(lmsg, sizeof(lmsg), " %s", msg);
	IN_LWIN(list_top());
}

static void list_draw_all(void)
{
	IN_LWIN((nug_fill(win, 0, 0, W, LY0 + LROWS * FH + 4, NUG_WHITE), list_top(),
		 list_draw_rows()));
}

static void list_open(void)
{
	if (lwin >= 0)
		return;
	if (!lres && !(lres = malloc(LMAX * sizeof(*lres))))
		return;
	if (state < 3)
		snprintf(lmsg, sizeof(lmsg), " Connect first: choose a network from the Servers menu.");
	lwin = nug_window(W, LY0 + LROWS * FH + 4, NUG_REDRAWS, "Find Channels");
}

static void list_close(void)
{
	if (lwin >= 0)
		nug_close(lwin);
	lwin = -1;
	lwait = 0;
}

/* Return in the window: a full name joins it; else a LIST, filtered by the
 * server (busy networks have tens of thousands of channels: over SLIP at
 * 9600 baud, minutes) */
static void list_search(void)
{
	char q[44];

	if (state < 3) {
		list_status("Connect first: choose a network from the Servers menu.");
		return;
	}
	memcpy(q, lq, lqn);
	q[lqn] = 0;
	if (is_chan(q) && !strchr(q, '*')) {
		send_line("JOIN %s", q);
		list_close();
		return;
	}
	nlres = ltop = 0;
	lwait = 1;
	IN_LWIN(list_draw_rows());
	if (lqn) {
		send_line("LIST *%s*", q[0] == '#' ? q + 1 : q);
		list_status("Searching...");
	} else {
		send_line("LIST >100");
		list_status("Finding the busiest channels...");
	}
}

static int lres_cmp(const void *a, const void *b)
{
	return ((const struct lres *)b)->users - ((const struct lres *)a)->users;
}

/* a 322: one channel; kept if it matches (servers that don't filter) */
static void list_got(const char *ch, int users, const char *topic)
{
	struct lres *L;
	char q[44];

	if (nlres == LMAX)
		return;
	memcpy(q, lq, lqn);
	q[lqn] = 0;
	if (lqn && !strcasestr(ch, q[0] == '#' ? q + 1 : q))
		return;
	if (!lqn && users < 100)
		return;
	L = &lres[nlres++];
	snprintf(L->name, sizeof(L->name), "%s", ch);
	clean(topic, L->topic, sizeof(L->topic));
	L->users = users;
	if (lwin >= 0 && nlres - 1 - ltop < LROWS)
		IN_LWIN(list_row(nlres - 1 - ltop));
}

static void list_end(void)
{
	char m[COLS];

	lwait = 0;
	qsort(lres, nlres, sizeof(*lres), lres_cmp);
	if (nlres)
		snprintf(m, sizeof(m), "%d channel%s. Click one to join it.%s", nlres,
			 nlres == 1 ? "" : "s", nlres > LROWS ? " Up, Down: more." : "");
	else
		snprintf(m, sizeof(m), "None found.");
	list_status(m);
	IN_LWIN(list_draw_rows());
}

static void list_scroll(int d)
{
	int max = nlres - LROWS;

	ltop += d;
	if (ltop > max)
		ltop = max;
	if (ltop < 0)
		ltop = 0;
	IN_LWIN(list_draw_rows());
}

static void list_typed(const char *k, int n)
{
	int i, changed = 0;

	for (i = 0; i < n; i++) {
		unsigned char c = k[i];

		if (c == 033 && i + 2 < n && k[i + 1] == '[') {
			list_scroll(k[i + 2] == 'A' ? -LROWS : k[i + 2] == 'B' ? LROWS : 0);
			i += 2;
		} else if (c == '\r' || c == '\n') {
			list_search();
			return;
		} else if (c == 8 || c == 127) {
			if (lqn) {
				lqn--;
				changed = 1;
			}
		} else if (c >= 32 && c < 127 && lqn < (int)sizeof(lq)) {
			lq[lqn++] = c;
			changed = 1;
		}
	}
	if (changed)
		IN_LWIN(list_top());
}

static void list_click(int y)
{
	int i = ltop + (y - LY0) / FH;

	if (y < LY0 || i >= nlres)
		return;
	send_line("JOIN %s", lres[i].name);
	list_close();
}

/* ---- what the server says ---- */

/* the nick in a prefix (nick!user@host) */
static void who_of(const char *pfx, char *out, int max)
{
	int n = strcspn(pfx, "!@");

	if (n >= max)
		n = max - 1;
	memcpy(out, pfx, n);
	out[n] = 0;
}

/* the users' column again, if it's what's in front that changed */
static void users_changed(int b)
{
	if (b == cur)
		draw_users();
}

static void got_line(char *l)
{
	char *pfx = NULL, *cmd, *p[16], *trail = NULL, who[48] = "";
	int np = 0, b, num, i;

	if (*l == ':') {
		pfx = l + 1;
		l = strchr(l, ' ');
		if (!l)
			return;
		*l++ = 0;
		who_of(pfx, who, sizeof(who));
	}
	while (*l == ' ')
		l++;
	cmd = l;
	while (*l && *l != ' ')
		l++;
	while (*l == ' ')
		*l++ = 0;
	while (*l && np < 15) {
		if (*l == ':') {
			trail = l + 1;
			break;
		}
		p[np++] = l;
		while (*l && *l != ' ')
			l++;
		while (*l == ' ')
			*l++ = 0;
	}
	if (trail)
		p[np++] = trail;
	else
		trail = np ? p[np - 1] : "";
	if (!strcmp(cmd, "PING")) {
		send_line("PONG :%s", trail);
		return;
	}
	if (!strcmp(cmd, "PRIVMSG") && np >= 2) {
		int me_to = !strcasecmp(p[0], nick);
		char *t = p[1];

		b = open_buf(me_to ? who : p[0]);
		if (t[0] == 1) {		/* CTCP */
			char *e = strchr(t + 1, 1);

			if (e)
				*e = 0;
			if (!strncmp(t + 1, "ACTION ", 7))
				add(b, "* %s %s", who, t + 8);
			else if (!strcmp(t + 1, "VERSION"))
				send_line("NOTICE %s :\001VERSION NugIRC on Nugget Linux (Macintosh Plus)\001", who);
			return;
		}
		add(b, "<%s> %s", who, t);
		return;
	}
	if (!strcmp(cmd, "NOTICE") && np >= 2) {
		b = pfx && strchr(pfx, '!') && find_buf(p[0]) > 0 ? find_buf(p[0]) : cur;
		if (p[1][0] == 1)
			return;
		add(b, "-%s- %s", who[0] ? who : "*", p[1]);
		return;
	}
	if (!strcmp(cmd, "JOIN") && np >= 1) {
		b = open_buf(p[0]);
		add(b, "--> %s has joined %s", who, p[0]);
		mem_add(&bufs[b], who);
		users_changed(b);
		if (!strcasecmp(who, nick))
			switch_to(b);
		return;
	}
	if (!strcmp(cmd, "PART") && np >= 1) {
		b = find_buf(p[0]);
		if (b > 0 && !strcasecmp(who, nick)) {
			close_buf(b);
			return;
		}
		if (b > 0) {
			add(b, "<-- %s has left%s%s", who, np > 1 ? ": " : "", np > 1 ? p[1] : "");
			mem_del(&bufs[b], who);
			users_changed(b);
		}
		return;
	}
	if (!strcmp(cmd, "QUIT")) {		/* in each channel they were in */
		int seen = 0;

		for (i = 1; i < nbufs; i++)
			if (mem_del(&bufs[i], who)) {
				add(i, "<-- %s has quit%s%s", who, np ? ": " : "", np ? trail : "");
				users_changed(i);
				seen = 1;
			}
		if (!seen && find_buf(who) > 0)
			add(find_buf(who), "<-- %s has quit", who);
		return;
	}
	if (!strcmp(cmd, "NICK") && np >= 1) {
		int me = !strcasecmp(who, nick);

		if (me) {
			snprintf(nick, sizeof(nick), "%s", p[0]);
			draw_status();
			if (!strcasecmp(nick, asked))	/* (not one the server gave) */
				nick_chosen(nick);
		}
		for (i = 1; i < nbufs; i++) {
			int k = mem_find(&bufs[i], who);

			if (k >= 0) {
				char s[64];
				int pre = bare(bufs[i].mem[k]) - bufs[i].mem[k];

				snprintf(s, sizeof(s), "%.*s%s", pre, bufs[i].mem[k], p[0]);
				mem_del(&bufs[i], who);
				mem_add(&bufs[i], s);
				add(i, "-- %s is now %s", who, p[0]);
				users_changed(i);
			}
		}
		if ((b = find_buf(who)) > 0) {	/* (a talk with them: their new name) */
			snprintf(bufs[b].name, sizeof(bufs[b].name), "%s", p[0]);
			chan_menu();
		}
		if (me)
			add(0, "-- You're now %s", p[0]);
		return;
	}
	if (!strcmp(cmd, "KICK") && np >= 2) {
		b = find_buf(p[0]);
		add(b > 0 ? b : 0, "<-- %s was kicked from %s by %s%s%s", p[1], p[0], who,
		    np > 2 ? ": " : "", np > 2 ? p[2] : "");
		if (b > 0) {
			mem_del(&bufs[b], p[1]);
			users_changed(b);
		}
		return;
	}
	if (!strcmp(cmd, "MODE") && np >= 2 && is_chan(p[0]) && (b = find_buf(p[0])) > 0) {
		const char *m = p[1];
		int on = 1, a = 2;

		for (; *m; m++) {
			if (*m == '+' || *m == '-') {
				on = *m == '+';
				continue;
			}
			if (strchr("ovhaq", *m) && a < np)
				mem_mode(&bufs[b], p[a++], *m == 'v' ? '+' : *m == 'h' ? '%' : '@', on);
			else if (strchr("beIk", *m) || (*m == 'l' && on))
				a++;
		}
		{
			char ms[120];
			int k = 0, x;

			for (x = 1; x < np && k < (int)sizeof(ms) - 2; x++)
				k += snprintf(ms + k, sizeof(ms) - k, "%s%s", x > 1 ? " " : "", p[x]);
			add(b, "-- %s sets mode %s", who, ms);
		}
		users_changed(b);
		return;
	}
	if (!strcmp(cmd, "TOPIC") && np >= 2) {
		b = find_buf(p[0]);
		add(b > 0 ? b : 0, "-- %s set the topic: %s", who, p[1]);
		return;
	}
	if (!strcmp(cmd, "ERROR")) {
		add(0, "-- %s", trail);
		disconnect(NULL);
		return;
	}
	num = atoi(cmd);
	if (!num)
		return;
	if (num == 1) {				/* welcome: logged in */
		state = 3;
		if (np >= 1)
			snprintf(nick, sizeof(nick), "%s", p[0]);
		add(0, "-- %s", trail);
		add(0, "-- Logged in. Channel > Find Channels (Command-F) to find one to join.");
		draw_status();
		list_status("Return: the busiest channels. Or type part of a name.");
		return;
	}
	if ((num == 433 || num == 432) && state == 2) {	/* the nick's taken */
		int n = strlen(nick);

		if (n < (int)sizeof(nick) - 1) {
			nick[n] = '_';
			nick[n + 1] = 0;
		}
		add(0, "-- That nickname's taken: trying %s", nick);
		send_line("NICK %s", nick);
		return;
	}
	if (num == 332 && np >= 3) {		/* a channel's topic */
		b = find_buf(p[1]);
		add(b > 0 ? b : 0, "-- Topic: %s", p[2]);
		return;
	}
	if (num == 353 && np >= 4) {		/* who's there: into its users */
		char *s = p[3], *e;

		b = find_buf(p[2]);
		if (b <= 0)
			return;
		if (bufs[b].names_done) {
			mem_clear(&bufs[b]);
			bufs[b].names_done = 0;
		}
		while (*s) {
			e = strchr(s, ' ');
			if (e)
				*e = 0;
			if (*s)
				mem_add(&bufs[b], s);
			if (!e)
				break;
			s = e + 1;
		}
		return;
	}
	if (num == 366 && np >= 2) {		/* the end of them */
		b = find_buf(p[1]);
		if (b > 0) {
			bufs[b].names_done = 1;
			users_changed(b);
		}
		return;
	}
	if (num == 321)				/* LIST's start */
		return;
	if (num == 322 && np >= 3) {		/* LIST: a channel */
		if (lwait)
			list_got(p[1], atoi(p[2]), np >= 4 ? p[3] : "");
		return;
	}
	if (num == 323) {			/* LIST's end */
		if (lwait)
			list_end();
		return;
	}
	if (num == 333 || num == 4 || num == 5)
		return;
	/* the rest: what it says, in the server's buffer (or the one in front) */
	add(num >= 400 ? cur : 0, "-- %s", trail);
}

static void read_sock(void)
{
	int k = read(sock, ibuf + ilen, sizeof(ibuf) - 1 - ilen), i, a = 0;

	if (k <= 0) {
		if (k < 0 && (errno == EAGAIN || errno == EINTR))
			return;
		add(0, "-- The server closed the connection.");
		disconnect(NULL);
		return;
	}
	ilen += k;
	for (i = 0; i < ilen; i++)
		if (ibuf[i] == '\n') {
			ibuf[i] = 0;
			if (i > a && ibuf[i - 1] == '\r')
				ibuf[i - 1] = 0;
			got_line(ibuf + a);
			if (sock < 0)
				return;
			a = i + 1;
		}
	if (a == 0 && ilen == (int)sizeof(ibuf) - 1)	/* (a line too long: dropped) */
		a = ilen;
	memmove(ibuf, ibuf + a, ilen - a);
	ilen -= a;
}

/* ---- what's typed ---- */

static void server_named(const char *s)
{
	char h[64];
	int i, port = 6667;
	char *c;

	for (i = 0; i < NSERV; i++)
		if (!strcasecmp(s, servers[i].name)) {
			connect_to(servers[i].name, servers[i].host, servers[i].port);
			return;
		}
	snprintf(h, sizeof(h), "%s", s);
	if ((c = strchr(h, ':')) || (c = strchr(h, ' '))) {
		*c = 0;
		port = atoi(c + 1) > 0 ? atoi(c + 1) : 6667;
	}
	connect_to(h, h, port);
}

static void command(char *s)
{
	char *arg = strchr(s, ' ');
	const char *to = bufs[cur].name;

	if (arg)
		*arg++ = 0;
	else
		arg = "";
	while (*arg == ' ')
		arg++;
	if (!strcasecmp(s, "join") || !strcasecmp(s, "j")) {
		if (*arg)
			send_line("JOIN %s%s", is_chan(arg) ? "" : "#", arg);
		else
			list_open();
	} else if (!strcasecmp(s, "part") || !strcasecmp(s, "leave")) {
		if (cur > 0 && is_chan(to))
			send_line("PART %s :%s", to, *arg ? arg : "Bye");
		else
			close_buf(cur);
	} else if (!strcasecmp(s, "close")) {
		if (cur > 0 && is_chan(to))
			send_line("PART %s", to);
		close_buf(cur);
	} else if (!strcasecmp(s, "msg") || !strcasecmp(s, "query")) {
		char *t = strchr(arg, ' ');
		int b;

		if (t)
			*t++ = 0;
		if (!*arg)
			return;
		b = open_buf(arg);
		switch_to(b);
		if (t && *t) {
			send_line("PRIVMSG %s :%s", arg, t);
			add(b, "<%s> %s", nick, t);
		}
	} else if (!strcasecmp(s, "me")) {
		if (cur > 0) {
			send_line("PRIVMSG %s :\001ACTION %s\001", to, arg);
			add(cur, "* %s %s", nick, arg);
		}
	} else if (!strcasecmp(s, "nick")) {
		if (!*arg)
			return;
		if (state >= 2) {
			snprintf(asked, sizeof(asked), "%s", arg);
			send_line("NICK %s", arg);
		}
		else {
			snprintf(nick, sizeof(nick), "%s", arg);
			add(0, "-- You'll be %s.", nick);
			draw_status();
			nick_chosen(nick);
		}
	} else if (!strcasecmp(s, "topic")) {
		if (cur > 0)
			send_line(*arg ? "TOPIC %s :%s" : "TOPIC %s", to, arg);
	} else if (!strcasecmp(s, "names")) {
		if (cur > 0)
			send_line("NAMES %s", to);
	} else if (!strcasecmp(s, "list")) {
		list_open();
	} else if (!strcasecmp(s, "server") || !strcasecmp(s, "connect")) {
		if (*arg)
			server_named(arg);
	} else if (!strcasecmp(s, "quit") || !strcasecmp(s, "disconnect")) {
		disconnect(*arg ? arg : NULL);
	} else if (!strcasecmp(s, "raw") || !strcasecmp(s, "quote")) {
		send_line("%s", arg);
	} else
		add(cur, "-- No such command: /%s (Help, in the menu bar, has them)", s);
}

static void enter(void)
{
	char s[INMAX + 1];

	memcpy(s, in, inlen);
	s[inlen] = 0;
	inlen = 0;
	draw_input();
	if (bufs[cur].sb) {		/* (back to the bottom) */
		bufs[cur].sb = 0;
		draw_talk();
	}
	if (!s[0])
		return;
	if (s[0] == '/' && s[1] != '/') {
		command(s + 1);
		return;
	}
	if (cur == 0) {
		add(0, "-- Join a channel to talk: Channel > Find Channels, or /join #channel");
		return;
	}
	if (state < 3) {
		add(cur, "-- Not connected.");
		return;
	}
	send_line("PRIVMSG %s :%s", bufs[cur].name, s[0] == '/' ? s + 1 : s);
	add(cur, "<%s> %s", nick, s[0] == '/' ? s + 1 : s);
}

static void scroll_back(int d)
{
	struct buf *B = &bufs[cur];
	int max = total_rows(B) - TROWS;

	B->sb += d;
	if (B->sb > max)
		B->sb = max;
	if (B->sb < 0)
		B->sb = 0;
	draw_talk();
}

static void typed(const char *k, int n)
{
	int i, changed = 0;

	for (i = 0; i < n; i++) {
		unsigned char c = k[i];

		if (c == 033 && i + 2 < n && k[i + 1] == '[') {
			if (k[i + 2] == 'A')
				scroll_back(TROWS / 2);
			else if (k[i + 2] == 'B')
				scroll_back(-TROWS / 2);
			i += 2;
			continue;
		}
		if (c == '\r' || c == '\n') {
			if (changed)
				draw_input();
			changed = 0;
			enter();
		} else if (c == 8 || c == 127) {
			if (inlen) {
				inlen--;
				changed = 1;
			}
		} else if (c == 'U' - '@') {	/* (Control-U: all of it out) */
			inlen = 0;
			changed = 1;
		} else if (c >= 32 && c < 127 && inlen < INMAX) {
			in[inlen++] = c;
			changed = 1;
		}
	}
	if (changed)
		draw_input();
}

/* a click in the main window: the users' column -- a name, a private
 * talk with them (the Server's: what's open, switched to); the arrows */
static void clicked(int x, int y)
{
	struct buf *B = &bufs[cur];
	int r = (y - ty0) / FH, i, n = ulist_n();

	if (x < ux || y < ty0 || r >= TROWS)
		return;
	if (r == TROWS - 1) {			/* the arrows */
		if (!is_chan(B->name))
			return;
		B->mtop += x < ux + UCOLS * FW / 2 ? -UROWS : UROWS;
		if (B->mtop > n - UROWS)
			B->mtop = n - UROWS;
		if (B->mtop < 0)
			B->mtop = 0;
		draw_users();
		return;
	}
	i = (is_chan(B->name) ? B->mtop : 0) + r - 1;
	if (r == 0 || i >= n)
		return;
	if (is_chan(B->name)) {
		char who[48];

		snprintf(who, sizeof(who), "%s", bare(ulist_at(i)));
		if (strcasecmp(who, nick))
			switch_to(open_buf(who));
	} else
		switch_to(i);
}

static void paste(void)
{
	FILE *f = fopen("/tmp/.clipboard", "r");
	char s[INMAX];
	int n;

	if (!f)
		return;
	n = fread(s, 1, sizeof(s), f);
	fclose(f);
	if (n > 0)
		typed(s, n);
}

static const char help_text[] =
	"NugIRC\n"
	"Choose a network from the Servers menu. Then Channel > Find\n"
	"Channels (Command-F) shows the busiest channels, or finds them by\n"
	"name: click one to join it. What you type goes to the channel in\n"
	"front. Its users are at the right: click one to talk privately.\n"
	"The Channel menu switches between what's open (Command-1 to 9);\n"
	"Up and Down scroll back. Your nickname and the last server are\n"
	"kept on the apps disk: next time it connects there again.\n"
	"\n"
	"/join #channel    /part        /msg nick text\n"
	"/me does a thing  /nick name   /query nick\n"
	"/topic [text]     /names       /list\n"
	"/close            /quit        /server host[:port]";

/* an event from the desktop: -1 when it's time to go */
static int handle(struct nug_event *e)
{
	int lw = lwin >= 0 && e->win == lwin;

	switch (e->type) {
	case NUG_EXPOSE:
		if (lw) {
			list_draw_all();
			break;
		}
		nug_clip(win, e->x, e->y, e->x1, e->y1);
		draw_all();
		nug_clip_off();
		break;
	case NUG_KEY:
		if (lw)
			list_typed(e->key, e->n);
		else
			typed(e->key, e->n);
		break;
	case NUG_DOWN:
		if (lw)
			list_click(e->y);
		else
			clicked(e->x, e->y);
		break;
	case NUG_MENU:
		if (e->x >= ID_SERV && e->x < ID_SERV + NSERV)
			connect_to(servers[e->x - ID_SERV].name, servers[e->x - ID_SERV].host,
				   servers[e->x - ID_SERV].port);
		else if (e->x == ID_DISC)
			disconnect(NULL);
		else if (e->x == ID_FIND)
			list_open();
		else if (e->x == ID_JOIN) {
			strcpy(in, "/join #");
			inlen = 7;
			draw_input();
		} else if (e->x == ID_LEAVE) {
			char p[] = "part";

			command(p);
		} else if (e->x >= ID_BUF && e->x < ID_BUF + MAXB)
			switch_to(e->x - ID_BUF);
		else if (e->x == NUG_MPASTE)
			paste();
		break;
	case NUG_CLOSED:
		if (lw) {			/* (Find Channels: just that) */
			lwin = -1;
			lwait = 0;
			break;
		}
		win = -1;			/* (the window's gone: so are we) */
		return -1;
	}
	return 0;
}

int main(void)
{
	struct nug_event e;
	int i;

	if (nug_init() < 0)
		return 1;
	FW = nug_text_w(NUG_MONO, "m", 1);
	FH = nug_font_h(NUG_MONO);
	W = MX * 2 + COLS * FW;
	ux = MX + (COLS - UCOLS) * FW;
	ty0 = FH + 4;
	iny = ty0 + TROWS * FH + 4;
	H = iny + FH + 2;
	srand(time(NULL) ^ getpid());
	snprintf(nick, sizeof(nick), "nugget%d", 100 + rand() % 900);
	strcpy(bufs[0].name, "Server");
	nug_about("NugIRC\nAn IRC client. Part of Nugget Linux.");
	nug_help("NugIRC", help_text);
	m_serv = nug_menu("Servers");
	for (i = 0; i < NSERV; i++)
		nug_item(m_serv, servers[i].name, ID_SERV + i, 0);
	nug_item(m_serv, "-", 0, 0);
	nug_item(m_serv, "Disconnect", ID_DISC, 0);
	m_chan = nug_menu("Channel");
	chan_menu();
	nug_item_enable(NUG_MPASTE, 1);
	if ((win = nug_window(W, H, NUG_REDRAWS, "NugIRC")) < 0)
		return 1;
	prefs_load();
	if (saved_nick[0]) {
		snprintf(nick, sizeof(nick), "%s", saved_nick);
		draw_status();
	}
	add(0, "-- Welcome to NugIRC. You're %s (/nick to change it).", nick);
	if (saved_serv[0])
		server_named(saved_serv);	/* (where you were last time) */
	else
		add(0, "-- Choose a network from the Servers menu, or /server host[:port].");
	for (;;) {
		fd_set r, w;
		struct timeval tv = { 1, 0 };
		int fd = nug_fd(), m = fd;

		if (nug_queued()) {		/* (events already read: first) */
			if (nug_event(&e, 0) > 0 && handle(&e) < 0)
				break;
			continue;
		}
		FD_ZERO(&r);
		FD_ZERO(&w);
		FD_SET(fd, &r);
		if (sock >= 0) {
			FD_SET(sock, state == 1 && !looking ? &w : &r);
			if (sock > m)
				m = sock;
		}
		nug_show();
		if (select(m + 1, &r, &w, NULL, &tv) < 0) {
			if (errno == EINTR)
				continue;
			break;
		}
		if (sock >= 0 && looking) {
			if (FD_ISSET(sock, &r))
				dns_answer();
			else if (now_ms() - conn_t0 > 2000) {	/* (asked again, twice) */
				if (tries++ < 3) {
					add(0, "-- No answer from the name server yet...");
					dns_send();
				} else {
					add(0, "-- The name server didn't answer. Is the network up?");
					close(sock);
					sock = -1;
					looking = state = 0;
					chan_menu();
					draw_status();
				}
			}
		} else if (sock >= 0 && state == 1) {
			if (FD_ISSET(sock, &w))
				connected();
			else if (now_ms() - conn_t0 > 20000) {
				add(0, "-- No answer from %s.", host);
				close(sock);
				sock = -1;
				state = 0;
				chan_menu();
				draw_status();
			}
		} else if (sock >= 0 && FD_ISSET(sock, &r))
			read_sock();
		if (FD_ISSET(fd, &r)) {
			i = nug_event(&e, 0);
			if (i < 0 || (i > 0 && handle(&e) < 0))
				break;
		}
	}
	list_close();
	disconnect(NULL);
	return 0;
}
