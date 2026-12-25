/*
 * Network (the 68030 and 68040 Macs' desktop: nugdesk.c includes it for
 * MMUMAC; the Plus and the Lisa keep their own, smaller): the system's
 * network interfaces, each set up on its own, as Mac OS's TCP/IP panel --
 *
 *  - every interface the kernel has (/sys/class/net: the BlueSCSI's
 *    DaynaPORT, a Comm Slot or built-in SONIC, a NuBus 8390 card), and the
 *    serial port (SLIP), each by what it is (its driver), its status;
 *  - for each: Manually (an address, subnet mask, router, name server) or
 *    Using DHCP (BusyBox's udhcpc, /etc/udhcpc.script); the serial port's
 *    speed; its hardware address;
 *  - Turn On, Turn Off: that one alone (more than one may be on -- the
 *    last turned on with a router has the default route); Save: all of
 *    them, and which were on, in Nugget HD's NugPrefs:Network -- those
 *    turned on again at the start.
 *
 * The settings are kept by the kind of interface (dev.sonic.*, dev.dayna.*,
 * dev.8390.*, dev.slip.*), not its name: eth0 and eth1 change places as
 * cards come and go. The old panel's eth.* and slip.* are read too.
 */

#define NW_W	380
#define NW_H	296
#define NFX	112		/* the fields' left */
#define NFW	150
#define NFLD_H	18
#define NBTN_W	84
#define NBTN_H	20
#define NBTN_Y	(NW_H - 30)
#define NL_Y	28		/* the interfaces' list */
#define NL_ROW	17
#define NL_ROWS	4
#define NCFG_Y	(NL_Y + NL_ROWS * NL_ROW + 10)
#define NHW_Y	(NCFG_Y + 116)
#define NMSG_Y	(NHW_Y + 20)
#define NDEV	6

enum { F_ADDR, F_MASK, F_ROUTER, F_DNS, NF };
static const int nw_fy[NF] = { NCFG_Y + 24, NCFG_Y + 46, NCFG_Y + 68, NCFG_Y + 90 };
enum { NB_SAVE, NB_OFF, NB_ON, NNB };
static const int nw_bx[NNB] = { 12, NW_W - 12 - 2 * NBTN_W - 12, NW_W - 12 - NBTN_W };
static const char *const nw_blab[NNB] = { "Save", "Turn Off", "Turn On" };
enum { M_MANUAL, M_DHCP };

struct ndev {
	char ifn[IFNAMSIZ];		/* (its name now: eth0, sl0) */
	char kind[8];			/* (what it is: sonic, dayna, 8390, slip, or its name) */
	char label[40], hw[20];
	int present, method, speed, want;	/* (want: on at the start, as saved) */
	char fld[NF][16];
};

static struct {
	struct ndev d[NDEV];
	int n, sel, focus, held, busy, tried;
	char msg[96];
	int queue[NDEV], nq;		/* (to turn on, one after another: the start's) */
} NW = { .focus = F_ADDR, .held = -1 };

static struct win *nw_win;
static int nw_sock = -1;
static struct nf nwf;
static int nw_drag;

static int nw_slip(const struct ndev *d) { return !strcmp(d->kind, "slip"); }

/* ---- the interfaces ---- */

static int nw_socket(void)
{
	if (nw_sock < 0)
		nw_sock = socket(AF_INET, SOCK_DGRAM, 0);
	return nw_sock;
}

static int if_up(const char *name, char *addr, char *mask)
{
	struct ifreq r;

	if (!name[0] || nw_socket() < 0)
		return 0;
	memset(&r, 0, sizeof(r));
	strncpy(r.ifr_name, name, IFNAMSIZ - 1);
	if (ioctl(nw_sock, SIOCGIFFLAGS, &r) < 0 || !(r.ifr_flags & IFF_UP))
		return 0;
	if (addr && ioctl(nw_sock, SIOCGIFADDR, &r) == 0)
		strcpy(addr, inet_ntoa(((struct sockaddr_in *)&r.ifr_addr)->sin_addr));
	if (mask && ioctl(nw_sock, SIOCGIFNETMASK, &r) == 0)
		strcpy(mask, inet_ntoa(((struct sockaddr_in *)&r.ifr_netmask)->sin_addr));
	return 1;
}

/* (a file's first line, at most n - 1 bytes) */
static void nw_line(const char *path, char *out, int n)
{
	int k;

	strncpy(out, slurp(path), n - 1);
	out[n - 1] = 0;
	k = strcspn(out, "\r\n");
	out[k] = 0;
}

static struct ndev *nw_kind(const char *kind)
{
	int i;

	for (i = 0; i < NW.n; i++)
		if (!strcmp(NW.d[i].kind, kind))
			return &NW.d[i];
	return NULL;
}

/* one of its kind, added if it isn't there (a saved one's settings kept
 * for when its card is back) */
static struct ndev *nw_add(const char *kind)
{
	struct ndev *d = nw_kind(kind);

	if (d || NW.n == NDEV)
		return d;
	d = &NW.d[NW.n++];
	memset(d, 0, sizeof(*d));
	strncpy(d->kind, kind, sizeof(d->kind) - 1);
	strcpy(d->fld[F_MASK], "255.255.255.0");
	d->method = strcmp(kind, "slip") ? M_DHCP : M_MANUAL;
	d->speed = 19200;
	return d;
}

