// nugpkg: packages for Nugget Linux on the 68030 Macs -- what's there to
// have (an INDEX from each source: a web address, GitHub's release, or a
// folder on a disk), installed and removed again, every file accounted for.
//
//   nugpkg update                 the sources' lists fetched
//   nugpkg list                   what there is (* installed)
//   nugpkg info NAME              a package's description
//   nugpkg install NAME|FILE...   installed (a .nugpkg file: from where it is)
//   nugpkg remove NAME...         its files gone, what it replaced put back
//   nugpkg files NAME             what it installed
//
// A package (pkg/make-pkgs.py makes them) is a gzip'd tar of its files from
// /, its manifest at var/lib/nugpkg/info/NAME.manifest. Installed, its list
// of files beside that (NAME.files), and what it put its own over -- a
// BusyBox command's link, say -- kept (NAME.replaced, the files themselves
// in /var/lib/nugpkg/kept/NAME) and put back when it's removed.
//
// Downloads by HTTPS (../mail/net.c: mbedTLS, Dillo's trusted CAs), GitHub's
// redirects followed, each checked against its SHA-256 in the INDEX before
// it's unpacked (BusyBox's tar).
#include <string>
#include <vector>
#include <map>
#include <algorithm>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <unistd.h>
#include <fcntl.h>
#include <dirent.h>
#include <errno.h>
#include <signal.h>
#include <sys/stat.h>
#include <sys/statvfs.h>
#include <sys/wait.h>
#include "net.h"
#include "pkgdb.h"
#include <zlib.h>
#include <functional>
#include "mbedtls/sha256.h"

using std::string;
using std::vector;

#define VERSION "1.0"

static bool progress = true;	// (-q: none)
static bool machine;		// (-m: for a program -- Packages: lists by tabs, progress
				// and status as "@progress GOT TOTAL" and "@status WORDS" lines)

// ---- small things ----

static void die(const string &m)
{
	fprintf(stderr, "nugpkg: %s\n", m.c_str());
	exit(1);
}

static bool write_file(const string &p, const string &s)
{
	string tmp = p + ".new";
	FILE *f = fopen(tmp.c_str(), "wb");
	if (!f)
		return false;
	bool ok = fwrite(s.data(), 1, s.size(), f) == s.size();
	ok = fclose(f) == 0 && ok;
	return ok && rename(tmp.c_str(), p.c_str()) == 0;
}

static void mkdirs(const string &p)
{
	for (size_t i = 1; i <= p.size(); i++)
		if (i == p.size() || p[i] == '/')
			mkdir(p.substr(0, i).c_str(), 0755);
}


static string size_show(double kb)
{
	char b[32];
	if (kb >= 1024)
		snprintf(b, sizeof b, "%.1f MB", kb / 1024);
	else
		snprintf(b, sizeof b, "%.0f KB", kb);
	return b;
}

// a command run (BusyBox's tar): its exit status, its output if wanted
// (lines: told how many lines of output so far, as they come -- tar -v's
// files, unpacked: Packages' progress)
// SIGTERM (Packages' Cancel): stopped where it's safe -- a download at
// once, its file deleted; an unpacking finished, then taken away again, as a
// failed one is: a package installed whole or not at all
static volatile sig_atomic_t cancelled;
static void on_cancel(int) { cancelled = 1; }

