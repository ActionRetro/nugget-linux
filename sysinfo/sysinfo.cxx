// sysinfo.cxx: System Info -- what this Nugget Mac is and what's in
// it, a tab a subject, as a modern Mac's About This Mac and System
// Information: Overview (the machine, drawn, and its main facts), Processor
// (its use, a graph of the last minutes, /proc/cpuinfo), Memory (a bar of
// what's used, cached and free), Storage (each volume's bar, the SCSI
// disks), Displays (the screen, its colors), Network (each interface, the
// router, the name servers), Devices (input, sound, NuBus, the interrupts)
// and Software (the system, the kernel, the boot options, the apps).
//
// A native app on the SDK and nugui (C++), for the 68030 and 68040 Macs and
// the Color Classic's PowerPC card. Every two seconds the CPU is sampled
// (its graph kept going) and the tab in front read again; only what changed
// is drawn -- a row, a bar's part, the graph's newest column.
//
// File > Save Report (Command-S): every tab as text, Nugget HD's
// "System Report.txt".
//
#include "nugui.h"
#include <algorithm>
#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <dirent.h>
#include <fcntl.h>
#include <unistd.h>
#include <time.h>
#include <sys/ioctl.h>
#include <sys/stat.h>
#include <sys/statvfs.h>
#include <sys/socket.h>
#include <sys/utsname.h>
#include <sys/sysinfo.h>
#include <net/if.h>
#include <netinet/in.h>
#include <arpa/inet.h>
#include <linux/fb.h>
#include <gnu/libc-version.h>

using namespace nui;

#ifdef __powerpc__
#define NUGGET	"Nugget Linux PPC 0.6"
#else
#define NUGGET	"Nugget Linux 68K 0.6"
#endif

static const char *ABOUT =
	"System Info\n"
	"What this Mac is and what's in it: its\n"
	"processor, memory, disks, screen, network,\n"
	"devices and software, a tab each.\n"
	"File > Save Report puts it all in Nugget HD's\n"
	"System Report.txt.";

// ---- reading the system ----

static string slurp(const string &path)
{
	string s;
	int fd = open(path.c_str(), O_RDONLY);
	if (fd < 0)
		return s;
	char b[2048];
	int n;
	while ((n = read(fd, b, sizeof b)) > 0 && s.size() < 65536)
		s.append(b, n);
	close(fd);
	return s;
}

static string line1(const string &path)	// (a sysfs file's first line)
{
	string s = slurp(path);
	size_t e = s.find('\n');
	if (e != string::npos)
		s.erase(e);
	return s;
}

static string trim(const string &s)
{
	size_t a = s.find_first_not_of(" \t\r\n"), b = s.find_last_not_of(" \t\r\n");
	return a == string::npos ? "" : s.substr(a, b - a + 1);
}

static vector<string> split_lines(const string &s)
{
	vector<string> v;
	size_t p = 0;
	while (p < s.size()) {
		size_t e = s.find('\n', p);
		if (e == string::npos)
			e = s.size();
		v.push_back(s.substr(p, e - p));
		p = e + 1;
	}
	return v;
}

// a "Key: value" file's value (cpuinfo, meminfo, hardware): "" if none
static string field(const string &text, const string &key)
{
	for (const string &l : split_lines(text)) {
		size_t c = l.find(':');
		if (c != string::npos && trim(l.substr(0, c)) == key)
			return trim(l.substr(c + 1));
	}
	return "";
}

static long kb_of(const string &meminfo, const string &key)
{
	return atol(field(meminfo, key).c_str());
}

static string num(long long n)	// (with commas: 1,234,567)
{
	char b[32];
	snprintf(b, sizeof b, "%lld", n < 0 ? -n : n);
	string s = b, o;
	int k = 0;
	for (int i = (int)s.size() - 1; i >= 0; i--) {
		o.insert(o.begin(), s[i]);
		if (++k % 3 == 0 && i)
			o.insert(o.begin(), ',');
	}
	return n < 0 ? "-" + o : o;
}

static string size_str(double bytes)	// (as the Finder: KB, MB, GB)
{
	char b[32];
	if (bytes < 1024)
		snprintf(b, sizeof b, "%d bytes", (int)bytes);
	else if (bytes < 1024 * 1024)
		snprintf(b, sizeof b, "%.0f KB", bytes / 1024);
	else if (bytes < 10.0 * 1024 * 1024)
		snprintf(b, sizeof b, "%.1f MB", bytes / 1048576);
	else if (bytes < 1024.0 * 1024 * 1024)
		snprintf(b, sizeof b, "%.0f MB", bytes / 1048576);
	else
		snprintf(b, sizeof b, "%.2f GB", bytes / 1073741824);
	return b;
}

static string kb_str(long kb) { return size_str(kb * 1024.0); }

static string since_str(long secs)
{
	char b[64];
	long d = secs / 86400, h = secs / 3600 % 24, m = secs / 60 % 60;
	if (secs < 60)
		snprintf(b, sizeof b, "%ld second%s", secs, secs == 1 ? "" : "s");
	else if (secs < 3600)
		snprintf(b, sizeof b, "%ld minute%s", m, m == 1 ? "" : "s");
	else if (!d)
		snprintf(b, sizeof b, "%ld hour%s, %ld minute%s", h, h == 1 ? "" : "s", m, m == 1 ? "" : "s");
	else
		snprintf(b, sizeof b, "%ld day%s, %ld hour%s", d, d == 1 ? "" : "s", h, h == 1 ? "" : "s");
	return b;
}

// ---- the machine ----

struct Machine {
	string model;		// "Macintosh Color Classic"
	string cpu;		// "Motorola 68040", "PowerPC 601"
	string mhz;		// "43 MHz" ("" unknown)
	long ram_kb;		// (fitted, as near as it's said)
	bool compact;		// (a compact Mac: its picture one)
	bool dark;		// (its case black: the Macintosh TV)
};
static Machine M;

static string hw_model()
{
#ifdef __powerpc__
	return "Macintosh Color Classic";	// (the card's: the only one it's in)
#else
	string m = field(slurp("/proc/hardware"), "Model");
	return m.empty() ? "Macintosh" : m;
#endif
}

