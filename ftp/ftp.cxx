// ftp.cxx: FTP and FTPS for NugFTP (remote.h) -- TCP and TLS by NugMail's
// net.c (mbedTLS, as Dillo's: each host's session resumed, which is what
// FTPS servers want of a data connection: the control's session again).
//
//  - FTPS explicit: AUTH TLS on port 21; implicit: TLS at once (990); then
//    PBSZ 0, PROT P: the data connections in TLS too
//  - passive always: EPSV, else PASV (its address ignored: the server's
//    own name used, as behind a router it says an inside one)
//  - a data connection opened, the command sent, then (FTPS) its TLS begun
//    at once -- the server starts TLS on it only once it has the command
//  - listings by MLSD where the server has it (FEAT), else LIST, read as
//    Unix's ls -l or as Windows'
//  - paths whole, from the root: CWD only for a listing
//  - a transfer stopped: the connection closed (opened again next time)
#include "remote.h"
#include "net.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <ctype.h>
#include <fcntl.h>
#include <unistd.h>
#include <sys/stat.h>

class FtpRemote : public Remote {
	struct net *c;
	Site site;
	bool tls, mlsd;
	string last;			// (the last reply's text)
public:
	FtpRemote() : c(NULL), tls(false), mlsd(false) {}
	~FtpRemote() { close(); }

	void say(const string &s) { if (log) log(s); }

	// a reply, its lines all: its code (-1: the connection's gone)
	int reply() {
		char line[1024];
		last.clear();
		int k = net_getline(c, line, sizeof line);
		if (k < 0)
			return -1;
		say(line);
		last = line;
		if (k < 3 || !isdigit((unsigned char)line[0]))
			return -1;
		int code = atoi(line);
		if (k >= 4 && line[3] == '-') {		// (more lines, to "ddd ")
			char want[5];
			snprintf(want, sizeof want, "%.3s ", line);
			for (;;) {
				k = net_getline(c, line, sizeof line);
				if (k < 0)
					return -1;
				say(line);
				last += "\n";
				last += line;
				if (!strncmp(line, want, 4))
					break;
			}
		}
		return code;
	}

	int cmd(const string &s) {
		say(s.compare(0, 5, "PASS ") ? s : "PASS ****");
		if (net_write(c, s.data(), s.size()) < 0 || net_write(c, "\r\n", 2) < 0)
			return -1;
		return reply();
	}

	bool fail(string &err, const string &what) {
		string t = last;
		if (t.size() > 4)
			t = t.substr(4);
		err = what + (t.empty() ? string("") : ": " + t);
		return false;
	}

	bool gone(string &err) {	// (the connection lost: closed, said)
		close();
		err = "The connection was lost.";
		return false;
	}

	bool open(const Site &s, string &err) {
		char e[200];
		close();
		site = s;
		tls = s.proto != P_FTP;
		c = net_open(s.host.c_str(), s.port_or_default(), s.proto == P_FTPS_IMPLICIT, s.verify, e,
			     sizeof e);
		if (!c) {
			err = e;
			return false;
		}
		if (reply() / 100 != 2)
			return fail(err, "The server didn't say hello");
		if (s.proto == P_FTPS) {
			if (cmd("AUTH TLS") != 234)
				return fail(err, "The server won't use TLS (AUTH TLS)");
			int r = net_starttls(c, e, sizeof e, s.verify);
			if (r) {
				close();
				err = r > 0 ? string("TLS refused; try again: ") + e : e;
				return false;
			}
		}
		string user = s.user.empty() ? "anonymous" : s.user;
		int r = cmd("USER " + user);
		if (r == 331)
			r = cmd("PASS " + (s.user.empty() && s.pass.empty() ? string("nugget@") : s.pass));
		if (r / 100 != 2)
			return fail(err, "The server refused the name and password");
		if (tls && (cmd("PBSZ 0") / 100 != 2 || cmd("PROT P") / 100 != 2))
			return fail(err, "The server won't protect the transfers (PROT P)");
		mlsd = false;
		if (cmd("FEAT") == 211)
			mlsd = strcasestr(last.c_str(), "\nMLSD") || strcasestr(last.c_str(), " MLSD");
		cmd("OPTS UTF8 ON");
		if (cmd("TYPE I") / 100 != 2)
			return fail(err, "The server won't send files as they are (TYPE I)");
		return true;
	}