// (feed: a file given the command as its input, by a process of our own --
// "@check DONE TOTAL" as it goes, its bytes: tar's listing of a package,
// minutes of gunzip on a 68030, seen moving)
// (gunzip: the feed gunzipped here, by zlib -- twice BusyBox's gunzip on a
// 68030 -- and the command given it plain; check: "@check" said as it goes)
static int run(const vector<string> &argv, string *out, std::function<void(long)> lines_so_far = nullptr,
	       const string *feed = nullptr, bool gunzip = false, const char *tag = "@check")
{
	int pfd[2], ifd[2] = { -1, -1 };
	pid_t feeder = -1;
	if (out && pipe(pfd) < 0)
		return -1;
	if (feed) {
		if (pipe(ifd) < 0)
			return -1;
		feeder = fork();
		if (feeder == 0) {
			close(ifd[0]);
			if (out)
				close(pfd[0]), close(pfd[1]);
			signal(SIGPIPE, SIG_IGN);
			signal(SIGTERM, SIG_DFL);	// (Cancel's, through nugpkg: stopped)
			if (tag && machine)		// (at once: something moving from the start)
				fprintf(stderr, "%s 0 1\n", tag);
			FILE *f = gunzip ? NULL : fopen(feed->c_str(), "rb");
			gzFile g = gunzip ? gzopen(feed->c_str(), "rb") : NULL;
			struct stat st;
			long long total = stat(feed->c_str(), &st) == 0 ? st.st_size : 0, done = 0, shown = -1;
			static char b[65536];
			long n;
			if (g)
				gzbuffer(g, 65536);
			while ((f && (n = fread(b, 1, sizeof b, f)) > 0) || (g && (n = gzread(g, b, sizeof b)) > 0)) {
				if (write(ifd[1], b, n) != (ssize_t)n)
					break;
				done = g ? gzoffset(g) : done + n;	// (the package's bytes read so far)
				if (tag && machine && total > 0 && done * 100 / total != shown) {
					shown = done * 100 / total;
					fprintf(stderr, "%s %lld %lld\n", tag, done, total);
				}
			}
			_exit(0);
		}
		if (feeder < 0)
			return -1;
		close(ifd[1]);
	}
	pid_t pid = fork();
	if (pid < 0)
		return -1;
	if (pid == 0) {
		if (out) {
			dup2(pfd[1], 1);
			close(pfd[0]);
			close(pfd[1]);
		}
		if (feed) {
			dup2(ifd[0], 0);
			close(ifd[0]);
		}
		vector<char *> a;
		for (const string &s : argv)
			a.push_back((char *)s.c_str());
		a.push_back(NULL);
		execvp(a[0], a.data());
		_exit(127);
	}
	if (out) {
		close(pfd[1]);
		char b[4096];
		ssize_t n;
		out->clear();
		// (a signal -- Cancel -- not the end: else tar, its output not read, waits)
		long nl = 0;
		bool stopped = false;
		while ((n = read(pfd[0], b, sizeof b)) > 0 || (n < 0 && errno == EINTR)) {
			if (n < 0 && cancelled && !stopped) {	// (Cancel: tar and its feeder stopped)
				stopped = true;
				kill(pid, SIGTERM);
				if (feeder > 0)
					kill(feeder, SIGTERM);
			}
			if (n > 0) {
				if (lines_so_far) {	// (counted, not kept: thousands of names)
					long was = nl;
					for (ssize_t i = 0; i < n; i++)
						nl += b[i] == '\n';
					if (nl != was)
						lines_so_far(nl);
				} else
					out->append(b, n);
			}
		}
		close(pfd[0]);
	}
	if (feed)
		close(ifd[0]);
	int st;
	while (waitpid(pid, &st, 0) < 0 && errno == EINTR)
		;
	if (feeder > 0) {
		int fs;
		kill(feeder, SIGTERM);	// (tar done, or gone: the feeder too)
		while (waitpid(feeder, &fs, 0) < 0 && errno == EINTR)
			;
	}
	return WIFEXITED(st) ? WEXITSTATUS(st) : -1;
}



// ---- downloads: HTTPS (or HTTP), redirects followed, SHA-256 counted ----

static bool url_split(const string &url, bool &tls, string &host, int &port, string &path)
{
	size_t p;
	if (!url.compare(0, 8, "https://"))
		tls = true, p = 8, port = 443;
	else if (!url.compare(0, 7, "http://"))
		tls = false, p = 7, port = 80;
	else
		return false;
	size_t s = url.find('/', p);
	host = url.substr(p, s == string::npos ? string::npos : s - p);
	path = s == string::npos ? "/" : url.substr(s);
	size_t c = host.find(':');
	if (c != string::npos) {
		port = atoi(host.c_str() + c + 1);
		host.erase(c);
	}
	return !host.empty();
}

static string join_url(const string &base, const string &file)
{
	return base + (base.empty() || base[base.size() - 1] == '/' ? "" : "/") + file;
}

