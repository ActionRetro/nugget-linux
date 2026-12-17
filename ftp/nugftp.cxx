// NugFTP: files to and from servers, for Nugget Linux on the 68030 Macs and
// up, as FileZilla does -- FTP, FTPS (explicit, AUTH TLS; or implicit) and
// SFTP; this computer's files on the left, the server's on the right;
// transfers queued, folders and all; a log; sites kept (File > Sites...).
//
// A native app of the desktop's (nugui on the SDK: drawn as the desktop
// draws its own, only what changes drawn again). The server's talked to by
// one worker thread -- a key exchange's arithmetic takes seconds on a
// 16 MHz 68030, and the window answers meanwhile: a job's work there, then
// what's done with it here (a byte down a pipe the app watches).
//
// Keys: W and S (or the arrows) up and down a list, A to the folder above,
// D or Return to open a folder (or send a file across), Delete, and Tab
// from one side to the other. Sites are kept in /hd/NugPrefs/NugFTP (or
// ~/.nugftp), readable by root alone; SFTP's known host keys beside them.
#include "nugui.h"
#include "remote.h"
#include <string>
#include <vector>
#include <deque>
#include <algorithm>
#include <functional>
#include <pthread.h>
#include <unistd.h>
#include <fcntl.h>
#include <signal.h>
#include <dirent.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <sys/time.h>

using namespace nui;

#define VERSION "2.0"

static const char *ABOUT =
	"NugFTP " VERSION "\n"
	"Files to and from servers: FTP, FTPS and SFTP,\n"
	"this computer's on the left, the server's on\n"
	"the right; folders and all.\n"
	"\n"
	"SSH by libssh2, TLS by Mbed TLS (its curves and\n"
	"RSA in 68030 code of our own).";

static const char *HELP =
	"NugFTP\n"
	"File > Sites... keeps your servers. Pick one at the top and press Connect.\n"
	"Double-click a folder to open it, \"..\" to go up, a file to send it across.\n"
	"Upload and Download send what's picked; folders go with all in them.\n"
	"Keys: W and S move, A goes up, D or Return opens, Delete deletes, Tab\n"
	"switches sides, Command-period stops a transfer.";

// ---- the worker: one thread for the server ----

struct Job {
	std::function<void()> work, done;
};

static pthread_mutex_t mu = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t cv = PTHREAD_COND_INITIALIZER;
static std::deque<Job *> todo, finished;
static int wake[2];
static int pending;
static volatile bool stop_now;

static void post(std::function<void()> done)	// (the worker's: something for the window)
{
	Job *j = new Job;
	j->done = done;
	pthread_mutex_lock(&mu);
	finished.push_back(j);
	pthread_mutex_unlock(&mu);
	(void)!write(wake[1], "", 1);
}

static void *worker(void *)
{
	for (;;) {
		pthread_mutex_lock(&mu);
		while (todo.empty())
			pthread_cond_wait(&cv, &mu);
		Job *j = todo.front();
		todo.pop_front();
		pthread_mutex_unlock(&mu);
		if (j->work)
			j->work();
		pthread_mutex_lock(&mu);
		finished.push_back(j);
		pthread_mutex_unlock(&mu);
		(void)!write(wake[1], "", 1);
	}
	return NULL;
}

static void submit(std::function<void()> work, std::function<void()> done)
{
	Job *j = new Job;
	j->work = work;
	j->done = done;
	pending++;
	pthread_mutex_lock(&mu);
	todo.push_back(j);
	pthread_cond_signal(&cv);
	pthread_mutex_unlock(&mu);
}

static void wake_cb()
{
	char b[64];
	(void)!read(wake[0], b, sizeof b);
	for (;;) {
		pthread_mutex_lock(&mu);
		if (finished.empty()) {
			pthread_mutex_unlock(&mu);
			break;
		}
		Job *j = finished.front();
		finished.pop_front();
		pthread_mutex_unlock(&mu);
		if (j->work)
			pending--;
		if (j->done)
			j->done();
		delete j;
	}
}

// ---- the sites ----

static vector<Site> sites;
static const char *PROTO_NAMES[P_N] = { "FTP", "FTPS", "FTPS (implicit)", "SFTP" };

static string prefs_path()
{
	struct stat st;
	if (stat("/hd/NugPrefs", &st) == 0 && S_ISDIR(st.st_mode))
		return "/hd/NugPrefs/NugFTP";
	const char *h = getenv("HOME");
	return string(h ? h : "/root") + "/.nugftp";
}

static const char *B64 = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";

static string b64_enc(const string &s)
{
	string o;
	for (size_t i = 0; i < s.size(); i += 3) {
		unsigned v = (unsigned char)s[i] << 16 | (i + 1 < s.size() ? (unsigned char)s[i + 1] << 8 : 0) |
			     (i + 2 < s.size() ? (unsigned char)s[i + 2] : 0);
		o += B64[v >> 18 & 63];
		o += B64[v >> 12 & 63];
		o += i + 1 < s.size() ? B64[v >> 6 & 63] : '=';
		o += i + 2 < s.size() ? B64[v & 63] : '=';
	}
	return o;
}

static string b64_dec(const string &s)
{
	string o;
	unsigned v = 0;
	int n = 0;
	for (size_t i = 0; i < s.size(); i++) {
		const char *p = s[i] ? strchr(B64, s[i]) : NULL;
		if (!p)
			continue;
		v = v << 6 | (p - B64);
		if (++n == 4) {
			o += (char)(v >> 16);
			o += (char)(v >> 8);
			o += (char)v;
			v = n = 0;
		}
	}
	if (n == 3) {
		o += (char)(v >> 10);
		o += (char)(v >> 2);
	} else if (n == 2)
		o += (char)(v >> 4);
	return o;
}

