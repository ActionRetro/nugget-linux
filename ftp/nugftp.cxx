// NugFTP: files to and from servers, for Nugget Linux on the 68030 Macs, as
// FileZilla does -- FTP, FTPS (explicit, AUTH TLS; or implicit) and SFTP;
// this computer's files on the left, the server's on the right; transfers
// queued, folders and all; a log; sites kept (File > Sites...).
//
// FLTK on the desktop's SDK (dillo/fltk-nug), in the desktop's look
// (FL/Nug_Look.H). The server's talked to by one worker thread (as
// NugMail's: a job's work there, then what's done with it here) -- a key
// exchange's arithmetic takes seconds on a 16 MHz 68030, and the window
// answers meanwhile.
//
// Keys: W and S (or the arrows) up and down a list, A to the folder above,
// D or Return to open a folder (or send a file across), Delete, and Tab
// from one side to the other. Sites are kept in /hd/NugPrefs/NugFTP (or
// ~/.nugftp), readable by root alone; SFTP's known host keys beside them.
#include <FL/Fl.H>
#include <FL/Fl_Window.H>
#include <FL/Fl_Double_Window.H>
#include <FL/Fl_Box.H>
#include <FL/Fl_Input.H>
#include <FL/Fl_Int_Input.H>
#include <FL/Fl_Secret_Input.H>
#include <FL/Fl_Multi_Browser.H>
#include <FL/Fl_Hold_Browser.H>
#include <FL/Fl_Sys_Menu_Bar.H>
#include <FL/fl_draw.H>
#include <FL/Nug_Look.H>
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

using std::string;
using std::vector;

#define VERSION "1.0"

extern "C" const char *nugfltk_about(void)
{
	return "NugFTP " VERSION "\n"
	       "Files to and from servers: FTP, FTPS and\n"
	       "SFTP, this computer's on the left, the\n"
	       "server's on the right; folders and all.\n"
	       "\n"
	       "SSH by libssh2, TLS by Mbed TLS (its curves\n"
	       "and RSA in 68030 code of our own); the\n"
	       "window by FLTK.";
}

// ---- the worker: one thread for the server ----

struct Job {
	std::function<void()> work, done;
};

static pthread_mutex_t mu = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t cv = PTHREAD_COND_INITIALIZER;
static std::deque<Job *> todo, finished;
static int wake[2];
static int pending;		// (jobs given, not yet done: the window's thread's)
static volatile bool stop_now;	// (Transfer > Stop: the transfer's progress says false)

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

static void busy_show();

static void submit(std::function<void()> work, std::function<void()> done)
{
	Job *j = new Job;
	j->work = work;
	j->done = done;
	pending++;
	busy_show();
	pthread_mutex_lock(&mu);
	todo.push_back(j);
	pthread_cond_signal(&cv);
	pthread_mutex_unlock(&mu);
}