static long ram_fitted_kb()
{
	// (m68k: /proc/hardware's System Memory; else /proc/iomem's System RAM)
	string sm = field(slurp("/proc/hardware"), "System Memory");
	if (!sm.empty())
		return atol(sm.c_str());
	long long sum = 0;
	for (const string &l : split_lines(slurp("/proc/iomem"))) {
		if (l.empty() || l[0] == ' ' || l.find("System RAM") == string::npos)
			continue;
		unsigned long long a, b;
		if (sscanf(l.c_str(), "%llx-%llx", &a, &b) == 2)
			sum += b - a + 1;
	}
	if (sum)
		return sum / 1024;
	return kb_of(slurp("/proc/meminfo"), "MemTotal");
}

static void machine_init()
{
	string ci = slurp("/proc/cpuinfo");
	M.model = hw_model();
#ifdef __powerpc__
	string c = field(ci, "cpu");
	M.cpu = "PowerPC " + (c.empty() ? string("601") : c.substr(0, c.find(' ')));
	string k = field(ci, "clock");
	if (!k.empty())
		M.mhz = std::to_string(atoi(k.c_str())) + " MHz";
#else
	string c = field(ci, "CPU");
	M.cpu = "Motorola " + (c.empty() ? string("680x0") : c);
	string k = field(ci, "Clocking");
	if (!k.empty()) {
		double f = atof(k.c_str());
		if (f > 0)
			M.mhz = "about " + std::to_string((int)(f + 0.5)) + " MHz";
	}
#endif
	M.ram_kb = ram_fitted_kb();
	const char *big[] = { "Quadra", "Centris", "Performa", "LC", "II", "NeXT" };
	M.compact = true;
	for (const char *b : big)
		if (M.model.find(b) != string::npos && M.model.find("Classic") == string::npos &&
		    M.model.find("SE") == string::npos)
			M.compact = false;
	M.dark = M.model.find("TV") != string::npos;
}

// ---- the screen ----

struct Screen {
	bool ok;
	string id;
	int w, h, bpp, line;
	unsigned long mem, addr;
	int visual;
};

static Screen screen_info()
{
	Screen s = {};
	int fd = open("/dev/fb0", O_RDONLY);
	if (fd < 0)
		return s;
	struct fb_fix_screeninfo f;
	struct fb_var_screeninfo v;
	if (!ioctl(fd, FBIOGET_FSCREENINFO, &f) && !ioctl(fd, FBIOGET_VSCREENINFO, &v)) {
		s.ok = true;
		s.id = string(f.id, strnlen(f.id, sizeof f.id));
		s.w = v.xres, s.h = v.yres, s.bpp = v.bits_per_pixel;
		s.line = f.line_length;
		s.mem = f.smem_len, s.addr = f.smem_start;
		s.visual = f.visual;
	}
	close(fd);
	return s;
}

static string colors_str(int bpp)
{
	if (bpp <= 1)
		return "Black and white";
	if (bpp <= 8)
		return std::to_string(1 << bpp) + (nug_colors() > 2 ? " colors" : " grays");
	return "Millions of colors";
}

// the screen's maker, by its driver's name
static string screen_kind(const string &id)
{
	if (id.find("DAFB") != string::npos || id == "OFfb display" || id.find("OFfb") != string::npos)
		return "DAFB (the logic board's video)";
	if (id.find("RBV") != string::npos || id.find("V8") != string::npos)
		return "the logic board's video";
	if (id.find("Monochrome") != string::npos || id.find("SE/30") != string::npos)
		return "built-in black and white";
	return id;
}

// ---- rows: what a tab says, and what a report prints ----

struct Row {
	string k, v;
	bool head;
};
typedef vector<Row> Rows;

static void head(Rows &r, const string &t, const string &v = "")
{
	if (!r.empty())
		r.push_back({ "", "", false });
	r.push_back({ t, v, true });
}
static void add(Rows &r, const string &k, const string &v) { r.push_back({ k, v, false }); }

// ---- the CPU, sampled ----

static unsigned long long cpu_busy0, cpu_all0;
static int cpu_pct = -1;
static vector<int> cpu_hist;		// (oldest first; a sample each 2 s)
#define HIST	240

static void cpu_sample()
{
	string s = slurp("/proc/stat");
	unsigned long long u, n, sy, id, io = 0, irq = 0, sirq = 0;
	if (sscanf(s.c_str(), "cpu %llu %llu %llu %llu %llu %llu %llu", &u, &n, &sy, &id, &io, &irq,
		   &sirq) < 4)
		return;
	unsigned long long busy = u + n + sy + irq + sirq, all = busy + id + io;
	if (cpu_all0 && all > cpu_all0)
		cpu_pct = (int)((busy - cpu_busy0) * 100 / (all - cpu_all0));
	cpu_busy0 = busy, cpu_all0 = all;
	if (cpu_pct >= 0) {
		cpu_hist.push_back(cpu_pct);
		if ((int)cpu_hist.size() > HIST)
			cpu_hist.erase(cpu_hist.begin());
	}
}

static string load_str()
{
	double a, b, c;
	string s = slurp("/proc/loadavg");
	if (sscanf(s.c_str(), "%lf %lf %lf", &a, &b, &c) != 3)
		return "";
	char t[64];
	snprintf(t, sizeof t, "%.2f, %.2f, %.2f", a, b, c);
	return t;
}

static int processes()
{
	int n = 0;
	DIR *d = opendir("/proc");
	struct dirent *e;
	while (d && (e = readdir(d)))
		if (e->d_name[0] >= '1' && e->d_name[0] <= '9')
			n++;
	if (d)
		closedir(d);
	return n;
}

// ---- each tab's rows ----

static Rows rows_processor()
{
	Rows r;
	head(r, "Processor");
	add(r, "Type", M.cpu);
	if (!M.mhz.empty())
		add(r, "Speed", M.mhz);
	if (cpu_pct >= 0)
		add(r, "In use", std::to_string(cpu_pct) + "%");
	add(r, "Load average", load_str());
	add(r, "Processes", std::to_string(processes()));
#ifdef __powerpc__
	add(r, "Card", "Apple Processor Upgrade Card");
	add(r, "Logic board CPU", "Motorola 68040 (idle)");
#endif
	head(r, "Processor details");
	for (const string &l : split_lines(slurp("/proc/cpuinfo"))) {
		size_t c = l.find(':');
		if (c == string::npos)
			continue;
		string k = trim(l.substr(0, c)), v = trim(l.substr(c + 1));
		if (!k.empty())
			add(r, k, v);
	}
	return r;
}