/* what the kernel has now: each interface found, its kind and label */
static void nw_scan(void)
{
	DIR *dir = opendir("/sys/class/net");
	struct dirent *de;
	char model[64] = "", *m;
	int i;

	for (i = 0; i < NW.n; i++)
		NW.d[i].present = 0, NW.d[i].ifn[0] = 0;
	m = strstr(slurp("/proc/hardware"), "Model:");
	if (m) {
		m += 6;
		m += strspn(m, " \t");
		strncpy(model, m, sizeof(model) - 1);
		model[strcspn(model, "\n")] = 0;
	}
	while (dir && (de = readdir(dir))) {
		char p[96], drv[96] = "", *b, kind[8];
		const char *label;
		struct ndev *d;
		int k;

		if (de->d_name[0] == '.' || !strcmp(de->d_name, "lo") || !strncmp(de->d_name, "sl", 2))
			continue;
		SET(p, "/sys/class/net/", de->d_name, "/device/driver");
		k = readlink(p, drv, sizeof(drv) - 1);
		drv[k > 0 ? k : 0] = 0;
		b = strrchr(drv, '/') ? strrchr(drv, '/') + 1 : drv;
		if (!strcmp(b, "macsonic")) {
			strcpy(kind, "sonic");
			/* (the Quadras' and Centrises' own; on the others, a card in the
			 * Comm Slot: the LC 575's, the Color Classic "Mystic"'s) */
			label = strstr(model, "Quadra") || strstr(model, "Centris") ?
				"Built-in Ethernet" : "Ethernet (Comm Slot card)";
		} else if (!strcmp(b, "nugdayna")) {
			strcpy(kind, "dayna");
			label = "Ethernet (DaynaPORT, SCSI)";
		} else if (!strcmp(b, "mac8390")) {
			strcpy(kind, "8390");
			label = "Ethernet (NuBus card)";
		} else {
			strncpy(kind, de->d_name, sizeof(kind) - 1);
			kind[sizeof(kind) - 1] = 0;
			label = NULL;
		}
		if (!(d = nw_add(kind)))
			continue;
		d->present = 1;
		strncpy(d->ifn, de->d_name, IFNAMSIZ - 1);
		if (label)
			strcpy(d->label, label);
		else
			SET(d->label, "Network interface ", de->d_name);
		SET(p, "/sys/class/net/", de->d_name, "/address");
		nw_line(p, d->hw, sizeof(d->hw));
	}
	if (dir)
		closedir(dir);
	{	/* the serial port: always there to use */
		struct ndev *d = nw_add("slip");

		if (d) {
			d->present = 1;
			strcpy(d->ifn, "sl0");
			strcpy(d->label, "Serial port (SLIP)");
			d->hw[0] = 0;
		}
	}
	/* (those here first, the list's order; the others kept after) */
	for (i = 1; i < NW.n; i++) {
		int j = i;

		while (j > 0 && NW.d[j].present && !NW.d[j - 1].present) {
			struct ndev t = NW.d[j];

			NW.d[j] = NW.d[j - 1];
			NW.d[j - 1] = t;
			j--;
		}
	}
	if (NW.sel >= NW.n || !NW.d[NW.sel].present)
		NW.sel = 0;
}

static int net_up(void)
{
	DIR *dir = opendir("/sys/class/net");
	struct dirent *de;
	int on = 0;

	while (dir && !on && (de = readdir(dir)))
		if (de->d_name[0] != '.' && strcmp(de->d_name, "lo"))
			on = if_up(de->d_name, NULL, NULL);
	if (dir)
		closedir(dir);
	return on;
}

/* the default route's gateway through ifn, from /proc/net/route ("" none) */
static void router_of(const char *ifn, char *out)
{
	char *p = slurp("/proc/net/route"), *l;

	out[0] = 0;
	for (l = p; l && *l; l = strchr(l, '\n') ? strchr(l, '\n') + 1 : NULL) {
		int n = strcspn(l, "\t");
		unsigned long dst, gw;
		char *t = l + n;

		if (*t != '\t' || n != (int)strlen(ifn) || strncmp(l, ifn, n))
			continue;
		dst = hexnum_s(&t);
		gw = hexnum_s(&t);
		if (!dst && gw) {
			struct in_addr a;

			a.s_addr = gw;
			strcpy(out, inet_ntoa(a));
			return;
		}
	}
}

static void name_server(char *out)
{
	char *p = strstr(slurp("/tmp/resolv.conf"), "nameserver ");
	int n;

	out[0] = 0;
	if (!p)
		return;
	p += 11;
	n = strcspn(p, " \t\r\n");
	if (n > 15)
		n = 15;
	memcpy(out, p, n);
	out[n] = 0;
}

/* (its status, as the list shows it) */
static void nw_status(const struct ndev *d, char *out, int n)
{
	char a[16] = "", c[4] = "", p[64];

	out[0] = 0;
	if (!d->present) {
		cat(out, n, "Not here", (char *)0);
		return;
	}
	if (!if_up(d->ifn, a, NULL)) {
		cat(out, n, "Off", (char *)0);
		return;
	}
	if (!nw_slip(d)) {
		SET(p, "/sys/class/net/", d->ifn, "/carrier");
		nw_line(p, c, sizeof(c));
		if (c[0] == '0') {
			cat(out, n, "No cable", (char *)0);
			return;
		}
	}
	cat(out, n, "On, ", a[0] ? a : "no address yet", (char *)0);
}