	void close() {
		if (c) {
			net_write(c, "QUIT\r\n", 6);
			net_close(c);
			c = NULL;
		}
	}

	bool alive() { return c != NULL; }

	bool home(string &dir, string &err) {
		int r = cmd("PWD");
		if (r < 0)
			return gone(err);
		size_t a = last.find('"'), b = a == string::npos ? a : last.find('"', a + 1);
		if (r != 257 || b == string::npos)
			return fail(err, "Couldn't find the folder you start in");
		dir = last.substr(a + 1, b - a - 1);
		size_t q;
		while ((q = dir.find("\"\"")) != string::npos)	// (a quote doubled in a name)
			dir.erase(q, 1);
		return true;
	}

	// a passive data connection: its port asked for, connected (no TLS yet)
	struct net *data(string &err) {
		char e[200];
		int port = 0, r = cmd("EPSV");
		if (r == 229) {
			size_t a = last.find("(|||");
			if (a != string::npos)
				port = atoi(last.c_str() + a + 4);
		} else if (r >= 0) {
			r = cmd("PASV");
			size_t a = last.find('(');
			int h[6];
			if (r == 227 && a != string::npos &&
			    sscanf(last.c_str() + a + 1, "%d,%d,%d,%d,%d,%d", h, h + 1, h + 2, h + 3, h + 4,
				   h + 5) == 6)
				port = h[4] * 256 + h[5];
		}
		if (r < 0) {
			gone(err);
			return NULL;
		}
		if (port <= 0 || port > 65535) {
			fail(err, "The server won't open a connection for data (PASV)");
			return NULL;
		}
		struct net *d = net_open(site.host.c_str(), port, 0, site.verify, e, sizeof e);
		if (!d)
			err = string("Couldn't connect for data: ") + e;
		return d;
	}

	// what's sent on d begun: the command, then (FTPS) its TLS, then the
	// server's 1xx; NULL (d closed) and err said if not
	struct net *begin(struct net *d, const string &command, string &err, const char *what) {
		char e[200];
		say(command);
		if (net_write(c, command.data(), command.size()) < 0 || net_write(c, "\r\n", 2) < 0) {
			net_close(d);
			gone(err);
			return NULL;
		}
		if (tls && net_starttls(d, e, sizeof e, site.verify)) {
			net_close(d);
			int r = reply();	// (the server's why, if it said: a 5xx)
			if (r < 0)
				gone(err);
			else if (r / 100 >= 4)
				fail(err, what);
			else
				err = string("The data connection's TLS failed: ") + e;
			return NULL;
		}
		int r = reply();
		if (r < 0 || r / 100 != 1) {
			net_close(d);
			if (r < 0)
				gone(err);
			else
				fail(err, what);
			return NULL;
		}
		return d;
	}

	// the transfer's end: the server's 2xx
	bool end(string &err, const char *what) {
		int r = reply();
		if (r < 0)
			return gone(err);
		return r / 100 == 2 ? true : fail(err, what);
	}

	bool list(const string &dir, vector<RFile> &out, string &err) {
		out.clear();
		int r = cmd("CWD " + dir);
		if (r < 0)
			return gone(err);
		if (r / 100 != 2)
			return fail(err, "Couldn't open the folder");
		struct net *d = data(err);
		if (!d)
			return false;
		bool m = mlsd;
		if (!(d = begin(d, m ? "MLSD" : "LIST", err, "Couldn't list the folder")))
			return false;
		string all;
		char b[4096];
		int k;
		while ((k = net_read_some(d, b, sizeof b)) > 0)
			all.append(b, k);
		net_close(d);
		if (k < 0) {
			close();
			err = "The listing was cut short.";
			return false;
		}
		if (!end(err, "Couldn't list the folder"))
			return false;
		size_t i = 0;
		while (i < all.size()) {
			size_t e = all.find('\n', i);
			if (e == string::npos)
				e = all.size();
			string line = all.substr(i, e - i);
			if (!line.empty() && line[line.size() - 1] == '\r')
				line.erase(line.size() - 1);
			RFile f;
			if (!line.empty() && (m ? parse_mlsd(line, f) : parse_list(line, f)) && f.name != "." &&
			    f.name != "..")
				out.push_back(f);
			i = e + 1;
		}
		return true;
	}