struct Mem {
	long total, free, avail, buffers, cached, shared, slab, swap_t, swap_f;
	long used() const { long u = total - free - buffers - cached - slab; return u < 0 ? 0 : u; }
};

static Mem mem_now()
{
	string m = slurp("/proc/meminfo");
	Mem x;
	x.total = kb_of(m, "MemTotal");
	x.free = kb_of(m, "MemFree");
	x.avail = kb_of(m, "MemAvailable");
	x.buffers = kb_of(m, "Buffers");
	x.cached = kb_of(m, "Cached");
	x.shared = kb_of(m, "Shmem");
	x.slab = kb_of(m, "Slab");
	x.swap_t = kb_of(m, "SwapTotal");
	x.swap_f = kb_of(m, "SwapFree");
	return x;
}

static Rows rows_memory()
{
	Mem m = mem_now();
	Rows r;
	head(r, "Memory");
	add(r, "Installed", kb_str(M.ram_kb));
	add(r, "For programs", kb_str(m.total));
	if (M.ram_kb > m.total)
		add(r, "Kernel and reserved", kb_str(M.ram_kb - m.total));
	head(r, "In use now");
	add(r, "Programs", kb_str(m.used()));
	add(r, "Disk cache", kb_str(m.cached + m.buffers));
	add(r, "Kernel tables", kb_str(m.slab));
	add(r, "Shared", kb_str(m.shared));
	add(r, "Free", kb_str(m.free));
	add(r, "Available", kb_str(m.avail));
	head(r, "Swap");
	if (m.swap_t)
		add(r, "Used", kb_str(m.swap_t - m.swap_f) + " of " + kb_str(m.swap_t));
	else
		add(r, "Swap", "None");
	return r;
}

// a mounted volume, a disk's
struct Vol {
	string name, dir, dev, type;
	double size, avail;
};

static string vol_name(const string &dir)
{
	if (dir == "/hd")
		return "Nugget HD";
	if (dir == "/")
		return "System (the root)";
	size_t s = dir.rfind('/');
	return s == string::npos ? dir : dir.substr(s + 1);
}

static vector<Vol> volumes()
{
	vector<Vol> v;
	for (const string &l : split_lines(slurp("/proc/mounts"))) {
		char dev[128], dir[128], type[32];
		if (sscanf(l.c_str(), "%127s %127s %31s", dev, dir, type) != 3)
			continue;
		string t = type;
		if (t == "proc" || t == "sysfs" || t == "devtmpfs" || t == "devpts" || t == "tmpfs" ||
		    t == "debugfs" || t == "cgroup" || t == "cgroup2" || t == "rootfs" || t == "ramfs" ||
		    t == "securityfs" || t == "pstore" || t == "configfs" || t == "mqueue")
			continue;
		struct statvfs s;
		if (statvfs(dir, &s) || !s.f_blocks)
			continue;
		bool dup = false;
		for (const Vol &o : v)
			if (o.dev == dev)
				dup = true;	// (the same disk mounted twice: a bind)
		if (dup)
			continue;
		Vol x;
		x.dir = dir, x.dev = dev, x.type = t, x.name = vol_name(dir);
		x.size = (double)s.f_blocks * s.f_frsize;
		x.avail = (double)s.f_bavail * s.f_frsize;
		v.push_back(x);
	}
	return v;
}

static Rows rows_storage()
{
	Rows r;
	for (const Vol &x : volumes()) {
		head(r, x.name, x.dir);
		add(r, "Capacity", size_str(x.size));
		add(r, "Available", size_str(x.avail));
		add(r, "Used", size_str(x.size - x.avail));
		add(r, "Format", x.type);
		add(r, "Device", x.dev);
	}
	// the disks: /sys/block's, their SCSI IDs and makers
	DIR *d = opendir("/sys/block");
	struct dirent *e;
	vector<string> names;
	while (d && (e = readdir(d)))
		if (e->d_name[0] != '.' && strncmp(e->d_name, "loop", 4) && strncmp(e->d_name, "ram", 3))
			names.push_back(e->d_name);
	if (d)
		closedir(d);
	std::sort(names.begin(), names.end());
	for (const string &n : names) {
		string b = "/sys/block/" + n;
		string vendor = trim(line1(b + "/device/vendor")), model = trim(line1(b + "/device/model"));
		string rev = trim(line1(b + "/device/rev"));
		double sz = atof(line1(b + "/size").c_str()) * 512;
		head(r, "Disk " + n, vendor.empty() && model.empty() ? "" : vendor + " " + model);
		char lk[256];
		int k = readlink((b + "/device").c_str(), lk, sizeof lk - 1);
		if (k > 0) {	// (".../0:0:3:0": host, channel, ID, LUN)
			lk[k] = 0;
			const char *t = strrchr(lk, '/');
			int h, c, id, lun;
			if (t && sscanf(t + 1, "%d:%d:%d:%d", &h, &c, &id, &lun) == 4)
				add(r, "SCSI ID", std::to_string(id));
		}
		if (!rev.empty())
			add(r, "Firmware", rev);
		if (sz > 0)
			add(r, "Size", size_str(sz));
		int parts = 0;
		DIR *pd = opendir(b.c_str());
		while (pd && (e = readdir(pd)))
			if (!strncmp(e->d_name, n.c_str(), n.size()) && e->d_name[n.size()])
				parts++;
		if (pd)
			closedir(pd);
		if (parts)
			add(r, "Partitions", std::to_string(parts));
	}
	return r;
}

static Rows rows_displays()
{
	Rows r;
	Screen s = screen_info();
	head(r, "Built-in display");
	if (!s.ok) {
		add(r, "Screen", "Not found (/dev/fb0)");
		return r;
	}
	add(r, "Resolution", std::to_string(s.w) + " x " + std::to_string(s.h));
	add(r, "Colors", colors_str(s.bpp));
	add(r, "Depth", std::to_string(s.bpp) + (s.bpp == 1 ? " bit a pixel" : " bits a pixel"));
	add(r, "Video", screen_kind(s.id));
	add(r, "Driver", s.id);
	add(r, "Video memory", size_str(s.mem));
	char a[32];
	snprintf(a, sizeof a, "$%08lX", s.addr);
	add(r, "Address", a);
	add(r, "Bytes a row", std::to_string(s.line));
	add(r, "Palette", s.visual == FB_VISUAL_PSEUDOCOLOR ? "Set by programs (a color table)" :
	    s.visual == FB_VISUAL_STATIC_PSEUDOCOLOR ? "Fixed" :
	    s.visual == FB_VISUAL_MONO01 || s.visual == FB_VISUAL_MONO10 ? "Black and white" : "Direct");
	return r;
}