/* an interface that's on: what it has, into its fields (DHCP's, or as set) */
static void nw_fill(struct ndev *d)
{
	char a[16] = "", m[16] = "", r[16] = "", s[16] = "";

	if (!if_up(d->ifn, a, m) || !a[0])
		return;
	router_of(d->ifn, r);
	name_server(s);
	strcpy(d->fld[F_ADDR], a);
	strcpy(d->fld[F_MASK], m);
	if (r[0] || d->method == M_DHCP)
		strcpy(d->fld[F_ROUTER], r);
	if (s[0])
		strcpy(d->fld[F_DNS], s);
}

/* ---- turning one on and off ---- */

static int set_flags(const char *ifn, int up)
{
	struct ifreq r;

	if (nw_socket() < 0)
		return -1;
	memset(&r, 0, sizeof(r));
	strncpy(r.ifr_name, ifn, IFNAMSIZ - 1);
	if (ioctl(nw_sock, SIOCGIFFLAGS, &r) < 0)
		return -1;
	if (up)
		r.ifr_flags |= IFF_UP | IFF_RUNNING;
	else
		r.ifr_flags &= ~IFF_UP;
	return ioctl(nw_sock, SIOCSIFFLAGS, &r);
}

static int set_addr(const char *ifn, int req, const char *a)
{
	struct ifreq r;
	struct sockaddr_in *sin = (struct sockaddr_in *)&r.ifr_addr;

	memset(&r, 0, sizeof(r));
	strncpy(r.ifr_name, ifn, IFNAMSIZ - 1);
	sin->sin_family = AF_INET;
	inet_aton(a, &sin->sin_addr);
	return ioctl(nw_sock, req, &r);
}

static int default_route(const char *gw, const char *ifn)
{
	struct rtentry rt;
	struct sockaddr_in *sin;

	memset(&rt, 0, sizeof(rt));
	sin = (struct sockaddr_in *)&rt.rt_dst;
	sin->sin_family = AF_INET;
	sin = (struct sockaddr_in *)&rt.rt_genmask;
	sin->sin_family = AF_INET;
	while (ioctl(nw_sock, SIOCDELRT, &rt) == 0)	/* (every default there was) */
		;
	if (!gw)
		return 0;
	sin = (struct sockaddr_in *)&rt.rt_gateway;
	sin->sin_family = AF_INET;
	inet_aton(gw, &sin->sin_addr);
	rt.rt_flags = RTF_UP | RTF_GATEWAY;
	rt.rt_dev = (char *)ifn;
	return ioctl(nw_sock, SIOCADDRT, &rt);
}

static void stop_named(const char *prog, const char *arg)
{
	DIR *d = opendir("/proc");
	struct dirent *de;

	while (d && (de = readdir(d))) {
		char path[40], *p;

		if (de->d_name[0] < '1' || de->d_name[0] > '9')
			continue;
		SET(path, "/proc/", de->d_name, "/comm");
		if (strncmp(slurp(path), prog, strlen(prog)))
			continue;
		if (arg) {		/* (its command line naming arg: that one's) */
			int fd, n, i;
			char c[256];

			SET(path, "/proc/", de->d_name, "/cmdline");
			if ((fd = open(path, O_RDONLY)) < 0)
				continue;
			n = read(fd, c, sizeof(c) - 1);
			close(fd);
			for (i = 0; i < n; i++)
				if (!c[i])
					c[i] = ' ';
			c[n > 0 ? n : 0] = 0;
			if (!strstr(c, arg))
				continue;
		}
		p = de->d_name;
		kill((pid_t)pnum(&p), SIGTERM);
	}
	if (d)
		closedir(d);
}

static void nw_off(struct ndev *d)
{
	char r[16];

	if (nw_slip(d)) {
		stop_named("slattach", NULL);
		set_flags("sl0", 0);
		return;
	}
	if (!d->ifn[0])
		return;
	stop_named("udhcpc", d->ifn);
	router_of(d->ifn, r);
	if (r[0])
		default_route(NULL, NULL);
	set_flags(d->ifn, 0);
}

static void write_resolv(const char *s)
{
	char l[40], *p = put_str(put_str(l, "nameserver "), s);
	int fd = open("/tmp/resolv.conf", O_WRONLY | O_CREAT | O_TRUNC, 0644);

	*p++ = '\n';
	if (fd >= 0) {
		write(fd, l, p - l);
		close(fd);
	}
}

/* (four numbers, 0 to 255, dots between: inet_aton took "10.2" too, as
 * 10.0.0.2 -- not what was meant) */
static int valid(const char *s)
{
	int i, n, digits;

	for (i = 0; i < 4; i++) {
		for (n = digits = 0; *s >= '0' && *s <= '9'; s++, digits++)
			if ((n = n * 10 + (*s - '0')) > 255 || digits == 3)
				return 0;
		if (!digits || *s != (i < 3 ? '.' : 0))
			return 0;
		if (i < 3)
			s++;
	}
	return 1;
}

static void nw_show(void);
static void nw_next(void);
static struct ndev *nw_doing;		/* (the one a job is turning on) */