	static bool parse_mlsd(const string &line, RFile &f) {
		size_t sp = line.find(' ');
		if (sp == string::npos)
			return false;
		f.name = line.substr(sp + 1);
		string facts = line.substr(0, sp);
		size_t i = 0;
		while (i < facts.size()) {
			size_t e = facts.find(';', i);
			if (e == string::npos)
				e = facts.size();
			string fact = facts.substr(i, e - i), k, v;
			size_t eq = fact.find('=');
			if (eq != string::npos) {
				k = fact.substr(0, eq);
				v = fact.substr(eq + 1);
				for (size_t j = 0; j < k.size(); j++)
					k[j] = tolower((unsigned char)k[j]);
				if (k == "type") {
					for (size_t j = 0; j < v.size(); j++)
						v[j] = tolower((unsigned char)v[j]);
					if (v == "cdir" || v == "pdir")
						return false;
					f.dir = v == "dir";
				} else if (k == "size")
					f.size = atoll(v.c_str());
				else if (k == "modify" && v.size() >= 14) {
					struct tm t = {};
					sscanf(v.c_str(), "%4d%2d%2d%2d%2d%2d", &t.tm_year, &t.tm_mon, &t.tm_mday,
					       &t.tm_hour, &t.tm_min, &t.tm_sec);
					t.tm_year -= 1900;
					t.tm_mon -= 1;
					f.mtime = timegm(&t);
				}
			}
			i = e + 1;
		}
		return !f.name.empty();
	}

	// Unix's ls -l (its group left out by some servers: found by the month
	// before the name), or Windows' (IIS: 12-16-26  01:23PM  <DIR>  name)
	static bool parse_list(const string &line, RFile &f) {
		static const char *mon[] = { "jan", "feb", "mar", "apr", "may", "jun",
					     "jul", "aug", "sep", "oct", "nov", "dec" };
		if (line.size() > 8 && isdigit((unsigned char)line[0]) && line[2] == '-') {
			char a[16], b[16], c[32];
			int n = 0;
			if (sscanf(line.c_str(), "%15s %15s %31s %n", a, b, c, &n) < 3 || !n)
				return false;
			f.dir = !strcmp(c, "<DIR>");
			if (!f.dir)
				f.size = atoll(c);
			f.name = line.substr(n);
			return !f.name.empty();
		}
		if (line.compare(0, 6, "total ") == 0 || line.size() < 10)
			return false;
		f.dir = line[0] == 'd';
		bool lnk = line[0] == 'l';
		// (the words, with where each begins)
		vector<size_t> at;
		vector<string> w;
		size_t i = 0;
		while (i < line.size() && w.size() < 9) {
			while (i < line.size() && line[i] == ' ')
				i++;
			size_t s = i;
			while (i < line.size() && line[i] != ' ')
				i++;
			if (i > s) {
				at.push_back(s);
				w.push_back(line.substr(s, i - s));
			}
		}
		for (size_t k = 3; k + 2 < w.size(); k++) {
			string m = w[k];
			for (size_t j = 0; j < m.size(); j++)
				m[j] = tolower((unsigned char)m[j]);
			int mi = -1;
			for (int j = 0; j < 12; j++)
				if (m == mon[j])
					mi = j;
			if (mi < 0 || !isdigit((unsigned char)w[k - 1][0]))
				continue;
			f.size = atoll(w[k - 1].c_str());
			// the name: after the time or year (k + 2), its spaces kept
			size_t ne = at[k + 2] + w[k + 2].size();
			while (ne < line.size() && line[ne] == ' ')
				ne++;
			f.name = line.substr(ne);
			struct tm t = {};
			time_t now = time(NULL);
			struct tm nt;
			gmtime_r(&now, &nt);
			t.tm_mon = mi;
			t.tm_mday = atoi(w[k + 1].c_str());
			if (strchr(w[k + 2].c_str(), ':')) {
				sscanf(w[k + 2].c_str(), "%d:%d", &t.tm_hour, &t.tm_min);
				t.tm_year = nt.tm_year - (mi > nt.tm_mon ? 1 : 0);
			} else
				t.tm_year = atoi(w[k + 2].c_str()) - 1900;
			f.mtime = timegm(&t);
			break;
		}
		if (f.name.empty())
			return false;
		if (lnk) {
			size_t a = f.name.find(" -> ");
			if (a != string::npos) {
				f.link = f.name.substr(a + 4);
				f.name.erase(a);
			}
			f.dir = !f.link.empty() && f.link[f.link.size() - 1] == '/';
		}
		return true;
	}