// a network interface's maker, as the Network panel names them
static string net_label(const string &ifn, string &drv)
{
	char lk[256];
	int k = readlink(("/sys/class/net/" + ifn + "/device/driver").c_str(), lk, sizeof lk - 1);
	drv = "";
	if (k > 0) {
		lk[k] = 0;
		const char *b = strrchr(lk, '/');
		drv = b ? b + 1 : lk;
	}
	if (drv == "macsonic")
		return M.model.find("Quadra") != string::npos || M.model.find("Centris") != string::npos ?
			"Built-in Ethernet" : "Ethernet (Comm Slot card)";
	if (drv == "nugdayna")
		return "Ethernet (DaynaPORT, SCSI)";
	if (drv == "mac8390")
		return "Ethernet (NuBus card)";
	if (drv == "mace")
		return "Built-in Ethernet";
	if (!strncmp(ifn.c_str(), "sl", 2))
		return "Serial port (SLIP)";
	if (ifn == "lo")
		return "Loopback";
	return "Network interface " + ifn;
}

static string if_addr(const string &ifn, unsigned long req)
{
	int s = socket(AF_INET, SOCK_DGRAM, 0);
	if (s < 0)
		return "";
	struct ifreq q;
	memset(&q, 0, sizeof q);
	strncpy(q.ifr_name, ifn.c_str(), IFNAMSIZ - 1);
	string a;
	if (!ioctl(s, req, &q))
		a = inet_ntoa(((struct sockaddr_in *)&q.ifr_addr)->sin_addr);
	close(s);
	return a;
}

static Rows rows_network()
{
	Rows r;
	DIR *d = opendir("/sys/class/net");
	struct dirent *e;
	vector<string> ifs;
	while (d && (e = readdir(d)))
		if (e->d_name[0] != '.' && strcmp(e->d_name, "lo"))
			ifs.push_back(e->d_name);
	if (d)
		closedir(d);
	std::sort(ifs.begin(), ifs.end());
	for (const string &n : ifs) {
		string drv, b = "/sys/class/net/" + n;
		head(r, net_label(n, drv), n);
		string op = line1(b + "/operstate"), car = line1(b + "/carrier");
		int fl = strtol(line1(b + "/flags").c_str(), 0, 16);
		add(r, "Status", !(fl & IFF_UP) ? "Off" : car == "0" ? "On, no cable" :
		    op == "up" || op == "unknown" ? "Connected" : "On");
		string ip = if_addr(n, SIOCGIFADDR);
		if (!ip.empty()) {
			add(r, "IP address", ip);
			add(r, "Subnet mask", if_addr(n, SIOCGIFNETMASK));
		}
		string hw = line1(b + "/address");
		if (!hw.empty() && hw != "00:00:00:00:00:00")
			add(r, "Hardware address", hw);
		add(r, "Received", size_str(atof(line1(b + "/statistics/rx_bytes").c_str())) + ", " +
		    num(atoll(line1(b + "/statistics/rx_packets").c_str())) + " packets");
		add(r, "Sent", size_str(atof(line1(b + "/statistics/tx_bytes").c_str())) + ", " +
		    num(atoll(line1(b + "/statistics/tx_packets").c_str())) + " packets");
		long errs = atol(line1(b + "/statistics/rx_errors").c_str()) +
			    atol(line1(b + "/statistics/tx_errors").c_str());
		if (errs)
			add(r, "Errors", num(errs));
		add(r, "MTU", line1(b + "/mtu"));
		if (!drv.empty())
			add(r, "Driver", drv);
	}
	head(r, "Internet");
	char hn[64] = "";
	gethostname(hn, sizeof hn - 1);
	add(r, "Computer name", hn);
	string gw;
	for (const string &l : split_lines(slurp("/proc/net/route"))) {
		char ifn[32];
		unsigned long dst, g;
		if (sscanf(l.c_str(), "%31s %lx %lx", ifn, &dst, &g) == 3 && !dst && g) {
			struct in_addr a;
			a.s_addr = g;
			gw = string(inet_ntoa(a)) + " (" + ifn + ")";
		}
	}
	add(r, "Router", gw.empty() ? "None" : gw);
	int k = 0;
	for (const string &l : split_lines(slurp("/etc/resolv.conf")))
		if (!l.compare(0, 11, "nameserver "))
			add(r, k++ ? "" : "DNS servers", trim(l.substr(11)));
	if (!k)
		add(r, "DNS servers", "None");
	return r;
}