// url into path (or, with no path, into *mem); its SHA-256's hex in *sha
static bool download(string url, const string &path, string *mem, const string &label, string &sha, string &err)
{
	for (int hops = 0; hops < 6; hops++) {
		if (cancelled) {
			err = "Cancelled.";
			return false;
		}
		bool tls;
		string host, rpath;
		int port;
		if (!url_split(url, tls, host, port, rpath)) {
			err = "not a web address: " + url;
			return false;
		}
		char e[200];
		if (progress && !machine && !label.empty())
			fprintf(stderr, "Connecting to %s...\n", host.c_str());
		else if (machine && !label.empty())
			fprintf(stderr, "@status Connecting to %s...\n", host.c_str());
		// (its certificate checked after the request's sent: seconds at 16
		// MHz, and GitHub won't wait that long for a request -- nothing's
		// read before it's checked)
		struct net *n = net_open(host.c_str(), port, tls, 2, e, sizeof e);
		if (!n) {
			err = host + ": " + e;
			return false;
		}
		if (net_printf(n, "GET %s HTTP/1.1\r\nHost: %s\r\nUser-Agent: nugpkg/" VERSION "\r\n"
				  "Accept: */*\r\nConnection: close\r\n\r\n", rpath.c_str(), host.c_str()) < 0) {
			net_close(n);
			err = host + ": the connection closed before the request went (the network, or the server?)";
			return false;
		}
		if (net_verify(n, e, sizeof e)) {
			net_close(n);
			err = e;
			return false;
		}
		char line[2048];
		if (net_getline(n, line, sizeof line) < 0) {
			net_close(n);
			err = host + ": no answer to the request (the connection closed or timed out)";
			return false;
		}
		int code = 0;
		sscanf(line, "HTTP/%*s %d", &code);
		long long length = -1;
		bool chunked = false;
		string location;
		while (net_getline(n, line, sizeof line) > 0) {
			if (!strncasecmp(line, "Content-Length:", 15))
				length = atoll(line + 15);
			else if (!strncasecmp(line, "Location:", 9))
				location = trim(line + 9);
			else if (!strncasecmp(line, "Transfer-Encoding:", 18) && strcasestr(line, "chunked"))
				chunked = true;
		}
		if (code >= 300 && code < 400 && !location.empty()) {
			net_close(n);
			if (location[0] == '/')
				location = string(tls ? "https://" : "http://") + host + location;
			url = location;
			continue;
		}
		if (code != 200) {
			net_close(n);
			err = url + ": the server said " + std::to_string(code);
			return false;
		}
		FILE *f = path.empty() ? NULL : fopen(path.c_str(), "wb");
		if (!path.empty() && !f) {
			net_close(n);
			err = "can't write " + path;
			return false;
		}
		mbedtls_sha256_context h;
		mbedtls_sha256_init(&h);
		mbedtls_sha256_starts(&h, 0);
		static char buf[16384];
		long long got = 0, shown = -1;
		long long chunk_left = 0;
		bool ok = true, done = false;
		while (!done) {
			int want = sizeof buf;
			if (chunked) {
				if (chunk_left == 0) {
					if (net_getline(n, line, sizeof line) < 0) { ok = false; break; }
					if (!line[0] && net_getline(n, line, sizeof line) < 0) { ok = false; break; }
					chunk_left = strtoll(line, NULL, 16);
					if (chunk_left == 0)
						break;
				}
				if (want > chunk_left)
					want = chunk_left;
			} else if (length >= 0 && length - got < want)
				want = length - got;
			if (want == 0)
				break;
			if (cancelled) {
				ok = false;
				break;
			}
			int k = net_read_some(n, buf, want);
			if (k <= 0) {
				if (k < 0 || (length >= 0 && got < length) || chunked)
					ok = false;
				break;
			}
			mbedtls_sha256_update(&h, (unsigned char *)buf, k);
			if (f && fwrite(buf, 1, k, f) != (size_t)k) { ok = false; break; }
			if (mem)
				mem->append(buf, k);
			got += k;
			if (chunked)
				chunk_left -= k;
			if (machine && !label.empty() && got / 65536 != shown) {
				shown = got / 65536;
				fprintf(stderr, "@progress %lld %lld\n", got, length);
			} else if (progress && !machine && !label.empty() && got / 262144 != shown) {
				shown = got / 262144;
				if (length > 0)
					fprintf(stderr, "\r%s: %s of %s   ", label.c_str(), size_show(got / 1024.0).c_str(),
						size_show(length / 1024.0).c_str());
				else
					fprintf(stderr, "\r%s: %s   ", label.c_str(), size_show(got / 1024.0).c_str());
			}
		}
		net_close(n);
		if (f && fclose(f) != 0)
			ok = false;
		if (cancelled) {
			err = "Cancelled.";
			return false;
		}
		unsigned char d[32];
		mbedtls_sha256_finish(&h, d);
		mbedtls_sha256_free(&h);
		char hex[65];
		for (int i = 0; i < 32; i++)
			sprintf(hex + 2 * i, "%02x", d[i]);
		sha = hex;
		if (progress && !machine && !label.empty())
			fprintf(stderr, "\n");
		if (!ok || (length >= 0 && got != length)) {
			err = url + ": cut off (" + std::to_string(got) + " bytes)";
			return false;
		}
		return true;
	}
	err = url + ": too many redirects";
	return false;
}