static void sites_load()
{
	sites.clear();
	FILE *f = fopen(prefs_path().c_str(), "r");
	if (!f)
		return;
	char line[1024];
	while (fgets(line, sizeof line, f)) {
		string l = line;
		while (!l.empty() && (l[l.size() - 1] == '\n' || l[l.size() - 1] == '\r'))
			l.erase(l.size() - 1);
		if (l == "[site]") {
			sites.push_back(Site());
			continue;
		}
		size_t eq = l.find('=');
		if (eq == string::npos || sites.empty())
			continue;
		string k = l.substr(0, eq), v = l.substr(eq + 1);
		Site &s = sites.back();
		if (k == "name") s.name = v;
		else if (k == "protocol") s.proto = atoi(v.c_str()) % P_N;
		else if (k == "host") s.host = v;
		else if (k == "port") s.port = atoi(v.c_str());
		else if (k == "user") s.user = v;
		else if (k == "password") s.pass = b64_dec(v);
		else if (k == "remote") s.rdir = v;
		else if (k == "local") s.ldir = v;
		else if (k == "verify") s.verify = atoi(v.c_str()) != 0;
	}
	fclose(f);
}

static bool sites_save()
{
	string p = prefs_path();
	int fd = open(p.c_str(), O_WRONLY | O_CREAT | O_TRUNC, 0600);
	if (fd < 0)
		return false;
	fchmod(fd, 0600);
	FILE *f = fdopen(fd, "w");
	// (the passwords out of plain sight; not secret from anyone who looks)
	for (size_t i = 0; i < sites.size(); i++) {
		const Site &s = sites[i];
		fprintf(f, "[site]\nname=%s\nprotocol=%d\nhost=%s\nport=%d\nuser=%s\npassword=%s\n"
			   "remote=%s\nlocal=%s\nverify=%d\n",
			s.name.c_str(), s.proto, s.host.c_str(), s.port, s.user.c_str(), b64_enc(s.pass).c_str(),
			s.rdir.c_str(), s.ldir.c_str(), s.verify ? 1 : 0);
	}
	fclose(f);
	return true;
}

// ---- the window ----

static Window *win;
static Popup *site_ch;
static Button *b_connect, *b_disconnect, *b_up, *b_down, *b_ldel, *b_rdel, *b_lnew, *b_rnew;
static Field *lpath, *rpath;
static List *lpane, *rpane, *logl;
static Label *statusbar;
static vector<string> logs;

static Remote *rem;		// (the worker's)
static Site site;		// (the one connected, or being)
static bool connected;
static string ldir, rdir;
static vector<RFile> lfiles, rfiles;

static void status(const string &s) { statusbar->set(s); }

static void log_line(const string &s)
{
	logs.push_back(s);
	if (logs.size() > 300)
		logs.erase(logs.begin(), logs.begin() + 50);
	logl->changed();
	logl->make_visible(logs.size() - 1);
}

static string human(long long n)
{
	char b[32];
	if (n < 0)
		return "";
	if (n < 1024)
		snprintf(b, sizeof b, "%lld B", n);
	else if (n < 1024 * 1024)
		snprintf(b, sizeof b, "%lld K", (n + 1023) / 1024);
	else
		snprintf(b, sizeof b, "%.1f MB", n / 1048576.0);
	return b;
}

static void buttons_update();
static void local_load(const string &dir);
static void remote_load(const string &dir);
static void open_item(bool remote, int row);
static void delete_items(bool remote);
static void new_folder(bool remote);
static void rename_item(bool remote);
static void transfer_selected(bool remote);

// a side's rows: ".." first, then its files (folders first, by name)
static void sort_files(vector<RFile> &fs)
{
	std::sort(fs.begin(), fs.end(), [](const RFile &a, const RFile &b) {
		if (a.dir != b.dir)
			return a.dir;
		return strcasecmp(a.name.c_str(), b.name.c_str()) < 0;
	});
}

static List *make_pane(int x, int y, int w, int h, bool remote)
{
	vector<RFile> *fs = remote ? &rfiles : &lfiles;
	List *l = new List(win, x, y, w, h, true);
	l->cols = { { w - 16 - 76, -1 }, { 0, 1 } };
	l->count = [fs] { return (int)fs->size() + 1; };
	l->cell = [fs](int row, int col) -> string {
		if (row == 0)
			return col == 0 ? ".." : "";
		const RFile &f = (*fs)[row - 1];
		return col == 0 ? f.name : f.dir ? "--" : human(f.size);
	};
	l->bold = [fs](int row) { return row == 0 || (*fs)[row - 1].dir; };
	l->on_open = [remote](int row) { open_item(remote, row); };
	l->on_select = [] { buttons_update(); };
	l->on_key = [remote](const KeyEv &k) {
		int c = k.key == K_CHAR ? k.c : 0;
		if (c == 'a' || c == 'A') {
			if (remote)
				remote_load(path_parent(rdir));
			else
				local_load(path_parent(ldir));
			return true;
		}
		if (k.key == K_BACKSPACE || k.key == K_DELETE) {
			delete_items(remote);
			return true;
		}
		if (k.key == K_TAB) {
			(remote ? lpane : rpane)->take_focus();
			return true;
		}
		return false;
	};
	return l;
}

// what's picked in a list: indexes into its files (".." not one)
static vector<int> picked(List *p)
{
	vector<int> v, r = p->picked_rows();
	for (size_t i = 0; i < r.size(); i++)
		if (r[i] >= 1)
			v.push_back(r[i] - 1);
	return v;
}