static Rows rows_devices()
{
	Rows r;
	head(r, "Logic board");
	add(r, "Computer", M.model);
	for (const string &l : split_lines(slurp("/proc/hardware"))) {
		size_t c = l.find(':');
		if (c == string::npos)
			continue;
		string k = trim(l.substr(0, c));
		if (k != "Model" && !k.empty())
			add(r, k, trim(l.substr(c + 1)));
	}
	string rom = slurp("/proc/cmdline");
	size_t p = rom.find("nugget.rom=");
	if (p != string::npos)
		add(r, "ROM at", "$" + rom.substr(p + 11, rom.find_first_of(" \n", p) - p - 11));
	head(r, "Keyboard, mouse and buttons");
	int n = 0;
	for (const string &l : split_lines(slurp("/proc/bus/input/devices")))
		if (!l.compare(0, 9, "N: Name=\"")) {
			string nm = l.substr(9);
			if (!nm.empty() && nm.back() == '"')
				nm.pop_back();
			add(r, n++ ? "" : "Input", nm);
		}
	if (!n)
		add(r, "Input", "None found");
	head(r, "Sound");
	add(r, "Output", access("/dev/pcm", F_OK) ? "None" : "Built-in sound (/dev/pcm)");
	add(r, "Input", access("/dev/mic", F_OK) && access("/dev/pcmin", F_OK) ? "None found" :
	    "Built-in microphone");
	// NuBus: the cards, the Comm Slot's too (/proc/bus/nubus/devices)
	string nb = slurp("/proc/bus/nubus/devices");
	if (nb.empty())
		nb = slurp("/proc/nubus");
	if (!nb.empty()) {
		head(r, "NuBus and slots");
		for (const string &l : split_lines(nb))
			if (!trim(l).empty())
				add(r, "", trim(l));
	}
	head(r, "SCSI");
	DIR *d = opendir("/sys/bus/scsi/devices");
	struct dirent *e;
	vector<string> sd;
	while (d && (e = readdir(d)))
		if (isdigit((unsigned char)e->d_name[0]) && strchr(e->d_name, ':') &&
		    strchr(strchr(e->d_name, ':') + 1, ':'))
			sd.push_back(e->d_name);
	if (d)
		closedir(d);
	std::sort(sd.begin(), sd.end());
	for (const string &s : sd) {
		string b = "/sys/bus/scsi/devices/" + s;
		int h, c, id, lun;
		if (sscanf(s.c_str(), "%d:%d:%d:%d", &h, &c, &id, &lun) != 4)
			continue;
		int t = atoi(line1(b + "/type").c_str());
		const char *kind = t == 0 ? "disk" : t == 5 ? "CD-ROM" : t == 3 ? "processor" : "device";
		add(r, "ID " + std::to_string(id), trim(line1(b + "/vendor")) + " " +
		    trim(line1(b + "/model")) + " (" + kind + ")");
	}
	string hn = line1("/sys/class/scsi_host/host0/proc_name");
	if (!hn.empty())
		add(r, "Controller", hn);
	head(r, "Interrupts", "count since startup");
	for (const string &l : split_lines(slurp("/proc/interrupts"))) {
		char nm[16];
		unsigned long long cnt;
		int used = 0;
		if (sscanf(l.c_str(), " %15[^:]: %llu %n", nm, &cnt, &used) < 2 || !used)
			continue;
		string what = trim(l.substr(used));
		// (the rest: its controller and name -- the name kept)
		size_t sp = what.find_last_of(" \t");
		string who = sp == string::npos ? what : what.substr(sp + 1);
		add(r, string(isdigit((unsigned char)nm[0]) ? "Level " : "") + trim(nm) + (who.empty() ? "" : ": " + who),
		    num(cnt));
	}
	return r;
}

static Rows rows_software()
{
	Rows r;
	struct utsname u;
	uname(&u);
	struct sysinfo si;
	sysinfo(&si);
	head(r, "System");
	add(r, "System", NUGGET);
	add(r, "Desktop", "Nugget Advanced Desktop System");
	add(r, "Kernel", string("Linux ") + u.release);
	add(r, "Built", u.version);
	add(r, "Architecture", u.machine);
	add(r, "C library", string("glibc ") + gnu_get_libc_version());
	add(r, "Time since start", since_str(si.uptime));
	add(r, "Processes", std::to_string(processes()));
	head(r, "Boot options", "/proc/cmdline");
	string cl = trim(slurp("/proc/cmdline"));
	size_t p = 0;
	while (p < cl.size()) {
		size_t e = cl.find(' ', p);
		if (e == string::npos)
			e = cl.size();
		string o = cl.substr(p, e - p);
		size_t q = o.find('=');
		if (!o.empty())
			add(r, q == string::npos ? o : o.substr(0, q), q == string::npos ? "" : o.substr(q + 1));
		p = e + 1;
	}
	// packages (nugpkg's): /var/lib/nugpkg/info, one manifest each
	int pk = 0;
	DIR *d = opendir("/var/lib/nugpkg/info");
	struct dirent *e;
	while (d && (e = readdir(d)))
		if (e->d_name[0] != '.' && strstr(e->d_name, ".list"))
			pk++;
	if (d)
		closedir(d);
	head(r, "Applications", "/apps");
	vector<std::pair<string, long long> > apps;
	d = opendir("/apps");
	while (d && (e = readdir(d))) {
		if (e->d_name[0] == '.')
			continue;
		struct stat st;
		if (!stat(("/apps/" + string(e->d_name)).c_str(), &st) && S_ISREG(st.st_mode))
			apps.push_back({ e->d_name, (long long)st.st_size });
	}
	if (d)
		closedir(d);
	std::sort(apps.begin(), apps.end());
	for (auto &a : apps)
		add(r, a.first, size_str(a.second));
	if (pk) {
		head(r, "Packages");
		add(r, "Installed", std::to_string(pk) + " (Packages, nugpkg)");
	}
	return r;
}

// ---- widgets of its own ----

static bool color() { return nug_colors() > 2; }
#define C_LT	238	/* (nugpal8.h's grays: 0xDD, 0xBB, 0x88, 0x44) */
#define C_MID	237
#define C_GRAY	236
#define C_DK	18

// a filled box: its color on a color screen, its pattern on a 1-bit one
static void box(Widget *w, int x0, int y0, int x1, int y1, int c, int pat)
{
	if (color())
		nug_fill_c(w->win->id, x0, y0, x1, y1, c);
	else
		w->fill(x0, y0, x1, y1, pat);
}

