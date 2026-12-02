/*
 * Network: the desktop's network settings (from the menu bar's network
 * icon, or Settings). Ethernet (the EN/SC: eth-up) or the serial port
 * (SLIP: net-up): an address, the router (SLIP: the other end) and a name
 * server, and for SLIP its speed. Connect, Disconnect, and Save: onto a
 * Mac floppy, "NugPrefs:Network", through the file manager.
 *
 *   network          the window
 *   network -auto    no window: connect as saved, if there's a Mac disk
 *                    with the settings (the file manager runs this when it
 *                    finds one and nothing's connected)
 *
 * What's connected is read from the interfaces themselves (eth0, sl0), the
 * routing table and /tmp/resolv.conf, not remembered.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <fcntl.h>
#include <sys/ioctl.h>
#include <sys/socket.h>
#include <sys/wait.h>
#include <net/if.h>
#include <netinet/in.h>
#include <arpa/inet.h>
#include <net/route.h>
#include <signal.h>
#include <dirent.h>
#include "nano-X.h"
#include "fmclient.h"
#include "clip.h"
#include "cmdkey.h"
#include "romcursor.h"

#define W	300
#define H	206
#define FX	112		/* the fields' left */
#define FW	150
#define FLD_H	18
#define BTN_W	84
#define BTN_H	20
#define BTN_Y	(H - 30)
#define FOLDER	"NugPrefs"
#define FILE_	"Network"

enum { ETH, SLIP };
enum { F_ADDR, F_ROUTER, F_DNS, NF };
static const int fy[NF] = { 42, 66, 90 };
enum { B_SAVE, B_DISC, B_CONN, NB };
static const int bx[NB] = { 12, W - 12 - 2 * BTN_W - 12, W - 12 - BTN_W };
static const char *const blab[NB] = { "Save", "Disconnect", "Connect" };

static int type, speed = 9600, focus = F_ADDR, held = -1;
/* (allocated at the start: nxapps's programs share one static data
 * block, so what's here all of them would pay for) */
static struct nw_vars {
	char fld[2][NF][16];		/* each type's own */
	char msg[96];
	unsigned char cw[256];		/* the font's widths */
} *V;
#define fld	(V->fld)
#define msg	(V->msg)
#define cw	(V->cw)
static GR_WINDOW_ID win;
static GR_GC_ID gc;
static int fh = 13;
static int sock = -1;

/* ---------- what's connected ---------- */

static int get_flags(const char *name, struct ifreq *r)
{
	if (sock < 0 && (sock = socket(AF_INET, SOCK_DGRAM, 0)) < 0)
		return -1;
	memset(r, 0, sizeof(*r));
	strncpy(r->ifr_name, name, IFNAMSIZ - 1);
	return ioctl(sock, SIOCGIFFLAGS, r);
}

static int ethernet_available(void)
{
	struct ifreq r;

	return get_flags("eth0", &r) == 0;
}

/* interface name up: its address (and its other end, peer) */
static int if_up(const char *name, char *addr, char *peer)
{
	struct ifreq r;

	if (get_flags(name, &r) < 0 || !(r.ifr_flags & IFF_UP))
		return 0;
	if (addr && ioctl(sock, SIOCGIFADDR, &r) == 0)
		strcpy(addr, inet_ntoa(((struct sockaddr_in *)&r.ifr_addr)->sin_addr));
	if (peer && ioctl(sock, SIOCGIFDSTADDR, &r) == 0)
		strcpy(peer, inet_ntoa(((struct sockaddr_in *)&r.ifr_dstaddr)->sin_addr));
	return 1;
}

/* the default route's gateway, from /proc/net/route ("IFACE\tDEST\tGW\t..."
 * in hex; no sscanf: it brings floating point into nxapps) */
static void router(char *out)
{
	char l[128], *p;
	unsigned long dst, gw;
	FILE *f = fopen("/proc/net/route", "r");

	if (!f)
		return;
	while (fgets(l, sizeof(l), f)) {
		if (!(p = strchr(l, '\t')))
			continue;
		dst = strtoul(p + 1, &p, 16);
		gw = strtoul(p, NULL, 16);
		if (!dst && gw) {
			struct in_addr a;

			a.s_addr = gw;
			strcpy(out, inet_ntoa(a));
			break;
		}
	}
	fclose(f);
}