static int m_connect, m_disconnect, m_upload, m_download, m_lnew, m_lren, m_ldel, m_rnew, m_rren, m_rdel,
	m_rrefresh, m_stop;
static bool xfer_busy;
static std::deque<struct Xfer> &queue_ref();

static void buttons_update()
{
	bool l = !picked(lpane).empty(), r = !picked(rpane).empty();
	b_up->enable(l && connected);
	b_down->enable(r && connected);
	b_ldel->enable(l);
	b_rdel->enable(r && connected);
	b_rnew->enable(connected);
	b_disconnect->enable(connected);
	b_connect->enable(!sites.empty());
	site_ch->enable(!sites.empty());
}

static void menus_now()
{
	bool l = !picked(lpane).empty(), r = !picked(rpane).empty();
	App &a = App::get();
	a.enable(m_connect, !sites.empty());
	a.enable(m_disconnect, connected);
	a.enable(m_upload, l && connected);
	a.enable(m_download, r && connected);
	a.enable(m_lren, picked(lpane).size() == 1);
	a.enable(m_ldel, l);
	a.enable(m_rnew, connected);
	a.enable(m_rren, connected && picked(rpane).size() == 1);
	a.enable(m_rdel, connected && r);
	a.enable(m_rrefresh, connected);
	a.enable(m_stop, xfer_busy || !queue_ref().empty());
}

// ---- this computer's side ----

static void local_load(const string &dir)
{
	DIR *d = opendir(dir.c_str());
	if (!d) {
		alert("Couldn't open " + dir + ".");
		return;
	}
	lfiles.clear();
	struct dirent *e;
	while ((e = readdir(d))) {
		if (!strcmp(e->d_name, ".") || !strcmp(e->d_name, ".."))
			continue;
		RFile f;
		f.name = e->d_name;
		struct stat st;
		if (stat(path_join(dir, f.name).c_str(), &st) == 0) {
			f.dir = S_ISDIR(st.st_mode);
			f.size = st.st_size;
			f.mtime = st.st_mtime;
		}
		lfiles.push_back(f);
	}
	closedir(d);
	sort_files(lfiles);
	ldir = dir;
	lpath->set(ldir);
	lpane->top = 0;
	lpane->sel.clear();
	lpane->cur = -1;
	lpane->changed();
	buttons_update();
}

// a local file or folder deleted, all in it first
static bool local_rm(const string &p)
{
	struct stat st;
	if (lstat(p.c_str(), &st))
		return false;
	if (S_ISDIR(st.st_mode)) {
		DIR *d = opendir(p.c_str());
		if (d) {
			struct dirent *e;
			while ((e = readdir(d)))
				if (strcmp(e->d_name, ".") && strcmp(e->d_name, ".."))
					local_rm(path_join(p, e->d_name));
			closedir(d);
		}
		return rmdir(p.c_str()) == 0;
	}
	return unlink(p.c_str()) == 0;
}

// ---- the server's side: every call through the worker ----

// the worker's: connected (again, if it was lost)
static bool ensure(string &err)
{
	if (rem && rem->alive())
		return true;
	if (!rem) {
		rem = site.proto == P_SFTP ? sftp_remote() : ftp_remote();
		rem->log = [](const string &s) { string c = s; post([c] { log_line(c); }); };
	}
	string h = site.host;
	post([h] { status("Connecting to " + h + "..."); });
	return rem->open(site, err);
}

// the worker's: f done, connected first; once more if the connection was lost
static bool with(std::function<bool(string &)> f, string &err)
{
	if (!ensure(err))
		return false;
	if (f(err))
		return true;
	if (rem->alive())
		return false;
	string e2;
	if (!ensure(e2))
		return false;
	err.clear();
	return f(err);
}

static void failed(const string &what, const string &why)
{
	status(what + ": " + why);
	log_line(what + ": " + why);
	if (getenv("NUGFTP_TEST")) {
		fprintf(stderr, "FAILED: %s: %s\n", what.c_str(), why.c_str());
		return;
	}
	alert(what + "\n" + why);
}

static void remote_load(const string &dir)
{
	string *err = new string;
	vector<RFile> *fs = new vector<RFile>;
	string d = dir;
	status("Listing " + d + "...");
	submit([d, err, fs] { with([&](string &e) { return rem->list(d, *fs, e); }, *err); },
	       [d, err, fs] {
		       if (err->empty()) {
			       rfiles = *fs;
			       sort_files(rfiles);
			       rdir = d;
			       rpath->set(rdir);
			       rpane->top = 0;
			       rpane->sel.clear();
			       rpane->cur = -1;
			       rpane->changed();
			       status(rdir + ": " + std::to_string(rfiles.size()) + " items");
		       } else
			       failed("Couldn't list " + d, *err);
		       buttons_update();
		       delete err;
		       delete fs;
	       });
}

static void connect_to(const Site &s);

static void disconnect()
{
	submit([] {
		if (rem) {
			rem->close();
			delete rem;
			rem = NULL;
		}
	}, [] {
		connected = false;
		rfiles.clear();
		rpane->sel.clear();
		rpane->changed();
		rpath->set("");
		status("Not connected.");
		buttons_update();
	});
}

