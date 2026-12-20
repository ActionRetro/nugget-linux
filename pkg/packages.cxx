// Packages: nugpkg's window (Apps > System) -- what there is to install,
// installed or not; Install, Remove, Update List; a download's progress as
// it goes. It runs /bin/nugpkg -m and reads what it says (its lists by
// tabs, "@progress GOT TOTAL", "@status WORDS"): the command does the work,
// this shows it. A native app (nugui), for the 68030 Macs.
#include "nugui.h"
#include "pkgdb.h"		// (the list and descriptions read here: no nugpkg run for them)
#include <string>
#include <vector>
#include <functional>
#include <algorithm>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <fcntl.h>
#include <signal.h>
#include <sys/wait.h>
#include <sys/stat.h>
#include <time.h>

using namespace nui;

#define NUGPKG "/bin/nugpkg"

static const char *ABOUT =
	"Packages 1.0\n"
	"Adds software to Nugget Linux, such as the C\n"
	"compiler and its tools (build-essential), and\n"
	"removes it again. It installs the same packages\n"
	"as the nugpkg command in a terminal.";

static const char *HELP =
	"Packages\n"
	"Update List fetches what there is (from the Internet: the DaynaPORT, connected).\n"
	"Pick a package to read about it; Install or Remove it. Installed ones are\n"
	"marked *; ones with a newer version to get are marked +: Update gets it,\n"
	"Update All gets them all. Packages checks for them when it opens (once a\n"
	"day). A download can take a while: its progress is shown at the bottom.\n"
	"Install from File... installs a .nugpkg file from a disk (or double-click one).\n"
	"In a terminal, nugpkg does the same: nugpkg list, nugpkg install NAME,\n"
	"nugpkg upgrade.";

struct Row {
	string name, avail, inst, summary;
	long isize, dsize;
	bool upd;		// (installed, and a newer one there)
};
static int n_upd;
static vector<Row> rows;
static Window *win;
static List *list;
static TextView *desc;
static Button *b_update, *b_act, *b_file, *b_all;
static Label *status;
static Progress *bar;		// (an install's: the download, then the unpacking)
static bool checked;		// (a package without its list up front: checked first, the bar's half)

// ---- nugpkg, run: its output read as it comes ----

static pid_t job_pid;
static int job_fd = -1;
static string job_buf, job_out;
static std::function<void(int, const string &)> job_done;

static bool job_can_cancel;	// (an install: Install's Cancel while it goes)
static bool job_cancelled;	// (asked to stop: SIGTERM, nugpkg stopping where it's safe)
static bool was_cancelled;	// (the job just done: stopped by Cancel)

