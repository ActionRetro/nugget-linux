// NugMail: email for Nugget Linux on the 68030 Macs -- IMAP to read and
// organize (folders; move, archive, delete, flag, read and unread), SMTP to
// send (new, reply, reply all, forward); HTML mail shown by FLTK's
// Fl_Help_View (made plain: no styles, colors or pictures), or opened in
// Dillo whole. FLTK on the desktop's SDK (dillo/fltk-nug).
//
// The servers are talked to by one worker thread (imap.cxx, smtp.cxx,
// net.c: TLS by mbedTLS, as Dillo's) -- a handshake's arithmetic takes
// seconds on a 16 MHz 68030, and the window answers meanwhile. Jobs go to
// it as a pair of functions: what it does there, then what's done with
// that here, the window's thread (a byte down a pipe: Fl::add_fd).
//
// The account: Gmail, iCloud, Yahoo, AOL, Fastmail, Zoho, GMX or mail.com
// (each with an app password, as they ask), or any IMAP server -- kept in
// /hd/NugPrefs/NugMail (or ~/.nugmail), readable by root alone.
//
// It looks as the desktop's own apps do (FL/Nug_Look.H): Chicago, rounded
// buttons, the Mac's pop-up menus, fields and scroll bars, its alerts.
#include <FL/Fl.H>
#include <FL/Fl_Window.H>
#include <FL/Fl_Double_Window.H>
#include <FL/Fl_Button.H>
#include <FL/Fl_Menu_Button.H>
#include <FL/Fl_Choice.H>
#include <FL/Fl_Box.H>
#include <FL/Fl_Input.H>
#include <FL/Fl_Int_Input.H>
#include <FL/Fl_Secret_Input.H>
#include <FL/Fl_Check_Button.H>
#include <FL/Fl_Hold_Browser.H>
#include <FL/Fl_Help_View.H>
#include <FL/Fl_Tile.H>
#include <FL/Fl_Text_Editor.H>
#include <FL/Nug_Look.H>
#include <FL/Fl_Text_Buffer.H>
#include <FL/Fl_Sys_Menu_Bar.H>
#include <FL/fl_ask.H>
#include <string>
#include <vector>
#include <deque>
#include <map>
#include <algorithm>
#include <functional>
#include <pthread.h>
#include <unistd.h>
#include <fcntl.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <ctype.h>
#include <sys/stat.h>
#include "imap.h"
#include "smtp.h"
#include "mime.h"
extern "C" {
#include "nugapp.h"
}

using std::string;
using std::vector;

#define VERSION "1.0"
#define PAGE 60			// (messages fetched at a time)

// ---- the account ----

struct Account {
	string name, email, user, pass, imap_host, smtp_host;
	int imap_port, imap_sec, smtp_port, smtp_sec;	// (sec: 0 none, 1 TLS, 2 STARTTLS)
	string provider;				// (a PROVIDERS name: "Other" else)
	bool verify;
	Account() : imap_port(993), imap_sec(1), smtp_port(465), smtp_sec(1), provider("Gmail"), verify(true) {}
	bool gmail() const { return strcasestr(imap_host.c_str(), "gmail.com") != NULL; }
};

static Account acc;

static string prefs_path()
{
	struct stat st;
	if (stat("/hd/NugPrefs", &st) == 0 && S_ISDIR(st.st_mode))
		return "/hd/NugPrefs/NugMail";
	const char *h = getenv("HOME");
	return string(h && *h ? h : "/root") + "/.nugmail";
}

static void prefs_load()
{
	FILE *f = fopen(prefs_path().c_str(), "r");
	char line[512];
	if (!f)
		return;
	while (fgets(line, sizeof line, f)) {
		line[strcspn(line, "\r\n")] = 0;
		char *eq = strchr(line, '=');
		if (!eq)
			continue;
		*eq = 0;
		string k = line, v = eq + 1;
		if (k == "name") acc.name = v;
		else if (k == "email") acc.email = v;
		else if (k == "user") acc.user = v;
		else if (k == "password") acc.pass = b64_decode(v);
		else if (k == "imap") acc.imap_host = v;
		else if (k == "imap_port") acc.imap_port = atoi(v.c_str());
		else if (k == "imap_security") acc.imap_sec = atoi(v.c_str());
		else if (k == "smtp") acc.smtp_host = v;
		else if (k == "smtp_port") acc.smtp_port = atoi(v.c_str());
		else if (k == "smtp_security") acc.smtp_sec = atoi(v.c_str());
		else if (k == "provider")	// (1.0's a number: 0 Gmail)
			acc.provider = v == "0" ? "Gmail" : isdigit((unsigned char)v[0]) ? "Other" : v;
		else if (k == "verify") acc.verify = atoi(v.c_str()) != 0;
	}
	fclose(f);
}

static bool prefs_save()
{
	string p = prefs_path();
	int fd = open(p.c_str(), O_WRONLY | O_CREAT | O_TRUNC, 0600);
	if (fd < 0)
		return false;
	fchmod(fd, 0600);
	FILE *f = fdopen(fd, "w");
	// (the password not in plain sight; not secret from anyone who looks)
	fprintf(f, "name=%s\nemail=%s\nuser=%s\npassword=%s\nimap=%s\nimap_port=%d\n"
		   "imap_security=%d\nsmtp=%s\nsmtp_port=%d\nsmtp_security=%d\nprovider=%s\nverify=%d\n",
		acc.name.c_str(), acc.email.c_str(), acc.user.c_str(), b64_encode(acc.pass).c_str(),
		acc.imap_host.c_str(), acc.imap_port, acc.imap_sec, acc.smtp_host.c_str(),
		acc.smtp_port, acc.smtp_sec, acc.provider.c_str(), acc.verify ? 1 : 0);
	fclose(f);
	return true;
}

// ---- the worker: jobs, done here after ----

struct Job {
	std::function<void()> work, done;
};

static pthread_mutex_t mu = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t cv = PTHREAD_COND_INITIALIZER;
static std::deque<Job *> todo, finished;
static int wake[2];
static int pending;		// (jobs given, not yet done: the window's thread's)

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
		if (j->work) {		// (a job's end, not just a word on the way)
			pending--;
			busy_show();
		}
		if (j->done)
			j->done();
		delete j;
	}
}

// ---- the worker's own: its connection ----

static Imap imap;
static Account wacct;		// (the worker's copy of the account)

static void status(const string &s);
static void wstatus(const string &s)	// (the worker's: on the status line)
{
	post([s] { status(s); });
}

// connected, logged in, folder selected (if one's named): else imap.err says why
static bool ensure(const string &folder)
{
	if (!imap.up()) {
		wstatus("Connecting to " + wacct.imap_host + "...");
		if (!imap.open(wacct.imap_host, wacct.imap_port, wacct.imap_sec, wacct.verify,
			       wacct.user.empty() ? wacct.email : wacct.user, wacct.pass))
			return false;
	}
	if (!folder.empty() && imap.selected != folder) {
		if (!imap.select(folder)) {
			if (!imap.up())		// (lost just then: once more)
				return ensure(folder);
			return false;
		}
	}
	return true;
}

// f with the connection, once again if the connection was lost
static bool with(const string &folder, std::function<bool()> f)
{
	for (int t = 0; t < 2; t++) {
		if (!ensure(folder))
			return false;
		if (f())
			return true;
		if (imap.up())
			return false;	// (refused: not the connection's fault)
	}
	return false;
}

// ---- the window's ----

static Fl_Double_Window *win;
static Fl_Hold_Browser *list;
static Fl_Help_View *view;
static Fl_Box *statusbar;
static Fl_Choice *folder_ch;
static Fl_Button *archive_b;
static Fl_Sys_Menu_Bar *bar;

static vector<Folder> folders;
static string cur;			// (the folder shown: its server name)
static vector<MsgInfo> msgs;		// (newest first)
static unsigned low_seq;		// (the oldest fetched's number: older ones below)
static unsigned shown_uid;
static string last_status;

struct Shown {
	string html;		// (as shown)
	string text;		// (for a reply's quoting)
	string orig;		// (the HTML as it came: Dillo's)
	vector<Part> atts;
};
static std::map<unsigned, Shown> cache;	// (the folder's, by UID)

static void status(const string &s)
{
	last_status = s;
	busy_show();
}

static void busy_show()
{
	static string l;
	l = last_status;
	if (pending && l.empty())
		l = "Working...";
	statusbar->copy_label(l.c_str());
	statusbar->redraw();
}

static void say_failed(const string &what, const string &why)
{
	status(what + ": " + why);
	if (getenv("NUGMAIL_TEST")) {
		fprintf(stderr, "FAILED: %s: %s\n", what.c_str(), why.c_str());
		return;
	}
	nug_alert("%s\n%s", what.c_str(), why.c_str());
}