static void connect_to(const Site &s)
{
	Site copy = s;
	string *err = new string, *home = new string;
	if (connected || rem)
		disconnect();
	site = copy;		// (the worker's next jobs see it, after the disconnect)
	status("Connecting to " + s.host + "...");
	log_line("Connecting to " + s.host + " (" + PROTO_NAMES[s.proto] + ")");
	submit([err, home] {
		if (!ensure(*err))
			return;
		if (!site.rdir.empty())
			*home = site.rdir;
		else
			rem->home(*home, *err);
	}, [copy, err, home] {
		string e = *err, h = *home;
		delete err;
		delete home;
		if (!e.empty()) {
			bool unknown = !e.compare(0, strlen(UNKNOWN_KEY), UNKNOWN_KEY);
			bool changed = !e.compare(0, strlen(CHANGED_KEY), CHANGED_KEY);
			if (unknown) {
				string q = "This server's key isn't known yet:\n" + key_seen +
					   "\nIf it's the key you expect, connect and remember it.";
				if (getenv("NUGFTP_TEST") || ask(q, "Cancel", "Connect")) {
					char p[8];
					snprintf(p, sizeof p, "%d", copy.port_or_default());
					known_add(copy.host + ":" + p, key_seen);
					connect_to(copy);
				} else
					status("Not connected.");
				return;
			}
			if (changed) {
				failed("Not connected", e + ". Someone may be pretending to be the server. If you "
							"know the key changed, delete its line from the known "
							"hosts (NugPrefs/NugFTP.hosts).");
				return;
			}
			failed("Couldn't connect to " + copy.host, e);
			return;
		}
		connected = true;
		log_line("Connected.");
		if (!copy.ldir.empty())
			local_load(copy.ldir);
		remote_load(h);
	});
}

// ---- transfers: a queue, one at a time ----

enum { X_GET, X_PUT, X_RMKDIR, X_RTREE };
struct Xfer {
	int kind;
	string local, remote;
	long long size;
};
static std::deque<Xfer> xq;
static std::deque<Xfer> &queue_ref() { return xq; }
static int xfer_done, xfer_failed;

static void queue_next();

static void queue_finished()
{
	string s = std::to_string(xfer_done) + " done";
	if (xfer_failed)
		s += ", " + std::to_string(xfer_failed) + " failed";
	status("Transfers finished: " + s + ".");
	log_line("Transfers finished: " + s + ".");
	xfer_done = xfer_failed = 0;
	local_load(ldir);
	if (connected)
		remote_load(rdir);
}

static void queue_next()
{
	if (xfer_busy)
		return;
	if (xq.empty()) {
		queue_finished();
		return;
	}
	Xfer x = xq.front();
	xq.pop_front();
	xfer_busy = true;
	stop_now = false;
	string *err = new string;
	vector<Xfer> *more = new vector<Xfer>;
	string name = x.kind == X_PUT ? x.local : x.remote;
	size_t sl = name.find_last_of('/');
	string shown = sl == string::npos ? name : name.substr(sl + 1);
	if (x.kind == X_GET || x.kind == X_PUT)
		status((x.kind == X_GET ? "Downloading " : "Uploading ") + shown + "...");
	submit([x, err, more, shown] {
		struct timeval last = { 0, 0 };	// (progress said at most twice a second)
		long long total = x.size;
		const char *verb = x.kind == X_GET ? "Downloading " : "Uploading ";
		XferProgress p = [&](long long done) {
			struct timeval now;
			gettimeofday(&now, NULL);
			if ((now.tv_sec - last.tv_sec) * 1000 + (now.tv_usec - last.tv_usec) / 1000 >= 500) {
				last = now;
				string m = verb + shown + ": " + human(done);
				if (total > 0)
					m += " of " + human(total) + " (" + std::to_string(done * 100 / total) + "%)";
				post([m] { status(m); });
			}
			return !stop_now;
		};
		switch (x.kind) {
		case X_GET:
			with([&](string &e) { return rem->get(x.remote, x.local, p, e); }, *err);
			break;
		case X_PUT:
			with([&](string &e) { return rem->put(x.local, x.remote, p, e); }, *err);
			break;
		case X_RMKDIR: {
			string e2;		// (there already: fine)
			with([&](string &) { rem->mkdir(x.remote, e2); return true; }, *err);
			break;
		}
		case X_RTREE: {			// a remote folder: its files and folders queued
			vector<RFile> fs;
			if (!with([&](string &e) { return rem->list(x.remote, fs, e); }, *err))
				break;
			::mkdir(x.local.c_str(), 0755);
			for (size_t i = 0; i < fs.size(); i++) {
				Xfer y;
				y.kind = fs[i].dir ? X_RTREE : X_GET;
				y.remote = path_join(x.remote, fs[i].name);
				y.local = path_join(x.local, fs[i].name);
				y.size = fs[i].size;
				more->push_back(y);
			}
			break;
		}
		}
	}, [x, err, more, shown] {
		xfer_busy = false;
		if (!err->empty()) {
			xfer_failed++;
			log_line(shown + ": " + *err);
			if (stop_now) {
				xq.clear();
				status("Stopped.");
				log_line("Stopped.");
			}
		} else if (x.kind == X_GET || x.kind == X_PUT) {
			xfer_done++;
			log_line((x.kind == X_GET ? "Downloaded " : "Uploaded ") + shown);
		}
		for (size_t i = more->size(); i-- > 0;)	// (in order, before the rest)
			xq.push_front((*more)[i]);
		delete err;
		delete more;
		queue_next();
	});
}