// the Mac, drawn: a compact one (its screen, the floppy slot, its foot) or
// a box with a monitor on it
class Picture : public Widget {
public:
	Picture(Window *w, int x, int y) : Widget(w, x, y, 72, 92) {}
	void draw(const Rect &) override
	{
		fill(r.x, r.y, r.x1(), r.y1(), NUG_WHITE);
		int x = r.x + 6, y = r.y + 2, W = 60, H = 80;
		int body = M.dark ? C_DK : C_LT, face = M.dark ? 17 : 239;
		if (!M.compact) {	// (a monitor on a box)
			H = 52;
			y += 6;
		}
		// the case, its top corners round
		box(this, x + 2, y, x + W - 2, y + H, body, M.dark ? NUG_BLACK : NUG_WHITE);
		box(this, x, y + 2, x + W, y + H, body, M.dark ? NUG_BLACK : NUG_WHITE);
		box(this, x + 1, y + 1, x + W - 1, y + 2, body, M.dark ? NUG_BLACK : NUG_WHITE);
		frame(x, y + 2, x + 1, y + H);
		frame(x + W - 1, y + 2, x + W, y + H);
		fill(x + 2, y, x + W - 2, y + 1, NUG_BLACK);
		fill(x + 1, y + 1, x + 2, y + 2, NUG_BLACK);
		fill(x + W - 2, y + 1, x + W - 1, y + 2, NUG_BLACK);
		fill(x, y + H - 1, x + W, y + H, NUG_BLACK);
		if (color()) {		// (lit at the top left, shaded at the bottom right)
			nug_fill_c(win->id, x + 2, y + 2, x + W - 2, y + 3, face);
			nug_fill_c(win->id, x + 1, y + 3, x + 2, y + H - 2, face);
			nug_fill_c(win->id, x + W - 2, y + 3, x + W - 1, y + H - 1, M.dark ? 0 : C_GRAY);
			nug_fill_c(win->id, x + 2, y + H - 2, x + W - 1, y + H - 1, M.dark ? 0 : C_GRAY);
		}
		// the screen: a bezel, the desktop on it (its menu bar, a window)
		int sx = x + 8, sy = y + 7, sw = W - 16, sh = M.compact ? 36 : 34;
		box(this, sx - 2, sy - 2, sx + sw + 2, sy + sh + 2, C_GRAY, NUG_GRAY);
		box(this, sx, sy, sx + sw, sy + sh, PAL8_CUBE(2, 2, 4), NUG_GRAY);
		box(this, sx, sy, sx + sw, sy + 3, 255, NUG_WHITE);
		fill(sx, sy + 3, sx + sw, sy + 4, NUG_BLACK);
		box(this, sx + 8, sy + 9, sx + 30, sy + 26, 255, NUG_WHITE);
		frame(sx + 8, sy + 9, sx + 30, sy + 26);
		box(this, sx + 8, sy + 9, sx + 30, sy + 12, C_MID, NUG_GRAY);
		fill(sx + 8, sy + 12, sx + 30, sy + 13, NUG_BLACK);
		if (M.compact) {
			// a badge (the six colors' stripes on a color Mac), the floppy
			// slot and the foot
			int by = y + 50;
			if (color()) {
				static const int st[6] = { PAL8_CUBE(1, 4, 1), PAL8_CUBE(5, 5, 0), PAL8_CUBE(5, 3, 0),
							   PAL8_CUBE(5, 0, 0), PAL8_CUBE(3, 0, 3), PAL8_CUBE(0, 2, 5) };
				for (int k = 0; k < 6; k++)
					nug_fill_c(win->id, x + 8, by + k, x + 14, by + k + 1, st[k]);
			} else
				fill(x + 8, by, x + 14, by + 6, NUG_GRAY);
			fill(x + 30, y + 58, x + W - 8, y + 60, NUG_BLACK);
			box(this, x + 6, y + H, x + W - 6, y + H + 6, M.dark ? C_DK : C_MID, NUG_GRAY);
			frame(x + 6, y + H, x + W - 6, y + H + 6);
		} else {
			// the box under it
			int by = y + H + 2;
			box(this, x - 2, by, x + W + 2, by + 18, body, NUG_WHITE);
			frame(x - 2, by, x + W + 2, by + 18);
			fill(x + 34, by + 8, x + W - 6, by + 10, NUG_BLACK);
		}
	}
};

// a bar of parts: each a share of the whole in its color (its pattern in
// black and white); only redrawn when a part's width changes
class Meter : public Widget {
public:
	struct Part { double v; int color, pat; };
	Meter(Window *w, int x, int y, int ww, int hh) : Widget(w, x, y, ww, hh) {}
	vector<Part> parts;
	double whole = 1;
	vector<int> drawn;
	void set(const vector<Part> &p, double total)
	{
		parts = p;
		whole = total > 0 ? total : 1;
		vector<int> e = edges();
		if (e != drawn)
			redraw();
	}
	vector<int> edges() const
	{
		vector<int> e;
		double a = 0;
		for (const Part &p : parts) {
			a += p.v;
			e.push_back((int)((r.w - 2) * (a / whole) + 0.5));
		}
		return e;
	}
	void draw(const Rect &) override
	{
		drawn = edges();
		frame(r.x, r.y, r.x1(), r.y1());
		int x = r.x + 1;
		for (size_t i = 0; i < parts.size(); i++) {
			int x1 = r.x + 1 + (drawn[i] > r.w - 2 ? r.w - 2 : drawn[i]);
			if (x1 > x)
				box(this, x, r.y + 1, x1, r.y1() - 1, parts[i].color, parts[i].pat);
			if (x1 > x && x1 < r.x1() - 1 && !color())
				fill(x1, r.y + 1, x1 + 1, r.y1() - 1, NUG_BLACK);
			if (x1 > x)
				x = x1;
		}
		if (x < r.x1() - 1)
			box(this, x, r.y + 1, r.x1() - 1, r.y1() - 1, 255, NUG_WHITE);
	}
};

// a key: a small box of a part's color, and its words
class Swatch : public Widget {
public:
	Swatch(Window *w, int x, int y, int ww, int c, int p) : Widget(w, x, y, ww, 14), c(c), p(p) {}
	int c, p;
	string t;
	void set(const string &s) { if (s != t) { t = s; redraw(); } }
	void draw(const Rect &) override
	{
		fill(r.x, r.y, r.x1(), r.y1(), NUG_WHITE);
		box(this, r.x, r.y + 2, r.x + 10, r.y + 12, c, p);
		frame(r.x, r.y + 2, r.x + 10, r.y + 12);
		text_in(Rect(r.x + 14, r.y, r.w - 14, r.h), t, -1);
	}
};

// the CPU's use over the last minutes: a column a sample, the newest at the
// right; a new sample scrolls it a column and draws only that one
class Graph : public Widget {
public:
	Graph(Window *w, int x, int y, int ww, int hh) : Widget(w, x, y, ww, hh) {}
	enum { COLW = 2 };
	int cols() const { return (r.w - 2) / COLW; }
	void column(int i, int pct)	// (column i from the left; pct -1: none)
	{
		int x0 = r.x + 1 + i * COLW, x1 = x0 + COLW, y0 = r.y + 1, y1 = r.y1() - 1;
		int h = pct < 0 ? 0 : (y1 - y0) * pct / 100;
		int bg = color() ? 0 : NUG_WHITE;
		if (color()) {
			nug_fill_c(win->id, x0, y0, x1, y1 - h, bg);
			// (the grid: a line each quarter)
			for (int q = 1; q < 4; q++) {
				int gy = y0 + (y1 - y0) * q / 4;
				if (gy < y1 - h)
					nug_fill_c(win->id, x0, gy, x1, gy + 1, 17);
			}
			if (h)
				nug_fill_c(win->id, x0, y1 - h, x1, y1, PAL8_CUBE(0, 5, 1));
		} else {
			fill(x0, y0, x1, y1 - h, NUG_WHITE);
			if (h)
				fill(x0, y1 - h, x1, y1, NUG_BLACK);
		}
	}
	void draw(const Rect &) override
	{
		frame(r.x, r.y, r.x1(), r.y1());
		int n = cols(), have = cpu_hist.size();
		for (int i = 0; i < n; i++) {
			int k = have - n + i;
			column(i, k >= 0 ? cpu_hist[k] : -1);
		}
	}
	void push()			// (a sample added: scrolled, its column drawn)
	{
		if (!shown || cpu_hist.empty())
			return;
		int n = cols();
		nug_scroll(win->id, r.x + 1, r.y + 1, r.x + 1 + n * COLW, r.y1() - 1, -COLW, 0);
		column(n - 1, cpu_hist.back());
	}
};