static const Folder *folder_by_special(const char *sp)
{
	for (size_t i = 0; i < folders.size(); i++)
		if (folders[i].special == sp)
			return &folders[i];
	// (servers that don't say: by name)
	static const struct { const char *sp, *name; } guess[] = {
		{ "\\Trash", "Trash" }, { "\\Trash", "Deleted Items" }, { "\\Trash", "Deleted Messages" },
		{ "\\Sent", "Sent" }, { "\\Sent", "Sent Items" }, { "\\Sent", "Sent Messages" },
		{ "\\Archive", "Archive" }, { "\\Junk", "Junk" }, { "\\Junk", "Spam" },
		{ "\\Drafts", "Drafts" }, { 0, 0 }
	};
	for (int g = 0; guess[g].sp; g++)
		if (!strcmp(guess[g].sp, sp))
			for (size_t i = 0; i < folders.size(); i++)
				if (!strcasecmp(folders[i].show.c_str(), guess[g].name))
					return &folders[i];
	return NULL;
}

static const Folder *folder_named(const string &name)
{
	for (size_t i = 0; i < folders.size(); i++)
		if (folders[i].name == name)
			return &folders[i];
	return NULL;
}

// a folder's name as shown: Gmail's "[Gmail]/" off
static string folder_show(const Folder &f)
{
	string s = f.show;
	if (!s.compare(0, 8, "[Gmail]/"))
		s = s.substr(8);
	if (!s.compare(0, 13, "[Google Mail]/"))
		s = s.substr(13);
	return s;
}

static string menu_esc(const string &s)	// (FLTK's menus: / and & taken literally)
{
	string r;
	for (size_t i = 0; i < s.size(); i++) {
		if (s[i] == '/' || s[i] == '\\')
			r += '\\';
		if (s[i] == '&')
			r += '&';
		r += s[i];
	}
	if (!r.empty() && r[0] == '_')
		r = " " + r;
	return r;
}

static bool is_sent_like()
{
	const Folder *f = folder_named(cur);
	return f && (f->special == "\\Sent" || f->special == "\\Drafts");
}

static string row(const MsgInfo &m)
{
	string b = m.seen ? "" : "@b";
	string who;
	vector<Addr> a = parse_addrs(is_sent_like() ? m.to : m.from);
	who = a.empty() ? "" : addr_show(a[0]);
	if (is_sent_like())
		who = "To: " + who;
	string mark = m.flagged ? "!" : m.answered ? "<" : m.seen ? "" : "*";
	string subj = m.subject.empty() ? "(no subject)" : m.subject;
	for (size_t i = 0; i < subj.size(); i++)
		if (subj[i] == '\t')
			subj[i] = ' ';
	for (size_t i = 0; i < who.size(); i++)
		if (who[i] == '\t')
			who[i] = ' ';
	return b + "@." + mark + "\t" + b + "@." + short_date(m.when) + "\t" + b + "@." + who + "\t" +
	       b + "@." + subj;
}

static void list_fill()
{
	int top = list->topline();
	list->clear();
	for (size_t i = 0; i < msgs.size(); i++)
		list->add(row(msgs[i]).c_str());
	if (low_seq > 1)
		list->add("\t\t@i@.(older messages)");
	for (size_t i = 0; i < msgs.size(); i++)
		if (msgs[i].uid == shown_uid)
			list->select(i + 1);
	if (top > 0 && top <= list->size())
		list->topline(top);
}

static void list_row(size_t i)
{
	if (i < msgs.size())
		list->text(i + 1, row(msgs[i]).c_str());
}

static int msg_index(unsigned uid)
{
	for (size_t i = 0; i < msgs.size(); i++)
		if (msgs[i].uid == uid)
			return (int)i;
	return -1;
}

static MsgInfo *selected_msg()
{
	int v = list->value();
	if (v < 1 || v > (int)msgs.size())
		return NULL;
	return &msgs[v - 1];
}

static void title_set()
{
	static string t;
	const Folder *f = folder_named(cur);
	t = "NugMail" + (f ? ": " + folder_show(*f) : string());	// (ASCII: the desktop's titles are)
	win->label(t.c_str());
}

static void view_blank()
{
	char b[120];
	snprintf(b, sizeof b, "<p><font color=\"#808080\">%u message%s shown.</font></p>",
		 (unsigned)msgs.size(), msgs.size() == 1 ? "" : "s");
	view->value(msgs.empty() ? "" : b);
	shown_uid = 0;
}

static void folder_load(const string &name);
static void message_show(unsigned uid);
static void buttons_update();

// ---- folders ----

static void move_ask();

static void folder_menu_fill()
{
	folder_ch->clear();
	int sel = -1;
	for (size_t i = 0; i < folders.size(); i++) {
		if (folders[i].noselect)
			continue;
		string l = menu_esc(folder_show(folders[i]));
		int k = folder_ch->add(l.c_str(), 0, NULL, (void *)(long)i);
		if (folders[i].name == cur)
			sel = k;
	}
	if (sel >= 0)
		folder_ch->value(sel);
	const Folder *ar = acc.gmail() ? folder_by_special("\\All") : folder_by_special("\\Archive");
	if (ar && ar->name != cur)
		archive_b->activate();
	else
		archive_b->deactivate();
}

static void folders_load(std::function<void()> then)
{
	vector<Folder> *out = new vector<Folder>;
	string *err = new string;
	submit([out, err] {
		if (!with("", [out] { return imap.list(*out); }))
			*err = imap.err;
	}, [out, err, then] {
		if (!err->empty())
			say_failed("Couldn't get the mail folders", *err);
		else {
			// (Inbox first, the rest as the server has them, by name)
			std::stable_sort(out->begin(), out->end(), [](const Folder &a, const Folder &b) {
				bool ai = !strcasecmp(a.name.c_str(), "INBOX"), bi = !strcasecmp(b.name.c_str(), "INBOX");
				if (ai != bi)
					return ai;
				return strcasecmp(a.show.c_str(), b.show.c_str()) < 0;
			});
			folders = *out;
			folder_menu_fill();
			title_set();
			if (then)
				then();
		}
		delete out;
		delete err;
	});
}

static void sort_msgs()
{
	std::sort(msgs.begin(), msgs.end(), [](const MsgInfo &a, const MsgInfo &b) { return a.uid > b.uid; });
}

static void folder_load(const string &name)
{
	cur = name;
	msgs.clear();
	cache.clear();
	low_seq = 0;
	shown_uid = 0;
	list_fill();
	view->value("");
	folder_menu_fill();
	title_set();
	buttons_update();
	vector<MsgInfo> *out = new vector<MsgInfo>;
	unsigned *lo = new unsigned(1);
	string *err = new string;
	submit([name, out, lo, err] {
		bool ok = with(name, [name, out, lo] {
			out->clear();
			if (imap.selected != name)
				return false;
			if (!imap.exists)
				return true;
			*lo = imap.exists > PAGE ? imap.exists - PAGE + 1 : 1;
			char set[32];
			snprintf(set, sizeof set, "%u:%u", *lo, imap.exists);
			wstatus("Getting the messages' headers...");
			return imap.headers(set, false, *out);
		});
		if (!ok)
			*err = imap.err;
	}, [name, out, lo, err] {
		if (name == cur) {
			if (!err->empty())
				say_failed("Couldn't open the folder", *err);
			else {
				msgs = *out;
				sort_msgs();
				low_seq = *lo;
				list_fill();
				view_blank();
				status("");
			}
			buttons_update();
		}
		delete out;
		delete lo;
		delete err;
	});
}

static void older_load()
{
	if (low_seq <= 1)
		return;
	unsigned hi = low_seq - 1, lo = hi > PAGE ? hi - PAGE + 1 : 1;
	string name = cur;
	vector<MsgInfo> *out = new vector<MsgInfo>;
	string *err = new string;
	submit([name, out, err, lo, hi] {
		char set[32];
		snprintf(set, sizeof set, "%u:%u", lo, hi);
		wstatus("Getting older messages...");
		if (!with(name, [&] { return imap.headers(set, false, *out); }))
			*err = imap.err;
	}, [name, out, err, lo] {
		if (name == cur) {
			if (!err->empty())
				say_failed("Couldn't get older messages", *err);
			else {
				for (size_t i = 0; i < out->size(); i++)
					if (msg_index((*out)[i].uid) < 0)
						msgs.push_back((*out)[i]);
				sort_msgs();
				low_seq = lo;
				list_fill();
				status("");
			}
		}
		delete out;
		delete err;
	});
}