static void name_server(char *out)
{
	char l[80];
	FILE *f = fopen("/tmp/resolv.conf", "r");

	if (!f)
		return;
	while (fgets(l, sizeof(l), f))
		if (!strncmp(l, "nameserver ", 11)) {
			l[11 + strcspn(l + 11, " \t\r\n")] = 0;
			snprintf(out, 16, "%s", l + 11);
			break;
		}
	fclose(f);
}

/* which is connected (ETH, SLIP), -1 none; its settings into the fields */
static int live(int fill)
{
	char a[16] = "", p[16] = "", r[16] = "", d[16] = "";
	int t = if_up("eth0", a, NULL) ? ETH : if_up("sl0", a, p) ? SLIP : -1;

	if (t < 0 || !fill)
		return t;
	router(r);
	name_server(d);
	strcpy(fld[t][F_ADDR], a);
	strcpy(fld[t][F_ROUTER], t == SLIP && p[0] ? p : r);
	strcpy(fld[t][F_DNS], d);
	type = t;
	return t;
}

static void say_live(void)
{
	char a[16] = "";
	int t = if_up("eth0", a, NULL) ? ETH : if_up("sl0", a, NULL) ? SLIP : -1;

	if (t < 0)
		snprintf(msg, sizeof(msg), "Not connected.");
	else
		snprintf(msg, sizeof(msg), "Connected by %s, as %s.",
			 t == ETH ? "Ethernet" : "the serial port", a);
}

/* ---------- the saved settings ---------- */

static void set_line(char *l)
{
	static const char *const key[2][NF] = {
		{ "eth.address=", "eth.router=", "eth.dns=" },
		{ "slip.address=", "slip.peer=", "slip.dns=" } };
	int t, i;

	if (!strcmp(l, "type=slip"))
		type = SLIP;
	else if (!strcmp(l, "type=ethernet"))
		type = ETH;
	else if (!strncmp(l, "slip.speed=", 11))
		speed = atoi(l + 11) == 19200 ? 19200 : 9600;
	for (t = 0; t < 2; t++)
		for (i = 0; i < NF; i++)
			if (!strncmp(l, key[t][i], strlen(key[t][i])))
				snprintf(fld[t][i], 16, "%s", l + strlen(key[t][i]));
}

/* from the first Mac disk that has them: 1, else 0 (msg says why) */
static int load(void)
{
	if (fmc_vols()) {
		snprintf(msg, sizeof(msg), "%s", fmc_why);
		return 0;
	}
	if (fmc_get(FOLDER, FILE_) < 0) {
		snprintf(msg, sizeof(msg), "No network settings saved on the disk.");
		return 0;
	}
	fmc_lines(set_line);
	return 1;
}

static void save(void)
{
	FILE *f;
	int i;

	if (fmc_vols()) {
		snprintf(msg, sizeof(msg), "To save, insert a Mac disk. (%s)", fmc_why);
		return;
	}
	i = fmc_get(FOLDER, FILE_);	/* (where they are already, if anywhere) */
	unlink(fmc_data);
	if (!(f = fopen(fmc_data, "w"))) {
		snprintf(msg, sizeof(msg), "The RAM disk is full.");
		return;
	}
	fprintf(f, "type=%s\neth.address=%s\neth.router=%s\neth.dns=%s\n"
		"slip.address=%s\nslip.peer=%s\nslip.dns=%s\nslip.speed=%d\n",
		type == ETH ? "ethernet" : "slip", fld[ETH][0], fld[ETH][1], fld[ETH][2],
		fld[SLIP][0], fld[SLIP][1], fld[SLIP][2], speed);
	fclose(f);
	if (fmc_put(i, FOLDER, FILE_))
		snprintf(msg, sizeof(msg), "Not saved: %s", fmc_why);
	else
		snprintf(msg, sizeof(msg), "Saved on the disk \"%s\".", fmc_why);
}

/* ---------- connecting ---------- */

static void status(void);