/* a job done (DHCP's, SLIP's): its last line said, if it failed */
static void nw_done(int ok_)
{
	struct ndev *d = nw_doing;
	char *p = slurp("/tmp/.network"), *l = NULL;

	NW.busy = 0;
	nw_doing = NULL;
	for (; *p; p += strcspn(p, "\n"), p += *p == '\n')
		if (*p > ' ')
			l = p;
	NW.msg[0] = 0;
	if (d && ok_) {
		if (nw_slip(d) && d->fld[F_DNS][0])
			write_resolv(d->fld[F_DNS]);
		nw_fill(d);
		cat(NW.msg, sizeof(NW.msg), d->label, ": on, as ", d->fld[F_ADDR], ".", (char *)0);
	} else if (d) {
		if (d->method == M_DHCP && !nw_slip(d)) {
			cat(NW.msg, sizeof(NW.msg), d->label, ": no DHCP server answered.", (char *)0);
			set_flags(d->ifn, 0);
		} else if (l) {
			int n = strcspn(l, "\n");

			if (n > 95)
				n = 95;
			memcpy(NW.msg, l, n);
			NW.msg[n] = 0;
		}
	}
	unlink("/tmp/.network");
	nw_show();
	tray_check();
	nw_next();
}

/* d turned on as its settings say: 0 started (a job, or done), -1 not */
static int nw_on(struct ndev *d)
{
	char cmd[160], k[8], *a = d->fld[F_ADDR], *m = d->fld[F_MASK], *r = d->fld[F_ROUTER],
	     *s = d->fld[F_DNS];

	if (!d->present) {
		SET(NW.msg, d->label, " isn't here.");
		return -1;
	}
	if (d->method == M_MANUAL || nw_slip(d)) {
		if ((a[0] && !valid(a)) || (r[0] && !valid(r)) || (s[0] && !valid(s)) ||
		    (!nw_slip(d) && m[0] && !valid(m))) {
			strcpy(NW.msg, "Invalid address.");
			return -1;
		}
		if (!a[0] || (nw_slip(d) && !r[0])) {
			strcpy(NW.msg, nw_slip(d) ? "Give an address and the other end's, as 10.0.2.15." :
			       "Give an address, as 192.168.1.250, or use DHCP.");
			return -1;
		}
	}
	nw_off(d);
	set_addr("lo", SIOCSIFADDR, "127.0.0.1");
	set_flags("lo", 1);
	if (nw_slip(d)) {	/* (net-up: slattach stays running) */
		put_num(k, d->speed, 0);
		SET(cmd, "net-up ", k, " ", a, " ", r, " >/tmp/.network 2>&1");
	} else if (d->method == M_DHCP) {
		set_flags(d->ifn, 1);
		SET(cmd, "udhcpc -i ", d->ifn, " -n -q -t 4 -T 3 -s /etc/udhcpc.script >/tmp/.network 2>&1");
	} else {
		char gw[16], *dot;

		if (set_addr(d->ifn, SIOCSIFADDR, a) < 0) {
			SET(NW.msg, d->label, ": its address couldn't be set.");
			return -1;
		}
		set_addr(d->ifn, SIOCSIFNETMASK, m[0] ? m : "255.255.255.0");
		set_flags(d->ifn, 1);
		strcpy(gw, r[0] ? r : a);
		if (!r[0] && (dot = strrchr(gw, '.')))
			strcpy(dot, ".1");
		if (default_route(gw, d->ifn) < 0) {
			SET(NW.msg, "The router ", gw, " couldn't be set.");
			return -1;
		}
		write_resolv(s[0] ? s : gw);
		SET(NW.msg, d->label, ": on, as ", a, ".");
		return 0;
	}
	SET(NW.msg, d->label, d->method == M_DHCP && !nw_slip(d) ? ": asking for an address..." : ": connecting...");
	NW.busy = 1;
	nw_doing = d;
	if (job_run(nw_done, "/bin/sh", "-c", cmd, NULL) < 0) {
		NW.busy = 0;
		nw_doing = NULL;
		strcpy(NW.msg, "It couldn't be started.");
		return -1;
	}
	return 0;
}

/* (the start's: those saved as on, one after another) */
static void nw_next(void)
{
	while (!NW.busy && NW.nq > 0) {
		struct ndev *d = &NW.d[NW.queue[0]];

		memmove(NW.queue, NW.queue + 1, --NW.nq * sizeof(NW.queue[0]));
		if (d->present && !if_up(d->ifn, NULL, NULL))
			nw_on(d);
	}
	nw_show();
}

/* ---- the saved settings: Nugget HD's NugPrefs:Network ---- */

static const char *const nw_fkey[NF] = { "address", "mask", "router", "dns" };

