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

#endif