/* sh -c cmd, its output into msg (its last line): its exit status */
static int run(const char *cmd)
{
	char out[40], line[300];
	pid_t pid;
	int st = -1;
	FILE *f;

	snprintf(out, sizeof(out), "/tmp/.network-%d", (int)getpid());
	snprintf(line, sizeof(line), "%s >%s 2>&1", cmd, out);
	pid = vfork();
	if (pid == 0) {
		execl("/bin/sh", "sh", "-c", line, (char *)NULL);
		_exit(127);
	}
	if (pid > 0)
		waitpid(pid, &st, 0);
	if ((f = fopen(out, "r"))) {
		while (fgets(line, sizeof(line), f))
			if (line[0] > ' ') {
				line[strcspn(line, "\n")] = 0;
				snprintf(msg, sizeof(msg), "%s", line);
			}
		fclose(f);
	}
	unlink(out);
	return st;
}

/*
 * Done here, with the calls ifconfig and route make: starting a program
 * (a shell, ifconfig, killall) costs most of a second each on the Plus,
 * and Disconnect took several. Only SLIP's connecting runs net-up: it
 * needs slattach, a program that stays running.
 */
static int set_flags(const char *ifn, int up)
{
	struct ifreq r;

	if (get_flags(ifn, &r) < 0)
		return -1;
	if (up)
		r.ifr_flags |= IFF_UP | IFF_RUNNING;
	else
		r.ifr_flags &= ~IFF_UP;
	return ioctl(sock, SIOCSIFFLAGS, &r);
}

static int set_addr(const char *ifn, int req, const char *a)
{
	struct ifreq r;
	struct sockaddr_in *sin = (struct sockaddr_in *)&r.ifr_addr;

	memset(&r, 0, sizeof(r));
	strncpy(r.ifr_name, ifn, IFNAMSIZ - 1);
	sin->sin_family = AF_INET;
	inet_aton(a, &sin->sin_addr);
	return ioctl(sock, req, &r);
}

/* the default route: through gw (NULL: just the old one gone) */
static int default_route(const char *gw)
{
	struct rtentry rt;
	struct sockaddr_in *sin;

	memset(&rt, 0, sizeof(rt));
	sin = (struct sockaddr_in *)&rt.rt_dst;
	sin->sin_family = AF_INET;
	sin = (struct sockaddr_in *)&rt.rt_genmask;
	sin->sin_family = AF_INET;
	ioctl(sock, SIOCDELRT, &rt);
	if (!gw)
		return 0;
	sin = (struct sockaddr_in *)&rt.rt_gateway;
	sin->sin_family = AF_INET;
	inet_aton(gw, &sin->sin_addr);
	rt.rt_flags = RTF_UP | RTF_GATEWAY;
	return ioctl(sock, SIOCADDRT, &rt);
}

/* slattach (SLIP's: net-up's) stopped, which takes sl0 away */
static void stop_slattach(void)
{
	DIR *d = opendir("/proc");
	struct dirent *de;

	if (!d)
		return;
	while ((de = readdir(d))) {
		char path[32], comm[20] = "";
		int fd, n;

		if (de->d_name[0] < '1' || de->d_name[0] > '9')
			continue;
		snprintf(path, sizeof(path), "/proc/%s/comm", de->d_name);
		if ((fd = open(path, O_RDONLY)) < 0)
			continue;
		n = read(fd, comm, sizeof(comm) - 1);
		close(fd);
		comm[n > 0 ? n : 0] = 0;
		if (!strncmp(comm, "slattach", 8))
			kill(atoi(de->d_name), SIGTERM);
	}
	closedir(d);
}

static void disconnect(void)
{
	if (if_up("eth0", NULL, NULL)) {
		default_route(NULL);
		set_flags("eth0", 0);
	}
	if (if_up("sl0", NULL, NULL)) {
		stop_slattach();
		set_flags("sl0", 0);
	}
}

/* Ethernet: what eth-up does (the router: the address with .1 last, the
 * name server the router, unless given) */