static void nw_lines(char *b)
{
	char *l, *e, old_type[12] = "";
	int i;

	for (l = b; *l; l = e) {
		e = l + strcspn(l, "\r\n");
		if (*e)
			*e++ = 0;
		if (!strncmp(l, "dev.", 4)) {	/* dev.KIND.KEY=VALUE */
			char kind[8], *dot = strchr(l + 4, '.'), *eq = strchr(l, '=');
			struct ndev *d;
			int n;

			if (!dot || !eq || dot > eq || (n = dot - (l + 4)) >= (int)sizeof(kind))
				continue;
			memcpy(kind, l + 4, n);
			kind[n] = 0;
			if (!(d = nw_add(kind)))
				continue;
			*eq = 0;
			if (!strcmp(dot + 1, "method"))
				d->method = !strcmp(eq + 1, "dhcp") ? M_DHCP : M_MANUAL;
			else if (!strcmp(dot + 1, "speed"))
				d->speed = atoi(eq + 1) >= 19200 ? (atoi(eq + 1) >= 38400 ? 38400 : 19200) : 9600;
			else if (!strcmp(dot + 1, "on"))
				d->want = eq[1] == '1';
			else
				for (i = 0; i < NF; i++)
					if (!strcmp(dot + 1, nw_fkey[i])) {
						strncpy(d->fld[i], eq + 1, 15);
						d->fld[i][15] = 0;
					}
		} else if (!strncmp(l, "type=", 5)) {	/* (the old panel's: one, on) */
			strncpy(old_type, l + 5, sizeof(old_type) - 1);
		} else if (!strncmp(l, "eth.", 4) || !strncmp(l, "slip.", 5)) {
			int slip = l[0] == 's';
			char *k = strchr(l, '.') + 1, *eq = strchr(l, '=');
			struct ndev *d = NULL;
			int j;

			if (!eq)
				continue;
			if (slip)
				d = nw_add("slip");
			else		/* (Ethernet: each one here without its own yet) */
				for (j = 0; j < NW.n; j++)
					if (!nw_slip(&NW.d[j]) && !NW.d[j].fld[F_ADDR][0])
						d = &NW.d[j];
			if (!d)
				continue;
			if (!slip)
				d->method = M_MANUAL;
			*eq = 0;
			if (!strcmp(k, "speed"))
				d->speed = atoi(eq + 1) >= 19200 ? 19200 : 9600;
			for (i = 0; i < NF; i++)
				if (!strcmp(k, i == F_ROUTER && slip ? "peer" : nw_fkey[i])) {
					strncpy(d->fld[i], eq + 1, 15);
					d->fld[i][15] = 0;
				}
		}
	}
	if (old_type[0]) {	/* (the old panel's choice: on at the start) */
		for (i = 0; i < NW.n; i++)
			if (!strcmp(old_type, "slip") == !nw_slip(&NW.d[i]) && NW.d[i].present) {
				NW.d[i].want = 1;
				break;
			}
	}
}

static void nw_loaded(const char *a, int win)
{
	char *b;
	int i;

	nw_scan();
	if (ok(a) && (b = strdup(slurp("/tmp/.netprefs")))) {
		nw_lines(b);
		free(b);
		nw_scan();
		if (!win && !NW.tried) {	/* the start: those saved as on, turned on */
			NW.tried = 1;
			for (i = 0; i < NW.n && NW.nq < NDEV; i++)
				if (NW.d[i].want && NW.d[i].present)
					NW.queue[NW.nq++] = i;
			nw_next();
		}
	} else if (win)
		strcpy(NW.msg, "No network settings saved yet.");
	for (i = 0; i < NW.n; i++)
		nw_fill(&NW.d[i]);
	unlink("/tmp/.netprefs");
	nw_show();
}

static void nw_load(int d, int win)
{
	(void)d;
	unlink("/tmp/.netprefs");
	hfs_ask(nw_loaded, win, "c", "/hd/NugPrefs/Network", "/tmp/.netprefs");
}

static void nw_saved(const char *a, int d)
{
	char wy[60];

	(void)d;
	unlink("/tmp/.netsave");
	if (ok(a)) {
		sync();		/* (on the disk now: the Mac may be switched off next) */
		strcpy(NW.msg, "Saved on Nugget HD: turned on at the start as now.");
	}
	else
		SET(NW.msg, "Not saved: ", field(a, 2, wy, sizeof(wy)));
	nw_show();
}

static void nw_save(void)
{
	char b[1400], k[8];
	int fd, n, i, j;

	b[0] = 0;
	for (i = 0; i < NW.n; i++) {
		struct ndev *d = &NW.d[i];
		char pre[20];

		SET(pre, "dev.", d->kind, ".");
		d->want = d->present && if_up(d->ifn, NULL, NULL);
		put_num(k, d->speed, 0);
		ADD(b, pre, "method=", d->method == M_DHCP ? "dhcp" : "manual", "\n");
		ADD(b, pre, "on=", d->want ? "1" : "0", "\n");
		if (nw_slip(d))
			ADD(b, pre, "speed=", k, "\n");
		for (j = 0; j < NF; j++)
			if (d->method == M_MANUAL || nw_slip(d))
				ADD(b, pre, nw_fkey[j], "=", d->fld[j], "\n");
	}
	n = strlen(b);
	fd = open("/tmp/.netsave", O_WRONLY | O_CREAT | O_TRUNC, 0644);
	if (fd < 0 || write(fd, b, n) != n) {
		if (fd >= 0)
			close(fd);
		strcpy(NW.msg, "The settings couldn't be written.");
		return;
	}
	close(fd);
	strcpy(NW.msg, "Saving...");
	hfs_ask(NULL, 0, "k", "/hd/NugPrefs", NULL);
	hfs_ask(NULL, 0, "x", "/hd/NugPrefs/Network", NULL);
	hfs_ask(nw_saved, 0, "c", "/tmp/.netsave", "/hd/NugPrefs/Network");
}

/* ---- the window ---- */

static struct ndev *nw_cur(void) { return NW.n ? &NW.d[NW.sel] : NULL; }

/* (a field typed in: a manual one's, not DHCP's or the hardware's) */
static int nw_editable(int i)
{
	struct ndev *d = nw_cur();

	return d && (d->method == M_MANUAL || nw_slip(d)) && !(nw_slip(d) && i == F_MASK);
}