static void wake_cb(int fd, void *)
{
	char b[64];
	(void)!read(fd, b, sizeof b);
	for (;;) {
		pthread_mutex_lock(&mu);
		if (finished.empty()) {
			pthread_mutex_unlock(&mu);
			break;
		}
		Job *j = finished.front();
		finished.pop_front();
		pthread_mutex_unlock(&mu);
		if (j->work) {
			pending--;
			busy_show();
		}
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

static string b64_enc(const string &s)
{
	static const char *t = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
	string o;
	for (size_t i = 0; i < s.size(); i += 3) {
		unsigned v = (unsigned char)s[i] << 16 | (i + 1 < s.size() ? (unsigned char)s[i + 1] << 8 : 0) |
			     (i + 2 < s.size() ? (unsigned char)s[i + 2] : 0);
		o += t[v >> 18 & 63];
		o += t[v >> 12 & 63];
		o += i + 1 < s.size() ? t[v >> 6 & 63] : '=';
		o += i + 2 < s.size() ? t[v & 63] : '=';
	}
	return o;
}

static string b64_dec(const string &s)
{
	string o;
	unsigned v = 0;
	int n = 0;
	for (size_t i = 0; i < s.size(); i++) {
		const char *t = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
		const char *p = strchr(t, s[i]);
		if (!p || !s[i])
			continue;
		v = v << 6 | (p - t);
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

static Fl_Double_Window *win;
static Fl_Sys_Menu_Bar *bar;
static Nug_Choice *site_ch;
static Nug_Button *b_connect, *b_disconnect, *b_up, *b_down, *b_ldel, *b_rdel, *b_lnew, *b_rnew;
static Fl_Input *lpath, *rpath;
static class Pane *lpane, *rpane;
static Fl_Browser *logb;
static Fl_Box *statusbar;

static Remote *rem;		// (the worker's)
static Site site;		// (the one connected, or being: the worker's copy made at each job)
static bool connected;
static string ldir, rdir;
static vector<RFile> lfiles, rfiles;

static void status(const string &s)
{
	static string keep;
	keep = s;
	statusbar->copy_label(keep.c_str());
}

static void log_line(const string &s)
{
	string l = "@." + s;		// (no @-formatting of what servers say)
	logb->add(l.c_str());
	while (logb->size() > 300)
		logb->remove(1);
	logb->bottomline(logb->size());
}

static void busy_show()
{
	if (pending)
		fl_cursor(FL_CURSOR_WAIT);
	else
		fl_cursor(FL_CURSOR_DEFAULT);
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
static void open_item(bool remote);
static void delete_items(bool remote);
static void new_folder(bool remote);
static void rename_item(bool remote);
static void transfer_selected(bool remote);

// a side's list: W and S (and the arrows) up and down, A to the folder above,
// D and Return to open (or send across), Delete, Tab to the other side
class Pane : public Fl_Multi_Browser {
public:
	bool remote;
	Pane(int x, int y, int w, int h, bool r) : Fl_Multi_Browser(x, y, w, h), remote(r) {}
	int handle(int e) override {
		if (e == FL_KEYBOARD && !(Fl::event_state() & (FL_CTRL | FL_META | FL_ALT))) {
			int k = Fl::event_key(), v = value();
			if (k == 'w' || k == 's') {
				int n = k == 'w' ? (v > 1 ? v - 1 : 1) : (v < size() ? v + 1 : size());
				if (n >= 1) {
					deselect();
					select(n);
					value(n);
					if (n < topline())
						topline(n);
					else if (!displayed(n))
						bottomline(n);
					buttons_update();
				}
				return 1;
			}
			if (k == 'a') {
				string d = remote ? rdir : ldir;
				if (remote)
					remote_load(path_parent(d));
				else
					local_load(path_parent(d));
				return 1;
			}
			if (k == 'd' || k == FL_Enter || k == FL_KP_Enter) {
				open_item(remote);
				return 1;
			}
			if (k == FL_Delete || k == FL_BackSpace) {
				delete_items(remote);
				return 1;
			}
			if (k == FL_Tab) {
				(remote ? (Pane *)lpane : (Pane *)rpane)->take_focus();
				return 1;
			}
		}
		int r = Fl_Multi_Browser::handle(e);
		if (e == FL_PUSH && Fl::event_clicks() && Fl::event_button() == FL_LEFT_MOUSE) {
			Fl::event_clicks(0);
			open_item(remote);
		}
		if (e == FL_PUSH || e == FL_RELEASE || e == FL_KEYBOARD)
			buttons_update();
		return r;
	}
};

// a list filled: ".." first, then the folders, then the files, by name
static void pane_fill(Pane *p, vector<RFile> &fs)
{
	std::sort(fs.begin(), fs.end(), [](const RFile &a, const RFile &b) {
		if (a.dir != b.dir)
			return a.dir;
		return strcasecmp(a.name.c_str(), b.name.c_str()) < 0;
	});
	p->clear();
	p->add("@b..");
	for (size_t i = 0; i < fs.size(); i++) {
		string l = (fs[i].dir ? "@b@." : "@.") + fs[i].name + "\t@r@." + (fs[i].dir ? "--" : human(fs[i].size));
		p->add(l.c_str());
	}
	p->topline(1);
}

// what's picked in a list: indexes into its files (".." not one)
static vector<int> picked(Pane *p)
{
	vector<int> v;
	for (int i = 2; i <= p->size(); i++)
		if (p->selected(i))
			v.push_back(i - 2);
	return v;
}

static void buttons_update()
{
	bool l = !picked(lpane).empty(), r = !picked(rpane).empty();
	if (l && connected) b_up->activate(); else b_up->deactivate();
	if (r && connected) b_down->activate(); else b_down->deactivate();
	if (l) b_ldel->activate(); else b_ldel->deactivate();
	if (r && connected) b_rdel->activate(); else b_rdel->deactivate();
	if (connected) { b_rnew->activate(); b_disconnect->activate(); }
	else { b_rnew->deactivate(); b_disconnect->deactivate(); }
	if (sites.empty()) b_connect->deactivate(); else b_connect->activate();
}

// ---- this computer's side ----

static void local_load(const string &dir)
{
	DIR *d = opendir(dir.c_str());
	if (!d) {
		nug_alert("Couldn't open %s.", dir.c_str());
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
	ldir = dir;
	lpath->value(ldir.c_str());
	pane_fill(lpane, lfiles);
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

static string worker_err;	// (the worker's: a job's error)

// the worker's: connected (again, if it was lost); false and err if not
static bool ensure(string &err)
{
	if (rem && rem->alive())
		return true;
	if (!rem) {
		rem = site.proto == P_SFTP ? sftp_remote() : ftp_remote();
		rem->log = [](const string &s) { string c = s; post([c] { log_line(c); }); };
	}
	post([] { status("Connecting to " + site.host + "..."); });
	return rem->open(site, err);
}

// the worker's: f done, connected first; once more if the connection was
// lost meanwhile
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
	nug_alert("%s\n%s", what.c_str(), why.c_str());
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
			       rdir = d;
			       rpath->value(rdir.c_str());
			       pane_fill(rpane, rfiles);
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
		rpane->clear();
		rfiles.clear();
		rpath->value("");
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
	site = copy;		// (the worker's next jobs see it: after the disconnect)
	status("Connecting to " + s.host + "...");
	log_line("Connecting to " + s.host + " (" + PROTO_NAMES[s.proto] + ")");
	submit([err, home] {
		if (!ensure(*err))
			return;
		if (!site.rdir.empty())
			*home = site.rdir;
		else if (!rem->home(*home, *err))
			return;
	}, [copy, err, home] {
		if (!err->empty()) {
			string e = *err;
			bool unknown = !e.compare(0, strlen(UNKNOWN_KEY), UNKNOWN_KEY);
			bool changed = !e.compare(0, strlen(CHANGED_KEY), CHANGED_KEY);
			delete err;
			delete home;
			if (unknown) {
				string q = "This server's key isn't known yet:\n" + key_seen +
					   "\nIf it's the key you expect, connect and remember it.";
				if (getenv("NUGFTP_TEST") || nug_ask(q.c_str(), "Cancel", "Connect")) {
					char p[8];
					snprintf(p, sizeof p, "%d", copy.port_or_default());
					known_add(copy.host + ":" + p, key_seen);
					connect_to(copy);
				} else
					status("Not connected.");
				return;
			}
			if (changed) {
				failed("Not connected", e + ". Someone may be pretending to be the server. "
							"If you know the key changed, delete its line from the "
							"known hosts (NugPrefs/NugFTP.hosts).");
				return;
			}
			failed("Couldn't connect to " + copy.host, e);
			return;
		}
		connected = true;
		log_line("Connected.");
		string h = *home;
		delete err;
		delete home;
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
static std::deque<Xfer> queue;
static bool xfer_busy;
static int xfer_done, xfer_failed;

static void queue_next();

static void queue_add(const Xfer &x, bool front = false)
{
	if (front)
		queue.push_front(x);
	else
		queue.push_back(x);
}

// the queue's end: both sides listed again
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
	if (queue.empty()) {
		queue_finished();
		return;
	}
	Xfer x = queue.front();
	queue.pop_front();
	xfer_busy = true;
	stop_now = false;
	string *err = new string;
	vector<Xfer> *more = new vector<Xfer>;
	string name = x.kind == X_PUT ? x.local : x.remote;
	size_t s = name.find_last_of('/');
	string shown = s == string::npos ? name : name.substr(s + 1);
	if (x.kind == X_GET || x.kind == X_PUT)
		status((x.kind == X_GET ? "Downloading " : "Uploading ") + shown + "...");
	submit([x, err, more, shown] {
		// (progress said at most every half second)
		struct timeval last = {0, 0};
		long long total = x.size;
		const char *verb = x.kind == X_GET ? "Downloading " : "Uploading ";
		Progress p = [&](long long done) {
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
			string e2;
			// (there already: fine; else the error's the next upload's)
			with([&](string &e) { rem->mkdir(x.remote, e2); return true; }, *err);
			break;
		}
		case X_RTREE: {		// a remote folder: its files and folders, queued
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
				queue.clear();
				status("Stopped.");
				log_line("Stopped.");
			}
		} else if (x.kind == X_GET || x.kind == X_PUT) {
			xfer_done++;
			log_line((x.kind == X_GET ? "Downloaded " : "Uploaded ") + shown);
		}
		for (size_t i = more->size(); i-- > 0;)	// (in order, before the rest)
			queue_add((*more)[i], true);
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
	queue_add(m);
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
			queue_add(x);
		}
	}
}

// what's picked on one side, sent to the other's folder
static void transfer_selected(bool remote)
{
	if (!connected)
		return;
	vector<int> v = picked(remote ? rpane : lpane);
	for (size_t i = 0; i < v.size(); i++) {
		const RFile &f = remote ? rfiles[v[i]] : lfiles[v[i]];
		if (remote) {
			Xfer x;
			x.kind = f.dir ? X_RTREE : X_GET;
			x.remote = path_join(rdir, f.name);
			x.local = path_join(ldir, f.name);
			x.size = f.size;
			queue_add(x);
		} else if (f.dir)
			queue_local_tree(path_join(ldir, f.name), path_join(rdir, f.name));
		else {
			Xfer x;
			x.kind = X_PUT;
			x.local = path_join(ldir, f.name);
			x.remote = path_join(rdir, f.name);
			x.size = f.size;
			queue_add(x);
		}
	}
	queue_next();
}

// a folder opened (".." the one above), or a file sent across
static void open_item(bool remote)
{
	Pane *p = remote ? rpane : lpane;
	int v = p->value();
	if (v < 1)
		return;
	if (v == 1) {
		if (remote)
			remote_load(path_parent(rdir));
		else
			local_load(path_parent(ldir));
		return;
	}
	const vector<RFile> &fs = remote ? rfiles : lfiles;
	if (v - 2 >= (int)fs.size())
		return;
	const RFile &f = fs[v - 2];
	if (f.dir) {
		if (remote)
			remote_load(path_join(rdir, f.name));
		else
			local_load(path_join(ldir, f.name));
		return;
	}
	p->deselect();
	p->select(v);
	transfer_selected(remote);
}

// ---- making, renaming and deleting ----

// the worker's: a remote file or folder deleted, all in it first
static bool remote_rm(const string &path, bool dir, string &err)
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
	Pane *p = remote ? rpane : lpane;
	vector<int> v = picked(p);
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
	if (!getenv("NUGFTP_TEST") && !nug_ask(q.c_str(), "Cancel", "Delete"))
		return;
	if (!remote) {
		for (size_t i = 0; i < v.size(); i++)
			if (!local_rm(path_join(ldir, fs[v[i]].name)))
				nug_alert("Couldn't delete %s.", fs[v[i]].name.c_str());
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

static void new_folder(bool remote)
{
	if (remote && !connected)
		return;
	const char *n = getenv("NUGFTP_TEST") ? getenv("NUGFTP_NAME") : nug_input("New folder's name:", "untitled folder", "Make");
	if (!n || !*n)
		return;
	string name = n;
	if (!remote) {
		if (::mkdir(path_join(ldir, name).c_str(), 0755))
			nug_alert("Couldn't make the folder %s.", name.c_str());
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
	Pane *p = remote ? rpane : lpane;
	vector<int> v = picked(p);
	if (v.size() != 1 || (remote && !connected))
		return;
	const RFile &f = remote ? rfiles[v[0]] : lfiles[v[0]];
	const char *n = getenv("NUGFTP_TEST") ? getenv("NUGFTP_NAME") : nug_input("Rename it to:", f.name.c_str(), "Rename");
	if (!n || !*n || f.name == n)
		return;
	if (!remote) {
		if (::rename(path_join(ldir, f.name).c_str(), path_join(ldir, n).c_str()))
			nug_alert("Couldn't rename %s.", f.name.c_str());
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

static Fl_Window *sm_w;
static Fl_Hold_Browser *sm_list;
static Fl_Input *sm_name, *sm_host, *sm_user, *sm_rdir, *sm_ldir;
static Fl_Int_Input *sm_port;
static Fl_Secret_Input *sm_pass;
static Nug_Choice *sm_proto;
static Nug_Check *sm_verify;
static Nug_Button *sm_del, *sm_conn;
static int sm_cur = -1;
static bool sm_connect;

static void sm_store()		// (the fields into the site shown)
{
	if (sm_cur < 0 || sm_cur >= (int)sites.size())
		return;
	Site &s = sites[sm_cur];
	s.name = sm_name->value();
	if (s.name.empty())
		s.name = sm_host->value();
	s.proto = sm_proto->value() < 0 ? P_SFTP : sm_proto->value();
	s.host = sm_host->value();
	s.port = atoi(sm_port->value());
	s.user = sm_user->value();
	s.pass = sm_pass->value();
	s.rdir = sm_rdir->value();
	s.ldir = sm_ldir->value();
	s.verify = sm_verify->value() != 0;
}

static void sm_show(int i)
{
	sm_cur = i;
	Fl_Widget *ws[] = { sm_name, sm_proto, sm_host, sm_port, sm_user, sm_pass, sm_rdir, sm_ldir, sm_verify, sm_conn, sm_del };
	bool on = i >= 0 && i < (int)sites.size();
	for (unsigned k = 0; k < sizeof ws / sizeof ws[0]; k++)
		if (on)
			ws[k]->activate();
		else
			ws[k]->deactivate();
	Site s = on ? sites[i] : Site();
	sm_name->value(s.name.c_str());
	sm_proto->value(s.proto);
	sm_host->value(s.host.c_str());
	char b[12];
	snprintf(b, sizeof b, "%d", s.port);
	sm_port->value(s.port ? b : "");
	sm_user->value(s.user.c_str());
	sm_pass->value(s.pass.c_str());
	sm_rdir->value(s.rdir.c_str());
	sm_ldir->value(s.ldir.c_str());
	sm_verify->value(s.verify);
	if (s.proto == P_FTPS || s.proto == P_FTPS_IMPLICIT) {
		if (on)
			sm_verify->activate();
	} else
		sm_verify->deactivate();
}

static void sm_fill()
{
	sm_list->clear();
	for (size_t i = 0; i < sites.size(); i++) {
		string l = "@." + sites[i].name;
		sm_list->add(l.c_str());
	}
	if (sm_cur >= 0 && sm_cur < (int)sites.size())
		sm_list->value(sm_cur + 1);
}

static void site_menu_fill()
{
	int v = site_ch->value();
	site_ch->clear();
	for (size_t i = 0; i < sites.size(); i++) {
		string l = sites[i].name;
		for (size_t k = 0; k < l.size(); k++)	// (no submenus of a '/')
			if (l[k] == '/' || l[k] == '&' || l[k] == '_' || l[k] == '|')
				l.insert(k++, "\\");
		site_ch->add(l.c_str());
	}
	site_ch->value(v >= 0 && v < (int)sites.size() ? v : sites.empty() ? -1 : 0);
	buttons_update();
}

static void sm_sel_cb(Fl_Widget *, void *)
{
	sm_store();
	sm_fill();
	sm_show(sm_list->value() - 1);
}

static void sm_new_cb(Fl_Widget *, void *)
{
	sm_store();
	Site s;
	s.name = "New site";
	sites.push_back(s);
	sm_cur = sites.size() - 1;
	sm_fill();
	sm_show(sm_cur);
	sm_name->take_focus();
}

static void sm_del_cb(Fl_Widget *, void *)
{
	if (sm_cur < 0 || sm_cur >= (int)sites.size())
		return;
	string q = "Delete the site \"" + sites[sm_cur].name + "\"?";
	if (!nug_ask(q.c_str(), "Cancel", "Delete"))
		return;
	sites.erase(sites.begin() + sm_cur);
	sm_cur = sites.empty() ? -1 : 0;
	sm_fill();
	sm_show(sm_cur);
}

static void sm_proto_cb(Fl_Widget *, void *)
{
	int p = sm_proto->value();
	if (p == P_FTPS || p == P_FTPS_IMPLICIT)
		sm_verify->activate();
	else
		sm_verify->deactivate();
}

static void sm_close(bool connect)
{
	sm_store();
	if (!sites_save())
		nug_alert("Couldn't save the sites in %s.", prefs_path().c_str());
	sm_connect = connect;
	int cur = sm_cur;
	sm_w->hide();
	site_menu_fill();
	if (connect && cur >= 0 && cur < (int)sites.size()) {
		site_ch->value(cur);
		connect_to(sites[cur]);
	}
}

static void sites_open()
{
	if (!sm_w) {
		int W = 470, H = 268, L = 262, R = W - 12, y = 12;
		sm_w = new Fl_Window(W, H, "Sites");
		sm_list = new Fl_Hold_Browser(12, 12, 150, H - 60);
		sm_list->box(NUG_FRAME_BOX);
		sm_list->callback(sm_sel_cb);
		Nug_Button *nb = new Nug_Button(12, H - 40, 70, 20, "New Site");
		nb->callback(sm_new_cb);
		sm_del = new Nug_Button(92, H - 40, 70, 20, "Delete");
		sm_del->callback(sm_del_cb);
		sm_name = new Fl_Input(L, y, R - L, 20, "Name:"); y += 24;
		sm_proto = new Nug_Choice(L, y, R - L, 20, "Protocol:"); y += 24;
		for (int i = 0; i < P_N; i++)
			sm_proto->add(PROTO_NAMES[i]);
		sm_proto->callback(sm_proto_cb);
		sm_host = new Fl_Input(L, y, R - L, 20, "Server:"); y += 24;
		sm_port = new Fl_Int_Input(L, y, 60, 20, "Port:"); y += 24;
		sm_port->tooltip("Empty: the protocol's own (21, 990 or 22)");
		sm_user = new Fl_Input(L, y, R - L, 20, "User name:"); y += 24;
		sm_pass = new Fl_Secret_Input(L, y, R - L, 20, "Password:"); y += 24;
		sm_rdir = new Fl_Input(L, y, R - L, 20, "Server folder:"); y += 24;
		sm_ldir = new Fl_Input(L, y, R - L, 20, "Local folder:"); y += 24;
		sm_verify = new Nug_Check(L - 4, y, R - L, 20, "Check the certificate");
		Fl_Input *fs[] = { sm_name, sm_host, sm_port, sm_user, sm_pass, sm_rdir, sm_ldir };
		for (unsigned i = 0; i < sizeof fs / sizeof fs[0]; i++)
			fs[i]->box(NUG_FRAME_BOX);
		sm_conn = new Nug_Button(W - 12 - 84, H - 12 - 28, 84, 28, "Connect", true);
		sm_conn->callback([](Fl_Widget *, void *) { sm_close(true); });
		Nug_Button *cl = new Nug_Button(W - 12 - 84 - 12 - 66, H - 12 - 24, 66, 20, "Close");
		cl->callback([](Fl_Widget *, void *) { sm_close(false); });
		sm_w->callback([](Fl_Widget *, void *) { sm_close(false); });
		sm_w->end();
		sm_w->set_modal();
	}
	sm_cur = site_ch->value() >= 0 ? site_ch->value() : sites.empty() ? -1 : 0;
	sm_fill();
	sm_show(sm_cur);
	sm_w->show();
	if (sites.empty())
		sm_new_cb(NULL, NULL);
}

// ---- menus and buttons ----

enum { C_SITES, C_CONNECT, C_DISCONNECT, C_UPLOAD, C_LNEW, C_LREN, C_LDEL, C_LREFRESH, C_DOWNLOAD,
       C_RNEW, C_RREN, C_RDEL, C_RREFRESH, C_STOP };

static void command(int c)
{
	switch (c) {
	case C_SITES: sites_open(); break;
	case C_CONNECT:
		if (site_ch->value() >= 0 && site_ch->value() < (int)sites.size())
			connect_to(sites[site_ch->value()]);
		else
			sites_open();
		break;
	case C_DISCONNECT: if (connected) disconnect(); break;
	case C_UPLOAD: transfer_selected(false); break;
	case C_DOWNLOAD: transfer_selected(true); break;
	case C_LNEW: new_folder(false); break;
	case C_RNEW: new_folder(true); break;
	case C_LREN: rename_item(false); break;
	case C_RREN: rename_item(true); break;
	case C_LDEL: delete_items(false); break;
	case C_RDEL: delete_items(true); break;
	case C_LREFRESH: local_load(ldir); break;
	case C_RREFRESH: if (connected) remote_load(rdir); break;
	case C_STOP:
		stop_now = true;
		queue.clear();
		break;
	}
}

static void cmd_cb(Fl_Widget *, void *d) { command((int)(long)d); }

static void menus_make()
{
	static const struct { const char *label; int key, cmd, divider; } m[] = {
		{ "File/Sites...", FL_CTRL + 'k', C_SITES, 0 },
		{ "File/Connect", 0, C_CONNECT, 0 },
		{ "File/Disconnect", 0, C_DISCONNECT, 0 },
		{ "Local/Upload", FL_CTRL + 'u', C_UPLOAD, 1 },
		{ "Local/New Folder...", 0, C_LNEW, 0 },
		{ "Local/Rename...", 0, C_LREN, 0 },
		{ "Local/Delete...", 0, C_LDEL, 1 },
		{ "Local/Refresh", 0, C_LREFRESH, 0 },
		{ "Server/Download", FL_CTRL + 'd', C_DOWNLOAD, 1 },
		{ "Server/New Folder...", 0, C_RNEW, 0 },
		{ "Server/Rename...", 0, C_RREN, 0 },
		{ "Server/Delete...", 0, C_RDEL, 1 },
		{ "Server/Refresh", FL_CTRL + 'r', C_RREFRESH, 0 },
		{ "Transfer/Stop", FL_CTRL + '.', C_STOP, 0 },
	};
	Fl_Group *g = Fl_Group::current();
	Fl_Group::current(NULL);
	bar = new Fl_Sys_Menu_Bar(0, 0, 0, 0);
	Fl_Group::current(g);
	for (unsigned i = 0; i < sizeof m / sizeof m[0]; i++)
		bar->add(m[i].label, m[i].key, cmd_cb, (void *)(long)m[i].cmd, m[i].divider ? FL_MENU_DIVIDER : 0);
}

// a path typed: that folder, on its side
static void lpath_cb(Fl_Widget *, void *) { local_load(lpath->value()); }
static void rpath_cb(Fl_Widget *, void *) { if (connected) remote_load(rpath->value()); }

static void main_close_cb(Fl_Widget *, void *)
{
	if ((xfer_busy || !queue.empty()) && !getenv("NUGFTP_TEST") &&
	    !nug_ask("Files are still being sent. Quit anyway?", "Cancel", "Quit"))
		return;
	exit(0);
}

// ---- a test's steps (NUGFTP_TEST="connect;rcd x;up f;..."), each when idle ----

static vector<string> steps;
static void step_timer(void *)
{
	if (pending || xfer_busy || !queue.empty() || steps.empty()) {
		if (!steps.empty())
			Fl::repeat_timeout(1.0, step_timer);
		return;
	}
	string st = steps.front(), arg;
	steps.erase(steps.begin());
	size_t sp = st.find(' ');
	if (sp != string::npos) {
		arg = st.substr(sp + 1);
		st = st.substr(0, sp);
	}
	fprintf(stderr, "step: %s %s (status: %s)\n", st.c_str(), arg.c_str(), statusbar->label() ? statusbar->label() : "");
	// (an item picked by its name, on a side)
	auto pick = [](Pane *p, const vector<RFile> &fs, const string &n) {
		p->deselect();
		for (size_t i = 0; i < fs.size(); i++)
			if (fs[i].name == n) {
				p->select(i + 2);
				p->value(i + 2);
			}
	};
	if (st == "connect") command(C_CONNECT);
	else if (st == "sites") sites_open();
	else if (st == "lcd") local_load(arg);
	else if (st == "rcd") remote_load(arg);
	else if (st == "up") { pick(lpane, lfiles, arg); command(C_UPLOAD); }
	else if (st == "down") { pick(rpane, rfiles, arg); command(C_DOWNLOAD); }
	else if (st == "rmkdir") { setenv("NUGFTP_NAME", arg.c_str(), 1); command(C_RNEW); }
	else if (st == "rdel") { pick(rpane, rfiles, arg); command(C_RDEL); }
	else if (st == "rren") {
		size_t s2 = arg.find(' ');
		pick(rpane, rfiles, arg.substr(0, s2));
		setenv("NUGFTP_NAME", arg.substr(s2 + 1).c_str(), 1);
		command(C_RREN);
	} else if (st == "list") {
		for (size_t i = 0; i < rfiles.size(); i++)
			fprintf(stderr, "  R %s %s %lld\n", rfiles[i].dir ? "dir " : "file", rfiles[i].name.c_str(), rfiles[i].size);
		for (size_t i = 0; i < lfiles.size(); i++)
			fprintf(stderr, "  L %s %s %lld\n", lfiles[i].dir ? "dir " : "file", lfiles[i].name.c_str(), lfiles[i].size);
	} else if (st == "quit") {
		for (int i = 1; i <= logb->size(); i++)
			fprintf(stderr, "log: %s\n", logb->text(i));
		exit(0);
	}
	Fl::repeat_timeout(1.0, step_timer);
}

int main(int argc, char **argv)
{
	signal(SIGPIPE, SIG_IGN);
	if (pipe(wake) < 0)
		return 1;
	fcntl(wake[0], F_SETFL, O_NONBLOCK);
	pthread_t th;
	pthread_attr_t at;
	pthread_attr_init(&at);
	pthread_attr_setstacksize(&at, 1024 * 1024);
	pthread_create(&th, &at, worker, NULL);

	nug_look();
	sites_load();
	int W = 508, H = 300, half = (W - 4) / 2;
	win = new Fl_Double_Window(W, H, "NugFTP");
	win->callback(main_close_cb);
	menus_make();
	fl_font(FL_HELVETICA, 12);
	site_ch = new Nug_Choice(4, 4, 180, 20);
	int x = 4 + 180 + 6;
	b_connect = new Nug_Button(x, 4, (int)fl_width("Connect") + 14, 20, "Connect");
	b_connect->callback(cmd_cb, (void *)(long)C_CONNECT);
	x += b_connect->w() + 4;
	b_disconnect = new Nug_Button(x, 4, (int)fl_width("Disconnect") + 14, 20, "Disconnect");
	b_disconnect->callback(cmd_cb, (void *)(long)C_DISCONNECT);
	x += b_disconnect->w() + 4;
	Nug_Button *bs = new Nug_Button(x, 4, (int)fl_width("Sites...") + 14, 20, "Sites...");
	bs->callback(cmd_cb, (void *)(long)C_SITES);

	lpath = new Fl_Input(0, 30, half, 20);
	rpath = new Fl_Input(W - half, 30, half, 20);
	lpath->box(NUG_FRAME_BOX);
	rpath->box(NUG_FRAME_BOX);
	lpath->when(FL_WHEN_ENTER_KEY);
	rpath->when(FL_WHEN_ENTER_KEY);
	lpath->callback(lpath_cb);
	rpath->callback(rpath_cb);
	int ly = 52, lh = 150;
	lpane = new Pane(0, ly, half, lh, false);
	rpane = new Pane(W - half, ly, half, lh, true);
	static int cols[] = { half - 76, 0 };
	Pane *ps[] = { lpane, rpane };
	for (int i = 0; i < 2; i++) {
		ps[i]->box(NUG_FRAME_BOX);
		ps[i]->column_widths(cols);
		ps[i]->column_char('\t');
		ps[i]->has_scrollbar(Fl_Browser_::VERTICAL);
		ps[i]->scrollbar.color(fl_rgb_color(128, 128, 128));
	}
	int by = ly + lh + 4;
	auto bw = [](const char *l) { return (int)fl_width(l) + 14; };
	b_up = new Nug_Button(0, by, bw("Upload"), 20, "Upload");
	b_ldel = new Nug_Button(b_up->w() + 4, by, bw("Delete"), 20, "Delete");
	b_lnew = new Nug_Button(b_ldel->x() + b_ldel->w() + 4, by, bw("New Folder"), 20, "New Folder");
	b_down = new Nug_Button(W - half, by, bw("Download"), 20, "Download");
	b_rdel = new Nug_Button(b_down->x() + b_down->w() + 4, by, bw("Delete"), 20, "Delete");
	b_rnew = new Nug_Button(b_rdel->x() + b_rdel->w() + 4, by, bw("New Folder"), 20, "New Folder");
	b_up->callback(cmd_cb, (void *)(long)C_UPLOAD);
	b_ldel->callback(cmd_cb, (void *)(long)C_LDEL);
	b_lnew->callback(cmd_cb, (void *)(long)C_LNEW);
	b_down->callback(cmd_cb, (void *)(long)C_DOWNLOAD);
	b_rdel->callback(cmd_cb, (void *)(long)C_RDEL);
	b_rnew->callback(cmd_cb, (void *)(long)C_RNEW);
	int gy = by + 26, sh = 18;
	logb = new Fl_Browser(0, gy, W, H - gy - sh);
	logb->box(NUG_FRAME_BOX);
	logb->textfont(NUG_TEXT_FONT);
	logb->textsize(10);
	logb->has_scrollbar(Fl_Browser_::VERTICAL);
	logb->scrollbar.color(fl_rgb_color(128, 128, 128));
	statusbar = new Fl_Box(4, H - sh, W - 8, sh);
	statusbar->align(FL_ALIGN_LEFT | FL_ALIGN_INSIDE | FL_ALIGN_CLIP);
	win->end();
	win->show(argc, argv);
	Fl::add_fd(wake[0], FL_READ, wake_cb);

	site_menu_fill();
	struct stat st;
	local_load(stat("/hd", &st) == 0 && S_ISDIR(st.st_mode) ? "/hd" : getenv("HOME") ? getenv("HOME") : "/");
	status(sites.empty() ? "Add a server: Sites..." : "Not connected.");
	log_line("NugFTP " VERSION);
	buttons_update();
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
		Fl::add_timeout(2.0, step_timer);
	}
	return Fl::run();
}