static int eth_up(const char *a, const char *r, const char *d)
{
	char gw[16], *dot;
	FILE *f;

	set_addr("lo", SIOCSIFADDR, "127.0.0.1");
	set_flags("lo", 1);
	if (set_addr("eth0", SIOCSIFADDR, a) < 0) {
		snprintf(msg, sizeof(msg), "No EN/SC adapter available.");
		return -1;
	}
	set_addr("eth0", SIOCSIFNETMASK, "255.255.255.0");
	set_flags("eth0", 1);
	snprintf(gw, sizeof(gw), "%s", r[0] ? r : a);
	if (!r[0] && (dot = strrchr(gw, '.')))
		strcpy(dot, ".1");
	if (default_route(gw) < 0) {
		snprintf(msg, sizeof(msg), "The router %s couldn't be set.", gw);
		return -1;
	}
	if ((f = fopen("/tmp/resolv.conf", "w"))) {
		fprintf(f, "nameserver %s\n", d[0] ? d : gw);
		fclose(f);
	}
	return 0;
}

static int valid(const char *s)
{
	struct in_addr a;

	return inet_aton(s, &a);
}

static void connect_(void)
{
	char cmd[120], *a = fld[type][F_ADDR], *r = fld[type][F_ROUTER], *d = fld[type][F_DNS];

	if (type == ETH && !ethernet_available()) {
		snprintf(msg, sizeof(msg), "No EN/SC adapter available.");
		return;
	}
	if (!valid(a) || (r[0] && !valid(r)) || (d[0] && !valid(d)) ||
	    (type == SLIP && r[0] == 0)) {
		snprintf(msg, sizeof(msg), type == SLIP ?
			 "Give an address and the other end's, as 10.0.2.15." :
			 "Give an address, as 192.168.1.250.");
		return;
	}
	snprintf(msg, sizeof(msg), "Connecting...");
	status();
	disconnect();
	if (type == ETH) {
		if (eth_up(a, r, d) == 0)
			say_live();
		return;
	}
	snprintf(cmd, sizeof(cmd), "net-up %d %s %s", speed, a, r);
	if (run(cmd) == 0) {
		if (type == SLIP && d[0]) {
			FILE *f = fopen("/tmp/resolv.conf", "w");

			if (f) {
				fprintf(f, "nameserver %s\n", d);
				fclose(f);
			}
		}
		say_live();
	}
}

/* ---------- the window ---------- */

static int tw(const char *s)
{
	int w = 0;

	while (*s)
		w += cw[(unsigned char)*s++];
	return w;
}

static void text(int x, int y, const char *s)
{
	GrText(win, gc, x, y, (void *)s, strlen(s), GR_TFASCII | GR_TFTOP);
}

static void fill(int x, int y, int w, int h, GR_COLOR c)
{
	GrSetGCForeground(gc, c);
	GrFillRect(win, gc, x, y, w, h);
	GrSetGCForeground(gc, BLACK);
}

/* a round button, as the Mac's: a ring, a dot inside when chosen */
static void radio(int x, int y, int on, const char *label)
{
	static const GR_BITMAP ring[11] = { 0x1F00, 0x6080, 0x4040, 0x8020, 0x8020, 0x8020,
		0x8020, 0x8020, 0x4040, 0x6080, 0x1F00 };
	static const GR_BITMAP dot[11] = { 0, 0, 0x0E00, 0x1F00, 0x3F80, 0x3F80, 0x3F80,
		0x1F00, 0x0E00, 0, 0 };

	fill(x, y + 1, 11, 11, WHITE);
	GrBitmap(win, gc, x, y + 1, 11, 11, (GR_BITMAP *)ring);
	if (on)
		GrBitmap(win, gc, x, y + 1, 11, 11, (GR_BITMAP *)dot);
	text(x + 16, y, label);
}

static void draw_field(int i)
{
	int y = fy[i];

	fill(FX + 1, y + 1, FW - 2, FLD_H - 2, WHITE);
	GrRect(win, gc, FX, y, FW, FLD_H);
	text(FX + 4, y + 2, fld[type][i]);
	if (i == focus)		/* the caret */
		GrLine(win, gc, FX + 4 + tw(fld[type][i]), y + 3,
		       FX + 4 + tw(fld[type][i]), y + FLD_H - 4);
}