// a tab's rows in a list: a key, its value; headings bold. Set again, only
// the rows that changed are drawn
class InfoList : public List {
public:
	InfoList(Window *w, int x, int y, int ww, int hh, int kw) : List(w, x, y, ww, hh)
	{
		cols = { { kw, -1 }, { 0, -1 } };
		count = [this] { return (int)rows.size(); };
		cell = [this](int i, int c) { return c == 0 ? rows[i].k : rows[i].v; };
		bold = [this](int i) { return rows[i].head; };
	}
	Rows rows;
	void set(const Rows &n)
	{
		if (n.size() != rows.size()) {
			rows = n;
			changed();
			return;
		}
		for (size_t i = 0; i < n.size(); i++)
			if (n[i].k != rows[i].k || n[i].v != rows[i].v || n[i].head != rows[i].head) {
				rows[i] = n[i];
				changed_row(i);
			}
	}
};

// ---- the window ----

enum { T_OVERVIEW, T_CPU, T_MEMORY, T_STORAGE, T_DISPLAYS, T_NETWORK, T_DEVICES, T_SOFTWARE, NT };
static Rows (*const tab_rows[NT])() = { 0, rows_processor, rows_memory, rows_storage, rows_displays,
					 rows_network, rows_devices, rows_software };
static const char *const tab_long[NT] = { "Overview", "Processor", "Memory", "Storage", "Displays",
					  "Network", "Devices", "Software" };
static const char *const tab_short[NT] = { "Overview", "CPU", "Memory", "Disks", "Display", "Network",
					   "Devices", "Software" };

static Window *win;
static Tabs *tabs;
static InfoList *lists[NT];
static Label *ov_val[8];
static Graph *graph;
static Label *cpu_now;
static Meter *mem_bar;
static Swatch *mem_key[3];
static vector<Meter *> vol_bars;
static vector<Label *> vol_labels;
static vector<Vol> vols;

static void ov_set(int i, const string &s)
{
	if (ov_val[i] && ov_val[i]->t != s)
		ov_val[i]->set(s);
}

static string mem_short() { return kb_str(M.ram_kb); }

static void refresh_overview()
{
	Mem m = mem_now();
	struct sysinfo si;
	sysinfo(&si);
	Screen s = screen_info();
	ov_set(0, M.cpu + (M.mhz.empty() ? "" : ", " + M.mhz));
	ov_set(1, mem_short() + ", " + kb_str(m.avail) + " available");
	ov_set(2, s.ok ? std::to_string(s.w) + " x " + std::to_string(s.h) + ", " + colors_str(s.bpp) : "None");
	vector<Vol> v = volumes();
	string sd = "Nugget HD";
	for (const Vol &x : v)
		if (x.dir == "/hd" || (x.dir == "/" && sd == "Nugget HD"))
			sd = x.name + ", " + size_str(x.avail) + " available";
	ov_set(3, sd);
	struct utsname u;
	uname(&u);
	ov_set(4, string("Linux ") + u.release);
	ov_set(5, since_str(si.uptime));
}

static void refresh(bool all = false)
{
	int t = tabs->value;
	if (t == T_OVERVIEW || all)
		refresh_overview();
	if (t == T_CPU || all) {
		if (cpu_now)
			cpu_now->set(cpu_pct < 0 ? "In use: measuring..." : "In use: " + std::to_string(cpu_pct) +
				     "%     Load average: " + load_str());
	}
	if (t == T_MEMORY || all) {
		Mem m = mem_now();
		long cache = m.cached + m.buffers + m.slab;
		mem_bar->set({ { (double)m.used(), PAL8_CUBE(1, 2, 5), NUG_BLACK },
			       { (double)cache, PAL8_CUBE(5, 4, 1), NUG_GRAY },
			       { (double)m.free, 255, NUG_WHITE } }, m.total);
		mem_key[0]->set("Programs " + kb_str(m.used()));
		mem_key[1]->set("Cache " + kb_str(cache));
		mem_key[2]->set("Free " + kb_str(m.free));
	}
	if (t == T_STORAGE || all) {
		vector<Vol> v = volumes();
		for (size_t i = 0; i < vol_bars.size() && i < v.size(); i++) {
			double used = v[i].size - v[i].avail;
			vol_bars[i]->set({ { used, PAL8_CUBE(4, 1, 4), NUG_GRAY } }, v[i].size);
			string s = v[i].name + ": " + size_str(v[i].avail) + " available of " + size_str(v[i].size);
			if (vol_labels[i]->t != s)
				vol_labels[i]->set(s);
		}
	}
	for (int k = 1; k < NT; k++)
		if (lists[k] && (k == t || all))
			lists[k]->set(tab_rows[k]());
}

static void tick()
{
	cpu_sample();
	if (graph)
		graph->push();
	refresh();
	App::get().after(2000, tick);
}

static void save_report()
{
	string path = access("/hd", W_OK) ? "/root/System Report.txt" : "/hd/System Report.txt";
	FILE *f = fopen(path.c_str(), "w");
	if (!f) {
		alert("The report couldn't be saved (" + path + ").");
		return;
	}
	time_t now = time(0);
	char ts[64];
	strftime(ts, sizeof ts, "%B %d, %Y, %I:%M %p", localtime(&now));
	fprintf(f, "System Info: %s\n%s\n%s\n\n", M.model.c_str(), NUGGET, ts);
	refresh_overview();
	fprintf(f, "== Overview ==\n");
	static const char *ok[] = { "Processor", "Memory", "Display", "Startup disk", "Kernel", "Running for" };
	for (int i = 0; i < 6; i++)
		fprintf(f, "%-22s %s\n", ok[i], ov_val[i] ? ov_val[i]->t.c_str() : "");
	for (int k = 1; k < NT; k++) {
		fprintf(f, "\n== %s ==\n", tab_long[k]);
		for (const Row &r : tab_rows[k]()) {
			if (r.head)
				fprintf(f, "%s%s%s\n", r.k.c_str(), r.v.empty() ? "" : "  -- ", r.v.c_str());
			else if (r.k.empty() && r.v.empty())
				fprintf(f, "\n");
			else
				fprintf(f, "  %-20s %s\n", r.k.c_str(), r.v.c_str());
		}
	}
	fclose(f);
	alert(path == "/hd/System Report.txt" ? "Saved in Nugget HD: System Report.txt." :
	      "Saved as " + path + ".");
}