static bool file_sha(const string &path, string &sha)
{
	FILE *f = fopen(path.c_str(), "rb");
	if (!f)
		return false;
	mbedtls_sha256_context h;
	mbedtls_sha256_init(&h);
	mbedtls_sha256_starts(&h, 0);
	static unsigned char b[16384];
	size_t n;
	while ((n = fread(b, 1, sizeof b, f)) > 0)
		mbedtls_sha256_update(&h, b, n);
	fclose(f);
	unsigned char d[32];
	mbedtls_sha256_finish(&h, d);
	mbedtls_sha256_free(&h);
	char hex[65];
	for (int i = 0; i < 32; i++)
		sprintf(hex + 2 * i, "%02x", d[i]);
	sha = hex;
	return true;
}

// ---- update, list, info ----

static int cmd_update()
{
	vector<string> src = sources();
	if (src.empty())
		die("no sources (" SOURCES ")");
	mkdirs(LISTS);
	int bad = 0;
	for (size_t i = 0; i < src.size(); i++) {
		string text, sha, err;
		bool ok;
		if (src[i][0] == '/')
			ok = read_file(join_url(src[i], "INDEX"), text), err = "no INDEX in " + src[i];
		else
			ok = download(join_url(src[i], "INDEX"), "", &text, "", sha, err);
		if (!ok) {
			fprintf(stderr, "nugpkg: %s\n", err.c_str());
			bad++;
			continue;
		}
		write_file(list_path(i), text);
		printf("%s: %zu packages\n", src[i].c_str(), parse_blocks(text, src[i]).size());
	}
	// (lists of sources no longer there: gone)
	for (size_t i = src.size(); i < src.size() + 16; i++)
		unlink(list_path(i).c_str());
	return bad ? 1 : 0;
}

static int cmd_list()
{
	vector<Pkg> av = available();
	std::map<string, Pkg> seen;
	for (const Pkg &p : av)
		seen[p.get("Package")] = p;
	for (const string &n : installed_names())
		if (!seen.count(n)) {
			Pkg p;
			installed(n, &p);
			seen[n] = p;
		}
	if (seen.empty()) {
		if (!machine)
			printf("No packages known: nugpkg update first.\n");
		return 0;
	}
	std::map<string, Pkg> up = updates(av);
	for (auto &kv : seen) {
		const Pkg &p = kv.second;
		string d = p.get("Description");
		d = d.substr(0, d.find('\n'));
		Pkg ip;
		bool in = installed(kv.first, &ip);
		if (machine) {		// name, version there, version installed, installed KB, download bytes, summary
			printf("%s\t%s\t%s\t%s\t%s\t%s\n", kv.first.c_str(), p.get("Version").c_str(),
			       in ? ip.get("Version").c_str() : "", p.get("Installed-Size").c_str(), p.get("Size").c_str(),
			       d.c_str());
			continue;
		}
		printf("%c %-18s %-10s %9s  %s\n", up.count(kv.first) ? '+' : in ? '*' : ' ', kv.first.c_str(),
		       (in ? ip.get("Version") : p.get("Version")).c_str(),
		       size_show(atof(p.get("Installed-Size").c_str())).c_str(), d.c_str());
	}
	if (!machine)
		printf(up.empty() ? "(* installed)\n" : "(* installed, + installed and newer here: nugpkg upgrade)\n");
	return 0;
}

static const Pkg *find_pkg(const vector<Pkg> &av, const string &name)
{
	for (const Pkg &p : av)
		if (p.get("Package") == name)
			return &p;
	return NULL;
}

static int cmd_info(const string &name)
{
	vector<Pkg> av = available();
	const Pkg *p = find_pkg(av, name);
	Pkg ip;
	bool in = installed(name, &ip);
	if (!p && !in)
		die(name + ": no such package (nugpkg update, then nugpkg list)");
	const Pkg &q = p ? *p : ip;
	printf("%s %s%s\n", name.c_str(), q.get("Version").c_str(),
	       in ? (" (installed: " + ip.get("Version") + ")").c_str() : "");
	if (!q.get("Size").empty())
		printf("Download: %s\n", size_show(atof(q.get("Size").c_str()) / 1024).c_str());
	printf("Installed: %s\n", size_show(atof(q.get("Installed-Size").c_str())).c_str());
	if (!q.get("Depends").empty())
		printf("Needs: %s\n", q.get("Depends").c_str());
	printf("\n%s\n", q.get("Description").c_str());
	return 0;
}

// ---- install ----

static string base_glibc()
{
	string s;
	if (!read_file(BASEFILE, s))
		return "";
	return trim(s);
}

static long long free_kb(const char *path)
{
	struct statvfs v;
	if (statvfs(path, &v) != 0)
		return -1;
	return (long long)v.f_bavail * v.f_frsize / 1024;
}

// which installed package has path (but name)
static std::map<string, string> owners_of(const string &except)
{
	std::map<string, string> own;
	for (const string &n : installed_names()) {
		if (n == except)
			continue;
		string t;
		read_file(string(INFO) + "/" + n + ".files", t);
		for (const string &l : lines(t))
			if (!l.empty())
				own[l] = n;
	}
	return own;
}