// new mail: what's come since the newest shown
static void mail_get(bool quiet)
{
	if (cur.empty())
		return;
	unsigned maxuid = msgs.empty() ? 0 : msgs[0].uid;
	string name = cur;
	vector<MsgInfo> *out = new vector<MsgInfo>;
	string *err = new string;
	if (!quiet)
		status("Getting mail...");
	submit([name, out, err, maxuid] {
		bool ok = with(name, [&] {
			if (!imap.noop())
				return false;
			char set[32];
			snprintf(set, sizeof set, "%u:*", maxuid + 1);
			return imap.headers(set, true, *out);
		});
		if (!ok)
			*err = imap.err;
	}, [name, out, err, maxuid, quiet] {
		if (name == cur) {
			if (!err->empty()) {
				if (quiet)
					status("Couldn't get mail: " + *err);
				else
					say_failed("Couldn't get mail", *err);
			} else {
				int n = 0;
				for (size_t i = 0; i < out->size(); i++)
					if ((*out)[i].uid > maxuid && msg_index((*out)[i].uid) < 0) {
						msgs.push_back((*out)[i]);
						n++;
					}
				if (n) {
					sort_msgs();
					list_fill();
					if (low_seq == 0)
						low_seq = 1;
				}
				char b[64];
				if (n)
					snprintf(b, sizeof b, "%d new message%s.", n, n == 1 ? "" : "s");
				else
					snprintf(b, sizeof b, "No new mail.");
				status(quiet && !n ? "" : b);
				if (n && quiet)
					nug_beep();
			}
		}
		delete out;
		delete err;
	});
}

static void check_timer(void *)
{
	if (!pending && !cur.empty() && !acc.email.empty())
		mail_get(true);
	Fl::repeat_timeout(300.0, check_timer);
}

// ---- a message shown ----

static bool displayable(const Part &p)
{
	if (p.type == "multipart") {
		for (size_t i = 0; i < p.kids.size(); i++)
			if (displayable(p.kids[i]))
				return true;
		return false;
	}
	return p.type == "text" && (p.subtype == "plain" || p.subtype == "html") && p.disp != "attachment";
}

static bool has_html(const Part &p)
{
	if (p.type == "multipart") {
		for (size_t i = 0; i < p.kids.size(); i++)
			if (has_html(p.kids[i]))
				return true;
		return false;
	}
	return p.type == "text" && p.subtype == "html";
}

// what's shown (in order) and what's attached
static void collect(const Part &p, vector<Part> &show, vector<Part> &atts)
{
	if (p.type == "multipart") {
		if (p.subtype == "alternative" && !p.kids.empty()) {
			const Part *best = NULL;
			for (size_t i = 0; i < p.kids.size(); i++)
				if (has_html(p.kids[i]) && displayable(p.kids[i]))
					best = &p.kids[i];
			if (!best)
				for (size_t i = 0; i < p.kids.size(); i++)
					if (displayable(p.kids[i]))
						best = &p.kids[i];
			if (best)
				collect(*best, show, atts);
			return;
		}
		if (p.subtype == "related" && !p.kids.empty()) {
			collect(p.kids[0], show, atts);
			for (size_t i = 1; i < p.kids.size(); i++)
				if (p.kids[i].disp == "attachment")
					atts.push_back(p.kids[i]);
			return;
		}
		for (size_t i = 0; i < p.kids.size(); i++)
			collect(p.kids[i], show, atts);
		return;
	}
	if (displayable(p) && (p.name.empty() || p.disp == "inline"))
		show.push_back(p);
	else
		atts.push_back(p);
}

static string size_show(unsigned n)
{
	char b[24];
	if (n < 1024)
		snprintf(b, sizeof b, "%u bytes", n);
	else if (n < 1024 * 1024)
		snprintf(b, sizeof b, "%u KB", (n + 512) / 1024);
	else
		snprintf(b, sizeof b, "%.1f MB", n / 1048576.0);
	return b;
}

static string addrs_html(const string &h)
{
	vector<Addr> a = parse_addrs(h);
	string r;
	for (size_t i = 0; i < a.size(); i++) {
		if (i)
			r += ", ";
		r += a[i].name.empty() ? html_esc(a[i].mbox)
				       : html_esc(a[i].name) + " &lt;" + html_esc(a[i].mbox) + "&gt;";
	}
	return r;
}

// (the worker's: the message's parts fetched, made into what's shown)
static bool message_fetch(unsigned uid, const MsgInfo &m, Shown &s)
{
	Part top;
	if (!imap.structure(uid, top))
		return false;
	vector<Part> show;
	collect(top, show, s.atts);
	string body, text;
	for (size_t i = 0; i < show.size(); i++) {
		string raw;
		if (!imap.body_part(uid, show[i].id, raw))
			return false;
		string t = to_utf8(cte_decode(raw, show[i].enc), show[i].charset);
		if (!body.empty())
			body += "<hr>";
		if (show[i].subtype == "html") {
			s.orig += t;
			body += html_clean(t);
			text += html_to_text(t) + "\n";
		} else {
			body += text_to_html(t);
			text += t + "\n";
		}
	}
	string h = "<font size=\"2\"><b>From:</b> " + addrs_html(m.from) + "<br>";
	if (!m.to.empty())
		h += "<b>To:</b> " + addrs_html(m.to) + "<br>";
	if (!m.cc.empty())
		h += "<b>Cc:</b> " + addrs_html(m.cc) + "<br>";
	h += "<b>Date:</b> " + html_esc(m.date) + "<br>";
	h += "<b>Subject:</b> " + html_esc(m.subject.empty() ? "(no subject)" : m.subject);
	if (!s.atts.empty()) {
		h += "<br><b>Attached:</b> ";
		for (size_t i = 0; i < s.atts.size(); i++) {
			const Part &a = s.atts[i];
			string nm = a.name.empty() ? a.type + "/" + a.subtype : a.name;
			h += (i ? ", " : "") + string("<a href=\"att:") + a.id + "\">" + html_esc(nm) +
			     "</a> (" + size_show(a.size * 3 / 4 > 0 && a.enc == "base64" ? a.size * 3 / 4 : a.size) + ")";
		}
	}
	h += "</font><hr>";
	s.html = h + (body.empty() ? "<p><i>(nothing to show)</i></p>" : body);
	s.text = text;
	return true;
}

static void message_show(unsigned uid)
{
	int i = msg_index(uid);
	if (i < 0)
		return;
	shown_uid = uid;
	buttons_update();
	std::map<unsigned, Shown>::iterator c = cache.find(uid);
	if (c != cache.end()) {
		view->value(c->second.html.c_str());
		return;
	}
	view->value("<p><font color=\"#808080\">Getting the message...</font></p>");
	MsgInfo m = msgs[i];
	string name = cur;
	Shown *s = new Shown;
	string *err = new string;
	bool mark = !m.seen;
	submit([name, uid, m, s, err, mark] {
		bool ok = with(name, [&] {
			*s = Shown();
			return message_fetch(uid, m, *s) && (!mark || imap.store(uid, true, "\\Seen"));
		});
		if (!ok)
			*err = imap.err;
	}, [name, uid, s, err] {
		if (name == cur) {
			if (!err->empty()) {
				if (shown_uid == uid)
					view->value(("<p>Couldn't get the message: " + html_esc(*err) + "</p>").c_str());
			} else {
				if (cache.size() > 40)
					cache.clear();
				cache[uid] = *s;
				int k = msg_index(uid);
				if (k >= 0 && !msgs[k].seen) {
					msgs[k].seen = true;
					list_row(k);
				}
				if (shown_uid == uid)
					view->value(s->html.c_str());
			}
		}
		delete s;
		delete err;
	});
}

// ---- organizing ----

static void msg_remove_shown(unsigned uid)
{
	int i = msg_index(uid);
	if (i < 0)
		return;
	msgs.erase(msgs.begin() + i);
	cache.erase(uid);
	list_fill();
	// (the next one shown: as Mail does)
	if (!msgs.empty()) {
		int k = i < (int)msgs.size() ? i : (int)msgs.size() - 1;
		list->select(k + 1);
		message_show(msgs[k].uid);
	} else
		view_blank();
	buttons_update();
}

static void move_to(unsigned uid, const string &to, const char *verb)
{
	string name = cur;
	string *err = new string;
	msg_remove_shown(uid);
	submit([name, uid, to, err] {
		if (!with(name, [&] { return imap.move(uid, to); }))
			*err = imap.err;
	}, [name, err, verb] {
		if (!err->empty()) {
			say_failed(string("Couldn't ") + verb + " the message", *err);
			if (name == cur)
				folder_load(cur);
		}
		delete err;
	});
}

