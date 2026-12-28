/*
 * Network (the 68030 and 68040 Macs' desktop: nugdesk.c includes it for
 * MMUMAC; the Plus and the Lisa keep their own, smaller): the system's
 * network interfaces, each set up on its own, as Mac OS's TCP/IP panel --
 *
 *  - every interface the kernel has (/sys/class/net: the BlueSCSI's
 *    DaynaPORT, a Comm Slot or built-in SONIC, a NuBus 8390 card), and the
 *    serial port (SLIP), each by what it is (its driver), its status;
 *  - its status in words, a dot by it (green connected, yellow on the
 *    way, red no cable, gray off);
 *  - three tabs (the Details sheet's), as Mac OS X's Network: TCP/IP (Using DHCP, or Manually:
 *    an address, subnet mask, router; the serial port's speed), DNS (two
 *    name servers and a search domain -- DHCP's own if left empty, else
 *    these over them; those in use shown), Hardware (its hardware address,
 *    name and driver, cable, MTU, what's been sent and received, live);
 *  - the page as System Settings' Network: each connection a row, its
 *    dot, its name and status, a switch to turn it on and off (more than
 *    one may be on: the last turned on with a router has the default
 *    route); under them the chosen one's address, router and name servers
 *    as they are; Renew Lease (DHCP's: asked again, for the same address)
 *    and Details..., a sheet of the tabs below with Cancel and OK -- OK
 *    the settings in use now, if it's on, and kept; Cancel them as they
 *    were. All of it kept in Nugget HD's NugPrefs:Network, which are on
 *    too -- those turned on again at the start.
 *
 * The settings are kept by the kind of interface (dev.sonic.*, dev.dayna.*,
 * dev.8390.*, dev.slip.*), not its name: eth0 and eth1 change places as
 * cards come and go. The old panel's eth.* and slip.* are read too.
 */

#define NW_W	400
#define NW_H	296		/* (the SE/30's screen: 342 high) */
#define NFX	130		/* the fields' left */
#define NFW	170
#define NFLD_H	18
#define NBTN_W	90
#define NBTN_H	20
#define NBTN_Y	(NW_H - 30)
#define NL_Y	12		/* the connections' list: a row each, its switch */
#define NL_ROW	32
#define NL_ROWS	4
#define NSW_W	36		/* a row's switch (On/Off) */
#define NSW_H	18
#define NSW_X	(NW_W - 22 - NSW_W)
#define NSUM_Y	(NL_Y + NL_ROWS * NL_ROW + 12)	/* the chosen one's summary */
#define NSUM_ROW	18
#define NSUM_N	5
#define NTAB_Y	34		/* (the Details sheet's tabs, under its title) */
#define NTAB_W	96
#define NTAB_H	18
#define NPAN_Y	(NTAB_Y + NTAB_H)	/* the tab's panel */
#define NPAN_H	(NMSG_Y - 6 - NPAN_Y)
#define NROW(k)	(NPAN_Y + 8 + (k) * 22)	/* a panel's rows */
#define NHROW(k)	(NPAN_Y + 6 + (k) * 18)	/* the Hardware tab's */
#define NMSG_Y	(NBTN_Y - 22)
#define NDEV	6

enum { F_ADDR, F_MASK, F_ROUTER, F_DNS, F_DNS2, F_SEARCH, NF };
enum { NT_TCP, NT_DNS, NT_HW, NNT };
static const char *const nw_tlab[NNT] = { "TCP/IP", "DNS", "Hardware" };
#define F_TAB(i)	((i) < F_DNS ? NT_TCP : NT_DNS)
#define F_ROW(i)	((i) < F_DNS ? (i) + 1 : (i) - F_DNS)
#define F_Y(i)		nw_fy(i)
static int nw_fy(int i);
enum { NB_RENEW, NB_TOGGLE, NB_APPLY, NNB };
static const int nw_bx[NNB] = { 12, NW_W - 12 - 2 * NBTN_W - 12, NW_W - 12 - NBTN_W };
enum { M_MANUAL, M_DHCP };

struct ndev {
	char ifn[IFNAMSIZ];		/* (its name now: eth0, sl0) */
	char kind[8];			/* (what it is: sonic, dayna, 8390, slip, or its name) */
	char label[40], hw[20], drv[16];
	int present, method, speed, want;	/* (want: on, kept so -- at the start too) */
	char fld[NF][40];
};