static int install_file(const string &file, const string &want_name, string *got_name = NULL);
static int install_name(const string &name, std::vector<string> &stack);

// what p needs, installed first (what's installed already left as it is)
static void install_deps(const Pkg &p, std::vector<string> &stack)
{
	string deps = p.get("Depends");
	for (char &c : deps)
		if (c == ',' || c == '\n')
			c = ' ';
	size_t i = 0;
	while (i < deps.size()) {
		while (i < deps.size() && deps[i] == ' ')
			i++;
		size_t e = deps.find(' ', i);
		string dn = deps.substr(i, e == string::npos ? string::npos : e - i);
		if (!dn.empty())
			install_name(dn, stack);
		if (e == string::npos)
			break;
		i = e;
	}
}

// p's file: downloaded to the cache (or where it is, a source on a disk),
// checked against the list's SHA-256 -- its path
static string fetch_pkg(const Pkg &p, const string &name)
{
	string file = p.get("File"), path;
	if (p.src[0] == '/')
		path = join_url(p.src, file);
	else {
		mkdirs(CACHE);
		path = string(CACHE) + "/" + file;
		string sha, err;
		if (!download(join_url(p.src, file), path, NULL, "Getting " + name, sha, err)) {
			unlink(path.c_str());
			die(err);
		}
	}
	if (cancelled)
		die("Cancelled.");
	string sha;
	if (!file_sha(path, sha))
		die("can't read " + path);
	if (sha != p.get("SHA256")) {
		if (p.src[0] != '/')
			unlink(path.c_str());
		die(file + " isn't what the list says it is (its SHA-256 differs): not installed.");
	}
	return path;
}

static string base_mismatch(const Pkg &p, const string &name)
{
	string base = base_glibc(), need = p.get("Base");
	if (!need.empty() && need != base)
		return name + " is for " + need + "; this system has " + (base.empty() ? "an older one" : base) +
		       ": a newer Nugget Linux image is needed";
	return "";
}

static int install_name(const string &name, std::vector<string> &stack)
{
	if (installed(name)) {
		if (stack.empty())
			printf("%s is installed already.\n", name.c_str());
		return 0;
	}
	if (std::find(stack.begin(), stack.end(), name) != stack.end())
		die(name + ": needs itself");
	vector<Pkg> av = available();
	const Pkg *p = find_pkg(av, name);
	if (!p)
		die(name + ": no such package (nugpkg update, then nugpkg list)");
	string bad = base_mismatch(*p, name);
	if (!bad.empty())
		die(bad);
	stack.push_back(name);
	install_deps(*p, stack);
	stack.pop_back();
	long long need_kb = atoll(p->get("Installed-Size").c_str()) + atoll(p->get("Size").c_str()) / 1024;
	long long fr = free_kb("/");
	if (fr >= 0 && fr < need_kb + 1024)
		die(name + " needs " + size_show(need_kb) + " free; there's " + size_show(fr) + ".");
	string path = fetch_pkg(*p, name);
	int r = install_file(path, name);
	if (p->src[0] != '/')
		unlink(path.c_str());
	return r;
}

// a package's file list, its first member (var/lib/nugpkg/info/NAME.list,
// make-pkgs.py's): read from gzip's start and gzip stopped -- a few KB, not
// the whole package gunzipped to list it (build-essential's 45 MB: minutes
// at 16 MHz). False: an older package, without one.
static bool read_list(const string &file, string &list)
{
	gzFile g = gzopen(file.c_str(), "rb");
	if (!g)
		return false;
	char h[512];
	bool ok = false;
	if (gzread(g, h, 512) == 512) {
		string name(h, strnlen(h, 100));
		const string pre = "var/lib/nugpkg/info/";
		long long size = strtoll(string(h + 124, 12).c_str(), NULL, 8);
		if (!name.compare(0, pre.size(), pre) && name.size() > 5 &&
		    !name.compare(name.size() - 5, 5, ".list") && size > 0 && size < (8 << 20)) {
			list.assign(size, 0);
			ok = gzread(g, &list[0], size) == size;
		}
	}
	gzclose(g);
	return ok;
}