// a local folder's files and folders, queued to upload into rto
static void queue_local_tree(const string &from, const string &rto)
{
	Xfer m;
	m.kind = X_RMKDIR;
	m.remote = rto;
	m.size = 0;
	xq.push_back(m);
	DIR *d = opendir(from.c_str());
	if (!d)
		return;
	vector<string> names;
	struct dirent *e;
	while ((e = readdir(d)))
		if (strcmp(e->d_name, ".") && strcmp(e->d_name, ".."))
			names.push_back(e->d_name);
	closedir(d);
	std::sort(names.begin(), names.end());
	for (size_t i = 0; i < names.size(); i++) {
		string p = path_join(from, names[i]);
		struct stat st;
		if (stat(p.c_str(), &st))
			continue;
		if (S_ISDIR(st.st_mode))
			queue_local_tree(p, path_join(rto, names[i]));
		else {
			Xfer x;
			x.kind = X_PUT;
			x.local = p;
			x.remote = path_join(rto, names[i]);
			x.size = st.st_size;
			xq.push_back(x);
		}
	}
}

static void transfer_selected(bool remote)
{
	if (!connected)
		return;
	vector<int> v = picked(remote ? rpane : lpane);
	for (size_t i = 0; i < v.size(); i++) {
		const RFile &f = remote ? rfiles[v[i]] : lfiles[v[i]];
		Xfer x;
		x.size = f.size;
		if (remote) {
			x.kind = f.dir ? X_RTREE : X_GET;
			x.remote = path_join(rdir, f.name);
			x.local = path_join(ldir, f.name);
			xq.push_back(x);
		} else if (f.dir)
			queue_local_tree(path_join(ldir, f.name), path_join(rdir, f.name));
		else {
			x.kind = X_PUT;
			x.local = path_join(ldir, f.name);
			x.remote = path_join(rdir, f.name);
			xq.push_back(x);
		}
	}
	queue_next();
}

// a folder opened (".." the one above), or a file sent across
static void open_item(bool remote, int row)
{
	if (row < 0)
		return;
	if (row == 0) {
		if (remote)
			remote_load(path_parent(rdir));
		else
			local_load(path_parent(ldir));
		return;
	}
	const vector<RFile> &fs = remote ? rfiles : lfiles;
	if (row - 1 >= (int)fs.size())
		return;
	const RFile &f = fs[row - 1];
	if (f.dir) {
		if (remote)
			remote_load(path_join(rdir, f.name));
		else
			local_load(path_join(ldir, f.name));
		return;
	}
	(remote ? rpane : lpane)->select(row);
	transfer_selected(remote);
}

// ---- making, renaming and deleting ----

static bool remote_rm(const string &path, bool dir, string &err)	// (the worker's)
{
	if (!dir)
		return rem->remove(path, err);
	vector<RFile> fs;
	if (!rem->list(path, fs, err))
		return false;
	for (size_t i = 0; i < fs.size(); i++)
		if (!remote_rm(path_join(path, fs[i].name), fs[i].dir && fs[i].link.empty(), err))
			return false;
	return rem->rmdir(path, err);
}

static void delete_items(bool remote)
{
	vector<int> v = picked(remote ? rpane : lpane);
	if (v.empty() || (remote && !connected))
		return;
	const vector<RFile> &fs = remote ? rfiles : lfiles;
	string q = v.size() == 1 ? "Delete \"" + fs[v[0]].name + "\"" : "Delete these " + std::to_string(v.size()) + " items";
	q += remote ? " from the server?" : "?";
	bool anydir = false;
	for (size_t i = 0; i < v.size(); i++)
		anydir |= fs[v[i]].dir;
	if (anydir)
		q += " Folders are deleted with all that's in them.";
	if (!getenv("NUGFTP_TEST") && !ask(q, "Cancel", "Delete"))
		return;
	if (!remote) {
		for (size_t i = 0; i < v.size(); i++)
			if (!local_rm(path_join(ldir, fs[v[i]].name)))
				alert("Couldn't delete " + fs[v[i]].name + ".");
		local_load(ldir);
		return;
	}
	vector<std::pair<string, bool> > items;
	for (size_t i = 0; i < v.size(); i++)
		items.push_back(std::make_pair(path_join(rdir, fs[v[i]].name), fs[v[i]].dir && fs[v[i]].link.empty()));
	string *err = new string;
	status("Deleting...");
	submit([items, err] {
		with([&](string &e) {
			for (size_t i = 0; i < items.size(); i++)
				if (!remote_rm(items[i].first, items[i].second, e))
					return false;
			return true;
		}, *err);
	}, [err] {
		if (!err->empty())
			failed("Couldn't delete it all", *err);
		delete err;
		remote_load(rdir);
	});
}

static bool ask_name(const string &prompt, string &v, const string &ok)
{
	if (getenv("NUGFTP_TEST")) {
		const char *n = getenv("NUGFTP_NAME");
		v = n ? n : "";
		return !v.empty();
	}
	return input(prompt, v, ok) && !v.empty();
}

static void new_folder(bool remote)
{
	if (remote && !connected)
		return;
	string name = "untitled folder";
	if (!ask_name("New folder's name:", name, "Make"))
		return;
	if (!remote) {
		if (::mkdir(path_join(ldir, name).c_str(), 0755))
			alert("Couldn't make the folder " + name + ".");
		local_load(ldir);
		return;
	}
	string path = path_join(rdir, name), *err = new string;
	submit([path, err] { with([&](string &e) { return rem->mkdir(path, e); }, *err); }, [err] {
		if (!err->empty())
			failed("Couldn't make the folder", *err);
		delete err;
		remote_load(rdir);
	});
}