static void delete_msg()
{
	MsgInfo *m = selected_msg();
	if (!m)
		return;
	unsigned uid = m->uid;
	const Folder *tr = folder_by_special("\\Trash");
	if (tr && tr->name != cur) {
		move_to(uid, tr->name, "delete");
		return;
	}
	if (!nug_ask("Delete this message for good?", "Cancel", "Delete"))
		return;
	string name = cur;
	string *err = new string;
	msg_remove_shown(uid);
	submit([name, uid, err] {
		if (!with(name, [&] { return imap.store(uid, true, "\\Deleted") && imap.expunge_uid(uid); }))
			*err = imap.err;
	}, [err] {
		if (!err->empty())
			say_failed("Couldn't delete the message", *err);
		delete err;
	});
}

static void archive_msg()
{
	MsgInfo *m = selected_msg();
	const Folder *ar = acc.gmail() ? folder_by_special("\\All") : folder_by_special("\\Archive");
	if (!m || !ar || ar->name == cur)
		return;
	move_to(m->uid, ar->name, "archive");
}

static void flag_set(const char *flag, bool on)
{
	MsgInfo *m = selected_msg();
	if (!m)
		return;
	unsigned uid = m->uid;
	if (!strcmp(flag, "\\Seen"))
		m->seen = on;
	else
		m->flagged = on;
	list_row(list->value() - 1);
	string name = cur;
	string *err = new string;
	submit([name, uid, flag, on, err] {
		if (!with(name, [&] { return imap.store(uid, on, flag); }))
			*err = imap.err;
	}, [err] {
		if (!err->empty())
			say_failed("Couldn't mark the message", *err);
		delete err;
	});
	buttons_update();
}

// ---- compose ----

struct Compose {
	Fl_Window *w;
	Fl_Input *to, *cc, *subj;
	Fl_Text_Editor *ed;
	Fl_Text_Buffer *buf;
	Fl_Button *send_b;
	string inreplyto, refs, folder;
	unsigned reply_uid;
	bool sending;
};
static vector<Compose *> composes;

static void compose_close(Compose *c)
{
	for (size_t i = 0; i < composes.size(); i++)
		if (composes[i] == c)
			composes.erase(composes.begin() + i);
	c->w->hide();
	Fl::delete_widget(c->w);
	delete c;		// (its buffer: the editor's, gone with it)
}

static void compose_close_cb(Fl_Widget *, void *d)
{
	Compose *c = (Compose *)d;
	if (c->sending)
		return;
	if ((c->buf->length() > 0 || c->subj->size() > 0) &&
	    !nug_ask("Close without sending?", "Cancel", "Close"))
		return;
	compose_close(c);
}

static string message_id()
{
	string dom = acc.email.substr(acc.email.find('@') + 1);
	if (dom.empty() || dom == acc.email)
		dom = "nugget.local";
	char b[80];
	snprintf(b, sizeof b, "<%lx.%x.%d@", (long)time(NULL), (unsigned)random(), getpid());
	return b + dom + ">";
}

static void compose_send(Compose *c)
{
	if (c->sending)
		return;
	vector<Addr> to = parse_addrs(c->to->value()), cc = parse_addrs(c->cc->value());
	if (to.empty() && cc.empty()) {
		nug_alert("Who is it to? Fill in To: first.");
		return;
	}
	vector<string> rcpts;
	for (size_t i = 0; i < to.size(); i++)
		rcpts.push_back(to[i].mbox);
	for (size_t i = 0; i < cc.size(); i++)
		rcpts.push_back(cc[i].mbox);
	for (size_t i = 0; i < rcpts.size(); i++)
		if (rcpts[i].find('@') == string::npos) {
			nug_alert("\"%s\" isn't an email address.", rcpts[i].c_str());
			return;
		}
	char *t = c->buf->text();
	string body = t;
	free(t);
	string from = acc.name.empty() ? acc.email
		     : header_encode(acc.name) == acc.name ? "\"" + acc.name + "\" <" + acc.email + ">"
							       : header_encode(acc.name) + " <" + acc.email + ">";
	string m = "Date: " + rfc_date(time(NULL)) + "\r\nFrom: " + from + "\r\n";
	if (*c->to->value())
		m += "To: " + string(c->to->value()) + "\r\n";
	if (*c->cc->value())
		m += "Cc: " + string(c->cc->value()) + "\r\n";
	m += "Subject: " + header_encode(c->subj->value()) + "\r\n";
	m += "Message-ID: " + message_id() + "\r\n";
	if (!c->inreplyto.empty())
		m += "In-Reply-To: " + c->inreplyto + "\r\nReferences: " +
		     (c->refs.empty() ? "" : c->refs + "\r\n ") + c->inreplyto + "\r\n";
	m += "MIME-Version: 1.0\r\nContent-Type: text/plain; charset=utf-8\r\n";
	m += "User-Agent: NugMail/" VERSION " (Nugget Linux)\r\n";
	if (needs_qp(body))
		m += "Content-Transfer-Encoding: quoted-printable\r\n\r\n" + qp_encode(body);
	else {
		m += "Content-Transfer-Encoding: 7bit\r\n\r\n";
		for (size_t i = 0; i < body.size(); i++) {
			if (body[i] == '\n')
				m += '\r';
			if (body[i] != '\r')
				m += body[i];
		}
	}
	if (m.size() < 2 || m.compare(m.size() - 2, 2, "\r\n"))
		m += "\r\n";
	c->sending = true;
	c->send_b->deactivate();
	c->w->copy_label("Sending...");
	status("Sending...");
	const Folder *sent = folder_by_special("\\Sent");
	string sent_name = sent && !acc.gmail() ? sent->name : "";	// (Gmail keeps its own copy)
	unsigned ruid = c->reply_uid;
	string rfolder = c->folder;
	string *err = new string;
	Account a = acc;
	submit([a, rcpts, m, sent_name, ruid, rfolder, err] {
		wstatus("Sending to " + a.smtp_host + "...");
		if (!smtp_send(a.smtp_host, a.smtp_port, a.smtp_sec, a.verify, a.user.empty() ? a.email : a.user,
			       a.pass, a.email, rcpts, m, *err))
			return;
		if (!sent_name.empty())
			with("", [&] { return imap.append(sent_name, "\\Seen", m); });
		if (ruid && !rfolder.empty())
			with(rfolder, [&] { return imap.store(ruid, true, "\\Answered"); });
	}, [c, err, ruid, rfolder] {
		if (!err->empty()) {
			c->sending = false;
			c->send_b->activate();
			c->w->copy_label("New Message");
			say_failed("Couldn't send the message", *err);
		} else {
			status("Sent.");
			compose_close(c);
			if (rfolder == cur) {
				int k = msg_index(ruid);
				if (k >= 0) {
					msgs[k].answered = true;
					list_row(k);
				}
			}
		}
		delete err;
	});
}

static void compose_send_cb(Fl_Widget *, void *d) { compose_send((Compose *)d); }

static Compose *compose_open(const string &to, const string &cc, const string &subj, const string &body)
{
	Compose *c = new Compose;
	c->reply_uid = 0;
	c->sending = false;
	int W = 470, H = 250;
	c->w = new Fl_Window(W, H, "New Message");
	c->w->callback(compose_close_cb, c);
	int L = 66;
	c->to = new Fl_Input(L, 6, W - L - 82, 20, "To:");
	c->send_b = new Nug_Button(W - 70, 6, 62, 20, "Send");
	c->send_b->callback(compose_send_cb, c);
	c->cc = new Fl_Input(L, 30, W - L - 8, 20, "Cc:");
	c->subj = new Fl_Input(L, 54, W - L - 8, 20, "Subject:");
	Fl_Input *ins[] = { c->to, c->cc, c->subj };
	for (int i = 0; i < 3; i++) {
		ins[i]->box(NUG_FRAME_BOX);
		ins[i]->textsize(12);
	}
	c->buf = new Fl_Text_Buffer;
	c->ed = new Fl_Text_Editor(0, 80, W, H - 80);
	c->ed->box(NUG_FRAME_BOX);
	c->ed->buffer(c->buf);
	c->ed->textfont(NUG_TEXT_FONT);
	c->ed->textsize(12);
	c->ed->wrap_mode(Fl_Text_Display::WRAP_AT_BOUNDS, 0);
	c->w->resizable(c->ed);
	c->w->end();
	c->to->value(to.c_str());
	c->cc->value(cc.c_str());
	c->subj->value(subj.c_str());
	c->buf->text(body.c_str());
	c->w->show();
	if (to.empty())
		c->to->take_focus();
	else {
		c->ed->take_focus();
		c->ed->insert_position(0);
	}
	composes.push_back(c);
	return c;
}

static string re(const string &s, const char *pre)
{
	string l = lower(s);
	if (!l.compare(0, strlen(pre), lower(pre)))
		return s;
	return string(pre) + s;
}