static int install_file(const string &file, const string &want_name, string *got_name)
{
	// its contents, its manifest's name: its list, at its start (else tar's)
	string list;
	if (machine)
		fprintf(stderr, "@status Reading what's in it...\n");
	if (!read_list(file, list) &&
	    (run({ "tar", "-tf", "-" }, &list, nullptr, &file, true) != 0 || cancelled))
		die(cancelled ? "Cancelled." : file + ": not a package (tar couldn't read it)");
	if (cancelled)
		die("Cancelled.");
	vector<string> paths, dirs;
	string name = want_name;
	for (string l : lines(list)) {
		if (l.compare(0, 2, "./") == 0)
			l = l.substr(2);
		if (l.empty())
			continue;
		if (l[l.size() - 1] == '/') {
			dirs.push_back(l.substr(0, l.size() - 1));
			continue;
		}
		paths.push_back(l);
		const string pre = "var/lib/nugpkg/info/";
		if (!l.compare(0, pre.size(), pre) && l.size() > pre.size() + 9 &&
		    l.compare(l.size() - 9, 9, ".manifest") == 0)
			name = l.substr(pre.size(), l.size() - pre.size() - 9);
	}
	if (name.empty())
		die(file + ": not a package (no manifest in it)");
	if (installed(name))
		die(name + " is installed already (nugpkg remove " + name + " first)");
	// (another package's files -- a library they both have, Debian's same
	// one, all from the same snapshot -- shared: kept as long as either is
	// installed; not this package's to put aside)
	if (machine)
		fprintf(stderr, "@status Checking what's installed already...\n");
	std::map<string, string> own = owners_of(name);
	// (what's there already, not a package's: kept, put back at its removal)
	string kept = string(KEPT) + "/" + name, replaced;
	for (const string &p : paths) {
		string a = "/" + p;
		struct stat st;
		if (own.count(a) || lstat(a.c_str(), &st) != 0 || S_ISDIR(st.st_mode))
			continue;
		string to = kept + a;
		mkdirs(to.substr(0, to.rfind('/')));
		if (rename(a.c_str(), to.c_str()) == 0)
			replaced += a + "\n";
	}
	if (machine)
		fprintf(stderr, "@status Installing %s (%zu files)...\n", name.c_str(), paths.size());
	else if (progress)
		fprintf(stderr, "Installing %s (%zu files)...\n", name.c_str(), paths.size());
	// (its progress: the package's own bytes as they're gunzipped and fed to
	// tar -- "@unpackb DONE TOTAL", from its first block: tar's names (-v)
	// came through the pipe in 4 KB lumps, git's first after a third of it)
	if (run({ "tar", "-xf", "-", "-C", "/" }, NULL, nullptr, &file, true, "@unpackb") != 0 || cancelled) {
		// (back as it was: what's unpacked gone, what was kept put back)
		for (const string &p : paths)
			unlink(("/" + p).c_str());
		for (const string &a : lines(replaced))
			if (!a.empty())
				rename((kept + a).c_str(), a.c_str());
		die(cancelled ? string("Cancelled.") : name + ": couldn't unpack it (the disk full?)");
	}
	// (its own: the files, the directories it made, what it replaced)
	mkdirs(INFO);
	string fl;
	for (const string &p : paths)
		fl += "/" + p + "\n";
	string dl;
	for (const string &d : dirs)
		dl += "/" + d + "\n";
	write_file(string(INFO) + "/" + name + ".dirs", dl);
	write_file(string(INFO) + "/" + name + ".replaced", replaced);
	write_file(string(INFO) + "/" + name + ".files", fl);
	Pkg m;
	installed(name, &m);
	printf("%s %s installed.\n", name.c_str(), m.get("Version").c_str());
	if (got_name)
		*got_name = name;
	return 0;
}

// a package file's (installed from where it is): what it needs, installed
// after it (its manifest, the tar's last member, read once it's unpacked) --
// from beside it first (a folder of packages: /hd/Packages, a floppy's), else
// from the sources. htop from a file, without terminfo: "cannot initialize
// terminal type"
static string beside(const string &dir, const string &name)
{
	string best, bestv;
	DIR *d = opendir(dir.c_str());
	struct dirent *e;
	string pre = name + "_";
	while (d && (e = readdir(d))) {
		string n = e->d_name;
		if (n.compare(0, pre.size(), pre) || n.size() < pre.size() + 8 || n.compare(n.size() - 7, 7, ".nugpkg"))
			continue;
		string v = n.substr(pre.size(), n.size() - 7 - pre.size());
		if (best.empty() || ver_cmp(v, bestv) > 0)
			best = dir + "/" + n, bestv = v;
	}
	if (d)
		closedir(d);
	return best;
}