static void rename_item(bool remote)
{
	vector<int> v = picked(remote ? rpane : lpane);
	if (v.size() != 1 || (remote && !connected))
		return;
	const RFile &f = remote ? rfiles[v[0]] : lfiles[v[0]];
	string n = f.name;
	if (!ask_name("Rename it to:", n, "Rename") || n == f.name)
		return;
	if (!remote) {
		if (::rename(path_join(ldir, f.name).c_str(), path_join(ldir, n).c_str()))
			alert("Couldn't rename " + f.name + ".");
		local_load(ldir);
		return;
	}
	string a = path_join(rdir, f.name), b = path_join(rdir, n), *err = new string;
	submit([a, b, err] { with([&](string &e) { return rem->rename(a, b, e); }, *err); }, [err] {
		if (!err->empty())
			failed("Couldn't rename it", *err);
		delete err;
		remote_load(rdir);
	});
}

// ---- the sites' window ----

static void site_menu_fill()
{
	vector<string> names;
	for (size_t i = 0; i < sites.size(); i++)
		names.push_back(sites[i].name);
	int v = site_ch->value;
	site_ch->set_items(names, v >= 0 && v < (int)sites.size() ? v : 0);
	buttons_update();
}

static void sites_open()
{
	int W = 470, H = 268, L = 262, R = W - 12, y = 12;
	Window *w = new Window(W, H, "Sites");
	w->modal = true;
	int cur = site_ch->value >= 0 ? site_ch->value : sites.empty() ? -1 : 0;
	List *sl = new List(w, 12, 12, 150, H - 60);
	sl->count = [] { return (int)sites.size(); };
	sl->cell = [](int r, int) { return sites[r].name; };
	Button *nb = new Button(w, 12, H - 36, 70, 20, "New Site");
	Button *db = new Button(w, 92, H - 36, 70, 20, "Delete");
	auto lab = [&](int yy, const char *t) { new Label(w, 166, yy, L - 170, 20, t, 1); };
	lab(y, "Name:");
	Field *fn = new Field(w, L, y, R - L, 20); y += 24;
	lab(y, "Protocol:");
	Popup *fp = new Popup(w, L, y, R - L, 20); y += 24;
	fp->set_items({ PROTO_NAMES[0], PROTO_NAMES[1], PROTO_NAMES[2], PROTO_NAMES[3] }, P_SFTP);
	lab(y, "Server:");
	Field *fh = new Field(w, L, y, R - L, 20); y += 24;
	lab(y, "Port:");
	Field *fo = new Field(w, L, y, 60, 20, 6); y += 24;
	lab(y, "User name:");
	Field *fu = new Field(w, L, y, R - L, 20); y += 24;
	lab(y, "Password:");
	Field *fw = new Field(w, L, y, R - L, 20); y += 24;
	fw->secret = true;
	lab(y, "Server folder:");
	Field *fr = new Field(w, L, y, R - L, 20); y += 24;
	lab(y, "Local folder:");
	Field *fl = new Field(w, L, y, R - L, 20); y += 24;
	Check *fv = new Check(w, L - 4, y, R - L, 20, "Check the certificate");
	Button *conn = new Button(w, W - 16 - 80, H - 14 - 24, 80, 20, "Connect", true);
	Button *cl = new Button(w, conn->r.x - 16 - 66, H - 14 - 24, 66, 20, "Close");
	w->cancel = cl;
	std::function<void()> store = [=, &cur] {
		if (cur < 0 || cur >= (int)sites.size())
			return;
		Site &s = sites[cur];
		s.name = fn->value().empty() ? fh->value() : fn->value();
		s.proto = fp->value < 0 ? P_SFTP : fp->value;
		s.host = fh->value();
		s.port = atoi(fo->value().c_str());
		s.user = fu->value();
		s.pass = fw->value();
		s.rdir = fr->value();
		s.ldir = fl->value();
		s.verify = fv->on;
	};
	std::function<void()> show = [=, &cur] {
		bool on = cur >= 0 && cur < (int)sites.size();
		Site s = on ? sites[cur] : Site();
		Widget *ws[] = { fn, fp, fh, fo, fu, fw, fr, fl, fv, conn, db };
		for (unsigned k = 0; k < sizeof ws / sizeof ws[0]; k++)
			ws[k]->enable(on);
		fn->set(s.name);
		fp->set(s.proto);
		fh->set(s.host);
		fo->set(s.port ? std::to_string(s.port) : "");
		fu->set(s.user);
		fw->set(s.pass);
		fr->set(s.rdir);
		fl->set(s.ldir);
		fv->set(s.verify);
		fv->enable(on && (s.proto == P_FTPS || s.proto == P_FTPS_IMPLICIT));
		sl->changed();
		if (on)
			sl->select(cur);
	};
	fp->on_change = [=] { fv->enable(fp->value == P_FTPS || fp->value == P_FTPS_IMPLICIT); };
	fn->on_change = [=, &cur] { if (cur >= 0) { sites[cur].name = fn->value(); sl->changed_row(cur); } };
	sl->on_select = [=, &cur] {
		if (sl->cur == cur || sl->cur < 0)
			return;
		store();
		cur = sl->cur;
		show();
	};
	nb->on_click = [=, &cur] {
		store();
		Site s;
		s.name = "New site";
		sites.push_back(s);
		cur = sites.size() - 1;
		show();
		w->set_focus(fn);
		fn->select_all();
	};
	db->on_click = [=, &cur] {
		if (cur < 0 || !ask("Delete the site \"" + sites[cur].name + "\"?", "Cancel", "Delete"))
			return;
		sites.erase(sites.begin() + cur);
		cur = sites.empty() ? -1 : 0;
		show();
	};
	int result = -1;
	conn->on_click = [&] { result = 1; };
	cl->on_click = [&] { result = 0; };
	w->on_close = [&] { result = 0; return true; };
	show();
	if (sites.empty())
		nb->on_click();
	else
		w->set_focus(fh);
	App::get().run_until([&] { return result >= 0 || w->closed; });
	store();
	if (!sites_save())
		alert("Couldn't save the sites in " + prefs_path() + ".");
	int chosen = cur;
	w->close();
	delete w;
	site_menu_fill();
	if (result == 1 && chosen >= 0 && chosen < (int)sites.size()) {
		site_ch->set(chosen);
		connect_to(sites[chosen]);
	}
}