static void draw_button(int i)
{
	int x = bx[i];

	fill(x, BTN_Y, BTN_W, BTN_H, i == held ? BLACK : WHITE);
	GrRect(win, gc, x, BTN_Y, BTN_W, BTN_H);
	if (i == B_CONN) {	/* the default: a heavier box */
		GrRect(win, gc, x - 2, BTN_Y - 2, BTN_W + 4, BTN_H + 4);
		GrRect(win, gc, x - 3, BTN_Y - 3, BTN_W + 6, BTN_H + 6);
	}
	if (i == held)
		GrSetGCForeground(gc, WHITE);
	text(x + (BTN_W - tw(blab[i])) / 2, BTN_Y + (BTN_H - fh) / 2, blab[i]);
	GrSetGCForeground(gc, BLACK);
}

static void status(void)
{
	if (!win)
		return;
	fill(12, 140, W - 24, fh + 2, WHITE);
	text(12, 140, msg);
	GrFlush();
}

static void draw_all(void)
{
	static const char *const lab[2][NF] = {
		{ "Address:", "Router:", "Name server:" },
		{ "Address:", "Other end:", "Name server:" } };
	int i;

	fill(0, 0, W, BTN_Y - 4, WHITE);
	text(12, 12, "Connect by:");
	radio(FX, 12, type == ETH, "Ethernet");
	radio(FX + 84, 12, type == SLIP, "Serial (SLIP)");
	for (i = 0; i < NF; i++) {
		text(12, fy[i] + 2, lab[type][i]);
		draw_field(i);
	}
	if (type == SLIP) {
		text(12, 116, "Speed:");
		radio(FX, 116, speed == 9600, "9600");
		radio(FX + 84, 116, speed == 19200, "19200");
	}
	GrLine(win, gc, 12, 134, W - 13, 134);
	status();
	for (i = 0; i < NB; i++)
		draw_button(i);
}

static int in(int x, int y, int bx_, int by, int bw, int bh)
{
	return x >= bx_ && x < bx_ + bw && y >= by && y < by + bh;
}

static void act(int b)
{
	if (b == B_SAVE) {
		snprintf(msg, sizeof(msg), "Saving on the disk...");
		status();
		save();
	} else if (b == B_DISC) {
		snprintf(msg, sizeof(msg), "Disconnecting...");
		status();
		disconnect();
		say_live();
	} else
		connect_();
	draw_all();
}

static void key(int ch)
{
	char *f = fld[type][focus];
	int n = strlen(f);

	if (ch == '\r' || ch == '\n')
		act(B_CONN);
	else if (ch == '\t') {
		focus = (focus + 1) % NF;
		draw_all();
	} else if ((ch == 8 || ch == 127) && n) {
		f[n - 1] = 0;
		draw_field(focus);
	} else if (((ch >= '0' && ch <= '9') || ch == '.') && n < 15) {
		f[n] = ch;
		f[n + 1] = 0;
		draw_field(focus);
	}
}

static void click(int x, int y)
{
	int i;

	if (in(x, y, FX, 10, 80, 16))
		type = ETH;
	else if (in(x, y, FX + 84, 10, 110, 16))
		type = SLIP;
	else if (type == SLIP && in(x, y, FX, 114, 80, 16))
		speed = 9600;
	else if (type == SLIP && in(x, y, FX + 84, 114, 80, 16))
		speed = 19200;
	else {
		for (i = 0; i < NF; i++)
			if (in(x, y, FX, fy[i], FW, FLD_H))
				focus = i;
		for (i = 0; i < NB; i++)
			if (in(x, y, bx[i], BTN_Y, BTN_W, BTN_H)) {
				held = i;	/* inverted till let go (release) */
				draw_button(i);
				return;
			}
	}
	draw_all();
}

static void release(int x, int y)
{
	int b = held;

	if (b < 0)
		return;
	held = -1;
	draw_button(b);
	if (in(x, y, bx[b], BTN_Y, BTN_W, BTN_H))
		act(b);
}