static struct nf *nw_nf(void)
{
	char *f = nw_cur()->fld[NW.focus];

	if (nwf.s != f || nwf.len != (int)strlen(f))
		nf_init(&nwf, f, sizeof(nw_cur()->fld[0]));
	return &nwf;
}

/* what was last shown: only what's changed since drawn again */
static struct {
	int valid, sel, method, speed, focus, held, n, up;
	char fld[NF][16], msg[96], status[NDEV][32];
} nw_was;

static void nw_part(struct win *w, int x0, int y0, int x1, int y1);
static void nw_field_part(struct win *w, int i);

static void nw_mark(void)
{
	struct ndev *d = nw_cur();
	int i;

	nw_was.valid = 1;
	nw_was.sel = NW.sel;
	nw_was.n = NW.n;
	nw_was.method = d ? d->method : 0;
	nw_was.up = d && if_up(d->ifn, NULL, NULL);
	nw_was.speed = d ? d->speed : 0;
	nw_was.focus = NW.focus;
	nw_was.held = NW.held;
	if (d)
		memcpy(nw_was.fld, d->fld, sizeof(nw_was.fld));
	memcpy(nw_was.msg, NW.msg, sizeof(nw_was.msg));
	for (i = 0; i < NW.n; i++)
		nw_status(&NW.d[i], nw_was.status[i], sizeof(nw_was.status[i]));
}

static void nw_show(void)
{
	struct win *w = nw_win;
	struct ndev *d = nw_cur();
	char st[32];
	int i;

	if (!w)
		return;
	if (!nw_was.valid || !d || nw_was.sel != NW.sel || nw_was.n != NW.n ||
	    nw_was.method != d->method) {
		win_redraw(w);
		nw_mark();
		return;
	}
	for (i = 0; i < NW.n; i++) {
		nw_status(&NW.d[i], st, sizeof(st));
		if (strcmp(st, nw_was.status[i]))
			nw_part(w, 12, NL_Y + i * NL_ROW, NW_W - 12, NL_Y + (i + 1) * NL_ROW);
	}
	{
		int up = if_up(d->ifn, NULL, NULL);	/* (on or off: DHCP's fields all change) */

		for (i = 0; i < NF; i++)
			if (strcmp(nw_was.fld[i], d->fld[i]) || (up != nw_was.up && !nw_editable(i)) ||
			    (nw_was.focus != NW.focus && (i == nw_was.focus || i == NW.focus)))
				nw_field_part(w, i);
	}
	if (nw_was.speed != d->speed)
		nw_part(w, NFX - 2, NCFG_Y - 2, NW_W - 12, NCFG_Y + 18);
	if (strcmp(nw_was.msg, NW.msg))
		nw_part(w, 12, NMSG_Y, NW_W - 12, NBTN_Y - 4);
	if (nw_was.held != NW.held)
		for (i = 0; i < NNB; i++)
			if (i == nw_was.held || i == NW.held)
				nw_part(w, nw_bx[i] - 3, NBTN_Y - 3, nw_bx[i] + NBTN_W + 3,
					NBTN_Y + NBTN_H + 3);
	nw_mark();
}

static const u16 nw_ring[11] = { 0x1F00, 0x6080, 0x4040, 0x8020, 0x8020, 0x8020, 0x8020, 0x8020,
				 0x4040, 0x6080, 0x1F00 };
static const u16 nw_dot[11] = { 0, 0, 0x0E00, 0x1F00, 0x3F80, 0x3F80, 0x3F80, 0x1F00, 0x0E00, 0, 0 };

static void nw_radio(int x, int y, int on, const char *label)
{
	blit(x, y + 1, 11, 11, nw_ring, P_SET);
	if (on)
		blit(x, y + 1, 11, 11, nw_dot, P_SET);
	text(x + 16, y, label, BLACK);
}

/* (the speeds' radios: x of each) */
static const int nw_spx[3] = { NFX, NFX + 70, NFX + 140 };
static const int nw_sp[3] = { 9600, 19200, 38400 };