static string quoted(const string &text, const MsgInfo &m)
{
	vector<Addr> f = parse_addrs(m.from);
	string r = "\n\nOn " + m.date + ", " + (f.empty() ? "someone" : addr_show(f[0])) + " wrote:\n";
	size_t i = 0;
	string t = trim(text);
	while (i <= t.size()) {
		size_t e = t.find('\n', i);
		if (e == string::npos)
			e = t.size();
		string line = t.substr(i, e - i);
		if (!line.empty() && line[line.size() - 1] == '\r')
			line.erase(line.size() - 1);
		r += (line.empty() || line[0] == '>') ? ">" + line + "\n" : "> " + line + "\n";
		i = e + 1;
	}
	return r;
}

static bool mine(const string &mbox)
{
	return !strcasecmp(mbox.c_str(), acc.email.c_str());
}

static void reply(bool all, bool fwd)
{
	MsgInfo *mp = selected_msg();
	if (!mp)
		return;
	MsgInfo m = *mp;
	std::map<unsigned, Shown>::iterator c = cache.find(m.uid);
	string text = c != cache.end() ? c->second.text : "";
	if (fwd) {
		string b = "\n\n---------- Forwarded message ----------\nFrom: " + header_decode(m.from) +
			   "\nDate: " + m.date + "\nSubject: " + m.subject + "\nTo: " + header_decode(m.to) +
			   "\n\n" + trim(text) + "\n";
		Compose *k = compose_open("", "", re(m.subject, "Fwd: "), b);
		(void)k;
		return;
	}
	vector<Addr> to = parse_addrs(!m.replyto.empty() ? m.replyto : m.from);
	if (is_sent_like())
		to = parse_addrs(m.to);
	string tos, ccs;
	for (size_t i = 0; i < to.size(); i++)
		tos += (i ? ", " : "") + to[i].mbox;
	if (all) {
		vector<Addr> more = parse_addrs(m.to + (m.cc.empty() ? "" : ", " + m.cc));
		for (size_t i = 0; i < more.size(); i++) {
			if (mine(more[i].mbox) || tos.find(more[i].mbox) != string::npos ||
			    ccs.find(more[i].mbox) != string::npos)
				continue;
			ccs += (ccs.empty() ? "" : ", ") + more[i].mbox;
		}
	}
	Compose *k = compose_open(tos, ccs, re(m.subject, "Re: "), quoted(text, m));
	k->inreplyto = m.msgid;
	k->refs = m.refs;
	k->reply_uid = m.uid;
	k->folder = cur;
}

// ---- the account's settings ----

static Fl_Window *acct_w;
static Fl_Choice *a_prov, *a_isec, *a_ssec;
static Fl_Input *a_name, *a_email, *a_user, *a_ihost, *a_shost;
static Fl_Secret_Input *a_pass;
static Fl_Int_Input *a_iport, *a_sport;
static Nug_Check *a_verify;
static Fl_Box *a_note;

// the providers: their servers, and what to do first (each wants an app
// password: a password just for a mail app, made on their website).
// (Outlook.com isn't here: it takes no password, only Microsoft's own
// sign-in, OAuth.)
static const struct Provider {
	const char *name, *ihost, *shost;
	int iport, isec, sport, ssec;
	const char *note;
} PROVIDERS[] = {
	{ "Gmail", "imap.gmail.com", "smtp.gmail.com", 993, 1, 465, 1,
	  "Turn on 2-Step Verification, then make an app password "
	  "(myaccount.google.com/apppasswords) and use it here." },
	{ "iCloud Mail", "imap.mail.me.com", "smtp.mail.me.com", 993, 1, 587, 2,
	  "Make an app-specific password (account.apple.com, "
	  "Sign-In and Security) and use it here." },
	{ "Yahoo Mail", "imap.mail.yahoo.com", "smtp.mail.yahoo.com", 993, 1, 465, 1,
	  "Make an app password (Account Info, Account Security) "
	  "and use it here." },
	{ "AOL Mail", "imap.aol.com", "smtp.aol.com", 993, 1, 465, 1,
	  "Make an app password (Account Info, Account Security) "
	  "and use it here." },
	{ "Fastmail", "imap.fastmail.com", "smtp.fastmail.com", 993, 1, 465, 1,
	  "Make an app password (Settings, Privacy && Security) "
	  "and use it here." },
	{ "Zoho Mail", "imap.zoho.com", "smtp.zoho.com", 993, 1, 465, 1,
	  "Turn IMAP on in Zoho's mail settings. In Europe the "
	  "servers are imap.zoho.eu and smtp.zoho.eu." },
	{ "GMX", "imap.gmx.com", "mail.gmx.com", 993, 1, 587, 2,
	  "Turn IMAP on in GMX's settings (POP3 && IMAP). For gmx.net "
	  "the servers are imap.gmx.net and mail.gmx.net." },
	{ "mail.com", "imap.mail.com", "smtp.mail.com", 993, 1, 587, 2,
	  "Turn IMAP on in mail.com's settings (POP3 && IMAP)." },
	{ "Other", "", "", 993, 1, 465, 1,
	  "Any IMAP and SMTP server: as your provider says." },
};
#define NPROV ((int)(sizeof PROVIDERS / sizeof PROVIDERS[0]))

static int provider_index(const string &n)
{
	for (int i = 0; i < NPROV; i++)
		if (n == PROVIDERS[i].name)
			return i;
	return NPROV - 1;
}

static void acct_preset(int p, bool fill = true)
{
	if (p < 0 || p >= NPROV)
		p = NPROV - 1;
	const Provider &v = PROVIDERS[p];
	a_note->label(v.note);
	a_note->redraw();
	if (!fill || !*v.ihost)
		return;
	char b[12];
	a_ihost->value(v.ihost);
	snprintf(b, sizeof b, "%d", v.iport);
	a_iport->value(b);
	a_isec->value(v.isec);
	a_shost->value(v.shost);
	snprintf(b, sizeof b, "%d", v.sport);
	a_sport->value(b);
	a_ssec->value(v.ssec);
	a_verify->value(1);
}

static void acct_prov_cb(Fl_Widget *, void *) { acct_preset(a_prov->value()); }

static void connect_all();

static void acct_save_cb(Fl_Widget *, void *)
{
	if (!strchr(a_email->value(), '@') || !*a_ihost->value() || !*a_shost->value()) {
		nug_alert("Fill in your email address and the servers.");
		return;
	}
	acc.provider = PROVIDERS[a_prov->value() >= 0 ? a_prov->value() : NPROV - 1].name;
	acc.name = a_name->value();
	acc.email = trim(a_email->value());
	acc.user = trim(a_user->value());
	acc.pass = a_pass->value();
	acc.imap_host = trim(a_ihost->value());
	acc.imap_port = atoi(a_iport->value());
	acc.imap_sec = a_isec->value();
	acc.smtp_host = trim(a_shost->value());
	acc.smtp_port = atoi(a_sport->value());
	acc.smtp_sec = a_ssec->value();
	acc.verify = a_verify->value() != 0;
	if (!prefs_save())
		nug_alert("Couldn't save the settings in %s.", prefs_path().c_str());
	acct_w->hide();
	connect_all();
}

static void acct_cancel_cb(Fl_Widget *, void *) { acct_w->hide(); }