static struct {
	struct ndev d[NDEV];
	int n, sel, focus, held, busy, tried, tab, renewing;
	int sheet;			/* (the Details sheet shown) */
	struct ndev was;		/* (the chosen one as the sheet opened: Cancel's) */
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
		strncpy(d->drv, b, sizeof(d->drv) - 1);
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
			strcpy(d->drv, "slip");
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

/* (resolv.conf's: its name servers, a space between, into ns; its search
 * domains into sd -- either NULL) */
static void name_servers(char *ns, int nn, char *sd, int sn)
{
	char *p = slurp("/tmp/resolv.conf"), *l;

	if (ns)
		ns[0] = 0;
	if (sd)
		sd[0] = 0;
	for (l = p; *l; l += strcspn(l, "\n"), l += *l == '\n') {
		int k = !strncmp(l, "nameserver ", 11) ? 11 : !strncmp(l, "search ", 7) ? 7 :
			!strncmp(l, "domain ", 7) ? 7 : 0;
		char v[48], *o = k == 11 ? ns : sd;
		int on = k == 11 ? nn : sn, m;

		if (!k || !o)
			continue;
		m = strcspn(l + k, "\r\n");
		if (m > 47)
			m = 47;
		memcpy(v, l + k, m);
		v[m] = 0;
		if ((int)(strlen(o) + m + 2) < on)
			cat(o, on, o[0] ? " " : "", v, (char *)0);
	}
}

/* (its status, as the list shows it) */
static struct ndev *nw_doing;		/* (the one a job is turning on) */
enum { NS_GONE, NS_OFF, NS_WAIT, NS_CABLE, NS_NOADDR, NS_ON };

/* (where it is: NS_*, its address into a) */
static int nw_state(const struct ndev *d, char *a)
{
	char c[4] = "", p[64];

	a[0] = 0;
	if (!d->present)
		return NS_GONE;
	if (d == nw_doing)
		return NS_WAIT;
	if (!if_up(d->ifn, a, NULL))
		return NS_OFF;
	if (!nw_slip(d)) {
		SET(p, "/sys/class/net/", d->ifn, "/carrier");
		nw_line(p, c, sizeof(c));
		if (c[0] == '0')
			return NS_CABLE;
	}
	return a[0] && strcmp(a, "0.0.0.0") ? NS_ON : NS_NOADDR;
}

/* (its status, as the list shows it) */
static void nw_status(const struct ndev *d, char *out, int n)
{
	static const char *const w[] = { "Not available", "Off", "Connecting...", "Cable unplugged",
					 "No address", "Connected" };
	char a[16];

	out[0] = 0;
	cat(out, n, w[nw_state(d, a)], (char *)0);
}

/* (and in full, under it) */
static int nw_status_long(const struct ndev *d, char *out, int n)
{
	char a[16];
	int st = nw_state(d, a);

	out[0] = 0;
	switch (st) {
	case NS_GONE:
		cat(out, n, "Not found on this Mac.", (char *)0);
		break;
	case NS_OFF:
		cat(out, n, "Off.", (char *)0);
		break;
	case NS_WAIT:
		cat(out, n, d->method == M_DHCP && !nw_slip(d) ? (NW.renewing ? "Renewing the lease..." :
		    "Getting an address from DHCP...") : "Connecting...", (char *)0);
		break;
	case NS_CABLE:
		cat(out, n, "On, but its cable is unplugged.", (char *)0);
		break;
	case NS_NOADDR:
		cat(out, n, "On, with no address.", (char *)0);
		break;
	default:
		/* (the address on its own line: this short, for Chicago's
		 * width on a real Mac -- "Connected as 192.168.1.123, using
		 * DHCP." ran off the panel) */
		cat(out, n, nw_slip(d) ? "Connected." : d->method == M_DHCP ? "Connected, using DHCP." :
		    "Connected, set manually.", (char *)0);
	}
	return st;
}

/* an interface that's on: what it has, into its fields (DHCP's, or as set) */
static void nw_fill(struct ndev *d)
{
	char a[16] = "", m[16] = "", r[16] = "";

	if (!if_up(d->ifn, a, m) || !a[0])
		return;
	router_of(d->ifn, r);
	strcpy(d->fld[F_ADDR], a);
	strcpy(d->fld[F_MASK], m);
	if (r[0] || d->method == M_DHCP)
		strcpy(d->fld[F_ROUTER], r);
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

/*
 * resolv.conf for d: its name servers if it has them, else those there
 * (DHCP's: keep) or fall (the router's, set manually); its search domains,
 * else those there.
 */
static void write_dns(const struct ndev *d, const char *fall)
{
	char b[300], ns[100], sd[100], *t;
	int fd;

	name_servers(ns, sizeof(ns), sd, sizeof(sd));
	b[0] = 0;
	if (d->fld[F_DNS][0] || d->fld[F_DNS2][0]) {
		if (d->fld[F_DNS][0])
			ADD(b, "nameserver ", d->fld[F_DNS], "\n");
		if (d->fld[F_DNS2][0])
			ADD(b, "nameserver ", d->fld[F_DNS2], "\n");
	} else if (fall)
		ADD(b, "nameserver ", fall, "\n");
	else
		for (t = strtok(ns, " "); t; t = strtok(NULL, " "))
			ADD(b, "nameserver ", t, "\n");
	if (d->fld[F_SEARCH][0])
		ADD(b, "search ", d->fld[F_SEARCH], "\n");
	else if (sd[0] && !fall)
		ADD(b, "search ", sd, "\n");
	fd = open("/tmp/resolv.conf", O_WRONLY | O_CREAT | O_TRUNC, 0644);
	if (fd >= 0) {
		write(fd, b, strlen(b));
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
static void nw_save(int quiet);

/* a job done (DHCP's, SLIP's): its last line said, if it failed */
static void nw_done(int ok_)
{
	struct ndev *d = nw_doing;
	char *p = slurp("/tmp/.network"), *l = NULL;

	int renew = NW.renewing;

	NW.busy = 0;
	NW.renewing = 0;
	nw_doing = NULL;
	for (; *p; p += strcspn(p, "\n"), p += *p == '\n')
		if (*p > ' ')
			l = p;
	NW.msg[0] = 0;
	if (d && ok_) {
		if (d->fld[F_DNS][0] || d->fld[F_DNS2][0] || d->fld[F_SEARCH][0])
			write_dns(d, NULL);	/* (its own over DHCP's) */
		nw_fill(d);
		cat(NW.msg, sizeof(NW.msg), renew ? "Lease renewed: " : "Connected: ", d->fld[F_ADDR], ".",
		    (char *)0);
	} else if (d) {
		if (d->method == M_DHCP && !nw_slip(d)) {
			cat(NW.msg, sizeof(NW.msg), "No DHCP server answered. Check the cable, or set it up manually.",
			    (char *)0);
			if (!renew)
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
	char cmd[200], k[8], *a = d->fld[F_ADDR], *m = d->fld[F_MASK], *r = d->fld[F_ROUTER],
	     *s = d->fld[F_DNS], *s2 = d->fld[F_DNS2];

	if (!d->present) {
		SET(NW.msg, d->label, " isn't here.");
		return -1;
	}
	if (d->method == M_MANUAL || nw_slip(d)) {
		if ((a[0] && !valid(a)) || (r[0] && !valid(r)) || (s[0] && !valid(s)) || (s2[0] && !valid(s2)) ||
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
		write_dns(d, s[0] || d->fld[F_DNS2][0] ? NULL : gw);
		SET(NW.msg, "Connected: ", a, ".");
		return 0;
	}
	NW.msg[0] = 0;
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

static const char *const nw_fkey[NF] = { "address", "mask", "router", "dns", "dns2", "search" };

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
						strncpy(d->fld[i], eq + 1, sizeof(d->fld[i]) - 1);
						d->fld[i][sizeof(d->fld[i]) - 1] = 0;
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
					strncpy(d->fld[i], eq + 1, sizeof(d->fld[i]) - 1);
					d->fld[i][sizeof(d->fld[i]) - 1] = 0;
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
	}
	for (i = 0; i < NW.n; i++) {
		nw_fill(&NW.d[i]);
		if (win && NW.d[i].present && if_up(NW.d[i].ifn, NULL, NULL))
			NW.d[i].want = 1;	/* (on now: kept on, whatever was saved) */
	}
	unlink("/tmp/.netprefs");
	nw_show();
}

static void nw_load(int d, int win)
{
	(void)d;
	unlink("/tmp/.netprefs");
	hfs_ask(nw_loaded, win, "c", "/hd/NugPrefs/Network", "/tmp/.netprefs");
}

static void nw_saved(const char *a, int quiet)
{
	char wy[60];

	unlink("/tmp/.netsave");
	if (ok(a)) {
		sync();		/* (on the disk now: the Mac may be switched off next) */
		if (!quiet)
			strcpy(NW.msg, "Applied, and kept on Nugget HD.");
	}
	else
		SET(NW.msg, "Not kept: ", field(a, 2, wy, sizeof(wy)));
	nw_show();
}

/* all of them, and which are on, kept (quiet: nothing said when done --
 * a Turn On's, a Turn Off's) */
static void nw_save(int quiet)
{
	char b[3200], k[8];
	int fd, n, i, j;

	b[0] = 0;
	for (i = 0; i < NW.n; i++) {
		struct ndev *d = &NW.d[i];
		char pre[20];

		SET(pre, "dev.", d->kind, ".");
		put_num(k, d->speed, 0);
		ADD(b, pre, "method=", d->method == M_DHCP ? "dhcp" : "manual", "\n");
		ADD(b, pre, "on=", d->want ? "1" : "0", "\n");
		if (nw_slip(d))
			ADD(b, pre, "speed=", k, "\n");
		for (j = 0; j < NF; j++)	/* (DHCP's own not kept: its DNS is) */
			if (d->method == M_MANUAL || nw_slip(d) || j >= F_DNS)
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
	hfs_ask(NULL, 0, "k", "/hd/NugPrefs", NULL);
	hfs_ask(NULL, 0, "x", "/hd/NugPrefs/Network", NULL);
	hfs_ask(nw_saved, quiet, "c", "/tmp/.netsave", "/hd/NugPrefs/Network");
}

/* ---- the window ---- */

static struct ndev *nw_cur(void) { return NW.n ? &NW.d[NW.sel] : NULL; }

/* (a field's row: the serial port's other end up where its mask isn't) */
static int nw_fy(int i)
{
	return NROW(F_ROW(i) - (i == F_ROUTER && nw_cur() && nw_slip(nw_cur())));
}

/* (a field typed in, on the tab shown: a manual one's TCP/IP, any one's
 * DNS -- not DHCP's address, nor the serial port's mask) */
static int nw_editable(int i)
{
	struct ndev *d = nw_cur();

	if (!d || !NW.sheet || F_TAB(i) != NW.tab)
		return 0;
	if (i >= F_DNS)
		return 1;
	return (d->method == M_MANUAL || nw_slip(d)) && !(nw_slip(d) && i == F_MASK);
}

/* (one of names, not addresses: the search domains) */
#define F_NAMES(i)	((i) == F_SEARCH)

static struct nf *nw_nf(void)
{
	char *f = nw_cur()->fld[NW.focus];

	if (nwf.s != f || nwf.len != (int)strlen(f))
		nf_init(&nwf, f, F_NAMES(NW.focus) ? sizeof(nw_cur()->fld[0]) : 16);
	return &nwf;
}

/* the buttons: each one's label now (NULL: not there), and whether it may
 * be pressed -- the page's Renew Lease and Details..., the sheet's Cancel
 * and OK */
static const char *nw_blabel(int b)
{
	if (NW.sheet)
		return b == NB_TOGGLE ? "Cancel" : b == NB_APPLY ? "OK" : NULL;
	return b == NB_RENEW ? "Renew Lease" : b == NB_APPLY ? "Details..." : NULL;
}

/* (on: on, or on the way) */
static int nw_is_on(const struct ndev *d)
{
	return d == nw_doing || (d->present && if_up(d->ifn, NULL, NULL));
}

static int nw_benabled(int b)
{
	struct ndev *d = nw_cur();

	if (!d || !nw_blabel(b))
		return 0;
	if (b == NB_RENEW)
		return !NW.busy && !nw_slip(d) && d->method == M_DHCP && d->present && if_up(d->ifn, NULL, NULL);
	if (b == NB_APPLY && NW.sheet)
		return !NW.busy;
	return 1;
}

/* (the page's summary of the chosen one, k of NSUM_N: as it is now) */
static void nw_sum_line(const struct ndev *d, int k, const char **lab, char *v, int n)
{
	static const char *const L[NSUM_N] = { "Status:", "IP address:", "Subnet mask:", "Router:",
					       "Name servers:" };
	char a[16] = "", m[16] = "", r[16] = "";
	int up = d->present && if_up(d->ifn, a, m) && a[0];

	*lab = k == 3 && nw_slip(d) ? "Other end:" : L[k];
	v[0] = 0;
	if (k == 0) {
		nw_status_long(d, v, n);
		return;
	}
	if (!up) {
		cat(v, n, "-", (char *)0);
		return;
	}
	if (k == 1)
		cat(v, n, a, (char *)0);
	else if (k == 2)
		cat(v, n, m, (char *)0);
	else if (k == 3) {
		router_of(d->ifn, r);
		cat(v, n, r[0] ? r : nw_slip(d) ? d->fld[F_ROUTER] : "(none)", (char *)0);
	} else {
		name_servers(v, n, NULL, 0);
		if (!v[0])
			cat(v, n, "(none)", (char *)0);
	}
}

/* (the Hardware tab's lines, k of NHW: its label, its value now) */
#define NHW	5
static void nw_hw_line(const struct ndev *d, int k, const char **lab, char *v, int n)
{
	static const char *const L[NHW] = { "MAC address:", "Interface:", "Link:", "Sent:", "Received:" };
	char p[80], t[24];

	*lab = L[k];
	v[0] = 0;
	if (k == 0) {
		cat(v, n, d->hw[0] ? d->hw : "(none)", (char *)0);
		return;
	}
	if (k == 1) {
		cat(v, n, d->ifn[0] ? d->ifn : "-", d->drv[0] ? " (" : "", d->drv, d->drv[0] ? ")" : "", (char *)0);
		if (d->ifn[0] && d->present) {
			SET(p, "/sys/class/net/", d->ifn, "/mtu");
			nw_line(p, t, sizeof(t));
			if (t[0])
				cat(v, n, ", MTU ", t, (char *)0);
		}
		return;
	}
	if (!d->present || !d->ifn[0]) {
		cat(v, n, "-", (char *)0);
		return;
	}
	if (k == 2) {
		if (nw_slip(d)) {
			put_num(t, d->speed, 0);
			cat(v, n, "Serial, ", t, " bps", (char *)0);
			return;
		}
		SET(p, "/sys/class/net/", d->ifn, "/carrier");
		nw_line(p, t, sizeof(t));
		cat(v, n, !if_up(d->ifn, NULL, NULL) ? "(interface off)" : t[0] == '1' ? "Cable connected" : "Cable unplugged",
		    (char *)0);
		return;
	}
	{	/* (the bytes and packets each way, counted since the start) */
		const char *dir = k == 3 ? "tx" : "rx";
		unsigned long long by, pk;
		char *e;

		SET(p, "/sys/class/net/", d->ifn, "/statistics/", dir, "_bytes");
		nw_line(p, t, sizeof(t));
		by = strtoull(t, &e, 10);
		SET(p, "/sys/class/net/", d->ifn, "/statistics/", dir, "_packets");
		nw_line(p, t, sizeof(t));
		pk = strtoull(t, &e, 10);
		if (by < 10000)
			put_num(t, (long)by, 0), cat(v, n, t, " bytes", (char *)0);
		else if (by < 10000000ULL)
			put_num(t, (long)(by / 1024), 0), cat(v, n, t, " KB", (char *)0);
		else
			put_num(t, (long)(by >> 20), 0), cat(v, n, t, " MB", (char *)0);
		put_num(t, (long)pk, 0);
		cat(v, n, ", ", t, pk == 1 ? " packet" : " packets", (char *)0);
	}
}

/* what was last shown: only what's changed since drawn again */
static struct {
	int valid, sel, method, speed, focus, held, n, tab, sheet, busy;
	char fld[NF][40], msg[96], status[NDEV][32], dns[100], hw[NHW][48], sum[NSUM_N][100];
	char blab[NNB][16];
	int ben[NNB];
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
	nw_was.tab = NW.tab;
	nw_was.sheet = NW.sheet;
	nw_was.busy = NW.busy;
	nw_was.method = d ? d->method : 0;
	nw_was.speed = d ? d->speed : 0;
	nw_was.focus = NW.focus;
	nw_was.held = NW.held;
	if (d) {
		memcpy(nw_was.fld, d->fld, sizeof(nw_was.fld));
		for (i = 0; i < NHW; i++) {
			const char *l;

			nw_hw_line(d, i, &l, nw_was.hw[i], sizeof(nw_was.hw[i]));
		}
		for (i = 0; i < NSUM_N; i++) {
			const char *l;

			nw_sum_line(d, i, &l, nw_was.sum[i], sizeof(nw_was.sum[i]));
		}
	}
	name_servers(nw_was.dns, sizeof(nw_was.dns), NULL, 0);
	memcpy(nw_was.msg, NW.msg, sizeof(nw_was.msg));
	for (i = 0; i < NW.n; i++)
		nw_status(&NW.d[i], nw_was.status[i], sizeof(nw_was.status[i]));
	for (i = 0; i < NNB; i++) {
		const char *l = nw_blabel(i);

		nw_was.blab[i][0] = 0;
		if (l)
			strncpy(nw_was.blab[i], l, sizeof(nw_was.blab[i]) - 1);
		nw_was.ben[i] = nw_benabled(i);
	}
}

static void nw_btn_part(struct win *w, int b)
{
	nw_part(w, nw_bx[b] - 4, NBTN_Y - 4, nw_bx[b] + NBTN_W + 4, NBTN_Y + NBTN_H + 4);
}

static void nw_show(void)
{
	struct win *w = nw_win;
	struct ndev *d = nw_cur();
	char st[100];
	int i;

	if (!w)
		return;
	if (!nw_was.valid || !d || nw_was.sel != NW.sel || nw_was.n != NW.n || nw_was.tab != NW.tab ||
	    nw_was.sheet != NW.sheet || nw_was.method != d->method || nw_was.speed != d->speed) {
		win_redraw(w);
		nw_mark();
		return;
	}
	if (!NW.sheet) {
		for (i = 0; i < NW.n && i < NL_ROWS; i++) {	/* (a row: its dot, status and switch) */
			nw_status(&NW.d[i], st, sizeof(st));
			if (strcmp(st, nw_was.status[i]) || nw_was.busy != NW.busy)
				nw_part(w, 11, NL_Y + i * NL_ROW, NW_W - 11, NL_Y + (i + 1) * NL_ROW);
		}
		for (i = 0; i < NSUM_N; i++) {
			const char *l;

			nw_sum_line(d, i, &l, st, sizeof(nw_was.sum[i]));
			if (strcmp(st, nw_was.sum[i]))
				nw_part(w, 12, NSUM_Y + i * NSUM_ROW - 2, NW_W - 12, NSUM_Y + (i + 1) * NSUM_ROW - 2);
		}
	} else if (NW.tab == NT_HW)
		for (i = 0; i < NHW; i++) {
			const char *l;

			nw_hw_line(d, i, &l, st, sizeof(nw_was.hw[i]));
			if (strcmp(st, nw_was.hw[i]))
				nw_part(w, NFX, NHROW(i), NW_W - 12, NHROW(i) + 16);
		}
	else {
		int up = if_up(d->ifn, NULL, NULL);	/* (on or off: DHCP's fields all change) */

		for (i = 0; i < NF; i++)
			if (F_TAB(i) == NW.tab &&
			    (strcmp(nw_was.fld[i], d->fld[i]) || (!nw_editable(i) && up != (strcmp(nw_was.sum[1], "-") != 0)) ||
			     (nw_was.focus != NW.focus && (i == nw_was.focus || i == NW.focus))))
				nw_field_part(w, i);
		if (NW.tab == NT_DNS) {
			name_servers(st, sizeof(nw_was.dns), NULL, 0);
			if (strcmp(st, nw_was.dns))
				nw_part(w, 12, NROW(3), NW_W - 12, NROW(3) + 18);
		}
	}
	if (strcmp(nw_was.msg, NW.msg))
		nw_part(w, 12, NMSG_Y, NW_W - 12, NBTN_Y - 4);
	for (i = 0; i < NNB; i++) {
		const char *l = nw_blabel(i);

		if ((nw_was.held != NW.held && (i == nw_was.held || i == NW.held)) ||
		    strcmp(nw_was.blab[i], l ? l : "") || nw_was.ben[i] != nw_benabled(i))
			nw_btn_part(w, i);
	}
	nw_mark();
}

static const u16 nw_ring[11] = { 0x1F00, 0x6080, 0x4040, 0x8020, 0x8020, 0x8020, 0x8020, 0x8020,
				 0x4040, 0x6080, 0x1F00 };
static const u16 nw_dot[11] = { 0, 0, 0x0E00, 0x1F00, 0x3F80, 0x3F80, 0x3F80, 0x1F00, 0x0E00, 0, 0 };
static const u16 nw_disc[11] = { 0x1F00, 0x7FC0, 0x7FC0, 0xFFE0, 0xFFE0, 0xFFE0, 0xFFE0, 0xFFE0,
				 0x7FC0, 0x7FC0, 0x1F00 };

static void nw_radio(int x, int y, int on, const char *label)
{
	blit(x, y + 1, 11, 11, nw_ring, P_SET);
	if (on)
		blit(x, y + 1, 11, 11, nw_dot, P_SET);
	text(x + 16, y, label, BLACK);
}

/* (the status's dot: in color, green, yellow, red or gray; else black,
 * filled when connected) */
static void nw_status_dot(int x, int y, int st)
{
#ifdef COLOR8
	u8 c = st == NS_ON ? 20 + 6 * 4 : st == NS_WAIT || st == NS_NOADDR ? 20 + 36 * 5 + 6 * 4 :
	       st == NS_CABLE ? 20 + 36 * 5 : C_SHAD;	/* (the palette's cube: 20 + 36r + 6g + b) */
	int r, k;

	for (r = 0; r < 11; r++)
		for (k = 0; k < 11; k++)
			if (nw_disc[r] & (0x8000 >> k))
				cpx(x + k, y + 1 + r, c);
	blit(x, y + 1, 11, 11, nw_ring, P_SET);
#else
	blit(x, y + 1, 11, 11, st == NS_ON ? nw_disc : nw_ring, P_SET);
	if (st == NS_WAIT || st == NS_NOADDR)
		blit(x, y + 1, 11, 11, nw_dot, P_SET);
#endif
}

/* (the speeds' radios: x of each) */
static const int nw_spx[3] = { NFX, NFX + 70, NFX + 140 };
static const int nw_sp[3] = { 9600, 19200, 38400 };

/* a row's switch: on, the knob at the right, the bar filled (blue, in
 * color); off, at the left, the bar light. Rounded, as System Settings' */
static void nw_switch(int x, int y, int on, int en, int hl)
{
	static const u8 bar[NSW_H] = { 6, 4, 2, 2, 1, 1, 0, 0, 0, 0, 0, 0, 1, 1, 2, 2, 4, 6 };
	static const u8 knob[14] = { 4, 2, 1, 1, 0, 0, 0, 0, 0, 0, 1, 1, 2, 4 };
	int r, kx = on ? x + NSW_W - 16 : x + 2;

	for (r = 0; r < NSW_H; r++) {
#ifdef COLOR8
		fill_c(x + bar[r], y + r, x + NSW_W - bar[r], y + r + 1,
		       !en ? C_LITE : !on ? C_SHAD : hl ? 20 + 6 * 1 + 3 : 20 + 6 * 2 + 5);
		/* (the cube's 0, 0x66, 0xFF; on the row's blue, 0, 0x33, 0x99) */
#else
		fill(x + bar[r], y + r, x + NSW_W - bar[r], y + r + 1, on && !hl ? BLACK : WHITE);	/* (on the black row: white, its knob black) */
		if (!on) {
			fill(x + bar[r], y + r, x + bar[r] + 1, y + r + 1, BLACK);
			fill(x + NSW_W - bar[r] - 1, y + r, x + NSW_W - bar[r], y + r + 1, BLACK);
			if (r == 0 || r == NSW_H - 1)
				fill(x + bar[r], y + r, x + NSW_W - bar[r], y + r + 1, BLACK);
		}
#endif
	}
	for (r = 0; r < 14; r++) {
#ifdef COLOR8
		fill(kx + knob[r], y + 2 + r, kx + 14 - knob[r], y + 3 + r, WHITE);
#else
		fill(kx + knob[r], y + 2 + r, kx + 14 - knob[r], y + 3 + r, on && hl ? BLACK : WHITE);
		if (!on) {
			fill(kx + knob[r], y + 2 + r, kx + knob[r] + 1, y + 3 + r, BLACK);
			fill(kx + 13 - knob[r], y + 2 + r, kx + 14 - knob[r], y + 3 + r, BLACK);
			if (r == 0 || r == 13)
				fill(kx + knob[r], y + 2 + r, kx + 14 - knob[r], y + 3 + r, BLACK);
		}
#endif
	}
}

static void nw_draw_list(int x0, int y0)
{
	char st[100];
	int i;

	rect(x0 + 10, y0 + NL_Y - 2, NW_W - 20, NL_ROWS * NL_ROW + 4, BLACK);
	for (i = 0; i < NW.n && i < NL_ROWS; i++) {
		struct ndev *e = &NW.d[i];
		int y = y0 + NL_Y + i * NL_ROW, sel = i == NW.sel;

		if (sel)
#ifdef COLOR8
			fill_c(x0 + 11, y, x0 + NW_W - 11, y + NL_ROW, 20 + 6 * 2 + 5);
#else
			fill(x0 + 11, y, x0 + NW_W - 11, y + NL_ROW, BLACK);
#endif
		nw_status_dot(x0 + 18, y + 3, nw_status_long(e, st, sizeof(st)));
		text(x0 + 36, y + 3, e->label, sel ? WHITE : BLACK);
		nw_status(e, st, sizeof(st));
#ifdef COLOR8
		if (!sel)
			text_ink(x0 + 36, y + 17, st, C_SHAD);
		else
#endif
		text(x0 + 36, y + 17, st, sel ? WHITE : BLACK);
		if (e->present)
			nw_switch(x0 + NSW_X, y + (NL_ROW - NSW_H) / 2, nw_is_on(e), !NW.busy, i == NW.sel);
	}
	if (!NW.n)
		text(x0 + 20, y0 + NL_Y + 8, "No network hardware was found.", BLACK);
}

static void nw_draw(struct win *w, struct rect r)
{
	static const char *const lab[NF] = { "IPv4 address:", "Subnet mask:", "Router:", "Name server:",
					     "Second server:", "Search domains:" };
	struct ndev *d = nw_cur();
	int i, x0 = w->x, y0 = w->y;
	char st[100];

	fill(r.x0, r.y0, r.x1, r.y1, WHITE);
	if (!NW.sheet) {		/* the page: the list, the chosen one's summary */
		nw_draw_list(x0, y0);
		if (d)
			for (i = 0; i < NSUM_N; i++) {
				const char *l;
				int y = y0 + NSUM_Y + i * NSUM_ROW;

				nw_sum_line(d, i, &l, st, sizeof(st));
				text(x0 + 20, y, l, BLACK);
				if (i == 0) {
					nw_status_dot(x0 + NFX, y - 1, nw_status_long(d, st, sizeof(st)));
					text(x0 + NFX + 18, y, st, BLACK);
				} else
					text(x0 + NFX, y, st, BLACK);
			}
		goto buttons;
	}
	if (!d)
		return;
	/* the Details sheet: its name, then the tabs, the one shown joined to its panel */
	nw_status_dot(x0 + 12, y0 + 9, nw_status_long(d, st, sizeof(st)));
	text(x0 + 30, y0 + 10, d->label, BLACK);
	rect(x0 + 10, y0 + NPAN_Y, NW_W - 20, NPAN_H, BLACK);
	for (i = 0; i < NNT; i++) {
		int tx = x0 + 16 + i * (NTAB_W + 4), ty = y0 + NTAB_Y + (i == NW.tab ? 0 : 2);

		fill(tx + 2, ty, tx + NTAB_W - 2, ty + 1, BLACK);
		fill(tx, ty + 2, tx + 1, y0 + NPAN_Y, BLACK);
		fill(tx + NTAB_W - 1, ty + 2, tx + NTAB_W, y0 + NPAN_Y, BLACK);
		fill(tx + 1, ty + 1, tx + 2, ty + 2, BLACK);
		fill(tx + NTAB_W - 2, ty + 1, tx + NTAB_W - 1, ty + 2, BLACK);
		if (i == NW.tab)
			fill(tx + 1, y0 + NPAN_Y, tx + NTAB_W - 1, y0 + NPAN_Y + 1, WHITE);
#ifdef COLOR8
		text_ink(tx + (NTAB_W - str_w(nw_tlab[i])) / 2, ty + 2, nw_tlab[i], i == NW.tab ? C_BLACK : C_SHAD);
#else
		text(tx + (NTAB_W - str_w(nw_tlab[i])) / 2, ty + 2, nw_tlab[i], BLACK);
#endif
	}

	if (NW.tab == NT_TCP) {
		if (nw_slip(d)) {
			text(x0 + 20, y0 + NROW(0) + 2, "Speed:", BLACK);
			for (i = 0; i < 3; i++) {
				char k[8];

				put_num(k, nw_sp[i], 0);
				nw_radio(x0 + nw_spx[i], y0 + NROW(0) + 2, d->speed == nw_sp[i], k);
			}
		} else {
			text(x0 + 20, y0 + NROW(0) + 2, "Configure:", BLACK);
			nw_radio(x0 + NFX, y0 + NROW(0) + 2, d->method == M_DHCP, "Using DHCP");
			nw_radio(x0 + NFX + 110, y0 + NROW(0) + 2, d->method == M_MANUAL, "Manually");
		}
	}
	if (NW.tab != NT_HW)
		for (i = 0; i < NF; i++) {
			int y = y0 + F_Y(i);

			if (F_TAB(i) != NW.tab || (nw_slip(d) && i == F_MASK))
				continue;
			text(x0 + 20, y + 2, nw_slip(d) && i == F_ROUTER ? "Other end:" : lab[i], BLACK);
			if (nw_editable(i)) {
				rect(x0 + NFX, y, NFW, NFLD_H, BLACK);
				if (i == NW.focus)
					tbox_draw(nw_nf(), x0 + NFX + 4, y + 2, NFW - 8, 1);
				else
					text(x0 + NFX + 4, y + 2, d->fld[i], BLACK);
			} else		/* (DHCP's: what it gave, not to type in) */
				text(x0 + NFX + 4, y + 2, if_up(d->ifn, NULL, NULL) ? d->fld[i] : "(from DHCP)", BLACK);
		}
	if (NW.tab == NT_DNS) {
		char ns[100];

		name_servers(ns, sizeof(ns), NULL, 0);
		text(x0 + 20, y0 + NROW(3) + 2, "In use:", BLACK);
		text(x0 + NFX + 4, y0 + NROW(3) + 2, ns[0] ? ns : "(none)", BLACK);
	}
	if (NW.tab == NT_HW)
		for (i = 0; i < NHW; i++) {
			const char *l;

			nw_hw_line(d, i, &l, st, sizeof(st));
			text(x0 + 20, y0 + NHROW(i), l, BLACK);
			text(x0 + NFX, y0 + NHROW(i), st, BLACK);
		}
buttons:
	text(x0 + 12, y0 + NMSG_Y, NW.msg, BLACK);
	for (i = 0; i < NNB; i++)	/* (the desktop's buttons: Platinum's on a color screen) */
		if (nw_blabel(i))
			rbutton(x0 + nw_bx[i], y0 + NBTN_Y, NBTN_W, NBTN_H, nw_blabel(i), i == NB_APPLY,
				i == NW.held && nw_benabled(i), nw_benabled(i));
}

static int nw_in(int x, int y, int bx, int by, int bw, int bh)
{
	return x >= bx && x < bx + bw && y >= by && y < by + bh;
}

/* (its DNS fields right: addresses, or empty) */
static int nw_dns_ok(const struct ndev *d)
{
	if ((d->fld[F_DNS][0] && !valid(d->fld[F_DNS])) || (d->fld[F_DNS2][0] && !valid(d->fld[F_DNS2]))) {
		strcpy(NW.msg, "A name server isn't a valid address (as 1.1.1.1).");
		return 0;
	}
	return 1;
}

/* Renew Lease: DHCP asked again, for the address it has (-r) */
static void nw_renew(struct ndev *d)
{
	char cmd[200], a[16] = "";

	if_up(d->ifn, a, NULL);
	stop_named("udhcpc", d->ifn);
	SET(cmd, "udhcpc -i ", d->ifn, " -n -q -t 4 -T 3", a[0] ? " -r " : "", a,
	    " -s /etc/udhcpc.script >/tmp/.network 2>&1");
	NW.busy = 1;
	NW.renewing = 1;
	nw_doing = d;
	NW.msg[0] = 0;
	if (job_run(nw_done, "/bin/sh", "-c", cmd, NULL) < 0) {
		NW.busy = NW.renewing = 0;
		nw_doing = NULL;
		strcpy(NW.msg, "It couldn't be started.");
	}
}

/* (one turned on or off: its row's switch) */
static void nw_toggle(struct ndev *d)
{
	if (!d->present || NW.busy)
		return;
	if (if_up(d->ifn, NULL, NULL)) {
		nw_off(d);
		d->want = 0;
		strcpy(NW.msg, "Turned off.");
	} else if (nw_dns_ok(d) && nw_on(d) == 0)
		d->want = 1;
	nw_save(1);	/* (kept: on or off at the start as now) */
}

static void nw_focus_first(void);

static void nw_act(int b)
{
	struct ndev *d = nw_cur();

	if (!d || !nw_benabled(b))
		return;
	if (!NW.sheet) {
		if (b == NB_RENEW)
			nw_renew(d);
		else if (b == NB_APPLY) {	/* Details...: the sheet, its settings as now */
			NW.was = *d;
			NW.sheet = 1;
			NW.tab = NT_TCP;
			NW.msg[0] = 0;
			nw_focus_first();
		}
	} else if (b == NB_TOGGLE) {		/* Cancel: as they were */
		*d = NW.was;
		NW.sheet = 0;
		NW.msg[0] = 0;
	} else {			/* OK: in use now, if it's on, and kept */
		if (!nw_dns_ok(d)) {
			nw_show();
			return;
		}
		NW.sheet = 0;
		if (d->present && if_up(d->ifn, NULL, NULL)) {
			if (d->method == M_DHCP && !nw_slip(d)) {
				write_dns(d, NULL);	/* (DHCP's address as it is: the DNS over it) */
				nw_save(0);
			} else if (nw_on(d) == 0)
				nw_save(0);
		} else
			nw_save(0);
	}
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
	nw_part(w, NFX - 2, F_Y(i) - 2, NW_W - 12, F_Y(i) + NFLD_H + 2);
}

/* (the first field to type in on the tab, the focus there) */
static void nw_focus_first(void)
{
	int i;

	for (i = 0; i < NF; i++)
		if (nw_editable(i)) {
			NW.focus = i;
			return;
		}
	NW.focus = NW.tab == NT_DNS ? F_DNS : F_ADDR;
}

static void nw_click(struct win *w, int x, int y, int dbl)
{
	struct ndev *d = nw_cur();
	int i, was = NW.focus;

	(void)dbl;
	for (i = 0; i < NNB; i++)
		if (nw_benabled(i) && nw_in(x, y, nw_bx[i], NBTN_Y, NBTN_W, NBTN_H)) {
			NW.held = i;
			nw_btn_part(w, i);
			return;
		}
	if (!NW.sheet) {		/* the page: a row chosen, or its switch */
		if (nw_in(x, y, 10, NL_Y, NW_W - 20, NL_ROWS * NL_ROW)) {
			i = (y - NL_Y) / NL_ROW;
			if (i >= NW.n)
				return;
			if (i != NW.sel) {
				NW.sel = i;
				nw_focus_first();
			}
			if (nw_in(x, y, NSW_X - 4, NL_Y + i * NL_ROW, NSW_W + 8, NL_ROW))
				nw_toggle(&NW.d[i]);
			nw_show();
			tray_check();
		}
		return;
	}
	if (!d)
		return;
	for (i = 0; i < NNT; i++)
		if (nw_in(x, y, 16 + i * (NTAB_W + 4), NTAB_Y, NTAB_W, NTAB_H)) {
			if (i != NW.tab) {
				NW.tab = i;
				nw_focus_first();
				nw_show();
			}
			return;
		}
	if (NW.tab == NT_TCP && y >= NROW(0) && y < NROW(0) + 16) {
		if (nw_slip(d)) {
			for (i = 0; i < 3; i++)
				if (nw_in(x, y, nw_spx[i], NROW(0), 66, 16) && d->speed != nw_sp[i]) {
					d->speed = nw_sp[i];
					nw_show();
				}
		} else if (nw_in(x, y, NFX, NROW(0), 104, 16) || nw_in(x, y, NFX + 110, NROW(0), 90, 16)) {
			int m = nw_in(x, y, NFX, NROW(0), 104, 16) ? M_DHCP : M_MANUAL;

			if (m != d->method) {
				d->method = m;
				nw_focus_first();
				nw_show();	/* (its fields change: all of it) */
			}
		}
		return;
	}
	for (i = 0; i < NF; i++)
		if (nw_editable(i) && nw_in(x, y, NFX, F_Y(i), NFW, NFLD_H)) {
			NW.focus = i;
			tbox_down(nw_nf(), w->x + NFX + 4, w->x + x, w->y + y);
			nw_drag = 1;
			nw_field_part(w, i);
		}
	if (NW.focus != was)
		nw_field_part(w, was);
}

static void nw_tick(struct win *w)
{
	static long long at;

	/* (the interfaces' status, each 2 s: a cable, an address from DHCP,
	 * the bytes sent and received) */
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
	nw_btn_part(w, b);
	if (nw_in(x - w->x, y - w->y, nw_bx[b], NBTN_Y, NBTN_W, NBTN_H))
		nw_act(b);
}

/* (a character a field takes: an address's digits and dots; a domain's
 * letters, digits, - and ., spaces between) */
static int nw_takes(int f, int ch)
{
	if ((ch >= '0' && ch <= '9') || ch == '.')
		return 1;
	return F_NAMES(f) && ((ch >= 'a' && ch <= 'z') || (ch >= 'A' && ch <= 'Z') || ch == '-' || ch == ' ');
}

static void nw_key(struct win *w, const char *k, int n)
{
	struct nf *t;
	int ch = (u8)k[0], x0, x1, i, used;

	if (ch == 'W' - '@' || ch == 'Q' - '@') {
		win_close(w);
		return;
	}
	if (ch == '\r' || ch == '\n') {	/* (the sheet's OK) */
		if (NW.sheet)
			nw_act(NB_APPLY);
		return;
	}
	if (ch == 033 && n == 1) {		/* (Escape: the sheet's Cancel) */
		if (NW.sheet)
			nw_act(NB_TOGGLE);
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
	} else if (ch == 'V' - '@') {		/* pasted: what the field takes */
		char *p = slurp("/tmp/.clipboard"), a[40];
		int m = 0, lim = F_NAMES(NW.focus) ? 39 : 15;

		for (; *p && m < lim; p++)
			if (nw_takes(NW.focus, (u8)*p))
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
		for (i = 0; i < n; i += used ? used : 1) {
			ch = (u8)k[i];
			used = 1;
			if (ch >= ' ' && ch != 127 && !nw_takes(NW.focus, ch))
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

/* (the page, in Settings, or a window of its own: what's there, as it is) */
static void nw_init(struct win *w)
{
	int i;

	nw_win = w;
	NW.held = -1;
	nw_scan();
	for (i = 0; i < NW.n; i++)
		nw_fill(&NW.d[i]);
	for (i = NW.n - 1; i >= 0; i--)	/* (those on, kept so; the first of them chosen) */
		if (NW.d[i].present && if_up(NW.d[i].ifn, NULL, NULL)) {
			NW.d[i].want = 1;
			NW.sel = i;
		}
	nw_focus_first();
	NW.msg[0] = 0;
	NW.sheet = 0;
	nw_was.valid = 0;
	nw_load(0, 1);		/* (its saved settings, for those not on) */
	nw_mark();
}

static void network(void)
{
	struct win *w;

#ifdef SETWIN
	if (sw_route(PG_NET, 0))
		return;
#endif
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
	center_new(w);
	win_add(w);
	nw_init(w);
}