static void nw_draw(struct win *w, struct rect r)
{
	static const char *const lab[NF] = { "Address:", "Subnet mask:", "Router:", "Name server:" };
	struct ndev *d = nw_cur();
	int i, x0 = w->x, y0 = w->y;

	fill(r.x0, r.y0, r.x1, r.y1, WHITE);
	text(x0 + 12, y0 + 10, "Connect via:", BLACK);
	rect(x0 + 10, y0 + NL_Y - 2, NW_W - 20, NL_ROWS * NL_ROW + 4, BLACK);
	for (i = 0; i < NW.n && i < NL_ROWS; i++) {
		int y = y0 + NL_Y + i * NL_ROW, on = i == NW.sel;
		char st[32];

		nw_status(&NW.d[i], st, sizeof(st));
		if (on)
			fill(x0 + 11, y, x0 + NW_W - 11, y + NL_ROW, BLACK);
		text(x0 + 16, y + 3, NW.d[i].label, on ? WHITE : BLACK);
		text(x0 + NW_W - 16 - str_w(st), y + 3, st, on ? WHITE : BLACK);
	}
	if (!d)
		return;
	if (nw_slip(d)) {
		text(x0 + 12, y0 + NCFG_Y + 2, "Speed:", BLACK);
		for (i = 0; i < 3; i++) {
			char k[8];

			put_num(k, nw_sp[i], 0);
			nw_radio(x0 + nw_spx[i], y0 + NCFG_Y + 2, d->speed == nw_sp[i], k);
		}
	} else {
		text(x0 + 12, y0 + NCFG_Y + 2, "Configure:", BLACK);
		nw_radio(x0 + NFX, y0 + NCFG_Y + 2, d->method == M_MANUAL, "Manually");
		nw_radio(x0 + NFX + 100, y0 + NCFG_Y + 2, d->method == M_DHCP, "Using DHCP");
	}
	for (i = 0; i < NF; i++) {
		int y = y0 + nw_fy[i];

		if (nw_slip(d) && i == F_MASK)
			continue;
		text(x0 + 12, y + 2, nw_slip(d) && i == F_ROUTER ? "Other end:" : lab[i], BLACK);
		if (nw_editable(i)) {
			rect(x0 + NFX, y, NFW, NFLD_H, BLACK);
			if (i == NW.focus)
				tbox_draw(nw_nf(), x0 + NFX + 4, y + 2, NFW - 8, 1);
			else
				text(x0 + NFX + 4, y + 2, d->fld[i], BLACK);
		} else		/* (DHCP's: what it gave, not to type in) */
			text(x0 + NFX + 4, y + 2, if_up(d->ifn, NULL, NULL) ? d->fld[i] : "(from DHCP)", BLACK);
	}
	if (d->hw[0]) {
		/* (the address past the label, as wide as the font has it:
		 * the ROM's Chicago is wider than ours) */
		int hx = max(NFX + 16, 12 + str_w("Hardware address:") + 8);

		text(x0 + 12, y0 + NHW_Y, "Hardware address:", BLACK);
		text(x0 + hx, y0 + NHW_Y, d->hw, BLACK);
		text(x0 + NW_W - 12 - str_w(d->ifn), y0 + NHW_Y, d->ifn, BLACK);
	}
	fill(x0 + 12, y0 + NMSG_Y - 4, x0 + NW_W - 12, y0 + NMSG_Y - 3, BLACK);
	text(x0 + 12, y0 + NMSG_Y, NW.msg, BLACK);
	for (i = 0; i < NNB; i++) {
		int x = x0 + nw_bx[i], y = y0 + NBTN_Y;

		fill(x, y, x + NBTN_W, y + NBTN_H, i == NW.held ? BLACK : WHITE);
		rect(x, y, NBTN_W, NBTN_H, BLACK);
		if (i == NB_ON) {
			rect(x - 2, y - 2, NBTN_W + 4, NBTN_H + 4, BLACK);
			rect(x - 3, y - 3, NBTN_W + 6, NBTN_H + 6, BLACK);
		}
		text(x + (NBTN_W - str_w(nw_blab[i])) / 2, y + (NBTN_H - font_h) / 2, nw_blab[i],
		     i == NW.held ? WHITE : BLACK);
	}
}

static int nw_in(int x, int y, int bx, int by, int bw, int bh)
{
	return x >= bx && x < bx + bw && y >= by && y < by + bh;
}

static void nw_act(int b)
{
	struct ndev *d = nw_cur();

	if (NW.busy || !d)
		return;
	if (b == NB_SAVE)
		nw_save();
	else if (b == NB_OFF) {
		nw_off(d);
		SET(NW.msg, d->label, ": off.");
	} else
		nw_on(d);
	nw_show();
	tray_check();
}

static void nw_part(struct win *w, int x0, int y0, int x1, int y1)
{
	if (!quiet() && !w->tile)
		repaint(R(w->x + x0, w->y + y0, w->x + x1, w->y + y1));
}

static void nw_field_part(struct win *w, int i)
{
	nw_part(w, NFX - 2, nw_fy[i] - 2, NW_W - 12, nw_fy[i] + NFLD_H + 2);
}

/* (the first field to type in, the focus there) */
static void nw_focus_first(void)
{
	int i;

	for (i = 0; i < NF; i++)
		if (nw_editable(i)) {
			NW.focus = i;
			return;
		}
	NW.focus = F_ADDR;
}

static void nw_click(struct win *w, int x, int y, int dbl)
{
	struct ndev *d = nw_cur();
	int i, was = NW.focus;

	(void)dbl;
	if (!d)
		return;
	if (nw_in(x, y, 10, NL_Y, NW_W - 20, NL_ROWS * NL_ROW)) {
		i = (y - NL_Y) / NL_ROW;
		if (i < NW.n && i != NW.sel) {
			NW.sel = i;
			nw_focus_first();
			nw_show();	/* (another's settings: all of it) */
		}
		return;
	}
	if (nw_slip(d)) {
		for (i = 0; i < 3; i++)
			if (nw_in(x, y, nw_spx[i], NCFG_Y, 66, 16) && d->speed != nw_sp[i]) {
				d->speed = nw_sp[i];
				nw_show();
				return;
			}
	} else if (nw_in(x, y, NFX, NCFG_Y, 90, 16) || nw_in(x, y, NFX + 100, NCFG_Y, 110, 16)) {
		int m = nw_in(x, y, NFX, NCFG_Y, 90, 16) ? M_MANUAL : M_DHCP;

		if (m != d->method) {
			d->method = m;
			nw_focus_first();
			nw_show();	/* (its fields change: all of it) */
		}
		return;
	}
	for (i = 0; i < NF; i++)
		if (nw_editable(i) && nw_in(x, y, NFX, nw_fy[i], NFW, NFLD_H)) {
			NW.focus = i;
			tbox_down(nw_nf(), w->x + NFX + 4, w->x + x, w->y + y);
			nw_drag = 1;
			nw_field_part(w, i);
		}
	if (NW.focus != was)
		nw_field_part(w, was);
	for (i = 0; i < NNB; i++)
		if (nw_in(x, y, nw_bx[i], NBTN_Y, NBTN_W, NBTN_H)) {
			NW.held = i;
			nw_part(w, nw_bx[i] - 3, NBTN_Y - 3, nw_bx[i] + NBTN_W + 3, NBTN_Y + NBTN_H + 3);
		}
}