	bool simple(const string &c1, string &err, const char *what) {
		int r = cmd(c1);
		if (r < 0)
			return gone(err);
		return r / 100 == 2 ? true : fail(err, what);
	}
	bool mkdir(const string &p, string &err) { return simple("MKD " + p, err, "Couldn't make the folder"); }
	bool rmdir(const string &p, string &err) { return simple("RMD " + p, err, "Couldn't delete the folder"); }
	bool remove(const string &p, string &err) { return simple("DELE " + p, err, "Couldn't delete the file"); }
	bool rename(const string &a, const string &b, string &err) {
		int r = cmd("RNFR " + a);
		if (r < 0)
			return gone(err);
		if (r != 350)
			return fail(err, "Couldn't rename it");
		return simple("RNTO " + b, err, "Couldn't rename it");
	}

	bool get(const string &remote, const string &local, XferProgress p, string &err) {
		struct net *d = data(err);
		if (!d)
			return false;
		if (!(d = begin(d, "RETR " + remote, err, "Couldn't download the file")))
			return false;
		int fd = ::open(local.c_str(), O_WRONLY | O_CREAT | O_TRUNC, 0644);
		if (fd < 0) {
			net_close(d);
			close();
			err = "Couldn't write " + local;
			return false;
		}
		static char b[16384];
		long long done = 0;
		int k;
		bool ok = true;
		while ((k = net_read_some(d, b, sizeof b)) > 0) {
			if (write(fd, b, k) != k) {
				err = "Couldn't write " + local + " (the disk full?)";
				ok = false;
				break;
			}
			done += k;
			if (p && !p(done)) {
				err = "Stopped.";
				ok = false;
				break;
			}
		}
		::close(fd);
		net_close(d);
		if (!ok || k < 0) {
			close();		// (the rest of it unread: begun again next time)
			if (ok)
				err = "The download was cut short.";
			return false;
		}
		return end(err, "The download failed");
	}

	bool put(const string &local, const string &remote, XferProgress p, string &err) {
		int fd = ::open(local.c_str(), O_RDONLY);
		if (fd < 0) {
			err = "Couldn't read " + local;
			return false;
		}
		struct net *d = data(err);
		if (!d) {
			::close(fd);
			return false;
		}
		if (!(d = begin(d, "STOR " + remote, err, "Couldn't upload the file"))) {
			::close(fd);
			return false;
		}
		static char b[16384];
		long long done = 0;
		int k;
		bool ok = true;
		while ((k = read(fd, b, sizeof b)) > 0) {
			if (net_write(d, b, k) < 0) {
				err = "The upload was cut short.";
				ok = false;
				break;
			}
			done += k;
			if (p && !p(done)) {
				err = "Stopped.";
				ok = false;
				break;
			}
		}
		::close(fd);
		net_close(d);		// (TLS's close_notify: the file's end)
		if (!ok) {
			close();
			return false;
		}
		return end(err, "The upload failed");
	}
};

Remote *ftp_remote() { return new FtpRemote; }

string path_join(const string &dir, const string &name)
{
	if (dir.empty() || dir == "/")
		return "/" + name;
	return dir[dir.size() - 1] == '/' ? dir + name : dir + "/" + name;
}

string path_parent(const string &dir)
{
	size_t s = dir.find_last_of('/');
	if (s == string::npos || s == 0)
		return "/";
	return dir.substr(0, s);
}