static int install_file_deps(const string &file)
{
	string name;
	int r = install_file(file, "", &name);
	if (r || name.empty())
		return r;
	Pkg m;
	installed(name, &m);
	string deps = m.get("Depends");
	for (char &c : deps)
		if (c == ',' || c == '\n')
			c = ' ';
	string dir = file.find('/') == string::npos ? "." : file.substr(0, file.rfind('/'));
	if (dir.empty())
		dir = "/";
	vector<Pkg> av = available();
	size_t i = 0;
	while (i < deps.size()) {
		while (i < deps.size() && deps[i] == ' ')
			i++;
		size_t e = deps.find(' ', i);
		string dn = deps.substr(i, e == string::npos ? string::npos : e - i);
		i = e == string::npos ? deps.size() : e;
		if (dn.empty() || installed(dn))
			continue;
		if (machine)
			fprintf(stderr, "@name %s (%s needs it)\n", dn.c_str(), name.c_str());
		else
			printf("%s needs %s:\n", name.c_str(), dn.c_str());
		string f = beside(dir, dn);
		if (!f.empty())
			r |= install_file_deps(f);
		else if (find_pkg(av, dn)) {
			std::vector<string> stack;
			r |= install_name(dn, stack);
		} else {
			fprintf(stderr, "nugpkg: %s is installed, but it needs %s, which isn't beside it or in a "
				"source's list (nugpkg update, then nugpkg install %s)\n", name.c_str(), dn.c_str(), dn.c_str());
			r = 1;
		}
	}
	return r;
}

// ---- remove ----

static int remove_pkg(const string &name, bool quiet);

static int cmd_remove(const string &name)
{
	if (!installed(name))
		die(name + " isn't installed");
	// (another needing it: not removed from under it)
	for (const string &n : installed_names()) {
		Pkg p;
		if (n == name || !installed(n, &p))
			continue;
		string d = " " + p.get("Depends") + " ";
		for (char &c : d)
			if (c == ',')
				c = ' ';
		if (d.find(" " + name + " ") != string::npos)
			die(n + " needs " + name + ": remove " + n + " first");
	}
	return remove_pkg(name, false);
}

// its files gone, what it replaced put back (quiet: an update's, the new one
// installed next)
static int remove_pkg(const string &name, bool quiet)
{
	string t;
	read_file(string(INFO) + "/" + name + ".files", t);
	std::map<string, string> own = owners_of(name);	// (files shared: left for the others)
	int n = 0;
	for (const string &f : lines(t))
		if (!f.empty() && f.find("/var/lib/nugpkg/info/") != 0 && !own.count(f) && unlink(f.c_str()) == 0)
			n++;
	// (what it replaced: back -- or, still another's, that one's to put back)
	string kept = string(KEPT) + "/" + name, r;
	read_file(string(INFO) + "/" + name + ".replaced", r);
	for (const string &a : lines(r)) {
		if (a.empty())
			continue;
		if (own.count(a)) {
			const string &o = own[a];
			string to = string(KEPT) + "/" + o + a, orep;
			mkdirs(to.substr(0, to.rfind('/')));
			if (rename((kept + a).c_str(), to.c_str()) == 0) {
				read_file(string(INFO) + "/" + o + ".replaced", orep);
				write_file(string(INFO) + "/" + o + ".replaced", orep + a + "\n");
			}
			continue;
		}
		rename((kept + a).c_str(), a.c_str());
	}
	run({ "rm", "-rf", kept }, NULL);
	// (its directories, deepest first, if they're empty now)
	string d;
	read_file(string(INFO) + "/" + name + ".dirs", d);
	vector<string> ds = lines(d);
	std::sort(ds.begin(), ds.end(), [](const string &a, const string &b) { return a.size() > b.size(); });
	for (const string &x : ds)
		if (!x.empty())
			rmdir(x.c_str());
	for (const char *ext : { ".files", ".dirs", ".replaced", ".manifest", ".list" })
		unlink((string(INFO) + "/" + name + ext).c_str());
	if (!quiet)
		printf("%s removed (%d files).\n", name.c_str(), n);
	return 0;
}

// ---- upgrade ----