int main(int argc, char **argv)
{
	GR_EVENT ev;
	GR_FONT_INFO fi;
	GR_FONT_ID font;
	int i, t;

	if (!(V = calloc(1, sizeof(*V))))
		return 1;
	type = ethernet_available() ? ETH : SLIP;
	atexit(fmc_cleanup);
	if (argc > 1 && !strcmp(argv[1], "-auto")) {	/* (no window) */
		if (live(0) < 0 && load())
			connect_();
		return 0;
	}
	if (GrOpen() < 0)
		return 1;
	font = GrCreateFontEx(GR_FONT_SYSTEM_VAR, 0, 0, NULL);
	GrGetFontInfo(font, &fi);
	fh = fi.height;
	for (i = 0; i < 256; i++)
		cw[i] = fi.fixed ? fi.maxwidth : fi.widths[i];
	gc = GrNewGC();
	GrSetGCFont(gc, font);
	GrSetGCForeground(gc, BLACK);
	GrSetGCBackground(gc, WHITE);
	GrSetGCUseBackground(gc, GR_FALSE);
	win = GrNewWindowEx(GR_WM_PROPS_APPWINDOW | GR_WM_PROPS_NORESIZE, "Network",
			    GR_ROOT_WINDOW_ID, -1, -1, W, H, WHITE);
	GrSelectEvents(win, GR_EVENT_MASK_EXPOSURE | GR_EVENT_MASK_BUTTON_DOWN |
		       GR_EVENT_MASK_BUTTON_UP | GR_EVENT_MASK_KEY_DOWN | GR_EVENT_MASK_CLOSE_REQ |
		       GR_EVENT_MASK_MOUSE_POSITION);
	GrMapWindow(win);
	GrSetFocus(win);
	/* what's connected now, else what's saved. Drawn once it's exposed (what's
	 * drawn before then the server clears), and the disk's settings over it */
	if ((t = live(1)) < 0) {
		int ot = type, os = speed;

		snprintf(msg, sizeof(msg), "Reading the settings from the disk...");
		do
			GrGetNextEvent(&ev);
		while (ev.type != GR_EVENT_TYPE_EXPOSURE);
		draw_all();
		if (load())
			say_live();
		else if (!strstr(msg, "No network"))
			snprintf(msg, sizeof(msg), "Not connected.");
		if (type != ot || speed != os)
			draw_all();
		else {
			for (i = 0; i < NF; i++)
				draw_field(i);
			status();
		}
	} else
		say_live();
	for (;;) {
		GrGetNextEvent(&ev);
		switch (ev.type) {
		case GR_EVENT_TYPE_EXPOSURE:
			draw_all();
			break;
		case GR_EVENT_TYPE_BUTTON_DOWN:
			click(ev.button.x, ev.button.y);
			break;
		case GR_EVENT_TYPE_BUTTON_UP:
			release(ev.button.x, ev.button.y);
			break;
		case GR_EVENT_TYPE_MOUSE_POSITION: {	/* the ROM's I-beam over a field */
			static GR_CURSOR_ID ibeam;
			static int on;
			int i, in = 0;

			for (i = 0; i < NF; i++)
				if (ev.mouse.x >= FX && ev.mouse.x < FX + FW &&
				    ev.mouse.y >= fy[i] && ev.mouse.y < fy[i] + FLD_H)
					in = 1;
			if (in && !ibeam)
				ibeam = rom_cursor(ROMC_IBEAM);
			if (in != on && (ibeam || !in)) {
				GrSetWindowCursor(win, in ? ibeam : 0);
				on = in;
			}
			break;
		}
		case GR_EVENT_TYPE_KEY_DOWN:
			if (ev.keystroke.modifiers & MWKMOD_CTRL) {	/* Command */
				int c = cmd_letter(ev.keystroke.ch);
				char *f = fld[type][focus];

				if (c == 'w' || c == 'q') {
					GrClose();
					return 0;
				}
				if (c == 'c')	/* the field's address */
					clip_put(f, strlen(f));
				else if (c == 'v') {	/* an address in: its digits and dots */
					int n, k = 0;
					char *p = clip_get(64, &n), *q;

					if (p) {
						for (q = p; *q && k < 15; q++)
							if ((*q >= '0' && *q <= '9') || *q == '.')
								f[k++] = *q;
							else if (k)
								break;
						if (k)
							f[k] = 0;
						free(p);
						draw_field(focus);
					}
				}
			} else
				key(ev.keystroke.ch);
			break;
		case GR_EVENT_TYPE_CLOSE_REQ:
			GrClose();
			return 0;
		}
	}
}
