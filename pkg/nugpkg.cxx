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
#include "mbedtls/sha256.h"

using std::string;
using std::vector;

#define VERSION "1.0"
#define DB "/var/lib/nugpkg"
#define INFO DB "/info"
#define KEPT DB "/kept"
#define LISTS DB "/lists"
#define CACHE "/var/cache/nugpkg"
#define SOURCES "/etc/nugpkg/sources"
#define BASEFILE "/etc/nugget-base"

static bool progress = true;	// (-q: none)
static bool machine;		// (-m: for a program -- Packages: lists by tabs, progress
				// and status as "@progress GOT TOTAL" and "@status WORDS" lines)

// ---- small things ----

static void die(const string &m)
{
	fprintf(stderr, "nugpkg: %s\n", m.c_str());
	exit(1);
}

static bool read_file(const string &p, string &out)
{
	FILE *f = fopen(p.c_str(), "rb");
	if (!f)
		return false;
	char b[8192];
	size_t n;
	out.clear();
	while ((n = fread(b, 1, sizeof b, f)) > 0)
		out.append(b, n);
	fclose(f);
	return true;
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

static bool exists(const string &p) { struct stat st; return lstat(p.c_str(), &st) == 0; }

static string trim(const string &s)
{
	size_t a = s.find_first_not_of(" \t\r\n"), b = s.find_last_not_of(" \t\r\n");
	return a == string::npos ? "" : s.substr(a, b - a + 1);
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
static int run(const vector<string> &argv, string *out)
{
	int pfd[2];
	if (out && pipe(pfd) < 0)
		return -1;
	pid_t pid = fork();
	if (pid < 0)
		return -1;
	if (pid == 0) {
		if (out) {
			dup2(pfd[1], 1);
			close(pfd[0]);
			close(pfd[1]);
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
		while ((n = read(pfd[0], b, sizeof b)) > 0 || (n < 0 && errno == EINTR))
			if (n > 0)
				out->append(b, n);
		close(pfd[0]);
	}
	int st;
	while (waitpid(pid, &st, 0) < 0 && errno == EINTR)
		;
	return WIFEXITED(st) ? WEXITSTATUS(st) : -1;
}

static vector<string> lines(const string &s)
{
	vector<string> v;
	size_t i = 0;
	while (i < s.size()) {
		size_t e = s.find('\n', i);
		if (e == string::npos)
			e = s.size();
		v.push_back(s.substr(i, e - i));
		i = e + 1;
	}
	return v;
}

// ---- the lists: "Key: value" blocks ----

struct Pkg {
	std::map<string, string> f;
	string src;			// (its source: where its File is)
	string get(const char *k) const { auto i = f.find(k); return i == f.end() ? "" : i->second; }
};

static vector<Pkg> parse_blocks(const string &text, const string &src)
{
	vector<Pkg> v;
	Pkg cur;
	string last;
	for (const string &l : lines(text + "\n")) {
		if (trim(l).empty()) {
			if (!cur.f.empty()) {
				cur.src = src;
				v.push_back(cur);
			}
			cur = Pkg();
			last.clear();
			continue;
		}
		if ((l[0] == ' ' || l[0] == '\t') && !last.empty()) {
			cur.f[last] += "\n" + trim(l);
			continue;
		}
		size_t c = l.find(':');
		if (c == string::npos)
			continue;
		last = l.substr(0, c);
		cur.f[last] = trim(l.substr(c + 1));
	}
	return v;
}

static vector<string> sources()
{
	string s;
	vector<string> v;
	if (!read_file(SOURCES, s))
		return v;
	for (string l : lines(s)) {
		l = trim(l);
		if (!l.empty() && l[0] != '#')
			v.push_back(l);
	}
	return v;
}

static string list_path(int i) { return string(LISTS) + "/" + std::to_string(i); }

static vector<Pkg> available()
{
	vector<Pkg> all;
	vector<string> src = sources();
	for (size_t i = 0; i < src.size(); i++) {
		string t;
		if (read_file(list_path(i), t)) {
			vector<Pkg> v = parse_blocks(t, src[i]);
			all.insert(all.end(), v.begin(), v.end());
		}
	}
	return all;
}

static bool installed(const string &name, Pkg *out = 0)
{
	string t;
	if (!read_file(string(INFO) + "/" + name + ".manifest", t))
		return false;
	if (out) {
		vector<Pkg> v = parse_blocks(t, "");
		if (!v.empty())
			*out = v[0];
	}
	return exists(string(INFO) + "/" + name + ".files");
}

static vector<string> installed_names()
{
	vector<string> v;
	DIR *d = opendir(INFO);
	struct dirent *e;
	while (d && (e = readdir(d))) {
		string n = e->d_name;
		if (n.size() > 6 && n.compare(n.size() - 6, 6, ".files") == 0)
			v.push_back(n.substr(0, n.size() - 6));
	}
	if (d)
		closedir(d);
	std::sort(v.begin(), v.end());
	return v;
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
// SIGTERM (Packages' Cancel): stopped where it's safe -- a download at
// once, its file deleted; an unpacking finished, then taken away again, as a
// failed one is: a package installed whole or not at all
static volatile sig_atomic_t cancelled;
static void on_cancel(int) { cancelled = 1; }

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
		printf("%c %-18s %-10s %9s  %s\n", in ? '*' : ' ', kv.first.c_str(),
		       (in ? ip.get("Version") : p.get("Version")).c_str(),
		       size_show(atof(p.get("Installed-Size").c_str())).c_str(), d.c_str());
	}
	if (!machine)
		printf("(* installed)\n");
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

static int install_file(const string &file, const string &want_name);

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
	string base = base_glibc(), need = p->get("Base");
	if (!need.empty() && need != base)
		die(name + " is for " + need + "; this system has " + (base.empty() ? "an older one" : base) +
		    ": a newer Nugget Linux image is needed");
	stack.push_back(name);
	string deps = p->get("Depends");
	for (char &c : deps)
		if (c == ',')
			c = ' ';
	for (const string &d : lines(deps)) {
		size_t i = 0;
		while (i < d.size()) {
			while (i < d.size() && d[i] == ' ')
				i++;
			size_t e = d.find(' ', i);
			string dn = d.substr(i, e == string::npos ? string::npos : e - i);
			if (!dn.empty())
				install_name(dn, stack);
			if (e == string::npos)
				break;
			i = e;
		}
	}
	stack.pop_back();
	long long need_kb = atoll(p->get("Installed-Size").c_str()) + atoll(p->get("Size").c_str()) / 1024;
	long long fr = free_kb("/");
	if (fr >= 0 && fr < need_kb + 1024)
		die(name + " needs " + size_show(need_kb) + " free; there's " + size_show(fr) + ".");
	string file = p->get("File"), path;
	if (p->src[0] == '/')
		path = join_url(p->src, file);
	else {
		mkdirs(CACHE);
		path = string(CACHE) + "/" + file;
		string sha, err;
		if (!download(join_url(p->src, file), path, NULL, "Getting " + name, sha, err)) {
			unlink(path.c_str());
			die(err);
		}
	}
	if (cancelled)
		die("Cancelled.");
	string sha;
	if (!file_sha(path, sha))
		die("can't read " + path);
	if (sha != p->get("SHA256")) {
		if (p->src[0] != '/')
			unlink(path.c_str());
		die(file + " isn't what the list says it is (its SHA-256 differs): not installed.");
	}
	int r = install_file(path, name);
	if (p->src[0] != '/')
		unlink(path.c_str());
	return r;
}

static int install_file(const string &file, const string &want_name)
{
	// its contents, its manifest's name
	string list;
	if (run({ "tar", "-tzf", file }, &list) != 0 || cancelled)
		die(cancelled ? "Cancelled." : file + ": not a package (tar couldn't read it)");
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
	// (another package's files: not taken over)
	std::map<string, string> own = owners_of(name);
	for (const string &p : paths)
		if (own.count("/" + p))
			die(name + " would replace /" + p + ", " + own["/" + p] + "'s");
	// (what's there already, not a package's: kept, put back at its removal)
	string kept = string(KEPT) + "/" + name, replaced;
	for (const string &p : paths) {
		string a = "/" + p;
		struct stat st;
		if (lstat(a.c_str(), &st) != 0 || S_ISDIR(st.st_mode))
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
	if (run({ "tar", "-xzf", file, "-C", "/" }, NULL) != 0 || cancelled) {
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
	return 0;
}

// ---- remove ----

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
	string t;
	read_file(string(INFO) + "/" + name + ".files", t);
	int n = 0;
	for (const string &f : lines(t))
		if (!f.empty() && f.find("/var/lib/nugpkg/info/") != 0 && unlink(f.c_str()) == 0)
			n++;
	// (what it replaced: back)
	string kept = string(KEPT) + "/" + name, r;
	read_file(string(INFO) + "/" + name + ".replaced", r);
	for (const string &a : lines(r))
		if (!a.empty())
			rename((kept + a).c_str(), a.c_str());
	run({ "rm", "-rf", kept }, NULL);
	// (its directories, deepest first, if they're empty now)
	string d;
	read_file(string(INFO) + "/" + name + ".dirs", d);
	vector<string> ds = lines(d);
	std::sort(ds.begin(), ds.end(), [](const string &a, const string &b) { return a.size() > b.size(); });
	for (const string &x : ds)
		if (!x.empty())
			rmdir(x.c_str());
	for (const char *ext : { ".files", ".dirs", ".replaced", ".manifest" })
		unlink((string(INFO) + "/" + name + ext).c_str());
	printf("%s removed (%d files).\n", name.c_str(), n);
	return 0;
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
	if ((c == "update" || c == "install" || c == "remove") && !root)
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
				r |= install_file(a[i], "");
			} else
				r |= install_name(a[i], stack);
		}
		return r;
	}
	if (c == "remove" && a.size() >= 2) {
		for (size_t i = 1; i < a.size(); i++)
			cmd_remove(a[i]);
		return 0;
	}
	usage();
}
