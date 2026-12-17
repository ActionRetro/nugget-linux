// pkgdb.h: what nugpkg knows, read -- the sources' lists (each a source's
// INDEX, fetched by nugpkg update) and the packages installed (their
// manifests and file lists in /var/lib/nugpkg/info). nugpkg's, and Packages':
// it reads them itself (the list, a package's description) rather than
// running nugpkg for each -- a 700 KB program started from the disk, each
// click, on a 16 MHz machine.
#ifndef PKGDB_H
#define PKGDB_H
#include <string>
#include <vector>
#include <map>
#include <algorithm>
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <dirent.h>
#include <sys/stat.h>

using std::string;
using std::vector;

#define DB "/var/lib/nugpkg"
#define INFO DB "/info"
#define KEPT DB "/kept"
#define LISTS DB "/lists"
#define CACHE "/var/cache/nugpkg"
#define SOURCES "/etc/nugpkg/sources"
#define BASEFILE "/etc/nugget-base"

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

static bool exists(const string &p) { struct stat st; return lstat(p.c_str(), &st) == 0; }

static string trim(const string &s)
{
	size_t a = s.find_first_not_of(" \t\r\n"), b = s.find_last_not_of(" \t\r\n");
	return a == string::npos ? "" : s.substr(a, b - a + 1);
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
{	vector<string> v;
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

// ---- versions, compared as Debian's are (dpkg's rules): "3.4.1-2" after
// "3.4.1-1", "1.10" after "1.9", "1.0~rc1" before "1.0"; an epoch ("2:")
// first, then the upstream part, then the revision (past the last '-') ----

static int ver_order(int c)
{
	if (c >= '0' && c <= '9')
		return 0;
	if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z'))
		return c;
	if (c == '~')
		return -1;
	return c ? c + 256 : 0;
}

static int ver_part_cmp(const char *a, const char *b)
{
	while (*a || *b) {
		int diff = 0;
		while ((*a && !(*a >= '0' && *a <= '9')) || (*b && !(*b >= '0' && *b <= '9'))) {
			int ac = ver_order(*a), bc = ver_order(*b);
			if (ac != bc)
				return ac - bc;
			a++;
			b++;
		}
		while (*a == '0')
			a++;
		while (*b == '0')
			b++;
		while (*a >= '0' && *a <= '9' && *b >= '0' && *b <= '9') {
			if (!diff)
				diff = *a - *b;
			a++;
			b++;
		}
		if (*a >= '0' && *a <= '9')
			return 1;
		if (*b >= '0' && *b <= '9')
			return -1;
		if (diff)
			return diff;
	}
	return 0;
}

// <0: a older than b; 0 the same; >0 a newer
static int ver_cmp(const string &a, const string &b)
{
	auto split = [](const string &v, long &epoch, string &up, string &rev) {
		size_t c = v.find(':');
		epoch = c == string::npos ? 0 : atol(v.substr(0, c).c_str());
		string r = c == string::npos ? v : v.substr(c + 1);
		size_t d = r.rfind('-');
		up = d == string::npos ? r : r.substr(0, d);
		rev = d == string::npos ? "" : r.substr(d + 1);
	};
	long ea, eb;
	string ua, ra, ub, rb;
	split(a, ea, ua, ra);
	split(b, eb, ub, rb);
	if (ea != eb)
		return ea < eb ? -1 : 1;
	int c = ver_part_cmp(ua.c_str(), ub.c_str());
	return c ? c : ver_part_cmp(ra.c_str(), rb.c_str());
}

// the installed packages a source has newer: name -> the newer one (the
// first source's, as nugpkg takes it)
static std::map<string, Pkg> updates(const vector<Pkg> &av)
{
	std::map<string, Pkg> u, first;
	for (const Pkg &p : av)
		if (!first.count(p.get("Package")))
			first[p.get("Package")] = p;
	for (const string &n : installed_names()) {
		Pkg ip;
		if (first.count(n) && installed(n, &ip) && ver_cmp(first[n].get("Version"), ip.get("Version")) > 0)
			u[n] = first[n];
	}
	return u;
}

#endif