static void nw_tick(struct win *w)
{
	static long long at;

	/* (the interfaces' status, each 2 s: a cable, an address from DHCP) */
	if (loop_ms - at >= 2000) {
		at = loop_ms;
		nw_show();
	}
	if (!nw_drag)
		return;
	if (!button)
		nw_drag = 0;
	else if (nw_editable(NW.focus) && nf_drag(nw_nf(), tbox_index(nw_nf(), mx - w->x - NFX - 4)))
		nw_field_part(w, NW.focus);
}

static void nw_up(struct win *w, int x, int y)
{
	int b = NW.held;

	nw_drag = 0;
	if (b < 0)
		return;
	NW.held = -1;
	nw_part(w, nw_bx[b] - 3, NBTN_Y - 3, nw_bx[b] + NBTN_W + 3, NBTN_Y + NBTN_H + 3);
	if (nw_in(x - w->x, y - w->y, nw_bx[b], NBTN_Y, NBTN_W, NBTN_H))
		nw_act(b);
}

static void nw_key(struct win *w, const char *k, int n)
{
	struct nf *t;
	int ch = (u8)k[0], x0, x1, i, used;

	if (ch == 'W' - '@' || ch == 'Q' - '@') {
		win_close(w);
		return;
	}
	if (ch == '\r' || ch == '\n') {
		nw_act(NB_ON);
		return;
	}
	if (!nw_cur() || !nw_editable(NW.focus))
		return;
	t = nw_nf();
	if (ch == 'C' - '@' || ch == 'X' - '@') {
		if (nf_sel(t, &x0, &x1) && ch == 'X' - '@')
			nf_cut(t);
		else if (x1 > x0)
			nf_copy(t);
	} else if (ch == 'V' - '@') {		/* an address in: its digits and dots */
		char *p = slurp("/tmp/.clipboard"), a[16];
		int m = 0;

		for (; *p && m < 15; p++)
			if ((*p >= '0' && *p <= '9') || *p == '.')
				a[m++] = *p;
			else if (m)
				break;
		if (m)
			nf_insert(t, a, m);
	} else if (ch == '\t') {
		int was = NW.focus, j;

		for (j = 0; j < NF; j++) {	/* (the next to type in; Shift-Tab back) */
			NW.focus = (NW.focus + (shift_state() & 1 ? NF - 1 : 1)) % NF;
			if (nw_editable(NW.focus))
				break;
		}
		nf_all(nw_nf());
		nw_field_part(w, was);
	} else
		for (i = 0; i < n; i += used ? used : 1) {	/* (an address: digits, dots) */
			ch = (u8)k[i];
			used = 1;
			if (ch >= ' ' && ch != 127 && !((ch >= '0' && ch <= '9') || ch == '.'))
				continue;
			nf_key(t, k + i, n - i, &used);
		}
	nw_field_part(w, NW.focus);
}

static void nw_close(struct win *w)
{
	(void)w;
	nw_win = NULL;
}

static const struct win_ops nw_ops = { nw_draw, nw_key, nw_close, nw_click, nw_tick, NULL, nw_up,
	.app = "Network" };

/* the menu bar's network icon, every 2 s: drawn again if it's changed */
static void tray_check(void)
{
	static long long at;
	int on;

	if (loop_ms - at < 2000 && tray_shown >= 0)
		return;
	at = loop_ms;
	on = net_up();
	if (on != tray_shown) {
		tray_shown = on;
		repaint(R(TRAY_X, 0, TRAY_X + TRAY_W, MBH - 1));
	}
#ifdef SND_PANEL
	sntp_check(on);			/* (the clock from a time server, when it's time) */
#endif
}

static void network(void)
{
	struct win *w;
	int i;

	if (nw_win) {
		if (nw_win->tile)
			restore_tile(nw_win);
		else
			win_raise(nw_win);
		return;
	}
	w = new_win(NW_W, NW_H, "Network", &nw_ops);
	if (!w)
		return;
	nw_win = w;
	NW.held = -1;
	nw_scan();
	for (i = 0; i < NW.n; i++)
		nw_fill(&NW.d[i]);
	for (i = 0; i < NW.n; i++)	/* (the one on, chosen) */
		if (NW.d[i].present && if_up(NW.d[i].ifn, NULL, NULL)) {
			NW.sel = i;
			break;
		}
	nw_focus_first();
	if (!NW.msg[0])
		strcpy(NW.msg, net_up() ? "Choose an interface to set it up." : "Not connected.");
	nw_was.valid = 0;
	center_new(w);
	win_add(w);
	nw_load(0, 1);		/* (its saved settings, for those not on) */
	nw_mark();
}