static void acct_open()
{
	if (!acct_w) {
		int W = 470, H = 300, y = 10, L = 118, R = W - 14;
		acct_w = new Fl_Window(W, H, "Mail Account");
		a_prov = new Nug_Choice(L, y, 160, 20, "Mail:");
		for (int i = 0; i < NPROV; i++)
			a_prov->add(menu_esc(PROVIDERS[i].name).c_str());
		a_prov->callback(acct_prov_cb);
		y += 30;
		a_name = new Fl_Input(L, y, R - L, 20, "Your name:"); y += 24;
		a_email = new Fl_Input(L, y, R - L, 20, "Email address:"); y += 24;
		a_pass = new Fl_Secret_Input(L, y, R - L, 20, "Password:"); y += 24;
		a_user = new Fl_Input(L, y, R - L, 20, "User name:"); y += 30;
		a_user->tooltip("The email address, if left empty");
		a_ihost = new Fl_Input(L, y, 150, 20, "IMAP server:");
		a_iport = new Fl_Int_Input(L + 190, y, 50, 20, "Port:");
		a_isec = new Nug_Choice(R - 92, y, 92, 20);
		y += 24;
		a_shost = new Fl_Input(L, y, 150, 20, "SMTP server:");
		a_sport = new Fl_Int_Input(L + 190, y, 50, 20, "Port:");
		a_ssec = new Nug_Choice(R - 92, y, 92, 20);
		y += 28;
		a_isec->add("None|TLS|STARTTLS");
		a_ssec->add("None|TLS|STARTTLS");
		a_verify = new Nug_Check(L - 4, y, R - L, 20, "Check the servers' certificates");
		y += 26;
		a_note = new Fl_Box(14, y, W - 28, 34);
		a_note->align(FL_ALIGN_LEFT | FL_ALIGN_INSIDE | FL_ALIGN_TOP | FL_ALIGN_WRAP);
		Nug_Button *s = new Nug_Button(W - 14 - 74, H - 14 - 28, 74, 28, "Save", true);
		s->callback(acct_save_cb);
		Nug_Button *c = new Nug_Button(W - 14 - 74 - 12 - 66, H - 14 - 24, 66, 20, "Cancel");
		c->callback(acct_cancel_cb);
		Fl_Input *fs[] = { a_name, a_email, a_pass, a_user, a_ihost, a_iport, a_shost, a_sport };
		for (unsigned i = 0; i < sizeof fs / sizeof fs[0]; i++)
			fs[i]->box(NUG_FRAME_BOX);
		acct_w->end();
		acct_w->set_modal();
	}
	a_prov->value(provider_index(acc.provider));
	a_name->value(acc.name.c_str());
	a_email->value(acc.email.c_str());
	a_pass->value(acc.pass.c_str());
	a_user->value(acc.user.c_str());
	a_ihost->value(acc.imap_host.c_str());
	a_shost->value(acc.smtp_host.c_str());
	char b[12];
	snprintf(b, sizeof b, "%d", acc.imap_port);
	a_iport->value(b);
	snprintf(b, sizeof b, "%d", acc.smtp_port);
	a_sport->value(b);
	a_isec->value(acc.imap_sec);
	a_ssec->value(acc.smtp_sec);
	a_verify->value(acc.verify);
	acct_preset(provider_index(acc.provider), acc.imap_host.empty());
	acct_w->show();
}

// (the account, new or changed: the worker's copy, connected again)
static void connect_all()
{
	Account a = acc;
	submit([a] {
		imap.close();
		wacct = a;
	}, NULL);
	folders.clear();
	folders_load([] {
		const Folder *in = folder_named("INBOX");
		if (!in)
			for (size_t i = 0; i < folders.size(); i++)
				if (!strcasecmp(folders[i].name.c_str(), "INBOX"))
					in = &folders[i];
		folder_load(in ? in->name : folders.empty() ? "INBOX" : folders[0].name);
	});
}

// ---- links ----

static void save_attachment(const string &id)
{
	std::map<unsigned, Shown>::iterator c = cache.find(shown_uid);
	if (c == cache.end())
		return;
	const Part *p = NULL;
	for (size_t i = 0; i < c->second.atts.size(); i++)
		if (c->second.atts[i].id == id)
			p = &c->second.atts[i];
	if (!p)
		return;
	struct stat st;
	string dir = stat("/hd", &st) == 0 ? "/hd/" : string(getenv("HOME") ? getenv("HOME") : "/root") + "/";
	string nm = p->name.empty() ? "attachment" : p->name;
	for (size_t i = 0; i < nm.size(); i++)
		if (nm[i] == '/')
			nm[i] = '-';
	const char *to = nug_input("Save the attachment as:", (dir + nm).c_str(), "Save");
	if (!to)
		return;
	string path = to, enc = p->enc, name = cur;
	unsigned uid = shown_uid;
	string *err = new string;
	status("Saving " + nm + "...");
	submit([name, uid, id, enc, path, err] {
		string raw;
		if (!with(name, [&] { return imap.body_part(uid, id, raw); })) {
			*err = imap.err;
			return;
		}
		string data = cte_decode(raw, enc);
		FILE *f = fopen(path.c_str(), "wb");
		if (!f || fwrite(data.data(), 1, data.size(), f) != data.size())
			*err = "Couldn't write " + path + ".";
		if (f)
			fclose(f);
	}, [err, path] {
		if (!err->empty())
			say_failed("Couldn't save the attachment", *err);
		else
			status("Saved " + path + ".");
		delete err;
	});
}

static void dillo_open(const string &url)
{
	struct stat st;
	if (stat("/apps/Dillo", &st)) {
		nug_alert("Dillo isn't here (/apps/Dillo).");
		return;
	}
	nug_launch(("/apps/Dillo\t" + url).c_str());
	status("Opening it in Dillo...");
}

static const char *link_cb(Fl_Widget *, const char *uri)
{
	string u = uri ? uri : "";
	if (!u.compare(0, 4, "att:"))
		save_attachment(u.substr(4));
	else if (!strncasecmp(u.c_str(), "mailto:", 7)) {
		string a = u.substr(7), subj;
		size_t qm = a.find('?');
		if (qm != string::npos) {
			string qs = a.substr(qm + 1);
			a.erase(qm);
			subj = qp_decode(param(";" + qs, "subject"));	// (roughly: %xx left)
		}
		compose_open(a, "", subj, "");
	} else if (!strncasecmp(u.c_str(), "http:", 5) || !strncasecmp(u.c_str(), "https:", 6))
		dillo_open(u);
	return NULL;		// (Fl_Help_View goes nowhere itself)
}

static void open_in_dillo()
{
	std::map<unsigned, Shown>::iterator c = cache.find(shown_uid);
	if (c == cache.end())
		return;
	char path[64];
	snprintf(path, sizeof path, "/tmp/nugmail-%u.html", shown_uid);
	FILE *f = fopen(path, "w");
	if (!f)
		return;
	string h = c->second.orig.empty() ? c->second.html : c->second.orig;
	fputs("<meta charset=\"utf-8\">\n", f);
	fwrite(h.data(), 1, h.size(), f);
	fclose(f);
	dillo_open(string("file://") + path);
}

// ---- folders made, renamed, deleted ----

static string folder_ask(const char *q, const char *def)
{
	const char *r = nug_input(q, def);
	return r ? trim(r) : "";
}

static void folder_job(std::function<bool()> f, const char *what, std::function<void()> then)
{
	string *err = new string;
	submit([f, err] {
		if (!with("", f))
			*err = imap.err;
	}, [err, what, then] {
		if (!err->empty())
			say_failed(what, *err);
		else
			folders_load(then);
		delete err;
	});
}

static void folder_new()
{
	string n = folder_ask("A new folder's name:", "");
	if (n.empty())
		return;
	string m = mutf7_encode(n);
	folder_job([m] { return imap.create(m); }, "Couldn't make the folder", NULL);
}

static void folder_rename()
{
	const Folder *f = folder_named(cur);
	if (!f || f->name == "INBOX" || !f->special.empty()) {
		nug_alert("This folder can't be renamed.");
		return;
	}
	string n = folder_ask("The folder's new name:", f->show.c_str());
	if (n.empty() || n == f->show)
		return;
	string from = f->name, to = mutf7_encode(n);
	submit([] { imap.close(); }, NULL);	// (unselected first: some servers mind)
	folder_job([from, to] { return imap.rename(from, to); }, "Couldn't rename the folder",
		   [to] { folder_load(to); });
}

static void folder_delete()
{
	const Folder *f = folder_named(cur);
	if (!f || f->name == "INBOX" || !f->special.empty()) {
		nug_alert("This folder can't be deleted.");
		return;
	}
	string q = "Delete the folder \"" + folder_show(*f) + "\" and every message in it?";
	if (!nug_ask(q.c_str(), "Cancel", "Delete"))
		return;
	string name = f->name;
	submit([] { imap.close(); }, NULL);
	folder_job([name] { return imap.remove(name); }, "Couldn't delete the folder", [] { folder_load("INBOX"); });
}

// ---- the window: its buttons, its menus ----

enum { C_NEW, C_GET, C_ACCOUNT, C_REPLY, C_REPLYALL, C_FORWARD, C_ARCHIVE, C_DELETE, C_UNREAD,
       C_FLAG, C_DILLO, C_FNEW, C_FRENAME, C_FDELETE, C_SEND, C_MOVE };

static Fl_Widget *b_reply, *b_replyall, *b_fwd, *b_delete;

static void buttons_update()
{
	MsgInfo *m = selected_msg();
	Fl_Widget *bs[] = { b_reply, b_replyall, b_fwd, b_delete };
	for (unsigned i = 0; i < sizeof bs / sizeof bs[0]; i++)
		if (m)
			bs[i]->activate();
		else
			bs[i]->deactivate();
	const Folder *ar = acc.gmail() ? folder_by_special("\\All") : folder_by_special("\\Archive");
	if (m && ar && ar->name != cur)
		archive_b->activate();
	else
		archive_b->deactivate();
	if (!bar)
		return;
	static const char *need[] = { "Message/Reply", "Message/Reply All", "Message/Forward",
				      "Message/Archive", "Message/Move To...", "Message/Delete",
				      "Message/Mark as Unread",
				      "Message/Flag", "Message/Open in Dillo", 0 };
	for (int i = 0; need[i]; i++) {
		Fl_Menu_Item *it = (Fl_Menu_Item *)bar->find_item(need[i]);
		if (it) {
			if (m)
				it->activate();
			else
				it->deactivate();
		}
	}
	Fl_Menu_Item *fl = (Fl_Menu_Item *)bar->find_item("Message/Flag");
	if (fl) {
		if (m && m->flagged)
			fl->set();
		else
			fl->clear();
	}
	bar->update();
}