// the installed packages a source has newer (or those named): each fetched
// and checked first, then the old one taken away and the new one installed
// -- its replaced files put back and set aside again, shared ones kept
static int cmd_upgrade(const vector<string> &names)
{
	vector<Pkg> av = available();
	std::map<string, Pkg> up = updates(av);
	vector<string> todo;
	if (names.empty())
		for (auto &kv : up)
			todo.push_back(kv.first);
	else
		for (const string &n : names) {
			if (!installed(n))
				die(n + " isn't installed");
			if (up.count(n))
				todo.push_back(n);
			else if (!machine)
				printf("%s is up to date.\n", n.c_str());
		}
	if (todo.empty()) {
		if (names.empty())
			printf("Everything is up to date.\n");
		return 0;
	}
	int done = 0, skipped = 0;
	for (size_t k = 0; k < todo.size(); k++) {
		if (cancelled)
			die("Cancelled.");
		const string &name = todo[k];
		const Pkg &p = up[name];
		Pkg ip;
		installed(name, &ip);
		string bad = base_mismatch(p, name);
		if (!bad.empty()) {
			fprintf(stderr, "nugpkg: %s\n", bad.c_str());
			skipped++;
			continue;
		}
		if (machine)
			fprintf(stderr, todo.size() > 1 ? "@name %s (%zu of %zu)\n" : "@name %s\n", name.c_str(),
				k + 1, todo.size());
		else
			printf("%s: %s -> %s\n", name.c_str(), ip.get("Version").c_str(), p.get("Version").c_str());
		std::vector<string> stack = { name };
		install_deps(p, stack);		// (what the new one needs that the old didn't)
		long long need_kb = atoll(p.get("Installed-Size").c_str()) - atoll(ip.get("Installed-Size").c_str()) +
				    atoll(p.get("Size").c_str()) / 1024;
		long long fr = free_kb("/");
		if (fr >= 0 && fr < need_kb + 1024)
			die(name + " needs " + size_show(need_kb) + " more free; there's " + size_show(fr) + ".");
		string path = fetch_pkg(p, name);
		if (cancelled)
			die("Cancelled.");
		// (from here not stopped part way: the old one gone, the new one in)
		signal(SIGTERM, SIG_IGN);
		remove_pkg(name, true);
		int r = install_file(path, name);
		if (p.src[0] != '/')
			unlink(path.c_str());
		struct sigaction sa;
		memset(&sa, 0, sizeof sa);
		sa.sa_handler = on_cancel;
		sigaction(SIGTERM, &sa, NULL);
		if (r)
			return r;
		done++;
	}
	if (!machine)
		printf("%d updated%s.\n", done, skipped ? (", " + std::to_string(skipped) + " needing a newer image").c_str() : "");
	return skipped ? 1 : 0;
}

static int cmd_files(const string &name)
{
	string t;
	if (!read_file(string(INFO) + "/" + name + ".files", t))
		die(name + " isn't installed");
	fputs(t.c_str(), stdout);
	return 0;
}

static void usage()
{
	fprintf(stderr,
		"nugpkg " VERSION ": packages for Nugget Linux\n"
		"  nugpkg update                the sources' lists fetched (" SOURCES ")\n"
		"  nugpkg list                  what there is (* installed)\n"
		"  nugpkg info NAME             a package's description\n"
		"  nugpkg install NAME|FILE...  installed (FILE: a .nugpkg, from where it is)\n"
		"  nugpkg remove NAME...        removed, what it replaced put back\n"
		"  nugpkg upgrade [NAME...]     the installed ones a source has newer, updated\n"
		"  nugpkg files NAME            the files it installed\n"
		"  (-q: no progress shown; -m: for a program, lists by tabs, @progress lines)\n");
	exit(2);
}

int main(int argc, char **argv)
{
	signal(SIGPIPE, SIG_IGN);
	{	// (no SA_RESTART: a read waiting on the network ends at once)
		struct sigaction sa;
		memset(&sa, 0, sizeof sa);
		sa.sa_handler = on_cancel;
		sigaction(SIGTERM, &sa, NULL);
	}
	vector<string> a;
	for (int i = 1; i < argc; i++) {
		if (!strcmp(argv[i], "-q"))
			progress = false;
		else if (!strcmp(argv[i], "-m"))
			machine = true;
		else
			a.push_back(argv[i]);
	}
	if (a.empty())
		usage();
	string c = a[0];
	bool root = geteuid() == 0;
	if ((c == "update" || c == "install" || c == "remove" || c == "upgrade") && !root)
		die("only root may " + c);
	if (c == "update")
		return cmd_update();
	if (c == "list")
		return cmd_list();
	if (c == "info" && a.size() == 2)
		return cmd_info(a[1]);
	if (c == "files" && a.size() == 2)
		return cmd_files(a[1]);
	if (c == "install" && a.size() >= 2) {
		int r = 0;
		for (size_t i = 1; i < a.size(); i++) {
			std::vector<string> stack;
			if (a[i].find('/') != string::npos || (a[i].size() > 7 && a[i].compare(a[i].size() - 7, 7, ".nugpkg") == 0)) {
				if (!exists(a[i]))
					die(a[i] + ": no such file");
				r |= install_file_deps(a[i]);
			} else
				r |= install_name(a[i], stack);
		}
		return r;
	}
	if (c == "upgrade")
		return cmd_upgrade(vector<string>(a.begin() + 1, a.end()));
	if (c == "remove" && a.size() >= 2) {
		for (size_t i = 1; i < a.size(); i++)
			cmd_remove(a[i]);
		return 0;
	}
	usage();
}