// ---- a test's steps (NUGFTP_TEST="connect;rcd x;up f;..."), each when idle ----

static vector<string> steps;
static void step_next()
{
	if (pending || xfer_busy || !xq.empty() || steps.empty()) {
		if (!steps.empty())
			App::get().after(1000, step_next);
		return;
	}
	string st = steps.front(), arg;
	steps.erase(steps.begin());
	size_t sp = st.find(' ');
	if (sp != string::npos) {
		arg = st.substr(sp + 1);
		st = st.substr(0, sp);
	}
	fprintf(stderr, "step: %s %s (status: %s)\n", st.c_str(), arg.c_str(), statusbar->t.c_str());
	auto pick = [](List *p, const vector<RFile> &fs, const string &n) {
		for (size_t i = 0; i < fs.size(); i++)
			if (fs[i].name == n)
				p->select(i + 1);
	};
	if (st == "sites") sites_open();
	else if (st == "connect") { if (!sites.empty()) connect_to(sites[site_ch->value < 0 ? 0 : site_ch->value]); }
	else if (st == "lcd") local_load(arg);
	else if (st == "rcd") remote_load(arg);
	else if (st == "up") { pick(lpane, lfiles, arg); transfer_selected(false); }
	else if (st == "down") { pick(rpane, rfiles, arg); transfer_selected(true); }
	else if (st == "rmkdir") { setenv("NUGFTP_NAME", arg.c_str(), 1); new_folder(true); }
	else if (st == "rdel") { pick(rpane, rfiles, arg); delete_items(true); }
	else if (st == "rren") {
		size_t s2 = arg.find(' ');
		pick(rpane, rfiles, arg.substr(0, s2));
		setenv("NUGFTP_NAME", arg.substr(s2 + 1).c_str(), 1);
		rename_item(true);
	} else if (st == "list") {
		for (size_t i = 0; i < rfiles.size(); i++)
			fprintf(stderr, "  R %s %s %lld\n", rfiles[i].dir ? "dir " : "file", rfiles[i].name.c_str(), rfiles[i].size);
		for (size_t i = 0; i < lfiles.size(); i++)
			fprintf(stderr, "  L %s %s %lld\n", lfiles[i].dir ? "dir " : "file", lfiles[i].name.c_str(), lfiles[i].size);
	} else if (st == "quit") {
		for (size_t i = 0; i < logs.size(); i++)
			fprintf(stderr, "log: %s\n", logs[i].c_str());
		exit(0);
	}
	App::get().after(1000, step_next);
}