static Compose *front_compose()
{
	Fl_Window *f = Fl::first_window();
	for (size_t i = 0; i < composes.size(); i++)
		if (composes[i]->w == f)
			return composes[i];
	return NULL;
}

static void command(int c)
{
	MsgInfo *m = selected_msg();
	switch (c) {
	case C_NEW: compose_open("", "", "", ""); break;
	case C_GET: mail_get(false); break;
	case C_ACCOUNT: acct_open(); break;
	case C_REPLY: reply(false, false); break;
	case C_REPLYALL: reply(true, false); break;
	case C_FORWARD: reply(false, true); break;
	case C_ARCHIVE: archive_msg(); break;
	case C_DELETE: delete_msg(); break;
	case C_UNREAD: if (m) flag_set("\\Seen", !m->seen); break;
	case C_FLAG: if (m) flag_set("\\Flagged", !m->flagged); break;
	case C_DILLO: open_in_dillo(); break;
	case C_MOVE: move_ask(); break;
	case C_FNEW: folder_new(); break;
	case C_FRENAME: folder_rename(); break;
	case C_FDELETE: folder_delete(); break;
	case C_SEND: {
		Compose *k = front_compose();
		if (k)
			compose_send(k);
		break;
	}
	}
}

static void cmd_cb(Fl_Widget *, void *d) { command((int)(long)d); }

static void menus_make()
{
	static const struct { const char *label; int key, cmd, divider; } m[] = {
		{ "File/New Message", FL_CTRL + 'n', C_NEW, 0 },
		{ "File/Send Message", FL_CTRL + 'd', C_SEND, 0 },
		{ "File/Get Mail", FL_CTRL + 'g', C_GET, 1 },
		{ "File/Account Settings...", 0, C_ACCOUNT, 1 },
		{ "Message/Reply", FL_CTRL + 'r', C_REPLY, 0 },
		{ "Message/Reply All", 0, C_REPLYALL, 0 },
		{ "Message/Forward", 0, C_FORWARD, 1 },
		{ "Message/Archive", 0, C_ARCHIVE, 0 },
		{ "Message/Move To...", 0, C_MOVE, 0 },
		{ "Message/Delete", 0, C_DELETE, 1 },
		{ "Message/Mark as Unread", FL_CTRL + 'u', C_UNREAD, 0 },
		{ "Message/Flag", FL_CTRL + 'l', C_FLAG, 1 },
		{ "Message/Open in Dillo", 0, C_DILLO, 0 },
		{ "Mailbox/New Folder...", 0, C_FNEW, 0 },
		{ "Mailbox/Rename Folder...", 0, C_FRENAME, 0 },
		{ "Mailbox/Delete Folder...", 0, C_FDELETE, 0 },
	};
	Fl_Group *g = Fl_Group::current();
	Fl_Group::current(NULL);
	bar = new Fl_Sys_Menu_Bar(0, 0, 0, 0);
	Fl_Group::current(g);
	for (unsigned i = 0; i < sizeof m / sizeof m[0]; i++)
		bar->add(m[i].label, m[i].key, cmd_cb, (void *)(long)m[i].cmd,
			 (m[i].divider ? FL_MENU_DIVIDER : 0) | (m[i].cmd == C_FLAG ? FL_MENU_TOGGLE : 0));
}

// the list: W and S (and J, K) as the arrows (the Plus's keyboard has none); Delete
class MsgList : public Fl_Hold_Browser {
public:
	MsgList(int x, int y, int w, int h) : Fl_Hold_Browser(x, y, w, h) {}
	int handle(int e) FL_OVERRIDE {
		if (e == FL_KEYBOARD && !(Fl::event_state() & (FL_CTRL | FL_META | FL_ALT))) {
			int k = Fl::event_key(), v = value();
			if (k == 'w' || k == 'k') {
				if (v > 1) {
					select(v - 1);
					make_visible(v - 1);
					do_callback();
				}
				return 1;
			}
			if (k == 's' || k == 'j') {
				if (v < size()) {
					select(v + 1);
					make_visible(v + 1);
					do_callback();
				}
				return 1;
			}
			if (k == FL_Delete || k == FL_BackSpace) {
				command(C_DELETE);
				return 1;
			}
			if (k == FL_Enter || k == FL_KP_Enter) {
				command(C_REPLY);
				return 1;
			}
		}
		return Fl_Hold_Browser::handle(e);
	}
	void make_visible(int line) {
		if (line < topline())
			topline(line);
		else if (!displayed(line))
			bottomline(line);
	}
};

static void list_cb(Fl_Widget *, void *)
{
	int v = list->value();
	if (v < 1)
		return;
	if (v == (int)msgs.size() + 1 && low_seq > 1) {
		list->deselect();
		older_load();
		return;
	}
	if (v <= (int)msgs.size() && msgs[v - 1].uid != shown_uid)
		message_show(msgs[v - 1].uid);
	buttons_update();
}

static void folder_cb(Fl_Widget *, void *)
{
	const Fl_Menu_Item *it = folder_ch->mvalue();
	if (!it)
		return;
	long i = (long)it->user_data();
	if (i >= 0 && i < (long)folders.size() && folders[i].name != cur)
		folder_load(folders[i].name);
}

// Message > Move To...: the folders in a pop-up menu, in an alert
static void move_ask()
{
	MsgInfo *m = selected_msg();
	if (!m)
		return;
	unsigned uid = m->uid;
	int W = 300, H = 106;
	Fl_Window *w = new Fl_Window(W, H, "Move To");
	Fl_Box *t = new Fl_Box(16, 12, W - 32, 18, "Move the message to:");
	t->align(FL_ALIGN_LEFT | FL_ALIGN_INSIDE);
	Nug_Choice *ch = new Nug_Choice(16, 36, W - 32, 20);
	for (size_t i = 0; i < folders.size(); i++)
		if (!folders[i].noselect && folders[i].name != cur)
			ch->add(menu_esc(folder_show(folders[i])).c_str(), 0, NULL, (void *)(long)i);
	ch->value(0);
	static int done;
	done = -1;
	Nug_Button *ok = new Nug_Button(W - 16 - 74, H - 14 - 28, 74, 28, "Move", true);
	ok->callback([](Fl_Widget *, void *) { done = 1; });
	Nug_Button *no = new Nug_Button(W - 16 - 74 - 12 - 66, H - 14 - 24, 66, 20, "Cancel");
	no->callback([](Fl_Widget *, void *) { done = 0; });
	w->callback([](Fl_Widget *, void *) { done = 0; });
	w->end();
	w->set_modal();
	w->show();
	while (done < 0 && w->shown())
		Fl::wait();
	const Fl_Menu_Item *it = ch->mvalue();
	long i = it ? (long)it->user_data() : -1;
	w->hide();
	Fl::delete_widget(w);
	if (done == 1 && i >= 0 && i < (long)folders.size())
		move_to(uid, folders[i].name, "move");
}

static void main_close_cb(Fl_Widget *, void *)
{
	for (size_t i = 0; i < composes.size(); i++)
		if (composes[i]->sending) {
			nug_alert("A message is still being sent.");
			return;
		}
	exit(0);
}

extern "C" const char *nugfltk_about(void)
{
	return "NugMail " VERSION "\n"
	       "Email for Nugget Linux: IMAP to read and\n"
	       "organize, SMTP to send. Gmail, iCloud, Yahoo,\n"
	       "AOL, Fastmail, Zoho, GMX, mail.com (each with\n"
	       "an app password), or any IMAP server.\n"
	       "\n"
	       "TLS by Mbed TLS, its curves and RSA in\n"
	       "68030 code of our own; the window by FLTK.\n"
	       "HTML mail shown plainly, or in Dillo whole.";
}

// (a test's: NUGMAIL_PROF=file -- the program counter sampled while keys
// are typed, for finding where the time goes)
#include <sys/time.h>
#include <ucontext.h>
static FILE *prof_f;
static void prof_sig(int, siginfo_t *, void *uc)
{
	unsigned long pc = ((ucontext_t *)uc)->uc_mcontext.gregs[16];
	if (prof_f)
		fwrite(&pc, sizeof pc, 1, prof_f);
}
static void prof_on()
{
	const char *f = getenv("NUGMAIL_PROF");
	if (!f || !(prof_f = fopen(f, "wb")))
		return;
	struct sigaction sa = {};
	sa.sa_sigaction = prof_sig;
	sa.sa_flags = SA_SIGINFO | SA_RESTART;
	sigaction(SIGPROF, &sa, NULL);
	struct itimerval it = { { 0, 1000 }, { 0, 1000 } };
	setitimer(ITIMER_PROF, &it, NULL);
}
static void prof_off()
{
	struct itimerval it = {};
	setitimer(ITIMER_PROF, &it, NULL);
	if (prof_f)
		fclose(prof_f);
	prof_f = NULL;
}