static void busy_show()
{
	bool busy = job_pid != 0;
	b_update->enable(!busy);
	b_file->enable(!busy);
	b_all->enable(!busy && n_upd > 0);
	int r = list->cur;
	bool row = r >= 0 && r < (int)rows.size() && list->picked(r);
	string t = busy && job_can_cancel ? "Cancel" : row && rows[r].upd ? "Update" :
		   row && !rows[r].inst.empty() ? "Remove" : "Install";
	if (b_act->t != t) {
		b_act->t = t;
		b_act->redraw();
	}
	b_act->enable(busy ? job_can_cancel && !job_cancelled : row);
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

static string job_label;
static bool job_quiet;		// (the status line left as it is: a description's read, behind)

// the bar shown beside the status line (narrowed), or not
static void bar_show(bool on)
{
	if (bar->shown == on)
		return;
	Rect r = status->r, was = status->r;
	r.w = on ? bar->r.x - 8 - r.x : win->w - 100;	// (as it's made: W - 100)
	status->r = r;
	// (all it covered, drawn again: narrowed, its words past the new edge stayed,
	// a "1" left beside the bar)
	win->dirty(Rect(was.x, was.y, std::max(was.w, r.w), was.h));
	bar->set(0);
	bar->show(on);
}

static void job_line(const string &l)
{
	if (!l.compare(0, 10, "@progress ")) {	// (the download's bytes)
		long long got = 0, total = 0;
		sscanf(l.c_str() + 10, "%lld %lld", &got, &total);
		string s = job_label + ": " + size_show(got / 1024.0);
		if (total > 0)
			s += " of " + size_show(total / 1024.0);
		if (!job_quiet)
			status->set(s);
		if (bar->shown && total > 0)	// (the download: the whole bar, then again for
			bar->set((double)got / total);	// checking and unpacking)
	} else if (!l.compare(0, 7, "@check ")) {	// (its contents read first: the bar's first half)
		long long done = 0, total = 0;
		sscanf(l.c_str() + 7, "%lld %lld", &done, &total);
		string name = job_label.substr(job_label.find(' ') + 1);
		if (!job_quiet && total > 0)
			status->set("Checking " + name + ": " + std::to_string((int)(done * 100 / total)) + "%");
		checked = true;
		if (bar->shown && total > 0)
			bar->set(0.5 * done / total);
	} else if (!l.compare(0, 9, "@unpackb ")) {	// (the package unpacked, by its bytes)
		long long done = 0, total = 0;
		sscanf(l.c_str() + 9, "%lld %lld", &done, &total);
		string name = job_label.substr(job_label.find(' ') + 1);
		double f = total > 0 ? (double)done / total : 0;
		if (!job_quiet)
			status->set("Installing " + name + ": " + std::to_string((int)(f * 100)) + "%");
		if (bar->shown)
			bar->set(checked ? 0.5 + 0.5 * f : f);
	} else if (!l.compare(0, 8, "@unpack ")) {	// (the files unpacked: its second)
		long k = 0, total = 0;
		sscanf(l.c_str() + 8, "%ld %ld", &k, &total);
		string name = job_label.substr(job_label.find(' ') + 1);
		if (!job_quiet)
			status->set("Installing " + name + ": " + std::to_string(k) + " of " + std::to_string(total) + " files");
		if (bar->shown && total > 0)
			bar->set(checked ? 0.5 + 0.5 * k / total : (double)k / total);
	} else if (!l.compare(0, 6, "@name ")) {	// (Update All: the next package)
		job_label = "Updating " + l.substr(6);
		checked = false;
		if (bar->shown)
			bar->set(0);
		if (!job_quiet)
			status->set(job_label + "...");
	} else if (!l.compare(0, 8, "@status ")) {
		if (!job_quiet)
			status->set(l.substr(8));
	} else
		job_out += l + "\n";
}

static void job_read()
{
	char b[1024];
	ssize_t n;
	while ((n = read(job_fd, b, sizeof b)) > 0) {
		job_buf.append(b, n);
		size_t e;
		while ((e = job_buf.find('\n')) != string::npos) {
			job_line(job_buf.substr(0, e));
			job_buf.erase(0, e + 1);
		}
	}
	if (n == 0) {			// (its end)
		App::get().unwatch(job_fd);
		close(job_fd);
		job_fd = -1;
		int st = 0;
		waitpid(job_pid, &st, 0);
		job_pid = 0;
		if (!job_buf.empty())
			job_line(job_buf);
		job_buf.clear();
		int rc = WIFEXITED(st) ? WEXITSTATUS(st) : 1;
		string out = job_out;
		job_out.clear();
		was_cancelled = job_cancelled;
		job_cancelled = job_can_cancel = false;
		bar_show(false);
		busy_show();
		// (what's next done from a timer, not here: it may start the next
		// job -- a new watch, a new job_done -- while nugui's going through
		// its watches and this job_done is running)
		auto done = job_done;
		job_done = nullptr;
		if (done)
			App::get().after(0, [done, rc, out] { done(rc, out); });
		return;
	}
}

static void job(const vector<string> &args, const string &label, std::function<void(int, const string &)> done,
		bool quiet = false, bool can_cancel = false)
{
	if (job_pid)
		return;
	job_can_cancel = can_cancel;
	job_cancelled = false;
	bar_show(can_cancel);		// (an install's progress)
	checked = false;
	int p[2];
	if (pipe(p) < 0)
		return;
	pid_t pid = fork();
	if (pid < 0)
		return;
	if (pid == 0) {
		dup2(p[1], 1);
		dup2(p[1], 2);
		close(p[0]);
		close(p[1]);
		close(3);	// (the desktop's: its own, not ours to share)
		close(4);
		vector<char *> a = { (char *)NUGPKG, (char *)"-m" };
		for (const string &s : args)
			a.push_back((char *)s.c_str());
		a.push_back(NULL);
		execv(NUGPKG, a.data());
		_exit(127);
	}
	close(p[1]);
	fcntl(p[0], F_SETFL, O_NONBLOCK);
	job_pid = pid;
	job_fd = p[0];
	job_label = label;
	job_done = done;
	job_quiet = quiet;
	if (!quiet)
		status->set(label + "...");
	App::get().watch(job_fd, job_read);
	busy_show();
}

// the error's words: nugpkg's own "nugpkg: ..." lines
static string why(const string &out)
{
	string w;
	size_t i = 0;
	while ((i = out.find("nugpkg: ", i)) != string::npos) {
		size_t e = out.find('\n', i);
		w += out.substr(i + 8, e == string::npos ? string::npos : e - i - 8) + "\n";
		i = e == string::npos ? out.size() : e;
	}
	return w.empty() ? out : w;
}

// ---- the list ----

static void describe();

// the list, read (the sources' lists nugpkg update fetched, and what's
// installed) -- then, after
// (what's known, read once a list -- a click on a package reads nothing: each
// read the sources' lists and its manifest again, a moment at 16 MHz)
static std::map<string, Pkg> avail_by, inst_by;

static void list_load(const std::function<void()> &then = nullptr)
{
	string keep = list->cur >= 0 && list->cur < (int)rows.size() ? rows[list->cur].name : "";
	rows.clear();
	n_upd = 0;
	avail_by.clear();
	inst_by.clear();
	for (const Pkg &p : available())
		if (!avail_by.count(p.get("Package")))	// (the first source's, as nugpkg takes it)
			avail_by[p.get("Package")] = p;
	for (const string &n : installed_names()) {
		Pkg p;
		if (installed(n, &p))
			inst_by[n] = p;
	}
	std::map<string, Pkg> seen = avail_by;
	for (auto &kv : inst_by)
		if (!seen.count(kv.first))
			seen[kv.first] = kv.second;
	for (auto &kv : seen) {
		const Pkg &p = kv.second;
		string d = p.get("Description");
		bool in = inst_by.count(kv.first);
		const Pkg &ip = in ? inst_by[kv.first] : p;
		bool upd = in && avail_by.count(kv.first) && ver_cmp(p.get("Version"), ip.get("Version")) > 0;
		rows.push_back({ kv.first, p.get("Version"), in ? ip.get("Version") : "", d.substr(0, d.find('\n')),
				 atol(p.get("Installed-Size").c_str()), atol(p.get("Size").c_str()), upd });
		n_upd += upd;
	}
	list->sel.clear();
	list->cur = -1;
	list->changed();
	for (size_t k = 0; k < rows.size(); k++)
		if (rows[k].name == keep)
			list->select(k);
	status->set(rows.empty() ? "No packages known yet: Update List fetches them." :
		    n_upd == 1 ? "An update: Update All installs it." :
		    n_upd ? std::to_string(n_upd) + " updates: Update All installs them." :
		    std::to_string(rows.size()) + (rows.size() == 1 ? " package." : " packages."));
	b_all->t = n_upd ? "Update All (" + std::to_string(n_upd) + ")" : "Update All";
	b_all->redraw();
	describe();
	if (then)
		App::get().after(0, then);	// (as the job's was: from the loop)
}

static void describe()
{
	int r = list->cur;
	if (r < 0 || r >= (int)rows.size() || !list->picked(r)) {
		desc->set_plain("Pick a package to read about it.");
		busy_show();
		return;
	}
	const Row &w = rows[r];
	busy_show();
	// (as nugpkg info says it: its name and version, the sizes, what it
	// needs, then its description)
	const Pkg *p = avail_by.count(w.name) ? &avail_by[w.name] : NULL;
	bool in = inst_by.count(w.name);
	Pkg ip = in ? inst_by[w.name] : Pkg();
	const Pkg &q = p ? *p : ip;
	vector<string> ls;
	ls.push_back(w.name + " " + q.get("Version") + (in ? " (installed: " + ip.get("Version") + ")" : ""));
	if (w.upd)
		ls.push_back("A newer version: Update gets it.");
	if (!q.get("Size").empty())
		ls.push_back("Download: " + size_show(atof(q.get("Size").c_str()) / 1024));
	ls.push_back("Installed: " + size_show(atof(q.get("Installed-Size").c_str())));
	if (!q.get("Depends").empty())
		ls.push_back("Needs: " + q.get("Depends"));
	ls.push_back("");
	for (const string &d : lines(q.get("Description")))
		ls.push_back(d);
	vector<Para> ps;
	for (size_t k = 0; k < ls.size(); k++) {
		Para pa;
		pa.spans.push_back(Span{ ls[k], k == 0 ? S_BOLD : 0, "" });
		ps.push_back(pa);
	}
	desc->set(ps);
}

static void remove_row(const Row &w)
{
	if (!ask("Remove " + w.name + "?", "Cancel", "Remove"))
		return;
	job({ "remove", w.name }, "Removing " + w.name, [w](int rc, const string &out) {
		if (rc)
			alert("Couldn't remove " + w.name + ".\n" + why(out));
		list_load([w, rc] { if (!rc) status->set(w.name + " is removed."); });
	});
}

// Packages > Remove: the package picked, installed (an update's or not)
static void remove_pick()
{
	int r = list->cur;
	if (job_pid || r < 0 || r >= (int)rows.size() || !list->picked(r))
		return;
	if (rows[r].inst.empty()) {
		alert(rows[r].name + " isn't installed.");
		return;
	}
	remove_row(rows[r]);
}

// Update All: every installed package with a newer one there
static void update_all()
{
	if (job_pid || !n_upd)
		return;
	long dl = 0;
	string names;
	int k = 0;
	for (const Row &w : rows)
		if (w.upd) {
			dl += w.dsize;
			if (k++ < 6)
				names += (names.empty() ? "" : ", ") + w.name;
		}
	if (k > 6)
		names += " and " + std::to_string(k - 6) + " more";
	if (!ask("Update " + names + "? " + (k == 1 ? "It's a " : "They're a ") + size_show(dl / 1024.0) +
		 " download.", "Cancel", "Update"))
		return;
	int n = n_upd;
	job({ "upgrade" }, "Updating", [n](int rc, const string &out) {
		bool cancelled = was_cancelled;
		if (rc && !cancelled)
			alert("Couldn't update everything.\n" + why(out));
		list_load([n, rc, cancelled] {
			if (!rc)
				status->set(n == 1 ? "The update is installed." : "All " + std::to_string(n) + " updates are installed.");
			else if (cancelled)
				status->set("Cancelled: " + std::to_string(n_upd) + " updates left.");
		});
	}, false, true);
}

static void act()
{
	if (job_pid && job_can_cancel && !job_cancelled) {	// (Cancel)
		kill(job_pid, SIGTERM);
		job_cancelled = true;
		status->set("Cancelling...");
		busy_show();
		return;
	}
	int r = list->cur;
	if (r < 0 || r >= (int)rows.size() || job_pid)
		return;
	Row w = rows[r];
	if (w.upd) {
		if (!ask("Update " + w.name + " from " + w.inst + " to " + w.avail + "? It's a " +
			 size_show(w.dsize / 1024.0) + " download.", "Cancel", "Update"))
			return;
		job({ "upgrade", w.name }, "Updating " + w.name, [w](int rc, const string &out) {
			bool cancelled = was_cancelled;
			if (rc && !cancelled)
				alert("Couldn't update " + w.name + ".\n" + why(out));
			list_load([w, rc, cancelled] {
				if (!rc)
					status->set(w.name + " is updated.");
				else if (cancelled)
					status->set("Cancelled: " + w.name + " isn't updated.");
			});
		}, false, true);
	} else if (w.inst.empty()) {
		if (!ask("Install " + w.name + "? It's a " + size_show(w.dsize / 1024.0) + " download, " +
			 size_show(w.isize) + " installed.", "Cancel", "Install"))
			return;
		job({ "install", w.name }, "Getting " + w.name, [w](int rc, const string &out) {
			bool cancelled = was_cancelled;
			if (rc && !cancelled)
				alert("Couldn't install " + w.name + ".\n" + why(out));
			list_load([w, rc, cancelled] {
				if (!rc)
					status->set(w.name + " is installed.");
				else if (cancelled)
					status->set("Cancelled: " + w.name + " isn't installed.");
			});
		}, false, true);
	} else
		remove_row(w);
}

// a package file (double-clicked on the desktop, or Packages' argument):
// installed from there, nothing downloaded
static void install_file(const string &path)
{
	if (job_pid)
		return;
	string base = path.substr(path.rfind('/') + 1);
	string name = base.substr(0, base.find('_'));
	struct stat st;
	string sz = stat(path.c_str(), &st) == 0 ? " (" + size_show(st.st_size / 1024.0) + ")" : "";
	if (!ask("Install " + name + " from the file \"" + base + "\"" + sz + "?", "Cancel", "Install"))
		return;
	job({ "install", path }, "Installing " + name, [name](int rc, const string &out) {
		bool cancelled = was_cancelled;
		// (it, but not all it needs: said as that)
		if (rc && !cancelled)
			alert((out.find("is installed, but") != string::npos ? string() :
			       "Couldn't install " + name + ".\n") + why(out));
		list_load([name, rc, cancelled] {
			if (!rc)
				status->set(name + " is installed.");
			else if (cancelled)
				status->set("Cancelled: " + name + " isn't installed.");
		});
	}, false, true);
}

// a package file picked from the disks (a floppy's, the BlueSCSI's card,
// one NugFTP fetched): installed from there
static void install_pick()
{
	if (job_pid)
		return;
	static string last;
	struct stat st;
	string path = !last.empty() ? last : stat("/hd/Packages", &st) == 0 ? "/hd/Packages" : "/hd";
	if (!choose_file("Install a package (a .nugpkg file):", path, "Install"))
		return;
	last = path;
	if (path.size() < 7 || path.compare(path.size() - 7, 7, ".nugpkg")) {
		alert("\"" + path.substr(path.rfind('/') + 1) + "\" isn't a package: a package's name ends in .nugpkg.");
		return;
	}
	install_file(path);
}

static void update()
{
	job({ "update" }, "Fetching the list", [](int rc, const string &out) {
		if (rc)
			alert("Couldn't fetch the list of packages.\n" + why(out) +
			      "\n(Is the network connected?)");
		list_load();
	});
}

// on opening: the list fetched again if it's a day old (or never was) -- what
// there's newer of what's installed, then shown; no network, said quietly
#define CHECK_EVERY (24 * 60 * 60)
static void check_updates()
{
	struct stat st;
	vector<string> src = sources();
	if (src.empty() || (stat(list_path(0).c_str(), &st) == 0 && time(NULL) - st.st_mtime < CHECK_EVERY &&
			    st.st_mtime <= time(NULL)))
		return;
	job({ "update" }, "Checking for updates", [](int rc, const string &) {
		list_load([rc] {
			if (rc && !n_upd)
				status->set("Couldn't check for updates (no network?).");
		});
	});
}

int main(int argc, char **argv)
{
	signal(SIGPIPE, SIG_IGN);
	App &app = App::get();
	if (!app.init("Packages"))
		return 1;
	nug_about(ABOUT);
	nug_help("Packages", HELP);
	int W = 470, H = 250;
	win = new Window(W, H, "Packages", NUG_GROW);
	nug_min_size(win->id, 360, 200);
	win->on_close = [] {
		if (job_pid && !ask("Packages is still working. Quit anyway?", "Cancel", "Quit"))
			return false;
		exit(0);
		return true;
	};
	b_update = new Button(win, 6, 6, Button::width_for("Update List"), 20, "Update List");
	b_update->on_click = update;
	b_file = new Button(win, b_update->r.x1() + 8, 6, Button::width_for("Install from File..."), 20,
			    "Install from File...");
	b_file->on_click = install_pick;
	b_all = new Button(win, b_file->r.x1() + 8, 6, Button::width_for("Update All (99)"), 20, "Update All");
	b_all->on_click = update_all;
	list = new List(win, 0, 32, W, 100);
	list->cols = { { 14, -1 }, { 170, -1 }, { 110, -1 }, { 0, 1 } };
	list->count = [] { return (int)rows.size(); };
	list->cell = [](int r, int c) -> string {
		const Row &w = rows[r];
		switch (c) {
		case 0: return w.upd ? "+" : w.inst.empty() ? "" : "*";
		case 1: return w.name;
		case 2: return w.inst.empty() ? w.avail : w.inst;
		default: return size_show(w.isize) + "  ";
		}
	};
	list->bold = [](int r) { return !rows[r].inst.empty(); };
	list->on_select = describe;
	list->on_open = [](int) { act(); };
	list->anchor = A_LEFT | A_RIGHT | A_TOP;
	desc = new TextView(win, 0, 134, W, H - 134 - 28);
	desc->anchor = A_ALL;
	b_act = new Button(win, W - 6 - 80, H - 24, 80, 20, "Install", true);
	b_act->on_click = act;
	b_act->anchor = A_RIGHT | A_BOTTOM;
	status = new Label(win, 6, H - 22, W - 100, 16, "");
	status->anchor = A_LEFT | A_RIGHT | A_BOTTOM;
	bar = new Progress(win, W - 6 - 80 - 12 - 120, H - 20, 120, 12);
	bar->anchor = A_RIGHT | A_BOTTOM;
	bar->show(false);
	int m = app.menu("Packages");
	app.item(m, "Update List", 'U', update);
	app.item(m, "Install, Update or Remove", 'I', act);
	app.item(m, "Update All", 0, update_all);
	app.item(m, "Remove", 0, remove_pick);
	app.item(m, "Install from File...", 'O', install_pick);
	list->take_focus();
	if (access(NUGPKG, X_OK) != 0)
		status->set("No nugpkg here (" NUGPKG ").");
	else if (argc > 1 && argv[1][0]) {	// (a package file, opened: the list, then it)
		string f = argv[1];
		list_load([f] { App::get().after(0, [f] { install_file(f); }); });
	} else
		list_load(check_updates);
	app.run();
	return 0;
}