int main()
{
	signal(SIGPIPE, SIG_IGN);
	App &app = App::get();
	if (!app.init("NugFTP"))
		return 1;
	if (pipe(wake) < 0)
		return 1;
	fcntl(wake[0], F_SETFL, O_NONBLOCK);
	pthread_t th;
	pthread_attr_t at;
	pthread_attr_init(&at);
	pthread_attr_setstacksize(&at, 1024 * 1024);
	pthread_create(&th, &at, worker, NULL);
	app.watch(wake[0], wake_cb);
	nug_about(ABOUT);
	nug_help("NugFTP", HELP);
	sites_load();

	// (smaller than the screen, the desktop centering it: 334 high with its
	// title and size box didn't fit the 322 under the menu bar)
	int W = 480, H = 256, half = (W - 4) / 2;
	win = new Window(W, H, "NugFTP", NUG_GROW);
	nug_min_size(win->id, 420, 240);
	win->on_close = [] {
		if ((xfer_busy || !xq.empty()) && !getenv("NUGFTP_TEST") &&
		    !ask("Files are still being sent. Quit anyway?", "Cancel", "Quit"))
			return false;
		exit(0);
		return true;
	};
	site_ch = new Popup(win, 4, 4, 180, 20);
	int x = 4 + 180 + 8;
	b_connect = new Button(win, x, 4, Button::width_for("Connect"), 20, "Connect");
	x += b_connect->r.w + 6;
	b_disconnect = new Button(win, x, 4, Button::width_for("Disconnect"), 20, "Disconnect");
	x += b_disconnect->r.w + 6;
	Button *bs = new Button(win, x, 4, Button::width_for("Sites..."), 20, "Sites...");
	b_connect->on_click = [] {
		if (site_ch->value >= 0 && site_ch->value < (int)sites.size())
			connect_to(sites[site_ch->value]);
		else
			sites_open();
	};
	b_disconnect->on_click = [] { if (connected) disconnect(); };
	bs->on_click = sites_open;

	lpath = new Field(win, 0, 30, half, 20, 1024);
	rpath = new Field(win, W - half, 30, half, 20, 1024);
	lpath->on_enter = [] { local_load(lpath->value()); };
	rpath->on_enter = [] { if (connected) remote_load(rpath->value()); };
	lpath->anchor = A_LEFT | A_TOP;
	rpath->anchor = A_LEFT | A_TOP;
	int ly = 54, lh = 104;
	lpane = make_pane(0, ly, half, lh, false);
	rpane = make_pane(W - half, ly, half, lh, true);
	int by = ly + lh + 4;
	b_up = new Button(win, 0, by, Button::width_for("Upload"), 20, "Upload");
	b_ldel = new Button(win, b_up->r.x1() + 6, by, Button::width_for("Delete"), 20, "Delete");
	b_lnew = new Button(win, b_ldel->r.x1() + 6, by, Button::width_for("New Folder"), 20, "New Folder");
	b_down = new Button(win, W - half, by, Button::width_for("Download"), 20, "Download");
	b_rdel = new Button(win, b_down->r.x1() + 6, by, Button::width_for("Delete"), 20, "Delete");
	b_rnew = new Button(win, b_rdel->r.x1() + 6, by, Button::width_for("New Folder"), 20, "New Folder");
	b_up->on_click = [] { transfer_selected(false); };
	b_down->on_click = [] { transfer_selected(true); };
	b_ldel->on_click = [] { delete_items(false); };
	b_rdel->on_click = [] { delete_items(true); };
	b_lnew->on_click = [] { new_folder(false); };
	b_rnew->on_click = [] { new_folder(true); };
	int gy = by + 26, sh = 18;
	logl = new List(win, 0, gy, W, H - gy - sh - 2);
	logl->count = [] { return (int)logs.size(); };
	logl->cell = [](int r, int) { return logs[r]; };
	logl->on_select = [] { logl->sel.assign(logl->sel.size(), 0); };
	statusbar = new Label(win, 4, H - sh, W - 8, sh, "");
	// (on a resize: the two sides share the width, the lists the height)
	lpane->anchor = A_TOP | A_BOTTOM | A_LEFT;
	rpane->anchor = A_TOP | A_BOTTOM | A_LEFT;
	logl->anchor = A_LEFT | A_RIGHT | A_BOTTOM;
	statusbar->anchor = A_LEFT | A_RIGHT | A_BOTTOM;
	Widget *bottoms[] = { b_up, b_ldel, b_lnew, b_down, b_rdel, b_rnew };
	for (Widget *b : bottoms)
		b->anchor = A_LEFT | A_BOTTOM;
	win->on_size = [](int nw, int nh) {
		int hf = (nw - 4) / 2, gy2 = nh - 18 - 2 - (logl->r.h);
		lpath->r = Rect(0, 30, hf, 20);
		rpath->r = Rect(nw - hf, 30, hf, 20);
		lpane->r = Rect(0, 54, hf, gy2 - 30 - 54);
		rpane->r = Rect(nw - hf, 54, hf, gy2 - 30 - 54);
		lpane->cols[0].w = rpane->cols[0].w = hf - 16 - 76;
		lpane->moved();
		rpane->moved();
		int by2 = lpane->r.y1() + 4;
		Widget *lb[] = { b_up, b_ldel, b_lnew }, *rb[] = { b_down, b_rdel, b_rnew };
		int lx = 0, rx = nw - hf;
		for (int k = 0; k < 3; k++) {
			lb[k]->r = Rect(lx, by2, lb[k]->r.w, 20);
			rb[k]->r = Rect(rx, by2, rb[k]->r.w, 20);
			lx = lb[k]->r.x1() + 6;
			rx = rb[k]->r.x1() + 6;
		}
	};

	int mf = NUG_FILE;
	app.item(mf, "Sites...", 'K', sites_open);
	m_connect = app.item(mf, "Connect", 0, [] { b_connect->on_click(); });
	m_disconnect = app.item(mf, "Disconnect", 0, [] { if (connected) disconnect(); });
	int ml = app.menu("Local");
	m_upload = app.item(ml, "Upload", 'U', [] { transfer_selected(false); });
	app.item(ml, "-", 0, NULL);
	m_lnew = app.item(ml, "New Folder...", 0, [] { new_folder(false); });
	m_lren = app.item(ml, "Rename...", 0, [] { rename_item(false); });
	m_ldel = app.item(ml, "Delete...", 0, [] { delete_items(false); });
	app.item(ml, "-", 0, NULL);
	app.item(ml, "Refresh", 0, [] { local_load(ldir); });
	int mr = app.menu("Server");
	m_download = app.item(mr, "Download", 'D', [] { transfer_selected(true); });
	app.item(mr, "-", 0, NULL);
	m_rnew = app.item(mr, "New Folder...", 0, [] { new_folder(true); });
	m_rren = app.item(mr, "Rename...", 0, [] { rename_item(true); });
	m_rdel = app.item(mr, "Delete...", 0, [] { delete_items(true); });
	app.item(mr, "-", 0, NULL);
	m_rrefresh = app.item(mr, "Refresh", 'R', [] { if (connected) remote_load(rdir); });
	int mt = app.menu("Transfer");
	m_stop = app.item(mt, "Stop", '.', [] { stop_now = true; xq.clear(); });
	app.on_menus = menus_now;
	app.on_quit = [] { if (win->on_close()) App::get().quit(); };
	win->on_key = [](const KeyEv &k) {
		if (k.key == K_CMD && k.c == '.') {
			stop_now = true;
			xq.clear();
			return true;
		}
		return false;
	};

	site_menu_fill();
	struct stat st;
	local_load(stat("/hd", &st) == 0 && S_ISDIR(st.st_mode) ? "/hd" : getenv("HOME") ? getenv("HOME") : "/");
	status(sites.empty() ? "Add a server: Sites..." : "Not connected.");
	log_line("NugFTP " VERSION);
	lpane->take_focus();
	if (const char *t = getenv("NUGFTP_TEST")) {
		string all = t;
		size_t i = 0;
		while (i <= all.size()) {
			size_t e = all.find(';', i);
			if (e == string::npos)
				e = all.size();
			if (e > i)
				steps.push_back(all.substr(i, e - i));
			i = e + 1;
		}
		app.after(2000, step_next);
	}
	app.run();
	return 0;
}