// (a test's steps, NUGMAIL_TEST="show 1;reply;send;..." -- each when the
// worker's idle: under qemu, with no desktop to click in)
static vector<string> steps;
static void step_timer(void *)
{
	if (pending || steps.empty()) {
		if (!steps.empty())
			Fl::repeat_timeout(1.0, step_timer);
		return;
	}
	string st = steps.front(), arg;
	steps.erase(steps.begin());
	fprintf(stderr, "step: %s (status: %s)\n", st.c_str(), last_status.c_str());
	if (!st.compare(0, 7, "typeed ") || !st.compare(0, 7, "typeto ")) {
		arg = st.substr(7);
		st = st.substr(0, 6);
	}
	if (!st.compare(0, 5, "show ")) {
		int n = atoi(st.c_str() + 5);
		list->select(n);
		list_cb(list, NULL);
	} else if (!st.compare(0, 7, "folder ")) {
		folder_load(st.substr(7));
	} else if (st == "reply") command(C_REPLY);
	else if (st == "replyall") command(C_REPLYALL);
	else if (st == "forward") command(C_FORWARD);
	else if (st == "account")
		acct_open();
	else if (st == "moveask")
		move_ask();
	else if (st == "new") {
		Compose *c = compose_open("test@nugget.local", "", "Hello from NugMail \xc3\xa9", "Caf\xc3\xa9 body.\n.leading dot\n");
		(void)c;
	} else if ((st == "typeed" || st == "typeto") && !composes.empty()) {
		// (keys typed into the last message's text or its To, each timed:
		// its handling and the drawing after)
		Compose *c = composes.back();
		Fl_Widget *w = st == "typeed" ? (Fl_Widget *)c->ed : (Fl_Widget *)c->to;
		w->take_focus();
		Fl::flush();
		struct timespec a, b;
		prof_on();
		clock_gettime(CLOCK_MONOTONIC, &a);
		for (size_t i = 0; i < arg.size(); i++) {
			char k[2] = { arg[i], 0 };
			Fl::e_keysym = (unsigned char)arg[i];
			Fl::e_text = k;
			Fl::e_length = 1;
			Fl::handle(FL_KEYBOARD, c->w);
			Fl::flush();
		}
		clock_gettime(CLOCK_MONOTONIC, &b);
		prof_off();
		fprintf(stderr, "typed %zu keys in %s: %.2f ms a key\n", arg.size(), st.c_str(),
			((b.tv_sec - a.tv_sec) * 1e3 + (b.tv_nsec - a.tv_nsec) / 1e6) / (arg.size() ? arg.size() : 1));
	} else if (st == "send") {
		if (!composes.empty())
			compose_send(composes.back());
	} else if (st == "archive") command(C_ARCHIVE);
	else if (st == "delete") command(C_DELETE);
	else if (st == "flag") command(C_FLAG);
	else if (st == "unread") command(C_UNREAD);
	else if (st == "get") command(C_GET);
	else if (!st.compare(0, 5, "move ")) {
		MsgInfo *m = selected_msg();
		if (m)
			move_to(m->uid, st.substr(5), "move");
	} else if (!st.compare(0, 8, "mkfolder")) {
		string nm = st.substr(9);
		folder_job([nm] { return imap.create(mutf7_encode(nm)); }, "mk", NULL);
	} else if (st == "list") {
		for (size_t i = 0; i < msgs.size(); i++)
			fprintf(stderr, "  %u %s | %s | %s\n", msgs[i].uid, msgs[i].seen ? "seen" : "new",
				msgs[i].from.c_str(), msgs[i].subject.c_str());
		for (size_t i = 0; i < folders.size(); i++)
			fprintf(stderr, "  folder %s (%s) %s\n", folders[i].name.c_str(), folders[i].show.c_str(),
				folders[i].special.c_str());
	} else if (st == "html") {
		std::map<unsigned, Shown>::iterator c = cache.find(shown_uid);
		if (c != cache.end())
			fprintf(stderr, "%s\n---text---\n%s\n", c->second.html.c_str(), c->second.text.c_str());
		if (!composes.empty()) {
			char *t = composes.back()->buf->text();
			fprintf(stderr, "---compose to=%s cc=%s subj=%s---\n%s\n", composes.back()->to->value(),
				composes.back()->cc->value(), composes.back()->subj->value(), t);
			free(t);
		}
	} else if (st == "quit")
		exit(0);
	Fl::repeat_timeout(2.0, step_timer);
}

int main(int argc, char **argv)
{
	signal(SIGPIPE, SIG_IGN);
	srandom(time(NULL) ^ getpid());
	if (pipe(wake) < 0)
		return 1;
	fcntl(wake[0], F_SETFL, O_NONBLOCK);
	pthread_t th;
	pthread_attr_t at;
	pthread_attr_init(&at);
	pthread_attr_setstacksize(&at, 1024 * 1024);
	pthread_create(&th, &at, worker, NULL);

	nug_look();
	int W = 508, H = 280;
	win = new Fl_Double_Window(W, H, "NugMail");
	win->callback(main_close_cb);
	menus_make();
	int x = 4, bh = 20;
	struct { const char *l; int cmd; Fl_Widget **keep; } bs[] = {
		{ "Get Mail", C_GET, NULL }, { "New", C_NEW, NULL },
		{ "Reply", C_REPLY, &b_reply }, { "Reply All", C_REPLYALL, &b_replyall },
		{ "Forward", C_FORWARD, &b_fwd }, { "Archive", C_ARCHIVE, NULL },
		{ "Delete", C_DELETE, &b_delete },
	};
	fl_font(FL_HELVETICA, 12);
	for (unsigned i = 0; i < sizeof bs / sizeof bs[0]; i++) {
		int bw = (int)fl_width(bs[i].l) + 12;
		Nug_Button *b = new Nug_Button(x, 4, bw, bh, bs[i].l);
		b->callback(cmd_cb, (void *)(long)bs[i].cmd);
		if (bs[i].keep)
			*bs[i].keep = b;
		if (bs[i].cmd == C_ARCHIVE)
			archive_b = b;
		x += bw + 3;
	}
	folder_ch = new Nug_Choice(x + 3, 4, W - x - 7, bh);
	folder_ch->callback(folder_cb);
	Fl_Box *spring = new Fl_Box(x - 1, 4, 1, bh);	// (the buttons kept as they are)
	(void)spring;

	int ty = bh + 8, sh = 18;
	Fl_Tile *tile = new Fl_Tile(0, ty, W, H - ty - sh);
	list = new MsgList(0, ty, W, 96);
	list->box(NUG_FRAME_BOX);
	list->textsize(12);
	list->callback(list_cb);
	static int cols[] = { 12, 52, 130, 0 };
	list->column_widths(cols);
	list->column_char('\t');
	list->has_scrollbar(Fl_Browser_::VERTICAL);
	list->scrollbar.color(fl_rgb_color(128, 128, 128));	// (the Mac's gray track)
	view = new Fl_Help_View(0, ty + 96, W, H - ty - sh - 96);
	view->box(NUG_FRAME_BOX);
	view->textfont(NUG_TEXT_FONT);
	view->scrollbar()->color(fl_rgb_color(128, 128, 128));
	view->textsize(12);
	view->link(link_cb);
	tile->end();
	tile->resizable(view);
	statusbar = new Fl_Box(4, H - sh, W - 8, sh);
	statusbar->align(FL_ALIGN_LEFT | FL_ALIGN_INSIDE | FL_ALIGN_CLIP);
	win->resizable(tile);
	win->end();
	win->size_range(400, 200);
	win->show(argc, argv);
	Fl::add_fd(wake[0], FL_READ, wake_cb);
	buttons_update();

	prefs_load();
	if (acc.email.empty() || acc.imap_host.empty()) {
		view->value("<h2>Welcome to NugMail</h2><p>Set up your mail account: Gmail, iCloud, "
			    "Yahoo, AOL, Fastmail, Zoho, GMX, mail.com, or any IMAP server.</p>");
		acct_open();
	} else
		connect_all();
	Fl::add_timeout(300.0, check_timer);
	if (const char *t = getenv("NUGMAIL_TEST")) {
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
		Fl::add_timeout(3.0, step_timer);
	}
	return Fl::run();
}