int main()
{
	App &app = App::get();
	if (!app.init("System Info"))
		return 1;
	nug_about(ABOUT);
	machine_init();
	cpu_sample();

	int W = nug_screen_w - 12 < 600 ? nug_screen_w - 12 : 600;
	int H = nug_screen_h - 50 < 360 ? nug_screen_h - 50 : 360;
	win = new Window(W, H, "System Info");
	win->on_close = [] { exit(0); return true; };

	vector<string> names(tab_long, tab_long + NT);
	if (Tabs::width_for(names) > W - 16 + NT * 8)	// (tight: the short names)
		names.assign(tab_short, tab_short + NT);
	tabs = new Tabs(win, 8, 8, W - 16, H - 42, names);
	Rect pg = tabs->page_r();
	int px = pg.x + 10, py = pg.y + 10, pw = pg.w - 20, ph = pg.h - 20;
	int kw = pw < 460 ? 130 : 160;

	// Overview: the Mac, its name, the facts
	tabs->add(T_OVERVIEW, new Picture(win, px + 4, py + 6));
	int tx = px + 96, tw = pw - 96, ly = py + 4, lh = font_h() + 4;
	Label *nm = new Label(win, tx, ly, tw, lh, M.model);
	nm->bold = true;
	tabs->add(T_OVERVIEW, nm);
	tabs->add(T_OVERVIEW, new Label(win, tx, ly + lh, tw, lh, NUGGET));
	static const char *keys[] = { "Processor", "Memory", "Display", "Startup disk", "Kernel", "Running for" };
	int kx = 0;	// (the widest key, in bold)
	for (const char *k : keys)
		kx = std::max(kx, text_w(k, true) + 4);
	for (int i = 0; i < 6; i++) {
		int y = ly + lh * 2 + 8 + i * lh;
		Label *k = new Label(win, tx, y, kx, lh, keys[i]);
		k->bold = true;
		tabs->add(T_OVERVIEW, k);
		ov_val[i] = new Label(win, tx + kx + 6, y, tw - kx - 6, lh, "");
		tabs->add(T_OVERVIEW, ov_val[i]);
	}
	Button *rep = new Button(win, pg.x1() - 10 - Button::width_for("Save Report..."), pg.y1() - 30,
				 Button::width_for("Save Report..."), 20, "Save Report...");
	rep->on_click = save_report;
	tabs->add(T_OVERVIEW, rep);

	// Processor: its use now, the graph, then the kernel's words
	cpu_now = new Label(win, px, py, pw, lh, "");
	tabs->add(T_CPU, cpu_now);
	int gh = ph / 3 < 70 ? ph / 3 : 70;
	graph = new Graph(win, px, py + lh + 2, pw, gh);
	tabs->add(T_CPU, graph);
	int cy = py + lh + 2 + gh + 8;
	lists[T_CPU] = new InfoList(win, px, cy, pw, py + ph - cy, kw);
	tabs->add(T_CPU, lists[T_CPU]);

	// Memory: the bar and its key, then the numbers
	mem_bar = new Meter(win, px, py, pw, 18);
	tabs->add(T_MEMORY, mem_bar);
	int sw = pw / 3;
	mem_key[0] = new Swatch(win, px, py + 22, sw, PAL8_CUBE(1, 2, 5), NUG_BLACK);
	mem_key[1] = new Swatch(win, px + sw, py + 22, sw, PAL8_CUBE(5, 4, 1), NUG_GRAY);
	mem_key[2] = new Swatch(win, px + 2 * sw, py + 22, sw, 255, NUG_WHITE);
	for (Swatch *s : mem_key)
		tabs->add(T_MEMORY, s);
	cy = py + 44;
	lists[T_MEMORY] = new InfoList(win, px, cy, pw, py + ph - cy, kw);
	tabs->add(T_MEMORY, lists[T_MEMORY]);

	// Storage: a bar each volume (three at most), then the details
	vols = volumes();
	cy = py;
	for (size_t i = 0; i < vols.size() && i < 3; i++) {
		Label *l = new Label(win, px, cy, pw, lh, "");
		Meter *m = new Meter(win, px, cy + lh, pw, 12);
		vol_labels.push_back(l);
		vol_bars.push_back(m);
		tabs->add(T_STORAGE, l);
		tabs->add(T_STORAGE, m);
		cy += lh + 18;
	}
	lists[T_STORAGE] = new InfoList(win, px, cy, pw, py + ph - cy, kw);
	tabs->add(T_STORAGE, lists[T_STORAGE]);

	for (int k : { T_DISPLAYS, T_NETWORK, T_DEVICES, T_SOFTWARE }) {
		lists[k] = new InfoList(win, px, py, pw, ph, kw);
		tabs->add(k, lists[k]);
	}

	tabs->on_change = [] { refresh(); };
	refresh(true);

	// File: Save Report; View: the tabs, Command-1 to -8
	app.item(NUG_FILE, "Save Report...", 'S', save_report);
	int mv = app.menu("View");
	for (int k = 0; k < NT; k++)
		app.item(mv, tab_long[k], '1' + k, [k] { tabs->set(k); });
	win->on_key = [](const KeyEv &e) {
		if (e.key == K_LEFT || (e.key == K_CHAR && (e.c == 'a' || e.c == 'A'))) {
			tabs->set((tabs->value + NT - 1) % NT);
			return true;
		}
		if (e.key == K_RIGHT || (e.key == K_CHAR && (e.c == 'd' || e.c == 'D'))) {
			tabs->set((tabs->value + 1) % NT);
			return true;
		}
		return false;
	};
	app.after(2000, tick);
	app.run();
	return 0;
}
